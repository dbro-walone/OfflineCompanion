#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include <shellapi.h>
#include <winhttp.h>
// MSVC's GDI+ headers call unqualified min()/max() inside inline helpers; NOMINMAX
// removes the macros, so the std overloads must be visible before <gdiplus.h>.
#include <algorithm>
using std::min;
using std::max;
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>
#include <wtsapi32.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
// Some MinGW SDKs only forward-declare this Vista COM interface.
#if defined(__MINGW32__) && !defined(__IAudioMeterInformation_INTERFACE_DEFINED__)
#define __IAudioMeterInformation_INTERFACE_DEFINED__
MIDL_INTERFACE("C02216F6-8C67-4B5B-9D00-D008E73E0064")
IAudioMeterInformation : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT, float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD*) = 0;
};
__CRT_UUID_DECL(IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b,
    0x9d, 0x00, 0xd0, 0x08, 0xe7, 0x3e, 0x00, 0x64)
#endif
#include <string>
#include <vector>
#include <initializer_list>
#include <unordered_set>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include "KeyMap.hpp"
#include "../../shared/UpdateVerify.hpp"
#include "../../shared/ObsGaze.hpp"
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
#include "Smtc.hpp"

#ifndef AUDCLNT_S_NO_SINGLE_PROCESS
#define AUDCLNT_S_NO_SINGLE_PROCESS static_cast<HRESULT>(0x0889000DL)
#endif

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 0x00000200
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")

namespace {

constexpr const wchar_t* APP_VERSION = L"1.9.2";
constexpr const wchar_t* VERSION_PROP = L"KuroCatVersion"; // set on the tray owner window so newer builds can take over older ones
constexpr const wchar_t* TRAY_OWNER_CLASS = L"KuroCatTrayOwnerClass";
constexpr const wchar_t* OVERLAY_CLASS = L"KuroCatOverlayWindowClass";
constexpr double FRAME_INTERVAL = 1.0 / 60.0;
// Release page shown when an update cannot be installed automatically. The in-app updater only
// installs an exe whose SHA-256 matches the digest GitHub publishes for the release asset
// (see shared/UpdateVerify.hpp); the kurocat.cc mirror is just a faster place to fetch the same bytes.
constexpr const wchar_t* UPDATE_PAGE_URL = L"https://github.com/chanke17/KuroCat/releases/latest";
constexpr const wchar_t* UPDATE_MIRROR_PAGE_URL = L"https://kurocat.cc/download/";
constexpr const char* UPDATE_ASSET_NAME = "KuroCat-Windows-x64.exe";
constexpr size_t UPDATE_MAX_SHA256SUMS_BYTES = 64u * 1024u;
constexpr size_t UPDATE_MAX_DOWNLOAD_BYTES = 256u * 1024u * 1024u;
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_WAKE_EXISTING = WM_APP + 2;
constexpr UINT WM_UPDATE_CHECK_DONE = WM_APP + 3;
constexpr UINT WM_UPDATE_DOWNLOAD_DONE = WM_APP + 4;
constexpr UINT WM_REQUEST_QUIT = WM_APP + 5; // posted by a newer / elevated instance that is taking over
constexpr UINT WM_RECOVER_DRAG_CAPTURE = WM_APP + 6; // deferred capture recovery during cross-monitor drag
constexpr UINT_PTR TIMER_RENDER = 1;
constexpr UINT_PTR TIMER_CHANGELOG = 2;
constexpr int HOTKEY_CLICKTHROUGH_ID = 101;
UINT g_msgTaskbarCreated = 0;

enum MenuCmd : UINT {
    CMD_TOGGLE_VISIBLE = 1001,
    CMD_TOGGLE_CLICKTHROUGH,
    CMD_COAT_BLACK,
    CMD_COAT_SIAMESE,
    CMD_COAT_SHORTHAIR,
    CMD_COAT_ORANGE_WHITE,
    CMD_CHECK_UPDATE,
    CMD_OPEN_UPDATE,
    CMD_RELAUNCH_ADMIN,
    CMD_QUIT,
    CMD_IMPORT_SKIN,
    CMD_OPEN_SKINS_DIR,
    CMD_OPEN_WORKSHOP,
    CMD_OPEN_SETTINGS,
    CMD_PLUGIN_IMPORT,
    CMD_PLUGIN_OPEN_FOLDER,
    CMD_PLUGIN_OPEN_MARKET,
    CMD_SKIN_SELECT_BASE = 4000,  // + index into AppState::skins.skins
    CMD_PLUGIN_TOGGLE_BASE = 6000,
    CMD_PLUGIN_DELETE_BASE = 7000,
    CMD_SKIN_RANGE = 900
};
constexpr const wchar_t* SETTINGS_WINDOW_CLASS = L"KuroCatSettingsWindowClass";
constexpr const wchar_t* UPDATE_WINDOW_CLASS = L"KuroCatUpdateWindowClass";

struct UpdateCheckResult {
    bool ok = false;
    bool manual = false;
    bool hasUpdate = false;
    std::wstring latestTag;
    std::wstring releaseUrl;
    std::wstring notesZh;
    std::wstring notesEn;
    std::wstring notes;
    std::string sha256;     // GitHub-published SHA-256 of UPDATE_ASSET_NAME; empty = notify only
    std::string githubPath; // path on github.com
    std::string mirrorPath; // path on the kurocat.cc mirror
};

struct UpdateDownloadResult {
    bool ok = false;
    std::wstring newExePath;
    std::wstring targetExePath;
};

enum class UpdateDialogKind {
    None,
    UpdateAvailable,
    UpToDate,
    CheckFailed,
    DownloadFailed
};

struct RenderedPoseSnapshot {
    int w = 0, h = 0;
    std::string skinId;
    std::string kbSkinId;
    int coatTheme = 0;
    int eyeTheme = 0;
    int tabletMode = 0;
    int obsCaptureMode = 0;
    bool flipHorizontal = false;
    bool whiteOutline = true;
    uint32_t outlineColorRgb = 0xFFFFFFu;
    int rotationDeg10 = 0;
    bool isEditMode = false;
    bool showKeyOverlay = false;
    bool showStats = false;
    int language = 0;
    bool isMusicPlaying = false;
    int gamepadFrame = -1;
    bool passwordFieldFocused = false;
    bool foregroundBlocksKeys = false;
    bool leftMouseDown = false;
    bool rightMouseDown = false;
    size_t activeKeyCount = 0;
    uint64_t activeKeyHash = 0;
    int totalKeystrokesToday = 0;
    int totalPetSessions = 0;
    int headX10 = 0, headY10 = 0;
    int leftPawY10 = 0, rightPawY10 = 0, thirdPawY10 = 0;
    int breath100 = 0, blink100 = 0, sleep100 = 0;
    int tail10 = 0, purr100 = 0, happy100 = 0;
    int sparkleCount = 0, zzzCount = 0, noteCount = 0;
    int music100 = 0, musicPhase20 = 0, marquee20 = 0;
    int skinSwapMs = -1;
    int pluginOpacity100 = 100;
    int pluginCover100 = 0;
    int pluginMood = 0;
    uint64_t pluginOverlaySig = 0;
    kuro_drop::DropHoverState dropHoverState;

    bool operator==(const RenderedPoseSnapshot& o) const {
        return w == o.w && h == o.h &&
               skinId == o.skinId && kbSkinId == o.kbSkinId &&
               coatTheme == o.coatTheme && eyeTheme == o.eyeTheme &&
               tabletMode == o.tabletMode && obsCaptureMode == o.obsCaptureMode &&
               flipHorizontal == o.flipHorizontal && whiteOutline == o.whiteOutline &&
               outlineColorRgb == o.outlineColorRgb && rotationDeg10 == o.rotationDeg10 &&
               isEditMode == o.isEditMode && showKeyOverlay == o.showKeyOverlay &&
               showStats == o.showStats && language == o.language &&
               passwordFieldFocused == o.passwordFieldFocused &&
               isMusicPlaying == o.isMusicPlaying && gamepadFrame == o.gamepadFrame && foregroundBlocksKeys == o.foregroundBlocksKeys &&
               leftMouseDown == o.leftMouseDown && rightMouseDown == o.rightMouseDown &&
               activeKeyCount == o.activeKeyCount && activeKeyHash == o.activeKeyHash &&
               totalKeystrokesToday == o.totalKeystrokesToday && totalPetSessions == o.totalPetSessions &&
               headX10 == o.headX10 && headY10 == o.headY10 &&
               leftPawY10 == o.leftPawY10 && rightPawY10 == o.rightPawY10 && thirdPawY10 == o.thirdPawY10 &&
               breath100 == o.breath100 && blink100 == o.blink100 && sleep100 == o.sleep100 &&
               tail10 == o.tail10 && purr100 == o.purr100 && happy100 == o.happy100 &&
               sparkleCount == o.sparkleCount && zzzCount == o.zzzCount && noteCount == o.noteCount &&
               music100 == o.music100 && musicPhase20 == o.musicPhase20 && marquee20 == o.marquee20 &&
               skinSwapMs == o.skinSwapMs &&
               pluginOpacity100 == o.pluginOpacity100 && pluginCover100 == o.pluginCover100 &&
               pluginMood == o.pluginMood && pluginOverlaySig == o.pluginOverlaySig &&
               dropHoverState == o.dropHoverState;
    }
};

struct AppState {
    HWND hwnd = nullptr;
    bool isRecreatingHwnd = false;
    bool changelogPending = false;
    HWND menuOwnerHwnd = nullptr; // Non-NOACTIVATE helper window so TrackPopupMenu from tray NEVER fails!
    HICON trayIcon = nullptr;
    NOTIFYICONDATAW nid = {};

    CatSettings settings;
    KeySoundPlayer keySound;
    PasswordFocus passwordFocus;
    InputEngine input;
    CatPhysics physics;
    WindowsGamepadInput gamepadInput;
    HWND gamepadPrompt = nullptr;
    std::string gamepadID;
    bool gamepadDeferred = false;
    SkinLibrary skins;
    KeyboardSkinLibrary kbLibrary;
    kuro_plugin::PluginLibrary plugins;
    kuro_plugin::PluginRuntime pluginRuntime;
    double lastPluginAppCheck = 0.0;
    bool pluginAppFocusDirty = true;
    HWND pluginPendingFgHwnd = nullptr;
    kuro_drop::DropHoverState dropHoverState;
    IDropTarget* catDropTarget = nullptr;
    bool oleInitialized = false;
    std::string lastPluginSkinId;
    std::string lastPluginSkinName;
    HWND settingsWnd = nullptr;     // unified native Settings window (nullptr when closed)
    HFONT settingsFont = nullptr;
    HFONT settingsBoldFont = nullptr;
    HFONT settingsTitleFont = nullptr;
    HFONT settingsSubFont = nullptr;
    HBRUSH settingsBgBrush = nullptr;
    bool settingsDark = false;
    bool settingsUpdating = false;
    int settingsTab = 0;            // 0 = Appearance & Sound, 1 = Interaction & System, 2 = Support Author
    bool settingsDetailsExpanded = false;
    float settingsScale = 1.0f;
    std::vector<HWND> settingsTabCtrls[3];
    std::vector<HWND> settingsDetailCtrls;
    std::vector<HWND> settingsFooterCtrls;

    bool isVisible = true;
    bool hiddenByFullscreen = false;
    bool isDragging = false;
    bool pendingDragMove = false;
    int pendingDragX = 0;
    int pendingDragY = 0;
    bool highResTimerActive = false;
    double dragRefreshHz = 60.0;
    double dragRefreshCheckTime = 0.0;
    double dragDrawSec = 0.004;
    bool inNativeSizeMove = false;
    bool applyingBounds = false;
    int dragMouseButton = 0; // 1 = primary (WM_LBUTTONDOWN), 2 = secondary (WM_RBUTTONDOWN when SM_SWAPBUTTON)
    bool pendingDragRecapture = false;
    bool handlingDpiChange = false;
    HWND dragStartForeground = nullptr;
    int dragRecaptureAttempts = 0;
    double dragRecaptureWindowStart = 0.0;
    int activeResizeCorner = -1; // -1 = none, 0=TL, 1=TR, 2=BL, 3=BR
    POINT resizeAnchorScreenPt = {};
    bool isRotating = false;
    bool rotateMoved = false;
    float rotateStartAngle = 0.0f;
    float rotateStartDeg = 0.0f;
    bool rButtonDown = false;
    POINT rButtonDownCursor = {};
    bool pendingMenuAfterAlt = false;
    double pendingMenuAltUpTime = 0.0;
    POINT pendingMenuPt = {};
    bool inContextMenu = false;
    POINT dragStartCursor = {};
    POINT dragStartWinOrigin = {};
    POINT dragLastWinOrigin = {};
    bool hasLastHover = false;
    Pt lastHoverCanvas = {};
    std::string statsDay;
    int lastSavedPetSessions = 0;

    // Reusable 32-bit premultiplied DIB backing buffer
    HDC memDC = nullptr;
    HBITMAP dibBmp = nullptr;
    HBITMAP oldBmp = nullptr;
    void* dibBits = nullptr;
    int bufW = 0;
    int bufH = 0;

    double lastTickTime = 0.0;

    std::wstring availableUpdateVersion;
    std::wstring availableUpdateUrl;
    std::string availableUpdateSha256; // empty = no GitHub digest, open the download page instead of installing
    std::string availableUpdateGithubPath;
    std::string availableUpdateMirrorPath;
    bool isUpdating = false;
    bool isManualUpdateCheck = false;
    HWND updateWnd = nullptr;
    HFONT updateFont = nullptr;
    HFONT updateBoldFont = nullptr;
    HFONT updateHeadingFont = nullptr;
    HBRUSH updateBgBrush = nullptr;
    bool updateDark = false;
    bool updateIsWarning = false;
    int updateDefaultBtnId = IDOK;
    bool replacingUpdateWnd = false;
    UpdateDialogKind updateDialogKind = UpdateDialogKind::None;
    std::wstring updateDialogUrl;
    UpdateCheckResult* pendingUpdateCheck = nullptr;
    UpdateDownloadResult* pendingUpdateDownload = nullptr;

    // Robustness against games, Win+L, sleep and display changes
    double nextFrameTime = 0.0;
    double lastRenderTime = 0.0;
    double nextHousekeepingTime = 0.0;
    double pendingTopmostTime = 0.0;
    int ulwFailures = 0;
    bool isElevated = false;
    bool foregroundBlocksKeys = false;   // foreground app runs as admin -> Windows (UIPI) hides its keys from us
    double lastBlockedForegroundTime = 0.0;
    double blockedForegroundSince = 0.0;
    bool warnedElevatedForeground = false;
    HWINEVENTHOOK foregroundHook = nullptr;

    // Idle/dirty rendering & background WASAPI polling
    bool forceRedraw = true;
    bool obsParkedOffscreen = false;
    RenderedPoseSnapshot lastRenderedPose;
    std::atomic<bool> audioPollingEnabled{false};
    std::atomic<bool> audioSustainedPlaying{false};
    std::atomic<bool> audioThreadStop{false};
    std::mutex audioThreadMu;
    std::condition_variable audioThreadCv;
    std::thread audioThread;
    bool sessionNotifyRegistered = false;

    void destroyBuffer() {
        if (memDC && oldBmp) SelectObject(memDC, oldBmp);
        if (dibBmp) DeleteObject(dibBmp);
        if (memDC) DeleteDC(memDC);
        memDC = nullptr; dibBmp = nullptr; oldBmp = nullptr; dibBits = nullptr;
        bufW = 0; bufH = 0;
    }

    void ensureBuffer(int w, int h) {
        if (w == bufW && h == bufH && memDC && dibBits) return;
        destroyBuffer();

        HDC screenDC = GetDC(nullptr);
        memDC = CreateCompatibleDC(screenDC);
        ReleaseDC(nullptr, screenDC);

        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down 32bpp DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        dibBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
        if (dibBmp) {
            oldBmp = (HBITMAP)SelectObject(memDC, dibBmp);
            bufW = w;
            bufH = h;
        }
    }
};

AppState* g_app = nullptr;

HICON createCatTrayIcon();

// MARK: - Windows Auto-Start (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)

std::wstring getCurrentExeQuotedPath() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]) - 1));
    if (len == 0) return L"";
    return L"\"" + std::wstring(buf, len) + L"\"";
}

bool isAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0, size = 0;
    bool exists = (RegQueryValueExW(hKey, L"KuroCat", nullptr, &type, nullptr, &size) == ERROR_SUCCESS && size > 0);
    RegCloseKey(hKey);
    return exists;
}

bool setAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enable) {
        std::wstring cmd = getCurrentExeQuotedPath();
        if (!cmd.empty()) {
            cmd += L" --no-elevate";
            ok = (RegSetValueExW(hKey, L"KuroCat", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
        }
    } else {
        LSTATUS st = RegDeleteValueW(hKey, L"KuroCat");
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hKey);
    return ok;
}

void showTrayBalloon(AppState& app, const wchar_t* title, const wchar_t* body) {
    NOTIFYICONDATAW b = app.nid;
    b.uFlags = NIF_INFO;
    b.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcsncpy_s(b.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(b.szInfo, body, _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &b);
}

// MARK: - Elevation (UIPI) helpers
//
// Many games (and launchers such as WeGame / anti-cheat clients) run as administrator. Windows'
// User Interface Privilege Isolation then refuses to deliver that window's keystrokes to normal
// programs — Raw Input, GetAsyncKeyState and low-level hooks all go silent — while mouse movement
// is still visible. That is exactly the "cat only sees the mouse in games" report. The only fix
// is for KuroCat to run at the same level, so we detect it and offer an admin relaunch.

bool isCurrentProcessElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te = {};
    DWORD sz = 0;
    bool elevated = GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &sz) && te.TokenIsElevated != 0;
    CloseHandle(tok);
    return elevated;
}

bool isProcessElevatedOrProtected(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED; // protected / anti-cheat processes
    bool elevated = false;
    HANDLE tok = nullptr;
    if (OpenProcessToken(h, TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION te = {};
        DWORD sz = 0;
        if (GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &sz)) elevated = te.TokenIsElevated != 0;
        CloseHandle(tok);
    } else {
        elevated = (GetLastError() == ERROR_ACCESS_DENIED);
    }
    CloseHandle(h);
    return elevated;
}

bool commandLineHasFlag(const wchar_t* flag) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;
    bool found = false;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], flag) == 0) { found = true; break; }
    }
    LocalFree(argv);
    return found;
}

/// Starts a new elevated copy of this exe (UAC prompt). Returns false if the user declined.
bool relaunchSelfElevated(const wchar_t* params) {
    wchar_t exe[MAX_PATH * 2] = {};
    if (GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof(exe) / sizeof(exe[0]) - 1)) == 0) return false;
    SHELLEXECUTEINFOW sei = {};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = params;
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

/// True when the foreground window covers its whole monitor (WPS PPT slideshow, fullscreen video, games).
/// When `coversSelfMonitor` is non-null, sets it to true only if that fullscreen window covers the
/// monitor the pet currently sits on.
bool isForegroundFullscreen(HWND selfHwnd, bool* coversSelfMonitor = nullptr) {
    if (coversSelfMonitor) *coversSelfMonitor = false;
    HWND fg = GetForegroundWindow();
    if (!fg || fg == selfHwnd || fg == GetDesktopWindow() || fg == GetShellWindow()) return false;
    wchar_t cls[64] = {};
    GetClassNameW(fg, cls, 63);
    if (wcscmp(cls, L"WorkerW") == 0 || wcscmp(cls, L"Progman") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) return false;
    RECT wr = {};
    if (!GetWindowRect(fg, &wr)) return false;
    HMONITOR fgMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(fgMon, &mi)) return false;
    bool isFs = wr.left <= mi.rcMonitor.left + 2 && wr.top <= mi.rcMonitor.top + 2 &&
                wr.right >= mi.rcMonitor.right - 2 && wr.bottom >= mi.rcMonitor.bottom - 2;
    if (isFs && coversSelfMonitor) {
        HMONITOR selfMon = selfHwnd ? MonitorFromWindow(selfHwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
        if (!selfMon || selfMon == fgMon) {
            *coversSelfMonitor = true;
        } else {
            MONITORINFO selfMi = {};
            selfMi.cbSize = sizeof(selfMi);
            if (GetMonitorInfoW(selfMon, &selfMi)) {
                *coversSelfMonitor = wr.left <= selfMi.rcMonitor.left + 2 && wr.top <= selfMi.rcMonitor.top + 2 &&
                                     wr.right >= selfMi.rcMonitor.right - 2 && wr.bottom >= selfMi.rcMonitor.bottom - 2;
            }
        }
    }
    return isFs;
}

bool hasVisibleWindowAbove(HWND hwnd) {
    if (!hwnd) return false;
    HWND prev = GetWindow(hwnd, GW_HWNDPREV);
    int steps = 0;
    while (prev && steps++ < 16) {
        if (IsWindowVisible(prev)) {
            RECT r = {};
            if (GetWindowRect(prev, &r) && (r.right - r.left) > 4 && (r.bottom - r.top) > 4) {
                return true;
            }
        }
        prev = GetWindow(prev, GW_HWNDPREV);
    }
    return false;
}

/// Name shown in the UI. Built-in coats are translated; imported skins keep their author-given name.
std::wstring localizedSkinName(int lang, const SkinSpec& skin) {
    if (skin.builtIn) {
        if (skin.id == "builtin:0") return pickLang(lang, L"\u7ECF\u5178\u5C0F\u9ED1\u732B", L"Classic Black Cat", L"Классический чёрный кот");
        if (skin.id == "builtin:1") return pickLang(lang, L"\u6316\u7164\u66B9\u7F57\u732B", L"Siamese Cat", L"Сиамский кот");
        if (skin.id == "builtin:2") return pickLang(lang, L"\u7F8E\u77ED\uFF08\u94F6\u864E\u6591\u52A0\u767D\uFF09", L"Silver Tabby Shorthair", L"Серебристый табби с белым");
        if (skin.id == "builtin:3") return pickLang(lang, L"\u6A58\u767D\u732B", L"Orange & White Cat", L"Рыже-белый кот");
    }
    return utf8ToWide(skin.name);
}

// MARK: - Auto Update Checker (GitHub Releases via WinHTTP)

inline void appendUtf8CodePoint(std::string& out, unsigned int cp) {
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

inline bool parseHex4(const std::string& s, size_t pos, unsigned int& val) {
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

std::string extractJsonStringField(const std::string& json, const char* fieldName) {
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

std::string extractFirstJsonStringField(const std::string& json, std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        std::string v = extractJsonStringField(json, k);
        if (!v.empty()) return v;
    }
    return "";
}

std::wstring formatReleaseNotes(const std::wstring& raw) {
    if (raw.empty()) return L"";
    std::wstring norm;
    norm.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        wchar_t c = raw[i];
        if (c == L'\r') {
            norm.push_back(L'\n');
            if (i + 1 < raw.size() && raw[i + 1] == L'\n') ++i;
        } else {
            norm.push_back(c);
        }
    }
    auto isSpace = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r';
    };
    size_t start = 0;
    while (start < norm.size() && isSpace(norm[start])) ++start;
    size_t end = norm.size();
    while (end > start && isSpace(norm[end - 1])) --end;
    if (start >= end) return L"";
    norm = norm.substr(start, end - start);

    const int maxLines = 16;
    const size_t maxChars = 1200;
    int lineCount = 1;
    bool truncated = false;
    size_t cutPos = norm.size();
    for (size_t i = 0; i < norm.size(); ++i) {
        if (i >= maxChars) {
            cutPos = i;
            truncated = true;
            break;
        }
        if (norm[i] == L'\n') {
            if (lineCount >= maxLines) {
                cutPos = i;
                truncated = true;
                break;
            }
            ++lineCount;
        }
    }
    std::wstring clamped = norm.substr(0, cutPos);
    while (!clamped.empty() && isSpace(clamped.back())) clamped.pop_back();
    if (truncated) clamped += L"\u2026";
    return clamped;
}

bool isSemVerNewer(const std::wstring& lhs, const std::wstring& rhs) {
    auto parse = [](const std::wstring& v) {
        std::vector<int> parts;
        size_t i = 0;
        while (i < v.size() && (v[i] == L'v' || v[i] == L'V' || v[i] == L' ')) i++;
        int cur = 0; bool inNum = false;
        for (; i < v.size(); ++i) {
            if (v[i] >= L'0' && v[i] <= L'9') {
                cur = cur * 10 + (v[i] - L'0');
                inNum = true;
            } else if (v[i] == L'.') {
                parts.push_back(inNum ? cur : 0);
                cur = 0; inNum = false;
            } else {
                break;
            }
        }
        if (inNum) parts.push_back(cur);
        return parts;
    };
    auto a = parse(lhs);
    auto b = parse(rhs);
    size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int va = i < a.size() ? a[i] : 0;
        int vb = i < b.size() ? b[i] : 0;
        if (va != vb) return va > vb;
    }
    return false;
}

/// "1.3.3" -> 10303. Stored as a window property so a newly launched (newer) build can tell
/// which version is already running. Builds up to 1.3.2 never set it, which reads back as 0.
int versionToNumber(const std::wstring& v) {
    int parts[3] = { 0, 0, 0 };
    int idx = 0;
    for (wchar_t c : v) {
        if (c >= L'0' && c <= L'9') parts[idx] = parts[idx] * 10 + (c - L'0');
        else if (c == L'.') { if (++idx >= 3) break; }
    }
    return parts[0] * 10000 + parts[1] * 100 + parts[2];
}

std::wstring currentExePath() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]) - 1));
    return std::wstring(buf, len);
}

std::string extractVersionFromHtml(const std::string& html) {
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
            if ((c >= '0' && c <= '9') || c == '.') {
                ver.push_back(c);
            } else {
                break;
            }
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

    const char* marker = "\xE5\xB7\xB2\xE5\x8F\x91\xE5\xB8\x83"; // "已发布" in UTF-8
    size_t mPos = html.find(marker);
    if (mPos != std::string::npos) {
        size_t searchStart = (mPos > 32) ? (mPos - 32) : 0;
        for (size_t i = mPos; i > searchStart; --i) {
            if (html[i - 1] == 'v' || html[i - 1] == 'V') {
                std::string v = parseVerAt(i - 1);
                if (!v.empty()) return v;
            }
        }
    }

    const char* verPrefix = "\xE7\x89\x88\xE6\x9C\xAC "; // "版本 " in UTF-8
    size_t vPos = html.find(verPrefix);
    if (vPos != std::string::npos) {
        std::string v = parseVerAt(vPos + 7);
        if (!v.empty()) return v;
    }
    return "";
}

/// GET over HTTPS on an existing connection. Returns "" on any non-2xx status or when the body
/// exceeds maxBytes. WinHTTP follows HTTPS->HTTPS redirects by default (GitHub release downloads
/// redirect to release-assets.githubusercontent.com) and refuses HTTPS->HTTP.
std::string fetchHttpsPath(HINTERNET hConnect, const std::wstring& path, bool acceptGitHubJson = false,
                           size_t maxBytes = UPDATE_MAX_DOWNLOAD_BYTES) {
    std::string body;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (hRequest) {
        const wchar_t* headers = acceptGitHubJson ? L"Accept: application/vnd.github+json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
        DWORD headersLen = acceptGitHubJson ? (DWORD)-1L : 0;
        if (WinHttpSendRequest(hRequest, headers, headersLen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0, statusSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
            if (statusCode >= 200 && statusCode < 300) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    std::vector<char> buf(avail);
                    DWORD readBytes = 0;
                    if (WinHttpReadData(hRequest, buf.data(), avail, &readBytes) && readBytes > 0) {
                        if (body.size() + readBytes > maxBytes) { body.clear(); break; }
                        body.append(buf.data(), readBytes);
                    } else {
                        break;
                    }
                }
            }
        }
        WinHttpCloseHandle(hRequest);
    }
    return body;
}

/// Issues a non-redirecting HTTPS GET and returns the raw Location header for HTTP 301/302.
/// Uses a compact 5s timeout so offline/blocked users do not wait through double long timeouts.
std::string fetchHttpsRedirectLocation(HINTERNET hConnect, const std::wstring& path) {
    std::string location;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (hRequest) {
        WinHttpSetTimeouts(hRequest, 5000, 5000, 5000, 5000);
        DWORD disableFlag = WINHTTP_DISABLE_REDIRECTS;
        if (WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disableFlag, sizeof(disableFlag)) &&
            WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0, statusSize = sizeof(statusCode);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX) &&
                (statusCode == 301 || statusCode == 302)) {
                DWORD locBytes = 0;
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                    WINHTTP_NO_OUTPUT_BUFFER, &locBytes, WINHTTP_NO_HEADER_INDEX);
                if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && locBytes >= sizeof(wchar_t) && locBytes <= 4096) {
                    std::wstring locW(locBytes / sizeof(wchar_t), L'\0');
                    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                            &locW[0], &locBytes, WINHTTP_NO_HEADER_INDEX)) {
                        size_t wlen = locBytes / sizeof(wchar_t);
                        if (wlen < locW.size()) locW.resize(wlen);
                        while (!locW.empty() && locW.back() == L'\0') locW.pop_back();
                        location = wideToUtf8(locW);
                    }
                }
            }
        }
        WinHttpCloseHandle(hRequest);
    }
    return location;
}

HINTERNET openWinHttpSession(const std::wstring& ua) {
    // Windows 8.1+ supports AUTOMATIC_PROXY; Windows 7 requires DEFAULT_PROXY.
    HINTERNET hSession = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        hSession = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (hSession) {
        // Enable TLS 1.2 explicitly for Windows 7 SP1 (KB3140245) compatibility
        DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1;
        WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));
    }
    return hSession;
}

void enableBestDpiAwareness() {
    // 1. Windows 10 1703+: Per-Monitor V2 DPI Awareness (dynamically loaded so Win7/8 won't fail to launch)
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (fn && fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
            return;
        }
    }
    // 2. Windows 8.1+: Per-Monitor DPI Awareness via shcore.dll
    if (HMODULE hShcore = LoadLibraryW(L"shcore.dll")) {
        using SetDpiAwareFn = HRESULT(WINAPI*)(int);
        auto fn = reinterpret_cast<SetDpiAwareFn>(GetProcAddress(hShcore, "SetProcessDpiAwareness"));
        bool ok = (fn && SUCCEEDED(fn(2)));
        FreeLibrary(hShcore);
        if (ok) return;
    }
    // 3. Windows Vista / 7: System DPI Awareness
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        using SetSysDpiFn = BOOL(WINAPI*)();
        auto fn = reinterpret_cast<SetSysDpiFn>(GetProcAddress(hUser32, "SetProcessDPIAware"));
        if (fn) fn();
    }
}

struct UpdateCheckThreadParams {
    HWND notifyHwnd;
    bool manual;
    int delayMs;
};

DWORD WINAPI updateCheckThreadProc(LPVOID param) {
    auto* p = static_cast<UpdateCheckThreadParams*>(param);
    HWND notifyHwnd = p->notifyHwnd;
    bool manual = p->manual;
    int delayMs = p->delayMs;
    delete p;

    if (delayMs > 0) Sleep((DWORD)delayMs);
    auto* res = new UpdateCheckResult();
    res->manual = manual;

    std::wstring ua = std::wstring(L"KuroCat/") + APP_VERSION;
    HINTERNET hSession = openWinHttpSession(ua);
    if (hSession) {
        WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 8000);
        // Release notes are display-only text from the mirror's download-manifest.json (they never decide what
        // gets installed), so they are shown whichever source supplied the version below.
        std::string mirrorBody;
        HINTERNET hMirror = WinHttpConnect(hSession, utf8ToWide(kuro_update::MIRROR_HOST).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (hMirror) {
            mirrorBody = fetchHttpsPath(hMirror, utf8ToWide(kuro_update::MIRROR_MANIFEST_PATH));
            res->notesZh = utf8ToWide(extractFirstJsonStringField(mirrorBody, { "changelog_zh", "notes_zh" }));
            res->notesEn = utf8ToWide(extractFirstJsonStringField(mirrorBody, { "changelog_en", "notes_en" }));
            res->notes = utf8ToWide(extractFirstJsonStringField(mirrorBody, { "changelog", "notes", "release_notes", "body" }));
        }
        // 1) GitHub Releases API: version + the SHA-256 digest GitHub computed for our asset.
        kuro_update::ReleaseAsset rel;
        if (HINTERNET hConnect = WinHttpConnect(hSession, utf8ToWide(kuro_update::GITHUB_API_HOST).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)) {
            std::string body = fetchHttpsPath(hConnect, utf8ToWide(kuro_update::GITHUB_API_LATEST_PATH), true);
            rel = kuro_update::parseGitHubRelease(body, UPDATE_ASSET_NAME);
            WinHttpCloseHandle(hConnect);
        }
        // 1b) Rate-limit-proof authoritative fallback when api.github.com fails (403/429/5xx) or
        //     lacks a verifiable digest: resolve latest tag via github.com 302 Location, then
        //     verify via the official SHA256SUMS.txt uploaded to the GitHub Release.
        std::string webTag;
        if (!rel.verifiable) {
            if (HINTERNET hGitHub = WinHttpConnect(hSession, utf8ToWide(kuro_update::GITHUB_HOST).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)) {
                std::string loc = fetchHttpsRedirectLocation(hGitHub, utf8ToWide(kuro_update::GITHUB_RELEASES_LATEST_PATH));
                webTag = kuro_update::parseReleaseTagFromLocation(loc);
                if (!webTag.empty()) {
                    std::string sumsPath = std::string("/") + kuro_update::GITHUB_OWNER_REPO +
                        "/releases/download/" + webTag + "/" + kuro_update::SHA256SUMS_FILENAME;
                    std::string sumsBody = fetchHttpsPath(hGitHub, utf8ToWide(sumsPath), false, UPDATE_MAX_SHA256SUMS_BYTES);
                    kuro_update::ReleaseAsset webRel = kuro_update::buildReleaseAssetFromSha256Sums(webTag, sumsBody, UPDATE_ASSET_NAME);
                    if (webRel.verifiable) {
                        rel = webRel;
                    }
                }
                WinHttpCloseHandle(hGitHub);
            }
        }
        if (rel.ok) {
            res->ok = true;
            res->latestTag = utf8ToWide(rel.tag);
            res->releaseUrl = utf8ToWide(rel.pageUrl);
            // Notes in the mirror's download-manifest.json may describe a different release than GitHub's latest.
            if (kuro_update::extractMirrorTag(mirrorBody) != rel.tag) {
                res->notesZh.clear();
                res->notesEn.clear();
                res->notes.clear();
            }
            res->hasUpdate = isSemVerNewer(res->latestTag, APP_VERSION);
            if (rel.verifiable) {
                res->sha256 = rel.sha256;
                res->githubPath = rel.githubPath;
                res->mirrorPath = rel.mirrorPath;
            }
        }
        // 2) GitHub API & SHA256SUMS.txt unavailable: the mirror may still tell us a newer
        //    version exists, but without an official GitHub digest we only offer the download page.
        if (!res->ok && hMirror) {
            std::string tag = kuro_update::extractMirrorTag(mirrorBody);
            if (tag.empty()) {
                tag = extractVersionFromHtml(fetchHttpsPath(hMirror, L"/download/"));
                res->notesZh.clear();
                res->notesEn.clear();
                res->notes.clear();
            }
            if (kuro_update::isSafeVersionTag(tag)) {
                res->ok = true;
                res->latestTag = utf8ToWide(tag);
                res->releaseUrl = UPDATE_MIRROR_PAGE_URL;
                res->hasUpdate = isSemVerNewer(res->latestTag, APP_VERSION);
            }
        }
        if (!res->ok && !webTag.empty()) {
            res->notesZh.clear();
            res->notesEn.clear();
            res->notes.clear();
            res->ok = true;
            res->latestTag = utf8ToWide(webTag);
            res->releaseUrl = utf8ToWide(std::string("https://") + kuro_update::GITHUB_HOST + "/" +
                kuro_update::GITHUB_OWNER_REPO + "/releases/tag/" + webTag);
            res->hasUpdate = isSemVerNewer(res->latestTag, APP_VERSION);
        }
        if (hMirror) WinHttpCloseHandle(hMirror);
        WinHttpCloseHandle(hSession);
    }

    if (!PostMessageW(notifyHwnd, WM_UPDATE_CHECK_DONE, 0, reinterpret_cast<LPARAM>(res))) {
        delete res;
    }
    return 0;
}

bool startAsyncUpdateCheck(HWND notifyHwnd, bool manual, int delayMs = 0) {
    auto* params = new UpdateCheckThreadParams{ notifyHwnd, manual, delayMs };
    HANDLE hThread = CreateThread(nullptr, 0, updateCheckThreadProc, params, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
        return true;
    }
    delete params;
    return false;
}

bool launchProcessArgs(const std::wstring& exePath, const std::wstring& args) {
    std::wstring cmdLine = L"\"" + exePath + L"\"";
    if (!args.empty()) {
        cmdLine += L" ";
        cmdLine += args;
    }
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(
        exePath.c_str(),
        cmdBuf.data(),
        nullptr, nullptr, FALSE,
        0, nullptr, nullptr,
        &si, &pi
    );
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    return false;
}

struct UpdateDownloadThreadParams {
    HWND notifyHwnd;
    std::string expectedSha256;
    std::string githubPath;
    std::string mirrorPath;
};

DWORD WINAPI updateDownloadThreadProc(LPVOID param) {
    auto* p = static_cast<UpdateDownloadThreadParams*>(param);
    HWND notifyHwnd = p->notifyHwnd;
    const std::string expectedSha = p->expectedSha256;
    const std::pair<const char*, std::string> sources[] = {
        { kuro_update::MIRROR_HOST, p->mirrorPath },
        { kuro_update::GITHUB_HOST, p->githubPath },
    };
    delete p;
    auto* res = new UpdateDownloadResult();
    std::string exeBytes;

    std::wstring ua = std::wstring(L"KuroCat/") + APP_VERSION;
    HINTERNET hSession = openWinHttpSession(ua);
    if (hSession) {
        WinHttpSetTimeouts(hSession, 10000, 10000, 30000, 60000);
        // Try the kurocat.cc mirror first, then fall back to GitHub; accept whichever download matches GitHub's SHA-256.
        for (const auto& src : sources) {
            if (src.second.empty()) continue;
            HINTERNET hConnect = WinHttpConnect(hSession, utf8ToWide(src.first).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (!hConnect) continue;
            std::string bytes = fetchHttpsPath(hConnect, utf8ToWide(src.second));
            WinHttpCloseHandle(hConnect);
            if (!bytes.empty() && kuro_update::digestsMatch(kuro_update::sha256Hex(bytes), expectedSha)) {
                exeBytes.swap(bytes);
                break;
            }
            if (!bytes.empty()) {
                OutputDebugStringW((L"[KuroCat] Update from " + utf8ToWide(src.first) + L" rejected: SHA-256 mismatch\n").c_str());
            }
        }
        WinHttpCloseHandle(hSession);
    }

    // exeBytes is non-empty only when it matched the GitHub digest.
    if (exeBytes.size() > 50000 && exeBytes[0] == 'M' && exeBytes[1] == 'Z') {
        wchar_t curExe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, curExe, MAX_PATH);
        wchar_t tempDir[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tempDir);

        std::wstring curExeStr(curExe);
        std::wstring newExePath = (curExeStr.size() > 4 && _wcsicmp(curExeStr.c_str() + curExeStr.size() - 4, L".exe") == 0)
            ? curExeStr.substr(0, curExeStr.size() - 4) + L".update.exe"
            : curExeStr + L".update.exe";
        HANDLE hNew = CreateFileW(newExePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hNew == INVALID_HANDLE_VALUE) {
            newExePath = std::wstring(tempDir) + L"KuroCat_update.exe";
            hNew = CreateFileW(newExePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        }
        if (hNew != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            BOOL okWrite = WriteFile(hNew, exeBytes.data(), (DWORD)exeBytes.size(), &written, nullptr);
            CloseHandle(hNew);
            if (okWrite && written == (DWORD)exeBytes.size()) {
                res->ok = true;
                res->newExePath = newExePath;
                res->targetExePath = curExeStr;
            }
        }
    }

    if (!PostMessageW(notifyHwnd, WM_UPDATE_DOWNLOAD_DONE, 0, reinterpret_cast<LPARAM>(res))) {
        delete res;
    }
    return 0;
}

void startInAppUpdate(AppState& app) {
    if (app.isUpdating || !app.menuOwnerHwnd) return;
    if (!kuro_update::isLowerHex64(app.availableUpdateSha256) || app.availableUpdateGithubPath.empty()) {
        // No GitHub-published checksum for this release: never install unverified bytes.
        std::wstring url = !app.availableUpdateUrl.empty() ? app.availableUpdateUrl : UPDATE_PAGE_URL;
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    app.isUpdating = true;
    auto* params = new UpdateDownloadThreadParams{
        app.menuOwnerHwnd, app.availableUpdateSha256, app.availableUpdateGithubPath, app.availableUpdateMirrorPath };
    HANDLE hThread = CreateThread(nullptr, 0, updateDownloadThreadProc, params, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete params;
        app.isUpdating = false;
    }
}

void fillTrayTipText(const AppState& app, wchar_t* buf, size_t cap) {
    const wchar_t* tip = nullptr;
    if (app.settings.language == UI_LANG_EN) {
        tip = app.isVisible
            ? L"KuroCat Desktop Pet (Click to open menu)"
            : L"KuroCat (Hidden - Click tray icon to show)";
    } else if (app.settings.language == UI_LANG_RU) {
        tip = app.isVisible
            ? L"KuroCat — питомец-котик (нажмите, чтобы открыть меню)"
            : L"KuroCat (скрыт — нажмите на значок в трее)";
    } else {
        tip = app.isVisible
            ? L"KuroCat \u9ED1\u732B\u952E\u76D8\u684C\u5BA0 (\u53F3\u952E/\u5DE6\u952E\u6253\u5F00\u83DC\u5355)"
            : L"KuroCat \u9ED1\u732B\u684C\u5BA0 (\u5DF2\u9690\u85CF \u00B7 \u70B9\u51FB\u6258\u76D8\u56FE\u6807\u6062\u590D\u663E\u793A)";
    }
    wcsncpy_s(buf, cap, tip, _TRUNCATE);
}

void registerTrayIcon(AppState& app) {
    if (!app.trayIcon) app.trayIcon = createCatTrayIcon();
    app.nid = {};
    app.nid.cbSize = sizeof(app.nid);
    app.nid.hWnd = app.menuOwnerHwnd ? app.menuOwnerHwnd : app.hwnd;
    app.nid.uID = 1;
    app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    app.nid.uCallbackMessage = WM_TRAYICON;
    app.nid.hIcon = app.trayIcon;
    fillTrayTipText(app, app.nid.szTip, sizeof(app.nid.szTip) / sizeof(app.nid.szTip[0]));
    if (!Shell_NotifyIconW(NIM_ADD, &app.nid)) {
        Shell_NotifyIconW(NIM_MODIFY, &app.nid);
    }
}

void updateTrayTip(AppState& app) {
    if (!app.nid.hWnd || !IsWindow(app.nid.hWnd)) return;
    NOTIFYICONDATAW tipNid = app.nid;
    tipNid.uFlags = NIF_TIP;
    fillTrayTipText(app, tipNid.szTip, sizeof(tipNid.szTip) / sizeof(tipNid.szTip[0]));
    if (!Shell_NotifyIconW(NIM_MODIFY, &tipNid)) {
        registerTrayIcon(app);
    } else {
        wcscpy_s(app.nid.szTip, tipNid.szTip);
    }
}

void ensureTrayIcon(AppState& app) {
    if (!app.nid.hWnd || !IsWindow(app.nid.hWnd)) {
        registerTrayIcon(app);
        return;
    }
    NOTIFYICONDATAW mod = app.nid;
    mod.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    fillTrayTipText(app, mod.szTip, sizeof(mod.szTip) / sizeof(mod.szTip[0]));
    if (!Shell_NotifyIconW(NIM_MODIFY, &mod)) {
        registerTrayIcon(app);
    } else {
        wcscpy_s(app.nid.szTip, mod.szTip);
    }
}

// The cat's head as an icon of the given size. It is drawn in a 32 x 32 frame and scaled, so that every
// size a window asks for (the title bar's small icon varies with the display scale) stays sharp.
HICON createCatIcon(int size) {
    using namespace Gdiplus;
    Bitmap bmp(size, size, PixelFormat32bppPARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.Clear(Color(0, 0, 0, 0));
    g.ScaleTransform(size / 32.0f, size / 32.0f);

    SolidBrush black(Color(255, 22, 22, 26));
    PointF lEar[3] = { {4, 15}, {6, 3}, {14, 11} };
    PointF rEar[3] = { {28, 15}, {26, 3}, {18, 11} };
    g.FillPolygon(&black, lEar, 3);
    g.FillPolygon(&black, rEar, 3);
    g.FillEllipse(&black, 4.0f, 8.0f, 24.0f, 21.0f);

    SolidBrush lime(Color(255, 201, 242, 64));
    g.FillEllipse(&lime, 8.5f, 14.5f, 6.0f, 5.2f);
    g.FillEllipse(&lime, 17.5f, 14.5f, 6.0f, 5.2f);
    g.FillEllipse(&black, 10.7f, 15.2f, 1.8f, 3.8f);
    g.FillEllipse(&black, 19.7f, 15.2f, 1.8f, 3.8f);

    HICON hIcon = nullptr;
    bmp.GetHICON(&hIcon);
    return hIcon;
}

HICON createCatTrayIcon() {
    return createCatIcon(32);
}

void computeDefaultOrigin(int w, int h, int& outX, int& outY) {
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    outX = work.right - w - 24;
    outY = work.bottom - h - 12;
}

// Canvas geometry is always the client area, expressed in screen pixels.
RECT catCanvasRect(HWND hwnd) {
    RECT rect = {};
    GetClientRect(hwnd, &rect);
    POINT origin = {0, 0};
    ClientToScreen(hwnd, &origin);
    OffsetRect(&rect, origin.x, origin.y);
    return rect;
}

DWORD catWindowStyle(int mode) {
    // Fixed native frame: the built-in scale controls keep the canvas aspect ratio.
    return mode == 2 ? (WS_OVERLAPPEDWINDOW & ~(WS_MAXIMIZEBOX | WS_THICKFRAME)) : WS_POPUP;
}

DWORD catWindowExStyle(const AppState& app) {
    DWORD ex = app.settings.obsCaptureMode == 2 ? WS_EX_APPWINDOW
        : WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT
          | (app.settings.obsCaptureMode == 0 ? WS_EX_TOOLWINDOW : 0);
    return ex | (app.settings.alwaysOnTop ? WS_EX_TOPMOST : 0);
}

RECT catOuterRect(HWND hwnd, int mode, DWORD ex, int w, int h, UINT dpiOverride = 0) {
    RECT rect = {0, 0, w, h};
    if (mode == 2) {
        using GetDpiFn = UINT (WINAPI*)(HWND);
        using AdjustFn = BOOL (WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        HMODULE user = GetModuleHandleW(L"user32.dll");
        auto getDpi = reinterpret_cast<GetDpiFn>(GetProcAddress(user, "GetDpiForWindow"));
        auto adjust = reinterpret_cast<AdjustFn>(GetProcAddress(user, "AdjustWindowRectExForDpi"));
        UINT dpi = dpiOverride ? dpiOverride : (hwnd && getDpi ? getDpi(hwnd) : 96);
        if (!adjust || !adjust(&rect, catWindowStyle(mode), FALSE, ex, dpi))
            AdjustWindowRectEx(&rect, catWindowStyle(mode), FALSE, ex);
    }
    return rect;
}

void setCatClientBounds(AppState& app, int x, int y, int w, int h, HWND after, UINT flags, UINT dpiOverride = 0) {
    RECT outer = catOuterRect(app.hwnd, app.settings.obsCaptureMode,
        static_cast<DWORD>(GetWindowLongPtrW(app.hwnd, GWL_EXSTYLE)), w, h, dpiOverride);
    SetWindowPos(app.hwnd, after, x + outer.left, y + outer.top,
        outer.right - outer.left, outer.bottom - outer.top, flags);
}

void flushPendingDragMove(AppState& app) {
    if (!app.pendingDragMove || !app.hwnd) return;
    int nx = app.pendingDragX;
    int ny = app.pendingDragY;
    app.pendingDragMove = false;
    setCatClientBounds(app, nx, ny, 0, 0, nullptr, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void setHighResTimer(AppState& app, bool enable) {
    if (app.highResTimerActive == enable) return;
    if (enable) {
        if (timeBeginPeriod(1) == TIMERR_NOERROR) app.highResTimerActive = true;
    } else {
        timeEndPeriod(1);
        app.highResTimerActive = false;
    }
}

double monitorRefreshHz(HWND hwnd) {
    HMONITOR hm = hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    if (hm) {
        MONITORINFOEXW mi = {};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            DEVMODEW dm = {};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) &&
                dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 360) {
                return (double)dm.dmDisplayFrequency;
            }
        }
    }
    return 60.0;
}

double activeDragFrameInterval(AppState& app, double now) {
    if (now - app.dragRefreshCheckTime >= 0.25) {
        app.dragRefreshCheckTime = now;
        app.dragRefreshHz = monitorRefreshHz(app.hwnd);
    }
    double hz = std::clamp(app.dragRefreshHz, 60.0, 240.0);
    int divisor = 1;
    // Choose the fastest integer divisor of the active monitor's refresh rate that fits
    // the measured GDI+ draw time, eliminating beat-frequency judder (e.g. 60 Hz on 75/165 Hz).
    while (hz / (double)(divisor + 1) >= 50.0 && (app.dragDrawSec * 1.25) > ((double)divisor / hz)) {
        ++divisor;
    }
    return (double)divisor / hz;
}

/// Wakes an idle/sleeping frame loop promptly on input without breaking the active frame cap
/// (preventing 125-8000 Hz mouse WM_INPUT floods from starving the UI thread during dragging).
void wakeFrameLoop(AppState& app) {
    double now = nowSeconds();
    double minInterval = (app.isDragging && app.settings.obsCaptureMode != 2)
        ? activeDragFrameInterval(app, now)
        : FRAME_INTERVAL;
    double earliest = (app.lastRenderTime > 0.0) ? std::max(now, app.lastRenderTime + minInterval) : now;
    app.nextFrameTime = std::min(app.nextFrameTime, earliest);
}

/// Collects all connected display monitor rects in physical screen pixels.
std::vector<obsgaze::Rect> collectMonitorRects() {
    std::vector<obsgaze::Rect> monitors;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT monRect, LPARAM lParam) -> BOOL {
        auto* list = reinterpret_cast<std::vector<obsgaze::Rect>*>(lParam);
        list->push_back({ (int)monRect->left, (int)monRect->top, (int)monRect->right, (int)monRect->bottom });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}

/// True when `r` overlaps at least one connected monitor by `minOverlap` pixels on both axes.
/// Handles arbitrary multi-monitor arrangements (negative coordinates, mixed sizes, L-shaped layouts).
bool isRectVisibleOnAnyMonitor(const RECT& r, int minOverlap = 40) {
    const auto monitors = collectMonitorRects();
    if (monitors.empty()) {
        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        return !(r.right < vx + minOverlap || r.left > vx + vw - minOverlap ||
                 r.bottom < vy + minOverlap || r.top > vy + vh - minOverlap);
    }
    return obsgaze::rectVisibleOnAnyMonitor({ (int)r.left, (int)r.top, (int)r.right, (int)r.bottom }, monitors, minOverlap);
}

/// Resolves the logical desktop canvas rectangle (in physical screen pixels) for `w x h`.
/// Used identically by window placement and OBS Hide-Desktop gaze calculation so visible and hidden
/// modes never disagree on the cat's anchor position.
RECT resolveLogicalDesktopRect(const AppState& app, int w, int h) {
    int defX = 0, defY = 0;
    computeDefaultOrigin(w, h, defX, defY);
    const auto monitors = collectMonitorRects();
    obsgaze::Rect resolved = obsgaze::resolveLogicalDesktopRect(
        app.settings.posX, app.settings.posY, w, h, monitors,
        { defX, defY, defX + w, defY + h }, 40);
    if (monitors.empty()) {
        RECT cand = { resolved.left, resolved.top, resolved.right, resolved.bottom };
        if (!isRectVisibleOnAnyMonitor(cand, 40)) {
            resolved = { defX, defY, defX + w, defY + h };
        }
    }
    return RECT{ resolved.left, resolved.top, resolved.right, resolved.bottom };
}

void setClickThrough(HWND hwnd, bool transparent);

void applyWindowScaleAndPosition(AppState& app, bool anchorBottomCenter, bool persist = true) {
    int newW = (int)std::round(CatPhysics::CanvasWidth * app.settings.scale);
    int newH = (int)std::round(CatPhysics::CanvasHeight * app.settings.scale);
    const bool obsHidden = (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop);

    int x = app.settings.posX;
    int y = app.settings.posY;
    if (anchorBottomCenter && app.hwnd) {
        RECT r = catCanvasRect(app.hwnd);
        if (obsHidden || app.obsParkedOffscreen) {
            int oldW = std::max(1, (int)(r.right - r.left));
            int oldH = std::max(1, (int)(r.bottom - r.top));
            r = resolveLogicalDesktopRect(app, oldW, oldH);
        }
        obsgaze::Rect anchored = obsgaze::anchorBottomCenterRect(
            { (int)r.left, (int)r.top, (int)r.right, (int)r.bottom }, newW, newH);
        x = anchored.left;
        y = anchored.top;
    } else if (x == -99999 || y == -99999) {
        computeDefaultOrigin(newW, newH, x, y);
    }

    // Clamp onto an actual connected display so saved off-monitor coords never get lost
    RECT targetRect = { x, y, x + newW, y + newH };
    if (!isRectVisibleOnAnyMonitor(targetRect, 40)) {
        computeDefaultOrigin(newW, newH, x, y);
    }

    // One-time rescue for users upgrading from v1.7.2 whose cat was parked past a screen edge.
    bool rescuedFrom172Edge = false;
    if (app.settings.lastSeenChangelogVersion == "1.7.2") {
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        HMONITOR mon = MonitorFromPoint(POINT{ x + newW / 2, y + newH / 2 }, MONITOR_DEFAULTTONEAREST);
        if (mon && GetMonitorInfoW(mon, &mi)) {
            int cx = std::clamp(x, (int)mi.rcWork.left, std::max((int)mi.rcWork.left, (int)mi.rcWork.right - newW));
            int cy = std::clamp(y, (int)mi.rcWork.top, std::max((int)mi.rcWork.top, (int)mi.rcWork.bottom - newH));
            if (cx != x || cy != y) {
                x = cx;
                y = cy;
                rescuedFrom172Edge = true;
            }
        }
    }

    if (obsHidden) {
        int offX = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1;
        int offY = GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1;
        app.applyingBounds = true;
        setCatClientBounds(app, offX, offY, newW, newH, HWND_BOTTOM, SWP_NOACTIVATE);
        app.applyingBounds = false;
        setClickThrough(app.hwnd, true);
        app.obsParkedOffscreen = true;
    } else {
        bool updateBlockingTopmost = (app.updateWnd && IsWindow(app.updateWnd) && IsWindowVisible(app.updateWnd) && !IsIconic(app.updateWnd));
        bool wantTopmost = app.settings.alwaysOnTop
            && !(app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop)
            && !updateBlockingTopmost;
        HWND insertAfter = wantTopmost ? HWND_TOPMOST : (updateBlockingTopmost ? app.updateWnd : HWND_NOTOPMOST);
        if (updateBlockingTopmost && (GetWindowLongPtrW(app.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
            SetWindowPos(app.hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
        app.applyingBounds = true;
        setCatClientBounds(app, x, y, newW, newH, insertAfter, SWP_NOACTIVATE);
        app.applyingBounds = false;
        app.obsParkedOffscreen = false;
    }
    app.forceRedraw = true;
    if (persist || rescuedFrom172Edge) {
        app.settings.posX = x;
        app.settings.posY = y;
        app.settings.saveToRegistry();
    }
}

bool shouldCatBeTopmost(const AppState& app) {
    if (!app.settings.alwaysOnTop) return false;
    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) return false;
    if (app.updateWnd && IsWindow(app.updateWnd) && IsWindowVisible(app.updateWnd) && !IsIconic(app.updateWnd)) return false;
    return true;
}

/// Puts the cat back on top of other topmost windows (borderless/fullscreen games that make
/// themselves topmost after launching used to bury the cat, which looked like it "vanished").
void assertTopmost(AppState& app) {
    if (!app.hwnd || !app.isVisible || app.hiddenByFullscreen) return;
    if (!shouldCatBeTopmost(app)) return;
    SetWindowPos(app.hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
}

void setPetVisible(AppState& app, bool visible, bool showHintBalloon = false) {
    app.isVisible = visible;
    if (!visible) app.keySound.silencePurr();
    app.hiddenByFullscreen = false;
    if (app.hwnd && IsWindow(app.hwnd)) {
        ShowWindow(app.hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (visible) {
            double now = nowSeconds();
            app.lastTickTime = now;
            app.lastRenderTime = now;
            app.nextFrameTime = now;
            app.forceRedraw = true;
            assertTopmost(app);
        }
    }
    ensureTrayIcon(app);
    if (!visible && showHintBalloon) {
        const int lang = app.settings.language;
        showTrayBalloon(app,
            pickLang(lang, L"KuroCat \u5DF2\u9690\u85CF\u5230\u7CFB\u7EDF\u6258\u76D8", L"KuroCat is hidden in the system tray", L"KuroCat скрыт в системном трее"),
            pickLang(lang, L"\u70B9\u51FB\u53F3\u4E0B\u89D2\u6258\u76D8\uFF08\u6216 ^ \u6298\u53E0\u533A\u57DF\uFF09\u4E2D\u7684\u5C0F\u732B\u56FE\u6807\u5373\u53EF\u91CD\u65B0\u663E\u793A\u684C\u5BA0\u3002",
                L"Click the KuroCat tray icon (check ^ hidden icons) to show the pet again.", L"Нажмите на значок KuroCat в трее (загляните в скрытые значки ^), чтобы снова показать питомца."));
    }
}

void demoteTopmostForUpdateDialog(AppState& app) {
    if (app.hwnd && IsWindow(app.hwnd) && (GetWindowLongPtrW(app.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
        SetWindowPos(app.hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

void restoreTopmostAfterUpdateDialog(AppState& app) {
    if (app.hwnd && IsWindow(app.hwnd) && app.isVisible && !app.hiddenByFullscreen && shouldCatBeTopmost(app)) {
        assertTopmost(app);
    }
}

/// Full self-repair after Win+L unlock, sleep/resume, display-mode changes (games switching
/// resolution) or a rendering stall: clears stuck keys, re-registers Raw Input, rebuilds the
/// layered-window buffer, restarts the frame timer and re-places the window on a visible monitor
/// WITHOUT overwriting the user's saved position.
void applyOBSMode(AppState& app);
void refreshSettingsWindow(AppState& app);

bool isDragButtonPhysicallyDown(int dragMouseButton) {
    if (dragMouseButton != 1 && dragMouseButton != 2) return false;
    // GetAsyncKeyState queries physical mouse buttons; remap logical button when swapped.
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const int vk = (dragMouseButton == 2)
        ? (swapped ? VK_LBUTTON : VK_RBUTTON)
        : (swapped ? VK_RBUTTON : VK_LBUTTON);
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool canKeepDragCapture(const AppState& app, HWND hwnd) {
    if (!app.isDragging || hwnd != app.hwnd) return false;
    if (app.isRecreatingHwnd || app.inContextMenu || !app.isVisible || app.hiddenByFullscreen) return false;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return false;
    if (!isDragButtonPhysicallyDown(app.dragMouseButton)) return false;
    const HWND fg = GetForegroundWindow();
    if (app.settings.obsCaptureMode == 2) {
        if (fg != hwnd) return false;
    } else if (fg != app.dragStartForeground) {
        return false;
    }
    return true;
}

void applyDragCursorPosition(AppState& app, HWND hwnd) {
    POINT cur = {};
    if (!GetCursorPos(&cur)) return;
    int nx = app.dragStartWinOrigin.x + (cur.x - app.dragStartCursor.x);
    int ny = app.dragStartWinOrigin.y + (cur.y - app.dragStartCursor.y);
    if (nx != app.dragLastWinOrigin.x || ny != app.dragLastWinOrigin.y) {
        float stepDx = (float)(nx - app.dragLastWinOrigin.x);
        float stepDy = (float)(ny - app.dragLastWinOrigin.y);
        app.dragLastWinOrigin = { nx, ny };
        float rad = -app.settings.rotationDeg * (3.14159265f / 180.0f);
        float c = std::cos(rad), s = std::sin(rad);
        float localDx = stepDx * c - stepDy * s;
        float localDy = stepDx * s + stepDy * c;
        app.physics.setDragging(app.settings.enableDragAnimation, app.settings.flipHorizontal ? -localDx : localDx, localDy);
        if (app.settings.obsCaptureMode == 2) {
            setCatClientBounds(app, nx, ny, 0, 0, nullptr, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            app.pendingDragMove = true;
            app.pendingDragX = nx;
            app.pendingDragY = ny;
            wakeFrameLoop(app);
        }
    }
}

void finishCatPointerInteraction(AppState& app, HWND hwnd, bool persistPosition, bool releaseCaptureIfHeld) {
    const bool wasDragging = app.isDragging;
    const bool wasResizing = app.activeResizeCorner >= 0;
    const bool wasRotating = app.isRotating;
    const bool didRotateMove = app.rotateMoved;

    if (wasDragging) {
        flushPendingDragMove(app);
    } else {
        app.pendingDragMove = false;
    }
    app.isDragging = false;
    app.dragMouseButton = 0;
    app.pendingDragRecapture = false;
    app.dragStartForeground = nullptr;
    app.dragRecaptureAttempts = 0;
    app.dragRecaptureWindowStart = 0.0;
    app.rButtonDown = false;
    app.activeResizeCorner = -1;
    app.isRotating = false;
    app.rotateMoved = false;
    if (wasDragging) {
        app.physics.setDragging(false);
    }
    if (releaseCaptureIfHeld && hwnd && GetCapture() == hwnd) {
        ReleaseCapture();
    }
    if (persistPosition && hwnd && IsWindow(hwnd) && !IsIconic(hwnd) && !app.obsParkedOffscreen) {
        if (wasDragging || wasResizing) {
            RECT wr = catCanvasRect(hwnd);
            app.settings.posX = wr.left;
            app.settings.posY = wr.top;
            app.settings.saveToRegistry();
            refreshSettingsWindow(app);
        } else if (wasRotating && didRotateMove) {
            app.settings.saveToRegistry();
            refreshSettingsWindow(app);
        }
    }
}

void recoverAfterSystemEvent(AppState& app) {
    if (!app.hwnd || app.isRecreatingHwnd) return;
    double now = nowSeconds();
    app.input.resetAllState();
    app.input.registerRawInput(app.hwnd);
    app.gamepadInput.start(app.hwnd);
    app.input.installKeyboardHook(app.hwnd, true);
    app.input.lastMouseMoveTime = now; // wake the cat up so it visibly greets the user again
    app.destroyBuffer();
    app.ulwFailures = 0;
    app.pendingDragMove = false;
    app.inNativeSizeMove = false;
    finishCatPointerInteraction(app, app.hwnd, false, true);
    app.lastTickTime = now;
    app.nextFrameTime = 0.0;
    app.lastRenderTime = now;
    KillTimer(app.hwnd, TIMER_RENDER);
    SetTimer(app.hwnd, TIMER_RENDER, 16, nullptr);
    if (app.isVisible && !app.hiddenByFullscreen) ShowWindow(app.hwnd, SW_SHOWNOACTIVATE);
    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) applyOBSMode(app);
    else applyWindowScaleAndPosition(app, false, false);
    app.forceRedraw = true;
    app.pendingTopmostTime = now + 1.5; // some games re-assert topmost shortly after a mode switch
}

/// Resolve the lowercase-ready UTF-8 executable basename for `pid` (e.g. "cloudmusic.exe").
/// Returns empty string if the process cannot be queried or has exited.
static std::string queryProcessExeBasenameUtf8(DWORD pid) {
    if (pid == 0) return {};
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t pathBuf[MAX_PATH * 2] = {};
    DWORD pathLen = static_cast<DWORD>(sizeof(pathBuf) / sizeof(pathBuf[0]));
    const BOOL ok = QueryFullProcessImageNameW(hProc, 0, pathBuf, &pathLen);
    CloseHandle(hProc);
    if (!ok || pathLen == 0) return {};
    std::wstring full(pathBuf, pathLen);
    const size_t sep = full.find_last_of(L"\\/");
    const std::wstring base = (sep == std::wstring::npos) ? full : full.substr(sep + 1);
    if (base.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, base.data(), static_cast<int>(base.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, base.data(), static_cast<int>(base.size()),
                        utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

/// Headphones signal: an audio session on an unmuted render endpoint has a non-zero peak AND
/// either (a) some app reports Playing to the system media controls (SMTC: music players,
/// browsers), or (b) the session belongs to a listed music player that may not use SMTC
/// (shared/music-players.json). SMTC is not matched to a specific session: while anything
/// reports Playing, any audible session counts. Always excludes KuroCat and system sounds.
static bool isMediaAudiblyPlaying() {
    const bool smtcPlaying = smtcState() == SmtcState::Playing;
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    bool tempComInit = false;
    if (hr == CO_E_NOTINITIALIZED) {
        HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (SUCCEEDED(initHr)) {
            tempComInit = true;
            hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
        }
    }
    if (FAILED(hr) || !enumerator) {
        if (tempComInit) CoUninitialize();
        return false;
    }

    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    enumerator->Release();
    if (FAILED(hr) || !collection) {
        if (tempComInit) CoUninitialize();
        return false;
    }

    const DWORD ownPid = GetCurrentProcessId();
    UINT devCount = 0;
    collection->GetCount(&devCount);
    bool found = false;

    for (UINT d = 0; d < devCount && !found; ++d) {
        IMMDevice* device = nullptr;
        if (FAILED(collection->Item(d, &device)) || !device) continue;

        // Skip muted or zero-volume output endpoints
        bool epMuted = false;
        float epVolume = 1.0f;
        IAudioEndpointVolume* epVol = nullptr;
        if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&epVol)) && epVol) {
            BOOL muted = FALSE;
            if (SUCCEEDED(epVol->GetMute(&muted)) && muted) epMuted = true;
            float vol = 1.0f;
            if (SUCCEEDED(epVol->GetMasterVolumeLevelScalar(&vol))) epVolume = vol;
            epVol->Release();
        }
        if (epMuted || epVolume <= 0.001f) {
            device->Release();
            continue;
        }

        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
            IAudioSessionEnumerator* sessionEnum = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&sessionEnum)) && sessionEnum) {
                int count = 0;
                sessionEnum->GetCount(&count);
                for (int i = 0; i < count && !found; ++i) {
                    IAudioSessionControl* ctrl = nullptr;
                    if (FAILED(sessionEnum->GetSession(i, &ctrl)) || !ctrl) continue;
                    AudioSessionState st = AudioSessionStateInactive;
                    if (SUCCEEDED(ctrl->GetState(&st)) && st == AudioSessionStateActive) {
                        bool isMusicSession = false;
                        IAudioSessionControl2* ctrl2 = nullptr;
                        if (SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctrl2)) && ctrl2) {
                            const bool isSys = (ctrl2->IsSystemSoundsSession() == S_OK);
                            DWORD pid = 0;
                            const HRESULT pidHr = ctrl2->GetProcessId(&pid);
                            if (!isSys && SUCCEEDED(pidHr) && pidHr != AUDCLNT_S_NO_SINGLE_PROCESS &&
                                pid != 0 && pid != ownPid) {
                                isMusicSession = smtcPlaying ||
                                                 kuro_music::isFallbackMusicExe(queryProcessExeBasenameUtf8(pid));
                            }
                            ctrl2->Release();
                        }
                        if (isMusicSession) {
                            bool sessionMuted = false;
                            float sessionVolume = 1.0f;
                            ISimpleAudioVolume* sVol = nullptr;
                            if (SUCCEEDED(ctrl->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sVol)) && sVol) {
                                BOOL sm = FALSE;
                                if (SUCCEEDED(sVol->GetMute(&sm)) && sm) sessionMuted = true;
                                float sv = 1.0f;
                                if (SUCCEEDED(sVol->GetMasterVolume(&sv))) sessionVolume = sv;
                                sVol->Release();
                            }
                            if (!sessionMuted && sessionVolume > 0.001f) {
                                float sessionPeak = 0.0f;
                                IAudioMeterInformation* sMeter = nullptr;
                                if (SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioMeterInformation), (void**)&sMeter)) && sMeter) {
                                    if (SUCCEEDED(sMeter->GetPeakValue(&sessionPeak)) && sessionPeak > 0.0001f) {
                                        found = true;
                                    }
                                    sMeter->Release();
                                }
                            }
                        }
                    }
                    ctrl->Release();
                }
                sessionEnum->Release();
            }
            mgr->Release();
        }
        device->Release();
    }
    collection->Release();
    if (tempComInit) CoUninitialize();
    return found;
}

/// Twice per second: watchdog, fullscreen auto-hide, topmost re-assert, and UIPI detection.
void housekeeping(AppState& app) {
    double now = nowSeconds();
    if (now < app.nextHousekeepingTime) return;
    app.nextHousekeepingTime = now + 0.5;
    if (!app.hwnd) return;

    // Read background WASAPI polling result without blocking the UI thread
    bool prevMusic = app.physics.isMusicPlaying;
    app.audioPollingEnabled.store(app.settings.autoHeadphonesOnMusic, std::memory_order_relaxed);
    app.physics.isMusicPlaying = app.settings.autoHeadphonesOnMusic
        ? app.audioSustainedPlaying.load(std::memory_order_relaxed)
        : false;
    if (app.physics.isMusicPlaying != prevMusic) {
        app.forceRedraw = true;
        app.nextFrameTime = std::min(app.nextFrameTime, now);
    }

    bool fullscreenCoversSelf = false;
    bool fullscreenFg = isForegroundFullscreen(app.hwnd, &fullscreenCoversSelf);
    bool obsBg = (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop);

    // Fullscreen auto-hide (PPT slideshow, fullscreen video, games)
    if (app.isVisible && app.settings.autoHideFullscreen && app.settings.obsCaptureMode == 0) {
        if (fullscreenCoversSelf) {
            if (!app.hiddenByFullscreen) {
                app.hiddenByFullscreen = true;
                app.keySound.silencePurr();
                ShowWindow(app.hwnd, SW_HIDE);
            }
        } else if (app.hiddenByFullscreen) {
            app.hiddenByFullscreen = false;
            ShowWindow(app.hwnd, SW_SHOWNOACTIVATE);
            app.lastTickTime = now;
            app.lastRenderTime = now;
            assertTopmost(app);
        }
    } else if (app.hiddenByFullscreen) {
        app.hiddenByFullscreen = false;
        if (app.isVisible) {
            ShowWindow(app.hwnd, SW_SHOWNOACTIVATE);
            app.lastTickTime = now;
            app.lastRenderTime = now;
            assertTopmost(app);
        }
    }

    const bool effectivelyVisible = app.isVisible && !app.hiddenByFullscreen && !IsIconic(app.hwnd);

    // Rendering stalled for >2s while visible (e.g. the layered window lost its surface): self-heal.
    if (effectivelyVisible && app.lastRenderTime > 0.0 && now - app.lastRenderTime > 2.0) {
        recoverAfterSystemEvent(app);
        return;
    }
    if (effectivelyVisible && !IsWindowVisible(app.hwnd)) ShowWindow(app.hwnd, SW_SHOWNOACTIVATE);

    if (effectivelyVisible && !obsBg && app.settings.alwaysOnTop) {
        if (app.pendingTopmostTime > 0.0 && now >= app.pendingTopmostTime) {
            app.pendingTopmostTime = 0.0;
            assertTopmost(app);
        } else if (fullscreenCoversSelf || hasVisibleWindowAbove(app.hwnd)) {
            assertTopmost(app);
        }
    }

    app.input.recoverKeyboardDelivery(app.hwnd, now, fullscreenFg);

    // Detect admin-level apps (WPS Office/PPT, games, admin terminals) whose keystrokes Windows withholds (UIPI).
    app.foregroundBlocksKeys = false;
    if (!app.isElevated) {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (pid && pid != GetCurrentProcessId() && isProcessElevatedOrProtected(pid)) {
            app.foregroundBlocksKeys = true;
            app.lastBlockedForegroundTime = now;
            if (app.blockedForegroundSince <= 0.0) app.blockedForegroundSince = now;
            if (!app.warnedElevatedForeground && (fullscreenFg || (now - app.blockedForegroundSince >= 1.0))) {
                app.warnedElevatedForeground = true;
                showTrayBalloon(app,
                    pickLang(app.settings.language, L"KuroCat 听不到当前窗口的键盘", L"KuroCat can't hear the keyboard in this window", L"KuroCat не слышит клавиатуру в этом окне"),
                    pickLang(app.settings.language,
                        L"当前软件（如 WPS / 游戏）以管理员权限运行，Windows 会拦截它的键盘输入。右键小猫或托盘图标 →「以管理员身份重新启动」即可恢复。",
                        L"This app (e.g. WPS or a game) runs as administrator, so Windows blocks its keyboard input. Right-click the cat or the tray icon → \"Restart as Admin\" to fix it.",
                        L"Это приложение (например, WPS или игра) запущено от имени администратора, и Windows блокирует его ввод. Нажмите ПКМ по коту или значку в трее → «Перезапустить от имени администратора»."));
            }
        } else {
            app.blockedForegroundSince = 0.0;
        }
    }
}

void quitApp(AppState& app) {
    app.input.uninstallKeyboardHook();
    // Destroying the overlay runs the normal WM_DESTROY cleanup (tray icon, hotkey...) and quits.
    if (app.hwnd && IsWindow(app.hwnd)) DestroyWindow(app.hwnd);
    else PostQuitMessage(0);
}

void setClickThrough(HWND hwnd, bool transparent) {
    if (g_app && hwnd == g_app->hwnd && g_app->settings.obsCaptureMode == 2) transparent = false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    bool isTrans = (ex & WS_EX_TRANSPARENT) != 0;
    if (isTrans != transparent) {
        if (transparent) ex |= WS_EX_TRANSPARENT;
        else ex &= ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
    }
}

void tickAndRender(AppState& app);
void allowDropsWhenElevated(HWND hwnd);
void refreshSettingsWindow(AppState& app);

HWND createCatWindow(AppState& app, int x, int y) {
    if (app.settings.obsCaptureMode != 1) app.settings.obsHideDesktop = false;
    int w = (int)std::round(CatPhysics::CanvasWidth * app.settings.scale);
    int h = (int)std::round(CatPhysics::CanvasHeight * app.settings.scale);
    DWORD ex = catWindowExStyle(app);
    RECT outer = catOuterRect(nullptr, app.settings.obsCaptureMode, ex, w, h);
    return CreateWindowExW(ex, OVERLAY_CLASS, L"KuroCat", catWindowStyle(app.settings.obsCaptureMode),
        x + outer.left, y + outer.top, outer.right - outer.left, outer.bottom - outer.top,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void installCatDropSupport(AppState& app, HWND hwnd);
void revokeCatDropSupport(AppState& app, HWND hwnd);

bool recreateCatWindow(AppState& app) {
    HWND old = app.hwnd;
    const int oldMode = (GetWindowLongPtrW(old, GWL_STYLE) & WS_CAPTION) ? 2
        : ((GetWindowLongPtrW(old, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ? 0 : 1);
    RECT bounds = catCanvasRect(old);
    int x = bounds.left, y = bounds.top;
    // Hidden transparent capture geometry must never become the live window's position.
    if (app.settings.obsCaptureMode == 2) {
        x = app.settings.posX; y = app.settings.posY;
        if (x == -99999 || y == -99999)
            computeDefaultOrigin(app.bufW, app.bufH, x, y);
    }
    // Persist the actual client origin when leaving a native caption drag.
    if (oldMode == 2) {
        app.settings.posX = bounds.left;
        app.settings.posY = bounds.top;
    }
    app.isRecreatingHwnd = true;
    HWND replacement = createCatWindow(app, x, y);
    if (!replacement) {
        app.isRecreatingHwnd = false;
        app.settings.obsCaptureMode = oldMode;
        app.settings.saveToRegistry();
        return false; // Keep the old, still live HWND if allocation fails.
    }
    KillTimer(old, TIMER_RENDER);
    KillTimer(old, TIMER_CHANGELOG);
    if (app.sessionNotifyRegistered) WTSUnRegisterSessionNotification(old);
    app.sessionNotifyRegistered = false;
    app.input.resetAllState();
    app.isDragging = false;
    app.pendingDragMove = false;
    app.inNativeSizeMove = false;
    app.applyingBounds = false;
    app.dragMouseButton = 0;
    app.pendingDragRecapture = false;
    app.handlingDpiChange = false;
    app.dragStartForeground = nullptr;
    app.dragRecaptureAttempts = 0;
    app.dragRecaptureWindowStart = 0.0;
    app.dragLastWinOrigin = {};
    app.activeResizeCorner = -1;
    app.isRotating = app.rotateMoved = app.rButtonDown = false;
    if (GetCapture() == old) ReleaseCapture();
    app.pendingMenuAfterAlt = false;
    app.pendingMenuAltUpTime = 0;
    app.pendingMenuPt = {};
    app.resizeAnchorScreenPt = {};
    app.rButtonDownCursor = {};
    app.dragStartCursor = {};
    app.dragStartWinOrigin = {};
    app.inContextMenu = false;
    app.hasLastHover = false;
    app.physics.setDragging(false);
    app.hiddenByFullscreen = false;
    revokeCatDropSupport(app, old);
    DestroyWindow(old); // WM_DESTROY must not tear down process-wide resources.
    app.hwnd = replacement;
    app.isRecreatingHwnd = false;
    app.obsParkedOffscreen = false;
    installCatDropSupport(app, replacement);
    app.input.registerRawInput(replacement);
    app.gamepadInput.start(replacement);
    app.input.installKeyboardHook(replacement, true);
    app.sessionNotifyRegistered = WTSRegisterSessionNotification(replacement, NOTIFY_FOR_THIS_SESSION) != FALSE;
    applyWindowScaleAndPosition(app, false, false);
    app.destroyBuffer();
    app.forceRedraw = true;
    app.nextFrameTime = 0;
    app.lastTickTime = nowSeconds();
    const bool wasVisible = app.isVisible;
    app.isVisible = true;
    tickAndRender(app); // Populate the opaque DIB before exposing the fresh HWND.
    app.isVisible = wasVisible;
    if (app.isVisible)
        ShowWindow(replacement, app.settings.obsCaptureMode == 2 ? SW_SHOW : SW_SHOWNOACTIVATE);
    SetTimer(replacement, TIMER_RENDER, 16, nullptr);
    if (app.changelogPending) SetTimer(replacement, TIMER_CHANGELOG, 1200, nullptr);
    return true;
}

void applyOBSMode(AppState& app) {
    if (!app.hwnd || app.isRecreatingHwnd) return;
    bool isWindowMode = (GetWindowLongPtrW(app.hwnd, GWL_STYLE) & WS_CAPTION) != 0;
    if (isWindowMode != (app.settings.obsCaptureMode == 2)) {
        if (!recreateCatWindow(app)) return;
    } else if (app.settings.obsCaptureMode != 2) {
        LONG_PTR ex = GetWindowLongPtrW(app.hwnd, GWL_EXSTYLE);
        if (app.settings.obsCaptureMode == 0) ex |= WS_EX_TOOLWINDOW;
        else ex &= ~WS_EX_TOOLWINDOW;
        SetWindowLongPtrW(app.hwnd, GWL_EXSTYLE, ex);
        SetWindowPos(app.hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    if (app.settings.obsCaptureMode != 1) app.settings.obsHideDesktop = false;
    if (app.settings.obsCaptureMode > 0 && app.hiddenByFullscreen) {
        app.hiddenByFullscreen = false;
        if (app.isVisible) ShowWindow(app.hwnd, app.settings.obsCaptureMode == 2 ? SW_SHOW : SW_SHOWNOACTIVATE);
    }
    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) {
        app.settings.isEditMode = false;
        finishCatPointerInteraction(app, app.hwnd, true, true);
        if (!app.obsParkedOffscreen) {
            RECT cur = catCanvasRect(app.hwnd);
            if (isRectVisibleOnAnyMonitor(cur, 40)) {
                app.settings.posX = cur.left;
                app.settings.posY = cur.top;
            }
        }
        int offX = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1;
        int offY = GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1;
        app.applyingBounds = true;
        SetWindowPos(app.hwnd, HWND_BOTTOM, offX, offY, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        app.applyingBounds = false;
        setClickThrough(app.hwnd, true);
        app.obsParkedOffscreen = true;
    } else {
        app.obsParkedOffscreen = false;
        applyWindowScaleAndPosition(app, false);
    }
    app.forceRedraw = true;
    app.settings.saveToRegistry();
}

// MARK: - Skins (built-in coats + imported .kurocat files)

const SkinSpec& activeSkin(const AppState& app) {
    if (!app.settings.customSkin.empty())
        if (const SkinSpec* s = app.skins.find(app.settings.customSkin)) return *s;
    return builtInSkin(app.settings.coatTheme);
}

void syncSkinSwapNow(AppState& app) {
    double now = nowSeconds();
    if (app.physics.skinSwap.update(activeSkin(app), 0.0f, app.settings.skinSwapAnimation,
                                    static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris)) {
        app.physics.wakeForSkinSwap(now);
        app.lastTickTime = now;
    }
    app.forceRedraw = true;
    wakeFrameLoop(app);
}

const KeyboardSkinSpec& builtInKeyboardSkin(KeyboardTheme theme) {
    static const KeyboardSkinSpec themes[3] = {
        KeyboardSkinSpec::builtInTheme(0),
        KeyboardSkinSpec::builtInTheme(1),
        KeyboardSkinSpec::builtInTheme(2)
    };
    int i = std::clamp((int)theme, 0, 2);
    return themes[i];
}

const KeyboardSkinSpec& activeKeyboardSkin(const AppState& app) {
    if (!app.settings.customKeyboard.empty())
        if (const KeyboardSkinSpec* k = app.kbLibrary.find(app.settings.customKeyboard)) return *k;
    return builtInKeyboardSkin(app.settings.keyboardTheme);
}

void allowDropsWhenElevated(HWND hwnd) {
    // An elevated KuroCat would otherwise never see files dragged from the (non-elevated) Explorer.
    ChangeWindowMessageFilterEx(hwnd, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd, 0x0049 /* WM_COPYGLOBALDATA */, MSGFLT_ALLOW, nullptr);
}

void refreshSettingsWindow(AppState& app);

bool importKeyboardSkinFile(AppState& app, const std::wstring& path) {
    std::string id, error;
    size_t slash = path.find_last_of(L"\\/");
    std::wstring base = path.substr(slash == std::wstring::npos ? 0 : slash + 1);
    if (!app.kbLibrary.importFile(path, id, error)) {
        const std::wstring err = utf8ToWide(error);
        std::wstring msg = pickLang(app.settings.language, L"「" + base + L"」：" + err, L"\"" + base + L"\": " + err, L"«" + base + L"»: " + err);
        MessageBoxW(app.settingsWnd ? app.settingsWnd : app.menuOwnerHwnd, msg.c_str(),
                    pickLang(app.settings.language, L"无法导入这个键盘皮肤", L"Failed to Import Keyboard Skin", L"Не удалось импортировать скин клавиатуры"),
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
        return false;
    }
    app.settings.customKeyboard = id;
    app.settings.saveToRegistry();
    app.forceRedraw = true;
    refreshSettingsWindow(app);
    const KeyboardSkinSpec* kb = app.kbLibrary.find(id);
    const int lang = app.settings.language;
    const std::wstring kbName = kb ? utf8ToWide(kb->name) : std::wstring(pickLang(lang, L"新键盘", L"new keyboard", L"новая клавиатура"));
    std::wstring msg = pickLang(lang, L"✓ 已换上键盘皮肤「" + kbName + L"」", L"✓ Now using keyboard skin \"" + kbName + L"\"", L"✓ Установлен скин клавиатуры «" + kbName + L"»");
    if (kb && !kb->author.empty()) {
        const std::wstring author = utf8ToWide(kb->author);
        msg += pickLang(lang, L"（作者：" + author + L"）", L" (by " + author + L")", L" (автор: " + author + L")");
    }
    showTrayBalloon(app, pickLang(lang, L"KuroCat 键盘皮肤", L"KuroCat Keyboard Skin", L"Скин клавиатуры KuroCat"), msg.c_str());
    return true;
}

void syncPluginRuntimeAndSignals(AppState& app) {
    app.pluginRuntime.syncWithLibrary(app.plugins);
    if (app.pluginRuntime.needsCapsSignal()) {
        app.pluginRuntime.onCapsLock((GetKeyState(VK_CAPITAL) & 1) != 0);
    }
    if (app.pluginRuntime.needsAppFocusSignal()) {
        app.pluginAppFocusDirty = true;
        app.pluginPendingFgHwnd = GetForegroundWindow();
    } else {
        app.pluginAppFocusDirty = false;
        app.pluginPendingFgHwnd = nullptr;
    }
}

void importDroppedPaths(AppState& app, const std::vector<std::wstring>& files);

static std::vector<std::wstring> extractHdropPaths(HDROP drop) {
    std::vector<std::wstring> files;
    if (!drop) return files;
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    files.reserve(count);
    for (UINT i = 0; i < count && i < 64; ++i) {
        UINT len = DragQueryFileW(drop, i, nullptr, 0);
        std::wstring f(len + 1, L'\0');
        DragQueryFileW(drop, i, &f[0], len + 1);
        f.resize(len);
        if (!f.empty()) files.push_back(std::move(f));
    }
    return files;
}

class CatDropTarget final : public IDropTarget {
public:
    explicit CatDropTarget(AppState* app) : app_(app) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refCount_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&refCount_);
        if (r == 0) delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
        auto files = extractDataObjectFiles(pDataObj);
        auto st = kuro_drop::buildHoverStateWide(files);
        setHover(st);
        if (pdwEffect) *pdwEffect = st.hasSupportedAsset ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* pdwEffect) override {
        bool ok = app_ && app_->dropHoverState.hasSupportedAsset;
        if (pdwEffect) *pdwEffect = ok ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        setHover(kuro_drop::DropHoverState{});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
        auto files = extractDataObjectFiles(pDataObj);
        setHover(kuro_drop::DropHoverState{});
        if (pdwEffect) *pdwEffect = files.empty() ? DROPEFFECT_NONE : DROPEFFECT_COPY;
        if (app_ && !files.empty()) {
            importDroppedPaths(*app_, files);
        }
        return S_OK;
    }

private:
    LONG refCount_ = 1;
    AppState* app_ = nullptr;

    void setHover(const kuro_drop::DropHoverState& st) {
        if (!app_ || app_->dropHoverState == st) return;
        app_->dropHoverState = st;
        app_->forceRedraw = true;
    }

    static std::vector<std::wstring> extractDataObjectFiles(IDataObject* pDataObj) {
        std::vector<std::wstring> files;
        if (!pDataObj) return files;
        FORMATETC fmt = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stg = {};
        if (SUCCEEDED(pDataObj->GetData(&fmt, &stg))) {
            if (stg.tymed == TYMED_HGLOBAL && stg.hGlobal) {
                HDROP hdrop = static_cast<HDROP>(GlobalLock(stg.hGlobal));
                if (hdrop) {
                    files = extractHdropPaths(hdrop);
                    GlobalUnlock(stg.hGlobal);
                }
            }
            ReleaseStgMedium(&stg);
        }
        return files;
    }
};

void installCatDropSupport(AppState& app, HWND hwnd) {
    if (!hwnd) return;
    allowDropsWhenElevated(hwnd);
    DragAcceptFiles(hwnd, TRUE);
    // OLE IDropTarget provides live DragEnter/DragOver/DragLeave hover state for non-elevated runs.
    // Elevated runs intentionally stay on WM_DROPFILES + ChangeWindowMessageFilterEx so UIPI drops work.
    if (!app.isElevated && app.oleInitialized) {
        if (!app.catDropTarget) {
            app.catDropTarget = new CatDropTarget(&app);
        }
        if (FAILED(RegisterDragDrop(hwnd, app.catDropTarget))) {
            // WM_DROPFILES fallback remains active.
        }
    }
}

void revokeCatDropSupport(AppState& app, HWND hwnd) {
    app.dropHoverState = kuro_drop::DropHoverState{};
    if (!hwnd) return;
    if (app.catDropTarget) {
        RevokeDragDrop(hwnd);
    }
    DragAcceptFiles(hwnd, FALSE);
}

static void importSkinQuiet(AppState& app, const std::wstring& path, kuro_drop::DropItemResult& res) {
    std::string id, error;
    if (!app.skins.importFile(path, id, error)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = error;
        return;
    }
    app.settings.overrideSkinIris = false;
    app.settings.customSkin = id;
    app.settings.saveToRegistry();
    const SkinSpec* s = app.skins.find(id);
    const int lang = app.settings.language;
    const std::string skinName = s ? s->name : std::string(kuro_i18n::pick(lang, "新皮肤", "new skin", "новый скин"));
    std::string msg = std::string(kuro_i18n::pick(lang, "✓ 已换上「", "✓ Now wearing \"", "✓ Надет скин «"))
        + skinName + kuro_i18n::pick(lang, "」", "\"", "»");
    if (s && !s->author.empty()) {
        msg += std::string(kuro_i18n::pick(lang, "（作者：", " (by ", " (автор: "))
            + s->author + kuro_i18n::pick(lang, "）", ")", ")");
    }
    if (s) {
        int dup = 0;
        for (const auto& item : app.skins.skins) if (item.name == s->name) ++dup;
        if (dup > 1) {
            msg += kuro_i18n::pick(lang,
                " · 存在同名皮肤，已附加短编号区分",
                " · A skin with the same name exists, so a short ID was added",
                " · Скин с таким именем уже есть, добавлен короткий номер");
        }
    }
    res.status = kuro_drop::DropItemStatus::Succeeded;
    res.displayName = skinName;
    res.detail = msg;
}

static void importKeyboardQuiet(AppState& app, const std::wstring& path, kuro_drop::DropItemResult& res) {
    std::string id, error;
    if (!app.kbLibrary.importFile(path, id, error)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = error;
        return;
    }
    app.settings.customKeyboard = id;
    app.settings.saveToRegistry();
    const KeyboardSkinSpec* kb = app.kbLibrary.find(id);
    const int lang = app.settings.language;
    const std::string kbName = kb ? kb->name : std::string(kuro_i18n::pick(lang, "新键盘", "new keyboard", "новая клавиатура"));
    std::string msg = std::string(kuro_i18n::pick(lang, "✓ 已换上键盘皮肤「", "✓ Now using keyboard skin \"", "✓ Установлен скин клавиатуры «"))
        + kbName + kuro_i18n::pick(lang, "」", "\"", "»");
    if (kb && !kb->author.empty()) {
        msg += std::string(kuro_i18n::pick(lang, "（作者：", " (by ", " (автор: "))
            + kb->author + kuro_i18n::pick(lang, "）", ")", ")");
    }
    res.status = kuro_drop::DropItemStatus::Succeeded;
    res.displayName = kbName;
    res.detail = msg;
}

static void importPluginQuiet(AppState& app, const std::wstring& path, kuro_drop::DropItemResult& res) {
    kuro_plugin::PluginImportOutcome outcome;
    if (!app.plugins.importFileWideEx(path, outcome, true)) {
        res.status = kuro_drop::DropItemStatus::Failed;
        res.detail = outcome.error;
        return;
    }
    syncPluginRuntimeAndSignals(app);
    res.status = (outcome.action == kuro_plugin::PluginImportAction::Updated)
        ? kuro_drop::DropItemStatus::Updated
        : kuro_drop::DropItemStatus::Succeeded;
    const auto* inst = app.plugins.find(outcome.pluginId);
    res.displayName = inst ? inst->spec.manifest.localizedName(app.settings.language) : outcome.displayName;
    res.previousVersion = outcome.previousVersion;
    res.newVersion = outcome.newVersion;
    res.thirdPartyHtmlNote = !kuro_plugin::PluginRuntime::isNativelySupported(outcome.pluginId);
}

void importDroppedPaths(AppState& app, const std::vector<std::wstring>& files) {
    if (files.empty()) return;
    const int lang = app.settings.language;
    auto summary = kuro_drop::routeBatchWide(
        files,
        [&](const std::wstring& p, kuro_drop::DropItemResult& r) { importSkinQuiet(app, p, r); },
        [&](const std::wstring& p, kuro_drop::DropItemResult& r) { importKeyboardQuiet(app, p, r); },
        [&](const std::wstring& p, kuro_drop::DropItemResult& r) { importPluginQuiet(app, p, r); },
        lang
    );

    if (summary.succeededCount > 0) {
        syncSkinSwapNow(app);
        refreshSettingsWindow(app);
    }

    auto fb = kuro_drop::formatBatchFeedback(summary, lang);
    if (fb.severity == kuro_drop::FeedbackSeverity::Silent || fb.message.empty()) return;

    std::wstring wTitle = utf8ToWide(fb.title);
    std::wstring wMsg = utf8ToWide(fb.message);
    if (fb.shouldShowModal) {
        MessageBoxW(app.settingsWnd ? app.settingsWnd : (app.menuOwnerHwnd ? app.menuOwnerHwnd : app.hwnd),
                    wMsg.c_str(), wTitle.c_str(),
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
        return;
    }
    showTrayBalloon(app, wTitle.c_str(), wMsg.c_str());
}

void choosePluginFile(AppState& app) {
    typedef BOOL (WINAPI *GetOpenFileNameFn)(LPOPENFILENAMEW);
    HMODULE dlg = LoadLibraryW(L"comdlg32.dll");
    auto getOpen = dlg ? (GetOpenFileNameFn)(void*)GetProcAddress(dlg, "GetOpenFileNameW") : nullptr;
    if (!getOpen) {
        if (dlg) FreeLibrary(dlg);
        return;
    }
    wchar_t file[MAX_PATH * 8] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = app.hwnd;
    ofn.lpstrFilter = pickLang(app.settings.language,
        L"KuroCat 插件 (*.kuroplugin;*.json)\0*.kuroplugin;*.json\0所有文件 (*.*)\0*.*\0",
        L"KuroCat Plugin (*.kuroplugin;*.json)\0*.kuroplugin;*.json\0All Files (*.*)\0*.*\0",
        L"Плагин KuroCat (*.kuroplugin;*.json)\0*.kuroplugin;*.json\0Все файлы (*.*)\0*.*\0");
    ofn.lpstrFile = file;
    ofn.nMaxFile = (DWORD)(sizeof(file) / sizeof(file[0]));
    ofn.lpstrTitle = pickLang(app.settings.language, L"选择 .kuroplugin 插件文件", L"Choose a .kuroplugin File", L"Выберите файл плагина .kuroplugin");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    BOOL ok = getOpen(&ofn);
    FreeLibrary(dlg);
    if (ok) importDroppedPaths(app, { std::wstring(file) });
}

std::string queryForegroundProcessNameWin(HWND fgOverride = nullptr) {
    HWND fg = (fgOverride && IsWindow(fgOverride)) ? fgOverride : GetForegroundWindow();
    if (!fg) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (!pid || pid == GetCurrentProcessId()) return {};
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t path[MAX_PATH] = {0};
    DWORD len = MAX_PATH;
    std::string out;
    if (QueryFullProcessImageNameW(hProc, 0, path, &len) && len > 0) {
        std::wstring ws(path, len);
        size_t sep = ws.find_last_of(L"\\/");
        if (sep != std::wstring::npos) ws = ws.substr(sep + 1);
        if (ws.size() > 4 && _wcsicmp(ws.c_str() + ws.size() - 4, L".exe") == 0) ws.resize(ws.size() - 4);
        out = wideToUtf8(ws);
    }
    CloseHandle(hProc);
    return out;
}

void importDroppedFiles(AppState& app, HDROP drop) {
    auto files = extractHdropPaths(drop);
    DragFinish(drop);
    importDroppedPaths(app, files);
}

void chooseSkinFile(AppState& app) {
    // comdlg32 is loaded on demand so the build keeps its existing link libraries.
    typedef BOOL (WINAPI *GetOpenFileNameFn)(LPOPENFILENAMEW);
    HMODULE dlg = LoadLibraryW(L"comdlg32.dll");
    auto getOpen = dlg ? (GetOpenFileNameFn)(void*)GetProcAddress(dlg, "GetOpenFileNameW") : nullptr;
    HWND owner = app.settingsWnd ? app.settingsWnd : (app.menuOwnerHwnd ? app.menuOwnerHwnd : app.hwnd);
    if (!getOpen) {
        if (dlg) FreeLibrary(dlg);
        MessageBoxW(owner,
                    pickLang(app.settings.language, L"无法打开文件选择框，请直接把 .kurocat / .kurokb / .kuroplugin 文件拖到小猫身上。", L"Unable to open the file dialog. Please drag .kurocat / .kurokb / .kuroplugin files onto the cat.", L"Не удалось открыть окно выбора файла. Перетащите файлы .kurocat / .kurokb / .kuroplugin прямо на кота."),
                    L"KuroCat", MB_OK | MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    std::vector<wchar_t> fileBuf(32768, L'\0');
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = pickLang(app.settings.language,
        L"KuroCat 皮肤与插件 (*.kurocat;*.kurokb;*.kuroplugin)\0*.kurocat;*.kurokb;*.kuroplugin\0所有文件 (*.*)\0*.*\0",
        L"KuroCat Skins & Plugins (*.kurocat;*.kurokb;*.kuroplugin)\0*.kurocat;*.kurokb;*.kuroplugin\0All Files (*.*)\0*.*\0",
        L"Скины и плагины KuroCat (*.kurocat;*.kurokb;*.kuroplugin)\0*.kurocat;*.kurokb;*.kuroplugin\0Все файлы (*.*)\0*.*\0");
    ofn.lpstrFile = fileBuf.data();
    ofn.nMaxFile = (DWORD)fileBuf.size();
    ofn.lpstrTitle = pickLang(app.settings.language,
        L"导入皮肤或插件 (.kurocat / .kurokb / .kuroplugin)",
        L"Import Skins or Plugins (.kurocat / .kurokb / .kuroplugin)",
        L"Импорт скинов и плагинов (.kurocat / .kurokb / .kuroplugin)");
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    BOOL ok = getOpen(&ofn);
    FreeLibrary(dlg);
    if (!ok) return;
    std::vector<std::wstring> files;
    const wchar_t* p = fileBuf.data();
    std::wstring first = p;
    p += first.size() + 1;
    if (*p == L'\0') {
        if (!first.empty()) files.push_back(first);
    } else {
        std::wstring dir = first;
        if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir.push_back(L'\\');
        while (*p != L'\0') {
            std::wstring name = p;
            files.push_back(dir + name);
            p += name.size() + 1;
        }
    }
    if (!files.empty()) importDroppedPaths(app, files);
}

void chooseKeyboardSkinFile(AppState& app) {
    typedef BOOL (WINAPI *GetOpenFileNameFn)(LPOPENFILENAMEW);
    HMODULE dlg = LoadLibraryW(L"comdlg32.dll");
    auto getOpen = dlg ? (GetOpenFileNameFn)(void*)GetProcAddress(dlg, "GetOpenFileNameW") : nullptr;
    HWND owner = app.settingsWnd ? app.settingsWnd : app.menuOwnerHwnd;
    if (!getOpen) {
        if (dlg) FreeLibrary(dlg);
        MessageBoxW(owner,
                    pickLang(app.settings.language, L"无法打开文件选择框，请直接把 .kurokb / .json 文件拖到小猫身上。",
                                            L"Unable to open file dialog. Please drag a .kurokb or .json file onto the cat.", L"Не удалось открыть окно выбора файла. Перетащите файл .kurokb или .json прямо на кота."),
                    L"KuroCat", MB_OK | MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    wchar_t file[MAX_PATH * 4] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = pickLang(app.settings.language,
        L"KuroCat \u952E\u76D8\u76AE\u80A4 (*.kurokb;*.json)\0*.kurokb;*.json\0\u6240\u6709\u6587\u4EF6 (*.*)\0*.*\0",
        L"KuroCat Keyboard Skin (*.kurokb;*.json)\0*.kurokb;*.json\0All Files (*.*)\0*.*\0",
        L"Скин клавиатуры KuroCat (*.kurokb;*.json)\0*.kurokb;*.json\0Все файлы (*.*)\0*.*\0");
    ofn.lpstrFile = file;
    ofn.nMaxFile = (DWORD)(sizeof(file) / sizeof(file[0]));
    ofn.lpstrTitle = pickLang(app.settings.language, L"\u9009\u62E9\u952E\u76D8\u76AE\u80A4\u6587\u4EF6 (.kurokb / .json)", L"Choose Keyboard Skin (.kurokb / .json)", L"Выберите скин клавиатуры (.kurokb / .json)");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    BOOL ok = getOpen(&ofn);
    FreeLibrary(dlg);
    if (ok) importKeyboardSkinFile(app, file);
}

void refreshSettingsWindow(AppState& app);

struct RenameDialogState {
    std::wstring value;
    bool accepted = false;
    bool done = false;
    HWND editHwnd = nullptr;
};

static LRESULT CALLBACK RenameSkinDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = (RenameDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDOK && st) {
                wchar_t buf[128] = {};
                GetWindowTextW(st->editHwnd, buf, 127);
                st->value = buf;
                st->accepted = true;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDCANCEL && st) {
                st->accepted = false;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) { st->accepted = false; st->done = true; }
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

[[maybe_unused]] bool promptRenameSkin(AppState& app, const std::string& id) {
    const SkinSpec* s = app.skins.find(id);
    if (!s) return false;
    static bool reg = false;
    const wchar_t* clsName = L"KuroCatRenameSkinDlg";
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!reg) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = RenameSkinDlgProc;
        wc.hInstance = inst;
        wc.lpszClassName = clsName;
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        reg = true;
    }
    const int lang = app.settings.language;
    RenameDialogState st;
    st.value = utf8ToWide(s->name);

    // Layout is authored in 96-dpi design units and scaled by the system DPI. A fixed 360x150 window
    // left less client height than the caption + button row need at 125/150/200 % scaling, so the
    // Save/Cancel row was clipped by the bottom edge (app.manifest is PerMonitorV2).
    HDC screenDc = GetDC(nullptr);
    float scale = GetDeviceCaps(screenDc, LOGPIXELSY) / 96.0f;
    ReleaseDC(nullptr, screenDc);
    auto px = [scale](int v) { return (int)std::lround(v * scale); };
    const int clientW = px(360), clientH = px(124);   // label + edit + button row + bottom margin
    const DWORD dlgStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    const DWORD dlgExStyle = WS_EX_TOPMOST | WS_EX_DLGMODALFRAME;
    RECT frame = {0, 0, clientW, clientH};
    AdjustWindowRectEx(&frame, dlgStyle, FALSE, dlgExStyle);   // rough size; corrected below
    int w = frame.right - frame.left, h = frame.bottom - frame.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    HWND dlg = CreateWindowExW(
        dlgExStyle,
        clsName,
        pickLang(lang, L"重命名皮肤", L"Rename Skin", L"Переименовать скин"),
        dlgStyle,
        sx, sy, w, h,
        app.settingsWnd ? app.settingsWnd : app.menuOwnerHwnd,
        nullptr, inst, &st
    );
    if (!dlg) return false;
    {
        // AdjustWindowRectEx ignores the monitor DPI, so the caption + frame can be taller than it
        // assumed and eat the client area. Measure what we actually got and grow to fit.
        RECT cr = {}, wr = {};
        GetClientRect(dlg, &cr);
        GetWindowRect(dlg, &wr);
        int addW = std::max(0, clientW - (int)cr.right), addH = std::max(0, clientH - (int)cr.bottom);
        int ww = (wr.right - wr.left) + addW, wh = (wr.bottom - wr.top) + addH;
        SetWindowPos(dlg, nullptr, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                     ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(dlg, SW_SHOWNORMAL);
    }

    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HWND lbl = CreateWindowExW(0, L"STATIC",
        pickLang(lang, L"请输入新的皮肤名称（最多 40 字）：", L"Enter a new skin name (max 40 chars):", L"Новое название скина (не больше 40 символов):"),
        WS_CHILD | WS_VISIBLE, px(18), px(16), px(316), px(20), dlg, nullptr, inst, nullptr);
    st.editHwnd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st.value.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(18), px(42), px(316), px(26), dlg, (HMENU)1001, inst, nullptr);
    HWND okBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"保存", L"Save", L"Сохранить"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(174), px(80), px(76), px(26), dlg, (HMENU)IDOK, inst, nullptr);
    HWND cancelBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"取消", L"Cancel", L"Отмена"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(258), px(80), px(76), px(26), dlg, (HMENU)IDCANCEL, inst, nullptr);
    for (HWND c : {lbl, st.editHwnd, okBtn, cancelBtn}) SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(st.editHwnd, EM_SETLIMITTEXT, 40, 0);
    SendMessageW(st.editHwnd, EM_SETSEL, 0, -1);
    SetForegroundWindow(dlg);
    SetFocus(st.editHwnd);

    MSG m;
    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN) {
            PostMessageW(dlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) {
            PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(dlg, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    if (!st.accepted) return false;

    std::string newNameUtf8 = wideToUtf8(st.value);
    std::string newId, err;
    if (!app.skins.rename(id, newNameUtf8, newId, err)) {
        MessageBoxW(app.menuOwnerHwnd, utf8ToWide(err).c_str(),
                    pickLang(lang, L"重命名失败", L"Rename Failed", L"Не удалось переименовать"), MB_OK | MB_ICONWARNING | MB_TOPMOST);
        return false;
    }
    if (app.settings.customSkin == id) {
        app.settings.customSkin = newId;
        app.settings.saveToRegistry();
    }
    refreshSettingsWindow(app);
    return true;
}

void confirmDeleteSkin(AppState& app, const std::string& id) {
    const SkinSpec* s = app.skins.find(id);
    if (!s) return;
    const int lang = app.settings.language;
    const std::wstring name = utf8ToWide(s->name);
    std::wstring q = pickLang(lang,
        L"删除皮肤「" + name + L"」？\n\n会从皮肤文件夹里删除这个文件，删除后需要重新导入。",
        L"Delete skin \"" + name + L"\"?\n\nThe file will be removed from your skins folder. You'll need to import it again to use it.",
        L"Удалить скин «" + name + L"»?\n\nФайл будет удалён из папки скинов. Чтобы снова его использовать, придётся импортировать заново.");
    HWND owner = app.settingsWnd ? app.settingsWnd : app.menuOwnerHwnd;
    if (MessageBoxW(owner, q.c_str(), L"KuroCat", MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND | MB_DEFBUTTON2) != IDYES) return;
    std::string removing = id;
    if (!app.skins.remove(removing)) {
        const std::wstring path = SkinLibrary::dir() + L"\\" + utf8ToWide(removing) + L".kurocat";
        MessageBoxW(owner, pickLang(lang, L"无法删除 " + path, L"Couldn't delete " + path, L"Не удалось удалить " + path).c_str(),
                    pickLang(lang, L"删除失败", L"Delete Failed", L"Не удалось удалить"), MB_OK | MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    if (app.settings.customSkin == removing) { app.settings.customSkin.clear(); app.settings.saveToRegistry(); }
    syncSkinSwapNow(app);
    refreshSettingsWindow(app);
}

struct BatchDeleteSkinDlgState {
    HWND searchHwnd = nullptr;
    HWND listHwnd = nullptr;
    HWND countLbl = nullptr;
    HWND delBtn = nullptr;
    struct Entry {
        std::string id;
        std::wstring display;
        std::wstring searchKey;
        bool selected = false;
    };
    std::vector<Entry> allEntries;
    std::vector<size_t> visibleIdx;
    std::vector<std::string> selectedIds;
    int lang = UI_LANG_ZH;
    bool accepted = false;
    bool done = false;
};

static std::wstring toLowerWide(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) ch = (wchar_t)towlower(ch);
    return out;
}

static void syncBatchDeleteSelectionFromList(BatchDeleteSkinDlgState& st) {
    if (!st.listHwnd) return;
    int count = (int)SendMessageW(st.listHwnd, LB_GETCOUNT, 0, 0);
    for (int i = 0; i < count && (size_t)i < st.visibleIdx.size(); ++i) {
        bool sel = SendMessageW(st.listHwnd, LB_GETSEL, (WPARAM)i, 0) > 0;
        st.allEntries[st.visibleIdx[(size_t)i]].selected = sel;
    }
}

static void updateBatchDeleteUiCount(BatchDeleteSkinDlgState& st) {
    size_t selCount = 0;
    for (const auto& e : st.allEntries) if (e.selected) ++selCount;
    if (st.countLbl) {
        wchar_t buf[64] = {};
        if (st.lang == UI_LANG_EN) swprintf_s(buf, L"Selected: %zu / %zu", selCount, st.allEntries.size());
        else if (st.lang == UI_LANG_RU) swprintf_s(buf, L"Выбрано: %zu / %zu", selCount, st.allEntries.size());
        else swprintf_s(buf, L"\u5DF2\u9009\uFF1A%zu / %zu \u6B3E", selCount, st.allEntries.size());
        SetWindowTextW(st.countLbl, buf);
    }
    if (st.delBtn) {
        wchar_t buf[64] = {};
        if (st.lang == UI_LANG_EN) swprintf_s(buf, L"Delete (%zu)", selCount);
        else if (st.lang == UI_LANG_RU) swprintf_s(buf, L"Удалить (%zu)", selCount);
        else swprintf_s(buf, L"\u5220\u9664\u9009\u4E2D (%zu)", selCount);
        SetWindowTextW(st.delBtn, buf);
        EnableWindow(st.delBtn, selCount > 0 ? TRUE : FALSE);
    }
}

static void rebuildBatchDeleteList(BatchDeleteSkinDlgState& st) {
    if (!st.listHwnd) return;
    wchar_t qBuf[128] = {};
    if (st.searchHwnd) GetWindowTextW(st.searchHwnd, qBuf, 127);
    std::wstring q = toLowerWide(qBuf);
    SendMessageW(st.listHwnd, LB_RESETCONTENT, 0, 0);
    st.visibleIdx.clear();
    for (size_t i = 0; i < st.allEntries.size(); ++i) {
        if (!q.empty() && st.allEntries[i].searchKey.find(q) == std::wstring::npos) continue;
        int row = (int)SendMessageW(st.listHwnd, LB_ADDSTRING, 0, (LPARAM)st.allEntries[i].display.c_str());
        st.visibleIdx.push_back(i);
        if (st.allEntries[i].selected && row >= 0) {
            SendMessageW(st.listHwnd, LB_SETSEL, TRUE, (LPARAM)row);
        }
    }
    updateBatchDeleteUiCount(st);
}

static LRESULT CALLBACK BatchDeleteSkinDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = (BatchDeleteSkinDlgState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!st) break;
            if (id == 1004 && code == EN_CHANGE) {
                syncBatchDeleteSelectionFromList(*st);
                rebuildBatchDeleteList(*st);
                return 0;
            }
            if (id == 1001 && code == LBN_SELCHANGE) {
                syncBatchDeleteSelectionFromList(*st);
                updateBatchDeleteUiCount(*st);
                return 0;
            }
            if (id == 1002) { // Select all visible
                SendMessageW(st->listHwnd, LB_SETSEL, TRUE, -1);
                syncBatchDeleteSelectionFromList(*st);
                updateBatchDeleteUiCount(*st);
                return 0;
            }
            if (id == 1003) { // Clear all
                for (auto& e : st->allEntries) e.selected = false;
                SendMessageW(st->listHwnd, LB_SETSEL, FALSE, -1);
                updateBatchDeleteUiCount(*st);
                return 0;
            }
            if (id == IDOK) {
                syncBatchDeleteSelectionFromList(*st);
                st->selectedIds.clear();
                for (const auto& e : st->allEntries) if (e.selected) st->selectedIds.push_back(e.id);
                if (st->selectedIds.empty()) return 0;
                st->accepted = true;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDCANCEL) {
                st->accepted = false;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) { st->accepted = false; st->done = true; }
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void confirmBatchDeleteSkins(AppState& app) {
    const int lang = app.settings.language;
    HWND owner = (app.settingsWnd && IsWindow(app.settingsWnd)) ? app.settingsWnd : app.menuOwnerHwnd;
    if (app.skins.skins.empty()) {
        MessageBoxW(owner,
                    pickLang(lang, L"\u6682\u65E0\u5DF2\u5BFC\u5165\u7684\u81EA\u5B9A\u4E49\u76AE\u80A4\uFF08\u5185\u7F6E 4 \u6B3E\u732B\u4E0D\u53EF\u5220\u9664\uFF09\u3002", L"No imported custom skins yet (4 built-in cats stay safe).", L"Нет импортированных скинов (4 встроенных кота защищены)."),
                    L"KuroCat", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
        return;
    }

    static bool reg = false;
    const wchar_t* clsName = L"KuroCatBatchDeleteSkinDlg";
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!reg) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = BatchDeleteSkinDlgProc;
        wc.hInstance = inst;
        wc.lpszClassName = clsName;
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        reg = true;
    }

    BatchDeleteSkinDlgState st;
    st.lang = lang;
    for (const auto& sk : app.skins.skins) {
        std::string line = app.skins.displayName(sk);
        if (sk.id == app.settings.customSkin) {
            line += (lang == UI_LANG_EN) ? " [Active]" : (lang == UI_LANG_RU) ? " [\xD0\xBD\xD0\xB0\xD0\xB4\xD0\xB5\xD1\x82]" : " [\u6B63\u5728\u7A7F]";
        }
        if (!sk.author.empty()) line += " - " + sk.author;
        BatchDeleteSkinDlgState::Entry e;
        e.id = sk.id;
        e.display = utf8ToWide(line);
        e.searchKey = toLowerWide(utf8ToWide(sk.name + " " + sk.author + " " + sk.id + " " + app.skins.displayName(sk)));
        st.allEntries.push_back(std::move(e));
    }

    float k = app.settingsScale;
    if (!app.settingsWnd || k <= 0.1f) {
        HDC screen = GetDC(nullptr);
        k = screen ? (GetDeviceCaps(screen, LOGPIXELSY) / 96.0f) : 1.0f;
        if (screen) ReleaseDC(nullptr, screen);
    }
    if (k < 0.65f) k = 0.65f;
    auto px = [&](int v) { return (int)std::lround(v * k); };

    const DWORD dlgStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    const DWORD dlgExStyle = WS_EX_DLGMODALFRAME;
    RECT clientRc = { 0, 0, px(428), px(420) };
    AdjustWindowRectEx(&clientRc, dlgStyle, FALSE, dlgExStyle);
    int w = clientRc.right - clientRc.left;
    int h = clientRc.bottom - clientRc.top;
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    RECT parentRc = {};
    int sx = (int)(work.left + (work.right - work.left - w) / 2);
    int sy = (int)(work.top + (work.bottom - work.top - h) / 2);
    if (owner && GetWindowRect(owner, &parentRc)) {
        sx = parentRc.left + ((parentRc.right - parentRc.left) - w) / 2;
        sy = parentRc.top + ((parentRc.bottom - parentRc.top) - h) / 2;
    }
    if (sx < work.left) sx = work.left;
    if (sy < work.top) sy = work.top;
    if (sx + w > work.right) sx = std::max((int)work.left, (int)work.right - w);
    if (sy + h > work.bottom) sy = std::max((int)work.top, (int)work.bottom - h);

    if (owner && owner == app.settingsWnd) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(
        dlgExStyle,
        clsName,
        pickLang(lang, L"\u6279\u91CF\u7BA1\u7406\u81EA\u5B9A\u4E49\u76AE\u80A4", L"Batch Manage Custom Skins", L"Управление скинами"),
        dlgStyle,
        sx, sy, w, h,
        owner, nullptr, inst, &st
    );
    if (!dlg) {
        if (owner && owner == app.settingsWnd) EnableWindow(owner, TRUE);
        return;
    }

    HFONT font = app.settingsFont ? app.settingsFont : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HWND tipLbl = CreateWindowExW(0, L"STATIC",
        pickLang(lang, L"\u591A\u9009\u9700\u8981\u5220\u9664\u7684 .kurocat \u76AE\u80A4\uFF08\u5185\u7F6E 4 \u6B3E\u732B\u4E0D\u53D7\u5F71\u54CD\uFF09\uFF1A", L"Select imported .kurocat skins to delete (4 built-in cats stay safe):", L"Отметьте скины .kurocat для удаления (4 встроенных кота защищены):"),
        WS_CHILD | WS_VISIBLE, px(16), px(12), px(396), px(20), dlg, nullptr, inst, nullptr);
    st.searchHwnd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        px(16), px(36), px(396), px(24), dlg, (HMENU)1004, inst, nullptr);
    SendMessageW(st.searchHwnd, 0x1501 /* EM_SETCUEBANNER */, TRUE,
        (LPARAM)pickLang(lang, L"\u641C\u7D22\u76AE\u80A4\u540D\u79F0\u6216\u4F5C\u8005\u2026", L"Filter by skin name or author...", L"Поиск по имени или автору..."));
    HWND selAllBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"\u5168\u9009", L"Select All", L"Выбрать все"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(16), px(68), px(82), px(24), dlg, (HMENU)1002, inst, nullptr);
    HWND selNoneBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"\u53D6\u6D88\u5168\u9009", L"Clear", L"Сбросить"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(104), px(68), px(82), px(24), dlg, (HMENU)1003, inst, nullptr);
    st.countLbl = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_RIGHT, px(192), px(72), px(220), px(18), dlg, nullptr, inst, nullptr);
    st.listHwnd = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_MULTIPLESEL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        px(16), px(100), px(396), px(266), dlg, (HMENU)1001, inst, nullptr);
    HWND cancelBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"\u5173\u95ED", L"Close", L"Закрыть"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(16), px(376), px(92), px(28), dlg, (HMENU)IDCANCEL, inst, nullptr);
    st.delBtn = CreateWindowExW(0, L"BUTTON", pickLang(lang, L"\u5220\u9664\u9009\u4E2D (0)", L"Delete (0)", L"Удалить (0)"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(266), px(376), px(146), px(28), dlg, (HMENU)IDOK, inst, nullptr);

    for (HWND c : {tipLbl, st.searchHwnd, selAllBtn, selNoneBtn, st.countLbl, st.listHwnd, cancelBtn, st.delBtn}) {
        SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    }
    rebuildBatchDeleteList(st);
    SetForegroundWindow(dlg);
    SetFocus(st.listHwnd);

    MSG m;
    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) {
            PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(dlg, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    if (owner && owner == app.settingsWnd && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (!st.accepted || st.selectedIds.empty()) return;

    const std::wstring selN = std::to_wstring(st.selectedIds.size());
    std::wstring msgText = (lang == UI_LANG_EN)
        ? (L"Delete " + selN + L" selected .kurocat skin file(s)?")
        : (lang == UI_LANG_RU)
        ? (L"Удалить выбранные файлы скинов .kurocat (" + selN + L")?")
        : (L"\u786E\u8BA4\u6279\u91CF\u5220\u9664\u8FD9 " + selN + L" \u6B3E\u76AE\u80A4\uFF1F\n\n\u5220\u9664\u540E\u9700\u8981\u91CD\u65B0\u5BFC\u5165\u3002");
    if (MessageBoxW(owner, msgText.c_str(), L"KuroCat",
                    MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND | MB_DEFBUTTON2) != IDYES) {
        return;
    }

    std::vector<std::string> failed;
    auto removed = app.skins.removeMany(st.selectedIds, &failed);
    for (const auto& id : removed) {
        if (app.settings.customSkin == id) {
            app.settings.customSkin.clear();
            app.settings.saveToRegistry();
        }
    }
    if (!failed.empty()) {
        MessageBoxW(owner,
                    pickLang(lang, L"\u90E8\u5206\u76AE\u80A4\u6587\u4EF6\u65E0\u6CD5\u5220\u9664\u3002", L"Some skin files could not be deleted.", L"Не удалось удалить некоторые файлы скинов."),
                    L"KuroCat", MB_OK | MB_ICONWARNING | MB_TOPMOST);
    }
    syncSkinSwapNow(app);
    refreshSettingsWindow(app);
}

void confirmDeleteKeyboardSkin(AppState& app, const std::string& id) {
    const KeyboardSkinSpec* kb = app.kbLibrary.find(id);
    if (!kb) return;
    const int lang = app.settings.language;
    const std::wstring name = utf8ToWide(kb->name);
    std::wstring q = pickLang(lang,
        L"删除键盘皮肤「" + name + L"」？\n\n会从键盘皮肤文件夹里删除这个文件，删除后需要重新导入。",
        L"Delete keyboard skin \"" + name + L"\"?\n\nThe file will be removed from your keyboard skins folder. You'll need to import it again to use it.",
        L"Удалить скин клавиатуры «" + name + L"»?\n\nФайл будет удалён из папки скинов клавиатуры. Чтобы снова его использовать, придётся импортировать заново.");
    HWND owner = app.settingsWnd ? app.settingsWnd : app.menuOwnerHwnd;
    if (MessageBoxW(owner, q.c_str(), L"KuroCat", MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND | MB_DEFBUTTON2) != IDYES) return;
    std::string removing = id;
    if (!app.kbLibrary.remove(removing)) {
        const std::wstring path = KeyboardSkinLibrary::directory() + L"\\" + utf8ToWide(removing) + L".kurokb";
        MessageBoxW(owner, pickLang(lang, L"无法删除 " + path, L"Couldn't delete " + path, L"Не удалось удалить " + path).c_str(),
                    pickLang(lang, L"删除失败", L"Delete Failed", L"Не удалось удалить"), MB_OK | MB_ICONWARNING | MB_TOPMOST);
        return;
    }
    if (app.settings.customKeyboard == removing) {
        app.settings.customKeyboard.clear();
        app.settings.saveToRegistry();
    }
    app.forceRedraw = true;
    refreshSettingsWindow(app);
}

// MARK: - Settings window controls drawn in the product's design language
//
// The frame, tab bar and buttons of the settings window were already drawn by hand, while the check
// boxes, drop-downs and the two scroll bars were still stock controls (and without visual styles those
// look like Windows 95), so one window showed two visual styles. The code below replaces their look:
// switches (check boxes underneath), flat drop-downs, sliders, labels that draw themselves in one step.
// It also holds the rules that are the same for all of them: every repaint goes through an offscreen
// buffer (no flicker), the hover state eases in and out, the hand cursor shows only where a control
// reacts to the pointer, and a click with the mouse leaves no focus mark behind. Colours are the design
// tokens shared by every port: near-black on light, off-white on dark, no accent hue.

static void addGdipRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r);

namespace kuro_ui {
inline Gdiplus::Color pick(bool dark, int lr, int lg, int lb, int dr, int dg, int db) {
    return dark ? Gdiplus::Color(255, (BYTE)dr, (BYTE)dg, (BYTE)db) : Gdiplus::Color(255, (BYTE)lr, (BYTE)lg, (BYTE)lb);
}
// a at t = 0, b at t = 1: what hover transitions blend along.
inline Gdiplus::Color mix(Gdiplus::Color a, Gdiplus::Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto step = [t](BYTE from, BYTE to) { return (BYTE)std::lround(from + (to - from) * t); };
    return Gdiplus::Color(step(a.GetA(), b.GetA()), step(a.GetR(), b.GetR()), step(a.GetG(), b.GetG()), step(a.GetB(), b.GetB()));
}
inline Gdiplus::Color cardBg(bool d)           { return pick(d, 255, 255, 255,  32,  32,  35); }
inline Gdiplus::Color surfaceHover(bool d)     { return pick(d, 234, 234, 239,  54,  54,  59); }
inline Gdiplus::Color border(bool d)           { return pick(d, 230, 230, 235,  54,  54,  60); }
inline Gdiplus::Color ink(bool d)              { return pick(d,  19,  19,  22, 245, 245, 247); }
inline Gdiplus::Color secondaryInk(bool d)     { return pick(d, 110, 110, 115, 152, 152, 159); }
inline Gdiplus::Color accent(bool d)           { return pick(d,  24,  24,  27, 240, 240, 243); }
inline Gdiplus::Color accentForeground(bool d) { return pick(d, 255, 255, 255,  19,  19,  22); }
inline Gdiplus::Color switchOff(bool d)        { return pick(d, 218, 218, 224,  68,  68,  74); }
inline Gdiplus::Color switchOffHover(bool d)    { return pick(d, 200, 200, 208,  84,  84,  92); }
inline Gdiplus::Color accentHover(bool d)      { return pick(d,  58,  58,  64, 219, 219, 225); }   // accent under the pointer, a clear step
inline Gdiplus::Color accentDown(bool d)        { return pick(d,  37,  37,  41, 200, 200, 208); }   // accent, pressed
inline Gdiplus::Color borderHover(bool d)       { return pick(d, 165, 165, 172, 104, 104, 114); }   // between border and ink
inline Gdiplus::Color disabledText(bool d)     { return pick(d, 170, 170, 178, 100, 100, 108); }

inline bool isDark() { return g_app && g_app->settingsDark; }
inline float scale() { return (g_app && g_app->settingsScale > 0.1f) ? g_app->settingsScale : 1.0f; }

// Every control below sits on the content card, so that is the colour painted behind it. Plain GDI,
// not GDI+: an anti-aliased GDI+ fill leaves the boundary pixels half-blended, which showed on the
// (initially undefined) offscreen bitmaps as dark lines at the edges of a control.
inline void paintCard(HDC dc, const RECT& rc) {
    const Gdiplus::Color c = cardBg(isDark());
    HBRUSH br = CreateSolidBrush(RGB(c.GetRed(), c.GetGreen(), c.GetBlue()));
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

inline void drawChevron(Gdiplus::Graphics& g, float cx, float cy, Gdiplus::Color c) {
    const float k = scale();
    Gdiplus::Pen pen(c, 1.5f * k);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    const Gdiplus::PointF pts[3] = {
        Gdiplus::PointF(cx - 4.0f * k, cy - 2.0f * k), Gdiplus::PointF(cx, cy + 2.0f * k), Gdiplus::PointF(cx + 4.0f * k, cy - 2.0f * k)
    };
    g.DrawLines(&pen, pts, 3);
}

inline void drawLabel(HDC dc, HFONT font, const std::wstring& text, RECT rc, COLORREF color) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    HGDIOBJ oldF = font ? SelectObject(dc, font) : nullptr;
    DrawTextW(dc, text.c_str(), -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (oldF) SelectObject(dc, oldF);
}
} // namespace kuro_ui

// Original window procedure of a subclassed control, kept in a window property rather than in
// GWLP_USERDATA so nothing a control stores there itself gets overwritten.
static const wchar_t* const kBaseProcProp = L"KuroCatBaseProc";

// Hands a control's messages over to `proc`; the control's own procedure is kept for it to call.
static void subclassControl(HWND h, WNDPROC proc) {
    SetPropW(h, kBaseProcProp, (HANDLE)GetWindowLongPtrW(h, GWLP_WNDPROC));
    SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)proc);
}

// --- Offscreen drawing --------------------------------------------------------------------------------
// A repaint that draws straight to the screen shows its steps one after another (background, shapes,
// text), which reads as a flicker. Controls draw into this buffer instead and copy the result over in
// one step. The buffer starts undefined: whatever draws into it must cover it completely.
struct Offscreen {
    HDC target = nullptr, mem = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    int w, h;
    Offscreen(HDC targetDc, int width, int height) : target(targetDc), w(std::max(1, width)), h(std::max(1, height)) {
        mem = CreateCompatibleDC(targetDc);
        bitmap = CreateCompatibleBitmap(targetDc, w, h);
        oldBitmap = SelectObject(mem, bitmap);
    }
    ~Offscreen() {
        if (bitmap) { SelectObject(mem, oldBitmap); DeleteObject(bitmap); }
        if (mem) DeleteDC(mem);
    }
    Offscreen(const Offscreen&) = delete;
    Offscreen& operator=(const Offscreen&) = delete;
    void copyTo(int x, int y) const {
        // The buffer's origin is never moved: whatever draws into it uses coordinates that start at its
        // own (0, 0).
        if (mem && bitmap) BitBlt(target, x, y, w, h, mem, 0, 0, SRCCOPY);
    }
};

// --- Hover -------------------------------------------------------------------------------------------
// The stock controls have no visual styles, so nothing told the user what the pointer was over. A
// control that follows the pointer keeps a flag in a window property (kHoverProp); the flag follows the
// pointer position on WM_MOUSEMOVE and is cleared on WM_MOUSELEAVE, which arrives only if the control
// asked for it (TrackMouseEvent). The look does not jump: a 16 ms timer eases a value from 0 to 1
// (kHoverTProp, stored as permille) and back, about 120 ms each way, and the paint code blends between
// the normal and the hovered colour with it (kuro_ui::mix).
static const wchar_t* const kHoverProp = L"KuroCatHover";
static const wchar_t* const kHoverTrackedProp = L"KuroCatHoverTracked";
static const wchar_t* const kHoverTProp = L"KuroCatHoverT";
constexpr UINT_PTR kHoverTimer = 0x4B43;   // timer id inside a control ('KC')

// 0 when not hovered, 1 when fully hovered, and moving in between while a transition runs.
static float hoverAmount(HWND h) {
    return (float)(INT_PTR)GetPropW(h, kHoverTProp) / 1000.0f;
}

// One animation step on the control's timer. Returns true when it handled the message.
static bool stepHoverAnimation(HWND h, UINT msg, WPARAM wp) {
    if (msg != WM_TIMER || wp != kHoverTimer) return false;
    const int target = GetPropW(h, kHoverProp) ? 1000 : 0;
    int t = (int)(INT_PTR)GetPropW(h, kHoverTProp);
    t += (target - t) * 34 / 100;              // eases out: large steps first
    if (std::abs(target - t) < 40) t = target;
    SetPropW(h, kHoverTProp, (HANDLE)(INT_PTR)t);
    if (t == target) KillTimer(h, kHoverTimer);
    InvalidateRect(h, nullptr, FALSE);
    return true;
}

// Whether a pointer at `pt` (control coordinates) is over the part of the control that reacts to it:
// the whole control, unless `active` narrows it. It decides the hover state and the hand cursor.
static bool overActivePart(HWND h, const RECT* active, POINT pt) {
    RECT rc = {};
    GetClientRect(h, &rc);
    if (active) rc = *active;
    return PtInRect(&rc, pt) != FALSE;
}

// The drop-downs of the settings window, to find the one whose list is open.
static std::vector<HWND> g_settingsDropDowns;

// The drop-down next to `control` (a control of the same window) whose list is open, if any.
static HWND openDropDownNextTo(HWND control) {
    const HWND parent = control ? GetParent(control) : nullptr;
    if (!parent) return nullptr;
    for (HWND c : g_settingsDropDowns) {
        if (c && IsWindow(c) && GetParent(c) == parent && SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0) != 0) return c;
    }
    return nullptr;
}

// Common part of every hover-aware subclass: pointer tracking, the transition timer and the hand cursor.
// `active` narrows the part of the control that reacts to the pointer (client coordinates); by default
// it is the whole control. Returns true when the message is fully handled.
static bool handleHoverMessages(HWND h, UINT msg, WPARAM wp, LPARAM lp, const RECT* active = nullptr) {
    if (msg == WM_MOUSEMOVE) {
        if (!GetPropW(h, kHoverTrackedProp)) {
            SetPropW(h, kHoverTrackedProp, (HANDLE)(INT_PTR)1);
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
        }
        // The flag follows the position this message reports: while a control has the pointer captured
        // (a pressed button) it also hears moves made outside itself.
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        const bool inside = overActivePart(h, active, pt);
        if (inside != (GetPropW(h, kHoverProp) != nullptr)) {
            if (inside) SetPropW(h, kHoverProp, (HANDLE)(INT_PTR)1);
            else RemovePropW(h, kHoverProp);
            SetTimer(h, kHoverTimer, 16, nullptr);
        }
        return false;                           // the control still wants the move
    }
    if (msg == WM_MOUSELEAVE) {
        RemovePropW(h, kHoverTrackedProp);
        if (RemovePropW(h, kHoverProp)) SetTimer(h, kHoverTimer, 16, nullptr);
        return true;
    }
    if (stepHoverAnimation(h, msg, wp)) return true;
    if (msg == WM_SETCURSOR && IsWindowEnabled(h)) {
        // WM_SETCURSOR carries no position (its lParam holds the hit-test code and the mouse message),
        // so the pointer is asked for. The hand shows only over the part of the control that reacts to
        // the pointer; elsewhere the control's own cursor applies.
        if (HWND open = openDropDownNextTo(h); open && open != h) {
            // While a list is open nothing else takes the pointer: a click anywhere else only closes the
            // list. (The list normally holds the mouse, and nobody is asked about the cursor then; this
            // is for a window that is not in the foreground, where the list does not get the mouse.)
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return true;
        }
        POINT pt = {};
        GetCursorPos(&pt);
        ScreenToClient(h, &pt);
        if (!overActivePart(h, active, pt)) return false;
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return true;
    }
    return false;
}

// What a subclass answers once handleHoverMessages() has dealt with a message: for WM_SETCURSOR that is
// TRUE ("the cursor is set, process it no further"), for the other messages 0.
static LRESULT hoverAnswer(UINT msg) { return msg == WM_SETCURSOR ? TRUE : 0; }

// Subclass for controls whose painting already happens elsewhere and only needs the hover state:
// the owner-drawn buttons and tabs (painted by WM_DRAWITEM in settingsWndProc).
static LRESULT CALLBACK hoverWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const WNDPROC base = (WNDPROC)GetPropW(h, kBaseProcProp);
    if (handleHoverMessages(h, msg, wp, lp)) return hoverAnswer(msg);
    if (msg == WM_ERASEBKGND) return 1;   // WM_DRAWITEM paints the whole item; erasing first would flash
    if (msg == WM_NCDESTROY && base) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)base);
    return base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

// The type (the BS_* part of the style) of a window of the "Button" class, or -1 for any other window.
static int buttonType(HWND h) {
    wchar_t cls[16] = {};
    GetClassNameW(h, cls, 16);
    if (wcscmp(cls, L"Button") != 0) return -1;
    return (int)(GetWindowLongPtrW(h, GWL_STYLE) & BS_TYPEMASK);
}

// --- Toggle switch -----------------------------------------------------------------------------------
// A check box (BS_AUTOCHECKBOX / BS_CHECKBOX) keeps all of its behaviour (click, Space, focus, BN_CLICKED,
// BM_GETCHECK and its accessible check-box role) and only changes appearance: a label and a switch.

static bool isSwitchControl(HWND h) {
    const int type = buttonType(h);
    return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX;
}

static float labelWidthPx(HDC dc, HFONT font, const wchar_t* text) {
    HGDIOBJ oldF = font ? SelectObject(dc, font) : nullptr;
    SIZE ext = {};
    const bool ok = GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext) != FALSE;
    if (oldF) SelectObject(dc, oldF);
    return ok ? (float)ext.cx : 0.0f;
}

// Each switch remembers where its label starts and where the switch itself sits, in window pixels
// (see measureSwitchColumns).
static const wchar_t* const kSwitchXProp = L"KuroCatSwitchX";
static const wchar_t* const kSwitchLabelXProp = L"KuroCatSwitchLabelX";

constexpr float kSwitchW = 30.0f;             // design px
constexpr float kSwitchH = 18.0f;
constexpr float kSwitchGap = 6.0f;            // label area to switch
constexpr float kSwitchSlack = 2.0f;          // measuring and drawing a label can differ by a pixel or two
constexpr float kSwitchMinColumnGap = 20.0f;  // kept between the two columns when labels are long

// Works out, for every switch of the settings window, where its label starts and where the switch sits.
// The labels of a column all start at the column's left edge and its switches share one vertical line.
//  * Tabs with several switch rows line their columns up across all tabs: a column is as wide as its
//    longest label (over those tabs) plus gap plus switch, within what its cells offer and so that the
//    two columns keep a minimum distance; the left column is flush left, the right one flush right.
//  * A tab with a single switch per column has nothing to line up with: each of its two groups (label
//    plus switch) is only as wide as its own label, the left group flush left and the right group flush right.
//  * A switch on a row that reaches across both columns (under a wide drop-down) is a group of its own
//    as well: the label at the row's left edge, the switch right after it.
static void measureSwitchColumns(HWND win) {
    AppState* app = g_app;
    HDC dc = GetDC(win);
    if (!app || !dc) return;
    struct Item { HWND h; int col; int tab; float labelW; float cellL; float cellR; bool wide; };
    std::vector<Item> items;
    RECT crc = {};
    GetClientRect(win, &crc);
    for (HWND c = GetWindow(win, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (!isSwitchControl(c)) continue;
        Item it = {};
        it.h = c;
        it.tab = -1;
        for (int t = 0; it.tab < 0 && t < 3; ++t) {
            if (std::find(app->settingsTabCtrls[t].begin(), app->settingsTabCtrls[t].end(), c) != app->settingsTabCtrls[t].end()) it.tab = t;
        }
        RECT cr = {};
        GetWindowRect(c, &cr);
        MapWindowPoints(nullptr, win, (POINT*)&cr, 2);
        wchar_t txt[128] = {};
        GetWindowTextW(c, txt, 127);
        it.col = (cr.left * 2 >= crc.right) ? 1 : 0;
        it.cellL = (float)cr.left;
        it.cellR = (float)cr.right;
        // A row of its own that reaches across both columns (a switch under a wide drop-down): more
        // than 60 % of the window wide.
        it.wide = (cr.right - cr.left) * 10 > (crc.right - crc.left) * 6;
        it.labelW = labelWidthPx(dc, app->settingsFont, txt);
        items.push_back(it);
    }
    ReleaseDC(win, dc);
    if (items.empty()) return;

    int perTab[3][2] = {};
    for (const Item& it : items) if (it.tab >= 0 && it.tab < 3 && !it.wide) ++perTab[it.tab][it.col];
    auto hugs = [&perTab](const Item& it) { return it.wide || (it.tab >= 0 && perTab[it.tab][0] <= 1 && perTab[it.tab][1] <= 1); };

    float widest[2] = {0.0f, 0.0f};
    float colL = 1e9f, colR = 0.0f, rightCellL = 1e9f;   // rightCellL: left edge of the right column's cells
    for (const Item& it : items) {
        if (hugs(it)) continue;
        widest[it.col] = std::max(widest[it.col], it.labelW);
        colL = std::min(colL, it.cellL);
        colR = std::max(colR, it.cellR);
        if (it.col == 1) rightCellL = std::min(rightCellL, it.cellL);
    }
    const float k = kuro_ui::scale();
    const float gap = kSwitchGap * k, sw = kSwitchW * k, slack = kSwitchSlack * k;
    // Label area of each column: what its longest label needs. The right column's labels cannot start
    // left of its cells, and together the two groups have to leave a minimum gap between the columns;
    // what a column does not need stays free between the columns. A wider label gets an ellipsis.
    const float need0 = widest[0] + slack, need1 = widest[1] + slack;
    const float areaR = std::max(0.0f, std::min({ need1, colR - rightCellL - gap - sw }));
    const float areaL = std::max(0.0f, std::min({ need0, colR - colL - kSwitchMinColumnGap * k - gap - sw - (areaR + gap + sw) }));
    const float area[2] = { areaL, areaR };

    for (const Item& it : items) {
        const bool hug = hugs(it);
        const float left = hug ? it.cellL : colL;    // where this column's labels start
        const float right = hug ? it.cellR : colR;   // where this column's switches end
        const float a = hug ? (it.labelW + slack) : area[it.col];
        float switchX = right - sw;                  // right column: flush right
        float labelX = left;                         // left column: flush left
        if (it.col == 0) switchX = left + a + gap;
        else labelX = switchX - gap - a;
        // A cell narrower than its column keeps both inside itself.
        labelX = std::max(labelX, it.cellL);
        switchX = std::clamp(switchX, it.cellL, std::max(it.cellL, it.cellR - sw));
        SetPropW(it.h, kSwitchXProp, (HANDLE)(INT_PTR)std::lround(switchX));
        SetPropW(it.h, kSwitchLabelXProp, (HANDLE)(INT_PTR)std::lround(labelX));
    }
}

// Where the pill of this switch starts (sx) and where its label starts, in control pixels. They are
// what measureSwitchColumns() worked out; without a measurement the pill sits at the cell's right
// edge, after its label.
static void switchColumns(HWND h, float w, float& sx, float& labelX) {
    const float k = kuro_ui::scale();
    const float sw = kSwitchW * k, gap = kSwitchGap * k;
    float cellLeft = 0.0f;   // this cell's left edge in the window: the measured positions are window pixels
    if (HWND parent = GetParent(h)) {
        POINT at = {};
        MapWindowPoints(h, parent, &at, 1);
        cellLeft = (float)at.x;
    }
    sx = w - sw;
    labelX = 0.0f;
    if (HANDLE px = GetPropW(h, kSwitchXProp)) {
        sx = (float)(INT_PTR)px - cellLeft;
        labelX = (float)(INT_PTR)GetPropW(h, kSwitchLabelXProp) - cellLeft;
    }
    sx = std::clamp(sx, 0.0f, std::max(0.0f, w - sw));
    labelX = std::clamp(labelX, 0.0f, std::max(0.0f, sx - gap));
}

// The pill itself in control pixels: the part of a switch that reacts to the pointer (hover, hand
// cursor, click). The label beside it does not and behaves like the empty
// window behind it.
static RECT switchPillRect(HWND h) {
    RECT r = {};
    GetClientRect(h, &r);
    const float k = kuro_ui::scale();
    float sx = 0.0f, labelX = 0.0f;
    switchColumns(h, (float)(r.right - r.left), sx, labelX);
    const float sh = kSwitchH * k, sy = ((float)(r.bottom - r.top) - sh) * 0.5f;
    return { (LONG)std::floor(sx), (LONG)std::floor(sy), (LONG)std::ceil(sx + kSwitchW * k), (LONG)std::ceil(sy + sh) };
}

static void drawSwitch(HWND h) {
    PAINTSTRUCT ps = {};
    HDC dc = BeginPaint(h, &ps);
    AppState* app = g_app;
    if (app) {
        const bool dk = app->settingsDark;
        const float k = kuro_ui::scale();
        RECT r = {};
        GetClientRect(h, &r);
        const float w = (float)(r.right - r.left), hgt = (float)(r.bottom - r.top);
        const bool on = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const bool enabled = IsWindowEnabled(h) != FALSE;

        Offscreen buffer(dc, (int)std::lround(w), (int)std::lround(hgt));
        kuro_ui::paintCard(buffer.mem, r);
        Gdiplus::Graphics g(buffer.mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

        wchar_t txt[128] = {};
        GetWindowTextW(h, txt, 127);

        const float sw = kSwitchW * k, sh = kSwitchH * k, gap = kSwitchGap * k;
        // Switch and label start where measureSwitchColumns() put them for this control.
        float sx = 0.0f, labelX = 0.0f;
        switchColumns(h, w, sx, labelX);
        const float sy = (hgt - sh) * 0.5f;
        // Focus shows as a faint outline around the item (label through switch, with a little air
        // around it, kept inside the cell). It is for the keyboard: while the pointer holds the switch
        // pressed (the control holds the mouse then) it is not drawn, and after a click the focus has
        // already gone to the window.
        if (enabled && GetFocus() == h && GetCapture() != h) {
            const float itemL = std::max(0.5f, labelX - 2.5f * k);
            const float itemR = std::min(w - 0.5f, sx + sw + 2.5f * k);
            Gdiplus::GraphicsPath ring;
            addGdipRoundedRect(ring, itemL, 0.5f, itemR - itemL, hgt - 1.0f, 7.0f * k);
            const Gdiplus::Color ringCol = kuro_ui::secondaryInk(dk);
            Gdiplus::Pen ringPen(Gdiplus::Color(90, ringCol.GetRed(), ringCol.GetGreen(), ringCol.GetBlue()), 1.0f);
            g.DrawPath(&ringPen, &ring);
        }
        // Under the pointer the track moves one step towards the text colour (the same step the primary
        // button takes) and the knob grows a little (like the slider's core), both eased in over a
        // moment. A disabled switch ignores it.
        const float t = enabled ? hoverAmount(h) : 0.0f;
        Gdiplus::Color trackCol = on ? kuro_ui::mix(kuro_ui::accent(dk), kuro_ui::accentHover(dk), t)
                                     : kuro_ui::mix(kuro_ui::switchOff(dk), kuro_ui::switchOffHover(dk), t);
        Gdiplus::Color knobCol = on ? kuro_ui::accentForeground(dk) : Gdiplus::Color(255, 255, 255, 255);
        if (!enabled) {
            trackCol = Gdiplus::Color(115, trackCol.GetRed(), trackCol.GetGreen(), trackCol.GetBlue());
            knobCol = Gdiplus::Color(185, knobCol.GetRed(), knobCol.GetGreen(), knobCol.GetBlue());
        }
        Gdiplus::GraphicsPath track;
        addGdipRoundedRect(track, sx + 0.5f, sy + 0.5f, sw - 1.0f, sh - 1.0f, sh * 0.5f);
        Gdiplus::SolidBrush trackBr(trackCol);
        g.FillPath(&trackBr, &track);
        const float d = (sh - 4.0f * k) + 2.0f * k * t;
        const float inset = (sh - d) * 0.5f;
        Gdiplus::SolidBrush knobBr(knobCol);
        g.FillEllipse(&knobBr, on ? (sx + sw - d - inset) : (sx + inset), sy + inset, d, d);

        // The label starts at the column's left edge and ends before the switch.
        g.Flush();   // GDI+ draws in batches: settle the canvas before GDI draws on it and it is copied over
        RECT trc = { (LONG)labelX, r.top, (LONG)(sx - gap), r.bottom };
        kuro_ui::drawLabel(buffer.mem, app->settingsFont, txt, trc, (enabled ? kuro_ui::ink(dk) : kuro_ui::disabledText(dk)).ToCOLORREF());
        buffer.copyTo(0, 0);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK switchWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const WNDPROC base = (WNDPROC)GetPropW(h, kBaseProcProp);
    auto switchFocusToWindow = [h] {
        if (GetFocus() == h) {
            if (HWND parent = GetParent(h)) SetFocus(parent);
        }
    };
    // Only the pill reacts to the pointer: hover, hand cursor, click. The label beside it behaves like
    // the empty window behind it, so a click there is handed on to the window.
    const bool aboutThePointer = msg == WM_MOUSEMOVE || msg == WM_SETCURSOR || msg == WM_LBUTTONDOWN
                              || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK;
    RECT pill = {};
    if (aboutThePointer) pill = switchPillRect(h);
    if (handleHoverMessages(h, msg, wp, lp, &pill)) return hoverAnswer(msg);
    switch (msg) {
        case WM_PAINT:
            drawSwitch(h);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            // While the switch is pressed it holds the pointer and hears every move. The stock control
            // would draw its own box on these moves, in its own old style, over the label; it is not told
            // about them. Whether the release toggles is decided here anyway, by where it is made.
            if (GetCapture() == h) return 0;
            break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (!PtInRect(&pill, pt)) {
                // A click on the label is a click on the window behind it (in that window's coordinates).
                if (HWND parent = GetParent(h)) {
                    ClientToScreen(h, &pt);
                    ScreenToClient(parent, &pt);
                    SendMessageW(parent, msg, wp, MAKELPARAM(pt.x, pt.y));
                }
                return 0;
            }
            // Pressed, the stock control paints its own box at once: the switch is painted over it in
            // the same step. (The focus mark is not drawn while the switch is pressed, see drawSwitch.)
            const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            return res;
        }
        case WM_LBUTTONUP: {
            // A press that began on the pill but ends on the label does not toggle. A click (press and
            // release on the pill) toggles and leaves the focus with the window:
            // the focus mark does not stay on the switch and its label after a click with the mouse.
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (!PtInRect(&pill, pt)) {
                if (GetCapture() == h) ReleaseCapture();   // the control drops its pressed state
                switchFocusToWindow();
                RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                return 0;
            }
            const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
            switchFocusToWindow();
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            return res;
        }
        case WM_CAPTURECHANGED:
            // The press ended some other way (another window took the mouse, for instance): whatever was
            // pressed is dropped, and the focus, which the press had given the control, goes back too.
            switchFocusToWindow();
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            break;
        case BM_SETCHECK:
        case WM_ENABLE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            // The control keeps its state machine; only the repaint is ours.
            const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
            InvalidateRect(h, nullptr, FALSE);
            return res;
        }
        case WM_NCDESTROY:
            if (base) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)base);
            break;
    }
    return base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

// --- Slider -----------------------------------------------------------------------------------------
// Replaces the two stock scroll bars (scale, rotation). It notifies its owner exactly like a scroll bar
// does (WM_HSCROLL with SB_LINELEFT / SB_PAGERIGHT / SB_THUMBTRACK..., position in the high word) and,
// like a scroll bar, never moves on its own: the owner clamps and writes the position back with kSetPos.
namespace kuro_slider {
constexpr const wchar_t* kClass = L"KuroCatSliderClass";
constexpr UINT kGetPos = WM_USER + 101;      // -> position
constexpr UINT kSetPos = WM_USER + 102;      // wParam = position (clamped to the range), redraws
constexpr UINT kSetRange = WM_USER + 103;    // wParam = minimum, lParam = maximum
constexpr UINT kGetRange = WM_USER + 104;    // -> MAKELRESULT(minimum, maximum)

struct State {
    int lo = 0, hi = 100, pos = 0;
    bool dragging = false;
    int grab = 0;   // pointer offset from the thumb centre while dragging
};

inline int getPos(HWND h) { return (int)SendMessageW(h, kGetPos, 0, 0); }
inline void setPos(HWND h, int pos) { SendMessageW(h, kSetPos, (WPARAM)(INT_PTR)pos, 0); }
inline void setRange(HWND h, int lo, int hi) { SendMessageW(h, kSetRange, (WPARAM)(INT_PTR)lo, (LPARAM)(INT_PTR)hi); }
inline void getRange(HWND h, int& lo, int& hi) {
    const LRESULT r = SendMessageW(h, kGetRange, 0, 0);
    lo = (short)LOWORD(r);
    hi = (short)HIWORD(r);
}

inline float radius() { return 8.0f * kuro_ui::scale(); }
inline float trackSpan(float w) { return std::max(1.0f, w - 2.0f * radius()); }
inline float centreX(const State& s, float w, int pos) {
    const float t = (s.hi > s.lo) ? (float)(pos - s.lo) / (float)(s.hi - s.lo) : 0.0f;
    return radius() + t * trackSpan(w);
}
inline int posAt(const State& s, float w, float x) {
    const float t = std::clamp((x - radius()) / trackSpan(w), 0.0f, 1.0f);
    return s.lo + (int)std::lround(t * (float)(s.hi - s.lo));
}
inline void notify(HWND h, UINT code, int pos) {
    SendMessageW(GetParent(h), WM_HSCROLL, MAKEWPARAM(code, (WORD)(short)pos), (LPARAM)h);
}
inline float pointerX(LPARAM lp) { return (float)(short)LOWORD(lp); }
inline float width(HWND h) {
    RECT r = {};
    GetClientRect(h, &r);
    return (float)(r.right - r.left);
}

// Thin track with the part left of the thumb in the accent colour; round thumb with a small core
// that grows while hovered or dragged.
inline void paint(HWND h, HDC dc) {
    RECT r = {};
    GetClientRect(h, &r);
    const State* s = (const State*)GetWindowLongPtrW(h, GWLP_USERDATA);
    const bool dk = kuro_ui::isDark();
    const float k = kuro_ui::scale();
    const float w = (float)(r.right - r.left), hgt = (float)(r.bottom - r.top), cy = std::round(hgt * 0.5f);
    const float rad = radius();
    const float cx = s ? centreX(*s, w, s->pos) : rad;
    const bool enabled = IsWindowEnabled(h) != FALSE;
    // Hover eases in and out (see handleHoverMessages); while dragged the live look shows at once.
    const float live = enabled ? std::max(hoverAmount(h), s && s->dragging ? 1.0f : 0.0f) : 0.0f;

    Offscreen buffer(dc, (int)std::lround(w), (int)std::lround(hgt));
    kuro_ui::paintCard(buffer.mem, r);
    Gdiplus::Graphics g(buffer.mem);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    Gdiplus::Color trackCol = kuro_ui::mix(kuro_ui::switchOff(dk), kuro_ui::secondaryInk(dk), live);
    Gdiplus::Color fillCol = enabled ? kuro_ui::accent(dk) : kuro_ui::disabledText(dk);
    if (!enabled) trackCol = Gdiplus::Color(115, trackCol.GetRed(), trackCol.GetGreen(), trackCol.GetBlue());
    Gdiplus::Pen trackPen(trackCol, 4.0f * k);
    trackPen.SetStartCap(Gdiplus::LineCapRound);
    trackPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&trackPen, rad, cy, w - rad, cy);
    Gdiplus::Pen done(fillCol, 4.0f * k);
    done.SetStartCap(Gdiplus::LineCapRound);
    done.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&done, rad, cy, cx, cy);

    Gdiplus::SolidBrush thumb(fillCol);
    g.FillEllipse(&thumb, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    Gdiplus::SolidBrush core(kuro_ui::accentForeground(dk));
    const float ir = (2.5f + 0.5f * live) * k;
    g.FillEllipse(&core, cx - ir, cy - ir, ir * 2.0f, ir * 2.0f);
    g.Flush();   // GDI+ draws in batches: settle the canvas before it is copied over
    buffer.copyTo(0, 0);
}

inline LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    State* s = (State*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (handleHoverMessages(h, msg, wp, lp)) return hoverAnswer(msg);
    switch (msg) {
        case WM_NCCREATE:
            s = new State();
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)s);
            break;
        case WM_NCDESTROY:
            delete s;
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC dc = BeginPaint(h, &ps);
            paint(h, dc);
            if (GetFocus() == h) { RECT focus{}; GetClientRect(h, &focus); InflateRect(&focus, -1, -1); DrawFocusRect(dc, &focus); }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case kGetPos:
            return (LRESULT)(s ? s->pos : 0);
        case kGetRange:
            return s ? MAKELRESULT((WORD)(short)s->lo, (WORD)(short)s->hi) : 0;
        case kSetPos:
            if (s) {
                const int p = std::clamp((int)(INT_PTR)wp, s->lo, s->hi);
                if (p != s->pos) {
                    s->pos = p;
                    InvalidateRect(h, nullptr, FALSE);
                }
            }
            return 0;
        case kSetRange:
            if (s) {
                s->lo = (int)(INT_PTR)wp;
                s->hi = std::max(s->lo, (int)(INT_PTR)lp);
                s->pos = std::clamp(s->pos, s->lo, s->hi);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (s && s->dragging) {
                const int p = posAt(*s, width(h), pointerX(lp) - (float)s->grab);
                if (p != s->pos) notify(h, SB_THUMBTRACK, p);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!s) return 0;
            SetFocus(h);
            SetCapture(h);
            s->dragging = true;
            const float w = width(h), x = pointerX(lp), cx = centreX(*s, w, s->pos);
            if (std::fabs(x - cx) <= radius()) {
                s->grab = (int)std::lround(x - cx);
            } else {
                // Clicked on the track: jump there, then keep dragging.
                s->grab = 0;
                notify(h, SB_THUMBTRACK, posAt(*s, w, x));
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (s && s->dragging) {
                s->dragging = false;
                if (GetCapture() == h) ReleaseCapture();
                notify(h, SB_THUMBPOSITION, s->pos);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (s) {
                s->dragging = false;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (s) notify(h, ((short)HIWORD(wp) >= 0) ? SB_LINELEFT : SB_LINERIGHT, s->pos);
            return 0;
        case WM_KEYDOWN:
            if (!s) return 0;
            switch (wp) {
                case VK_LEFT:  notify(h, SB_LINELEFT, s->pos); return 0;
                case VK_RIGHT: notify(h, SB_LINERIGHT, s->pos); return 0;
                case VK_PRIOR: notify(h, SB_PAGELEFT, s->pos); return 0;
                case VK_NEXT:  notify(h, SB_PAGERIGHT, s->pos); return 0;
                case VK_HOME:  notify(h, SB_THUMBTRACK, s->lo); return 0;
                case VK_END:   notify(h, SB_THUMBTRACK, s->hi); return 0;
            }
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

inline void ensureClass() {
    static bool tried = false;
    if (tried) return;
    tried = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
}
} // namespace kuro_slider

// --- Drop-down list frame ----------------------------------------------------------------------------
// The pop-up list of a drop-down gets a hairline in the theme's border colour and a soft shadow instead
// of the raised system frame. The items themselves are painted by WM_DRAWITEM in settingsWndProc.
// The list is not a child window of its drop-down, so each list keeps a note of which one it belongs to.
static const wchar_t* const kComboProp = L"KuroCatCombo";

// After a click closed the list: the click made on the drop-down's own field, the one that chose a
// row, or the one made elsewhere. All of them leave the drop-down without the focus, as a click on
// empty space does; with the keyboard the focus stays where it is. Then the
// cursor is settled for where the pointer is now.
static void listClosedByClick(HWND list) {
    const HWND combo = (HWND)GetPropW(list, kComboProp);   // the list is not a child of its drop-down
    if (!combo) return;
    if (SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0) return;   // still open
    if (GetFocus() == combo) {
        if (HWND owner = GetParent(combo)) SetFocus(owner);
    }
    // The cursor was the list's while the list held the mouse. The pointer has not moved since and
    // nobody asks for a cursor until it does: ask the window under the pointer now, as a mouse move
    // would (only a window of this program; elsewhere the ordinary pointer).
    POINT cursor = {};
    GetCursorPos(&cursor);
    HWND under = WindowFromPoint(cursor);
    if (under && under != list && GetCurrentThreadId() == GetWindowThreadProcessId(under, nullptr)) {
        SendMessageW(under, WM_SETCURSOR, (WPARAM)under, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    } else {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }
}

// Whether the hand shows while a drop-down's list is open for a pointer at `pt` (screen coordinates):
// over the open list and over the drop-down's own field, nowhere beyond.
static bool listHandAt(HWND list, POINT pt) {
    RECT listRc = {}, field = {};
    GetWindowRect(list, &listRc);
    if (HWND combo = (HWND)GetPropW(list, kComboProp)) GetWindowRect(combo, &field);   // the whole dropped area while open
    return PtInRect(&listRc, pt) != FALSE || (field.right > field.left && PtInRect(&field, pt));
}

static LRESULT CALLBACK comboListWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const WNDPROC base = (WNDPROC)GetPropW(h, kBaseProcProp);
    if (msg == WM_MOUSEMOVE) {
        // While the list is open it holds the mouse, so every movement of the pointer reaches this
        // window wherever the pointer is. The cursor is made to follow the pointer here, so it does not
        // depend on which window the system asks through WM_SETCURSOR: the hand over the open list and
        // the drop-down's field, the ordinary pointer beyond.
        const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
        POINT pt = {};
        GetCursorPos(&pt);
        SetCursor(LoadCursorW(nullptr, listHandAt(h, pt) ? IDC_HAND : IDC_ARROW));
        return res;
    }
    if (msg == WM_SETCURSOR) {
        // While the list is open it holds the pointer and is asked about the cursor wherever that is;
        // before this was answered, the hand stayed on after the pointer had left.
        POINT pt = {};
        GetCursorPos(&pt);
        SetCursor(LoadCursorW(nullptr, listHandAt(h, pt) ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
        // While the list is open it holds the pointer, so the clicks that reach nothing else end here:
        // on the drop-down's field, on a row, or anywhere beyond.
        const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
        listClosedByClick(h);
        return res;
    }
    if (msg == WM_NCPAINT && g_app) {
        DefWindowProcW(h, msg, wp, lp);   // validates the frame so nothing flickers
        HDC dc = GetWindowDC(h);
        if (dc) {
            RECT frame = {};
            GetWindowRect(h, &frame);
            const POINT origin = { frame.left, frame.top };
            RECT client = {};
            GetClientRect(h, &client);
            MapWindowPoints(h, nullptr, (POINT*)&client, 2);
            OffsetRect(&frame, -origin.x, -origin.y);
            OffsetRect(&client, -origin.x, -origin.y);
            ExcludeClipRect(dc, frame.left + 1, frame.top + 1, frame.right - 1, frame.bottom - 1);
            const bool dk = kuro_ui::isDark();
            HBRUSH fill = CreateSolidBrush(kuro_ui::cardBg(dk).ToCOLORREF());
            HBRUSH line = CreateSolidBrush(kuro_ui::border(dk).ToCOLORREF());
            FillRect(dc, &frame, fill);
            FrameRect(dc, &frame, line);
            DeleteObject(fill);
            DeleteObject(line);
            ReleaseDC(h, dc);
        }
        return 0;
    }
    if (msg == WM_NCDESTROY && base) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)base);
    return base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

static std::wstring comboItemText(HWND combo, int index) {
    const LRESULT len = SendMessageW(combo, CB_GETLBTEXTLEN, (WPARAM)index, 0);
    if (len <= 0) return std::wstring();
    std::wstring s((size_t)len + 1, L'\0');
    SendMessageW(combo, CB_GETLBTEXT, (WPARAM)index, (LPARAM)s.data());
    s.resize((size_t)len);
    return s;
}

// The closed field, painted whole and offscreen: tinted background, one hairline with rounded corners,
// the selected text, the arrow. An owner-drawn CBS_DROPDOWNLIST would draw its own raised frame and arrow
// button and only hand the text area to WM_DRAWITEM, so the stock painting is skipped entirely (see
// comboWndProc): a field drawn on top of it ended up inside the system chrome, and the chrome flashed
// on screen for a moment before being covered.
static void paintCombo(HWND h, HDC dc) {
    AppState* app = g_app;
    if (!app) return;
    RECT win = {};
    GetWindowRect(h, &win);
    // The whole control: its window rect is the closed field (field row plus the system frame around it);
    // the drop-down list is a separate window.
    const float w = (float)(win.right - win.left);
    const float hgt = (float)(win.bottom - win.top);
    if (w <= 0.0f || hgt <= 0.0f) return;
    const bool dk = app->settingsDark;
    const float k = kuro_ui::scale();
    const bool enabled = IsWindowEnabled(h) != FALSE;
    const bool active = enabled && (GetFocus() == h || SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0) != 0);
    const float t = enabled ? hoverAmount(h) : 0.0f;   // hover eases in and out

    Offscreen buffer(dc, (int)std::lround(w), (int)std::lround(hgt));
    // The card colour goes everywhere first: it is what shows outside the field's rounded corners.
    RECT field = { 0, 0, (LONG)std::lround(w), (LONG)std::lround(hgt) };
    kuro_ui::paintCard(buffer.mem, field);

    Gdiplus::Graphics g(buffer.mem);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath p;
    addGdipRoundedRect(p, 0.5f, 0.5f, w - 1.0f, hgt - 1.0f, 7.0f * k);
    // Inside the hairline the field takes the hover tint, so the corners stay the card's colour.
    Gdiplus::SolidBrush fieldFill(kuro_ui::mix(kuro_ui::cardBg(dk), kuro_ui::surfaceHover(dk), t));
    g.FillPath(&fieldFill, &p);
    // Border: firm while focused or open; otherwise it firms up a step under the pointer.
    Gdiplus::Color lineCol = kuro_ui::mix(kuro_ui::border(dk), kuro_ui::borderHover(dk), t);
    if (active) lineCol = kuro_ui::ink(dk);
    Gdiplus::Pen line(lineCol, 1.0f);
    g.DrawPath(&line, &p);
    kuro_ui::drawChevron(g, w - 15.0f * k, hgt * 0.5f, enabled ? kuro_ui::mix(kuro_ui::secondaryInk(dk), kuro_ui::ink(dk), t) : kuro_ui::disabledText(dk));

    std::wstring txt;
    const LRESULT sel = SendMessageW(h, CB_GETCURSEL, 0, 0);
    if (sel >= 0) txt = comboItemText(h, (int)sel);
    RECT trc = { (LONG)std::lround(10.0f * k), 0, (LONG)std::lround(w - 26.0f * k), (LONG)std::lround(hgt) };
    g.Flush();   // GDI+ draws in batches: settle the canvas before GDI draws on it and it is copied over
    kuro_ui::drawLabel(buffer.mem, app->settingsFont, txt, trc, (enabled ? kuro_ui::ink(dk) : kuro_ui::disabledText(dk)).ToCOLORREF());
    buffer.copyTo(0, 0);
}

// Paints the closed field whole, over whatever the stock control may have just drawn there.
static void repaintComboField(HWND h) {
    HDC dc = GetWindowDC(h);
    if (dc) {
        paintCombo(h, dc);
        ReleaseDC(h, dc);
    }
}

static LRESULT CALLBACK comboWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const WNDPROC base = (WNDPROC)GetPropW(h, kBaseProcProp);
    if (msg == WM_MOUSELEAVE && handleHoverMessages(h, msg, wp, lp)) {
        // The control tracks the pointer for its own purposes: let it see the message too.
        return base ? CallWindowProcW(base, h, msg, wp, lp) : 0;
    }
    if (handleHoverMessages(h, msg, wp, lp)) return hoverAnswer(msg);
    switch (msg) {
        case WM_PAINT: {
            // The field is painted in one go by paintCombo(); the stock painting is skipped (see there).
            PAINTSTRUCT ps = {};
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            repaintComboField(h);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_NCPAINT: {
            // Validate the frame without letting the stock frame be drawn, then paint the field.
            HDC dc = GetDCEx(h, (HRGN)wp == (HRGN)1 ? nullptr : (HRGN)wp, DCX_WINDOW | DCX_INTERSECTRGN | DCX_VALIDATE | DCX_LOCKWINDOWUPDATE);
            if (dc) ReleaseDC(h, dc);
            repaintComboField(h);
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            // The border colour depends on focus, so the field has to be repainted when focus moves.
            const LRESULT res = base ? CallWindowProcW(base, h, msg, wp, lp) : 0;
            InvalidateRect(h, nullptr, FALSE);
            return res;
        }
        case WM_NCDESTROY:
            if (base) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)base);
            break;
    }
    return base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

static void frameComboList(HWND combo) {
    COMBOBOXINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetComboBoxInfo(combo, &info) || !info.hwndList) return;
    HWND list = info.hwndList;
    SetWindowLongPtrW(list, GWL_STYLE, GetWindowLongPtrW(list, GWL_STYLE) | WS_BORDER);
    SetWindowLongPtrW(list, GWL_EXSTYLE, GetWindowLongPtrW(list, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE));
    SetClassLongPtrW(list, GCL_STYLE, GetClassLongPtrW(list, GCL_STYLE) | CS_DROPSHADOW);
    SetWindowPos(list, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SetPropW(list, kComboProp, (HANDLE)combo);
    subclassControl(list, comboListWndProc);
}

// Sizes a drop-down's list to what it holds: whole rows, and a scroll bar beyond a maximum. The height
// a drop-down is created with is only the ceiling for its list (see addCtrl); the height set here is
// the one the list opens with. Measured on this control: the list gets
// floor((height - field - 2) / row) rows, field being the item height of the closed part.
static void fitDropDownList(HWND combo) {
    if (SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0) return;   // not while it is open
    const int rows = (int)SendMessageW(combo, CB_GETCOUNT, 0, 0);
    const int rowH = std::max(1, (int)SendMessageW(combo, CB_GETITEMHEIGHT, 0, 0));
    const int field = (int)SendMessageW(combo, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
    const int maxRows = 8;
    const int shown = std::clamp(rows, 1, maxRows);
    const int height = field + shown * rowH + 2 + (rowH - 1);   // the last term: slack below one more row
    RECT wr = {};
    GetWindowRect(combo, &wr);
    const int width = std::max(1L, wr.right - wr.left);
    SetWindowPos(combo, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    // Resized, a closed drop-down keeps the new height as the height of its window, which would cover
    // the rows below it. Announcing the height of the field again makes the window go back to the
    // closed size; the new height stays with the list (measured on this control).
    SendMessageW(combo, CB_SETITEMHEIGHT, (WPARAM)-1, (LPARAM)field);
}

// True for a control that lies on the content card (between the tab bar and the footer line). It asks
// for the control's real position: the rcItem an owner-drawn button gets is relative to the button
// itself and says nothing about where the button lies.
static bool onSettingsCard(HWND ctl) {
    AppState* app = g_app;
    HWND win = ctl ? GetParent(ctl) : nullptr;
    if (!app || !win) return false;
    RECT cr = {};
    GetWindowRect(ctl, &cr);
    MapWindowPoints(nullptr, win, (POINT*)&cr, 2);
    RECT rc = {};
    GetClientRect(win, &rc);
    const float k = kuro_ui::scale();
    return cr.top >= std::lround(106.0f * k) && cr.bottom <= rc.bottom - std::lround(58.0f * k);
}

// The colour behind a control of the settings window: the card, or the window colour outside it.
static COLORREF settingsSurfaceColor(HWND ctl, bool dk) {
    if (onSettingsCard(ctl)) return kuro_ui::cardBg(dk).ToCOLORREF();
    return dk ? RGB(24, 24, 26) : RGB(255, 255, 255);
}

// --- Text labels --------------------------------------------------------------------------------------
// A stock static draws in two steps: it erases its box, then draws the text. While a tab appears that
// shows as a blink. The label keeps its text, font and accessible role and draws itself in one step.
static void drawLabelControl(HWND h) {
    PAINTSTRUCT ps = {};
    HDC screen = BeginPaint(h, &ps);
    HWND parent = GetParent(h);
    if (parent) {
        RECT r = {};
        GetClientRect(h, &r);
        Offscreen buffer(screen, r.right - r.left, r.bottom - r.top);
        // The window says what lies behind the label and in which colour the text goes (the same
        // WM_CTLCOLORSTATIC answer the stock control got).
        HBRUSH bg = (HBRUSH)SendMessageW(parent, WM_CTLCOLORSTATIC, (WPARAM)buffer.mem, (LPARAM)h);
        if (bg) FillRect(buffer.mem, &r, bg);
        const LONG style = (LONG)GetWindowLongPtrW(h, GWL_STYLE);
        UINT flags = DT_SINGLELINE | DT_TOP;                       // the stock label starts at the top too
        switch (style & SS_TYPEMASK) {
            case SS_CENTER: flags |= DT_CENTER; break;
            case SS_RIGHT:  flags |= DT_RIGHT;  break;
            default:        flags |= DT_LEFT;   break;
        }
        const DWORD ellipsis = (DWORD)style & SS_ELLIPSISMASK;
        if (ellipsis) flags |= DT_EDITCONTROL | ((ellipsis == SS_PATHELLIPSIS) ? DT_PATH_ELLIPSIS : DT_END_ELLIPSIS);
        if (style & SS_NOPREFIX) flags |= DT_NOPREFIX;
        wchar_t txt[512] = {};
        GetWindowTextW(h, txt, 511);
        HGDIOBJ oldF = SelectObject(buffer.mem, (HGDIOBJ)SendMessageW(h, WM_GETFONT, 0, 0));
        DrawTextW(buffer.mem, txt, -1, &r, flags);
        if (oldF) SelectObject(buffer.mem, oldF);
        buffer.copyTo(0, 0);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK labelWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const WNDPROC base = (WNDPROC)GetPropW(h, kBaseProcProp);
    switch (msg) {
        case WM_PAINT:
            drawLabelControl(h);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_NCDESTROY:
            if (base) SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)base);
            break;
    }
    return base ? CallWindowProcW(base, h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

// --- Applying it to the controls showSettingsWindow() just created -----------------------------------
static HBRUSH g_settingsCardBrush = nullptr;   // background of the drop-down lists, colour of the content card

static BOOL CALLBACK restyleSettingsControl(HWND h, LPARAM) {
    if (isSwitchControl(h)) {
        subclassControl(h, switchWndProc);
        return TRUE;
    }
    if (buttonType(h) == BS_OWNERDRAW) {
        // Buttons and tabs are painted by WM_DRAWITEM; they only need the hover flag.
        subclassControl(h, hoverWndProc);
        return TRUE;
    }
    wchar_t cls[16] = {};
    GetClassNameW(h, cls, 16);
    if (wcscmp(cls, L"Static") == 0) {
        subclassControl(h, labelWndProc);
        return TRUE;
    }
    if (wcscmp(cls, L"ComboBox") == 0) {
        // The closed control is the field row plus the system frame around it. Size the row so the closed
        // control is exactly as tall as the 24 px buttons beside it (measure the frame, so this holds at any
        // scale); the rows of the open list get their own comfortable height.
        const LONG buttonH = std::lround(24.0f * kuro_ui::scale());
        SendMessageW(h, CB_SETITEMHEIGHT, (WPARAM)-1, (LPARAM)buttonH);
        RECT wr = {};
        GetWindowRect(h, &wr);
        const LONG frame = std::max(0L, (wr.bottom - wr.top) - buttonH);
        SendMessageW(h, CB_SETITEMHEIGHT, (WPARAM)-1, (LPARAM)std::max(8L, buttonH - frame));
        SendMessageW(h, CB_SETITEMHEIGHT, 0, (LPARAM)std::lround(26.0f * kuro_ui::scale()));
        subclassControl(h, comboWndProc);
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        frameComboList(h);
        fitDropDownList(h);
        g_settingsDropDowns.push_back(h);
    }
    return TRUE;
}

static void restyleSettingsControls(HWND win) {
    g_settingsDropDowns.clear();   // the window's controls are made anew every time it opens
    EnumChildWindows(win, restyleSettingsControl, 0);
    measureSwitchColumns(win);   // once every control exists: the columns depend on all the labels
}

namespace settings_ui {
enum CtrlId : int {
    ID_COAT_COMBO = 2001,
    ID_BTN_IMPORT_SKIN,
    ID_BTN_DEL_SKIN,
    ID_BTN_BATCH_SKINS,
    ID_EYE_COMBO,
    ID_KB_COMBO,
    ID_BTN_IMPORT_KB,
    ID_BTN_DEL_KB,
    ID_CHK_MARQUEE,
    ID_MARQUEE_MODE_COMBO,
    ID_SCALE_SCROLL,
    ID_SCALE_VAL,
    ID_ROT_SCROLL,
    ID_ROT_VAL,
    ID_BTN_RESET_ROT,
    ID_CHK_FLIP,
    ID_CHK_OUTLINE,
    ID_BTN_OUTLINE_PRESET_0,
    ID_BTN_OUTLINE_PRESET_1,
    ID_BTN_OUTLINE_PRESET_2,
    ID_BTN_OUTLINE_PRESET_3,
    ID_BTN_OUTLINE_PRESET_4,
    ID_BTN_OUTLINE_CUSTOM,
    ID_BTN_RESET_POS,
    ID_CHK_ALWAYS_HUNT,
    ID_GAMEPAD_COMBO,
    ID_CHK_LEVEL_KEYBOARD,
    ID_TABLET_COMBO,
    ID_KEY_SOUND_COMBO,
    ID_PURR_MODE_COMBO,
    ID_SOUND_VOLUME_SLIDER,
    ID_SOUND_VOLUME_VAL,
    ID_CHK_TOPMOST,
    ID_CHK_AUTOHIDE_FS,
    ID_CHK_AUTO_HEADPHONES,
    ID_CHK_CLICKTHROUGH,
    ID_CHK_AUTOSTART,
    ID_CHK_RUN_ADMIN,
    ID_BTN_RELAUNCH_ADMIN,
    ID_OBS_COMBO,
    ID_CHK_OBS_HIDE,
    ID_LANG_COMBO,
    ID_BTN_TOGGLE_DETAILS,
    ID_CHK_KEY_BADGES,
    ID_CHK_MOUSE_BADGES,
    ID_CHK_KEY_LEGENDS,
    ID_CHK_SKIN_SWAP,
    ID_TYPING_LIMB_COMBO,
    ID_CHK_DRAG_ANIM,
    ID_CHK_ANGER,
    ID_CHK_PET_INTERACTION,
    ID_BTN_WEBSITE,
    ID_BTN_WORKSHOP,
    ID_BTN_GITHUB,
    ID_BTN_OPEN_SKINS_DIR,
    ID_TAB_0,
    ID_TAB_1,
    ID_TAB_2,
    ID_HEADER_SUB
};

static Gdiplus::Bitmap* getRewardQrBitmap() {
    static Gdiplus::Bitmap* bmp = []() -> Gdiplus::Bitmap* {
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, kuro_reward::kRewardQrPngSize);
        if (!hMem) return nullptr;
        void* ptr = GlobalLock(hMem);
        if (ptr) { std::memcpy(ptr, kuro_reward::kRewardQrPng, kuro_reward::kRewardQrPngSize); GlobalUnlock(hMem); }
        IStream* stream = nullptr;
        if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream)) || !stream) { GlobalFree(hMem); return nullptr; }
        Gdiplus::Bitmap* out = Gdiplus::Bitmap::FromStream(stream);
        stream->Release();
        if (!out || out->GetLastStatus() != Gdiplus::Ok) { delete out; return nullptr; }
        return out;
    }();
    return bmp;
}

bool isWindowsDarkMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    DWORD val = 1, sz = sizeof(val);
    bool dark = (RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr, (LPBYTE)&val, &sz) == ERROR_SUCCESS && val == 0);
    RegCloseKey(hKey);
    return dark;
}

void applyDwmDarkTitleBar(HWND hwnd, bool dark) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using Fn = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (fn) {
        BOOL v = dark ? TRUE : FALSE;
        // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win10 2004+ / Win11); 19 = older Win10 1903/1909
        if (FAILED(fn(hwnd, 20, &v, sizeof(v)))) fn(hwnd, 19, &v, sizeof(v));
    }
    FreeLibrary(dwm);
}

void rebuildCombosAndSync(AppState& app) {
    HWND hwnd = app.settingsWnd;
    if (!hwnd) return;
    app.settingsUpdating = true;
    const int lang = app.settings.language;
    auto tr = [&](const wchar_t* zh, const wchar_t* eng, const wchar_t* ru) -> const wchar_t* { return pickLang(lang, zh, eng, ru); };

    // Coat / Skin combo (4 built-in + imported)
    HWND coatCb = GetDlgItem(hwnd, ID_COAT_COMBO);
    if (coatCb) {
        SendMessageW(coatCb, CB_RESETCONTENT, 0, 0);
        const wchar_t* builtins[4] = {
            tr(L"\u7ECF\u5178\u5C0F\u9ED1\u732B", L"Classic Black Cat", L"Классический чёрный кот"),
            tr(L"\u6316\u7164\u66B9\u7F57\u732B", L"Siamese Cat", L"Сиамский кот"),
            tr(L"\u7F8E\u77ED\u94F6\u864E\u6591", L"Silver Tabby Shorthair", L"Серебристый табби с белым"),
            tr(L"\u6A58\u767D\u732B", L"Orange & White Cat", L"Рыже-белый кот")
        };
        for (int i = 0; i < 4; ++i) SendMessageW(coatCb, CB_ADDSTRING, 0, (LPARAM)builtins[i]);
        int sel = std::clamp((int)app.settings.coatTheme, 0, 3);
        for (size_t i = 0; i < app.skins.skins.size(); ++i) {
            SendMessageW(coatCb, CB_ADDSTRING, 0, (LPARAM)utf8ToWide(app.skins.displayName(app.skins.skins[i])).c_str());
            if (!app.settings.customSkin.empty() && app.skins.skins[i].id == app.settings.customSkin) {
                sel = 4 + (int)i;
            }
        }
        SendMessageW(coatCb, CB_SETCURSEL, (WPARAM)sel, 0);
        bool hasCustom = !app.settings.customSkin.empty() && app.skins.find(app.settings.customSkin) != nullptr;
        if (HWND hDel = GetDlgItem(hwnd, ID_BTN_DEL_SKIN)) {
            EnableWindow(hDel, hasCustom ? TRUE : FALSE);
            InvalidateRect(hDel, nullptr, TRUE);
        }
        if (HWND hBatch = GetDlgItem(hwnd, ID_BTN_BATCH_SKINS)) {
            size_t cnt = app.skins.skins.size();
            std::wstring label = cnt > 0
                ? (lang == UI_LANG_EN ? (L"Manage (" + std::to_wstring(cnt) + L")...")
                   : lang == UI_LANG_RU ? (L"Скины (" + std::to_wstring(cnt) + L")...")
                      : (L"\u6279\u91CF\u7BA1\u7406 (" + std::to_wstring(cnt) + L")\u2026"))
                : std::wstring(tr(L"\u6279\u91CF\u7BA1\u7406\u2026", L"Manage...", L"Скины..."));
            SetWindowTextW(hBatch, label.c_str());
            InvalidateRect(hBatch, nullptr, TRUE);
        }
        if (HWND hSub = GetDlgItem(hwnd, ID_HEADER_SUB)) {
            std::wstring activeName = localizedSkinName(lang, activeSkin(app));
            size_t cnt = app.skins.skins.size();
            std::wstring sub = cnt > 0
                ? (lang == UI_LANG_EN ? (L"Active: " + activeName + L" \u00B7 " + std::to_wstring(cnt) + L" imported")
                   : lang == UI_LANG_RU ? (L"Текущий: " + activeName + L" \u00B7 импортировано: " + std::to_wstring(cnt))
                      : (L"\u5F53\u524D\u76AE\u80A4\uFF1A" + activeName + L" \u00B7 \u5DF2\u5BFC\u5165 " + std::to_wstring(cnt) + L" \u6B3E"))
                : (lang == UI_LANG_EN ? (L"Active: " + activeName)
                   : lang == UI_LANG_RU ? (L"Текущий: " + activeName)
                      : (L"\u5F53\u524D\u76AE\u80A4\uFF1A" + activeName));
            SetWindowTextW(hSub, sub.c_str());
        }
    }

    // Eye combo (6 colors)
    HWND eyeCb = GetDlgItem(hwnd, ID_EYE_COMBO);
    if (eyeCb) {
        SendMessageW(eyeCb, CB_RESETCONTENT, 0, 0);
        const wchar_t* eyes[6] = {
            tr(L"\u8367\u5149\u9EC4\u7EFF", L"Neon Chartreuse", L"Неоновый шартрёз"),
            tr(L"\u66B9\u7F57\u5B9D\u77F3\u84DD", L"Siamese Ice Blue", L"Сиамский ледяной голубой"),
            tr(L"\u7425\u73C0\u91D1\u77B3", L"Warm Amber", L"Тёплый янтарь"),
            tr(L"\u51B0\u6676\u6D45\u84DD", L"Ice Cyan", L"Ледяной циан"),
            tr(L"\u67D4\u548C\u7425\u73C0", L"Soft Amber", L"Мягкий янтарь"),
            tr(L"\u6DE1\u91D1\u9752\u7EFF", L"Golden Hazel", L"Золотисто-ореховый")
        };
        for (int i = 0; i < 6; ++i) SendMessageW(eyeCb, CB_ADDSTRING, 0, (LPARAM)eyes[i]);
        SendMessageW(eyeCb, CB_SETCURSEL, (WPARAM)std::clamp((int)app.settings.eyeTheme, 0, 5), 0);
    }

    // Keyboard combo (3 built-in + imported)
    app.kbLibrary.reload();
    HWND kbCb = GetDlgItem(hwnd, ID_KB_COMBO);
    if (kbCb) {
        SendMessageW(kbCb, CB_RESETCONTENT, 0, 0);
        const wchar_t* kbs[3] = {
            tr(L"\u7ECF\u5178\u5976\u767D\u6696\u9EC4", L"Classic Milk White", L"Классическая молочно-белая"),
            tr(L"\u6697\u591C\u6781\u5BA2\u9ED1", L"Midnight Hacker Black", L"Чёрная «Полночный хакер»"),
            tr(L"\u590D\u53E4\u5976\u6CB9\u7070", L"Retro Cream Gray", L"Ретро кремово-серая")
        };
        for (int i = 0; i < 3; ++i) SendMessageW(kbCb, CB_ADDSTRING, 0, (LPARAM)kbs[i]);
        int sel = (int)app.settings.keyboardTheme;
        for (size_t i = 0; i < app.kbLibrary.skins.size(); ++i) {
            SendMessageW(kbCb, CB_ADDSTRING, 0, (LPARAM)utf8ToWide(app.kbLibrary.skins[i].name).c_str());
            if (!app.settings.customKeyboard.empty() && app.kbLibrary.skins[i].id == app.settings.customKeyboard) {
                sel = 3 + (int)i;
            }
        }
        SendMessageW(kbCb, CB_SETCURSEL, (WPARAM)sel, 0);
        bool hasCustomKb = !app.settings.customKeyboard.empty() && app.kbLibrary.find(app.settings.customKeyboard) != nullptr;
        if (HWND hDelKb = GetDlgItem(hwnd, ID_BTN_DEL_KB)) {
            EnableWindow(hDelKb, hasCustomKb ? TRUE : FALSE);
            InvalidateRect(hDelKb, nullptr, TRUE);
        }
    }

    // Scale & Rotation sliders
    int scalePct = std::clamp((int)std::lround(app.settings.scale * 100.0f), 45, 250);
    kuro_slider::setPos(GetDlgItem(hwnd, ID_SCALE_SCROLL), scalePct);
    wchar_t sBuf[32] = {};
    swprintf_s(sBuf, L"%d%%", scalePct);
    SetWindowTextW(GetDlgItem(hwnd, ID_SCALE_VAL), sBuf);

    int rotDeg = std::clamp((int)std::lround(app.settings.rotationDeg), -180, 180);
    kuro_slider::setPos(GetDlgItem(hwnd, ID_ROT_SCROLL), rotDeg);
    wchar_t rBuf[32] = {};
    swprintf_s(rBuf, L"%d\u00B0", rotDeg);
    SetWindowTextW(GetDlgItem(hwnd, ID_ROT_VAL), rBuf);

    // Unified sound volume slider
    int soundVol = std::clamp(app.settings.keySoundVolume, 0, 100);
    HWND volSl = GetDlgItem(hwnd, ID_SOUND_VOLUME_SLIDER);
    kuro_slider::setPos(volSl, soundVol);
    bool anySound = (app.settings.keySoundProfile != 0 || app.settings.purrMode != 0);
    if (volSl) {
        EnableWindow(volSl, anySound ? TRUE : FALSE);
        InvalidateRect(volSl, nullptr, FALSE);
    }
    wchar_t vBuf[32] = {};
    swprintf_s(vBuf, L"%d%%", soundVol);
    SetWindowTextW(GetDlgItem(hwnd, ID_SOUND_VOLUME_VAL), vBuf);

    auto setChk = [&](int id, bool v) {
        if (HWND h = GetDlgItem(hwnd, id)) SendMessageW(h, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0);
    };
    setChk(ID_CHK_MARQUEE, app.settings.keyboardMarquee);
    if (HWND mqCb = GetDlgItem(hwnd, ID_MARQUEE_MODE_COMBO)) {
        int mqIdx = (app.settings.marqueeMode == 3) ? 0 : (std::clamp(app.settings.marqueeMode, 0, 2) + 1);
        SendMessageW(mqCb, CB_SETCURSEL, (WPARAM)mqIdx, 0);
        EnableWindow(mqCb, app.settings.keyboardMarquee ? TRUE : FALSE);
        InvalidateRect(mqCb, nullptr, FALSE);
    }
    setChk(ID_CHK_FLIP, app.settings.flipHorizontal);
    setChk(ID_CHK_LEVEL_KEYBOARD, app.settings.levelKeyboard);
    setChk(ID_CHK_OUTLINE, app.settings.whiteOutline);
    for (int sid = ID_BTN_OUTLINE_PRESET_0; sid <= ID_BTN_OUTLINE_CUSTOM; ++sid) {
        if (HWND sw = GetDlgItem(hwnd, sid)) {
            EnableWindow(sw, app.settings.whiteOutline ? TRUE : FALSE);
            InvalidateRect(sw, nullptr, FALSE);
        }
    }
    setChk(ID_CHK_AUTO_HEADPHONES, app.settings.autoHeadphonesOnMusic);
    setChk(ID_CHK_ALWAYS_HUNT, app.settings.alwaysHunt);
    setChk(ID_CHK_TOPMOST, app.settings.alwaysOnTop);
    setChk(ID_CHK_AUTOHIDE_FS, app.settings.autoHideFullscreen);
    setChk(ID_CHK_CLICKTHROUGH, app.settings.fullClickThrough);
    setChk(ID_CHK_AUTOSTART, isAutoStartEnabled());
    setChk(ID_CHK_RUN_ADMIN, app.settings.runAsAdmin);
    setChk(ID_CHK_OBS_HIDE, app.settings.obsHideDesktop);
    EnableWindow(GetDlgItem(hwnd, ID_CHK_OBS_HIDE), app.settings.obsCaptureMode == 1);
    EnableWindow(GetDlgItem(hwnd, ID_BTN_RELAUNCH_ADMIN), !app.isElevated);

    // Detail disclosure switches
    setChk(ID_CHK_KEY_BADGES, app.settings.showKeyBadges);
    setChk(ID_CHK_MOUSE_BADGES, app.settings.showMouseBadges);
    setChk(ID_CHK_KEY_LEGENDS, app.settings.showKeyLegends);
    setChk(ID_CHK_SKIN_SWAP, app.settings.skinSwapAnimation);
    setChk(ID_CHK_DRAG_ANIM, app.settings.enableDragAnimation);
    setChk(ID_CHK_ANGER, app.settings.enableAnger);
    setChk(ID_CHK_PET_INTERACTION, app.settings.petInteraction);
    {
        int limbIdx = (app.settings.footEasterEgg && app.settings.tailEasterEgg) ? 0
            : (app.settings.footEasterEgg ? 1 : (app.settings.tailEasterEgg ? 2 : 3));
        SendMessageW(GetDlgItem(hwnd, ID_TYPING_LIMB_COMBO), CB_SETCURSEL, (WPARAM)limbIdx, 0);
    }
    if (HWND detBtn = GetDlgItem(hwnd, ID_BTN_TOGGLE_DETAILS)) {
        const wchar_t* txt = app.settingsDetailsExpanded
            ? tr(L"\u52A8\u4F5C\u4E0E\u6C14\u6CE1\u7EC6\u8282\u5FAE\u8C03\uFF08\u70B9\u51FB\u6536\u8D77\uFF09  \u25BE",
                 L"Animation & Bubble Details (Click to collapse)  \u25BE",
                 L"Детали анимации и подсказок (свернуть)  \u25BE")
            : tr(L"\u52A8\u4F5C\u4E0E\u6C14\u6CE1\u7EC6\u8282\u5FAE\u8C03\uFF08\u6C14\u6CE1\u5B57\u7B26 / \u5C3E\u5DF4\u6253\u5B57 / \u6323\u624E\u4E0E\u751F\u6C14\u8868\u60C5\uFF09  \u25B8",
                 L"Animation & Bubble Details (Legends / Tail / Drag / Anger)  \u25B8",
                 L"Детали анимации (символы / хвост / за шкирку / злость)  \u25B8");
        SetWindowTextW(detBtn, txt);
        InvalidateRect(detBtn, nullptr, TRUE);
    }

    SendDlgItemMessageW(hwnd, ID_GAMEPAD_COMBO, CB_SETCURSEL, app.settings.gamepad.mode, 0);
    SendMessageW(GetDlgItem(hwnd, ID_TABLET_COMBO), CB_SETCURSEL, (WPARAM)app.settings.tabletMode, 0);
    SendMessageW(GetDlgItem(hwnd, ID_KEY_SOUND_COMBO), CB_SETCURSEL, (WPARAM)app.settings.keySoundProfile, 0);
    SendMessageW(GetDlgItem(hwnd, ID_PURR_MODE_COMBO), CB_SETCURSEL, (WPARAM)app.settings.purrMode, 0);
    SendMessageW(GetDlgItem(hwnd, ID_OBS_COMBO), CB_SETCURSEL, (WPARAM)app.settings.obsCaptureMode, 0);
    SendMessageW(GetDlgItem(hwnd, ID_LANG_COMBO), CB_SETCURSEL, (WPARAM)std::clamp(app.settings.language, 0, 2), 0);

    // The skin and keyboard lists change in length: every list is sized to what it holds now.
    for (HWND c : g_settingsDropDowns) fitDropDownList(c);

    app.settingsUpdating = false;
}
} // namespace settings_ui

void showSettingsWindow(AppState& app);
void showChangelogWindow(AppState& app);
static void fillGamepadSettings(HWND combo,int lang);

void refreshSettingsWindow(AppState& app) {
    if (app.settingsWnd && IsWindow(app.settingsWnd)) {
        settings_ui::rebuildCombosAndSync(app);
    }
}

void switchSettingsTab(AppState& app, int tab) {
    app.settingsTab = std::clamp(tab, 0, 2);
    HWND win = (app.settingsWnd && IsWindow(app.settingsWnd)) ? app.settingsWnd : nullptr;
    const UINT redraw = (win && IsWindowVisible(win)) ? SWP_NOREDRAW : 0;
    const bool showDetails = (app.settingsTab == 1 && app.settingsDetailsExpanded);

    // Resize window height smoothly when Tab 1 details card expands/collapses
    if (win) {
        const float k = app.settingsScale > 0.1f ? app.settingsScale : 1.0f;
        auto px = [&](int v) { return (int)std::lround(v * k); };
        const int targetClientW = px(520);
        const int targetClientH = px(showDetails ? 706 : 536);
        RECT curClient = {};
        GetClientRect(win, &curClient);
        if (curClient.right != targetClientW || curClient.bottom != targetClientH) {
            RECT wr = {};
            GetWindowRect(win, &wr);
            DWORD st = (DWORD)GetWindowLongW(win, GWL_STYLE);
            DWORD ex = (DWORD)GetWindowLongW(win, GWL_EXSTYLE);
            RECT adj = { 0, 0, targetClientW, targetClientH };
            AdjustWindowRectEx(&adj, st, FALSE, ex);
            int nw = adj.right - adj.left, nh = adj.bottom - adj.top;
            int ny = wr.top;
            RECT work = {};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            if (ny + nh > work.bottom - 12) ny = std::max((int)work.top + 8, (int)work.bottom - 12 - nh);
            SetWindowPos(win, nullptr, wr.left, ny, nw, nh, SWP_NOZORDER | SWP_NOACTIVATE | redraw);
            const int footerY = targetClientH - px(40);
            for (HWND fc : app.settingsFooterCtrls) {
                if (fc && IsWindow(fc)) {
                    RECT fr = {};
                    GetWindowRect(fc, &fr);
                    MapWindowPoints(nullptr, win, (POINT*)&fr, 2);
                    SetWindowPos(fc, nullptr, fr.left, footerY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | redraw);
                }
            }
        }
    }

    for (int t = 0; t < 3; ++t) {
        const UINT cmd = (t == app.settingsTab) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        for (HWND c : app.settingsTabCtrls[t]) {
            if (c && IsWindow(c)) {
                SetWindowPos(c, nullptr, 0, 0, 0, 0, cmd | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | redraw);
            }
        }
    }
    {
        const UINT cmd = showDetails ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        for (HWND c : app.settingsDetailCtrls) {
            if (c && IsWindow(c)) {
                SetWindowPos(c, nullptr, 0, 0, 0, 0, cmd | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | redraw);
            }
        }
    }
    if (win) {
        for (int id : { settings_ui::ID_TAB_0, settings_ui::ID_TAB_1, settings_ui::ID_TAB_2 }) {
            if (HWND tb = GetDlgItem(win, id)) InvalidateRect(tb, nullptr, redraw ? FALSE : TRUE);
        }
        if (redraw) {
            RedrawWindow(win, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        } else {
            InvalidateRect(win, nullptr, TRUE);
        }
    }
}

static void addGdipRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min(r * 2.0f, std::min(w, h));
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

LRESULT CALLBACK settingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* app = g_app;
    switch (msg) {
        case WM_ERASEBKGND:
            // WM_PAINT draws the whole window in one step. Erasing first and drawing afterwards left the
            // tab bar, the card and its border missing for a moment whenever the window repainted.
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC screen = BeginPaint(hwnd, &ps);
            if (app) {
                float k = app->settingsScale > 0.1f ? app->settingsScale : 1.0f;
                auto px = [&](float v) { return v * k; };
                bool dk = app->settingsDark;
                RECT crc = {};
                GetClientRect(hwnd, &crc);
                float cw = (float)(crc.right - crc.left);
                float ch = (float)(crc.bottom - crc.top);

                Offscreen buffer(screen, (int)cw, (int)ch);
                HDC hdc = buffer.mem;   // everything below is drawn offscreen and copied over at the end
                RECT all = { 0, 0, (LONG)cw, (LONG)ch };
                if (app->settingsBgBrush) FillRect(hdc, &all, app->settingsBgBrush);

                Gdiplus::Graphics g(hdc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                // 1. Subtle version pill (top-right, no logo)
                {
                    float pw = px(54), ph = px(20);
                    float rx = cw - px(20) - pw, ry = px(14);
                    Gdiplus::GraphicsPath p;
                    addGdipRoundedRect(p, rx, ry, pw, ph, px(6));
                    Gdiplus::SolidBrush br(dk ? Gdiplus::Color(255, 42, 42, 46) : Gdiplus::Color(255, 244, 244, 246));
                    g.FillPath(&br, &p);
                    RECT trc = { (LONG)rx, (LONG)ry, (LONG)(rx + pw), (LONG)(ry + ph) };
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, dk ? RGB(152, 152, 159) : RGB(110, 110, 115));
                    HGDIOBJ oldF = app->settingsSubFont ? SelectObject(hdc, app->settingsSubFont) : nullptr;
                    std::wstring verTxt = std::wstring(L"v") + APP_VERSION;
                    DrawTextW(hdc, verTxt.c_str(), -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    if (oldF) SelectObject(hdc, oldF);
                }

                // 2. Segmented 3-Tab track
                {
                    float tx = px(20), ty = px(62), tw = cw - px(40), th = px(32);
                    Gdiplus::GraphicsPath p;
                    addGdipRoundedRect(p, tx, ty, tw, th, px(9));
                    Gdiplus::SolidBrush br(dk ? Gdiplus::Color(255, 42, 42, 46) : Gdiplus::Color(255, 244, 244, 246));
                    g.FillPath(&br, &p);
                }

                // 3. Clean white content card with hairline border
                {
                    float cx = px(20), cy = px(104), cardW = cw - px(40), cardH = ch - px(104) - px(56);
                    Gdiplus::GraphicsPath p;
                    addGdipRoundedRect(p, cx + 0.5f, cy + 0.5f, cardW - 1.0f, cardH - 1.0f, px(10));
                    Gdiplus::SolidBrush fill(dk ? Gdiplus::Color(255, 32, 32, 35) : Gdiplus::Color(255, 255, 255, 255));
                    Gdiplus::Pen border(dk ? Gdiplus::Color(255, 54, 54, 60) : Gdiplus::Color(255, 230, 230, 235), 1.0f);
                    g.FillPath(&fill, &p);
                    g.DrawPath(&border, &p);

                    // Tab 2: Support Author (warm native card + centered crisp WeChat Reward QR)
                    if (app->settingsTab == 2) {
                        const int lang = app->settings.language;
                        auto tr = [&](const wchar_t* zh, const wchar_t* eng, const wchar_t* ru) -> const wchar_t* { return pickLang(lang, zh, eng, ru); };
                        SetBkMode(hdc, TRANSPARENT);
                        HGDIOBJ oldF = app->settingsTitleFont ? SelectObject(hdc, app->settingsTitleFont) : nullptr;
                        SetTextColor(hdc, dk ? RGB(245, 245, 247) : RGB(19, 19, 22));
                        RECT hRc = { (LONG)(cx + px(18)), (LONG)(cy + px(14)), (LONG)(cx + cardW - px(18)), (LONG)(cy + px(38)) };
                        DrawTextW(hdc, tr(L"\u611F\u8C22\u559C\u6B22 KuroCat \U0001F43E", L"Thank you for loving KuroCat \U0001F43E", L"Спасибо за любовь к KuroCat \U0001F43E"),
                                  -1, &hRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                        if (app->settingsSubFont) SelectObject(hdc, app->settingsSubFont);
                        SetTextColor(hdc, dk ? RGB(158, 158, 166) : RGB(110, 110, 115));
                        RECT nRc = { (LONG)(cx + px(26)), (LONG)(cy + px(40)), (LONG)(cx + cardW - px(26)), (LONG)(cy + px(84)) };
                        DrawTextW(hdc, tr(
                            L"KuroCat \u5B8C\u5168\u514D\u8D39\u5F00\u6E90\u3001\u65E0\u5E7F\u544A\u3001\u96F6\u9690\u79C1\u6536\u96C6\u3002\u5982\u679C\u8FD9\u53EA\u5C0F\u732B\u966A\u4F34\u4E86\u4F60\u7684\u65E5\u5E38\u5DE5\u4F5C\u3001\u5B66\u4E60\u4E0E\u76F4\u64AD\uFF0C\u6B22\u8FCE\u5FAE\u4FE1\u626B\u7801\u8BF7\u4F5C\u8005\u559D\u676F\u5496\u5561 \u2615",
                            L"KuroCat is free, open-source, ad-free, and zero-telemetry. If this little cat keeps you company during work, study, or streams, scan with WeChat to buy the author a coffee \u2615",
                            L"KuroCat полностью бесплатен, с открытым исходным кодом и без телеметрии. Если котёнок радует вас во время работы или стримов, поддержите автора через WeChat \u2615"),
                            -1, &nRc, DT_CENTER | DT_WORDBREAK);

                        // Pure-white rounded frame so QR stays 100% scannable even in Dark Mode
                        float qrBoxW = px(236), qrBoxH = px(254);
                        float qrBoxX = cx + (cardW - qrBoxW) * 0.5f;
                        float qrBoxY = cy + px(88);
                        Gdiplus::GraphicsPath qrPath;
                        addGdipRoundedRect(qrPath, qrBoxX, qrBoxY, qrBoxW, qrBoxH, px(12));
                        Gdiplus::SolidBrush qrBg(Gdiplus::Color(255, 255, 255, 255));
                        Gdiplus::Pen qrBorder(Gdiplus::Color(255, 228, 228, 234), 1.0f);
                        g.FillPath(&qrBg, &qrPath);
                        if (Gdiplus::Bitmap* qrBmp = settings_ui::getRewardQrBitmap()) {
                            Gdiplus::GraphicsState qs = g.Save();
                            g.SetClip(&qrPath);
                            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                            float pad = px(6);
                            g.DrawImage(qrBmp, Gdiplus::RectF(qrBoxX + pad, qrBoxY + pad, qrBoxW - pad * 2.0f, qrBoxH - pad * 2.0f));
                            g.Restore(qs);
                        }
                        g.DrawPath(&qrBorder, &qrPath);

                        RECT cRc = { (LONG)(cx + px(18)), (LONG)(qrBoxY + qrBoxH + px(8)), (LONG)(cx + cardW - px(18)), (LONG)(qrBoxY + qrBoxH + px(28)) };
                        DrawTextW(hdc, tr(
                            L"\u6253\u5F00\u5FAE\u4FE1\u626B\u4E00\u626B\u8D5E\u8D4F \u00B7 \u4E5F\u6B22\u8FCE\u53BB GitHub \u70B9\u9897 \u2B50 Star",
                            L"Scan with WeChat \u00B7 Stars on GitHub are warmly appreciated \u2B50",
                            L"Сканируйте в WeChat \u00B7 Будем рады звёздочке на GitHub \u2B50"),
                            -1, &cRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        if (oldF) SelectObject(hdc, oldF);
                    }
                }

                // 4. Footer hairline divider
                {
                    float fy = ch - px(50);
                    Gdiplus::Pen divPen(dk ? Gdiplus::Color(255, 45, 45, 50) : Gdiplus::Color(255, 240, 240, 243), 1.0f);
                    g.DrawLine(&divPen, px(20), fy, cw - px(20), fy);
                }
                g.Flush();   // GDI+ draws in batches: settle the canvas before it is copied over
                buffer.copyTo(0, 0);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (app && app->settingsBgBrush) {
                HDC hdc = (HDC)wParam;
                HWND ctl = (HWND)lParam;
                int cid = ctl ? GetDlgCtrlID(ctl) : 0;
                bool isMuted = (cid == settings_ui::ID_HEADER_SUB
                             || cid == settings_ui::ID_SCALE_VAL || cid == settings_ui::ID_ROT_VAL || cid == settings_ui::ID_SOUND_VOLUME_VAL);
                SetBkMode(hdc, TRANSPARENT);
                if (isMuted) {
                    SetTextColor(hdc, app->settingsDark ? RGB(152, 152, 159) : RGB(110, 110, 115));
                } else {
                    SetTextColor(hdc, app->settingsDark ? RGB(245, 245, 247) : RGB(19, 19, 22));
                }
                // A label fills its box with this brush before drawing its text. Labels on the content
                // card take the card's colour: in dark mode the window background is darker than the
                // card, and the box would show. The header labels keep the window colour.
                const bool onCard = ctl && g_settingsCardBrush && onSettingsCard(ctl);
                return (LRESULT)(onCard ? g_settingsCardBrush : app->settingsBgBrush);
            }
            break;
        case WM_CTLCOLORLISTBOX:
            // Background of the open drop-down lists (their items are painted over it in WM_DRAWITEM).
            if (app && g_settingsCardBrush) {
                SetBkColor((HDC)wParam, kuro_ui::cardBg(app->settingsDark).ToCOLORREF());
                SetTextColor((HDC)wParam, kuro_ui::ink(app->settingsDark).ToCOLORREF());
                return (LRESULT)g_settingsCardBrush;
            }
            break;
        case WM_HSCROLL: {
            if (!app || app->settingsUpdating) return 0;
            HWND sb = (HWND)lParam;
            int id = GetDlgCtrlID(sb);
            int cur = kuro_slider::getPos(sb);
            int lo = 0, hi = 100;
            kuro_slider::getRange(sb, lo, hi);
            int stepSmall = (id == settings_ui::ID_SOUND_VOLUME_SLIDER) ? 5 : 2;
            int stepPage = 10;
            const WORD code = LOWORD(wParam);
            switch (code) {
                case SB_LINELEFT: cur -= stepSmall; break;
                case SB_LINERIGHT: cur += stepSmall; break;
                case SB_PAGELEFT: cur -= stepPage; break;
                case SB_PAGERIGHT: cur += stepPage; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: cur = (short)HIWORD(wParam); break;
                default: return 0;
            }
            cur = std::clamp(cur, lo, hi);
            kuro_slider::setPos(sb, cur);
            if (id == settings_ui::ID_SCALE_SCROLL) {
                app->settings.scale = (float)cur / 100.0f;
                applyWindowScaleAndPosition(*app, true, true);
                wchar_t buf[32] = {};
                swprintf_s(buf, L"%d%%", cur);
                SetWindowTextW(GetDlgItem(hwnd, settings_ui::ID_SCALE_VAL), buf);
            } else if (id == settings_ui::ID_ROT_SCROLL) {
                for (int snap : {-180, -90, 0, 90, 180}) {
                    if (std::abs(cur - snap) <= 4) { cur = snap; break; }
                }
                kuro_slider::setPos(sb, cur);
                app->settings.rotationDeg = (float)cur;
                app->settings.saveToRegistry();
                app->forceRedraw = true;
                wchar_t buf[32] = {};
                swprintf_s(buf, L"%d\u00B0", cur);
                SetWindowTextW(GetDlgItem(hwnd, settings_ui::ID_ROT_VAL), buf);
            } else if (id == settings_ui::ID_SOUND_VOLUME_SLIDER) {
                app->settings.keySoundVolume = cur;
                app->settings.purrVolume = cur;
                app->settings.saveToRegistry();
                app->keySound.configure(app->settings.keySoundProfile, cur);
                app->keySound.configurePurr(app->settings.purrMode, cur);
                wchar_t buf[32] = {};
                swprintf_s(buf, L"%d%%", cur);
                SetWindowTextW(GetDlgItem(hwnd, settings_ui::ID_SOUND_VOLUME_VAL), buf);
                if (code != SB_THUMBTRACK) {
                    if (app->settings.keySoundProfile != 0) app->keySound.preview();
                    else if (app->settings.purrMode != 0) app->keySound.previewPurr();
                }
            }
            return 0;
        }
        case WM_DRAWITEM: {
            auto* dis = (DRAWITEMSTRUCT*)lParam;
            if (dis && app) {
                using namespace settings_ui;
                int cid = (int)dis->CtlID;
                bool dk = app->settingsDark;
                bool disabled = (dis->itemState & ODS_DISABLED) != 0;
                bool pressed = (dis->itemState & ODS_SELECTED) != 0;
                const float hoverT = disabled ? 0.0f : hoverAmount(dis->hwndItem);   // hover eases in and out
                float k = app->settingsScale > 0.1f ? app->settingsScale : 1.0f;

                RECT r = dis->rcItem;
                float w = (float)(r.right - r.left);
                float h = (float)(r.bottom - r.top);

                // Drop-downs: the rows of the open list are drawn here, offscreen like everything else in
                // this window. The closed field is painted as a whole by paintCombo(). Everything below is
                // the owner-drawn tab and button code.
                if (dis->CtlType == ODT_COMBOBOX) {
                    if (dis->itemState & ODS_COMBOBOXEDIT) {
                        if (HWND combo = dis->hwndItem) RedrawWindow(combo, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                        return TRUE;
                    }
                    if (dis->itemID == (UINT)-1) return TRUE;
                    const RECT cr = dis->rcItem;
                    const float cw = (float)(cr.right - cr.left), ch = (float)(cr.bottom - cr.top);
                    RECT local = { 0, 0, (LONG)std::lround(cw), (LONG)std::lround(ch) };
                    Offscreen buffer(dis->hDC, (int)std::lround(cw), (int)std::lround(ch));
                    kuro_ui::paintCard(buffer.mem, local);
                    Gdiplus::Graphics g(buffer.mem);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    if (dis->itemState & ODS_SELECTED) {
                        Gdiplus::GraphicsPath p;
                        addGdipRoundedRect(p, 3.0f * k + 0.5f, 1.5f, cw - 6.0f * k - 1.0f, ch - 3.0f, 6.0f * k);
                        Gdiplus::SolidBrush hot(kuro_ui::surfaceHover(dk));
                        g.FillPath(&hot, &p);
                    }
                    const std::wstring txt = comboItemText(dis->hwndItem, (int)dis->itemID);
                    RECT trc = { (LONG)std::lround(10.0f * k), 0, (LONG)std::lround(cw - 10.0f * k), local.bottom };
                    g.Flush();
                    kuro_ui::drawLabel(buffer.mem, app->settingsFont, txt, trc, kuro_ui::ink(dk).ToCOLORREF());
                    buffer.copyTo(cr.left, cr.top);
                    return TRUE;
                }

                const bool isTab = (cid == ID_TAB_0 || cid == ID_TAB_1 || cid == ID_TAB_2);
                const COLORREF outerBg = isTab ? (dk ? RGB(42, 42, 46) : RGB(244, 244, 246))
                                               : settingsSurfaceColor(dis->hwndItem, dk);
                const HDC target = dis->hDC;
                Offscreen buffer(target, (int)std::lround(w), (int)std::lround(h));
                DRAWITEMSTRUCT onBuffer = *dis;
                onBuffer.hDC = buffer.mem;
                dis = &onBuffer;

                HBRUSH clearBr = CreateSolidBrush(outerBg);
                FillRect(dis->hDC, &r, clearBr);
                DeleteObject(clearBr);

                Gdiplus::Graphics g(dis->hDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                COLORREF txtCol = dk ? RGB(245, 245, 247) : RGB(19, 19, 22);
                bool useBold = false;

                const bool isOutlineSwatch = (cid >= ID_BTN_OUTLINE_PRESET_0 && cid <= ID_BTN_OUTLINE_CUSTOM);
                if (isOutlineSwatch) {
                    const float cx = (float)r.left + w * 0.5f;
                    const float cy = (float)r.top + h * 0.5f;
                    const float box = std::min(w, h);
                    const BYTE alpha = disabled ? 92 : 255;
                    const int activePreset = kuro_outline::presetIndex(app->settings.outlineColor);
                    const bool isCustomBtn = (cid == ID_BTN_OUTLINE_CUSTOM);
                    const int presetIdx = cid - ID_BTN_OUTLINE_PRESET_0;
                    const bool selected = isCustomBtn ? (activePreset < 0) : (activePreset == presetIdx);

                    if (selected) {
                        const float ringR = box * 0.5f - 1.2f * k;
                        const Gdiplus::Color acc = kuro_ui::accent(dk);
                        Gdiplus::Pen ringPen(Gdiplus::Color(alpha, acc.GetRed(), acc.GetGreen(), acc.GetBlue()), 1.6f * k);
                        g.DrawEllipse(&ringPen, cx - ringR, cy - ringR, ringR * 2.0f, ringR * 2.0f);
                    } else if (!disabled && hoverT > 0.01f) {
                        const float ringR = box * 0.5f - 1.2f * k;
                        const Gdiplus::Color hov = kuro_ui::borderHover(dk);
                        Gdiplus::Pen hovPen(Gdiplus::Color((BYTE)std::lround(190.0f * hoverT), hov.GetRed(), hov.GetGreen(), hov.GetBlue()), 1.2f * k);
                        g.DrawEllipse(&hovPen, cx - ringR, cy - ringR, ringR * 2.0f, ringR * 2.0f);
                    }

                    const float dotR = box * 0.5f - (selected ? 3.5f : 2.6f) * k;
                    if (isCustomBtn && !selected) {
                        Gdiplus::Color bg = pressed
                            ? (dk ? Gdiplus::Color(alpha, 70, 70, 78) : Gdiplus::Color(alpha, 224, 224, 232))
                            : kuro_ui::mix(kuro_ui::cardBg(dk), kuro_ui::surfaceHover(dk), disabled ? 0.0f : hoverT);
                        Gdiplus::SolidBrush bgBr(Gdiplus::Color(alpha, bg.GetRed(), bg.GetGreen(), bg.GetBlue()));
                        g.FillEllipse(&bgBr, cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
                        const Gdiplus::Color bd = kuro_ui::border(dk);
                        Gdiplus::Pen bdPen(Gdiplus::Color(alpha, bd.GetRed(), bd.GetGreen(), bd.GetBlue()), 1.0f);
                        g.DrawEllipse(&bdPen, cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
                        const Gdiplus::Color plusCol = disabled ? kuro_ui::disabledText(dk) : kuro_ui::ink(dk);
                        Gdiplus::Pen plusPen(Gdiplus::Color(alpha, plusCol.GetRed(), plusCol.GetGreen(), plusCol.GetBlue()), 1.35f * k);
                        plusPen.SetStartCap(Gdiplus::LineCapRound);
                        plusPen.SetEndCap(Gdiplus::LineCapRound);
                        const float arm = dotR * 0.48f;
                        g.DrawLine(&plusPen, cx - arm, cy, cx + arm, cy);
                        g.DrawLine(&plusPen, cx, cy - arm, cx, cy + arm);
                    } else {
                        const kuro_outline::RGB c = isCustomBtn
                            ? kuro_outline::parseOrDefault(app->settings.outlineColor)
                            : kuro_outline::kPresets[presetIdx].rgb;
                        Gdiplus::SolidBrush dotBr(Gdiplus::Color(alpha, c.r, c.g, c.b));
                        g.FillEllipse(&dotBr, cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
                        const Gdiplus::Color rimCol = dk ? Gdiplus::Color((BYTE)(alpha * 68 / 255), 255, 255, 255)
                                                         : Gdiplus::Color((BYTE)(alpha * 64 / 255), 0, 0, 0);
                        Gdiplus::Pen rimPen(rimCol, 0.9f);
                        g.DrawEllipse(&rimPen, cx - dotR + 0.35f, cy - dotR + 0.35f, dotR * 2.0f - 0.7f, dotR * 2.0f - 0.7f);
                    }
                    g.Flush();
                    buffer.copyTo(r.left, r.top);
                    return TRUE;
                }

                if (isTab) {
                    int tabIdx = (cid == ID_TAB_0) ? 0 : ((cid == ID_TAB_1) ? 1 : 2);
                    bool active = (app->settingsTab == tabIdx);
                    const Gdiplus::Color trackCol(dk ? Gdiplus::Color(255, 42, 42, 46) : Gdiplus::Color(255, 244, 244, 246));
                    const Gdiplus::Color pillCol(dk ? Gdiplus::Color(255, 60, 60, 66) : Gdiplus::Color(255, 255, 255, 255));
                    const Gdiplus::Color pillBorder(dk ? Gdiplus::Color(255, 72, 72, 80) : Gdiplus::Color(220, 226, 226, 232));
                    if (active) {
                        Gdiplus::GraphicsPath p;
                        addGdipRoundedRect(p, (float)r.left + 0.5f, (float)r.top + 0.5f, w - 1.0f, h - 1.0f, 6.5f * k);
                        Gdiplus::SolidBrush fill(pillCol);
                        Gdiplus::Pen border(pillBorder, 1.0f);
                        g.FillPath(&fill, &p);
                        g.DrawPath(&border, &p);
                        txtCol = dk ? RGB(245, 245, 247) : RGB(19, 19, 22);
                        useBold = true;
                    } else if (hoverT > 0.0f) {
                        Gdiplus::GraphicsPath p;
                        addGdipRoundedRect(p, (float)r.left + 0.5f, (float)r.top + 0.5f, w - 1.0f, h - 1.0f, 6.5f * k);
                        Gdiplus::SolidBrush fill(kuro_ui::mix(trackCol, pillCol, hoverT));
                        g.FillPath(&fill, &p);
                        Gdiplus::Pen border(Gdiplus::Color((BYTE)std::lround(255.0f * 0.86f * hoverT), pillBorder.GetRed(), pillBorder.GetGreen(), pillBorder.GetBlue()), 1.0f);
                        g.DrawPath(&border, &p);
                        txtCol = kuro_ui::mix(kuro_ui::secondaryInk(dk), kuro_ui::ink(dk), hoverT).ToCOLORREF();
                    } else {
                        txtCol = dk ? RGB(152, 152, 159) : RGB(110, 110, 115);
                    }
                } else {
                    bool isPrimary = (cid == ID_BTN_IMPORT_SKIN);
                    bool isDanger = (cid == ID_BTN_DEL_SKIN || cid == ID_BTN_DEL_KB);
                    Gdiplus::Color fillCol;
                    Gdiplus::Color strokeCol(0, 0, 0, 0);
                    bool hasStroke = true;

                    if (disabled) {
                        fillCol = dk ? Gdiplus::Color(255, 36, 36, 40) : Gdiplus::Color(255, 246, 246, 248);
                        strokeCol = dk ? Gdiplus::Color(255, 50, 50, 56) : Gdiplus::Color(255, 232, 232, 237);
                        txtCol = dk ? RGB(100, 100, 108) : RGB(170, 170, 178);
                    } else if (isPrimary) {
                        hasStroke = false;
                        fillCol = pressed ? kuro_ui::accentDown(dk)
                                          : kuro_ui::mix(kuro_ui::accent(dk), kuro_ui::accentHover(dk), hoverT);
                        txtCol = dk ? RGB(19, 19, 22) : RGB(255, 255, 255);
                        useBold = true;
                    } else if (isDanger) {
                        fillCol = pressed
                            ? (dk ? Gdiplus::Color(255, 76, 32, 34) : Gdiplus::Color(255, 254, 226, 226))
                            : kuro_ui::mix(kuro_ui::cardBg(dk),
                                           dk ? Gdiplus::Color(255, 58, 30, 32) : Gdiplus::Color(255, 254, 242, 242), hoverT);
                        strokeCol = dk ? kuro_ui::mix(Gdiplus::Color(110, 239, 68, 68), Gdiplus::Color(150, 239, 68, 68), hoverT)
                                       : kuro_ui::mix(Gdiplus::Color(95, 220, 38, 38), Gdiplus::Color(140, 220, 38, 38), hoverT);
                        txtCol = dk ? RGB(239, 68, 68) : RGB(220, 38, 38);
                    } else {
                        fillCol = pressed
                            ? (dk ? Gdiplus::Color(255, 70, 70, 78) : Gdiplus::Color(255, 221, 221, 228))
                            : kuro_ui::mix(kuro_ui::cardBg(dk), kuro_ui::surfaceHover(dk), hoverT);
                        strokeCol = kuro_ui::mix(kuro_ui::border(dk), kuro_ui::borderHover(dk), hoverT);
                        if (pressed) strokeCol = dk ? Gdiplus::Color(255, 120, 120, 132) : Gdiplus::Color(255, 150, 150, 162);
                        txtCol = dk ? RGB(245, 245, 247) : RGB(19, 19, 22);
                    }

                    Gdiplus::GraphicsPath p;
                    addGdipRoundedRect(p, (float)r.left + 0.5f, (float)r.top + 0.5f, w - 1.0f, h - 1.0f, 7.0f * k);
                    Gdiplus::SolidBrush fill(fillCol);
                    g.FillPath(&fill, &p);
                    if (hasStroke) {
                        Gdiplus::Pen border(strokeCol, 1.0f);
                        g.DrawPath(&border, &p);
                    }
                }

                g.Flush();
                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, txtCol);
                HFONT f = useBold ? app->settingsBoldFont : app->settingsFont;
                HGDIOBJ oldF = f ? SelectObject(dis->hDC, f) : nullptr;
                wchar_t txt[128] = {};
                GetWindowTextW(dis->hwndItem, txt, 127);
                DrawTextW(dis->hDC, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                if (oldF) SelectObject(dis->hDC, oldF);
                buffer.copyTo(r.left, r.top);
                return TRUE;
            }
            break;
        }
        case WM_LBUTTONDOWN:
            SetFocus(hwnd);
            return 0;
        case WM_COMMAND: {
            if (!app || app->settingsUpdating) return 0;
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            using namespace settings_ui;
            if (code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0);
                if (sel < 0) return 0;
                if (id == ID_GAMEPAD_COMBO) {
                    app->settings.gamepad.mode = sel;
                    app->gamepadDeferred = false;
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                    return 0;
                }
                if (id == ID_COAT_COMBO) {
                    app->settings.overrideSkinIris = false;
                    if (sel < 4) {
                        app->settings.customSkin.clear();
                        app->settings.coatTheme = (CatCoatTheme)sel;
                        switch (app->settings.coatTheme) {
                            case CatCoatTheme::ClassicBlack: app->settings.eyeTheme = EyeColorTheme::NeonChartreuse; break;
                            case CatCoatTheme::Siamese:      app->settings.eyeTheme = EyeColorTheme::SiameseBlue; break;
                            case CatCoatTheme::Shorthair:    app->settings.eyeTheme = EyeColorTheme::ReferenceHazel; break;
                            case CatCoatTheme::OrangeWhite:  app->settings.eyeTheme = EyeColorTheme::WarmAmber; break;
                        }
                    } else if ((size_t)(sel - 4) < app->skins.skins.size()) {
                        app->settings.customSkin = app->skins.skins[sel - 4].id;
                    }
                    app->settings.saveToRegistry();
                    syncSkinSwapNow(*app);
                    refreshSettingsWindow(*app);
                } else if (id == ID_EYE_COMBO && sel <= (int)EyeColorTheme::ReferenceHazel) {
                    app->settings.overrideSkinIris = true;
                    app->settings.eyeTheme = (EyeColorTheme)sel;
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                } else if (id == ID_KB_COMBO) {
                    if (sel < 3) {
                        app->settings.customKeyboard.clear();
                        app->settings.keyboardTheme = (KeyboardTheme)sel;
                    } else if ((size_t)(sel - 3) < app->kbLibrary.skins.size()) {
                        app->settings.customKeyboard = app->kbLibrary.skins[sel - 3].id;
                    }
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                    wakeFrameLoop(*app);
                    refreshSettingsWindow(*app);
                } else if (id == ID_MARQUEE_MODE_COMBO && sel >= 0 && sel <= 3) {
                    app->settings.marqueeMode = (sel == 0) ? 3 : (sel - 1);
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                } else if (id == ID_TYPING_LIMB_COMBO && sel >= 0 && sel <= 3) {
                    app->settings.footEasterEgg = (sel == 0 || sel == 1);
                    app->settings.tailEasterEgg = (sel == 0 || sel == 2);
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                } else if (id == ID_TABLET_COMBO && sel <= 2) {
                    app->settings.tabletMode = sel;
                    app->settings.saveToRegistry();
                    app->forceRedraw = true;
                } else if (id == ID_KEY_SOUND_COMBO && sel >= 0 && sel <= 4) {
                    app->settings.keySoundProfile = sel;
                    app->settings.saveToRegistry();
                    app->keySound.configure(app->settings.keySoundProfile, app->settings.keySoundVolume);
                    app->keySound.preview();
                    if (HWND volSl = GetDlgItem(hwnd, ID_SOUND_VOLUME_SLIDER)) {
                        EnableWindow(volSl, (app->settings.keySoundProfile != 0 || app->settings.purrMode != 0) ? TRUE : FALSE);
                        InvalidateRect(volSl, nullptr, FALSE);
                    }
                } else if (id == ID_PURR_MODE_COMBO && sel >= 0 && sel <= 2) {
                    app->settings.purrMode = sel;
                    app->settings.saveToRegistry();
                    app->keySound.configurePurr(app->settings.purrMode, app->settings.keySoundVolume);
                    app->keySound.previewPurr();
                    if (HWND volSl = GetDlgItem(hwnd, ID_SOUND_VOLUME_SLIDER)) {
                        EnableWindow(volSl, (app->settings.keySoundProfile != 0 || app->settings.purrMode != 0) ? TRUE : FALSE);
                        InvalidateRect(volSl, nullptr, FALSE);
                    }
                } else if (id == ID_OBS_COMBO && sel <= 2) {
                    app->settings.obsCaptureMode = sel;
                    if (sel != 1) app->settings.obsHideDesktop = false;
                    app->settings.saveToRegistry();
                    applyOBSMode(*app);
                    refreshSettingsWindow(*app);
                } else if (id == ID_LANG_COMBO) {
                    int newLang = std::clamp(sel, 0, 2);
                    if (sel >= 0 && newLang != app->settings.language) {
                        app->settings.language = newLang;
                        kuro_i18n::currentLanguage() = newLang;
                        app->settings.saveToRegistry();
                        updateTrayTip(*app);
                        DestroyWindow(hwnd);
                        showSettingsWindow(*app);
                    }
                }
                return 0;
            }
            if (code == BN_CLICKED) {
                auto isChk = [&](int cid) { return SendMessageW(GetDlgItem(hwnd, cid), BM_GETCHECK, 0, 0) == BST_CHECKED; };
                switch (id) {
                    case ID_TAB_0: switchSettingsTab(*app, 0); break;
                    case ID_TAB_1: switchSettingsTab(*app, 1); break;
                    case ID_TAB_2: switchSettingsTab(*app, 2); break;
                    case ID_BTN_IMPORT_SKIN: chooseSkinFile(*app); break;
                    case ID_BTN_DEL_SKIN:
                        if (!app->settings.customSkin.empty()) confirmDeleteSkin(*app, app->settings.customSkin);
                        break;
                    case ID_BTN_BATCH_SKINS:
                        confirmBatchDeleteSkins(*app);
                        break;
                    case ID_BTN_IMPORT_KB: chooseKeyboardSkinFile(*app); break;
                    case ID_BTN_DEL_KB:
                        if (!app->settings.customKeyboard.empty()) confirmDeleteKeyboardSkin(*app, app->settings.customKeyboard);
                        break;
                    case ID_CHK_MARQUEE:
                        app->settings.keyboardMarquee = isChk(id);
                        app->settings.saveToRegistry();
                        if (HWND mqCb = GetDlgItem(hwnd, ID_MARQUEE_MODE_COMBO)) {
                            EnableWindow(mqCb, app->settings.keyboardMarquee ? TRUE : FALSE);
                            InvalidateRect(mqCb, nullptr, FALSE);
                        }
                        app->forceRedraw = true;
                        break;
                    case ID_BTN_RESET_POS:
                        app->settings.scale = 1.0f;
                        app->settings.rotationDeg = 0.0f;
                        app->settings.flipHorizontal = false;
                        app->settings.posX = -99999;
                        app->settings.posY = -99999;
                        applyWindowScaleAndPosition(*app, false, true);
                        refreshSettingsWindow(*app);
                        break;
                    case ID_BTN_RESET_ROT:
                        app->settings.rotationDeg = 0.0f;
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        refreshSettingsWindow(*app);
                        break;
                    case ID_CHK_FLIP:
                        app->settings.flipHorizontal = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_LEVEL_KEYBOARD:
                        app->settings.levelKeyboard = isChk(id);
                        KeyboardLayout::levelKeyboard() = app->settings.levelKeyboard;
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_OUTLINE:
                        app->settings.whiteOutline = isChk(id);
                        app->settings.saveToRegistry();
                        for (int sid = ID_BTN_OUTLINE_PRESET_0; sid <= ID_BTN_OUTLINE_CUSTOM; ++sid) {
                            if (HWND sw = GetDlgItem(hwnd, sid)) {
                                EnableWindow(sw, app->settings.whiteOutline ? TRUE : FALSE);
                                InvalidateRect(sw, nullptr, FALSE);
                            }
                        }
                        app->forceRedraw = true;
                        break;
                    case ID_BTN_OUTLINE_PRESET_0:
                    case ID_BTN_OUTLINE_PRESET_1:
                    case ID_BTN_OUTLINE_PRESET_2:
                    case ID_BTN_OUTLINE_PRESET_3:
                    case ID_BTN_OUTLINE_PRESET_4: {
                        const int idx = id - ID_BTN_OUTLINE_PRESET_0;
                        if (idx >= 0 && idx < kuro_outline::kPresetCount) {
                            app->settings.outlineColor = kuro_outline::kPresets[idx].hex;
                            app->settings.saveToRegistry();
                            for (int sid = ID_BTN_OUTLINE_PRESET_0; sid <= ID_BTN_OUTLINE_CUSTOM; ++sid) {
                                if (HWND sw = GetDlgItem(hwnd, sid)) InvalidateRect(sw, nullptr, FALSE);
                            }
                            app->forceRedraw = true;
                        }
                        SetFocus(hwnd);
                        break;
                    }
                    case ID_BTN_OUTLINE_CUSTOM: {
                        // Load comdlg32 on demand to keep existing link libraries unchanged.
                        typedef BOOL (WINAPI *ChooseColorFn)(LPCHOOSECOLORW);
                        HMODULE dlg = LoadLibraryW(L"comdlg32.dll");
                        auto chooseCol = dlg ? (ChooseColorFn)(void*)GetProcAddress(dlg, "ChooseColorW") : nullptr;
                        if (chooseCol) {
                            static COLORREF customCols[16] = {
                                RGB(0xFF, 0xFF, 0xFF), RGB(0x1F, 0x23, 0x28), RGB(0x6B, 0x4F, 0x3B), RGB(0x9C, 0xA3, 0xAF),
                                RGB(0xE6, 0xA2, 0x3C), RGB(0xF4, 0x72, 0xB6), RGB(0x60, 0xA5, 0xFA), RGB(0x34, 0xD3, 0x99),
                                RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF),
                                RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF)
                            };
                            const kuro_outline::RGB cur = kuro_outline::parseOrDefault(app->settings.outlineColor);
                            CHOOSECOLORW cc = {};
                            cc.lStructSize = sizeof(cc);
                            cc.hwndOwner = hwnd;
                            cc.rgbResult = RGB(cur.r, cur.g, cur.b);
                            cc.lpCustColors = customCols;
                            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
                            if (chooseCol(&cc)) {
                                app->settings.outlineColor = kuro_outline::formatHex(
                                    GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult));
                                app->settings.saveToRegistry();
                                for (int sid = ID_BTN_OUTLINE_PRESET_0; sid <= ID_BTN_OUTLINE_CUSTOM; ++sid) {
                                    if (HWND sw = GetDlgItem(hwnd, sid)) InvalidateRect(sw, nullptr, FALSE);
                                }
                                app->forceRedraw = true;
                            }
                        }
                        if (dlg) FreeLibrary(dlg);
                        SetFocus(hwnd);
                        break;
                    }
                    case ID_BTN_TOGGLE_DETAILS:
                        app->settingsDetailsExpanded = !app->settingsDetailsExpanded;
                        refreshSettingsWindow(*app);
                        switchSettingsTab(*app, app->settingsTab);
                        break;
                    case ID_CHK_KEY_BADGES:
                        app->settings.showKeyBadges = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_MOUSE_BADGES:
                        app->settings.showMouseBadges = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_KEY_LEGENDS:
                        app->settings.showKeyLegends = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_SKIN_SWAP:
                        app->settings.skinSwapAnimation = isChk(id);
                        app->settings.saveToRegistry();
                        if (!app->settings.skinSwapAnimation) app->physics.skinSwap.cancel();
                        app->forceRedraw = true;
                        wakeFrameLoop(*app);
                        break;
                    case ID_CHK_DRAG_ANIM:
                        app->settings.enableDragAnimation = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_ANGER:
                        app->settings.enableAnger = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_PET_INTERACTION:
                        app->settings.petInteraction = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_AUTO_HEADPHONES:
                        app->settings.autoHeadphonesOnMusic = isChk(id);
                        if (!app->settings.autoHeadphonesOnMusic) app->physics.isMusicPlaying = false;
                        app->settings.saveToRegistry();
                        break;
                    case ID_CHK_ALWAYS_HUNT:
                        app->settings.alwaysHunt = isChk(id);
                        app->settings.saveToRegistry();
                        app->forceRedraw = true;
                        break;
                    case ID_CHK_TOPMOST:
                        app->settings.alwaysOnTop = isChk(id);
                        applyWindowScaleAndPosition(*app, false, true);
                        break;
                    case ID_CHK_AUTOHIDE_FS:
                        app->settings.autoHideFullscreen = isChk(id);
                        app->settings.saveToRegistry();
                        if (!app->settings.autoHideFullscreen && app->hiddenByFullscreen) {
                            app->hiddenByFullscreen = false;
                            if (app->isVisible) { ShowWindow(app->hwnd, SW_SHOWNOACTIVATE); assertTopmost(*app); }
                        }
                        app->nextHousekeepingTime = 0.0;
                        break;
                    case ID_CHK_CLICKTHROUGH:
                        app->settings.fullClickThrough = isChk(id);
                        app->settings.saveToRegistry();
                        if (app->settings.fullClickThrough) {
                            showTrayBalloon(*app,
                                pickLang(app->settings.language, L"KuroCat \u5DF2\u5F00\u542F\u5B8C\u5168\u9F20\u6807\u7A7F\u900F", L"KuroCat full click-through is on", L"KuroCat: клики полностью проходят сквозь кота"),
                                pickLang(app->settings.language, L"\u53D6\u6D88\u65B9\u5F0F\uFF1A\u6309 Ctrl+Alt+Shift+P\uFF0C\u6216\u6309\u4F4F Alt \u952E\u53F3\u952E\u5C0F\u732B\uFF0C\u6216\u70B9\u53F3\u4E0B\u89D2\u6258\u76D8\u56FE\u6807", L"Turn it off: press Ctrl+Alt+Shift+P, hold Alt and right-click the cat, or click the tray icon", L"Как выключить: нажмите Ctrl+Alt+Shift+P, зажмите Alt и щёлкните ПКМ по коту или нажмите на значок в трее"));
                        }
                        break;
                    case ID_CHK_AUTOSTART:
                        setAutoStartEnabled(isChk(id));
                        break;
                    case ID_CHK_RUN_ADMIN:
                        app->settings.runAsAdmin = isChk(id);
                        app->settings.saveToRegistry();
                        if (app->settings.runAsAdmin && !app->isElevated && relaunchSelfElevated(L"--takeover --no-elevate")) {
                            quitApp(*app);
                        }
                        break;
                    case ID_BTN_RELAUNCH_ADMIN:
                        if (!app->isElevated && relaunchSelfElevated(L"--takeover --no-elevate")) quitApp(*app);
                        break;
                    case ID_CHK_OBS_HIDE:
                        app->settings.obsHideDesktop = app->settings.obsCaptureMode == 1 && isChk(id);
                        app->settings.saveToRegistry();
                        applyOBSMode(*app);
                        break;
                    case ID_BTN_WEBSITE:
                        ShellExecuteW(nullptr, L"open", L"https://kurocat.cc", nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    case ID_BTN_WORKSHOP:
                        ShellExecuteW(nullptr, L"open", L"https://workshop.kurocat.cc/", nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    case ID_BTN_GITHUB:
                        ShellExecuteW(nullptr, L"open", L"https://github.com/chanke17/KuroCat", nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    case ID_BTN_OPEN_SKINS_DIR:
                        SkinLibrary::ensureDir();
                        ShellExecuteW(nullptr, L"open", SkinLibrary::dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                }
            }
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (app && app->settingsWnd == hwnd) {
                app->settingsWnd = nullptr;
                for (int t = 0; t < 3; ++t) app->settingsTabCtrls[t].clear();
                app->settingsDetailCtrls.clear();
                app->settingsFooterCtrls.clear();
                if (app->settingsFont) { DeleteObject(app->settingsFont); app->settingsFont = nullptr; }
                if (app->settingsBoldFont) { DeleteObject(app->settingsBoldFont); app->settingsBoldFont = nullptr; }
                if (app->settingsTitleFont) { DeleteObject(app->settingsTitleFont); app->settingsTitleFont = nullptr; }
                if (app->settingsSubFont) { DeleteObject(app->settingsSubFont); app->settingsSubFont = nullptr; }
                if (app->settingsBgBrush) { DeleteObject(app->settingsBgBrush); app->settingsBgBrush = nullptr; }
                if (g_settingsCardBrush) { DeleteObject(g_settingsCardBrush); g_settingsCardBrush = nullptr; }
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void showSettingsWindow(AppState& app) {
    if (app.settingsWnd && IsWindow(app.settingsWnd)) {
        refreshSettingsWindow(app);
        ShowWindow(app.settingsWnd, SW_SHOWNORMAL);
        SetForegroundWindow(app.settingsWnd);
        return;
    }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = settingsWndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = createCatIcon(GetSystemMetrics(SM_CXICON));
        wc.hIconSm = createCatIcon(GetSystemMetrics(SM_CXSMICON));
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = SETTINGS_WINDOW_CLASS;
        registered = RegisterClassExW(&wc) != 0;
    }

    HDC screen = GetDC(nullptr);
    float dpiScale = GetDeviceCaps(screen, LOGPIXELSY) / 96.0f;
    ReleaseDC(nullptr, screen);

    const int W = 520, H = 536;
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    RECT frameRc = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&frameRc, style, FALSE, 0);
    int frameW = frameRc.right - frameRc.left, frameH = frameRc.bottom - frameRc.top;
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int maxClientW = std::max(360, (int)(work.right - work.left) - frameW - 24);
    int maxClientH = std::max(360, (int)(work.bottom - work.top) - frameH - 24);
    float k = std::min({ dpiScale, (float)maxClientW / (float)W, (float)maxClientH / (float)H });
    if (k < 0.65f) k = 0.65f;
    app.settingsScale = k;
    auto px = [&](int v) { return (int)std::lround(v * k); };

    app.settingsDark = settings_ui::isWindowsDarkMode();
    app.settingsBgBrush = CreateSolidBrush(app.settingsDark ? RGB(24, 24, 26) : RGB(255, 255, 255));
    g_settingsCardBrush = CreateSolidBrush(kuro_ui::cardBg(app.settingsDark).ToCOLORREF());
    kuro_slider::ensureClass();
    app.settingsFont = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    app.settingsBoldFont = CreateFontW(-px(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    app.settingsTitleFont = CreateFontW(-px(17), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    app.settingsSubFont = CreateFontW(-px(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    const int lang = app.settings.language;
    auto tr = [&](const wchar_t* zh, const wchar_t* eng, const wchar_t* ru) -> const wchar_t* { return pickLang(lang, zh, eng, ru); };

    RECT rc = { 0, 0, px(W), px(H) };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int winW = rc.right - rc.left, winH = rc.bottom - rc.top;
    int posX = std::max((int)work.left, (int)(work.left + work.right - winW) / 2);
    int posY = std::max((int)work.top, (int)(work.top + work.bottom - winH) / 2);
    HWND win = CreateWindowExW(0, SETTINGS_WINDOW_CLASS,
        tr(L"KuroCat \u8BBE\u7F6E", L"KuroCat Settings", L"Настройки KuroCat"), style,
        posX, posY,
        winW, winH, nullptr, nullptr, inst, nullptr);
    if (!win) return;
    app.settingsWnd = win;
    for (int t = 0; t < 3; ++t) app.settingsTabCtrls[t].clear();
    app.settingsDetailCtrls.clear();
    app.settingsFooterCtrls.clear();
    settings_ui::applyDwmDarkTitleBar(win, app.settingsDark);

    auto addCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
        if (wcscmp(cls, L"COMBOBOX") == 0) {
            st |= CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
            h = 240;
        }
        HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | st,
            px(x), px(y), px(w), px(h), win, (HMENU)(INT_PTR)id, inst, nullptr);
        if (c) SendMessageW(c, WM_SETFONT, (WPARAM)(font ? font : app.settingsFont), TRUE);
        return c;
    };
    auto addTabCtrl = [&](int tab, const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
        HWND c = addCtrl(cls, txt, st, x, y, w, h, id, font);
        if (c && tab >= 0 && tab < 3) app.settingsTabCtrls[tab].push_back(c);
        return c;
    };
    auto addDetailCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
        HWND c = addCtrl(cls, txt, st, x, y, w, h, id, font);
        if (c) app.settingsDetailCtrls.push_back(c);
        return c;
    };
    auto addFooterCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
        HWND c = addCtrl(cls, txt, st, x, y, w, h, id, font);
        if (c) app.settingsFooterCtrls.push_back(c);
        return c;
    };

    using namespace settings_ui;
    // Minimal Typographic Header
    addCtrl(L"STATIC", tr(L"KuroCat \u8BBE\u7F6E", L"KuroCat Settings", L"Настройки KuroCat"), SS_LEFT, 20, 12, 260, 22, 0, app.settingsTitleFont);
    addCtrl(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, 20, 36, 410, 16, ID_HEADER_SUB, app.settingsSubFont);

    // 3-Tab Minimal Segmented Bar ((480 - 6) / 3 = 158)
    addCtrl(L"BUTTON", tr(L"\u5916\u89C2\u4E0E\u58F0\u97F3", L"Appearance & Sound", L"Вид и звук"), BS_OWNERDRAW | WS_TABSTOP, 23, 65, 158, 26, ID_TAB_0);
    addCtrl(L"BUTTON", tr(L"\u4E92\u52A8\u4E0E\u7CFB\u7EDF", L"Interaction & System", L"Поведение и система"), BS_OWNERDRAW | WS_TABSTOP, 181, 65, 158, 26, ID_TAB_1);
    addCtrl(L"BUTTON", tr(L"\u8D5E\u8D4F\u4F5C\u8005", L"Support Author", L"Поддержать"), BS_OWNERDRAW | WS_TABSTOP, 339, 65, 158, 26, ID_TAB_2);

    int y = 0;
    auto mid = [&](int h) { return y + (24 - h) / 2; };

    // --- Tab 0: Appearance & Sound (10 compact rows) ---
    {
        constexpr int dy = 34;
        const int xL = 36, xC = 120, xR = 264;
        y = 116;

        // 0. Cat Skin + [Delete] + [Batch Manage...]
        addTabCtrl(0, L"STATIC", tr(L"\u732B\u54AA\u76AE\u80A4", L"Cat Skin", L"Скин кота"), SS_LEFT, xL, mid(20), 80, 20, 0);
        addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, xC, y, 206, 220, ID_COAT_COMBO);
        addTabCtrl(0, L"BUTTON", tr(L"\u5220\u9664", L"Delete", L"Удалить"), BS_OWNERDRAW | WS_TABSTOP, 332, y, 52, 24, ID_BTN_DEL_SKIN);
        addTabCtrl(0, L"BUTTON", tr(L"\u6279\u91CF\u7BA1\u7406\u2026", L"Manage...", L"Скины..."), BS_OWNERDRAW | WS_TABSTOP, 390, y, 94, 24, ID_BTN_BATCH_SKINS);
        y += dy;

        // 1. Eye Color
        addTabCtrl(0, L"STATIC", tr(L"\u77B3\u8272", L"Eye Color", L"Глаза"), SS_LEFT, xL, mid(20), 80, 20, 0);
        addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, xC, y, 364, 220, ID_EYE_COMBO);
        y += dy;

        // 2. Keyboard + Import + Delete
        addTabCtrl(0, L"STATIC", tr(L"\u952E\u76D8\u914D\u8272", L"Keyboard", L"Клавиатура"), SS_LEFT, xL, mid(20), 80, 20, 0);
        addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, xC, y, 246, 220, ID_KB_COMBO);
        addTabCtrl(0, L"BUTTON", tr(L"\u5BFC\u5165", L"Import", L"Импорт"), BS_OWNERDRAW | WS_TABSTOP, 372, y, 52, 24, ID_BTN_IMPORT_KB);
        addTabCtrl(0, L"BUTTON", tr(L"\u5220\u9664", L"Delete", L"Удалить"), BS_OWNERDRAW | WS_TABSTOP, 430, y, 54, 24, ID_BTN_DEL_KB);
        y += dy;

        // 3. Keyboard Glow (master toggle + 4 marquee modes in 1 compact row)
        addTabCtrl(0, L"BUTTON", tr(L"\u952E\u76D8\u6D41\u5149", L"RGB Glow", L"Подсветка"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 140, 22, ID_CHK_MARQUEE);
        HWND mqCb = addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 184, y, 300, 140, ID_MARQUEE_MODE_COMBO);
        SendMessageW(mqCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5FAA\u73AF\u64AD\u653E\u5168\u90E8\uFF08\u81EA\u52A8\u8F6E\u6362\uFF09", L"Cycle All (Auto-Rotate)", L"Все по кругу (автосмена)"));
        SendMessageW(mqCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5355\u5411\u626B\u63CF\uFF08\u5DE6 \u2192 \u53F3\uFF09", L"Single Sweep (L -> R)", L"Одна волна (слева направо)"));
        SendMessageW(mqCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5FAA\u73AF\u73AF\u7ED5\uFF08\u65E0\u7F1D\u8854\u63A5\uFF09", L"Loop Wrap (Seamless)", L"Бесшовный цикл"));
        SendMessageW(mqCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u6D9F\u6F2A\u6269\u6563\uFF08\u4E2D\u5FC3\u5411\u4E24\u4FA7\uFF09", L"Ripple (Center -> Edges)", L"Рябь (от центра к краям)"));
        y += dy;

        // 4. Outline + 5 presets + custom
        addTabCtrl(0, L"BUTTON", tr(L"\u8F6E\u5ED3\u63CF\u8FB9", L"Outline", L"Обводка"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 144, 22, ID_CHK_OUTLINE);
        for (int i = 0; i < kuro_outline::kPresetCount; ++i) {
            addTabCtrl(0, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 320 + i * 28, mid(22), 22, 22, ID_BTN_OUTLINE_PRESET_0 + i);
        }
        addTabCtrl(0, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 462, mid(22), 22, 22, ID_BTN_OUTLINE_CUSTOM);
        y += dy;

        // 5. Scale + Reset Pose
        addTabCtrl(0, L"STATIC", tr(L"\u684C\u5BA0\u5927\u5C0F", L"Scale", L"Размер"), SS_LEFT, xL, mid(20), 80, 20, 0);
        HWND scaleSb = addTabCtrl(0, kuro_slider::kClass, L"", WS_TABSTOP, xC, mid(18), 228, 18, ID_SCALE_SCROLL);
        kuro_slider::setRange(scaleSb, 45, 250);
        addTabCtrl(0, L"STATIC", L"100%", SS_RIGHT, 354, mid(20), 44, 20, ID_SCALE_VAL);
        addTabCtrl(0, L"BUTTON", tr(L"\u91CD\u7F6E\u59FF\u52BF", L"Reset Pose", L"Сбросить"), BS_OWNERDRAW | WS_TABSTOP, 406, y, 78, 24, ID_BTN_RESET_POS);
        y += dy;

        // 6. Tilt Angle + Reset 0°
        addTabCtrl(0, L"STATIC", tr(L"\u503E\u659C\u89D2\u5EA6", L"Tilt Angle", L"Наклон"), SS_LEFT, xL, mid(20), 80, 20, 0);
        HWND rotSb = addTabCtrl(0, kuro_slider::kClass, L"", WS_TABSTOP, xC, mid(18), 228, 18, ID_ROT_SCROLL);
        kuro_slider::setRange(rotSb, -180, 180);
        addTabCtrl(0, L"STATIC", L"0\u00B0", SS_RIGHT, 354, mid(20), 44, 20, ID_ROT_VAL);
        addTabCtrl(0, L"BUTTON", tr(L"\u56DE\u6B63 0\u00B0", L"Reset 0\u00B0", L"На 0\u00B0"), BS_OWNERDRAW | WS_TABSTOP, 406, y, 78, 24, ID_BTN_RESET_ROT);
        y += dy;

        // 7. Flip Horizontal + Level Keyboard
        addTabCtrl(0, L"BUTTON", tr(L"\u6C34\u5E73\u955C\u50CF\u7FFB\u8F6C", L"Flip Horizontal", L"Отразить"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_FLIP);
        addTabCtrl(0, L"BUTTON", tr(L"\u952E\u76D8\u6C34\u5E73\u6446\u653E", L"Level Keyboard", L"Ровная клавиатура"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_LEVEL_KEYBOARD);
        y += dy;

        // 8. Key Sound
        addTabCtrl(0, L"STATIC", tr(L"\u952E\u76D8\u97F3\u6548", L"Key Sound", L"Звук клавиш"), SS_LEFT, xL, mid(20), 80, 20, 0);
        HWND soundCb = addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, xC, y, 364, 140, ID_KEY_SOUND_COMBO);
        SendMessageW(soundCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5173\u95ED", L"Off", L"Выкл."));
        SendMessageW(soundCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u7EA2\u8F74\uFF08\u7EBF\u6027 \u00B7 \u6C89\u7A33\uFF09", L"Linear (Red Switch)", L"Линейные (красные)"));
        SendMessageW(soundCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u8336\u8F74\uFF08\u6BB5\u843D \u00B7 \u6E29\u6DA6\uFF09", L"Tactile (Brown Switch)", L"Тактильные (коричневые)"));
        SendMessageW(soundCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u9752\u8F74\uFF08\u6E05\u8106 \u00B7 \u5494\u54D2\uFF09", L"Clicky (Blue Switch)", L"Кликающие (синие)"));
        SendMessageW(soundCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u9EBB\u5C06\u97F3\uFF08\u539A\u6DA6 \u00B7 \u54AF\u54D2\uFF09", L"Mahjong (Marbly Thock)", L"Маджонг (гулкий клик)"));
        y += dy;

        // 9. Cat Purring (off by default) + Unified Sound Volume Slider in 1 compact row
        addTabCtrl(0, L"STATIC", tr(L"\u547C\u565C\u4E0E\u97F3\u91CF", L"Purr & Vol", L"Мурлыканье"), SS_LEFT, xL, mid(20), 80, 20, 0);
        HWND purrCb = addTabCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, xC, y, 152, 140, ID_PURR_MODE_COMBO);
        SendMessageW(purrCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5173\u95ED", L"Off", L"Выкл."));
        SendMessageW(purrCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u6478\u5934\u4E0E\u7761\u89C9", L"Pet & Sleep", L"Поглаживание и сон"));
        SendMessageW(purrCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5E38\u9A7B\u767D\u566A\u97F3", L"Always On", L"Постоянно"));
        HWND volSb = addTabCtrl(0, kuro_slider::kClass, L"", WS_TABSTOP, 280, mid(18), 152, 18, ID_SOUND_VOLUME_SLIDER);
        kuro_slider::setRange(volSb, 0, 100);
        addTabCtrl(0, L"STATIC", L"60%", SS_RIGHT, 438, mid(20), 46, 20, ID_SOUND_VOLUME_VAL);
    }

    // --- Tab 1: Interaction & System (Core + Collapsible Animation & Bubble Details) ---
    {
        constexpr int dy = 34;
        const int xL = 36, xR = 264;
        y = 116;

        // Core Row 0: Auto Headphones | Always Hunt
        addTabCtrl(1, L"BUTTON", tr(L"\u542C\u6B4C\u81EA\u52A8\u6234\u8033\u673A", L"Music Headphones", L"Наушники при музыке"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_AUTO_HEADPHONES);
        addTabCtrl(1, L"BUTTON", tr(L"\u59CB\u7EC8\u72E9\u730E\u59FF\u6001", L"Always Hunting Pose", L"Всегда поза охоты"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_ALWAYS_HUNT);
        y += dy;

        // Core Row 1: Always On Top | Auto-Hide Fullscreen
        addTabCtrl(1, L"BUTTON", tr(L"\u5168\u5C4F\u4E0A\u65B9\u7F6E\u9876", L"Always On Top", L"Поверх всех окон"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_TOPMOST);
        addTabCtrl(1, L"BUTTON", tr(L"\u5168\u5C4F\u81EA\u52A8\u9690\u85CF", L"Auto-Hide Fullscreen", L"Скрывать в полн."), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_AUTOHIDE_FS);
        y += dy;

        // Core Row 2: Click-Through | Launch at Startup
        addTabCtrl(1, L"BUTTON", tr(L"\u9F20\u6807\u7A7F\u900F (Alt\u62D6\u52A8)", L"Click-Through (Alt)", L"Сквозные клики (Alt)"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_CLICKTHROUGH);
        addTabCtrl(1, L"BUTTON", tr(L"\u5F00\u673A\u81EA\u52A8\u542F\u52A8", L"Launch at Startup", L"Автозапуск Windows"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_AUTOSTART);
        y += dy;

        // Core Row 3: Gamepad Mode
        addTabCtrl(1, L"STATIC", tr(L"\u624B\u67C4\u6A21\u5F0F", L"Gamepad", L"Геймпад"), SS_LEFT, xL, mid(20), 110, 20, 0);
        const auto padCb = addTabCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 150, y, 334, 160, ID_GAMEPAD_COMBO);
        fillGamepadSettings(padCb, lang);
        y += dy;

        // Core Row 4: Tablet & Stylus
        addTabCtrl(1, L"STATIC", tr(L"\u6570\u4F4D\u677F\u4E0E\u89E6\u63A7\u7B14", L"Tablet & Stylus", L"Планшет"), SS_LEFT, xL, mid(20), 110, 20, 0);
        HWND tabCb = addTabCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 150, y, 334, 120, ID_TABLET_COMBO);
        SendMessageW(tabCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u81EA\u52A8\u68C0\u6D4B", L"Auto-Detect", L"Автоопределение"));
        SendMessageW(tabCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u59CB\u7EC8\u663E\u793A\u6570\u4F4D\u677F", L"Always Show Tablet", L"Всегда планшет"));
        SendMessageW(tabCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u59CB\u7EC8\u663E\u793A\u9F20\u6807", L"Always Show Mouse", L"Всегда мышь"));
        y += dy;

        // Core Row 5: OBS Capture + Hide Desktop
        addTabCtrl(1, L"STATIC", tr(L"OBS \u76F4\u64AD\u6355\u83B7", L"OBS Capture", L"Захват OBS"), SS_LEFT, xL, mid(20), 110, 20, 0);
        HWND obsCb = addTabCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 150, y, 334, 120, ID_OBS_COMBO);
        SendMessageW(obsCb, CB_SETDROPPEDWIDTH, 610, 0);
        SendMessageW(obsCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u5173\u95ED\uFF08\u6B63\u5E38\u60AC\u6D6E\uFF09", L"Off (Normal Overlay)", L"Выкл. (обычное окно поверх)"));
        SendMessageW(obsCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u900F\u660E\u7A97\u53E3\uFF08OBS / \u6296\u97F3\u76F4\u64AD\u4F34\u4FA3 WGC\uFF09", L"Transparent (OBS / Douyin WGC)", L"Прозрачное (OBS / Douyin WGC)"));
        SendMessageW(obsCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u76F4\u64AD\u7A97\u53E3\uFF08\u7EFF\u5E55 #00FF00\uFF0C\u63A8\u8350 B\u7AD9\u76F4\u64AD\u59EC / OBS\uFF09", L"Live window (#00FF00, recommended for Bilibili / OBS)", L"Окно трансляции (#00FF00, рекомендуется для Bilibili / OBS)"));
        addTabCtrl(1, L"BUTTON", tr(L"\u540E\u53F0\u9690\u85CF\u684C\u9762\u5C0F\u732B", L"Hide Desktop Cat", L"Скрыть на столе"), BS_AUTOCHECKBOX | WS_TABSTOP, 150, y + 28, 334, 22, ID_CHK_OBS_HIDE);
        y += 28 + dy;

        // Core Row 6: Language + Relaunch as Admin
        addTabCtrl(1, L"STATIC", tr(L"\u8BED\u8A00 / Language", L"Language", L"Язык"), SS_LEFT, xL, mid(20), 110, 20, 0);
        HWND langCb = addTabCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 150, y, 160, 90, ID_LANG_COMBO);
        SendMessageW(langCb, CB_ADDSTRING, 0, (LPARAM)L"\u7B80\u4F53\u4E2D\u6587");
        SendMessageW(langCb, CB_ADDSTRING, 0, (LPARAM)L"English");
        SendMessageW(langCb, CB_ADDSTRING, 0, (LPARAM)L"Русский");
        addTabCtrl(1, L"BUTTON", app.isElevated ? tr(L"\u5DF2\u7BA1\u7406\u5458\u8FD0\u884C", L"Running as Admin", L"От имени админа")
                                                : tr(L"\u7BA1\u7406\u5458\u8EAB\u4EFD\u91CD\u542F", L"Restart as Admin", L"Перезапуск (админ)"),
                   BS_OWNERDRAW | WS_TABSTOP, 320, y, 164, 24, ID_BTN_RELAUNCH_ADMIN);
        y += dy + 8;

        // Progressive Disclosure Header Button
        addTabCtrl(1, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, xL, y, 448, 32, ID_BTN_TOGGLE_DETAILS);
        y += 42;

        // Collapsible Details Section (shown when app.settingsDetailsExpanded == true)
        addDetailCtrl(L"BUTTON", tr(L"\u6309\u952E\u63D0\u793A\u6C14\u6CE1", L"Key Badges", L"Пузырьки клавиш"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_KEY_BADGES);
        addDetailCtrl(L"BUTTON", tr(L"\u9F20\u6807\u70B9\u51FB\u63D0\u793A", L"Mouse Click Badges", L"Клики мыши"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_MOUSE_BADGES);
        y += dy;

        addDetailCtrl(L"BUTTON", tr(L"\u663E\u793A\u952E\u76D8\u5B57\u7B26", L"Show Keycap Legends", L"Символы клавиш"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_KEY_LEGENDS);
        addDetailCtrl(L"BUTTON", tr(L"\u6362\u80A4\u9876\u5934\u52A8\u753B", L"Skin Swap Anim", L"Аним. смены скина"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_SKIN_SWAP);
        y += dy;

        addDetailCtrl(L"STATIC", tr(L"\u591A\u952E\u6253\u5B57\u65B9\u5F0F", L"Multi-Key Typing", L"Многоклавишный"), SS_LEFT, xL, mid(20), 110, 20, 0);
        HWND limbCb = addDetailCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 150, y, 334, 140, ID_TYPING_LIMB_COMBO);
        SendMessageW(limbCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u540E\u811A + \u5C3E\u5DF4\uFF083\u952E\u540E\u811A / 4\u952E\u5C3E\u5DF4\uFF09", L"Hind Foot + Tail (3-Key / 4-Key)", L"Задняя лапа + хвост (3 / 4)"));
        SendMessageW(limbCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u4EC5\u540E\u811A\u6253\u5B57\uFF08\u5173\u95ED\u5C3E\u5DF4\u6253\u5B57\uFF09", L"Hind Foot Only (No Tail)", L"Только задняя лапа"));
        SendMessageW(limbCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u4EC5\u5C3E\u5DF4\u6253\u5B57", L"Tail Typing Only", L"Только хвост"));
        SendMessageW(limbCb, CB_ADDSTRING, 0, (LPARAM)tr(L"\u4EC5\u4E24\u53EA\u524D\u722A\u6253\u5B57\uFF08\u5173\u95ED\u540E\u811A\u4E0E\u5C3E\u5DF4\uFF09", L"Two Front Paws Only", L"Только передние лапы"));
        y += dy;

        addDetailCtrl(L"BUTTON", tr(L"\u62CE\u8D77\u6323\u624E\u52A8\u753B", L"Scruff Lift Anim", L"Аним. за шкирку"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_DRAG_ANIM);
        addDetailCtrl(L"BUTTON", tr(L"\u5FEB\u6253\u751F\u6C14\u8868\u60C5", L"Fast-Type Anger", L"Злость при наборе"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_ANGER);
        y += dy;

        addDetailCtrl(L"BUTTON", tr(L"\u6478\u5934\u4E92\u52A8\u53CD\u5E94", L"Head Petting", L"Поглаживание"), BS_AUTOCHECKBOX | WS_TABSTOP, xL, mid(22), 220, 22, ID_CHK_PET_INTERACTION);
        addDetailCtrl(L"BUTTON", tr(L"\u542F\u52A8\u65F6\u7BA1\u7406\u5458\u8FD0\u884C", L"Run as Admin", L"Запуск от админа"), BS_AUTOCHECKBOX | WS_TABSTOP, xR, mid(22), 220, 22, ID_CHK_RUN_ADMIN);
    }

    // Bottom Clean Action Bar (Website, Workshop, GitHub, Skins Dir + Import Skin...)
    addFooterCtrl(L"BUTTON", tr(L"\u5B98\u7F51", L"Website", L"Сайт"), BS_OWNERDRAW | WS_TABSTOP, 20, H - 40, 62, 28, ID_BTN_WEBSITE);
    addFooterCtrl(L"BUTTON", tr(L"\u76AE\u80A4\u5DE5\u574A", L"Workshop", L"Мастерская"), BS_OWNERDRAW | WS_TABSTOP, 88, H - 40, 78, 28, ID_BTN_WORKSHOP);
    addFooterCtrl(L"BUTTON", L"GitHub \u2B50", BS_OWNERDRAW | WS_TABSTOP, 172, H - 40, 82, 28, ID_BTN_GITHUB);
    addFooterCtrl(L"BUTTON", tr(L"\u76AE\u80A4\u76EE\u5F55", L"Skins Dir", L"Папка"), BS_OWNERDRAW | WS_TABSTOP, 260, H - 40, 84, 28, ID_BTN_OPEN_SKINS_DIR);
    addFooterCtrl(L"BUTTON", tr(L"\u5BFC\u5165\u76AE\u80A4\u2026", L"Import Skin...", L"Импорт скина..."), BS_OWNERDRAW | WS_TABSTOP, 382, H - 40, 118, 28, ID_BTN_IMPORT_SKIN);

    restyleSettingsControls(win);
    settings_ui::rebuildCombosAndSync(app);
    switchSettingsTab(app, app.settingsTab);
    ShowWindow(win, SW_SHOWNORMAL);
    SetForegroundWindow(win);
}

namespace update_ui {
constexpr int ID_UPD_HEADING   = 3001;
constexpr int ID_UPD_BODY      = 3002;
constexpr int ID_UPD_SECONDARY = 3003;
#ifndef DM_GETDEFID
#define DM_GETDEFID (WM_USER + 0)
#endif
#ifndef DC_HASDEFID
#define DC_HASDEFID 0x534B
#endif

float monitorDpiScale(HMONITOR mon) {
    if (mon) {
        if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
            using GetDpiForMonFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto fn = (GetDpiForMonFn)(void*)GetProcAddress(shcore, "GetDpiForMonitor");
            UINT dx = 96, dy = 96;
            bool ok = (fn && SUCCEEDED(fn(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dy > 0);
            FreeLibrary(shcore);
            if (ok) return (float)dy / 96.0f;
        }
    }
    HDC screen = GetDC(nullptr);
    float s = screen ? (GetDeviceCaps(screen, LOGPIXELSY) / 96.0f) : 1.0f;
    if (screen) ReleaseDC(nullptr, screen);
    return s > 0.0f ? s : 1.0f;
}

int measureTextWidth(HWND refWnd, HFONT font, const std::wstring& text) {
    if (text.empty()) return 0;
    HDC screen = GetDC(refWnd);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ oldF = mem ? SelectObject(mem, font) : nullptr;
    RECT rc = { 0, 0, 0, 0 };
    if (mem) {
        DrawTextW(mem, text.c_str(), (int)text.size(), &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, oldF);
        DeleteDC(mem);
    }
    if (screen) ReleaseDC(refWnd, screen);
    return (int)(rc.right - rc.left);
}

int measureWrappedTextHeight(HWND refWnd, HFONT font, const std::wstring& text, int widthPx) {
    if (text.empty()) return 0;
    HDC screen = GetDC(refWnd);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ oldF = mem ? SelectObject(mem, font) : nullptr;
    RECT rc = { 0, 0, std::max(40, widthPx), 0 };
    if (mem) {
        DrawTextW(mem, text.c_str(), (int)text.size(), &rc,
                  DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
        SelectObject(mem, oldF);
        DeleteDC(mem);
    }
    if (screen) ReleaseDC(refWnd, screen);
    return std::max(16, (int)(rc.bottom - rc.top));
}

void cleanupGdiResources(AppState& app) {
    if (app.updateFont) { DeleteObject(app.updateFont); app.updateFont = nullptr; }
    if (app.updateBoldFont) { DeleteObject(app.updateBoldFont); app.updateBoldFont = nullptr; }
    if (app.updateHeadingFont) { DeleteObject(app.updateHeadingFont); app.updateHeadingFont = nullptr; }
    if (app.updateBgBrush) { DeleteObject(app.updateBgBrush); app.updateBgBrush = nullptr; }
}
} // namespace update_ui

LRESULT CALLBACK updateWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* app = g_app;
    switch (msg) {
        case WM_ERASEBKGND:
            if (app && app->updateBgBrush) {
                RECT rc = {};
                GetClientRect(hwnd, &rc);
                FillRect((HDC)wParam, &rc, app->updateBgBrush);
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC:
            if (app && app->updateBgBrush) {
                HDC hdc = (HDC)wParam;
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, app->updateDark ? RGB(236, 238, 242) : RGB(28, 30, 34));
                return (LRESULT)app->updateBgBrush;
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (app) {
                HDC screen = GetDC(hwnd);
                float dpi = screen ? (GetDeviceCaps(screen, LOGPIXELSY) / 96.0f) : 1.0f;
                if (screen) ReleaseDC(hwnd, screen);
                int icoSz = std::max(24, (int)std::lround(36.0f * dpi));
                int icoX = std::max(14, (int)std::lround(20.0f * dpi));
                int icoY = std::max(14, (int)std::lround(20.0f * dpi));
                LPCWSTR iconId = app->updateIsWarning ? IDI_WARNING : IDI_INFORMATION;
                HICON hIco = (HICON)LoadImageW(nullptr, iconId, IMAGE_ICON, icoSz, icoSz, LR_SHARED);
                if (!hIco) hIco = LoadIconW(nullptr, iconId);
                if (hIco) {
                    DrawIconEx(hdc, icoX, icoY, hIco, icoSz, icoSz, 0, nullptr, DI_NORMAL);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case DM_GETDEFID:
            if (app) return MAKELRESULT((WORD)app->updateDefaultBtnId, DC_HASDEFID);
            break;
        case WM_COMMAND: {
            if (!app) return 0;
            int id = LOWORD(wParam);
            if (id == IDOK) {
                UpdateDialogKind kind = app->updateDialogKind;
                std::wstring url = app->updateDialogUrl.empty() ? UPDATE_PAGE_URL : app->updateDialogUrl;
                if (kind == UpdateDialogKind::UpdateAvailable) {
                    app->settings.suppressAutoUpdatePrompt = false;
                    app->settings.saveToRegistry();
                    DestroyWindow(hwnd);
                    startInAppUpdate(*app);
                } else if (kind == UpdateDialogKind::DownloadFailed) {
                    DestroyWindow(hwnd);
                    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            if (id == update_ui::ID_UPD_SECONDARY) {
                std::wstring url = app->updateDialogUrl.empty() ? UPDATE_PAGE_URL : app->updateDialogUrl;
                DestroyWindow(hwnd);
                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (id == IDCANCEL) {
                if (app->updateDialogKind == UpdateDialogKind::UpdateAvailable) {
                    app->settings.suppressAutoUpdatePrompt = true;
                    app->settings.saveToRegistry();
                }
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (app && app->updateWnd == hwnd) {
                app->updateWnd = nullptr;
                app->updateDialogKind = UpdateDialogKind::None;
                app->updateDialogUrl.clear();
                update_ui::cleanupGdiResources(*app);
                if (!app->replacingUpdateWnd) {
                    restoreTopmostAfterUpdateDialog(*app);
                }
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void showUpdateResultWindow(AppState& app,
                            UpdateDialogKind kind,
                            const std::wstring& title,
                            const std::wstring& heading,
                            const std::wstring& body,
                            bool isWarning,
                            bool bringToFront,
                            const std::wstring& url,
                            const std::wstring& primaryLabel,
                            const std::wstring& secondaryLabel,
                            const std::wstring& cancelLabel) {
    if (app.updateWnd && IsWindow(app.updateWnd)) {
        app.replacingUpdateWnd = true;
        DestroyWindow(app.updateWnd);
        app.replacingUpdateWnd = false;
    }
    update_ui::cleanupGdiResources(app);

    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = updateWndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = UPDATE_WINDOW_CLASS;
        registered = RegisterClassExW(&wc) != 0;
    }

    POINT curPt = {};
    GetCursorPos(&curPt);
    HWND fg = GetForegroundWindow();
    HMONITOR mon = (fg && IsWindow(fg) && IsWindowVisible(fg) && fg != app.hwnd && fg != app.menuOwnerHwnd)
        ? MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST)
        : MonitorFromPoint(curPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    RECT work = {};
    if (GetMonitorInfoW(mon, &mi)) {
        work = mi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }

    float dpiScale = update_ui::monitorDpiScale(mon);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT frameRc = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&frameRc, style, FALSE, 0);
    int frameW = frameRc.right - frameRc.left, frameH = frameRc.bottom - frameRc.top;
    int maxClientW = std::max(320, (int)(work.right - work.left) - frameW - 24);
    int maxClientH = std::max(180, (int)(work.bottom - work.top) - frameH - 24);
    const int baseW = 472;
    float k = std::min(dpiScale, (float)maxClientW / (float)baseW);
    if (k < 0.65f) k = 0.65f;
    auto px = [&](int v) { return (int)std::lround(v * k); };

    app.updateDark = settings_ui::isWindowsDarkMode();
    app.updateIsWarning = isWarning;
    app.updateDialogKind = kind;
    app.updateDialogUrl = url;
    app.updateDefaultBtnId = IDOK;
    app.updateBgBrush = CreateSolidBrush(app.updateDark ? RGB(32, 32, 36) : RGB(246, 246, 248));
    app.updateFont = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    app.updateBoldFont = CreateFontW(-px(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    app.updateHeadingFont = CreateFontW(-px(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    int clientW = px(baseW);
    int textX = px(72);
    int textW = std::max(120, clientW - textX - px(22));
    int headH = update_ui::measureWrappedTextHeight(nullptr, app.updateHeadingFont, heading, textW) + px(2);
    int bodyH = update_ui::measureWrappedTextHeight(nullptr, app.updateFont, body, textW) + px(6);
    int btnH = px(28);
    int btnY = std::max(px(72), px(20) + headH + px(8) + bodyH + px(18));
    int clientH = std::min(maxClientH, btnY + btnH + px(18));
    if (clientH < btnY + btnH + px(12)) {
        btnY = std::max(px(40), clientH - btnH - px(14));
        bodyH = std::max(px(24), btnY - (px(20) + headH + px(8) + px(10)));
    }

    RECT rc = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int winW = rc.right - rc.left, winH = rc.bottom - rc.top;
    int posX = std::max((int)work.left, (int)(work.left + work.right - winW) / 2);
    int posY = std::max((int)work.top, (int)(work.top + work.bottom - winH) / 2);

    // Yield topmost on the cat / dressing room before showing the non-modal dialog so the
    // dialog is never obscured by the overlay window while remaining non-topmost itself.
    demoteTopmostForUpdateDialog(app);

    HWND win = CreateWindowExW(0, UPDATE_WINDOW_CLASS, title.c_str(), style,
        posX, posY, winW, winH, nullptr, nullptr, inst, nullptr);
    if (!win) {
        update_ui::cleanupGdiResources(app);
        app.updateDialogKind = UpdateDialogKind::None;
        app.updateDialogUrl.clear();
        restoreTopmostAfterUpdateDialog(app);
        return;
    }
    app.updateWnd = win;
    settings_ui::applyDwmDarkTitleBar(win, app.updateDark);

    HWND hHead = CreateWindowExW(0, L"STATIC", heading.c_str(),
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_EDITCONTROL | SS_NOPREFIX,
        textX, px(20), textW, headH, win, (HMENU)(INT_PTR)update_ui::ID_UPD_HEADING, inst, nullptr);
    if (hHead) SendMessageW(hHead, WM_SETFONT, (WPARAM)app.updateHeadingFont, TRUE);

    HWND hBody = CreateWindowExW(0, L"STATIC", body.c_str(),
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_EDITCONTROL | SS_NOPREFIX,
        textX, px(20) + headH + px(8), textW, bodyH, win, (HMENU)(INT_PTR)update_ui::ID_UPD_BODY, inst, nullptr);
    if (hBody) SendMessageW(hBody, WM_SETFONT, (WPARAM)app.updateFont, TRUE);

    int rightEdge = clientW - px(20);
    int btnGap = px(8);
    auto addBtn = [&](const std::wstring& label, int id, bool isDefault) {
        if (label.empty()) return;
        HFONT fnt = isDefault ? app.updateBoldFont : app.updateFont;
        int measuredW = update_ui::measureTextWidth(win, fnt, label);
        int bw = std::clamp(measuredW + px(28), px(84), px(176));
        rightEdge -= bw;
        HWND b = CreateWindowExW(0, L"BUTTON", label.c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | (isDefault ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
            rightEdge, btnY, bw, btnH, win, (HMENU)(INT_PTR)id, inst, nullptr);
        if (b) SendMessageW(b, WM_SETFONT, (WPARAM)fnt, TRUE);
        rightEdge -= btnGap;
    };

    // Add right-to-left: Cancel -> Secondary -> Primary
    addBtn(cancelLabel, IDCANCEL, false);
    addBtn(secondaryLabel, update_ui::ID_UPD_SECONDARY, false);
    addBtn(primaryLabel, IDOK, true);

    bool fullscreenFg = isForegroundFullscreen(app.hwnd);
    bool shouldSurface = bringToFront || !fullscreenFg;
    ShowWindow(win, SW_SHOWNOACTIVATE);
    if (shouldSurface) {
        // Briefly raise via HWND_TOPMOST -> HWND_NOTOPMOST so the dialog appears visibly
        // above normal windows the user switched to, without staying permanently topmost.
        SetWindowPos(win, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(win, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        SetWindowPos(win, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    if (app.hwnd && IsWindow(app.hwnd) && app.isVisible && !app.hiddenByFullscreen &&
        !(app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop)) {
        SetWindowPos(app.hwnd, win, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if (shouldSurface) {
        AllowSetForegroundWindow(ASFW_ANY);
        BringWindowToTop(win);
        SetForegroundWindow(win);
        if (GetForegroundWindow() == win) {
            if (HWND defBtn = GetDlgItem(win, IDOK)) SetFocus(defBtn);
        }
    }
}

void showChangelogWindow(AppState& app) {
    const int lang = app.settings.language;
    std::string verUtf8;
    for (wchar_t ch : std::wstring(APP_VERSION)) verUtf8.push_back((char)ch);
    app.settings.lastSeenChangelogVersion = verUtf8;
    app.settings.saveToRegistry();

    std::wstring title = (lang == UI_LANG_EN)
        ? (L"KuroCat v" + std::wstring(APP_VERSION) + L" What's New")
        : (lang == UI_LANG_RU)
        ? (L"KuroCat v" + std::wstring(APP_VERSION) + L": что нового")
        : (L"KuroCat v" + std::wstring(APP_VERSION) + L" \u66F4\u65B0\u65E5\u5FD7");
    std::wstring heading = (lang == UI_LANG_EN)
        ? (L"Welcome to KuroCat v" + std::wstring(APP_VERSION))
        : (lang == UI_LANG_RU)
        ? (L"Добро пожаловать в KuroCat v" + std::wstring(APP_VERSION))
        : (L"\u6B22\u8FCE\u4F7F\u7528 KuroCat v" + std::wstring(APP_VERSION) + L"\uFF01\u672C\u6B21\u6838\u5FC3\u5347\u7EA7\uFF1A");
    std::wstring body = pickLang(lang,
        L"• 修复顶头切换猫咪动画（#151）：彻底修复睡眠/闲置状态下切换皮肤时顶头动画被回退中断、皮肤增删后缓存未即时刷新及帧循环唤醒时序问题。\n\n"
        L"• 修复 OBS 透明直播捕获与多屏视线校准（#89）：修复开启「隐藏桌面 + OBS 透明直播捕获」及异形/负坐标多显示器 DPI 场景下屏外坐标污染导致的窗口位置漂移与眼神追踪方向错位。\n\n"
        L"• 皮肤工坊复刻经典默认狸花猫（#181）：初代内置狸花猫已官方复刻上架皮肤工坊，可随时下载导入。",
        L"• Fixed Head-Bump Skin Swap Animation (#151): Fixed an issue where switching skins while sleeping or idle could interrupt or skip the head-bump transition, along with stale skin caches and frame-loop wake timing across all platforms.\n\n"
        L"• Fixed OBS Transparent Capture & Multi-Monitor Gaze (#89): Fixed window anchor drift and off-target eye tracking caused by off-screen parking coordinates under Hide Desktop + Transparent Live Capture and negative/mixed-DPI multi-monitor layouts.\n\n"
        L"• Classic Default Tabby in Workshop (#181): The original built-in tabby cat is now officially recreated and available in the Skin Workshop.",
        L"• Исправлена анимация смены скина с ударом головой (#151): устранены прерывания анимации в режиме сна/простоя, устаревший кэш скинов и сбои пробуждения цикла кадров на всех платформах.\n\n"
        L"• Исправлено отслеживание взгляда в режиме OBS с скрытием рабочего стола (#89): устранены смещение позиции окна и неверное направление взгляда при скрытии за пределы экрана и на многомониторных конфигурациях с разным DPI.\n\n"
        L"• Классический полосатый кот в Мастерской (#181): оригинальный встроенный полосатый кот официально воссоздан и доступен в Мастерской скинов."
    );
    showUpdateResultWindow(
        app, UpdateDialogKind::UpToDate, title, heading, body, false, false,
        L"", pickLang(lang,L"知道了",L"Got It",L"Понятно"), L"", L"");
}

void handleUpdateCheckResult(AppState& app, const UpdateCheckResult& res) {
    const int lang = app.settings.language;
    if (res.ok && res.hasUpdate) {
        app.availableUpdateVersion = res.latestTag;
        app.availableUpdateUrl = res.releaseUrl;
        app.availableUpdateSha256 = res.sha256;
        app.availableUpdateGithubPath = res.githubPath;
        app.availableUpdateMirrorPath = res.mirrorPath;
        if (!res.manual && app.settings.suppressAutoUpdatePrompt) return;

        // No Russian notes are published; Russian falls back to the English notes.
        std::wstring rawNotes = (lang != UI_LANG_ZH)
            ? (!res.notesEn.empty() ? res.notesEn : (!res.notes.empty() ? res.notes : res.notesZh))
            : (!res.notesZh.empty() ? res.notesZh : (!res.notes.empty() ? res.notes : res.notesEn));
        std::wstring releaseNotes = formatReleaseNotes(rawNotes);
        std::wstring notesBlock;
        if (!releaseNotes.empty()) {
            notesBlock = (pickLang(lang, L"\n\n\u66F4\u65B0\u5185\u5BB9\uFF1A\n", L"\n\nWhat's New:\n", L"\n\nЧто нового:\n")) + releaseNotes;
        }

        std::wstring title = pickLang(lang, L"KuroCat \u66F4\u65B0\u63D0\u9192", L"KuroCat Update Available", L"Доступно обновление KuroCat");
        std::wstring heading = (lang == UI_LANG_EN)
            ? (L"New KuroCat version " + res.latestTag + L" is available")
            : (lang == UI_LANG_RU)
            ? (L"Доступна новая версия KuroCat " + res.latestTag)
            : (L"\u53D1\u73B0 KuroCat \u65B0\u7248\u672C " + res.latestTag);
        std::wstring body = (lang == UI_LANG_EN)
            ? (L"Current version: v" + std::wstring(APP_VERSION)
                + L"\nRunning executable: " + currentExePath()
                + notesBlock
                + L"\n\nIf you already downloaded the new version, double-click the new exe to replace this copy automatically."
                + L"\n\nClick \"Update Now\" to download, update, and restart automatically.\nClick \"Later\" to stop automatic update prompts (you can still check manually from the menu).")
            : (lang == UI_LANG_RU)
            ? (L"Текущая версия: v" + std::wstring(APP_VERSION)
                + L"\nЗапущенный файл: " + currentExePath()
                + notesBlock
                + L"\n\nЕсли новая версия уже скачана, просто запустите новый exe — он сам заменит эту копию."
                + L"\n\nНажмите «Обновить сейчас», чтобы скачать обновление, установить его и перезапустить программу.\nНажмите «Не сейчас», чтобы больше не показывать автоматические напоминания (проверить вручную можно из меню).")
            : (L"\u5F53\u524D\u7248\u672C\uFF1Av" + std::wstring(APP_VERSION)
                + L"\n\u5F53\u524D\u8FD0\u884C\u7684\u7A0B\u5E8F\uFF1A" + currentExePath()
                + notesBlock
                + L"\n\n\u5982\u679C\u4F60\u5DF2\u7ECF\u4E0B\u8F7D\u8FC7\u65B0\u7248\uFF0C\u76F4\u63A5\u53CC\u51FB\u65B0\u7248 exe \u5373\u53EF\u81EA\u52A8\u66FF\u6362\u6389\u8FD9\u4E2A\u65E7\u7248\u3002"
                + L"\n\n\u70B9\u51FB\u300C\u7ACB\u5373\u66F4\u65B0\u300D\u5C06\u81EA\u52A8\u4E0B\u8F7D\u5E76\u66F4\u65B0\u91CD\u542F\uFF1B\n\u70B9\u51FB\u300C\u6682\u4E0D\u66F4\u65B0\u300D\u540E\u7EED\u5C06\u4E0D\u518D\u81EA\u52A8\u5F39\u7A97\u63D0\u9192\uFF08\u968F\u65F6\u53EF\u5728\u53F3\u952E\u83DC\u5355\u70B9\u51FB\u300C\u68C0\u67E5\u66F4\u65B0\u300D\uFF09\u3002");
        const bool canAutoInstall = kuro_update::isLowerHex64(res.sha256);
        if (!canAutoInstall) {
            // GitHub (the source of the checksum) was unreachable: offer the download page only.
            body += pickLang(lang, L"\n\n\u6682\u65F6\u65E0\u6CD5\u8FDE\u63A5 GitHub \u6821\u9A8C\u66F4\u65B0\u5305\uFF0C\u4E0D\u80FD\u81EA\u52A8\u5B89\u88C5\uFF1B\u70B9\u51FB\u300C\u7ACB\u5373\u66F4\u65B0\u300D\u5C06\u6253\u5F00\u4E0B\u8F7D\u9875\u3002",
                 L"\n\nAutomatic install is unavailable right now because the update could not be verified against GitHub. \"Update Now\" will open the download page instead.", L"\n\nСейчас не удаётся проверить обновление через GitHub, поэтому автоматическая установка недоступна. «Обновить сейчас» откроет страницу загрузки.");
        }
        showUpdateResultWindow(
            app, UpdateDialogKind::UpdateAvailable, title, heading, body, false, res.manual,
            res.releaseUrl,
            pickLang(lang, L"\u7ACB\u5373\u66F4\u65B0", L"Update Now", L"Обновить сейчас"),
            pickLang(lang, L"\u6253\u5F00\u4E0B\u8F7D\u9875", L"Download Page", L"Страница загрузки"),
            pickLang(lang, L"\u6682\u4E0D\u66F4\u65B0", L"Later", L"Не сейчас"));
    } else if (res.manual) {
        if (res.ok) {
            std::wstring title = pickLang(lang, L"KuroCat \u68C0\u67E5\u66F4\u65B0", L"KuroCat Check for Updates", L"KuroCat: проверка обновлений");
            std::wstring heading = pickLang(lang, L"\u5DF2\u662F\u6700\u65B0\u7248\u672C", L"You are up to date", L"У вас последняя версия");
            std::wstring body = (lang == UI_LANG_EN)
                ? (L"Current version v" + std::wstring(APP_VERSION) + L" is already the latest version.")
                : (lang == UI_LANG_RU)
                ? (L"Версия v" + std::wstring(APP_VERSION) + L" — последняя.")
                : (L"\u5F53\u524D\u7248\u672C v" + std::wstring(APP_VERSION) + L" \u5DF2\u662F\u6700\u65B0\u7248\u672C\u3002");
            showUpdateResultWindow(
                app, UpdateDialogKind::UpToDate, title, heading, body, false, true,
                UPDATE_PAGE_URL,
                pickLang(lang, L"\u597D", L"OK", L"ОК"), L"", L"");
        } else {
            std::wstring title = pickLang(lang, L"KuroCat \u68C0\u67E5\u66F4\u65B0", L"KuroCat Check for Updates", L"KuroCat: проверка обновлений");
            std::wstring heading = pickLang(lang, L"\u65E0\u6CD5\u8FDE\u63A5\u5230\u66F4\u65B0\u670D\u52A1\u5668", L"Unable to check for updates", L"Не удалось проверить обновления");
            std::wstring body = pickLang(lang, L"\u65E0\u6CD5\u8FDE\u63A5\u5230\u66F4\u65B0\u670D\u52A1\u5668\uFF0C\u8BF7\u7A0D\u540E\u91CD\u8BD5\u6216\u68C0\u67E5\u7F51\u7EDC\u3002",
                 L"Could not reach the update server. Please check your network connection and try again later.", L"Не удалось связаться с сервером обновлений. Проверьте подключение к сети и попробуйте позже.");
            showUpdateResultWindow(
                app, UpdateDialogKind::CheckFailed, title, heading, body, true, true,
                UPDATE_PAGE_URL,
                pickLang(lang, L"\u597D", L"OK", L"ОК"),
                pickLang(lang, L"\u6253\u5F00\u4E0B\u8F7D\u9875", L"Download Page", L"Страница загрузки"),
                L"");
        }
    }
}

void handleUpdateDownloadResult(AppState& app, const UpdateDownloadResult& res) {
    bool launched = false;
    if (res.ok && !res.newExePath.empty() && !res.targetExePath.empty()) {
        std::wstring args = L"--apply-update " + std::to_wstring(GetCurrentProcessId())
                          + L" \"" + res.targetExePath + L"\"";
        launched = launchProcessArgs(res.newExePath, args);
    }
    if (launched) {
        quitApp(app);
        return;
    }
    const int lang = app.settings.language;
    std::wstring url = !app.availableUpdateUrl.empty() ? app.availableUpdateUrl : UPDATE_PAGE_URL;
    std::wstring title = pickLang(lang, L"KuroCat \u81EA\u52A8\u66F4\u65B0", L"KuroCat Auto Update", L"Автообновление KuroCat");
    std::wstring heading = pickLang(lang, L"\u81EA\u52A8\u4E0B\u8F7D\u6216\u66FF\u6362\u5B89\u88C5\u5305\u5931\u8D25", L"Automatic update failed", L"Не удалось обновить автоматически");
    std::wstring body = pickLang(lang, L"\u81EA\u52A8\u4E0B\u8F7D\u6216\u66FF\u6362\u5B89\u88C5\u5305\u5931\u8D25\uFF0C\u662F\u5426\u6253\u5F00\u4E0B\u8F7D\u9875\u624B\u52A8\u4E0B\u8F7D\uFF1F",
         L"Failed to download or replace the executable. Would you like to open the download page to download manually?", L"Не удалось скачать, проверить или заменить программу. Открыть страницу загрузки, чтобы обновить вручную?");
    showUpdateResultWindow(
        app, UpdateDialogKind::DownloadFailed, title, heading, body, true, true,
        url,
        pickLang(lang, L"\u6253\u5F00\u4E0B\u8F7D\u9875", L"Open Download Page", L"Открыть страницу загрузки"),
        L"",
        pickLang(lang, L"\u53D6\u6D88", L"Cancel", L"Отмена"));
}

void showContextMenu(AppState& app, POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    const int lang = app.settings.language;
    auto tr = [&](const wchar_t* zh, const wchar_t* eng, const wchar_t* ru) -> const wchar_t* { return pickLang(lang, zh, eng, ru); };

    // 1. Merged 1-line Status + Today Stats (clickable to relaunch/fix if admin-blocked or Raw Input inactive)
    const bool adminBlocked = (!app.isElevated && app.lastBlockedForegroundTime > 0.0 && nowSeconds() - app.lastBlockedForegroundTime < 600.0);
    if (adminBlocked) {
        AppendMenuW(menu, MF_STRING, CMD_RELAUNCH_ADMIN,
            tr(L"\u26A0 \u68C0\u6D4B\u5230\u7BA1\u7406\u5458\u7A97\u53E3\u62E6\u622A\u952E\u76D8 \u2014 \u70B9\u6B64\u7BA1\u7406\u5458\u91CD\u542F",
               L"\u26A0 Admin app blocked keys \u2014 Restart as Admin",
               L"\u26A0 Окно администратора перехватывает клавиши \u2014 перезапустить"));
    } else if (!app.input.isRawInputRegistered) {
        if (!app.isElevated) {
            AppendMenuW(menu, MF_STRING, CMD_RELAUNCH_ADMIN,
                tr(L"\u26A0 Raw Input \u672A\u542F\u52A8 \u2014 \u70B9\u6B64\u4EE5\u7BA1\u7406\u5458\u8EAB\u4EFD\u91CD\u542F",
                   L"\u26A0 Raw Input Inactive \u2014 Restart as Admin",
                   L"\u26A0 Raw Input не активен \u2014 перезапустить от админа"));
        } else {
            AppendMenuW(menu, MF_STRING | MF_GRAYED, 0,
                tr(L"\u26A0 Raw Input \u672A\u542F\u52A8", L"\u26A0 Raw Input Inactive", L"\u26A0 Raw Input не активен"));
        }
    } else {
        std::wstring summary = (lang == UI_LANG_EN)
            ? (L"\U0001F7E2 Active \u00B7 Today " + std::to_wstring(app.input.totalKeystrokesToday)
                + L" \u00B7 KPM " + std::to_wstring(app.input.currentKPM())
                + L" \u00B7 Pets " + std::to_wstring(app.physics.totalPetSessions))
            : (lang == UI_LANG_RU)
            ? (L"\U0001F7E2 Активно \u00B7 Сегодня " + std::to_wstring(app.input.totalKeystrokesToday)
                + L" \u00B7 KPM " + std::to_wstring(app.input.currentKPM())
                + L" \u00B7 Погладили " + std::to_wstring(app.physics.totalPetSessions))
            : (L"\U0001F7E2 \u76D1\u542C\u4E2D \u00B7 \u4ECA\u65E5 " + std::to_wstring(app.input.totalKeystrokesToday)
                + L" \u952E \u00B7 KPM " + std::to_wstring(app.input.currentKPM())
                + L" \u00B7 \u6478\u732B " + std::to_wstring(app.physics.totalPetSessions));
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, summary.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // 2. Hide / Show Pet
    AppendMenuW(menu, MF_STRING, CMD_TOGGLE_VISIBLE,
        app.isVisible ? tr(L"\u9690\u85CF\u684C\u5BA0", L"Hide Pet", L"Скрыть питомца")
                      : tr(L"\U0001F431 \u663E\u793A\u684C\u5BA0", L"\U0001F431 Show Pet", L"\U0001F431 Показать питомца"));
    if (!app.isVisible) {
        SetMenuDefaultItem(menu, CMD_TOGGLE_VISIBLE, FALSE);
    }

    // 3. Cat Skin submenu (4 built-in + imported + Import / Open Skins Folder / Workshop)
    HMENU coatMenu = CreatePopupMenu();
    bool customActive = app.skins.find(app.settings.customSkin) != nullptr;
    auto coatCheck = [&](CatCoatTheme c) -> UINT { return !customActive && app.settings.coatTheme == c ? MF_CHECKED : 0; };
    AppendMenuW(coatMenu, MF_STRING | coatCheck(CatCoatTheme::ClassicBlack), CMD_COAT_BLACK, tr(L"\u7ECF\u5178\u5C0F\u9ED1\u732B (\u539F\u7248)", L"Classic Black Cat", L"Классический чёрный кот"));
    AppendMenuW(coatMenu, MF_STRING | coatCheck(CatCoatTheme::Siamese), CMD_COAT_SIAMESE, tr(L"\u6316\u7164\u66B9\u7F57\u732B", L"Siamese Cat", L"Сиамский кот"));
    AppendMenuW(coatMenu, MF_STRING | coatCheck(CatCoatTheme::Shorthair), CMD_COAT_SHORTHAIR, tr(L"\u7F8E\u77ED\uFF08\u94F6\u864E\u6591\u52A0\u767D\uFF09", L"Silver Tabby Shorthair", L"Серебристый табби с белым"));
    AppendMenuW(coatMenu, MF_STRING | coatCheck(CatCoatTheme::OrangeWhite), CMD_COAT_ORANGE_WHITE, tr(L"\u6A58\u767D\u732B", L"Orange & White Cat", L"Рыже-белый кот"));
    size_t listed = std::min<size_t>(app.skins.skins.size(), CMD_SKIN_RANGE);
    if (listed) AppendMenuW(coatMenu, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < listed; ++i) {
        const SkinSpec& s = app.skins.skins[i];
        AppendMenuW(coatMenu, MF_STRING | (app.settings.customSkin == s.id ? MF_CHECKED : 0),
                    CMD_SKIN_SELECT_BASE + (UINT)i, utf8ToWide(app.skins.displayName(s)).c_str());
    }
    AppendMenuW(coatMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(coatMenu, MF_STRING, CMD_IMPORT_SKIN, tr(L"\u5BFC\u5165\u76AE\u80A4\u2026", L"Import Skin...", L"Импорт скина..."));
    AppendMenuW(coatMenu, MF_STRING, CMD_OPEN_SKINS_DIR, tr(L"\u6253\u5F00\u76AE\u80A4\u76EE\u5F55", L"Open Skins Folder", L"Открыть папку скинов"));
    AppendMenuW(coatMenu, MF_STRING, CMD_OPEN_WORKSHOP, tr(L"\u6253\u5F00\u76AE\u80A4\u5DE5\u574A\u2026", L"Open Skin Workshop...", L"Открыть мастерскую скинов..."));
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)coatMenu, tr(L"\u732B\u54AA\u76AE\u80A4 \U0001F431", L"Cat Skin \U0001F431", L"Скин кота \U0001F431"));

    // 4. Plugins (.kuroplugin v1) submenu
    HMENU pluginMenu = CreatePopupMenu();
    size_t listedPlugins = std::min<size_t>(app.plugins.plugins.size(), CMD_SKIN_RANGE);
    for (size_t i = 0; i < listedPlugins; ++i) {
        const auto& p = app.plugins.plugins[i];
        std::wstring label = utf8ToWide(p.spec.manifest.localizedName(app.settings.language));
        AppendMenuW(pluginMenu, MF_STRING | (p.enabled ? MF_CHECKED : 0),
                    CMD_PLUGIN_TOGGLE_BASE + (UINT)i, label.c_str());
    }
    if (listedPlugins > 0) {
        AppendMenuW(pluginMenu, MF_SEPARATOR, 0, nullptr);
        HMENU delPluginMenu = CreatePopupMenu();
        for (size_t i = 0; i < listedPlugins; ++i) {
            std::wstring label = L"\U0001F5D1 " + utf8ToWide(app.plugins.plugins[i].spec.manifest.localizedName(app.settings.language));
            AppendMenuW(delPluginMenu, MF_STRING, CMD_PLUGIN_DELETE_BASE + (UINT)i, label.c_str());
        }
        AppendMenuW(pluginMenu, MF_POPUP, (UINT_PTR)delPluginMenu,
                    tr(L"\U0001F5D1 \u5220\u9664\u63D2\u4EF6\u2026", L"\U0001F5D1 Delete Plugin...", L"\U0001F5D1 Удалить плагин..."));
        AppendMenuW(pluginMenu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(pluginMenu, MF_STRING, CMD_PLUGIN_IMPORT,
                tr(L"\u5BFC\u5165\u63D2\u4EF6 (.kuroplugin)\u2026", L"Import Plugin (.kuroplugin)...", L"Импорт плагина (.kuroplugin)..."));
    AppendMenuW(pluginMenu, MF_STRING, CMD_PLUGIN_OPEN_FOLDER,
                tr(L"\u6253\u5F00\u63D2\u4EF6\u76EE\u5F55", L"Open Plugins Folder", L"Открыть папку плагинов"));
    AppendMenuW(pluginMenu, MF_STRING, CMD_PLUGIN_OPEN_MARKET,
                tr(L"\u6D4F\u89C8\u63D2\u4EF6\u5E02\u573A\u2026", L"Browse Plugin Market...", L"Открыть магазин плагинов..."));
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)pluginMenu,
                tr(L"\u63D2\u4EF6 \U0001F9E9", L"Plugins \U0001F9E9", L"Плагины \U0001F9E9"));

    // 5. Full Click-Through
    AppendMenuW(menu, MF_STRING | (app.settings.fullClickThrough ? MF_CHECKED : 0), CMD_TOGGLE_CLICKTHROUGH,
        tr(L"\u5B8C\u5168\u9F20\u6807\u7A7F\u900F\uFF08\u6309\u4F4F Alt \u62D6\u52A8\uFF09",
           L"Full Click-Through (Hold Alt)",
           L"Сквозные клики (зажмите Alt)"));

    // 6. Settings…
    AppendMenuW(menu, MF_STRING, CMD_OPEN_SETTINGS, tr(L"\u2699\uFE0F \u8BBE\u7F6E\u2026", L"\u2699\uFE0F Settings...", L"\u2699\uFE0F Настройки..."));

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // 7. Check for Updates
    if (!app.availableUpdateVersion.empty()) {
        std::wstring upTxt = app.isUpdating
            ? (std::wstring(tr(L"\u23F3 \u6B63\u5728\u4E0B\u8F7D\u66F4\u65B0 ", L"\u23F3 Downloading update ", L"\u23F3 Загрузка обновления ")) + app.availableUpdateVersion + L"...")
            : (std::wstring(tr(L"\U0001F195 \u53D1\u73B0\u65B0\u7248\u672C ", L"\U0001F195 Update Available ", L"\U0001F195 Доступно обновление ")) + app.availableUpdateVersion);
        AppendMenuW(menu, MF_STRING | (app.isUpdating ? MF_GRAYED : 0), CMD_OPEN_UPDATE, upTxt.c_str());
    } else if (app.isManualUpdateCheck) {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, CMD_CHECK_UPDATE,
            tr(L"\u23F3 \u6B63\u5728\u68C0\u67E5\u66F4\u65B0...", L"\u23F3 Checking for Updates...", L"\u23F3 Проверка обновлений..."));
    } else {
        std::wstring chkTxt = std::wstring(tr(L"\u68C0\u67E5\u66F4\u65B0 (v", L"Check for Updates (v", L"Проверить обновления (v")) + APP_VERSION + L")";
        AppendMenuW(menu, MF_STRING, CMD_CHECK_UPDATE, chkTxt.c_str());
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // 8. Quit KuroCat
    AppendMenuW(menu, MF_STRING, CMD_QUIT, tr(L"\u9000\u51FA KuroCat", L"Quit KuroCat", L"Выйти из KuroCat"));

    HWND menuOwner = app.menuOwnerHwnd ? app.menuOwnerHwnd : app.hwnd;
    app.inContextMenu = true;
    if (app.menuOwnerHwnd) {
        SetWindowPos(menuOwner, HWND_TOPMOST, screenPt.x, screenPt.y, 1, 1, SWP_NOACTIVATE);
        ShowWindow(menuOwner, SW_SHOWNA);
    }
    HWND fg = GetForegroundWindow();
    DWORD curTid = GetCurrentThreadId();
    DWORD fgTid = (fg && fg != menuOwner) ? GetWindowThreadProcessId(fg, nullptr) : 0;
    bool attached = (fgTid && fgTid != curTid) ? (AttachThreadInput(curTid, fgTid, TRUE) != FALSE) : false;
    AllowSetForegroundWindow(ASFW_ANY);
    BringWindowToTop(menuOwner);
    SetForegroundWindow(menuOwner);
    if (attached) AttachThreadInput(curTid, fgTid, FALSE);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, menuOwner, nullptr);
    PostMessageW(menuOwner, WM_NULL, 0, 0);
    if (app.menuOwnerHwnd) {
        ShowWindow(menuOwner, SW_HIDE);
    }
    app.inContextMenu = false;
    DestroyMenu(menu);

    switch (cmd) {
        case CMD_TOGGLE_VISIBLE:
            setPetVisible(app, !app.isVisible, true);
            break;
        case CMD_TOGGLE_CLICKTHROUGH:
            app.settings.fullClickThrough = !app.settings.fullClickThrough;
            app.settings.saveToRegistry();
            if (app.settings.fullClickThrough) {
                showTrayBalloon(app,
                    pickLang(app.settings.language, L"KuroCat \u5DF2\u5F00\u542F\u5B8C\u5168\u9F20\u6807\u7A7F\u900F", L"KuroCat full click-through is on", L"KuroCat: клики полностью проходят сквозь кота"),
                    pickLang(app.settings.language, L"\u53D6\u6D88\u65B9\u5F0F\uFF1A\u6309 Ctrl+Alt+Shift+P\uFF0C\u6216\u6309\u4F4F Alt \u952E\u53F3\u952E\u5C0F\u732B\uFF0C\u6216\u70B9\u53F3\u4E0B\u89D2\u6258\u76D8\u56FE\u6807", L"Turn it off: press Ctrl+Alt+Shift+P, hold Alt and right-click the cat, or click the tray icon", L"Как выключить: нажмите Ctrl+Alt+Shift+P, зажмите Alt и щёлкните ПКМ по коту или нажмите на значок в трее"));
            }
            break;
        case CMD_IMPORT_SKIN:
            chooseSkinFile(app);
            break;
        case CMD_OPEN_SKINS_DIR:
            SkinLibrary::ensureDir();
            ShellExecuteW(nullptr, L"open", SkinLibrary::dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_OPEN_WORKSHOP:
            ShellExecuteW(nullptr, L"open", L"https://workshop.kurocat.cc/", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_COAT_BLACK:
            app.settings.overrideSkinIris = false;
            app.settings.customSkin.clear();
            app.settings.coatTheme = CatCoatTheme::ClassicBlack;
            app.settings.eyeTheme = EyeColorTheme::NeonChartreuse;
            app.settings.saveToRegistry();
            syncSkinSwapNow(app);
            break;
        case CMD_COAT_SIAMESE:
            app.settings.overrideSkinIris = false;
            app.settings.customSkin.clear();
            app.settings.coatTheme = CatCoatTheme::Siamese;
            app.settings.eyeTheme = EyeColorTheme::SiameseBlue;
            app.settings.saveToRegistry();
            syncSkinSwapNow(app);
            break;
        case CMD_COAT_SHORTHAIR:
        case CMD_COAT_ORANGE_WHITE:
            app.settings.overrideSkinIris = false;
            app.settings.customSkin.clear();
            app.settings.coatTheme = cmd == CMD_COAT_SHORTHAIR ? CatCoatTheme::Shorthair : CatCoatTheme::OrangeWhite;
            app.settings.eyeTheme = cmd == CMD_COAT_SHORTHAIR ? EyeColorTheme::ReferenceHazel : EyeColorTheme::WarmAmber;
            app.settings.saveToRegistry();
            syncSkinSwapNow(app);
            break;
        case CMD_CHECK_UPDATE:
            if (app.menuOwnerHwnd && !app.isManualUpdateCheck) {
                app.isManualUpdateCheck = startAsyncUpdateCheck(app.menuOwnerHwnd, true, 0);
            }
            break;
        case CMD_OPEN_UPDATE: {
            startInAppUpdate(app);
            break;
        }
        case CMD_RELAUNCH_ADMIN:
            // The elevated copy starts with --takeover and waits for this one to exit.
            if (relaunchSelfElevated(L"--takeover --no-elevate")) quitApp(app);
            break;
        case CMD_OPEN_SETTINGS:
            showSettingsWindow(app);
            break;
        case CMD_PLUGIN_IMPORT:
            choosePluginFile(app);
            break;
        case CMD_PLUGIN_OPEN_FOLDER:
            app.plugins.ensureDirectory();
            ShellExecuteW(nullptr, L"open", app.plugins.directoryWide().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_PLUGIN_OPEN_MARKET:
            ShellExecuteW(nullptr, L"open", L"https://workshop.kurocat.cc/#plugins", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_QUIT:
            quitApp(app);
            break;
        default:
            if (cmd >= CMD_SKIN_SELECT_BASE && cmd < CMD_SKIN_SELECT_BASE + CMD_SKIN_RANGE && cmd - CMD_SKIN_SELECT_BASE < app.skins.skins.size()) {
                app.settings.overrideSkinIris = false;
                app.settings.customSkin = app.skins.skins[cmd - CMD_SKIN_SELECT_BASE].id;
                app.settings.saveToRegistry();
                syncSkinSwapNow(app);
            } else if (cmd >= CMD_PLUGIN_TOGGLE_BASE && cmd < CMD_PLUGIN_TOGGLE_BASE + CMD_SKIN_RANGE && cmd - CMD_PLUGIN_TOGGLE_BASE < app.plugins.plugins.size()) {
                const auto& p = app.plugins.plugins[cmd - CMD_PLUGIN_TOGGLE_BASE];
                app.plugins.setEnabled(p.spec.manifest.id, !p.enabled);
                syncPluginRuntimeAndSignals(app);
                app.forceRedraw = true;
            } else if (cmd >= CMD_PLUGIN_DELETE_BASE && cmd < CMD_PLUGIN_DELETE_BASE + CMD_SKIN_RANGE && cmd - CMD_PLUGIN_DELETE_BASE < app.plugins.plugins.size()) {
                std::string pid = app.plugins.plugins[cmd - CMD_PLUGIN_DELETE_BASE].spec.manifest.id;
                app.plugins.remove(pid);
                syncPluginRuntimeAndSignals(app);
                app.forceRedraw = true;
            }
            break;
    }
    refreshSettingsWindow(app);
    if (app.menuOwnerHwnd && IsWindow(app.menuOwnerHwnd) && app.hwnd && IsWindow(app.hwnd)) {
        if (app.pendingUpdateCheck) {
            UpdateCheckResult* pending = app.pendingUpdateCheck;
            app.pendingUpdateCheck = nullptr;
            if (!PostMessageW(app.menuOwnerHwnd, WM_UPDATE_CHECK_DONE, 0, reinterpret_cast<LPARAM>(pending))) {
                delete pending;
            }
        }
        if (app.pendingUpdateDownload) {
            UpdateDownloadResult* pending = app.pendingUpdateDownload;
            app.pendingUpdateDownload = nullptr;
            if (!PostMessageW(app.menuOwnerHwnd, WM_UPDATE_DOWNLOAD_DONE, 0, reinterpret_cast<LPARAM>(pending))) {
                delete pending;
            }
        }
    }
}

enum { PadPicker = 201, PadConfirm = 202, PadLater = 203 };

static void fillGamepadSettings(HWND combo,int lang) {
    for (const auto* name : {
        pickLang(lang,L"自动询问",L"Ask Automatically",L"Спрашивать при подключении"),
        L"Xbox",L"PlayStation",L"Nintendo Switch",
        pickLang(lang,L"关闭手柄模式",L"Off",L"Выключено")
    }) {
        SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
    }
}

static void dismissGamepadPrompt(AppState& app) {
    if (app.gamepadPrompt) DestroyWindow(app.gamepadPrompt);
}

static LRESULT CALLBACK gamepadPromptProc(HWND hwnd,UINT msg,WPARAM wParam,LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* app = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!app) return DefWindowProcW(hwnd,msg,wParam,lParam);
    switch (msg) {
        case WM_COMMAND:
            if (LOWORD(wParam) == PadConfirm) {
                const int layout = static_cast<int>(SendDlgItemMessageW(hwnd,PadPicker,CB_GETCURSEL,0,0))+1;
                app->settings.gamepad.confirm(app->gamepadID,layout);
                app->settings.saveToRegistry();
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wParam) == PadLater || LOWORD(wParam) == IDCANCEL) {
                app->gamepadDeferred = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            app->gamepadDeferred = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_CTLCOLORSTATIC:
            SetBkColor(reinterpret_cast<HDC>(wParam),RGB(255,255,255));
            SetTextColor(reinterpret_cast<HDC>(wParam),RGB(38,39,48));
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        case WM_NCDESTROY:
            if (app->gamepadPrompt == hwnd) app->gamepadPrompt = nullptr;
            break;
    }
    return DefWindowProcW(hwnd,msg,wParam,lParam);
}

static void showGamepadPrompt(AppState& app,int recommendation) {
    if (app.gamepadPrompt) return;
    const auto instance = GetModuleHandleW(nullptr);
    constexpr wchar_t cls[] = L"KuroCatGamepadPicker";
    WNDCLASSW wc{};
    wc.lpfnWndProc = gamepadPromptProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    wc.lpszClassName = cls;
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const auto lang = app.settings.language;
    auto tr = [lang](const wchar_t* zh,const wchar_t* en,const wchar_t* ru) {
        return pickLang(lang,zh,en,ru);
    };
    const DWORD style = WS_CAPTION|WS_SYSMENU;
    const HDC screen = GetDC(nullptr);
    const int dpi = screen ? GetDeviceCaps(screen,LOGPIXELSY) : 96;
    if (screen) ReleaseDC(nullptr,screen);
    auto px = [&](int n) { return MulDiv(n,dpi,96); };
    RECT size{0,0,px(450),px(132)};
    const DWORD extendedStyle = WS_EX_TOOLWINDOW|WS_EX_CONTROLPARENT|WS_EX_TOPMOST;
    AdjustWindowRectEx(&size,style,FALSE,extendedStyle);
    const int width = size.right-size.left, height = size.bottom-size.top;
    auto hwnd = CreateWindowExW(extendedStyle,cls,
        tr(L"首次连接手柄 · 请选择键位分布",L"Gamepad Connected · Choose Button Layout",L"Геймпад подключён · Выберите раскладку"),
        style,(work.left+work.right-width)/2,(work.top+work.bottom-height)/2,width,height,
        app.settingsWnd,nullptr,instance,&app);
    if (!hwnd) return;
    app.gamepadPrompt = hwnd;
    auto child = [&](const wchar_t* type,const wchar_t* title,DWORD flags,int x,int y,int w,int h,int id) {
        const auto control = CreateWindowExW(0,type,title,WS_VISIBLE|WS_CHILD|flags,px(x),px(y),px(w),px(h),hwnd,
                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
        SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
        return control;
    };
    child(L"STATIC",tr(L"按键气泡按所选键位显示。",L"Button badges use your chosen layout.",
                       L"Подсказки кнопок следуют выбранной раскладке."),SS_LEFT,18,15,410,22,0);
    const auto combo = child(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,18,42,414,150,PadPicker);
    for (const auto* name : {
        tr(L"Xbox · 下 A 右 B · 错位摇杆",L"Xbox · Bottom A, right B · Offset sticks",
           L"Xbox · A снизу, B справа · Асимметричные стики"),
        tr(L"PlayStation · ✕ ○ □ △ · 对称摇杆",L"PlayStation · ✕ ○ □ △ · Symmetric sticks",
           L"PlayStation · ✕ ○ □ △ · Симметричные стики"),
        tr(L"Nintendo Switch · 下 B 右 A · 错位摇杆",L"Nintendo Switch · Bottom B, right A · Offset sticks",
           L"Nintendo Switch · B снизу, A справа · Асимметричные стики")
    }) SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
    SendMessageW(combo,CB_SETCURSEL,recommendation-1,0);
    child(L"BUTTON",tr(L"稍后",L"Later",L"Позже"),BS_PUSHBUTTON|WS_TABSTOP,247,88,88,28,PadLater);
    child(L"BUTTON",tr(L"确认",L"Confirm",L"Выбрать"),BS_DEFPUSHBUTTON|WS_TABSTOP,344,88,88,28,PadConfirm);
    ShowWindow(hwnd,SW_SHOWNOACTIVATE);
}

static void updateGamepad(AppState& app,double now,float dt,bool supportsGamepad) {
    const auto device = app.gamepadInput.poll(now,app.settings.gamepad.mode != 4);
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

bool physicsLooksSane(const CatPhysics& p) {
    const float vals[] = {
        p.leftPaw.x.value, p.leftPaw.y.value, p.rightPaw.x.value, p.rightPaw.y.value,
        p.hindFoot.x.value, p.hindFoot.y.value, p.bodyShiftX.value, p.bodyTilt.value,
        p.bodySquash.value, p.headTilt.value, p.headYaw.value, p.headPitch.value,
        p.headOffsetY.value, p.eyeGaze.x.value, p.eyeGaze.y.value, p.pupilScale.value,
        p.huntIntensity.value, p.scruffDrag.value, p.scruffSwing.value, p.scruffSwingY.value, p.scruffTailSwing.value,
        p.douniLeftRaise.value, p.douniRightRaise.value,
        p.douniLeftKeyTarget.x.value, p.douniLeftKeyTarget.y.value,
        p.douniRightKeyTarget.x.value, p.douniRightKeyTarget.y.value,
        p.douniMouseBlend.value, p.douniLoafBlend.value,
        p.kbImpactY.value, p.kbImpactTilt.value,
        p.mouseOffset.x.value, p.mouseOffset.y.value, p.time
    };
    for (float v : vals) {
        if (!std::isfinite(v) || std::fabs(v) > 1.0e6f) return false;
    }
    return true;
}

void tickAndRender(AppState& app) {
    if (!app.isVisible || app.hiddenByFullscreen || !app.hwnd || IsIconic(app.hwnd)) { app.keySound.silencePurr(); return; }

    double now = nowSeconds();
    app.lastRenderTime = now;
    float dt = (float)(now - app.lastTickTime);
    app.lastTickTime = now;
    if (dt <= 0.0f || dt > 0.2f) dt = 1.0f / 60.0f;

    if (app.settings.obsCaptureMode == 2 && app.pendingDragMove) {
        flushPendingDragMove(app);
    }
    RECT wr = {};
    wr = catCanvasRect(app.hwnd);
    int w = std::max(1, (int)(wr.right - wr.left));
    int h = std::max(1, (int)(wr.bottom - wr.top));
    const bool atomicDragMove = (app.pendingDragMove && app.settings.obsCaptureMode != 2);
    if (atomicDragMove) {
        wr.left = app.pendingDragX;
        wr.top = app.pendingDragY;
        wr.right = wr.left + w;
        wr.bottom = wr.top + h;
    }

    const SkinSpec& curSkin = activeSkin(app);
    bool isClassicBuiltIn = (curSkin.id == "builtin:0" || curSkin.id == "builtin:1" || curSkin.id == "builtin:2" || curSkin.id == "builtin:3");
    if (!app.isDragging) {
        updateGamepad(app,now,dt,curSkin.supportsGamepad());
    }
    app.physics.setPasswordFieldFocused(app.passwordFocus.isPassword());
    if (app.pluginRuntime.hasActivePlugins()) {
        app.pluginRuntime.onPasswordFocus(app.physics.passwordFieldFocused);
        if (app.pluginRuntime.needsCapsSignal()) {
            app.pluginRuntime.onCapsLock((GetKeyState(VK_CAPITAL) & 1) != 0);
        }
        if (curSkin.id != app.lastPluginSkinId) {
            if (!app.lastPluginSkinId.empty()) {
                app.pluginRuntime.onSkinSwap(now, app.lastPluginSkinName, curSkin.name);
            }
            app.lastPluginSkinId = curSkin.id;
            app.lastPluginSkinName = curSkin.name;
        }
        if (app.pluginRuntime.needsAppFocusSignal() && app.pluginAppFocusDirty && (now - app.lastPluginAppCheck >= 0.08)) {
            app.pluginAppFocusDirty = false;
            app.lastPluginAppCheck = now;
            HWND fgTarget = app.pluginPendingFgHwnd;
            app.pluginPendingFgHwnd = nullptr;
            std::string procName = queryForegroundProcessNameWin(fgTarget);
            if (!procName.empty()) app.pluginRuntime.onAppFocus(now, procName);
        }
        const bool hadPomoAlert = app.pluginRuntime.overlay().pomodoroAlertActive;
        app.pluginRuntime.tick(now, dt);
        if (!hadPomoAlert && app.pluginRuntime.overlay().pomodoroAlertActive &&
            app.pluginRuntime.pomodoroSoundAlertEnabled()) {
            app.keySound.playPomodoroChime();
        }
        const auto& pv = app.pluginRuntime.visual();
        app.physics.pluginOpacity = pv.opacity;
        app.physics.pluginPrivacyCover = pv.privacyCover;
        app.physics.pluginPrivacyStyle = (int)pv.privacyStyle;
        app.physics.pluginEarFold = pv.earFold;
        app.physics.pluginMood = (int)pv.mood;
        if (pv.bounceTriggered) app.physics.triggerPluginBounce();
    } else {
        app.physics.pluginOpacity = 1.0f;
        app.physics.pluginPrivacyCover = false;
        app.physics.pluginPrivacyStyle = 0;
        app.physics.pluginEarFold = 0.0f;
        app.physics.pluginMood = 0;
        app.lastPluginSkinId = curSkin.id;
        app.lastPluginSkinName = curSkin.name;
    }
    if (app.physics.skinSwap.update(curSkin, dt, app.settings.skinSwapAnimation,
                                    static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris)) {
        app.physics.wakeForSkinSwap(now);
    }
    RECT gazeRect = wr;
    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) {
        gazeRect = resolveLogicalDesktopRect(app, w, h);
    }
    app.physics.step(dt, gazeRect, app.input, app.settings,
                     curSkin.typingStyle == SkinTypingStyle::Douni,
                     curSkin.renderStyle == SkinRenderStyle::Douni,
                     isClassicBuiltIn,
                     curSkin.renderStyle == SkinRenderStyle::Beagle);
    app.keySound.updatePurrMood(std::max(app.physics.petHeadIntensity, app.physics.petBodyIntensity),
                                app.physics.sleepiness,
                                app.physics.lieIntensity.value,
                                app.physics.angerIntensity.value,
                                app.physics.dizzyIntensity.value,
                                app.physics.scruffDizzyIntensity.value);
    if (!physicsLooksSane(app.physics)) {
        // A single non-finite value would otherwise make every later frame draw nothing (the cat
        // "vanishes" until restart). Rebuild the pose but keep the session statistics.
        int pets = app.physics.totalPetSessions;
        app.physics = CatPhysics();
        app.physics.totalPetSessions = pets;
        app.physics.skinSwap.seed(curSkin, static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris);
    }

    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) {
        app.hasLastHover = false;
        app.physics.updateTailHover(nullptr);
    }
    if (app.isDragging && !app.pendingDragRecapture && GetCapture() != app.hwnd) {
        finishCatPointerInteraction(app, app.hwnd, true, false);
    }
    // Smart Click-Through + Petting Detection
    if (!(app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) &&
        !app.isDragging && app.activeResizeCorner < 0 && !app.isRotating) {
        POINT cur = {};
        GetCursorPos(&cur);
        if (PtInRect(&wr, cur)) {
            Pt rawCp = {
                (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
            };
            if (app.settings.isEditMode) {
                setClickThrough(app.hwnd, false);
                app.hasLastHover = false;
                if (app.pluginRuntime.hasActivePlugins()) {
                    app.pluginRuntime.onHover(now, false, false);
                }
            } else {
                Pt cp = CatRenderer::canvasPointToCatSpace(rawCp, app.settings.flipHorizontal, app.settings.rotationDeg);
                CatHitZone zone = CatRenderer::hitTest(cp, app.physics, activeSkin(app));
                app.physics.updateTailHover(&cp);
                if (app.pluginRuntime.hasActivePlugins()) {
                    int pZone = CatRenderer::hitTestPluginHoverZone(cp, app.physics, curSkin);
                    bool hoverCat = (pZone == 1 || pZone == 2);
                    bool hoverAcc = (pZone == 3 || pZone == 4);
                    app.pluginRuntime.onHover(now, hoverCat, hoverAcc);
                }
                if (zone == CatHitZone::Head) {
                    bool skipPetForHunt = ((curSkin.renderStyle == SkinRenderStyle::Douni || curSkin.renderStyle == SkinRenderStyle::Beagle) && app.physics.huntIntensity.value > 0.20f);
                    if (!skipPetForHunt && app.hasLastHover) {
                        float d = std::hypot(cp.x - app.lastHoverCanvas.x, cp.y - app.lastHoverCanvas.y);
                        if (d > 1.2f && d < 80.0f) {
                            app.physics.registerPetStroke(cp, d, true, app.settings);
                            if (app.physics.totalPetSessions != app.lastSavedPetSessions) {
                                app.lastSavedPetSessions = app.physics.totalPetSessions;
                                CatSettings::saveStatsToRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
                            }
                        }
                    }
                    app.lastHoverCanvas = cp;
                    app.hasLastHover = true;
                } else {
                    app.hasLastHover = false;
                }
                // Holding Alt temporarily unlocks click-through so user can ALWAYS right-click or drag the cat!
                // In Green Screen mode (non-layered window), keep WS_EX_TRANSPARENT off unless fullClickThrough is active,
                // so window capture tools never skip or misread the solid green-screen window.
                bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                bool holdClickable = app.rButtonDown || app.pendingMenuAfterAlt;
                bool overInteractivePlugin = app.pluginRuntime.hitTestInteractive(rawCp.x, rawCp.y);
                bool clickThrough = !holdClickable && !overInteractivePlugin && ((app.settings.fullClickThrough && !altHeld)
                                  || (app.settings.obsCaptureMode != 2 && zone == CatHitZone::None));
                setClickThrough(app.hwnd, clickThrough);
            }
        } else {
            app.hasLastHover = false;
            app.physics.updateTailHover(nullptr);
            if (app.pluginRuntime.hasActivePlugins()) {
                app.pluginRuntime.onHover(now, false, false);
            }
            bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            bool holdClickable = app.rButtonDown || app.pendingMenuAfterAlt;
            bool clickThrough = !holdClickable && ((app.settings.fullClickThrough && !altHeld) || (app.settings.obsCaptureMode != 2));
            setClickThrough(app.hwnd, clickThrough);
        }
    } else if (app.pluginRuntime.hasActivePlugins()) {
        app.pluginRuntime.onHover(now, false, false);
    }

    if (app.pendingMenuAfterAlt) {
        if ((GetAsyncKeyState(VK_MENU) & 0x8000) == 0) {
            if (app.pendingMenuAltUpTime <= 0.0) {
                app.pendingMenuAltUpTime = now;
            }
            if (now - app.pendingMenuAltUpTime >= 0.05) {
                app.pendingMenuAfterAlt = false;
                app.pendingMenuAltUpTime = 0.0;
                POINT pt = app.pendingMenuPt;
                showContextMenu(app, pt);
            }
        } else {
            app.pendingMenuAltUpTime = 0.0;
        }
    }

    RenderedPoseSnapshot curPose;
    curPose.w = w;
    curPose.h = h;
    curPose.skinId = curSkin.id;
    curPose.kbSkinId = activeKeyboardSkin(app).id;
    curPose.coatTheme = (int)app.settings.coatTheme;
    curPose.eyeTheme = (int)app.settings.eyeTheme;
    curPose.tabletMode = app.settings.tabletMode;
    curPose.obsCaptureMode = app.settings.obsCaptureMode;
    curPose.flipHorizontal = app.settings.flipHorizontal;
    curPose.whiteOutline = app.settings.whiteOutline;
    curPose.outlineColorRgb = kuro_outline::rgb24OrDefault(app.settings.outlineColor);
    curPose.rotationDeg10 = (int)std::lround(app.settings.rotationDeg * 10.0f);
    curPose.isEditMode = app.settings.isEditMode;
    curPose.showKeyOverlay = app.settings.showKeyBadges;
    curPose.showStats = app.settings.showMouseBadges;
    curPose.language = app.settings.language;
    curPose.isMusicPlaying = app.physics.isMusicPlaying;
    curPose.gamepadFrame = app.physics.holdsGamepad() ? (int)(app.physics.time * 20.0f) : -1;
    curPose.foregroundBlocksKeys = app.foregroundBlocksKeys;
    curPose.passwordFieldFocused = app.physics.passwordFieldFocused;
    curPose.leftMouseDown = app.input.leftMouseDown;
    curPose.rightMouseDown = app.input.rightMouseDown;
    curPose.activeKeyCount = app.input.activeKeys.size();
    uint64_t kh = 14695981039346656037ULL;
    for (PhysicalKey k : app.input.activeKeys) {
        kh ^= (uint64_t)k;
        kh *= 1099511628211ULL;
    }
    curPose.activeKeyHash = kh;
    curPose.totalKeystrokesToday = app.input.totalKeystrokesToday;
    curPose.totalPetSessions = app.physics.totalPetSessions;
    curPose.headX10 = (int)std::lround(app.physics.bodyShiftX.value * 10.0f + app.physics.headYaw.value * 20.0f);
    curPose.headY10 = (int)std::lround(app.physics.headOffsetY.value * 10.0f + app.physics.headPitch.value * 20.0f);
    curPose.leftPawY10 = (int)std::lround(app.physics.leftPaw.y.value * 10.0f);
    curPose.rightPawY10 = (int)std::lround(app.physics.rightPaw.y.value * 10.0f);
    curPose.thirdPawY10 = (int)std::lround(app.physics.hindFoot.y.value * 10.0f);
    curPose.breath100 = (int)std::lround(app.physics.breathingOffset() * 100.0f);
    curPose.blink100 = (int)std::lround(app.physics.blinkProgress() * 100.0f);
    curPose.sleep100 = (int)std::lround(app.physics.sleepiness * 100.0f);
    curPose.tail10 = (int)std::lround(app.physics.tailTip.x.value * 10.0f + app.physics.tailPhase * 10.0f);
    curPose.purr100 = (int)std::lround(app.physics.petHeadIntensity * 100.0f);
    curPose.happy100 = (int)std::lround(app.physics.petBodyIntensity * 100.0f);
    curPose.sparkleCount = (int)app.physics.sparkles.size();
    curPose.music100 = (int)std::lround(app.physics.musicIntensity * 100.0f);
    curPose.musicPhase20 = (app.physics.musicIntensity > 0.01f) ? (int)std::lround(app.physics.musicPhase * 20.0f) : 0;
    curPose.marquee20 = app.settings.showsKeyboardMarquee() ? (int)std::lround(app.physics.marqueePhase * 20.0f) : 0;
    curPose.skinSwapMs = app.physics.isSkinSwapping() ? (int)std::lround(app.physics.skinSwap.elapsed() * 1000.0f) : -1;
    curPose.pluginOpacity100 = (int)std::lround(app.physics.pluginOpacity * 100.0f);
    curPose.pluginCover100 = (int)std::lround(app.physics.pluginFrontPawCoverProgress * 100.0f);
    curPose.pluginMood = app.physics.pluginMood;
    curPose.pluginOverlaySig = app.pluginRuntime.overlayVisualSignature();
    curPose.dropHoverState = app.dropHoverState;

    const bool dragAnimating = app.isDragging || atomicDragMove
        || app.physics.scruffDrag.value > 0.005f || app.physics.scruffDropTimer > 0.005f
        || std::fabs(app.physics.scruffSwing.value) > 0.005f
        || std::fabs(app.physics.scruffSwingY.value) > 0.005f
        || std::fabs(app.physics.scruffTailSwing.value) > 0.005f
        || app.physics.scruffDizzyIntensity.value > 0.01f;

    if (!app.forceRedraw && !dragAnimating && curPose == app.lastRenderedPose) {
        return;
    }
    app.lastRenderedPose = curPose;
    app.forceRedraw = false;

    // Share the PARGB DIB between native WM_PAINT capture and transparent layered presentation.
    app.ensureBuffer(w, h);
    if (!app.memDC || !app.dibBits) { app.forceRedraw = true; return; }

    double drawStart = nowSeconds();
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(app.dibBits));
        Gdiplus::Graphics g(&bmp);
        g.Clear(app.settings.obsCaptureMode == 2 ? Gdiplus::Color(255, 0, 255, 0) : Gdiplus::Color(0, 0, 0, 0));
        g.ScaleTransform((float)w / CatPhysics::CanvasWidth, (float)h / CatPhysics::CanvasHeight);
        CatRenderer::draw(g, app.physics, app.settings, activeSkin(app), activeKeyboardSkin(app));
        g.Flush(Gdiplus::FlushIntentionSync);
        // Apply hover-transparent plugin fade to cat pixels before drawing crisp plugin overlays on top
        if (app.settings.obsCaptureMode != 2 && app.physics.pluginOpacity < 0.995f) {
            unsigned aScale = (unsigned)std::clamp((int)std::lround(app.physics.pluginOpacity * 255.0f), 28, 255);
            BYTE* px = static_cast<BYTE*>(app.dibBits);
            size_t totalBytes = (size_t)w * (size_t)h * 4u;
            for (size_t i = 0; i < totalBytes; ++i) {
                px[i] = (BYTE)((px[i] * aScale + 127u) / 255u);
            }
        }
        if (app.pluginRuntime.hasActivePlugins() && app.pluginRuntime.overlay().hasAnyOverlay) {
            kuro_win_plugin_ui::drawOverlays(g, app.pluginRuntime.overlay());
            g.Flush(Gdiplus::FlushIntentionSync);
        }
        if (app.dropHoverState.active) {
            drawDropHoverOverlay(g, app.dropHoverState);
            g.Flush(Gdiplus::FlushIntentionSync);
        }
    }
    if (app.settings.obsCaptureMode == 2) {
        InvalidateRect(app.hwnd, nullptr, FALSE);
        UpdateWindow(app.hwnd);
        app.ulwFailures = 0;
    } else {
        POINT ptDst = { wr.left, wr.top };
        if (app.isDragging) {
            // Re-sample the live hardware cursor right before DWM presentation so the window
            // never snaps back to the 3-6 ms pre-render coordinate while dragging.
            POINT cur = {};
            if (GetCursorPos(&cur)) {
                int nx = app.dragStartWinOrigin.x + (cur.x - app.dragStartCursor.x);
                int ny = app.dragStartWinOrigin.y + (cur.y - app.dragStartCursor.y);
                if (nx != app.dragLastWinOrigin.x || ny != app.dragLastWinOrigin.y) {
                    float stepDx = (float)(nx - app.dragLastWinOrigin.x);
                    float stepDy = (float)(ny - app.dragLastWinOrigin.y);
                    app.dragLastWinOrigin = { nx, ny };
                    float rad = -app.settings.rotationDeg * (3.14159265f / 180.0f);
                    float c = std::cos(rad), s = std::sin(rad);
                    float localDx = stepDx * c - stepDy * s;
                    float localDy = stepDx * s + stepDy * c;
                    app.physics.setDragging(app.settings.enableDragAnimation, app.settings.flipHorizontal ? -localDx : localDx, localDy);
                }
                ptDst = { nx, ny };
                app.pendingDragX = nx;
                app.pendingDragY = ny;
            }
        }
        SIZE szWnd = { w, h };
        POINT ptSrc = { 0, 0 };
        BLENDFUNCTION blend = {};
        blend.BlendOp = AC_SRC_OVER;
        blend.SourceConstantAlpha = 255;
        blend.AlphaFormat = AC_SRC_ALPHA;

        HDC screenDC = GetDC(nullptr);
        BOOL presented = UpdateLayeredWindow(app.hwnd, screenDC, &ptDst, &szWnd, app.memDC, &ptSrc, 0, &blend, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
        if (presented) {
            app.ulwFailures = 0;
            if (atomicDragMove || app.isDragging) app.pendingDragMove = false;
        } else {
            if (app.isDragging) {
                setCatClientBounds(app, ptDst.x, ptDst.y, 0, 0, nullptr, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                app.pendingDragMove = false;
            }
            if (++app.ulwFailures > 30) {
                // Surface lost (typically after Win+L / display reconnect): rebuild the DIB next frame.
                app.ulwFailures = 0;
                app.destroyBuffer();
            }
        }
    }
    if (app.isDragging) {
        double drawSec = std::clamp(nowSeconds() - drawStart, 0.0005, 0.05);
        app.dragDrawSec = app.dragDrawSec * 0.75 + drawSec * 0.25;
    }
}

double desiredFrameInterval(const AppState& app, double now) {
    if (!app.isVisible || app.hiddenByFullscreen) return 0.25; // 4 Hz when hidden
    bool active = app.physics.gamepad.keys != 0 || !app.input.activeKeys.empty() ||
                  app.input.leftMouseDown || app.input.rightMouseDown || app.input.otherMouseDown ||
                  app.isDragging || app.activeResizeCorner >= 0 ||
                  app.isRotating || app.pendingMenuAfterAlt ||
                  (now - app.input.lastKeyActivityTime < 1.5) ||
                  (now - app.input.lastMouseMoveTime < 1.5) ||
                  (now - app.input.lastMouseClickTime < 1.5) ||
                  app.physics.scruffDrag.value > 0.005f ||
                  app.physics.scruffDropTimer > 0.005f ||
                  std::fabs(app.physics.scruffSwing.value) > 0.01f ||
                  std::fabs(app.physics.scruffSwingY.value) > 0.01f ||
                  std::fabs(app.physics.scruffTailSwing.value) > 0.01f ||
                  app.physics.scruffDizzyIntensity.value > 0.01f ||
                  app.physics.petHeadIntensity > 0.05f ||
                  app.physics.petBodyIntensity > 0.05f ||
                  app.physics.isSkinSwapping() ||
                  app.pluginRuntime.hasActiveAnimation() ||
                  app.dropHoverState.active;
    if (active) return FRAME_INTERVAL; // 60 Hz when active
    // Keep the headphone animation at 30 Hz after keyboard and mouse input stops (#52).
    if (app.physics.musicIntensity > 0.01f || app.physics.isMusicPlaying) return 1.0 / 30.0;
    if (app.physics.sleepiness > 0.5f) return 0.10; // 10 Hz when sleeping
    return 0.05; // 20 Hz when idle awake
}

/// Renders at most once per desiredFrameInterval; called from both the main loop and WM_TIMER (the latter
/// keeps the cat alive while a menu / message box runs its own modal loop).
void renderIfDue(AppState& app) {
    double now = nowSeconds();
    if (now < app.nextFrameTime) return;
    double interval = (app.isDragging && app.settings.obsCaptureMode != 2)
        ? activeDragFrameInterval(app, now)
        : desiredFrameInterval(app, now);
    setHighResTimer(app, interval <= (1.0 / 30.0) + 0.001);
    app.nextFrameTime = (now - app.nextFrameTime < interval) ? app.nextFrameTime + interval
                                                             : now + interval;
    tickAndRender(app);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* app = g_app;
    switch (msg) {
        case InputEngine::WM_HOOK_KEY_EVENT:
            if (app) {
                app->input.drainHookEvents();
                wakeFrameLoop(*app);
            }
            return 0;
        case WM_INPUT:
            if (app) {
                app->gamepadInput.raw(reinterpret_cast<HRAWINPUT>(lParam));
                app->input.handleRawInput(lParam);
                wakeFrameLoop(*app);
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_INPUT_DEVICE_CHANGE:
            if (app) {
                app->gamepadInput.changed(wParam,reinterpret_cast<HANDLE>(lParam));
                if (wParam == GIDC_REMOVAL) app->input.removeKeyboardDevice(reinterpret_cast<HANDLE>(lParam));
                app->input.invalidateDeviceCache();
                app->forceRedraw = true;
            }
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_RENDER && app && hwnd == app->hwnd) renderIfDue(*app);
            else if (wParam == TIMER_CHANGELOG && app && hwnd == app->hwnd) {
                KillTimer(hwnd, TIMER_CHANGELOG);
                app->changelogPending = false;
                showChangelogWindow(*app);
            }
            return 0;

        case WM_WTSSESSION_CHANGE:
            if (app && hwnd == app->hwnd) {
                switch (wParam) {
                    case WTS_SESSION_LOCK:
                    case WTS_CONSOLE_DISCONNECT:
                    case WTS_REMOTE_DISCONNECT:
                        // Win+L: the key-ups for Win and L go to the secure desktop, never to us.
                        finishCatPointerInteraction(*app, hwnd, false, true);
                        app->input.resetAllState();
                        break;
                    case WTS_SESSION_UNLOCK:
                    case WTS_SESSION_LOGON:
                    case WTS_CONSOLE_CONNECT:
                    case WTS_REMOTE_CONNECT:
                        recoverAfterSystemEvent(*app);
                        break;
                    default:
                        break;
                }
            }
            return 0;

        case WM_POWERBROADCAST:
            if (app && hwnd == app->hwnd &&
                (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)) {
                recoverAfterSystemEvent(*app);
            }
            return TRUE;

        case WM_SIZE:
            if (app && hwnd == app->hwnd) {
                app->forceRedraw = true;
                app->nextFrameTime = 0;
            }
            return 0;

        case WM_ENTERSIZEMOVE:
            if (app && hwnd == app->hwnd) {
                app->inNativeSizeMove = true;
            }
            return 0;

        case WM_EXITSIZEMOVE:
            if (app && hwnd == app->hwnd) {
                app->inNativeSizeMove = false;
                if (!app->obsParkedOffscreen) {
                    RECT bounds = catCanvasRect(hwnd);
                    app->settings.posX = bounds.left;
                    app->settings.posY = bounds.top;
                    app->settings.saveToRegistry();
                }
            }
            return 0;

        case WM_MOVE:
            if (app && hwnd == app->hwnd && app->settings.obsCaptureMode == 2 &&
                !app->applyingBounds && !app->isDragging && !app->inNativeSizeMove &&
                !app->isRecreatingHwnd && app->activeResizeCorner < 0 &&
                !IsIconic(hwnd) && IsWindowVisible(hwnd)) {
                RECT bounds = catCanvasRect(hwnd);
                app->settings.posX = bounds.left;
                app->settings.posY = bounds.top;
            }
            return 0;

        case WM_DPICHANGED:
            if (app && hwnd == app->hwnd) {
                // Keep the current canvas origin and configured physical canvas size;
                // only native-framed mode (obsCaptureMode == 2) needs its outer frame recomputed.
                // Calling applyWindowScaleAndPosition() here would read the stale settings.posX/posY
                // and snap the window back to the old monitor mid-drag.
                if (app->settings.obsCaptureMode == 2 && !app->handlingDpiChange) {
                    app->handlingDpiChange = true;
                    const int newW = (int)std::round(CatPhysics::CanvasWidth * app->settings.scale);
                    const int newH = (int)std::round(CatPhysics::CanvasHeight * app->settings.scale);
                    const UINT newDpi = HIWORD(wParam);
                    const DWORD ex = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
                    const RECT outer = catOuterRect(hwnd, 2, ex, newW, newH, newDpi);
                    const int outerW = outer.right - outer.left;
                    const int outerH = outer.bottom - outer.top;
                    if (app->isDragging || app->activeResizeCorner >= 0 || !lParam) {
                        SetWindowPos(hwnd, nullptr, 0, 0, outerW, outerH,
                                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    } else {
                        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
                        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, outerW, outerH,
                                     SWP_NOZORDER | SWP_NOACTIVATE);
                        if (!app->inNativeSizeMove && !app->isRecreatingHwnd && !app->applyingBounds) {
                            RECT bounds = catCanvasRect(hwnd);
                            app->settings.posX = bounds.left;
                            app->settings.posY = bounds.top;
                            app->settings.saveToRegistry();
                        }
                    }
                    app->handlingDpiChange = false;
                }
                app->dragRefreshHz = monitorRefreshHz(hwnd);
                app->dragRefreshCheckTime = nowSeconds();
                app->forceRedraw = true;
            }
            return 0;

        case WM_DISPLAYCHANGE:
            // Fullscreen games often switch resolution; the cat could end up off-screen or with a
            // stale surface. Re-place it (without touching the saved position) and rebuild the buffer.
            if (app && hwnd == app->hwnd) recoverAfterSystemEvent(*app);
            return 0;

        case WM_REQUEST_QUIT:
            if (app) quitApp(*app);
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                if (app && hwnd == app->hwnd && app->settings.isEditMode) {
                    RECT wr = {};
                    wr = catCanvasRect(hwnd);
                    int w = std::max(1, (int)(wr.right - wr.left));
                    int h = std::max(1, (int)(wr.bottom - wr.top));
                    POINT cur = {};
                    GetCursorPos(&cur);
                    Pt rawCp = {
                        (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                        (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
                    };
                    int hit = CatRenderer::hitTestEditOverlay(rawCp);
                    if (hit == 0 || hit == 3) { SetCursor(LoadCursorW(nullptr, IDC_SIZENWSE)); return TRUE; }
                    if (hit == 1 || hit == 2) { SetCursor(LoadCursorW(nullptr, IDC_SIZENESW)); return TRUE; }
                    if (hit == 20) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
                    if (hit == 12) { SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); return TRUE; }
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;

        case WM_LBUTTONDBLCLK:
            if (app && hwnd == app->hwnd) {
                if (app->settings.isEditMode) {
                    RECT wr = {};
                    wr = catCanvasRect(hwnd);
                    int w = std::max(1, (int)(wr.right - wr.left));
                    int h = std::max(1, (int)(wr.bottom - wr.top));
                    POINT cur = {};
                    GetCursorPos(&cur);
                    Pt rawCp = {
                        (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                        (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
                    };
                    if (CatRenderer::hitTestEditOverlay(rawCp) == 20) {
                        app->settings.rotationDeg = 0.0f;
                        app->settings.saveToRegistry();
                        refreshSettingsWindow(*app);
                        return 0;
                    }
                }
                app->settings.isEditMode = !app->settings.isEditMode;
            }
            return 0;

        case WM_LBUTTONDOWN: {
            bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            if (app && hwnd == app->hwnd && (app->settings.isEditMode || app->settings.obsCaptureMode == 2 || !app->settings.fullClickThrough || altHeld)) {
                RECT wr = {};
                wr = catCanvasRect(hwnd);
                int w = std::max(1, (int)(wr.right - wr.left));
                int h = std::max(1, (int)(wr.bottom - wr.top));
                POINT cur = {};
                GetCursorPos(&cur);
                if (app->settings.isEditMode) {
                    Pt rawCp = {
                        (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                        (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
                    };
                    int hit = CatRenderer::hitTestEditOverlay(rawCp);
                    if (hit == 20) {
                        app->isRotating = true;
                        app->rotateMoved = false;
                        float cx = (float)wr.left + (float)w * 0.5f;
                        float cy = (float)wr.top + (float)h * 0.5f;
                        app->rotateStartAngle = std::atan2((float)cur.y - cy, (float)cur.x - cx);
                        app->rotateStartDeg = app->settings.rotationDeg;
                        SetCapture(hwnd);
                        return 0;
                    }
                    if (hit >= 0 && hit <= 3) {
                        app->activeResizeCorner = hit;
                        // Windows screen Y is top-down: anchor opposite corner
                        if (hit == 0) app->resizeAnchorScreenPt = { wr.right, wr.bottom };
                        else if (hit == 1) app->resizeAnchorScreenPt = { wr.left, wr.bottom };
                        else if (hit == 2) app->resizeAnchorScreenPt = { wr.right, wr.top };
                        else app->resizeAnchorScreenPt = { wr.left, wr.top };
                        SetCapture(hwnd);
                        return 0;
                    }
                    if (hit < 0) {
                        app->settings.isEditMode = false;
                        return 0;
                    }
                } else if (app->pluginRuntime.hasActivePlugins()) {
                    Pt rawCp = {
                        (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                        (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
                    };
                    if (app->pluginRuntime.handleClick(rawCp.x, rawCp.y, &app->plugins)) {
                        app->forceRedraw = true;
                        return 0;
                    }
                }
                app->isDragging = true;
                app->pendingDragMove = false;
                app->dragRefreshHz = monitorRefreshHz(hwnd);
                app->dragRefreshCheckTime = nowSeconds();
                setHighResTimer(*app, true);
                app->dragMouseButton = 1;
                app->pendingDragRecapture = false;
                app->dragRecaptureAttempts = 0;
                app->dragRecaptureWindowStart = 0.0;
                app->dragStartForeground = GetForegroundWindow();
                app->dragStartCursor = cur;
                app->dragStartWinOrigin = { wr.left, wr.top };
                app->dragLastWinOrigin = { wr.left, wr.top };
                app->physics.setDragging(app->settings.enableDragAnimation, 0.0f);
                wakeFrameLoop(*app);
                SetCapture(hwnd);
            }
            return 0;
        }

        case WM_MOUSEMOVE:
            if (app && app->isRotating) {
                RECT wr = {};
                wr = catCanvasRect(hwnd);
                int w = std::max(1, (int)(wr.right - wr.left));
                int h = std::max(1, (int)(wr.bottom - wr.top));
                POINT cur = {};
                GetCursorPos(&cur);
                float cx = (float)wr.left + (float)w * 0.5f;
                float cy = (float)wr.top + (float)h * 0.5f;
                float angle = std::atan2((float)cur.y - cy, (float)cur.x - cx);
                float deltaDeg = (angle - app->rotateStartAngle) * (180.0f / 3.14159265f);
                while (deltaDeg > 180.0f) deltaDeg -= 360.0f;
                while (deltaDeg < -180.0f) deltaDeg += 360.0f;
                if (std::fabs(deltaDeg) > 1.5f) app->rotateMoved = true;
                if (app->rotateMoved) {
                    float deg = app->rotateStartDeg + deltaDeg;
                    while (deg > 180.0f) deg -= 360.0f;
                    while (deg <= -180.0f) deg += 360.0f;
                    // Soft-snap to cardinal angles within +/-5 deg
                    const float snaps[5] = { 0.0f, 90.0f, -90.0f, 180.0f, -180.0f };
                    for (float s : snaps) {
                        if (std::fabs(deg - s) <= 5.0f) { deg = (s == -180.0f ? 180.0f : s); break; }
                    }
                    app->settings.rotationDeg = deg;
                }
                return 0;
            }
            if (app && app->activeResizeCorner >= 0) {
                POINT cur = {};
                GetCursorPos(&cur);
                float dx = std::fabs((float)(cur.x - app->resizeAnchorScreenPt.x));
                float dy = std::fabs((float)(cur.y - app->resizeAnchorScreenPt.y));
                float newScale = std::clamp(std::max(dx / CatPhysics::CanvasWidth, dy / CatPhysics::CanvasHeight), 0.45f, 2.50f);
                int nw = (int)std::round(CatPhysics::CanvasWidth * newScale);
                int nh = (int)std::round(CatPhysics::CanvasHeight * newScale);
                int nx = (app->activeResizeCorner == 0 || app->activeResizeCorner == 2)
                    ? (app->resizeAnchorScreenPt.x - nw) : app->resizeAnchorScreenPt.x;
                int ny = (app->activeResizeCorner == 0 || app->activeResizeCorner == 1)
                    ? (app->resizeAnchorScreenPt.y - nh) : app->resizeAnchorScreenPt.y;
                app->settings.scale = newScale;
                setCatClientBounds(*app, nx, ny, nw, nh, nullptr, SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            // When Windows mouse buttons are swapped (SM_SWAPBUTTON), also allow dragging via the
            // secondary button (physical left) once moved past the drag threshold, while preserving
            // normal click-to-open-menu when released without dragging.
            if (app && hwnd == app->hwnd && app->rButtonDown && !app->isDragging && GetSystemMetrics(SM_SWAPBUTTON) != 0) {
                POINT cur = {};
                GetCursorPos(&cur);
                int threshX = std::max(5, GetSystemMetrics(SM_CXDRAG));
                int threshY = std::max(5, GetSystemMetrics(SM_CYDRAG));
                if (std::abs(cur.x - app->rButtonDownCursor.x) >= threshX ||
                    std::abs(cur.y - app->rButtonDownCursor.y) >= threshY) {
                    RECT wr = {};
                    wr = catCanvasRect(hwnd);
                    app->rButtonDown = false;
                    app->isDragging = true;
                    app->pendingDragMove = false;
                    app->dragRefreshHz = monitorRefreshHz(hwnd);
                    app->dragRefreshCheckTime = nowSeconds();
                    setHighResTimer(*app, true);
                    app->dragMouseButton = 2;
                    app->pendingDragRecapture = false;
                    app->dragRecaptureAttempts = 0;
                    app->dragRecaptureWindowStart = 0.0;
                    app->dragStartForeground = GetForegroundWindow();
                    app->dragStartCursor = app->rButtonDownCursor;
                    app->dragStartWinOrigin = { wr.left, wr.top };
                    app->dragLastWinOrigin = { wr.left, wr.top };
                    app->physics.setDragging(app->settings.enableDragAnimation, 0.0f);
                    wakeFrameLoop(*app);
                }
            }
            if (app && app->isDragging) {
                bool activeBtnDown = (app->dragMouseButton == 2)
                    ? ((wParam & MK_RBUTTON) != 0)
                    : ((wParam & MK_LBUTTON) != 0);
                if (!activeBtnDown) {
                    finishCatPointerInteraction(*app, hwnd, true, true);
                    return 0;
                }
                applyDragCursorPosition(*app, hwnd);
            }
            return 0;

        case WM_LBUTTONUP:
            if (app && app->isRotating) {
                app->isRotating = false;
                ReleaseCapture();
                if (!app->rotateMoved) {
                    app->settings.flipHorizontal = !app->settings.flipHorizontal;
                }
                app->settings.saveToRegistry();
                refreshSettingsWindow(*app);
                return 0;
            }
            if (app && app->activeResizeCorner >= 0) {
                app->activeResizeCorner = -1;
                ReleaseCapture();
                if (!app->obsParkedOffscreen) {
                    RECT wr = {};
                    wr = catCanvasRect(hwnd);
                    app->settings.posX = wr.left;
                    app->settings.posY = wr.top;
                    app->settings.saveToRegistry();
                }
                refreshSettingsWindow(*app);
                return 0;
            }
            if (app && app->isDragging && app->dragMouseButton != 2) {
                finishCatPointerInteraction(*app, hwnd, true, true);
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (app && hwnd == app->hwnd) {
                if (app->pluginRuntime.hasActivePlugins()) {
                    RECT wr = catCanvasRect(hwnd);
                    int w = wr.right - wr.left;
                    int h = wr.bottom - wr.top;
                    if (w > 0 && h > 0) {
                        POINT cur = {};
                        GetCursorPos(&cur);
                        Pt rawCp = {
                            (float)(cur.x - wr.left) / (float)w * CatPhysics::CanvasWidth,
                            (float)(cur.y - wr.top)  / (float)h * CatPhysics::CanvasHeight
                        };
                        if (app->pluginRuntime.hitTestInteractive(rawCp.x, rawCp.y)) {
                            short wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
                            if (wheelDelta != 0) {
                                int steps = (wheelDelta > 0) ? 1 : -1;
                                bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                                if (app->pluginRuntime.handleWheel(rawCp.x, rawCp.y, steps, shiftHeld, &app->plugins)) {
                                    app->forceRedraw = true;
                                    return 0;
                                }
                            }
                            return 0;
                        }
                    }
                }
                bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                if (app->settings.obsCaptureMode == 2 || !app->settings.fullClickThrough || altHeld) {
                    short wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
                    if (wheelDelta != 0) {
                        float steps = (float)wheelDelta / (float)WHEEL_DELTA;
                        float stepFactor = ((GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0) ? 0.08f : 0.06f;
                        float factor = 1.0f + std::clamp(steps * stepFactor, -0.25f, 0.25f);
                        app->settings.scale = std::clamp(app->settings.scale * factor, 0.45f, 2.50f);
                        applyWindowScaleAndPosition(*app, true, true);
                        refreshSettingsWindow(*app);
                    }
                }
                return 0;
            }
            break;

        case WM_RBUTTONDOWN:
            if (app && hwnd == app->hwnd) {
                bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                if (app->settings.obsCaptureMode == 2 || !app->settings.fullClickThrough || altHeld) {
                    app->rButtonDown = true;
                    GetCursorPos(&app->rButtonDownCursor);
                    SetCapture(hwnd);
                }
            }
            return 0;

        case WM_RBUTTONUP:
            if (app && hwnd == app->hwnd) {
                if (app->isDragging && app->dragMouseButton == 2) {
                    finishCatPointerInteraction(*app, hwnd, true, true);
                    return 0;
                }
                if (app->rButtonDown) {
                    app->rButtonDown = false;
                    if (GetCapture() == hwnd) ReleaseCapture();
                    POINT pt = {};
                    GetCursorPos(&pt);
                    if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) {
                        // Defer opening the popup menu until shortly after Alt is released so Windows'
                        // WM_SYSKEYUP/SC_KEYMENU finishes cleanly before TrackPopupMenu enters its modal loop.
                        app->pendingMenuAfterAlt = true;
                        app->pendingMenuAltUpTime = 0.0;
                        app->pendingMenuPt = pt;
                    } else {
                        showContextMenu(*app, pt);
                    }
                }
            }
            return 0;

        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_KEYMENU) return 0;
            break;

        case WM_ACTIVATE:
            if (app && hwnd == app->hwnd && LOWORD(wParam) == WA_INACTIVE) {
                finishCatPointerInteraction(*app, hwnd, true, true);
            }
            break;

        case WM_KILLFOCUS:
            if (app && hwnd == app->hwnd) {
                finishCatPointerInteraction(*app, hwnd, true, true);
            }
            break;

        case WM_SHOWWINDOW:
            if (app && hwnd == app->hwnd && wParam == FALSE) {
                finishCatPointerInteraction(*app, hwnd, true, true);
            }
            break;

        case WM_CANCELMODE:
            if (app && hwnd == app->hwnd) {
                finishCatPointerInteraction(*app, hwnd, true, true);
            }
            return 0;

        case WM_CAPTURECHANGED:
            if (app && hwnd == app->hwnd) {
                HWND newCapture = reinterpret_cast<HWND>(lParam);
                if (newCapture == hwnd) return 0;
                app->rButtonDown = false;
                if (newCapture == nullptr && canKeepDragCapture(*app, hwnd)) {
                    // Crossing a monitor boundary can drop capture with lParam == nullptr while the
                    // drag button is still held. Defer SetCapture outside WM_CAPTURECHANGED so
                    // system modal transitions (WM_CANCELMODE / Alt+Tab / Win key) settle first.
                    const double now = nowSeconds();
                    if (app->dragRecaptureWindowStart <= 0.0 || (now - app->dragRecaptureWindowStart) > 0.5) {
                        app->dragRecaptureWindowStart = now;
                        app->dragRecaptureAttempts = 0;
                    }
                    constexpr int kMaxDragRecapturesPerWindow = 4;
                    if (app->dragRecaptureAttempts < kMaxDragRecapturesPerWindow) {
                        ++app->dragRecaptureAttempts;
                        if (!app->pendingDragRecapture) {
                            app->pendingDragRecapture = true;
                            if (PostMessageW(hwnd, WM_RECOVER_DRAG_CAPTURE, 0, 0)) {
                                return 0;
                            }
                            app->pendingDragRecapture = false;
                        } else {
                            return 0;
                        }
                    }
                }
                finishCatPointerInteraction(*app, hwnd, true, false);
            }
            return 0;

        case WM_RECOVER_DRAG_CAPTURE:
            if (app && hwnd == app->hwnd) {
                if (!app->pendingDragRecapture) return 0;
                app->pendingDragRecapture = false;
                if (!canKeepDragCapture(*app, hwnd)) {
                    finishCatPointerInteraction(*app, hwnd, true, false);
                    return 0;
                }
                HWND currentCapture = GetCapture();
                if (currentCapture == hwnd) return 0;
                if (currentCapture != nullptr) {
                    finishCatPointerInteraction(*app, hwnd, true, false);
                    return 0;
                }
                SetCapture(hwnd);
                if (GetCapture() != hwnd || !canKeepDragCapture(*app, hwnd)) {
                    finishCatPointerInteraction(*app, hwnd, true, true);
                    return 0;
                }
                applyDragCursorPosition(*app, hwnd);
            }
            return 0;

        case WM_TRAYICON:
            if (app && lParam == WM_LBUTTONDBLCLK) {
                if (!app->isVisible || app->hiddenByFullscreen) {
                    setPetVisible(*app, true);
                }
            } else if (app && (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP || lParam == WM_CONTEXTMENU)) {
                POINT pt = {};
                GetCursorPos(&pt);
                showContextMenu(*app, pt);
            }
            return 0;

        case WM_HOTKEY:
            if (app && wParam == HOTKEY_CLICKTHROUGH_ID) {
                app->settings.fullClickThrough = !app->settings.fullClickThrough;
                app->settings.saveToRegistry();
                if (app->settings.fullClickThrough) {
                    showTrayBalloon(*app,
                        pickLang(app->settings.language, L"KuroCat \u5DF2\u5F00\u542F\u5B8C\u5168\u9F20\u6807\u7A7F\u900F", L"KuroCat full click-through is on", L"KuroCat: клики полностью проходят сквозь кота"),
                        pickLang(app->settings.language, L"\u518D\u6B21\u6309 Ctrl+Alt+Shift+P \u6216\u6309\u4F4F Alt \u53F3\u952E\u5C0F\u732B\u5373\u53EF\u53D6\u6D88", L"Press Ctrl+Alt+Shift+P again or hold Alt and right-click the cat to turn it off", L"Чтобы выключить, снова нажмите Ctrl+Alt+Shift+P или зажмите Alt и щёлкните ПКМ по коту"));
                } else {
                    showTrayBalloon(*app,
                        pickLang(app->settings.language, L"KuroCat \u5DF2\u53D6\u6D88\u5B8C\u5168\u9F20\u6807\u7A7F\u900F", L"KuroCat full click-through is off", L"KuroCat: пропуск кликов выключен"),
                        pickLang(app->settings.language, L"\u73B0\u5728\u53EF\u4EE5\u6B63\u5E38\u62D6\u52A8\u3001\u6478\u5934\u548C\u53F3\u952E\u6253\u5F00\u83DC\u5355\u4E86", L"You can drag, pet and right-click the cat as usual again", L"Кота снова можно перетаскивать, гладить и открывать меню правой кнопкой"));
                }
            }
            return 0;

        case WM_WAKE_EXISTING:
            if (app) {
                // Re-launching KuroCat.exe unlocks click-through, restores visibility & opens settings menu!
                if (app->settings.fullClickThrough) {
                    app->settings.fullClickThrough = false;
                    app->settings.saveToRegistry();
                }
                if (!app->isVisible || app->hiddenByFullscreen) {
                    setPetVisible(*app, true);
                }
                POINT pt = {};
                GetCursorPos(&pt);
                showContextMenu(*app, pt);
            }
            return 0;

        case WM_UPDATE_CHECK_DONE: {
            auto* res = reinterpret_cast<UpdateCheckResult*>(lParam);
            if (res) {
                if (app) {
                    if (res->manual) app->isManualUpdateCheck = false;
                    if (app->inContextMenu) {
                        if (app->pendingUpdateCheck && app->pendingUpdateCheck->manual && !res->manual) {
                            delete res;
                        } else {
                            delete app->pendingUpdateCheck;
                            app->pendingUpdateCheck = res;
                        }
                        return 0;
                    }
                    handleUpdateCheckResult(*app, *res);
                }
                delete res;
            }
            return 0;
        }

        case WM_UPDATE_DOWNLOAD_DONE: {
            auto* res = reinterpret_cast<UpdateDownloadResult*>(lParam);
            if (res) {
                if (app) {
                    app->isUpdating = false;
                    if (app->inContextMenu) {
                        delete app->pendingUpdateDownload;
                        app->pendingUpdateDownload = res;
                        return 0;
                    }
                    handleUpdateDownloadResult(*app, *res);
                }
                delete res;
            }
            return 0;
        }

        case WM_ERASEBKGND:
            if (app && hwnd == app->hwnd) {
                if (app->settings.obsCaptureMode == 2 && (!app->memDC || !app->dibBits)) {
                    RECT rect = {};
                    GetClientRect(hwnd, &rect);
                    HBRUSH green = CreateSolidBrush(RGB(0, 255, 0));
                    FillRect((HDC)wParam, &rect, green);
                    DeleteObject(green);
                }
                return 1;
            }
            break;

        case WM_PAINT:
            if (app && hwnd == app->hwnd) {
                PAINTSTRUCT ps = {};
                HDC hdc = BeginPaint(hwnd, &ps);
                if (app->memDC && app->dibBits && app->bufW > 0 && app->bufH > 0) {
                    BitBlt(hdc, 0, 0, app->bufW, app->bufH, app->memDC, 0, 0, SRCCOPY);
                } else if (app->settings.obsCaptureMode == 2) {
                    RECT rect = {};
                    GetClientRect(hwnd, &rect);
                    HBRUSH green = CreateSolidBrush(RGB(0, 255, 0));
                    FillRect(hdc, &rect, green);
                    DeleteObject(green);
                }
                EndPaint(hwnd, &ps);
                return 0;
            }
            break;

        case WM_PRINT:
            // Let user32 paint the native frame and translate the HDC to the client
            // origin before it sends WM_PRINTCLIENT. Direct copying at (0,0) here
            // would shift the canvas into the caption in full-window captures.
            if (app && hwnd == app->hwnd && app->settings.obsCaptureMode == 2)
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            [[fallthrough]];
        case WM_PRINTCLIENT:
            if (app && hwnd == app->hwnd) {
                HDC hdc = (HDC)wParam;
                if (hdc && app->memDC && app->bufW > 0 && app->bufH > 0) {
                    BitBlt(hdc, 0, 0, app->bufW, app->bufH, app->memDC, 0, 0, SRCCOPY);
                }
                return 0;
            }
            break;

        case WM_DROPFILES:
            // A .kurocat dropped onto the cat is imported and worn right away.
            if (app) importDroppedFiles(*app, (HDROP)wParam);
            else DragFinish((HDROP)wParam);
            return 0;

        case WM_CLOSE:
            if (app && hwnd == app->menuOwnerHwnd) return 0;
            if (app && hwnd == app->hwnd && app->settings.obsCaptureMode == 2) {
                app->settings.obsCaptureMode = 0;
                applyOBSMode(*app);
                refreshSettingsWindow(*app);
                return 0;
            }
            break;

        case WM_DESTROY:
            if (app && app->isRecreatingHwnd) return 0;
            if (hwnd == (app ? app->hwnd : nullptr)) {
                KillTimer(hwnd, TIMER_RENDER);
                if (app) {
                    revokeCatDropSupport(*app, hwnd);
                    if (app->catDropTarget) {
                        app->catDropTarget->Release();
                        app->catDropTarget = nullptr;
                    }
                    if (app->sessionNotifyRegistered) {
                        WTSUnRegisterSessionNotification(hwnd);
                        app->sessionNotifyRegistered = false;
                    }
                    if (app->foregroundHook) {
                        UnhookWinEvent(app->foregroundHook);
                        app->foregroundHook = nullptr;
                    }
                    // Delete tray icon while menuOwnerHwnd (nid.hWnd) is still a valid window!
                    Shell_NotifyIconW(NIM_DELETE, &app->nid);
                    app->nid.hWnd = nullptr;
                    if (app->trayIcon) { DestroyIcon(app->trayIcon); app->trayIcon = nullptr; }
                    if (app->menuOwnerHwnd) {
                        UnregisterHotKey(app->menuOwnerHwnd, HOTKEY_CLICKTHROUGH_ID);
                        RemovePropW(app->menuOwnerHwnd, VERSION_PROP);
                        DestroyWindow(app->menuOwnerHwnd);
                        app->menuOwnerHwnd = nullptr;
                    }
                    if (app->updateWnd && IsWindow(app->updateWnd)) {
                        app->replacingUpdateWnd = true;
                        DestroyWindow(app->updateWnd);
                        app->replacingUpdateWnd = false;
                    }
                    delete app->pendingUpdateCheck;
                    app->pendingUpdateCheck = nullptr;
                    delete app->pendingUpdateDownload;
                    app->pendingUpdateDownload = nullptr;
                    app->destroyBuffer();
                }
                PostQuitMessage(0);
            }
            return 0;
    }
    if (g_msgTaskbarCreated != 0 && msg == g_msgTaskbarCreated && app && hwnd == app->menuOwnerHwnd) {
        registerTrayIcon(*app);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void CALLBACK onForegroundChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    // A game just came to the front: many make themselves topmost right after showing, so
    // re-assert our own topmost state shortly afterwards instead of staying buried ("vanished").
    if (g_app) {
        if (!g_app->inContextMenu) g_app->pendingTopmostTime = nowSeconds() + 0.4;
        g_app->passwordFocus.notifyForegroundChanged();
        if (g_app->pluginRuntime.needsAppFocusSignal()) {
            g_app->pluginPendingFgHwnd = hwnd;
            g_app->pluginAppFocusDirty = true;
        }
    }
}

/// Asks the already-running KuroCat to exit and waits for it. Builds <= 1.3.2 do not know
/// WM_REQUEST_QUIT, but they shut down cleanly when their overlay window receives WM_CLOSE.
bool shutDownRunningInstance(HWND owner, DWORD timeoutMs) {
    DWORD pid = 0;
    if (owner) GetWindowThreadProcessId(owner, &pid);
    HANDLE hProc = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr;
    if (owner) PostMessageW(owner, WM_REQUEST_QUIT, 0, 0);
    if (HWND overlay = FindWindowW(OVERLAY_CLASS, nullptr)) PostMessageW(overlay, WM_CLOSE, 0, 0);
    bool gone = false;
    if (hProc) {
        gone = (WaitForSingleObject(hProc, timeoutMs) == WAIT_OBJECT_0);
        CloseHandle(hProc);
    } else {
        for (DWORD waited = 0; waited <= timeoutMs; waited += 100) {
            if (!FindWindowW(TRAY_OWNER_CLASS, nullptr) && !FindWindowW(OVERLAY_CLASS, nullptr)) { gone = true; break; }
            Sleep(100);
        }
    }
    return gone;
}

/// Native Win32 self-update handler (no .bat scripts or hidden cmd.exe).
/// Returns true if this process was invoked solely to apply an update and should now exit.
bool handleNativeSelfUpdateIfRequested() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;

    DWORD oldPid = 0;
    std::wstring targetPath;
    std::wstring cleanupPath;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--apply-update") == 0 && i + 2 < argc) {
            oldPid = (DWORD)wcstoul(argv[i + 1], nullptr, 10);
            targetPath = argv[i + 2];
            i += 2;
        } else if (_wcsicmp(argv[i], L"--cleanup-update") == 0 && i + 1 < argc) {
            cleanupPath = argv[i + 1];
            i += 1;
        }
    }
    LocalFree(argv);

    if (!cleanupPath.empty()) {
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (DeleteFileW(cleanupPath.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND) break;
            Sleep(150);
        }
    }

    if (targetPath.empty()) return false;

    if (oldPid != 0 && oldPid != GetCurrentProcessId()) {
        HANDLE hOld = OpenProcess(SYNCHRONIZE, FALSE, oldPid);
        if (hOld) {
            WaitForSingleObject(hOld, 12000);
            CloseHandle(hOld);
        }
    }

    wchar_t myPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, myPath, MAX_PATH);
    std::wstring myPathStr(myPath);

    std::wstring launchPath = targetPath;
    bool copied = false;
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (CopyFileW(myPathStr.c_str(), targetPath.c_str(), FALSE)) {
            copied = true;
            break;
        }
        Sleep(250);
    }

    // Per-user fallback folder if the original directory is read-only or locked
    if (!copied) {
        wchar_t localAppData[MAX_PATH] = {};
        GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
        if (localAppData[0]) {
            std::wstring fbDir = std::wstring(localAppData) + L"\\Programs";
            CreateDirectoryW(fbDir.c_str(), nullptr);
            fbDir += L"\\KuroCat";
            CreateDirectoryW(fbDir.c_str(), nullptr);
            std::wstring fbExe = fbDir + L"\\KuroCat.exe";
            if (CopyFileW(myPathStr.c_str(), fbExe.c_str(), FALSE)) {
                launchPath = fbExe;
                copied = true;
            }
        }
    }

    if (copied) {
        launchProcessArgs(launchPath, L"--takeover --cleanup-update \"" + myPathStr + L"\"");
        return true;
    }
    // If both copies failed, simply continue running from the downloaded exe itself
    return false;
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

std::wstring layoutKeyBadge(PhysicalKey key, UINT scanCode) {
    const auto fallback = keyBadgeLabel(key);
    if (fallback.size() != 1 || fallback.front() > 0x7f) return {};
    // Windows 10 1607 introduced ToUnicodeEx's no-state-change flag.
    static const bool canTranslateWithoutChangingState = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        const auto getVersion = reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
        OSVERSIONINFOW version = {};
        version.dwOSVersionInfoSize = sizeof(version);
        return getVersion && getVersion(&version) == 0 &&
            (version.dwMajorVersion > 10 || (version.dwMajorVersion == 10 && version.dwBuildNumber >= 14393));
    }();
    if (!canTranslateWithoutChangingState) return {};

    if (scanCode == 0) {
        for (UINT candidate = 1; candidate < 0x36; ++candidate) {
            if (mapRawInputKey(static_cast<USHORT>(candidate), 0, 0) == key) {
                scanCode = candidate;
                break;
            }
        }
    }
    // The keypad's digits and operations have their own fixed key labels.
    if (scanCode == 0 || scanCode >= 0x47) return {};
    const HWND foreground = GetForegroundWindow();
    const DWORD thread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const HKL layout = GetKeyboardLayout(thread);
    UINT vk = MapVirtualKeyExW(scanCode, MAPVK_VSC_TO_VK_EX, layout);
    const UINT mappedVk = static_cast<UINT>(InputEngine::physicalKeyToVk(key));
    if (mappedVk != 0 && vk != mappedVk) {
        vk = mappedVk;
        UINT mappedScan = MapVirtualKeyExW(mappedVk, MAPVK_VK_TO_VSC, layout);
        if (mappedScan != 0) scanCode = mappedScan;
    }
    if (!vk) return {};
    BYTE keys[256] = {};
    WCHAR chars[8] = {};
    const int length = ToUnicodeEx(vk, scanCode, keys, chars, ARRAYSIZE(chars), 4, layout);
    if (length == 0 || chars[0] <= L' ' || chars[0] == 0x7f) return {};
    const int count = length < 0 ? 1 : length;
    CharUpperBuffW(chars, count);
    return std::wstring(chars, count);
}

} // namespace

static LONG WINAPI kuroCrashFilter(EXCEPTION_POINTERS* ep) {
    wchar_t localAppData[MAX_PATH] = {};
    DWORD envLen = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (envLen > 0 && envLen < MAX_PATH - 32) {
        wchar_t dir[MAX_PATH] = {};
        std::swprintf(dir, MAX_PATH, L"%ls\\KuroCat", localAppData);
        CreateDirectoryW(dir, nullptr);
        wchar_t path[MAX_PATH] = {};
        std::swprintf(path, MAX_PATH, L"%ls\\KuroCat\\crash.log", localAppData);
        HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
            void* addr = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionAddress : nullptr;
            uintptr_t addrVal = reinterpret_cast<uintptr_t>(addr);
            uintptr_t rva = 0;
            char modUtf8[128] = "<unknown>";
            HMODULE mod = nullptr;
            if (addr && GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(addr), &mod) && mod) {
                rva = addrVal - reinterpret_cast<uintptr_t>(mod);
                wchar_t modPath[MAX_PATH] = {};
                DWORD modLen = GetModuleFileNameW(mod, modPath, MAX_PATH);
                if (modLen > 0 && modLen < MAX_PATH) {
                    const wchar_t* base = modPath;
                    for (const wchar_t* p = modPath; *p; ++p) {
                        if (*p == L'\\' || *p == L'/') base = p + 1;
                    }
                    int n = WideCharToMultiByte(CP_UTF8, 0, base, -1, modUtf8, (int)sizeof(modUtf8), nullptr, nullptr);
                    if (n <= 0) lstrcpynA(modUtf8, "<unknown>", (int)sizeof(modUtf8));
                }
            }
            SYSTEMTIME st = {};
            GetLocalTime(&st);
            char line[384] = {};
            int len = std::snprintf(
                line, sizeof(line),
                "%04u-%02u-%02u %02u:%02u:%02u.%03u v1.9.2 code=0x%08lX addr=0x%016llX mod=%s rva=0x%llX\r\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                static_cast<unsigned long>(code), static_cast<unsigned long long>(addrVal),
                modUtf8, static_cast<unsigned long long>(rva));
            if (len > 0) {
                DWORD written = 0;
                WriteFile(h, line, static_cast<DWORD>(std::min<size_t>((size_t)len, sizeof(line) - 1)), &written, nullptr);
            }
            CloseHandle(h);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(kuroCrashFilter);
    { // skins carrying a newer minAppVersion are refused with an upgrade hint
        std::wstring v = APP_VERSION;
        SkinSpec::appVersion.assign(v.begin(), v.end());
    }
    // Enable best available DPI awareness (Per-Monitor V2 on Win10/11, Per-Monitor on Win8.1, System DPI on Win7)
    enableBestDpiAwareness();

    if (handleNativeSelfUpdateIfRequested()) {
        return 0;
    }

    const int myVersion = versionToNumber(APP_VERSION);
    const bool forceTakeover = commandLineHasFlag(L"--takeover");   // admin relaunch
    const bool noElevate = commandLineHasFlag(L"--no-elevate");
    const wchar_t* kMutexName = L"Local\\KuroCatDesktopPetSingleInstance";

    // Single-instance guard. Re-launching the SAME version wakes the existing cat (cancels full
    // click-through and pops the menu so users never get stuck). Launching a NEWER version (e.g. a
    // freshly downloaded exe while the old one still sits in the tray or autostarts from another
    // folder) now replaces the old process instead of silently waking it — previously the old
    // version kept running and kept reporting "new version available".
    HANDLE hMutex = CreateMutexW(nullptr, FALSE, kMutexName);
    DWORD mutexErr = GetLastError();
    bool alreadyRunning = (hMutex && mutexErr == ERROR_ALREADY_EXISTS) || (!hMutex && mutexErr == ERROR_ACCESS_DENIED);
    if (alreadyRunning) {
        HWND owner = FindWindowW(TRAY_OWNER_CLASS, nullptr);
        if (!owner && forceTakeover) {
            // The instance we replace is already shutting down; give it a moment to disappear.
            for (int i = 0; i < 50 && FindWindowW(OVERLAY_CLASS, nullptr); ++i) Sleep(100);
        } else if (!owner) {
            if (hMutex) CloseHandle(hMutex);
            return 0;
        }
        if (owner) {
            int runningVersion = (int)(INT_PTR)GetPropW(owner, VERSION_PROP);
            bool replace = forceTakeover || runningVersion < myVersion;
            if (!replace || !shutDownRunningInstance(owner, 6000)) {
                PostMessageW(owner, WM_WAKE_EXISTING, 0, 0);
                if (hMutex) CloseHandle(hMutex);
                return 0;
            }
        }
        if (!hMutex) hMutex = CreateMutexW(nullptr, FALSE, kMutexName);
    }

    AppState app;
    g_app = &app;
    app.settings.loadFromRegistry();
    app.keySound.configure(app.settings.keySoundProfile, app.settings.keySoundVolume);
    app.keySound.configurePurr(app.settings.purrMode, app.settings.keySoundVolume);
    SkinLibrary::customDir() = utf8ToWide(app.settings.customSkinsDir);
    KeyboardLayout::levelKeyboard() = app.settings.levelKeyboard;
    CatSettings::loadStatsFromRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
    app.lastSavedPetSessions = app.physics.totalPetSessions;
    app.skins.reload();
    app.kbLibrary.reload();
    app.plugins.reload();
    app.physics.skinSwap.seed(activeSkin(app), static_cast<int>(app.settings.eyeTheme), app.settings.overrideSkinIris);
    syncPluginRuntimeAndSignals(app);
    app.isElevated = isCurrentProcessElevated();

    // Manual launches can hand over to an elevated copy. If the user declines, carry on
    // non-elevated. The login startup command supplies --no-elevate.
    if (app.settings.runAsAdmin && !app.isElevated && !noElevate) {
        if (hMutex) { CloseHandle(hMutex); hMutex = nullptr; }
        if (relaunchSelfElevated(L"--takeover --no-elevate")) {
            CatSettings::saveStatsToRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
            g_app = nullptr;
            return 0;
        }
        hMutex = CreateMutexW(nullptr, FALSE, kMutexName);
    }

    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    HRESULT oleHr = OleInitialize(nullptr);
    app.oleInitialized = SUCCEEDED(oleHr);
    HRESULT comHr = app.oleInitialized ? S_OK : CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    app.passwordFocus.start();

    Gdiplus::GdiplusStartupInput gdipInput;
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    // Refresh auto-start exe path if user enabled auto-start and moved KuroCat.exe
    if (isAutoStartEnabled()) {
        setAutoStartEnabled(true);
    }

    app.input.suppressStats = [&] { return app.passwordFocus.isPassword(); };
    app.input.onKeyDown = [&](PhysicalKey k, UINT scanCode) {
        if (app.passwordFocus.isPassword()) return;
        std::string today = CatSettings::todayDateString();
        if (today != app.statsDay) {
            app.statsDay = today;
            app.input.totalKeystrokesToday = 1;
            CatSettings::saveStatsToRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
        } else if (app.input.totalKeystrokesToday % 10 == 0) {
            CatSettings::saveStatsToRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
        }
        if (app.passwordFocus.isPassword()) return;
        auto label = app.settings.showKeyBadges ? layoutKeyBadge(k, scanCode) : std::wstring{};
        app.physics.triggerKeyDown(k, app.settings, activeSkin(app).typingStyle == SkinTypingStyle::Douni,
                                   &app.input.activeKeys, label);
        if (app.pluginRuntime.hasActivePlugins()) {
            if (!isModifierKey(k)) {
                app.pluginRuntime.onTypingBeat(nowSeconds(), prefersViewerLeftPaw(k), false);
            }
            if (k == PhysicalKey::CapsLock && app.pluginRuntime.needsCapsSignal()) {
                app.pluginRuntime.onCapsLock((GetKeyState(VK_CAPITAL) & 1) != 0);
            }
        }
        app.keySound.keyDown(isWideKeySound(k));
    };
    app.input.onKeyUp = [&](PhysicalKey k) {
        if (!app.passwordFocus.isPassword()) app.keySound.keyUp(isWideKeySound(k));
    };
    app.input.onMouseClick = [&](int btn, bool down) {
        if (down && app.settings.isEditMode && !app.isDragging && !app.isRotating && app.activeResizeCorner < 0) {
            RECT frame = catCanvasRect(app.hwnd);
            POINT cursor = {};
            if (GetCursorPos(&cursor)) {
                const float width = static_cast<float>(frame.right - frame.left);
                const float height = static_cast<float>(frame.bottom - frame.top);
                const bool onOverlay = WindowFromPoint(cursor) == app.hwnd;
                // WM_LBUTTONDOWN handles the edit overlay's own border and drag controls.
                const bool inside = onOverlay && (btn == 0 || (width > 0 && height > 0 &&
                    CatRenderer::hitTestEditOverlay({
                        (cursor.x - frame.left) / width * CatPhysics::CanvasWidth,
                        (cursor.y - frame.top) / height * CatPhysics::CanvasHeight
                    }) >= 0));
                if (!inside) {
                    app.settings.isEditMode = false;
                    app.forceRedraw = true;
                }
            }
        }
        app.physics.triggerMouseClick(btn, down, app.settings, activeSkin(app).renderStyle == SkinRenderStyle::Douni || activeSkin(app).renderStyle == SkinRenderStyle::Beagle);
    };

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = OVERLAY_CLASS;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    // Dedicated hidden tray/menu owner window (NO WS_EX_NOACTIVATE / WS_EX_TRANSPARENT)
    WNDCLASSEXW trayWc = {};
    trayWc.cbSize = sizeof(trayWc);
    trayWc.lpfnWndProc = wndProc;
    trayWc.hInstance = hInst;
    trayWc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    trayWc.lpszClassName = TRAY_OWNER_CLASS;
    RegisterClassExW(&trayWc);

    app.menuOwnerHwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        trayWc.lpszClassName,
        L"KuroCatTray",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hInst, nullptr
    );
    if (app.menuOwnerHwnd) {
        SetLayeredWindowAttributes(app.menuOwnerHwnd, 0, 0, LWA_ALPHA);
        SetPropW(app.menuOwnerHwnd, VERSION_PROP, (HANDLE)(INT_PTR)myVersion);
        // When elevated, UIPI would drop messages from the (non-elevated) taskbar and from a
        // re-launched KuroCat. Explicitly allow the few messages we rely on.
        const UINT allowed[] = { WM_TRAYICON, WM_WAKE_EXISTING, WM_REQUEST_QUIT };
        for (UINT m : allowed) ChangeWindowMessageFilterEx(app.menuOwnerHwnd, m, MSGFLT_ALLOW, nullptr);
        if (g_msgTaskbarCreated) ChangeWindowMessageFilterEx(app.menuOwnerHwnd, g_msgTaskbarCreated, MSGFLT_ALLOW, nullptr);
    }

    int initW = (int)std::round(CatPhysics::CanvasWidth * app.settings.scale);
    int initH = (int)std::round(CatPhysics::CanvasHeight * app.settings.scale);
    int initX = 0, initY = 0;
    if (app.settings.posX != -99999 && app.settings.posY != -99999) {
        initX = app.settings.posX; initY = app.settings.posY;
    } else {
        computeDefaultOrigin(initW, initH, initX, initY);
    }

    app.hwnd = createCatWindow(app, initX, initY);
    if (!app.hwnd) {
        if (app.menuOwnerHwnd) DestroyWindow(app.menuOwnerHwnd);
        Gdiplus::GdiplusShutdown(gdipToken);
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    applyWindowScaleAndPosition(app, false);
    installCatDropSupport(app, app.hwnd);
    app.input.registerRawInput(app.hwnd);
    app.gamepadInput.start(app.hwnd);
    app.input.installKeyboardHook(app.hwnd);
    if (app.settings.obsCaptureMode == 1 && app.settings.obsHideDesktop) {
        applyOBSMode(app);
    }
    registerTrayIcon(app);

    // Win+L / fast-user-switch notifications (see recoverAfterSystemEvent)
    app.sessionNotifyRegistered = WTSRegisterSessionNotification(app.hwnd, NOTIFY_FOR_THIS_SESSION) != FALSE;
    // Foreground changes (games launching) -> re-assert topmost
    app.foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                         onForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    // Global shortcut Ctrl+Alt+Shift+P to toggle full click-through anytime!
    if (app.menuOwnerHwnd) {
        RegisterHotKey(app.menuOwnerHwnd, HOTKEY_CLICKTHROUGH_ID, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, 'P');
        startAsyncUpdateCheck(app.menuOwnerHwnd, false, 2500);
    }

    app.lastTickTime = nowSeconds();
    tickAndRender(app);
    ShowWindow(app.hwnd, app.settings.obsCaptureMode == 2 ? SW_SHOW : SW_SHOWNOACTIVATE);
    app.nextFrameTime = nowSeconds() + FRAME_INTERVAL;
    SetTimer(app.hwnd, TIMER_RENDER, 16, nullptr);
    {
        std::string curVerUtf8;
        for (wchar_t ch : std::wstring(APP_VERSION)) curVerUtf8.push_back((char)ch);
        if (app.settings.lastSeenChangelogVersion != curVerUtf8) {
            app.changelogPending = true;
            SetTimer(app.hwnd, TIMER_CHANGELOG, 1200, nullptr);
        }
    }

    app.audioPollingEnabled.store(app.settings.autoHeadphonesOnMusic, std::memory_order_relaxed);
    app.audioThread = std::thread([&app]() {
        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        double sustainedSince = 0.0;
        double lastPlayingSeen = 0.0;
        while (!app.audioThreadStop.load(std::memory_order_relaxed)) {
            if (app.audioPollingEnabled.load(std::memory_order_relaxed)) {
                double t = nowSeconds();
                if (isMediaAudiblyPlaying()) {
                    if (sustainedSince == 0.0) sustainedSince = t;
                    lastPlayingSeen = t;
                    if ((t - sustainedSince) >= 0.8) {
                        app.audioSustainedPlaying.store(true, std::memory_order_relaxed);
                    }
                } else {
                    bool wasPlaying = app.audioSustainedPlaying.load(std::memory_order_relaxed);
                    if (wasPlaying && (t - lastPlayingSeen) < 1.8) {
                        // Brief pause/silence tolerance (< 1.8s) so headphones don't flicker between tracks or speech pauses.
                    } else {
                        sustainedSince = 0.0;
                        app.audioSustainedPlaying.store(false, std::memory_order_relaxed);
                    }
                }
            } else {
                sustainedSince = 0.0;
                lastPlayingSeen = 0.0;
                app.audioSustainedPlaying.store(false, std::memory_order_relaxed);
            }
            std::unique_lock<std::mutex> lk(app.audioThreadMu);
            app.audioThreadCv.wait_for(lk, std::chrono::milliseconds(800), [&app]() {
                return app.audioThreadStop.load(std::memory_order_relaxed);
            });
        }
        smtcShutdown();  // COM objects must go before CoUninitialize, not at static destruction
        if (SUCCEEDED(hrCom)) CoUninitialize();
    });

    // Frame loop. WM_TIMER is only generated when the queue is empty, so a 1000-8000 Hz gaming mouse
    // (one WM_INPUT per report) could starve it and freeze the cat. Here frames are driven by time:
    // drain messages for at most ~10 ms, then render if a frame is due. WM_TIMER still calls
    // renderIfDue() so the cat keeps animating inside menus / message boxes (their own modal loops).
    MSG msg = {};
    int exitCode = 0;
    bool running = true;
    while (running) {
        double now = nowSeconds();
        double waitSec = std::clamp(app.nextFrameTime - now, 0.0, 0.25);
        if (waitSec > 0.0) {
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(waitSec * 1000.0), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        double drainUntil = nowSeconds() + 0.010;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                exitCode = (int)msg.wParam;
                break;
            }
            if (app.gamepadPrompt && msg.hwnd &&
                (msg.hwnd == app.gamepadPrompt || IsChild(app.gamepadPrompt,msg.hwnd))) {
                if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                    SendMessageW(app.gamepadPrompt,WM_COMMAND,PadLater,0);
                    continue;
                }
                if (IsDialogMessageW(app.gamepadPrompt,&msg)) continue;
            }
            if (app.updateWnd && IsWindow(app.updateWnd) && msg.hwnd &&
                (msg.hwnd == app.updateWnd || IsChild(app.updateWnd, msg.hwnd)) &&
                IsDialogMessageW(app.updateWnd, &msg)) {
                if (nowSeconds() > drainUntil) break;
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (nowSeconds() > drainUntil) break;
        }
        if (!running) break;
        renderIfDue(app);
        if (!app.isDragging || app.settings.obsCaptureMode == 2) {
            flushPendingDragMove(app);
        }
        if (!app.isDragging) {
            housekeeping(app);
        }
    }

    setHighResTimer(app, false);
    app.audioThreadStop.store(true, std::memory_order_relaxed);
    app.audioThreadCv.notify_all();
    if (app.audioThread.joinable()) app.audioThread.join();

    CatSettings::saveStatsToRegistry(app.statsDay, app.input.totalKeystrokesToday, app.physics.totalPetSessions);
    g_app = nullptr;
    CatRenderer::cleanupGdiplusCaches();
    Gdiplus::GdiplusShutdown(gdipToken);
    if (app.oleInitialized) OleUninitialize();
    else if (SUCCEEDED(comHr)) CoUninitialize();
    if (hMutex) CloseHandle(hMutex);
    return exitCode;
}
