import io

GUI = r"C:\Users\rensi\Desktop\远程传输\src\gui.cpp"
src = io.open(GUI, encoding="utf-8").read()


def rep(old, new, label):
    global src
    assert old in src, "NOT FOUND: " + label
    src = src.replace(old, new, 1)


SEG_CODE = r'''
// ============================================================
//  分段并行下载（大文件提速）
// ============================================================
// 协议：GET <path> <offset> [<length>]
//   带 length 时服务端只发 length 字节。老服务端会回 "ERR bad get"，
//   客户端检测到后自动退回单连接下载，不影响兼容性。
//
// 写入策略：第 i 段先下到 <part>.i，主线程按 0,1,2... 的顺序追加进
// <part>，追加完就删掉临时文件。这样 <part> 永远是一段连续前缀，
// 断点续传的 "have = part 大小" 语义完全不用改；磁盘占用也只有 1 份。

static int g_parallelSegs = 4;                        // 并发段数
static const u64 kSegMinSize = 8ull * 1024 * 1024;    // 小于 8MB 不值得分段

struct SegTask {
    std::string host;
    int         port;
    std::string rel;
    fs::path    part;
    u64         base;       // 已有前缀（have）
    u64         total;      // 文件总大小
    u64         chunkLen;   // 每段长度
    int         chunks;     // 段数

    std::vector<LONG> state;          // 0=未完成 1=已完成
    std::atomic<int>  nextChunk;
    std::atomic<u64>  bytesDone;
    std::atomic<int>  failed;
    std::atomic<int>  unsupported;
};

static fs::path seg_temp(const fs::path& part, int i) {
    fs::path p = part;
    p += L".";
    p += std::to_wstring(i);
    return p;
}

static bool seg_cancelled() {
    return InterlockedCompareExchange(&g_dlCancel, 0, 0) != 0 ||
           InterlockedCompareExchange(&g_dlActive, 1, 1) == 0;
}

static DWORD WINAPI seg_worker(LPVOID p) {
    SegTask* t = (SegTask*)p;
    Conn c;
    bool up = false;
    for (int attempt = 0; attempt < 3 && !up; ++attempt) {
        c.s = connect_to(t->host, t->port);
        if (c.s != INVALID_SOCKET) {
            set_io_timeout(c.s, 60000);
            if (do_handshake(c)) up = true;
        }
        if (!up) { c.close(); Sleep(400); }
    }
    if (!up) { t->failed.store(1); return 0; }

    std::vector<char> buf(256 * 1024);
    for (;;) {
        if (t->failed.load()) break;
        if (seg_cancelled()) break;
        int i = t->nextChunk.fetch_add(1);
        if (i >= t->chunks) break;

        u64 start = t->base + (u64)i * t->chunkLen;
        u64 len = (std::min)(t->chunkLen, t->total - start);
        fs::path tmp = seg_temp(t->part, i);
        FILE* f = fx_fopen(tmp, L"wb");
        if (!f) { t->failed.store(1); break; }

        bool ok = false;
        do {
            std::string cmd = "GET " + pct_encode(t->rel) + " " +
                              std::to_string(start) + " " + std::to_string(len);
            if (!c.writeLine(cmd)) break;
            std::string line;
            if (!c.readLine(line)) break;
            auto tk = split_sp(line);
            if (tk.empty()) break;
            if (tk[0] != "OK") {
                if (tk[0] == "ERR") t->unsupported.store(1);
                break;
            }
            u64 total = 0;
            if (tk.size() < 2 || !parse_u64(tk[1], total) || total != t->total) break;

            u64 remain = len;
            ok = true;
            while (remain > 0) {
                if (t->failed.load() || seg_cancelled()) { ok = false; break; }
                size_t want = (size_t)(std::min)(remain, (u64)buf.size());
                if (!c.readExact(buf.data(), want)) { ok = false; break; }
                if (fwrite(buf.data(), 1, want, f) != want) { ok = false; break; }
                remain -= want;
                t->bytesDone.fetch_add(want);
            }
        } while (0);

        fclose(f);
        if (!ok) {
            fx_remove(tmp);
            if (!t->unsupported.load()) t->failed.store(1);
            break;
        }
        InterlockedExchange(&t->state[i], 1);
    }
    c.close();
    return 0;
}

// 返回：1 成功  0 失败/取消  -1 对方不支持分段（调用方退回单连接）
static int run_segmented(const std::string& host, int port, const Entry& e,
                         const fs::path& part, u64 have, u64& moved_out) {
    moved_out = 0;
    u64 remainAll = e.size - have;
    if (remainAll < kSegMinSize) return -1;
    int want = g_parallelSegs;
    if (want < 2) return -1;

    // 每段对齐到 4MB，换机器/重跑时边界稳定，便于续传
    const u64 kAlign = 4ull * 1024 * 1024;
    u64 chunk = (remainAll + want - 1) / want;
    chunk = ((chunk + kAlign - 1) / kAlign) * kAlign;
    int chunks = (int)((remainAll + chunk - 1) / chunk);
    if (chunks < 2) return -1;
    if (chunks > 64) chunks = 64;

    SegTask t;
    t.host = host;
    t.port = port;
    t.rel = e.rel;
    t.part = part;
    t.base = have;
    t.total = e.size;
    t.chunkLen = chunk;
    t.chunks = chunks;
    t.state.assign((size_t)chunks, 0);
    t.nextChunk.store(0);
    t.bytesDone.store(0);
    t.failed.store(0);
    t.unsupported.store(0);

    int nw = (std::min)(chunks, want);
    std::vector<HANDLE> threads;
    threads.reserve((size_t)nw);
    for (int i = 0; i < nw; ++i) {
        HANDLE h = CreateThread(nullptr, 0, seg_worker, &t, 0, nullptr);
        if (h) threads.push_back(h);
    }
    if (threads.empty()) return 0;

    FILE* out = fx_fopen(part, L"ab");
    if (!out) {
        t.failed.store(1);
        WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, 15000);
        for (HANDLE h : threads) CloseHandle(h);
        for (int i = 0; i < chunks; ++i) fx_remove(seg_temp(part, i));
        return 0;
    }

    bool aborted = false;
    std::vector<char> copyBuf(1 << 20);
    for (int i = 0; i < chunks; ++i) {
        // 等第 i 段下载完（严格按序，保证 part 是连续前缀）
        for (;;) {
            if (InterlockedCompareExchange(&t.state[i], 1, 1)) break;
            if (t.failed.load() || seg_cancelled()) { aborted = true; break; }
            EnterCriticalSection(&g_dlcs);
            g_dlDone = have + t.bytesDone.load();
            LeaveCriticalSection(&g_dlcs);
            Sleep(30);
        }
        if (aborted) break;

        fs::path tmp = seg_temp(part, i);
        FILE* in = fx_fopen(tmp, L"rb");
        if (!in) { aborted = true; break; }
        size_t got;
        while ((got = fread(copyBuf.data(), 1, copyBuf.size(), in)) > 0) {
            if (fwrite(copyBuf.data(), 1, got, out) != got) { aborted = true; break; }
        }
        fclose(in);
        if (aborted) break;
        fx_remove(tmp);
    }
    fclose(out);

    WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, 15000);
    for (HANDLE h : threads) CloseHandle(h);

    for (int i = 0; i < chunks; ++i) fx_remove(seg_temp(part, i));

    if (t.unsupported.load()) return -1;
    if (aborted || t.failed.load() || seg_cancelled()) return 0;
    moved_out = e.size - have;
    return 1;
}

// 收尾：校验 + 改名 + 记日志
static bool finalize_download(const std::string& host, int port, const Entry& e,
                              const fs::path& part, const fs::path& dest,
                              bool verify, u64 done, double secs) {
    if (verify) {
        std::string local, remote;
        if (!sha256_file(part, local)) {
            log_w(L"校验失败：无法读取本地文件：" + u8_to_w(e.rel));
            return false;
        }
        if (!fetch_hash_fresh(host, port, e.rel, remote)) {
            log_w(L"校验失败：无法获取服务器哈希：" + u8_to_w(e.rel));
            return false;
        }
        if (local != remote) {
            log_w(L"校验失败！文件可能损坏：" + u8_to_w(e.rel));
            return false;
        }
        log_w(L"校验通过：" + u8_to_w(e.rel));
    }
    std::error_code ec;
    if (!fx_rename(part, dest, ec)) {
        log_w(L"无法重命名：" + part.wstring());
        return false;
    }
    if (secs < 0.001) secs = 0.001;
    double bps = (double)done / secs;
    log_w(L"完成：" + u8_to_w(e.rel) + L"  " + u8_to_w(human_size(done)) + L"  " +
          u8_to_w(human_size((u64)bps)) + L"/s");
    return true;
}

'''

anchor = "static bool pull_one_gui(Conn& c, const std::string& host, int port,"
assert anchor in src, "pull_one_gui anchor missing"
src = src.replace(anchor, SEG_CODE + anchor, 1)

# ---------- 在 pull_one_gui 里插入分段尝试 ----------
rep('''    if (!partExists) have = 0;

    auto reconnect = [&]() -> bool {''',
'''    if (!partExists) have = 0;

    // 大文件先试分段并行；对方是老版本会自动退回单连接
    if (e.size - have >= kSegMinSize && g_parallelSegs > 1) {
        u64 moved = 0;
        auto ts = GetTickCount64();
        int sr = run_segmented(host, port, e, part, have, moved);
        if (sr == 1) {
            double secs = (GetTickCount64() - ts) / 1000.0;
            moved_out = moved;
            return finalize_download(host, port, e, part, dest, verify, have + moved, secs);
        }
        if (sr == 0) return false;
        log_w(L"对方版本不支持分段下载，改用单连接：" + u8_to_w(e.rel));
    }

    auto reconnect = [&]() -> bool {''', "seg hook")

# ---------- 单连接成功后的收尾改成调用 finalize_download ----------
rep('''        if (verify) {
            int r = verify_file(part);
            if (r < 0) {
                log_w(L"校验失败：无法读取本地文件或服务器哈希：" + u8_to_w(e.rel));
                c.close();
                return false;
            }
            if (r == 0) {
                log_w(L"校验失败！文件可能损坏：" + u8_to_w(e.rel));
                c.close();
                return false;
            }
            log_w(L"校验通过：" + u8_to_w(e.rel));
        }

        if (!fx_rename(part, dest, ec)) {
            log_w(L"无法重命名：" + part.wstring());
            return false;
        }
        double secs = (GetTickCount64() - t0) / 1000.0;
        if (secs < 0.001) secs = 0.001;
        double bps = (double)(done - have) / secs;
        log_w(L"完成：" + u8_to_w(e.rel) + L"  " + u8_to_w(human_size(done)) + L"  " +
              u8_to_w(human_size((u64)bps)) + L"/s");
        return true;''',
'''        {
            double secs = (GetTickCount64() - t0) / 1000.0;
            return finalize_download(host, port, e, part, dest, verify, done - have, secs);
        }''', "single-stream tail")

io.open(GUI, "w", encoding="utf-8", newline="").write(src)
print("client segmented downloader inserted, file len =", len(src))
