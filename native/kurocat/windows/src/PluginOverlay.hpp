#pragma once
// Native GDI+ plugin overlay renderer for Windows (logical 360x320 coordinate space).
// Drawn on top of the cat only when PluginRuntime::overlay().hasAnyOverlay is true.
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <string>
#include "../../shared/PluginRuntime.hpp"

namespace kuro_win_plugin_ui {

inline std::wstring toW(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)std::max(0, n), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min({ r * 2.0f, w, h });
    if (d <= 0.1f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline void fillRoundedPill(Gdiplus::Graphics& g, float x, float y, float w, float h, float r,
                            Gdiplus::Color fill, Gdiplus::Color stroke, float strokeW = 1.2f) {
    Gdiplus::GraphicsPath p;
    addRoundedRect(p, x, y, w, h, r);
    if (fill.GetA() > 0) {
        Gdiplus::SolidBrush sb(fill);
        g.FillPath(&sb, &p);
    }
    if (stroke.GetA() > 0 && strokeW > 0.0f) {
        Gdiplus::Pen pen(stroke, strokeW);
        g.DrawPath(&pen, &p);
    }
}

inline Gdiplus::Color darkenColor(const kuro_plugin::ColorRGB& c, float factor, BYTE a = 255) {
    BYTE r = (BYTE)std::clamp((int)std::round(c.r * factor), 0, 255);
    BYTE gr = (BYTE)std::clamp((int)std::round(c.g * factor), 0, 255);
    BYTE b = (BYTE)std::clamp((int)std::round(c.b * factor), 0, 255);
    return Gdiplus::Color(a, r, gr, b);
}

inline Gdiplus::Color appCategoryColor(const std::string& cat, BYTE a = 255) {
    if (cat == "code")    return Gdiplus::Color(a, 56, 189, 248);  // #38BDF8
    if (cat == "design")  return Gdiplus::Color(a, 192, 132, 252); // #C084FC
    if (cat == "music")   return Gdiplus::Color(a, 245, 158, 11);  // #F59E0B
    if (cat == "browser") return Gdiplus::Color(a, 45, 212, 191);  // #2DD4BF
    return Gdiplus::Color(a, 148, 163, 184);                       // #94A3B8
}

inline void drawOverlays(Gdiplus::Graphics& g, const kuro_plugin::OverlaySnapshot& ov) {
    if (!ov.hasAnyOverlay) return;
    using namespace Gdiplus;
    constexpr float kRadToDeg = 57.2957795f;

    GraphicsState st = g.Save();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    FontFamily ff(L"Segoe UI");
    Font fontBold(&ff, 10.5f, FontStyleBold, UnitPixel);
    Font fontSmall(&ff, 8.5f, FontStyleBold, UnitPixel);
    Font fontTiny(&ff, 7.8f, FontStyleBold, UnitPixel);
    Font fontLarge(&ff, 13.0f, FontStyleBold, UnitPixel);
    StringFormat fmtCenter;
    fmtCenter.SetAlignment(StringAlignmentCenter);
    fmtCenter.SetLineAlignment(StringAlignmentCenter);
    StringFormat fmtLeft;
    fmtLeft.SetAlignment(StringAlignmentNear);
    fmtLeft.SetLineAlignment(StringAlignmentCenter);
    fmtLeft.SetTrimming(StringTrimmingEllipsisCharacter);
    fmtLeft.SetFormatFlags(StringFormatFlagsNoWrap);

    const auto brStack = kuro_plugin::computeBottomRightStack(ov);

    // 1. Typing combo particles (4 theme geometries: 0=star, 1=ring, 2=petal, 3=spark)
    for (const auto& sp : ov.particles) {
        float lifeT = std::clamp(1.0f - sp.age / std::max(0.05f, sp.life), 0.0f, 1.0f);
        BYTE a = (BYTE)std::round(lifeT * 235.0f);
        if (a < 6) continue;
        float r = sp.size * (0.65f + 0.35f * lifeT);

        if (sp.shape == 1) {
            // Neon ring: crisp stroked ring with soft translucent core
            float rr = r * 0.95f;
            SolidBrush innerBr(Color((BYTE)std::round(a * 0.16f), sp.color.r, sp.color.g, sp.color.b));
            g.FillEllipse(&innerBr, sp.x - rr, sp.y - rr, rr * 2.0f, rr * 2.0f);
            Pen ringPen(Color(a, sp.color.r, sp.color.g, sp.color.b), std::max(1.2f, r * 0.32f));
            g.DrawEllipse(&ringPen, sp.x - rr, sp.y - rr, rr * 2.0f, rr * 2.0f);
        } else if (sp.shape == 2) {
            // Sakura petal: rotated soft ellipse
            GraphicsState ps = g.Save();
            g.TranslateTransform(sp.x, sp.y);
            g.RotateTransform(sp.rot * kRadToDeg);
            float rx = r * 1.15f, ry = r * 0.56f;
            SolidBrush petalBr(Color(a, sp.color.r, sp.color.g, sp.color.b));
            g.FillEllipse(&petalBr, -rx, -ry, rx * 2.0f, ry * 2.0f);
            SolidBrush hiBr(Color((BYTE)std::round(a * 0.42f), 255, 255, 255));
            g.FillEllipse(&hiBr, -rx * 0.45f, -ry * 0.55f, rx * 0.9f, ry * 0.7f);
            g.Restore(ps);
        } else if (sp.shape == 3) {
            // Ember spark: elongated glowing dash aligned with velocity
            float c = std::cos(sp.rot), s = std::sin(sp.rot);
            float halfLen = r * 1.25f;
            float x1 = sp.x - c * halfLen, y1 = sp.y - s * halfLen;
            float x2 = sp.x + c * halfLen, y2 = sp.y + s * halfLen;
            Pen glowPen(Color((BYTE)std::round(a * 0.38f), sp.color.r, sp.color.g, sp.color.b), std::max(2.6f, r * 0.80f));
            glowPen.SetStartCap(LineCapRound);
            glowPen.SetEndCap(LineCapRound);
            g.DrawLine(&glowPen, x1, y1, x2, y2);
            Pen corePen(Color(a, sp.color.r, sp.color.g, sp.color.b), std::max(1.3f, r * 0.40f));
            corePen.SetStartCap(LineCapRound);
            corePen.SetEndCap(LineCapRound);
            g.DrawLine(&corePen, x1, y1, x2, y2);
        } else {
            // Starlight 4-point star (rotated)
            GraphicsState ps = g.Save();
            g.TranslateTransform(sp.x, sp.y);
            g.RotateTransform(sp.rot * kRadToDeg);
            PointF star[8] = {
                { 0.0f, -r }, { r * 0.28f, -r * 0.28f },
                { r, 0.0f },  { r * 0.28f, r * 0.28f },
                { 0.0f, r },  { -r * 0.28f, r * 0.28f },
                { -r, 0.0f }, { -r * 0.28f, -r * 0.28f }
            };
            SolidBrush sb(Color(a, sp.color.r, sp.color.g, sp.color.b));
            g.FillPolygon(&sb, star, 8);
            g.Restore(ps);
        }
    }

    // 2. Skin-swap theater velvet espresso curtain + gold trim & centered top bubble
    if (ov.showTheaterBubble && ov.theaterAlpha > 0.02f) {
        if (ov.theaterCurtainProgress > 0.02f) {
            float cw = 180.0f * ov.theaterCurtainProgress;
            BYTE ca = (BYTE)std::round(224.0f * ov.theaterCurtainProgress);
            BYTE trimA = (BYTE)std::round(240.0f * ov.theaterCurtainProgress);
            SolidBrush outerBr(Color(ca, 43, 31, 25)); // #2B1F19 espresso velvet
            SolidBrush foldBr(Color((BYTE)std::round(ca * 0.72f), 74, 43, 29)); // #4A2B1D subtle fold
            SolidBrush goldBr(Color(trimA, 245, 158, 11)); // #F59E0B gold inner trim
            g.FillRectangle(&outerBr, 0.0f, 0.0f, cw, 320.0f);
            g.FillRectangle(&outerBr, 360.0f - cw, 0.0f, cw, 320.0f);
            if (cw > 10.0f) {
                float foldW = std::min(16.0f, cw * 0.26f);
                g.FillRectangle(&foldBr, cw - foldW - 2.0f, 0.0f, foldW, 320.0f);
                g.FillRectangle(&foldBr, 360.0f - cw + 2.0f, 0.0f, foldW, 320.0f);
            }
            float trimW = std::min(2.0f, cw);
            g.FillRectangle(&goldBr, cw - trimW, 0.0f, trimW, 320.0f);
            g.FillRectangle(&goldBr, 360.0f - cw, 0.0f, trimW, 320.0f);
        }
        BYTE a = (BYTE)std::round(242.0f * ov.theaterAlpha);
        Color bg = (ov.theaterTheme == "dark")  ? Color(a, 24, 26, 34)
                 : (ov.theaterTheme == "candy") ? Color(a, 255, 241, 246)
                 : Color(a, 255, 251, 238);
        Color fg = (ov.theaterTheme == "dark")  ? Color(a, 248, 250, 252)
                 : (ov.theaterTheme == "candy") ? Color(a, 59, 24, 41)
                 : Color(a, 35, 26, 20);
        Color bd = (ov.theaterTheme == "candy") ? Color(a, 244, 114, 182)
                 : (ov.theaterTheme == "dark")  ? Color(a, 245, 158, 11)
                 : Color(a, 217, 119, 6);
        float bw = 186.0f, bh = 26.0f, bx = (360.0f - bw) * 0.5f, by = 12.0f;
        fillRoundedPill(g, bx, by, bw, bh, 13.0f, bg, bd, 1.4f);
        SolidBrush tb(fg);
        std::wstring wt = toW(ov.theaterText);
        g.DrawString(wt.c_str(), -1, &fontBold, Gdiplus::RectF(bx + 8.0f, by, bw - 16.0f, bh), &fmtCenter, &tb);
    }

    // 3. Hover-transparent low-profile translucent pill (bottom-right stack, non-overlapping)
    if (brStack.hasHover) {
        const float x = brStack.hoverBody.x;
        const float y = brStack.hoverBody.y;
        const float w = brStack.hoverBody.w;
        const float h = brStack.hoverBody.h;
        fillRoundedPill(g, x, y, w, h, 9.0f, Color(173, 23, 25, 30), Color(96, 253, 230, 138), 1.0f);
        std::wstring txt = std::to_wstring(ov.hoverOpacityPct) + L"%";
        SolidBrush tb(Color(232, 253, 230, 138));
        g.DrawString(txt.c_str(), -1, &fontTiny, Gdiplus::RectF(x, y, w, h), &fmtCenter, &tb);
    }

    // 4. Privacy shield badge (solid active shield + luminance-aware contrast + ripple halo; warm paper when idle)
    if (ov.showPrivacyBadge) {
        float w = 98.0f, h = 22.0f;
        float x = (ov.privacyPosition == "top-left")  ? 10.0f
                : (ov.privacyPosition == "top-right") ? (360.0f - w - 10.0f)
                : (360.0f - w) * 0.5f;
        float y = (ov.privacyPosition == "bottom-center") ? (320.0f - h - 10.0f) : 10.0f;
        if (ov.privacyActive) {
            const bool lightBg = kuro_plugin::isLightColor(ov.privacyColor);
            if (ov.privacyRipple) {
                fillRoundedPill(g, x - 5.0f, y - 5.0f, w + 10.0f, h + 10.0f, 15.0f,
                                Color(26, ov.privacyColor.r, ov.privacyColor.g, ov.privacyColor.b), Color(0, 0, 0, 0), 0.0f);
                fillRoundedPill(g, x - 2.5f, y - 2.5f, w + 5.0f, h + 5.0f, 13.0f,
                                Color(54, ov.privacyColor.r, ov.privacyColor.g, ov.privacyColor.b), Color(0, 0, 0, 0), 0.0f);
            }
            Color bdCol  = lightBg ? Color(61, 23, 25, 30)   : Color(72, 255, 255, 255);
            Color dotCol = lightBg ? Color(245, 23, 25, 30)  : Color(245, 255, 255, 255);
            Color txtCol = lightBg ? Color(255, 23, 25, 30)  : Color(255, 255, 255, 255);
            fillRoundedPill(g, x, y, w, h, 11.0f,
                            Color(240, ov.privacyColor.r, ov.privacyColor.g, ov.privacyColor.b),
                            bdCol, 1.1f);
            SolidBrush dot(dotCol);
            g.FillEllipse(&dot, x + 8.0f, y + 7.5f, 7.0f, 7.0f);
            SolidBrush tb(txtCol);
            const wchar_t* label = kuro_i18n::tr(L"隐私保护中", L"PRIVACY ON", L"ЗАЩИТА");
            g.DrawString(label, -1, &fontSmall, Gdiplus::RectF(x + 18.0f, y, w - 22.0f, h), &fmtLeft, &tb);
        } else {
            Color accent(195, ov.privacyColor.r, ov.privacyColor.g, ov.privacyColor.b);
            fillRoundedPill(g, x, y, w, h, 11.0f, Color(196, 255, 253, 249), accent, 1.1f);
            SolidBrush dot(accent);
            g.FillEllipse(&dot, x + 8.0f, y + 7.5f, 7.0f, 7.0f);
            SolidBrush tb(Color(200, 48, 52, 60));
            const wchar_t* label = kuro_i18n::tr(L"隐私守护待命", L"SHIELD IDLE", L"ОЖИДАНИЕ");
            g.DrawString(label, -1, &fontSmall, Gdiplus::RectF(x + 18.0f, y, w - 22.0f, h), &fmtLeft, &tb);
        }
    }

    // 5. CapsLock badge (3 distinct styles: keycap / minimal / neon; bottom-right participates in stack)
    if (ov.showCapsBadge) {
        float s = std::clamp(ov.capsScale, 0.8f, 1.5f);
        float w = 68.0f * s, h = 22.0f * s;
        float x = 10.0f, y = 320.0f - h - 10.0f;
        if (brStack.hasCaps) {
            x = brStack.capsBody.x;
            y = brStack.capsBody.y;
            w = brStack.capsBody.w;
            h = brStack.capsBody.h;
        } else {
            float extraBottom = (ov.capsStyle == "neon") ? (2.5f * s + 1.0f)
                              : (ov.capsStyle != "minimal") ? (3.0f * s + 1.0f) : 1.5f;
            float extraSide = (ov.capsStyle == "neon") ? (2.5f * s + 1.0f) : 1.5f;
            x = (ov.capsPosition == "top-right") ? (360.0f - w - 10.0f - extraSide) : (10.0f + extraSide);
            y = (ov.capsPosition == "top-left" || ov.capsPosition == "top-right")
                ? (10.0f + extraSide)
                : (320.0f - h - 10.0f - extraBottom);
        }

        if (ov.capsStyle == "minimal") {
            Color bg = ov.capsActive ? Color(235, 255, 251, 244) : Color(160, 28, 30, 36);
            Color bd = ov.capsActive ? Color(220, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(100, 148, 163, 184);
            Color fg = ov.capsActive ? Color(255, 23, 25, 30) : Color(195, 203, 213, 225);
            fillRoundedPill(g, x, y, w, h, h * 0.5f, bg, bd, ov.capsActive ? 1.3f : 1.0f);
            SolidBrush led(ov.capsActive ? Color(255, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(125, 148, 163, 184));
            float lr = 2.6f * s;
            g.FillEllipse(&led, x + 8.0f * s, y + h * 0.5f - lr, lr * 2.0f, lr * 2.0f);
            SolidBrush tb(fg);
            g.DrawString(ov.capsActive ? L"CAPS" : L"caps", -1, &fontSmall,
                         Gdiplus::RectF(x + 15.0f * s, y, w - 18.0f * s, h), &fmtCenter, &tb);
        } else if (ov.capsStyle == "neon") {
            float rad = 7.0f * s;
            if (ov.capsActive) {
                fillRoundedPill(g, x - 2.5f * s, y - 2.5f * s, w + 5.0f * s, h + 5.0f * s, rad + 2.0f * s,
                                Color(64, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b), Color(0, 0, 0, 0), 0.0f);
            }
            Color bg = ov.capsActive ? Color(232, 15, 18, 26) : Color(190, 18, 21, 29);
            Color bd = ov.capsActive ? Color(255, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(95, 148, 163, 184);
            fillRoundedPill(g, x, y, w, h, rad, bg, bd, ov.capsActive ? 1.6f : 1.0f);
            float lcx = x + 10.5f * s, lcy = y + h * 0.5f;
            if (ov.capsActive) {
                SolidBrush halo(Color(85, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b));
                g.FillEllipse(&halo, lcx - 5.2f * s, lcy - 5.2f * s, 10.4f * s, 10.4f * s);
            }
            SolidBrush led(ov.capsActive ? Color(255, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(115, 148, 163, 184));
            g.FillEllipse(&led, lcx - 2.8f * s, lcy - 2.8f * s, 5.6f * s, 5.6f * s);
            SolidBrush tb(ov.capsActive ? Color(255, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(185, 186, 198, 214));
            g.DrawString(ov.capsActive ? L"CAPS" : L"caps", -1, &fontSmall,
                         Gdiplus::RectF(x + 16.0f * s, y, w - 19.0f * s, h), &fmtCenter, &tb);
        } else {
            // 3D mechanical keycap (2px bottom bevel lip, pressed down 1.5px when active)
            float lip = 2.0f * s;
            float pressY = ov.capsActive ? 1.5f * s : 0.0f;
            float rad = 6.0f * s;
            Color baseCol = ov.capsActive ? darkenColor(ov.capsColor, 0.72f, 245) : Color(210, 17, 19, 24);
            fillRoundedPill(g, x, y + lip, w, h, rad, baseCol, Color(0, 0, 0, 0), 0.0f);
            float topY = y + pressY;
            Color topBg = ov.capsActive ? Color(248, 255, 247, 237) : Color(224, 35, 38, 46);
            Color topBd = ov.capsActive ? Color(245, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(130, 92, 100, 114);
            Color fg = ov.capsActive ? Color(255, 23, 25, 30) : Color(215, 214, 222, 234);
            fillRoundedPill(g, x, topY, w, h, rad, topBg, topBd, ov.capsActive ? 1.4f : 1.0f);
            SolidBrush led(ov.capsActive ? Color(255, ov.capsColor.r, ov.capsColor.g, ov.capsColor.b) : Color(120, 148, 163, 184));
            g.FillEllipse(&led, x + 7.5f * s, topY + (h - 5.6f * s) * 0.5f, 5.6f * s, 5.6f * s);
            SolidBrush tb(fg);
            g.DrawString(ov.capsActive ? L"CAPS" : L"caps", -1, &fontSmall,
                         Gdiplus::RectF(x + 15.0f * s, topY, w - 18.0f * s, h), &fmtCenter, &tb);
        }
    }

    // 6. Typing combo pill (milestone border & glow accents at >= 30 and >= 50)
    if (ov.showComboPill) {
        float w = 96.0f, h = 24.0f, x = 10.0f, y = 10.0f;
        if (ov.showPomodoro && ov.pomodoroPosition == "top-left") {
            float bottomLimit = ov.pomodoroBounds.y + ov.pomodoroBounds.h;
            if (ov.pomodoroDrawerOpen && ov.pomodoroDrawerBounds.w > 0.0f) {
                bottomLimit = std::max(bottomLimit, ov.pomodoroDrawerBounds.y + ov.pomodoroDrawerBounds.h);
            }
            if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f) {
                bottomLimit = std::max(bottomLimit, ov.pomodoroAlertBounds.y + ov.pomodoroAlertBounds.h);
            }
            y = bottomLimit + 6.0f;
        }
        Color borderCol(190, 251, 191, 36);
        Color textCol(255, 253, 224, 71);
        float borderW = 1.2f;
        if (ov.comboCount >= 50) {
            fillRoundedPill(g, x - 3.0f, y - 3.0f, w + 6.0f, h + 6.0f, 13.0f, Color(72, 244, 63, 94), Color(0, 0, 0, 0), 0.0f);
            borderCol = Color(245, 244, 63, 94);
            textCol = Color(255, 254, 240, 138);
            borderW = 1.7f;
        } else if (ov.comboCount >= 30) {
            fillRoundedPill(g, x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f, 12.0f, Color(52, 249, 115, 22), Color(0, 0, 0, 0), 0.0f);
            borderCol = Color(235, 251, 146, 60);
            borderW = 1.5f;
        }
        fillRoundedPill(g, x, y, w, h, 10.0f, Color(224, 23, 25, 30), borderCol, borderW);
        std::wstring text;
        if (ov.showComboNumber && ov.comboCount > 0) text += std::to_wstring(ov.comboCount) + L"x";
        if (ov.showKpm && ov.kpm > 0) {
            if (!text.empty()) text += L" \u00B7 ";
            text += std::to_wstring(ov.kpm) + L" KPM";
        }
        SolidBrush tb(textCol);
        g.DrawString(text.c_str(), -1, &fontSmall, Gdiplus::RectF(x + 4.0f, y, w - 8.0f, h), &fmtCenter, &tb);
    }

    // 7. Pomodoro interactive floating widget + inline time-adjust drawer + PhaseAlert bar
    if (ov.showPomodoro) {
        const auto& b = ov.pomodoroBounds;
        float pulseExpand = ov.pomodoroPulse * 1.4f;
        Color accent(255, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b);
        if (ov.pomodoroAlertActive) {
            float ap = std::clamp(ov.pomodoroAlertPhase, 0.0f, 1.0f);
            BYTE haloA = (BYTE)std::round(24.0f + 44.0f * ap);
            fillRoundedPill(g, b.x - 2.6f, b.y - 2.6f, b.w + 5.2f, b.h + 5.2f, 12.2f,
                            Color(haloA, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b),
                            Color(0, 0, 0, 0), 0.0f);
        }
        BYTE borderA = ov.pomodoroAlertActive
            ? (BYTE)std::round(175.0f + 75.0f * std::clamp(ov.pomodoroAlertPhase, 0.0f, 1.0f))
            : 155;
        fillRoundedPill(g, b.x - pulseExpand * 0.5f, b.y - pulseExpand * 0.5f,
                        b.w + pulseExpand, b.h + pulseExpand, 10.0f,
                        Color(244, 255, 253, 249), Color(borderA, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b),
                        ov.pomodoroAlertActive ? 1.6f : 1.3f);

        // Left mode progress ring (clickable to cycle mode)
        float rr = ov.pomodoroCompact ? 8.8f : 11.2f;
        float rx = b.x + 15.5f, ry = b.y + b.h * 0.5f;
        Pen trackPen(Color(42, 23, 25, 30), 2.4f);
        g.DrawEllipse(&trackPen, rx - rr, ry - rr, rr * 2.0f, rr * 2.0f);
        Pen progPen(accent, 2.4f);
        progPen.SetStartCap(LineCapRound);
        progPen.SetEndCap(LineCapRound);
        float sweep = std::clamp(ov.pomodoroProgress, 0.02f, 1.0f) * 360.0f;
        g.DrawArc(&progPen, rx - rr, ry - rr, rr * 2.0f, rr * 2.0f, -90.0f, sweep);

        // Crisp geometric mode mark inside ring
        if (ov.pomodoroMode == "stopwatch") {
            Pen handPen(accent, 1.4f);
            handPen.SetStartCap(LineCapRound);
            handPen.SetEndCap(LineCapRound);
            g.DrawLine(&handPen, rx, ry, rx, ry - rr * 0.48f);
            g.DrawLine(&handPen, rx, ry, rx + rr * 0.36f, ry);
        } else if (ov.pomodoroMode == "countdown") {
            PointF tri[3] = {
                { rx - 3.2f, ry - 3.2f }, { rx + 3.2f, ry - 3.2f }, { rx, ry + 0.6f }
            };
            PointF tri2[3] = {
                { rx - 3.0f, ry + 3.4f }, { rx + 3.0f, ry + 3.4f }, { rx, ry - 0.2f }
            };
            SolidBrush hgBr(accent);
            g.FillPolygon(&hgBr, tri, 3);
            g.FillPolygon(&hgBr, tri2, 3);
        } else {
            SolidBrush dotBr(accent);
            g.FillEllipse(&dotBr, rx - 2.8f, ry - 2.2f, 5.6f, 5.6f);
            Pen leafPen(Color(235, 34, 197, 94), 1.3f);
            leafPen.SetStartCap(LineCapRound);
            leafPen.SetEndCap(LineCapRound);
            g.DrawLine(&leafPen, rx, ry - 2.6f, rx + 2.2f, ry - 4.4f);
        }

        // Time text (clickable to toggle drawer when mode != stopwatch)
        SolidBrush timeBr(Color(255, 23, 25, 30));
        std::wstring wt = toW(ov.pomodoroTimeText);
        g.DrawString(wt.c_str(), -1, ov.pomodoroCompact ? &fontBold : &fontLarge,
                     Gdiplus::RectF(b.x + 30.0f, b.y + 2.5f, b.w - 50.0f, b.h * 0.52f), &fmtLeft, &timeBr);

        // Subtle dashed underline beneath time text when adjustable
        const bool lightPomoAccent = kuro_plugin::isLightColor(ov.pomodoroColor);
        if (ov.pomodoroMode != "stopwatch") {
            float ulY = b.y + (ov.pomodoroCompact ? 18.0f : 23.0f);
            float ulX1 = b.x + 31.0f;
            float ulX2 = std::min(b.x + b.w - 24.0f, ulX1 + (ov.pomodoroCompact ? 32.0f : 40.0f));
            Color ulCol = lightPomoAccent
                ? Color(ov.pomodoroDrawerOpen ? 190 : 120, 23, 25, 30)
                : Color(ov.pomodoroDrawerOpen ? 225 : 135, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b);
            Pen dashPen(ulCol, 1.1f);
            REAL dashes[2] = { 2.4f, 2.0f };
            dashPen.SetDashPattern(dashes, 2);
            g.DrawLine(&dashPen, ulX1, ulY, ulX2, ulY);
        }

        // Phase + play/pause label
        SolidBrush phaseBr(lightPomoAccent ? Color(255, 23, 25, 30) : accent);
        std::wstring wp = toW(ov.pomodoroPhaseText) + (ov.pomodoroRunning ? L" \u23F8" : L" \u25B6");
        g.DrawString(wp.c_str(), -1, &fontSmall,
                     Gdiplus::RectF(b.x + 30.0f, b.y + b.h * 0.52f, b.w - 50.0f, b.h * 0.44f), &fmtLeft, &phaseBr);

        // Compact reset button on right side
        SolidBrush resetBr(Color(185, 100, 116, 139));
        g.DrawString(L"\u21BA", -1, &fontBold,
                     Gdiplus::RectF(ov.pomodoroResetBtn.x, ov.pomodoroResetBtn.y, ov.pomodoroResetBtn.w, ov.pomodoroResetBtn.h),
                     &fmtCenter, &resetBr);

        // PhaseAlert notification bar (glow border + status message + primary action + dismiss)
        if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f) {
            const auto& ab = ov.pomodoroAlertBounds;
            const float ap = std::clamp(ov.pomodoroAlertPhase, 0.0f, 1.0f);
            BYTE haloA = (BYTE)std::round(22.0f + 40.0f * ap);
            fillRoundedPill(g, ab.x - 2.2f, ab.y - 2.2f, ab.w + 4.4f, ab.h + 4.4f, 11.5f,
                            Color(haloA, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b),
                            Color(0, 0, 0, 0), 0.0f);
            fillRoundedPill(g, ab.x, ab.y + 1.8f, ab.w, ab.h, 10.0f, Color(26, 23, 25, 30), Color(0, 0, 0, 0), 0.0f);
            Color alertBd = lightPomoAccent
                ? Color((BYTE)std::round(96.0f + 60.0f * ap), 23, 25, 30)
                : Color((BYTE)std::round(165.0f + 85.0f * ap), ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b);
            fillRoundedPill(g, ab.x, ab.y, ab.w, ab.h, 10.0f, Color(248, 255, 253, 249), alertBd, 1.4f);

            // Soft indicator dot + crisp single-line alert message
            SolidBrush dotBr(accent);
            g.FillEllipse(&dotBr, ab.x + 8.0f, ab.y + 9.0f, 5.5f, 5.5f);
            SolidBrush msgBr(Color(255, 23, 25, 30));
            std::wstring wMsg = toW(ov.pomodoroAlertText);
            g.DrawString(wMsg.c_str(), -1, &fontSmall,
                         Gdiplus::RectF(ab.x + 17.0f, ab.y + 3.5f, ab.w - 39.0f, 16.5f), &fmtLeft, &msgBr);

            // Dismiss (×) button at top-right
            const auto& db = ov.pomodoroAlertDismissBtn;
            SolidBrush disBr(Color(185, 100, 116, 139));
            g.DrawString(L"\u00D7", -1, &fontBold, Gdiplus::RectF(db.x, db.y - 0.5f, db.w, db.h), &fmtCenter, &disBr);

            // Primary action pill button
            const auto& pb = ov.pomodoroAlertPrimaryBtn;
            Color pBd = lightPomoAccent ? Color(70, 23, 25, 30) : accent;
            Color pFg = lightPomoAccent ? Color(255, 23, 25, 30) : Color(255, 255, 255, 255);
            fillRoundedPill(g, pb.x, pb.y, pb.w, pb.h, 6.0f, accent, pBd, 0.9f);
            SolidBrush actBr(pFg);
            std::wstring wAct = toW(ov.pomodoroAlertActionText);
            g.DrawString(wAct.c_str(), -1, &fontTiny, Gdiplus::RectF(pb.x + 4.0f, pb.y, pb.w - 8.0f, pb.h), &fmtCenter, &actBr);
        }

        // Inline Time Adjustment Drawer
        if (ov.pomodoroDrawerOpen && ov.pomodoroMode != "stopwatch") {
            const auto& d = ov.pomodoroDrawerBounds;
            // Subtle warm shadow + frosted paper panel
            fillRoundedPill(g, d.x, d.y + 2.0f, d.w, d.h, 10.0f, Color(28, 23, 25, 30), Color(0, 0, 0, 0), 0.0f);
            Color drawerBd = lightPomoAccent
                ? Color(82, 23, 25, 30)
                : Color(130, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b);
            fillRoundedPill(g, d.x, d.y, d.w, d.h, 10.0f,
                            Color(246, 255, 253, 249), drawerBd, 1.2f);

            // Row 1: optional Focus/Break target toggle (pomodoro mode) + (-5) [XXm] (+5)
            if (ov.pomodoroMode == "pomodoro" && ov.pomodoroTargetToggleBtn.w > 0.0f) {
                const auto& tbRect = ov.pomodoroTargetToggleBtn;
                Color pillFill = ov.pomodoroEditBreak
                    ? Color(42, 16, 185, 129)
                    : (lightPomoAccent ? Color(22, 23, 25, 30) : Color(36, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b));
                Color pillBd = ov.pomodoroEditBreak
                    ? Color(165, 16, 185, 129)
                    : (lightPomoAccent ? Color(76, 23, 25, 30) : Color(150, ov.pomodoroColor.r, ov.pomodoroColor.g, ov.pomodoroColor.b));
                Color pillFg = ov.pomodoroEditBreak
                    ? Color(255, 5, 150, 105)
                    : (lightPomoAccent ? Color(255, 23, 25, 30) : accent);
                fillRoundedPill(g, tbRect.x, tbRect.y, tbRect.w, tbRect.h, 6.0f, pillFill, pillBd, 1.0f);
                const wchar_t* targetTxt = ov.pomodoroEditBreak
                    ? kuro_i18n::tr(L"休息", L"Break", L"Отд.")
                    : kuro_i18n::tr(L"专注", L"Focus", L"Фокус");
                SolidBrush targetBr(pillFg);
                g.DrawString(targetTxt, -1, &fontTiny,
                             Gdiplus::RectF(tbRect.x, tbRect.y, tbRect.w, tbRect.h), &fmtCenter, &targetBr);
            }

            // -5 / +5 buttons
            const auto& mBtn = ov.pomodoroMinusBtn;
            const auto& pBtn = ov.pomodoroPlusBtn;
            fillRoundedPill(g, mBtn.x, mBtn.y, mBtn.w, mBtn.h, 6.0f, Color(245, 244, 239, 231), Color(90, 148, 136, 120), 0.9f);
            fillRoundedPill(g, pBtn.x, pBtn.y, pBtn.w, pBtn.h, 6.0f, Color(245, 244, 239, 231), Color(90, 148, 136, 120), 0.9f);
            SolidBrush stepBr(Color(255, 38, 35, 32));
            const wchar_t* minusLbl = (ov.pomodoroMode == "pomodoro") ? L"-5" : L"-5m";
            const wchar_t* plusLbl  = (ov.pomodoroMode == "pomodoro") ? L"+5" : L"+5m";
            g.DrawString(minusLbl, -1, &fontTiny, Gdiplus::RectF(mBtn.x, mBtn.y, mBtn.w, mBtn.h), &fmtCenter, &stepBr);
            g.DrawString(plusLbl, -1, &fontTiny, Gdiplus::RectF(pBtn.x, pBtn.y, pBtn.w, pBtn.h), &fmtCenter, &stepBr);

            // Live minutes value readout between -5 and +5
            float valX = mBtn.x + mBtn.w;
            float valW = std::max(10.0f, pBtn.x - valX);
            std::wstring valStr = std::to_wstring(ov.pomodoroEditMinutes) + L"m";
            SolidBrush valBr(Color(255, 23, 25, 30));
            g.DrawString(valStr.c_str(), -1, &fontSmall, Gdiplus::RectF(valX, mBtn.y, valW, mBtn.h), &fmtCenter, &valBr);

            // Row 2: 4 preset buttons (luminance-aware contrast on active accent fill)
            for (int i = 0; i < 4; ++i) {
                const auto& pr = ov.pomodoroPresetBtns[i];
                bool selected = (ov.pomodoroPresets[i] == ov.pomodoroEditMinutes);
                Color pBg = selected ? accent : Color(242, 245, 240, 230);
                Color pBd = selected
                    ? (lightPomoAccent ? Color(61, 23, 25, 30) : accent)
                    : Color(80, 148, 136, 120);
                Color pFg = selected
                    ? (lightPomoAccent ? Color(255, 23, 25, 30) : Color(255, 255, 255, 255))
                    : Color(255, 48, 44, 40);
                fillRoundedPill(g, pr.x, pr.y, pr.w, pr.h, 6.0f, pBg, pBd, 0.9f);
                std::wstring pl = std::to_wstring(ov.pomodoroPresets[i]) + L"m";
                SolidBrush pBr(pFg);
                g.DrawString(pl.c_str(), -1, &fontTiny, Gdiplus::RectF(pr.x, pr.y, pr.w, pr.h), &fmtCenter, &pBr);
            }
        }
    }

    // 8. App-focus-mood transient pill (semantic category dot + bottom-right non-overlapping stack)
    if (brStack.hasAppFocus) {
        BYTE a = (BYTE)std::round(224.0f * ov.appFocusAlpha);
        const float x = brStack.appFocusBody.x;
        const float y = brStack.appFocusBody.y;
        const float w = brStack.appFocusBody.w;
        const float h = brStack.appFocusBody.h;

        Color dotCol = appCategoryColor(ov.appFocusCategory, a);
        Color bdCol = appCategoryColor(ov.appFocusCategory, (BYTE)std::round(a * 0.58f));
        fillRoundedPill(g, x, y, w, h, 11.0f, Color(a, 23, 25, 30), bdCol, 1.0f);
        SolidBrush dotBr(dotCol);
        g.FillEllipse(&dotBr, x + 8.0f, y + (h - 6.0f) * 0.5f, 6.0f, 6.0f);
        SolidBrush tb(Color(a, 248, 250, 252));
        std::wstring wl = toW(ov.appFocusLabel);
        g.DrawString(wl.c_str(), -1, &fontSmall, Gdiplus::RectF(x + 18.0f, y, w - 24.0f, h), &fmtLeft, &tb);
    }

    g.Restore(st);
}

} // namespace kuro_win_plugin_ui
