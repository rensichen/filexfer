// ============================================================
//  ui_theme.h —— 界面绘制工具（GDI+ 圆角、渐变、文字、图标字体）
// ============================================================
#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <string>

namespace ui {

// ---------------- 配色 ----------------
// 参考现代办公软件的中性色板：浅灰底 + 纯白卡片 + 蓝色强调
const Gdiplus::Color kBg        (255, 243, 245, 249);  // 页面底色
const Gdiplus::Color kCard      (255, 255, 255, 255);  // 卡片
const Gdiplus::Color kCardAlt   (255, 248, 250, 252);  // 卡片内次级区域
const Gdiplus::Color kBorder    (255, 226, 232, 240);  // 边框
const Gdiplus::Color kText      (255, 15,  23,  42);   // 主文字
const Gdiplus::Color kMuted     (255, 100, 116, 139);  // 次要文字
const Gdiplus::Color kFaint     (255, 148, 163, 184);  // 更弱的文字
const Gdiplus::Color kAccent    (255, 37,  99,  235);  // 主色
const Gdiplus::Color kAccentHov (255, 29,  78,  216);  // 主色悬停
const Gdiplus::Color kAccentSoft(255, 239, 246, 255);  // 主色浅底
const Gdiplus::Color kInput     (255, 241, 245, 249);  // 输入框底色
const Gdiplus::Color kSuccess   (255, 22,  163, 74);   // 成功
const Gdiplus::Color kSuccessSft(255, 240, 253, 244);  // 成功浅底
const Gdiplus::Color kDanger    (255, 220, 38,  38);   // 危险
const Gdiplus::Color kDangerSft (255, 254, 242, 242);  // 危险浅底
const Gdiplus::Color kWarn      (255, 217, 119, 6);    // 警告
const Gdiplus::Color kWarnSft   (255, 255, 251, 235);  // 警告浅底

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
    g.DrawPath(&pen, &p);
}

inline void FillRect(Gdiplus::Graphics& g, const RECT& rc, const Gdiplus::Color& c) {
    Gdiplus::SolidBrush b(c);
    g.FillRectangle(&b, Gdiplus::Rect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top));
}

// 输入框：浅灰填充 + 可选描边
inline void DrawInputBox(Gdiplus::Graphics& g, const RECT& rc, bool focused) {
    FillRound(g, rc, 8, kInput);
    if (focused) StrokeRound(g, rc, 8, kAccent, 1.5f);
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

}  // namespace ui
