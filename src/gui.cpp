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
#include <atomic>

// ---------------- 控件 ID ----------------
enum {
    IDC_BTN_SEND = 1001, IDC_BTN_RECV,
    IDC_EDT_FOLDER, IDC_BTN_BROWSE, IDC_EDT_PORT,
    IDC_BTN_START, IDC_BTN_COPY, IDC_LOG,
    IDC_EDT_ADDR, IDC_BTN_CONNECT, IDC_FILES,
    IDC_BTN_ALL, IDC_EDT_OUT, IDC_BTN_OUT,
    IDC_STATUS, IDC_BTN_DL, IDC_CHK_VERIFY, IDC_BTN_OPEN,
    IDC_SHARE, IDC_BTN_ADDFOLDER, IDC_BTN_ADDFILE, IDC_BTN_REMOVE, IDC_BTN_CLEAR,
    IDC_ADDRMODE, IDC_BTN_BG, IDC_BTN_HIST, IDC_BTN_CANCEL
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
#define WM_APP_STATUS    (WM_APP + 6)
#define WM_APP_LISTFAIL  (WM_APP + 7)
#define WM_APP_SCAN      (WM_APP + 8)   // 后台扫描进度
#define WM_APP_SCANDONE  (WM_APP + 9)   // 后台扫描完成（lParam = ScanResult*）

#define TIMER_UI    1
#define TIMER_HOVER 2

// ------------------------- 全局状态 -------------------------
static HINSTANCE g_inst = nullptr;
static HWND g_hwnd = nullptr;
static int  g_dpi = 96;
static int  g_zoom = 100;    // 工作区放不下时整体缩小，保证底部按钮可见
static int  S(int v) { return (int)MulDiv(v, g_dpi * g_zoom, 96 * 100); }

// GDI+ 画刷/字体（一次性创建）
static ULONG_PTR g_gdiToken = 0;
static Gdiplus::Font* g_fBody = nullptr;      // 13 常规
static Gdiplus::Font* g_fSmall = nullptr;     // 12 常规
static Gdiplus::Font* g_fTiny = nullptr;      // 11 常规
static Gdiplus::Font* g_fBold = nullptr;      // 13 加粗（卡片标题 / 主按钮）
static Gdiplus::Font* g_fSmallBold = nullptr; // 12 加粗（chip / 列表表头备用）
static Gdiplus::Font* g_fTitle = nullptr;     // 17 加粗（品牌名）
static Gdiplus::Font* g_fUrl = nullptr;       // 18 加粗（分享地址）
static Gdiplus::Font* g_fIcon = nullptr;      // 14 图标
static Gdiplus::Font* g_fIconSm = nullptr;    // 11 图标（卡片标题小图标）
static Gdiplus::Font* g_fIconBig = nullptr;   // 15 图标（按钮）
static Gdiplus::Font* g_fIconEmpty = nullptr; // 20 图标（空列表）
static Gdiplus::Bitmap* g_logo = nullptr;
static HBRUSH g_brPage = nullptr;   // 页面底色
static HBRUSH g_brCard = nullptr;   // 卡片白（也用于 EDIT 背景）
static HBRUSH g_brHead = nullptr;   // 列表表头浅灰
static HBRUSH g_brLine = nullptr;   // 表头分隔线
static HFONT  g_hUiFont = nullptr;   // 原生 EDIT
static HFONT  g_hUiFontSm = nullptr; // 原生列表 / 表头

static int  g_mode = 0;             // 0=发送 1=接收
static int  g_parallelSegs = 4;     // 大文件分段并行下载的段数（配置项 segs=）
static std::atomic<bool> g_serverRunning{ false };
static bool g_connectBusy = false;     // 正在连接（防止重复点击）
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
static std::wstring g_lastError;   // 最近一次失败原因（显示给用户）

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

// ---- 分享内容扫描（后台线程，避免大文件夹把 UI 卡死）----
struct ScanResult {
    std::vector<ShareFile>* index = nullptr;
    size_t files = 0;
    u64    bytes = 0;
    size_t skipped = 0;
    size_t reparse = 0;
    bool   truncated = false;
};
static CRITICAL_SECTION g_scanSchedCs;   // 保护 g_scanStale / g_scanBusy
static CRITICAL_SECTION g_scanSnapCs;    // 保护 g_scanSnapshot
static bool g_scanStale = false;         // 有未扫描的改动
static bool g_scanBusy = false;          // 已有扫描线程在跑
static bool g_scanStartPending = false;  // 扫完自动开始分享
static std::vector<ShareItem> g_scanSnapshot;
static std::atomic<bool> g_scanCancel{ false };
static std::atomic<size_t> g_scanFound{ 0 };
static std::atomic<unsigned long long> g_scanFoundBytes{ 0 };
static HANDLE g_scanThread = nullptr;
static HWND hAddrEdit, hConnectBtn, hHistBtn, hFiles, hAllBtn;
static HWND hOutEdit, hOutBtn, hDlBtn, hCancelBtn, hVerifyBtn, hOpenBtn;

// 日志队列
static CRITICAL_SECTION g_cs;
static std::deque<std::wstring> g_logq;

// 下载进度
static CRITICAL_SECTION g_dlcs;
static volatile LONG g_dlActive = 0;
static volatile LONG g_dlCancel = 0;    // 1 = 用户请求取消下载
static volatile LONG g_connCount = 0;   // 当前服务端连接线程数
static u64  g_dlDone = 0, g_dlTotal = 0;
static double g_dlSpeed = 0;
static std::wstring g_dlName;
static int  g_dlIndex = 0, g_dlCount = 0;

// 远端文件
static std::vector<Entry> g_remote;
static std::string g_remoteHost;
static int  g_remotePort = 7801;

// ------------------------- 布局 -------------------------
// 统一留白：窗口左右 16px，卡片间距 14px，卡片内边距 16~20px
struct Layout {
    RECT header, segBox, seg1, seg2, bgBtn;

    RECT s1, s2, s3;
    RECT s1Label, s1Summary, shareList;
    RECT btnAddDir, btnAddFile, btnRemove, btnClear;
    RECT portLabel, portBox, portHint;
    RECT shareBtn, stateText, urlText, addrLabel, addrMode, copyBtn;
    RECT logLabel, logList;

    RECT r1, r2, r3;
    RECT r1Label, addrBox, connectBtn, histBtn;
    RECT r2Label, allBtn, filesList;
    RECT outLabel, outBox, outBtn;
    RECT progress, statusText, dlBtn, cancelBtn, verifyChk, openBtn;
};
static Layout L;

static RECT R(int x, int y, int w, int h) {
    RECT r; r.left = S(x); r.top = S(y); r.right = S(x + w); r.bottom = S(y + h); return r;
}

static void BuildLayout() {
    L.header = R(0, 0, 880, 76);

    // 顶部分段控件：外层浅灰胶囊 + 两个内嵌按钮（内嵌按钮四周留 4px）
    L.segBox = R(508, 18, 264, 40);
    L.seg1 = R(512, 22, 124, 32);
    L.seg2 = R(640, 22, 124, 32);
    L.bgBtn = R(788, 20, 68, 36);

    // ---- 发送 ----
    L.s1 = R(16, 92, 848, 260);
    L.s1Label = R(36, 112, 220, 20);
    L.s1Summary = R(560, 112, 288, 20);
    L.shareList = R(36, 140, 564, 156);
    L.btnAddDir = R(612, 140, 232, 36);
    L.btnAddFile = R(612, 184, 232, 36);
    L.btnRemove = R(612, 228, 112, 36);
    L.btnClear = R(732, 228, 112, 36);
    L.portLabel = R(36, 304, 44, 32);
    L.portBox = R(84, 304, 88, 32);
    L.portHint = R(180, 304, 300, 32);

    L.s2 = R(16, 366, 848, 100);
    L.shareBtn = R(36, 390, 148, 44);
    L.stateText = R(204, 382, 400, 22);
    L.urlText = R(204, 406, 290, 32);
    L.addrLabel = R(430, 402, 108, 20);
    L.addrMode = R(552, 398, 124, 30);
    L.copyBtn = R(688, 392, 140, 40);

    L.s3 = R(16, 480, 848, 244);
    L.logLabel = R(36, 498, 220, 20);
    L.logList = R(36, 524, 808, 184);

    // ---- 接收 ----
    L.r1 = R(16, 92, 848, 104);
    L.r1Label = R(36, 110, 400, 20);
    L.addrBox = R(36, 136, 556, 40);
    L.connectBtn = R(604, 136, 116, 40);
    L.histBtn = R(728, 136, 100, 40);

    L.r2 = R(16, 210, 848, 306);
    L.r2Label = R(36, 228, 300, 20);
    L.allBtn = R(732, 222, 112, 32);
    L.filesList = R(36, 258, 808, 238);

    L.r3 = R(16, 530, 848, 194);
    L.outLabel = R(36, 552, 62, 36);
    L.outBox = R(104, 550, 556, 36);
    L.outBtn = R(672, 550, 172, 36);
    L.progress = R(36, 602, 808, 6);
    L.statusText = R(36, 616, 700, 22);
    L.dlBtn = R(36, 652, 170, 44);
    L.cancelBtn = R(216, 656, 84, 36);
    L.verifyChk = R(310, 660, 300, 28);
    L.openBtn = R(662, 652, 182, 44);
}
// ------------------------- 日志 -------------------------
static void log_w(const std::wstring& msg) {
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t ts[32];
    swprintf(ts, 32, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    std::wstring line = std::wstring(ts) + msg;
    bool isError = (msg.find(L"失败") != std::wstring::npos ||
                    msg.find(L"无法") != std::wstring::npos ||
                    msg.find(L"中断") != std::wstring::npos);
    if (msg.rfind(L"全部结束", 0) == 0 || msg.rfind(L"下载结束", 0) == 0 ||
        msg.rfind(L"已取消", 0) == 0) {
        isError = false;   // 汇总行不能覆盖真正的失败原因
    }
    if (isError) {
        EnterCriticalSection(&g_dlcs);
        g_lastError = msg;
        LeaveCriticalSection(&g_dlcs);
    }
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
        } else if (line.rfind("segs=", 0) == 0) {
            int n = atoi(line.substr(5).c_str());
            if (n >= 1 && n <= 16) g_parallelSegs = n;   // 1 = 关闭分段并行
        }
    }
}

static void SaveConfig() {
    std::vector<std::string> lines;
    for (const auto& h : g_hosts) lines.push_back("host=" + h);
    if (!g_bgPath.empty()) lines.push_back("background=" + w_to_u8(g_bgPath));
    lines.push_back("addrmode=" + std::to_string(g_addrMode));
    lines.push_back("segs=" + std::to_string(g_parallelSegs));
    write_text_lines(app_config_path(), lines);
}

// 记住一个对方地址（去重并置顶）；IPv6 用 [ip]:port 形式，保证能通过 ParseAddr 回填
static void RememberHost(const std::string& host, int port) {
    if (host.empty()) return;
    std::string hp = (host.find(':') != std::string::npos)
        ? ("[" + host + "]:" + std::to_string(port))
        : (host + ":" + std::to_string(port));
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

// 只把条目加进列表，不触发扫描（由调用方合并后调用 CommitShareChange）
static bool AddShareItem(const std::wstring& pathW, bool isDir) {
    if (pathW.empty()) return false;
    fs::path p(pathW);
    for (const auto& it : g_share) {
        if (it.path == p && it.isDir == isDir) return false;   // 已存在
    }
    g_share.push_back(ShareItem{ p, isDir });
    return true;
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

// ------------------------- 后台扫描 -------------------------
// 扫描放到独立线程：UI 线程只把 g_share 快照丢过去，扫完再用消息回填索引，
// 这样几十万个文件的文件夹也不会把窗口卡成「未响应」。
static DWORD WINAPI ScanWorker(LPVOID) {
    for (;;) {
        EnterCriticalSection(&g_scanSchedCs);
        if (!g_scanStale) { g_scanBusy = false; LeaveCriticalSection(&g_scanSchedCs); break; }
        g_scanStale = false;
        LeaveCriticalSection(&g_scanSchedCs);

        std::vector<ShareItem> items;
        EnterCriticalSection(&g_scanSnapCs);
        items = g_scanSnapshot;
        LeaveCriticalSection(&g_scanSnapCs);

        ScanResult* r = new ScanResult();
        r->index = new std::vector<ShareFile>();
        ScanStats st;
        g_scanCancel.store(false);
        build_share_index(items, *r->index, &g_scanCancel,
                          [](size_t n, u64 b) {
                              g_scanFound.store(n);
                              g_scanFoundBytes.store(b);
                              PostMessageW(g_hwnd, WM_APP_SCAN, 0, 0);
                          },
                          &st);
        r->files = st.files;
        r->bytes = st.bytes;
        r->skipped = st.skipped;
        r->reparse = st.reparse;
        r->truncated = st.truncated;
        if (!PostMessageW(g_hwnd, WM_APP_SCANDONE, 0, (LPARAM)r)) {
            delete r->index;
            delete r;
        }
    }
    return 0;
}

// UI 线程：安排一次后台扫描（扫描期间的多次改动会合并成一次补扫）
static void ScheduleScan() {
    EnterCriticalSection(&g_scanSnapCs);
    g_scanSnapshot = g_share;
    LeaveCriticalSection(&g_scanSnapCs);

    bool spawn = false;
    EnterCriticalSection(&g_scanSchedCs);
    g_scanStale = true;
    if (!g_scanBusy) { g_scanBusy = true; spawn = true; }
    LeaveCriticalSection(&g_scanSchedCs);
    if (!spawn) return;

    if (g_scanThread) {
        // 只有 g_scanBusy==false 才走到这里，说明上一个扫描线程已经退出
        WaitForSingleObject(g_scanThread, INFINITE);
        CloseHandle(g_scanThread);
        g_scanThread = nullptr;
    }
    g_scanThread = CreateThread(nullptr, 0, ScanWorker, nullptr, 0, nullptr);
    if (!g_scanThread) {
        EnterCriticalSection(&g_scanSchedCs);
        g_scanBusy = false;
        LeaveCriticalSection(&g_scanSchedCs);
        PostMessageW(g_hwnd, WM_APP_SCANDONE, 0, 0);
    }
}

static bool ShareScanPending() {
    EnterCriticalSection(&g_scanSchedCs);
    bool pending = g_scanBusy || g_scanStale;
    LeaveCriticalSection(&g_scanSchedCs);
    return pending;
}

// UI 线程：分享内容变化后调用，异步重建索引
static void CommitShareChange() {
    if (!IsWindow(g_hwnd)) {          // 启动早期（--serve 参数）直接同步扫
        RebuildShareIndex();
        FillShareList();
        return;
    }
    FillShareList();
    g_shareSummary = L"正在扫描分享内容…";
    g_statusText = L"正在扫描分享内容…";
    EnableWindow(hShareBtn, FALSE);
    InvalidateRect(g_hwnd, nullptr, FALSE);
    ScheduleScan();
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
    (void)host;
    std::vector<ShareFile> files;
    ShareSnapshot(files);
    u64 total = 0;
    for (auto& e : files) total += e.size;

    std::vector<std::string> dirs;
    for (auto& e : files) {
        size_t p = e.rel.find('/');
        if (p == std::string::npos) continue;
        std::string d = e.rel.substr(0, p);
        if (std::find(dirs.begin(), dirs.end(), d) == dirs.end()) dirs.push_back(d);
    }
    std::sort(dirs.begin(), dirs.end());

    auto file_row = [](const ShareFile& e) {
        std::string r;
        r += "<a class=\"item\" href=\"/dl?f=" + pct_encode(e.rel) + "\">";
        r += "<span class=\"name\">" + html_escape(e.rel) + "</span>";
        r += "<span class=\"size\">" + human_size(e.size) + "</span></a>";
        return r;
    };

    std::string h;
    h += "<!doctype html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">";
    h += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
    h += "<title>文件分享</title><style>";
    h += "*{box-sizing:border-box}body{margin:0;padding:32px 16px;background:#f6f8fb;";
    h += "font-family:-apple-system,'Segoe UI','Microsoft YaHei',sans-serif;color:#0f172a}";
    h += ".wrap{max-width:880px;margin:0 auto}";
    h += "h1{font-size:24px;margin:0 0 6px;font-weight:700}";
    h += ".sub{color:#64748b;font-size:14px;margin-bottom:18px}";
    h += ".actions{margin-bottom:18px}";
    h += ".btn{display:inline-block;background:#2563eb;color:#fff;text-decoration:none;";
    h += "padding:10px 18px;border-radius:10px;font-size:14px;font-weight:600}";
    h += ".btn:hover{background:#1d4ed8}";
    h += ".card{background:#fff;border:1px solid #e7ecf3;border-radius:14px;margin-bottom:16px;";
    h += "box-shadow:0 2px 8px rgba(15,23,42,.05);overflow:hidden}";
    h += ".cardhead{display:flex;justify-content:space-between;align-items:center;";
    h += "padding:12px 18px;background:#f8fafc;border-bottom:1px solid #eef2f7}";
    h += ".dirname{font-weight:600;font-size:14px}";
    h += ".btn2{color:#2563eb;text-decoration:none;font-size:13px;font-weight:600}";
    h += "a.item{display:flex;justify-content:space-between;gap:12px;padding:13px 18px;";
    h += "text-decoration:none;color:#0f172a;border-bottom:1px solid #f1f5f9}";
    h += "a.item:hover{background:#eff6ff}a.item:last-child{border-bottom:none}";
    h += ".name{font-weight:500;word-break:break-all}.size{color:#64748b;font-size:13px;white-space:nowrap}";
    h += ".tip{margin-top:20px;color:#64748b;font-size:13px;line-height:1.8}";
    h += "</style></head><body><div class=\"wrap\">";
    h += "<h1>文件分享</h1>";
    h += "<div class=\"sub\">共 " + std::to_string(files.size()) + " 个文件 · " +
         human_size(total) + "</div>";
    if (!files.empty()) {
        h += "<div class=\"actions\"><a class=\"btn\" href=\"/zip\">下载全部（ZIP）</a></div>";
    }
    if (files.empty()) {
        h += "<div class=\"card\"><div style=\"padding:24px;color:#94a3b8\">还没有开始分享</div></div>";
    }
    bool hasRoot = false;
    for (auto& e : files) if (e.rel.find('/') == std::string::npos) { hasRoot = true; break; }
    if (hasRoot) {
        h += "<div class=\"card\">";
        for (auto& e : files) if (e.rel.find('/') == std::string::npos) h += file_row(e);
        h += "</div>";
    }
    for (auto& d : dirs) {
        h += "<div class=\"card\"><div class=\"cardhead\"><span class=\"dirname\">" +
             html_escape(d) + "</span>";
        h += "<a class=\"btn2\" href=\"/zip?d=" + pct_encode(d) + "\">打包下载</a></div>";
        for (auto& e : files) {
            if (e.rel.rfind(d + "/", 0) == 0) h += file_row(e);
        }
        h += "</div>";
    }
    h += "<div class=\"tip\">支持断点续传：网络中断后重新点击同一个文件会接着下载。<br>";
    h += "文件夹可以点「打包下载」一次性下载为 ZIP（支持超过 4GB，ZIP64）；ZIP 不支持断点续传，特别大的包建议用 filexfer 客户端接收。</div>";
    h += "</div></body></html>";
    return h;
}

static std::string http_date() {
    SYSTEMTIME st; GetSystemTime(&st);
    static const char* wd[] = { "Sun","Mon","Tue","Wed","Thu","Fri","Sat" };
    static const char* mo[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    char b[64];
    snprintf(b, sizeof(b), "%s, %02d %s %04d %02d:%02d:%02d GMT",
             wd[st.wDayOfWeek], st.wDay, mo[st.wMonth - 1], st.wYear,
             st.wHour, st.wMinute, st.wSecond);
    return b;
}

static void http_headers(Conn& c, int code, const char* reason, const std::string& extra) {
    std::string r = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\n";
    r += "Server: filexfer\r\n";
    r += "Date: " + http_date() + "\r\n";
    r += extra;
    r += "Connection: close\r\n\r\n";
    c.writeAll(r.data(), r.size());
}

static void http_simple(Conn& c, int code, const char* reason, const std::string& body,
                        bool head = false, const std::string& extraHeaders = "") {
    std::string h;
    h += "Content-Type: text/html; charset=utf-8\r\n";
    h += extraHeaders;
    h += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    http_headers(c, code, reason, h);
    if (!head) c.writeAll(body.data(), body.size());
}

enum RangeKind { RK_NONE, RK_OK, RK_UNSAT };

// 解析 Range。注意：只有成功时才写出 start/end，失败时调用方不能使用。
static RangeKind parse_range(const std::string& v, u64 total, u64& start, u64& end) {
    std::string s = v;
    size_t p = s.find("bytes=");
    if (p == std::string::npos) return RK_NONE;
    s = s.substr(p + 6);
    if (s.find(',') != std::string::npos) return RK_NONE;   // 多段 Range：忽略，返回全量
    size_t dash = s.find('-');
    if (dash == std::string::npos) return RK_NONE;
    std::string a = s.substr(0, dash);
    std::string b = s.substr(dash + 1);
    while (!a.empty() && (a.back() == ' ' || a.back() == '\t')) a.pop_back();
    while (!b.empty() && (b.back() == ' ' || b.back() == '\t')) b.pop_back();
    if (total == 0) return RK_UNSAT;
    if (a.empty()) {
        u64 n = 0;
        if (!parse_u64(b, n) || n == 0) return RK_UNSAT;
        if (n > total) n = total;
        start = total - n;
        end = total - 1;
        return RK_OK;
    }
    u64 st = 0;
    if (!parse_u64(a, st)) return RK_NONE;
    u64 en = total - 1;
    if (!b.empty() && !parse_u64(b, en)) return RK_NONE;
    if (st >= total) return RK_UNSAT;
    if (en >= total) en = total - 1;
    if (st > en) return RK_UNSAT;
    start = st;
    end = en;
    return RK_OK;
}

static void zip_put16(std::string& b, uint16_t v) {
    b += (char)(v & 0xFF);
    b += (char)((v >> 8) & 0xFF);
}
static void zip_put32(std::string& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b += (char)((v >> (8 * i)) & 0xFF);
}
static void zip_put64(std::string& b, uint64_t v) {
    for (int i = 0; i < 8; ++i) b += (char)((v >> (8 * i)) & 0xFF);
}
static uint32_t zip_dos_ts(const SYSTEMTIME& st) {
    uint32_t d = ((uint32_t)(st.wYear - 1980) << 9) | ((uint32_t)st.wMonth << 5) | st.wDay;
    uint32_t t = ((uint32_t)st.wHour << 11) | ((uint32_t)st.wMinute << 5) | (st.wSecond / 2);
    return (d << 16) | t;
}

struct ZipCentral {
    std::string name;
    uint32_t crc;
    uint32_t size;
    uint32_t offset;
};

// 浏览器「打包下载」：整个分享或某个顶层文件夹 -> ZIP（store，不压缩）
struct ZipPlan {
    ShareFile   f;
    std::string name;
    uint32_t    nameLen;
    bool        zip64;
    uint32_t    localExtraLen;
    uint32_t    centralExtraLen;
    uint64_t    localHeaderLen;
    uint64_t    descriptorLen;
    uint32_t    centralLen;
    uint64_t    localOffset;
    uint32_t    crc;
};

// 浏览器「打包下载」：整个分享或某个顶层文件夹 -> ZIP（store，不压缩）。
// 超过 4GB 时自动使用 ZIP64（version 45 + 64 位尺寸/偏移），Bandizip/7-Zip 可直接解压。
static bool serve_zip(Conn& c, const std::string& d, bool head) {
    std::vector<ShareFile> files;
    ShareSnapshot(files);
    std::vector<ShareFile> picked;
    for (auto& f : files) {
        if (d.empty() || f.rel.rfind(d + "/", 0) == 0) picked.push_back(f);
    }
    if (picked.empty()) {
        http_simple(c, 404, "Not Found", "没有可打包的文件", head);
        return false;
    }

    SYSTEMTIME st; GetLocalTime(&st);
    uint32_t dts = zip_dos_ts(st);

    // 第一遍：算出每个条目的结构长度、本地偏移，以及整个 ZIP 的精确长度
    std::vector<ZipPlan> plan;
    plan.reserve(picked.size());
    u64 offset = 0;
    u64 cdSize = 0;
    for (auto& f : picked) {
        ZipPlan p;
        p.f = f;
        p.name = f.rel;
        p.nameLen = (uint32_t)p.name.size();
        bool sizeZip = (f.size >= 0xFFFFFFFFull);
        bool offZip = (offset >= 0xFFFFFFFFull);
        p.zip64 = sizeZip || offZip;
        p.localExtraLen = p.zip64 ? 20 : 0;          // 0x0001 + len + 8+8
        p.localHeaderLen = 30 + p.nameLen + p.localExtraLen;
        p.descriptorLen = p.zip64 ? 24 : 16;
        p.localOffset = offset;
        offset += p.localHeaderLen + f.size + p.descriptorLen;

        uint32_t cExtraData = 0;
        if (sizeZip) cExtraData += 16;
        if (offZip) cExtraData += 8;
        p.centralExtraLen = cExtraData ? (4 + cExtraData) : 0;
        p.centralLen = 46 + p.nameLen + p.centralExtraLen;
        cdSize += p.centralLen;
        p.crc = 0;
        plan.push_back(p);
    }
    u64 cdOffset = offset;
    bool needZip64Eocd = (plan.size() >= 0xFFFEull) ||
                         (cdOffset >= 0xFFFFFFFFull) ||
                         (cdSize >= 0xFFFFFFFFull);
    u64 eocdSize = needZip64Eocd ? (56 + 20 + 22) : 22;
    u64 total = cdOffset + cdSize + eocdSize;

    std::string fname = d.empty() ? std::string("filexfer-all") : d;
    std::string h;
    h += "Content-Type: application/zip\r\n";
    h += "Content-Disposition: attachment; filename=\"download.zip\"; filename*=UTF-8''" +
         pct_encode(fname + ".zip") + "\r\n";
    h += "Content-Length: " + std::to_string(total) + "\r\n";
    http_headers(c, 200, "OK", h);
    if (head) return true;

    char buf[256 * 1024];
    auto t0 = GetTickCount64();
    u64 written = 0;

    // 本地文件头 + 数据 + 数据描述符
    for (auto& p : plan) {
        if (!g_serverRunning) return false;
        uint32_t sz32 = (uint32_t)p.f.size;
        std::string lh;
        zip_put32(lh, 0x04034b50u);
        zip_put16(lh, (uint16_t)(p.zip64 ? 45 : 20));
        zip_put16(lh, 0x0808);          // bit3=data descriptor, bit11=UTF-8 文件名
        zip_put16(lh, 0);               // store
        zip_put16(lh, (uint16_t)(dts & 0xFFFF));
        zip_put16(lh, (uint16_t)(dts >> 16));
        zip_put32(lh, 0);               // crc（在描述符里）
        if (p.zip64) { zip_put32(lh, 0xFFFFFFFFu); zip_put32(lh, 0xFFFFFFFFu); }
        else         { zip_put32(lh, 0);           zip_put32(lh, 0); }
        zip_put16(lh, (uint16_t)p.nameLen);
        zip_put16(lh, (uint16_t)p.localExtraLen);
        lh += p.name;
        if (p.zip64) {
            zip_put16(lh, 0x0001);
            zip_put16(lh, 16);
            zip_put64(lh, p.f.size);
            zip_put64(lh, p.f.size);
        }
        if (!c.writeAll(lh.data(), lh.size())) return false;
        written += lh.size();

        FILE* fp = fx_fopen(p.f.src, L"rb");
        if (!fp) return false;
        uint32_t crc = 0xFFFFFFFFu;
        u64 sent = 0;
        size_t got;
        while ((got = fread(buf, 1, sizeof(buf), fp)) > 0) {
            if (!g_serverRunning) { fclose(fp); return false; }
            crc = crc32_bytes(crc, buf, got);
            if (!c.writeAll(buf, got)) { fclose(fp); return false; }
            sent += got;
            written += got;
        }
        fclose(fp);
        if (sent != p.f.size) return false;
        p.crc = crc ^ 0xFFFFFFFFu;

        std::string dd;
        zip_put32(dd, 0x08074b50u);
        zip_put32(dd, p.crc);
        if (p.zip64) { zip_put64(dd, p.f.size); zip_put64(dd, p.f.size); }
        else         { zip_put32(dd, sz32);     zip_put32(dd, sz32); }
        if (!c.writeAll(dd.data(), dd.size())) return false;
        written += dd.size();
    }

    // 中央目录
    std::string cd;
    for (auto& p : plan) {
        bool sizeZip = (p.f.size >= 0xFFFFFFFFull);
        bool offZip = (p.localOffset >= 0xFFFFFFFFull);
        zip_put32(cd, 0x02014b50u);
        zip_put16(cd, (uint16_t)(p.zip64 ? 45 : 20));   // version made by
        zip_put16(cd, (uint16_t)(p.zip64 ? 45 : 20));   // version needed
        zip_put16(cd, 0x0808);
        zip_put16(cd, 0);
        zip_put16(cd, (uint16_t)(dts & 0xFFFF));
        zip_put16(cd, (uint16_t)(dts >> 16));
        zip_put32(cd, p.crc);
        if (sizeZip) { zip_put32(cd, 0xFFFFFFFFu); zip_put32(cd, 0xFFFFFFFFu); }
        else         { zip_put32(cd, (uint32_t)p.f.size); zip_put32(cd, (uint32_t)p.f.size); }
        zip_put16(cd, (uint16_t)p.nameLen);
        zip_put16(cd, (uint16_t)p.centralExtraLen);
        zip_put16(cd, 0);      // comment length
        zip_put16(cd, 0);      // disk number start
        zip_put16(cd, 0);      // internal attributes
        zip_put32(cd, 0);      // external attributes
        if (offZip) zip_put32(cd, 0xFFFFFFFFu);
        else        zip_put32(cd, (uint32_t)p.localOffset);
        cd += p.name;
        if (p.centralExtraLen) {
            zip_put16(cd, 0x0001);
            zip_put16(cd, (uint16_t)(p.centralExtraLen - 4));
            if (sizeZip) { zip_put64(cd, p.f.size); zip_put64(cd, p.f.size); }
            if (offZip) zip_put64(cd, p.localOffset);
        }
    }
    if (!c.writeAll(cd.data(), cd.size())) return false;
    written += cd.size();

    // ZIP64 EOCD + locator（必要时），再写普通 EOCD
    if (needZip64Eocd) {
        std::string z;
        zip_put32(z, 0x06064b50u);
        zip_put64(z, 44);
        zip_put16(z, 45);
        zip_put16(z, 45);
        zip_put32(z, 0);
        zip_put32(z, 0);
        zip_put64(z, plan.size());
        zip_put64(z, plan.size());
        zip_put64(z, cdSize);
        zip_put64(z, cdOffset);
        if (!c.writeAll(z.data(), z.size())) return false;
        written += z.size();

        std::string loc;
        zip_put32(loc, 0x07064b50u);
        zip_put32(loc, 0);
        zip_put64(loc, cdOffset + cdSize);
        zip_put32(loc, 1);
        if (!c.writeAll(loc.data(), loc.size())) return false;
        written += loc.size();
    }
    std::string eocd;
    zip_put32(eocd, 0x06054b50u);
    zip_put16(eocd, 0);
    zip_put16(eocd, 0);
    zip_put16(eocd, (uint16_t)(plan.size() > 0xFFFF ? 0xFFFF : plan.size()));
    zip_put16(eocd, (uint16_t)(plan.size() > 0xFFFF ? 0xFFFF : plan.size()));
    zip_put32(eocd, (uint32_t)(cdSize >= 0xFFFFFFFFull ? 0xFFFFFFFFull : cdSize));
    zip_put32(eocd, (uint32_t)(cdOffset >= 0xFFFFFFFFull ? 0xFFFFFFFFull : cdOffset));
    zip_put16(eocd, 0);
    c.writeAll(eocd.data(), eocd.size());
    written += eocd.size();

    if (written != total) return false;
    double secs = (GetTickCount64() - t0) / 1000.0;
    if (secs < 0.001) secs = 0.001;
    wchar_t ts[64];
    swprintf(ts, 64, L"  %.2f 秒", secs);
    log_w(L"浏览器打包下载：" + (d.empty() ? std::wstring(L"全部") : u8_to_w(d)) +
          L"（" + std::to_wstring(plan.size()) + L" 个文件）" + ts);
    return true;
}

static void handle_http(Conn& c, const std::string& reqLine, const std::string& peer) {
    (void)peer;
    if (reqLine.size() > 8192) {
        http_simple(c, 414, "URI Too Long", "request line too long");
        return;
    }
    auto parts = split_sp(reqLine);
    if (parts.size() < 2) {
        http_simple(c, 400, "Bad Request", "bad request");
        return;
    }
    std::string method = parts[0];
    std::string target = parts[1];
    bool isHead = (method == "HEAD");
    if (method != "GET" && method != "HEAD") {
        http_simple(c, 405, "Method Not Allowed", "method not allowed", isHead,
                    "Allow: GET, HEAD\r\n");
        return;
    }

    std::string rangeVal;
    std::string line;
    size_t headerBytes = 0;
    for (;;) {
        if (!c.readLine(line)) return;
        headerBytes += line.size() + 2;
        if (line.empty()) break;
        if (headerBytes > 64 * 1024) {
            http_simple(c, 400, "Bad Request", "headers too large", isHead);
            return;
        }
        std::string lower = line;
        for (auto& ch : lower) ch = (char)tolower((unsigned char)ch);
        if (lower.rfind("range:", 0) == 0) {
            rangeVal = line.substr(6);
            while (!rangeVal.empty() && (rangeVal.front() == ' ' || rangeVal.front() == '\t'))
                rangeVal.erase(rangeVal.begin());
        }
    }

    // absolute-form: GET http://host/path HTTP/1.1
    if (target.rfind("http://", 0) == 0) {
        size_t sp = target.find('/', 7);
        target = (sp == std::string::npos) ? "/" : target.substr(sp);
    } else if (target.rfind("https://", 0) == 0) {
        size_t sp = target.find('/', 8);
        target = (sp == std::string::npos) ? "/" : target.substr(sp);
    }

    std::string path = target, query;
    size_t q = target.find('?');
    if (q != std::string::npos) { path = target.substr(0, q); query = target.substr(q + 1); }

    if (path == "/" || path == "/index.html") {
        http_simple(c, 200, "OK", build_index_page(""), isHead);
        return;
    }

    if (path == "/zip") {
        std::string d;
        size_t p = query.find("d=");
        if (p != std::string::npos) {
            d = pct_decode(query.substr(p + 2));
            size_t amp = d.find('&');
            if (amp != std::string::npos) d = d.substr(0, amp);
        }
        if (d.find('/') != std::string::npos || d.find('\\') != std::string::npos ||
            d.find("..") != std::string::npos) {
            http_simple(c, 400, "Bad Request", "bad folder", isHead);
            return;
        }
        serve_zip(c, d, isHead);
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
        if (f.empty()) { http_simple(c, 400, "Bad Request", "missing file", isHead); return; }
        std::string rel = pct_decode(f);

        ShareFile sf;
        if (!ShareLookup(rel, sf)) { http_simple(c, 404, "Not Found", "文件不存在", isHead); return; }

        u64 total = sf.size;
        FILE* file = fx_fopen(sf.src, L"rb");
        if (!file) { http_simple(c, 500, "Internal Server Error", "无法打开文件", isHead); return; }

        u64 start = 0, end = 0;
        RangeKind rk = RK_NONE;
        if (!rangeVal.empty()) rk = parse_range(rangeVal, total, start, end);
        if (rk == RK_UNSAT) {
            fclose(file);
            http_simple(c, 416, "Range Not Satisfiable", "range not satisfiable", isHead,
                        "Content-Range: bytes */" + std::to_string(total) + "\r\n");
            return;
        }
        bool partial = (rk == RK_OK);
        if (!partial) { start = 0; end = (total == 0) ? 0 : total - 1; }
        u64 length = (total == 0) ? 0 : (end - start + 1);

        std::string name = rel;
        size_t sl = name.find_last_of('/');
        if (sl != std::string::npos) name = name.substr(sl + 1);

        std::string disp = "attachment; filename=\"download\"; filename*=UTF-8''" + pct_encode(name);
        std::string h;
        h += "Content-Type: application/octet-stream\r\n";
        h += "Accept-Ranges: bytes\r\n";
        h += "Content-Disposition: " + disp + "\r\n";
        h += "Content-Length: " + std::to_string(length) + "\r\n";
        if (partial) {
            h += "Content-Range: bytes " + std::to_string(start) + "-" +
                 std::to_string(end) + "/" + std::to_string(total) + "\r\n";
        }

        if (isHead) {
            http_headers(c, partial ? 206 : 200, partial ? "Partial Content" : "OK", h);
            fclose(file);
            return;
        }

        http_headers(c, partial ? 206 : 200, partial ? "Partial Content" : "OK", h);
        _fseeki64(file, (__int64)start, SEEK_SET);

        char buf[256 * 1024];
        u64 remain = length, sent = 0;
        bool interrupted = false;
        auto t0 = GetTickCount64();
        while (remain > 0) {
            if (!g_serverRunning) { interrupted = true; break; }
            size_t want = (size_t)(std::min)(remain, (u64)sizeof(buf));
            size_t got = fread(buf, 1, want, file);
            if (got == 0) { interrupted = true; break; }
            if (!c.writeAll(buf, got)) { interrupted = true; break; }
            remain -= got;
            sent += got;
        }
        fclose(file);

        if (!interrupted && remain == 0) {
            double secs = (GetTickCount64() - t0) / 1000.0;
            if (secs < 0.001) secs = 0.001;
            wchar_t ts[64];
            swprintf(ts, 64, L"  用时 %.2f 秒", secs);
            log_w(L"浏览器下载完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + ts);
        } else {
            log_w(L"浏览器下载中断：" + u8_to_w(rel) + L"  已发送 " + u8_to_w(human_size(sent)));
        }
        return;
    }

    http_simple(c, 404, "Not Found", "404", isHead);
}
static void handle_protocol(Conn& c, const std::string& peer) {
    if (!c.writeLine("OK 1")) return;

    std::string line;
    for (;;) {
        if (!c.readLine(line)) break;
        if (line.empty()) continue;
        auto t = split_sp(line);
        if (t.empty()) continue;              // 只有空格/制表符的行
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

            ShareFile sf;
            if (!ShareLookup(rel, sf)) { if (!c.writeLine("ERR no such file")) break; continue; }

            u64 total = sf.size;
            if (offset > total) { if (!c.writeLine("ERR offset beyond size")) break; continue; }

            u64 sendLen = total - offset;
            if (ranged) {
                u64 want = 0;
                if (!parse_u64(t[3], want)) { if (!c.writeLine("ERR bad length")) break; continue; }
                if (want < sendLen) sendLen = want;
            }

            FILE* f = fx_fopen(sf.src, L"rb");
            if (!f) { if (!c.writeLine("ERR open failed")) break; continue; }
            _fseeki64(f, (__int64)offset, SEEK_SET);
            if (!c.writeLine("OK " + std::to_string(total))) { fclose(f); break; }

            if (!ranged) {
                log_w(L"客户端 " + u8_to_w(peer) + L" 开始下载：" + u8_to_w(rel) +
                      (offset ? (L"（从 " + u8_to_w(human_size(offset)) + L" 续传）") : L""));
            }

            std::vector<char> buf(kIoBufSize);
            u64 remain = sendLen, sent = 0;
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

            if (!ranged) {
                double secs = (GetTickCount64() - t0) / 1000.0;
                if (secs < 0.001) secs = 0.001;
                double bps = (double)sent / secs;
                std::wstring sp = L"  平均 " + u8_to_w(human_size((u64)bps)) + L"/s";
                log_w(L"完成：" + u8_to_w(rel) + L"  " + u8_to_w(human_size(sent)) + sp);
            }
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
    set_io_timeout(c.s, 15000);

    std::string first;
    if (c.readLine(first)) {
        if (first.rfind("GET ", 0) == 0 || first.rfind("HEAD ", 0) == 0 ||
            first.rfind("POST ", 0) == 0 || first.rfind("PUT ", 0) == 0) {
            handle_http(c, first, ctx->peer);
        } else if (first.rfind("HELLO", 0) == 0) {
            // 私有协议下客户端可能在校验大文件时读盘较久，这里放宽空闲超时
            set_io_timeout(c.s, 300000);
            handle_protocol(c, ctx->peer);
        } else {
            std::string r = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n"
                            "Connection: close\r\n\r\n";
            c.writeAll(r.data(), r.size());
        }
    }
    c.close();
    delete ctx;
    InterlockedDecrement(&g_connCount);
    return 0;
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
static DWORD WINAPI server_thread(LPVOID) {
    SOCKET ls = g_listenSock;
    while (g_serverRunning) {
        sockaddr_storage ss; int sl = sizeof(ss);
        SOCKET cs = accept(ls, (sockaddr*)&ss, &sl);
        if (cs == INVALID_SOCKET) break;
        if (InterlockedCompareExchange(&g_connCount, 0, 0) >= 128) {
            closesocket(cs);
            continue;
        }
        InterlockedIncrement(&g_connCount);
        char host[NI_MAXHOST] = {0};
        getnameinfo((sockaddr*)&ss, sl, host, sizeof(host), nullptr, 0, NI_NUMERICHOST);

        ConnCtx* ctx = new ConnCtx();
        ctx->s = cs;
        ctx->peer = host;

        HANDLE h = CreateThread(nullptr, 0, conn_thread, ctx, 0, nullptr);
        if (h) CloseHandle(h);
        else { closesocket(cs); delete ctx; InterlockedDecrement(&g_connCount); }
    }
    return 0;
}
// ============================================================
//  接收端
// ============================================================
struct ListCtx { std::string host; int port; };

static void PostErrorMsg(const std::wstring& s) {
    std::wstring* p = new std::wstring(s);
    if (!PostMessage(g_hwnd, WM_APP_LISTFAIL, 0, (LPARAM)p)) delete p;
}

static DWORD WINAPI list_thread(LPVOID p) {
    ListCtx* ctx = (ListCtx*)p;
    std::string host = ctx->host;
    int port = ctx->port;
    delete ctx;

    SOCKET s = connect_to(host, port);
    if (s == INVALID_SOCKET) {
        std::wstring msg = L"连接失败：无法连接到 " + u8_to_w(host) + L":" + std::to_wstring(port);
        log_w(msg);
        PostErrorMsg(msg);
        return 0;
    }
    Conn c; c.s = s;
    if (!do_handshake(c)) {
        std::wstring msg = L"连接失败：握手失败（对方可能不是本程序或版本不匹配）";
        log_w(msg);
        PostErrorMsg(msg);
        c.close();
        return 0;
    }
    std::vector<Entry> files;
    if (!fetch_list(c, files)) {
        std::wstring msg = L"连接失败：获取文件列表失败";
        log_w(msg);
        PostErrorMsg(msg);
        c.close();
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

static bool wait_readable(SOCKET s, int ms) {
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(s, &rd);
    timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    int n = select(0, &rd, nullptr, nullptr, &tv);
    return n > 0;
}

// 校验用：用独立短连接取远端哈希，避免大文件本地算哈希期间把下载连接放凉/超时
static bool fetch_hash_fresh(const std::string& host, int port,
                             const std::string& rel, std::string& hex) {
    for (int i = 0; i < 2; ++i) {
        SOCKET s = connect_to(host, port);
        if (s == INVALID_SOCKET) { Sleep(300); continue; }
        Conn tmp;
        tmp.s = s;
        if (do_handshake(tmp) && fetch_hash(tmp, rel, hex)) {
            tmp.close();
            return true;
        }
        tmp.close();
        Sleep(300);
    }
    return false;
}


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

// 清理分段临时文件。<part>.N 可能还被刚退出的 worker 占着句柄，
// DeleteFile 会失败，所以重试几次。
static void seg_clean_temps(const fs::path& part, int chunks) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        bool left = false;
        for (int i = 0; i < chunks; ++i) {
            fs::path p = seg_temp(part, i);
            if (!fx_exists(p)) continue;
            fx_remove(p);
            if (fx_exists(p)) left = true;
        }
        if (!left) return;
        Sleep(150);
    }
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

    // 段长固定窗口 8~64MB，而不是"总量均分"：
    //   - 太小 → 请求次数多、握手开销占比高
    //   - 太大 → 取消/断电时丢掉的数据多（part 只保留已落盘的连续前缀）
    // 目标是每个 worker 大约分到 8 段，兼顾并行度和落盘粒度。
    u64 chunk = remainAll / ((u64)want * 8);
    const u64 kMinChunk = 8ull * 1024 * 1024;
    const u64 kMaxChunk = 64ull * 1024 * 1024;
    if (chunk < kMinChunk) chunk = kMinChunk;
    if (chunk > kMaxChunk) chunk = kMaxChunk;
    const u64 kAlign = 1024 * 1024;
    chunk = ((chunk + kAlign - 1) / kAlign) * kAlign;
    int chunks = (int)((remainAll + chunk - 1) / chunk);
    if (chunks < 2) return -1;
    if (chunks > 200000) return -1;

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
        WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, 3000);
        for (HANDLE h : threads) CloseHandle(h);
        seg_clean_temps(part, chunks);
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

    // 取消时 worker 可能还卡在 recv 上（最长 60s 超时），这里只等 3 秒；
    // 没退出的 worker 会在自己退出时删掉临时文件。
    WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, aborted ? 3000 : 15000);
    for (HANDLE h : threads) CloseHandle(h);

    seg_clean_temps(part, chunks);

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

static bool pull_one_gui(Conn& c, const std::string& host, int port,
                         const Entry& e, const fs::path& outdir, bool verify, u64& moved_out) {
    moved_out = 0;
    fs::path dest;
    if (!safe_join(outdir, e.rel, dest)) {
        log_w(L"下载失败：服务端返回了非法路径：" + u8_to_w(e.rel));
        return false;
    }
    fs::path part = dest; part += L".part";
    std::error_code ec;

    fs::path parent = dest.parent_path();
    if (!parent.empty() && !fx_mkdirs(parent)) {
        log_w(L"下载失败：无法创建目录 " + parent.wstring());
        return false;
    }

    auto verify_file = [&](const fs::path& p) -> int {   // 1=一致 0=不一致 -1=无法校验
        std::string local, remote;
        if (!sha256_file(p, local)) return -1;
        if (!fetch_hash_fresh(host, port, e.rel, remote)) return -1;
        return (local == remote) ? 1 : 0;
    };

    u64 have = 0;
    bool partExists = fx_exists(part);
    if (partExists) {
        u64 psz = 0;
        if (!fx_size(part, psz) || psz > e.size) { fx_remove(part); partExists = false; }
        else have = psz;
    }

    if (partExists && have == e.size) {
        if (!verify) {
            if (fx_rename(part, dest, ec)) {
                log_w(L"跳过（已完整）：" + u8_to_w(e.rel));
                return true;
            }
            fx_remove(part); partExists = false; have = 0;
        } else {
            int r = verify_file(part);
            if (r == 1) {
                if (fx_rename(part, dest, ec)) {
                    log_w(L"跳过（已完整且校验通过）：" + u8_to_w(e.rel));
                    return true;
                }
                log_w(L"无法重命名：" + part.wstring());
                return false;
            }
            if (r < 0) {
                log_w(L"校验失败：无法读取本地 .part 或服务器哈希：" + u8_to_w(e.rel));
                return false;
            }
            log_w(L"已存在 .part 校验不一致，重新下载：" + u8_to_w(e.rel));
            fx_remove(part); partExists = false;
        }
    }

    if (verify && fx_exists(dest)) {
        u64 dsz = 0;
        if (fx_size(dest, dsz) && dsz == e.size) {
            int r = verify_file(dest);
            if (r == 1) { log_w(L"跳过（目标已存在且校验通过）：" + u8_to_w(e.rel)); return true; }
            if (r == 0) log_w(L"目标文件校验不一致，重新下载：" + u8_to_w(e.rel));
        }
    }
    if (!partExists) have = 0;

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

    auto reconnect = [&]() -> bool {
        c.close();
        c.s = connect_to(host, port);
        if (c.s == INVALID_SOCKET) return false;
        return do_handshake(c);
    };

    for (int attempt = 1; attempt <= 3; ++attempt) {
        if (InterlockedCompareExchange(&g_dlCancel, 0, 0)) { c.close(); return false; }
        if (attempt > 1) {
            log_w(L"正在重连...（第 " + std::to_wstring(attempt) + L" 次）");
            if (!reconnect()) { Sleep(1000); continue; }
            u64 psz = 0;
            have = fx_size(part, psz) ? psz : 0;
        } else if (c.s == INVALID_SOCKET) {
            if (!reconnect()) { Sleep(500); continue; }
        }

        if (!c.writeLine("GET " + pct_encode(e.rel) + " " + std::to_string(have))) {
            c.close(); Sleep(300); continue;
        }
        std::string line;
        if (!c.readLine(line)) { c.close(); Sleep(500); continue; }
        auto t = split_sp(line);
        if (t.empty() || t[0] != "OK") {
            log_w(L"下载失败：" + u8_to_w(e.rel) + L" — " + Shorten(line));
            return false;
        }
        u64 total = 0;
        if (t.size() < 2 || !parse_u64(t[1], total)) { c.close(); continue; }
        if (total != e.size) {
            log_w(L"下载失败：文件大小在服务端发生了变化（列表 " +
                  u8_to_w(human_size(e.size)) + L"，服务端 " + u8_to_w(human_size(total)) + L"）");
            c.close();
            continue;
        }

        FILE* f = fx_fopen(part, L"ab");
        if (!f) {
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

        int idleWaitMs = 0;
        while (remain > 0) {
            if (InterlockedCompareExchange(&g_dlActive, 1, 1) == 0) { ok = false; break; }
            if (InterlockedCompareExchange(&g_dlCancel, 0, 0)) { ok = false; break; }
            if (!wait_readable(c.s, 200)) {
                idleWaitMs += 200;
                if (idleWaitMs >= 60000) { ok = false; break; }
                continue;
            }
            idleWaitMs = 0;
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

        if (InterlockedCompareExchange(&g_dlCancel, 0, 0)) {
            log_w(L"已取消：" + u8_to_w(e.rel));
            c.close();
            return false;
        }
        if (!ok) {
            log_w(L"传输中断：" + u8_to_w(e.rel) + L"（已写入 " + u8_to_w(human_size(done)) + L"）");
            c.close();
            Sleep(500);
            continue;
        }

        {
            double secs = (GetTickCount64() - t0) / 1000.0;
            return finalize_download(host, port, e, part, dest, verify, done - have, secs);
        }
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
        EnterCriticalSection(&g_dlcs);
        g_lastOk = 0; g_lastFail = (int)files.size();
        LeaveCriticalSection(&g_dlcs);
        InterlockedExchange(&g_dlActive, 0);
        PostMessage(g_hwnd, WM_APP_DLDONE, 0, 0);
        return 0;
    }
    Conn c; c.s = s;
    if (!do_handshake(c)) {
        log_w(L"下载失败：握手失败");
        c.close();
        EnterCriticalSection(&g_dlcs);
        g_lastOk = 0; g_lastFail = (int)files.size();
        LeaveCriticalSection(&g_dlcs);
        InterlockedExchange(&g_dlActive, 0);
        PostMessage(g_hwnd, WM_APP_DLDONE, 0, 0);
        return 0;
    }

    size_t okc = 0, failc = 0;
    bool cancelled = false;
    for (size_t i = 0; i < files.size(); ++i) {
        if (InterlockedCompareExchange(&g_dlActive, 1, 1) == 0) break;
        if (InterlockedCompareExchange(&g_dlCancel, 0, 0)) { cancelled = true; break; }
        EnterCriticalSection(&g_dlcs);
        g_dlIndex = (int)i + 1;
        g_dlCount = (int)files.size();
        LeaveCriticalSection(&g_dlcs);

        u64 moved = 0;
        bool ok = pull_one_gui(c, host, port, files[i], out, verify, moved);
        if (ok) {
            ++okc;
            EnterCriticalSection(&g_dlcs);
            g_batchDoneAcc += files[i].size;
            LeaveCriticalSection(&g_dlcs);
        } else if (InterlockedCompareExchange(&g_dlCancel, 0, 0)) {
            cancelled = true;
        } else {
            ++failc;
        }
        PostMessage(g_hwnd, WM_APP_FILEDONE,
                    (WPARAM)(i < idxs.size() ? idxs[i] : i), (LPARAM)(ok ? 1 : 0));
        if (cancelled) break;
    }
    c.writeLine("QUIT");
    c.close();

    if (cancelled) log_w(L"已取消：成功 " + std::to_wstring(okc) + L"，失败 " + std::to_wstring(failc));
    else log_w(L"全部结束：成功 " + std::to_wstring(okc) + L"，失败 " + std::to_wstring(failc));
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

// 卡片：柔和投影 + 纯白 14px 圆角 + 1px 淡边框
static void DrawCard(Gdiplus::Graphics& g, const RECT& rc) {
    for (int i = 3; i >= 1; --i) {
        RECT sh = rc;
        InflateRect(&sh, S(i), S(i));
        OffsetRect(&sh, 0, S(1));
        ui::FillRound(g, sh, S(14 + i), Gdiplus::Color(5, 15, 23, 42));
    }
    ui::FillRound(g, rc, S(14), ui::kCard);
    ui::StrokeRound(g, rc, S(14), ui::kBorder, 1.0f);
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

// 卡片标题：浅蓝小图标 + 13px 半粗标题（所有卡片统一）
static void DrawCardTitle(Gdiplus::Graphics& g, const RECT& rc, wchar_t glyph,
                          const std::wstring& text) {
    int cy = (rc.top + rc.bottom) / 2;
    int box = S(20);
    RECT tile;
    tile.left = rc.left;
    tile.right = rc.left + box;
    tile.top = cy - box / 2;
    tile.bottom = cy + box / 2;
    ui::FillRound(g, tile, S(6), ui::kAccentSoft);
    DrawGlyphAt(g, ui::Glyph(glyph).c_str(), tile, g_fIconSm, ui::kAccent);
    RECT tr = rc;
    tr.left = tile.right + S(8);
    DrawTextAt(g, text, tr, g_fBold, ui::kTextSoft);
}

// 背景：自定义图片（做模糊）> 默认干净浅灰蓝 + 极淡蓝/紫光晕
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
        ui::FillRect(g, rc, Gdiplus::Color(150, 246, 248, 252));
        return;
    }

    // 默认背景：干净的浅灰蓝，叠非常轻的蓝色/紫色光晕
    ui::FillRect(g, rc, ui::kBg);
    {
        int bw = W / 8, bh = H / 8;
        if (bw < 24) bw = 24;
        if (bh < 24) bh = 24;
        Gdiplus::Bitmap small(bw, bh, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics sg(&small);
            sg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::SolidBrush base(ui::kBg);
            sg.FillRectangle(&base, 0, 0, bw, bh);
            auto blob = [&](float cx, float cy, float r, Gdiplus::Color c) {
                Gdiplus::SolidBrush b(c);
                sg.FillEllipse(&b, cx - r, cy - r, r * 2.0f, r * 2.0f);
            };
            blob(bw * 0.06f, bh * 0.02f, bw * 0.52f, Gdiplus::Color(12, 96, 165, 250));   // 左上蓝
            blob(bw * 0.96f, bh * 0.04f, bw * 0.40f, Gdiplus::Color(8, 167, 139, 250));   // 右上紫
            blob(bw * 0.60f, bh * 1.00f, bw * 0.55f, Gdiplus::Color(7, 56, 189, 248));    // 底部浅蓝
        }
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&small, Gdiplus::Rect(rc.left, rc.top, W, H));
    }
}

static void DrawHeader(Gdiplus::Graphics& g, const RECT& client) {
    (void)client;
    ui::FillRect(g, L.header, ui::kCard);
    RECT line = R(0, 75, 880, 1);
    ui::FillRect(g, line, ui::kBorder);

    // logo
    if (g_logo) {
        RECT dst = R(20, 19, 38, 38);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.DrawImage(g_logo, Gdiplus::Rect(dst.left, dst.top,
                                          dst.right - dst.left, dst.bottom - dst.top));
    }

    // 品牌名 + 副标题
    DrawTextAt(g, L"filexfer", R(68, 13, 260, 26), g_fTitle, ui::kText);
    DrawTextAt(g, L"大文件点对点传输", R(69, 40, 260, 18), g_fSmall, ui::kMuted);

    // 「发送文件 / 接收文件」分段控件的浅灰胶囊底
    ui::FillRound(g, L.segBox, S(20), ui::kSegBg);
    ui::StrokeRound(g, L.segBox, S(20), ui::kBorder, 1.0f);
}

static void DrawProgressBar(Gdiplus::Graphics& g, const RECT& rc, int pct, bool active) {
    int h = rc.bottom - rc.top;
    int r = h / 2;
    ui::FillRound(g, rc, r, ui::kTrack);
    if (pct > 0) {
        RECT f = rc;
        f.right = rc.left + (int)((long long)(rc.right - rc.left) * pct / 100);
        if (f.right - f.left < h) f.right = f.left + h;
        if (f.right > rc.right) f.right = rc.right;
        ui::FillRound(g, f, r, active ? ui::kAccent : ui::kSuccess);
    }
}

static void DrawSendPanel(Gdiplus::Graphics& g) {
    // 卡片 1：分享内容 + 端口
    DrawCard(g, L.s1);
    DrawCardTitle(g, L.s1Label, ui::kGlyphFolder, L"分享内容");
    DrawTextAt(g, g_shareSummary, L.s1Summary, g_fTiny, ui::kMuted, ui::HRight);
    DrawTextAt(g, L"端口", L.portLabel, g_fSmall, ui::kMuted, ui::HRight);
    ui::DrawInputBox(g, L.portBox, GetFocus() == hPortEdit);
    DrawTextAt(g, L"双方需一致，一般不用改", L.portHint, g_fTiny, ui::kFaint);

    // 卡片 2：分享状态
    DrawCard(g, L.s2);
    if (g_serverRunning) {
        int cy = (L.stateText.top + L.stateText.bottom) / 2;
        Gdiplus::SolidBrush halo(Gdiplus::Color(255, 220, 252, 231));
        g.FillEllipse(&halo, (Gdiplus::REAL)(L.stateText.left),
                      (Gdiplus::REAL)(cy - S(6)), (Gdiplus::REAL)S(12), (Gdiplus::REAL)S(12));
        Gdiplus::SolidBrush dot(ui::kSuccess);
        g.FillEllipse(&dot, (Gdiplus::REAL)(L.stateText.left + S(3)),
                      (Gdiplus::REAL)(cy - S(3)), (Gdiplus::REAL)S(6), (Gdiplus::REAL)S(6));
        RECT st = L.stateText;
        st.left += S(18);
        DrawTextAt(g, L"正在分享 · 端口 " + std::to_wstring(g_port), st, g_fSmall, ui::kMuted);
        std::wstring u = u8_to_w(g_url);
        if (u.empty()) u = L"—";
        DrawTextAt(g, u, L.urlText, g_fUrl, ui::kAccent);
    } else {
        DrawTextAt(g, L"还没有开始分享", L.stateText, g_fBold, ui::kTextSoft);
        DrawTextAt(g, L"添加文件夹或文件后，点「开始分享」", L.urlText, g_fSmall, ui::kMuted);
    }
    DrawTextAt(g, L"分享地址", L.addrLabel, g_fSmall, ui::kMuted, ui::HRight);

    // 卡片 3：日志
    DrawCard(g, L.s3);
    DrawCardTitle(g, L.logLabel, ui::kGlyphList, L"运行日志");
}

static void DrawReceivePanel(Gdiplus::Graphics& g) {
    DrawCard(g, L.r1);
    DrawCardTitle(g, L.r1Label, ui::kGlyphLink, L"对方地址");
    ui::DrawInputBox(g, L.addrBox, GetFocus() == hAddrEdit);

    DrawCard(g, L.r2);
    DrawCardTitle(g, L.r2Label, ui::kGlyphList, L"文件列表");

    DrawCard(g, L.r3);
    DrawTextAt(g, L"保存到", L.outLabel, g_fSmall, ui::kMuted, ui::HRight);
    ui::DrawInputBox(g, L.outBox, false);

    bool active = InterlockedCompareExchange(&g_dlActive, 1, 1) != 0;
    DrawProgressBar(g, L.progress, g_progressPct, active);
    DrawTextAt(g, g_statusText, L.statusText, g_fSmall, active ? ui::kTextSoft : ui::kMuted);
}

// 角落里的版本号（很淡，不抢视线）
static void DrawVersion(Gdiplus::Graphics& g) {
    RECT rc = R(16, 724, 832, 14);
    DrawTextAt(g, L"v1.1.2", rc, g_fTiny, Gdiplus::Color(255, 203, 213, 225), ui::HRight);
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
        DrawVersion(g);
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
enum BtnKind { BK_PRIMARY, BK_SECONDARY, BK_SEG, BK_CHIP, BK_GHOST, BK_CHECK };

static BtnKind KindOf(int id) {
    switch (id) {
        case IDC_BTN_START:
        case IDC_BTN_CONNECT:
        case IDC_BTN_DL:      return BK_PRIMARY;
        case IDC_BTN_ALL:
        case IDC_ADDRMODE:    return BK_CHIP;
        case IDC_BTN_BG:      return BK_GHOST;
        case IDC_CHK_VERIFY:  return BK_CHECK;
        case IDC_BTN_SEND:
        case IDC_BTN_RECV:    return BK_SEG;
        default:              return BK_SECONDARY;
    }
}

static const wchar_t* IconOf(int id) {
    switch (id) {
        case IDC_BTN_ADDFOLDER: return L"\xE8B7";   // folder
        case IDC_BTN_ADDFILE:   return L"\xE8A5";   // document
        case IDC_BTN_REMOVE:    return L"\xE74D";   // delete
        case IDC_BTN_CLEAR:     return L"\xE894";   // clear
        case IDC_BTN_CANCEL:    return L"\xE711";   // cancel
        case IDC_BTN_BROWSE:
        case IDC_BTN_OPEN:      return L"\xE838";   // open folder
        case IDC_BTN_COPY:      return L"\xE8C8";   // copy
        case IDC_BTN_CONNECT:   return L"\xE71B";   // link
        case IDC_BTN_DL:        return L"\xE896";   // download
        case IDC_BTN_START:     return L"\xE768";   // play
        case IDC_BTN_SEND:      return L"\xE898";   // upload
        case IDC_BTN_RECV:      return L"\xE896";   // download
        case IDC_BTN_ALL:       return L"\xE73E";   // check
        case IDC_ADDRMODE:      return L"\xE774";   // globe
        case IDC_BTN_HIST:      return L"\xE81C";   // history
        case IDC_BTN_BG:        return L"\xE790";   // color
        default:                return nullptr;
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

    // 子窗口是方的：先把整个客户区刷成按钮所在背景，圆角外不会露出旧像素
    Gdiplus::Color backdrop = (kind == BK_SEG) ? ui::kSegBg : ui::kCard;
    ui::FillRect(g, rc, backdrop);

    const int radius = S((kind == BK_SEG || kind == BK_CHIP) ? 16 : 10);

    // 复选框：圆角方框 + 白色勾
    if (kind == BK_CHECK) {
        int box = S(18);
        RECT cb;
        cb.left = rc.left + S(2);
        cb.top = (rc.top + rc.bottom) / 2 - box / 2;
        cb.right = cb.left + box;
        cb.bottom = cb.top + box;
        ui::FillRound(g, cb, S(5), g_verify ? ui::kAccent : ui::kCard);
        ui::StrokeRound(g, cb, S(5), g_verify ? ui::kAccent : ui::kBorderStrong, 1.2f);
        if (g_verify)
            DrawGlyphAt(g, L"\xE73E", cb, g_fIcon, Gdiplus::Color(255, 255, 255, 255));
        RECT tr = rc;
        tr.left = cb.right + S(10);
        DrawTextAt(g, label, tr, g_fBody, g_verify ? ui::kText : ui::kMuted);
        return;
    }

    bool isStop = (id == IDC_BTN_START && g_serverRunning);
    if (isStop) label = L"停止分享";

    Gdiplus::Color bg = ui::kCard;
    Gdiplus::Color fg = ui::kTextSoft;
    Gdiplus::Color border = ui::kBorder;
    bool drawBorder = true;

    if (kind == BK_PRIMARY) {
        drawBorder = false;
        if (disabled) {
            bg = ui::kAccentDis;
            fg = Gdiplus::Color(255, 255, 255, 255);
        } else if (isStop) {
            drawBorder = true;
            bg = pressed ? Gdiplus::Color(255, 254, 202, 202)
                         : (hover ? ui::kDangerSft : ui::kCard);
            fg = ui::kDanger;
            border = pressed ? Gdiplus::Color(255, 248, 113, 113) : ui::kDangerBrd;
        } else {
            bg = pressed ? ui::kAccentPress : (hover ? ui::kAccentHov : ui::kAccent);
            fg = Gdiplus::Color(255, 255, 255, 255);
        }
    } else if (kind == BK_SECONDARY) {
        if (disabled) {
            bg = ui::kCardAlt;
            fg = ui::kFaint;
        } else if (pressed) {
            bg = ui::kAccentSoft2;
            fg = ui::kAccent;
            border = ui::kAccentBrd;
        } else if (hover) {
            bg = ui::kAccentSoft;
            fg = ui::kAccent;
            border = ui::kAccentBrd;
        }
    } else if (kind == BK_CHIP) {
        fg = ui::kMuted;
        if (disabled) {
            bg = ui::kCardAlt;
            fg = ui::kFaint;
        } else if (pressed) {
            bg = ui::kAccentSoft2;
            fg = ui::kAccent;
            border = ui::kAccentBrd;
        } else if (hover) {
            bg = ui::kAccentSoft;
            fg = ui::kAccent;
            border = ui::kAccentBrd;
        }
    } else if (kind == BK_GHOST) {
        bg = ui::kCard;
        fg = ui::kMuted;
        drawBorder = false;
        if (disabled) {
            fg = ui::kFaint;
        } else if (pressed) {
            bg = ui::kSegHover;
            fg = ui::kTextSoft;
        } else if (hover) {
            bg = ui::kGhostHover;
            fg = ui::kTextSoft;
        }
    } else {  // BK_SEG
        bool active = (id == IDC_BTN_SEND) ? (g_mode == 0) : (g_mode == 1);
        if (active) {
            bg = ui::kCard;
            fg = ui::kAccent;
            border = ui::kBorder;
            drawBorder = true;
        } else {
            bg = ui::kSegBg;
            fg = ui::kMuted;
            drawBorder = false;
            if (hover || pressed) {
                bg = ui::kSegHover;
                fg = ui::kTextSoft;
            }
        }
    }

    if (bg.GetValue() != backdrop.GetValue() || drawBorder)
        ui::FillRound(g, rc, radius, bg);
    if (drawBorder)
        ui::StrokeRound(g, rc, radius, border, 1.0f);

    // 图标 + 文字整体居中（图标用正方形盒中心对齐，修正边缘/上下错位）
    const wchar_t* iconCh = IconOf(id);
    if (isStop) iconCh = L"\xE71A";
    Gdiplus::Font* textFont = g_fBody;
    if (kind == BK_PRIMARY)      textFont = g_fBold;
    else if (kind == BK_SEG)     textFont = g_fBold;
    else if (kind == BK_CHIP)    textFont = g_fSmallBold;
    else if (kind == BK_GHOST)   textFont = g_fSmall;

    Gdiplus::RectF tbox(0, 0, 0, 0);
    if (!label.empty())
        g.MeasureString(label.c_str(), (INT)label.size(), textFont, Gdiplus::PointF(0, 0), &tbox);

    float iconBox = (float)S(kind == BK_CHIP ? 16 : (kind == BK_GHOST ? 15 : 18));
    float gap = iconCh ? (float)S(6) : 0.0f;
    float totalW = tbox.Width + (iconCh ? iconBox + gap : 0.0f);
    float x = (float)rc.left + ((float)(rc.right - rc.left) - totalW) / 2.0f;
    float cy = (float)(rc.top + rc.bottom) / 2.0f;

    if (iconCh) {
        RECT ir;
        ir.left = (LONG)floorf(x);
        ir.right = (LONG)floorf(x + iconBox);
        ir.top = (LONG)floorf(cy - iconBox / 2.0f);
        ir.bottom = (LONG)floorf(cy + iconBox / 2.0f);
        if (id == IDC_BTN_SEND || id == IDC_BTN_RECV)
            DrawArrowIcon(g, ir, id == IDC_BTN_SEND, fg);
        else if (kind == BK_CHIP)
            DrawGlyphAt(g, iconCh, ir, g_fIconSm, fg);
        else if (kind == BK_GHOST)
            DrawGlyphAt(g, iconCh, ir, g_fIcon, fg);
        else
            DrawGlyphAt(g, iconCh, ir, g_fIconBig, fg);
        x += iconBox + gap;
    }
    if (!label.empty()) {
        RECT tr;
        tr.left = (LONG)floorf(x);
        tr.right = (LONG)floorf(x + tbox.Width + (float)S(2));
        tr.top = (LONG)floorf(cy - tbox.Height / 2.0f);
        tr.bottom = (LONG)floorf(cy + tbox.Height / 2.0f);
        DrawTextAt(g, label, tr, textFont, fg);
    }
}

// ------------------------- 列表自绘（表头 / 行 / 空状态）-------------------------
static bool IsOneOfOurLists(HWND h) {
    return h && (h == hLog || h == hFiles || h == hShareList);
}

static bool IsListHeader(HWND h) {
    if (!h) return false;
    HWND hs[3] = { ListView_GetHeader(hLog), ListView_GetHeader(hFiles),
                   ListView_GetHeader(hShareList) };
    for (HWND x : hs) if (x && x == h) return true;
    return false;
}

// 表头：整块浅灰底 + 次要色文字，不画列分隔线
static LRESULT OnHeaderCustomDraw(const NMCUSTOMDRAW* cd) {
    if (cd->dwDrawStage == CDDS_PREPAINT) {
        RECT rc = cd->rc;
        FillRect(cd->hdc, &rc, g_brHead);
        RECT line = rc;
        line.top = rc.bottom - 1;
        FillRect(cd->hdc, &line, g_brLine);
        return CDRF_NOTIFYITEMDRAW;
    }
    if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
        wchar_t buf[256] = {0};
        HDITEMW hi;
        memset(&hi, 0, sizeof(hi));
        hi.mask = HDI_TEXT;
        hi.pszText = buf;
        hi.cchTextMax = 256;
        if (Header_GetItem(cd->hdr.hwndFrom, (int)cd->dwItemSpec, &hi)) {
            RECT r = cd->rc;
            r.left += S(12);
            r.right -= S(6);
            HGDIOBJ oldFont = SelectObject(cd->hdc, g_hUiFontSm);
            int oldBk = SetBkMode(cd->hdc, TRANSPARENT);
            COLORREF oldTc = SetTextColor(cd->hdc, ui::Rgb(ui::kMuted));
            DrawTextW(cd->hdc, buf, -1, &r,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SetTextColor(cd->hdc, oldTc);
            SetBkMode(cd->hdc, oldBk);
            SelectObject(cd->hdc, oldFont);
        }
        return CDRF_SKIPDEFAULT;
    }
    return CDRF_DODEFAULT;
}

// 表头是 ListView 的子窗口，它的 NM_CUSTOMDRAW 只会发给 ListView 自己，
// 不会冒泡到主窗口；所以子类化 ListView，在它收到通知时直接返回绘制结果。
static LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                         UINT_PTR, DWORD_PTR) {
    if (msg == WM_NOTIFY) {
        LPNMHDR hdr = (LPNMHDR)lp;
        if (hdr && hdr->code == NM_CUSTOMDRAW) {
            HWND hd = ListView_GetHeader(hwnd);
            if (hd && hdr->hwndFrom == hd)
                return OnHeaderCustomDraw((const NMCUSTOMDRAW*)lp);
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// 空列表：淡色圆角图标 + 提示文案
static void DrawListEmpty(HWND lv, HDC hdc, const RECT& rc) {
    wchar_t glyph = ui::kGlyphFolder;
    const wchar_t* hint = L"";
    if (lv == hLog) {
        glyph = ui::kGlyphList;
        hint = L"开始分享后，这里会显示谁在下载什么";
    } else if (lv == hFiles) {
        glyph = ui::kGlyphDownload;
        hint = L"点右上角「连接」后，这里会列出对方的文件";
    } else {
        glyph = ui::kGlyphFolder;
        hint = L"点右边的按钮，添加要分享的文件夹或单个文件";
    }

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    ui::FillRect(g, rc, ui::kCard);

    int tile = S(46);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    RECT box;
    box.left = cx - tile / 2;
    box.right = box.left + tile;
    box.top = cy - tile - S(8);
    box.bottom = box.top + tile;
    ui::FillRound(g, box, S(14), ui::kCardAlt);
    ui::StrokeRound(g, box, S(14), ui::kBorder, 1.0f);
    DrawGlyphAt(g, ui::Glyph(glyph).c_str(), box, g_fIconEmpty,
                Gdiplus::Color(255, 203, 213, 225));

    RECT tr;
    tr.left = rc.left;
    tr.right = rc.right;
    tr.top = box.bottom + S(12);
    tr.bottom = tr.top + S(20);
    DrawTextAt(g, hint, tr, g_fSmall, ui::kFaint, ui::HCenter);
}

// GDI+ 颜色 -> COLORREF（列表交给系统原生绘制，避免自绘行的悬停残影/闪烁）
static COLORREF ListClr(Gdiplus::Color c) {
    return RGB(c.GetR(), c.GetG(), c.GetB());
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
    g_url.clear();
    if (g_share.empty()) {
        MessageBoxW(g_hwnd, L"请先添加要分享的文件夹或文件", L"提示", MB_ICONINFORMATION);
        return;
    }
    if (ShareScanPending()) {
        g_scanStartPending = true;
        g_statusText = L"正在扫描分享内容，完成后自动开始分享…";
        InvalidateRect(g_hwnd, nullptr, FALSE);
        return;
    }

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
        log_w(L"当前分享地址：" + u8_to_w(g_url) + L"（可点右侧「分享地址」切换）");
    log_w(L"把地址发给朋友，用浏览器打开就能下载");

    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void StopServer() {
    if (!g_serverRunning) return;
    g_serverRunning = false;
    g_url.clear();
    if (g_listenSock != INVALID_SOCKET) { closesocket(g_listenSock); g_listenSock = INVALID_SOCKET; }
    if (g_srvThread) { WaitForSingleObject(g_srvThread, 2000); CloseHandle(g_srvThread); g_srvThread = nullptr; }
    // 等已接入的连接线程收尾（它们有 15s 接收超时；这里最多等 1s）
    for (int i = 0; i < 20 && InterlockedCompareExchange(&g_connCount, 0, 0) > 0; ++i)
        Sleep(50);

    EnableWindow(hAddDirBtn, TRUE);
    EnableWindow(hAddFileBtn, TRUE);
    EnableWindow(hRemoveBtn, TRUE);
    EnableWindow(hClearBtn, TRUE);
    EnableWindow(hPortEdit, TRUE);
    log_w(L"已停止分享");
    InvalidateRect(g_hwnd, nullptr, FALSE);
}
static bool CopyText(const std::wstring& s) {
    if (s.empty()) return false;
    if (!OpenClipboard(g_hwnd)) return false;
    bool ok = false;
    EmptyClipboard();
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* p = GlobalLock(h);
        if (p) {
            memcpy(p, s.c_str(), bytes);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
            if (!ok) GlobalFree(h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
    return ok;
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

// 从地址框发起连接（「连接」按钮和 --connect 启动参数共用）
static void StartConnect() {
    if (g_connectBusy) return;
    wchar_t buf[512] = {0};
    GetWindowTextW(hAddrEdit, buf, 512);
    std::string host; int port = kDefaultPort;
    if (!ParseAddr(buf, host, port)) {
        MessageBoxW(g_hwnd, L"地址格式不对，正确写法类似：\n100.64.0.1:7801 或 http://192.168.1.5:7801",
                    L"提示", MB_ICONWARNING);
        return;
    }
    g_connectBusy = true;
    EnableWindow(hConnectBtn, FALSE);
    SetStatus(L"正在连接 " + u8_to_w(host) + L":" + std::to_wstring(port) + L" ...");
    log_w(L"正在连接 " + u8_to_w(host) + L":" + std::to_wstring(port) + L" ...");
    ListCtx* ctx = new ListCtx(); ctx->host = host; ctx->port = port;
    HANDLE h = CreateThread(nullptr, 0, list_thread, ctx, 0, nullptr);
    if (h) CloseHandle(h);
    else {
        delete ctx;
        g_connectBusy = false;
        EnableWindow(hConnectBtn, TRUE);
        SetStatus(L"连接线程创建失败");
    }
}

// 远程列表的显示模型：顶部是"文件夹"快捷行（勾一下=整包下载），下面是所有文件行
struct RemoteRow {
    bool        isFile;
    bool        all;       // 勾选 = 整个分享全部文件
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

    // 0) 整个分享（勾一下 = 下载全部文件，相当于下载这个文件夹）
    if (!g_remote.empty()) {
        RemoteRow r;
        r.isFile = false;
        r.all = true;
        r.fileIdx = 0;
        r.size = 0;
        for (const auto& e : g_remote) r.size += e.size;
        r.label = L"[整个分享] 全部文件（" + std::to_wstring(g_remote.size()) + L" 个文件）";
        g_rows.push_back(r);
    }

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
        r.all = false;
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
        r.all = false;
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
        ListView_SetItemText(hFiles, (int)i, 2,
                             (LPWSTR)(g_rows[i].isFile ? L"未下载"
                                                       : (g_rows[i].all ? L"全部" : L"文件夹")));
    }
    ListView_SetItemState(hFiles, (UINT)-1, 0, LVIS_SELECTED | LVIS_FOCUSED);
}

// 低完整性沙箱提示（写普通目录被 Windows 拒绝时给出可执行建议）
static std::wstring low_il_hint() {
    if (!process_is_low_integrity()) return L"";
    return L"\n\n提示：当前程序运行在「低完整性(Low)」沙箱环境中，"
           L"Windows 不允许它写入普通目录。\n"
           L"请把保存目录改到程序所在目录下的 downloads 文件夹，"
           L"或关闭沙箱 / 换一台正常 Windows 电脑运行。";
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

    std::vector<char> picked(g_remote.size(), 0);
    int n = ListView_GetItemCount(hFiles);
    for (int i = 0; i < n; ++i) {
        if (!ListView_GetCheckState(hFiles, i)) continue;
        if (i < 0 || i >= (int)g_rows.size()) continue;
        const RemoteRow& r = g_rows[i];
        if (r.isFile) {
            if (r.fileIdx < g_remote.size()) picked[r.fileIdx] = 1;
        } else if (r.all) {
            for (size_t k = 0; k < g_remote.size(); ++k) picked[k] = 1;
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
    if (!fx_mkdirs(fs::path(outW))) {
        std::wstring msg = L"保存目录不可用或无法创建：\n" + outW +
                           L"\n\n请点「选择目录」换一个文件夹。";
        msg += low_il_hint();
        MessageBoxW(g_hwnd, msg.c_str(), L"提示", MB_ICONWARNING);
        return;
    }
    EnterCriticalSection(&g_dlcs);
    g_lastError.clear();
    LeaveCriticalSection(&g_dlcs);
    log_w(L"开始下载 " + std::to_wstring(sel.size()) + L" 个文件，保存到：" + outW);

    DlCtx* ctx = new DlCtx();
    ctx->files = sel;
    ctx->idxs = selIdx;
    ctx->out = fs::path(outW);
    ctx->verify = g_verify;
    ctx->host = g_remoteHost;
    ctx->port = g_remotePort;

    InterlockedExchange(&g_dlActive, 1);
    InterlockedExchange(&g_dlCancel, 0);
    EnterCriticalSection(&g_dlcs);
    g_dlDone = 0; g_dlTotal = 0; g_dlSpeed = 0; g_dlIndex = 0; g_dlCount = (int)sel.size();
    g_batchDoneAcc = 0; g_batchTotal = batchTotal;
    g_lastOk = 0; g_lastFail = 0;
    LeaveCriticalSection(&g_dlcs);

    g_progressPct = 0;
    EnableWindow(hDlBtn, FALSE);
    EnableWindow(hCancelBtn, TRUE);
    SetStatus(L"准备开始...");
    HANDLE h = CreateThread(nullptr, 0, download_thread, ctx, 0, nullptr);
    if (h) CloseHandle(h);
    else {
        InterlockedExchange(&g_dlActive, 0);
        EnableWindow(hDlBtn, TRUE);
        EnableWindow(hCancelBtn, FALSE);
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
    HWND btns[] = { hSegSend, hSegRecv, hBgBtn, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn,
                    hShareBtn, hCopyBtn, hConnectBtn, hAllBtn, hOutBtn, hDlBtn, hCancelBtn,
                    hVerifyBtn, hOpenBtn, hHistBtn, hAddrMode };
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
static void ApplyStartupArgs(const std::wstring& cmdline);

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        BuildLayout();
        CreateControls();
        if (process_is_low_integrity()) {
            log_w(L"警告：当前程序运行在低完整性(Low)沙箱中，可能无法写入普通保存目录");
            SetStatus(L"注意：当前为低权限沙箱，可能无法写入普通目录；请直接双击 exe 启动");
        }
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

    // 原生 EDIT 统一刷成白底深色字，和自绘的白色圆角外框融为一体
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HWND ctl = (HWND)lParam;
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, OPAQUE);
        SetBkColor(hdc, RGB(255, 255, 255));
        SetTextColor(hdc, ui::Rgb((ctl && !IsWindowEnabled(ctl)) ? ui::kFaint : ui::kText));
        return (LRESULT)g_brCard;
    }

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
        int code = HIWORD(wParam);
        // 输入框聚焦/失焦时重绘外框（原生 EDIT 不会让父窗口自动重画）
        if (code == EN_SETFOCUS || code == EN_KILLFOCUS) {
            if (id == IDC_EDT_ADDR) InvalidateRect(hwnd, &L.addrBox, FALSE);
            else if (id == IDC_EDT_PORT) InvalidateRect(hwnd, &L.portBox, FALSE);
            else if (id == IDC_EDT_OUT) InvalidateRect(hwnd, &L.outBox, FALSE);
            break;
        }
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
            if (!g_serverRunning || g_url.empty()) {
                MessageBoxW(hwnd, L"还没有开始分享，没有可复制的地址", L"提示", MB_ICONINFORMATION);
            } else if (CopyText(u8_to_w(g_url))) {
                MessageBoxW(hwnd, (L"地址已复制：\r\n\r\n" + u8_to_w(g_url)).c_str(),
                            L"已复制", MB_ICONINFORMATION);
            } else {
                MessageBoxW(hwnd, L"复制到剪贴板失败（可能被其它程序占用）", L"提示", MB_ICONWARNING);
            }
            break;

        case IDC_BTN_ADDFOLDER: {
            if (g_serverRunning) break;
            std::string p = PickFolder(hwnd, L"选择要分享的文件夹");
            if (!p.empty() && AddShareItem(u8_to_w(p), true)) CommitShareChange();
            break;
        }
        case IDC_BTN_ADDFILE: {
            if (g_serverRunning) break;
            auto files = PickFiles(hwnd);
            bool changed = false;
            for (auto& f : files) changed = AddShareItem(u8_to_w(f), false) || changed;
            if (changed) CommitShareChange();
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
            CommitShareChange();
            break;
        }
        case IDC_BTN_CLEAR:
            if (g_serverRunning) break;
            g_share.clear();
            CommitShareChange();
            break;

        case IDC_BTN_CONNECT:
            StartConnect();
            break;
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

        case IDC_BTN_CANCEL:
            if (InterlockedCompareExchange(&g_dlActive, 1, 1)) {
                InterlockedExchange(&g_dlCancel, 1);
                SetStatus(L"正在取消...");
                EnableWindow(hCancelBtn, FALSE);
            }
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
            if (InterlockedCompareExchange(&g_dlActive, 1, 1)) {
                InterlockedExchange(&g_dlCancel, 1);
                for (int i = 0; i < 50 && InterlockedCompareExchange(&g_dlActive, 1, 1); ++i)
                    Sleep(100);
            }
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
            if (IsOneOfOurLists(from)) {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lParam;
                DWORD stage = cd->nmcd.dwDrawStage;
                if (stage == CDDS_PREPAINT) {
                    if (ListView_GetItemCount(from) == 0) {
                        DrawListEmpty(from, cd->nmcd.hdc, cd->nmcd.rc);
                        return CDRF_SKIPDEFAULT;
                    }
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (stage == CDDS_ITEMPREPAINT)
                    return CDRF_NOTIFYSUBITEMDRAW;
                if ((stage & (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) ==
                    (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                    // 行/文字交给系统画（勾选框、选中高亮、悬停都不会残影/闪烁），
                    // 这里只设置每行、每个子项的颜色。
                    int idx = (int)cd->nmcd.dwItemSpec;
                    int sub = cd->iSubItem;
                    bool sel = (ListView_GetItemState(from, idx, LVIS_SELECTED) & LVIS_SELECTED) != 0;
                    if (sel) {
                        cd->clrTextBk = ListClr(ui::kSelected);
                        cd->clrText = RGB(255, 255, 255);
                        return CDRF_NEWFONT;
                    }
                    cd->clrTextBk = (idx % 2) ? ListClr(ui::kCard) : ListClr(ui::kZebra);
                    Gdiplus::Color fg = ui::kText;
                    if (from == hLog) {
                        fg = (sub == 0) ? ui::kMuted : ui::kText;
                    } else if (from == hFiles) {
                        fg = (sub == 0) ? ui::kTextSoft : ui::kMuted;
                        if (sub == 2) {
                            wchar_t text[128] = {0};
                            ListView_GetItemText(from, idx, sub, text, 128);
                            if (wcscmp(text, L"已完成") == 0) fg = ui::kSuccess;
                            else if (wcscmp(text, L"失败") == 0) fg = ui::kDanger;
                        }
                    } else {
                        fg = (sub == 0) ? ui::kText : ui::kMuted;
                    }
                    cd->clrText = ListClr(fg);
                    return CDRF_NEWFONT;
                }
                return CDRF_DODEFAULT;
            }
            if (IsListHeader(from))
                return OnHeaderCustomDraw((const NMCUSTOMDRAW*)lParam);
        }
        break;
    }

    case WM_APP_LISTED: {
        RememberHost(g_remoteHost, g_remotePort);
        g_connectBusy = false;
        EnableWindow(hConnectBtn, TRUE);
        FillRemoteList();
        SetStatus(L"已连接，选择文件后点「下载选中」");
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
        EnableWindow(hCancelBtn, FALSE);
        int okc = 0, failc = 0;
        u64 acc = 0, tot = 0;
        EnterCriticalSection(&g_dlcs);
        okc = g_lastOk; failc = g_lastFail;
        acc = g_batchDoneAcc; tot = g_batchTotal;
        LeaveCriticalSection(&g_dlcs);
        bool cancelled = InterlockedCompareExchange(&g_dlCancel, 0, 0) != 0;
        std::wstring lastErr;
        EnterCriticalSection(&g_dlcs);
        lastErr = g_lastError;
        LeaveCriticalSection(&g_dlcs);
        int pct = 0;
        if (tot) pct = (int)((acc > tot ? tot : acc) * 100 / tot);
        g_progressPct = (failc == 0 && !cancelled) ? 100 : pct;

        wchar_t buf[256];
        if (cancelled) swprintf(buf, 256, L"已取消：成功 %d 个，失败 %d 个", okc, failc);
        else swprintf(buf, 256, L"下载结束：成功 %d 个，失败 %d 个", okc, failc);
        g_statusText = buf;
        InterlockedExchange(&g_dlCancel, 0);
        InvalidateRect(hwnd, nullptr, FALSE);

        if (!IsWindowVisible(hwnd)) {
            TrayBalloon(cancelled ? L"filexfer 已取消" : L"filexfer 下载完成", buf);
        } else if (failc > 0 && !cancelled) {
            // 自动留一份失败记录，方便用户反馈问题
            {
                std::wstring cfg = app_config_path();
                fs::path dir = fs::path(cfg).parent_path();
                fx_mkdirs(dir);
                SYSTEMTIME st; GetLocalTime(&st);
                char ts[64];
                snprintf(ts, sizeof(ts), "[%04d-%02d-%02d %02d:%02d:%02d] ",
                         st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
                std::string line = std::string(ts) +
                    "failed=" + std::to_string(failc) +
                    " last_error=" + w_to_u8(lastErr) + "\r\n";
                FILE* f = fx_fopen(dir / L"last-error.txt", L"ab");
                if (f) { fwrite(line.data(), 1, line.size(), f); fclose(f); }
            }
            std::wstring msg = L"有 " + std::to_wstring(failc) + L" 个文件下载失败。";
            if (!lastErr.empty()) msg += L"\n\n最近一次错误：\n" + lastErr;
            msg += low_il_hint();
            MessageBoxW(hwnd, msg.c_str(), L"下载失败", MB_ICONWARNING | MB_OK);
        }
        break;
    }

    case WM_APP_STATUS: {
        std::wstring* p = (std::wstring*)lParam;
        if (p) { SetStatus(*p); delete p; }
        break;
    }

    case WM_APP_LISTFAIL: {
        std::wstring* p = (std::wstring*)lParam;
        std::wstring msg = p ? *p : std::wstring(L"连接失败");
        delete p;
        g_connectBusy = false;
        EnableWindow(hConnectBtn, TRUE);
        SetStatus(msg);
        MessageBoxW(hwnd, msg.c_str(), L"连接失败", MB_ICONWARNING | MB_OK);
        break;
    }

    case WM_APP_SCAN: {
        size_t n = g_scanFound.load();
        u64 b = g_scanFoundBytes.load();
        g_shareSummary = L"正在扫描… 已找到 " + std::to_wstring(n) + L" 个文件 · " +
                         u8_to_w(human_size(b));
        g_statusText = g_shareSummary;
        InvalidateRect(hwnd, nullptr, FALSE);
        break;
    }

    case WM_APP_SCANDONE: {
        ScanResult* r = (ScanResult*)lParam;
        bool truncated = false;
        size_t reparse = 0;
        if (r) {
            truncated = r->truncated;
            reparse = r->reparse;
            EnterCriticalSection(&g_sharecs);
            g_shareIndex.swap(*r->index);
            LeaveCriticalSection(&g_sharecs);
            delete r->index;
            delete r;
        }
        EnableWindow(hShareBtn, TRUE);
        FillShareList();
        if (truncated) {
            g_shareSummary += L"（已达上限，部分文件未加入）";
            log_w(L"警告：分享内容超过 400 万个文件，已截断");
        }
        if (reparse)
            log_w(L"已跳过 " + std::to_wstring(reparse) +
                  L" 个快捷链接/junction（避免目录环）");
        if (g_scanStartPending) {
            g_scanStartPending = false;
            StartServer();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        break;
    }

    case WM_APP_TRAY:
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) ShowMainWindow();
        else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) TrayMenu();
        break;

    case WM_APP_SHOWME:
        ShowMainWindow();
        break;

    case WM_COPYDATA: {
        COPYDATASTRUCT* cds = (COPYDATASTRUCT*)lParam;
        if (cds && cds->dwData == 1 && cds->lpData)
            ApplyStartupArgs(std::wstring((const wchar_t*)cds->lpData));
        return TRUE;
    }

    case WM_CLOSE:
        HideToTray();
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, TIMER_UI);
        KillTimer(hwnd, TIMER_HOVER);
        g_scanCancel.store(true);
        if (g_scanThread) {
            WaitForSingleObject(g_scanThread, 3000);
            CloseHandle(g_scanThread);
            g_scanThread = nullptr;
        }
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
                       hDlBtn, hCancelBtn, hVerifyBtn, hOpenBtn };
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
    int vpad = (boxH - S(20)) / 2;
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
    ListView_SetBkColor(h, ListClr(ui::kCard));
    ListView_SetTextBkColor(h, ListClr(ui::kCard));

    // 用 1px 宽的图像列表把行高撑到 32px（表头由 NM_CUSTOMDRAW 自绘）
    HIMAGELIST il = ImageList_Create(1, S(32), ILC_COLOR32, 1, 1);
    if (il) ListView_SetImageList(h, il, LVSIL_SMALL);

    // 子类化列表，接管它子窗口（表头）的自绘通知
    SetWindowSubclass(h, ListSubclassProc, 1, 0);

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
    ListView_SetBkColor(hFiles, ListClr(ui::kCard));
    ListView_SetTextBkColor(hFiles, ListClr(ui::kCard));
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
    hCancelBtn = MkBtn(IDC_BTN_CANCEL, L"取消", L.cancelBtn);
    EnableWindow(hCancelBtn, FALSE);
    hVerifyBtn = MkBtn(IDC_CHK_VERIFY, L"下载后校验 SHA-256", L.verifyChk);
    hOpenBtn   = MkBtn(IDC_BTN_OPEN, L"打开目录", L.openBtn);

    // 默认保存目录
    wchar_t home[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, home))) {
        std::wstring d = std::wstring(home) + L"\\Downloads\\filexfer";
        if (process_is_low_integrity()) {
            // 低权限沙箱里普通目录不可写，默认落到程序目录下的 downloads（沙箱通常可写）
            wchar_t exe[MAX_PATH] = {0};
            if (GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0) {
                fs::path p(exe);
                d = (p.parent_path() / L"downloads").wstring();
            }
        }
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
    g_fBody      = new Gdiplus::Font(cn, (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fSmall     = new Gdiplus::Font(cn, (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fTiny      = new Gdiplus::Font(cn, (Gdiplus::REAL)S(11), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fBold      = new Gdiplus::Font(cn, (Gdiplus::REAL)S(13), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_fSmallBold = new Gdiplus::Font(cn, (Gdiplus::REAL)S(12), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_fTitle     = new Gdiplus::Font(cn, (Gdiplus::REAL)S(17), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_fUrl       = new Gdiplus::Font(cn, (Gdiplus::REAL)S(18), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    const wchar_t* iconFamily = L"Segoe Fluent Icons";
    if (!Gdiplus::FontFamily(iconFamily).IsAvailable()) iconFamily = L"Segoe MDL2 Assets";
    g_fIcon      = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(14), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fIconSm    = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(11), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fIconBig   = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(15), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_fIconEmpty = new Gdiplus::Font(iconFamily, (Gdiplus::REAL)S(20), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    g_hUiFont = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, cn);
    g_hUiFontSm = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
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

static void ApplyStartupArgs(const std::wstring& cmdline) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(cmdline.c_str(), &argc);
    if (!argv) return;
    bool wantServe = false;
    bool wantConnect = false;
    std::wstring connectAddr;
    std::wstring outDir;
    for (int i = 1; i + 1 < argc; ++i) {
        if (wcscmp(argv[i], L"--serve") == 0) {
            AddShareItem(argv[i + 1], fx_is_dir(fs::path(argv[i + 1])));
            wantServe = true;
        } else if (wcscmp(argv[i], L"--port") == 0) {
            SetWindowTextW(hPortEdit, argv[i + 1]);
        } else if (wcscmp(argv[i], L"--connect") == 0) {
            connectAddr = argv[i + 1];
            wantConnect = true;
        } else if (wcscmp(argv[i], L"--out") == 0) {
            outDir = argv[i + 1];
        }
    }
    LocalFree(argv);
    if (!outDir.empty()) SetWindowTextW(hOutEdit, outDir.c_str());
    if (wantServe) {
        CommitShareChange();   // 后台扫描，扫完自动开始分享
        StartServer();         // 若还在扫描：挂起，扫描完成后继续
    }
    if (wantConnect && !connectAddr.empty()) {
        g_mode = 1;
        ApplyMode();
        SetWindowTextW(hAddrEdit, connectAddr.c_str());
        InvalidateRect(g_hwnd, nullptr, FALSE);
        StartConnect();
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    // --new-instance：跳过单实例限制（调试 / 需要同时开多个窗口时使用）
    bool newInstance = (wcsstr(GetCommandLineW(), L"--new-instance") != nullptr);
    // 单实例：已经有窗口就把它叫出来，并把 --serve/--port 参数转发过去
    HANDLE once = newInstance ? nullptr : CreateMutexW(nullptr, TRUE, L"filexfer_gui_single_instance");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND old = FindWindowW(L"filexferGuiWnd", nullptr);
        if (old) {
            std::wstring cmd = GetCommandLineW();
            COPYDATASTRUCT cds;
            cds.dwData = 1;
            cds.cbData = (DWORD)((cmd.size() + 1) * sizeof(wchar_t));
            cds.lpData = (void*)cmd.c_str();
            SendMessageW(old, WM_COPYDATA, 0, (LPARAM)&cds);
            PostMessageW(old, WM_APP_SHOWME, 0, 0);
        }
        return 0;
    }

    g_inst = hInst;
    SetProcessDPIAware();

    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    if (g_dpi <= 0) g_dpi = 96;
    // 按桌面工作区压缩整体缩放，避免高缩放下窗口超出屏幕、底部按钮点不到
    {
        RECT wa;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
            int aw = wa.right - wa.left, ah = wa.bottom - wa.top;
            if (aw > 0 && ah > 0) {
                int needW = MulDiv(880, g_dpi, 96);
                int needH = MulDiv(740 + 40, g_dpi, 96);
                int zw = (needW > aw) ? MulDiv(aw, 100, needW) : 100;
                int zh = (needH > ah) ? MulDiv(ah, 100, needH) : 100;
                g_zoom = (zw < zh) ? zw : zh;
                if (g_zoom < 60) g_zoom = 60;
                if (g_zoom > 100) g_zoom = 100;
            }
        }
    }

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
    InitializeCriticalSection(&g_scanSchedCs);
    InitializeCriticalSection(&g_scanSnapCs);

    g_brPage  = CreateSolidBrush(ui::Rgb(ui::kBg));
    g_brCard  = CreateSolidBrush(RGB(255, 255, 255));
    g_brHead  = CreateSolidBrush(ui::Rgb(ui::kHeaderBg));
    g_brLine  = CreateSolidBrush(ui::Rgb(ui::kBorder));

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

    // 命令行：--serve <目录> [--port N]（第二实例会通过 WM_COPYDATA 转发）
    ApplyStartupArgs(GetCommandLineW());

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (IsDialogMessageW(hwnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    TrayRemove();
    // 不调用 WSACleanup：下载/连接线程可能仍在收尾，进程结束后系统会自动回收

    delete g_fBody; delete g_fSmall; delete g_fTiny; delete g_fBold;
    delete g_fSmallBold; delete g_fTitle; delete g_fUrl;
    delete g_fIcon; delete g_fIconSm; delete g_fIconBig; delete g_fIconEmpty;
    delete g_logo;
    delete g_bgImage;
    if (g_hUiFont) DeleteObject(g_hUiFont);
    if (g_hUiFontSm) DeleteObject(g_hUiFontSm);
    if (g_brPage) DeleteObject(g_brPage);
    if (g_brCard) DeleteObject(g_brCard);
    if (g_brHead) DeleteObject(g_brHead);
    if (g_brLine) DeleteObject(g_brLine);
    Gdiplus::GdiplusShutdown(g_gdiToken);
    if (once) CloseHandle(once);
    return 0;
}





