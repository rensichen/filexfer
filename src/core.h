// ============================================================
//  core.h —— filexfer 共用核心
//  网络连接、协议、编码、哈希、路径安全
//  （filexfer.cpp 命令行版与 gui.cpp 图形版共用）
// ============================================================
#pragma once

#define _WIN32_WINNT 0x0601
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <set>
#include <functional>
#include <atomic>

namespace fs = std::filesystem;
typedef unsigned long long u64;

static const int    kDefaultPort = 7801;
static const size_t kIoBufSize   = 1024 * 1024;
static const size_t kSockBufSize = 64 * 1024;

// ---------------- socket 超时 ----------------
// 没有超时的话，一个只连不发的对端就能把线程永远挂住。
inline bool set_io_timeout(SOCKET s, DWORD ms) {
    DWORD t = ms;
    if (setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof(t)) != 0) return false;
    if (setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, sizeof(t)) != 0) return false;
    return true;
}

// ---------------- SHA-256 ----------------
struct SHA256 {
    uint32_t s[8];
    uint64_t bits;
    uint8_t  buf[64];
    size_t   blen;
    static const uint32_t K[64];

    static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void init() {
        static const uint32_t iv[8] = {
            0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
            0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u };
        memcpy(s, iv, sizeof(iv));
        bits = 0; blen = 0;
    }
    void block(const uint8_t* p) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) |
                   ((uint32_t)p[i*4+2] << 8) | (uint32_t)p[i*4+3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = ror(w[i-15],7) ^ ror(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = ror(w[i-2],17) ^ ror(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=s[0],b=s[1],c=s[2],d=s[3],e=s[4],f=s[5],g=s[6],h=s[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = ror(e,6)^ror(e,11)^ror(e,25);
            uint32_t ch = (e&f)^((~e)&g);
            uint32_t t1 = h + S1 + ch + K[i] + w[i];
            uint32_t S0 = ror(a,2)^ror(a,13)^ror(a,22);
            uint32_t maj = (a&b)^(a&c)^(b&c);
            uint32_t t2 = S0 + maj;
            h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        s[0]+=a;s[1]+=b;s[2]+=c;s[3]+=d;s[4]+=e;s[5]+=f;s[6]+=g;s[7]+=h;
    }
    void update(const uint8_t* p, size_t n) {
        bits += (uint64_t)n * 8;
        if (blen) {
            size_t take = (std::min)(n, 64 - blen);
            memcpy(buf + blen, p, take);
            blen += take; p += take; n -= take;
            if (blen == 64) { block(buf); blen = 0; }
        }
        while (n >= 64) { block(p); p += 64; n -= 64; }
        if (n) { memcpy(buf, p, n); blen = n; }
    }
    void finish(uint8_t out[32]) {
        uint64_t bitlen = bits;
        buf[blen++] = 0x80;
        if (blen > 56) { memset(buf + blen, 0, 64 - blen); block(buf); blen = 0; }
        memset(buf + blen, 0, 56 - blen);
        for (int i = 0; i < 8; ++i) buf[56+i] = (uint8_t)(bitlen >> (56 - i*8));
        block(buf);
        for (int i = 0; i < 8; ++i) {
            out[i*4+0] = (uint8_t)(s[i] >> 24);
            out[i*4+1] = (uint8_t)(s[i] >> 16);
            out[i*4+2] = (uint8_t)(s[i] >> 8);
            out[i*4+3] = (uint8_t)(s[i]);
        }
    }
};
inline const uint32_t SHA256::K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u };

// ---------------- 小工具 ----------------
inline std::string hex32(const uint8_t d[32]) {
    static const char* H = "0123456789abcdef";
    std::string r; r.reserve(64);
    for (int i = 0; i < 32; ++i) { r += H[d[i] >> 4]; r += H[d[i] & 15]; }
    return r;
}
inline std::string human_size(u64 n) {
    static const char* u[] = { "B", "KB", "MB", "GB", "TB" };
    double v = (double)n; int i = 0;
    while (v >= 1024.0 && i < 4) { v /= 1024.0; ++i; }
    char b[64];
    if (i == 0) snprintf(b, sizeof(b), "%llu %s", n, u[i]);
    else        snprintf(b, sizeof(b), "%.2f %s", v, u[i]);
    return b;
}

// ---------------- CRC-32锛堟祻瑙堝櫒 ZIP 鎵撳寘涓嬭浇鐢級 ----------------
inline const uint32_t* crc32_table() {
    static uint32_t table[256];
    static bool inited = []() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        return true;
    }();
    (void)inited;
    return table;
}
inline uint32_t crc32_bytes(uint32_t crc, const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    const uint32_t* t = crc32_table();
    for (size_t i = 0; i < n; ++i) crc = t[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
inline std::wstring u8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
inline std::string w_to_u8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
inline std::string path_to_u8(const fs::path& p) { return w_to_u8(p.generic_wstring()); }
inline fs::path u8_to_path(const std::string& s) { return fs::path(u8_to_w(s)); }

// ---------------- 长路径 / 文件系统辅助 ----------------
// Windows 的 260 字符限制：绝对路径超过约 240 字符时加 \\?\ 前缀，
// 让 CreateFileW / MoveFileExW / DeleteFileW 等 API 绕过长度限制。
inline std::wstring win_long_path(const std::wstring& p) {
    if (p.size() < 240) return p;
    if (p.compare(0, 4, L"\\\\?\\") == 0) return p;
    // \\?\ 命名空间绕过 MAX_PATH，但只认反斜杠：正斜杠不会被规范化，
    // 混合分隔符（如 C:\a/b/c）会直接 CreateFile 失败，必须先把 / 转成 \。
    std::wstring q = p;
    for (auto& c : q) if (c == L'/') c = L'\\';
    if (q.compare(0, 2, L"\\\\") == 0) return L"\\\\?\\UNC\\" + q.substr(2);
    if (q.size() >= 2 && q[1] == L':') return L"\\\\?\\" + q;
    return p;
}
inline fs::path win_long_fs(const fs::path& p) { return fs::path(win_long_path(p.wstring())); }

// 当前进程是否运行在低完整性(Low IL)沙箱中。
// 这种进程受 Windows 的“禁止向上写”限制，通常无法写入 Downloads/桌面等普通目录。
inline bool process_is_low_integrity() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD need = 0;
    GetTokenInformation(tok, TokenIntegrityLevel, nullptr, 0, &need);
    bool low = false;
    if (need) {
        std::vector<unsigned char> buf(need);
        if (GetTokenInformation(tok, TokenIntegrityLevel, buf.data(), need, &need)) {
            auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
            if (label->Label.Sid) {
                DWORD cnt = *GetSidSubAuthorityCount(label->Label.Sid);
                if (cnt > 0) {
                    DWORD* rid = GetSidSubAuthority(label->Label.Sid, cnt - 1);
                    if (rid && *rid < SECURITY_MANDATORY_MEDIUM_RID) low = true;
                }
            }
        }
    }
    CloseHandle(tok);
    return low;
}
inline FILE* fx_fopen(const fs::path& p, const wchar_t* mode) {
    return _wfopen(win_long_path(p.wstring()).c_str(), mode);
}
inline DWORD fx_attrs(const fs::path& p) {
    return GetFileAttributesW(win_long_path(p.wstring()).c_str());
}
inline bool fx_exists(const fs::path& p) { return fx_attrs(p) != INVALID_FILE_ATTRIBUTES; }
inline bool fx_is_dir(const fs::path& p) {
    DWORD a = fx_attrs(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
inline bool fx_is_regular(const fs::path& p) {
    DWORD a = fx_attrs(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
inline bool fx_size(const fs::path& p, u64& out) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(win_long_path(p.wstring()).c_str(), GetFileExInfoStandard, &d)) return false;
    out = ((u64)d.nFileSizeHigh << 32) | (u64)d.nFileSizeLow;
    return true;
}
inline bool fx_remove(const fs::path& p) {
    DWORD a = fx_attrs(p);
    if (a == INVALID_FILE_ATTRIBUTES) return true;
    std::wstring lp = win_long_path(p.wstring());
    if (a & FILE_ATTRIBUTE_DIRECTORY) return RemoveDirectoryW(lp.c_str()) != 0;
    return DeleteFileW(lp.c_str()) != 0;
}
// 只对绝对盘符路径做长路径递归创建；相对路径/UNC 交给 std::filesystem
inline bool fx_mkdirs(const fs::path& p) {
    std::wstring w = p.wstring();
    if (w.size() < 2 || w[1] != L':') {
        std::error_code ec;
        fs::create_directories(p, ec);
        return fs::is_directory(p, ec);
    }
    std::wstring rel = w.substr(2);
    size_t pos = 0;
    while ((pos = rel.find(L'\\', pos)) != std::wstring::npos) {
        std::wstring sub = w.substr(0, 2 + pos);
        if (sub.size() > 3) CreateDirectoryW(win_long_path(sub).c_str(), nullptr);
        ++pos;
    }
    CreateDirectoryW(win_long_path(w).c_str(), nullptr);
    return fx_is_dir(p);
}
inline bool fx_rename(const fs::path& from, const fs::path& to, std::error_code& ec) {
    std::wstring f = win_long_path(from.wstring());
    std::wstring t = win_long_path(to.wstring());
    if (MoveFileExW(f.c_str(), t.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        ec.clear();
        return true;
    }
    ec = std::error_code((int)GetLastError(), std::system_category());
    return false;
}

inline std::string pct_encode(const std::string& s) {
    static const char* H = "0123456789ABCDEF";
    std::string r; r.reserve(s.size() + 8);
    for (unsigned char c : s) {
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                    c == '.' || c == '~' || c == '/';
        if (keep) r += (char)c;
        else { r += '%'; r += H[c >> 4]; r += H[c & 15]; }
    }
    return r;
}
inline int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline std::string pct_decode(const std::string& s) {
    std::string r; r.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int a = hexval(s[i+1]), b = hexval(s[i+2]);
            if (a >= 0 && b >= 0) { r += (char)(a*16 + b); i += 2; continue; }
        }
        r += s[i];
    }
    return r;
}
inline std::vector<std::string> split_sp(const std::string& line) {
    std::vector<std::string> out; size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t') ++j;
        if (j > i) out.push_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}
inline bool parse_u64(const std::string& s, u64& out) {
    if (s.empty() || s.size() > 20) return false;
    u64 v = 0;
    const u64 limit = 18446744073709551615ull;   // UINT64_MAX
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        u64 d = (u64)(c - '0');
        if (v > (limit - d) / 10) return false;  // 溢出
        v = v * 10 + d;
    }
    out = v; return true;
}

// ---------------- 带缓冲的 TCP 连接 ----------------
class Conn {
public:
    SOCKET s = INVALID_SOCKET;
    std::vector<char> rbuf;
    size_t rpos = 0, rlen = 0;

    Conn() : rbuf(kSockBufSize) {}
    ~Conn() { close(); }
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    void close() { if (s != INVALID_SOCKET) { closesocket(s); s = INVALID_SOCKET; } }

    bool fill() {
        if (rpos < rlen) return true;
        int n = recv(s, rbuf.data(), (int)rbuf.size(), 0);
        if (n <= 0) return false;
        rpos = 0; rlen = (size_t)n; return true;
    }
    bool readLine(std::string& line) {
        line.clear();
        for (;;) {
            if (!fill()) return false;
            while (rpos < rlen) {
                char c = rbuf[rpos++];
                if (c == '\n') {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    return true;
                }
                line += c;
                if (line.size() > 4 * 1024 * 1024) return false;
            }
        }
    }
    bool readExact(char* dst, size_t len) {
        while (len > 0) {
            if (!fill()) return false;
            size_t avail = rlen - rpos;
            size_t take = (std::min)(avail, len);
            memcpy(dst, rbuf.data() + rpos, take);
            rpos += take; dst += take; len -= take;
        }
        return true;
    }
    bool writeAll(const char* d, size_t n) {
        while (n > 0) {
            int chunk = (int)(std::min)(n, (size_t)1024 * 1024);
            int w = send(s, d, chunk, 0);
            if (w <= 0) return false;
            d += w; n -= (size_t)w;
        }
        return true;
    }
    bool writeLine(const std::string& l) { std::string t = l; t += "\r\n"; return writeAll(t.data(), t.size()); }
};

// ---------------- 路径安全 ----------------
inline bool safe_join(const fs::path& root, const std::string& rel_utf8, fs::path& out) {
    fs::path rel = u8_to_path(rel_utf8);
    if (rel.empty() || rel.is_absolute()) return false;
    if (rel.has_root_name() || rel.has_root_directory()) return false;
    fs::path clean;
    for (const auto& part : rel) {
        std::wstring seg = part.wstring();
        if (seg == L".." || seg == L".") return false;
        if (seg.find(L':') != std::wstring::npos) return false;
        clean /= part;
    }
    if (clean.empty()) return false;
    out = root / clean;

    std::error_code ec;
    fs::path r = fs::weakly_canonical(root, ec); if (ec) r = root;
    fs::path c = fs::weakly_canonical(out, ec);  if (ec) c = out;
    std::wstring rs = r.wstring(), cs = c.wstring();
    if (cs.size() < rs.size()) return false;
    if (_wcsicmp(cs.substr(0, rs.size()).c_str(), rs.c_str()) != 0) return false;
    return true;
}

// ---------------- 哈希 ----------------
inline bool sha256_file(const fs::path& p, std::string& hex) {
    FILE* f = fx_fopen(p, L"rb");
    if (!f) return false;
    SHA256 h; h.init();
    std::vector<uint8_t> buf(kIoBufSize);
    size_t n;
    while ((n = fread(buf.data(), 1, buf.size(), f)) > 0) h.update(buf.data(), n);
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) return false;
    uint8_t d[32]; h.finish(d); hex = hex32(d);
    return true;
}

// ---------------- 文件条目 / 扫描 ----------------
struct Entry { std::string rel; u64 size; };

struct ScanStats {
    size_t files = 0;            // 文件数
    u64    bytes = 0;            // 总字节
    size_t skipped = 0;          // 读不到属性 / 超深 / 路径对不上
    size_t reparse = 0;          // 跳过的 junction / 符号链接
    bool   truncated = false;    // 超过上限提前结束
};

// Win8 才有的 FIND_FIRST_EX_LARGE_FETCH 在老工具链头文件里可能没定义
#ifndef FIND_FIRST_EX_LARGE_FETCH
#define FIND_FIRST_EX_LARGE_FETCH 2
#endif

inline std::wstring scan_dir_child(const std::wstring& d, const std::wstring& n) {
    if (d.size() >= 3 && d.back() == L':') return d + L"\\" + n;   // 盘根 "\\?\C:"
    if (!d.empty() && d.back() != L'\\' && d.back() != L'/') return d + L"\\" + n;
    return d + n;
}

// 内部递归：用 FindFirstFileExW 一次枚举就拿到"属性 + 大小 + 名字"，
// 不再像 std::filesystem 那样逐文件 GetFileAttributesExW + fs::relative（会做规范化、可能因权限失败漏文件）。
inline void scan_walk_impl(const std::wstring& fullDir, const std::wstring& relDir, int depth,
                           std::vector<Entry>& out, u64& bytes, bool& truncated,
                           size_t& skipped, size_t& reparse,
                           const std::atomic<bool>* cancel,
                           const std::function<void(size_t, u64)>& progress) {
    if (depth > 64) { ++skipped; return; }

    WIN32_FIND_DATAW fd;
    std::wstring pat = scan_dir_child(fullDir, L"*");
    HANDLE h = FindFirstFileExW(pat.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER || err == ERROR_CALL_NOT_IMPLEMENTED || err == ERROR_NOT_SUPPORTED)
            h = FindFirstFileW(pat.c_str(), &fd);   // FAT / 网络盘等回退
    }
    if (h == INVALID_HANDLE_VALUE) { ++skipped; return; }

    do {
        const wchar_t* n = fd.cFileName;
        if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
        if (cancel && cancel->load(std::memory_order_relaxed)) break;

        bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        std::wstring childFull = scan_dir_child(fullDir, n);
        std::wstring childRel = relDir.empty() ? std::wstring(n) : scan_dir_child(relDir, n);

        if (isDir) {
            if (isReparse) { ++reparse; continue; }   // junction / symlink：不跟，避免目录环
            scan_walk_impl(childFull, childRel, depth + 1, out, bytes, truncated,
                           skipped, reparse, cancel, progress);
            if (truncated) break;
        } else {
            if (isReparse) { ++reparse; continue; }
            Entry e;
            e.rel = w_to_u8(fs::path(childRel).generic_wstring());
            e.size = ((u64)fd.nFileSizeHigh << 32) | (u64)fd.nFileSizeLow;
            bytes += e.size;
            out.push_back(e);
            if (out.size() >= 4000000) { truncated = true; break; }
            if ((out.size() & 0x3FF) == 0 && progress) progress(out.size(), bytes);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// 递归扫描目录。cancel 非空时每个条目检查一次；
// progress 每 1024 个文件回调一次 (files, bytes)。
inline void scan_dir(const fs::path& root, std::vector<Entry>& out,
                     const std::atomic<bool>* cancel = nullptr,
                     const std::function<void(size_t, u64)>& progress = {},
                     ScanStats* stats = nullptr) {
    out.clear();

    std::wstring full = root.wstring();
    if (full.size() >= 2 && full[1] == L':') {
        if (full.compare(0, 4, L"\\\\?\\") != 0) full = L"\\\\?\\" + full;
    } else if (full.compare(0, 2, L"\\\\") == 0) {
        if (full.compare(0, 8, L"\\\\?\\UNC\\") != 0) full = L"\\\\?\\UNC\\" + full.substr(2);
    }
    while (full.size() > 3 && (full.back() == L'\\' || full.back() == L'/')) full.pop_back();

    size_t skipped = 0, reparse = 0;
    u64 bytes = 0;
    bool truncated = false;
    scan_walk_impl(full, L"", 0, out, bytes, truncated, skipped, reparse, cancel, progress);

    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.rel < b.rel; });

    if (stats) {
        stats->files = out.size();
        stats->bytes = bytes;
        stats->skipped = skipped;
        stats->reparse = reparse;
        stats->truncated = truncated;
    }
    if (progress) progress(out.size(), bytes);
}

// ---------------- 客户端连接 ----------------
inline SOCKET connect_to(const std::string& host, int port, int timeout_ms = 8000) {
    addrinfo hints; memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    char portstr[16]; snprintf(portstr, sizeof(portstr), "%d", port);
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), portstr, &hints, &res) != 0) return INVALID_SOCKET;
    SOCKET s = INVALID_SOCKET;
    for (addrinfo* p = res; p; p = p->ai_next) {
        s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        int r = connect(s, p->ai_addr, (int)p->ai_addrlen);
        if (r != 0) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK) { closesocket(s); s = INVALID_SOCKET; continue; }
            fd_set wr, ex;
            FD_ZERO(&wr); FD_ZERO(&ex);
            FD_SET(s, &wr); FD_SET(s, &ex);
            timeval tv;
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            int n = select(0, nullptr, &wr, &ex, &tv);
            if (n <= 0) { closesocket(s); s = INVALID_SOCKET; continue; }
            int soerr = 0; int len = (int)sizeof(soerr);
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&soerr, &len);
            if (soerr != 0) { closesocket(s); s = INVALID_SOCKET; continue; }
        }
        u_long bl = 0;
        ioctlsocket(s, FIONBIO, &bl);
        set_io_timeout(s, 120000);
        break;
    }
    freeaddrinfo(res);
    return s;
}
inline bool do_handshake(Conn& c) {
    if (!c.writeLine("HELLO 1")) return false;
    std::string line;
    if (!c.readLine(line)) return false;
    return line == "OK 1";
}
inline bool fetch_list(Conn& c, std::vector<Entry>& out) {
    out.clear();
    if (!c.writeLine("LIST")) return false;
    std::string line;
    if (!c.readLine(line)) return false;
    auto t = split_sp(line);
    if (t.size() != 2 || t[0] != "FILES") return false;
    u64 n = 0; if (!parse_u64(t[1], n)) return false;
    for (u64 i = 0; i < n; ++i) {
        if (!c.readLine(line)) return false;
        auto p = split_sp(line);
        if (p.size() != 2) return false;
        Entry e; if (!parse_u64(p[0], e.size)) return false;
        e.rel = pct_decode(p[1]);
        out.push_back(e);
    }
    if (!c.readLine(line)) return false;
    return line == "END";
}
inline bool fetch_hash(Conn& c, const std::string& rel, std::string& hex) {
    if (!c.writeLine("HASH " + pct_encode(rel))) return false;
    std::string line;
    if (!c.readLine(line)) return false;
    auto t = split_sp(line);
    if (t.size() != 2 || t[0] != "OK") return false;
    hex = t[1];
    return true;
}

// ---------------- 枚举本机地址（局域网 / Tailscale / IPv6）----------------
// 旧的 gethostname+getaddrinfo 方案在装了 VMware / VirtualBox / Hyper-V /
// WSL / Clash 这类虚拟网卡时经常返回错误地址，这里改用
// GetAdaptersAddresses 按网卡枚举，再按用途分类。
enum AddrKind {
    AK_NONE      = 0,
    AK_TAILSCALE = 1,   // 100.64.0.0/10（Tailscale 等内网穿透）
    AK_LAN4      = 2,   // 私有 IPv4：10/8、172.16/12、192.168/16
    AK_IPV6      = 3,   // 公网 IPv6：2000::/3
    AK_PUBLIC4   = 4    // 其它 IPv4
};

struct NetAddr {
    std::string ip;
    int         kind;
    std::string ifdesc;   // 网卡描述，便于排查
};

inline bool parse_ipv4_u32(const std::string& s, unsigned& out) {
    in_addr a;
    if (inet_pton(AF_INET, s.c_str(), &a) != 1) return false;
    out = ntohl(a.s_addr);
    return true;
}

// Tailscale / CGNAT 地址段 100.64.0.0/10
inline bool is_tailscale_ip(const std::string& ip) {
    unsigned v = 0;
    if (!parse_ipv4_u32(ip, v)) return false;
    unsigned a = (v >> 24) & 0xFF, b = (v >> 16) & 0xFF;
    return a == 100 && b >= 64 && b <= 127;
}

inline bool is_private_ipv4(unsigned v) {
    unsigned a = (v >> 24) & 0xFF, b = (v >> 16) & 0xFF;
    if (a == 10) return true;
    if (a == 172 && b >= 16 && b <= 31) return true;
    if (a == 192 && b == 168) return true;
    return false;
}

// 虚拟 / 隧道网卡：这些网卡上的地址对方通常连不上，直接排除
inline bool is_virtual_adapter(const std::string& desc) {
    static const char* kws[] = {
        "vmware", "virtualbox", "hyper-v", "vethernet", "wsl", "loopback",
        "npcap", "tap-windows", "bluetooth", "zerotier", "wireguard",
        "openvpn", "pdanet", "virtual wifi", "wi-fi direct", "kernel debug",
        "docker", "clash", "mihomo", "v2ray",
        // 隧道网卡：地址是伪造/映射出来的，对方连不上，必须排除
        "teredo", "isatap", "6to4", "6rd", "tunnel adapter"
    };
    std::string d = desc;
    for (auto& c : d) c = (char)tolower((unsigned char)c);
    for (auto kw : kws) if (d.find(kw) != std::string::npos) return true;
    return false;
}

inline bool has_addr(const std::vector<NetAddr>& v, const std::string& ip) {
    for (const auto& a : v) if (a.ip == ip) return true;
    return false;
}

// 枚举本机可用地址，按 AK_TAILSCALE → AK_LAN4 → AK_IPV6 → AK_PUBLIC4 排序
inline std::vector<NetAddr> local_addresses() {
    std::vector<NetAddr> out;
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG sz = 16 * 1024;
    std::vector<char> buf(sz);
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                    (IP_ADAPTER_ADDRESSES*)buf.data(), &sz);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buf.resize(sz);
        rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                  (IP_ADAPTER_ADDRESSES*)buf.data(), &sz);
    }
    if (rc != NO_ERROR) return out;

    for (IP_ADAPTER_ADDRESSES* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        std::string desc = a->Description ? w_to_u8(a->Description) : std::string();
        bool virt = is_virtual_adapter(desc);

        for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) {
            sockaddr* sa = u->Address.lpSockaddr;
            if (!sa) continue;
            char ipbuf[INET6_ADDRSTRLEN] = {0};

            if (sa->sa_family == AF_INET) {
                sockaddr_in* s4 = (sockaddr_in*)sa;
                if (!inet_ntop(AF_INET, &s4->sin_addr, ipbuf, sizeof(ipbuf))) continue;
                std::string ip(ipbuf);
                unsigned v = 0;
                if (!parse_ipv4_u32(ip, v)) continue;
                unsigned a1 = (v >> 24) & 0xFF, b1 = (v >> 16) & 0xFF;
                if (a1 == 127 || v == 0) continue;             // 回环 / 无效
                if (a1 == 169 && b1 == 254) continue;          // 链路本地
                NetAddr na; na.ip = ip; na.ifdesc = desc;
                if (is_tailscale_ip(ip)) {
                    na.kind = AK_TAILSCALE;                    // Tailscale 网卡也要保留
                } else if (virt) {
                    continue;                                  // 虚拟网卡的地址不可用
                } else if (is_private_ipv4(v)) {
                    na.kind = AK_LAN4;
                } else {
                    na.kind = AK_PUBLIC4;
                }
                if (!has_addr(out, ip)) out.push_back(na);

            } else if (sa->sa_family == AF_INET6) {
                sockaddr_in6* s6 = (sockaddr_in6*)sa;
                if (IN6_IS_ADDR_LOOPBACK(&s6->sin6_addr)) continue;
                if (IN6_IS_ADDR_LINKLOCAL(&s6->sin6_addr)) continue;
                if (s6->sin6_scope_id != 0) continue;
                if (virt) continue;
                if (!inet_ntop(AF_INET6, &s6->sin6_addr, ipbuf, sizeof(ipbuf))) continue;
                const unsigned char* p6 = (const unsigned char*)&s6->sin6_addr;
                if ((p6[0] & 0xE0) != 0x20) continue;          // 只留 2000::/3 全球单播
                // 2000::/3 里还混着几种"看着像公网、实际连不上"的地址：
                if (p6[0] == 0x20 && p6[1] == 0x01 && p6[2] == 0x00 && p6[3] == 0x00)
                    continue;                                  // Teredo 2001:0::/32
                if (p6[0] == 0x20 && p6[1] == 0x02)
                    continue;                                  // 6to4 2002::/16
                if (p6[0] == 0x20 && p6[1] == 0x01 && p6[2] == 0x0D && p6[3] == 0xB8)
                    continue;                                  // 文档示例 2001:db8::/32
                NetAddr na; na.ip = ipbuf; na.kind = AK_IPV6; na.ifdesc = desc;
                if (!has_addr(out, ipbuf)) out.push_back(na);
            }
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const NetAddr& x, const NetAddr& y) { return x.kind < y.kind; });
    return out;
}

inline std::vector<std::string> local_ipv4s() {
    std::vector<std::string> out;
    for (const auto& a : local_addresses()) if (a.kind != AK_IPV6) out.push_back(a.ip);
    return out;
}

inline std::string find_global_ipv6() {
    for (const auto& a : local_addresses()) if (a.kind == AK_IPV6) return a.ip;
    return "";
}

// ============================================================
//  分享集合：可以同时分享若干文件夹和若干单独文件
// ============================================================
struct ShareItem {
    fs::path path;
    bool isDir;
};

struct ShareFile {
    std::string rel;   // 客户端看到的相对路径
    fs::path src;      // 实际磁盘路径
    u64 size;
};

// 生成不冲突的相对路径：第二个 readme.txt 变成 readme (2).txt
inline std::string unique_rel(const std::string& rel, std::set<std::string>& used) {
    if (!used.count(rel)) return rel;
    size_t slash = rel.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "" : rel.substr(0, slash + 1);
    std::string name = (slash == std::string::npos) ? rel : rel.substr(slash + 1);
    std::string base = name, ext;
    size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
        base = name.substr(0, dot);
        ext = name.substr(dot);
    }
    for (int n = 2;; ++n) {
        std::string cand = dir + base + " (" + std::to_string(n) + ")" + ext;
        if (!used.count(cand)) return cand;
    }
}

// 把分享项展开成"可下载文件索引"。同名冲突（目录/单文件都算）自动改名。
// cancel / progress / stats 会透传给 scan_dir，供 GUI 在后台线程扫描时显示进度。
inline void build_share_index(const std::vector<ShareItem>& items,
                              std::vector<ShareFile>& out,
                              const std::atomic<bool>* cancel = nullptr,
                              const std::function<void(size_t, u64)>& progress = {},
                              ScanStats* total = nullptr) {
    out.clear();
    std::set<std::string> used;

    ScanStats agg;
    u64 bytes = 0;

    for (const auto& it : items) {
        if (cancel && cancel->load(std::memory_order_relaxed)) break;
        if (it.isDir) {
            if (!fx_is_dir(it.path)) continue;
            std::vector<Entry> files;
            size_t base = out.size();
            u64 baseBytes = bytes;
            ScanStats st;
            scan_dir(it.path, files, cancel,
                     [&](size_t n, u64 b) { if (progress) progress(base + n, baseBytes + b); },
                     &st);
            bytes += st.bytes;
            for (const auto& e : files) {
                std::string rel = unique_rel(e.rel, used);
                used.insert(rel);
                ShareFile sf;
                sf.rel = rel;
                sf.src = it.path / u8_to_path(e.rel);
                sf.size = e.size;
                out.push_back(sf);
            }
            agg.skipped += st.skipped;
            agg.reparse += st.reparse;
            agg.truncated = agg.truncated || st.truncated;
        } else {
            if (!fx_is_regular(it.path)) continue;
            std::string name = path_to_u8(it.path.filename());
            std::string rel = unique_rel(name, used);
            used.insert(rel);
            ShareFile sf;
            sf.rel = rel;
            sf.src = it.path;
            u64 sz = 0;
            fx_size(it.path, sz);
            sf.size = sz;
            bytes += sz;
            out.push_back(sf);
        }
    }

    std::sort(out.begin(), out.end(),
              [](const ShareFile& a, const ShareFile& b) { return a.rel < b.rel; });

    if (total) {
        total->files = out.size();
        total->bytes = bytes;
        total->skipped = agg.skipped;
        total->reparse = agg.reparse;
        total->truncated = agg.truncated;
    }
}

inline const ShareFile* find_share_file(const std::vector<ShareFile>& idx,
                                        const std::string& rel) {
    for (const auto& f : idx) if (f.rel == rel) return &f;
    return nullptr;
}

// ============================================================
//  轻量配置：优先 %APPDATA%\filexfer\config.ini，
//  不可写时退回 exe 同目录（便携模式）
// ============================================================
inline std::wstring exe_dir() {
    wchar_t buf[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    size_t s = p.find_last_of(L"\\/");
    return (s == std::wstring::npos) ? p : p.substr(0, s);
}

inline bool can_write_dir(const std::wstring& dir) {
    std::wstring probe = dir + L"\\.fxwrite";
    FILE* f = _wfopen(probe.c_str(), L"wb");
    if (!f) return false;
    fclose(f);
    _wremove(probe.c_str());
    return true;
}

inline std::wstring app_config_path() {
    wchar_t buf[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH) > 0) {
        std::wstring dir = std::wstring(buf) + L"\\filexfer";
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (can_write_dir(dir)) return dir + L"\\config.ini";
    }
    return exe_dir() + L"\\filexfer-config.ini";
}

inline std::vector<std::string> read_text_lines(const std::wstring& path) {
    std::vector<std::string> out;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return out;
    std::string data;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
    fclose(f);
    // 记事本保存会带 UTF-8 BOM，跳过它
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF)
        data.erase(0, 3);
    size_t i = 0;
    while (i < data.size()) {
        size_t j = data.find('\n', i);
        size_t end = (j == std::string::npos) ? data.size() : j;
        std::string line = data.substr(i, end - i);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) out.push_back(line);
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return out;
}

inline bool write_text_lines(const std::wstring& path, const std::vector<std::string>& lines) {
    // 先写临时文件再原子替换，避免掉电/崩溃留下半截配置
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    bool ok = true;
    for (const auto& l : lines) {
        if (fwrite(l.data(), 1, l.size(), f) != l.size()) ok = false;
        if (fwrite("\r\n", 1, 2, f) != 2) ok = false;
    }
    if (fclose(f) != 0) ok = false;
    if (!ok) { _wremove(tmp.c_str()); return false; }
    if (!MoveFileExW(tmp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        _wremove(tmp.c_str());
        return false;
    }
    return true;
}
