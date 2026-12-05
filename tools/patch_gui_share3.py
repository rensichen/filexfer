import io

path = r"C:\Users\rensi\Desktop\远程传输\src\gui.cpp"
src = io.open(path, encoding="utf-8").read()


def find_block(src, marker):
    """返回 marker 起、配平大括号的整段文本"""
    i = src.index(marker)
    j = src.index("{", i)
    depth = 0
    k = j
    while k < len(src):
        if src[k] == "{":
            depth += 1
        elif src[k] == "}":
            depth -= 1
            if depth == 0:
                return i, k + 1
        k += 1
    raise RuntimeError("unbalanced")


def replace_block(src, marker, new_text):
    i, j = find_block(src, marker)
    return src[:i] + new_text + src[j:]


def replace_between(src, start_marker, end_marker, new_text):
    i = src.index(start_marker)
    j = src.index(end_marker, i + len(start_marker))
    return src[:i] + new_text + src[j:]


def replace_once(src, old, new, label=""):
    assert old in src, "NOT FOUND: " + (label or old[:70])
    return src.replace(old, new, 1)


# ---------- 1) 列表自绘：分享列表要能显示选中 ----------
src = replace_block(src, "            if (from == hLog || from == hFiles) {",
"""            if (from == hLog || from == hFiles || from == hShareList) {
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
                    bool sel = (lv->nmcd.uItemState & CDIS_SELECTED) != 0;
                    lv->clrText = ui::Rgb(ui::kText);
                    if (from == hShareList && sel) lv->clrTextBk = RGB(232, 240, 254);
                    else lv->clrTextBk = (idx % 2) ? RGB(255, 255, 255) : RGB(248, 250, 252);
                    return CDRF_NEWFONT;
                }
            }""")

# ---------- 2) ApplyMode ----------
src = replace_block(src, "static void ApplyMode() {",
"""static void ApplyMode() {
    bool send = (g_mode == 0);
    HWND sendCtl[] = { hShareList, hAddDirBtn, hAddFileBtn, hRemoveBtn, hClearBtn,
                       hPortEdit, hShareBtn, hCopyBtn, hLog };
    HWND recvCtl[] = { hAddrEdit, hConnectBtn, hFiles, hAllBtn, hOutEdit, hOutBtn,
                       hDlBtn, hVerifyBtn, hOpenBtn };
    for (HWND h : sendCtl) if (h) ShowWindow(h, send ? SW_SHOW : SW_HIDE);
    for (HWND h : recvCtl) if (h) ShowWindow(h, send ? SW_HIDE : SW_SHOW);
}""")

# ---------- 3) CreateControls ----------
src = replace_between(src, "static void CreateControls() {",
                      "// ============================================================\n//  入口",
"""static void CreateControls() {
    // 顶部模式切换
    hSegSend = MkBtn(IDC_BTN_SEND, L"发送文件", L.seg1);
    hSegRecv = MkBtn(IDC_BTN_RECV, L"接收文件", L.seg2);

    // ---- 发送面板 ----
    hShareList = MkList(IDC_SHARE, L.shareList);
    {
        LVCOLUMNW col; memset(&col, 0, sizeof(col));
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.pszText = (LPWSTR)L"名称"; col.cx = S(270); col.iSubItem = 0; ListView_InsertColumn(hShareList, 0, &col);
        col.pszText = (LPWSTR)L"类型"; col.cx = S(80);  col.iSubItem = 1; ListView_InsertColumn(hShareList, 1, &col);
        col.pszText = (LPWSTR)L"位置"; col.cx = S(410); col.iSubItem = 2; ListView_InsertColumn(hShareList, 2, &col);
    }
    hAddDirBtn  = MkBtn(IDC_BTN_ADDFOLDER, L"添加文件夹", L.btnAddDir);
    hAddFileBtn = MkBtn(IDC_BTN_ADDFILE, L"添加文件", L.btnAddFile);
    hRemoveBtn  = MkBtn(IDC_BTN_REMOVE, L"移除选中", L.btnRemove);
    hClearBtn   = MkBtn(IDC_BTN_CLEAR, L"清空", L.btnClear);

    hPortEdit = MkEdit(IDC_EDT_PORT, L.portBox, false, L"7801");
    hShareBtn = MkBtn(IDC_BTN_START, L"开始分享", L.shareBtn);
    hCopyBtn  = MkBtn(IDC_BTN_COPY, L"复制地址", L.copyBtn);

    hLog = MkList(IDC_LOG, L.logList);
    {
        LVCOLUMNW col; memset(&col, 0, sizeof(col));
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.pszText = (LPWSTR)L"时间"; col.cx = S(84);  col.iSubItem = 0; ListView_InsertColumn(hLog, 0, &col);
        col.pszText = (LPWSTR)L"内容"; col.cx = S(710); col.iSubItem = 1; ListView_InsertColumn(hLog, 1, &col);
    }

    // ---- 接收面板 ----
    hAddrEdit   = MkEdit(IDC_EDT_ADDR, L.addrBox, false);
    hConnectBtn = MkBtn(IDC_BTN_CONNECT, L"连接", L.connectBtn);
    SendMessageW(hAddrEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"100.95.140.120:7801");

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
        std::wstring d = std::wstring(home) + L"\\\\Downloads\\\\filexfer";
        SetWindowTextW(hOutEdit, d.c_str());
    }

    FillShareList();
    ApplyMode();
}

""")

# ---------- 4) StartServer / StopServer ----------
src = replace_between(src, "static void StartServer() {", "static void CopyText(",
"""static std::wstring FirstShareFolder() {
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

    EnableWindow(hShareList, FALSE);
    EnableWindow(hAddDirBtn, FALSE);
    EnableWindow(hAddFileBtn, FALSE);
    EnableWindow(hRemoveBtn, FALSE);
    EnableWindow(hClearBtn, FALSE);
    EnableWindow(hPortEdit, FALSE);
    UpdateUrl();

    u64 total = 0;
    for (const auto& f : idx) total += f.size;
    log_w(L"已开始分享：" + std::to_wstring(g_share.size()) + L" 项，共 " +
          std::to_wstring(idx.size()) + L" 个文件（" + u8_to_w(human_size(total)) +
          L"），端口 " + std::to_wstring(port));

    std::string v6 = find_global_ipv6();
    if (!v6.empty())
        log_w(L"IPv6 直连地址（对方没装 Tailscale 时可用）：http://[" +
              u8_to_w(v6) + L"]:" + std::to_wstring(port));
    log_w(L"把地址发给朋友，用浏览器打开就能下载");

    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void StopServer() {
    if (!g_serverRunning) return;
    g_serverRunning = false;
    if (g_listenSock != INVALID_SOCKET) { closesocket(g_listenSock); g_listenSock = INVALID_SOCKET; }
    if (g_srvThread) { WaitForSingleObject(g_srvThread, 2000); CloseHandle(g_srvThread); g_srvThread = nullptr; }

    EnableWindow(hShareList, TRUE);
    EnableWindow(hAddDirBtn, TRUE);
    EnableWindow(hAddFileBtn, TRUE);
    EnableWindow(hRemoveBtn, TRUE);
    EnableWindow(hClearBtn, TRUE);
    EnableWindow(hPortEdit, TRUE);
    log_w(L"已停止分享");
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

""")

# ---------- 5) 托盘菜单里的目录 ----------
src = replace_once(src,
"    else if (!g_rootW.empty())\n        AppendMenuW(m, MF_STRING, ID_TRAY_TOGGLE, L\"继续分享\");",
"    else if (!g_share.empty())\n        AppendMenuW(m, MF_STRING, ID_TRAY_TOGGLE, L\"继续分享\");")

src = replace_once(src,
"""            } else if (!g_rootW.empty()) {
                ShellExecuteW(hwnd, L"open", g_rootW.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }""",
"""            } else {
                std::wstring d = FirstShareFolder();
                if (!d.empty()) ShellExecuteW(hwnd, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }""")

# 删除 g_rootW 声明
src = replace_once(src, "static std::wstring g_rootW;\n", "")

# ---------- 6) WM_COMMAND 新增分享管理 ----------
src = replace_once(src,
"        case IDC_BTN_CONNECT: {",
"""        case IDC_BTN_ADDFOLDER: {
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

        case IDC_BTN_CONNECT: {""")

# ---------- 7) 窗口尺寸 / CS / --serve ----------
src = replace_once(src, "RECT rc = { 0, 0, S(880), S(680) };", "RECT rc = { 0, 0, S(880), S(740) };")
src = replace_once(src, "    InitializeCriticalSection(&g_cs);",
                   "    InitializeCriticalSection(&g_cs);\n    InitializeCriticalSection(&g_sharecs);")

src = replace_once(src,
"""                if (wcscmp(argv[i], L"--serve") == 0) {
                    SetWindowTextW(hFolderEdit, argv[i + 1]);
                    if (i + 2 < argc && wcscmp(argv[i + 2], L"--port") == 0 && i + 3 < argc)
                        SetWindowTextW(hPortEdit, argv[i + 3]);
                    StartServer();
                    break;
                }""",
"""                if (wcscmp(argv[i], L"--serve") == 0) {
                    std::error_code ec;
                    fs::path p(argv[i + 1]);
                    AddShareItem(argv[i + 1], fs::is_directory(p, ec));
                    if (i + 2 < argc && wcscmp(argv[i + 2], L"--port") == 0 && i + 3 < argc)
                        SetWindowTextW(hPortEdit, argv[i + 3]);
                    StartServer();
                    break;
                }""")

io.open(path, "w", encoding="utf-8", newline="").write(src)
print("part3 ok, len =", len(src))
