# filexfer · 大文件互传

在 **Tailscale / 局域网 / 原生 IPv6** 环境下和朋友互传几十 GB 的游戏、视频。

> **直接下载（免编译）**：<https://github.com/rensichen/filexfer/releases/latest>
> 里面有三个包：`filexfer-gui.exe`（图形界面）/ `filexfer.exe`（命令行）/ `filexfer-v1.1-bundle.zip`（打包好直接转发的）

两个程序，一份源码：

| 程序 | 给谁用 | 形态 |
|------|--------|------|
| `bin\filexfer-gui.exe` | **普通用户**（包括完全不懂电脑的朋友） | 图形界面，双击就用 |
| `bin\filexfer.exe` | 进阶用户 / 脚本 | 命令行 |

## 〇、本次更新（v1.1）

| 改进 | 说明 |
|------|------|
| **地址一键切换** | 分享状态卡片里新增「地址」按钮，可在 **自动 / 内网穿透(Tailscale) / 局域网 / IPv6** 之间切换，切换后地址立刻生效，不用重开分享 |
| **IP 识别修正** | 改用 `GetAdaptersAddresses` 按网卡枚举，自动跳过 VMware / VirtualBox / Hyper-V / WSL / Clash 等虚拟网卡，按「内网穿透 → 局域网 → IPv6 → 公网」排序；日志里会列出所有可用地址 |
| **整个文件夹下载** | 接收列表顶部会列出 `[文件夹] xxx`，勾一下就是整夹下载（自动保留子目录结构）；下面仍然可以只勾单个文件 |
| **实时速度/进度** | 状态栏实时显示：第几个文件 · 整体百分比 · 已下/总大小 · 当前速度 · 剩余时间，进度条走的是**整批**进度 |
| **记住对方地址** | 连过的地址自动存起来（去重、最近优先），点「历史」直接选，不用每次手打 |
| **自定义背景** | 右上角「外观」→ 选择背景图片，自动做模糊处理；也可清除或恢复默认柔和光斑背景 |
| **界面优化** | 圆角窗口（Win11）+ 卡片投影 + 磨砂半透明卡片 + 模糊背景；修复按钮图标边缘/上下错位（图标改用正方形盒中心对齐）；默认背景从纯灰改成柔和光斑 |
| **代码细节** | 修复「下载中途失败导致协议错位、后续文件全部失败」的 bug（失败时断开重连，不再把文件内容当协议行读）；配置目录不可写时自动退回便携模式；去掉写死的 `100.95.140.120`；`-s` 去符号，exe 从 17.8 MB 降到 1.3 MB；`build.bat` 支持自定义工具链路径和受限 TEMP 环境 |

> 配置文件：`%APPDATA%\filexfer\config.ini`（不可写时用 exe 同目录 `filexfer-config.ini`）。
> 内容就三样：`host=ip:port`（历史地址）、`background=图片路径`、`addrmode=N`，记事本可直接改。


发送方跑服务端，接收方有**两种方式**：

- **用浏览器**：什么都不用装，把地址发过去，对方打开网页点下载
- **用图形客户端**：同一个 exe 的「接收」模式，支持断点续传 + SHA-256 校验

关闭窗口不会退出程序，而是收进系统托盘继续后台分享 / 下载；双击托盘图标即可恢复。

> **要发给同学看的完整图文说明：`新手指南.docx`**（同目录另有 `新手指南.pdf`，排版一致，可直接打印）。
> 里面从装 Tailscale 讲到传完文件，包含截图、常见问题表和防火墙命令，非技术用户照着做即可。

---

## 一、图形界面怎么用

### 发送方（有文件的一方）

![发送界面](docs/send.png)

1. 双击 `filexfer-gui.exe`
2. 点「浏览...」选中要分享的文件夹（可以是整个游戏目录，会递归分享）
3. 点「开始分享」
4. 点「复制浏览器地址」，把复制到的地址发给朋友

窗口会用**蓝色大字**显示地址，形如：

```
http://100.95.140.120:7801
```

这个 `100.95.140.120` 就是你的 Tailscale IP，程序会自动识别。

### 接收方 A：用浏览器（零安装，最省事）

把上面那个地址粘贴到浏览器地址栏，回车即可。页面会列出所有文件（含子目录），点文件名下载。

服务器支持 `Range`，所以**下载中断后重新点同一个文件，浏览器会接着下**。

### 接收方 B：用图形客户端（大文件更稳）

![接收界面](docs/recv.png)

1. 双击 `filexfer-gui.exe`
2. 点上面「我要接收文件」
3. 在「对方地址」里粘贴同一个地址（`http://` 开头也行，程序会自动解析）；
   连过的地址会记住，点右边「历史」直接选
4. 点「连接」，列表会显示对方的所有文件
5. 勾选要的东西：勾 `[文件夹] xxx` = 整个文件夹一起下载（保留子目录结构），
   也可以只勾里面的单个文件
6. 点「下载选中文件」
7. 想确保文件没传坏，勾上「下载后校验 SHA-256」

下载中状态栏会实时显示「第几个 / 整体百分比 / 已下·总大小 / 速度 / 剩余时间」。

下载中的文件写成 `xxx.part`，**中途断网/关程序后重新下载会自动续传**。只有全部字节都收到才会重命名为正式文件。

---

## 二、编译

双击 `build.bat`，会依次编译资源和两个 exe。

手动等价命令：

```bat
set "PATH=C:\Program Files (x86)\Dev-Cpp\MinGW64\bin;%PATH%"
cd src
"C:\PROGRA~2\Dev-Cpp\MinGW64\bin\windres.exe" --use-temp-file app.rc -O coff -o ..\bin\app.res
cd ..
"C:\Program Files (x86)\Dev-Cpp\MinGW64\bin\g++.exe" -std=c++17 -O2 -static ^
    -o bin\filexfer.exe src\filexfer.cpp -lws2_32
"C:\Program Files (x86)\Dev-Cpp\MinGW64\bin\g++.exe" -std=c++17 -O2 -DUNICODE -D_UNICODE ^
    -municode -mwindows -static -o bin\filexfer-gui.exe src\gui.cpp bin\app.res ^
    -lws2_32 -lcomctl32 -lshell32 -lole32 -lgdi32 -luser32
```

### 编译环境里踩过的三个坑

1. **`cc1plus.exe` 静默失败**
   不加 MinGW 的 `bin` 到 PATH，会以退出码 `-1073741515`（`STATUS_DLL_NOT_FOUND`）直接死掉，没有任何错误信息。`build.bat` 已经处理。

2. **`windres.exe` 路径带空格会崩**
   windres 拼预处理命令行时不给路径加引号，`C:\Program Files (x86)\...` 会被截断成 `C:\Program`。解决办法是用 **8.3 短路径** `C:\PROGRA~2\Dev-Cpp\MinGW64\bin\windres.exe`，`build.bat` 里用 `%%~sI` 自动取短路径。

3. **`wWinMain` 需要 `-municode`**
   否则链接器找 `WinMain` 会报 undefined reference。

产物是**静态链接**的，拷到别人电脑上不需要任何 DLL。

---

## 三、命令行版

```powershell
# 服务端：把目录分享出去
.\filexfer.exe serve --dir "D:\Games" --port 7801

# 客户端
.\filexfer.exe list --host 100.95.140.120 --port 7801
.\filexfer.exe pull --host 100.95.140.120 --port 7801 --all --out D:\Download --verify
.\filexfer.exe pull --host 100.95.140.120 --port 7801 --file "Game/setup.exe" --out D:\Download
```

命令行版和图形界面的**服务端是同一个协议**，可以交叉使用：图形界面当服务端，命令行当客户端，反之亦然。

---

## 三半、分享内容模型

服务端不再是「一个根目录」，而是一个**分享集合**：

```cpp
struct ShareItem { fs::path path; bool isDir; };                // 一条分享项：目录或单个文件
struct ShareFile { std::string rel; fs::path src; u64 size; };  // 展开后的可下载文件
```

启动分享时，把所有分享项展开成一份扁平索引：

- 目录 → 递归扫描，相对路径原样保留（`Game/data/pak0.bin`）
- 单个文件 → 直接以文件名出现在根上（`影片.mp4`）
- **同名冲突自动改名**：第二个 `readme.txt` 会变成 `readme (2).txt`

之后 `LIST` / `GET` / `HASH` 全部按索引查表：

```cpp
const ShareFile* sf = find_share_file(idx, rel);
if (!sf) return "ERR no such file";
```

好处是**路径穿越天然不可能**——只能读到索引里登记过的文件，客户端传什么花招都查不到别的路径，比原来的 `safe_join` 更彻底。
## 四、传输协议（v1）

纯文本命令行 + 原始二进制块，CRLF 结尾。文件名用百分号编码（UTF-8），避免空格/中文/换行破坏解析。

```
C -> S : HELLO 1
S -> C : OK 1
C -> S : LIST
S -> C : FILES <n>
         <size> <encoded_path>      × n
         END
C -> S : GET <encoded_path> <offset>
S -> C : OK <total_size>            + (total_size - offset) 字节原始数据
C -> S : HASH <encoded_path>
S -> C : OK <sha256_hex>
C -> S : QUIT
```

同一个端口同时提供 **HTTP**（浏览器访问）和上面的协议：服务端读第一行，`GET `/`HEAD ` 开头的走 HTTP，`HELLO` 开头的走协议。

HTTP 端：

| 路径 | 说明 |
|------|------|
| `GET /` | 文件列表网页 |
| `GET /dl?f=<encoded>` | 下载，支持 `Range`（206 Partial Content） |

---

## 五、断点续传怎么工作

1. 下载中的文件写成 `xxx.part`
2. 重新下载时，客户端取 `.part` 的大小作为起始偏移量
3. 发 `GET <文件> <偏移量>` 给服务端
4. 服务端 `seek` 到该位置，只发剩下的字节
5. 传完才把 `.part` 重命名为正式文件名

客户端还带 3 次自动重连：网络抖动断开后重新连接，从当前 `.part` 大小继续。

---

## 六、防火墙

Windows 防火墙默认会拦入站连接。如果朋友连不上，用**管理员身份**跑一次：

```powershell
netsh advfirewall firewall add rule name="filexfer" dir=in action=allow program="C:\Users\rensi\Desktop\远程传输\bin\filexfer-gui.exe" enable=yes
```

或者第一次运行时 Windows 弹出「允许访问」对话框里勾上**专用网络**。

> 走 Tailscale 时通常不需要手动开防火墙，但如果连不上，先查这里。

---

## 七、性能实测

本机回环（127.0.0.1）测试：

| 路径 | 200 MB 耗时 | 吞吐 |
|------|-------------|------|
| HTTP（浏览器路径） | 0.9 s | **222 MB/s** |
| 自定义协议 | 约 0.17 s | **1.2 GB/s** |

说明工具本身不是瓶颈，实际速度取决于底层链路：

- IPv6 直连 / 打洞成功 → 跑满带宽
- 走 DERP 中继 → 很慢

---

## 八、安全

- 服务端对每个请求路径做三重检查：拒绝绝对路径、拒绝 `..`、拒绝盘符，最后用 `weakly_canonical` 校验规范化后的路径确实落在共享目录内，防路径穿越
- 没有认证：任何能连上你 Tailscale IP 的人都能拉文件。Tailscale 本身是私有网络，风险可控；如需更强隔离，可以加共享密钥
- 传输本身不加密（HTTP 明文），但**流量走的是 Tailscale 的 WireGuard 隧道**，链路已加密。如果通过局域网直连，则未加密

---

## 八点五、界面与托盘

### 视觉

界面用 **GDI+ 自绘**，没有用现成的控件皮肤：

- 卡片式布局：柔和光斑渐变底（或自定义背景图，自动模糊）+ 白色磨砂半透明卡片（12px 圆角、1px 边框、轻投影）
- 所有文字在 `WM_PAINT` 里统一绘制，配合 32bpp 双缓冲，改字号/颜色不用迁就控件
- 图标来自 Windows 自带的 **Segoe Fluent Icons** 字体，矢量渲染、任意 DPI 都清晰，也不用担心素材版权；图标用**正方形盒中心对齐**绘制，避免字形上下错位
- 按钮是 `BS_OWNERDRAW` 自绘：圆角、悬停变色、按下反馈，主按钮用主题蓝
- 列表去掉网格线，改成斑马纹（`#FFFFFF` / `#FAFBFC`），表头浅灰、行高 30px
- 空列表会显示一句提示，不再是空白一片
- Win11 上窗口自动圆角（`DWMWA_WINDOW_CORNER_PREFERENCE`），老系统失败不影响使用

### 托盘

点窗口的 × 不会退出，而是收进托盘继续工作：

| 操作 | 效果 |
|------|------|
| 双击托盘图标 | 重新打开主窗口 |
| 右键托盘图标 | 菜单：显示主界面 / 开始或停止分享 / 打开当前目录 / 退出 |
| 首次收起 | 弹一条通知，说明程序还在后台 |
| 再启动一次 exe | 不会开第二个窗口，而是把已有窗口唤到前台（单实例） |

下载完成时如果窗口是收起的，会弹托盘通知告诉你成功/失败数量。

资源管理器重启（`TaskbarCreated`）后会自动重新注册托盘图标。
## 九、已知限制

- 服务端每个连接一个线程，没有并发上限控制
- 没有共享密钥认证
- 只比较文件大小，不检测传输期间源文件被修改
- 图形界面不支持拖拽添加文件夹
- 多文件串行传输，不并发

---

## 十、目录结构

```
远程传输/
├── build.bat              # 一键编译（CLI + GUI）
├── README.md
├── 新手指南.docx           # 给同学看的完整图文教程（9 页）
├── 新手指南.pdf           # 同上，PDF 版，排版一致
├── 使用说明.txt            # 一页纸极简版
├── docs/
│   ├── send.png
│   └── recv.png
├── tools/
│   ├── make_guide.py      # 生成《新手指南.docx》
│   └── shot_recv.ps1      # 自动截图脚本
├── src/
│   ├── core.h             # 共用：SHA-256、编码、协议、路径安全
│   ├── filexfer.cpp       # 命令行版
│   ├── gui.cpp            # 图形界面版（GDI+ 自绘）
│   ├── ui_theme.h         # 配色、圆角矩形、图标字体等绘制工具
│   ├── app.rc             # 资源（图标 + 清单）
│   ├── app.manifest       # 启用视觉样式 + DPI 感知
│   ├── app.ico
│   └── make_icon.py       # 生成图标
├── bin/
│   ├── filexfer.exe
│   ├── filexfer-gui.exe
│   └── app.res
└── 分发/                   # 直接发给朋友的文件夹
    ├── filexfer-gui.exe
    ├── 使用说明.txt
    ├── 新手指南.docx
    ├── 新手指南.pdf
    └── filexfer-发给同学.zip   # 上面几个文件打的包，4.9 MB
```

---

## 十一、下一步可以做什么

- [ ] 托盘常驻 + 开机自启
- [ ] 加密压缩包直传（不落地中间文件）
- [ ] 传输限速（避免占满带宽）
- [ ] 多人同时下载的带宽分配
- [ ] 二维码显示地址，手机扫码直接下
