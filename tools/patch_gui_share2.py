import io

path = r"C:\Users\rensi\Desktop\远程传输\src\gui.cpp"
src = io.open(path, encoding="utf-8").read()


def replace_between(src, start_marker, end_marker, new_text):
    i = src.index(start_marker)
    j = src.index(end_marker, i + len(start_marker))
    return src[:i] + new_text + src[j:]


def replace_once(src, old, new, label=""):
    assert old in src, "NOT FOUND: " + (label or old[:70])
    return src.replace(old, new, 1)


# ---------- 1) 协议处理改为索引驱动 ----------
src = replace_between(src,
    "static void handle_protocol(Conn& c, const fs::path& root, const std::string& peer) {",
    "struct ConnCtx {",
"""static void handle_protocol(Conn& c, const std::string& peer) {
    if (!c.writeLine("OK 1")) return;

    std::string line;
    for (;;) {
        if (!c.readLine(line)) break;
        if (line.empty()) continue;
        auto t = split_sp(line);
        const std::string& cmd = t[0];

        if (cmd == "QUIT") break;

        if (cmd == "LIST") {
            std::vector<ShareFile> files;
            ShareSnapshot(files);
            if (!c.writeLine("FILES " + std::to_string(files.size()))) break;
            bool bad = false;
            for (auto& e : files) {
                if (!c.writeLine(std::to_string(e.size) + " " + pct_encode(e.rel))) { bad = true; break; }
            }
            if (bad) break;
            if (!c.writeLine("END")) break;
            log_w(L"客户端 " + u8_to_w(peer) + L" 获取了文件列表（" +
                  std::to_wstring(files.size()) + L" 个文件）");
            continue;
        }

        if (cmd == "GET") {
            if (t.size() != 3) { if (!c.writeLine("ERR bad get")) break; continue; }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }

            ShareFile sf;
            if (!ShareLookup(rel, sf)) { if (!c.writeLine("ERR no such file")) break; continue; }

            u64 total = sf.size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            FILE* f = _wfopen(sf.src.wstring().c_str(), L"rb");
            if (!f) { if (!c.writeLine("ERR open failed")) break; continue; }
            _fseeki64(f, (__int64)offset, SEEK_SET);
            if (!c.writeLine("OK " + std::to_string(total))) { fclose(f); break; }

            log_w(L"客户端 " + u8_to_w(peer) + L" 开始下载：" + u8_to_w(rel) +
                  (offset ? (L"（从 " + u8_to_w(human_size(offset)) + L" 续传）") : L""));

            std::vector<char> buf(kIoBufSize);
            u64 remain = total - offset, sent = 0;
            auto t0 = GetTickCount64();
            bool fail = false;
            while (remain > 0 && g_serverRunning) {
                size_t want = (size_t)(std::min)(remain, (u64)buf.size());
                size_t got = fread(buf.data(), 1, want, f);
                if (got == 0) { fail = true; break; }
                if (!c.writeAll(buf.data(), got)) { fail = true; break; }
                remain -= got; sent += got;
            }
            fclose(f);
            if (fail) break;

            double secs = (GetTickCount64() - t0) / 1000.0;
            if (secs < 0.001) secs = 0.001;
            double bps = (double)sent / secs;
            std::wstring sp = L"  平均 " + u8_to_w(human_size((u64)bps)) + L"/s";
            log_w(L"完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + sp);
            continue;
        }

        if (cmd == "HASH") {
            if (t.size() != 2) { if (!c.writeLine("ERR bad hash")) break; continue; }
            std::string rel = pct_decode(t[1]);
            ShareFile sf;
            if (!ShareLookup(rel, sf)) { if (!c.writeLine("ERR no such file")) break; continue; }
            std::string hex;
            log_w(L"正在计算哈希：" + u8_to_w(rel));
            if (!sha256_file(sf.src, hex)) { if (!c.writeLine("ERR hash failed")) break; continue; }
            if (!c.writeLine("OK " + hex)) break;
            continue;
        }

        if (!c.writeLine("ERR unknown command")) break;
    }
}

""")

# ---------- 2) ConnCtx / conn_thread ----------
src = replace_between(src, "struct ConnCtx {", "static bool make_listen(",
"""struct ConnCtx { SOCKET s; std::string peer; };

static DWORD WINAPI conn_thread(LPVOID p) {
    ConnCtx* ctx = (ConnCtx*)p;
    Conn c;
    c.s = ctx->s;

    std::string first;
    if (c.readLine(first)) {
        if (first.rfind("GET ", 0) == 0 || first.rfind("HEAD ", 0) == 0 ||
            first.rfind("POST ", 0) == 0) {
            handle_http(c, first, ctx->peer);
        } else if (first.rfind("HELLO", 0) == 0) {
            handle_protocol(c, ctx->peer);
        }
    }
    c.close();
    delete ctx;
    return 0;
}

""")

src = replace_once(src,
"""        ConnCtx* ctx = new ConnCtx();
        ctx->s = cs;
        ctx->peer = host;
        ctx->root = g_rootW.empty() ? fs::path() : fs::path(g_rootW);
""",
"""        ConnCtx* ctx = new ConnCtx();
        ctx->s = cs;
        ctx->peer = host;
""")

# ---------- 3) FillShareList 实现（放在辅助函数之后） ----------
anchor = "// ============================================================\n//  服务端（HTTP + 自有协议）"
impl = """static void FillShareList() {
    if (!hShareList) return;
    ListView_DeleteAllItems(hShareList);
    for (size_t i = 0; i < g_share.size(); ++i) {
        const auto& it = g_share[i];
        std::wstring name = it.path.filename().wstring();
        if (name.empty()) name = it.path.wstring();

        LVITEMW lvi; memset(&lvi, 0, sizeof(lvi));
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = (int)i;
        lvi.lParam = (LPARAM)i;
        lvi.pszText = (LPWSTR)name.c_str();
        ListView_InsertItem(hShareList, &lvi);

        ListView_SetItemText(hShareList, (int)i, 1, (LPWSTR)(it.isDir ? L"文件夹" : L"文件"));
        std::wstring p = it.path.wstring();
        ListView_SetItemText(hShareList, (int)i, 2, (LPWSTR)p.c_str());
    }
    ListView_SetItemState(hShareList, (UINT)-1, 0, LVIS_SELECTED | LVIS_FOCUSED);

    size_t nfiles = 0;
    u64 total = 0;
    EnterCriticalSection(&g_sharecs);
    nfiles = g_shareIndex.size();
    for (const auto& f : g_shareIndex) total += f.size;
    LeaveCriticalSection(&g_sharecs);

    if (g_share.empty()) {
        g_shareSummary = L"还没有添加内容";
    } else {
        g_shareSummary = L"共 " + std::to_wstring(g_share.size()) + L" 项 · " +
                         std::to_wstring(nfiles) + L" 个文件 · " +
                         u8_to_w(human_size(total));
    }
    if (g_hwnd) InvalidateRect(g_hwnd, &L.s1Summary, FALSE);
}

""" + anchor
src = replace_once(src, anchor, impl, "fill list anchor")

# ---------- 4) 发送面板绘制 ----------
src = replace_between(src, "static void DrawSendPanel(Gdiplus::Graphics& g) {",
                      "static void DrawReceivePanel(",
"""static void DrawSendPanel(Gdiplus::Graphics& g) {
    // 卡片 1：分享内容 + 端口
    DrawCard(g, L.s1);
    DrawTextAt(g, L"分享内容", L.s1Label, g_fSmall, ui::kMuted);
    DrawTextAt(g, g_shareSummary, L.s1Summary, g_fTiny, ui::kFaint, ui::HRight);
    DrawTextAt(g, L"端口", L.portLabel, g_fSmall, ui::kMuted);
    ui::DrawInputBox(g, L.portBox, false);
    DrawTextAt(g, L"双方需一致，一般不用改", L.portHint, g_fTiny, ui::kFaint);

    // 卡片 2：分享状态
    DrawCard(g, L.s2);
    if (g_serverRunning) {
        int cy = (L.stateText.top + L.stateText.bottom) / 2;
        Gdiplus::SolidBrush dot(ui::kSuccess);
        g.FillEllipse(&dot, S(206), cy - S(4), S(8), S(8));
        RECT st = L.stateText;
        st.left += S(16);
        DrawTextAt(g, L"正在分享 · 端口 " + std::to_wstring(g_port), st, g_fSmall, ui::kMuted);
        std::wstring u = u8_to_w(g_url);
        if (u.empty()) u = L"—";
        DrawTextAt(g, u, L.urlText, g_fUrl, ui::kAccent);
    } else {
        DrawTextAt(g, L"还没有开始分享", L.stateText, g_fBody, ui::kMuted);
        DrawTextAt(g, L"添加文件夹或文件后，点「开始分享」", L.urlText, g_fSmall, ui::kFaint);
    }

    // 卡片 3：日志
    DrawCard(g, L.s3);
    DrawTextAt(g, L"运行日志", L.logLabel, g_fSmall, ui::kMuted);
}

""")

io.open(path, "w", encoding="utf-8", newline="").write(src)
print("part2 ok, len =", len(src))
