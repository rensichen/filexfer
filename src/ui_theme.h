// ============================================================
//  ui_theme.h —— 界面绘制工具（GDI+ 圆角、渐变、文字、图标字体）
//
//  设计语言：Win11 风格的浅色清爽界面
//    · 页面底色是干净的浅灰蓝，只带极淡的光晕
//    · 卡片纯白 + 14px 圆角 + 1px 淡边框 + 柔和投影
//    · 主色 #2563EB，文字 #0F172A / #64748B，边框 #E7ECF3
// ============================================================
#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <string>

namespace ui {

// ---------------- 配色 ----------------
// 页面
const Gdiplus::Color kBg        (255, 245, 247, 251);  // #F5F7FB 页面底色
const Gdiplus::Color kCard      (255, 255, 255, 255);  // 卡片
const Gdiplus::Color kCardAlt   (255, 248, 250, 252);  // 卡片内次级区域 #F8FAFC
const Gdiplus::Color kBorder    (255, 231, 236, 243);  // #E7ECF3 淡边框
const Gdiplus::Color kBorderStrong(255, 203, 213, 225);// #CBD5E1 强边框
const Gdiplus::Color kText      (255, 15,  23,  42);   // #0F172A 主文字
const Gdiplus::Color kTextSoft  (255, 51,  65,  85);   // #334155 卡片标题
const Gdiplus::Color kMuted     (255, 100, 116, 139);  // #64748B 次要文字
const Gdiplus::Color kFaint     (255, 148, 163, 184);  // #94A3B8 更弱的文字

// 主色
const Gdiplus::Color kAccent      (255, 37,  99,  235); // #2563EB
const Gdiplus::Color kAccentHov   (255, 29,  78,  216); // #1D4ED8 悬停
const Gdiplus::Color kAccentPress (255, 30,  64,  175); // #1E40AF 按下
const Gdiplus::Color kAccentSoft  (255, 239, 246, 255); // #EFF6FF 主色浅底
const Gdiplus::Color kAccentSoft2 (255, 219, 234, 254); // #DBEAFE
const Gdiplus::Color kAccentDis   (255, 191, 219, 254); // #BFDBFE 禁用主按钮
const Gdiplus::Color kAccentBrd   (255, 191, 219, 254); // #BFDBFE 悬停描边

// 输入框 / 控件底
const Gdiplus::Color kInput     (255, 255, 255, 255);  // 输入框白底（与原生 EDIT 融合）
const Gdiplus::Color kInputBg   (255, 241, 245, 249);  // #F1F5F9 浅灰控件底
const Gdiplus::Color kSegBg     (255, 238, 242, 248);  // #EEF2F8 分段控件容器
const Gdiplus::Color kSegHover  (255, 226, 232, 240);  // #E2E8F0
const Gdiplus::Color kGhostHover(255, 241, 245, 249);  // #F1F5F9

// 列表
const Gdiplus::Color kHeaderBg  (255, 246, 248, 252);  // #F6F8FC 表头
const Gdiplus::Color kZebra     (255, 250, 251, 253);  // #FAFBFD 斑马纹
const Gdiplus::Color kSelected  (255, 232, 241, 255);  // #E8F1FF 选中行
const Gdiplus::Color kTrack     (255, 226, 232, 240);  // #E2E8F0 进度条底

// 状态色
const Gdiplus::Color kSuccess   (255, 22,  163, 74);   // #16A34A
const Gdiplus::Color kSuccessSft(255, 240, 253, 244);  // #F0FDF4
const Gdiplus::Color kDanger    (255, 220, 38,  38);   // #DC2626
const Gdiplus::Color kDangerSft (255, 254, 242, 242);  // #FEF2F2
const Gdiplus::Color kDangerBrd (255, 252, 165, 165);  // #FCA5A5
const Gdiplus::Color kWarn      (255, 217, 119, 6);    // #D97706
const Gdiplus::Color kWarnSft   (255, 255, 251, 235);  // #FFFBEB

// 十进制颜色（给 GDI 用）
inline COLORREF Rgb(const Gdiplus::Color& c) {
    return RGB(c.GetR(), c.GetG(), c.GetB());
}

// ---------------- 圆角矩形 ----------------
inline void MakeRoundPath(Gdiplus::GraphicsPath& path, const RECT& rc, int radius) {
    int d = radius * 2;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d < 2) {
        path.AddRectangle(Gdiplus::Rect(rc.left, rc.top, w, h));
        return;
    }
    path.AddArc(rc.left, rc.top, d, d, 180.0f, 90.0f);
    path.AddArc(rc.right - d, rc.top, d, d, 270.0f, 90.0f);
    path.AddArc(rc.right - d, rc.bottom - d, d, d, 0.0f, 90.0f);
    path.AddArc(rc.left, rc.bottom - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline void FillRound(Gdiplus::Graphics& g, const RECT& rc, int radius, const Gdiplus::Color& c) {
    Gdiplus::GraphicsPath p;
    MakeRoundPath(p, rc, radius);
    Gdiplus::SolidBrush b(c);
    g.FillPath(&b, &p);
}

inline void StrokeRound(Gdiplus::Graphics& g, const RECT& rc, int radius,
                        const Gdiplus::Color& c, float width = 1.0f) {
    Gdiplus::GraphicsPath p;
    MakeRoundPath(p, rc, radius);
    Gdiplus::Pen pen(c, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &p);
}

inline void FillRect(Gdiplus::Graphics& g, const RECT& rc, const Gdiplus::Color& c) {
    Gdiplus::SolidBrush b(c);
    g.FillRectangle(&b, Gdiplus::Rect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top));
}

// 输入框：白底 + 1px 淡边框；聚焦时主色边框。
// 原生 EDIT 内部也刷成纯白（见 WM_CTLCOLOR），因此整个输入框是完整的一块白色。
inline void DrawInputBox(Gdiplus::Graphics& g, const RECT& rc, bool focused) {
    FillRound(g, rc, 10, kInput);
    if (focused) StrokeRound(g, rc, 10, kAccent, 1.5f);
    else         StrokeRound(g, rc, 10, kBorder, 1.0f);
}

// ---------------- 文字 ----------------
enum HAlign { HLeft = 0, HCenter = 1, HRight = 2 };

inline void DrawText(Gdiplus::Graphics& g, const std::wstring& s, const RECT& rc,
                     Gdiplus::Font* font, const Gdiplus::Color& color,
                     HAlign halign = HLeft, bool vcenter = true) {
    if (!font || s.empty()) return;
    Gdiplus::StringFormat fmt;
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    if (halign == HCenter) fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    else if (halign == HRight) fmt.SetAlignment(Gdiplus::StringAlignmentFar);
    else fmt.SetAlignment(Gdiplus::StringAlignmentNear);

    fmt.SetLineAlignment(vcenter ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);

    Gdiplus::SolidBrush brush(color);
    Gdiplus::RectF r((Gdiplus::REAL)rc.left, (Gdiplus::REAL)rc.top,
                     (Gdiplus::REAL)(rc.right - rc.left), (Gdiplus::REAL)(rc.bottom - rc.top));
    g.DrawString(s.c_str(), (INT)s.size(), font, r, &fmt, &brush);
}

// 图标字体字形（Segoe Fluent Icons / Segoe MDL2 Assets）
inline std::wstring Glyph(wchar_t code) {
    return std::wstring(1, code);
}

// 常用字形
const wchar_t kGlyphFolder    = 0xE8B7;
const wchar_t kGlyphDown      = 0xE896;
const wchar_t kGlyphUp        = 0xE898;
const wchar_t kGlyphCopy      = 0xE8C8;
const wchar_t kGlyphLink      = 0xE71B;
const wchar_t kGlyphCheck     = 0xE73E;
const wchar_t kGlyphSettings  = 0xE713;
const wchar_t kGlyphClose     = 0xE8BB;
const wchar_t kGlyphOpenDir   = 0xE838;
const wchar_t kGlyphPlay      = 0xE768;
const wchar_t kGlyphStop      = 0xE71A;
const wchar_t kGlyphInfo      = 0xE946;
const wchar_t kGlyphRefresh   = 0xE72C;
const wchar_t kGlyphSend      = 0xE724;
const wchar_t kGlyphDownload  = 0xE896;
const wchar_t kGlyphList      = 0xEA37;
const wchar_t kGlyphDoc       = 0xE8A5;
const wchar_t kGlyphDelete    = 0xE74D;
const wchar_t kGlyphClear     = 0xE894;
const wchar_t kGlyphCancel    = 0xE711;
const wchar_t kGlyphPalette   = 0xE790;
const wchar_t kGlyphHistory   = 0xE81C;
const wchar_t kGlyphGlobe     = 0xE774;

}  // namespace ui
