#include <gtk/gtk.h>
#include <gdk/gdk.h>
#include <gdk/gdkx.h>
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xutil.h>
#ifdef None
#undef None
#endif
#include <cairo.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits.h>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <vector>
#include <initializer_list>
#include <algorithm>
#include <unistd.h>
#include "KeyMap.hpp"
#include "../../shared/UpdateVerify.hpp"
#include "../../shared/ObsGaze.hpp"
#include "../../shared/UiLanguage.hpp"
#include "InputEngine.hpp"
#include "CatPhysics.hpp"
#include "GamepadInput.hpp"
#include "CatRenderer.hpp"
#include "SkinLibrary.hpp"
#include "KeySoundPlayer.hpp"
#include "PasswordFocus.hpp"
#include "../../shared/MusicPlayers.hpp"
#include "../../shared/PluginRuntime.hpp"
#include "../../shared/AssetDrop.hpp"
#include "../../shared/RewardQrPng.hpp"
#include "PluginOverlay.hpp"

#include <sys/stat.h>
#include <sys/file.h>
#include <sys/types.h>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <csignal>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <glib-unix.h>

#define KUROCAT_VERSION_STR "1.9.2"
static constexpr const char* APP_VERSION = KUROCAT_VERSION_STR;
// Other KuroCat builds scan installed binaries for this marker (see readBinaryVersion) to find the
// newest copy WITHOUT executing it. Always derived from KUROCAT_VERSION_STR.
__attribute__((used)) static const char kVersionMarker[] = "KUROCAT_VERSION=" KUROCAT_VERSION_STR;
// Release page shown when an update cannot be installed automatically. The in-app updater only
// installs a tarball whose SHA-256 matches the digest GitHub publishes for the release asset
// (see shared/UpdateVerify.hpp); the kurocat.cc mirror is just a faster place to fetch the same bytes.
static constexpr const char* UPDATE_PAGE_URL = "https://github.com/chanke17/KuroCat/releases/latest";
static constexpr const char* UPDATE_MIRROR_PAGE_URL = kuro_update::MIRROR_PAGE_URL;
#if defined(__aarch64__) || defined(_M_ARM64)
static constexpr const char* UPDATE_ASSET_NAME = "KuroCat-Linux-arm64.tar.gz";
#else
static constexpr const char* UPDATE_ASSET_NAME = "KuroCat-Linux-x86_64.tar.gz";
#endif

// UI strings for the current language (settings.language, mirrored into kuro_i18n::currentLanguage()).
static inline const char* T(const char* zh, const char* en, const char* ru) { return kuro_i18n::tr(zh, en, ru); }
static inline std::string TS(const std::string& zh, const std::string& en, const std::string& ru) {
    switch (kuro_i18n::currentLanguage()) {
        case kuro_i18n::LANG_EN: return en;
        case kuro_i18n::LANG_RU: return ru;
        default: return zh;
    }
}

struct LinuxApp {
    GtkWidget* window = nullptr;
    GtkWidget* drawArea = nullptr;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    GtkStatusIcon* trayIcon = nullptr;
    G_GNUC_END_IGNORE_DEPRECATIONS

    CatSettings settings;
    InputEngine input;
    KeySoundPlayer keySound;
    PasswordFocus passwordFocus;
    CatPhysics physics;
    LinuxGamepadInput gamepadInput;
    GtkWidget* gamepadPrompt = nullptr;
    std::string gamepadID;
    bool gamepadDeferred = false;
    SkinLibrary skins;
    KeyboardSkinLibrary kbLibrary;
    kuro_plugin::PluginLibrary plugins;
    kuro_plugin::PluginRuntime pluginRuntime;
    double lastPluginAppCheck = 0.0;
    bool pluginAppFocusDirty = true;
    bool x11AppFocusFilterInstalled = false;
    Atom x11NetActiveAtom = 0;
    Window lastActiveX11Window = 0;
    bool hasLastActiveX11Window = false;
    kuro_drop::DropHoverState dropHoverState;
    GdkDragContext* activeDragCtx = nullptr;
    bool dragHoverQueried = false;
    bool dragPendingDrop = false;
    std::string lastPluginSkinId;
    std::string lastPluginSkinName;

    GtkWidget* settingsWindow = nullptr;
    GtkWidget* setHeaderSubLabel = nullptr;
    GtkWidget* setCoatCombo = nullptr;
    GtkWidget* setDeleteSkinBtn = nullptr;
    GtkWidget* setBatchSkinsBtn = nullptr;
    GtkWidget* setEyeCombo = nullptr;
    GtkWidget* setKbCombo = nullptr;
    GtkWidget* setDeleteKbBtn = nullptr;
    GtkWidget* setMarqueeChk = nullptr;
    GtkWidget* setMarqueeModeCombo = nullptr;
    GtkWidget* setScaleSlider = nullptr;
    GtkWidget* setScaleLabel = nullptr;
    GtkWidget* setRotSlider = nullptr;
    GtkWidget* setRotLabel = nullptr;
    GtkWidget* setFlipChk = nullptr;
    GtkWidget* setOutlineChk = nullptr;
    GtkWidget* setOutlinePresetBtns[kuro_outline::kPresetCount] = {};
    GtkWidget* setOutlineColorBtn = nullptr;
    GtkWidget* setAlwaysHuntChk = nullptr;
    GtkWidget* setKeyBadgesChk = nullptr;
    GtkWidget* setMouseBadgesChk = nullptr;
    GtkWidget* setLegendsChk = nullptr;
    GtkWidget* setSkinSwapChk = nullptr;
    GtkWidget* setTypingLimbCombo = nullptr;
    GtkWidget* setDragAnimChk = nullptr;
    GtkWidget* setAngerChk = nullptr;
    GtkWidget* setPetChk = nullptr;
    GtkWidget* setKeySoundCombo = nullptr;
    GtkWidget* setKeySoundVolume = nullptr;
    GtkWidget* setPurrCombo = nullptr;
    GtkWidget* setGamepadCombo = nullptr;
    GtkWidget* setLevelKeyboardChk = nullptr;
    GtkWidget* setTabletCombo = nullptr;
    GtkWidget* setTopmostChk = nullptr;
    GtkWidget* setAutohideChk = nullptr;
    GtkWidget* setAutoHeadphonesChk = nullptr;
    GtkWidget* setClickThroughChk = nullptr;
    GtkWidget* setAutostartChk = nullptr;
    GtkWidget* setHighFpsChk = nullptr;
    GtkWidget* setObsCombo = nullptr;
    GtkWidget* setObsHideChk = nullptr;
    GtkWidget* setLangCombo = nullptr;
    bool settingsUpdating = false;
    GtkWidget* permissionHintDialog = nullptr;
    GtkWidget* permissionHintStatusLabel = nullptr;
    GtkWidget* permissionHintDeclineChk = nullptr;

    bool isVisible = true;
    bool hiddenByFullscreen = false;
    double lastFullscreenCheck = 0.0;
    bool isDragging = false;
    int activeResizeCorner = -1;
    double resizeAnchorX = 0.0, resizeAnchorY = 0.0;
    bool isRotating = false;
    bool rotateMoved = false;
    double rotateStartAngle = 0.0;
    float rotateStartDeg = 0.0f;
    bool clickThroughTemporarilyUnlocked = false;
    double dragStartRootX = 0.0, dragStartRootY = 0.0;
    double lastDragRootX = 0.0;
    double lastDragRootY = 0.0;
    int dragStartWinX = 0, dragStartWinY = 0;
    bool hasSavedObsPos = false;
    bool obsParkedOffscreen = false;
    int savedObsPosX = 0, savedObsPosY = 0;

    bool hasLastHover = false;
    Pt lastHoverCanvas = { 0.0f, 0.0f };
    std::string statsDay;
    int lastSavedPetSessions = 0;
    float pinchStartScale = 1.0f;
    GtkGesture* zoomGesture = nullptr;
    double lastTickTime = 0.0;

    std::string availableUpdateVersion;
    std::string availableUpdateUrl;
    std::string availableUpdateSha256; // GitHub-published SHA-256 of UPDATE_ASSET_NAME; empty = notify only
    std::string availableUpdateGithubPath;
    std::string availableUpdateMirrorPath;
    bool isUpdating = false;
    bool isCheckingUpdates = false;
    bool pendingManualUpdateCheck = false;

    // Cached window geometry (updated from configure-event). Querying it from the X server every
    // frame cost several synchronous round-trips per frame.
    int winX = 0, winY = 0, winW = 360, winH = 320;
    double lastGeometryRefresh = 0.0;
};

static LinuxApp* g_app = nullptr;
static int g_lockFd = -1;
static guint g_frameIntervalMs = 0;
static guint g_frameSourceId = 0;
static void scheduleFrames(guint intervalMs);

// MARK: - Versions of installed copies / single instance

static int versionToNumber(const std::string& v) {
    int parts[3] = { 0, 0, 0 };
    int idx = 0;
    for (char c : v) {
        if (c >= '0' && c <= '9') parts[idx] = parts[idx] * 10 + (c - '0');
        else if (c == '.') { if (++idx >= 3) break; }
        else if (c != 'v' && c != 'V') break;
    }
    return parts[0] * 10000 + parts[1] * 100 + parts[2];
}

/// Reads the version baked into a kurocat binary without running it (0 = unknown / not kurocat).
/// New builds carry "KUROCAT_VERSION=x.y.z"; builds up to 1.3.2 only contain "KuroCat/x.y.z"
/// (their HTTP User-Agent).
static int readBinaryVersion(const std::string& path) {
    struct stat st{};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 64 * 1024 * 1024) return 0;
    std::ifstream f(path, std::ios::binary);
    if (!f) return 0;
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto scan = [&](const std::string& needle) -> int {
        size_t pos = 0;
        while ((pos = data.find(needle, pos)) != std::string::npos) {
            size_t p = pos + needle.size();
            if (p < data.size() && std::isdigit((unsigned char)data[p])) {
                size_t e = p;
                while (e < data.size() && (std::isdigit((unsigned char)data[e]) || data[e] == '.')) e++;
                return versionToNumber(data.substr(p, e - p));
            }
            pos = p;
        }
        return 0;
    };
    int v = scan(std::string("KUROCAT_") + "VERSION=");
    if (v == 0) v = scan(std::string("KuroCat") + "/");
    return v;
}

static std::string homeDir() {
    const char* home = std::getenv("HOME");
    return std::string(home && home[0] ? home : "/tmp");
}

static std::string userLocalBinPath() {
    return homeDir() + "/.local/bin/kurocat";
}

static std::string resolvedPath(const std::string& p) {
    char buf[PATH_MAX] = {0};
    if (realpath(p.c_str(), buf)) return std::string(buf);
    return p;
}

/// Password-free updates install into ~/.local/bin while a .deb copy may still sit in /usr/bin
/// (and vice-versa after a later .deb upgrade). Whatever launcher was used — menu entry,
/// autostart, terminal — always run the NEWEST installed copy, so an old copy can't keep
/// popping up "new version available" after the user already updated.
static void redirectToNewestInstalledCopy(char** argv) {
    char selfBuf[PATH_MAX] = {0};
    ssize_t n = readlink("/proc/self/exe", selfBuf, sizeof(selfBuf) - 1);
    std::string self = n > 0 ? std::string(selfBuf, (size_t)n) : std::string();
    int best = versionToNumber(APP_VERSION);
    std::string bestPath;
    const std::string candidates[] = { userLocalBinPath(), "/usr/bin/kurocat", "/usr/local/bin/kurocat" };
    for (const auto& c : candidates) {
        if (access(c.c_str(), X_OK) != 0) continue;
        std::string real = resolvedPath(c);
        if (real == self) continue;
        int v = readBinaryVersion(real);
        if (v > best) { best = v; bestPath = real; }
    }
    if (bestPath.empty()) return;
    setenv("KUROCAT_NO_REDIRECT", "1", 1);
    execv(bestPath.c_str(), argv);
    // exec failed: keep running this copy
}

static std::string lockFilePath() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    std::string dir = (rt && rt[0] && access(rt, W_OK) == 0) ? std::string(rt) : std::string("/tmp");
    return dir + "/kurocat-" + std::to_string((long)getuid()) + ".lock";
}

static bool waitForPidExit(pid_t pid, int timeoutMs) {
    for (int waited = 0; waited <= timeoutMs; waited += 100) {
        if (kill(pid, 0) != 0 && errno == ESRCH) return true;
        usleep(100 * 1000);
    }
    return false;
}

/// Builds <= 1.3.2 had no single-instance lock at all, so a freshly installed version would run
/// NEXT to the old one (two cats, and the old one still nagging about updates). Find them via
/// /proc (same user, process name "kurocat") and stop them.
static void terminateLegacyInstances() {
    pid_t self = getpid();
    uid_t uid = getuid();
    std::vector<pid_t> victims;
    if (DIR* d = opendir("/proc")) {
        while (struct dirent* ent = readdir(d)) {
            if (!std::isdigit((unsigned char)ent->d_name[0])) continue;
            pid_t pid = (pid_t)std::atol(ent->d_name);
            if (pid <= 1 || pid == self) continue;
            std::string base = std::string("/proc/") + ent->d_name;
            struct stat st{};
            if (stat(base.c_str(), &st) != 0 || st.st_uid != uid) continue;
            std::ifstream comm(base + "/comm");
            std::string name;
            std::getline(comm, name);
            if (name == "kurocat") victims.push_back(pid);
        }
        closedir(d);
    }
    for (pid_t v : victims) kill(v, SIGTERM);
    for (pid_t v : victims) {
        if (!waitForPidExit(v, 3000)) kill(v, SIGKILL);
    }
}

static bool claimLock(int fd) {
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) return false;
    std::string content = std::to_string((long)getpid()) + " " + std::to_string(versionToNumber(APP_VERSION)) + "\n";
    if (ftruncate(fd, 0) == 0) {
        ssize_t w = pwrite(fd, content.data(), content.size(), 0);
        (void)w;
    }
    g_lockFd = fd;
    return true;
}

/// Returns false when this process should exit because an equal/newer KuroCat is already running
/// (that one is woken up instead: shown again, click-through cancelled, menu opened).
static bool acquireSingleInstance() {
    int fd = open(lockFilePath().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return true; // can't lock (odd /tmp setup): never block startup over it
    if (claimLock(fd)) {
        terminateLegacyInstances();
        return true;
    }
    char buf[64] = {0};
    ssize_t r = pread(fd, buf, sizeof(buf) - 1, 0);
    (void)r;
    long otherPid = 0;
    int otherVer = 0;
    std::sscanf(buf, "%ld %d", &otherPid, &otherVer);
    if (otherPid <= 0 || otherVer >= versionToNumber(APP_VERSION)) {
        if (otherPid > 0) kill((pid_t)otherPid, SIGUSR1);
        close(fd);
        return false;
    }
    kill((pid_t)otherPid, SIGTERM); // older KuroCat: replace it
    for (int i = 0; i < 50; ++i) {
        usleep(100 * 1000);
        if (claimLock(fd)) {
            terminateLegacyInstances();
            return true;
        }
    }
    kill((pid_t)otherPid, SIGUSR1);
    close(fd);
    return false;
}

static void releaseSingleInstance() {
    if (g_lockFd >= 0) {
        close(g_lockFd);
        g_lockFd = -1;
    }
}

// MARK: - Launch at Login (Freedesktop XDG Autostart: Ubuntu/Debian/Deepin/统信 UOS/KDE/GNOME)

static std::string getAutostartDir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') return std::string(xdg) + "/autostart";
    const char* home = std::getenv("HOME");
    return std::string(home ? home : "/tmp") + "/.config/autostart";
}

static std::string getAutostartFilePath() {
    return getAutostartDir() + "/kurocat.desktop";
}

static std::string getSelfExePath() {
    char buf[PATH_MAX] = {0};
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        return std::string(buf);
    }
    return "kurocat";
}

static bool isAutoStartEnabled() {
    return access(getAutostartFilePath().c_str(), F_OK) == 0;
}

static bool setAutoStartEnabled(bool enable) {
    std::string path = getAutostartFilePath();
    if (!enable) {
        std::remove(path.c_str());
        return true;
    }
    std::string dir = getAutostartDir();
    g_mkdir_with_parents(dir.c_str(), 0755);
    std::string exe = getSelfExePath();
    std::ofstream f(path);
    if (!f.is_open()) return false;
    f << "[Desktop Entry]\n"
      << "Type=Application\n"
      << "Name=KuroCat\n"
      << "Name[zh_CN]=KuroCat 黑猫桌宠\n"
      << "Name[ru]=KuroCat — питомец-котик\n"
      << "Comment=Native desktop keyboard & mouse cat pet\n"
      << "Comment[ru]=Котик на рабочем столе, который реагирует на клавиатуру и мышь\n"
      << "Exec=\"" << exe << "\"\n"
      << "Icon=kurocat\n"
      << "Terminal=false\n"
      << "X-GNOME-Autostart-enabled=true\n";
    return f.good();
}

static const SkinSpec& activeSkin(const LinuxApp& app);

static void updateInputShape(LinuxApp& app) {
    if (!app.window || !gtk_widget_get_realized(app.window)) return;
    if (app.settings.isEditMode) {
        gtk_widget_input_shape_combine_region(app.window, nullptr);
        return;
    }
    if (app.settings.obsCaptureMode > 0 && app.settings.obsHideDesktop) {
        cairo_region_t* empty = cairo_region_create();
        gtk_widget_input_shape_combine_region(app.window, empty);
        cairo_region_destroy(empty);
        return;
    }
    if (app.settings.fullClickThrough && !app.clickThroughTemporarilyUnlocked) {
        cairo_region_t* reg = cairo_region_create();
        if (app.pluginRuntime.hasActivePlugins() && app.pluginRuntime.overlay().showPomodoro) {
            float s = app.settings.scale;
            const auto& ov = app.pluginRuntime.overlay();
            const auto& b = ov.pomodoroBounds;
            cairo_rectangle_int_t pBox = {
                (int)std::floor(b.x * s), (int)std::floor(b.y * s),
                (int)std::ceil(b.w * s), (int)std::ceil(b.h * s)
            };
            cairo_region_union_rectangle(reg, &pBox);
            if (ov.pomodoroDrawerOpen && ov.pomodoroDrawerBounds.w > 0.0f && ov.pomodoroDrawerBounds.h > 0.0f) {
                const auto& d = ov.pomodoroDrawerBounds;
                cairo_rectangle_int_t dBox = {
                    (int)std::floor(d.x * s), (int)std::floor(d.y * s),
                    (int)std::ceil(d.w * s), (int)std::ceil(d.h * s)
                };
                cairo_region_union_rectangle(reg, &dBox);
            }
            if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f && ov.pomodoroAlertBounds.h > 0.0f) {
                const auto& a = ov.pomodoroAlertBounds;
                cairo_rectangle_int_t aBox = {
                    (int)std::floor(a.x * s), (int)std::floor(a.y * s),
                    (int)std::ceil(a.w * s), (int)std::ceil(a.h * s)
                };
                cairo_region_union_rectangle(reg, &aBox);
            }
        }
        gtk_widget_input_shape_combine_region(app.window, reg);
        cairo_region_destroy(reg);
        return;
    }

    // Smart per-area input mask: transparent corners pass clicks straight through,
    // while the cat head/body & mini keyboard remain interactive for petting, dragging & right-click!
    float s = app.settings.scale;
    cairo_region_t* reg = cairo_region_create();
    if (std::fabs(app.settings.rotationDeg) > 1.0f) {
        cairo_rectangle_int_t rotBox = { (int)(28 * s), (int)(24 * s), (int)(304 * s), (int)(272 * s) };
        cairo_region_union_rectangle(reg, &rotBox);
    } else if (activeSkin(app).renderStyle == SkinRenderStyle::Douni || activeSkin(app).renderStyle == SkinRenderStyle::Beagle) {
        int headX = app.settings.flipHorizontal ? (int)(32 * s) : (int)(168 * s);
        cairo_rectangle_int_t headBox = { headX, (int)(64 * s), (int)(160 * s), (int)(120 * s) };
        cairo_rectangle_int_t bodyBox = { (int)(20 * s), (int)(116 * s), (int)(320 * s), (int)(168 * s) };
        cairo_region_union_rectangle(reg, &headBox);
        cairo_region_union_rectangle(reg, &bodyBox);
    } else {
        cairo_rectangle_int_t catBox = {
            (int)(128 * s), (int)(72 * s), (int)(116 * s), (int)(172 * s)
        };
        cairo_rectangle_int_t kbBox = {
            (int)(56 * s), (int)(230 * s), (int)(242 * s), (int)(72 * s)
        };
        cairo_region_union_rectangle(reg, &catBox);
        if (app.physics.holdsGamepad() && activeSkin(app).supportsGamepad()) {
            float x = app.settings.flipHorizontal ? CatPhysics::CanvasWidth - kurorig::SeatX : kurorig::SeatX;
            constexpr float padding = 10.0f; // breathing and body shift
            cairo_rectangle_int_t gamepadBox = {
                (int)((x - kurorig::GamepadHitHalfWidth - padding) * s),
                (int)((kurorig::GamepadCenterY + kurorig::GamepadHitTop - padding) * s),
                (int)((2 * (kurorig::GamepadHitHalfWidth + padding)) * s),
                (int)((kurorig::GamepadHitBottom - kurorig::GamepadHitTop + 2 * padding) * s)
            };
            cairo_region_union_rectangle(reg, &gamepadBox);
        } else {
            cairo_region_union_rectangle(reg, &kbBox);
        }
    }
    if (app.pluginRuntime.hasActivePlugins() && app.pluginRuntime.overlay().showPomodoro) {
        const auto& ov = app.pluginRuntime.overlay();
        const auto& b = ov.pomodoroBounds;
        cairo_rectangle_int_t pBox = {
            (int)std::floor(b.x * s), (int)std::floor(b.y * s),
            (int)std::ceil(b.w * s), (int)std::ceil(b.h * s)
        };
        cairo_region_union_rectangle(reg, &pBox);
        if (ov.pomodoroDrawerOpen && ov.pomodoroDrawerBounds.w > 0.0f && ov.pomodoroDrawerBounds.h > 0.0f) {
            const auto& d = ov.pomodoroDrawerBounds;
            cairo_rectangle_int_t dBox = {
                (int)std::floor(d.x * s), (int)std::floor(d.y * s),
                (int)std::ceil(d.w * s), (int)std::ceil(d.h * s)
            };
            cairo_region_union_rectangle(reg, &dBox);
        }
        if (ov.pomodoroAlertActive && ov.pomodoroAlertBounds.w > 0.0f && ov.pomodoroAlertBounds.h > 0.0f) {
            const auto& a = ov.pomodoroAlertBounds;
            cairo_rectangle_int_t aBox = {
                (int)std::floor(a.x * s), (int)std::floor(a.y * s),
                (int)std::ceil(a.w * s), (int)std::ceil(a.h * s)
            };
            cairo_region_union_rectangle(reg, &aBox);
        }
    }
    gtk_widget_input_shape_combine_region(app.window, reg);
    cairo_region_destroy(reg);
}

static void getDefaultOrigin(int w, int h, int& outX, int& outY) {
    GdkDisplay* dpy = gdk_display_get_default();
    GdkMonitor* mon = dpy ? gdk_display_get_primary_monitor(dpy) : nullptr;
    if (!mon && dpy) mon = gdk_display_get_monitor(dpy, 0);
    GdkRectangle geo = { 0, 0, 1440, 900 };
    if (mon) gdk_monitor_get_workarea(mon, &geo);
    outX = geo.x + geo.width - w - 24;
    outY = geo.y + geo.height - h - 16;
}

static std::vector<obsgaze::Rect> collectMonitorRects() {
    std::vector<obsgaze::Rect> monitors;
    GdkDisplay* dpy = gdk_display_get_default();
    if (!dpy) return monitors;
    int count = gdk_display_get_n_monitors(dpy);
    for (int i = 0; i < count; ++i) {
        if (GdkMonitor* mon = gdk_display_get_monitor(dpy, i)) {
            GdkRectangle geo = {};
            gdk_monitor_get_geometry(mon, &geo);
            if (geo.width > 0 && geo.height > 0) {
                monitors.push_back({ geo.x, geo.y, geo.x + geo.width, geo.y + geo.height });
            }
        }
    }
    return monitors;
}

static obsgaze::Rect resolveLogicalDesktopRect(const LinuxApp& app, int w, int h) {
    int defX = 0, defY = 0;
    getDefaultOrigin(w, h, defX, defY);
    const int savedX = app.hasSavedObsPos ? app.savedObsPosX : app.settings.posX;
    const int savedY = app.hasSavedObsPos ? app.savedObsPosY : app.settings.posY;
    return obsgaze::resolveLogicalDesktopRect(
        savedX, savedY, w, h, collectMonitorRects(),
        { defX, defY, defX + w, defY + h }, 40);
}

static void applyOBSMode(LinuxApp& app) {
    if (!app.window) return;
    bool obsOn = (app.settings.obsCaptureMode > 0);
    bool hideDesk = (obsOn && app.settings.obsHideDesktop);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(app.window), !obsOn);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(app.window), !obsOn);
    if (hideDesk) {
        app.settings.isEditMode = false;
        app.isDragging = false;
        app.isRotating = false;
        app.activeResizeCorner = -1;
        if (!app.obsParkedOffscreen) {
            int gx = 0, gy = 0;
            gtk_window_get_position(GTK_WINDOW(app.window), &gx, &gy);
            const auto monitors = collectMonitorRects();
            const obsgaze::Rect cur{ gx, gy, gx + std::max(1, app.winW), gy + std::max(1, app.winH) };
            if (monitors.empty() || obsgaze::rectVisibleOnAnyMonitor(cur, monitors, 40)) {
                app.savedObsPosX = gx;
                app.savedObsPosY = gy;
                app.settings.posX = gx;
                app.settings.posY = gy;
            } else {
                obsgaze::Rect logical = resolveLogicalDesktopRect(app, app.winW, app.winH);
                app.savedObsPosX = logical.left;
                app.savedObsPosY = logical.top;
                app.settings.posX = logical.left;
                app.settings.posY = logical.top;
            }
            app.hasSavedObsPos = true;
        }
        gtk_window_set_keep_above(GTK_WINDOW(app.window), FALSE);
        gtk_window_set_keep_below(GTK_WINDOW(app.window), TRUE);
        if (GdkWindow* gw = gtk_widget_get_window(app.window)) gdk_window_lower(gw);
        gtk_window_move(GTK_WINDOW(app.window), -10000, -10000);
        app.obsParkedOffscreen = true;
        if (app.isVisible) gtk_widget_show(app.window);
    } else {
        app.obsParkedOffscreen = false;
        gtk_window_set_keep_below(GTK_WINDOW(app.window), FALSE);
        gtk_window_set_keep_above(GTK_WINDOW(app.window), app.settings.alwaysOnTop ? TRUE : FALSE);
        if (app.hasSavedObsPos) {
            obsgaze::Rect dest = resolveLogicalDesktopRect(app, app.winW, app.winH);
            app.settings.posX = dest.left;
            app.settings.posY = dest.top;
            gtk_window_move(GTK_WINDOW(app.window), dest.left, dest.top);
            app.hasSavedObsPos = false;
        }
    }
    updateInputShape(app);
    gtk_widget_queue_draw(app.drawArea);
}

static bool isOtherWindowFullscreen(LinuxApp& app) {
    GdkDisplay* gdkDpy = gdk_display_get_default();
    if (!gdkDpy || !GDK_IS_X11_DISPLAY(gdkDpy)) return false;
    Display* dpy = gdk_x11_display_get_xdisplay(gdkDpy);
    if (!dpy) return false;
    static Atom netActive = 0;
    static Atom netWmState = 0;
    static Atom netWmFs = 0;
    if (!netActive) netActive = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
    if (!netWmState) netWmState = XInternAtom(dpy, "_NET_WM_STATE", True);
    if (!netWmFs) netWmFs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", True);
    if (!netActive || !netWmState || !netWmFs) return false;

    Atom actualType = 0;
    int actualFmt = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    gdk_x11_display_error_trap_push(gdkDpy);
    int activeStatus = XGetWindowProperty(dpy, DefaultRootWindow(dpy), netActive, 0, 1, False, XA_WINDOW,
                           &actualType, &actualFmt, &nitems, &bytesAfter, &prop);
    int activeError = gdk_x11_display_error_trap_pop(gdkDpy);
    if (activeError || activeStatus != Success || !prop || nitems == 0) {
        if (prop) XFree(prop);
        return false;
    }
    Window activeWin = *(Window*)prop;
    XFree(prop);
    if (!activeWin) return false;
    if (app.window) {
        if (GdkWindow* gw = gtk_widget_get_window(app.window)) {
            if (GDK_IS_X11_WINDOW(gw) && activeWin == gdk_x11_window_get_xid(gw)) return false;
        }
    }

    Atom stType = 0;
    int stFmt = 0;
    unsigned long stItems = 0, stAfter = 0;
    unsigned char* stProp = nullptr;
    gdk_x11_display_error_trap_push(gdkDpy);
    int stateStatus = XGetWindowProperty(dpy, activeWin, netWmState, 0, 32, False, XA_ATOM,
                           &stType, &stFmt, &stItems, &stAfter, &stProp);
    int stateError = gdk_x11_display_error_trap_pop(gdkDpy);
    if (stateError || stateStatus != Success || !stProp) {
        if (stProp) XFree(stProp);
        return false;
    }
    bool isFs = false;
    Atom* atoms = (Atom*)stProp;
    for (unsigned long i = 0; i < stItems; ++i) {
        if (atoms[i] == netWmFs) { isFs = true; break; }
    }
    XFree(stProp);
    return isFs;
}

static void applyWindowScaleAndPos(LinuxApp& app, bool anchorBottomCenter) {
    int newW = (int)std::round(CatPhysics::CanvasWidth * app.settings.scale);
    int newH = (int)std::round(CatPhysics::CanvasHeight * app.settings.scale);
    const bool obsHidden = (app.settings.obsCaptureMode > 0 && app.settings.obsHideDesktop);

    int x = app.settings.posX;
    int y = app.settings.posY;
    if (anchorBottomCenter && app.window) {
        obsgaze::Rect oldRect;
        if (obsHidden || app.obsParkedOffscreen) {
            oldRect = resolveLogicalDesktopRect(app, app.winW, app.winH);
        } else {
            int oldX = 0, oldY = 0, oldW = 0, oldH = 0;
            gtk_window_get_position(GTK_WINDOW(app.window), &oldX, &oldY);
            gtk_window_get_size(GTK_WINDOW(app.window), &oldW, &oldH);
            oldRect = { oldX, oldY, oldX + std::max(1, oldW), oldY + std::max(1, oldH) };
        }
        obsgaze::Rect anchored = obsgaze::anchorBottomCenterRect(oldRect, newW, newH);
        x = anchored.left;
        y = anchored.top;
    } else if (x == -99999 || y == -99999) {
        getDefaultOrigin(newW, newH, x, y);
    }

    const auto monitors = collectMonitorRects();
    if (!monitors.empty() && !obsgaze::rectVisibleOnAnyMonitor({ x, y, x + newW, y + newH }, monitors, 40)) {
        getDefaultOrigin(newW, newH, x, y);
    }

    // One-time rescue for users upgrading from v1.7.2 whose cat was parked past a screen edge.
    if (app.settings.lastSeenChangelogVersion == "1.7.2") {
        if (GdkDisplay* dpy = gdk_display_get_default()) {
            GdkMonitor* mon = gdk_display_get_monitor_at_point(dpy, x + newW / 2, y + newH / 2);
            if (!mon) mon = gdk_display_get_primary_monitor(dpy);
            if (!mon) mon = gdk_display_get_monitor(dpy, 0);
            if (mon) {
                GdkRectangle geo = {};
                gdk_monitor_get_workarea(mon, &geo);
                x = std::clamp(x, geo.x, std::max(geo.x, geo.x + geo.width - newW));
                y = std::clamp(y, geo.y, std::max(geo.y, geo.y + geo.height - newH));
            }
        }
    }

    app.settings.posX = x;
    app.settings.posY = y;
    gtk_window_resize(GTK_WINDOW(app.window), newW, newH);
    app.winW = newW;
    app.winH = newH;
    if (obsHidden) {
        app.savedObsPosX = x;
        app.savedObsPosY = y;
        app.hasSavedObsPos = true;
        gtk_window_set_keep_above(GTK_WINDOW(app.window), FALSE);
        gtk_window_set_keep_below(GTK_WINDOW(app.window), TRUE);
        if (GdkWindow* gw = gtk_widget_get_window(app.window)) gdk_window_lower(gw);
        gtk_window_move(GTK_WINDOW(app.window), -10000, -10000);
        app.obsParkedOffscreen = true;
    } else {
        app.obsParkedOffscreen = false;
        gtk_window_move(GTK_WINDOW(app.window), x, y);
        gtk_window_set_keep_below(GTK_WINDOW(app.window), FALSE);
        gtk_window_set_keep_above(GTK_WINDOW(app.window), app.settings.alwaysOnTop ? TRUE : FALSE);
    }
    updateInputShape(app);
    app.settings.save();
}

static void openUrlInBrowser(const std::string& url) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("xdg-open", "xdg-open", url.c_str(), nullptr);
        _exit(127);
    }
}

struct LinuxUpdateResult {
    bool ok = false;
    bool manual = false;
    bool hasUpdate = false;
    std::string latestTag;
    std::string releaseUrl;
    std::string notesZh;
    std::string notesEn;
    std::string notes;
    std::string sha256;
    std::string githubPath;
    std::string mirrorPath;
};

static void appendUtf8CodePoint(std::string& out, unsigned int cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

static bool parseHex4(const std::string& s, size_t pos, unsigned int& val) {
    if (pos + 4 > s.size()) return false;
    unsigned int acc = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = s[pos + i];
        acc <<= 4;
        if (c >= '0' && c <= '9') acc |= static_cast<unsigned int>(c - '0');
        else if (c >= 'a' && c <= 'f') acc |= static_cast<unsigned int>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') acc |= static_cast<unsigned int>(c - 'A' + 10);
        else return false;
    }
    val = acc;
    return true;
}

static std::string extractJsonField(const std::string& json, const char* fieldName) {
    std::string key = std::string("\"") + fieldName + "\"";
    auto isWs = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    size_t searchPos = 0;
    while (true) {
        size_t pos = json.find(key, searchPos);
        if (pos == std::string::npos) return "";
        searchPos = pos + key.size();
        size_t i = searchPos;
        while (i < json.size() && isWs(json[i])) ++i;
        if (i >= json.size() || json[i] != ':') continue;
        ++i;
        while (i < json.size() && isWs(json[i])) ++i;
        if (i >= json.size() || json[i] != '"') return "";
        ++i;

        std::string out;
        while (i < json.size()) {
            char c = json[i++];
            if (c == '"') return out;
            if (c == '\\') {
                if (i >= json.size()) break;
                char esc = json[i++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned int u1 = 0;
                        if (parseHex4(json, i, u1)) {
                            i += 4;
                            if (u1 >= 0xD800u && u1 <= 0xDBFFu &&
                                i + 6 <= json.size() && json[i] == '\\' && json[i + 1] == 'u') {
                                unsigned int u2 = 0;
                                if (parseHex4(json, i + 2, u2) && u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                                    i += 6;
                                    unsigned int cp = 0x10000u + (((u1 - 0xD800u) << 10) | (u2 - 0xDC00u));
                                    appendUtf8CodePoint(out, cp);
                                    break;
                                }
                            }
                            appendUtf8CodePoint(out, u1);
                        }
                        break;
                    }
                    default:
                        out.push_back(esc);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }
}

static std::string extractFirstJsonField(const std::string& json, std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        std::string v = extractJsonField(json, k);
        if (!v.empty()) return v;
    }
    return "";
}

static std::string formatReleaseNotes(const std::string& raw) {
    if (raw.empty()) return "";
    std::string norm;
    norm.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '\r') {
            norm.push_back('\n');
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
        } else {
            norm.push_back(c);
        }
    }
    auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    size_t start = 0;
    while (start < norm.size() && isSpace(norm[start])) ++start;
    size_t end = norm.size();
    while (end > start && isSpace(norm[end - 1])) --end;
    if (start >= end) return "";
    norm = norm.substr(start, end - start);

    const int maxLines = 16;
    const size_t maxBytes = 1200;
    int lineCount = 1;
    bool truncated = false;
    size_t cutPos = norm.size();
    for (size_t i = 0; i < norm.size(); ++i) {
        if (i >= maxBytes) {
            cutPos = i;
            // Back up to avoid splitting a multi-byte UTF-8 sequence.
            while (cutPos > 0 && (static_cast<unsigned char>(norm[cutPos]) & 0xC0u) == 0x80u) {
                --cutPos;
            }
            truncated = true;
            break;
        }
        if (norm[i] == '\n') {
            if (lineCount >= maxLines) {
                cutPos = i;
                truncated = true;
                break;
            }
            ++lineCount;
        }
    }
    std::string clamped = norm.substr(0, cutPos);
    while (!clamped.empty() && isSpace(clamped.back())) clamped.pop_back();
    if (truncated) clamped += "…";
    return clamped;
}

static bool isSemVerNewer(const std::string& lhs, const std::string& rhs) {
    auto parse = [](const std::string& v) {
        std::vector<int> parts;
        size_t i = 0;
        while (i < v.size() && (v[i] == 'v' || v[i] == 'V' || v[i] == ' ')) i++;
        int cur = 0; bool inNum = false;
        for (; i < v.size(); ++i) {
            if (v[i] >= '0' && v[i] <= '9') { cur = cur * 10 + (v[i] - '0'); inNum = true; }
            else if (v[i] == '.') { parts.push_back(inNum ? cur : 0); cur = 0; inNum = false; }
            else break;
        }
        if (inNum) parts.push_back(cur);
        return parts;
    };
    auto a = parse(lhs), b = parse(rhs);
    size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int va = i < a.size() ? a[i] : 0;
        int vb = i < b.size() ? b[i] : 0;
        if (va != vb) return va > vb;
    }
    return false;
}

static std::string extractVersionFromHtml(const std::string& html) {
    auto isWs = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    auto parseVerAt = [&](size_t pos) -> std::string {
        while (pos < html.size() && isWs(html[pos])) ++pos;
        if (pos >= html.size()) return "";
        size_t i = pos;
        if (html[i] == 'v' || html[i] == 'V') ++i;
        std::string ver = "v";
        while (i < html.size()) {
            char c = html[i];
            if ((c >= '0' && c <= '9') || c == '.') { ver.push_back(c); }
            else break;
            ++i;
        }
        return kuro_update::isSafeVersionTag(ver) ? ver : "";
    };

    const std::string tagAttr = "data-manifest-tag";
    for (size_t pos = html.find(tagAttr); pos != std::string::npos; pos = html.find(tagAttr, pos + tagAttr.size())) {
        size_t gt = html.find('>', pos + tagAttr.size());
        if (gt != std::string::npos && gt - pos < 128) {
            std::string v = parseVerAt(gt + 1);
            if (!v.empty()) return v;
        }
    }

    const std::string swKey = "\"softwareVersion\"";
    for (size_t pos = html.find(swKey); pos != std::string::npos; pos = html.find(swKey, pos + swKey.size())) {
        size_t i = pos + swKey.size();
        while (i < html.size() && isWs(html[i])) ++i;
        if (i < html.size() && html[i] == ':') {
            ++i;
            while (i < html.size() && isWs(html[i])) ++i;
            if (i < html.size() && html[i] == '"') {
                std::string v = parseVerAt(i + 1);
                if (!v.empty()) return v;
            }
        }
    }

    size_t mPos = html.find("已发布");
    if (mPos != std::string::npos) {
        size_t searchStart = (mPos > 32) ? (mPos - 32) : 0;
        for (size_t i = mPos; i > searchStart; --i) {
            if (html[i - 1] == 'v' || html[i - 1] == 'V') {
                std::string v = parseVerAt(i - 1);
                if (!v.empty()) return v;
            }
        }
    }
    size_t vPos = html.find("版本 ");
    if (vPos != std::string::npos) {
        std::string v = parseVerAt(vPos + 7);
        if (!v.empty()) return v;
    }
    return "";
}

static constexpr size_t UPDATE_MAX_SHA256SUMS_BYTES = 64u * 1024u;
static constexpr size_t UPDATE_MAX_METADATA_BYTES = 2u * 1024u * 1024u;

static std::string shQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

static std::string fetchUrlBody(const std::string& url, bool acceptGitHubJson = false,
                                size_t maxBytes = UPDATE_MAX_METADATA_BYTES) {
    std::string qUrl = shQuote(url);
    std::string curlAccept = acceptGitHubJson ? " -H 'Accept: application/vnd.github+json'" : "";
    std::string wgetAccept = acceptGitHubJson ? " --header='Accept: application/vnd.github+json'" : "";
    std::string cmd = std::string("if command -v curl >/dev/null 2>&1; then ") +
        "curl -fsSL --proto '=https' --max-time 8 -A KuroCat/" + APP_VERSION + curlAccept + " " + qUrl + " 2>/dev/null; " +
        "elif command -v wget >/dev/null 2>&1; then " +
        "wget -qO- --https-only --timeout=8 -U KuroCat/" + APP_VERSION + wgetAccept + " " + qUrl + " 2>/dev/null; fi";
    std::string body;
    bool overflow = false;
    if (FILE* fp = popen(cmd.c_str(), "r")) {
        char buf[1024];
        while (size_t n = std::fread(buf, 1, sizeof(buf), fp)) {
            if (body.size() + n > maxBytes) {
                overflow = true;
                body.clear();
                break;
            }
            body.append(buf, n);
        }
        int rc = pclose(fp);
        if (overflow || rc != 0) body.clear();
    }
    return body;
}

/// Extracts the Location header value from the final HTTP 301/302 header block produced by
/// `curl -D -` or `wget --max-redirect=0 -S --spider`.
static std::string extractRedirectLocationFromHeaders(const std::string& headers) {
    bool inRedirectBlock = false;
    std::string location;
    size_t pos = 0;
    while (pos <= headers.size()) {
        size_t nl = headers.find('\n', pos);
        size_t lineEnd = (nl == std::string::npos) ? headers.size() : nl;
        std::string line = headers.substr(pos, lineEnd - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();

        size_t s = 0;
        while (s < line.size() && (line[s] == ' ' || line[s] == '\t')) ++s;
        std::string trimmed = line.substr(s);

        if (trimmed.size() >= 9 && trimmed.compare(0, 5, "HTTP/") == 0) {
            size_t sp = trimmed.find(' ');
            int code = 0;
            if (sp != std::string::npos) {
                while (sp < trimmed.size() && trimmed[sp] == ' ') ++sp;
                if (sp + 3 <= trimmed.size() &&
                    std::isdigit(static_cast<unsigned char>(trimmed[sp])) &&
                    std::isdigit(static_cast<unsigned char>(trimmed[sp + 1])) &&
                    std::isdigit(static_cast<unsigned char>(trimmed[sp + 2]))) {
                    code = (trimmed[sp] - '0') * 100 + (trimmed[sp + 1] - '0') * 10 + (trimmed[sp + 2] - '0');
                }
            }
            inRedirectBlock = (code == 301 || code == 302);
            location.clear();
        } else if (inRedirectBlock && location.empty() && trimmed.size() > 9) {
            const char* key = "location:";
            bool match = true;
            for (size_t i = 0; i < 9; ++i) {
                if (std::tolower(static_cast<unsigned char>(trimmed[i])) != key[i]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                size_t vStart = 9;
                while (vStart < trimmed.size() && (trimmed[vStart] == ' ' || trimmed[vStart] == '\t')) ++vStart;
                size_t vEnd = trimmed.size();
                while (vEnd > vStart && (trimmed[vEnd - 1] == ' ' || trimmed[vEnd - 1] == '\t')) --vEnd;
                location = trimmed.substr(vStart, vEnd - vStart);
            }
        }

        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return inRedirectBlock ? location : std::string();
}

/// Fetches the HTTP 301/302 Location header without following redirects (avoids downloading HTML).
static std::string fetchRedirectLocation(const std::string& url) {
    std::string qUrl = shQuote(url);
    std::string cmd = std::string("if command -v curl >/dev/null 2>&1; then ") +
        "curl -sS --proto '=https' --max-time 5 -A KuroCat/" + APP_VERSION + " -D - -o /dev/null " + qUrl + " 2>/dev/null; " +
        "elif command -v wget >/dev/null 2>&1; then " +
        "wget --https-only --max-redirect=0 --timeout=5 -U KuroCat/" + APP_VERSION + " -S --spider " + qUrl + " 2>&1; fi";
    std::string headers;
    constexpr size_t MAX_HEADER_BYTES = 32u * 1024u;
    if (FILE* fp = popen(cmd.c_str(), "r")) {
        char buf[1024];
        while (size_t n = std::fread(buf, 1, sizeof(buf), fp)) {
            if (headers.size() < MAX_HEADER_BYTES) {
                size_t take = std::min(n, MAX_HEADER_BYTES - headers.size());
                headers.append(buf, take);
            }
        }
        pclose(fp);
    }
    return extractRedirectLocationFromHeaders(headers);
}

static void startInAppUpdate();

static void startAsyncUpdateCheck(bool manual, int delayMs = 0) {
    if (g_app) {
        if (g_app->isCheckingUpdates) {
            if (manual) g_app->pendingManualUpdateCheck = true;
            return;
        }
        g_app->isCheckingUpdates = true;
        g_app->pendingManualUpdateCheck = manual;
    }
    std::thread([manual, delayMs]() {
        if (delayMs > 0) usleep((useconds_t)delayMs * 1000);
        auto* res = new LinuxUpdateResult();
        res->manual = manual;

        // Release notes are display-only text from the mirror's download-manifest.json (they never decide what
        // gets installed), so they are shown whichever source supplied the version below.
        std::string mirrorManifestUrl = std::string("https://") + kuro_update::MIRROR_HOST + kuro_update::MIRROR_MANIFEST_PATH;
        std::string mirrorBody = fetchUrlBody(mirrorManifestUrl, false);
        res->notesZh = extractFirstJsonField(mirrorBody, { "changelog_zh", "notes_zh" });
        res->notesEn = extractFirstJsonField(mirrorBody, { "changelog_en", "notes_en" });
        res->notes = extractFirstJsonField(mirrorBody, { "changelog", "notes", "release_notes", "body" });

        // 1) GitHub Releases API: version + the SHA-256 digest GitHub computed for our asset.
        std::string apiUrl = std::string("https://") + kuro_update::GITHUB_API_HOST + kuro_update::GITHUB_API_LATEST_PATH;
        kuro_update::ReleaseAsset rel = kuro_update::parseGitHubRelease(fetchUrlBody(apiUrl, true), UPDATE_ASSET_NAME);
        // 1b) Rate-limit-proof authoritative fallback when api.github.com fails (403/429/5xx) or
        //     lacks a verifiable digest: resolve latest tag via github.com 302 Location, then
        //     verify via the official SHA256SUMS.txt uploaded to the GitHub Release.
        std::string webTag;
        if (!rel.verifiable) {
            std::string latestWebUrl = std::string("https://") + kuro_update::GITHUB_HOST + kuro_update::GITHUB_RELEASES_LATEST_PATH;
            webTag = kuro_update::parseReleaseTagFromLocation(fetchRedirectLocation(latestWebUrl));
            if (!webTag.empty()) {
                std::string sumsUrl = std::string("https://") + kuro_update::GITHUB_HOST + "/" +
                    kuro_update::GITHUB_OWNER_REPO + "/releases/download/" + webTag + "/" + kuro_update::SHA256SUMS_FILENAME;
                std::string sumsBody = fetchUrlBody(sumsUrl, false, UPDATE_MAX_SHA256SUMS_BYTES);
                kuro_update::ReleaseAsset webRel = kuro_update::buildReleaseAssetFromSha256Sums(webTag, sumsBody, UPDATE_ASSET_NAME);
                if (webRel.verifiable) {
                    rel = webRel;
                }
            }
        }
        if (rel.ok) {
            res->ok = true;
            res->latestTag = rel.tag;
            res->releaseUrl = rel.pageUrl;
            res->hasUpdate = isSemVerNewer(rel.tag, APP_VERSION);
            if (rel.verifiable) {
                res->sha256 = rel.sha256;
                res->githubPath = rel.githubPath;
                res->mirrorPath = rel.mirrorPath;
            }
            // Notes in the mirror's download-manifest.json may describe a different release than GitHub's latest.
            if (kuro_update::extractMirrorTag(mirrorBody) != rel.tag) {
                res->notesZh.clear();
                res->notesEn.clear();
                res->notes.clear();
            }
        } else {
            // 2) GitHub API & SHA256SUMS.txt unavailable: the mirror may still tell us a newer
            //    version exists, but without an official GitHub digest we only offer the download page.
            std::string tag = kuro_update::extractMirrorTag(mirrorBody);
            if (tag.empty()) {
                tag = extractVersionFromHtml(fetchUrlBody(UPDATE_MIRROR_PAGE_URL, false));
                res->notesZh.clear();
                res->notesEn.clear();
                res->notes.clear();
            }
            if (kuro_update::isSafeVersionTag(tag)) {
                res->ok = true;
                res->latestTag = tag;
                res->releaseUrl = UPDATE_MIRROR_PAGE_URL;
                res->hasUpdate = isSemVerNewer(tag, APP_VERSION);
            } else if (!webTag.empty()) {
                res->notesZh.clear();
                res->notesEn.clear();
                res->notes.clear();
                res->ok = true;
                res->latestTag = webTag;
                res->releaseUrl = std::string("https://") + kuro_update::GITHUB_HOST + "/" +
                    kuro_update::GITHUB_OWNER_REPO + "/releases/tag/" + webTag;
                res->hasUpdate = isSemVerNewer(webTag, APP_VERSION);
            }
        }

        g_idle_add(+[](gpointer data) -> gboolean {
            auto* r = static_cast<LinuxUpdateResult*>(data);
            bool isManual = r->manual;
            if (g_app) {
                isManual = isManual || g_app->pendingManualUpdateCheck;
                g_app->isCheckingUpdates = false;
                g_app->pendingManualUpdateCheck = false;
            }
            if (g_app && r->ok && r->hasUpdate) {
                g_app->availableUpdateVersion = r->latestTag;
                g_app->availableUpdateUrl = r->releaseUrl;
                g_app->availableUpdateSha256 = r->sha256;
                g_app->availableUpdateGithubPath = r->githubPath;
                g_app->availableUpdateMirrorPath = r->mirrorPath;
                if (!isManual && g_app->settings.suppressAutoUpdatePrompt) {
                    delete r;
                    return G_SOURCE_REMOVE;
                }
                // No Russian notes are published; Russian falls back to the English notes.
                const std::string& rawNotes = (kuro_i18n::currentLanguage() != kuro_i18n::LANG_ZH)
                    ? (!r->notesEn.empty() ? r->notesEn : (!r->notes.empty() ? r->notes : r->notesZh))
                    : (!r->notesZh.empty() ? r->notesZh : (!r->notes.empty() ? r->notes : r->notesEn));
                std::string releaseNotes = formatReleaseNotes(rawNotes);
                std::string notesBlock = releaseNotes.empty()
                    ? std::string("")
                    : (T("\n\n更新内容：\n", "\n\nWhat's New:\n", "\n\nЧто нового:\n") + releaseNotes);
                const std::string cur = std::string("v") + APP_VERSION;
                std::string secondary = TS(
                    "当前版本：" + cur + "\n最新版本：" + r->latestTag + notesBlock
                        + "\n\n点击「立即更新」将在后台自动下载并重启。\n点击「暂不更新」后续将不再自动弹窗提醒（随时可在右键菜单点击「检查更新」）。",
                    "Current version: " + cur + "\nLatest version: " + r->latestTag + notesBlock
                        + "\n\nClick \"Update Now\" to download and restart automatically.\nClick \"Later\" to stop automatic prompts (you can still check manually from the menu).",
                    "Текущая версия: " + cur + "\nНовая версия: " + r->latestTag + notesBlock
                        + "\n\nНажмите «Обновить сейчас», чтобы скачать обновление и автоматически перезапустить программу.\nНажмите «Не сейчас», чтобы больше не показывать автоматические напоминания (проверить вручную можно через меню).");
                if (!kuro_update::isLowerHex64(r->sha256)) {
                    // GitHub (the source of the checksum) was unreachable: "Update Now" only opens the download page.
                    secondary += T("\n\n暂时无法连接 GitHub 校验更新包，不能自动安装；点击「立即更新」将打开下载页。",
                                   "\n\nAutomatic install is unavailable right now because the update could not be verified against GitHub. \"Update Now\" will open the download page instead.",
                                   "\n\nСейчас не удаётся проверить обновление через GitHub, поэтому автоматическая установка недоступна. «Обновить сейчас» откроет страницу загрузки.");
                }
                GtkWidget* dlg = gtk_message_dialog_new(
                    nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_NONE,
                    T("发现 KuroCat 新版本 %s", "New KuroCat %s Available", "Доступна новая версия KuroCat %s"), r->latestTag.c_str());
                gtk_message_dialog_format_secondary_text(
                    GTK_MESSAGE_DIALOG(dlg), "%s", secondary.c_str());
                gtk_dialog_add_button(GTK_DIALOG(dlg), T("立即更新", "Update Now", "Обновить сейчас"), GTK_RESPONSE_YES);
                gtk_dialog_add_button(GTK_DIALOG(dlg), T("暂不更新", "Later", "Не сейчас"), GTK_RESPONSE_NO);
                int resp = gtk_dialog_run(GTK_DIALOG(dlg));
                gtk_widget_destroy(dlg);
                if (resp == GTK_RESPONSE_YES) {
                    g_app->settings.suppressAutoUpdatePrompt = false;
                    g_app->settings.save();
                    startInAppUpdate();
                } else if (resp == GTK_RESPONSE_NO) {
                    g_app->settings.suppressAutoUpdatePrompt = true;
                    g_app->settings.save();
                }
            } else if (isManual) {
                GtkWidget* dlg = gtk_message_dialog_new(
                    nullptr, GTK_DIALOG_MODAL,
                    r->ok ? GTK_MESSAGE_INFO : GTK_MESSAGE_WARNING, GTK_BUTTONS_OK,
                    "%s",
                    r->ok
                        ? T("已是最新版本", "You Are Up to Date", "У вас последняя версия")
                        : T("检查更新失败", "Unable to Check for Updates", "Не удалось проверить обновления"));
                gtk_message_dialog_format_secondary_text(
                    GTK_MESSAGE_DIALOG(dlg),
                    "%s",
                    r->ok
                        ? T("当前版本已是最新版本。", "Current version is already the latest version.", "Это последняя версия.")
                        : T("无法连接到更新服务器，请稍后重试或检查网络连接。", "Could not reach the update server. Please check your network connection and try again later.", "Не удалось связаться с сервером обновлений. Проверьте подключение к сети и попробуйте позже."));
                gtk_dialog_run(GTK_DIALOG(dlg));
                gtk_widget_destroy(dlg);
            }
            delete r;
            return G_SOURCE_REMOVE;
        }, res);
    }).detach();
}

/// Writes a per-user launcher (~/.local/share/applications overrides /usr/share/applications for
/// the same file name) so the app menu starts the per-user copy after a password-free update.
static void writeUserDesktopEntry(const std::string& exePath) {
    std::string dir = homeDir() + "/.local/share/applications";
    g_mkdir_with_parents(dir.c_str(), 0755);
    std::ofstream f(dir + "/kurocat.desktop");
    if (!f.is_open()) return;
    f << "[Desktop Entry]\n"
      << "Name=KuroCat\n"
      << "Name[zh_CN]=KuroCat 黑猫键盘桌宠\n"
      << "Comment=Full-state keyboard & mouse desktop cat pet\n"
      << "Comment[zh_CN]=打字/游戏全状态监听键盘小黑猫桌宠\n"
      << "Name[ru]=KuroCat — питомец-котик\n"
      << "Comment[ru]=Котик на рабочем столе, который реагирует на клавиатуру и мышь в работе и играх\n"
      << "Exec=\"" << exePath << "\"\n"
      << "Icon=kurocat\n"
      << "Terminal=false\n"
      << "Type=Application\n"
      << "Categories=Utility;Amusement;\n"
      << "StartupNotify=false\n";
}

static void startInAppUpdate() {
    if (!g_app || g_app->isUpdating) return;
    if (!kuro_update::isLowerHex64(g_app->availableUpdateSha256) || g_app->availableUpdateGithubPath.empty()) {
        // No GitHub-published checksum for this release: never install unverified bytes.
        openUrlInBrowser(g_app->availableUpdateUrl.empty() ? UPDATE_PAGE_URL : g_app->availableUpdateUrl);
        return;
    }
    g_app->isUpdating = true;
    const std::string expectedSha = g_app->availableUpdateSha256;
    const std::string githubUrl = std::string("https://") + kuro_update::GITHUB_HOST + g_app->availableUpdateGithubPath;
    const std::string mirrorUrl = g_app->availableUpdateMirrorPath.empty()
        ? std::string()
        : (std::string("https://") + kuro_update::MIRROR_HOST + g_app->availableUpdateMirrorPath);

    std::thread([expectedSha, githubUrl, mirrorUrl]() {
        bool ok = false;
        char exeBuf[PATH_MAX] = {};
        ssize_t exeLen = readlink("/proc/self/exe", exeBuf, sizeof(exeBuf) - 1);
        std::string exePath = (exeLen > 0) ? std::string(exeBuf, exeLen) : "";
        const std::string deletedSuffix = " (deleted)"; // binary replaced on disk while running (e.g. .deb upgrade)
        if (exePath.size() > deletedSuffix.size() &&
            exePath.compare(exePath.size() - deletedSuffix.size(), deletedSuffix.size(), deletedSuffix) == 0) {
            exePath.erase(exePath.size() - deletedSuffix.size());
        }
        std::string targetPath = exePath;

        std::string workDir = "/tmp/kurocat_upd_" + std::to_string((long)getpid());
        std::string tarPath = workDir + "/update.tar.gz";
        std::string newBin = workDir + "/kurocat";

        if (!exePath.empty()) {
            // Try the kurocat.cc mirror first, then fall back to GitHub; accept whichever download matches GitHub's SHA-256.
            bool verified = false;
            std::string mk = "rm -rf " + shQuote(workDir) + " && mkdir -p " + shQuote(workDir);
            if (std::system(mk.c_str()) == 0) {
                for (const std::string& src : { mirrorUrl, githubUrl }) {
                    if (src.empty()) continue;
                    std::string dl = "rm -f " + shQuote(tarPath) + " && (curl -fsSL --proto '=https' --max-time 120 -o " + shQuote(tarPath) +
                        " " + shQuote(src) + " 2>/dev/null || wget -qO " + shQuote(tarPath) + " --https-only --timeout=120 " + shQuote(src) + " 2>/dev/null)";
                    if (std::system(dl.c_str()) != 0) continue;
                    if (kuro_update::digestsMatch(kuro_update::sha256FileHex(tarPath.c_str()), expectedSha)) {
                        verified = true;
                        break;
                    }
                    std::fprintf(stderr, "[KuroCat] Update from %s rejected: SHA-256 mismatch\n", src.c_str());
                }
            }
            std::string untar = "tar -xzf " + shQuote(tarPath) + " -C " + shQuote(workDir) + " --no-same-owner";
            if (verified && std::system(untar.c_str()) == 0) {
                struct stat st{};
                if (stat(newBin.c_str(), &st) == 0 && st.st_size > 10000) {
                    size_t slash = exePath.rfind('/');
                    std::string exeDir = (slash != std::string::npos) ? exePath.substr(0, slash) : ".";
                    bool perUser = (access(exeDir.c_str(), W_OK) != 0);
                    if (perUser) {
                        // System-wide install (.deb in /usr/bin): previously this asked for the login
                        // password via pkexec. Install for this user instead — no password needed —
                        // and redirectToNewestInstalledCopy() makes every launcher pick it up.
                        targetPath = userLocalBinPath();
                    }
                    std::string targetDir = targetPath.substr(0, targetPath.rfind('/'));
                    std::string tmpTarget = targetPath + ".new";
                    std::string installCmd = "mkdir -p " + shQuote(targetDir) +
                        " && cp -f " + shQuote(newBin) + " " + shQuote(tmpTarget) +
                        " && chmod 755 " + shQuote(tmpTarget) +
                        " && mv -f " + shQuote(tmpTarget) + " " + shQuote(targetPath);
                    if (std::system(installCmd.c_str()) == 0) {
                        ok = true;
                        if (perUser) {
                            writeUserDesktopEntry(targetPath);
                            std::string iconDir = homeDir() + "/.local/share/icons/hicolor/scalable/apps";
                            std::string iconCmd = "[ -f " + shQuote(workDir + "/kurocat.svg") + " ] && mkdir -p " + shQuote(iconDir) +
                                " && cp -f " + shQuote(workDir + "/kurocat.svg") + " " + shQuote(iconDir + "/kurocat.svg");
                            (void)std::system(iconCmd.c_str());
                        }
                    }
                }
            }
        }
        std::string cleanupCmd = "rm -rf " + shQuote(workDir);
        (void)std::system(cleanupCmd.c_str());

        auto* res = new std::pair<bool, std::string>(ok, targetPath);
        g_idle_add(+[](gpointer data) -> gboolean {
            auto* p = static_cast<std::pair<bool, std::string>*>(data);
            if (g_app) g_app->isUpdating = false;
            if (p->first && !p->second.empty()) {
                // Hand the single-instance lock to the new binary before it starts.
                releaseSingleInstance();
                pid_t pid = fork();
                if (pid == 0) {
                    execl(p->second.c_str(), p->second.c_str(), nullptr);
                    _exit(127);
                }
                if (pid > 0) {
                    gtk_main_quit();
                } else {
                    acquireSingleInstance();
                    GtkWidget* dlg = gtk_message_dialog_new(
                        nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_OK,
                        "%s", T("重启失败", "Restart failed", "Не удалось перезапустить"));
                    gtk_message_dialog_format_secondary_text(
                        GTK_MESSAGE_DIALOG(dlg),
                        T("新版本已安装到 %s，请手动重启 KuroCat。", "The new version was installed to %s. Please restart KuroCat manually.", "Новая версия установлена в %s. Перезапустите KuroCat вручную."), p->second.c_str());
                    gtk_dialog_run(GTK_DIALOG(dlg));
                    gtk_widget_destroy(dlg);
                }
            } else {
                GtkWidget* dlg = gtk_message_dialog_new(
                    nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_YES_NO,
                    "%s", T("自动更新失败", "Automatic update failed", "Не удалось обновить автоматически"));
                gtk_message_dialog_format_secondary_text(
                    GTK_MESSAGE_DIALOG(dlg), "%s",
                    T("自动下载、校验或替换安装包失败，是否打开下载页手动下载？",
                      "Something went wrong while downloading, verifying or replacing the app. Open the download page to update manually?",
                      "Не удалось скачать, проверить или заменить программу. Открыть страницу загрузки, чтобы обновить вручную?"));
                int resp = gtk_dialog_run(GTK_DIALOG(dlg));
                gtk_widget_destroy(dlg);
                if (resp == GTK_RESPONSE_YES) {
                    std::string url = (g_app && !g_app->availableUpdateUrl.empty())
                        ? g_app->availableUpdateUrl : UPDATE_PAGE_URL;
                    openUrlInBrowser(url);
                }
            }
            delete p;
            return G_SOURCE_REMOVE;
        }, res);
    }).detach();
}

static GdkPixbuf* createCatTrayPixbuf() {
    constexpr int sz = 32;
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sz, sz);
    cairo_t* cr = cairo_create(surf);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    // Matte black cat head silhouette
    cairo_set_source_rgba(cr, 0.085, 0.085, 0.10, 1.0);
    cairo_move_to(cr, 4, 15); cairo_line_to(cr, 6, 3); cairo_line_to(cr, 14, 11); cairo_close_path(cr); cairo_fill(cr);
    cairo_move_to(cr, 28, 15); cairo_line_to(cr, 26, 3); cairo_line_to(cr, 18, 11); cairo_close_path(cr); cairo_fill(cr);
    cairo_save(cr); cairo_translate(cr, 16, 18.5); cairo_scale(cr, 12.0, 10.5); cairo_arc(cr, 0, 0, 1.0, 0, 6.2832); cairo_restore(cr); cairo_fill(cr);

    // Chartreuse glowing eyes
    cairo_set_source_rgba(cr, 0.79, 0.95, 0.25, 1.0);
    cairo_save(cr); cairo_translate(cr, 11.5, 17.2); cairo_scale(cr, 3.0, 2.6); cairo_arc(cr, 0, 0, 1.0, 0, 6.2832); cairo_restore(cr); cairo_fill(cr);
    cairo_save(cr); cairo_translate(cr, 20.5, 17.2); cairo_scale(cr, 3.0, 2.6); cairo_arc(cr, 0, 0, 1.0, 0, 6.2832); cairo_restore(cr); cairo_fill(cr);

    cairo_set_source_rgba(cr, 0.08, 0.08, 0.10, 1.0);
    cairo_save(cr); cairo_translate(cr, 11.5, 17.2); cairo_scale(cr, 0.9, 1.9); cairo_arc(cr, 0, 0, 1.0, 0, 6.2832); cairo_restore(cr); cairo_fill(cr);
    cairo_save(cr); cairo_translate(cr, 20.5, 17.2); cairo_scale(cr, 0.9, 1.9); cairo_arc(cr, 0, 0, 1.0, 0, 6.2832); cairo_restore(cr); cairo_fill(cr);

    GdkPixbuf* pb = gdk_pixbuf_get_from_surface(surf, 0, 0, sz, sz);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    return pb;
}

// MARK: - Skins (built-in coats + imported .kurocat files)

static const SkinSpec& activeSkin(const LinuxApp& app) {
    if (!app.settings.customSkin.empty())
        if (const SkinSpec* s = app.skins.find(app.settings.customSkin)) return *s;
    return builtInSkin(app.settings.coatTheme);
}

static KeyboardSkinSpec activeKeyboardSkin(const LinuxApp& app) {
    if (!app.settings.customKeyboard.empty())
        if (const KeyboardSkinSpec* s = app.kbLibrary.find(app.settings.customKeyboard)) return *s;
    return KeyboardSkinSpec::builtInTheme((int)app.settings.keyboardTheme);
}

static void showMessage(GtkMessageType type, const char* title, const std::string& detail) {
    GtkWindow* parent = g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr;
    GtkWidget* dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, type, GTK_BUTTONS_NONE, "%s", title);
    if (!detail.empty()) gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", detail.c_str());
    gtk_dialog_add_button(GTK_DIALOG(dlg), T("知道了", "OK", "Понятно"), GTK_RESPONSE_OK);
    gtk_window_set_title(GTK_WINDOW(dlg), "KuroCat");
    gtk_window_set_keep_above(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

/// Name shown in the UI. Built-in coats are translated; imported skins keep their author-given name.
static std::string localizedSkinName(const SkinSpec& skin) {
    if (skin.builtIn) {
        if (skin.id == "builtin:0") return T("经典小黑猫", "Classic Black Cat", "Классический чёрный кот");
        if (skin.id == "builtin:1") return T("挖煤暹罗猫", "Siamese Cat", "Сиамский кот");
        if (skin.id == "builtin:2") return T("美短（银虎斑加白）", "Silver Tabby Shorthair", "Серебристый табби с белым");
        if (skin.id == "builtin:3") return T("橘白猫", "Orange & White Cat", "Рыже-белый кот");
    }
    return skin.name;
}

static void syncSkinSwapNow(LinuxApp& app) {
    double now = nowSeconds();
    if (app.physics.skinSwap.update(activeSkin(app), 0.0f, app.settings.skinSwapAnimation,
                                    static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris)) {
        app.physics.wakeForSkinSwap(now);
        app.lastTickTime = now;
        const guint targetMs = app.settings.highFrameRate ? 16 : 33;
        if (g_frameIntervalMs > targetMs || g_frameIntervalMs == 0) scheduleFrames(targetMs);
    }
}

static void refreshSettingsWindow(LinuxApp& app);
static void showDesktopNotification(const std::string& title, const std::string& body);

static void selectCustomSkin(LinuxApp& app, const std::string& id) {
    app.settings.overrideSkinIris = false;
    app.settings.customSkin = id;
    app.settings.save();
    syncSkinSwapNow(app);
    updateInputShape(app);
    if (app.window) gtk_widget_queue_draw(app.drawArea);
    refreshSettingsWindow(app);
}

static void selectCustomKeyboard(LinuxApp& app, const std::string& id) {
    app.settings.customKeyboard = id;
    app.settings.save();
    if (app.window) gtk_widget_queue_draw(app.drawArea);
    refreshSettingsWindow(app);
}

// Imports one keyboard skin file (.kurokb / keyboard.json); returns true on success.
static bool importKeyboardSkinFile(LinuxApp& app, const std::string& path) {
    std::string id, error;
    if (!app.kbLibrary.importFile(path, id, error)) {
        std::string base = path.substr(path.find_last_of('/') + 1);
        showMessage(GTK_MESSAGE_ERROR, T("无法导入这个键盘皮肤", "Failed to import keyboard skin", "Не удалось импортировать скин клавиатуры"),
                    TS("「" + base + "」：" + error, "\"" + base + "\": " + error, "«" + base + "»: " + error));
        return false;
    }
    selectCustomKeyboard(app, id);
    const KeyboardSkinSpec* kb = app.kbLibrary.find(id);
    const std::string kbName = kb ? kb->name : std::string(T("新键盘", "new keyboard", "новая клавиатура"));
    std::string msg = TS("已换上键盘皮肤「" + kbName + "」", "Now using keyboard skin \"" + kbName + "\"", "Установлен скин клавиатуры «" + kbName + "»");
    if (kb && !kb->author.empty()) msg += TS("（作者：" + kb->author + "）", " (by " + kb->author + ")", " (автор: " + kb->author + ")");
    showDesktopNotification(T("KuroCat 键盘皮肤", "KuroCat Keyboard Skin", "Скин клавиатуры KuroCat"), msg);
    return true;
}

/// Non-blocking desktop notification via org.freedesktop.Notifications (zero extra deps; uses GIO).
static void showDesktopNotification(const std::string& title, const std::string& body) {
    if (body.empty()) return;
    struct NotifyPayload {
        std::string title;
        std::string body;
    };
    auto* payload = new NotifyPayload{ title.empty() ? std::string("KuroCat") : title, body };
    g_bus_get(G_BUS_TYPE_SESSION, nullptr, +[](GObject*, GAsyncResult* res, gpointer userData) {
        std::unique_ptr<NotifyPayload> p(static_cast<NotifyPayload*>(userData));
        GDBusConnection* bus = g_bus_get_finish(res, nullptr);
        if (!bus) return;
        GVariantBuilder hints;
        g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));
        const char* actions[] = { nullptr };
        GVariant* params = g_variant_new(
            "(susss^as@a{sv}i)",
            "KuroCat",
            (guint32)0,
            "kurocat",
            p->title.c_str(),
            p->body.c_str(),
            actions,
            g_variant_builder_end(&hints),
            (gint32)3500
        );
        g_dbus_connection_call(
            bus,
            "org.freedesktop.Notifications",
            "/org/freedesktop/Notifications",
            "org.freedesktop.Notifications",
            "Notify",
            params,
            G_VARIANT_TYPE("(u)"),
            G_DBUS_CALL_FLAGS_NONE,
            1500,
            nullptr,
            +[](GObject* src, GAsyncResult* callRes, gpointer) {
                GVariant* reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), callRes, nullptr);
                if (reply) g_variant_unref(reply);
            },
            nullptr
        );
        g_object_unref(bus);
    }, payload);
}

/// Authoritative CapsLock query: uses XKB indicator state on X11 (zero stale state) and GDK keymap fallback.
static bool querySystemCapsLockLinux() {
    GdkDisplay* gdpy = gdk_display_get_default();
    if (!gdpy) return false;
    if (GDK_IS_X11_DISPLAY(gdpy)) {
        if (Display* dpy = GDK_DISPLAY_XDISPLAY(gdpy)) {
            unsigned int state = 0;
            gdk_x11_display_error_trap_push(gdpy);
            Status st = XkbGetIndicatorState(dpy, XkbUseCoreKbd, &state);
            int err = gdk_x11_display_error_trap_pop(gdpy);
            if (err == 0 && st == Success) {
                return (state & 1u) != 0;
            }
        }
    }
    if (GdkKeymap* km = gdk_keymap_get_for_display(gdpy)) {
        return gdk_keymap_get_caps_lock_state(km) != FALSE;
    }
    return false;
}

static bool queryActiveX11Window(Window& outWin, Atom activeAtomOverride = 0) {
    outWin = 0;
    GdkDisplay* gdpy = gdk_display_get_default();
    if (!gdpy || !GDK_IS_X11_DISPLAY(gdpy)) return false;
    Display* dpy = GDK_DISPLAY_XDISPLAY(gdpy);
    if (!dpy) return false;
    Atom activeAtom = activeAtomOverride ? activeAtomOverride : XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
    if (activeAtom == 0) return false;

    gdk_x11_display_error_trap_push(gdpy);
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nItems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    Window activeWin = 0;
    bool ok = false;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), activeAtom, 0, 1, False, XA_WINDOW,
                           &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success
        && prop && actualFormat == 32 && nItems >= 1) {
        activeWin = *(Window*)prop;
        ok = true;
    }
    if (prop) XFree(prop);
    if (gdk_x11_display_error_trap_pop(gdpy) != 0 || !ok) return false;
    outWin = activeWin;
    return true;
}

static GdkFilterReturn onRootActiveWindowXEvent(GdkXEvent* gxevent, GdkEvent*, gpointer) {
    if (!g_app || !gxevent) return GDK_FILTER_CONTINUE;
    XEvent* xev = static_cast<XEvent*>(gxevent);
    if (xev->type == PropertyNotify && g_app->x11NetActiveAtom != 0 &&
        xev->xproperty.atom == g_app->x11NetActiveAtom) {
        Window activeWin = 0;
        if (!queryActiveX11Window(activeWin, g_app->x11NetActiveAtom)) {
            return GDK_FILTER_CONTINUE;
        }
        // Deduplicate by actual active X11 Window ID: ignore duplicate or late PropertyNotify
        // events for the same window so in-flight AT-SPI queries are never disrupted.
        if (g_app->hasLastActiveX11Window && activeWin == g_app->lastActiveX11Window) {
            return GDK_FILTER_CONTINUE;
        }
        g_app->lastActiveX11Window = activeWin;
        g_app->hasLastActiveX11Window = true;
        g_app->pluginAppFocusDirty = true;
        g_app->passwordFocus.onActiveWindowChanged((uint64_t)activeWin);
    }
    return GDK_FILTER_CONTINUE;
}

static void updateX11AppFocusHook(LinuxApp& app) {
    const bool wantHook = app.pluginRuntime.needsAppFocusSignal();
    GdkDisplay* gdpy = gdk_display_get_default();
    if (!gdpy || !GDK_IS_X11_DISPLAY(gdpy)) return;
    GdkScreen* screen = gdk_display_get_default_screen(gdpy);
    GdkWindow* rootGdk = screen ? gdk_screen_get_root_window(screen) : nullptr;
    if (!rootGdk) return;

    if (wantHook && !app.x11AppFocusFilterInstalled) {
        Display* dpy = GDK_DISPLAY_XDISPLAY(gdpy);
        if (!dpy) return;
        app.x11NetActiveAtom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
        if (app.x11NetActiveAtom == 0) return;
        gdk_x11_display_error_trap_push(gdpy);
        XWindowAttributes attrs{};
        if (XGetWindowAttributes(dpy, DefaultRootWindow(dpy), &attrs)) {
            XSelectInput(dpy, DefaultRootWindow(dpy), attrs.your_event_mask | PropertyChangeMask);
        } else {
            XSelectInput(dpy, DefaultRootWindow(dpy), PropertyChangeMask);
        }
        gdk_x11_display_error_trap_pop_ignored(gdpy);
        Window curWin = 0;
        if (queryActiveX11Window(curWin, app.x11NetActiveAtom)) {
            app.lastActiveX11Window = curWin;
            app.hasLastActiveX11Window = true;
            app.passwordFocus.seedActiveWindow((uint64_t)curWin);
        }
        gdk_window_add_filter(rootGdk, onRootActiveWindowXEvent, nullptr);
        app.x11AppFocusFilterInstalled = true;
    } else if (!wantHook && app.x11AppFocusFilterInstalled) {
        gdk_window_remove_filter(rootGdk, onRootActiveWindowXEvent, nullptr);
        app.x11AppFocusFilterInstalled = false;
        app.hasLastActiveX11Window = false;
        app.lastActiveX11Window = 0;
        app.passwordFocus.resetActiveWindowTracking();
    }
}

static void syncPluginRuntimeAndSignals(LinuxApp& app) {
    app.pluginRuntime.syncWithLibrary(app.plugins);
    updateX11AppFocusHook(app);
    if (app.pluginRuntime.needsCapsSignal()) {
        app.pluginRuntime.onCapsLock(querySystemCapsLockLinux());
    }
    if (app.pluginRuntime.needsAppFocusSignal()) {
        app.pluginAppFocusDirty = true;
    } else {
        app.pluginAppFocusDirty = false;
    }
}

static void importSkinQuiet(LinuxApp& app, const std::string& path, kuro_drop::DropItemResult& res) {
    std::string id, error;
    if (!app.skins.importFile(path, id, error)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = error;
        return;
    }
    selectCustomSkin(app, id);
    const SkinSpec* s = app.skins.find(id);
    const std::string skinName = s ? s->name : std::string(T("新皮肤", "new skin", "новый скин"));
    std::string msg = TS("✓ 已换上「" + skinName + "」", "✓ Now wearing \"" + skinName + "\"", "✓ Надет скин «" + skinName + "»");
    if (s && !s->author.empty()) {
        msg += TS("（作者：" + s->author + "）", " (by " + s->author + ")", " (автор: " + s->author + ")");
    }
    res.status = kuro_drop::DropItemStatus::Succeeded;
    res.displayName = skinName;
    res.detail = msg;
}

static void importKeyboardQuiet(LinuxApp& app, const std::string& path, kuro_drop::DropItemResult& res) {
    std::string id, error;
    if (!app.kbLibrary.importFile(path, id, error)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = error;
        return;
    }
    selectCustomKeyboard(app, id);
    const KeyboardSkinSpec* kb = app.kbLibrary.find(id);
    const std::string kbName = kb ? kb->name : std::string(T("新键盘", "new keyboard", "новая клавиатура"));
    std::string msg = TS("✓ 已换上键盘皮肤「" + kbName + "」", "✓ Now using keyboard skin \"" + kbName + "\"", "✓ Установлен скин клавиатуры «" + kbName + "»");
    if (kb && !kb->author.empty()) {
        msg += TS("（作者：" + kb->author + "）", " (by " + kb->author + ")", " (автор: " + kb->author + ")");
    }
    res.status = kuro_drop::DropItemStatus::Succeeded;
    res.displayName = kbName;
    res.detail = msg;
}

static void importPluginQuiet(LinuxApp& app, const std::string& path, kuro_drop::DropItemResult& res) {
    kuro_plugin::PluginImportOutcome outcome;
    if (!app.plugins.importFileEx(path, outcome, true)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = outcome.error;
        return;
    }
    syncPluginRuntimeAndSignals(app);
    updateInputShape(app);
    res.status = (outcome.action == kuro_plugin::PluginImportAction::Updated)
        ? kuro_drop::DropItemStatus::Updated
        : kuro_drop::DropItemStatus::Succeeded;
    const auto* inst = app.plugins.find(outcome.pluginId);
    res.displayName = inst ? inst->spec.manifest.localizedName(app.settings.language) : outcome.displayName;
    res.previousVersion = outcome.previousVersion;
    res.newVersion = outcome.newVersion;
    res.thirdPartyHtmlNote = !kuro_plugin::PluginRuntime::isNativelySupported(outcome.pluginId);
}

static void importDroppedPaths(LinuxApp& app, const std::vector<std::string>& paths) {
    if (paths.empty()) return;
    const int lang = app.settings.language;
    auto summary = kuro_drop::routeBatchUtf8(
        paths,
        [&](const std::string& p, kuro_drop::DropItemResult& r) { importSkinQuiet(app, p, r); },
        [&](const std::string& p, kuro_drop::DropItemResult& r) { importKeyboardQuiet(app, p, r); },
        [&](const std::string& p, kuro_drop::DropItemResult& r) { importPluginQuiet(app, p, r); },
        lang
    );

    if (summary.succeededCount > 0) {
        if (app.drawArea) gtk_widget_queue_draw(app.drawArea);
        refreshSettingsWindow(app);
    }

    auto fb = kuro_drop::formatBatchFeedback(summary, lang);
    if (fb.severity == kuro_drop::FeedbackSeverity::Silent || fb.message.empty()) return;

    if (fb.shouldShowModal) {
        showMessage(GTK_MESSAGE_ERROR, fb.title.c_str(), fb.message);
        return;
    }
    showDesktopNotification(fb.title, fb.message);
}

static void choosePluginFile() {
    GtkWidget* chooser = gtk_file_chooser_dialog_new(
        T("选择 .kuroplugin 插件文件", "Choose a .kuroplugin File", "Выберите файл плагина .kuroplugin"),
        g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr,
        GTK_FILE_CHOOSER_ACTION_OPEN,
        T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL,
        T("导入", "Import", "Импорт"), GTK_RESPONSE_ACCEPT, nullptr);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(chooser), TRUE);
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, T("KuroCat 插件 (*.kuroplugin, *.json)", "KuroCat Plugin (*.kuroplugin, *.json)", "Плагин KuroCat (*.kuroplugin, *.json)"));
    gtk_file_filter_add_pattern(filter, "*.kuroplugin");
    gtk_file_filter_add_pattern(filter, "*.json");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
    std::vector<std::string> selected;
    if (gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT) {
        GSList* list = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(chooser));
        for (GSList* it = list; it != nullptr; it = it->next) {
            if (it->data) {
                selected.emplace_back(static_cast<char*>(it->data));
                g_free(it->data);
            }
        }
        g_slist_free(list);
    }
    gtk_widget_destroy(chooser);
    if (!selected.empty() && g_app) {
        importDroppedPaths(*g_app, selected);
    }
}

static std::string queryActiveAppNameLinux() {
    GdkDisplay* gdpy = gdk_display_get_default();
    if (!gdpy || !GDK_IS_X11_DISPLAY(gdpy)) return {};
    Display* dpy = GDK_DISPLAY_XDISPLAY(gdpy);
    if (!dpy) return {};
    Atom activeAtom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
    Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", True);
    if (activeAtom == 0) return {};

    gdk_x11_display_error_trap_push(gdpy);
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nItems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    Window activeWin = 0;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), activeAtom, 0, 1, False, XA_WINDOW,
                           &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop && actualFormat == 32 && nItems >= 1) {
        activeWin = *(Window*)prop;
    }
    if (prop) { XFree(prop); prop = nullptr; }

    unsigned long pid = 0;
    std::string classFallback;
    if (activeWin != 0) {
        if (pidAtom != 0 &&
            XGetWindowProperty(dpy, activeWin, pidAtom, 0, 1, False, XA_CARDINAL,
                               &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop && actualFormat == 32 && nItems >= 1) {
            pid = *(unsigned long*)prop;
        }
        if (prop) { XFree(prop); prop = nullptr; }
        // Privacy red line: only inspect WM_CLASS res_class (application ID, never window title).
        XClassHint ch{};
        if (XGetClassHint(dpy, activeWin, &ch)) {
            if (ch.res_class && ch.res_class[0]) classFallback = ch.res_class;
            else if (ch.res_name && ch.res_name[0]) classFallback = ch.res_name;
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
        }
    }
    if (gdk_x11_display_error_trap_pop(gdpy) != 0) return {};
    if (pid != 0 && (pid_t)pid == getpid()) return {};
    if (g_app && g_app->window) {
        if (GdkWindow* gw = gtk_widget_get_window(g_app->window)) {
            if (GDK_IS_X11_WINDOW(gw) && activeWin == gdk_x11_window_get_xid(gw)) return {};
        }
    }

    if (pid != 0) {
        std::ifstream f("/proc/" + std::to_string(pid) + "/comm");
        std::string name;
        if (std::getline(f, name)) {
            while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
            if (!name.empty()) return name;
        }
    }
    return classFallback;
}

struct DropBatch {
    std::vector<std::string> paths;
};

static std::vector<std::string> extractPathsFromSelection(GtkSelectionData* data) {
    std::vector<std::string> paths;
    gchar** uris = gtk_selection_data_get_uris(data);
    if (!uris) return paths;
    for (int i = 0; uris[i] && i < 64; ++i) {
        gchar* file = g_filename_from_uri(uris[i], nullptr, nullptr);
        if (file) {
            paths.emplace_back(file);
            g_free(file);
        }
    }
    g_strfreev(uris);
    return paths;
}

static void setCatDropHoverState(LinuxApp& app, const kuro_drop::DropHoverState& st) {
    if (app.dropHoverState == st) return;
    app.dropHoverState = st;
    if (app.drawArea) gtk_widget_queue_draw(app.drawArea);
}

static gboolean onCatDragMotion(GtkWidget* widget, GdkDragContext* ctx, gint, gint, guint time, gpointer) {
    if (!g_app) return FALSE;
    if (ctx != g_app->activeDragCtx) {
        g_app->activeDragCtx = ctx;
        g_app->dragHoverQueried = false;
        g_app->dragPendingDrop = false;
        kuro_drop::DropHoverState initial;
        initial.active = true;
        initial.assetKind = kuro_drop::AssetKind::Unsupported;
        initial.fileCount = 0;
        initial.hasSupportedAsset = true;
        setCatDropHoverState(*g_app, initial);
    }
    if (!g_app->dragHoverQueried) {
        g_app->dragHoverQueried = true;
        GdkAtom target = gtk_drag_dest_find_target(widget, ctx, nullptr);
        if (target != GDK_NONE) {
            gtk_drag_get_data(widget, ctx, target, time);
        }
    }
    gdk_drag_status(ctx, g_app->dropHoverState.hasSupportedAsset ? GDK_ACTION_COPY : (GdkDragAction)0, time);
    return TRUE;
}

static void onCatDragLeave(GtkWidget*, GdkDragContext*, guint, gpointer) {
    if (!g_app || g_app->dragPendingDrop) return;
    g_app->activeDragCtx = nullptr;
    g_app->dragHoverQueried = false;
    setCatDropHoverState(*g_app, kuro_drop::DropHoverState{});
}

static gboolean onCatDragDrop(GtkWidget* widget, GdkDragContext* ctx, gint, gint, guint time, gpointer) {
    if (!g_app) return FALSE;
    GdkAtom target = gtk_drag_dest_find_target(widget, ctx, nullptr);
    if (target == GDK_NONE) {
        g_app->activeDragCtx = nullptr;
        g_app->dragHoverQueried = false;
        setCatDropHoverState(*g_app, kuro_drop::DropHoverState{});
        return FALSE;
    }
    g_app->dragPendingDrop = true;
    gtk_drag_get_data(widget, ctx, target, time);
    return TRUE;
}

static void onCatDragDataReceived(GtkWidget*, GdkDragContext* ctx, gint, gint,
                                  GtkSelectionData* data, guint, guint time, gpointer) {
    if (!g_app) return;
    auto paths = extractPathsFromSelection(data);
    if (!g_app->dragPendingDrop) {
        // Hover sniff response during drag-motion: populate DropHoverState without finishing the drag.
        if (ctx == g_app->activeDragCtx && !paths.empty()) {
            setCatDropHoverState(*g_app, kuro_drop::buildHoverState(paths));
        }
        return;
    }
    g_app->dragPendingDrop = false;
    g_app->activeDragCtx = nullptr;
    g_app->dragHoverQueried = false;
    setCatDropHoverState(*g_app, kuro_drop::DropHoverState{});
    gtk_drag_finish(ctx, !paths.empty(), FALSE, time);
    if (paths.empty()) return;

    auto* batch = new DropBatch{ std::move(paths) };
    g_idle_add(+[](gpointer p) -> gboolean {
        auto* b = static_cast<DropBatch*>(p);
        if (g_app) importDroppedPaths(*g_app, b->paths);
        delete b;
        return G_SOURCE_REMOVE;
    }, batch);
}

static void enableCatWindowDrop(GtkWidget* widget) {
    gtk_drag_dest_set(widget, (GtkDestDefaults)0, nullptr, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(widget);
    g_signal_connect(widget, "drag-motion", G_CALLBACK(onCatDragMotion), nullptr);
    g_signal_connect(widget, "drag-leave", G_CALLBACK(onCatDragLeave), nullptr);
    g_signal_connect(widget, "drag-drop", G_CALLBACK(onCatDragDrop), nullptr);
    g_signal_connect(widget, "drag-data-received", G_CALLBACK(onCatDragDataReceived), nullptr);
}

static void chooseKeyboardSkinFile() {
    GtkWidget* chooser = gtk_file_chooser_dialog_new(
        T("选择键盘皮肤文件 (.kurokb / .json)", "Choose Keyboard Skin (.kurokb / .json)", "Выберите скин клавиатуры (.kurokb / .json)"),
        g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr,
        GTK_FILE_CHOOSER_ACTION_OPEN,
        T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL,
        T("导入", "Import", "Импорт"), GTK_RESPONSE_ACCEPT, nullptr);
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, T("KuroCat 键盘皮肤 (*.kurokb, *.json)", "KuroCat Keyboard Skin (*.kurokb, *.json)", "Скин клавиатуры KuroCat (*.kurokb, *.json)"));
    gtk_file_filter_add_pattern(filter, "*.kurokb");
    gtk_file_filter_add_pattern(filter, "*.json");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
    if (gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT) {
        gchar* file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
        gtk_widget_destroy(chooser);
        if (file) { importKeyboardSkinFile(*g_app, file); g_free(file); }
        return;
    }
    gtk_widget_destroy(chooser);
}

static void chooseSkinFile() {
    GtkWidget* chooser = gtk_file_chooser_dialog_new(
        T("导入皮肤或插件 (.kurocat / .kurokb / .kuroplugin)",
          "Import Skins or Plugins (.kurocat / .kurokb / .kuroplugin)",
          "Импорт скинов и плагинов (.kurocat / .kurokb / .kuroplugin)"),
        g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr,
        GTK_FILE_CHOOSER_ACTION_OPEN,
        T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL,
        T("导入", "Import", "Импорт"), GTK_RESPONSE_ACCEPT, nullptr);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(chooser), TRUE);
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, T("KuroCat 皮肤与插件 (*.kurocat, *.kurokb, *.kuroplugin)",
                                       "KuroCat Skins & Plugins (*.kurocat, *.kurokb, *.kuroplugin)",
                                       "Скины и плагины KuroCat (*.kurocat, *.kurokb, *.kuroplugin)"));
    gtk_file_filter_add_pattern(filter, "*.kurocat");
    gtk_file_filter_add_pattern(filter, "*.kurokb");
    gtk_file_filter_add_pattern(filter, "*.kuroplugin");
    gtk_file_filter_add_pattern(filter, "*.json");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
    std::vector<std::string> selected;
    if (gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT) {
        GSList* list = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(chooser));
        for (GSList* it = list; it != nullptr; it = it->next) {
            if (it->data) {
                selected.emplace_back(static_cast<char*>(it->data));
                g_free(it->data);
            }
        }
        g_slist_free(list);
    }
    gtk_widget_destroy(chooser);
    if (!selected.empty() && g_app) {
        importDroppedPaths(*g_app, selected);
    }
}

static void confirmDeleteSkin(const std::string& id) {
    const SkinSpec* s = g_app->skins.find(id);
    if (!s) return;
    GtkWidget* dlg = gtk_message_dialog_new(g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr,
        GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        T("删除皮肤「%s」？", "Delete skin \"%s\"?", "Удалить скин «%s»?"), s->name.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s",
        T("会从皮肤文件夹里删除这个文件，删除后需要重新导入。", "The file will be removed from your skins folder. You'll need to import it again to use it.", "Файл будет удалён из папки скинов. Чтобы снова его использовать, придётся импортировать заново."));
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL, T("删除", "Delete", "Удалить"), GTK_RESPONSE_ACCEPT, nullptr);
    gtk_window_set_title(GTK_WINDOW(dlg), "KuroCat");
    gtk_window_set_keep_above(GTK_WINDOW(dlg), TRUE);
    int response = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    if (response != GTK_RESPONSE_ACCEPT) return;
    if (!g_app->skins.remove(id)) {
        const std::string path = SkinLibrary::dir() + "/" + id + ".kurocat";
        showMessage(GTK_MESSAGE_ERROR, T("删除失败", "Delete failed", "Не удалось удалить"), TS("无法删除 " + path, "Couldn't delete " + path, "Не удалось удалить " + path));
        return;
    }
    if (g_app->settings.customSkin == id) selectCustomSkin(*g_app, "");
    refreshSettingsWindow(*g_app);
}

static void confirmDeleteKeyboardSkin(const std::string& id) {
    const KeyboardSkinSpec* kb = g_app->kbLibrary.find(id);
    if (!kb) return;
    GtkWidget* dlg = gtk_message_dialog_new(g_app && g_app->settingsWindow ? GTK_WINDOW(g_app->settingsWindow) : nullptr,
        GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        T("删除键盘皮肤「%s」？", "Delete keyboard skin \"%s\"?", "Удалить скин клавиатуры «%s»?"), kb->name.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s",
        T("会从键盘皮肤文件夹里删除这个文件，删除后需要重新导入。", "The file will be removed from your keyboard skins folder. You'll need to import it again to use it.", "Файл будет удалён из папки скинов клавиатуры. Чтобы снова его использовать, придётся импортировать заново."));
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL, T("删除", "Delete", "Удалить"), GTK_RESPONSE_ACCEPT, nullptr);
    gtk_window_set_title(GTK_WINDOW(dlg), "KuroCat");
    gtk_window_set_keep_above(GTK_WINDOW(dlg), TRUE);
    int response = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    if (response != GTK_RESPONSE_ACCEPT) return;
    if (!g_app->kbLibrary.remove(id)) {
        const std::string path = KeyboardSkinLibrary::directory() + "/" + id + ".kurokb";
        showMessage(GTK_MESSAGE_ERROR, T("删除失败", "Delete failed", "Не удалось удалить"), TS("无法删除 " + path, "Couldn't delete " + path, "Не удалось удалить " + path));
        return;
    }
    if (g_app->settings.customKeyboard == id) selectCustomKeyboard(*g_app, "");
    refreshSettingsWindow(*g_app);
}

static GdkPixbuf* loadRewardQrPixbuf(int targetW, int targetH) {
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    if (!loader) return nullptr;
    GError* err = nullptr;
    gboolean ok = gdk_pixbuf_loader_write(loader, kuro_reward::kRewardQrPng, kuro_reward::kRewardQrPngSize, &err);
    if (err) { g_error_free(err); err = nullptr; }
    gdk_pixbuf_loader_close(loader, &err);
    if (err) { g_error_free(err); err = nullptr; }
    GdkPixbuf* out = nullptr;
    if (ok) {
        if (GdkPixbuf* raw = gdk_pixbuf_loader_get_pixbuf(loader)) {
            out = gdk_pixbuf_scale_simple(raw, targetW, targetH, GDK_INTERP_BILINEAR);
        }
    }
    g_object_unref(loader);
    return out;
}

static void confirmBatchDeleteSkins() {
    if (!g_app) return;
    LinuxApp& app = *g_app;
    GtkWindow* parent = app.settingsWindow ? GTK_WINDOW(app.settingsWindow) : nullptr;
    if (app.skins.skins.empty()) {
        showMessage(GTK_MESSAGE_INFO,
                    T("批量管理皮肤", "Batch Manage Skins", "Управление скинами"),
                    T("暂无已导入的自定义皮肤（内置 4 款猫不可删除）。",
                      "No imported custom skins yet (4 built-in cats stay safe).",
                      "Нет импортированных скинов (4 встроенных кота защищены)."));
        return;
    }

    GtkWidget* dlg = gtk_dialog_new_with_buttons(
        T("批量管理自定义皮肤", "Batch Manage Custom Skins", "Управление скинами"),
        parent,
        (GtkDialogFlags)(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
        T("关闭", "Close", "Закрыть"), GTK_RESPONSE_CANCEL,
        nullptr);
    GtkWidget* delBtn = gtk_dialog_add_button(GTK_DIALOG(dlg), T("删除选中 (0)", "Delete (0)", "Удалить (0)"), GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(delBtn), "kuro-danger");
    gtk_widget_set_sensitive(delBtn, FALSE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 440, 440);

    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(area), 12);
    gtk_box_set_spacing(GTK_BOX(area), 8);

    GtkWidget* tip = gtk_label_new(T("勾选不需要的 .kurocat 皮肤一次删除；内置 4 款基础猫不可删除",
                                     "Check imported .kurocat skins to delete at once; built-in 4 cats stay safe",
                                     "Отметьте скины .kurocat для удаления; 4 встроенных кота защищены"));
    gtk_widget_set_halign(tip, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(tip), TRUE);
    gtk_box_pack_start(GTK_BOX(area), tip, FALSE, FALSE, 0);

    GtkWidget* searchEntry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(searchEntry), T("搜索皮肤名称或作者…", "Filter by skin name or author…", "Поиск по имени или автору…"));
    gtk_box_pack_start(GTK_BOX(area), searchEntry, FALSE, FALSE, 0);

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* selAllBtn = gtk_button_new_with_label(T("全选", "Select All", "Выбрать все"));
    GtkWidget* clearBtn = gtk_button_new_with_label(T("取消全选", "Clear", "Сбросить"));
    GtkWidget* countLbl = gtk_label_new("");
    gtk_widget_set_halign(countLbl, GTK_ALIGN_END);
    gtk_box_pack_start(GTK_BOX(bar), selAllBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), clearBtn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(bar), countLbl, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(area), bar, FALSE, FALSE, 0);

    GtkWidget* sc = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sc), GTK_SHADOW_IN);
    gtk_widget_set_vexpand(sc, TRUE);
    GtkWidget* listBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(listBox), 6);
    gtk_container_add(GTK_CONTAINER(sc), listBox);
    gtk_box_pack_start(GTK_BOX(area), sc, TRUE, TRUE, 0);

    struct BatchRow {
        std::string id;
        std::string searchKey;
        GtkWidget* chk = nullptr;
    };
    struct BatchCtx {
        std::vector<BatchRow> rows;
        GtkWidget* countLbl = nullptr;
        GtkWidget* delBtn = nullptr;
        GtkWidget* searchEntry = nullptr;
    } ctx;
    ctx.countLbl = countLbl;
    ctx.delBtn = delBtn;
    ctx.searchEntry = searchEntry;

    auto toLowerAscii = [](const std::string& s) {
        std::string out = s;
        for (char& ch : out) ch = (char)std::tolower((unsigned char)ch);
        return out;
    };

    auto updateCounts = +[](BatchCtx* c) {
        size_t sel = 0;
        for (const auto& r : c->rows) {
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(r.chk))) ++sel;
        }
        std::string cntTxt = TS("已选 " + std::to_string(sel) + " / " + std::to_string(c->rows.size()),
                                std::to_string(sel) + " / " + std::to_string(c->rows.size()) + " selected",
                                "Выбрано: " + std::to_string(sel) + " / " + std::to_string(c->rows.size()));
        gtk_label_set_text(GTK_LABEL(c->countLbl), cntTxt.c_str());
        std::string delTxt = sel > 0
            ? TS("删除选中 (" + std::to_string(sel) + ")", "Delete (" + std::to_string(sel) + ")", "Удалить (" + std::to_string(sel) + ")")
            : TS("删除选中", "Delete Selected", "Удалить");
        gtk_button_set_label(GTK_BUTTON(c->delBtn), delTxt.c_str());
        gtk_widget_set_sensitive(c->delBtn, sel > 0 ? TRUE : FALSE);
    };

    for (const auto& sk : app.skins.skins) {
        std::string label = sk.name;
        if (sk.id == app.settings.customSkin) label += T(" [正在穿]", " [Active]", " [надет]");
        if (!sk.author.empty()) label += " — " + sk.author;
        GtkWidget* chk = gtk_check_button_new_with_label(label.c_str());
        gtk_box_pack_start(GTK_BOX(listBox), chk, FALSE, FALSE, 0);
        g_signal_connect(chk, "toggled", G_CALLBACK(+[](GtkToggleButton*, gpointer data) {
            auto* c = static_cast<BatchCtx*>(data);
            size_t sel = 0;
            for (const auto& r : c->rows) if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(r.chk))) ++sel;
            std::string cntTxt = TS("已选 " + std::to_string(sel) + " / " + std::to_string(c->rows.size()),
                                    std::to_string(sel) + " / " + std::to_string(c->rows.size()) + " selected",
                                    "Выбрано: " + std::to_string(sel) + " / " + std::to_string(c->rows.size()));
            gtk_label_set_text(GTK_LABEL(c->countLbl), cntTxt.c_str());
            std::string delTxt = sel > 0
                ? TS("删除选中 (" + std::to_string(sel) + ")", "Delete (" + std::to_string(sel) + ")", "Удалить (" + std::to_string(sel) + ")")
                : TS("删除选中", "Delete Selected", "Удалить");
            gtk_button_set_label(GTK_BUTTON(c->delBtn), delTxt.c_str());
            gtk_widget_set_sensitive(c->delBtn, sel > 0 ? TRUE : FALSE);
        }), &ctx);
        ctx.rows.push_back({ sk.id, toLowerAscii(sk.name + " " + sk.author + " " + sk.id), chk });
    }

    g_signal_connect(searchEntry, "search-changed", G_CALLBACK(+[](GtkSearchEntry* e, gpointer data) {
        auto* c = static_cast<BatchCtx*>(data);
        const char* raw = gtk_entry_get_text(GTK_ENTRY(e));
        std::string q = raw ? raw : "";
        for (char& ch : q) ch = (char)std::tolower((unsigned char)ch);
        for (const auto& r : c->rows) {
            bool match = q.empty() || r.searchKey.find(q) != std::string::npos;
            gtk_widget_set_visible(r.chk, match ? TRUE : FALSE);
        }
    }), &ctx);

    g_signal_connect(selAllBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
        auto* c = static_cast<BatchCtx*>(data);
        for (const auto& r : c->rows) {
            if (gtk_widget_get_visible(r.chk)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r.chk), TRUE);
        }
    }), &ctx);

    g_signal_connect(clearBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
        auto* c = static_cast<BatchCtx*>(data);
        for (const auto& r : c->rows) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r.chk), FALSE);
    }), &ctx);

    gtk_widget_show_all(dlg);
    updateCounts(&ctx);
    int resp = gtk_dialog_run(GTK_DIALOG(dlg));
    std::vector<std::string> selectedIds;
    if (resp == GTK_RESPONSE_ACCEPT) {
        for (const auto& r : ctx.rows) {
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(r.chk))) selectedIds.push_back(r.id);
        }
    }
    gtk_widget_destroy(dlg);
    if (selectedIds.empty()) return;

    GtkWidget* cf = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        T("确认批量删除这 %zu 款皮肤？", "Delete %zu selected skin(s)?", "Удалить выбранные скины (%zu)?"),
        selectedIds.size());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(cf), "%s",
        T("对应的 .kurocat 文件会从皮肤目录删除，删除后需要重新导入。",
          "The .kurocat files will be removed from your skins folder.",
          "Файлы .kurocat будут удалены из папки скинов."));
    gtk_dialog_add_buttons(GTK_DIALOG(cf), T("取消", "Cancel", "Отмена"), GTK_RESPONSE_CANCEL,
                           T("确认删除", "Delete", "Удалить"), GTK_RESPONSE_ACCEPT, nullptr);
    int ok = gtk_dialog_run(GTK_DIALOG(cf));
    gtk_widget_destroy(cf);
    if (ok != GTK_RESPONSE_ACCEPT) return;

    std::vector<std::string> failed;
    auto removed = app.skins.removeMany(selectedIds, &failed);
    for (const auto& id : removed) {
        if (app.settings.customSkin == id) selectCustomSkin(app, "");
    }
    if (!failed.empty()) {
        showMessage(GTK_MESSAGE_WARNING, T("部分皮肤未能删除", "Some skins could not be deleted", "Не все скины удалось удалить"),
                    TS("已删除 " + std::to_string(removed.size()) + " 款，失败 " + std::to_string(failed.size()) + " 款。",
                       "Deleted " + std::to_string(removed.size()) + ", failed " + std::to_string(failed.size()) + ".",
                       "Удалено: " + std::to_string(removed.size()) + ", ошибок: " + std::to_string(failed.size()) + "."));
    }
    refreshSettingsWindow(app);
}

static void showSettingsWindow();
static void showChangelogDialog();

static void refreshSettingsWindow(LinuxApp& app) {
    if (!app.settingsWindow) return;
    app.settingsUpdating = true;
    const int lang = kuro_i18n::clampLanguage(app.settings.language);
    auto tr = [&](const char* zh, const char* eng, const char* ru) -> const char* { return kuro_i18n::pick(lang, zh, eng, ru); };

    if (app.setCoatCombo) {
        gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(app.setCoatCombo));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setCoatCombo), tr("经典小黑猫", "Classic Black Cat", "Классический чёрный кот"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setCoatCombo), tr("挖煤暹罗猫", "Siamese Cat", "Сиамский кот"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setCoatCombo), tr("美短（银虎斑加白）", "Silver Tabby Shorthair", "Серебристый табби с белым"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setCoatCombo), tr("橘白猫", "Orange & White Cat", "Рыже-белый кот"));
        int sel = (int)app.settings.coatTheme;
        for (size_t i = 0; i < app.skins.skins.size(); ++i) {
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setCoatCombo), app.skins.skins[i].name.c_str());
            if (!app.settings.customSkin.empty() && app.skins.skins[i].id == app.settings.customSkin) sel = 4 + (int)i;
        }
        gtk_combo_box_set_active(GTK_COMBO_BOX(app.setCoatCombo), sel);
    }

    if (app.setEyeCombo) {
        gtk_combo_box_set_active(GTK_COMBO_BOX(app.setEyeCombo), (int)app.settings.eyeTheme);
    }

    if (app.setKbCombo) {
        app.kbLibrary.reload();
        gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(app.setKbCombo));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKbCombo), tr("经典奶白暖黄", "Classic Milk White", "Классическая молочно-белая"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKbCombo), tr("暗夜极客黑", "Midnight Hacker Black", "Чёрная «Полночный хакер»"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKbCombo), tr("复古奶油灰", "Retro Cream Gray", "Ретро кремово-серая"));
        int sel = (int)app.settings.keyboardTheme;
        for (size_t i = 0; i < app.kbLibrary.skins.size(); ++i) {
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKbCombo), app.kbLibrary.skins[i].name.c_str());
            if (!app.settings.customKeyboard.empty() && app.kbLibrary.skins[i].id == app.settings.customKeyboard) sel = 3 + (int)i;
        }
        gtk_combo_box_set_active(GTK_COMBO_BOX(app.setKbCombo), sel);
    }

    if (app.setHeaderSubLabel) {
        std::string activeName = localizedSkinName(activeSkin(app));
        size_t cnt = app.skins.skins.size();
        std::string sub = cnt > 0
            ? TS("当前皮肤：" + activeName + " · 已导入 " + std::to_string(cnt) + " 款",
                 "Active: " + activeName + " · " + std::to_string(cnt) + " imported",
                 "Текущий: " + activeName + " · импортировано: " + std::to_string(cnt))
            : TS("当前皮肤：" + activeName,
                 "Active: " + activeName,
                 "Текущий: " + activeName);
        gtk_label_set_text(GTK_LABEL(app.setHeaderSubLabel), sub.c_str());
    }

    if (app.setScaleSlider && app.setScaleLabel) {
        double pct = std::clamp((double)std::lround(app.settings.scale * 100.0f), 45.0, 250.0);
        gtk_range_set_value(GTK_RANGE(app.setScaleSlider), pct);
        char buf[32]; std::snprintf(buf, sizeof(buf), "%.0f%%", pct);
        gtk_label_set_text(GTK_LABEL(app.setScaleLabel), buf);
    }
    if (app.setRotSlider && app.setRotLabel) {
        double deg = std::clamp((double)std::lround(app.settings.rotationDeg), -180.0, 180.0);
        gtk_range_set_value(GTK_RANGE(app.setRotSlider), deg);
        char buf[32]; std::snprintf(buf, sizeof(buf), "%.0f°", deg);
        gtk_label_set_text(GTK_LABEL(app.setRotLabel), buf);
    }

    auto setChk = [](GtkWidget* w, bool v) {
        if (w) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), v ? TRUE : FALSE);
    };
    setChk(app.setMarqueeChk, app.settings.keyboardMarquee);
    if (app.setMarqueeModeCombo) {
        int mqIdx = (app.settings.marqueeMode == 3) ? 0 : (std::clamp(app.settings.marqueeMode, 0, 2) + 1);
        gtk_combo_box_set_active(GTK_COMBO_BOX(app.setMarqueeModeCombo), mqIdx);
        gtk_widget_set_sensitive(app.setMarqueeModeCombo, app.settings.keyboardMarquee ? TRUE : FALSE);
    }
    setChk(app.setFlipChk, app.settings.flipHorizontal);
    setChk(app.setOutlineChk, app.settings.whiteOutline);
    for (int i = 0; i < kuro_outline::kPresetCount; ++i) {
        if (app.setOutlinePresetBtns[i]) {
            gtk_widget_set_sensitive(app.setOutlinePresetBtns[i], app.settings.whiteOutline ? TRUE : FALSE);
            gtk_widget_queue_draw(app.setOutlinePresetBtns[i]);
        }
    }
    if (app.setOutlineColorBtn) {
        gtk_widget_set_sensitive(app.setOutlineColorBtn, app.settings.whiteOutline ? TRUE : FALSE);
        const kuro_outline::RGB c = kuro_outline::parseOrDefault(app.settings.outlineColor);
        GdkRGBA rgba = { c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0 };
        gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(app.setOutlineColorBtn), &rgba);
    }
    setChk(app.setAlwaysHuntChk, app.settings.alwaysHunt);
    setChk(app.setKeyBadgesChk, app.settings.showKeyBadges);
    setChk(app.setMouseBadgesChk, app.settings.showMouseBadges);
    setChk(app.setLegendsChk, app.settings.showKeyLegends);
    setChk(app.setSkinSwapChk, app.settings.skinSwapAnimation);
    setChk(app.setDragAnimChk, app.settings.enableDragAnimation);
    setChk(app.setAngerChk, app.settings.enableAnger);
    setChk(app.setPetChk, app.settings.petInteraction);
    if (app.setTypingLimbCombo) {
        int limbIdx = (app.settings.footEasterEgg && app.settings.tailEasterEgg) ? 0
            : (app.settings.footEasterEgg ? 1 : (app.settings.tailEasterEgg ? 2 : 3));
        gtk_combo_box_set_active(GTK_COMBO_BOX(app.setTypingLimbCombo), limbIdx);
    }
    if (app.setKeySoundCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setKeySoundCombo), app.settings.keySoundProfile);
    if (app.setPurrCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setPurrCombo), app.settings.purrMode);
    if (app.setKeySoundVolume) {
        gtk_range_set_value(GTK_RANGE(app.setKeySoundVolume), std::clamp(app.settings.keySoundVolume, 0, 100));
        gtk_widget_set_sensitive(app.setKeySoundVolume,
                                 (app.settings.keySoundProfile != 0 || app.settings.purrMode != 0) ? TRUE : FALSE);
    }
    if (app.setGamepadCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setGamepadCombo), app.settings.gamepad.mode);
    setChk(app.setLevelKeyboardChk, app.settings.levelKeyboard);
    setChk(app.setTopmostChk, app.settings.alwaysOnTop);
    setChk(app.setAutohideChk, app.settings.autoHideFullscreen);
    setChk(app.setAutoHeadphonesChk, app.settings.autoHeadphonesOnMusic);
    setChk(app.setClickThroughChk, app.settings.fullClickThrough);
    setChk(app.setAutostartChk, isAutoStartEnabled());
    setChk(app.setHighFpsChk, app.settings.highFrameRate);
    setChk(app.setObsHideChk, app.settings.obsHideDesktop);
    if (app.setObsHideChk) gtk_widget_set_sensitive(app.setObsHideChk, app.settings.obsCaptureMode != 0);

    if (app.setTabletCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setTabletCombo), app.settings.tabletMode);
    if (app.setObsCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setObsCombo), app.settings.obsCaptureMode);
    if (app.setLangCombo) gtk_combo_box_set_active(GTK_COMBO_BOX(app.setLangCombo), kuro_i18n::clampLanguage(app.settings.language));
    if (app.setDeleteSkinBtn) {
        bool hasCustom = !app.settings.customSkin.empty() && app.skins.find(app.settings.customSkin) != nullptr;
        gtk_widget_set_sensitive(app.setDeleteSkinBtn, hasCustom ? TRUE : FALSE);
    }
    if (app.setBatchSkinsBtn) {
        size_t cnt = app.skins.skins.size();
        std::string bTxt = cnt > 0
            ? TS("批量管理 (" + std::to_string(cnt) + ")…", "Manage (" + std::to_string(cnt) + ")…", "Скины (" + std::to_string(cnt) + ")…")
            : TS("批量管理…", "Manage…", "Скины…");
        gtk_button_set_label(GTK_BUTTON(app.setBatchSkinsBtn), bTxt.c_str());
    }
    if (app.setDeleteKbBtn) {
        bool hasCustomKb = !app.settings.customKeyboard.empty() && app.kbLibrary.find(app.settings.customKeyboard) != nullptr;
        gtk_widget_set_sensitive(app.setDeleteKbBtn, hasCustomKb ? TRUE : FALSE);
    }

    app.settingsUpdating = false;
}

static void showSettingsWindow() {
    LinuxApp& app = *g_app;
    if (app.settingsWindow) {
        refreshSettingsWindow(app);
        gtk_window_present(GTK_WINDOW(app.settingsWindow));
        return;
    }

    const int lang = kuro_i18n::clampLanguage(app.settings.language);
    auto tr = [&](const char* zh, const char* eng, const char* ru) -> const char* { return kuro_i18n::pick(lang, zh, eng, ru); };

    GtkWidget* win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(win, "kuro-settings-win");
    gtk_window_set_title(GTK_WINDOW(win), tr("KuroCat 设置", "KuroCat Settings", "Настройки KuroCat"));
    int defW = 520, defH = 486;
    GdkRectangle wa = { 0, 0, 1280, 800 };
    if (GdkDisplay* dpy = gdk_display_get_default()) {
        GdkMonitor* mon = gdk_display_get_primary_monitor(dpy);
        if (!mon) mon = gdk_display_get_monitor(dpy, 0);
        if (mon) {
            gdk_monitor_get_workarea(mon, &wa);
            defW = std::min(520, std::max(360, wa.width - 40));
            defH = std::min(486, std::max(360, wa.height - 72));
        }
    }
    gtk_window_set_default_size(GTK_WINDOW(win), defW, defH);
    gtk_window_move(GTK_WINDOW(win), wa.x + std::max(0, (wa.width - defW) / 2), wa.y + std::max(12, (wa.height - defH) / 2));
    app.settingsWindow = win;

    // Scoped Pure-White Minimal Operate CSS (matches macOS & Windows 1:1, never affects transparent pet window)
    static bool cssInstalled = false;
    if (!cssInstalled) {
        cssInstalled = true;
        GtkCssProvider* css = gtk_css_provider_new();
        const char* kSettingsCss =
            "#kuro-settings-win { background-color: #ffffff; color: #131316; }\n"
            "#kuro-settings-win .kuro-title { font-size: 16px; font-weight: 600; color: #131316; }\n"
            "#kuro-settings-win .kuro-sub { font-size: 11px; color: #6e6e73; }\n"
            "#kuro-settings-win .kuro-ver { background: #f4f4f6; color: #6e6e73; border-radius: 6px; padding: 2px 8px; font-size: 11px; }\n"
            "#kuro-settings-win stackswitcher { background: #f4f4f6; border-radius: 9px; padding: 3px; }\n"
            "#kuro-settings-win stackswitcher button { background: transparent; border: none; box-shadow: none; color: #6e6e73; border-radius: 6px; padding: 5px 12px; font-weight: 500; }\n"
            "#kuro-settings-win stackswitcher button:checked { background: #ffffff; color: #131316; border: 1px solid #e6e6eb; box-shadow: 0 1px 2px rgba(0,0,0,0.06); font-weight: 600; }\n"
            "#kuro-settings-win .kuro-card { background: #ffffff; border: 1px solid #e6e6eb; border-radius: 10px; padding: 12px 14px; }\n"
            "#kuro-settings-win .kuro-qr-frame { background: #ffffff; border: 1px solid #e6e6eb; border-radius: 12px; padding: 6px; }\n"
            "#kuro-settings-win expander { color: #131316; font-weight: 600; }\n"
            "#kuro-settings-win button { background: #ffffff; border: 1px solid #e6e6eb; border-radius: 7px; color: #131316; padding: 4px 10px; box-shadow: none; }\n"
            "#kuro-settings-win button:hover { background: #f4f4f6; }\n"
            "#kuro-settings-win button.kuro-primary { background: #18181b; border-color: #18181b; color: #ffffff; font-weight: 500; }\n"
            "#kuro-settings-win button.kuro-primary:hover { background: #323237; }\n"
            "#kuro-settings-win button.kuro-danger { background: #ffffff; border-color: rgba(220,38,38,0.35); color: #dc2626; }\n"
            "#kuro-settings-win button.kuro-danger:hover { background: #fef2f2; }\n"
            "#kuro-settings-win button.kuro-swatch { min-width: 22px; min-height: 22px; padding: 0; border-radius: 999px; border: 1px solid transparent; background: transparent; box-shadow: none; }\n"
            "#kuro-settings-win button.kuro-swatch:hover { background: rgba(0,0,0,0.06); }\n"
            "#kuro-settings-win separator { background-color: #f0f0f3; min-height: 1px; }\n";
        gtk_css_provider_load_from_data(css, kSettingsCss, -1, nullptr);
        if (GdkScreen* scr = gdk_screen_get_default()) {
            gtk_style_context_add_provider_for_screen(scr, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        }
        g_object_unref(css);
    }

    g_signal_connect(win, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer) {
        g_app->settingsWindow = nullptr;
        g_app->setHeaderSubLabel = nullptr;
        g_app->setCoatCombo = g_app->setDeleteSkinBtn = g_app->setBatchSkinsBtn = g_app->setEyeCombo = g_app->setKbCombo = g_app->setDeleteKbBtn = nullptr;
        g_app->setMarqueeChk = g_app->setMarqueeModeCombo = nullptr;
        g_app->setScaleSlider = g_app->setScaleLabel = g_app->setRotSlider = g_app->setRotLabel = nullptr;
        g_app->setFlipChk = g_app->setOutlineChk = g_app->setOutlineColorBtn = g_app->setAlwaysHuntChk = nullptr;
        for (int i = 0; i < kuro_outline::kPresetCount; ++i) g_app->setOutlinePresetBtns[i] = nullptr;
        g_app->setGamepadCombo = nullptr;
        g_app->setKeyBadgesChk = g_app->setMouseBadgesChk = g_app->setLegendsChk = g_app->setSkinSwapChk = nullptr;
        g_app->setTypingLimbCombo = g_app->setDragAnimChk = g_app->setAngerChk = g_app->setPetChk = nullptr;
        g_app->setLevelKeyboardChk = nullptr;
        g_app->setKeySoundCombo = g_app->setKeySoundVolume = g_app->setPurrCombo = nullptr;
        g_app->setTabletCombo = g_app->setTopmostChk = g_app->setAutohideChk = g_app->setAutoHeadphonesChk = g_app->setClickThroughChk = nullptr;
        g_app->setAutostartChk = g_app->setHighFpsChk = g_app->setObsCombo = g_app->setObsHideChk = g_app->setLangCombo = nullptr;
    }), nullptr);

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(outer), 16);
    gtk_container_add(GTK_CONTAINER(win), outer);

    // Minimal Typographic Header (no logo, no emoji)
    GtkWidget* headerRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* headerLeft = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget* titleLbl = gtk_label_new(tr("KuroCat 设置", "KuroCat Settings", "Настройки KuroCat"));
    gtk_widget_set_halign(titleLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(titleLbl), "kuro-title");
    GtkWidget* subLbl = gtk_label_new("");
    gtk_widget_set_halign(subLbl, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(subLbl), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(subLbl), "kuro-sub");
    app.setHeaderSubLabel = subLbl;
    gtk_box_pack_start(GTK_BOX(headerLeft), titleLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(headerLeft), subLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(headerRow), headerLeft, TRUE, TRUE, 0);

    std::string verStr = std::string("v") + APP_VERSION;
    GtkWidget* verLbl = gtk_label_new(verStr.c_str());
    gtk_widget_set_valign(verLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(verLbl), "kuro-ver");
    gtk_box_pack_end(GTK_BOX(headerRow), verLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), headerRow, FALSE, FALSE, 0);

    // 3-Tab Stack Switcher (no outer GtkScrolledWindow)
    GtkWidget* stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_NONE);
    GtkWidget* switcher = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(switcher), GTK_STACK(stack));
    gtk_box_set_homogeneous(GTK_BOX(switcher), TRUE);
    gtk_box_pack_start(GTK_BOX(outer), switcher, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), stack, TRUE, TRUE, 0);

    auto makeTabGrid = [&](const char* name, const char* title) -> GtkWidget* {
        GtkWidget* wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        GtkWidget* grid = gtk_grid_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(grid), "kuro-card");
        gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
        gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
        gtk_box_pack_start(GTK_BOX(wrap), grid, FALSE, FALSE, 0);
        gtk_stack_add_titled(GTK_STACK(stack), wrap, name, title);
        return grid;
    };
    auto leftLabel = [](const char* txt) -> GtkWidget* {
        GtkWidget* l = gtk_label_new(txt);
        gtk_widget_set_halign(l, GTK_ALIGN_START);
        return l;
    };

    // Tab 0: Appearance & Sound (8 items)
    {
        GtkWidget* g = makeTabGrid("appearance", tr("外观与声音", "Appearance & Sound", "Вид и звук"));
        int r = 0;

        // 1. Cat Skin + Delete + Batch Manage
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("猫咪皮肤", "Cat Skin", "Скин кота")), 0, r, 1, 1);
        app.setCoatCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setCoatCombo, TRUE);
        g_signal_connect(app.setCoatCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx < 0) return;
            if (idx < 4) {
                auto coat = (CatCoatTheme)idx;
                g_app->settings.overrideSkinIris = false;
                g_app->settings.coatTheme = coat;
                g_app->settings.customSkin.clear();
                g_app->settings.eyeTheme = coat == CatCoatTheme::Siamese ? EyeColorTheme::SiameseBlue :
                    (coat == CatCoatTheme::ClassicBlack ? EyeColorTheme::NeonChartreuse :
                    (coat == CatCoatTheme::Shorthair ? EyeColorTheme::ReferenceHazel : EyeColorTheme::WarmAmber));
            } else if ((size_t)(idx - 4) < g_app->skins.skins.size()) {
                g_app->settings.overrideSkinIris = false;
                g_app->settings.customSkin = g_app->skins.skins[idx - 4].id;
            }
            g_app->settings.save();
            syncSkinSwapNow(*g_app);
            updateInputShape(*g_app);
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            refreshSettingsWindow(*g_app);
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setCoatCombo, 1, r, 1, 1);
        GtkWidget* skinActions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        app.setDeleteSkinBtn = gtk_button_new_with_label(tr("删除", "Delete", "Удалить"));
        gtk_style_context_add_class(gtk_widget_get_style_context(app.setDeleteSkinBtn), "kuro-danger");
        g_signal_connect(app.setDeleteSkinBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
            if (!g_app->settings.customSkin.empty()) confirmDeleteSkin(g_app->settings.customSkin);
        }), nullptr);
        app.setBatchSkinsBtn = gtk_button_new_with_label(tr("批量管理…", "Manage…", "Скины…"));
        g_signal_connect(app.setBatchSkinsBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
            confirmBatchDeleteSkins();
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(skinActions), app.setDeleteSkinBtn, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(skinActions), app.setBatchSkinsBtn, FALSE, FALSE, 0);
        gtk_grid_attach(GTK_GRID(g), skinActions, 2, r++, 1, 1);

        // 2. Eye Color
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("瞳色", "Eye Color", "Глаза")), 0, r, 1, 1);
        app.setEyeCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setEyeCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("经典荧光黄绿", "Neon Chartreuse", "Неоновый шартрёз"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("暹罗宝石蓝", "Siamese Ice Blue", "Сиамский ледяной голубой"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("琥珀金瞳", "Warm Amber", "Тёплый янтарь"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("冰晶浅蓝", "Ice Cyan", "Ледяной циан"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("柔和琥珀", "Soft Amber", "Мягкий янтарь"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setEyeCombo), tr("淡金青绿", "Golden Hazel", "Золотисто-ореховый"));
        g_signal_connect(app.setEyeCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx >= 0 && idx <= 5) {
                g_app->settings.overrideSkinIris = true;
                g_app->settings.eyeTheme = (EyeColorTheme)idx;
                g_app->settings.save();
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setEyeCombo, 1, r++, 2, 1);

        // 3. Keyboard + Import + Delete
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("键盘配色", "Keyboard", "Клавиатура")), 0, r, 1, 1);
        app.setKbCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setKbCombo, TRUE);
        g_signal_connect(app.setKbCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx < 0) return;
            if (idx < 3) {
                g_app->settings.keyboardTheme = (KeyboardTheme)idx;
                g_app->settings.customKeyboard.clear();
            } else if ((size_t)(idx - 3) < g_app->kbLibrary.skins.size()) {
                g_app->settings.customKeyboard = g_app->kbLibrary.skins[idx - 3].id;
            }
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            refreshSettingsWindow(*g_app);
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setKbCombo, 1, r, 1, 1);
        GtkWidget* kbActions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        GtkWidget* kbBtn = gtk_button_new_with_label(tr("导入", "Import", "Импорт"));
        g_signal_connect(kbBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { chooseKeyboardSkinFile(); }), nullptr);
        app.setDeleteKbBtn = gtk_button_new_with_label(tr("删除", "Delete", "Удалить"));
        gtk_style_context_add_class(gtk_widget_get_style_context(app.setDeleteKbBtn), "kuro-danger");
        g_signal_connect(app.setDeleteKbBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
            if (!g_app->settings.customKeyboard.empty()) confirmDeleteKeyboardSkin(g_app->settings.customKeyboard);
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(kbActions), kbBtn, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(kbActions), app.setDeleteKbBtn, FALSE, FALSE, 0);
        gtk_grid_attach(GTK_GRID(g), kbActions, 2, r++, 1, 1);

        // 3b. Keyboard RGB Glow (master toggle + 4 marquee modes on 1 compact row)
        app.setMarqueeChk = gtk_check_button_new_with_label(tr("键盘流光", "RGB Glow", "Подсветка"));
        g_signal_connect(app.setMarqueeChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.keyboardMarquee = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (g_app->setMarqueeModeCombo) {
                gtk_widget_set_sensitive(g_app->setMarqueeModeCombo, g_app->settings.keyboardMarquee ? TRUE : FALSE);
            }
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setMarqueeChk, 0, r, 1, 1);
        app.setMarqueeModeCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setMarqueeModeCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setMarqueeModeCombo), tr("循环播放全部（自动轮换）", "Cycle All (Auto-Rotate)", "Все по кругу (автосмена)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setMarqueeModeCombo), tr("单向扫描（左 → 右）", "Single Sweep (L → R)", "Одна волна (слева направо)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setMarqueeModeCombo), tr("循环环绕（无缝衔接）", "Loop Wrap (Seamless)", "Бесшовный цикл"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setMarqueeModeCombo), tr("涟漪扩散（中心向两侧）", "Ripple (Center → Edges)", "Рябь (от центра к краям)"));
        g_signal_connect(app.setMarqueeModeCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx >= 0 && idx <= 3) {
                g_app->settings.marqueeMode = (idx == 0) ? 3 : (idx - 1);
                g_app->settings.save();
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setMarqueeModeCombo, 1, r++, 2, 1);

        // 4. Outline + 5 Presets + Custom Color
        GtkWidget* outlineRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        app.setOutlineChk = gtk_check_button_new_with_label(tr("轮廓描边", "Outline", "Обводка"));
        g_signal_connect(app.setOutlineChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.whiteOutline = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            const gboolean on = g_app->settings.whiteOutline ? TRUE : FALSE;
            for (int i = 0; i < kuro_outline::kPresetCount; ++i) {
                if (g_app->setOutlinePresetBtns[i]) {
                    gtk_widget_set_sensitive(g_app->setOutlinePresetBtns[i], on);
                    gtk_widget_queue_draw(g_app->setOutlinePresetBtns[i]);
                }
            }
            if (g_app->setOutlineColorBtn) gtk_widget_set_sensitive(g_app->setOutlineColorBtn, on);
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(outlineRow), app.setOutlineChk, FALSE, FALSE, 0);

        GtkWidget* swatchBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
        for (int i = 0; i < kuro_outline::kPresetCount; ++i) {
            GtkWidget* btn = gtk_button_new();
            gtk_button_set_relief(GTK_BUTTON(btn), GTK_RELIEF_NONE);
            gtk_style_context_add_class(gtk_widget_get_style_context(btn), "kuro-swatch");
            gtk_widget_set_size_request(btn, 22, 22);
            const auto& pr = kuro_outline::kPresets[i];
            std::string tip = std::string(tr(pr.zh, pr.en, pr.ru)) + " (" + pr.hex + ")";
            gtk_widget_set_tooltip_text(btn, tip.c_str());

            GtkWidget* dot = gtk_drawing_area_new();
            gtk_widget_set_size_request(dot, 22, 22);
            auto drawSwatchDot = +[](GtkWidget* w, cairo_t* cr, gpointer data) -> gboolean {
                const int idx = GPOINTER_TO_INT(data);
                if (!g_app || idx < 0 || idx >= kuro_outline::kPresetCount) return FALSE;
                const int ww = gtk_widget_get_allocated_width(w);
                const int hh = gtk_widget_get_allocated_height(w);
                const double cx = ww * 0.5;
                const double cy = hh * 0.5;
                const double box = (double)std::min(ww, hh);
                const double alpha = gtk_widget_is_sensitive(w) ? 1.0 : 0.35;
                const bool selected = (kuro_outline::presetIndex(g_app->settings.outlineColor) == idx);
                constexpr double kPi2 = 6.28318530717958647692;
                if (selected) {
                    cairo_set_source_rgba(cr, 0.075, 0.075, 0.086, alpha);
                    cairo_set_line_width(cr, 1.6);
                    cairo_arc(cr, cx, cy, box * 0.5 - 1.2, 0.0, kPi2);
                    cairo_stroke(cr);
                }
                const double rad = box * 0.5 - (selected ? 3.5 : 2.5);
                const kuro_outline::RGB c = kuro_outline::kPresets[idx].rgb;
                cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, alpha);
                cairo_arc(cr, cx, cy, rad, 0.0, kPi2);
                cairo_fill(cr);
                cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.24 * alpha);
                cairo_set_line_width(cr, 0.85);
                cairo_arc(cr, cx, cy, rad - 0.4, 0.0, kPi2);
                cairo_stroke(cr);
                return FALSE;
            };
            g_signal_connect(dot, "draw", G_CALLBACK(drawSwatchDot), GINT_TO_POINTER(i));
            gtk_container_add(GTK_CONTAINER(btn), dot);
            auto onClickSwatch = +[](GtkButton*, gpointer data) {
                const int idx = GPOINTER_TO_INT(data);
                if (!g_app || idx < 0 || idx >= kuro_outline::kPresetCount) return;
                g_app->settings.outlineColor = kuro_outline::kPresets[idx].hex;
                g_app->settings.save();
                for (int j = 0; j < kuro_outline::kPresetCount; ++j) {
                    if (g_app->setOutlinePresetBtns[j]) gtk_widget_queue_draw(g_app->setOutlinePresetBtns[j]);
                }
                if (g_app->setOutlineColorBtn) {
                    const kuro_outline::RGB c = kuro_outline::kPresets[idx].rgb;
                    GdkRGBA rgba = { c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0 };
                    g_app->settingsUpdating = true;
                    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(g_app->setOutlineColorBtn), &rgba);
                    g_app->settingsUpdating = false;
                }
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            };
            g_signal_connect(btn, "clicked", G_CALLBACK(onClickSwatch), GINT_TO_POINTER(i));
            app.setOutlinePresetBtns[i] = btn;
            gtk_box_pack_start(GTK_BOX(swatchBox), btn, FALSE, FALSE, 0);
        }

        app.setOutlineColorBtn = gtk_color_button_new();
        gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(app.setOutlineColorBtn), FALSE);
        gtk_color_button_set_title(GTK_COLOR_BUTTON(app.setOutlineColorBtn),
                                   tr("选择描边颜色", "Choose Outline Color", "Выбор цвета обводки"));
        gtk_widget_set_tooltip_text(app.setOutlineColorBtn,
                                    tr("自定义描边颜色", "Custom outline color", "Свой цвет обводки"));
        auto onColorSet = +[](GtkColorButton* b, gpointer) {
            if (!g_app || g_app->settingsUpdating) return;
            GdkRGBA rgba = {};
            gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(b), &rgba);
            auto toByte = [](double v) -> uint8_t {
                return (uint8_t)std::clamp((int)std::lround(v * 255.0), 0, 255);
            };
            g_app->settings.outlineColor = kuro_outline::formatHex(toByte(rgba.red), toByte(rgba.green), toByte(rgba.blue));
            g_app->settings.save();
            for (int j = 0; j < kuro_outline::kPresetCount; ++j) {
                if (g_app->setOutlinePresetBtns[j]) gtk_widget_queue_draw(g_app->setOutlinePresetBtns[j]);
            }
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        };
        g_signal_connect(app.setOutlineColorBtn, "color-set", G_CALLBACK(onColorSet), nullptr);
        gtk_box_pack_start(GTK_BOX(swatchBox), app.setOutlineColorBtn, FALSE, FALSE, 4);
        gtk_box_pack_end(GTK_BOX(outlineRow), swatchBox, FALSE, FALSE, 0);
        gtk_grid_attach(GTK_GRID(g), outlineRow, 0, r++, 3, 1);

        // 5. Scale + Reset Pose
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("桌宠大小", "Scale", "Размер")), 0, r, 1, 1);
        app.setScaleSlider = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 45.0, 250.0, 1.0);
        gtk_scale_set_draw_value(GTK_SCALE(app.setScaleSlider), FALSE);
        gtk_widget_set_hexpand(app.setScaleSlider, TRUE);
        g_signal_connect(app.setScaleSlider, "value-changed", G_CALLBACK(+[](GtkRange* range, gpointer) {
            if (g_app->settingsUpdating) return;
            double pct = std::round(gtk_range_get_value(range));
            g_app->settings.scale = (float)(pct / 100.0);
            applyWindowScaleAndPos(*g_app, true);
            if (g_app->setScaleLabel) {
                char buf[32]; std::snprintf(buf, sizeof(buf), "%.0f%%", pct);
                gtk_label_set_text(GTK_LABEL(g_app->setScaleLabel), buf);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setScaleSlider, 1, r, 1, 1);
        GtkWidget* scaleBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        app.setScaleLabel = gtk_label_new("100%");
        gtk_widget_set_size_request(app.setScaleLabel, 40, -1);
        GtkWidget* resetBtn = gtk_button_new_with_label(tr("重置位置", "Reset", "Сбросить"));
        g_signal_connect(resetBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
            g_app->settings.scale = 1.0f;
            g_app->settings.rotationDeg = 0.0f;
            g_app->settings.flipHorizontal = false;
            g_app->settings.posX = -99999;
            g_app->settings.posY = -99999;
            applyWindowScaleAndPos(*g_app, false);
            refreshSettingsWindow(*g_app);
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(scaleBox), app.setScaleLabel, FALSE, FALSE, 0);
        gtk_box_pack_end(GTK_BOX(scaleBox), resetBtn, FALSE, FALSE, 0);
        gtk_grid_attach(GTK_GRID(g), scaleBox, 2, r++, 1, 1);

        // 5b. Tilt Angle (-180°..180°) + Reset 0°
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("倾斜角度", "Tilt Angle", "Наклон")), 0, r, 1, 1);
        app.setRotSlider = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -180.0, 180.0, 1.0);
        gtk_scale_set_draw_value(GTK_SCALE(app.setRotSlider), FALSE);
        gtk_widget_set_hexpand(app.setRotSlider, TRUE);
        g_signal_connect(app.setRotSlider, "value-changed", G_CALLBACK(+[](GtkRange* range, gpointer) {
            if (g_app->settingsUpdating) return;
            int deg = (int)std::lround(gtk_range_get_value(range));
            for (int snap : {-180, -90, 0, 90, 180}) {
                if (std::abs(deg - snap) <= 4) { deg = snap; break; }
            }
            g_app->settings.rotationDeg = (float)deg;
            g_app->settings.save();
            if (g_app->setRotLabel) {
                char buf[32]; std::snprintf(buf, sizeof(buf), "%d°", deg);
                gtk_label_set_text(GTK_LABEL(g_app->setRotLabel), buf);
            }
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setRotSlider, 1, r, 1, 1);
        GtkWidget* rotBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        app.setRotLabel = gtk_label_new("0°");
        gtk_widget_set_size_request(app.setRotLabel, 40, -1);
        GtkWidget* resetRotBtn = gtk_button_new_with_label(tr("回正 0°", "Reset 0°", "На 0°"));
        g_signal_connect(resetRotBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
            g_app->settings.rotationDeg = 0.0f;
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            refreshSettingsWindow(*g_app);
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(rotBox), app.setRotLabel, FALSE, FALSE, 0);
        gtk_box_pack_end(GTK_BOX(rotBox), resetRotBtn, FALSE, FALSE, 0);
        gtk_grid_attach(GTK_GRID(g), rotBox, 2, r++, 1, 1);

        // 6. Flip Horizontal + Level Keyboard
        GtkWidget* flipRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
        app.setFlipChk = gtk_check_button_new_with_label(tr("水平镜像翻转", "Flip Horizontal", "Отразить"));
        g_signal_connect(app.setFlipChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.flipHorizontal = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            updateInputShape(*g_app);
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        app.setLevelKeyboardChk = gtk_check_button_new_with_label(tr("键盘水平摆放", "Level Keyboard", "Ровная клавиатура"));
        g_signal_connect(app.setLevelKeyboardChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.levelKeyboard = gtk_toggle_button_get_active(b);
            KeyboardLayout::levelKeyboard() = g_app->settings.levelKeyboard;
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(flipRow), app.setFlipChk, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(flipRow), app.setLevelKeyboardChk, TRUE, TRUE, 0);
        gtk_grid_attach(GTK_GRID(g), flipRow, 0, r++, 3, 1);

        // 7. Key Sound
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("键盘音效", "Key Sound", "Звук клавиш")), 0, r, 1, 1);
        app.setKeySoundCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setKeySoundCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKeySoundCombo), tr("关闭", "Off", "Выкл."));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKeySoundCombo), tr("红轴（线性 · 沉稳）", "Linear (Red Switch)", "Линейные (красные)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKeySoundCombo), tr("茶轴（段落 · 温润）", "Tactile (Brown Switch)", "Тактильные (коричневые)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKeySoundCombo), tr("青轴（清脆 · 咔哒）", "Clicky (Blue Switch)", "Кликающие (синие)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setKeySoundCombo), tr("麻将音（厚润 · 咯哒）", "Mahjong (Marbly Thock)", "Маджонг (гулкий клик)"));
        g_signal_connect(app.setKeySoundCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.keySoundProfile = std::clamp((int)gtk_combo_box_get_active(cb), 0, 4);
            g_app->settings.save();
            g_app->keySound.configure(g_app->settings.keySoundProfile, g_app->settings.keySoundVolume);
            g_app->keySound.preview();
            if (g_app->setKeySoundVolume) {
                gtk_widget_set_sensitive(g_app->setKeySoundVolume,
                                         (g_app->settings.keySoundProfile != 0 || g_app->settings.purrMode != 0) ? TRUE : FALSE);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setKeySoundCombo, 1, r++, 2, 1);

        // 8. Cat Purring (off by default) + Unified Sound Volume Slider
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("呼噜声", "Cat Purring", "Мурлыканье")), 0, r, 1, 1);
        app.setPurrCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setPurrCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setPurrCombo), tr("关闭", "Off", "Выкл."));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setPurrCombo), tr("摸头与睡觉", "Pet & Sleep", "Поглаживание и сон"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setPurrCombo), tr("常驻白噪音（生气/眩晕停止）", "Always White Noise", "Постоянное (белый шум)"));
        g_signal_connect(app.setPurrCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.purrMode = std::clamp((int)gtk_combo_box_get_active(cb), 0, 2);
            g_app->settings.save();
            g_app->keySound.configurePurr(g_app->settings.purrMode, g_app->settings.keySoundVolume);
            g_app->keySound.previewPurr();
            if (g_app->setKeySoundVolume) {
                gtk_widget_set_sensitive(g_app->setKeySoundVolume,
                                         (g_app->settings.keySoundProfile != 0 || g_app->settings.purrMode != 0) ? TRUE : FALSE);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setPurrCombo, 1, r++, 2, 1);

        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("音量", "Volume", "Громкость")), 0, r, 1, 1);
        app.setKeySoundVolume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 5);
        gtk_scale_set_value_pos(GTK_SCALE(app.setKeySoundVolume), GTK_POS_RIGHT);
        gtk_widget_set_hexpand(app.setKeySoundVolume, TRUE);
        g_signal_connect(app.setKeySoundVolume, "value-changed", G_CALLBACK(+[](GtkRange* range, gpointer) {
            if (g_app->settingsUpdating) return;
            int vol = std::clamp((int)std::lround(gtk_range_get_value(range)), 0, 100);
            g_app->settings.keySoundVolume = vol;
            g_app->settings.purrVolume = vol;
            g_app->settings.save();
            g_app->keySound.configure(g_app->settings.keySoundProfile, vol);
            g_app->keySound.configurePurr(g_app->settings.purrMode, vol);
        }), nullptr);
        g_signal_connect(app.setKeySoundVolume, "button-release-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean {
            if (g_app->settings.keySoundProfile != 0) g_app->keySound.preview();
            else if (g_app->settings.purrMode != 0) g_app->keySound.previewPurr();
            return FALSE;
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setKeySoundVolume, 1, r++, 2, 1);
    }

    // Tab 1: Interaction & System (Core card + Progressive Disclosure Details card)
    {
        GtkWidget* tab1Wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        GtkWidget* g = gtk_grid_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(g), "kuro-card");
        gtk_grid_set_row_spacing(GTK_GRID(g), 8);
        gtk_grid_set_column_spacing(GTK_GRID(g), 10);
        gtk_box_pack_start(GTK_BOX(tab1Wrap), g, FALSE, FALSE, 0);
        int r = 0;

        auto attachPair = [&](GtkWidget* targetGrid, int& rowIdx, GtkWidget* left, GtkWidget* right) {
            GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
            gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
            gtk_box_pack_start(GTK_BOX(row), left, TRUE, TRUE, 0);
            gtk_box_pack_start(GTK_BOX(row), right, TRUE, TRUE, 0);
            gtk_grid_attach(GTK_GRID(targetGrid), row, 0, rowIdx++, 3, 1);
        };

        // Core Row 0: Auto Headphones | Always Hunt
        app.setAutoHeadphonesChk = gtk_check_button_new_with_label(tr("听歌自动戴耳机", "Auto Headphones on Music", "Наушники при музыке"));
        g_signal_connect(app.setAutoHeadphonesChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.autoHeadphonesOnMusic = gtk_toggle_button_get_active(b);
            if (!g_app->settings.autoHeadphonesOnMusic) g_app->physics.isMusicPlaying = false;
            g_app->settings.save();
        }), nullptr);
        app.setAlwaysHuntChk = gtk_check_button_new_with_label(tr("始终狩猎姿态", "Always Hunting Pose", "Всегда поза охоты"));
        g_signal_connect(app.setAlwaysHuntChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.alwaysHunt = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        attachPair(g, r, app.setAutoHeadphonesChk, app.setAlwaysHuntChk);

        // Core Row 1: Always On Top | Auto-Hide Fullscreen
        app.setTopmostChk = gtk_check_button_new_with_label(tr("全屏上方置顶", "Always On Top", "Поверх всех окон"));
        g_signal_connect(app.setTopmostChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.alwaysOnTop = gtk_toggle_button_get_active(b);
            applyWindowScaleAndPos(*g_app, false);
        }), nullptr);
        app.setAutohideChk = gtk_check_button_new_with_label(tr("全屏自动隐藏", "Auto-Hide Fullscreen", "Скрывать в полн."));
        g_signal_connect(app.setAutohideChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.autoHideFullscreen = gtk_toggle_button_get_active(b);
            g_app->lastFullscreenCheck = 0.0;
            g_app->settings.save();
            if (!g_app->settings.autoHideFullscreen && g_app->hiddenByFullscreen) {
                g_app->hiddenByFullscreen = false;
                if (g_app->isVisible) gtk_widget_show(g_app->window);
            }
        }), nullptr);
        attachPair(g, r, app.setTopmostChk, app.setAutohideChk);

        // Core Row 2: Click-Through | Launch at Login
        app.setClickThroughChk = gtk_check_button_new_with_label(tr("鼠标穿透（Alt 拖动）", "Click-Through (Alt)", "Сквозные клики (Alt)"));
        g_signal_connect(app.setClickThroughChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.fullClickThrough = gtk_toggle_button_get_active(b);
            updateInputShape(*g_app);
            g_app->settings.save();
        }), nullptr);
        app.setAutostartChk = gtk_check_button_new_with_label(tr("开机自动启动", "Launch at Login", "Запуск при входе"));
        g_signal_connect(app.setAutostartChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            setAutoStartEnabled(gtk_toggle_button_get_active(b));
        }), nullptr);
        attachPair(g, r, app.setClickThroughChk, app.setAutostartChk);

        // Core Row 3: Gamepad
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("手柄模式", "Gamepad", "Геймпад")), 0, r, 1, 1);
        app.setGamepadCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setGamepadCombo, TRUE);
        for (const auto* name : {tr("自动询问", "Ask Automatically", "Спрашивать при подключении"), "Xbox", "PlayStation", "Nintendo Switch", tr("关闭手柄模式", "Off", "Выключено")})
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setGamepadCombo), name);
        g_signal_connect(app.setGamepadCombo, "changed", G_CALLBACK(+[](GtkComboBox* combo, gpointer) {
            if (g_app->settingsUpdating) return;
            const int mode = gtk_combo_box_get_active(combo);
            if (mode < 0) return;
            g_app->settings.gamepad.mode = mode;
            g_app->gamepadDeferred = false;
            g_app->settings.save();
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setGamepadCombo, 1, r++, 2, 1);

        // Core Row 4: Tablet
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("数位板与触控笔", "Tablet & Stylus", "Планшет")), 0, r, 1, 1);
        app.setTabletCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setTabletCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTabletCombo), tr("自动检测", "Auto-Detect", "Автоопределение"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTabletCombo), tr("始终显示数位板", "Always Show Tablet", "Всегда планшет"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTabletCombo), tr("始终显示鼠标", "Always Show Mouse", "Всегда мышь"));
        g_signal_connect(app.setTabletCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx >= 0 && idx <= 2) {
                g_app->settings.tabletMode = idx;
                g_app->settings.save();
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setTabletCombo, 1, r++, 2, 1);

        // Core Row 5: OBS Capture + Hide Desktop
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("OBS 直播模式", "OBS Capture", "Захват в OBS")), 0, r, 1, 1);
        app.setObsCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setObsCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setObsCombo), tr("关闭（正常悬浮）", "Off (Normal Overlay)", "Выкл. (обычное окно поверх)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setObsCombo), tr("OBS 透明窗口捕获", "OBS Transparent Window", "OBS: прозрачное окно"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setObsCombo), tr("OBS 绿幕模式 (#00FF00)", "OBS Green Screen", "OBS: хромакей"));
        g_signal_connect(app.setObsCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx >= 0 && idx <= 2) {
                g_app->settings.obsCaptureMode = idx;
                if (idx == 0) g_app->settings.obsHideDesktop = false;
                g_app->settings.save();
                applyOBSMode(*g_app);
                refreshSettingsWindow(*g_app);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setObsCombo, 1, r, 1, 1);
        app.setObsHideChk = gtk_check_button_new_with_label(tr("隐藏桌面小猫", "Hide Desktop", "Скрыть на столе"));
        g_signal_connect(app.setObsHideChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.obsHideDesktop = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            applyOBSMode(*g_app);
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setObsHideChk, 2, r++, 1, 1);

        // Core Row 6: Language
        gtk_grid_attach(GTK_GRID(g), leftLabel(tr("语言 / Language", "Language", "Язык")), 0, r, 1, 1);
        app.setLangCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setLangCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setLangCombo), "简体中文");
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setLangCombo), "English");
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setLangCombo), "Русский");
        g_signal_connect(app.setLangCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int active = gtk_combo_box_get_active(cb);
            int newLang = kuro_i18n::clampLanguage(active);
            if (active >= 0 && newLang != g_app->settings.language) {
                g_app->settings.language = newLang;
                kuro_i18n::currentLanguage() = newLang;
                g_app->settings.save();
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
                GtkWidget* old = g_app->settingsWindow;
                if (old) gtk_widget_destroy(old);
                g_idle_add(+[](gpointer) -> gboolean { showSettingsWindow(); return G_SOURCE_REMOVE; }, nullptr);
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(g), app.setLangCombo, 1, r++, 2, 1);

        // Progressive Disclosure Card: Animation & Bubble Details
        GtkWidget* detailCard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_style_context_add_class(gtk_widget_get_style_context(detailCard), "kuro-card");
        GtkWidget* expander = gtk_expander_new(tr(
            "动作与气泡细节微调（气泡字符 / 尾巴打字 / 挣扎与生气表情）",
            "Animation & Bubble Details (Legends / Tail / Drag / Anger)",
            "Детали анимации (символы / хвост / за шкирку / злость)"
        ));
        gtk_expander_set_expanded(GTK_EXPANDER(expander), FALSE);
        GtkWidget* dg = gtk_grid_new();
        gtk_widget_set_margin_top(dg, 8);
        gtk_grid_set_row_spacing(GTK_GRID(dg), 8);
        gtk_grid_set_column_spacing(GTK_GRID(dg), 10);
        int dr = 0;

        app.setKeyBadgesChk = gtk_check_button_new_with_label(tr("按键提示气泡", "Key Badges", "Пузырьки клавиш"));
        g_signal_connect(app.setKeyBadgesChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.showKeyBadges = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        app.setMouseBadgesChk = gtk_check_button_new_with_label(tr("鼠标点击提示", "Mouse Badges", "Клики мыши"));
        g_signal_connect(app.setMouseBadgesChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.showMouseBadges = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        attachPair(dg, dr, app.setKeyBadgesChk, app.setMouseBadgesChk);

        app.setLegendsChk = gtk_check_button_new_with_label(tr("显示键盘字符", "Show Keycap Legends", "Символы клавиш"));
        g_signal_connect(app.setLegendsChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.showKeyLegends = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        app.setSkinSwapChk = gtk_check_button_new_with_label(tr("换肤顶头动画", "Skin Swap Anim", "Аним. смены скина"));
        g_signal_connect(app.setSkinSwapChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.skinSwapAnimation = gtk_toggle_button_get_active(b);
            g_app->settings.save();
            if (!g_app->settings.skinSwapAnimation) g_app->physics.skinSwap.cancel();
            if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
        }), nullptr);
        attachPair(dg, dr, app.setLegendsChk, app.setSkinSwapChk);

        gtk_grid_attach(GTK_GRID(dg), leftLabel(tr("多键打字方式", "Multi-Key Typing", "Многоклавишный")), 0, dr, 1, 1);
        app.setTypingLimbCombo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(app.setTypingLimbCombo, TRUE);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTypingLimbCombo), tr("后脚 + 尾巴（3键后脚 / 4键尾巴）", "Hind Foot + Tail (3-Key / 4-Key)", "Задняя лапа + хвост (3 / 4)"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTypingLimbCombo), tr("仅后脚打字（关闭尾巴打字）", "Hind Foot Only (No Tail)", "Только задняя лапа"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTypingLimbCombo), tr("仅尾巴打字", "Tail Typing Only", "Только хвост"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app.setTypingLimbCombo), tr("仅两只前爪打字（关闭后脚与尾巴）", "Two Front Paws Only", "Только передние лапы"));
        g_signal_connect(app.setTypingLimbCombo, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer) {
            if (g_app->settingsUpdating) return;
            int idx = gtk_combo_box_get_active(cb);
            if (idx >= 0 && idx <= 3) {
                g_app->settings.footEasterEgg = (idx == 0 || idx == 1);
                g_app->settings.tailEasterEgg = (idx == 0 || idx == 2);
                g_app->settings.save();
            }
        }), nullptr);
        gtk_grid_attach(GTK_GRID(dg), app.setTypingLimbCombo, 1, dr++, 2, 1);

        app.setDragAnimChk = gtk_check_button_new_with_label(tr("拎起挣扎动画", "Scruff Lift Anim", "Аним. за шкирку"));
        g_signal_connect(app.setDragAnimChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.enableDragAnimation = gtk_toggle_button_get_active(b);
            g_app->settings.save();
        }), nullptr);
        app.setAngerChk = gtk_check_button_new_with_label(tr("快打生气表情", "Fast-Type Anger", "Злость при наборе"));
        g_signal_connect(app.setAngerChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.enableAnger = gtk_toggle_button_get_active(b);
            g_app->settings.save();
        }), nullptr);
        attachPair(dg, dr, app.setDragAnimChk, app.setAngerChk);

        app.setPetChk = gtk_check_button_new_with_label(tr("摸头互动反应", "Head Petting", "Поглаживание"));
        g_signal_connect(app.setPetChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.petInteraction = gtk_toggle_button_get_active(b);
            g_app->settings.save();
        }), nullptr);
        app.setHighFpsChk = gtk_check_button_new_with_label(tr("高帧率 60fps", "High FPS (60fps)", "60 fps"));
        g_signal_connect(app.setHighFpsChk, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer) {
            if (g_app->settingsUpdating) return;
            g_app->settings.highFrameRate = gtk_toggle_button_get_active(b);
            g_app->settings.save();
        }), nullptr);
        attachPair(dg, dr, app.setPetChk, app.setHighFpsChk);

        gtk_container_add(GTK_CONTAINER(expander), dg);
        g_signal_connect(expander, "notify::expanded", G_CALLBACK(+[](GObject*, GParamSpec*, gpointer) {
            if (g_app && g_app->settingsWindow) {
                int cw = 520;
                int ch = 486;
                gtk_window_get_size(GTK_WINDOW(g_app->settingsWindow), &cw, &ch);
                gtk_window_resize(GTK_WINDOW(g_app->settingsWindow), cw, 1);
            }
        }), nullptr);
        gtk_box_pack_start(GTK_BOX(detailCard), expander, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(tab1Wrap), detailCard, FALSE, FALSE, 0);
        gtk_stack_add_titled(GTK_STACK(stack), tab1Wrap, "interaction", tr("互动与系统", "Interaction & System", "Поведение и система"));
    }

    // Tab 2: Support Author (Embedded WeChat Reward QR, zero external files)
    {
        GtkWidget* tab2Wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        GtkWidget* card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_style_context_add_class(gtk_widget_get_style_context(card), "kuro-card");

        GtkWidget* heading = gtk_label_new(tr("感谢喜欢 KuroCat 🐾", "Thank you for loving KuroCat 🐾", "Спасибо за любовь к KuroCat 🐾"));
        gtk_style_context_add_class(gtk_widget_get_style_context(heading), "kuro-title");
        gtk_box_pack_start(GTK_BOX(card), heading, FALSE, FALSE, 2);

        GtkWidget* note = gtk_label_new(tr(
            "KuroCat 完全免费开源、无广告、零隐私收集。如果这只小猫陪伴了你的日常工作、学习与直播，欢迎微信扫码请作者喝杯咖啡，助力持续维护更新 ☕",
            "KuroCat is free, open-source, ad-free, and zero-telemetry. If this little cat keeps you company during work, study, or streams, scan with WeChat to buy the author a coffee ☕",
            "KuroCat полностью бесплатен, с открытым исходным кодом и без телеметрии. Если котёнок радует вас во время работы или стримов, поддержите автора через WeChat ☕"
        ));
        gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
        gtk_label_set_justify(GTK_LABEL(note), GTK_JUSTIFY_CENTER);
        gtk_label_set_max_width_chars(GTK_LABEL(note), 56);
        gtk_style_context_add_class(gtk_widget_get_style_context(note), "kuro-sub");
        gtk_box_pack_start(GTK_BOX(card), note, FALSE, FALSE, 0);

        GtkWidget* qrHolder = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_halign(qrHolder, GTK_ALIGN_CENTER);
        gtk_style_context_add_class(gtk_widget_get_style_context(qrHolder), "kuro-qr-frame");
        if (GdkPixbuf* pb = loadRewardQrPixbuf(224, 243)) {
            GtkWidget* img = gtk_image_new_from_pixbuf(pb);
            g_object_unref(pb);
            gtk_box_pack_start(GTK_BOX(qrHolder), img, FALSE, FALSE, 0);
        }
        gtk_box_pack_start(GTK_BOX(card), qrHolder, FALSE, FALSE, 4);

        GtkWidget* cap = gtk_label_new(tr(
            "打开微信扫一扫赞赏 · 也欢迎去 GitHub 点颗 ⭐ Star",
            "Scan with WeChat · Stars on GitHub are warmly appreciated ⭐",
            "Сканируйте в WeChat · Будем рады звёздочке на GitHub ⭐"
        ));
        gtk_style_context_add_class(gtk_widget_get_style_context(cap), "kuro-sub");
        gtk_box_pack_start(GTK_BOX(card), cap, FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(tab2Wrap), card, FALSE, FALSE, 0);
        gtk_stack_add_titled(GTK_STACK(stack), tab2Wrap, "support", tr("赞赏作者", "Support Author", "Поддержать"));
    }

    // Bottom Clean Action Bar (Website, Workshop, GitHub, Skins Dir + Import Skin…)
    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(outer), sep, FALSE, FALSE, 2);
    GtkWidget* footerRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* websiteBtn = gtk_button_new_with_label(tr("官网", "Website", "Сайт"));
    g_signal_connect(websiteBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
        openUrlInBrowser("https://kurocat.cc");
    }), nullptr);
    gtk_box_pack_start(GTK_BOX(footerRow), websiteBtn, FALSE, FALSE, 0);

    GtkWidget* workshopBtn = gtk_button_new_with_label(tr("皮肤工坊", "Workshop", "Мастерская"));
    g_signal_connect(workshopBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
        openUrlInBrowser("https://workshop.kurocat.cc/");
    }), nullptr);
    gtk_box_pack_start(GTK_BOX(footerRow), workshopBtn, FALSE, FALSE, 0);

    GtkWidget* githubBtn = gtk_button_new_with_label("GitHub ⭐");
    g_signal_connect(githubBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
        openUrlInBrowser("https://github.com/chanke17/KuroCat");
    }), nullptr);
    gtk_box_pack_start(GTK_BOX(footerRow), githubBtn, FALSE, FALSE, 0);

    GtkWidget* skinsDirBtn = gtk_button_new_with_label(tr("皮肤目录", "Skins Dir", "Папка"));
    g_signal_connect(skinsDirBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
        SkinLibrary::ensureDir();
        openUrlInBrowser(SkinLibrary::dir());
    }), nullptr);
    gtk_box_pack_start(GTK_BOX(footerRow), skinsDirBtn, FALSE, FALSE, 0);

    GtkWidget* importBtn = gtk_button_new_with_label(tr("导入皮肤…", "Import Skin…", "Импорт скина…"));
    gtk_style_context_add_class(gtk_widget_get_style_context(importBtn), "kuro-primary");
    g_signal_connect(importBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { chooseSkinFile(); }), nullptr);
    gtk_box_pack_end(GTK_BOX(footerRow), importBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), footerRow, FALSE, FALSE, 0);

    refreshSettingsWindow(app);
    gtk_widget_show_all(win);
    gtk_window_present(GTK_WINDOW(win));
}

static void showChangelogDialog() {
    if (!g_app) return;
    g_app->settings.lastSeenChangelogVersion = APP_VERSION;
    g_app->settings.save();
    const int lang = kuro_i18n::clampLanguage(g_app->settings.language);
    auto tr = [&](const char* zh, const char* eng, const char* ru) -> const char* { return kuro_i18n::pick(lang, zh, eng, ru); };
    std::string heading = std::string(tr("✨ KuroCat v", "✨ What's New in KuroCat v", "✨ Что нового в KuroCat v")) + APP_VERSION + (lang == kuro_i18n::LANG_ZH ? " 更新日志" : "");
    std::string body = tr(
        "• 修复顶头切换猫咪动画（#151）：彻底修复睡眠/闲置状态下切换皮肤时顶头动画被回退中断、皮肤增删后缓存未即时刷新及帧循环唤醒时序问题。\n\n"
        "• 修复 OBS 透明直播捕获与多屏视线校准（#89）：修复开启「隐藏桌面 + OBS 透明直播捕获」及异形/负坐标多显示器场景下屏外坐标污染导致的窗口位置漂移与眼神追踪方向错位。\n\n"
        "• 皮肤工坊复刻经典默认狸花猫（#181）：初代内置狸花猫已官方复刻上架皮肤工坊，可随时下载导入。",
        "• Fixed Head-Bump Skin Swap Animation (#151): Fixed an issue where switching skins while sleeping or idle could interrupt or skip the head-bump transition, along with stale skin caches and frame-loop wake timing across all platforms.\n\n"
        "• Fixed OBS Transparent Capture & Multi-Monitor Gaze (#89): Fixed window anchor drift and off-target eye tracking caused by off-screen parking coordinates under Hide Desktop + Transparent Live Capture and negative/mixed-DPI multi-monitor layouts.\n\n"
        "• Classic Default Tabby in Workshop (#181): The original built-in tabby cat is now officially recreated and available in the Skin Workshop.",
        "• Исправлена анимация смены скина с ударом головой (#151): устранены прерывания анимации в режиме сна/простоя, устаревший кэш скинов и сбои пробуждения цикла кадров на всех платформах.\n\n"
        "• Исправлено отслеживание взгляда в режиме OBS с скрытием рабочего стола (#89): устранены смещение позиции окна и неверное направление взгляда при скрытии за пределы экрана и на многомониторных конфигурациях с разным DPI.\n\n"
        "• Классический полосатый кот в Мастерской (#181): оригинальный встроенный полосатый кот официально воссоздан и доступен в Мастерской скинов."
    );
    GtkWidget* dlg = gtk_message_dialog_new(
        nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_INFO, GTK_BUTTONS_NONE,
        "%s", heading.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", body.c_str());
    gtk_dialog_add_button(GTK_DIALOG(dlg), tr("打开设置", "Open Settings", "Открыть настройки"), GTK_RESPONSE_ACCEPT);
    gtk_dialog_add_button(GTK_DIALOG(dlg), tr("知道了", "Got It", "Понятно"), GTK_RESPONSE_CLOSE);
    g_signal_connect(dlg, "response", G_CALLBACK(+[](GtkDialog* d, gint resp, gpointer) {
        if (resp == GTK_RESPONSE_ACCEPT) showSettingsWindow();
        gtk_widget_destroy(GTK_WIDGET(d));
    }), nullptr);
    gtk_widget_show_all(dlg);
}

static void showInputPermissionHintDialog(LinuxApp& app, bool manual) {
    if (app.permissionHintDialog) {
        if (app.permissionHintStatusLabel) {
            gtk_label_set_text(GTK_LABEL(app.permissionHintStatusLabel), app.input.statusText().c_str());
        }
        gtk_window_present(GTK_WINDOW(app.permissionHintDialog));
        return;
    }

    CatSettings::PermissionHintState hintState = CatSettings::loadPermissionHint();
    if (!manual) {
        if (!app.input.needsPermissionHint()) return;
        if (hintState.declined || hintState.inputRuleOfferedFor == APP_VERSION) return;
        hintState.inputRuleOfferedFor = APP_VERSION;
        CatSettings::savePermissionHint(hintState);
    }

    const int lang = kuro_i18n::clampLanguage(app.settings.language);
    auto tr = [&](const char* zh, const char* eng, const char* ru) -> const char* {
        return kuro_i18n::pick(lang, zh, eng, ru);
    };

    GtkWidget* dlg = gtk_dialog_new_with_buttons(
        tr("Wayland 输入权限说明", "Wayland Input Permission", "Права ввода в Wayland"),
        nullptr,
        GTK_DIALOG_DESTROY_WITH_PARENT,
        tr("重试检测", "Retry", "Повторить"), GTK_RESPONSE_APPLY,
        tr("关闭", "Close", "Закрыть"), GTK_RESPONSE_CLOSE,
        nullptr);
    gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);

    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(area), 14);
    gtk_box_set_spacing(GTK_BOX(area), 10);

    GtkWidget* statusLbl = gtk_label_new(app.input.statusText().c_str());
    gtk_widget_set_halign(statusLbl, GTK_ALIGN_START);
    gtk_label_set_justify(GTK_LABEL(statusLbl), GTK_JUSTIFY_LEFT);
    gtk_label_set_line_wrap(GTK_LABEL(statusLbl), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(statusLbl), 58);
    gtk_box_pack_start(GTK_BOX(area), statusLbl, FALSE, FALSE, 0);

    const char* body = tr(
        "当前处于 Wayland 会话，应用无法读取 /dev/input/event* 设备，因此键鼠仅在浏览器等 XWayland 应用内生效，在桌面、文件管理器与控制中心等原生窗口中不会响应。\n\n"
        "KuroCat 不在运行时请求提权，请任选以下方式启用全局监听（使用 udev uaccess 为当前登录会话授予 ACL，注销即回收）：\n\n"
        "1. 改用 .deb 安装包：安装时自动写入并重载 udev 规则，注销并重新登录后生效；卸载包时自动清理。\n"
        "2. 交给管理员配置：将安装包中的 99-kurocat-input-uaccess.rules 安装到 /etc/udev/rules.d/（权限 0644）或运行 bash install.sh --with-input-access，然后执行 udevadm control --reload-rules && udevadm trigger --subsystem-match=input 并重新登录。\n\n"
        "权限就绪后，点击下方「重试检测」即可免重启生效。",
        "You are in a Wayland session and KuroCat cannot read /dev/input/event*. Input only works inside XWayland apps (such as browsers) and will not respond on the desktop, file manager, or system settings.\n\n"
        "KuroCat does not elevate privileges at runtime. Choose either option to enable global monitoring (uses udev uaccess ACL scoped to your active login session):\n\n"
        "1. Install the .deb package: writes and reloads the udev rule automatically; log out and log back in to apply, and removing the package cleans it up.\n"
        "2. Ask an administrator: install 99-kurocat-input-uaccess.rules from the archive to /etc/udev/rules.d/ (mode 0644) or run bash install.sh --with-input-access, then run udevadm control --reload-rules && udevadm trigger --subsystem-match=input and log in again.\n\n"
        "Once access is granted, click \"Retry\" below to activate without restarting KuroCat.",
        "Активен сеанс Wayland, и KuroCat не может читать /dev/input/event*. Ввод работает только в приложениях XWayland (например, в браузерах) и не реагирует на рабочем столе, в файловом менеджере и системных настройках.\n\n"
        "KuroCat не запрашивает права администратора во время работы. Выберите один из способов включить глобальный ввод (через udev uaccess ACL только для текущего сеанса входа):\n\n"
        "1. Установите пакет .deb: правило udev записывается и перезагружается автоматически; перелогиньтесь для применения. При удалении пакета правило удаляется само.\n"
        "2. Обратитесь к администратору: установите 99-kurocat-input-uaccess.rules из архива в /etc/udev/rules.d/ (права 0644) или выполните bash install.sh --with-input-access, затем запустите udevadm control --reload-rules && udevadm trigger --subsystem-match=input и перелогиньтесь.\n\n"
        "Когда права появятся, нажмите «Повторить» ниже — перезапускать KuroCat не нужно.");
    GtkWidget* bodyLbl = gtk_label_new(body);
    gtk_widget_set_halign(bodyLbl, GTK_ALIGN_START);
    gtk_label_set_justify(GTK_LABEL(bodyLbl), GTK_JUSTIFY_LEFT);
    gtk_label_set_line_wrap(GTK_LABEL(bodyLbl), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(bodyLbl), 58);
    gtk_label_set_selectable(GTK_LABEL(bodyLbl), TRUE);
    gtk_box_pack_start(GTK_BOX(area), bodyLbl, FALSE, FALSE, 0);

    GtkWidget* declineChk = gtk_check_button_new_with_label(
        tr("不再提示", "Don't show again", "Больше не показывать"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(declineChk), hintState.declined ? TRUE : FALSE);
    gtk_box_pack_start(GTK_BOX(area), declineChk, FALSE, FALSE, 2);

    app.permissionHintDialog = dlg;
    app.permissionHintStatusLabel = statusLbl;
    app.permissionHintDeclineChk = declineChk;

    g_signal_connect(dlg, "response", G_CALLBACK(+[](GtkDialog* d, gint resp, gpointer) {
        if (resp == GTK_RESPONSE_APPLY) {
            if (g_app) {
                g_app->input.reopenEvdev();
                if (g_app->permissionHintStatusLabel) {
                    gtk_label_set_text(GTK_LABEL(g_app->permissionHintStatusLabel), g_app->input.statusText().c_str());
                }
            }
            return;
        }
        if (g_app && g_app->permissionHintDeclineChk) {
            auto st = CatSettings::loadPermissionHint();
            st.inputRuleOfferedFor = APP_VERSION;
            st.declined = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(g_app->permissionHintDeclineChk)) ? true : false;
            CatSettings::savePermissionHint(st);
        }
        gtk_widget_destroy(GTK_WIDGET(d));
    }), nullptr);
    g_signal_connect(dlg, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer) {
        if (g_app) {
            g_app->permissionHintDialog = nullptr;
            g_app->permissionHintStatusLabel = nullptr;
            g_app->permissionHintDeclineChk = nullptr;
        }
    }), nullptr);
    gtk_widget_show_all(dlg);
}

static void showPopupMenu(LinuxApp& app, GdkEventButton* evt) {
    GtkWidget* menu = gtk_menu_new();

    auto addDisabled = [&](const std::string& label) {
        GtkWidget* it = gtk_menu_item_new_with_label(label.c_str());
        gtk_widget_set_sensitive(it, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    };
    auto addSep = [&]() {
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    };
    auto addAction = [&](const char* label, GCallback cb, gpointer data = nullptr) {
        GtkWidget* it = gtk_menu_item_new_with_label(label);
        g_signal_connect(it, "activate", cb, data);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    };

    const int lang = kuro_i18n::clampLanguage(app.settings.language);
    auto tr = [&](const char* zh, const char* eng, const char* ru) -> const char* { return kuro_i18n::pick(lang, zh, eng, ru); };

    // 1. Merged 1-line Status + Today Stats (clickable to open Wayland evdev guidance/recheck if missing)
    const bool needsInputPerm = (app.input.isWaylandSession() && !app.input.isEvdevActive)
        || (!app.input.isEvdevActive && !app.input.isXI2Active);
    if (needsInputPerm) {
        std::string permLbl = app.input.statusText()
            + tr(" — 点击查看说明 / 重试…", " — Click to fix / retry…", " — Настройка / повторить…");
        addAction(permLbl.c_str(), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            if (g_app) showInputPermissionHintDialog(*g_app, true);
        }));
    } else {
        const std::string today = std::to_string(app.input.totalKeystrokesToday);
        const std::string kpm = std::to_string(app.input.currentKPM());
        const std::string pets = std::to_string(app.physics.totalPetSessions);
        addDisabled(TS("🟢 监听中 · 今日 " + today + " 键 · KPM " + kpm + " · 摸猫 " + pets,
                       "🟢 Active · Today " + today + " · KPM " + kpm + " · Pets " + pets,
                       "🟢 Активно · Сегодня " + today + " · KPM " + kpm + " · Погладили " + pets));
    }
    addSep();

    // 2. Hide / Show Pet
    addAction(app.isVisible ? tr("隐藏桌宠", "Hide Pet", "Скрыть питомца") : tr("显示桌宠", "Show Pet", "Показать питомца"), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
        g_app->isVisible = !g_app->isVisible;
        if (!g_app->isVisible) g_app->keySound.silencePurr();
        g_app->hiddenByFullscreen = false;
        if (g_app->isVisible) {
            gtk_widget_show(g_app->window);
            if (g_app->settings.obsCaptureMode > 0 && g_app->settings.obsHideDesktop) applyOBSMode(*g_app);
        } else {
            gtk_widget_hide(g_app->window);
        }
    }));

    // 3. Cat Skin submenu (4 built-in + imported + Import / Open Skins Folder / Workshop)
    {
        GtkWidget* sub = gtk_menu_new();
        bool customActive = app.skins.find(app.settings.customSkin) != nullptr;
        auto addCoat = [&](const char* lbl, CatCoatTheme c) {
            GtkWidget* it = gtk_check_menu_item_new_with_label(lbl);
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), !customActive && app.settings.coatTheme == c);
            g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer p) {
                auto coat = (CatCoatTheme)(intptr_t)p;
                g_app->settings.overrideSkinIris = false;
                g_app->settings.coatTheme = coat;
                g_app->settings.customSkin.clear();
                g_app->settings.eyeTheme = coat == CatCoatTheme::Siamese ? EyeColorTheme::SiameseBlue :
                    (coat == CatCoatTheme::ClassicBlack ? EyeColorTheme::NeonChartreuse :
                    (coat == CatCoatTheme::Shorthair ? EyeColorTheme::ReferenceHazel : EyeColorTheme::WarmAmber));
                g_app->settings.save();
                syncSkinSwapNow(*g_app);
                updateInputShape(*g_app);
                if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
                refreshSettingsWindow(*g_app);
            }), (gpointer)(intptr_t)c);
            gtk_menu_shell_append(GTK_MENU_SHELL(sub), it);
        };
        addCoat(tr("经典小黑猫 (原版)", "Classic Black Cat", "Классический чёрный кот"), CatCoatTheme::ClassicBlack);
        addCoat(tr("挖煤暹罗猫", "Siamese Cat", "Сиамский кот"), CatCoatTheme::Siamese);
        addCoat(tr("美短（银虎斑加白）", "Silver Tabby Shorthair", "Серебристый табби с белым"), CatCoatTheme::Shorthair);
        addCoat(tr("橘白猫", "Orange & White Cat", "Рыже-белый кот"), CatCoatTheme::OrangeWhite);
        if (!app.skins.skins.empty()) gtk_menu_shell_append(GTK_MENU_SHELL(sub), gtk_separator_menu_item_new());
        for (const SkinSpec& s : app.skins.skins) {
            GtkWidget* it = gtk_check_menu_item_new_with_label(s.name.c_str());
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), app.settings.customSkin == s.id);
            g_object_set_data_full(G_OBJECT(it), "skin-id", g_strdup(s.id.c_str()), g_free);
            g_signal_connect(it, "activate", G_CALLBACK(+[](GtkMenuItem* item, gpointer) {
                selectCustomSkin(*g_app, (const char*)g_object_get_data(G_OBJECT(item), "skin-id"));
            }), nullptr);
            gtk_menu_shell_append(GTK_MENU_SHELL(sub), it);
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(sub), gtk_separator_menu_item_new());
        GtkWidget* importItem = gtk_menu_item_new_with_label(tr("导入皮肤…", "Import Skin…", "Импорт скина…"));
        g_signal_connect(importItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { chooseSkinFile(); }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(sub), importItem);

        GtkWidget* openDirItem = gtk_menu_item_new_with_label(tr("打开皮肤目录", "Open Skins Folder", "Открыть папку скинов"));
        g_signal_connect(openDirItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            SkinLibrary::ensureDir();
            openUrlInBrowser(SkinLibrary::dir());
        }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(sub), openDirItem);

        GtkWidget* workshopItem = gtk_menu_item_new_with_label(tr("打开皮肤工坊…", "Open Skin Workshop…", "Открыть мастерскую скинов…"));
        g_signal_connect(workshopItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            openUrlInBrowser("https://workshop.kurocat.cc/");
        }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(sub), workshopItem);

        GtkWidget* parent = gtk_menu_item_new_with_label(tr("猫咪皮肤 🐱", "Cat Skin 🐱", "Скин кота 🐱"));
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(parent), sub);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), parent);
    }

    // 4. Plugins (.kuroplugin v1) submenu
    {
        GtkWidget* pSub = gtk_menu_new();
        for (const auto& p : app.plugins.plugins) {
            GtkWidget* it = gtk_check_menu_item_new_with_label(p.spec.manifest.localizedName(app.settings.language).c_str());
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), p.enabled);
            g_object_set_data_full(G_OBJECT(it), "plugin-id", g_strdup(p.spec.manifest.id.c_str()), g_free);
            g_signal_connect(it, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* item, gpointer) {
                const char* pid = (const char*)g_object_get_data(G_OBJECT(item), "plugin-id");
                if (pid && g_app) {
                    g_app->plugins.setEnabled(pid, gtk_check_menu_item_get_active(item));
                    syncPluginRuntimeAndSignals(*g_app);
                    updateInputShape(*g_app);
                    if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
                }
            }), nullptr);
            gtk_menu_shell_append(GTK_MENU_SHELL(pSub), it);
        }
        if (!app.plugins.plugins.empty()) {
            gtk_menu_shell_append(GTK_MENU_SHELL(pSub), gtk_separator_menu_item_new());
            GtkWidget* delSub = gtk_menu_new();
            for (const auto& p : app.plugins.plugins) {
                GtkWidget* di = gtk_menu_item_new_with_label(p.spec.manifest.localizedName(app.settings.language).c_str());
                g_object_set_data_full(G_OBJECT(di), "plugin-id", g_strdup(p.spec.manifest.id.c_str()), g_free);
                g_signal_connect(di, "activate", G_CALLBACK(+[](GtkMenuItem* item, gpointer) {
                    const char* pid = (const char*)g_object_get_data(G_OBJECT(item), "plugin-id");
                    if (pid && g_app) {
                        g_app->plugins.remove(pid);
                        syncPluginRuntimeAndSignals(*g_app);
                        updateInputShape(*g_app);
                        if (g_app->drawArea) gtk_widget_queue_draw(g_app->drawArea);
                    }
                }), nullptr);
                gtk_menu_shell_append(GTK_MENU_SHELL(delSub), di);
            }
            GtkWidget* delParent = gtk_menu_item_new_with_label(tr("🗑 删除插件…", "🗑 Delete Plugin…", "🗑 Удалить плагин…"));
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(delParent), delSub);
            gtk_menu_shell_append(GTK_MENU_SHELL(pSub), delParent);
            gtk_menu_shell_append(GTK_MENU_SHELL(pSub), gtk_separator_menu_item_new());
        }
        GtkWidget* impItem = gtk_menu_item_new_with_label(tr("导入插件 (.kuroplugin)…", "Import Plugin (.kuroplugin)…", "Импорт плагина (.kuroplugin)…"));
        g_signal_connect(impItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { choosePluginFile(); }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(pSub), impItem);

        GtkWidget* dirItem = gtk_menu_item_new_with_label(tr("打开插件目录", "Open Plugins Folder", "Открыть папку плагинов"));
        g_signal_connect(dirItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            if (g_app) {
                g_app->plugins.ensureDirectory();
                openUrlInBrowser(g_app->plugins.directory());
            }
        }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(pSub), dirItem);

        GtkWidget* mktItem = gtk_menu_item_new_with_label(tr("浏览插件市场…", "Browse Plugin Market…", "Открыть магазин плагинов…"));
        g_signal_connect(mktItem, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            openUrlInBrowser("https://workshop.kurocat.cc/#plugins");
        }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(pSub), mktItem);

        GtkWidget* pParent = gtk_menu_item_new_with_label(tr("插件 🧩", "Plugins 🧩", "Плагины 🧩"));
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(pParent), pSub);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), pParent);
    }

    // 5. Full Click-Through
    {
        GtkWidget* ctItem = gtk_check_menu_item_new_with_label(
            tr("完全鼠标穿透（按住 Alt 拖动）", "Full Click-Through (Hold Alt)", "Сквозные клики (зажмите Alt)"));
        gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(ctItem), app.settings.fullClickThrough);
        g_signal_connect(ctItem, "toggled", G_CALLBACK(+[](GtkCheckMenuItem* item, gpointer) {
            g_app->settings.fullClickThrough = gtk_check_menu_item_get_active(item);
            updateInputShape(*g_app);
            g_app->settings.save();
            refreshSettingsWindow(*g_app);
        }), nullptr);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), ctItem);
    }

    // 6. Settings…
    addAction(tr("⚙️ 设置…", "⚙️ Settings…", "⚙️ Настройки…"), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
        showSettingsWindow();
    }));

    addSep();

    // 7. Check for Updates
    if (!app.availableUpdateVersion.empty()) {
        std::string lbl = app.isUpdating
            ? (std::string(tr("⏳ 正在下载更新 ", "⏳ Downloading update ", "⏳ Загрузка обновления ")) + app.availableUpdateVersion + "...")
            : (std::string(tr("🆕 发现新版本 ", "🆕 Update Available ", "🆕 Доступно обновление ")) + app.availableUpdateVersion);
        if (app.isUpdating) {
            GtkWidget* item = gtk_menu_item_new_with_label(lbl.c_str());
            gtk_widget_set_sensitive(item, FALSE);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
        } else {
            addAction(lbl.c_str(), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
                startInAppUpdate();
            }));
        }
    } else if (app.isCheckingUpdates) {
        GtkWidget* item = gtk_menu_item_new_with_label(tr("⏳ 正在检查更新...", "⏳ Checking for Updates...", "⏳ Проверка обновлений..."));
        gtk_widget_set_sensitive(item, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    } else {
        std::string lbl = std::string(tr("检查更新 (v", "Check for Updates (v", "Проверить обновления (v")) + APP_VERSION + ")";
        addAction(lbl.c_str(), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
            startAsyncUpdateCheck(true, 0);
        }));
    }

    addSep();

    // 8. Quit KuroCat
    addAction(tr("退出 KuroCat", "Quit KuroCat", "Выйти из KuroCat"), G_CALLBACK(+[](GtkMenuItem*, gpointer) {
        releaseSingleInstance();
        gtk_main_quit();
    }));

    gtk_widget_show_all(menu);
    if (evt) {
        gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent*)evt);
    } else {
        gtk_menu_popup_at_pointer(GTK_MENU(menu), nullptr);
    }
}

static gboolean onDraw(GtkWidget* widget, cairo_t* cr, gpointer) {
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);

    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    if (g_app && g_app->settings.obsCaptureMode == 2) {
        cairo_set_source_rgba(cr, 0.0, 1.0, 0.0, 1.0);
    } else {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    }
    cairo_paint(cr);
    cairo_restore(cr);

    cairo_save(cr);
    cairo_scale(cr, (double)w / CatPhysics::CanvasWidth, (double)h / CatPhysics::CanvasHeight);
    bool usePluginAlpha = g_app && g_app->settings.obsCaptureMode != 2 && g_app->physics.pluginOpacity < 0.995f;
    if (usePluginAlpha) cairo_push_group(cr);
    CatRenderer::draw(cr, g_app->physics, g_app->settings, activeSkin(*g_app), activeKeyboardSkin(*g_app));
    if (usePluginAlpha) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, std::clamp((double)g_app->physics.pluginOpacity, 0.12, 1.0));
    }
    if (g_app && g_app->pluginRuntime.hasActivePlugins() && g_app->pluginRuntime.overlay().hasAnyOverlay) {
        kuro_linux_plugin_ui::drawOverlays(cr, g_app->pluginRuntime.overlay());
    }
    if (g_app && g_app->dropHoverState.active) {
        drawDropHoverOverlay(cr, g_app->dropHoverState);
    }
    cairo_restore(cr);
    return FALSE;
}

static void dismissEditBoxOnOutsideClick(LinuxApp& app) {
    if (!app.settings.isEditMode || app.isDragging || app.isRotating || app.activeResizeCorner >= 0) return;
    GdkWindow* overlay = gtk_widget_get_window(app.window);
    if (!overlay) return;
    GdkSeat* seat = gdk_display_get_default_seat(gdk_window_get_display(overlay));
    GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
    if (!pointer) return;

    gint x = 0, y = 0;
    GdkWindow* underPointer = gdk_device_get_window_at_position(pointer, &x, &y);
    if (underPointer && gdk_window_get_toplevel(underPointer) == overlay) {
        gint originX = 0, originY = 0, overlayX = 0, overlayY = 0;
        gdk_window_get_origin(underPointer, &originX, &originY);
        gdk_window_get_origin(overlay, &overlayX, &overlayY);
        const Pt point = {
            (x + originX - overlayX) * CatPhysics::CanvasWidth / gdk_window_get_width(overlay),
            (y + originY - overlayY) * CatPhysics::CanvasHeight / gdk_window_get_height(overlay)
        };
        if (CatRenderer::hitTestEditOverlay(point) >= 0) return;
    }
    app.settings.isEditMode = false;
    updateInputShape(app);
    gtk_widget_queue_draw(app.drawArea);
}

static gboolean onButtonPress(GtkWidget*, GdkEventButton* evt, gpointer) {
    if (evt->button == 3) {
        showPopupMenu(*g_app, evt);
        return TRUE;
    }
    if (evt->button == 1 && evt->type == GDK_2BUTTON_PRESS) {
        if (g_app->settings.isEditMode && g_app->winW > 0 && g_app->winH > 0) {
            Pt rawCp = {
                (float)(evt->x / (double)g_app->winW * CatPhysics::CanvasWidth),
                (float)(evt->y / (double)g_app->winH * CatPhysics::CanvasHeight)
            };
            if (CatRenderer::hitTestEditOverlay(rawCp) == 20) {
                g_app->isRotating = false;
                g_app->settings.rotationDeg = 0.0f;
                g_app->settings.save();
                updateInputShape(*g_app);
                gtk_widget_queue_draw(g_app->drawArea);
                refreshSettingsWindow(*g_app);
                return TRUE;
            }
        }
        g_app->settings.isEditMode = !g_app->settings.isEditMode;
        updateInputShape(*g_app);
        gtk_widget_queue_draw(g_app->drawArea);
        return TRUE;
    }
    if (evt->button == 1 && (g_app->settings.isEditMode || !g_app->settings.fullClickThrough || g_app->clickThroughTemporarilyUnlocked)) {
        if (g_app->settings.isEditMode && g_app->winW > 0 && g_app->winH > 0) {
            Pt rawCp = {
                (float)(evt->x / (double)g_app->winW * CatPhysics::CanvasWidth),
                (float)(evt->y / (double)g_app->winH * CatPhysics::CanvasHeight)
            };
            int hit = CatRenderer::hitTestEditOverlay(rawCp);
            if (hit == 20) {
                g_app->isRotating = true;
                g_app->rotateMoved = false;
                int wx = 0, wy = 0, ww = 0, wh = 0;
                gtk_window_get_position(GTK_WINDOW(g_app->window), &wx, &wy);
                gtk_window_get_size(GTK_WINDOW(g_app->window), &ww, &wh);
                double cx = wx + ww * 0.5;
                double cy = wy + wh * 0.5;
                g_app->rotateStartAngle = std::atan2(evt->y_root - cy, evt->x_root - cx);
                g_app->rotateStartDeg = g_app->settings.rotationDeg;
                return TRUE;
            }
            if (hit >= 0 && hit <= 3) {
                g_app->activeResizeCorner = hit;
                int wx = 0, wy = 0, ww = 0, wh = 0;
                gtk_window_get_position(GTK_WINDOW(g_app->window), &wx, &wy);
                gtk_window_get_size(GTK_WINDOW(g_app->window), &ww, &wh);
                if (hit == 0) { g_app->resizeAnchorX = wx + ww; g_app->resizeAnchorY = wy + wh; }
                else if (hit == 1) { g_app->resizeAnchorX = wx; g_app->resizeAnchorY = wy + wh; }
                else if (hit == 2) { g_app->resizeAnchorX = wx + ww; g_app->resizeAnchorY = wy; }
                else { g_app->resizeAnchorX = wx; g_app->resizeAnchorY = wy; }
                return TRUE;
            }
            if (hit < 0) {
                g_app->settings.isEditMode = false;
                updateInputShape(*g_app);
                gtk_widget_queue_draw(g_app->drawArea);
                return TRUE;
            }
        } else if (g_app->pluginRuntime.hasActivePlugins() && g_app->winW > 0 && g_app->winH > 0) {
            Pt rawCp = {
                (float)(evt->x / (double)g_app->winW * CatPhysics::CanvasWidth),
                (float)(evt->y / (double)g_app->winH * CatPhysics::CanvasHeight)
            };
            bool wasDrawerOpen = g_app->pluginRuntime.overlay().pomodoroDrawerOpen;
            if (g_app->pluginRuntime.handleClick(rawCp.x, rawCp.y, &g_app->plugins)) {
                updateInputShape(*g_app);
                gtk_widget_queue_draw(g_app->drawArea);
                return TRUE;
            }
            if (wasDrawerOpen != g_app->pluginRuntime.overlay().pomodoroDrawerOpen) {
                updateInputShape(*g_app);
                gtk_widget_queue_draw(g_app->drawArea);
            }
        }
        g_app->isDragging = true;
        g_app->dragStartRootX = evt->x_root;
        g_app->dragStartRootY = evt->y_root;
        g_app->lastDragRootX = evt->x_root;
        g_app->lastDragRootY = evt->y_root;
        gtk_window_get_position(GTK_WINDOW(g_app->window), &g_app->dragStartWinX, &g_app->dragStartWinY);
        g_app->physics.setDragging(g_app->settings.enableDragAnimation, 0.0f, 0.0f);
        return TRUE;
    }
    return FALSE;
}

static gboolean onMotionNotify(GtkWidget*, GdkEventMotion* evt, gpointer) {
    g_app->input.noteLocalPointerMotion(static_cast<float>(evt->x_root), static_cast<float>(evt->y_root));
    if (g_app->isRotating) {
        int wx = 0, wy = 0, ww = 0, wh = 0;
        gtk_window_get_position(GTK_WINDOW(g_app->window), &wx, &wy);
        gtk_window_get_size(GTK_WINDOW(g_app->window), &ww, &wh);
        double cx = wx + ww * 0.5;
        double cy = wy + wh * 0.5;
        double angle = std::atan2(evt->y_root - cy, evt->x_root - cx);
        double deltaDeg = (angle - g_app->rotateStartAngle) * (180.0 / 3.14159265358979323846);
        while (deltaDeg > 180.0) deltaDeg -= 360.0;
        while (deltaDeg < -180.0) deltaDeg += 360.0;
        if (std::fabs(deltaDeg) > 1.5) g_app->rotateMoved = true;
        if (g_app->rotateMoved) {
            double deg = (double)g_app->rotateStartDeg + deltaDeg;
            while (deg > 180.0) deg -= 360.0;
            while (deg <= -180.0) deg += 360.0;
            const double snaps[5] = { 0.0, 90.0, -90.0, 180.0, -180.0 };
            for (double s : snaps) {
                if (std::fabs(deg - s) <= 5.0) { deg = (s == -180.0 ? 180.0 : s); break; }
            }
            g_app->settings.rotationDeg = (float)deg;
            gtk_widget_queue_draw(g_app->drawArea);
        }
        return TRUE;
    }
    if (g_app->activeResizeCorner >= 0) {
        double dx = std::fabs(evt->x_root - g_app->resizeAnchorX);
        double dy = std::fabs(evt->y_root - g_app->resizeAnchorY);
        float newScale = std::clamp((float)std::max(dx / CatPhysics::CanvasWidth, dy / CatPhysics::CanvasHeight), 0.45f, 2.50f);
        int nw = (int)std::round(CatPhysics::CanvasWidth * newScale);
        int nh = (int)std::round(CatPhysics::CanvasHeight * newScale);
        int nx = (g_app->activeResizeCorner == 0 || g_app->activeResizeCorner == 2)
            ? (int)std::round(g_app->resizeAnchorX - nw) : (int)std::round(g_app->resizeAnchorX);
        int ny = (g_app->activeResizeCorner == 0 || g_app->activeResizeCorner == 1)
            ? (int)std::round(g_app->resizeAnchorY - nh) : (int)std::round(g_app->resizeAnchorY);
        g_app->settings.scale = newScale;
        gtk_window_resize(GTK_WINDOW(g_app->window), nw, nh);
        gtk_window_move(GTK_WINDOW(g_app->window), nx, ny);
        return TRUE;
    }
    if (g_app->isDragging) {
        int nx = g_app->dragStartWinX + (int)std::round(evt->x_root - g_app->dragStartRootX);
        int ny = g_app->dragStartWinY + (int)std::round(evt->y_root - g_app->dragStartRootY);
        float dx = (float)(evt->x_root - g_app->lastDragRootX);
        float dy = (float)(evt->y_root - g_app->lastDragRootY);
        g_app->lastDragRootX = evt->x_root;
        g_app->lastDragRootY = evt->y_root;
        float rad = -g_app->settings.rotationDeg * (3.14159265f / 180.0f);
        float c = std::cos(rad), s = std::sin(rad);
        float localDx = dx * c - dy * s;
        float localDy = dx * s + dy * c;
        g_app->physics.setDragging(g_app->settings.enableDragAnimation, g_app->settings.flipHorizontal ? -localDx : localDx, localDy);
        gtk_window_move(GTK_WINDOW(g_app->window), nx, ny);
        return TRUE;
    }
    return FALSE;
}

static gboolean onButtonRelease(GtkWidget*, GdkEventButton* evt, gpointer) {
    if (evt->button == 1 && g_app->isRotating) {
        g_app->isRotating = false;
        if (!g_app->rotateMoved) {
            g_app->settings.flipHorizontal = !g_app->settings.flipHorizontal;
        }
        g_app->settings.save();
        updateInputShape(*g_app);
        gtk_widget_queue_draw(g_app->drawArea);
        refreshSettingsWindow(*g_app);
        return TRUE;
    }
    if (evt->button == 1 && g_app->activeResizeCorner >= 0) {
        g_app->activeResizeCorner = -1;
        gtk_window_get_position(GTK_WINDOW(g_app->window), &g_app->settings.posX, &g_app->settings.posY);
        g_app->settings.save();
        updateInputShape(*g_app);
        refreshSettingsWindow(*g_app);
        return TRUE;
    }
    if (evt->button == 1 && g_app->isDragging) {
        g_app->isDragging = false;
        g_app->physics.setDragging(false, 0.0f);
        gtk_window_get_position(GTK_WINDOW(g_app->window), &g_app->settings.posX, &g_app->settings.posY);
        g_app->settings.save();
        refreshSettingsWindow(*g_app);
        return TRUE;
    }
    return FALSE;
}

static gboolean onScrollEvent(GtkWidget*, GdkEventScroll* evt, gpointer) {
    if (!g_app) return FALSE;
    if (g_app->pluginRuntime.hasActivePlugins() && g_app->winW > 0 && g_app->winH > 0) {
        Pt rawCp = {
            (float)(evt->x / (double)g_app->winW * CatPhysics::CanvasWidth),
            (float)(evt->y / (double)g_app->winH * CatPhysics::CanvasHeight)
        };
        if (g_app->pluginRuntime.hitTestInteractive(rawCp.x, rawCp.y)) {
            bool shiftHeld = (evt->state & GDK_SHIFT_MASK) != 0;
            int deltaSteps = 0;
            if (evt->direction == GDK_SCROLL_UP) deltaSteps = 1;
            else if (evt->direction == GDK_SCROLL_DOWN) deltaSteps = -1;
            else if (shiftHeld && evt->direction == GDK_SCROLL_LEFT) deltaSteps = 1;
            else if (shiftHeld && evt->direction == GDK_SCROLL_RIGHT) deltaSteps = -1;
            else if (evt->direction == GDK_SCROLL_SMOOTH) {
                double d = (shiftHeld && std::fabs(evt->delta_x) > std::fabs(evt->delta_y))
                    ? evt->delta_x : evt->delta_y;
                if (d < -0.01) deltaSteps = 1;
                else if (d > 0.01) deltaSteps = -1;
            }
            if (deltaSteps != 0 && g_app->pluginRuntime.handleWheel(rawCp.x, rawCp.y, deltaSteps, shiftHeld, &g_app->plugins)) {
                gtk_widget_queue_draw(g_app->drawArea);
                return TRUE;
            }
            return TRUE;
        }
    }
    bool altHeld = (evt->state & GDK_MOD1_MASK) != 0;
    if (g_app->settings.fullClickThrough && !altHeld) return FALSE;
    double step = 0.0;
    if (evt->direction == GDK_SCROLL_UP) step = 0.06;
    else if (evt->direction == GDK_SCROLL_DOWN) step = -0.06;
    else if (evt->direction == GDK_SCROLL_SMOOTH) step = -evt->delta_y * 0.06;
    if (std::fabs(step) < 0.0005) return FALSE;
    float factor = 1.0f + std::clamp((float)step, -0.25f, 0.25f);
    g_app->settings.scale = std::clamp(g_app->settings.scale * factor, 0.45f, 2.50f);
    applyWindowScaleAndPos(*g_app, true);
    refreshSettingsWindow(*g_app);
    return TRUE;
}

static void refreshWindowGeometry(LinuxApp& app) {
    if (!app.window) return;
    gtk_window_get_position(GTK_WINDOW(app.window), &app.winX, &app.winY);
    gtk_window_get_size(GTK_WINDOW(app.window), &app.winW, &app.winH);
    app.lastGeometryRefresh = nowSeconds();
}

/// Adaptive frame pacing. The old fixed 60fps redraw of a translucent always-on-top window made
/// software-composited desktops (统信 UOS / 麒麟 on weak or 国产 GPUs, VMs) so slow that only
/// typing still worked. Now: 30fps while the user is typing/moving/petting, 20fps when idle,
/// 10fps when the cat is asleep, 4fps when hidden. "高帧率 60fps" in the menu restores 60fps.
static guint desiredFrameIntervalMs(const LinuxApp& app) {
    if (!app.isVisible || app.hiddenByFullscreen) return 250;
    if (app.settings.highFrameRate) return 16;
    double now = nowSeconds();
    bool busy = app.isDragging || !app.input.activeKeys.empty()
        || app.input.leftMouseDown || app.input.rightMouseDown || app.input.otherMouseDown
        || (now - app.input.lastAnyInputTime()) < 2.5
        || !app.physics.floatingKeycaps.empty() || !app.physics.tabletTrail.empty()
        || app.physics.scruffDrag.value > 0.02f || app.physics.scruffDropTimer > 0.01f
        || app.physics.scruffDizzyIntensity.value > 0.02f || app.physics.mousePressMiddle.value > 0.02f
        || app.physics.douniSlapTimer > 0.01f || app.physics.kbSparkTimer > 0.005f
        || std::fabs(app.physics.kbImpactY.value) > 0.01f
        || std::fabs(app.physics.kbImpactTilt.value) > 0.01f
        || (app.physics.douniLoafBlend.value > 0.01f && app.physics.douniLoafBlend.value < 0.99f)
        || std::fabs(app.physics.douniLoafBlend.velocity) > 0.02f
        || (app.physics.douniMouseBlend.value > 0.01f && app.physics.douniMouseBlend.value < 0.99f)
        || std::fabs(app.physics.douniMouseBlend.velocity) > 0.05f
        || std::fabs(app.physics.douniLeftRaise.velocity) > 0.05f
        || std::fabs(app.physics.douniRightRaise.velocity) > 0.05f
        || app.physics.huntIntensity.value > 0.02f
        || app.physics.dizzyIntensity.value > 0.02f
        || app.physics.angerIntensity.value > 0.02f
        || app.physics.petHeadIntensity > 0.02f || app.physics.petBodyIntensity > 0.02f
        || app.physics.isSkinSwapping()
        || app.pluginRuntime.hasActiveAnimation()
        || app.dropHoverState.active;
    if (busy) return 33;
    // Headphone nod/sway is continuous motion: keep it at 30fps instead of the 20fps idle rate (#52).
    if (app.physics.musicIntensity > 0.01f || app.physics.isMusicPlaying) return 33;
    if (app.physics.sleepiness > 0.6f) return 100;
    return 50;
}

static bool isX11ShowingDesktop() {
    GdkDisplay* gdpy = gdk_display_get_default();
    if (!gdpy || !GDK_IS_X11_DISPLAY(gdpy)) return false;
    Display* dpy = GDK_DISPLAY_XDISPLAY(gdpy);
    if (!dpy) return false;
    static Atom aShowDesk = 0;
    if (aShowDesk == 0) aShowDesk = XInternAtom(dpy, "_NET_SHOWING_DESKTOP", True);
    if (aShowDesk == 0) return false;
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nItems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    bool showing = false;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), aShowDesk, 0, 1, False, XA_CARDINAL,
                           &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
        if (nItems >= 1 && *(unsigned long*)prop != 0) showing = true;
        XFree(prop);
    }
    return showing;
}

static void keepPetVisibleOnShowDesktop(LinuxApp& app) {
    if (!app.window || !app.isVisible || app.hiddenByFullscreen) return;
    if (!app.settings.alwaysOnTop || app.settings.obsCaptureMode > 0) return;
    GdkWindow* gw = gtk_widget_get_window(app.window);
    if (!gw) return;
    GdkWindowState st = gdk_window_get_state(gw);
    bool iconified = (st & GDK_WINDOW_STATE_ICONIFIED) != 0;
    bool withdrawn = (st & GDK_WINDOW_STATE_WITHDRAWN) != 0;
    bool notAbove = (st & GDK_WINDOW_STATE_ABOVE) == 0;
    if (iconified || withdrawn || notAbove || isX11ShowingDesktop()) {
        if (withdrawn) gtk_widget_show(app.window);
        if (iconified) gtk_window_deiconify(GTK_WINDOW(app.window));
        gtk_window_set_keep_above(GTK_WINDOW(app.window), TRUE);
        gdk_window_raise(gw);
    }
}

static gboolean onWindowStateEvent(GtkWidget*, GdkEventWindowState* ev, gpointer) {
    if (!g_app || !ev) return FALSE;
    if (g_app->isVisible && !g_app->hiddenByFullscreen && g_app->settings.alwaysOnTop && g_app->settings.obsCaptureMode == 0) {
        if ((ev->new_window_state & GDK_WINDOW_STATE_ICONIFIED) != 0) {
            // Kylin/UKUI Win+D or "Show Desktop" + clicking desktop minimizes UTILITY windows;
            // restore immediately so the desktop pet never vanishes.
            gtk_window_deiconify(GTK_WINDOW(g_app->window));
            gtk_window_set_keep_above(GTK_WINDOW(g_app->window), TRUE);
            if (GdkWindow* gw = gtk_widget_get_window(g_app->window)) gdk_window_raise(gw);
        }
    }
    return FALSE;
}

/// True when any MPRIS player other than KuroCat reports PlaybackStatus "Playing". This is
/// Linux's system "Now Playing": music players and browsers (Chromium, Firefox) register while
/// they play media; idle DAWs, calls and KuroCat's own sounds do not. No player list needed.
static bool isMprisMusicPlaying() {
    static GDBusConnection* bus = nullptr;
    if (!bus) {
        GError* err = nullptr;
        bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
        if (err) { g_error_free(err); return false; }
        if (!bus) return false;
    }
    GError* err = nullptr;
    GVariant* namesVar = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "ListNames", nullptr, G_VARIANT_TYPE("(as)"), G_DBUS_CALL_FLAGS_NONE, 80, nullptr, &err);
    if (err) { g_error_free(err); return false; }
    if (!namesVar) return false;

    const uint32_t ownPid = static_cast<uint32_t>(getpid());
    bool playing = false;
    GVariantIter* iter = nullptr;
    g_variant_get(namesVar, "(as)", &iter);
    const gchar* name = nullptr;
    while (iter && g_variant_iter_loop(iter, "&s", &name)) {
        if (playing) continue;
        if (!name || std::strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) continue;

        guint32 ownerPid = 0;
        {
            GError* pidErr = nullptr;
            GVariant* pidVar = g_dbus_connection_call_sync(
                bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                "GetConnectionUnixProcessID", g_variant_new("(s)", name),
                G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 40, nullptr, &pidErr);
            if (pidErr) {
                g_error_free(pidErr);
            } else if (pidVar) {
                g_variant_get(pidVar, "(u)", &ownerPid);
                g_variant_unref(pidVar);
            }
        }
        if (ownerPid != 0 && ownerPid == ownPid) continue;

        GError* pErr = nullptr;
        GVariant* prop = g_dbus_connection_call_sync(
            bus, name, "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties", "Get",
            g_variant_new("(ss)", "org.mpris.MediaPlayer2.Player", "PlaybackStatus"),
            G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 60, nullptr, &pErr);
        if (pErr) { g_error_free(pErr); continue; }
        if (prop) {
            GVariant* inner = nullptr;
            g_variant_get(prop, "(v)", &inner);
            if (inner) {
                if (g_variant_is_of_type(inner, G_VARIANT_TYPE_STRING)) {
                    const gchar* status = g_variant_get_string(inner, nullptr);
                    if (status && std::strcmp(status, "Playing") == 0) playing = true;
                }
                g_variant_unref(inner);
            }
            g_variant_unref(prop);
        }
    }
    if (iter) g_variant_iter_free(iter);
    g_variant_unref(namesVar);
    return playing;
}

static std::atomic<bool> g_musicPollerRunning{false};
static std::atomic<bool> g_musicCheckEnabled{false};
static std::atomic<bool> g_musicPlayingCached{false};
static std::thread g_musicPollerThread;

static void startMusicPoller() {
    if (g_musicPollerRunning.exchange(true)) return;
    g_musicPollerThread = std::thread([]() {
        double lastPlayingSeen = 0.0;
        while (g_musicPollerRunning.load()) {
            if (!g_musicCheckEnabled.load()) {
                lastPlayingSeen = 0.0;
                g_musicPlayingCached.store(false);
            } else {
                const double now = nowSeconds();
                if (isMprisMusicPlaying()) {
                    lastPlayingSeen = now;
                    g_musicPlayingCached.store(true);
                } else {
                    const bool wasPlaying = g_musicPlayingCached.load();
                    if (!wasPlaying || (now - lastPlayingSeen) >= 1.8) {
                        g_musicPlayingCached.store(false);
                    }
                }
            }
            for (int i = 0; i < 9 && g_musicPollerRunning.load(); ++i) {
                usleep(100 * 1000);
            }
        }
    });
}

static void stopMusicPoller() {
    g_musicPollerRunning.store(false);
    if (g_musicPollerThread.joinable()) g_musicPollerThread.join();
}

static gboolean onFrameTick(gpointer);

static void scheduleFrames(guint intervalMs) {
    if (g_frameSourceId != 0) {
        g_source_remove(g_frameSourceId);
        g_frameSourceId = 0;
    }
    g_frameIntervalMs = intervalMs;
    g_frameSourceId = g_timeout_add(intervalMs, onFrameTick, nullptr);
}

static void dismissGamepadPrompt(LinuxApp& app) {
    if (!app.gamepadPrompt) return;
    auto* prompt = app.gamepadPrompt;
    app.gamepadPrompt = nullptr;
    gtk_widget_destroy(prompt);
}

static void showGamepadPrompt(LinuxApp& app,int recommendation) {
    if (app.gamepadPrompt) return;
    const auto lang = app.settings.language;
    auto tr = [lang](const char* zh,const char* en,const char* ru) {
        return kuro_i18n::pick(lang,zh,en,ru);
    };
    auto* prompt = gtk_dialog_new_with_buttons(
        tr("首次连接手柄 · 请选择键位分布", "Gamepad Connected · Choose Button Layout", "Геймпад подключён · Выберите раскладку"),
        app.settingsWindow ? GTK_WINDOW(app.settingsWindow) : nullptr, GTK_DIALOG_DESTROY_WITH_PARENT,
        tr("稍后", "Later", "Позже"),GTK_RESPONSE_CANCEL,tr("确认", "Confirm", "Выбрать"),GTK_RESPONSE_ACCEPT,nullptr);
    app.gamepadPrompt = prompt;
    gtk_window_set_position(GTK_WINDOW(prompt),GTK_WIN_POS_CENTER);
    gtk_window_set_keep_above(GTK_WINDOW(prompt),true);
    gtk_window_set_focus_on_map(GTK_WINDOW(prompt),false);
    gtk_window_set_resizable(GTK_WINDOW(prompt),false);
    gtk_window_set_default_size(GTK_WINDOW(prompt),450,-1);
    auto* white = gtk_css_provider_new();
    gtk_css_provider_load_from_data(white,"dialog { background-color: #fff; color: #262730; }",-1,nullptr);
    gtk_style_context_add_provider(gtk_widget_get_style_context(prompt),GTK_STYLE_PROVIDER(white),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(white);
    auto* box = gtk_dialog_get_content_area(GTK_DIALOG(prompt));
    gtk_container_set_border_width(GTK_CONTAINER(box),16);
    gtk_box_set_spacing(GTK_BOX(box),10);
    auto* hint = gtk_label_new(tr("按键气泡按所选键位显示。", "Button badges use your chosen layout.", "Подсказки кнопок следуют выбранной раскладке."));
    gtk_label_set_xalign(GTK_LABEL(hint),0);
    gtk_box_pack_start(GTK_BOX(box),hint,false,false,0);
    auto* picker = gtk_combo_box_text_new();
    for (const auto* name : {
        tr("Xbox · 下 A 右 B · 错位摇杆", "Xbox · Bottom A, right B · Offset sticks", "Xbox · A снизу, B справа · Асимметричные стики"),
        tr("PlayStation · ✕ ○ □ △ · 对称摇杆", "PlayStation · ✕ ○ □ △ · Symmetric sticks", "PlayStation · ✕ ○ □ △ · Симметричные стики"),
        tr("Nintendo Switch · 下 B 右 A · 错位摇杆", "Nintendo Switch · Bottom B, right A · Offset sticks", "Nintendo Switch · B снизу, A справа · Асимметричные стики")
    }) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(picker),name);
    gtk_combo_box_set_active(GTK_COMBO_BOX(picker),recommendation-1);
    gtk_box_pack_start(GTK_BOX(box),picker,false,false,0);
    g_object_set_data(G_OBJECT(prompt),"layout-combo",picker);
    gtk_dialog_set_default_response(GTK_DIALOG(prompt),GTK_RESPONSE_ACCEPT);
    g_signal_connect(prompt,"response",G_CALLBACK(+[](GtkDialog* dialog,gint response,gpointer data) {
        auto& state = *static_cast<LinuxApp*>(data);
        if (response == GTK_RESPONSE_ACCEPT) {
            auto* picker = GTK_COMBO_BOX(g_object_get_data(G_OBJECT(dialog),"layout-combo"));
            state.settings.gamepad.confirm(state.gamepadID,gtk_combo_box_get_active(picker)+1);
            state.settings.save();
        } else state.gamepadDeferred = true;
        dismissGamepadPrompt(state);
    }), &app);
    g_signal_connect(prompt,"destroy",G_CALLBACK(+[](GtkWidget* window,gpointer data) {
        auto& state = *static_cast<LinuxApp*>(data);
        if (state.gamepadPrompt == window) state.gamepadPrompt = nullptr;
    }), &app);
    gtk_widget_show_all(prompt);
}

static void updateGamepad(LinuxApp& app,double now,float dt,bool supportsGamepad) {
    const auto& device = app.gamepadInput.poll(now,app.settings.gamepad.mode != 4);
    if (app.gamepadID != device.id) {
        dismissGamepadPrompt(app);
        app.gamepadID = device.id;
        app.gamepadDeferred = false;
        app.physics.gamepad = {};
    }
    const int layout = device.id.empty() ? 0 : app.settings.gamepad.choice(device);
    if (!supportsGamepad || device.id.empty() || layout) dismissGamepadPrompt(app);
    else if (!app.gamepadDeferred) showGamepadPrompt(app,device.recommendation);
    app.physics.gamepad.update(device.input,supportsGamepad ? layout : 0,std::clamp(dt,0.0f,0.15f));
}

static gboolean onFrameTick(gpointer) {
    if (!g_app) return G_SOURCE_REMOVE;
    if (!g_app->isVisible) {
        g_app->keySound.silencePurr();
        guint want = desiredFrameIntervalMs(*g_app);
        if (want != g_frameIntervalMs) { g_frameSourceId = 0; scheduleFrames(want); return G_SOURCE_REMOVE; }
        return G_SOURCE_CONTINUE;
    }

    double now = nowSeconds();
    if (now - g_app->lastFullscreenCheck > 0.5) {
        g_app->lastFullscreenCheck = now;
        bool obsBg = (g_app->settings.obsCaptureMode > 0 && g_app->settings.obsHideDesktop);
        if (g_app->settings.autoHideFullscreen && !obsBg) {
            bool fs = isOtherWindowFullscreen(*g_app);
            if (fs && !g_app->hiddenByFullscreen) {
                g_app->hiddenByFullscreen = true;
                g_app->keySound.silencePurr();
                gtk_widget_hide(g_app->window);
            } else if (!fs && g_app->hiddenByFullscreen) {
                g_app->hiddenByFullscreen = false;
                if (g_app->isVisible) {
                    gtk_widget_show(g_app->window);
                    if (g_app->settings.alwaysOnTop) gtk_window_set_keep_above(GTK_WINDOW(g_app->window), TRUE);
                    g_app->lastTickTime = now;
                }
            }
        } else if (g_app->hiddenByFullscreen) {
            g_app->hiddenByFullscreen = false;
            if (g_app->isVisible) {
                gtk_widget_show(g_app->window);
                if (obsBg) applyOBSMode(*g_app);
                else if (g_app->settings.alwaysOnTop) gtk_window_set_keep_above(GTK_WINDOW(g_app->window), TRUE);
                g_app->lastTickTime = now;
            }
        }
        keepPetVisibleOnShowDesktop(*g_app);
        g_musicCheckEnabled.store(g_app->settings.autoHeadphonesOnMusic);
        g_app->physics.isMusicPlaying = g_app->settings.autoHeadphonesOnMusic ? g_musicPlayingCached.load() : false;
    }
    if (g_app->hiddenByFullscreen) {
        g_app->keySound.silencePurr();
        guint want = desiredFrameIntervalMs(*g_app);
        if (want != g_frameIntervalMs) { g_frameSourceId = 0; scheduleFrames(want); return G_SOURCE_REMOVE; }
        return G_SOURCE_CONTINUE;
    }
    float dt = (float)(now - g_app->lastTickTime);
    g_app->lastTickTime = now;
    if (dt <= 0.0f || dt > 0.5f) dt = 1.0f / 30.0f;

    // Fallback GDK cursor query + Alt check — only needed without XInput2 (Wayland / no XI2).
    // With XI2 the input thread already tracks the cursor, so skip these two X round-trips per frame.
    float fbX = 0.0f, fbY = 0.0f;
    bool hasFb = false;
    bool gdkAltHeld = false;
    if (!g_app->input.isXI2Active) {
        if (GdkDisplay* dpy = gdk_display_get_default()) {
            if (GdkSeat* seat = gdk_display_get_default_seat(dpy)) {
                if (GdkDevice* ptr = gdk_seat_get_pointer(seat)) {
                    gint gx = 0, gy = 0;
                    gdk_device_get_position(ptr, nullptr, &gx, &gy);
                    fbX = (float)gx; fbY = (float)gy; hasFb = true;
                    if (GdkWindow* gw = gtk_widget_get_window(g_app->window)) {
                        GdkModifierType mask = (GdkModifierType)0;
                        gdk_window_get_device_position(gw, ptr, nullptr, nullptr, &mask);
                        if (mask & GDK_MOD1_MASK) gdkAltHeld = true;
                    }
                }
            }
        }
    }

    g_app->input.pollAndDrain(dt, fbX, fbY, hasFb);

    // Hold Alt to temporarily unlock Full Click-Through so the user can always right-click/drag!
    bool altHeld = gdkAltHeld
        || g_app->input.activeKeys.count(PhysicalKey::LeftOption) > 0
        || g_app->input.activeKeys.count(PhysicalKey::RightOption) > 0;
    if (altHeld != g_app->clickThroughTemporarilyUnlocked) {
        g_app->clickThroughTemporarilyUnlocked = altHeld;
        if (g_app->settings.fullClickThrough) {
            updateInputShape(*g_app);
        }
    }

    // Geometry comes from configure-event; re-sync occasionally as a safety net.
    if (now - g_app->lastGeometryRefresh > 3.0) refreshWindowGeometry(*g_app);
    // XQueryPointer uses root pixels; the GTK window geometry uses logical units.
    const int cursorScale = g_app->input.cursorUsesX11RootPixels()
        ? gtk_widget_get_scale_factor(g_app->window) : 1;
    const bool obsHidden = g_app->settings.obsCaptureMode > 0 && g_app->settings.obsHideDesktop;
    obsgaze::Rect logicalRect = obsHidden
        ? resolveLogicalDesktopRect(*g_app, g_app->winW, g_app->winH)
        : obsgaze::Rect{ g_app->winX, g_app->winY, g_app->winX + g_app->winW, g_app->winY + g_app->winH };
    const int logicalX = logicalRect.left;
    const int logicalY = logicalRect.top;
    const int winX = logicalX * cursorScale, winY = logicalY * cursorScale;
    const int winW = g_app->winW * cursorScale, winH = g_app->winH * cursorScale;

    // Petting detection using global cursor position (works in Smart AND Full Click-Through modes!)
    if (!obsHidden && !g_app->settings.isEditMode && g_app->input.hasExactCursorPosition() &&
        !g_app->isDragging && !g_app->isRotating && g_app->activeResizeCorner < 0 && winW > 0 && winH > 0) {
        Pt cur = g_app->input.lastCursorPos;
        if (cur.x >= winX && cur.x <= winX + winW && cur.y >= winY && cur.y <= winY + winH) {
            Pt rawCp = {
                (cur.x - (float)winX) / (float)winW * CatPhysics::CanvasWidth,
                (cur.y - (float)winY) / (float)winH * CatPhysics::CanvasHeight
            };
            Pt cp = CatRenderer::canvasPointToCatSpace(rawCp, g_app->settings.flipHorizontal, g_app->settings.rotationDeg);
            CatHitZone zone = CatRenderer::hitTest(cp, g_app->physics, activeSkin(*g_app));
            g_app->physics.updateTailHover(&cp);
            if (g_app->pluginRuntime.hasActivePlugins()) {
                int pZone = CatRenderer::hitTestPluginHoverZone(cp, g_app->physics, activeSkin(*g_app));
                bool hoverCat = (pZone == 1 || pZone == 2);
                bool hoverAcc = (pZone == 3 || pZone == 4);
                g_app->pluginRuntime.onHover(now, hoverCat, hoverAcc);
            }
            if (zone == CatHitZone::Head) {
                bool skipPetForHunt = ((activeSkin(*g_app).renderStyle == SkinRenderStyle::Douni || activeSkin(*g_app).renderStyle == SkinRenderStyle::Beagle)
                    && g_app->physics.huntIntensity.value > 0.20f);
                if (!skipPetForHunt && g_app->hasLastHover) {
                    float d = std::hypot(cp.x - g_app->lastHoverCanvas.x, cp.y - g_app->lastHoverCanvas.y);
                    if (d > 1.2f && d < 80.0f) {
                        g_app->physics.registerPetStroke(cp, d, true, g_app->settings);
                        if (g_app->physics.totalPetSessions != g_app->lastSavedPetSessions) {
                            g_app->lastSavedPetSessions = g_app->physics.totalPetSessions;
                            CatSettings::saveStats(g_app->statsDay, g_app->input.totalKeystrokesToday, g_app->physics.totalPetSessions);
                        }
                    }
                }
                g_app->lastHoverCanvas = cp;
                g_app->hasLastHover = true;
            } else {
                g_app->hasLastHover = false;
            }
        } else {
            g_app->hasLastHover = false;
            g_app->physics.updateTailHover(nullptr);
            if (g_app->pluginRuntime.hasActivePlugins()) g_app->pluginRuntime.onHover(now, false, false);
        }
    } else {
        g_app->physics.updateTailHover(nullptr);
        g_app->hasLastHover = false;
        if (g_app->pluginRuntime.hasActivePlugins()) g_app->pluginRuntime.onHover(now, false, false);
    }

    // Physics clamps dt to 1/25s; sub-step slower idle frames so animations keep real-time speed.
    int substeps = std::max(1, std::min(4, (int)std::ceil(dt / 0.034f)));
    const SkinSpec& curSkin = activeSkin(*g_app);
    bool isClassicBuiltIn = (curSkin.id == "builtin:0" || curSkin.id == "builtin:1" || curSkin.id == "builtin:2" || curSkin.id == "builtin:3");
    g_app->physics.setPasswordFieldFocused(g_app->passwordFocus.isPassword());
    if (g_app->pluginRuntime.hasActivePlugins()) {
        g_app->pluginRuntime.onPasswordFocus(g_app->physics.passwordFieldFocused);
        if (g_app->pluginRuntime.needsCapsSignal()) {
            g_app->pluginRuntime.onCapsLock(querySystemCapsLockLinux());
        }
        if (curSkin.id != g_app->lastPluginSkinId) {
            if (!g_app->lastPluginSkinId.empty()) {
                g_app->pluginRuntime.onSkinSwap(now, g_app->lastPluginSkinName, curSkin.name);
            }
            g_app->lastPluginSkinId = curSkin.id;
            g_app->lastPluginSkinName = curSkin.name;
        }
        if (g_app->pluginRuntime.needsAppFocusSignal()) {
            const bool fallbackDue = !g_app->x11AppFocusFilterInstalled && (now - g_app->lastPluginAppCheck >= 2.5);
            if ((g_app->pluginAppFocusDirty && (now - g_app->lastPluginAppCheck >= 0.08)) || fallbackDue) {
                g_app->pluginAppFocusDirty = false;
                g_app->lastPluginAppCheck = now;
                std::string appName = queryActiveAppNameLinux();
                if (!appName.empty()) g_app->pluginRuntime.onAppFocus(now, appName);
            }
        }
        bool hadPomo = g_app->pluginRuntime.overlay().showPomodoro;
        bool hadPomoDrawer = g_app->pluginRuntime.overlay().pomodoroDrawerOpen;
        bool hadPomoAlert = g_app->pluginRuntime.overlay().pomodoroAlertActive;
        g_app->pluginRuntime.tick(now, dt);
        if (!hadPomoAlert && g_app->pluginRuntime.overlay().pomodoroAlertActive &&
            g_app->pluginRuntime.pomodoroSoundAlertEnabled()) {
            g_app->keySound.playPomodoroChime();
        }
        const auto& pv = g_app->pluginRuntime.visual();
        g_app->physics.pluginOpacity = pv.opacity;
        g_app->physics.pluginPrivacyCover = pv.privacyCover;
        g_app->physics.pluginPrivacyStyle = (int)pv.privacyStyle;
        g_app->physics.pluginEarFold = pv.earFold;
        g_app->physics.pluginMood = (int)pv.mood;
        if (pv.bounceTriggered) g_app->physics.triggerPluginBounce();
        if (hadPomo != g_app->pluginRuntime.overlay().showPomodoro
            || hadPomoDrawer != g_app->pluginRuntime.overlay().pomodoroDrawerOpen
            || hadPomoAlert != g_app->pluginRuntime.overlay().pomodoroAlertActive) {
            updateInputShape(*g_app);
        }
    } else {
        g_app->physics.pluginOpacity = 1.0f;
        g_app->physics.pluginPrivacyCover = false;
        g_app->physics.pluginPrivacyStyle = 0;
        g_app->physics.pluginEarFold = 0.0f;
        g_app->physics.pluginMood = 0;
        g_app->lastPluginSkinId = curSkin.id;
        g_app->lastPluginSkinName = curSkin.name;
    }
    const bool wasHoldingGamepad = g_app->physics.holdsGamepad();
    updateGamepad(*g_app,now,dt,curSkin.supportsGamepad());
    if (g_app->physics.skinSwap.update(curSkin, dt, g_app->settings.skinSwapAnimation,
                                       static_cast<int>(g_app->settings.eyeTheme), g_app->settings.overrideSkinIris)) {
        g_app->physics.wakeForSkinSwap(now);
    }
    for (int i = 0; i < substeps; ++i) {
        g_app->physics.step(dt / (float)substeps, (float)winX, (float)winY, (float)winW,
                            g_app->input, g_app->settings, curSkin.typingStyle, curSkin.renderStyle, isClassicBuiltIn);
    }
    g_app->keySound.updatePurrMood(std::max(g_app->physics.petHeadIntensity, g_app->physics.petBodyIntensity),
                                   g_app->physics.sleepiness,
                                   g_app->physics.lieIntensity.value,
                                   g_app->physics.angerIntensity.value,
                                   g_app->physics.dizzyIntensity.value,
                                   g_app->physics.scruffDizzyIntensity.value);
    const bool gamepadPoseChanged = wasHoldingGamepad != g_app->physics.holdsGamepad();
    if (gamepadPoseChanged) updateInputShape(*g_app);

    // Idle dirty-check: skip gtk_widget_queue_draw when completely static to achieve 0fps idle redraw.
    struct RenderedPoseSnapshot {
        bool valid = false;
        int winW = 0, winH = 0;
        std::string skinId;
        std::string kbSkinId;
        float scale = 0.0f, rotationDeg = 0.0f;
        bool flipHorizontal = false, whiteOutline = true, isEditMode = false, showKeyBadges = false, showMouseBadges = false;
        uint32_t outlineColorRgb = 0xFFFFFFu;
        int obsCaptureMode = 0;
        bool isMusicPlaying = false;
        bool passwordFieldFocused = false;
        size_t activeKeyCount = 0;
        uint64_t activeKeyHash = 0;
        bool lmb = false, rmb = false, omb = false;
        float cursorX = 0.0f, cursorY = 0.0f;
        float sleepiness = 0.0f, breathOffset = 0.0f, blinkProg = 0.0f;
        float earTwitch = 0.0f;
        float hunt = 0.0f, dizzy = 0.0f, anger = 0.0f, petHead = 0.0f, petBody = 0.0f;
        size_t floatingKeycaps = 0, tabletTrail = 0;
        bool skinSwapping = false;
        float pluginOpacity = 1.0f, pluginCover = 0.0f;
        int pluginMood = 0;
        uint64_t pluginOverlaySig = 0;
        kuro_drop::DropHoverState dropHoverState;
    };
    static RenderedPoseSnapshot s_lastDrawn;

    guint want = desiredFrameIntervalMs(*g_app);
    uint64_t keyHash = 14695981039346656037ULL;
    for (auto k : g_app->input.activeKeys) {
        keyHash ^= (uint64_t)k;
        keyHash *= 1099511628211ULL;
    }
    const auto& ph = g_app->physics;
    const auto& st = g_app->settings;
    const std::string& kbId = activeKeyboardSkin(*g_app).id;
    auto nearEq = [](float a, float b) { return std::fabs(a - b) <= 0.001f; };

    const uint32_t curOutlineRgb = kuro_outline::rgb24OrDefault(st.outlineColor);
    const uint64_t curPluginOverlaySig = g_app->pluginRuntime.overlayVisualSignature();
    bool dirty = !s_lastDrawn.valid || gamepadPoseChanged || ph.holdsGamepad()
        || ph.isSkinSwapping() || s_lastDrawn.skinSwapping != ph.isSkinSwapping()
        || want < 50
        || g_app->isDragging || g_app->isRotating || g_app->activeResizeCorner >= 0
        || s_lastDrawn.winW != winW || s_lastDrawn.winH != winH
        || s_lastDrawn.skinId != curSkin.id || s_lastDrawn.kbSkinId != kbId
        || !nearEq(s_lastDrawn.scale, st.scale) || !nearEq(s_lastDrawn.rotationDeg, st.rotationDeg)
        || s_lastDrawn.flipHorizontal != st.flipHorizontal
        || s_lastDrawn.whiteOutline != st.whiteOutline
        || s_lastDrawn.outlineColorRgb != curOutlineRgb
        || s_lastDrawn.isEditMode != st.isEditMode
        || s_lastDrawn.showKeyBadges != st.showKeyBadges
        || s_lastDrawn.showMouseBadges != st.showMouseBadges
        || s_lastDrawn.obsCaptureMode != st.obsCaptureMode
        || s_lastDrawn.isMusicPlaying != ph.isMusicPlaying
        || s_lastDrawn.activeKeyCount != g_app->input.activeKeys.size()
        || s_lastDrawn.activeKeyHash != keyHash
        || s_lastDrawn.lmb != g_app->input.leftMouseDown
        || s_lastDrawn.rmb != g_app->input.rightMouseDown
        || s_lastDrawn.omb != g_app->input.otherMouseDown
        || std::fabs(s_lastDrawn.cursorX - g_app->input.lastCursorPos.x) > 0.5f
        || std::fabs(s_lastDrawn.cursorY - g_app->input.lastCursorPos.y) > 0.5f
        || !nearEq(s_lastDrawn.sleepiness, ph.sleepiness)
        || !nearEq(s_lastDrawn.breathOffset, ph.breathingOffset())
        || s_lastDrawn.passwordFieldFocused != ph.passwordFieldFocused
        || !nearEq(s_lastDrawn.blinkProg, ph.blinkProgress())
        || !nearEq(s_lastDrawn.earTwitch, ph.earTwitch.value)
        || !nearEq(s_lastDrawn.hunt, ph.huntIntensity.value)
        || !nearEq(s_lastDrawn.dizzy, ph.dizzyIntensity.value)
        || !nearEq(s_lastDrawn.anger, ph.angerIntensity.value)
        || !nearEq(s_lastDrawn.petHead, ph.petHeadIntensity)
        || !nearEq(s_lastDrawn.petBody, ph.petBodyIntensity)
        || s_lastDrawn.floatingKeycaps != ph.floatingKeycaps.size()
        || s_lastDrawn.tabletTrail != ph.tabletTrail.size()
        || !nearEq(s_lastDrawn.pluginOpacity, ph.pluginOpacity)
        || !nearEq(s_lastDrawn.pluginCover, ph.pluginFrontPawCoverProgress)
        || s_lastDrawn.pluginMood != ph.pluginMood
        || s_lastDrawn.pluginOverlaySig != curPluginOverlaySig
        || s_lastDrawn.dropHoverState != g_app->dropHoverState;

    if (dirty) {
        s_lastDrawn.valid = true;
        s_lastDrawn.pluginOpacity = ph.pluginOpacity;
        s_lastDrawn.pluginCover = ph.pluginFrontPawCoverProgress;
        s_lastDrawn.pluginMood = ph.pluginMood;
        s_lastDrawn.pluginOverlaySig = curPluginOverlaySig;
        s_lastDrawn.dropHoverState = g_app->dropHoverState;
        s_lastDrawn.winW = winW; s_lastDrawn.winH = winH;
        s_lastDrawn.skinId = curSkin.id; s_lastDrawn.kbSkinId = kbId;
        s_lastDrawn.skinSwapping = ph.isSkinSwapping();
        s_lastDrawn.scale = st.scale; s_lastDrawn.rotationDeg = st.rotationDeg;
        s_lastDrawn.flipHorizontal = st.flipHorizontal;
        s_lastDrawn.whiteOutline = st.whiteOutline;
        s_lastDrawn.outlineColorRgb = curOutlineRgb;
        s_lastDrawn.isEditMode = st.isEditMode;
        s_lastDrawn.showKeyBadges = st.showKeyBadges;
        s_lastDrawn.showMouseBadges = st.showMouseBadges;
        s_lastDrawn.obsCaptureMode = st.obsCaptureMode;
        s_lastDrawn.isMusicPlaying = ph.isMusicPlaying;
        s_lastDrawn.activeKeyCount = g_app->input.activeKeys.size();
        s_lastDrawn.activeKeyHash = keyHash;
        s_lastDrawn.lmb = g_app->input.leftMouseDown;
        s_lastDrawn.rmb = g_app->input.rightMouseDown;
        s_lastDrawn.omb = g_app->input.otherMouseDown;
        s_lastDrawn.cursorX = g_app->input.lastCursorPos.x;
        s_lastDrawn.cursorY = g_app->input.lastCursorPos.y;
        s_lastDrawn.sleepiness = ph.sleepiness;
        s_lastDrawn.breathOffset = ph.breathingOffset();
        s_lastDrawn.passwordFieldFocused = ph.passwordFieldFocused;
        s_lastDrawn.blinkProg = ph.blinkProgress();
        s_lastDrawn.earTwitch = ph.earTwitch.value;
        s_lastDrawn.hunt = ph.huntIntensity.value;
        s_lastDrawn.dizzy = ph.dizzyIntensity.value;
        s_lastDrawn.anger = ph.angerIntensity.value;
        s_lastDrawn.petHead = ph.petHeadIntensity;
        s_lastDrawn.petBody = ph.petBodyIntensity;
        s_lastDrawn.floatingKeycaps = ph.floatingKeycaps.size();
        s_lastDrawn.tabletTrail = ph.tabletTrail.size();
        gtk_widget_queue_draw(g_app->drawArea);
    }

    if (want != g_frameIntervalMs) {
        g_frameSourceId = 0;
        scheduleFrames(want);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean onQuitSignal(gpointer) {
    releaseSingleInstance();
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

/// SIGUSR1 = "KuroCat was launched again": show the cat, cancel full click-through, open the menu.
static gboolean onWakeSignal(gpointer) {
    if (!g_app || !g_app->window) return G_SOURCE_CONTINUE;
    if (g_app->settings.fullClickThrough) {
        g_app->settings.fullClickThrough = false;
        g_app->settings.save();
        updateInputShape(*g_app);
    }
    if (!g_app->isVisible) {
        g_app->keySound.silencePurr();
        g_app->isVisible = true;
        gtk_widget_show(g_app->window);
        if (g_app->settings.obsCaptureMode > 0 && g_app->settings.obsHideDesktop) applyOBSMode(*g_app);
    }
    showPopupMenu(*g_app, nullptr);
    return G_SOURCE_CONTINUE;
}

// Wide keys (space, enter, shift, backspace, caps lock) get the deeper stabilised sound.
static bool isWideKeySound(PhysicalKey k) {
    switch (k) {
    case PhysicalKey::Space: case PhysicalKey::Enter: case PhysicalKey::Backspace:
    case PhysicalKey::LeftShift: case PhysicalKey::RightShift: case PhysicalKey::CapsLock:
        return true;
    default:
        return false;
    }
}

static std::string layoutKeyBadge(PhysicalKey key, uint16_t keycode) {
    if (keyBadgeLabel(key).size() != 1 || keycode < 8 || keycode > 255) return {};
    GdkDisplay* display = gdk_display_get_default();
    if (!display || !GDK_IS_X11_DISPLAY(display)) return {};
    Display* xDisplay = gdk_x11_display_get_xdisplay(display);
    XkbStateRec state = {};
    if (XkbGetState(xDisplay, XkbUseCoreKbd, &state) != Success) return {};
    guint keyval = 0;
    // GDK refreshes its keymap when the compositor replaces the layout, as well as when the group changes.
    if (!gdk_keymap_translate_keyboard_state(gdk_keymap_get_for_display(display), keycode,
            static_cast<GdkModifierType>(0), state.group, &keyval, nullptr, nullptr, nullptr)) return {};
    const gunichar character = gdk_keyval_to_unicode(keyval);
    if (!g_unichar_isprint(character) || g_unichar_isspace(character)) return {};
    char utf8[6] = {};
    const int length = g_unichar_to_utf8(g_unichar_toupper(character), utf8);
    return std::string(utf8, length);
}

int main(int argc, char** argv) {
    SkinSpec::appVersion = APP_VERSION; // skins carrying a newer minAppVersion are refused with an upgrade hint
    if (argc > 1 && (std::strcmp(argv[1], "--version") == 0 || std::strcmp(argv[1], "-v") == 0)) {
        std::printf("KuroCat %s\n", APP_VERSION);
        return 0;
    }
    if (!std::getenv("KUROCAT_NO_REDIRECT")) redirectToNewestInstalledCopy(argv);
    unsetenv("KUROCAT_NO_REDIRECT");

    // The XInput2 reader runs on its own thread with its own Display. libX11 < 1.8 (统信 UOS 20,
    // 麒麟 V10, Debian 10/11) is not thread-safe unless this is called before any other Xlib call.
    XInitThreads();
    // Positioning, keep-above and click-through shapes need X11 (XWayland on Wayland sessions).
    gdk_set_allowed_backends("x11,*");
    gtk_init(&argc, &argv);

    LinuxApp app;
    g_app = &app;

    // Install signal handlers BEFORE publishing our PID in the lock file (SIGUSR1 would otherwise
    // kill us by default if a second launch pokes us during startup).
    g_unix_signal_add(SIGTERM, onQuitSignal, nullptr);
    g_unix_signal_add(SIGINT, onQuitSignal, nullptr);
    g_unix_signal_add(SIGHUP, onQuitSignal, nullptr);
    g_unix_signal_add(SIGUSR1, onWakeSignal, nullptr);
    if (!acquireSingleInstance()) {
        g_app = nullptr;
        return 0;
    }

    app.settings.load();
    app.keySound.configure(app.settings.keySoundProfile, app.settings.keySoundVolume);
    app.keySound.configurePurr(app.settings.purrMode, app.settings.keySoundVolume);
    SkinLibrary::customDir() = app.settings.customSkinsDir;
    KeyboardLayout::levelKeyboard() = app.settings.levelKeyboard;
    CatSettings::loadStats(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
    app.lastSavedPetSessions = app.physics.totalPetSessions;
    app.skins.reload();
    app.kbLibrary.reload();
    app.plugins.reload();
    app.physics.skinSwap.seed(activeSkin(app), static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris);
    syncPluginRuntimeAndSignals(app);
    std::vector<std::string> cliImportFiles;
    for (int i = 1; i < argc; ++i) {
        if (!argv[i] || argv[i][0] == '-') continue;
        std::string arg = argv[i];
        if (kuro_drop::sniffAssetKindFile(arg) != kuro_drop::AssetKind::Unsupported) {
            cliImportFiles.push_back(std::move(arg));
        }
    }
    if (!cliImportFiles.empty()) {
        importDroppedPaths(app, cliImportFiles);
    }
    if (isAutoStartEnabled()) {
        // Keep Exec path updated if user moved portable kurocat binary
        setAutoStartEnabled(true);
    }

    app.input.suppressStats = [&] { return app.passwordFocus.suppressKeyVisuals(); };
    app.input.onKeyDown = [&](PhysicalKey k, uint16_t keycode) {
        if (app.passwordFocus.suppressKeyVisuals()) return;
        std::string today = CatSettings::todayDateString();
        if (today != app.statsDay) {
            app.statsDay = today;
            app.input.totalKeystrokesToday = 1;
            CatSettings::saveStats(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
        } else if (app.input.totalKeystrokesToday % 10 == 0) {
            CatSettings::saveStats(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
        }
        auto label = app.settings.showKeyBadges ? layoutKeyBadge(k, keycode) : std::string{};
        app.physics.triggerKeyDown(k, app.settings, activeSkin(app).typingStyle, &app.input, label);
        if (app.pluginRuntime.hasActivePlugins()) {
            if (!isModifierKey(k)) {
                app.pluginRuntime.onTypingBeat(nowSeconds(), prefersViewerLeftPaw(k), false);
            }
            if (k == PhysicalKey::CapsLock && app.pluginRuntime.needsCapsSignal()) {
                app.pluginRuntime.onCapsLock(querySystemCapsLockLinux());
            }
        }
        app.keySound.keyDown(isWideKeySound(k));
    };
    app.input.onKeyUp = [&](PhysicalKey k) {
        if (!app.passwordFocus.suppressKeyVisuals()) app.keySound.keyUp(isWideKeySound(k));
    };
    app.input.onMouseClick = [&](int btn, bool down) {
        if (down) dismissEditBoxOnOutsideClick(app);
        app.physics.triggerMouseClick(btn, down, app.settings, activeSkin(app).renderStyle);
    };
    app.passwordFocus.start();
    app.input.start();

    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app.window), "KuroCat");
    gtk_window_set_decorated(GTK_WINDOW(app.window), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(app.window), app.settings.obsCaptureMode == 0);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(app.window), app.settings.obsCaptureMode == 0);
    gtk_window_set_accept_focus(GTK_WINDOW(app.window), FALSE);
    gtk_window_set_type_hint(GTK_WINDOW(app.window), app.settings.obsCaptureMode == 0 ? GDK_WINDOW_TYPE_HINT_UTILITY : GDK_WINDOW_TYPE_HINT_NORMAL);
    gtk_window_stick(GTK_WINDOW(app.window));
    gtk_widget_set_app_paintable(app.window, TRUE);

    GdkScreen* screen = gtk_widget_get_screen(app.window);
    if (GdkVisual* visual = gdk_screen_get_rgba_visual(screen)) {
        gtk_widget_set_visual(app.window, visual);
    }

    app.drawArea = gtk_drawing_area_new();
    gtk_container_add(GTK_CONTAINER(app.window), app.drawArea);

    gtk_widget_add_events(app.window, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_STRUCTURE_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_TOUCHPAD_GESTURE_MASK);
    g_signal_connect(app.drawArea, "draw", G_CALLBACK(onDraw), nullptr);
    g_signal_connect(app.window, "button-press-event", G_CALLBACK(onButtonPress), nullptr);
    g_signal_connect(app.window, "motion-notify-event", G_CALLBACK(onMotionNotify), nullptr);
    g_signal_connect(app.window, "button-release-event", G_CALLBACK(onButtonRelease), nullptr);
    g_signal_connect(app.window, "scroll-event", G_CALLBACK(onScrollEvent), nullptr);
    g_signal_connect(app.window, "window-state-event", G_CALLBACK(onWindowStateEvent), nullptr);
    app.zoomGesture = gtk_gesture_zoom_new(app.window);
    g_signal_connect(app.zoomGesture, "begin", G_CALLBACK(+[](GtkGesture*, GdkEventSequence*, gpointer) {
        if (g_app) g_app->pinchStartScale = g_app->settings.scale;
    }), nullptr);
    g_signal_connect(app.zoomGesture, "scale-changed", G_CALLBACK(+[](GtkGestureZoom*, gdouble zoomScale, gpointer) {
        if (!g_app || g_app->settings.fullClickThrough) return;
        g_app->settings.scale = std::clamp(g_app->pinchStartScale * (float)zoomScale, 0.45f, 2.50f);
        applyWindowScaleAndPos(*g_app, true);
        refreshSettingsWindow(*g_app);
    }), nullptr);
    g_signal_connect(app.window, "configure-event", G_CALLBACK(+[](GtkWidget*, GdkEventConfigure*, gpointer) -> gboolean {
        if (g_app) refreshWindowGeometry(*g_app);
        return FALSE;
    }), nullptr);
    g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);
    enableCatWindowDrop(app.window); // unified KuroDropRouter + live DropHoverState on cat window
    g_signal_connect(app.window, "realize", G_CALLBACK(+[](GtkWidget* w, gpointer) {
        updateInputShape(*g_app);
        if (GdkWindow* gw = gtk_widget_get_window(w)) {
            GdkCursor* hand = gdk_cursor_new_from_name(gdk_window_get_display(gw), "grab");
            if (hand) {
                gdk_window_set_cursor(gw, hand);
                g_object_unref(hand);
            }
        }
    }), nullptr);

    // System tray icon (works cleanly on 统信 UOS, Deepin, KDE, XFCE, MATE!)
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (GdkPixbuf* pb = createCatTrayPixbuf()) {
        app.trayIcon = gtk_status_icon_new_from_pixbuf(pb);
        gtk_status_icon_set_tooltip_text(app.trayIcon, T("KuroCat 黑猫键盘桌宠 (右键设置)", "KuroCat Desktop Pet (right-click for settings)", "KuroCat — питомец-котик (ПКМ — настройки)"));
        g_signal_connect(app.trayIcon, "popup-menu", G_CALLBACK(+[](GtkStatusIcon*, guint, guint, gpointer) {
            showPopupMenu(*g_app, nullptr);
        }), nullptr);
        g_signal_connect(app.trayIcon, "activate", G_CALLBACK(+[](GtkStatusIcon*, gpointer) {
            showPopupMenu(*g_app, nullptr);
        }), nullptr);
        g_object_unref(pb);
    }
    G_GNUC_END_IGNORE_DEPRECATIONS

    applyWindowScaleAndPos(app, false);
    gtk_widget_show_all(app.window);
    refreshWindowGeometry(app);
    if (app.settings.obsCaptureMode > 0) {
        applyOBSMode(app);
    }

    app.lastTickTime = nowSeconds();
    startMusicPoller();
    scheduleFrames(desiredFrameIntervalMs(app));
    if (app.settings.lastSeenChangelogVersion != APP_VERSION) {
        g_timeout_add(1200, +[](gpointer) -> gboolean {
            if (g_app) showChangelogDialog();
            return G_SOURCE_REMOVE;
        }, nullptr);
    }
    if (app.input.isWaylandSession()) {
        g_timeout_add(1800, +[](gpointer) -> gboolean {
            if (!g_app) return G_SOURCE_REMOVE;
            static int retries = 0;
            if (!g_app->input.hasCompletedInitialEvdevScan() && retries < 10) {
                ++retries;
                return G_SOURCE_CONTINUE;
            }
            showInputPermissionHintDialog(*g_app, false);
            return G_SOURCE_REMOVE;
        }, nullptr);
    }
    startAsyncUpdateCheck(false, 2500);

    gtk_main();
    if (app.x11AppFocusFilterInstalled) {
        if (GdkDisplay* gdpy = gdk_display_get_default()) {
            if (GdkScreen* scr = gdk_display_get_default_screen(gdpy)) {
                if (GdkWindow* rootGdk = gdk_screen_get_root_window(scr)) {
                    gdk_window_remove_filter(rootGdk, onRootActiveWindowXEvent, nullptr);
                }
            }
        }
        app.x11AppFocusFilterInstalled = false;
    }
    stopMusicPoller();
    CatSettings::saveStats(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
    app.input.stop();
    releaseSingleInstance();
    g_app = nullptr;
    return 0;
}
