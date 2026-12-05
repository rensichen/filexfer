import io

CLI = r"C:\Users\rensi\Desktop\远程传输\src\filexfer.cpp"
src = io.open(CLI, encoding="utf-8").read()


def rep(old, new, label):
    global src
    assert old in src, "NOT FOUND: " + label
    src = src.replace(old, new, 1)


rep('''        if (cmd == "GET") {
            if (t.size() != 3) { if (!c.writeLine("ERR bad get")) break; continue; }
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
''',
'''        if (cmd == "GET") {
            // GET <path> <offset> [<length>]
            //   不带 length：发到文件末尾（老客户端行为）
            //   带 length  ：只发 length 字节（分段并行下载）
            if (t.size() != 3 && t.size() != 4) {
                if (!c.writeLine("ERR bad get")) break;
                continue;
            }
            bool ranged = (t.size() == 4);
            std::string rel = pct_decode(t[1]);
            u64 offset = 0;
            if (!parse_u64(t[2], offset)) { if (!c.writeLine("ERR bad offset")) break; continue; }
''', "GET head")

rep('''            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            FILE* f = fx_fopen(sf->src, L"rb");''',
'''            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            u64 sendLen = total - offset;
            if (ranged) {
                u64 want = 0;
                if (!parse_u64(t[3], want)) { if (!c.writeLine("ERR bad length")) break; continue; }
                if (want < sendLen) sendLen = want;
            }

            FILE* f = fx_fopen(sf->src, L"rb");''', "length parse")

rep('''            printf("[server] GET %s  (offset=%llu / %llu)\\n", rel.c_str(),
                   (unsigned long long)offset, (unsigned long long)total);''',
'''            if (!ranged) {
                printf("[server] GET %s  (offset=%llu / %llu)\\n", rel.c_str(),
                       (unsigned long long)offset, (unsigned long long)total);
            }''', "printf")

rep('''            std::vector<char> buf(kIoBufSize);
            u64 remain = total - offset, sent = 0;''',
'''            std::vector<char> buf(kIoBufSize);
            u64 remain = sendLen, sent = 0;''', "send loop")

io.open(CLI, "w", encoding="utf-8", newline="").write(src)
print("cli patched, sendLen count =", src.count("sendLen"))
