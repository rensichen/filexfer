// ============================================================
//  gui.cpp —— filexfer 图形界面（重制版）
//
//  界面：卡片式布局 + GDI+ 圆角 + Fluent 图标字体
//  功能：发送 / 接收 / 托盘常驻
//
//  所有文字都在 WM_PAINT 里画，子窗口只保留必要的编辑框、列表和按钮，
//  这样圆角和阴影不会被控件的方角破坏。
// ============================================================

#define NOMINMAX
#define _WIN32_IE 0x0600

#include "core.h"
#include "ui_theme.h"

#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commdlg.h>
#include <dwmapi.h>

#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include <cmath>

// ---------------- 控件 ID ----------------
enum {
    IDC_BTN_SEND = 1001, IDC_BTN_RECV,
    IDC_EDT_FOLDER, IDC_BTN_BROWSE, IDC_EDT_PORT,
    IDC_BTN_START, IDC_BTN_COPY, IDC_LOG,
    IDC_EDT_ADDR, IDC_BTN_CONNECT, IDC_FILES,
    IDC_BTN_ALL, IDC_EDT_OUT, IDC_BTN_OUT,
    IDC_STATUS, IDC_BTN_DL, IDC_CHK_VERIFY, IDC_BTN_OPEN,
    IDC_SHARE, IDC_BTN_ADDFOLDER, IDC_BTN_ADDFILE, IDC_BTN_REMOVE, IDC_BTN_CLEAR,
    IDC_ADDRMODE, IDC_BTN_BG, IDC_BTN_HIST
};

enum {
    ID_TRAY_SHOW = 2001, ID_TRAY_TOGGLE, ID_TRAY_EXIT, ID_TRAY_OPENDIR
};

// 外观菜单
enum { ID_APP_BG_PICK = 2101, ID_APP_BG_CLEAR };

#define WM_APP_LISTED    (WM_APP + 1)
#define WM_APP_DLDONE    (WM_APP + 2)
#define WM_APP_FILEDONE  (WM_APP + 3)
#define WM_APP_TRAY      (WM_APP + 4)
#define WM_APP_SHOWME    (WM_APP + 5)

#define TIMER_UI    1
#define TIMER_HOVER 2

// ------------------------- 全局状态 -------------------------
static HINSTANCE g_inst = nullptr;
static HWND g_hwnd = nullptr;
static int  g_dpi = 96;
static int  S(int v) { return MulDiv(v, g_dpi, 96); }

// GDI+ 画刷/字体（一次性创建）
static ULONG_PTR g_gdiToken = 0;
static Gdiplus::Font* g_fBody = nullptr;
static Gdiplus::Font* g_fSmall = nullptr;
static Gdiplus::Font* g_fTiny = nullptr;
static Gdiplus::Font* g_fBold = nullptr;
static Gdiplus::Font* g_fTitle = nullptr;
static Gdiplus::Font* g_fUrl = nullptr;
static Gdiplus::Font* g_fIcon = nullptr;
static Gdiplus::Font* g_fIconBig = nullptr;
static Gdiplus::Bitmap* g_logo = nullptr;
static HBRUSH g_brPage = nullptr;   // 页面底色
static HBRUSH g_brCard = nullptr;   // 卡片白
static HBRUSH g_brInput = nullptr;  // 输入框浅灰
static HFONT  g_hUiFont = nullptr;
static HFONT  g_hUiFontSm = nullptr;

static int  g_mode = 0;             // 0=发送 1=接收
static bool g_serverRunning = false;
static HANDLE g_srvThread = nullptr;
static SOCKET g_listenSock = INVALID_SOCKET;
static int  g_port = 7801;
static std::string g_url;
static int  g_progressPct = 0;
static bool g_verify = false;
static std::wstring g_statusText = L"就绪";
static HWND g_hoverBtn = nullptr;
static NOTIFYICONDATAW g_nid;
static bool g_trayAdded = false;
static bool g_trayTipShown = false;
static bool g_reallyExit = false;
static UINT g_taskbarCreatedMsg = 0;
static int  g_lastOk = 0, g_lastFail = 0;

// ---- 外观 / 地址 / 收藏 ----
static std::vector<NetAddr> g_addrs;          // 本机地址（已按类型排序）
static int  g_addrMode = 0;                   // 0=自动，>0 => g_addrs[g_addrMode-1]
static std::wstring g_bgPath;                 // 自定义背景图
static Gdiplus::Image* g_bgImage = nullptr;   // 背景图缓存
static std::vector<std::string> g_hosts;      // 收藏的对方地址（host:port）

// ---- 下载批次整体进度 ----
static u64  g_batchDoneAcc = 0, g_batchTotal = 0;   // 已完成文件字节 + 本批总字节

// 控件
static HWND hSegSend, hSegRecv, hBgBtn;
static HWND hShareList, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn, hPortEdit;
static HWND hShareBtn, hCopyBtn, hLog, hAddrMode;

// 分享内容（可以是多个文件夹和多个单独文件）
static std::vector<ShareItem> g_share;
static std::vector<ShareFile> g_shareIndex;
static CRITICAL_SECTION g_sharecs;
static std::wstring g_shareSummary = L"还没有添加内容";
static HWND hAddrEdit, hConnectBtn, hHistBtn, hFiles, hAllBtn;
static HWND hOutEdit, hOutBtn, hDlBtn, hVerifyBtn, hOpenBtn;

// 日志队列
static CRITICAL_SECTION g_cs;
static std::deque<std::wstring> g_logq;

// 下载进度
static CRITICAL_SECTION g_dlcs;
static volatile LONG g_dlActive = 0;
static u64  g_dlDone = 0, g_dlTotal = 0;
static double g_dlSpeed = 0;
static std::wstring g_dlName;
static int  g_dlIndex = 0, g_dlCount = 0;

// 远端文件
static std::vector<Entry> g_remote;
static std::string g_remoteHost;
static int  g_remotePort = 7801;

// ------------------------- 布局 -------------------------
struct Layout {
    RECT header, seg1, seg2, bgBtn;

    RECT s1, s2, s3;
    RECT s1Label, s1Summary, shareList;
    RECT btnAddDir, btnAddFile, btnRemove, btnClear;
    RECT portLabel, portBox, portHint;
    RECT shareBtn, stateText, urlText, addrMode, copyBtn;
    RECT logLabel, logList;

    RECT r1, r2, r3;
    RECT r1Label, addrBox, connectBtn, histBtn;
    RECT r2Label, allBtn, filesList;
    RECT outLabel, outBox, outBtn;
    RECT progress, statusText, dlBtn, verifyChk, openBtn;
};
static Layout L;

static RECT R(int x, int y, int w, int h) {
    RECT r; r.left = S(x); r.top = S(y); r.right = S(x + w); r.bottom = S(y + h); return r;
}

static void BuildLayout() {
    L.header = R(0, 0, 880, 76);
    L.seg1 = R(508, 18, 130, 40);
    L.seg2 = R(638, 18, 130, 40);
    L.bgBtn = R(788, 20, 68, 36);

    // ---- 发送 ----
    L.s1 = R(16, 92, 848, 214);
    L.s1Label = R(36, 102, 160, 20);
    L.s1Summary = R(200, 102, 640, 20);
    L.shareList = R(36, 124, 564, 146);
    L.btnAddDir = R(612, 124, 232, 34);
    L.btnAddFile = R(612, 164, 232, 34);
    L.btnRemove = R(612, 204, 112, 34);
    L.btnClear = R(732, 204, 112, 34);
    L.portLabel = R(36, 278, 42, 24);
    L.portBox = R(84, 276, 84, 26);
    L.portHint = R(180, 278, 460, 24);

    L.s2 = R(16, 318, 848, 104);
    L.shareBtn = R(36, 348, 152, 44);
    L.stateText = R(206, 330, 400, 22);
    L.urlText = R(206, 352, 330, 34);
    L.addrMode = R(544, 354, 148, 28);
    L.copyBtn = R(700, 348, 128, 40);

    L.s3 = R(16, 434, 848, 294);
    L.logLabel = R(36, 446, 300, 20);
    L.logList = R(36, 470, 808, 238);

    // ---- 接收 ----
    L.r1 = R(16, 92, 848, 104);
    L.r1Label = R(36, 102, 400, 20);
    L.addrBox = R(36, 126, 556, 40);
    L.connectBtn = R(604, 126, 116, 40);
    L.histBtn = R(728, 126, 100, 40);

    L.r2 = R(16, 208, 848, 300);
    L.r2Label = R(36, 218, 300, 20);
    L.allBtn = R(700, 214, 144, 28);
    L.filesList = R(36, 248, 808, 240);

    L.r3 = R(16, 520, 848, 208);
    L.outLabel = R(36, 538, 62, 36);
    L.outBox = R(104, 538, 556, 36);
    L.outBtn = R(672, 538, 172, 36);
    L.progress = R(36, 590, 808, 8);
    L.statusText = R(36, 608, 700, 22);
    L.dlBtn = R(36, 646, 170, 44);
    L.verifyChk = R(222, 654, 320, 28);
    L.openBtn = R(662, 646, 182, 44);
}

// ------------------------- 日志 -------------------------
static void log_w(const std::wstring& msg) {
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t ts[32];
    swprintf(ts, 32, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    std::wstring line = std::wstring(ts) + msg;
    EnterCriticalSection(&g_cs);
    g_logq.push_back(line);
    while (g_logq.size() > 2000) g_logq.pop_front();
    LeaveCriticalSection(&g_cs);

    // 排查用：设置环境变量 FILEXFER_LOGFILE=1 时，额外写一份到 exe 同目录的 filexfer-log.txt
    static int s_dbg = -1;
    if (s_dbg < 0) {
        wchar_t b[8] = {0};
        s_dbg = (GetEnvironmentVariableW(L"FILEXFER_LOGFILE", b, 8) > 0 && b[0] == L'1') ? 1 : 0;
    }
    if (s_dbg) {
        FILE* f = _wfopen(L"filexfer-log.txt", L"ab");
        if (f) {
            std::string u8 = w_to_u8(line);
            u8 += "\r\n";
            fwrite(u8.data(), 1, u8.size(), f);
            fclose(f);
        }
    }
}

// ------------------------- 配置（收藏地址 / 背景图）-------------------------
static void LoadConfig() {
    g_hosts.clear();
    g_bgPath.clear();
    g_addrMode = 0;
    for (const auto& line : read_text_lines(app_config_path())) {
        if (line.rfind("host=", 0) == 0) {
            std::string v = line.substr(5);
            if (!v.empty() && g_hosts.size() < 30) g_hosts.push_back(v);
        } else if (line.rfind("background=", 0) == 0) {
            g_bgPath = u8_to_w(line.substr(11));
        } else if (line.rfind("addrmode=", 0) == 0) {
            g_addrMode = atoi(line.substr(9).c_str());
        }
    }
}

static void SaveConfig() {
    std::vector<std::string> lines;
    for (const auto& h : g_hosts) lines.push_back("host=" + h);
    if (!g_bgPath.empty()) lines.push_back("background=" + w_to_u8(g_bgPath));
    lines.push_back("addrmode=" + std::to_string(g_addrMode));
    write_text_lines(app_config_path(), lines);
}

// 记住一个对方地址（去重并置顶）
static void RememberHost(const std::string& hp) {
    if (hp.empty()) return;
    for (auto it = g_hosts.begin(); it != g_hosts.end(); ++it) {
        if (*it == hp) { g_hosts.erase(it); break; }
    }
    g_hosts.insert(g_hosts.begin(), hp);
    if (g_hosts.size() > 30) g_hosts.resize(30);
    SaveConfig();
}

// ------------------------- 分享地址选择（局域网 / 内网穿透 / IPv6）---------
static void RefreshAddrs() {
    g_addrs = local_addresses();
}

static const wchar_t* KindLabel(int kind) {
    switch (kind) {
        case AK_TAILSCALE: return L"内网穿透";
        case AK_LAN4:      return L"局域网";
        case AK_IPV6:      return L"IPv6";
        case AK_PUBLIC4:   return L"公网";
        default:           return L"地址";
    }
}

static std::string PickHostForShare() {
    if (g_addrMode > 0 && g_addrMode <= (int)g_addrs.size()) return g_addrs[g_addrMode - 1].ip;
    if (!g_addrs.empty()) return g_addrs[0].ip;
    return "";
}

static std::wstring UrlFor(const std::string& ip) {
    if (ip.empty()) return L"";
    if (ip.find(':') != std::string::npos)
        return L"http://[" + u8_to_w(ip) + L"]:" + std::to_wstring(g_port);
    return L"http://" + u8_to_w(ip) + L":" + std::to_wstring(g_port);
}

// 背景图缓存
static void LoadBackgroundImage() {
    delete g_bgImage;
    g_bgImage = nullptr;
    if (g_bgPath.empty()) return;
    Gdiplus::Image* img = Gdiplus::Image::FromFile(g_bgPath.c_str());
    if (img && img->GetLastStatus() == Gdiplus::Ok) {
        g_bgImage = img;
    } else {
        delete img;
        g_bgPath.clear();
    }
}

// ------------------------- 分享索引 -------------------------
static void ShareSnapshot(std::vector<ShareFile>& out) {
    EnterCriticalSection(&g_sharecs);
    out = g_shareIndex;
    LeaveCriticalSection(&g_sharecs);
}

static bool ShareLookup(const std::string& rel, ShareFile& out) {
    EnterCriticalSection(&g_sharecs);
    const ShareFile* f = find_share_file(g_shareIndex, rel);
    bool ok = (f != nullptr);
    if (ok) out = *f;
    LeaveCriticalSection(&g_sharecs);
    return ok;
}

static void RebuildShareIndex() {
    std::vector<ShareFile> idx;
    EnterCriticalSection(&g_sharecs);
    build_share_index(g_share, idx);
    g_shareIndex.swap(idx);
    LeaveCriticalSection(&g_sharecs);
}

static void FillShareList();

static void AddShareItem(const std::wstring& pathW, bool isDir) {
    if (pathW.empty()) return;
    fs::path p(pathW);
    for (const auto& it : g_share) {
        if (it.path == p && it.isDir == isDir) return;   // 已存在
    }
    g_share.push_back(ShareItem{ p, isDir });
    RebuildShareIndex();
    FillShareList();
}

static std::vector<std::string> PickFiles(HWND owner) {
    std::vector<std::string> out;
    std::vector<wchar_t> buf(64 * 1024, 0);
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"所有文件\0*.*\0\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = L"选择要分享的文件（可按住 Ctrl 多选）";
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT |
                OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return out;

    std::wstring first = buf.data();
    const wchar_t* p = buf.data() + first.size() + 1;
    if (*p == 0) {
        out.push_back(w_to_u8(first));          // 单选：直接是完整路径
        return out;
    }
    while (*p) {                                 // 多选：目录 + 若干文件名
        std::wstring name = p;
        out.push_back(w_to_u8(fs::path(first) / name));
        p += name.size() + 1;
    }
    return out;
}

static void FillShareList() {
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
    for (int i = 0; i < ListView_GetItemCount(hShareList); ++i)
        ListView_SetItemState(hShareList, i, 0, LVIS_SELECTED | LVIS_FOCUSED);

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

// ============================================================
//  服务端（HTTP + 自有协议）
// ============================================================
static std::string html_escape(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            default: r += c;
        }
    }
    return r;
}

static std::string build_index_page(const std::string& host) {
    std::vector<ShareFile> files;
    ShareSnapshot(files);
    u64 total = 0;
    for (auto& e : files) total += e.size;

    std::string h;
    h += "<!doctype html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">";
    h += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
    h += "<title>文件分享</title><style>";
    h += "*{box-sizing:border-box}body{margin:0;padding:24px 16px;background:#f4f6f9;";
    h += "font-family:-apple-system,'Segoe UI','Microsoft YaHei',sans-serif;color:#1f2937}";
    h += ".wrap{max-width:860px;margin:0 auto}";
    h += "h1{font-size:22px;margin:0 0 6px}.sub{color:#6b7280;font-size:14px;margin-bottom:20px}";
    h += ".card{background:#fff;border-radius:12px;box-shadow:0 1px 3px rgba(0,0,0,.08);overflow:hidden}";
    h += "a.item{display:flex;justify-content:space-between;gap:12px;padding:14px 18px;";
    h += "text-decoration:none;color:#1f2937;border-bottom:1px solid #eef1f5;transition:.15s}";
    h += "a.item:hover{background:#eef4ff}a.item:last-child{border-bottom:none}";
    h += ".name{font-weight:500;word-break:break-all}.size{color:#6b7280;font-size:13px;white-space:nowrap}";
    h += ".tip{margin-top:18px;color:#6b7280;font-size:13px;line-height:1.7}";
    h += "</style></head><body><div class=\"wrap\">";
    h += "<h1>\xF0\x9F\x93\x81 文件分享</h1>";
    h += "<div class=\"sub\">来自 " + html_escape(host) + " · 共 " +
         std::to_string(files.size()) + " 个文件 · " + human_size(total) + "</div>";
    h += "<div class=\"card\">";
    if (files.empty()) h += "<div style=\"padding:20px;color:#9ca3af\">还没有开始分享</div>";
    for (auto& e : files) {
        h += "<a class=\"item\" href=\"/dl?f=" + pct_encode(e.rel) + "\">";
        h += "<span class=\"name\">" + html_escape(e.rel) + "</span>";
        h += "<span class=\"size\">" + human_size(e.size) + "</span></a>";
    }
    h += "</div>";
    h += "<div class=\"tip\">支持断点续传：网络中断后重新点击同一个文件，浏览器会接着下载。<br>";
    h += "如果东西比较大，建议让对方用 filexfer 客户端的“接收”模式，更稳还能校验。</div>";
    h += "</div></body></html>";
    return h;
}

static void http_headers(Conn& c, int code, const char* reason, const std::string& extra) {
    std::string r = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\n";
    r += "Server: filexfer\r\n";
    r += extra;
    r += "Connection: close\r\n\r\n";
    c.writeAll(r.data(), r.size());
}

static void http_simple(Conn& c, int code, const char* reason, const std::string& body) {
    std::string h;
    h += "Content-Type: text/html; charset=utf-8\r\n";
    h += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    http_headers(c, code, reason, h);
    c.writeAll(body.data(), body.size());
}

static bool parse_range(const std::string& v, u64 total, u64& start, u64& end) {
    std::string s = v;
    size_t p = s.find("bytes=");
    if (p == std::string::npos) return false;
    s = s.substr(p + 6);
    size_t dash = s.find('-');
    if (dash == std::string::npos) return false;
    std::string a = s.substr(0, dash);
    std::string b = s.substr(dash + 1);
    size_t comma = b.find(',');
    if (comma != std::string::npos) b = b.substr(0, comma);
    while (!a.empty() && a.back() == ' ') a.pop_back();
    while (!b.empty() && b.back() == ' ') b.pop_back();

    if (a.empty()) {
        u64 n = 0;
        if (!parse_u64(b, n) || n == 0) return false;
        if (n > total) n = total;
        start = total - n;
        end = total - 1;
        return true;
    }
    if (!parse_u64(a, start)) return false;
    if (b.empty()) end = total - 1;
    else { if (!parse_u64(b, end)) return false; }
    if (end >= total) end = total - 1;
    if (start > end || start >= total) return false;
    return true;
}

static void handle_http(Conn& c, const std::string& reqLine, const std::string& peer) {
    auto parts = split_sp(reqLine);
    if (parts.size() < 2) { http_simple(c, 400, "Bad Request", "bad request"); return; }
    std::string method = parts[0];
    std::string target = parts[1];

    std::string rangeVal;
    std::string line;
    for (;;) {
        if (!c.readLine(line)) break;
        if (line.empty()) break;
        std::string lower = line;
        for (auto& ch : lower) ch = (char)tolower((unsigned char)ch);
        if (lower.rfind("range:", 0) == 0) {
            rangeVal = line.substr(6);
            while (!rangeVal.empty() && rangeVal.front() == ' ') rangeVal.erase(rangeVal.begin());
        }
    }

    std::string path = target, query;
    size_t q = target.find('?');
    if (q != std::string::npos) { path = target.substr(0, q); query = target.substr(q + 1); }

    if (path == "/" || path == "/index.html") {
        if (method == "HEAD") { http_simple(c, 200, "OK", ""); return; }
        http_simple(c, 200, "OK", build_index_page(peer));
        return;
    }

    if (path == "/dl") {
        std::string f;
        size_t p = query.find("f=");
        if (p != std::string::npos) {
            f = query.substr(p + 2);
            size_t amp = f.find('&');
            if (amp != std::string::npos) f = f.substr(0, amp);
        }
        if (f.empty()) { http_simple(c, 400, "Bad Request", "missing file"); return; }
        std::string rel = pct_decode(f);

        ShareFile sf;
        if (!ShareLookup(rel, sf)) { http_simple(c, 404, "Not Found", "文件不存在"); return; }

        u64 total = sf.size;
        FILE* file = _wfopen(sf.src.wstring().c_str(), L"rb");
        if (!file) { http_simple(c, 500, "Internal Error", "无法打开文件"); return; }

        u64 start = 0, end = total ? total - 1 : 0;
        bool partial = false;
        if (!rangeVal.empty() && total > 0) {
            if (parse_range(rangeVal, total, start, end)) partial = true;
        }
        u64 length = (total == 0) ? 0 : (end - start + 1);

        std::string disp = "attachment; filename=\"download\"; filename*=UTF-8''" + pct_encode(rel);
        std::string h;
        h += "Content-Type: application/octet-stream\r\n";
        h += "Accept-Ranges: bytes\r\n";
        h += "Content-Disposition: " + disp + "\r\n";
        h += "Content-Length: " + std::to_string(length) + "\r\n";
        if (partial) {
            h += "Content-Range: bytes " + std::to_string(start) + "-" +
                 std::to_string(end) + "/" + std::to_string(total) + "\r\n";
        }

        if (method == "HEAD") {
            http_headers(c, partial ? 206 : 200, partial ? "Partial Content" : "OK", h);
            fclose(file);
            return;
        }

        http_headers(c, partial ? 206 : 200, partial ? "Partial Content" : "OK", h);
        _fseeki64(file, (__int64)start, SEEK_SET);

        char buf[256 * 1024];
        u64 remain = length, sent = 0;
        auto t0 = GetTickCount64();
        while (remain > 0 && g_serverRunning) {
            size_t want = (size_t)(std::min)(remain, (u64)sizeof(buf));
            size_t got = fread(buf, 1, want, file);
            if (got == 0) break;
            if (!c.writeAll(buf, got)) break;
            remain -= got;
            sent += got;
        }
        fclose(file);

        double secs = (GetTickCount64() - t0) / 1000.0;
        if (secs < 0.001) secs = 0.001;
        wchar_t ts[64];
        swprintf(ts, 64, L"  用时 %.2f 秒", secs);
        log_w(L"浏览器下载完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + ts);
        return;
    }

    http_simple(c, 404, "Not Found", "404");
}

static void handle_protocol(Conn& c, const std::string& peer) {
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

struct ConnCtx { SOCKET s; std::string peer; };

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

static bool make_listen(int port, SOCKET& out) {
    SOCKET ls = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (ls != INVALID_SOCKET) {
        int no = 0;
        setsockopt(ls, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&no, sizeof(no));
        sockaddr_in6 a; memset(&a, 0, sizeof(a));
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons((u_short)port);
        if (bind(ls, (sockaddr*)&a, sizeof(a)) == 0 && listen(ls, SOMAXCONN) == 0) {
            out = ls; return true;
        }
        closesocket(ls);
    }
    SOCKET l4 = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (l4 == INVALID_SOCKET) return false;
    int yes = 1;
    setsockopt(l4, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
    sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = INADDR_ANY;
    a.sin_port = htons((u_short)port);
    if (bind(l4, (sockaddr*)&a, sizeof(a)) != 0 || listen(l4, SOMAXCONN) != 0) {
        closesocket(l4); return false;
    }
    out = l4; return true;
}

static DWORD WINAPI server_thread(LPVOID) {
    SOCKET ls = g_listenSock;
    while (g_serverRunning) {
        sockaddr_storage ss; int sl = sizeof(ss);
        SOCKET cs = accept(ls, (sockaddr*)&ss, &sl);
        if (cs == INVALID_SOCKET) break;
        char host[NI_MAXHOST] = {0};
        getnameinfo((sockaddr*)&ss, sl, host, sizeof(host), nullptr, 0, NI_NUMERICHOST);

        ConnCtx* ctx = new ConnCtx();
        ctx->s = cs;
        ctx->peer = host;

        HANDLE h = CreateThread(nullptr, 0, conn_thread, ctx, 0, nullptr);
        if (h) CloseHandle(h);
        else { closesocket(cs); delete ctx; }
    }
    return 0;
}

// ============================================================
//  接收端
// ============================================================
struct ListCtx { std::string host; int port; };

static DWORD WINAPI list_thread(LPVOID p) {
    ListCtx* ctx = (ListCtx*)p;
    std::string host = ctx->host;
    int port = ctx->port;
    delete ctx;

    SOCKET s = connect_to(host, port);
    if (s == INVALID_SOCKET) {
        log_w(L"连接失败：无法连接到 " + u8_to_w(host) + L":" + std::to_wstring(port));
        return 0;
    }
    Conn c; c.s = s;
    if (!do_handshake(c)) {
        log_w(L"连接失败：握手失败（对方可能不是本程序或版本不匹配）");
        return 0;
    }
    std::vector<Entry> files;
    if (!fetch_list(c, files)) {
        log_w(L"连接失败：获取文件列表失败");
        return 0;
    }
    c.writeLine("QUIT");
    c.close();

    g_remote = files;
    g_remoteHost = host;
    g_remotePort = port;
    log_w(L"已连接到 " + u8_to_w(host) + L"，发现 " + std::to_wstring(files.size()) + L" 个文件");
    PostMessage(g_hwnd, WM_APP_LISTED, 0, 0);
    return 0;
}

// 日志里截断过长的服务端响应，避免把文件内容整段打进日志
static std::wstring Shorten(const std::string& s, size_t maxlen = 120) {
    std::wstring w = u8_to_w(s);
    if (w.size() > maxlen) { w.resize(maxlen); w += L"…"; }
    return w;
}

static bool pull_one_gui(Conn& c, const std::string& host, int port,
                         const Entry& e, const fs::path& outdir, bool verify, u64& moved_out) {
    moved_out = 0;
    fs::path dest = outdir / u8_to_path(e.rel);
    fs::path part = dest; part += L".part";

    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);

    u64 have = 0;
    if (fs::exists(part, ec)) {
        have = (u64)fs::file_size(part, ec);
        if (ec || have > e.size) { fs::remove(part, ec); have = 0; }
    }
    if (have == e.size && fs::exists(part, ec)) {
        fs::rename(part, dest, ec);
        log_w(L"跳过（已完整）：" + u8_to_w(e.rel));
        return true;
    }

    auto reconnect = [&]() -> bool {
        c.close();
        c.s = connect_to(host, port);
        if (c.s == INVALID_SOCKET) return false;
        return do_handshake(c);
    };

    for (int attempt = 1; attempt <= 3; ++attempt) {
        if (attempt > 1) {
            log_w(L"正在重连...（第 " + std::to_wstring(attempt) + L" 次）");
            if (!reconnect()) { Sleep(1000); continue; }
            if (fs::exists(part, ec)) have = (u64)fs::file_size(part, ec);
            if (ec) have = 0;
        } else if (c.s == INVALID_SOCKET) {
            if (!reconnect()) { Sleep(500); continue; }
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
            // 服务端明确拒绝（ERR ...），此时没有后续二进制数据，可以直接放弃这个文件
            log_w(L"下载失败：" + u8_to_w(e.rel) + L" — " + Shorten(line));
            return false;
        }
        u64 total = 0;
        if (t.size() < 2 || !parse_u64(t[1], total)) { c.close(); continue; }
        if (total != e.size) {
            // 大小对不上：服务端后面还会继续发数据，必须断开重连，否则协议会错位
            log_w(L"下载失败：文件大小在服务端发生了变化（列表 " +
                  u8_to_w(human_size(e.size)) + L"，服务端 " + u8_to_w(human_size(total)) + L"）");
            c.close();
            continue;
        }

        FILE* f = _wfopen(part.wstring().c_str(), L"ab");
        if (!f) {
            // 写不了本地文件：同样要断开，避免残留字节污染下一次响应
            log_w(L"下载失败：无法写入 " + part.wstring());
            c.close();
            return false;
        }

        EnterCriticalSection(&g_dlcs);
        g_dlName = u8_to_w(e.rel);
        g_dlDone = have; g_dlTotal = total; g_dlSpeed = 0;
        LeaveCriticalSection(&g_dlcs);

        std::vector<char> buf(kIoBufSize);
        u64 remain = total - have, done = have;
        auto t0 = GetTickCount64();
        auto tlast = t0;
        u64 lastdone = done;
        bool ok = true;

        while (remain > 0) {
            if (InterlockedCompareExchange(&g_dlActive, 1, 1) == 0) { ok = false; break; }
            size_t want = (size_t)(std::min)(remain, (u64)buf.size());
            if (!c.readExact(buf.data(), want)) { ok = false; break; }
            if (fwrite(buf.data(), 1, want, f) != want) { ok = false; break; }
            remain -= want; done += want;

            auto now = GetTickCount64();
            if (now - tlast >= 300) {
                EnterCriticalSection(&g_dlcs);
                g_dlDone = done;
                g_dlSpeed = (double)(done - lastdone) * 1000.0 / (double)(now - tlast);
                LeaveCriticalSection(&g_dlcs);
                tlast = now; lastdone = done;
            }
        }
        fclose(f);
        moved_out = done - have;

        if (!ok) {
            log_w(L"传输中断：" + u8_to_w(e.rel) + L"（已写入 " + u8_to_w(human_size(done)) + L"）");
            c.close();          // 断开，下次从 .part 续传
            Sleep(500);
            continue;
        }

        fs::rename(part, dest, ec);
        if (ec) { log_w(L"无法重命名：" + part.wstring()); return false; }

        double secs = (GetTickCount64() - t0) / 1000.0;
        if (secs < 0.001) secs = 0.001;
        double bps = (double)(done - have) / secs;
        std::wstring sp = L"  " + u8_to_w(human_size((u64)bps)) + L"/s";
        log_w(L"完成：" + u8_to_w(e.rel) + L"  " + u8_to_w(human_size(done)) + sp);

        if (verify) {
            std::string local, remote;
            if (!fetch_hash(c, e.rel, remote)) {
                log_w(L"校验：无法获取服务器哈希，跳过");
            } else if (!sha256_file(dest, local)) {
                log_w(L"校验：无法读取本地文件");
            } else if (local != remote) {
                log_w(L"校验失败！文件可能损坏：" + u8_to_w(e.rel));
            } else {
                log_w(L"校验通过：" + u8_to_w(e.rel));
            }
        }
        return true;
    }
    return false;
}

struct DlCtx {
    std::vector<Entry> files;
    std::vector<size_t> idxs;
    fs::path out;
    bool verify;
    std::string host;
    int port;
};

static DWORD WINAPI download_thread(LPVOID p) {
    DlCtx* ctx = (DlCtx*)p;
    std::vector<Entry> files = ctx->files;
    std::vector<size_t> idxs = ctx->idxs;
    fs::path out = ctx->out;
    bool verify = ctx->verify;
    std::string host = ctx->host;
    int port = ctx->port;
    delete ctx;

    SOCKET s = connect_to(host, port);
    if (s == INVALID_SOCKET) {
        log_w(L"下载失败：无法连接");
        InterlockedExchange(&g_dlActive, 0);
        PostMessage(g_hwnd, WM_APP_DLDONE, 0, 0);
        return 0;
    }
    Conn c; c.s = s;
    if (!do_handshake(c)) {
        log_w(L"下载失败：握手失败");
        c.close();
        InterlockedExchange(&g_dlActive, 0);
        PostMessage(g_hwnd, WM_APP_DLDONE, 0, 0);
        return 0;
    }

    size_t okc = 0, failc = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        if (InterlockedCompareExchange(&g_dlActive, 1, 1) == 0) break;
        EnterCriticalSection(&g_dlcs);
        g_dlIndex = (int)i + 1;
        g_dlCount = (int)files.size();
        LeaveCriticalSection(&g_dlcs);

        u64 moved = 0;
        bool ok = pull_one_gui(c, host, port, files[i], out, verify, moved);
        if (ok) {
            ++okc;
            EnterCriticalSection(&g_dlcs);
            g_batchDoneAcc += files[i].size;   // 该文件已完成，累加到整体进度
            LeaveCriticalSection(&g_dlcs);
        } else {
            ++failc;
        }
        PostMessage(g_hwnd, WM_APP_FILEDONE,
                    (WPARAM)(i < idxs.size() ? idxs[i] : i), (LPARAM)(ok ? 1 : 0));
    }
    c.writeLine("QUIT");
    c.close();

    log_w(L"全部结束：成功 " + std::to_wstring(okc) + L"，失败 " + std::to_wstring(failc));
    EnterCriticalSection(&g_dlcs);
    g_lastOk = (int)okc; g_lastFail = (int)failc;
    LeaveCriticalSection(&g_dlcs);
    InterlockedExchange(&g_dlActive, 0);
    PostMessage(g_hwnd, WM_APP_DLDONE, 0, 0);
    return 0;
}

// ============================================================
//  绘制
// ============================================================
// 把图片按"铺满并居中裁剪"的方式画进 box
static void CoverDraw(Gdiplus::Graphics& g, Gdiplus::Image* img, const Gdiplus::RectF& box) {
    float iw = (float)img->GetWidth(), ih = (float)img->GetHeight();
    if (iw <= 0 || ih <= 0) return;
    float scale = (std::max)(box.Width / iw, box.Height / ih);
    float dw = iw * scale, dh = ih * scale;
    float dx = box.X + (box.Width - dw) / 2.0f;
    float dy = box.Y + (box.Height - dh) / 2.0f;
    g.DrawImage(img, Gdiplus::RectF(dx, dy, dw, dh));
}

// 上/下箭头：矢量绘制，避免不同系统的图标字体把同一码位映射成别的字形
static void DrawArrowIcon(Gdiplus::Graphics& g, const RECT& rc, bool up,
                          const Gdiplus::Color& c) {
    float cx = ((float)rc.left + (float)rc.right) / 2.0f;
    float top = (float)rc.top + (float)S(2);
    float bot = (float)rc.bottom - (float)S(2);
    float headW = (float)S(5);
    float headH = (float)S(6);
    Gdiplus::Pen pen(c, (Gdiplus::REAL)S(2));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    if (up) {
        g.DrawLine(&pen, cx, bot, cx, top);
        g.DrawLine(&pen, cx - headW, top + headH, cx, top);
        g.DrawLine(&pen, cx + headW, top + headH, cx, top);
    } else {
        g.DrawLine(&pen, cx, top, cx, bot);
        g.DrawLine(&pen, cx - headW, bot - headH, cx, bot);
        g.DrawLine(&pen, cx + headW, bot - headH, cx, bot);
    }
}

// 卡片：轻微投影 + 半透明白底（背景可以透出一点，形成磨砂感）
static void DrawCard(Gdiplus::Graphics& g, const RECT& rc) {
    for (int i = 3; i >= 1; --i) {
        RECT sh = rc;
        InflateRect(&sh, S(i), S(i));
        OffsetRect(&sh, 0, S(1));
        ui::FillRound(g, sh, S(12 + i), Gdiplus::Color(7, 15, 23, 42));
    }
    ui::FillRound(g, rc, S(12), Gdiplus::Color(242, 255, 255, 255));
    RECT b = rc;
    ui::StrokeRound(g, b, S(12), ui::kBorder, 1.0f);
}

static void DrawTextAt(Gdiplus::Graphics& g, const std::wstring& s, const RECT& rc,
                       Gdiplus::Font* f, const Gdiplus::Color& c,
                       ui::HAlign a = ui::HLeft, bool vcenter = true) {
    ui::DrawText(g, s, rc, f, c, a, vcenter);
}

// 图标字形：用正方形盒 + 中心对齐，避免基线导致的上下错位
static void DrawGlyphAt(Gdiplus::Graphics& g, const wchar_t* glyph, const RECT& rc,
                        Gdiplus::Font* font, const Gdiplus::Color& c) {
    if (!glyph || !*glyph) return;
    Gdiplus::StringFormat fmt;
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::SolidBrush br(c);
    Gdiplus::RectF r((Gdiplus::REAL)rc.left, (Gdiplus::REAL)rc.top,
                     (Gdiplus::REAL)(rc.right - rc.left), (Gdiplus::REAL)(rc.bottom - rc.top));
    g.DrawString(glyph, 1, font, r, &fmt, &br);
}

// 背景：自定义图片（做模糊）> 默认柔和光斑（缩小再放大 => 磨砂模糊感）
static void DrawBackground(Gdiplus::Graphics& g, const RECT& rc) {
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;

    if (g_bgImage && g_bgImage->GetLastStatus() == Gdiplus::Ok) {
        // 缩到很小再放大 => 便宜又柔和的模糊
        int bw = W / 22, bh = H / 22;
        if (bw < 8) bw = 8;
        if (bh < 8) bh = 8;
        Gdiplus::Bitmap small(bw, bh, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics sg(&small);
            sg.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            CoverDraw(sg, g_bgImage, Gdiplus::RectF(0.0f, 0.0f, (Gdiplus::REAL)bw, (Gdiplus::REAL)bh));
        }
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&small, Gdiplus::Rect(rc.left, rc.top, W, H));
        // 压一层浅色，保证文字对比度
        ui::FillRect(g, rc, Gdiplus::Color(120, 246, 248, 252));
        return;
    }

    // 默认背景：柔和彩色光斑（先画在很小的位图上再放大，天然模糊）
    {
        int bw = W / 16, bh = H / 16;
        if (bw < 8) bw = 8;
        if (bh < 8) bh = 8;
        Gdiplus::Bitmap small(bw, bh, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics sg(&small);
            sg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::SolidBrush base(Gdiplus::Color(255, 245, 247, 252));
            sg.FillRectangle(&base, 0, 0, bw, bh);
            auto blob = [&](float cx, float cy, float r, Gdiplus::Color c) {
                Gdiplus::SolidBrush b(c);
                sg.FillEllipse(&b, cx - r, cy - r, r * 2.0f, r * 2.0f);
            };
            blob(bw * 0.10f, bh * 0.05f, bw * 0.55f, Gdiplus::Color(150, 96, 165, 250));   // 蓝
            blob(bw * 0.90f, bh * 0.15f, bw * 0.50f, Gdiplus::Color(120, 167, 139, 250));  // 紫
            blob(bw * 0.55f, bh * 0.98f, bw * 0.65f, Gdiplus::Color(90, 125, 211, 252));   // 浅蓝
        }
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&small, Gdiplus::Rect(rc.left, rc.top, W, H));
        // 提高亮度，避免卡片和文字对比度不足
        ui::FillRect(g, rc, Gdiplus::Color(170, 249, 250, 253));
    }
}

static void DrawHeader(Gdiplus::Graphics& g, const RECT& client) {
    (void)client;
    RECT hr = L.header;
    ui::FillRect(g, hr, Gdiplus::Color(252, 255, 255, 255));
    RECT line = R(0, 75, 880, 1);
    ui::FillRect(g, line, ui::kBorder);

    // logo
    if (g_logo) {
        RECT dst = R(22, 20, 36, 36);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.DrawImage(g_logo, Gdiplus::Rect(dst.left, dst.top,
                                          dst.right - dst.left, dst.bottom - dst.top));
    }

    RECT t1 = R(70, 14, 300, 28);
    DrawTextAt(g, L"filexfer", t1, g_fTitle, ui::kText);
    RECT t2 = R(71, 42, 300, 20);
    DrawTextAt(g, L"大文件点对点传输", t2, g_fSmall, ui::kMuted);
}

static void DrawProgressBar(Gdiplus::Graphics& g, const RECT& rc, int pct, bool active) {
    int r = rc.bottom - rc.top;
    ui::FillRound(g, rc, r / 2, Gdiplus::Color(255, 226, 232, 240));
    if (pct > 0) {
        RECT f = rc;
        f.right = rc.left + (rc.right - rc.left) * pct / 100;
        if (f.right - f.left < r) f.right = f.left + r;
        if (f.right > rc.right) f.right = rc.right;
        ui::FillRound(g, f, r / 2, active ? ui::kAccent : ui::kSuccess);
    }
}

static void DrawSendPanel(Gdiplus::Graphics& g) {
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
    DrawTextAt(g, L"地址", L.addrMode, g_fTiny, ui::kFaint, ui::HRight);

    // 卡片 3：日志
    DrawCard(g, L.s3);
    DrawTextAt(g, L"运行日志", L.logLabel, g_fSmall, ui::kMuted);
}

static void DrawReceivePanel(Gdiplus::Graphics& g) {
    DrawCard(g, L.r1);
    DrawTextAt(g, L"对方地址", L.r1Label, g_fSmall, ui::kMuted);
    ui::DrawInputBox(g, L.addrBox, GetFocus() == hAddrEdit);

    DrawCard(g, L.r2);
    DrawTextAt(g, L"文件列表", L.r2Label, g_fSmall, ui::kMuted);

    DrawCard(g, L.r3);
    DrawTextAt(g, L"保存到", L.outLabel, g_fSmall, ui::kMuted, ui::HRight);
    ui::DrawInputBox(g, L.outBox, false);

    DrawProgressBar(g, L.progress, g_progressPct, true);
    DrawTextAt(g, g_statusText, L.statusText, g_fSmall, ui::kMuted);
}

// 32bpp 画布 + 预乘 alpha + AlphaBlend：
// 支持半透明卡片和窗口亚克力（不支持的机器上自动退化为不透明）
static void PaintAll(HDC hdc) {
    RECT client; GetClientRect(g_hwnd, &client);
    int w = client.right, h = client.bottom;
    if (w <= 0 || h <= 0) return;

    static HBITMAP s_bmp = nullptr;
    static HDC     s_mem = nullptr;
    static void*   s_bits = nullptr;
    static int     s_w = 0, s_h = 0;

    if (!s_mem) s_mem = CreateCompatibleDC(hdc);
    if (!s_bmp || s_w != w || s_h != h) {
        if (s_bmp) { DeleteObject(s_bmp); s_bmp = nullptr; }
        BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;          // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        s_bmp = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &s_bits, nullptr, 0);
        s_w = w; s_h = h;
        if (!s_bmp || !s_bits) return;
    }

    int stride = w * 4;
    memset(s_bits, 0, (size_t)stride * (size_t)h);

    {
        Gdiplus::Bitmap surf(w, h, stride, PixelFormat32bppPARGB, (BYTE*)s_bits);
        Gdiplus::Graphics g(&surf);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.SetCompositingMode(Gdiplus::CompositingModeSourceOver);

        DrawBackground(g, client);
        DrawHeader(g, client);
        if (g_mode == 0) DrawSendPanel(g);
        else DrawReceivePanel(g);
    }

    // 窗口本身不做透明（各系统 DWM 合成差异太大），统一 alpha=255 后直接贴图
    {
        BYTE* p = (BYTE*)s_bits;
        for (int y = 0; y < h; ++y) {
            BYTE* row = p + (size_t)y * (size_t)stride;
            for (int x = 0; x < w; ++x, row += 4) row[3] = 255;
        }
    }
    HGDIOBJ old = SelectObject(s_mem, s_bmp);
    BitBlt(hdc, 0, 0, w, h, s_mem, 0, 0, SRCCOPY);
    SelectObject(s_mem, old);
}

// ------------------------- 自绘按钮 -------------------------
enum BtnKind { BK_PRIMARY, BK_SECONDARY, BK_SEG, BK_TOGGLE, BK_CHECK };

static BtnKind KindOf(int id) {
    switch (id) {
        case IDC_BTN_START:   return BK_PRIMARY;
        case IDC_BTN_CONNECT: return BK_PRIMARY;
        case IDC_BTN_DL:      return BK_PRIMARY;
        case IDC_BTN_BROWSE:  return BK_SECONDARY;
        case IDC_BTN_OUT:     return BK_SECONDARY;
        case IDC_BTN_COPY:    return BK_SECONDARY;
        case IDC_BTN_OPEN:    return BK_SECONDARY;
        case IDC_BTN_HIST:    return BK_SECONDARY;
        case IDC_BTN_BG:      return BK_SECONDARY;
        case IDC_BTN_ALL:     return BK_TOGGLE;
        case IDC_ADDRMODE:    return BK_TOGGLE;
        case IDC_CHK_VERIFY:  return BK_CHECK;
        case IDC_BTN_SEND:
        case IDC_BTN_RECV:    return BK_SEG;
        default:              return BK_SECONDARY;
    }
}

static const wchar_t* IconOf(int id) {
    switch (id) {
        case IDC_BTN_BROWSE:
        case IDC_BTN_OPEN:    return L"\xE8B7";   // folder
        case IDC_BTN_COPY:    return L"\xE8C8";   // copy
        case IDC_BTN_CONNECT: return L"\xE71B";   // link
        case IDC_BTN_DL:      return L"\xE896";   // download
        case IDC_BTN_START:   return L"\xE768";   // play
        case IDC_BTN_SEND:    return L"\xE898";   // upload
        case IDC_BTN_RECV:    return L"\xE896";   // download
        case IDC_BTN_ALL:     return L"\xE73E";   // check
        case IDC_ADDRMODE:    return L"\xE774";   // globe
        case IDC_BTN_HIST:    return L"\xE81C";   // history
        case IDC_BTN_BG:      return L"\xE790";   // color
        default:              return nullptr;
    }
}

static void DrawButtonGdi(const DRAWITEMSTRUCT* dis) {
    HWND h = dis->hwndItem;
    int id = (int)dis->CtlID;
    RECT rc = dis->rcItem;
    BtnKind kind = KindOf(id);

    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool hover = (g_hoverBtn == h) && !disabled;

    wchar_t buf[256] = {0};
    GetWindowTextW(h, buf, 256);
    std::wstring label(buf);

    Gdiplus::Graphics g(dis->hDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    // 背景（父窗口已经画好了卡片，这里只清成透明色不行，先填父背景）
    ui::FillRound(g, rc, S(kind == BK_SEG ? 9 : 8), ui::kCard);
    RECT fill = rc;

    Gdiplus::Color bg = ui::kCard;
    Gdiplus::Color fg = ui::kText;
    Gdiplus::Color border = ui::kBorder;

    if (kind == BK_PRIMARY) {
        if (disabled)      { bg = Gdiplus::Color(255, 191, 219, 254); fg = Gdiplus::Color(255, 255, 255, 255); border = bg; }
        else if (g_serverRunning && id == IDC_BTN_START) {
            bg = pressed ? Gdiplus::Color(255, 254, 226, 226) : ui::kCard;
            fg = ui::kDanger;
            border = ui::kDanger;
            label = L"停止分享";
        }
        else if (pressed)  { bg = ui::kAccentHov; fg = Gdiplus::Color(255, 255, 255, 255); border = bg; }
        else if (hover)    { bg = ui::kAccentHov; fg = Gdiplus::Color(255, 255, 255, 255); border = bg; }
        else               { bg = ui::kAccent;    fg = Gdiplus::Color(255, 255, 255, 255); border = bg; }
        if (!(g_serverRunning && id == IDC_BTN_START)) fill = rc;
    } else if (kind == BK_SECONDARY) {
        if (disabled) { bg = ui::kCardAlt; fg = ui::kFaint; border = ui::kBorder; }
        else if (pressed) { bg = Gdiplus::Color(255, 226, 232, 240); }
        else if (hover)   { bg = Gdiplus::Color(255, 248, 250, 252); border = Gdiplus::Color(255, 203, 213, 225); }
    } else if (kind == BK_TOGGLE) {
        bg = ui::kCard;
        fg = ui::kMuted;
        border = ui::kBorder;
        if (hover) { bg = Gdiplus::Color(255, 248, 250, 252); fg = ui::kText; }
        if (pressed) bg = Gdiplus::Color(255, 241, 245, 249);
    } else if (kind == BK_SEG) {
        bool active = (id == IDC_BTN_SEND) ? (g_mode == 0) : (g_mode == 1);
        if (active) {
            bg = ui::kCard;
            fg = ui::kAccent;
            border = ui::kAccent;
        } else {
            bg = Gdiplus::Color(255, 241, 245, 249);
            fg = ui::kMuted;
            border = Gdiplus::Color(255, 241, 245, 249);
            if (hover) { bg = Gdiplus::Color(255, 232, 238, 246); fg = ui::kText; border = bg; }
        }
        if (pressed && !active) { bg = Gdiplus::Color(255, 226, 232, 240); border = bg; }
    }

    if (kind == BK_CHECK) {
        // 复选框：方框 + 勾
        int box = S(18);
        RECT cb;
        cb.left = rc.left;
        cb.top = (rc.top + rc.bottom) / 2 - box / 2;
        cb.right = cb.left + box;
        cb.bottom = cb.top + box;
        ui::FillRound(g, cb, S(4), g_verify ? ui::kAccent : ui::kCard);
        ui::StrokeRound(g, cb, S(4), g_verify ? ui::kAccent : Gdiplus::Color(255, 203, 213, 225), 1.4f);
        if (g_verify) {
            RECT gi = cb;
            DrawTextAt(g, ui::Glyph(ui::kGlyphCheck), gi, g_fIcon, Gdiplus::Color(255, 255, 255, 255),
                       ui::HCenter);
        }
        RECT tr = rc;
        tr.left = cb.right + S(8);
        DrawTextAt(g, label, tr, g_fBody, g_verify ? ui::kText : ui::kMuted);
        return;
    }

    ui::FillRound(g, fill, S(kind == BK_SEG ? 9 : 8), bg);
    if (border.GetValue() != bg.GetValue())
        ui::StrokeRound(g, fill, S(kind == BK_SEG ? 9 : 8), border, 1.2f);

    // 图标 + 文字整体居中（图标用正方形盒中心对齐，修正边缘/上下错位）
    const wchar_t* iconCh = IconOf(id);
    Gdiplus::Font* textFont = (kind == BK_SEG) ? g_fBold : g_fBody;
    Gdiplus::RectF tbox(0, 0, 0, 0);
    if (!label.empty())
        g.MeasureString(label.c_str(), (INT)label.size(), textFont, Gdiplus::PointF(0, 0), &tbox);

    float iconBox = (float)S(20);
    float gap = iconCh ? (float)S(5) : 0.0f;
    float totalW = tbox.Width + (iconCh ? iconBox + gap : 0.0f);
    float x = (float)rc.left + ((float)(rc.right - rc.left) - totalW) / 2.0f;
    float cy = (float)(rc.top + rc.bottom) / 2.0f;

    if (iconCh) {
        RECT ir;
        ir.left   = (LONG)floorf(x);
        ir.right  = (LONG)floorf(x + iconBox);
        ir.top    = (LONG)floorf(cy - iconBox / 2.0f);
        ir.bottom = (LONG)floorf(cy + iconBox / 2.0f);
        if (id == IDC_BTN_SEND || id == IDC_BTN_RECV)
            DrawArrowIcon(g, ir, id == IDC_BTN_SEND, fg);
        else
            DrawGlyphAt(g, iconCh, ir, g_fIconBig, fg);
        x += iconBox + gap;
    }
    if (!label.empty()) {
        RECT tr;
        tr.left   = (LONG)floorf(x);
        tr.right  = (LONG)floorf(x + tbox.Width + (float)S(2));
        tr.top    = (LONG)floorf(cy - tbox.Height / 2.0f);
        tr.bottom = (LONG)floorf(cy + tbox.Height / 2.0f);
        DrawTextAt(g, label, tr, textFont, fg);
    }
}

// ============================================================
//  托盘
// ============================================================
static void TrayAdd() {
    if (g_trayAdded) return;
    memset(&g_nid, 0, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                    GetSystemMetrics(SM_CXSMICON),
                                    GetSystemMetrics(SM_CYSMICON), 0);
    if (!g_nid.hIcon) g_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wcscpy(g_nid.szTip, L"filexfer · 大文件互传");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    g_trayAdded = true;
}

static void TrayRemove() {
    if (!g_trayAdded) return;
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_trayAdded = false;
}

static void TrayBalloon(const wchar_t* title, const wchar_t* text) {
    if (!g_trayAdded) return;
    g_nid.uFlags |= NIF_INFO;
    wcscpy(g_nid.szInfoTitle, title);
    wcscpy(g_nid.szInfo, text);
    g_nid.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    g_nid.uFlags &= ~NIF_INFO;
}

static void ShowMainWindow() {
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}

static void HideToTray() {
    ShowWindow(g_hwnd, SW_HIDE);
    if (!g_trayTipShown) {
        g_trayTipShown = true;
        if (g_trayAdded) {
            g_nid.uFlags |= NIF_INFO;
            wcscpy(g_nid.szInfoTitle, L"filexfer 还在后台运行");
            wcscpy(g_nid.szInfo, L"关闭窗口不会退出程序。双击托盘图标可以重新打开，"
                                L"右键可以退出。分享和下载会继续。");
            g_nid.dwInfoFlags = NIIF_INFO;
            Shell_NotifyIconW(NIM_MODIFY, &g_nid);
            g_nid.uFlags &= ~NIF_INFO;
        }
    }
}

static void TrayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | MF_DEFAULT, ID_TRAY_SHOW, L"显示主界面");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (g_serverRunning)
        AppendMenuW(m, MF_STRING, ID_TRAY_TOGGLE, L"停止分享");
    else if (!g_share.empty())
        AppendMenuW(m, MF_STRING, ID_TRAY_TOGGLE, L"继续分享");
    else
        AppendMenuW(m, MF_STRING | MF_GRAYED, ID_TRAY_TOGGLE, L"开始分享");

    if (g_mode == 1)
        AppendMenuW(m, MF_STRING, ID_TRAY_OPENDIR, L"打开保存目录");
    else
        AppendMenuW(m, MF_STRING, ID_TRAY_OPENDIR, L"打开分享目录");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_TRAY_EXIT, L"退出 filexfer");

    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN,
                   pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    PostMessage(g_hwnd, WM_NULL, 0, 0);
}

// ============================================================
//  业务动作
// ============================================================
static void UpdateUrl() {
    g_url.clear();
    if (!g_serverRunning) return;
    std::string ip = PickHostForShare();
    std::wstring u = UrlFor(ip);
    if (!u.empty()) g_url = w_to_u8(u);
}

// 地址选择按钮上的文字
static void SyncAddrButton() {
    if (!hAddrMode) return;
    std::wstring t = L"自动";
    if (g_addrMode > 0 && g_addrMode <= (int)g_addrs.size())
        t = KindLabel(g_addrs[g_addrMode - 1].kind);
    SetWindowTextW(hAddrMode, t.c_str());
    InvalidateRect(hAddrMode, nullptr, FALSE);
}

// 弹出"分享地址"菜单：自动 / 局域网 / 内网穿透 / IPv6
static void ShowAddrMenu() {
    RefreshAddrs();
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (g_addrMode == 0 ? MF_CHECKED : 0), 1, L"自动选择（推荐）");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < g_addrs.size(); ++i) {
        std::wstring text = std::wstring(KindLabel(g_addrs[i].kind)) + L"   " + u8_to_w(g_addrs[i].ip);
        AppendMenuW(m, MF_STRING | (g_addrMode == (int)i + 1 ? MF_CHECKED : 0),
                    (UINT_PTR)(100 + i), text.c_str());
    }
    if (g_addrs.empty())
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"（没有找到可用地址）");

    RECT r; GetWindowRect(hAddrMode, &r);
    POINT pt = { r.left, r.bottom };
    int cmd = (int)TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD,
                                  pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);

    int newMode = g_addrMode;
    if (cmd >= 100) {
        size_t i = (size_t)(cmd - 100);
        newMode = (i < g_addrs.size()) ? (int)i + 1 : 0;
    } else if (cmd == 1) {
        newMode = 0;
    } else {
        return;
    }
    if (newMode == g_addrMode) return;
    g_addrMode = newMode;
    SaveConfig();
    SyncAddrButton();
    if (g_serverRunning) {
        UpdateUrl();
        std::wstring u = u8_to_w(g_url);
        log_w(L"已切换分享地址：" + (u.empty() ? std::wstring(L"—") : u));
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

// 弹出"历史地址"菜单（收藏的对方 IP）
static void ShowHostMenu() {
    HMENU m = CreatePopupMenu();
    size_t n = (g_hosts.size() < 20) ? g_hosts.size() : 20;
    if (n == 0) {
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"（还没有连接过任何地址）");
    } else {
        for (size_t i = 0; i < n; ++i) {
            std::wstring t = u8_to_w(g_hosts[i]);
            AppendMenuW(m, MF_STRING, (UINT_PTR)(200 + i), t.c_str());
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 999, L"清空历史");
    }
    RECT r; GetWindowRect(hHistBtn, &r);
    POINT pt = { r.left, r.bottom };
    int cmd = (int)TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD,
                                  pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);

    if (cmd >= 200 && cmd < 200 + 100) {
        size_t i = (size_t)(cmd - 200);
        if (i < g_hosts.size()) SetWindowTextW(hAddrEdit, u8_to_w(g_hosts[i]).c_str());
    } else if (cmd == 999) {
        g_hosts.clear();
        SaveConfig();
        log_w(L"已清空历史地址");
    }
}

// 选择自定义背景图
static void PickBackground() {
    wchar_t buf[1024] = {0};
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"图片\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp\0所有文件\0*.*\0\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = L"选择背景图片";
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;
    g_bgPath = buf;
    LoadBackgroundImage();
    SaveConfig();
    if (g_bgImage) log_w(L"已设置背景图片");
    else log_w(L"背景图片无法读取，已恢复默认");
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

// 外观菜单
static void ShowAppearanceMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_APP_BG_PICK, L"选择背景图片…");
    AppendMenuW(m, MF_STRING | (g_bgPath.empty() ? MF_GRAYED : 0), ID_APP_BG_CLEAR, L"清除背景图片");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"重新检测本机地址");
    RECT r; GetWindowRect(hBgBtn, &r);
    POINT pt = { r.left, r.bottom };
    int cmd = (int)TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD,
                                  pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    if (cmd == ID_APP_BG_PICK) {
        PickBackground();
    } else if (cmd == ID_APP_BG_CLEAR) {
        g_bgPath.clear();
        LoadBackgroundImage();
        SaveConfig();
        InvalidateRect(g_hwnd, nullptr, FALSE);
        log_w(L"已清除背景图片");
    } else if (cmd == 3) {
        RefreshAddrs();
        SyncAddrButton();
        UpdateUrl();
        InvalidateRect(g_hwnd, nullptr, FALSE);
        log_w(L"已重新检测本机地址，共 " + std::to_wstring(g_addrs.size()) + L" 个可用");
    }
}

static void SetStatus(const std::wstring& s) {
    g_statusText = s;
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static std::wstring FirstShareFolder() {
    for (const auto& it : g_share) {
        if (it.isDir) return it.path.wstring();
    }
    if (!g_share.empty()) return g_share[0].path.parent_path().wstring();
    return L"";
}

static void StartServer() {
    if (g_share.empty()) {
        MessageBoxW(g_hwnd, L"请先添加要分享的文件夹或文件", L"提示", MB_ICONINFORMATION);
        return;
    }
    RebuildShareIndex();

    std::vector<ShareFile> idx;
    ShareSnapshot(idx);
    if (idx.empty()) {
        MessageBoxW(g_hwnd, L"分享内容里没有可发送的文件", L"提示", MB_ICONWARNING);
        return;
    }

    wchar_t pbuf[16] = {0};
    GetWindowTextW(hPortEdit, pbuf, 16);
    int port = _wtoi(pbuf);
    if (port <= 0 || port > 65535) {
        MessageBoxW(g_hwnd, L"端口不合法", L"提示", MB_ICONWARNING);
        return;
    }

    g_port = port;

    SOCKET ls = INVALID_SOCKET;
    if (!make_listen(port, ls)) {
        MessageBoxW(g_hwnd, L"无法监听该端口（可能被占用，或需要管理员权限）", L"启动失败",
                    MB_ICONERROR);
        return;
    }
    g_listenSock = ls;
    g_serverRunning = true;
    g_srvThread = CreateThread(nullptr, 0, server_thread, nullptr, 0, nullptr);

    // 列表保持可用，只是不能增删
    EnableWindow(hAddDirBtn, FALSE);
    EnableWindow(hAddFileBtn, FALSE);
    EnableWindow(hRemoveBtn, FALSE);
    EnableWindow(hClearBtn, FALSE);
    EnableWindow(hPortEdit, FALSE);

    // 重新枚举本机地址（GetAdaptersAddresses，过滤虚拟网卡），选一个可用的
    RefreshAddrs();
    if (g_addrMode > (int)g_addrs.size()) g_addrMode = 0;
    SyncAddrButton();
    UpdateUrl();

    u64 total = 0;
    for (const auto& f : idx) total += f.size;
    log_w(L"已开始分享：" + std::to_wstring(g_share.size()) + L" 项，共 " +
          std::to_wstring(idx.size()) + L" 个文件（" + u8_to_w(human_size(total)) +
          L"），端口 " + std::to_wstring(port));

    if (g_addrs.empty()) {
        log_w(L"警告：没有找到可用的本机地址，请检查网络连接");
    } else {
        for (const auto& a : g_addrs)
            log_w(std::wstring(L"可用地址 · ") + KindLabel(a.kind) + L"：" + UrlFor(a.ip));
    }
    if (!g_url.empty())
        log_w(L"当前分享地址：" + u8_to_w(g_url) + L"（可点「地址」按钮切换）");
    log_w(L"把地址发给朋友，用浏览器打开就能下载");

    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void StopServer() {
    if (!g_serverRunning) return;
    g_serverRunning = false;
    if (g_listenSock != INVALID_SOCKET) { closesocket(g_listenSock); g_listenSock = INVALID_SOCKET; }
    if (g_srvThread) { WaitForSingleObject(g_srvThread, 2000); CloseHandle(g_srvThread); g_srvThread = nullptr; }

    // 列表可用
    EnableWindow(hAddDirBtn, TRUE);
    EnableWindow(hAddFileBtn, TRUE);
    EnableWindow(hRemoveBtn, TRUE);
    EnableWindow(hClearBtn, TRUE);
    EnableWindow(hPortEdit, TRUE);
    log_w(L"已停止分享");
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void CopyText(const std::wstring& s) {
    if (s.empty()) return;
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* p = GlobalLock(h);
        if (p) { memcpy(p, s.c_str(), bytes); GlobalUnlock(h); SetClipboardData(CF_UNICODETEXT, h); }
    }
    CloseClipboard();
}

static std::string PickFolder(HWND owner, const wchar_t* title) {
    BROWSEINFOW bi; memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = owner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return "";
    wchar_t path[MAX_PATH] = {0};
    bool ok = SHGetPathFromIDListW(pidl, path) != FALSE;
    CoTaskMemFree(pidl);
    return ok ? w_to_u8(path) : "";
}

static bool ParseAddr(const std::wstring& in, std::string& host, int& port) {
    std::wstring s = in;
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    if (s.empty()) return false;

    if (s.rfind(L"http://", 0) == 0) s = s.substr(7);
    else if (s.rfind(L"https://", 0) == 0) s = s.substr(8);

    size_t slash = s.find(L'/');
    if (slash != std::wstring::npos) s = s.substr(0, slash);

    port = kDefaultPort;
    std::wstring hostw;

    if (!s.empty() && s.front() == L'[') {
        size_t rb = s.find(L']');
        if (rb == std::wstring::npos) return false;
        hostw = s.substr(1, rb - 1);
        if (rb + 1 < s.size() && s[rb + 1] == L':') {
            std::wstring pw = s.substr(rb + 2);
            if (!pw.empty()) port = _wtoi(pw.c_str());
        }
    } else {
        size_t colons = (size_t)std::count(s.begin(), s.end(), L':');
        if (colons > 1) {
            hostw = s;
        } else if (colons == 1) {
            size_t colon = s.find(L':');
            hostw = s.substr(0, colon);
            std::wstring pw = s.substr(colon + 1);
            if (!pw.empty()) port = _wtoi(pw.c_str());
        } else {
            hostw = s;
        }
    }
    if (hostw.empty()) return false;
    host = w_to_u8(hostw);
    return !host.empty() && port > 0 && port < 65536;
}

// 远程列表的显示模型：顶部是"文件夹"快捷行（勾一下=整包下载），下面是所有文件行
struct RemoteRow {
    bool        isFile;
    size_t      fileIdx;   // 文件行 => g_remote 下标
    std::string prefix;    // 文件夹行 => 以 / 结尾的前缀
    u64         size;
    std::wstring label;
};
static std::vector<RemoteRow> g_rows;
static std::vector<int> g_rowOfFile;    // g_remote 下标 -> 列表行号

static void FillRemoteList() {
    g_rows.clear();
    g_rowOfFile.assign(g_remote.size(), -1);
    ListView_DeleteAllItems(hFiles);

    // 1) 顶层文件夹（勾选它 = 下载整个文件夹）
    std::vector<std::string> dirs;
    for (const auto& e : g_remote) {
        size_t p = e.rel.find('/');
        if (p == std::string::npos) continue;
        std::string d = e.rel.substr(0, p);
        if (std::find(dirs.begin(), dirs.end(), d) == dirs.end()) dirs.push_back(d);
    }
    std::sort(dirs.begin(), dirs.end());

    for (const auto& d : dirs) {
        RemoteRow r;
        r.isFile = false;
        r.fileIdx = 0;
        r.prefix = d + "/";
        r.size = 0;
        size_t cnt = 0;
        for (const auto& e : g_remote) {
            if (e.rel.rfind(r.prefix, 0) == 0) { r.size += e.size; ++cnt; }
        }
        r.label = L"[文件夹] " + u8_to_w(d) + L"   (" + std::to_wstring(cnt) + L" 个文件)";
        g_rows.push_back(r);
    }

    // 2) 所有文件
    for (size_t i = 0; i < g_remote.size(); ++i) {
        RemoteRow r;
        r.isFile = true;
        r.fileIdx = i;
        r.size = g_remote[i].size;
        r.label = u8_to_w(g_remote[i].rel);
        g_rowOfFile[i] = (int)g_rows.size();
        g_rows.push_back(r);
    }

    // 3) 填进 ListView
    for (size_t i = 0; i < g_rows.size(); ++i) {
        LVITEMW it; memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = (int)i;
        it.lParam = (LPARAM)i;
        it.pszText = (LPWSTR)g_rows[i].label.c_str();
        ListView_InsertItem(hFiles, &it);

        std::wstring sz = u8_to_w(g_rows[i].isFile ? human_size(g_rows[i].size)
                                                   : human_size(g_rows[i].size));
        ListView_SetItemText(hFiles, (int)i, 1, (LPWSTR)sz.c_str());
        ListView_SetItemText(hFiles, (int)i, 2, (LPWSTR)(g_rows[i].isFile ? L"未下载" : L"文件夹"));
    }
    ListView_SetItemState(hFiles, (UINT)-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
}

static void StartDownload() {
    if (g_remote.empty()) {
        MessageBoxW(g_hwnd, L"请先连接对方", L"提示", MB_ICONINFORMATION);
        return;
    }
    if (InterlockedCompareExchange(&g_dlActive, 1, 1)) {
        MessageBoxW(g_hwnd, L"正在下载中", L"提示", MB_ICONINFORMATION);
        return;
    }

    // 收集勾选：文件夹行 => 其下全部文件；文件行 => 该文件
    std::vector<char> picked(g_remote.size(), 0);
    int n = ListView_GetItemCount(hFiles);
    for (int i = 0; i < n; ++i) {
        if (!ListView_GetCheckState(hFiles, i)) continue;
        if (i < 0 || i >= (int)g_rows.size()) continue;
        const RemoteRow& r = g_rows[i];
        if (r.isFile) {
            if (r.fileIdx < g_remote.size()) picked[r.fileIdx] = 1;
        } else {
            for (size_t k = 0; k < g_remote.size(); ++k)
                if (g_remote[k].rel.rfind(r.prefix, 0) == 0) picked[k] = 1;
        }
    }

    std::vector<Entry> sel;
    std::vector<size_t> selIdx;
    u64 batchTotal = 0;
    for (size_t k = 0; k < g_remote.size(); ++k) {
        if (!picked[k]) continue;
        sel.push_back(g_remote[k]);
        selIdx.push_back(k);
        batchTotal += g_remote[k].size;
    }
    if (sel.empty()) {
        MessageBoxW(g_hwnd, L"请先勾选要下载的文件或文件夹（点最左边的方框）", L"提示", MB_ICONINFORMATION);
        return;
    }

    wchar_t out[MAX_PATH] = {0};
    GetWindowTextW(hOutEdit, out, MAX_PATH);
    std::wstring outW(out);
    if (outW.empty()) { MessageBoxW(g_hwnd, L"请选择保存目录", L"提示", MB_ICONINFORMATION); return; }

    DlCtx* ctx = new DlCtx();
    ctx->files = sel;
    ctx->idxs = selIdx;
    ctx->out = fs::path(outW);
    ctx->verify = g_verify;
    ctx->host = g_remoteHost;
    ctx->port = g_remotePort;

    InterlockedExchange(&g_dlActive, 1);
    EnterCriticalSection(&g_dlcs);
    g_dlDone = 0; g_dlTotal = 0; g_dlSpeed = 0; g_dlIndex = 0; g_dlCount = (int)sel.size();
    g_batchDoneAcc = 0; g_batchTotal = batchTotal;
    LeaveCriticalSection(&g_dlcs);

    g_progressPct = 0;
    EnableWindow(hDlBtn, FALSE);
    SetStatus(L"准备开始...");
    HANDLE h = CreateThread(nullptr, 0, download_thread, ctx, 0, nullptr);
    if (h) CloseHandle(h);
    else {
        InterlockedExchange(&g_dlActive, 0);
        EnableWindow(hDlBtn, TRUE);
        delete ctx;
    }
}

// ============================================================
//  定时刷新
// ============================================================
static void DrainLog() {
    std::deque<std::wstring> items;
    EnterCriticalSection(&g_cs);
    items.swap(g_logq);
    LeaveCriticalSection(&g_cs);
    if (items.empty()) return;

    int n = ListView_GetItemCount(hLog);
    for (auto& s : items) {
        std::wstring timepart = s, msg;
        size_t p = s.find(L"] ");
        if (p != std::wstring::npos) {
            timepart = s.substr(1, p - 1);
            msg = s.substr(p + 2);
        }
        LVITEMW it; memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = n++;
        it.pszText = (LPWSTR)timepart.c_str();
        ListView_InsertItem(hLog, &it);
        ListView_SetItemText(hLog, it.iItem, 1, (LPWSTR)msg.c_str());
    }
    while (ListView_GetItemCount(hLog) > 800) ListView_DeleteItem(hLog, 0);
    ListView_SetItemState(hLog, (UINT)-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(hLog, ListView_GetItemCount(hLog) - 1, FALSE);
}

static void UpdateProgressUi() {
    if (!InterlockedCompareExchange(&g_dlActive, 1, 1)) return;

    u64 done = 0, total = 0, bacc = 0, btot = 0;
    double sp = 0;
    int idx = 0, cnt = 0;
    EnterCriticalSection(&g_dlcs);
    done = g_dlDone; total = g_dlTotal; sp = g_dlSpeed;
    idx = g_dlIndex; cnt = g_dlCount;
    bacc = g_batchDoneAcc; btot = g_batchTotal;
    LeaveCriticalSection(&g_dlcs);

    // 整体进度 = 已完成文件的字节 + 当前文件已下载字节
    u64 bdone = bacc + done;
    if (btot && bdone > btot) bdone = btot;
    int pct = 0;
    if (btot) pct = (int)(bdone * 100 / btot);
    else if (total) pct = (int)(done * 100 / total);
    if (pct > 100) pct = 100;
    g_progressPct = pct;

    // 剩余时间
    std::wstring eta;
    if (sp > 1024.0 && btot > bdone) {
        double secs = (double)(btot - bdone) / sp;
        wchar_t eb[64];
        if (secs >= 3600.0)      swprintf(eb, 64, L"剩 %.1f 小时", secs / 3600.0);
        else if (secs >= 60.0)   swprintf(eb, 64, L"剩 %d 分 %d 秒", (int)(secs / 60), (int)secs % 60);
        else                     swprintf(eb, 64, L"剩 %.0f 秒", secs);
        eta = eb;
    }

    // 注意：宽字符 printf 里必须用 %ls 传 wchar_t*，用 %s 在 MinGW 的 ISO 语义下会当成
    // char* 解析，输出乱码（这个 bug 之前表现为“6 / 2 · 8/s iR”）
    std::wstring sDone = u8_to_w(human_size(bdone));
    std::wstring sTotal = u8_to_w(human_size(btot));
    std::wstring sSpeed = u8_to_w(human_size((u64)sp));

    wchar_t buf[512];
    swprintf(buf, 512, L"第 %d/%d 个 · 整体 %d%% · %ls / %ls · %ls/s%ls%ls",
             idx, cnt > 0 ? cnt : 1, pct,
             sDone.c_str(), sTotal.c_str(), sSpeed.c_str(),
             eta.empty() ? L"" : L" · ",
             eta.empty() ? L"" : eta.c_str());
    g_statusText = buf;

    InvalidateRect(g_hwnd, &L.progress, FALSE);
    InvalidateRect(g_hwnd, &L.statusText, FALSE);
}

static void UpdateHover() {
    HWND btns[] = { hSegSend, hSegRecv, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn,
                    hShareBtn, hCopyBtn, hConnectBtn, hAllBtn, hOutBtn, hDlBtn,
                    hVerifyBtn, hOpenBtn };
    POINT pt; GetCursorPos(&pt);
    HWND found = nullptr;
    for (HWND b : btns) {
        if (!b || !IsWindowVisible(b) || !IsWindowEnabled(b)) continue;
        RECT r; GetWindowRect(b, &r);
        if (PtInRect(&r, pt)) { found = b; break; }
    }
    if (found != g_hoverBtn) {
        HWND oldH = g_hoverBtn;
        g_hoverBtn = found;
        if (oldH) InvalidateRect(oldH, nullptr, FALSE);
        if (found) InvalidateRect(found, nullptr, FALSE);
    }
}

// ============================================================
//  窗口过程
// ============================================================
static void CreateControls();
static void ApplyMode();

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        BuildLayout();
        CreateControls();
        SetTimer(hwnd, TIMER_UI, 200, nullptr);
        SetTimer(hwnd, TIMER_HOVER, 80, nullptr);
        break;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        PaintAll(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DRAWITEM:
        DrawButtonGdi((const DRAWITEMSTRUCT*)lParam);
        return TRUE;

    case WM_TIMER:
        if (wParam == TIMER_UI) {
            DrainLog();
            UpdateProgressUi();
        } else if (wParam == TIMER_HOVER) {
            UpdateHover();
        }
        break;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        switch (id) {
        case IDC_BTN_SEND: g_mode = 0; ApplyMode(); InvalidateRect(hwnd, nullptr, FALSE); break;
        case IDC_BTN_RECV: g_mode = 1; ApplyMode(); InvalidateRect(hwnd, nullptr, FALSE); break;

        case IDC_ADDRMODE:
            ShowAddrMenu();
            break;
        case IDC_BTN_BG:
            ShowAppearanceMenu();
            break;
        case IDC_BTN_HIST:
            ShowHostMenu();
            break;

        case IDC_BTN_START:
            if (g_serverRunning) StopServer();
            else StartServer();
            break;

        case IDC_BTN_COPY:
            if (g_url.empty()) {
                MessageBoxW(hwnd, L"还没有开始分享，没有可复制的地址", L"提示", MB_ICONINFORMATION);
            } else {
                CopyText(u8_to_w(g_url));
                MessageBoxW(hwnd, (L"地址已复制：\r\n\r\n" + u8_to_w(g_url)).c_str(),
                            L"已复制", MB_ICONINFORMATION);
            }
            break;

        case IDC_BTN_ADDFOLDER: {
            if (g_serverRunning) break;
            std::string p = PickFolder(hwnd, L"选择要分享的文件夹");
            if (!p.empty()) AddShareItem(u8_to_w(p), true);
            break;
        }
        case IDC_BTN_ADDFILE: {
            if (g_serverRunning) break;
            auto files = PickFiles(hwnd);
            for (auto& f : files) AddShareItem(u8_to_w(f), false);
            break;
        }
        case IDC_BTN_REMOVE: {
            if (g_serverRunning) break;
            std::vector<int> sel;
            int n = ListView_GetItemCount(hShareList);
            for (int i = 0; i < n; ++i) {
                if (ListView_GetItemState(hShareList, i, LVIS_SELECTED) & LVIS_SELECTED)
                    sel.push_back(i);
            }
            if (sel.empty()) {
                MessageBoxW(hwnd, L"请先在列表里点选要移除的项", L"提示", MB_ICONINFORMATION);
                break;
            }
            for (auto it = sel.rbegin(); it != sel.rend(); ++it) {
                if (*it >= 0 && *it < (int)g_share.size())
                    g_share.erase(g_share.begin() + *it);
            }
            RebuildShareIndex();
            FillShareList();
            break;
        }
        case IDC_BTN_CLEAR:
            if (g_serverRunning) break;
            g_share.clear();
            RebuildShareIndex();
            FillShareList();
            break;

        case IDC_BTN_CONNECT: {
            wchar_t buf[512] = {0};
            GetWindowTextW(hAddrEdit, buf, 512);
            std::string host; int port = kDefaultPort;
            if (!ParseAddr(buf, host, port)) {
                MessageBoxW(hwnd, L"地址格式不对，正确写法类似：\n100.64.0.1:7801 或 http://192.168.1.5:7801",
                            L"提示", MB_ICONWARNING);
                break;
            }
            log_w(L"正在连接 " + u8_to_w(host) + L":" + std::to_wstring(port) + L" ...");
            ListCtx* ctx = new ListCtx(); ctx->host = host; ctx->port = port;
            HANDLE h = CreateThread(nullptr, 0, list_thread, ctx, 0, nullptr);
            if (h) CloseHandle(h); else delete ctx;
            break;
        }
        case IDC_BTN_ALL: {
            int n = ListView_GetItemCount(hFiles);
            bool allChecked = n > 0;
            for (int i = 0; i < n; ++i) if (!ListView_GetCheckState(hFiles, i)) { allChecked = false; break; }
            for (int i = 0; i < n; ++i) ListView_SetCheckState(hFiles, i, allChecked ? FALSE : TRUE);
            break;
        }
        case IDC_BTN_OUT: {
            std::string p = PickFolder(hwnd, L"选择保存到哪个文件夹");
            if (!p.empty()) SetWindowTextW(hOutEdit, u8_to_w(p).c_str());
            break;
        }
        case IDC_CHK_VERIFY:
            g_verify = !g_verify;
            InvalidateRect(hVerifyBtn, nullptr, FALSE);
            break;
        case IDC_BTN_DL:
            StartDownload();
            break;

        // ---- 托盘菜单 ----
        case ID_TRAY_SHOW:
            ShowMainWindow();
            break;
        case ID_TRAY_TOGGLE:
            if (g_serverRunning) StopServer();
            else StartServer();
            break;
        case ID_TRAY_EXIT:
            g_reallyExit = true;
            if (g_serverRunning) StopServer();
            DestroyWindow(hwnd);
            break;
        case ID_TRAY_OPENDIR: {
            if (g_mode == 1) {
                wchar_t buf[MAX_PATH] = {0};
                GetWindowTextW(hOutEdit, buf, MAX_PATH);
                if (buf[0]) ShellExecuteW(hwnd, L"open", buf, nullptr, nullptr, SW_SHOWNORMAL);
            } else {
                std::wstring d = FirstShareFolder();
                if (!d.empty()) ShellExecuteW(hwnd, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            break;
        }
        case IDC_BTN_OPEN: {
            wchar_t buf[MAX_PATH] = {0};
            GetWindowTextW(hOutEdit, buf, MAX_PATH);
            if (buf[0]) ShellExecuteW(hwnd, L"open", buf, nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        }
        break;
    }

    case WM_NOTIFY: {
        LPNMHDR hdr = (LPNMHDR)lParam;
        if (hdr->code == NM_CUSTOMDRAW) {
            HWND from = hdr->hwndFrom;
            if (from == ListView_GetHeader(hLog) || from == ListView_GetHeader(hFiles)) {
                LPNMCUSTOMDRAW cd = (LPNMCUSTOMDRAW)lParam;
                if (cd->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                    SetTextColor(cd->hdc, ui::Rgb(ui::kMuted));
                    SetBkColor(cd->hdc, RGB(248, 250, 252));
                    SetBkMode(cd->hdc, OPAQUE);
                    return CDRF_NEWFONT;
                }
            }
            if (from == hLog || from == hFiles || from == hShareList) {
                LPNMLVCUSTOMDRAW lv = (LPNMLVCUSTOMDRAW)lParam;
                if (lv->nmcd.dwDrawStage == CDDS_PREPAINT) {
                    if (ListView_GetItemCount(from) == 0) {
                        RECT rc = lv->nmcd.rc;
                        Gdiplus::Graphics g(lv->nmcd.hdc);
                        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                        ui::FillRect(g, rc, ui::kCard);
                        const wchar_t* hint = L"";
                        if (from == hLog) hint = L"开始分享后，这里会显示谁在下载什么";
                        else if (from == hFiles) hint = L"点右上角「连接」后，这里会列出对方的文件";
                        else hint = L"点右边的按钮，添加要分享的文件夹或单个文件";
                        DrawTextAt(g, hint, rc, g_fSmall, ui::kFaint, ui::HCenter);
                        return CDRF_SKIPDEFAULT;
                    }
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (lv->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                    int idx = (int)lv->nmcd.dwItemSpec;
                    lv->clrText = ui::Rgb(ui::kText);
                    lv->clrTextBk = (idx % 2) ? RGB(255, 255, 255) : RGB(248, 250, 252);
                    // 分享列表需要看得见"选中"（用于移除），其它列表不需要。
                    // 注意：这里不能用 nmcd.uItemState，实测在禁用状态下它不可靠。
                    if (from == hShareList &&
                        (ListView_GetItemState(hShareList, idx, LVIS_SELECTED) & LVIS_SELECTED))
                        lv->clrTextBk = RGB(232, 240, 254);
                    return CDRF_NEWFONT;
                }
            }
        }
        break;
    }

    case WM_APP_LISTED: {
        // 连接成功后记住这个地址，下次可以直接从「历史」里选
        std::string hp = g_remoteHost + ":" + std::to_string(g_remotePort);
        RememberHost(hp);
        FillRemoteList();
        break;
    }

    case WM_APP_FILEDONE: {
        size_t remoteIdx = (size_t)wParam;
        bool ok = (lParam != 0);
        if (remoteIdx < g_rowOfFile.size()) {
            int row = g_rowOfFile[remoteIdx];
            if (row >= 0 && row < ListView_GetItemCount(hFiles))
                ListView_SetItemText(hFiles, row, 2, (LPWSTR)(ok ? L"已完成" : L"失败"));
        }
        break;
    }

    case WM_APP_DLDONE: {
        EnableWindow(hDlBtn, TRUE);
        int okc = 0, failc = 0;
        EnterCriticalSection(&g_dlcs);
        okc = g_lastOk; failc = g_lastFail;
        LeaveCriticalSection(&g_dlcs);
        g_progressPct = 100;
        wchar_t buf[256];
        swprintf(buf, 256, L"下载结束：成功 %d 个，失败 %d 个", okc, failc);
        g_statusText = buf;
        InvalidateRect(hwnd, nullptr, FALSE);

        if (!IsWindowVisible(hwnd)) {
            wchar_t b2[256];
            swprintf(b2, 256, L"成功 %d 个，失败 %d 个", okc, failc);
            TrayBalloon(L"filexfer 下载完成", b2);
        }
        break;
    }

    case WM_APP_TRAY:
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) ShowMainWindow();
        else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) TrayMenu();
        break;

    case WM_APP_SHOWME:
        ShowMainWindow();
        break;

    case WM_CLOSE:
        HideToTray();
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, TIMER_UI);
        KillTimer(hwnd, TIMER_HOVER);
        TrayRemove();
        PostQuitMessage(0);
        return 0;
    }

    if (msg == g_taskbarCreatedMsg && g_taskbarCreatedMsg != 0) {
        g_trayAdded = false;
        TrayAdd();
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------- 控件创建 -------------------------
static void ApplyMode() {
    bool send = (g_mode == 0);
    HWND sendCtl[] = { hShareList, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn,
                       hPortEdit, hShareBtn, hCopyBtn, hLog, hAddrMode };
    HWND recvCtl[] = { hAddrEdit, hConnectBtn, hHistBtn, hFiles, hAllBtn, hOutEdit, hOutBtn,
                       hDlBtn, hVerifyBtn, hOpenBtn };
    for (HWND h : sendCtl) if (h) ShowWindow(h, send ? SW_SHOW : SW_HIDE);
    for (HWND h : recvCtl) if (h) ShowWindow(h, send ? SW_HIDE : SW_SHOW);
}

static HWND MkBtn(int id, const wchar_t* text, const RECT& rc) {
    HWND h = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                             rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                             g_hwnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessage(h, WM_SETFONT, (WPARAM)g_hUiFont, TRUE);
    return h;
}

static HWND MkEdit(int id, const RECT& box, bool readonly, const wchar_t* text = L"") {
    RECT e = box;
    int pad = S(12);
    int boxH = box.bottom - box.top;
    int vpad = (boxH - S(18)) / 2;
    if (vpad < S(2)) vpad = S(2);
    e.left += pad; e.right -= pad;
    e.top += vpad; e.bottom -= vpad;
    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_LEFT | ES_AUTOHSCROLL;
    if (readonly) style |= ES_READONLY;
    HWND h = CreateWindowExW(0, L"EDIT", text, style,
                             e.left, e.top, e.right - e.left, e.bottom - e.top,
                             g_hwnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessage(h, WM_SETFONT, (WPARAM)g_hUiFont, TRUE);
    return h;
}

static HWND MkList(int id, const RECT& rc) {
    HWND h = CreateWindowExW(0, WC_LISTVIEWW, L"",
                             WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                             rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                             g_hwnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessage(h, WM_SETFONT, (WPARAM)g_hUiFontSm, TRUE);
    ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    // 用 1px 宽的图像列表把行高撑开
    HIMAGELIST il = ImageList_Create(1, S(30), ILC_COLOR32, 1, 1);
    if (il) ListView_SetImageList(h, il, LVSIL_SMALL);

    return h;
}

static void CreateControls() {
    // 顶部：模式切换 + 外观
    hSegSend = MkBtn(IDC_BTN_SEND, L"发送文件", L.seg1);
    hSegRecv = MkBtn(IDC_BTN_RECV, L"接收文件", L.seg2);
    hBgBtn   = MkBtn(IDC_BTN_BG, L"外观", L.bgBtn);

    // ---- 发送面板 ----
    hShareList = MkList(IDC_SHARE, L.shareList);
    {
        LVCOLUMNW col; memset(&col, 0, sizeof(col));
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.pszText = (LPWSTR)L"名称"; col.cx = S(196); col.iSubItem = 0; ListView_InsertColumn(hShareList, 0, &col);
        col.pszText = (LPWSTR)L"类型"; col.cx = S(64);  col.iSubItem = 1; ListView_InsertColumn(hShareList, 1, &col);
        col.pszText = (LPWSTR)L"位置"; col.cx = S(290); col.iSubItem = 2; ListView_InsertColumn(hShareList, 2, &col);
    }
    hAddDirBtn  = MkBtn(IDC_BTN_ADDFOLDER, L"添加文件夹", L.btnAddDir);
    hAddFileBtn = MkBtn(IDC_BTN_ADDFILE, L"添加文件", L.btnAddFile);
    hRemoveBtn  = MkBtn(IDC_BTN_REMOVE, L"移除选中", L.btnRemove);
    hClearBtn   = MkBtn(IDC_BTN_CLEAR, L"清空", L.btnClear);

    hPortEdit = MkEdit(IDC_EDT_PORT, L.portBox, false, L"7801");
    hShareBtn = MkBtn(IDC_BTN_START, L"开始分享", L.shareBtn);
    hCopyBtn  = MkBtn(IDC_BTN_COPY, L"复制地址", L.copyBtn);
    hAddrMode = MkBtn(IDC_ADDRMODE, L"自动", L.addrMode);

    hLog = MkList(IDC_LOG, L.logList);
    {
        LVCOLUMNW col; memset(&col, 0, sizeof(col));
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.pszText = (LPWSTR)L"时间"; col.cx = S(84);  col.iSubItem = 0; ListView_InsertColumn(hLog, 0, &col);
        col.pszText = (LPWSTR)L"内容"; col.cx = S(676); col.iSubItem = 1; ListView_InsertColumn(hLog, 1, &col);
    }

    // ---- 接收面板 ----
    hAddrEdit   = MkEdit(IDC_EDT_ADDR, L.addrBox, false);
    hConnectBtn = MkBtn(IDC_BTN_CONNECT, L"连接", L.connectBtn);
    hHistBtn    = MkBtn(IDC_BTN_HIST, L"历史", L.histBtn);
    SendMessageW(hAddrEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"如 100.64.0.1:7801 或 192.168.1.5:7801");

    hFiles = MkList(IDC_FILES, L.filesList);
    ListView_SetExtendedListViewStyle(hFiles,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_CHECKBOXES);
    {
        LVCOLUMNW col; memset(&col, 0, sizeof(col));
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.pszText = (LPWSTR)L"文件"; col.cx = S(520); col.iSubItem = 0; ListView_InsertColumn(hFiles, 0, &col);
        col.pszText = (LPWSTR)L"大小"; col.cx = S(110); col.iSubItem = 1; ListView_InsertColumn(hFiles, 1, &col);
        col.pszText = (LPWSTR)L"状态"; col.cx = S(120); col.iSubItem = 2; ListView_InsertColumn(hFiles, 2, &col);
    }

    hAllBtn = MkBtn(IDC_BTN_ALL, L"全选", L.allBtn);

    hOutEdit = MkEdit(IDC_EDT_OUT, L.outBox, true);
    hOutBtn  = MkBtn(IDC_BTN_OUT, L"选择目录", L.outBtn);

    hDlBtn     = MkBtn(IDC_BTN_DL, L"下载选中", L.dlBtn);
    hVerifyBtn = MkBtn(IDC_CHK_VERIFY, L"下载后校验 SHA-256", L.verifyChk);
    hOpenBtn   = MkBtn(IDC_BTN_OPEN, L"打开目录", L.openBtn);

    // 默认保存目录
    wchar_t home[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, home))) {
        std::wstring d = std::wstring(home) + L"\\Downloads\\filexfer";
        SetWindowTextW(hOutEdit, d.c_str());
    }

    // 恢复上次的地址类型
    RefreshAddrs();
    if (g_addrMode > (int)g_addrs.size()) g_addrMode = 0;
    SyncAddrButton();

    FillShareList();
    ApplyMode();
}

// ============================================================
//  入口
// ============================================================
static void CreateFonts() {
    const wchar_t* cn = L"Microsoft YaHei UI";
    g_fBody  = new Gdiplus::Font(cn, (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fSmall = new Gdiplus::Font(cn, (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fTiny  = new Gdiplus::Font(cn, (Gdiplus::REAL)S(11), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fBold  = new Gdiplus::Font(cn, (Gdiplus::REAL)S(13), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_fTitle = new Gdiplus::Font(cn, (Gdiplus::REAL)S(19), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_fUrl   = new Gdiplus::Font(cn, (Gdiplus::REAL)S(16), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    const wchar_t* iconFamily = L"Segoe Fluent Icons";
    if (!Gdiplus::FontFamily(iconFamily).IsAvailable()) iconFamily = L"Segoe MDL2 Assets";
    g_fIcon    = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(14), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fIconBig = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(15), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    g_hUiFont = CreateFontW(-S(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, cn);
    g_hUiFontSm = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, cn);
}

// ============================================================
//  窗口外观（Win11 圆角；老系统上调用失败无副作用）
// ============================================================
static void ApplyWindowStyle(HWND hwnd) {
    int corner = 2;                   // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    // 单实例：已经有窗口就把它叫出来
    HANDLE once = CreateMutexW(nullptr, TRUE, L"filexfer_gui_single_instance");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND old = FindWindowW(L"filexferGuiWnd", nullptr);
        if (old) PostMessageW(old, WM_APP_SHOWME, 0, 0);
        return 0;
    }

    g_inst = hInst;
    SetProcessDPIAware();

    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    if (g_dpi <= 0) g_dpi = 96;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gsi;
    Gdiplus::GdiplusStartup(&g_gdiToken, &gsi, nullptr);

    InitializeCriticalSection(&g_cs);
    InitializeCriticalSection(&g_sharecs);
    InitializeCriticalSection(&g_dlcs);

    g_brPage  = CreateSolidBrush(ui::Rgb(ui::kBg));
    g_brCard  = CreateSolidBrush(RGB(255, 255, 255));
    g_brInput = CreateSolidBrush(ui::Rgb(ui::kInput));

    CreateFonts();

    // 读配置（收藏地址 / 背景图 / 地址类型）
    LoadConfig();
    LoadBackgroundImage();

    // 应用图标：logo 用大尺寸再缩放，锯齿更少（修图标边缘错位/发虚）
    HICON appIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                                      LR_DEFAULTSIZE | LR_DEFAULTSIZE);
    {
        HICON big = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 128, 128,
                                      LR_DEFAULTCOLOR);
        if (big) {
            Gdiplus::Bitmap* b = Gdiplus::Bitmap::FromHICON(big);
            if (b) g_logo = b;
            DestroyIcon(big);
        }
    }
    if (!g_logo && appIcon) {
        Gdiplus::Bitmap* b = Gdiplus::Bitmap::FromHICON(appIcon);
        if (b) g_logo = b;
    }

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc; memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g_brPage;
    wc.lpszClassName = L"filexferGuiWnd";
    wc.hIcon = appIcon ? appIcon : LoadIcon(nullptr, IDI_APPLICATION);
    wc.hIconSm = appIcon;
    RegisterClassExW(&wc);

    RECT rc = { 0, 0, S(880), S(740) };
    AdjustWindowRectEx(&rc, WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME,
                       FALSE, 0);
    HWND hwnd = CreateWindowExW(0, L"filexferGuiWnd", L"filexfer · 大文件互传",
                                WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;

    // Win11 圆角（失败无副作用）
    ApplyWindowStyle(hwnd);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    TrayAdd();

    // 命令行：--serve <目录> [--port N]
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            bool wantServe = false;
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--serve") == 0) {
                    std::error_code ec;
                    fs::path p(argv[i + 1]);
                    AddShareItem(argv[i + 1], fs::is_directory(p, ec));
                    wantServe = true;
                } else if (wcscmp(argv[i], L"--port") == 0) {
                    SetWindowTextW(hPortEdit, argv[i + 1]);
                }
            }
            if (wantServe) StartServer();
            LocalFree(argv);
        }
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (IsDialogMessageW(hwnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    TrayRemove();
    WSACleanup();

    delete g_fBody; delete g_fSmall; delete g_fTiny; delete g_fBold;
    delete g_fTitle; delete g_fUrl; delete g_fIcon; delete g_fIconBig;
    delete g_logo;
    delete g_bgImage;
    if (g_hUiFont) DeleteObject(g_hUiFont);
    if (g_hUiFontSm) DeleteObject(g_hUiFontSm);
    if (g_brPage) DeleteObject(g_brPage);
    if (g_brCard) DeleteObject(g_brCard);
    if (g_brInput) DeleteObject(g_brInput);
    Gdiplus::GdiplusShutdown(g_gdiToken);
    if (once) CloseHandle(once);
    return 0;
}





