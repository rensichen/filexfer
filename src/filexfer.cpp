// ============================================================
//  filexfer.cpp —— 命令行版
//
//  所有网络 / 协议 / 编码 / 哈希的基础设施都在 core.h，
//  这里只保留命令行入口和服务端 / 客户端流程。
//
//  服务端：
//    filexfer.exe serve --dir <目录> [--dir ...] [--file <文件> ...] [--port 7801]
//  客户端：
//    filexfer.exe list --host <IP> [--port 7801]
//    filexfer.exe pull --host <IP> [--port 7801] --all [--out <目录>] [--verify]
//    filexfer.exe pull --host <IP> [--port 7801] --file <相对路径> [--out <目录>] [--verify]
// ============================================================

#include "core.h"
#include <shellapi.h>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <filesystem>

// ============================================================
//  服务端
// ============================================================
static bool parse_port_arg(const std::string& s, int& port) {
    u64 v = 0;
    if (!parse_u64(s, v) || v < 1 || v > 65535) return false;
    port = (int)v;
    return true;
}

static bool make_listen(int port, SOCKET& out) {
    // 先用独占 IPv4 绑定探测端口：Windows 的 IPv6 双栈绑定对“端口已被占用”
    // 不可靠，不探测的话两个进程可能同时监听同一端口（一个 IPv6、一个 IPv4）。
    SOCKET probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (probe == INVALID_SOCKET) return false;
    {
        int ex = 1;
        setsockopt(probe, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&ex, sizeof(ex));
        sockaddr_in pa;
        memset(&pa, 0, sizeof(pa));
        pa.sin_family = AF_INET;
        pa.sin_addr.s_addr = INADDR_ANY;
        pa.sin_port = htons((u_short)port);
        bool free4 = (bind(probe, (sockaddr*)&pa, sizeof(pa)) == 0);
        closesocket(probe);
        if (!free4) return false;
    }

    SOCKET ls = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (ls != INVALID_SOCKET) {
        int no = 0;
        setsockopt(ls, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&no, sizeof(no));
        sockaddr_in6 a;
        memset(&a, 0, sizeof(a));
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons((u_short)port);
        if (bind(ls, (sockaddr*)&a, sizeof(a)) == 0 && listen(ls, SOMAXCONN) == 0) {
            out = ls;
            return true;
        }
        int err = WSAGetLastError();
        closesocket(ls);
        if (err == WSAEADDRINUSE || err == WSAEACCES) return false;   // IPv6 端口被占用
    }

    SOCKET l4 = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (l4 == INVALID_SOCKET) return false;
    int ex = 1;
    setsockopt(l4, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&ex, sizeof(ex));
    sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = INADDR_ANY;
    a.sin_port = htons((u_short)port);
    if (bind(l4, (sockaddr*)&a, sizeof(a)) != 0 || listen(l4, SOMAXCONN) != 0) {
        closesocket(l4);
        return false;
    }
    out = l4;
    return true;
}

static void handle_client(SOCKET cs, const std::vector<ShareFile>& idx) {
    Conn c;
    c.s = cs;

    std::string line;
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
        if (t.empty()) continue;              // 只有空格/制表符的行
        const std::string& cmd = t[0];

        if (cmd == "QUIT") break;

        if (cmd == "LIST") {
            if (!c.writeLine("FILES " + std::to_string(idx.size()))) break;
            bool bad = false;
            for (const auto& e : idx) {
                if (!c.writeLine(std::to_string(e.size) + " " + pct_encode(e.rel))) { bad = true; break; }
            }
            if (bad) break;
            if (!c.writeLine("END")) break;
            printf("[server] 已发送文件列表：%zu 个\n", idx.size());
            continue;
        }

        if (cmd == "GET") {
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

            const ShareFile* sf = find_share_file(idx, rel);
            if (!sf) { if (!c.writeLine("ERR no such file")) break; continue; }

            u64 total = sf->size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            u64 sendLen = total - offset;
            if (ranged) {
                u64 want = 0;
                if (!parse_u64(t[3], want)) { if (!c.writeLine("ERR bad length")) break; continue; }
                if (want < sendLen) sendLen = want;
            }

            FILE* f = fx_fopen(sf->src, L"rb");
            if (!f) { if (!c.writeLine("ERR open failed")) break; continue; }
            _fseeki64(f, (__int64)offset, SEEK_SET);
            if (!c.writeLine("OK " + std::to_string(total))) { fclose(f); break; }

            if (!ranged) {
                printf("[server] GET %s  (offset=%llu / %llu)\n", rel.c_str(),
                       (unsigned long long)offset, (unsigned long long)total);
            }

            std::vector<char> buf(kIoBufSize);
            u64 remain = sendLen, sent = 0;
            auto t0 = std::chrono::steady_clock::now();
            bool fail = false;
            while (remain > 0) {
                size_t want = (size_t)(std::min)(remain, (u64)buf.size());
                size_t got = fread(buf.data(), 1, want, f);
                if (got == 0) { fail = true; break; }
                if (!c.writeAll(buf.data(), got)) { fail = true; break; }
                remain -= got;
                sent += got;
            }
            fclose(f);
            if (fail) break;

            double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (secs < 0.001) secs = 0.001;
            printf("[server] 完成 %s  %s  平均 %s/s\n", rel.c_str(),
                   human_size(sent).c_str(), human_size((u64)(sent / secs)).c_str());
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

struct CliConnArg {
    SOCKET s;
    const std::vector<ShareFile>* idx;
    std::string peer;
};

static DWORD WINAPI cli_conn_proc(LPVOID p) {
    CliConnArg* a = (CliConnArg*)p;
    handle_client(a->s, *a->idx);
    printf("[server] 客户端断开：%s\n", a->peer.c_str());
    delete a;
    return 0;
}

static int cmd_serve(const std::vector<ShareItem>& items, int port) {
    std::vector<ShareFile> index;
    build_share_index(items, index);
    if (index.empty()) {
        fprintf(stderr, "错误：分享内容里没有可发送的文件（路径不存在、没有权限或路径过长）\n");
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
        printf("   [%s] %s\n", it.isDir ? "目录" : "文件",
               w_to_u8(fs::absolute(it.path).wstring()).c_str());
    }
    printf("==============================================\n");
    printf(" 本机可用地址（客户端 --host 直接填下面的地址，不要带端口）：\n");
    std::vector<NetAddr> addrs = local_addresses();
    if (addrs.empty()) printf("   （没有检测到可用地址）\n");
    for (const auto& a : addrs) {
        // IPv6 裸地址给 --host 用没问题；浏览器/分享地址才需要 [ip]:port 形式
        bool v6 = (a.ip.find(':') != std::string::npos);
        printf("   %-46s %s\n", a.ip.c_str(), v6 ? "IPv6" : (a.kind == AK_TAILSCALE ? "Tailscale" : (a.kind == AK_LAN4 ? "局域网" : "公网")));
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
        set_io_timeout(cs, 300000);   // 大文件校验时客户端可能读盘较久

        char host[NI_MAXHOST] = { 0 };
        getnameinfo((sockaddr*)&ss, sl, host, sizeof(host), nullptr, 0, NI_NUMERICHOST);
        printf("[server] 客户端接入：%s\n", host);

        CliConnArg* arg = new CliConnArg();
        arg->s = cs;
        arg->idx = &index;
        arg->peer = host;
        HANDLE h = CreateThread(nullptr, 0, cli_conn_proc, arg, 0, nullptr);
        if (h) CloseHandle(h);
        else { closesocket(cs); delete arg; }
    }
}
// ============================================================
//  客户端
// ============================================================
static bool pull_one(const std::string& host, int port, Conn& c,
                     const Entry& e, const fs::path& outdir, bool verify) {
    fs::path dest;
    if (!safe_join(outdir, e.rel, dest)) {
        fprintf(stderr, "  [失败] 服务端返回了非法路径：%s\n", e.rel.c_str());
        return false;
    }
    fs::path part = dest;
    part += L".part";

    std::error_code ec;
    fs::path parent = dest.parent_path();
    if (!parent.empty() && !fx_mkdirs(parent)) {
        fprintf(stderr, "  [失败] 无法创建目录 %s\n", w_to_u8(parent.wstring()).c_str());
        return false;
    }

    u64 have = 0;
    bool partExists = fx_exists(part);
    if (partExists) {
        u64 psz = 0;
        if (!fx_size(part, psz) || psz > e.size) {
            fx_remove(part);
            partExists = false;
        } else {
            have = psz;
        }
    }

    // .part 已完整：只有“不校验”时才直接跳过；要求校验则必须真的校验
    if (partExists && have == e.size) {
        if (!verify) {
            if (fx_rename(part, dest, ec)) {
                printf("  [跳过] %s（已完整下载）\n", e.rel.c_str());
                return true;
            }
            fx_remove(part);
            partExists = false;
            have = 0;
        } else {
            std::string local, remote;
            if (!sha256_file(part, local)) {
                fprintf(stderr, "  [警告] 无法读取本地 .part 做校验，将重新下载\n");
                fx_remove(part);
                partExists = false;
                have = 0;
            } else if (!fetch_hash(c, e.rel, remote)) {
                fprintf(stderr, "  [失败] 无法获取服务器哈希，无法校验已有文件\n");
                return false;
            } else if (local == remote) {
                if (fx_rename(part, dest, ec)) {
                    printf("  [跳过] %s（已完整下载且校验通过）\n", e.rel.c_str());
                    return true;
                }
                fprintf(stderr, "  [失败] 无法重命名 %s\n", w_to_u8(part.wstring()).c_str());
                return false;
            } else {
                printf("  [校验失败] 已有 .part 与服务器不一致，重新下载\n");
                fx_remove(part);
                partExists = false;
                have = 0;
            }
        }
    }

    // 目标文件已存在且要求校验：哈希一致才算完成，否则重新下载
    if (verify && fx_exists(dest)) {
        u64 dsz = 0;
        if (fx_size(dest, dsz) && dsz == e.size) {
            std::string local, remote;
            if (sha256_file(dest, local) && fetch_hash(c, e.rel, remote) && local == remote) {
                printf("  [跳过] %s（目标已存在且校验通过）\n", e.rel.c_str());
                return true;
            }
            printf("  [校验失败] 目标文件已损坏，重新下载：%s\n", e.rel.c_str());
        }
    }

    if (!partExists) have = 0;

    for (int attempt = 1; attempt <= 3; ++attempt) {
        if (attempt > 1) {
            printf("  [重连] 第 %d 次尝试...\n", attempt);
            c.close();
            c.s = connect_to(host, port);
            if (c.s == INVALID_SOCKET || !do_handshake(c)) { Sleep(500); continue; }
            u64 psz = 0;
            have = fx_size(part, psz) ? psz : 0;
        }

        if (!c.writeLine("GET " + pct_encode(e.rel) + " " + std::to_string(have))) {
            c.close();
            Sleep(300);
            continue;
        }

        std::string line;
        if (!c.readLine(line)) { c.close(); Sleep(500); continue; }
        auto t = split_sp(line);
        if (t.empty() || t[0] != "OK") {
            fprintf(stderr, "  [失败] %s：服务器返回 %s\n", e.rel.c_str(), line.c_str());
            return false;
        }
        u64 total = 0;
        if (t.size() < 2 || !parse_u64(t[1], total)) { c.close(); continue; }
        if (total != e.size) {
            fprintf(stderr, "  [失败] %s：服务器文件大小变化\n", e.rel.c_str());
            c.close();
            continue;
        }

        FILE* f = fx_fopen(part, L"ab");
        if (!f) {
            fprintf(stderr, "  [失败] 无法写入 %s\n", w_to_u8(part.wstring()).c_str());
            c.close();
            return false;
        }

        printf("  [下载] %s  (%s, 从 %s 继续)\n", e.rel.c_str(),
               human_size(total).c_str(), human_size(have).c_str());

        std::vector<char> buf(kIoBufSize);
        u64 remain = total - have, done = have;
        auto t0 = std::chrono::steady_clock::now();
        auto tlast = t0;
        u64 lastdone = done;
        bool ok = true;

        while (remain > 0) {
            size_t want = (size_t)(std::min)(remain, (u64)buf.size());
            if (!c.readExact(buf.data(), want)) { ok = false; break; }
            if (fwrite(buf.data(), 1, want, f) != want) { ok = false; break; }
            remain -= want;
            done += want;

            auto now = std::chrono::steady_clock::now();
            double since = std::chrono::duration<double>(now - tlast).count();
            if (since >= 0.5) {
                double speed = (double)(done - lastdone) / since;
                double pct = total ? (100.0 * (double)done / (double)total) : 100.0;
                double eta = speed > 1.0 ? (double)remain / speed : 0.0;
                printf("\r    %5.1f%%  %s / %s  %s/s  剩余 %.0fs   ",
                       pct, human_size(done).c_str(), human_size(total).c_str(),
                       human_size((u64)speed).c_str(), eta);
                fflush(stdout);
                tlast = now;
                lastdone = done;
            }
        }
        fclose(f);

        if (!ok) {
            printf("\n  [中断] %s（已写入 %s，下次自动续传）\n",
                   e.rel.c_str(), human_size(done).c_str());
            c.close();
            Sleep(500);
            continue;
        }

        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (secs < 0.001) secs = 0.001;
        double avg = (double)(done - have) / secs;
        printf("\r    100.0%%  %s / %s  平均 %s/s                \n",
               human_size(done).c_str(), human_size(total).c_str(),
               human_size((u64)avg).c_str());

        if (verify) {
            std::string local, remote;
            if (!sha256_file(part, local)) {
                fprintf(stderr, "  [失败] 无法读取下载文件做校验\n");
                c.close();
                return false;
            }
            if (!fetch_hash(c, e.rel, remote)) {
                fprintf(stderr, "  [失败] 无法获取服务器哈希\n");
                c.close();
                return false;
            }
            if (local != remote) {
                fprintf(stderr, "  [校验失败] %s\n    本地 %s\n    远端 %s\n",
                        e.rel.c_str(), local.c_str(), remote.c_str());
                fx_remove(part);
                c.close();
                return false;
            }
            printf("  [校验通过] SHA-256 = %s\n", local.c_str());
        }

        if (!fx_rename(part, dest, ec)) {
            fprintf(stderr, "  [失败] 无法重命名 %s\n", w_to_u8(part.wstring()).c_str());
            c.close();
            return false;
        }
        return true;
    }
    c.close();
    return false;
}
static void print_usage() {
    printf(
        "filexfer —— 大文件点对点传输（Tailscale / 局域网 / IPv6）\n"
        "\n"
        "服务端（在你自己的电脑上运行，把文件分享给朋友）：\n"
        "  filexfer.exe serve --dir <目录> [--dir ...] [--file <文件> ...] [--port 7801]\n"
        "\n"
        "  例：filexfer.exe serve --dir D:\\Games\n"
        "      filexfer.exe serve --file E:\\影片.mp4 --file E:\\截图.png\n"
        "      filexfer.exe serve --dir D:\\Games --file E:\\影片.mp4\n"
        "\n"
        "客户端（在朋友的电脑上运行，用来下载）：\n"
        "  filexfer.exe list --host <你的Tailscale IP> [--port 7801]\n"
        "  filexfer.exe pull --host <IP> [--port 7801] --all [--out <保存目录>] [--verify]\n"
        "  filexfer.exe pull --host <IP> [--port 7801] --file <相对路径> [--out <目录>] [--verify]\n"
        "\n"
        "说明：\n"
        "  --all      下载全部文件（会重建子目录结构）\n"
        "  --verify   传输完成后用 SHA-256 校验\n"
        "  断点续传   中断后重新执行同一条命令即可\n");
}

static int cmd_list(const std::string& host, int port) {
    Conn c;
    c.s = connect_to(host, port);
    if (c.s == INVALID_SOCKET) {
        fprintf(stderr, "错误：无法连接到 %s:%d\n", host.c_str(), port);
        return 1;
    }
    if (!do_handshake(c)) {
        fprintf(stderr, "错误：握手失败\n");
        return 1;
    }
    std::vector<Entry> files;
    if (!fetch_list(c, files)) {
        fprintf(stderr, "错误：获取文件列表失败\n");
        return 1;
    }
    c.writeLine("QUIT");

    u64 total = 0;
    printf("%-12s  %s\n", "大小", "文件");
    printf("--------------------------------------------\n");
    for (const auto& e : files) {
        printf("%-12s  %s\n", human_size(e.size).c_str(), e.rel.c_str());
        total += e.size;
    }
    printf("--------------------------------------------\n");
    printf("共 %zu 个文件，合计 %s\n", files.size(), human_size(total).c_str());
    return 0;
}

static int cmd_pull(const std::string& host, int port, const std::string& only_file,
                    const fs::path& outdir, bool all, bool verify) {
    Conn c;
    c.s = connect_to(host, port);
    if (c.s == INVALID_SOCKET) {
        fprintf(stderr, "错误：无法连接到 %s:%d\n", host.c_str(), port);
        return 1;
    }
    if (!do_handshake(c)) {
        fprintf(stderr, "错误：握手失败\n");
        return 1;
    }
    std::vector<Entry> files;
    if (!fetch_list(c, files)) {
        fprintf(stderr, "错误：获取文件列表失败\n");
        return 1;
    }

    std::vector<Entry> todo;
    if (all) {
        todo = files;
    } else {
        for (const auto& e : files) if (e.rel == only_file) todo.push_back(e);
        if (todo.empty()) {
            fprintf(stderr, "错误：服务端没有文件 %s\n", only_file.c_str());
            return 1;
        }
    }

    if (!fx_mkdirs(outdir)) {
        fprintf(stderr, "错误：无法创建保存目录 %s\n", w_to_u8(outdir.wstring()).c_str());
        if (process_is_low_integrity())
            fprintf(stderr, "提示：当前进程运行在低完整性(Low)沙箱中，"
                            "Windows 不允许它写入普通目录；请直接双击运行或换一个可写目录。\n");
        return 1;
    }

    printf("目标目录：%s\n", w_to_u8(fs::absolute(outdir).wstring()).c_str());
    printf("待传输 %zu 个文件\n\n", todo.size());

    size_t okcnt = 0, failcnt = 0;
    for (size_t i = 0; i < todo.size(); ++i) {
        printf("[%zu/%zu] %s\n", i + 1, todo.size(), todo[i].rel.c_str());
        if (pull_one(host, port, c, todo[i], outdir, verify)) ++okcnt;
        else ++failcnt;
        printf("\n");
    }

    c.writeLine("QUIT");
    printf("完成：成功 %zu，失败 %zu\n", okcnt, failcnt);
    return failcnt == 0 ? 0 : 2;
}

// ============================================================
//  main
// ============================================================
int main(int argc0, char** argv0) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    // Windows 传给 main 的是 ANSI 参数，中文路径会乱码。
    // 用宽字符命令行重新解析，再统一转 UTF-8。
    std::vector<std::string> argStore;
    {
        int wargc = 0;
        LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
        if (wargv) {
            for (int i = 0; i < wargc; ++i) argStore.push_back(w_to_u8(wargv[i]));
            LocalFree(wargv);
        } else {
            for (int i = 0; i < argc0; ++i) argStore.push_back(argv0[i]);
        }
    }
    std::vector<char*> argPtrs;
    for (auto& s : argStore) argPtrs.push_back(const_cast<char*>(s.c_str()));
    char** argv = argPtrs.data();
    int argc = (int)argPtrs.size();

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "错误：WSAStartup 失败\n");
        return 1;
    }

    int rc = 0;

    if (argc < 2) {
        print_usage();
        WSACleanup();
        return 1;
    }

    std::string mode = argv[1];

    auto get_opt = [&](const char* name, std::string& val) -> bool {
        for (int i = 2; i + 1 < argc; ++i) {
            if (strcmp(argv[i], name) == 0) { val = argv[i + 1]; return true; }
        }
        return false;
    };

    try {
        if (mode == "serve") {
            std::vector<ShareItem> items;
            for (int i = 2; i + 1 < argc; ++i) {
                if (strcmp(argv[i], "--dir") == 0)
                    items.push_back(ShareItem{ u8_to_path(argv[i + 1]), true });
                else if (strcmp(argv[i], "--file") == 0)
                    items.push_back(ShareItem{ u8_to_path(argv[i + 1]), false });
            }
            if (items.empty()) {
                fprintf(stderr, "错误：serve 至少需要一个 --dir <目录> 或 --file <文件>\n");
                print_usage();
                WSACleanup();
                return 1;
            }
            std::string portstr;
            int port = kDefaultPort;
            if (get_opt("--port", portstr) && !parse_port_arg(portstr, port)) {
                fprintf(stderr, "错误：--port 必须是 1-65535 之间的数字\n");
                WSACleanup();
                return 1;
            }
            rc = cmd_serve(items, port);

        } else if (mode == "list") {
            std::string host, portstr;
            if (!get_opt("--host", host)) {
                fprintf(stderr, "错误：list 需要 --host <IP>\n");
                WSACleanup();
                return 1;
            }
            int port = kDefaultPort;
            if (get_opt("--port", portstr) && !parse_port_arg(portstr, port)) {
                fprintf(stderr, "错误：--port 必须是 1-65535 之间的数字\n");
                WSACleanup();
                return 1;
            }
            rc = cmd_list(host, port);

        } else if (mode == "pull") {
            std::string host, portstr, file, out;
            if (!get_opt("--host", host)) {
                fprintf(stderr, "错误：pull 需要 --host <IP>\n");
                WSACleanup();
                return 1;
            }
            int port = kDefaultPort;
            if (get_opt("--port", portstr) && !parse_port_arg(portstr, port)) {
                fprintf(stderr, "错误：--port 必须是 1-65535 之间的数字\n");
                WSACleanup();
                return 1;
            }

            bool all = false, verify = false;
            for (int i = 2; i < argc; ++i) {
                if (strcmp(argv[i], "--all") == 0) all = true;
                if (strcmp(argv[i], "--verify") == 0) verify = true;
            }

            if (!all && !get_opt("--file", file)) {
                fprintf(stderr, "错误：pull 需要 --all 或 --file <相对路径>\n");
                WSACleanup();
                return 1;
            }
            if (!get_opt("--out", out)) out = ".";
            rc = cmd_pull(host, port, file, u8_to_path(out), all, verify);

        } else {
            print_usage();
            rc = 1;
        }
    } catch (const std::exception& e) {
        fprintf(stderr, "异常：%s\n", e.what());
        rc = 1;
    }

    WSACleanup();
    return rc;
}
