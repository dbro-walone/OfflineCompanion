#pragma once
// Native Cairo plugin overlay renderer for Linux (logical 360x320 coordinate space).
// Drawn on top of the cat only when PluginRuntime::overlay().hasAnyOverlay is true.
#include <cairo.h>
#include <algorithm>
#include <cmath>
#include <string>
#include "../../shared/PluginRuntime.hpp"

namespace kuro_linux_plugin_ui {

inline void roundedRectPath(cairo_t* cr, double x, double y, double w, double h, double r) {
    double rad = std::min({ r, w * 0.5, h * 0.5 });
    constexpr double pi = 3.14159265358979323846;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - rad, y + rad, rad, -pi * 0.5, 0.0);
    cairo_arc(cr, x + w - rad, y + h - rad, rad, 0.0, pi * 0.5);
    cairo_arc(cr, x + rad, y + h - rad, rad, pi * 0.5, pi);
    cairo_arc(cr, x + rad, y + rad, rad, pi, pi * 1.5);
    cairo_close_path(cr);
}

inline void drawPill(cairo_t* cr, double x, double y, double w, double h, double r,
                     double fr, double fg, double fb, double fa,
                     double sr, double sg, double sb, double sa, double sw = 1.2) {
    roundedRectPath(cr, x, y, w, h, r);
    if (fa > 0.0) {
        cairo_set_source_rgba(cr, fr, fg, fb, fa);
        if (sa > 0.0 && sw > 0.0) cairo_fill_preserve(cr);
        else cairo_fill(cr);
    }
    if (sa > 0.0 && sw > 0.0) {
        cairo_set_source_rgba(cr, sr, sg, sb, sa);
        cairo_set_line_width(cr, sw);
        cairo_stroke(cr);
    } else if (fa <= 0.0) {
        cairo_new_path(cr);
    }
}

inline void drawTextCentered(cairo_t* cr, const std::string& text, double cx, double cy,
                             double fontSize, double r, double g, double b, double a) {
    if (text.empty()) return;
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, fontSize);
    cairo_text_extents_t ext{};
    cairo_text_extents(cr, text.c_str(), &ext);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, cx - ext.width * 0.5 - ext.x_bearing, cy - ext.height * 0.5 - ext.y_bearing);
    cairo_show_text(cr, text.c_str());
}

inline void drawTextLeft(cairo_t* cr, const std::string& text, double x, double cy,
                         double fontSize, double r, double g, double b, double a) {
    if (text.empty()) return;
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, fontSize);
    cairo_text_extents_t ext{};
    cairo_text_extents(cr, text.c_str(), &ext);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, x, cy - ext.height * 0.5 - ext.y_bearing);
    cairo_show_text(cr, text.c_str());
}

inline void appCategoryRgb(const std::string& cat, double& r, double& g, double& b) {
    if (cat == "code")         { r = 56.0 / 255.0;  g = 189.0 / 255.0; b = 248.0 / 255.0; } // #38BDF8
    else if (cat == "design")  { r = 192.0 / 255.0; g = 132.0 / 255.0; b = 252.0 / 255.0; } // #C084FC
    else if (cat == "music")   { r = 245.0 / 255.0; g = 158.0 / 255.0; b = 11.0 / 255.0;  } // #F59E0B
    else if (cat == "browser") { r = 45.0 / 255.0;  g = 212.0 / 255.0; b = 191.0 / 255.0; } // #2DD4BF
    else                       { r = 148.0 / 255.0; g = 163.0 / 255.0; b = 184.0 / 255.0; } // #94A3B8
}

inline void drawOverlays(cairo_t* cr, const kuro_plugin::OverlaySnapshot& ov) {
    if (!ov.hasAnyOverlay) return;
    constexpr double pi = 3.14159265358979323846;

    cairo_save(cr);
    const auto brStack = kuro_plugin::computeBottomRightStack(ov);

    // 1. Typing combo particles (4 theme geometries: 0=star, 1=ring, 2=petal, 3=spark)
    for (const auto& sp : ov.particles) {
        double lifeT = std::clamp(1.0 - (double)sp.age / std::max(0.05, (double)sp.life), 0.0, 1.0);
        if (lifeT < 0.03) continue;
        double r = sp.size * (0.65 + 0.35 * lifeT);
        double pr = sp.color.r / 255.0, pg = sp.color.g / 255.0, pb = sp.color.b / 255.0;
        double pa = lifeT * 0.92;

        if (sp.shape == 1) {
            // Neon ring: crisp stroked ring with soft core
            double rr = r * 0.95;
            cairo_new_path(cr);
            cairo_arc(cr, sp.x, sp.y, rr, 0.0, pi * 2.0);
            cairo_set_source_rgba(cr, pr, pg, pb, pa * 0.16);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, pr, pg, pb, pa);
            cairo_set_line_width(cr, std::max(1.2, r * 0.32));
            cairo_stroke(cr);
        } else if (sp.shape == 2) {
            // Sakura petal: rotated soft ellipse
            cairo_save(cr);
            cairo_translate(cr, sp.x, sp.y);
            cairo_rotate(cr, sp.rot);
            cairo_scale(cr, r * 1.15, r * 0.56);
            cairo_new_path(cr);
            cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, pi * 2.0);
            cairo_set_source_rgba(cr, pr, pg, pb, pa);
            cairo_fill(cr);
            cairo_new_path(cr);
            cairo_arc(cr, 0.0, -0.2, 0.45, 0.0, pi * 2.0);
            cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, pa * 0.40);
            cairo_fill(cr);
            cairo_restore(cr);
        } else if (sp.shape == 3) {
            // Ember spark: elongated glowing dash aligned with velocity
            double c = std::cos((double)sp.rot), s = std::sin((double)sp.rot);
            double halfLen = r * 1.25;
            double x1 = sp.x - c * halfLen, y1 = sp.y - s * halfLen;
            double x2 = sp.x + c * halfLen, y2 = sp.y + s * halfLen;
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_new_path(cr);
            cairo_move_to(cr, x1, y1);
            cairo_line_to(cr, x2, y2);
            cairo_set_source_rgba(cr, pr, pg, pb, pa * 0.38);
            cairo_set_line_width(cr, std::max(2.6, r * 0.80));
            cairo_stroke_preserve(cr);
            cairo_set_source_rgba(cr, pr, pg, pb, pa);
            cairo_set_line_width(cr, std::max(1.3, r * 0.40));
            cairo_stroke(cr);
        } else {
            // Starlight 4-point star (rotated)
            cairo_save(cr);
            cairo_translate(cr, sp.x, sp.y);
            cairo_rotate(cr, sp.rot);
            cairo_set_source_rgba(cr, pr, pg, pb, pa);
            cairo_new_path(cr);
            cairo_move_to(cr, 0.0, -r);
            cairo_line_to(cr, r * 0.28, -r * 0.28);
            cairo_line_to(cr, r, 0.0);
            cairo_line_to(cr, r * 0.28, r * 0.28);
            cairo_line_to(cr, 0.0, r);
            cairo_line_to(cr, -r * 0.28, r * 0.28);
            cairo_line_to(cr, -r, 0.0);
            cairo_line_to(cr, -r * 0.28, -r * 0.28);
            cairo_close_path(cr);
            cairo_fill(cr);
            cairo_restore(cr);
        }
    }

    // 2. Skin-swap theater velvet espresso curtain + gold trim & centered top bubble
    if (ov.showTheaterBubble && ov.theaterAlpha > 0.02f) {
        if (ov.theaterCurtainProgress > 0.02f) {
            double cw = 180.0 * ov.theaterCurtainProgress;
            double ca = 0.88 * ov.theaterCurtainProgress;
            // Warm dark espresso velvet (#2B1F19)
            cairo_set_source_rgba(cr, 43.0 / 255.0, 31.0 / 255.0, 25.0 / 255.0, ca);
            cairo_rectangle(cr, 0.0, 0.0, cw, 320.0);
            cairo_rectangle(cr, 360.0 - cw, 0.0, cw, 320.0);
            cairo_fill(cr);
            if (cw > 10.0) {
                // Subtle warm velvet fold (#4A2B1D)
                double foldW = std::min(16.0, cw * 0.26);
                cairo_set_source_rgba(cr, 74.0 / 255.0, 43.0 / 255.0, 29.0 / 255.0, ca * 0.72);
                cairo_rectangle(cr, cw - foldW - 2.0, 0.0, foldW, 320.0);
                cairo_rectangle(cr, 360.0 - cw + 2.0, 0.0, foldW, 320.0);
                cairo_fill(cr);
            }
            // Crisp 2px warm gold inner trim (#F59E0B)
            double trimW = std::min(2.0, cw);
            cairo_set_source_rgba(cr, 245.0 / 255.0, 158.0 / 255.0, 11.0 / 255.0, 0.94 * ov.theaterCurtainProgress);
            cairo_rectangle(cr, cw - trimW, 0.0, trimW, 320.0);
            cairo_rectangle(cr, 360.0 - cw, 0.0, trimW, 320.0);
            cairo_fill(cr);
        }
        double a = 0.95 * ov.theaterAlpha;
        double bw = 186.0, bh = 26.0, bx = (360.0 - bw) * 0.5, by = 12.0;
        if (ov.theaterTheme == "dark") {
            drawPill(cr, bx, by, bw, bh, 13.0, 0.09, 0.10, 0.13, a, 0.96, 0.62, 0.04, a, 1.4);
            drawTextCentered(cr, ov.theaterText, bx + bw * 0.5, by + bh * 0.5, 10.5, 0.97, 0.98, 0.99, a);
        } else if (ov.theaterTheme == "candy") {
            drawPill(cr, bx, by, bw, bh, 13.0, 1.0, 0.95, 0.96, a, 0.96, 0.45, 0.71, a, 1.4);
            drawTextCentered(cr, ov.theaterText, bx + bw * 0.5, by + bh * 0.5, 10.5, 0.23, 0.09, 0.16, a);
        } else {
            drawPill(cr, bx, by, bw, bh, 13.0, 1.0, 0.98, 0.93, a, 0.85, 0.47, 0.02, a, 1.4);
            drawTextCentered(cr, ov.theaterText, bx + bw * 0.5, by + bh * 0.5, 10.5, 0.14, 0.10, 0.08, a);
        }
    }

    // 3. Hover-transparent low-profile translucent pill (bottom-right stack, non-overlapping)
    if (brStack.hasHover) {
        const double x = brStack.hoverBody.x;
        const double y = brStack.hoverBody.y;
        const double w = brStack.hoverBody.w;
        const double h = brStack.hoverBody.h;
        drawPill(cr, x, y, w, h, 9.0, 0.09, 0.10, 0.12, 0.68, 0.99, 0.90, 0.54, 0.38, 1.0);
        drawTextCentered(cr, std::to_string(ov.hoverOpacityPct) + "%", x + w * 0.5, y + h * 0.5, 8.2, 0.99, 0.90, 0.54, 0.92);
    }

    // 4. Privacy shield badge (solid active shield + luminance-aware contrast + ripple halo; warm paper when idle)
    if (ov.showPrivacyBadge) {
        double w = 98.0, h = 22.0;
        double x = (ov.privacyPosition == "top-left")  ? 10.0
                 : (ov.privacyPosition == "top-right") ? (360.0 - w - 10.0)
                 : (360.0 - w) * 0.5;
        double y = (ov.privacyPosition == "bottom-center") ? (320.0 - h - 10.0) : 10.0;
        double crR = ov.privacyColor.r / 255.0, crG = ov.privacyColor.g / 255.0, crB = ov.privacyColor.b / 255.0;
        if (ov.privacyActive) {
            const bool lightBg = kuro_plugin::isLightColor(ov.privacyColor);
            if (ov.privacyRipple) {
                drawPill(cr, x - 5.0, y - 5.0, w + 10.0, h + 10.0, 15.0, crR, crG, crB, 0.10, 0, 0, 0, 0, 0);
                drawPill(cr, x - 2.5, y - 2.5, w + 5.0, h + 5.0, 13.0, crR, crG, crB, 0.21, 0, 0, 0, 0, 0);
            }
            const double inkR = lightBg ? (23.0 / 255.0) : 1.0;
            const double inkG = lightBg ? (25.0 / 255.0) : 1.0;
            const double inkB = lightBg ? (30.0 / 255.0) : 1.0;
            const double bdA  = lightBg ? 0.24 : 0.28;
            drawPill(cr, x, y, w, h, 11.0, crR, crG, crB, 0.94, inkR, inkG, inkB, bdA, 1.1);
            cairo_set_source_rgba(cr, inkR, inkG, inkB, 0.96);
            cairo_arc(cr, x + 11.5, y + h * 0.5, 3.5, 0.0, pi * 2.0);
            cairo_fill(cr);
            const char* label = kuro_i18n::tr("隐私保护中", "PRIVACY ON", "ЗАЩИТА");
            drawTextLeft(cr, label, x + 19.0, y + h * 0.5, 8.5, inkR, inkG, inkB, 1.0);
        } else {
            drawPill(cr, x, y, w, h, 11.0, 1.0, 0.99, 0.97, 0.78, crR, crG, crB, 0.76, 1.1);
            cairo_set_source_rgba(cr, crR, crG, crB, 0.80);
            cairo_arc(cr, x + 11.5, y + h * 0.5, 3.5, 0.0, pi * 2.0);
            cairo_fill(cr);
            const char* label = kuro_i18n::tr("隐私守护待命", "SHIELD IDLE", "ОЖИДАНИЕ");
            drawTextLeft(cr, label, x + 19.0, y + h * 0.5, 8.5, 0.19, 0.20, 0.24, 0.82);
        }
    }

    // 5. CapsLock badge (3 distinct styles: keycap / minimal / neon; bottom-right participates in stack)
    if (ov.showCapsBadge) {
        double s = std::clamp((double)ov.capsScale, 0.8, 1.5);
        double w = 68.0 * s, h = 22.0 * s;
        double x = 10.0, y = 320.0 - h - 10.0;
        if (brStack.hasCaps) {
            x = brStack.capsBody.x;
            y = brStack.capsBody.y;
            w = brStack.capsBody.w;
            h = brStack.capsBody.h;
        } else {
            double extraBottom = (ov.capsStyle == "neon") ? (2.5 * s + 1.0)
                               : (ov.capsStyle != "minimal") ? (3.0 * s + 1.0) : 1.5;
            double extraSide = (ov.capsStyle == "neon") ? (2.5 * s + 1.0) : 1.5;
            x = (ov.capsPosition == "top-right") ? (360.0 - w - 10.0 - extraSide) : (10.0 + extraSide);
            y = (ov.capsPosition == "top-left" || ov.capsPosition == "top-right")
                ? (10.0 + extraSide)
                : (320.0 - h - 10.0 - extraBottom);
        }
        double crR = ov.capsColor.r / 255.0, crG = ov.capsColor.g / 255.0, crB = ov.capsColor.b / 255.0;

        if (ov.capsStyle == "minimal") {
            if (ov.capsActive) {
                drawPill(cr, x, y, w, h, h * 0.5, 1.0, 0.98, 0.96, 0.92, crR, crG, crB, 0.86, 1.3);
                cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
                cairo_arc(cr, x + 10.5 * s, y + h * 0.5, 2.6 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "CAPS", x + 15.0 * s + (w - 18.0 * s) * 0.5, y + h * 0.5, 8.8 * s, 0.09, 0.10, 0.12, 1.0);
            } else {
                drawPill(cr, x, y, w, h, h * 0.5, 0.11, 0.12, 0.14, 0.63, 0.58, 0.64, 0.72, 0.40, 1.0);
                cairo_set_source_rgba(cr, 0.58, 0.64, 0.72, 0.50);
                cairo_arc(cr, x + 10.5 * s, y + h * 0.5, 2.6 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "caps", x + 15.0 * s + (w - 18.0 * s) * 0.5, y + h * 0.5, 8.8 * s, 0.80, 0.84, 0.88, 0.78);
            }
        } else if (ov.capsStyle == "neon") {
            double rad = 7.0 * s;
            if (ov.capsActive) {
                drawPill(cr, x - 2.5 * s, y - 2.5 * s, w + 5.0 * s, h + 5.0 * s, rad + 2.0 * s,
                         crR, crG, crB, 0.25, 0, 0, 0, 0, 0);
                drawPill(cr, x, y, w, h, rad, 0.06, 0.07, 0.10, 0.91, crR, crG, crB, 1.0, 1.6);
                double lcx = x + 10.5 * s, lcy = y + h * 0.5;
                cairo_set_source_rgba(cr, crR, crG, crB, 0.34);
                cairo_arc(cr, lcx, lcy, 5.2 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
                cairo_arc(cr, lcx, lcy, 2.8 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "CAPS", x + 16.0 * s + (w - 19.0 * s) * 0.5, y + h * 0.5, 8.8 * s, crR, crG, crB, 1.0);
            } else {
                drawPill(cr, x, y, w, h, rad, 0.07, 0.08, 0.11, 0.75, 0.58, 0.64, 0.72, 0.38, 1.0);
                cairo_set_source_rgba(cr, 0.58, 0.64, 0.72, 0.45);
                cairo_arc(cr, x + 10.5 * s, y + h * 0.5, 2.8 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "caps", x + 16.0 * s + (w - 19.0 * s) * 0.5, y + h * 0.5, 8.8 * s, 0.73, 0.78, 0.84, 0.74);
            }
        } else {
            // 3D mechanical keycap (2px bottom bevel lip, pressed down 1.5px when active)
            double lip = 2.0 * s;
            double pressY = ov.capsActive ? 1.5 * s : 0.0;
            double rad = 6.0 * s;
            if (ov.capsActive) {
                drawPill(cr, x, y + lip, w, h, rad, crR * 0.72, crG * 0.72, crB * 0.72, 0.96, 0, 0, 0, 0, 0);
                double topY = y + pressY;
                drawPill(cr, x, topY, w, h, rad, 1.0, 0.97, 0.93, 0.97, crR, crG, crB, 0.96, 1.4);
                cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
                cairo_arc(cr, x + 10.3 * s, topY + h * 0.5, 2.8 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "CAPS", x + 15.0 * s + (w - 18.0 * s) * 0.5, topY + h * 0.5, 8.8 * s, 0.09, 0.10, 0.12, 1.0);
            } else {
                drawPill(cr, x, y + lip, w, h, rad, 0.07, 0.07, 0.09, 0.82, 0, 0, 0, 0, 0);
                drawPill(cr, x, y, w, h, rad, 0.14, 0.15, 0.18, 0.88, 0.36, 0.39, 0.45, 0.52, 1.0);
                cairo_set_source_rgba(cr, 0.58, 0.64, 0.72, 0.48);
                cairo_arc(cr, x + 10.3 * s, y + h * 0.5, 2.8 * s, 0.0, pi * 2.0);
                cairo_fill(cr);
                drawTextCentered(cr, "caps", x + 15.0 * s + (w - 18.0 * s) * 0.5, y + h * 0.5, 8.8 * s, 0.84, 0.87, 0.92, 0.85);
            }
        }
    }

    // 6. Typing combo pill (milestone border & glow accents at >= 30 and >= 50)
    if (ov.showComboPill) {
        double w = 96.0, h = 24.0, x = 10.0, y = 10.0;
        if (ov.showPomodoro && ov.pomodoroPosition == "top-left") {
            double bottomLimit = (double)(ov.pomodoroBounds.y + ov.pomodoroBounds.h);
            if (ov.pomodoroDrawerOpen && ov.pomodoroDrawerBounds.w > 0.0f) {
                bottomLimit = std::max(bottomLimit, (double)(ov.pomodoroDrawerBounds.y + ov.pomodoroDrawerBounds.h));
            }
            if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f) {
                bottomLimit = std::max(bottomLimit, (double)(ov.pomodoroAlertBounds.y + ov.pomodoroAlertBounds.h));
            }
            y = bottomLimit + 6.0;
        }
        double br = 0.98, bg = 0.75, bb = 0.14, ba = 0.75, bw = 1.2;
        double tr = 0.99, tg = 0.88, tb = 0.28;
        if (ov.comboCount >= 50) {
            drawPill(cr, x - 3.0, y - 3.0, w + 6.0, h + 6.0, 13.0, 0.96, 0.25, 0.37, 0.28, 0, 0, 0, 0, 0);
            br = 0.96; bg = 0.25; bb = 0.37; ba = 0.96; bw = 1.7;
            tr = 1.0; tg = 0.94; tb = 0.54;
        } else if (ov.comboCount >= 30) {
            drawPill(cr, x - 2.0, y - 2.0, w + 4.0, h + 4.0, 12.0, 0.98, 0.45, 0.09, 0.20, 0, 0, 0, 0, 0);
            br = 0.98; bg = 0.57; bb = 0.24; ba = 0.92; bw = 1.5;
        }
        drawPill(cr, x, y, w, h, 10.0, 0.09, 0.10, 0.12, 0.88, br, bg, bb, ba, bw);
        std::string text;
        if (ov.showComboNumber && ov.comboCount > 0) text += std::to_string(ov.comboCount) + "x";
        if (ov.showKpm && ov.kpm > 0) {
            if (!text.empty()) text += " \xC2\xB7 ";
            text += std::to_string(ov.kpm) + " KPM";
        }
        drawTextCentered(cr, text, x + w * 0.5, y + h * 0.5, 9.0, tr, tg, tb, 1.0);
    }

    // 7. Pomodoro interactive floating widget + inline time-adjust drawer + PhaseAlert bar
    if (ov.showPomodoro) {
        const auto& b = ov.pomodoroBounds;
        double pulse = ov.pomodoroPulse * 1.4;
        double crR = ov.pomodoroColor.r / 255.0, crG = ov.pomodoroColor.g / 255.0, crB = ov.pomodoroColor.b / 255.0;
        if (ov.pomodoroAlertActive) {
            double ap = std::clamp((double)ov.pomodoroAlertPhase, 0.0, 1.0);
            drawPill(cr, b.x - 2.6, b.y - 2.6, b.w + 5.2, b.h + 5.2, 12.2,
                     crR, crG, crB, 0.10 + 0.17 * ap, 0, 0, 0, 0, 0);
        }
        double borderA = ov.pomodoroAlertActive
            ? (0.68 + 0.30 * std::clamp((double)ov.pomodoroAlertPhase, 0.0, 1.0))
            : 0.60;
        drawPill(cr, b.x - pulse * 0.5, b.y - pulse * 0.5, b.w + pulse, b.h + pulse, 10.0,
                 1.0, 0.99, 0.97, 0.96, crR, crG, crB, borderA, ov.pomodoroAlertActive ? 1.6 : 1.3);

        // Left mode progress ring (clickable to cycle mode)
        double rr = ov.pomodoroCompact ? 8.8 : 11.2;
        double rx = b.x + 15.5, ry = b.y + b.h * 0.5;
        cairo_set_line_width(cr, 2.4);
        cairo_set_source_rgba(cr, 0.09, 0.10, 0.12, 0.16);
        cairo_new_path(cr);
        cairo_arc(cr, rx, ry, rr, 0.0, pi * 2.0);
        cairo_stroke(cr);
        cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        double sweep = std::clamp((double)ov.pomodoroProgress, 0.02, 1.0) * pi * 2.0;
        cairo_new_path(cr);
        cairo_arc(cr, rx, ry, rr, -pi * 0.5, -pi * 0.5 + sweep);
        cairo_stroke(cr);

        // Crisp geometric mode mark inside ring
        if (ov.pomodoroMode == "stopwatch") {
            cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
            cairo_set_line_width(cr, 1.4);
            cairo_new_path(cr);
            cairo_move_to(cr, rx, ry);
            cairo_line_to(cr, rx, ry - rr * 0.48);
            cairo_move_to(cr, rx, ry);
            cairo_line_to(cr, rx + rr * 0.36, ry);
            cairo_stroke(cr);
        } else if (ov.pomodoroMode == "countdown") {
            cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
            cairo_new_path(cr);
            cairo_move_to(cr, rx - 3.2, ry - 3.2);
            cairo_line_to(cr, rx + 3.2, ry - 3.2);
            cairo_line_to(cr, rx, ry + 0.6);
            cairo_close_path(cr);
            cairo_fill(cr);
            cairo_new_path(cr);
            cairo_move_to(cr, rx - 3.0, ry + 3.4);
            cairo_line_to(cr, rx + 3.0, ry + 3.4);
            cairo_line_to(cr, rx, ry - 0.2);
            cairo_close_path(cr);
            cairo_fill(cr);
        } else {
            cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
            cairo_new_path(cr);
            cairo_arc(cr, rx, ry + 0.6, 2.8, 0.0, pi * 2.0);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 34.0 / 255.0, 197.0 / 255.0, 94.0 / 255.0, 0.92);
            cairo_set_line_width(cr, 1.3);
            cairo_new_path(cr);
            cairo_move_to(cr, rx, ry - 2.4);
            cairo_line_to(cr, rx + 2.2, ry - 4.2);
            cairo_stroke(cr);
        }

        // Time text (clickable to open/close inline drawer when mode != stopwatch)
        drawTextLeft(cr, ov.pomodoroTimeText, b.x + 30.0, b.y + b.h * 0.32,
                     ov.pomodoroCompact ? 10.5 : 12.5, 0.09, 0.10, 0.12, 1.0);

        // Subtle dashed underline beneath time text when adjustable
        const bool lightPomoAccent = kuro_plugin::isLightColor(ov.pomodoroColor);
        if (ov.pomodoroMode != "stopwatch") {
            double ulY = b.y + (ov.pomodoroCompact ? 18.0 : 23.0);
            double ulX1 = b.x + 30.0;
            double ulX2 = std::min((double)(b.x + b.w - 24.0), ulX1 + (ov.pomodoroCompact ? 32.0 : 40.0));
            double dashes[2] = { 2.6, 2.2 };
            cairo_set_dash(cr, dashes, 2, 0.0);
            cairo_set_line_width(cr, 1.1);
            if (lightPomoAccent) {
                cairo_set_source_rgba(cr, 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, ov.pomodoroDrawerOpen ? 0.75 : 0.47);
            } else {
                cairo_set_source_rgba(cr, crR, crG, crB, ov.pomodoroDrawerOpen ? 0.88 : 0.52);
            }
            cairo_new_path(cr);
            cairo_move_to(cr, ulX1, ulY);
            cairo_line_to(cr, ulX2, ulY);
            cairo_stroke(cr);
            cairo_set_dash(cr, nullptr, 0, 0.0);
        }

        // Phase + play/pause label
        std::string phaseLabel = ov.pomodoroPhaseText + (ov.pomodoroRunning ? " ||" : " >");
        if (lightPomoAccent) {
            drawTextLeft(cr, phaseLabel, b.x + 30.0, b.y + b.h * 0.74, 8.2, 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 1.0);
        } else {
            drawTextLeft(cr, phaseLabel, b.x + 30.0, b.y + b.h * 0.74, 8.2, crR, crG, crB, 1.0);
        }

        // Vector circular reset icon on right side
        double rcx = ov.pomodoroResetBtn.x + ov.pomodoroResetBtn.w * 0.5;
        double rcy = ov.pomodoroResetBtn.y + ov.pomodoroResetBtn.h * 0.5;
        cairo_set_source_rgba(cr, 0.39, 0.45, 0.55, 0.88);
        cairo_set_line_width(cr, 1.35);
        cairo_new_path(cr);
        cairo_arc(cr, rcx, rcy, 4.2, -0.4, 4.4);
        cairo_stroke(cr);
        cairo_new_path(cr);
        cairo_move_to(cr, rcx - 3.6, rcy - 3.6);
        cairo_line_to(cr, rcx - 1.0, rcy - 4.2);
        cairo_line_to(cr, rcx - 2.0, rcy - 1.6);
        cairo_stroke(cr);

        // PhaseAlert notification bar (glow border + status message + primary action + dismiss)
        if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f) {
            const auto& ab = ov.pomodoroAlertBounds;
            const double ap = std::clamp((double)ov.pomodoroAlertPhase, 0.0, 1.0);
            drawPill(cr, ab.x - 2.2, ab.y - 2.2, ab.w + 4.4, ab.h + 4.4, 11.5,
                     crR, crG, crB, 0.09 + 0.16 * ap, 0, 0, 0, 0, 0);
            drawPill(cr, ab.x, ab.y + 1.8, ab.w, ab.h, 10.0, 0.09, 0.10, 0.12, 0.11, 0, 0, 0, 0, 0);
            if (lightPomoAccent) {
                drawPill(cr, ab.x, ab.y, ab.w, ab.h, 10.0, 1.0, 0.99, 0.97, 0.97,
                         23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.38 + 0.24 * ap, 1.4);
            } else {
                drawPill(cr, ab.x, ab.y, ab.w, ab.h, 10.0, 1.0, 0.99, 0.97, 0.97,
                         crR, crG, crB, 0.65 + 0.33 * ap, 1.4);
            }

            // Indicator dot + clipped single-line alert message
            cairo_set_source_rgba(cr, crR, crG, crB, 1.0);
            cairo_new_path(cr);
            cairo_arc(cr, ab.x + 10.8, ab.y + 11.8, 2.8, 0.0, pi * 2.0);
            cairo_fill(cr);

            cairo_save(cr);
            cairo_rectangle(cr, ab.x + 17.0, ab.y + 3.0, ab.w - 39.0, 17.5);
            cairo_clip(cr);
            drawTextLeft(cr, ov.pomodoroAlertText, ab.x + 17.0, ab.y + 11.8, 8.5, 0.09, 0.10, 0.12, 1.0);
            cairo_restore(cr);

            // Dismiss (×) icon at top-right
            const auto& db = ov.pomodoroAlertDismissBtn;
            double dcx = db.x + db.w * 0.5, dcy = db.y + db.h * 0.5;
            cairo_set_source_rgba(cr, 0.39, 0.45, 0.55, 0.88);
            cairo_set_line_width(cr, 1.35);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_new_path(cr);
            cairo_move_to(cr, dcx - 3.0, dcy - 3.0);
            cairo_line_to(cr, dcx + 3.0, dcy + 3.0);
            cairo_move_to(cr, dcx + 3.0, dcy - 3.0);
            cairo_line_to(cr, dcx - 3.0, dcy + 3.0);
            cairo_stroke(cr);

            // Primary action pill button
            const auto& pb = ov.pomodoroAlertPrimaryBtn;
            if (lightPomoAccent) {
                drawPill(cr, pb.x, pb.y, pb.w, pb.h, 6.0, crR, crG, crB, 1.0,
                         23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.28, 0.9);
                drawTextCentered(cr, ov.pomodoroAlertActionText, pb.x + pb.w * 0.5, pb.y + pb.h * 0.5,
                                 8.2, 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 1.0);
            } else {
                drawPill(cr, pb.x, pb.y, pb.w, pb.h, 6.0, crR, crG, crB, 1.0, crR, crG, crB, 1.0, 0.9);
                drawTextCentered(cr, ov.pomodoroAlertActionText, pb.x + pb.w * 0.5, pb.y + pb.h * 0.5,
                                 8.2, 1.0, 1.0, 1.0, 1.0);
            }
        }

        // Inline Time Adjustment Drawer
        if (ov.pomodoroDrawerOpen && ov.pomodoroMode != "stopwatch") {
            const auto& d = ov.pomodoroDrawerBounds;
            // Subtle warm shadow + frosted paper panel
            drawPill(cr, d.x, d.y + 2.0, d.w, d.h, 10.0, 0.09, 0.10, 0.12, 0.11, 0, 0, 0, 0, 0);
            if (lightPomoAccent) {
                drawPill(cr, d.x, d.y, d.w, d.h, 10.0, 1.0, 0.99, 0.97, 0.96, 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.32, 1.2);
            } else {
                drawPill(cr, d.x, d.y, d.w, d.h, 10.0, 1.0, 0.99, 0.97, 0.96, crR, crG, crB, 0.50, 1.2);
            }

            // Row 1: optional Focus/Break target toggle + (-5) [XXm] (+5)
            if (ov.pomodoroMode == "pomodoro" && ov.pomodoroTargetToggleBtn.w > 0.0f) {
                const auto& tbRect = ov.pomodoroTargetToggleBtn;
                if (ov.pomodoroEditBreak) {
                    drawPill(cr, tbRect.x, tbRect.y, tbRect.w, tbRect.h, 6.0,
                             16.0 / 255.0, 185.0 / 255.0, 129.0 / 255.0, 0.16,
                             16.0 / 255.0, 185.0 / 255.0, 129.0 / 255.0, 0.64, 1.0);
                    const char* targetTxt = kuro_i18n::tr("休息", "Break", "Отд.");
                    drawTextCentered(cr, targetTxt, tbRect.x + tbRect.w * 0.5, tbRect.y + tbRect.h * 0.5,
                                     8.0, 5.0 / 255.0, 150.0 / 255.0, 105.0 / 255.0, 1.0);
                } else if (lightPomoAccent) {
                    drawPill(cr, tbRect.x, tbRect.y, tbRect.w, tbRect.h, 6.0,
                             23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.09,
                             23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.30, 1.0);
                    const char* targetTxt = kuro_i18n::tr("专注", "Focus", "Фокус");
                    drawTextCentered(cr, targetTxt, tbRect.x + tbRect.w * 0.5, tbRect.y + tbRect.h * 0.5,
                                     8.0, 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 1.0);
                } else {
                    drawPill(cr, tbRect.x, tbRect.y, tbRect.w, tbRect.h, 6.0,
                             crR, crG, crB, 0.14, crR, crG, crB, 0.58, 1.0);
                    const char* targetTxt = kuro_i18n::tr("专注", "Focus", "Фокус");
                    drawTextCentered(cr, targetTxt, tbRect.x + tbRect.w * 0.5, tbRect.y + tbRect.h * 0.5,
                                     8.0, crR, crG, crB, 1.0);
                }
            }

            // -5 / +5 stepper buttons
            const auto& mBtn = ov.pomodoroMinusBtn;
            const auto& pBtn = ov.pomodoroPlusBtn;
            drawPill(cr, mBtn.x, mBtn.y, mBtn.w, mBtn.h, 6.0, 0.96, 0.94, 0.91, 0.96, 0.58, 0.53, 0.47, 0.35, 0.9);
            drawPill(cr, pBtn.x, pBtn.y, pBtn.w, pBtn.h, 6.0, 0.96, 0.94, 0.91, 0.96, 0.58, 0.53, 0.47, 0.35, 0.9);
            const char* minusLbl = (ov.pomodoroMode == "pomodoro") ? "-5" : "-5m";
            const char* plusLbl  = (ov.pomodoroMode == "pomodoro") ? "+5" : "+5m";
            drawTextCentered(cr, minusLbl, mBtn.x + mBtn.w * 0.5, mBtn.y + mBtn.h * 0.5, 8.2, 0.15, 0.14, 0.13, 1.0);
            drawTextCentered(cr, plusLbl,  pBtn.x + pBtn.w * 0.5, pBtn.y + pBtn.h * 0.5, 8.2, 0.15, 0.14, 0.13, 1.0);

            // Center minutes readout
            double valCx = (mBtn.x + mBtn.w + pBtn.x) * 0.5;
            std::string valStr = std::to_string(ov.pomodoroEditMinutes) + "m";
            drawTextCentered(cr, valStr, valCx, mBtn.y + mBtn.h * 0.5, 8.8, 0.09, 0.10, 0.12, 1.0);

            // Row 2: 4 preset buttons (luminance-aware contrast on active accent fill)
            for (int i = 0; i < 4; ++i) {
                const auto& pr = ov.pomodoroPresetBtns[i];
                bool selected = (ov.pomodoroPresets[i] == ov.pomodoroEditMinutes);
                std::string pl = std::to_string(ov.pomodoroPresets[i]) + "m";
                if (selected) {
                    if (lightPomoAccent) {
                        drawPill(cr, pr.x, pr.y, pr.w, pr.h, 6.0, crR, crG, crB, 1.0,
                                 23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 0.24, 0.9);
                        drawTextCentered(cr, pl, pr.x + pr.w * 0.5, pr.y + pr.h * 0.5, 8.0,
                                         23.0 / 255.0, 25.0 / 255.0, 30.0 / 255.0, 1.0);
                    } else {
                        drawPill(cr, pr.x, pr.y, pr.w, pr.h, 6.0, crR, crG, crB, 1.0, crR, crG, crB, 1.0, 0.9);
                        drawTextCentered(cr, pl, pr.x + pr.w * 0.5, pr.y + pr.h * 0.5, 8.0, 1.0, 1.0, 1.0, 1.0);
                    }
                } else {
                    drawPill(cr, pr.x, pr.y, pr.w, pr.h, 6.0, 0.96, 0.94, 0.90, 0.95, 0.58, 0.53, 0.47, 0.31, 0.9);
                    drawTextCentered(cr, pl, pr.x + pr.w * 0.5, pr.y + pr.h * 0.5, 8.0, 0.19, 0.17, 0.16, 1.0);
                }
            }
        }
    }

    // 8. App-focus-mood transient pill (semantic category dot + bottom-right non-overlapping stack)
    if (brStack.hasAppFocus) {
        double a = 0.88 * ov.appFocusAlpha;
        const double x = brStack.appFocusBody.x;
        const double y = brStack.appFocusBody.y;
        const double w = brStack.appFocusBody.w;
        const double h = brStack.appFocusBody.h;

        double dr = 0.58, dg = 0.64, db = 0.72;
        appCategoryRgb(ov.appFocusCategory, dr, dg, db);
        drawPill(cr, x, y, w, h, 11.0, 0.09, 0.10, 0.12, a, dr, dg, db, a * 0.58, 1.0);
        cairo_set_source_rgba(cr, dr, dg, db, a);
        cairo_new_path(cr);
        cairo_arc(cr, x + 11.0, y + h * 0.5, 3.0, 0.0, pi * 2.0);
        cairo_fill(cr);

        cairo_save(cr);
        cairo_rectangle(cr, x + 18.0, y, w - 24.0, h);
        cairo_clip(cr);
        drawTextLeft(cr, ov.appFocusLabel, x + 18.0, y + h * 0.5, 8.5, 0.97, 0.98, 0.99, a);
        cairo_restore(cr);
    }

    cairo_restore(cr);
}

} // namespace kuro_linux_plugin_ui
