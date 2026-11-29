import io, re

path = r"C:\Users\rensi\Desktop\远程传输\src\gui.cpp"
src = io.open(path, encoding="utf-8").read()


def replace_between(src, start_marker, end_marker, new_text):
    i = src.index(start_marker)
    j = src.index(end_marker, i + len(start_marker))
    return src[:i] + new_text + src[j:]


def replace_once(src, old, new, label=""):
    assert old in src, "NOT FOUND: " + (label or old[:60])
    return src.replace(old, new, 1)


# ---------------- 0) 头文件 ----------------
src = replace_once(src, "#include <shellapi.h>", "#include <shellapi.h>\n#include <commdlg.h>")

# ---------------- 1) 控件 ID ----------------
src = replace_once(src,
    "    IDC_STATUS, IDC_BTN_DL, IDC_CHK_VERIFY, IDC_BTN_OPEN\n};",
    "    IDC_STATUS, IDC_BTN_DL, IDC_CHK_VERIFY, IDC_BTN_OPEN,\n"
    "    IDC_SHARE, IDC_BTN_ADDFOLDER, IDC_BTN_ADDFILE, IDC_BTN_REMOVE, IDC_BTN_CLEAR\n};")

# ---------------- 2) 全局变量 ----------------
src = replace_once(src,
"""static HWND hSegSend, hSegRecv;
static HWND hFolderEdit, hFolderBtn, hPortEdit;
static HWND hShareBtn, hCopyBtn, hLog;""",
"""static HWND hSegSend, hSegRecv;
static HWND hShareList, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn, hPortEdit;
static HWND hShareBtn, hCopyBtn, hLog;

// 分享内容（可以是多个文件夹和多个单独文件）
static std::vector<ShareItem> g_share;
static std::vector<ShareFile> g_shareIndex;
static CRITICAL_SECTION g_sharecs;
static std::wstring g_shareSummary = L"还没有添加内容";""")

# ---------------- 3) 布局 ----------------
src = replace_between(src, "struct Layout {", "static RECT R(int x, int y, int w, int h) {",
"""struct Layout {
    RECT header, seg1, seg2;

    RECT s1, s2, s3;
    RECT s1Label, s1Summary, shareList;
    RECT btnAddDir, btnAddFile, btnRemove, btnClear;
    RECT portLabel, portBox, portHint;
    RECT shareBtn, stateText, urlText, copyBtn;
    RECT logLabel, logList;

    RECT r1, r2, r3;
    RECT r1Label, addrBox, connectBtn;
    RECT r2Label, allBtn, filesList;
    RECT outLabel, outBox, outBtn;
    RECT progress, statusText, dlBtn, verifyChk, openBtn;
};
static Layout L;

""")

src = replace_between(src, "static void BuildLayout() {", "// ------------------------- 日志 -------------------------",
"""static void BuildLayout() {
    L.header = R(0, 0, 880, 76);
    L.seg1 = R(596, 18, 130, 40);
    L.seg2 = R(726, 18, 130, 40);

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
    L.stateText = R(206, 334, 440, 22);
    L.urlText = R(206, 356, 440, 32);
    L.copyBtn = R(660, 348, 184, 44);

    L.s3 = R(16, 434, 848, 294);
    L.logLabel = R(36, 446, 300, 20);
    L.logList = R(36, 470, 808, 238);

    // ---- 接收 ----
    L.r1 = R(16, 92, 848, 104);
    L.r1Label = R(36, 102, 300, 20);
    L.addrBox = R(36, 126, 556, 40);
    L.connectBtn = R(604, 126, 116, 40);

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

""")

# ---------------- 4) 分享索引辅助 ----------------
anchor = "// ============================================================\n//  服务端（HTTP + 自有协议）"
helpers = """// ------------------------- 分享索引 -------------------------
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
    ofn.lpstrFilter = L"所有文件\\0*.*\\0\\0";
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

""" + anchor
src = replace_once(src, anchor, helpers, "server anchor")

# ---------------- 5) 服务端改为索引驱动 ----------------
src = replace_between(src, "static std::string build_index_page(", "static void http_headers(",
"""static std::string build_index_page(const std::string& host) {
    std::vector<ShareFile> files;
    ShareSnapshot(files);
    u64 total = 0;
    for (auto& e : files) total += e.size;

    std::string h;
    h += "<!doctype html><html lang=\\"zh-CN\\"><head><meta charset=\\"utf-8\\">";
    h += "<meta name=\\"viewport\\" content=\\"width=device-width,initial-scale=1\\">";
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
    h += "</style></head><body><div class=\\"wrap\\">";
    h += "<h1>\\xF0\\x9F\\x93\\x81 文件分享</h1>";
    h += "<div class=\\"sub\\">来自 " + html_escape(host) + " · 共 " +
         std::to_string(files.size()) + " 个文件 · " + human_size(total) + "</div>";
    h += "<div class=\\"card\\">";
    if (files.empty()) h += "<div style=\\"padding:20px;color:#9ca3af\\">还没有开始分享</div>";
    for (auto& e : files) {
        h += "<a class=\\"item\\" href=\\"/dl?f=" + pct_encode(e.rel) + "\\">";
        h += "<span class=\\"name\\">" + html_escape(e.rel) + "</span>";
        h += "<span class=\\"size\\">" + human_size(e.size) + "</span></a>";
    }
    h += "</div>";
    h += "<div class=\\"tip\\">支持断点续传：网络中断后重新点击同一个文件，浏览器会接着下载。<br>";
    h += "如果东西比较大，建议让对方用 filexfer 客户端的“接收”模式，更稳还能校验。</div>";
    h += "</div></body></html>";
    return h;
}

""")

src = replace_between(src, "static void handle_http(Conn& c, const std::string& reqLine,",
                      "#define WM_APP_LISTED",  # 不会匹配，用下一个真锚点
                      "") if False else src

src = replace_between(src, "static void handle_http(Conn& c, const std::string& reqLine, const fs::path& root,\n                        const std::string& peer) {",
                      "static void handle_protocol(Conn& c,",
"""static void handle_http(Conn& c, const std::string& reqLine, const std::string& peer) {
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

        std::string disp = "attachment; filename=\\"download\\"; filename*=UTF-8''" + pct_encode(rel);
        std::string h;
        h += "Content-Type: application/octet-stream\\r\\n";
        h += "Accept-Ranges: bytes\\r\\n";
        h += "Content-Disposition: " + disp + "\\r\\n";
        h += "Content-Length: " + std::to_string(length) + "\\r\\n";
        if (partial) {
            h += "Content-Range: bytes " + std::to_string(start) + "-" +
                 std::to_string(end) + "/" + std::to_string(total) + "\\r\\n";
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

""")

io.open(path, "w", encoding="utf-8", newline="").write(src)
print("gui.cpp part 1 patched, len =", len(src))
