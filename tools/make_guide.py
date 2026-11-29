# -*- coding: utf-8 -*-
"""生成《filexfer 使用全流程》Word 文档（写给第一次用的同学）"""

import os
from docx import Document
from docx.shared import Pt, Cm, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
from docx.oxml import OxmlElement

PROJ = r"C:\Users\rensi\Desktop\远程传输"
OUT = os.path.join(PROJ, "新手指南.docx")

FONT_CN = "微软雅黑"
FONT_CODE = "Consolas"
C_DARK = RGBColor(0x1F, 0x29, 0x37)
C_GRAY = RGBColor(0x6B, 0x72, 0x80)
C_BLUE = RGBColor(0x25, 0x63, 0xEB)

doc = Document()

# ---------- 页面 ----------
sec = doc.sections[0]
sec.page_width = Cm(21.0)
sec.page_height = Cm(29.7)
sec.top_margin = Cm(2.2)
sec.bottom_margin = Cm(2.2)
sec.left_margin = Cm(2.4)
sec.right_margin = Cm(2.4)

# ---------- 默认样式 ----------
normal = doc.styles["Normal"]
normal.font.name = FONT_CN
normal.font.size = Pt(10.5)
normal.font.color.rgb = C_DARK
normal.element.rPr.rFonts.set(qn("w:eastAsia"), FONT_CN)
normal.paragraph_format.space_after = Pt(6)
normal.paragraph_format.line_spacing = 1.35


def set_style_font(style_name, size, bold=False, color=C_DARK):
    st = doc.styles[style_name]
    st.font.name = FONT_CN
    st.font.size = Pt(size)
    st.font.bold = bold
    st.font.color.rgb = color
    rpr = st.element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.append(rfonts)
    rfonts.set(qn("w:eastAsia"), FONT_CN)
    rfonts.set(qn("w:ascii"), FONT_CN)
    rfonts.set(qn("w:hAnsi"), FONT_CN)


set_style_font("Heading 1", 16, True)
set_style_font("Heading 2", 12.5, True)
set_style_font("Heading 3", 11, True)
set_style_font("Title", 26, True)

for name in ("Heading 1", "Heading 2", "Heading 3"):
    st = doc.styles[name]
    st.paragraph_format.space_before = Pt(14 if name == "Heading 1" else 10)
    st.paragraph_format.space_after = Pt(6)


# ---------- 小工具 ----------
def para(text="", size=None, bold=False, color=None, align=None, space_after=None,
         italic=False, font=None):
    p = doc.add_paragraph()
    if align is not None:
        p.alignment = align
    if space_after is not None:
        p.paragraph_format.space_after = Pt(space_after)
    if text:
        r = p.add_run(text)
        r.font.name = font or FONT_CN
        if font:
            r._element.rPr.rFonts.set(qn("w:eastAsia"), FONT_CN)
        if size:
            r.font.size = Pt(size)
        r.font.bold = bold
        r.font.italic = italic
        if color is not None:
            r.font.color.rgb = color
    return p


def shade(cell_or_par_element, hexcolor):
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), hexcolor)
    cell_or_par_element.append(shd)


def code_block(text):
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Cm(0.4)
    p.paragraph_format.space_before = Pt(4)
    p.paragraph_format.space_after = Pt(8)
    r = p.add_run(text)
    r.font.name = FONT_CODE
    r.font.size = Pt(9)
    r.font.color.rgb = RGBColor(0x11, 0x18, 0x27)
    pPr = p._element.get_or_add_pPr()
    shade(pPr, "F1F5F9")
    return p


def bullet(text, level=0):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.left_indent = Cm(0.95 + 0.6 * level)
    pf.first_line_indent = Cm(-0.5)
    pf.space_after = Pt(3)
    pf.keep_together = True
    r = p.add_run("•  ")
    r.font.name = FONT_CN
    r.font.size = Pt(10.5)
    r.font.color.rgb = C_BLUE
    r2 = p.add_run(text)
    r2.font.name = FONT_CN
    r2.font.size = Pt(10.5)
    return p


_num = [0]


def H(text, level):
    """加标题，同时把编号重置为 1（每个小节独立编号）"""
    doc.add_heading(text, level)
    _num[0] = 0


def numbered(text):
    _num[0] += 1
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.left_indent = Cm(0.95)
    pf.first_line_indent = Cm(-0.55)
    pf.space_after = Pt(3)
    pf.keep_together = True
    r = p.add_run("%d. " % _num[0])
    r.font.name = FONT_CN
    r.font.size = Pt(10.5)
    r.font.bold = True
    r.font.color.rgb = C_BLUE
    r2 = p.add_run(text)
    r2.font.name = FONT_CN
    r2.font.size = Pt(10.5)
    return p


def no_split(tbl, header_repeat=False):
    """禁止表格行跨页断开；可选让表头在每页重复"""
    for idx, row in enumerate(tbl.rows):
        trPr = row._tr.get_or_add_trPr()
        trPr.append(OxmlElement("w:cantSplit"))
        if header_repeat and idx == 0:
            trPr.append(OxmlElement("w:tblHeader"))


def table(headers, rows, widths=None, header_fill="2563EB"):
    t = doc.add_table(rows=1, cols=len(headers))
    t.style = "Table Grid"
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = False
    t.allow_autofit = False

    hdr = t.rows[0].cells
    for i, h in enumerate(headers):
        hdr[i].text = ""
        p = hdr[i].paragraphs[0]
        p.paragraph_format.space_after = Pt(2)
        r = p.add_run(h)
        r.font.name = FONT_CN
        r.font.size = Pt(9.5)
        r.font.bold = True
        r.font.color.rgb = RGBColor(0xFF, 0xFF, 0xFF)
        shade(hdr[i]._tc.get_or_add_tcPr(), header_fill)

    for row in rows:
        cells = t.add_row().cells
        for i, val in enumerate(row):
            cells[i].text = ""
            p = cells[i].paragraphs[0]
            p.paragraph_format.space_after = Pt(2)
            r = p.add_run(str(val))
            r.font.name = FONT_CN
            r.font.size = Pt(9.5)

    if widths:
        for i, w in enumerate(widths):
            for row in t.rows:
                row.cells[i].width = Cm(w)
    no_split(t, header_repeat=True)
    return t


def callout(title, body, fill="EFF6FF", border="BFDBFE"):
    t = doc.add_table(rows=1, cols=1)
    t.style = "Table Grid"
    cell = t.rows[0].cells[0]
    cell.text = ""
    p1 = cell.paragraphs[0]
    p1.paragraph_format.space_after = Pt(2)
    r = p1.add_run(title)
    r.font.name = FONT_CN
    r.font.size = Pt(10.5)
    r.font.bold = True
    r.font.color.rgb = C_BLUE
    p2 = cell.add_paragraph()
    p2.paragraph_format.space_after = Pt(2)
    r2 = p2.add_run(body)
    r2.font.name = FONT_CN
    r2.font.size = Pt(9.5)
    shade(cell._tc.get_or_add_tcPr(), fill)
    no_split(t)
    doc.add_paragraph().paragraph_format.space_after = Pt(2)
    return t


def image(path, width_cm=15.2):
    if os.path.exists(path):
        doc.add_picture(path, width=Cm(width_cm))
        doc.paragraphs[-1].alignment = WD_ALIGN_PARAGRAPH.CENTER
        doc.paragraphs[-1].paragraph_format.space_after = Pt(10)


# ============================================================
#  封面
# ============================================================
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("filexfer 使用全流程")
r.font.name = FONT_CN
r.font.size = Pt(26)
r.font.bold = True
r.font.color.rgb = C_BLUE
p.paragraph_format.space_before = Pt(30)
p.paragraph_format.space_after = Pt(4)

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("从安装到传完文件，一步一步照着做")
r.font.name = FONT_CN
r.font.size = Pt(12)
r.font.color.rgb = C_GRAY
p.paragraph_format.space_after = Pt(18)

callout(
    "先看这三句话",
    "1. 传文件需要两个人配合：一个人「开分享」，另一个人「下载」。\n"
    "2. 两个人必须先能互相「看见」，这一步由 Tailscale 完成，双方都要装。\n"
    "3. 文件是在两台电脑之间直接传的，不经过微信、QQ 或任何网盘服务器。"
)

# ============================================================
# 流程总览
# ============================================================
H("整个流程一共五步", level=1)

table(
    ["步骤", "谁来做", "要做什么", "大概耗时"],
    [
        ["1", "双方", "安装 Tailscale，进入同一个网络", "10 分钟（只做一次）"],
        ["2", "发送方", "双击程序，添加文件夹或文件，点「开始分享」", "1 分钟"],
        ["3", "发送方", "复制地址，发给同学", "10 秒"],
        ["4", "接收方", "浏览器打开地址，点文件下载", "10 秒"],
        ["5", "双方", "等它传完", "看文件大小"],
    ],
    widths=[1.2, 2.2, 8.2, 4.4],
)

para()
para("第 1 步只需要做一次，以后每次传文件都从第 2 步开始。", color=C_GRAY, size=9.5)

# ============================================================
# 第一章
# ============================================================
H("第一步：双方安装并配置 Tailscale", level=1)

H("1.1 下载安装", level=2)
numbered("打开浏览器，访问 https://tailscale.com/download/windows")
numbered("点页面上的「Download for Windows」，下载安装包")
numbered("双击安装包，一路点「下一步」")
numbered("安装过程会弹出「是否允许此应用对你的设备进行更改」，点「是」")

H("1.2 登录", level=2)
numbered("安装完成后，任务栏右下角（时间旁边）会出现 Tailscale 图标")
numbered("点这个图标，选择「Log in」")
numbered("浏览器会自动打开登录页，用 Google / Microsoft / GitHub 任一账号登录")
numbered("没有账号的话，用邮箱现场注册一个，免费")
numbered("登录成功后回到 Tailscale，图标显示正常即表示已连接")

callout(
    "图标找不到？",
    "Windows 11 会把新图标折叠起来。点任务栏的「^」小箭头展开，就能看到 Tailscale。",
    fill="FEF3C7",
)

H("1.3 把同学拉进同一个网络（最关键的一步）", level=2)
para("这一步不做，两台电脑就互相看不见，后面所有步骤都会失败。")

para("由发起人操作：", bold=True, space_after=2)
numbered("打开 https://login.tailscale.com/admin/users")
numbered("点右上角的「Invite users」，输入同学的邮箱地址")
numbered("点「Send invite」发送邀请")

para("由同学操作：", bold=True, space_after=2)
numbered("打开邮箱，找到 Tailscale 发来的邀请邮件")
numbered("点邮件里的按钮，按提示注册并设置密码")
numbered("下载安装 Tailscale（步骤同 1.1），用刚注册的账号登录")

para()
callout(
    "免费版够用吗？",
    "Tailscale 个人版永久免费，最多支持 6 个用户、设备数量不限。"
    "两个人互传文件完全在免费额度内，不会被收费。",
    fill="F0FDF4",
)

H("1.4 确认两台电脑都在线", level=2)
bullet("回到 https://login.tailscale.com/admin/machines")
bullet("应该能看到两台设备，状态都是 Connected")
bullet("如果同学的设备显示离线，让他退出 Tailscale 再重新打开一次")

# ============================================================
# 第二章
# ============================================================
H("第二步：拿到程序", level=1)

H("2.1 你需要两个文件", level=2)
table(
    ["文件", "作用", "大小"],
    [["filexfer-gui.exe", "主程序，双击就能用", "约 17 MB"],
     ["使用说明.txt", "一页纸的简版说明", "约 2 KB"]],
    widths=[5.8, 6.2, 4.0],
)

H("2.2 怎么发给同学", level=2)
para("微信和 QQ 直接发 .exe 文件有时会被系统拦下来。最稳妥的做法是："
     "把这两个文件打包成一个 .zip 压缩包再发，让同学解压。")

H("2.3 放在哪里", level=2)
para("解压到任意普通文件夹即可，例如：")
code_block("D:\\filexfer\\")
para("不要放在 C:\\Program Files 这类系统目录里，否则可能因为权限问题无法运行。"
     "程序是绿色的，不写注册表，删掉文件夹就等于卸载。", color=C_GRAY, size=9.5)

H("2.4 第一次运行会被 Windows 拦一下", level=2)
para("双击程序后，如果出现蓝底窗口写着「Windows 已保护你的电脑」：")
numbered("点窗口里的「更多信息」")
numbered("点下方出现的「仍要运行」")

para()
callout(
    "这是正常的吗？",
    "正常。所有没有购买数字签名证书的小程序都会触发这个提示，它不代表程序有毒。"
    "如果杀毒软件也报毒，把程序所在文件夹加入信任即可。",
    fill="FEF3C7",
)

# ============================================================
# 第三章
# ============================================================
H("第三步：发送方开分享", level=1)

para("打开程序后，默认就在「我要发送文件」这一页。")
image(os.path.join(PROJ, "docs", "send.png"))

numbered("点「添加文件夹」选一个文件夹。整个游戏目录也行，子文件夹会一起分享。")
numbered("只想发某几个文件？点「添加文件」，按住 Ctrl 可以一次选多个。"
         "文件夹和单个文件可以混着加，列表里会标出类型。")
numbered("加错了？在列表里点一下选中它，再点「移除选中」；想全部重来点「清空」。")
numbered("「端口」保持 7801 不用改。")
numbered("点「开始分享」。按钮会变成「停止分享」，说明已经在运行。")
numbered("窗口里出现蓝色大字，形如 http://100.95.140.120:7801")
numbered("点「复制浏览器地址」，把地址发给同学。")

para()
para("分享期间的两个注意点：", bold=True, space_after=2)
bullet("关掉窗口不会退出程序。它会缩到屏幕右下角的托盘里继续分享，双击托盘图标就能重新打开。")
bullet("想停止分享，点「停止分享」按钮；想彻底退出，右键托盘图标选「退出 filexfer」。")

# ============================================================
# 第四章
# ============================================================
H("第四步：接收方下载", level=1)

para("接收方有两种方式，任选其一。")

H("方式 A：用浏览器（最简单，什么都不用装）", level=2)
numbered("打开浏览器（Edge、Chrome 都可以）。")
numbered("把刚收到的地址粘贴到地址栏，按回车。")
numbered("页面上会列出对方的所有文件，点文件名就开始下载。")
numbered("下载中断了？再点一次同一个文件，浏览器会接着下载。")

para()
callout(
    "推荐给不想折腾的人",
    "这个方式完全不需要安装任何东西，也不要求对方有程序，只要浏览器能打开就行。",
    fill="F0FDF4",
)

H("方式 B：用程序（大文件更稳）", level=2)
para("如果文件很大（比如几十 GB 的游戏），建议用这种方式，它支持断点续传和完整性校验。")
image(os.path.join(PROJ, "docs", "recv.png"))

numbered("双击 filexfer-gui.exe。")
numbered("点窗口上方的「我要接收文件」。")
numbered("在「对方地址」框里粘贴同一个地址（http:// 开头也没关系，程序会自动识别）。")
numbered("点「连接」，稍等片刻，文件列表会出现。")
numbered("勾选要下载的文件（也可以点「全选 / 全不选」）。")
numbered("点「下载选中文件」。")

para()
para("强烈建议勾选「下载后校验 SHA-256」。勾上以后，程序会在传完后比对文件指纹，"
     "传坏了会明确告诉你，不会出现「看着下完了其实是坏的」这种情况。")

para()
para("两种方式对比：", bold=True, space_after=2)
table(
    ["对比项", "方式 A（浏览器）", "方式 B（程序）"],
    [
        ["需要安装东西", "不需要", "需要"],
        ["断点续传", "由浏览器自己处理", "更可靠，重开程序也能续"],
        ["完整性校验", "没有", "有（SHA-256）"],
        ["超大文件（20GB 以上）", "可能不稳定", "推荐"],
    ],
    widths=[4.2, 5.6, 6.2],
)

# ============================================================
# 第五章
# ============================================================
H("第五步：设置说明（配置文件在哪）", level=1)

callout(
    "重要：filexfer 没有配置文件",
    "它是一个绿色免安装程序。所有设置都在界面里，改完立即生效，不会写注册表。"
    "删除程序文件夹就等于卸载，不会留下任何垃圾。",
    fill="EFF6FF",
)

H("5.1 程序里的设置项", level=2)
table(
    ["设置项", "默认值", "在哪里改", "说明"],
    [
        ["端口", "7801", "发送方界面的「端口」输入框", "两边必须一致；接收方在地址里带端口"],
        ["分享内容", "无", "「添加文件夹」/「添加文件」", "可混合添加多个文件夹和单个文件，每次打开都要重新加"],
        ["保存目录", "C:\\Users\\<用户名>\\Downloads\\filexfer",
         "接收方点「浏览...」", "不存在会自动创建"],
        ["下载后校验", "关闭", "接收方界面勾选框", "大文件建议打开"],
    ],
    widths=[2.8, 4.8, 4.0, 4.4],
)

H("5.2 Tailscale 的配置（一般不用动）", level=2)
table(
    ["项目", "位置 / 说明"],
    [
        ["配置文件所在目录", "C:\\ProgramData\\Tailscale"],
        ["设备管理后台", "https://login.tailscale.com/admin/machines"],
        ["本机分配的地址", "形如 100.x.x.x，程序会自动识别，不用手动查"],
        ["是否需要改配置", "不需要。装完登录就完事"],
    ],
    widths=[4.4, 11.6],
)

H("5.3 托盘与退出", level=2)
para("点窗口右上角的 × 不会退出程序，而是把窗口收进屏幕右下角的通知区域（也就是「托盘」）。"
     "这样做的好处是：分享和下载都会在后台继续，不会因为手滑关掉窗口而中断。")
bullet("双击托盘图标：重新打开窗口")
bullet("右键托盘图标：显示主界面 / 开始或停止分享 / 打开当前目录 / 退出")
bullet("只有右键选「退出 filexfer」才会真正关闭程序")
para("第一次收起窗口时，系统会弹出一条提示告诉你程序还在后台。如果托盘图标被 Windows 折叠了，"
     "点任务栏上的「^」小箭头就能看到，也可以把它拖出来固定在任务栏上。",
     color=C_GRAY, size=9.5)

para()
para("一句话总结：除非提示端口被占用，否则你不需要改任何配置。", bold=True)

# ============================================================
# 第六章
# ============================================================
H("常见问题", level=1)

table(
    ["现象", "可能原因", "怎么办"],
    [
        ["浏览器打不开地址", "对方没点「开始分享」", "让对方确认按钮显示的是「停止分享」"],
        ["浏览器打不开地址", "对方关掉了程序窗口", "重新打开程序并开始分享"],
        ["浏览器打不开地址", "两台电脑不在同一个 Tailscale 网络",
         "去管理后台确认两台设备都在线"],
        ["地址没错但连不上", "端口不一致", "确认地址末尾的端口和对方界面上的一致"],
        ["速度只有几百 KB/s", "没有直连成功，走了中继",
         "双方确认网络支持 IPv6（见附录 A）"],
        ["文件下载后打不开", "传输过程中出错",
         "勾选「下载后校验 SHA-256」重新下载"],
        ["提示「Windows 已保护你的电脑」", "程序没有数字签名",
         "点「更多信息」→「仍要运行」"],
        ["提示端口被占用", "7801 被别的程序用了",
         "换个端口（如 7802），两边一起改"],
        ["下载到一半断了", "网络波动",
         "重新点下载，会自动接着传，不用从头来"],
        ["接收方点了连接没反应", "防火墙拦住了",
         "见下面「防火墙」一节"],
    ],
    widths=[4.0, 4.6, 7.4],
)

H("防火墙：兜底的解决办法", level=2)
para("如果上面都确认过了还是连不上，让发送方用「管理员身份」打开 PowerShell，执行下面这条命令"
     "（把路径换成程序的实际位置）：")
code_block(
    'netsh advfirewall firewall add rule name="filexfer" dir=in action=allow '
    'program="D:\\filexfer\\filexfer-gui.exe" enable=yes'
)
para("执行完不需要重启，直接让同学再连一次。", color=C_GRAY, size=9.5)

# ============================================================
# 附录 A
# ============================================================
H("附录 A：不装 Tailscale 也能传（IPv6 直连）", level=1)

para("如果两个人都嫌 Tailscale 麻烦，还有一条备用路子：直接走 IPv6。"
     "前提是双方网络都支持 IPv6 —— 国内家用宽带现在基本都支持。")

H("怎么判断自己的网络支不支持", level=2)
para("用浏览器打开 https://test-ipv6.com ，如果页面上显示了「你的 IPv6 地址是 xxxx」，就说明支持。")

H("怎么用", level=2)
numbered("发送方打开程序，点「开始分享」。")
numbered("看界面下方的日志区，最后几行会出现：")
code_block("IPv6 直连地址（对方没装 Tailscale 时可用）：http://[2409:8a20:....]:7801")
numbered("把这个地址原样发给同学，浏览器打开即可。")

para()
callout(
    "为什么只是备用方案",
    "IPv6 地址会被运营商定期更换，而且部分网络会拦截外部主动连接，"
    "还有的学校/公司网络根本没有 IPv6。Tailscale 更稳定，建议优先用它。",
    fill="FEF3C7",
)

# ============================================================
# 附录 B
# ============================================================
H("附录 B：一分钟搞懂原理", level=1)

para("不需要懂技术，但知道原理有助于排查问题。")

para("整个传输过程是这样的：", bold=True, space_after=4)
bullet("Tailscale 先帮两台电脑建立一条「看不见的网线」，让它们能互相访问。")
bullet("发送方的程序在自己电脑上开了一个小型文件服务器，监听 7801 端口。")
bullet("接收方通过 Tailscale 分配的地址（100.x.x.x）访问这个服务器，把文件拉过去。")
bullet("数据在两台电脑之间直接流动，不经过微信、QQ、网盘或任何第三方服务器。")

para()
para("所以：文件传得有多快，取决于你们两台电脑之间的网络，而不是任何服务器的带宽限制。"
     "这也是为什么大文件传输要用这种方式 —— 没有中间商赚差价。", color=C_GRAY, size=10)

# 结尾
para()
para("—— 完 ——", align=WD_ALIGN_PARAGRAPH.CENTER, color=C_GRAY, size=9.5)

doc.save(OUT)
print("saved:", OUT)
print("size:", os.path.getsize(OUT))
