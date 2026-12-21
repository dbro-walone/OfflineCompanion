// KuroCat lightweight native plugin runtime engine for Windows & Linux (zero external deps).
// Executes official `.kuroplugin` v1 plugins natively via declared permissions + user config,
// outputting controlled cat visual state and logical 360x320 overlay primitives for GDI+ / Cairo.
// When no plugins are enabled, tick() and event hooks are near-zero-cost no-ops.
#pragma once
#include "PluginLibrary.hpp"
#include <cmath>
#include <deque>
#include <random>

namespace kuro_plugin {

enum class PrivacyStyle : int { Off = 0, Paws = 1, Peek = 2, ClosedEyes = 3 };
enum class Mood : int { Normal = 0, Focused = 1, Happy = 2, Excited = 3 };
enum class PomoStatus : int { Idle = 0, Running = 1, Paused = 2, Completed = 3, PhaseAlert = 4 };

struct StateSyncEvent {
    std::string pluginId;
    uint64_t revision = 0;
    bool configChanged = false;
    std::string source;
    ConfigMap config;
};

struct ColorRGB {
    uint8_t r = 180, g = 83, b = 9;
};

inline float srgbChannelToLinear(uint8_t ch) {
    float v = (float)ch / 255.0f;
    return (v <= 0.04045f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

inline float relativeLuminance(const ColorRGB& c) {
    return 0.2126f * srgbChannelToLinear(c.r)
         + 0.7152f * srgbChannelToLinear(c.g)
         + 0.0722f * srgbChannelToLinear(c.b);
}

inline bool isLightColor(const ColorRGB& c) {
    return relativeLuminance(c) > 0.45f;
}

inline ColorRGB parseHexColorRGB(const std::string& hex, ColorRGB fallback = {180, 83, 9}) {
    std::string norm;
    if (!PluginSpec::normalizeHexColor(hex, norm) || norm.size() != 7) return fallback;
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return 0;
    };
    return {
        (uint8_t)((hexVal(norm[1]) << 4) | hexVal(norm[2])),
        (uint8_t)((hexVal(norm[3]) << 4) | hexVal(norm[4])),
        (uint8_t)((hexVal(norm[5]) << 4) | hexVal(norm[6]))
    };
}

struct VisualState {
    bool active = false;
    float opacity = 1.0f;
    bool privacyCover = false;
    PrivacyStyle privacyStyle = PrivacyStyle::Off;
    float earFold = 0.0f;
    Mood mood = Mood::Normal;
    bool bounceTriggered = false;
};

struct SparkParticle {
    float x = 0, y = 0, vx = 0, vy = 0, size = 4.0f, age = 0, life = 0.7f;
    ColorRGB color{245, 158, 11};
    uint8_t shape = 0; // 0=star, 1=ring, 2=petal, 3=spark
    float rot = 0.0f;
    float vrot = 0.0f;
};

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const {
        return w > 0 && h > 0 && px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct OverlaySnapshot {
    bool hasAnyOverlay = false;

    // 1. hover-transparent indicator pill
    bool showHoverPill = false;
    int hoverOpacityPct = 100;

    // 2. paw-cover-privacy badge
    bool showPrivacyBadge = false;
    bool privacyActive = false;
    bool privacyRipple = false;
    std::string privacyPosition = "top-center";
    ColorRGB privacyColor{30, 86, 49};

    // 3. caps-lock-indicator badge
    bool showCapsBadge = false;
    bool capsActive = false;
    std::string capsStyle = "keycap";
    std::string capsPosition = "bottom-left";
    ColorRGB capsColor{217, 119, 6};
    float capsScale = 1.0f;

    // 4. pomodoro-timer compact interactive widget (logical 360x320 space)
    bool showPomodoro = false;
    bool pomodoroRunning = false;
    bool pomodoroBreak = false;
    bool pomodoroCompleted = false;
    bool pomodoroCompact = false;
    float pomodoroProgress = 0.0f; // 0..1
    float pomodoroPulse = 0.0f;    // 0..1 typing beat pulse
    std::string pomodoroTimeText;  // "25:00"
    std::string pomodoroPhaseText; // "专注" / "FOCUS" / "休息"
    std::string pomodoroPosition = "top-right";
    std::string pomodoroMode = "pomodoro"; // "pomodoro" | "countdown" | "stopwatch"
    ColorRGB pomodoroColor{180, 83, 9};
    RectF pomodoroBounds;
    RectF pomodoroToggleBtn;
    RectF pomodoroResetBtn;
    RectF pomodoroTimeBtn;
    RectF pomodoroModeBtn;
    bool pomodoroDrawerOpen = false;
    bool pomodoroEditBreak = false;
    int pomodoroEditMinutes = 25;
    RectF pomodoroDrawerBounds;
    RectF pomodoroTargetToggleBtn;
    RectF pomodoroMinusBtn;
    RectF pomodoroPlusBtn;
    RectF pomodoroPresetBtns[4];
    int pomodoroPresets[4] = {15, 25, 45, 60};
    // Pomodoro PhaseAlert read-only snapshot fields
    bool pomodoroAlertActive = false;
    float pomodoroAlertPhase = 0.0f; // 0..1 breathing pulse (3 cycles -> steady 1.0f highlight)
    std::string pomodoroAlertText;   // e.g. "专注完成 · 休息一下" / "休息结束 · 开始专注" / "倒计时完成"
    std::string pomodoroAlertActionText;
    RectF pomodoroAlertBounds;
    RectF pomodoroAlertPrimaryBtn;
    RectF pomodoroAlertDismissBtn;

    // 5. typing-combo-fx
    bool showComboPill = false;
    int comboCount = 0;
    int kpm = 0;
    bool showComboNumber = true;
    bool showKpm = true;
    std::string comboTheme = "starlight";
    std::vector<SparkParticle> particles;

    // 6. skin-swap-theater
    bool showTheaterBubble = false;
    float theaterAlpha = 0.0f;
    float theaterCurtainProgress = 0.0f; // 0..1 when transitionStyle == curtain
    std::string theaterText;
    std::string theaterTheme = "warm";

    // 7. app-focus-mood pill
    bool showAppFocusPill = false;
    float appFocusAlpha = 0.0f;
    std::string appFocusLabel;
    std::string appFocusCategory = "other";
};

struct BottomRightStackLayout {
    bool hasPomodoro = false;
    RectF pomodoroVisual;
    bool hasCaps = false;
    RectF capsBody;
    RectF capsVisual;
    bool hasHover = false;
    RectF hoverBody;
    RectF hoverVisual;
    bool hasAppFocus = false;
    RectF appFocusBody;
    RectF appFocusVisual;
};

/// Computes non-overlapping vertical stack coordinates for all overlays anchored at bottom-right
/// (logical 360x320 space), accounting for full visual bounds (scale, keycap bevel, neon halo, strokes).
inline BottomRightStackLayout computeBottomRightStack(const OverlaySnapshot& ov) {
    BottomRightStackLayout out;
    constexpr float kCanvasW = 360.0f;
    constexpr float kCanvasH = 320.0f;
    constexpr float kMargin = 10.0f;
    constexpr float kGap = 6.0f;

    float bottomRightTopY = kCanvasH - kMargin;

    // 1. Pomodoro (when docked at bottom-right; includes upward drawer or alert bar when open)
    if (ov.showPomodoro && ov.pomodoroPosition == "bottom-right") {
        out.hasPomodoro = true;
        float topY = ov.pomodoroBounds.y;
        float leftX = ov.pomodoroBounds.x;
        float rightX = ov.pomodoroBounds.x + ov.pomodoroBounds.w;
        float bottomY = ov.pomodoroBounds.y + ov.pomodoroBounds.h;
        if (ov.pomodoroDrawerOpen && ov.pomodoroDrawerBounds.w > 0.0f) {
            topY = std::min(topY, ov.pomodoroDrawerBounds.y);
            leftX = std::min(leftX, ov.pomodoroDrawerBounds.x);
            rightX = std::max(rightX, ov.pomodoroDrawerBounds.x + ov.pomodoroDrawerBounds.w);
            bottomY = std::max(bottomY, ov.pomodoroDrawerBounds.y + ov.pomodoroDrawerBounds.h);
        }
        if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f) {
            topY = std::min(topY, ov.pomodoroAlertBounds.y);
            leftX = std::min(leftX, ov.pomodoroAlertBounds.x);
            rightX = std::max(rightX, ov.pomodoroAlertBounds.x + ov.pomodoroAlertBounds.w);
            bottomY = std::max(bottomY, ov.pomodoroAlertBounds.y + ov.pomodoroAlertBounds.h);
        }
        constexpr float kPomoPad = 1.5f; // pulse expand + stroke
        out.pomodoroVisual = { leftX - kPomoPad, topY - kPomoPad, (rightX - leftX) + kPomoPad * 2.0f, (bottomY - topY) + kPomoPad * 2.0f };
        bottomRightTopY = std::min(bottomRightTopY, out.pomodoroVisual.y - kGap);
    }

    // 2. CapsLock badge (when docked at bottom-right)
    if (ov.showCapsBadge && ov.capsPosition == "bottom-right") {
        out.hasCaps = true;
        float s = std::clamp(ov.capsScale, 0.8f, 1.5f);
        float w = 68.0f * s;
        float h = 22.0f * s;
        float topPad = 1.5f;
        float bottomPad = 1.5f;
        float sidePad = 1.5f;
        if (ov.capsStyle == "neon") {
            topPad = 2.5f * s + 1.0f;
            bottomPad = 2.5f * s + 1.0f;
            sidePad = 2.5f * s + 1.0f;
        } else if (ov.capsStyle != "minimal") {
            // keycap 3D bottom bevel/shadow (+3.0*s) + stroke clearance
            topPad = 1.5f;
            bottomPad = 3.0f * s + 1.0f;
            sidePad = 1.5f;
        }
        float x = kCanvasW - kMargin - sidePad - w;
        float y = bottomRightTopY - bottomPad - h;
        out.capsBody = { x, y, w, h };
        out.capsVisual = { x - sidePad, y - topPad, w + sidePad * 2.0f, h + topPad + bottomPad };
        bottomRightTopY = out.capsVisual.y - kGap;
    }

    // 3. Hover-transparent pill (always anchored at bottom-right)
    if (ov.showHoverPill) {
        out.hasHover = true;
        constexpr float w = 48.0f;
        constexpr float h = 18.0f;
        constexpr float pad = 1.2f; // outer stroke width clearance
        float x = kCanvasW - kMargin - w;
        float y = bottomRightTopY - pad - h;
        out.hoverBody = { x, y, w, h };
        out.hoverVisual = { x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f };
        bottomRightTopY = out.hoverVisual.y - kGap;
    }

    // 4. App-focus-mood transient pill (anchored at bottom-right)
    if (ov.showAppFocusPill && ov.appFocusAlpha > 0.02f) {
        out.hasAppFocus = true;
        constexpr float w = 116.0f;
        constexpr float h = 22.0f;
        constexpr float pad = 1.2f; // outer stroke width clearance
        float x = kCanvasW - kMargin - w;
        float y = bottomRightTopY - pad - h;
        out.appFocusBody = { x, y, w, h };
        out.appFocusVisual = { x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f };
    }

    return out;
}

class PluginRuntime {
public:
    static bool isNativelySupported(const std::string& pluginId) {
        return pluginId == "hover-transparent"
            || pluginId == "paw-cover-privacy"
            || pluginId == "caps-lock-indicator"
            || pluginId == "pomodoro-timer"
            || pluginId == "typing-combo-fx"
            || pluginId == "skin-swap-theater"
            || pluginId == "app-focus-mood";
    }

    static std::string classifyAppCategory(const std::string& rawName) {
        std::string s = PluginSpec::toLowerAscii(rawName);
        if (s.find("code") != std::string::npos || s.find("cursor") != std::string::npos ||
            s.find("xcode") != std::string::npos || s.find("clion") != std::string::npos ||
            s.find("idea") != std::string::npos || s.find("pycharm") != std::string::npos ||
            s.find("goland") != std::string::npos || s.find("webstorm") != std::string::npos ||
            s.find("rider") != std::string::npos || s.find("windsurf") != std::string::npos ||
            s.find("devenv") != std::string::npos || s.find("terminal") != std::string::npos ||
            s.find("iterm") != std::string::npos || s.find("alacritty") != std::string::npos ||
            s.find("kitty") != std::string::npos || s.find("wezterm") != std::string::npos ||
            s.find("ghostty") != std::string::npos || s.find("warp") != std::string::npos ||
            s.find("zed") != std::string::npos || s.find("nvim") != std::string::npos ||
            s.find("vim") != std::string::npos || s.find("sublime") != std::string::npos ||
            s.find("windowsterminal") != std::string::npos || s.find("powershell") != std::string::npos ||
            s == "wt" || s == "cmd") {
            return "code";
        }
        if (s.find("figma") != std::string::npos || s.find("photoshop") != std::string::npos ||
            s.find("illustrator") != std::string::npos || s.find("blender") != std::string::npos ||
            s.find("krita") != std::string::npos || s.find("gimp") != std::string::npos ||
            s.find("inkscape") != std::string::npos || s.find("aseprite") != std::string::npos ||
            s.find("clipstudio") != std::string::npos || s.find("clip studio") != std::string::npos ||
            s.find("sai") != std::string::npos || s.find("affinity") != std::string::npos ||
            s.find("pixelmator") != std::string::npos || s.find("sketch") != std::string::npos ||
            s.find("procreate") != std::string::npos) {
            return "design";
        }
        if (s.find("spotify") != std::string::npos || s.find("music") != std::string::npos ||
            s.find("cloudmusic") != std::string::npos || s.find("netease") != std::string::npos ||
            s.find("qqmusic") != std::string::npos || s.find("soda") != std::string::npos ||
            s.find("foobar") != std::string::npos || s.find("vlc") != std::string::npos ||
            s.find("iina") != std::string::npos || s.find("garageband") != std::string::npos ||
            s.find("ableton") != std::string::npos || s.find("logic") != std::string::npos) {
            return "music";
        }
        if (s.find("chrome") != std::string::npos || s.find("firefox") != std::string::npos ||
            s.find("safari") != std::string::npos || s.find("msedge") != std::string::npos ||
            s.find("edge") != std::string::npos || s.find("arc") != std::string::npos ||
            s.find("brave") != std::string::npos || s.find("vivaldi") != std::string::npos ||
            s.find("opera") != std::string::npos) {
            return "browser";
        }
        return "other";
    }

    static bool hasAppFocusCapability(const InstalledPlugin& p) {
        return p.spec.manifest.hasNativeCapability("os:active-window-process")
            || p.spec.manifest.hasNativeCapability("os:frontmost-app-bundle-id");
    }

    void syncWithLibrary(const PluginLibrary& lib) {
        hoverPlugin_ = nullptr;
        privacyPlugin_ = nullptr;
        capsPlugin_ = nullptr;
        pomoPlugin_ = nullptr;
        comboPlugin_ = nullptr;
        theaterPlugin_ = nullptr;
        appFocusPlugin_ = nullptr;
        anyEnabled_ = false;

        for (const auto& p : lib.plugins) {
            if (!p.enabled) continue;
            anyEnabled_ = true;
            const std::string& id = p.spec.manifest.id;
            if (id == "hover-transparent") hoverPlugin_ = &p;
            else if (id == "paw-cover-privacy") privacyPlugin_ = &p;
            else if (id == "caps-lock-indicator") capsPlugin_ = &p;
            else if (id == "pomodoro-timer") pomoPlugin_ = &p;
            else if (id == "typing-combo-fx") comboPlugin_ = &p;
            else if (id == "skin-swap-theater") theaterPlugin_ = &p;
            else if (id == "app-focus-mood") appFocusPlugin_ = &p;
        }

        if (!hoverPlugin_) {
            currentOpacity_ = 1.0f;
            targetOpacity_ = 1.0f;
            hoveringCat_ = false;
            hoveringAccessory_ = false;
            hoverRestorePending_ = false;
            hoverRestoreAtSec_ = 0.0;
        } else if (hoverPlugin_->spec.manifest.hasPermission("events:hover")) {
            bool includeKb = cfgBool(*hoverPlugin_, "includeKeyboard", false);
            bool hit = hoveringCat_ || (includeKb && hoveringAccessory_);
            if (hit) {
                hoverRestorePending_ = false;
                targetOpacity_ = (float)std::clamp(cfgNum(*hoverPlugin_, "hoverOpacity", 0.30), 0.15, 0.85);
            }
        }
        if (!capsPlugin_) {
            capsLockKnown_ = false;
        }
        if (!comboPlugin_) {
            comboCount_ = 0;
            lastBeatSec_ = 0.0;
            beatTimestamps_.clear();
            if (!theaterPlugin_) particles_.clear();
        }
        if (!theaterPlugin_) {
            theaterRemaining_ = 0.0f;
            theaterCurtainAge_ = 0.0f;
            theaterText_.clear();
            if (!comboPlugin_) particles_.clear();
        }
        if (!appFocusPlugin_) {
            appFocusRemaining_ = 0.0f;
            appFocusMood_ = Mood::Normal;
            appFocusCategory_ = "other";
            lastAppName_.clear();
            appFocusLabel_.clear();
        }
        if (pomoPlugin_) {
            syncPomodoroConfig();
        } else {
            pomoInitialized_ = false;
            pomoStatus_ = PomoStatus::Idle;
            pomoRunning_ = false;
            pomoCompleted_ = false;
            pomoBreak_ = false;
            pomoDrawerOpen_ = false;
            pomoEditBreak_ = false;
            pomoPulse_ = 0.0f;
            pomoCelebrateRemaining_ = 0.0f;
            clearPomodoroAlertState();
        }
    }

    /// Applies a config patch through PluginLibrary (persisting to plugins-state.json),
    /// reconciles runtime state immediately, and emits a revision-bumped StateSyncEvent.
    bool patchPluginConfig(PluginLibrary& lib, const std::string& pluginId, const ConfigMap& patch,
                           const std::string& source = "host") {
        if (!lib.patchConfig(pluginId, patch)) return false;
        syncWithLibrary(lib);
        uint64_t rev = ++revisionById_[pluginId];
        lastStateSync_ = StateSyncEvent{};
        lastStateSync_.pluginId = pluginId;
        lastStateSync_.revision = rev;
        lastStateSync_.configChanged = true;
        lastStateSync_.source = source;
        lastStateSync_.config = lib.configFor(pluginId);
        return true;
    }

    uint64_t stateRevision(const std::string& pluginId) const {
        auto it = revisionById_.find(pluginId);
        return it != revisionById_.end() ? it->second : 0;
    }
    const StateSyncEvent& lastStateSync() const { return lastStateSync_; }

    bool hasActivePlugins() const { return anyEnabled_; }
    bool needsAppFocusSignal() const { return appFocusPlugin_ != nullptr && hasAppFocusCapability(*appFocusPlugin_); }
    bool needsAppFocusPolling() const { return needsAppFocusSignal(); }
    bool needsCapsSignal() const { return capsPlugin_ != nullptr && capsPlugin_->spec.manifest.hasPermission("events:capslock"); }
    bool needsCapsPolling() const { return needsCapsSignal(); }
    bool needsPrivacySignal() const { return privacyPlugin_ != nullptr && privacyPlugin_->spec.manifest.hasPermission("events:password-state"); }
    bool capsLockKnown() const { return capsLockKnown_; }
    bool capsLockActive() const { return capsLockActive_; }
    PomoStatus pomodoroStatus() const { return pomoStatus_; }
    double pomodoroRemainingSec() const { return pomoRemainingSec_; }
    double pomodoroDurationSec() const { return pomoDurationSec_; }
    const std::string& pomodoroMode() const { return pomoMode_; }
    bool pomodoroBreak() const { return pomoBreak_; }
    bool pomodoroSoundAlertEnabled() const {
        return pomoPlugin_ ? cfgBool(*pomoPlugin_, "soundAlert", true) : true;
    }
    bool pomodoroAutoStartNextEnabled() const {
        return pomoPlugin_ ? cfgBool(*pomoPlugin_, "autoStartNext", false) : false;
    }

    /// True only while a transient plugin animation is actively moving (never true for static idle badges).
    bool hasActiveAnimation() const {
        if (!anyEnabled_) return false;
        if (hoverPlugin_ && (std::fabs(currentOpacity_ - targetOpacity_) > 0.004f || hoverRestorePending_)) return true;
        if (!particles_.empty()) return true;
        if (theaterPlugin_ && theaterRemaining_ > 0.0f) return true;
        if (appFocusPlugin_ && appFocusRemaining_ > 0.0f) return true;
        if (pomoPlugin_) {
            if (pomoPulse_ > 0.01f || pomoCelebrateRemaining_ > 0.0f) return true;
            if (pomoAlertActive_ && (pomoAlertElapsed_ < kAlertPulseTotalSec || pomoAlertAutoCountdown_ > 0.0f)) return true;
        }
        return false;
    }

    void onHover(double nowSec, bool hoveringCat, bool hoveringAccessory) {
        hoveringCat_ = hoveringCat;
        hoveringAccessory_ = hoveringAccessory;
        if (!hoverPlugin_ || !hoverPlugin_->spec.manifest.hasPermission("events:hover")) return;
        bool includeKb = cfgBool(*hoverPlugin_, "includeKeyboard", false);
        bool hit = hoveringCat || (includeKb && hoveringAccessory);
        if (hit) {
            hoverRestorePending_ = false;
            hoverRestoreAtSec_ = 0.0;
            targetOpacity_ = (float)std::clamp(cfgNum(*hoverPlugin_, "hoverOpacity", 0.30), 0.15, 0.85);
        } else {
            double delaySec = std::clamp(cfgNum(*hoverPlugin_, "restoreDelayMs", 150.0), 0.0, 800.0) / 1000.0;
            if (!hoverRestorePending_ && (targetOpacity_ < 0.999f || currentOpacity_ < 0.999f)) {
                hoverRestorePending_ = true;
                hoverRestoreAtSec_ = nowSec + delaySec;
            }
        }
    }

    void onPasswordFocus(bool active) {
        passwordFocused_ = active;
    }

    void onCapsLock(bool active) {
        capsLockActive_ = active;
        capsLockKnown_ = true;
    }

    void onTypingBeat(double nowSec, bool isLeft, bool suppressPrivacy) {
        if (!anyEnabled_ || suppressPrivacy || passwordFocused_) return;

        if (pomoPlugin_ && pomoPlugin_->spec.manifest.hasPermission("events:typing-rhythm")) {
            pomoPulse_ = 1.0f;
        }

        if (comboPlugin_ && comboPlugin_->spec.manifest.hasPermission("events:typing-rhythm")) {
            double timeoutSec = std::clamp(cfgNum(*comboPlugin_, "comboTimeoutSec", 3.0), 1.5, 6.0);
            if (lastBeatSec_ > 0.0 && (nowSec - lastBeatSec_) > timeoutSec) {
                comboCount_ = 0;
            }
            lastBeatSec_ = nowSec;
            comboCount_ += 1;
            beatTimestamps_.push_back(nowSec);
            while (!beatTimestamps_.empty() && (nowSec - beatTimestamps_.front()) > 8.0) {
                beatTimestamps_.pop_front();
            }

            if (comboPlugin_->spec.manifest.hasPermission("overlay:render")) {
                int count = (int)std::clamp(cfgNum(*comboPlugin_, "particleCount", 12.0), 4.0, 24.0);
                std::string theme = cfgStr(*comboPlugin_, "theme", "starlight");
                spawnComboParticles(count, theme, isLeft);
            }
        }
    }

    void onSkinSwap(double nowSec, const std::string& /*fromName*/, const std::string& toName) {
        if (!theaterPlugin_ || !theaterPlugin_->spec.manifest.hasPermission("events:skin-swap")) return;
        float dur = (float)std::clamp(cfgNum(*theaterPlugin_, "durationSec", 4.0), 2.0, 8.0);
        theaterDuration_ = dur;
        theaterRemaining_ = dur;
        theaterCurtainAge_ = 0.001f;
        std::string style = cfgStr(*theaterPlugin_, "transitionStyle", "curtain");
        if (style == "pop" && theaterPlugin_->spec.manifest.hasPermission("cat:visual-state")) pendingBounce_ = true;
        if (style == "sparkle" && theaterPlugin_->spec.manifest.hasPermission("overlay:render")) {
            spawnComboParticles(14, "starlight", (int)(nowSec * 10) % 2 == 0);
        }
        if (kuro_i18n::currentLanguage() == kuro_i18n::LANG_ZH) {
            theaterText_ = toName.empty() ? "交班完成，新喵上岗！" : (toName + " 上岗交班啦！");
        } else if (kuro_i18n::currentLanguage() == kuro_i18n::LANG_RU) {
            theaterText_ = toName.empty() ? "Смена передана!" : (toName + " на смене!");
        } else {
            theaterText_ = toName.empty() ? "Shift handover complete!" : (toName + " on duty!");
        }
    }

    static std::string utf8Truncate(const std::string& s, size_t maxChars) {
        size_t i = 0, chars = 0;
        while (i < s.size() && chars < maxChars) {
            unsigned char c = (unsigned char)s[i];
            size_t step = 1;
            if ((c & 0xE0) == 0xC0) step = 2;
            else if ((c & 0xF0) == 0xE0) step = 3;
            else if ((c & 0xF8) == 0xF0) step = 4;
            if (i + step > s.size()) break;
            i += step;
            ++chars;
        }
        return s.substr(0, i);
    }

    void onAppFocus(double /*nowSec*/, const std::string& appName, const std::string& categoryOverride = "") {
        if (!needsAppFocusSignal()) return;
        if (appName.empty()) return;
        if (appName == lastAppName_) return;
        lastAppName_ = appName;
        std::string cat = categoryOverride.empty() ? classifyAppCategory(appName) : categoryOverride;
        appFocusCategory_ = cat;
        if (cat == "design" || cat == "music") {
            appFocusMood_ = Mood::Happy;
        } else if (cat == "code") {
            appFocusMood_ = Mood::Focused;
        } else {
            // Browser / other apps restore calm neutral mood so focused mood never sticks permanently.
            appFocusMood_ = Mood::Normal;
        }
        appFocusLabel_ = utf8Truncate(appName, 24);
        appFocusRemaining_ = 2.4f;
    }

    // Handle pointer click in logical 360x320 coordinates; returns true if consumed by an interactive plugin widget.
    bool handleClick(float lx, float ly) {
        return handleClick(lx, ly, nullptr);
    }

    bool handleClick(float lx, float ly, PluginLibrary* library) {
        if (!pomoPlugin_ || !overlay_.showPomodoro) return false;

        if (overlay_.pomodoroAlertActive && overlay_.pomodoroAlertBounds.contains(lx, ly)) {
            if (overlay_.pomodoroAlertDismissBtn.contains(lx, ly)) {
                dismissPomodoroAlert();
                return true;
            }
            if (overlay_.pomodoroAlertPrimaryBtn.contains(lx, ly)) {
                advancePomodoroFromAlert(true);
                return true;
            }
            return true;
        }

        if (overlay_.pomodoroResetBtn.contains(lx, ly)) {
            pomoDrawerOpen_ = false;
            resetPomodoro();
            refreshPomodoroDrawerBounds();
            return true;
        }

        if (overlay_.pomodoroModeBtn.contains(lx, ly)) {
            cyclePomodoroMode(library);
            refreshPomodoroDrawerBounds();
            return true;
        }

        if (overlay_.pomodoroTimeBtn.contains(lx, ly)) {
            if (pomoAlertActive_) {
                dismissPomodoroAlert();
            }
            if (pomoMode_ != "stopwatch") {
                pomoDrawerOpen_ = !pomoDrawerOpen_;
                if (pomoDrawerOpen_ && pomoMode_ == "pomodoro") {
                    pomoEditBreak_ = pomoBreak_;
                }
            } else {
                pomoDrawerOpen_ = false;
            }
            refreshPomodoroDrawerBounds();
            return true;
        }

        if (overlay_.pomodoroToggleBtn.contains(lx, ly)) {
            pomoDrawerOpen_ = false;
            togglePomodoro();
            refreshPomodoroDrawerBounds();
            return true;
        }

        if (pomoDrawerOpen_ && overlay_.pomodoroDrawerBounds.contains(lx, ly)) {
            if (pomoMode_ == "pomodoro" && overlay_.pomodoroTargetToggleBtn.contains(lx, ly)) {
                pomoEditBreak_ = !pomoEditBreak_;
                refreshPomodoroDrawerBounds();
                return true;
            }
            if (overlay_.pomodoroMinusBtn.contains(lx, ly)) {
                applyPomodoroMinutes(currentPomodoroEditMinutes() - 5, library);
                refreshPomodoroDrawerBounds();
                return true;
            }
            if (overlay_.pomodoroPlusBtn.contains(lx, ly)) {
                applyPomodoroMinutes(currentPomodoroEditMinutes() + 5, library);
                refreshPomodoroDrawerBounds();
                return true;
            }
            for (int i = 0; i < 4; ++i) {
                if (overlay_.pomodoroPresetBtns[i].contains(lx, ly)) {
                    applyPomodoroMinutes(overlay_.pomodoroPresets[i], library);
                    refreshPomodoroDrawerBounds();
                    return true;
                }
            }
            return true;
        }

        if (overlay_.pomodoroBounds.contains(lx, ly)) {
            pomoDrawerOpen_ = false;
            togglePomodoro();
            refreshPomodoroDrawerBounds();
            return true;
        }

        if (pomoDrawerOpen_) {
            pomoDrawerOpen_ = false;
            refreshPomodoroDrawerBounds();
        }
        return false;
    }

    bool handleWheel(float lx, float ly, int deltaSteps, bool shiftHeld, PluginLibrary* library = nullptr) {
        if (!pomoPlugin_ || !overlay_.showPomodoro || deltaSteps == 0) return false;
        if (pomoMode_ == "stopwatch") return false;
        const bool overWidget = overlay_.pomodoroBounds.contains(lx, ly)
            || (pomoDrawerOpen_ && overlay_.pomodoroDrawerBounds.contains(lx, ly));
        if (!overWidget) return false;

        if (!pomoDrawerOpen_ && pomoMode_ == "pomodoro") {
            pomoEditBreak_ = pomoBreak_;
        }
        int step = deltaSteps * (shiftHeld ? 5 : 1);
        applyPomodoroMinutes(currentPomodoroEditMinutes() + step, library);
        return true;
    }

    bool hitTestInteractive(float lx, float ly) const {
        if (!pomoPlugin_ || !overlay_.showPomodoro) return false;
        if (overlay_.pomodoroBounds.contains(lx, ly)) return true;
        if (overlay_.pomodoroDrawerOpen && overlay_.pomodoroDrawerBounds.contains(lx, ly)) return true;
        if (overlay_.pomodoroAlertActive && overlay_.pomodoroAlertBounds.contains(lx, ly)) return true;
        return false;
    }

    void advancePomodoroFromAlert(bool autoRun = true) {
        if (!pomoPlugin_) return;
        clearPomodoroAlertState();
        pomoCelebrateRemaining_ = 0.0f;
        pomoCompleted_ = false;
        if (pomoMode_ == "pomodoro") {
            pomoBreak_ = !pomoBreak_;
            double target = currentPomodoroTargetSec("pomodoro", pomoBreak_);
            pomoDurationSec_ = target;
            pomoRemainingSec_ = target;
        } else if (pomoMode_ == "countdown") {
            double target = currentPomodoroTargetSec("countdown", false);
            pomoDurationSec_ = target;
            pomoRemainingSec_ = target;
        } else {
            pomoDurationSec_ = 0.0;
            pomoRemainingSec_ = 0.0;
        }
        pomoStatus_ = autoRun ? PomoStatus::Running : PomoStatus::Idle;
        pomoRunning_ = autoRun;
        bumpPluginRevision("pomodoro-timer", "command", false);
    }

    void dismissPomodoroAlert() {
        if (!pomoPlugin_ || !pomoAlertActive_) return;
        advancePomodoroFromAlert(false);
    }

    void togglePomodoro() {
        if (!pomoPlugin_) return;
        if (pomoStatus_ == PomoStatus::PhaseAlert || pomoAlertActive_) {
            advancePomodoroFromAlert(true);
            return;
        }
        if (pomoStatus_ == PomoStatus::Completed || pomoCompleted_) {
            resetPomodoro();
            pomoStatus_ = PomoStatus::Running;
            pomoRunning_ = true;
            bumpPluginRevision("pomodoro-timer", "command", false);
            return;
        }
        if (pomoStatus_ == PomoStatus::Running) {
            pomoStatus_ = PomoStatus::Paused;
            pomoRunning_ = false;
            pomoCelebrateRemaining_ = 0.0f;
        } else {
            pomoStatus_ = PomoStatus::Running;
            pomoRunning_ = true;
        }
        bumpPluginRevision("pomodoro-timer", "command", false);
    }

    void resetPomodoro() {
        if (!pomoPlugin_) return;
        pomoStatus_ = PomoStatus::Idle;
        pomoRunning_ = false;
        pomoCompleted_ = false;
        pomoBreak_ = false;
        pomoCelebrateRemaining_ = 0.0f;
        clearPomodoroAlertState();
        pomoElapsedSec_ = 0.0;
        double target = 0.0;
        if (pomoMode_ == "stopwatch") {
            target = 0.0;
        } else if (pomoMode_ == "countdown") {
            target = (double)std::clamp(pomoCountdownMin_, 1, 720) * 60.0;
        } else {
            target = (double)std::clamp(pomoFocusMin_, 1, 720) * 60.0;
        }
        pomoDurationSec_ = target;
        pomoRemainingSec_ = target;
        bumpPluginRevision("pomodoro-timer", "command", false);
    }

    void tick(double nowSec, float dt) {
        visual_ = VisualState{};
        overlay_ = OverlaySnapshot{};
        if (!anyEnabled_) return;

        dt = std::clamp(dt, 0.001f, 0.1f);
        visual_.active = true;

        // 1. hover-transparent
        if (hoverPlugin_) {
            if (hoverRestorePending_ && nowSec >= hoverRestoreAtSec_) {
                targetOpacity_ = 1.0f;
                hoverRestorePending_ = false;
                hoverRestoreAtSec_ = 0.0;
            }
            float transSec = (float)std::clamp(cfgNum(*hoverPlugin_, "transitionMs", 220.0), 60.0, 800.0) / 1000.0f;
            float rate = std::min(1.0f, dt / std::max(0.03f, transSec * 0.45f));
            currentOpacity_ += (targetOpacity_ - currentOpacity_) * rate;
            if (std::fabs(currentOpacity_ - targetOpacity_) < 0.004f) currentOpacity_ = targetOpacity_;
            if (hoverPlugin_->spec.manifest.hasPermission("cat:visual-state")) {
                visual_.opacity = std::clamp(currentOpacity_, 0.12f, 1.0f);
            }
            if (hoverPlugin_->spec.manifest.hasPermission("overlay:render") &&
                cfgBool(*hoverPlugin_, "showIndicator", true) && currentOpacity_ < 0.96f) {
                overlay_.showHoverPill = true;
                overlay_.hoverOpacityPct = (int)std::round(currentOpacity_ * 100.0f);
                overlay_.hasAnyOverlay = true;
            }
        }

        // 2. paw-cover-privacy (quiet default hideWhenIdle = true; explicit false still respected)
        if (privacyPlugin_ && privacyPlugin_->spec.manifest.hasPermission("events:password-state")) {
            bool active = passwordFocused_;
            std::string styleStr = cfgStr(*privacyPlugin_, "coverStyle", "paws");
            PrivacyStyle st = PrivacyStyle::Paws;
            if (styleStr == "peek") st = PrivacyStyle::Peek;
            else if (styleStr == "closedEyes") st = PrivacyStyle::ClosedEyes;
            if (active && privacyPlugin_->spec.manifest.hasPermission("cat:visual-state")) {
                visual_.privacyCover = true;
                visual_.privacyStyle = st;
                visual_.earFold = std::max(visual_.earFold, st == PrivacyStyle::ClosedEyes ? 0.18f : 0.36f);
            }
            bool hideWhenIdle = cfgBool(*privacyPlugin_, "hideWhenIdle", true);
            if (privacyPlugin_->spec.manifest.hasPermission("overlay:render") && (active || !hideWhenIdle)) {
                overlay_.showPrivacyBadge = true;
                overlay_.privacyActive = active;
                overlay_.privacyRipple = active && cfgBool(*privacyPlugin_, "showShieldRipple", true);
                overlay_.privacyPosition = cfgStr(*privacyPlugin_, "badgePosition", "top-center");
                overlay_.privacyColor = parseHexColorRGB(cfgStr(*privacyPlugin_, "badgeColor", "#1E5631"), {30, 86, 49});
                overlay_.hasAnyOverlay = true;
            }
        }

        // 3. caps-lock-indicator (supports hideWhenOff/showWhenOff, badgeStyle/style, badgePosition/position; quiet default showWhenOff = false)
        if (capsPlugin_ && capsPlugin_->spec.manifest.hasPermission("events:capslock") &&
            capsPlugin_->spec.manifest.hasPermission("overlay:render")) {
            bool showWhenOff = hasCfgKey(*capsPlugin_, "hideWhenOff")
                ? !cfgBool(*capsPlugin_, "hideWhenOff", false)
                : cfgBool(*capsPlugin_, "showWhenOff", false);
            if (capsLockActive_ || showWhenOff) {
                overlay_.showCapsBadge = true;
                overlay_.capsActive = capsLockActive_;
                overlay_.capsStyle = hasCfgKey(*capsPlugin_, "badgeStyle")
                    ? cfgStr(*capsPlugin_, "badgeStyle", "keycap")
                    : cfgStr(*capsPlugin_, "style", "keycap");
                overlay_.capsPosition = hasCfgKey(*capsPlugin_, "badgePosition")
                    ? cfgStr(*capsPlugin_, "badgePosition", "bottom-left")
                    : cfgStr(*capsPlugin_, "position", "bottom-left");
                overlay_.capsColor = parseHexColorRGB(cfgStr(*capsPlugin_, "accentColor", "#D97706"), {217, 119, 6});
                overlay_.capsScale = (float)std::clamp(cfgNum(*capsPlugin_, "scale", 1.0), 0.8, 1.5);
                overlay_.hasAnyOverlay = true;
            }
        }

        // 4. pomodoro-timer
        if (pomoPlugin_) {
            stepPomodoro(dt);
        }

        // 5. typing-combo-fx
        if (comboPlugin_) {
            double timeoutSec = std::clamp(cfgNum(*comboPlugin_, "comboTimeoutSec", 3.0), 1.5, 6.0);
            if (lastBeatSec_ > 0.0 && (nowSec - lastBeatSec_) > timeoutSec) {
                comboCount_ = 0;
            }
            while (!beatTimestamps_.empty() && (nowSec - beatTimestamps_.front()) > 8.0) {
                beatTimestamps_.pop_front();
            }
            int kpm = 0;
            if (!beatTimestamps_.empty()) {
                double span = std::max(1.8, nowSec - beatTimestamps_.front());
                kpm = (int)std::round(((double)beatTimestamps_.size() / span) * 60.0);
            }
            if (comboCount_ >= 15 && comboPlugin_->spec.manifest.hasPermission("cat:visual-state")) {
                promoteMood(Mood::Excited);
            }
            bool showCombo = cfgBool(*comboPlugin_, "showComboCounter", true);
            bool showKpm = cfgBool(*comboPlugin_, "showKpm", true);
            overlay_.comboTheme = cfgStr(*comboPlugin_, "theme", "starlight");
            if (comboPlugin_->spec.manifest.hasPermission("overlay:render") &&
                ((comboCount_ > 0 && showCombo) || (kpm > 0 && showKpm))) {
                overlay_.showComboPill = true;
                overlay_.comboCount = comboCount_;
                overlay_.kpm = kpm;
                overlay_.showComboNumber = showCombo;
                overlay_.showKpm = showKpm;
                overlay_.hasAnyOverlay = true;
            }
        }

        // Step particles (shared by typing-combo-fx & skin-swap-theater sparkle)
        for (size_t i = particles_.size(); i-- > 0;) {
            auto& sp = particles_[i];
            sp.age += dt;
            if (sp.shape == 2) {
                // Sakura petal: gentler gravity with horizontal flutter
                sp.vx += std::sin(sp.age * 7.0f + sp.rot) * 16.0f * dt;
                sp.vy += 18.0f * dt;
            } else {
                sp.vy += 42.0f * dt;
            }
            sp.x += sp.vx * dt;
            sp.y += sp.vy * dt;
            if (sp.shape == 3) {
                sp.rot = std::atan2(sp.vy, sp.vx);
            } else {
                sp.rot += sp.vrot * dt;
            }
            if (sp.age >= sp.life) {
                particles_.erase(particles_.begin() + (ptrdiff_t)i);
            }
        }
        if (!particles_.empty()) {
            overlay_.particles = particles_;
            overlay_.hasAnyOverlay = true;
        }

        // 6. skin-swap-theater
        if (theaterPlugin_ && theaterRemaining_ > 0.0f) {
            theaterRemaining_ = std::max(0.0f, theaterRemaining_ - dt);
            theaterCurtainAge_ += dt;
            float fadeIn = std::min(1.0f, (theaterDuration_ - theaterRemaining_) / 0.22f);
            float fadeOut = std::min(1.0f, theaterRemaining_ / 0.45f);
            if (theaterPlugin_->spec.manifest.hasPermission("overlay:render")) {
                overlay_.showTheaterBubble = true;
                overlay_.theaterAlpha = std::clamp(std::min(fadeIn, fadeOut), 0.0f, 1.0f);
                overlay_.theaterText = theaterText_;
                overlay_.theaterTheme = cfgStr(*theaterPlugin_, "bubbleTheme", "warm");
                if (cfgStr(*theaterPlugin_, "transitionStyle", "curtain") == "curtain" && theaterCurtainAge_ < 0.85f) {
                    overlay_.theaterCurtainProgress = std::clamp(1.0f - theaterCurtainAge_ / 0.85f, 0.0f, 1.0f);
                }
                overlay_.hasAnyOverlay = true;
            }
            if (theaterPlugin_->spec.manifest.hasPermission("cat:visual-state")) {
                promoteMood(Mood::Happy);
            }
        }

        // 7. app-focus-mood
        if (appFocusPlugin_ && hasAppFocusCapability(*appFocusPlugin_)) {
            if (appFocusPlugin_->spec.manifest.hasPermission("cat:visual-state") && appFocusMood_ != Mood::Normal) {
                promoteMood(appFocusMood_);
            }
            if (appFocusRemaining_ > 0.0f) {
                appFocusRemaining_ = std::max(0.0f, appFocusRemaining_ - dt);
                if (appFocusPlugin_->spec.manifest.hasPermission("overlay:render") &&
                    cfgBool(*appFocusPlugin_, "showBadge", true)) {
                    overlay_.showAppFocusPill = true;
                    overlay_.appFocusAlpha = std::clamp(appFocusRemaining_ / 0.45f, 0.0f, 1.0f);
                    overlay_.appFocusLabel = appFocusLabel_;
                    overlay_.appFocusCategory = appFocusCategory_;
                    overlay_.hasAnyOverlay = true;
                }
            }
        }

        if (pendingBounce_) {
            visual_.bounceTriggered = true;
            pendingBounce_ = false;
        }
    }

    const VisualState& visual() const { return visual_; }
    const OverlaySnapshot& overlay() const { return overlay_; }

    /// Content-based hash of the rendered plugin overlay state. Static badges (e.g. idle CapsLock
    /// or idle Privacy shield) produce a stable hash so Windows/Linux keep 0 FPS idle redraws.
    uint64_t overlayVisualSignature() const {
        if (!anyEnabled_ || !overlay_.hasAnyOverlay) return 0;
        uint64_t h = 14695981039346656037ULL;
        auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
        auto mixStr = [&](const std::string& s) {
            mix(s.size());
            for (unsigned char c : s) mix(c);
        };
        auto mixCol = [&](const ColorRGB& c) { mix(((uint64_t)c.r << 16) | ((uint64_t)c.g << 8) | c.b); };

        mix(overlay_.showHoverPill ? 1u : 0u);
        if (overlay_.showHoverPill) mix((uint64_t)overlay_.hoverOpacityPct);

        mix(overlay_.showPrivacyBadge ? 1u : 0u);
        if (overlay_.showPrivacyBadge) {
            mix(overlay_.privacyActive ? 1u : 0u);
            mix(overlay_.privacyRipple ? 1u : 0u);
            mixStr(overlay_.privacyPosition);
            mixCol(overlay_.privacyColor);
        }

        mix(overlay_.showCapsBadge ? 1u : 0u);
        if (overlay_.showCapsBadge) {
            mix(overlay_.capsActive ? 1u : 0u);
            mixStr(overlay_.capsStyle);
            mixStr(overlay_.capsPosition);
            mixCol(overlay_.capsColor);
            mix((uint64_t)std::llround(overlay_.capsScale * 100.0f));
        }

        mix(overlay_.showPomodoro ? 1u : 0u);
        if (overlay_.showPomodoro) {
            mix(overlay_.pomodoroRunning ? 1u : 0u);
            mix(overlay_.pomodoroBreak ? 1u : 0u);
            mix(overlay_.pomodoroCompleted ? 1u : 0u);
            mix(overlay_.pomodoroCompact ? 1u : 0u);
            mix(overlay_.pomodoroDrawerOpen ? 1u : 0u);
            mix(overlay_.pomodoroEditBreak ? 1u : 0u);
            mix((uint64_t)overlay_.pomodoroEditMinutes);
            mix((uint64_t)std::llround(overlay_.pomodoroProgress * 1000.0f));
            mix((uint64_t)std::llround(overlay_.pomodoroPulse * 50.0f));
            mixStr(overlay_.pomodoroTimeText);
            mixStr(overlay_.pomodoroPhaseText);
            mixStr(overlay_.pomodoroPosition);
            mixStr(overlay_.pomodoroMode);
            mixCol(overlay_.pomodoroColor);
            mix(overlay_.pomodoroAlertActive ? 1u : 0u);
            if (overlay_.pomodoroAlertActive) {
                mix((uint64_t)std::llround(overlay_.pomodoroAlertPhase * 32.0f));
                mixStr(overlay_.pomodoroAlertText);
                mixStr(overlay_.pomodoroAlertActionText);
            }
            if (overlay_.pomodoroDrawerOpen) {
                for (int i = 0; i < 4; ++i) mix((uint64_t)overlay_.pomodoroPresets[i]);
            }
        }

        mix(overlay_.showComboPill ? 1u : 0u);
        if (overlay_.showComboPill) {
            mix((uint64_t)overlay_.comboCount);
            mix((uint64_t)overlay_.kpm);
            mix(overlay_.showComboNumber ? 1u : 0u);
            mix(overlay_.showKpm ? 1u : 0u);
            mixStr(overlay_.comboTheme);
        }

        mix(overlay_.particles.size());
        for (const auto& sp : overlay_.particles) {
            mix((uint64_t)std::llround(sp.x * 4.0f));
            mix((uint64_t)std::llround(sp.y * 4.0f));
            mix((uint64_t)std::llround(sp.age * 100.0f));
            mix((uint64_t)sp.shape);
        }

        mix(overlay_.showTheaterBubble ? 1u : 0u);
        if (overlay_.showTheaterBubble) {
            mix((uint64_t)std::llround(overlay_.theaterAlpha * 100.0f));
            mix((uint64_t)std::llround(overlay_.theaterCurtainProgress * 100.0f));
            mixStr(overlay_.theaterText);
            mixStr(overlay_.theaterTheme);
        }

        mix(overlay_.showAppFocusPill ? 1u : 0u);
        if (overlay_.showAppFocusPill) {
            mix((uint64_t)std::llround(overlay_.appFocusAlpha * 100.0f));
            mixStr(overlay_.appFocusLabel);
            mixStr(overlay_.appFocusCategory);
        }
        return h == 0 ? 1u : h;
    }

private:
    bool anyEnabled_ = false;
    const InstalledPlugin* hoverPlugin_ = nullptr;
    const InstalledPlugin* privacyPlugin_ = nullptr;
    const InstalledPlugin* capsPlugin_ = nullptr;
    const InstalledPlugin* pomoPlugin_ = nullptr;
    const InstalledPlugin* comboPlugin_ = nullptr;
    const InstalledPlugin* theaterPlugin_ = nullptr;
    const InstalledPlugin* appFocusPlugin_ = nullptr;

    // Hover state
    bool hoveringCat_ = false;
    bool hoveringAccessory_ = false;
    float currentOpacity_ = 1.0f;
    float targetOpacity_ = 1.0f;
    bool hoverRestorePending_ = false;
    double hoverRestoreAtSec_ = 0.0;

    // Privacy & Caps state
    bool passwordFocused_ = false;
    bool capsLockActive_ = false;
    bool capsLockKnown_ = false;

    // Pomodoro state
    static constexpr float kAlertPulseCycleSec = 5.0f;   // 1 breathing cycle = 5.0 s
    static constexpr float kAlertPulseTotalSec = 15.0f;  // 3 complete cycles -> steady highlight (0 idle redraws)
    static constexpr float kAlertAutoStartSec  = 8.0f;   // autoStartNext == true banner hold duration

    bool pomoInitialized_ = false;
    std::string pomoMode_ = "pomodoro";
    PomoStatus pomoStatus_ = PomoStatus::Idle;
    bool pomoRunning_ = false;
    bool pomoBreak_ = false;
    bool pomoCompleted_ = false;
    bool pomoDrawerOpen_ = false;
    bool pomoEditBreak_ = false;
    int pomoFocusMin_ = 25;
    int pomoBreakMin_ = 5;
    int pomoCountdownMin_ = 25;
    double pomoDurationSec_ = 25.0 * 60.0;
    double pomoRemainingSec_ = 25.0 * 60.0;
    double pomoElapsedSec_ = 0.0;
    float pomoPulse_ = 0.0f;
    float pomoCelebrateRemaining_ = 0.0f;
    bool pomoAlertActive_ = false;
    float pomoAlertElapsed_ = 0.0f;
    float pomoAlertAutoCountdown_ = 0.0f;
    bool pomoAlertFinishedBreak_ = false;
    std::string pomoAlertSourceMode_ = "pomodoro";

    void clearPomodoroAlertState() {
        pomoAlertActive_ = false;
        pomoAlertElapsed_ = 0.0f;
        pomoAlertAutoCountdown_ = 0.0f;
        pomoAlertFinishedBreak_ = false;
    }

    std::map<std::string, uint64_t> revisionById_;
    StateSyncEvent lastStateSync_;

    // Typing combo & particles
    int comboCount_ = 0;
    double lastBeatSec_ = 0.0;
    std::deque<double> beatTimestamps_;
    std::vector<SparkParticle> particles_;
    std::mt19937 rng_{0x5A17C0DEu};

    // Skin swap theater
    float theaterDuration_ = 4.0f;
    float theaterRemaining_ = 0.0f;
    float theaterCurtainAge_ = 0.0f;
    std::string theaterText_;

    // App focus mood
    std::string lastAppName_;
    std::string appFocusLabel_;
    std::string appFocusCategory_ = "other";
    float appFocusRemaining_ = 0.0f;
    Mood appFocusMood_ = Mood::Normal;

    bool pendingBounce_ = false;
    VisualState visual_;
    OverlaySnapshot overlay_;

    static bool hasCfgKey(const InstalledPlugin& p, const char* key) {
        return p.config.find(key) != p.config.end();
    }
    static bool cfgBool(const InstalledPlugin& p, const char* key, bool def) {
        auto it = p.config.find(key);
        return it != p.config.end() ? it->second.asBool(def) : def;
    }
    static double cfgNum(const InstalledPlugin& p, const char* key, double def) {
        auto it = p.config.find(key);
        return it != p.config.end() ? it->second.asNumber(def) : def;
    }
    static std::string cfgStr(const InstalledPlugin& p, const char* key, const char* def) {
        auto it = p.config.find(key);
        return it != p.config.end() ? it->second.asString(def) : std::string(def);
    }

    void bumpPluginRevision(const std::string& id, const std::string& source, bool configChanged) {
        uint64_t rev = ++revisionById_[id];
        lastStateSync_ = StateSyncEvent{};
        lastStateSync_.pluginId = id;
        lastStateSync_.revision = rev;
        lastStateSync_.configChanged = configChanged;
        lastStateSync_.source = source;
        if (id == "pomodoro-timer" && pomoPlugin_) lastStateSync_.config = pomoPlugin_->config;
    }

    int currentPomodoroEditMinutes() const {
        if (pomoMode_ == "countdown") return pomoCountdownMin_;
        return pomoEditBreak_ ? pomoBreakMin_ : pomoFocusMin_;
    }

    double currentPomodoroTargetSec(const std::string& mode, bool isBreak) const {
        if (mode == "stopwatch") return 0.0;
        if (mode == "countdown") return (double)std::clamp(pomoCountdownMin_, 1, 720) * 60.0;
        if (isBreak) return (double)std::clamp(pomoBreakMin_, 1, 120) * 60.0;
        return (double)std::clamp(pomoFocusMin_, 1, 720) * 60.0;
    }

    void updateLivePomodoroDuration(int newMinutes) {
        double newDur = (double)newMinutes * 60.0;
        double oldDur = pomoDurationSec_;
        pomoDurationSec_ = newDur;
        if (pomoStatus_ != PomoStatus::Running || pomoCompleted_) {
            pomoRemainingSec_ = newDur;
            if (pomoStatus_ == PomoStatus::Completed || pomoCompleted_) {
                pomoStatus_ = PomoStatus::Idle;
                pomoCompleted_ = false;
            }
        } else {
            double elapsed = std::max(0.0, oldDur - pomoRemainingSec_);
            pomoRemainingSec_ = (newDur > elapsed) ? (newDur - elapsed) : newDur;
        }
    }

    void applyPomodoroMinutes(int targetMin, PluginLibrary* library) {
        if (!pomoPlugin_ || pomoMode_ == "stopwatch") return;
        const char* cfgKey = "focusMinutes";
        int clamped = 25;
        bool affectsActivePhase = false;
        if (pomoMode_ == "countdown") {
            clamped = std::clamp(targetMin, 1, 720);
            pomoCountdownMin_ = clamped;
            cfgKey = "countdownMinutes";
            affectsActivePhase = true;
        } else if (pomoEditBreak_) {
            clamped = std::clamp(targetMin, 1, 120);
            pomoBreakMin_ = clamped;
            cfgKey = "breakMinutes";
            affectsActivePhase = pomoBreak_;
        } else {
            clamped = std::clamp(targetMin, 1, 720);
            pomoFocusMin_ = clamped;
            cfgKey = "focusMinutes";
            affectsActivePhase = !pomoBreak_;
        }
        if (affectsActivePhase) {
            updateLivePomodoroDuration(clamped);
        }
        if (library != nullptr) {
            ConfigMap patch;
            patch[cfgKey] = ConfigValue::makeNumber((double)clamped);
            patchPluginConfig(*library, "pomodoro-timer", patch, "overlay");
        } else {
            bumpPluginRevision("pomodoro-timer", "overlay", false);
        }
    }

    void cyclePomodoroMode(PluginLibrary* library) {
        if (!pomoPlugin_) return;
        std::string nextMode = "pomodoro";
        if (pomoMode_ == "pomodoro") nextMode = "countdown";
        else if (pomoMode_ == "countdown") nextMode = "stopwatch";
        else nextMode = "pomodoro";

        pomoMode_ = nextMode;
        pomoDrawerOpen_ = false;
        pomoEditBreak_ = false;
        resetPomodoro();

        if (library != nullptr) {
            ConfigMap patch;
            patch["mode"] = ConfigValue::makeString(nextMode);
            patchPluginConfig(*library, "pomodoro-timer", patch, "overlay");
        }
    }

    void refreshPomodoroDrawerBounds() {
        if (!overlay_.showPomodoro) return;
        overlay_.pomodoroMode = pomoMode_;
        overlay_.pomodoroDrawerOpen = (pomoMode_ != "stopwatch") && pomoDrawerOpen_;
        overlay_.pomodoroEditBreak = (pomoMode_ == "pomodoro") ? pomoEditBreak_ : false;
        overlay_.pomodoroEditMinutes = currentPomodoroEditMinutes();
        if (pomoMode_ == "pomodoro" && pomoEditBreak_) {
            overlay_.pomodoroPresets[0] = 5;
            overlay_.pomodoroPresets[1] = 10;
            overlay_.pomodoroPresets[2] = 15;
            overlay_.pomodoroPresets[3] = 30;
        } else {
            overlay_.pomodoroPresets[0] = 15;
            overlay_.pomodoroPresets[1] = 25;
            overlay_.pomodoroPresets[2] = 45;
            overlay_.pomodoroPresets[3] = 60;
        }
        if (overlay_.pomodoroDrawerOpen) {
            const auto& b = overlay_.pomodoroBounds;
            bool isLeft = (overlay_.pomodoroPosition == "top-left" || overlay_.pomodoroPosition == "bottom-left");
            bool isBottom = (overlay_.pomodoroPosition == "bottom-left" || overlay_.pomodoroPosition == "bottom-right");
            float dw = 148.0f;
            float dh = 56.0f;
            float dx = isLeft ? b.x : (b.x + b.w - dw);
            dx = std::clamp(dx, 6.0f, 360.0f - dw - 6.0f);
            float dy = isBottom ? (b.y - dh - 5.0f) : (b.y + b.h + 5.0f);
            dy = std::clamp(dy, 6.0f, 320.0f - dh - 6.0f);
            overlay_.pomodoroDrawerBounds = {dx, dy, dw, dh};
            if (pomoMode_ == "pomodoro") {
                overlay_.pomodoroTargetToggleBtn = {dx + 6.0f, dy + 6.0f, 44.0f, 20.0f};
                overlay_.pomodoroMinusBtn = {dx + 54.0f, dy + 6.0f, 26.0f, 20.0f};
                overlay_.pomodoroPlusBtn = {dx + 116.0f, dy + 6.0f, 26.0f, 20.0f};
            } else {
                overlay_.pomodoroTargetToggleBtn = {};
                overlay_.pomodoroMinusBtn = {dx + 6.0f, dy + 6.0f, 32.0f, 20.0f};
                overlay_.pomodoroPlusBtn = {dx + 110.0f, dy + 6.0f, 32.0f, 20.0f};
            }
            for (int i = 0; i < 4; ++i) {
                overlay_.pomodoroPresetBtns[i] = {dx + 6.0f + i * 35.0f, dy + 30.0f, 31.0f, 20.0f};
            }
        } else {
            overlay_.pomodoroDrawerBounds = {};
            overlay_.pomodoroTargetToggleBtn = {};
            overlay_.pomodoroMinusBtn = {};
            overlay_.pomodoroPlusBtn = {};
            for (int i = 0; i < 4; ++i) overlay_.pomodoroPresetBtns[i] = {};
        }
    }

    void promoteMood(Mood m) {
        auto prio = [](Mood x) -> int {
            switch (x) {
                case Mood::Happy: return 3;
                case Mood::Excited: return 2;
                case Mood::Focused: return 1;
                default: return 0;
            }
        };
        if (prio(m) > prio(visual_.mood)) visual_.mood = m;
    }

    void syncPomodoroConfig() {
        if (!pomoPlugin_) return;
        std::string mode = hasCfgKey(*pomoPlugin_, "mode")
            ? cfgStr(*pomoPlugin_, "mode", "pomodoro")
            : (pomoInitialized_ ? pomoMode_ : std::string("pomodoro"));
        int cfgFocus = hasCfgKey(*pomoPlugin_, "focusMinutes")
            ? (int)std::lround(std::clamp(cfgNum(*pomoPlugin_, "focusMinutes", 25.0), 1.0, 720.0))
            : (pomoInitialized_ ? pomoFocusMin_ : 25);
        int cfgBreak = hasCfgKey(*pomoPlugin_, "breakMinutes")
            ? (int)std::lround(std::clamp(cfgNum(*pomoPlugin_, "breakMinutes", 5.0), 1.0, 120.0))
            : (pomoInitialized_ ? pomoBreakMin_ : 5);
        int cfgCountdown = hasCfgKey(*pomoPlugin_, "countdownMinutes")
            ? (int)std::lround(std::clamp(cfgNum(*pomoPlugin_, "countdownMinutes", 25.0), 1.0, 720.0))
            : (pomoInitialized_ ? pomoCountdownMin_ : 25);

        bool firstInit = !pomoInitialized_;
        bool modeChanged = (mode != pomoMode_);

        pomoInitialized_ = true;
        pomoFocusMin_ = cfgFocus;
        pomoBreakMin_ = cfgBreak;
        pomoCountdownMin_ = cfgCountdown;

        if (firstInit || modeChanged) {
            pomoMode_ = mode;
            pomoDrawerOpen_ = false;
            pomoEditBreak_ = false;
            resetPomodoro();
            return;
        }

        double target = currentPomodoroTargetSec(mode, pomoBreak_);
        if (pomoStatus_ == PomoStatus::Idle || pomoStatus_ == PomoStatus::Completed) {
            pomoDurationSec_ = target;
            pomoRemainingSec_ = target;
            if (pomoStatus_ == PomoStatus::Completed) {
                pomoStatus_ = PomoStatus::Idle;
                pomoCompleted_ = false;
            }
        } else if (pomoStatus_ == PomoStatus::PhaseAlert) {
            // Preserve active alert state on cosmetic config updates.
        } else if (pomoStatus_ == PomoStatus::Paused) {
            // Immediately refresh paused duration & remaining time when duration config changes,
            // while preserving remaining time when only cosmetic settings (color/compact/position) change.
            if (std::fabs(target - pomoDurationSec_) > 0.5) {
                pomoDurationSec_ = target;
                pomoRemainingSec_ = target;
            }
        } else if (pomoStatus_ == PomoStatus::Running) {
            if (std::fabs(target - pomoDurationSec_) > 0.5) {
                double elapsed = std::max(0.0, pomoDurationSec_ - pomoRemainingSec_);
                pomoDurationSec_ = target;
                pomoRemainingSec_ = (target > elapsed) ? (target - elapsed) : target;
            }
        }
    }

    void stepPomodoro(float dt) {
        pomoPulse_ = std::max(0.0f, pomoPulse_ - dt * 3.5f);
        if (pomoCelebrateRemaining_ > 0.0f) {
            pomoCelebrateRemaining_ = std::max(0.0f, pomoCelebrateRemaining_ - dt);
        }

        if (pomoAlertActive_) {
            pomoAlertElapsed_ = std::min(kAlertPulseTotalSec + 1.0f, pomoAlertElapsed_ + dt);
            if (pomoAlertAutoCountdown_ > 0.0f) {
                pomoAlertAutoCountdown_ = std::max(0.0f, pomoAlertAutoCountdown_ - dt);
                if (pomoAlertAutoCountdown_ <= 0.0f) {
                    advancePomodoroFromAlert(true);
                }
            }
        }

        if (pomoStatus_ == PomoStatus::Running) {
            if (pomoMode_ == "stopwatch") {
                pomoElapsedSec_ += dt;
            } else {
                pomoRemainingSec_ -= dt;
                if (pomoRemainingSec_ <= 0.0) {
                    pomoRemainingSec_ = 0.0;
                    pomoDrawerOpen_ = false;
                    pomoCelebrateRemaining_ = 5.0f;
                    pendingBounce_ = true;
                    pomoStatus_ = PomoStatus::PhaseAlert;
                    pomoRunning_ = false;
                    pomoCompleted_ = true;
                    pomoAlertActive_ = true;
                    pomoAlertElapsed_ = 0.0f;
                    pomoAlertFinishedBreak_ = pomoBreak_;
                    pomoAlertSourceMode_ = pomoMode_;
                    const bool autoStart = (pomoMode_ == "pomodoro") && cfgBool(*pomoPlugin_, "autoStartNext", false);
                    pomoAlertAutoCountdown_ = autoStart ? kAlertAutoStartSec : 0.0f;
                    bumpPluginRevision("pomodoro-timer", "tick", false);
                }
            }
        }

        if (pomoPlugin_->spec.manifest.hasPermission("cat:visual-state")) {
            if (pomoCelebrateRemaining_ > 0.0f) promoteMood(Mood::Happy);
            else if (pomoRunning_ && (pomoMode_ == "countdown" || (pomoMode_ == "pomodoro" && !pomoBreak_))) promoteMood(Mood::Focused);
        }

        if (!pomoPlugin_->spec.manifest.hasPermission("overlay:render")) return;

        if (pomoMode_ == "stopwatch") {
            pomoDrawerOpen_ = false;
        }

        overlay_.showPomodoro = true;
        overlay_.pomodoroRunning = pomoRunning_;
        overlay_.pomodoroBreak = pomoBreak_;
        overlay_.pomodoroCompleted = pomoCompleted_;
        overlay_.pomodoroCompact = cfgBool(*pomoPlugin_, "compact", false);
        overlay_.pomodoroPulse = pomoPulse_;
        overlay_.pomodoroPosition = cfgStr(*pomoPlugin_, "position", "top-right");
        overlay_.pomodoroMode = pomoMode_;
        overlay_.pomodoroColor = parseHexColorRGB(cfgStr(*pomoPlugin_, "accentColor", "#B45309"), {180, 83, 9});
        overlay_.pomodoroDrawerOpen = pomoDrawerOpen_;
        overlay_.pomodoroEditBreak = (pomoMode_ == "pomodoro") ? pomoEditBreak_ : false;
        overlay_.pomodoroEditMinutes = currentPomodoroEditMinutes();
        overlay_.pomodoroAlertActive = pomoAlertActive_;
        if (pomoAlertActive_) {
            if (pomoAlertElapsed_ < kAlertPulseTotalSec) {
                constexpr float kTwoPi = 6.283185307f;
                overlay_.pomodoroAlertPhase = 0.5f + 0.5f * std::cos(kTwoPi * (pomoAlertElapsed_ / kAlertPulseCycleSec));
            } else {
                // Completed 3 breathing cycles: settle on steady highlight to avoid continuous idle redraws.
                overlay_.pomodoroAlertPhase = 1.0f;
            }
            if (pomoAlertSourceMode_ == "countdown") {
                overlay_.pomodoroAlertText = kuro_i18n::tr("倒计时完成", "Countdown Done", "Таймер завершён");
                overlay_.pomodoroAlertActionText = kuro_i18n::tr("再来一次", "Repeat", "Повтор");
            } else if (!pomoAlertFinishedBreak_) {
                overlay_.pomodoroAlertText = kuro_i18n::tr("专注完成 · 休息一下", "Focus Done · Take a Break", "Фокус готов · Перерыв");
                overlay_.pomodoroAlertActionText = kuro_i18n::tr("开始休息", "Start Break", "Перерыв");
            } else {
                overlay_.pomodoroAlertText = kuro_i18n::tr("休息结束 · 开始专注", "Break Over · Start Focus", "Перерыв всё · Фокус");
                overlay_.pomodoroAlertActionText = kuro_i18n::tr("开始专注", "Start Focus", "Фокус");
            }
            if (pomoAlertAutoCountdown_ > 0.0f) {
                int secLeft = std::max(1, (int)std::ceil(pomoAlertAutoCountdown_));
                overlay_.pomodoroAlertActionText += " (" + std::to_string(secLeft) + "s)";
            }
        } else {
            overlay_.pomodoroAlertPhase = 0.0f;
            overlay_.pomodoroAlertText.clear();
            overlay_.pomodoroAlertActionText.clear();
        }

        if (pomoMode_ == "pomodoro" && pomoEditBreak_) {
            overlay_.pomodoroPresets[0] = 5;
            overlay_.pomodoroPresets[1] = 10;
            overlay_.pomodoroPresets[2] = 15;
            overlay_.pomodoroPresets[3] = 30;
        } else {
            overlay_.pomodoroPresets[0] = 15;
            overlay_.pomodoroPresets[1] = 25;
            overlay_.pomodoroPresets[2] = 45;
            overlay_.pomodoroPresets[3] = 60;
        }

        int displaySec = (pomoMode_ == "stopwatch") ? (int)std::floor(pomoElapsedSec_) : (int)std::ceil(std::max(0.0, pomoRemainingSec_));
        int h = displaySec / 3600;
        int m = (displaySec % 3600) / 60;
        int s = displaySec % 60;
        char buf[32];
        if (h > 0) std::snprintf(buf, sizeof buf, "%d:%02d:%02d", h, m, s);
        else std::snprintf(buf, sizeof buf, "%02d:%02d", m, s);
        overlay_.pomodoroTimeText = buf;

        if (pomoMode_ == "stopwatch") {
            overlay_.pomodoroPhaseText = kuro_i18n::tr("秒表", "STOPWATCH", "СЕКУНД.");
            overlay_.pomodoroProgress = std::fmod((float)pomoElapsedSec_, 60.0f) / 60.0f;
        } else if (pomoMode_ == "countdown") {
            overlay_.pomodoroPhaseText = pomoCompleted_
                ? kuro_i18n::tr("已完成", "DONE", "ГОТОВО")
                : kuro_i18n::tr("倒计时", "TIMER", "ТАЙМЕР");
            overlay_.pomodoroProgress = pomoDurationSec_ > 0.0 ? (float)std::clamp(1.0 - pomoRemainingSec_ / pomoDurationSec_, 0.0, 1.0) : 0.0f;
        } else {
            overlay_.pomodoroPhaseText = pomoAlertActive_
                ? kuro_i18n::tr("时间到", "TIME UP", "ГОТОВО")
                : (pomoBreak_
                    ? kuro_i18n::tr("休息中", "BREAK", "ПЕРЕРЫВ")
                    : (pomoRunning_ ? kuro_i18n::tr("专注中", "FOCUS", "ФОКУС") : kuro_i18n::tr("番茄钟", "POMO", "ПОМО")));
            overlay_.pomodoroProgress = pomoDurationSec_ > 0.0 ? (float)std::clamp(1.0 - pomoRemainingSec_ / pomoDurationSec_, 0.0, 1.0) : 0.0f;
        }

        // Compute logical 360x320 bounds for interactive click & wheel hit-testing
        float w = overlay_.pomodoroCompact ? 88.0f : 108.0f;
        float hBox = overlay_.pomodoroCompact ? 34.0f : 44.0f;
        float margin = 10.0f;
        bool isLeft = (overlay_.pomodoroPosition == "top-left" || overlay_.pomodoroPosition == "bottom-left");
        bool isBottom = (overlay_.pomodoroPosition == "bottom-left" || overlay_.pomodoroPosition == "bottom-right");
        float bx = isLeft ? margin : (360.0f - w - margin);
        float by = isBottom ? (320.0f - hBox - margin) : margin;
        float modeW = 30.0f;
        float resetW = 22.0f;
        float midW = std::max(24.0f, w - modeW - resetW);
        float timeH = hBox * 0.54f;

        overlay_.pomodoroBounds = {bx, by, w, hBox};
        overlay_.pomodoroModeBtn = {bx, by, modeW, hBox};
        overlay_.pomodoroTimeBtn = {bx + modeW, by, midW, timeH};
        overlay_.pomodoroToggleBtn = {bx + modeW, by + timeH, midW, hBox - timeH};
        overlay_.pomodoroResetBtn = {bx + w - resetW, by, resetW, hBox};

        if (overlay_.pomodoroAlertActive) {
            float aw = 176.0f;
            float ah = 44.0f;
            float ax = isLeft ? bx : (bx + w - aw);
            ax = std::clamp(ax, 6.0f, 360.0f - aw - 6.0f);
            float ay = isBottom ? (by - ah - 5.0f) : (by + hBox + 5.0f);
            ay = std::clamp(ay, 6.0f, 320.0f - ah - 6.0f);
            overlay_.pomodoroAlertBounds = {ax, ay, aw, ah};
            overlay_.pomodoroAlertDismissBtn = {ax + aw - 20.0f, ay + 4.0f, 16.0f, 16.0f};
            overlay_.pomodoroAlertPrimaryBtn = {ax + 8.0f, ay + 23.0f, aw - 16.0f, 17.0f};
        } else {
            overlay_.pomodoroAlertBounds = {};
            overlay_.pomodoroAlertDismissBtn = {};
            overlay_.pomodoroAlertPrimaryBtn = {};
        }

        if (overlay_.pomodoroDrawerOpen) {
            float dw = 148.0f;
            float dh = 56.0f;
            float dx = isLeft ? bx : (bx + w - dw);
            dx = std::clamp(dx, 6.0f, 360.0f - dw - 6.0f);
            float dy = isBottom ? (by - dh - 5.0f) : (by + hBox + 5.0f);
            dy = std::clamp(dy, 6.0f, 320.0f - dh - 6.0f);
            overlay_.pomodoroDrawerBounds = {dx, dy, dw, dh};
            if (pomoMode_ == "pomodoro") {
                overlay_.pomodoroTargetToggleBtn = {dx + 6.0f, dy + 6.0f, 44.0f, 20.0f};
                overlay_.pomodoroMinusBtn = {dx + 54.0f, dy + 6.0f, 26.0f, 20.0f};
                overlay_.pomodoroPlusBtn = {dx + 116.0f, dy + 6.0f, 26.0f, 20.0f};
            } else {
                overlay_.pomodoroTargetToggleBtn = {};
                overlay_.pomodoroMinusBtn = {dx + 6.0f, dy + 6.0f, 32.0f, 20.0f};
                overlay_.pomodoroPlusBtn = {dx + 110.0f, dy + 6.0f, 32.0f, 20.0f};
            }
            for (int i = 0; i < 4; ++i) {
                overlay_.pomodoroPresetBtns[i] = {dx + 6.0f + i * 35.0f, dy + 30.0f, 31.0f, 20.0f};
            }
        }
        overlay_.hasAnyOverlay = true;
    }

    void spawnComboParticles(int count, const std::string& theme, bool isLeft) {
        static constexpr size_t kMaxParticles = 64;
        if (particles_.size() >= kMaxParticles) return;
        std::uniform_real_distribution<float> rx(-34.0f, 34.0f);
        std::uniform_real_distribution<float> rvx(-46.0f, 46.0f);
        std::uniform_real_distribution<float> rvy(-88.0f, -32.0f);
        std::uniform_real_distribution<float> rsz(2.4f, 5.0f);
        std::uniform_real_distribution<float> rlife(0.45f, 0.85f);
        std::uniform_real_distribution<float> rrot(0.0f, 6.283185f);
        std::uniform_real_distribution<float> rvrot(-4.5f, 4.5f);

        static const ColorRGB starlightCols[3] = {{245, 158, 11}, {253, 224, 71}, {254, 240, 138}};
        static const ColorRGB neonCols[3]      = {{56, 189, 248}, {232, 121, 249}, {52, 211, 153}};
        static const ColorRGB sakuraCols[3]    = {{244, 114, 182}, {251, 207, 232}, {253, 164, 175}};
        static const ColorRGB emberCols[3]     = {{249, 115, 22}, {239, 68, 68}, {251, 191, 36}};

        const ColorRGB* pal = starlightCols;
        uint8_t shape = 0; // star
        if (theme == "neon") { pal = neonCols; shape = 1; }
        else if (theme == "sakura") { pal = sakuraCols; shape = 2; }
        else if (theme == "ember") { pal = emberCols; shape = 3; }

        float baseX = isLeft ? 156.0f : 212.0f;
        float baseY = 236.0f;
        for (int i = 0; i < count && particles_.size() < kMaxParticles; ++i) {
            SparkParticle sp;
            sp.x = baseX + rx(rng_);
            sp.y = baseY + (rx(rng_) * 0.25f);
            sp.vx = rvx(rng_) * (shape == 2 ? 0.72f : (shape == 3 ? 1.25f : 1.0f));
            sp.vy = rvy(rng_) * (shape == 2 ? 0.65f : (shape == 3 ? 1.15f : 1.0f));
            sp.size = rsz(rng_);
            sp.age = 0.0f;
            sp.life = rlife(rng_) * (shape == 2 ? 1.25f : 1.0f);
            sp.color = pal[i % 3];
            sp.shape = shape;
            sp.rot = (shape == 3) ? std::atan2(sp.vy, sp.vx) : rrot(rng_);
            sp.vrot = rvrot(rng_);
            particles_.push_back(sp);
        }
    }
};

} // namespace kuro_plugin
