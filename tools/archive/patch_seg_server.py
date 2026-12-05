import io

GUI = r"C:\Users\rensi\Desktop\远程传输\src\gui.cpp"
CLI = r"C:\Users\rensi\Desktop\远程传输\src\filexfer.cpp"


def rd(p):
    return io.open(p, encoding="utf-8").read()


def wr(p, s):
    io.open(p, "w", encoding="utf-8", newline="").write(s)


def replace_once(src, old, new, label):
    assert old in src, "NOT FOUND: " + label
    return src.replace(old, new, 1)


# ============================================================
#  1) 服务端：GET 支持可选的 length 参数
# ============================================================
SERVER_OLD = '''        if (cmd == "GET") {
            if (t.size() != 3) { if (!c.writeLine("ERR bad get")) break; continue; }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
'''

SERVER_NEW = '''        if (cmd == "GET") {
            // GET <path> <offset>            -> 发到文件末尾（老客户端）
            // GET <path> <offset> <length>   -> 只发 length 字节（分段并行下载）
            if (t.size() != 3 && t.size() != 4) {
                if (!c.writeLine("ERR bad get")) break;
                continue;
            }
            bool ranged = (t.size() == 4);
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
'''

gui = replace_once(rd(GUI), SERVER_OLD, SERVER_NEW, "gui GET head")

# 在 offset 校验处补上长度解析
gui = replace_once(gui, '''            u64 total = sf.size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            FILE* f = fx_fopen(sf.src, L"rb");''',
'''            u64 total = sf.size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            u64 sendLen = total - offset;
            if (ranged) {
                u64 want = 0;
                if (!parse_u64(t[3], want)) { if (!c.writeLine("ERR bad length")) break; continue; }
                if (want < sendLen) sendLen = want;
            }

            FILE* f = fx_fopen(sf.src, L"rb");''', "gui length parse")

# 日志：分段请求不刷屏
gui = replace_once(gui, '''            log_w(L"客户端 " + u8_to_w(peer) + L" 开始下载：" + u8_to_w(rel) +
                  (offset ? (L"（从 " + u8_to_w(human_size(offset)) + L" 续传）") : L""));

            std::vector<char> buf(kIoBufSize);
            u64 remain = total - offset, sent = 0;''',
'''            if (!ranged) {
                log_w(L"客户端 " + u8_to_w(peer) + L" 开始下载：" + u8_to_w(rel) +
                      (offset ? (L"（从 " + u8_to_w(human_size(offset)) + L" 续传）") : L""));
            }

            std::vector<char> buf(kIoBufSize);
            u64 remain = sendLen, sent = 0;''', "gui send loop")

gui = replace_once(gui, '''            double secs = (GetTickCount64() - t0) / 1000.0;
            if (secs < 0.001) secs = 0.001;
            double bps = (double)sent / secs;
            std::wstring sp = L"  平均 " + u8_to_w(human_size((u64)bps)) + L"/s";
            log_w(L"完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + sp);
            continue;''',
'''            if (!ranged) {
                double secs = (GetTickCount64() - t0) / 1000.0;
                if (secs < 0.001) secs = 0.001;
                double bps = (double)sent / secs;
                std::wstring sp = L"  平均 " + u8_to_w(human_size((u64)bps)) + L"/s";
                log_w(L"完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + sp);
            }
            continue;''', "gui send tail")

wr(GUI, gui)

# ---------- CLI 服务端同样支持 ----------
cli = rd(CLI)
cli = replace_once(cli, '''        if (cmd == "GET") {
            if (t.size() != 3) { if (!c.writeLine("ERR bad get")) break; continue; }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
''',
'''        if (cmd == "GET") {
            // GET <path> <offset> [<length>]
            if (t.size() != 3 && t.size() != 4) {
                if (!c.writeLine("ERR bad get")) break;
                continue;
            }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
''', "cli GET head")

cli = replace_once(cli, '''            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            FILE* f = _wfopen(sf->src.wstring().c_str(), L"rb");''',
'''            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            u64 sendLen = total - offset;
            if (t.size() == 4) {
                u64 want = 0;
                if (!parse_u64(t[3], want)) { if (!c.writeLine("ERR bad length")) break; continue; }
                if (want < sendLen) sendLen = want;
            }

            FILE* f = _wfopen(sf->src.wstring().c_str(), L"rb");''', "cli length parse")

cli = replace_once(cli, '''            std::vector<char> buf(kIoBufSize);
            u64 remain = total - offset, sent = 0;''',
'''            std::vector<char> buf(kIoBufSize);
            u64 remain = sendLen, sent = 0;''', "cli send loop")

wr(CLI, cli)
print("server side patched")
