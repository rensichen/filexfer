import io

path = r"C:\Users\rensi\Desktop\远程传输\src\filexfer.cpp"
src = io.open(path, encoding="utf-8").read()

# ---------- 1) handle_client 改为基于索引 ----------
start = src.index("static void handle_client(SOCKET cs, const fs::path& root) {")
end = src.index("static bool make_listen(int port, SOCKET& out) {")
new_client = r'''static void handle_client(SOCKET cs, const std::vector<ShareFile>& idx) {
    Conn c;
    c.s = cs;

    std::string line;
    // 握手
    if (!c.readLine(line)) return;
    {
        auto t = split_sp(line);
        if (t.size() != 2 || t[0] != "HELLO") { c.writeLine("ERR bad handshake"); return; }
    }
    if (!c.writeLine("OK 1")) return;

    for (;;) {
        if (!c.readLine(line)) break;
        if (line.empty()) continue;
        auto t = split_sp(line);
        const std::string& cmd = t[0];

        if (cmd == "QUIT") { break; }

        if (cmd == "LIST") {
            std::string head = "FILES " + std::to_string(idx.size());
            if (!c.writeLine(head)) break;
            bool bad = false;
            for (const auto& e : idx) {
                std::string l = std::to_string(e.size) + " " + pct_encode(e.rel);
                if (!c.writeLine(l)) { bad = true; break; }
            }
            if (bad) break;
            if (!c.writeLine("END")) break;
            printf("[server] 已发送文件列表：%zu 个\n", idx.size());
            continue;
        }

        if (cmd == "GET") {
            if (t.size() != 3) { if (!c.writeLine("ERR bad get")) break; continue; }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }

            const ShareFile* sf = find_share_file(idx, rel);
            if (!sf) { if (!c.writeLine("ERR no such file")) break; continue; }

            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            FILE* f = _wfopen(sf->src.wstring().c_str(), L"rb");
            if (!f) { if (!c.writeLine("ERR open failed")) break; continue; }
            _fseeki64(f, (__int64)offset, SEEK_SET);

            if (!c.writeLine("OK " + std::to_string(total))) { fclose(f); break; }

            printf("[server] GET %s  (offset=%llu / %llu)\n",
                   rel.c_str(), (unsigned long long)offset, (unsigned long long)total);

            std::vector<char> buf(kIoBufSize);
            u64 remain = total - offset;
            bool fail = false;
            while (remain > 0) {
                size_t want = (size_t)(std::min)(remain, (u64)buf.size());
                size_t got = fread(buf.data(), 1, want, f);
                if (got == 0) { fail = true; break; }
                if (!c.writeAll(buf.data(), got)) { fail = true; break; }
                remain -= got;
            }
            fclose(f);
            if (fail) break;
            continue;
        }

        if (cmd == "HASH") {
            if (t.size() != 2) { if (!c.writeLine("ERR bad hash")) break; continue; }
            std::string rel = pct_decode(t[1]);
            const ShareFile* sf = find_share_file(idx, rel);
            if (!sf) { if (!c.writeLine("ERR no such file")) break; continue; }
            std::string hex;
            printf("[server] 正在计算哈希：%s ...\n", rel.c_str());
            if (!sha256_file(sf->src, hex)) { if (!c.writeLine("ERR hash failed")) break; continue; }
            if (!c.writeLine("OK " + hex)) break;
            printf("[server] HASH %s = %s\n", rel.c_str(), hex.c_str());
            continue;
        }

        if (!c.writeLine("ERR unknown command")) break;
    }
    c.close();
}

'''
src = src[:start] + new_client + src[end:]

# ---------- 2) cmd_serve 支持多项分享 ----------
start = src.index("static int cmd_serve(const fs::path& root, int port) {")
end = src.index("// ============================================================\n//  客户端")
new_serve = r'''static int cmd_serve(const std::vector<ShareItem>& items, int port) {
    std::vector<ShareFile> index;
    build_share_index(items, index);
    if (index.empty()) {
        fprintf(stderr, "错误：分享内容里没有可发送的文件\n");
        return 1;
    }

    u64 totalBytes = 0;
    for (const auto& f : index) totalBytes += f.size;

    SOCKET ls = INVALID_SOCKET;
    if (!make_listen(port, ls)) {
        fprintf(stderr, "错误：无法监听端口 %d（可能被占用，或被防火墙拦截）\n", port);
        return 1;
    }

    printf("==============================================\n");
    printf(" filexfer 服务端已启动\n");
    printf(" 监听端口 : %d\n", port);
    printf(" 分享内容 : %zu 项，共 %zu 个文件，合计 %s\n",
           items.size(), index.size(), human_size(totalBytes).c_str());
    for (const auto& it : items) {
        printf("   [%s] %ls\n", it.isDir ? "目录" : "文件",
               fs::absolute(it.path).wstring().c_str());
    }
    printf("==============================================\n");
    printf(" 客户端命令示例：\n");
    printf("   filexfer.exe list --host <服务器IP> --port %d\n", port);
    printf("   filexfer.exe pull --host <服务器IP> --port %d --all\n", port);
    printf("==============================================\n");
    printf(" 按 Ctrl+C 停止\n\n");

    for (;;) {
        sockaddr_storage ss;
        int sl = sizeof(ss);
        SOCKET cs = accept(ls, (sockaddr*)&ss, &sl);
        if (cs == INVALID_SOCKET) continue;

        char host[NI_MAXHOST] = { 0 };
        getnameinfo((sockaddr*)&ss, sl, host, sizeof(host), nullptr, 0, NI_NUMERICHOST);
        printf("[server] 客户端接入：%s\n", host);

        handle_client(cs, index);
        printf("[server] 客户端断开\n");
    }
}

'''
src = src[:start] + new_serve + src[end:]

# ---------- 3) main 里解析 --dir / --file ----------
old_branch = '''        if (mode == "serve") {
            std::string dir, portstr;
            if (!get_opt("--dir", dir)) {
                fprintf(stderr, "错误：serve 需要 --dir <目录>\\n");
                print_usage();
                WSACleanup();
                return 1;
            }
            int port = kDefaultPort;
            if (get_opt("--port", portstr)) port = atoi(portstr.c_str());
            rc = cmd_serve(u8_to_path(dir), port);
        } else if (mode == "list") {'''
new_branch = '''        if (mode == "serve") {
            std::vector<ShareItem> items;
            for (int i = 2; i + 1 < argc; ++i) {
                if (strcmp(argv[i], "--dir") == 0)
                    items.push_back(ShareItem{ u8_to_path(argv[i + 1]), true });
                else if (strcmp(argv[i], "--file") == 0)
                    items.push_back(ShareItem{ u8_to_path(argv[i + 1]), false });
            }
            if (items.empty()) {
                fprintf(stderr, "错误：serve 至少需要一个 --dir <目录> 或 --file <文件>\\n");
                print_usage();
                WSACleanup();
                return 1;
            }
            std::string portstr;
            int port = kDefaultPort;
            if (get_opt("--port", portstr)) port = atoi(portstr.c_str());
            rc = cmd_serve(items, port);
        } else if (mode == "list") {'''
assert old_branch in src, "serve branch not found"
src = src.replace(old_branch, new_branch)

# ---------- 4) 用法说明 ----------
old_usage = '''        "服务端（在你自己的电脑上运行，把文件分享给朋友）：\\n"
        "  filexfer.exe serve --dir <要共享的目录> [--port 7801]\\n"'''
new_usage = '''        "服务端（在你自己的电脑上运行，把文件分享给朋友）：\\n"
        "  filexfer.exe serve --dir <目录> [--dir <目录> ...]\\n"
        "                   [--file <文件> ...] [--port 7801]\\n"
        "  例：filexfer.exe serve --dir D:\\\\Games --file E:\\\\影片.mp4\\n"'''
assert old_usage in src, "usage not found"
src = src.replace(old_usage, new_usage)

io.open(path, "w", encoding="utf-8", newline="").write(src)
print("filexfer.cpp patched")
