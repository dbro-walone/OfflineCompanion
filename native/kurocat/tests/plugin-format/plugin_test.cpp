// Unit tests for shared/PluginSpec.hpp, shared/PluginLibrary.hpp, shared/PluginRuntime.hpp,
// and shared/PasswordFocusState.hpp.
#include "PluginRuntime.hpp"
#include "PasswordFocusState.hpp"
#include "HuntDizzy.hpp"
#include "SkinSwap.hpp"
#include "TabletFilter.hpp"
#include "WaylandCursor.hpp"
#include <cassert>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>

using namespace kuro_plugin;

static std::string makeValidBundle(
    const std::string& id = "hover-transparent",
    const std::string& permsJson = R"(["events:hover","cat:visual-state","overlay:render"])",
    const std::string& html = "<!DOCTYPE html><html><body><div>ok</div></body></html>",
    const std::string& formatVer = "1",
    const std::string& extraManifest = "",
    const std::string& webPreviewJson = R"({"supported":true})",
    const std::string& defaultCfgJson = R"({"hoverOpacity":0.3,"showIndicator":true,"accentColor":"#f80","mode":"soft"})",
    const std::string& schemaJson = R"([
        {"key":"hoverOpacity","type":"number","label":"透明度","labelEn":"Opacity","min":0.15,"max":0.85,"step":0.05},
        {"key":"showIndicator","type":"boolean","label":"显示胶囊","labelEn":"Show Pill"},
        {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"},
        {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
            {"value":"soft","label":"柔和","labelEn":"Soft"},
            {"value":"fast","label":"快速","labelEn":"Fast"}
        ]}
    ])"
) {
    std::ostringstream oss;
    oss << "{"
        << "\"format\":\"kuroplugin\","
        << "\"formatVersion\":" << formatVer << ","
        << "\"manifest\":{"
        << "\"formatVersion\":" << formatVer << ","
        << "\"id\":\"" << id << "\","
        << "\"name\":\"测试插件\","
        << "\"nameEn\":\"Test Plugin\","
        << "\"version\":\"1.1.0\","
        << "\"author\":\"KuroCat\","
        << "\"authorUrl\":\"https://workshop.kurocat.cc\","
        << "\"category\":\"visual\","
        << "\"description\":\"一个用于测试的插件\","
        << "\"descriptionEn\":\"A test plugin for unit tests\","
        << "\"tags\":[\"测试\"],"
        << "\"permissions\":" << permsJson << ","
        << extraManifest
        << "\"defaultConfig\":" << defaultCfgJson << ","
        << "\"settingsSchema\":" << schemaJson << ","
        << "\"webPreview\":" << webPreviewJson << ","
        << "\"entry\":\"plugin.html\","
        << "\"createdAt\":\"2026-12-12\""
        << "},"
        << "\"pluginHtml\":" << PluginSpec::jsonEscape(html)
        << "}";
    return oss.str();
}

static void testValidParseAndConfigNormalization() {
    PluginSpec spec;
    std::string err;
    std::string raw = makeValidBundle();
    assert(PluginSpec::parse(raw, spec, err) && err.empty());
    assert(spec.manifest.id == "hover-transparent");
    assert(spec.manifest.hasPermission("events:hover"));
    assert(!spec.manifest.hasPermission("events:capslock"));
    // #f80 normalized to #FF8800
    assert(spec.manifest.defaultConfig.at("accentColor").asString() == "#FF8800");

    // Merge & coerce patch (out-of-range clamped + step snapped + invalid select ignored)
    ConfigMap patch;
    patch["hoverOpacity"] = ConfigValue::makeNumber(0.99);
    patch["accentColor"] = ConfigValue::makeString("#0aF");
    patch["mode"] = ConfigValue::makeString("invalid-option");
    patch["showIndicator"] = ConfigValue::makeBool(false);
    ConfigMap merged = PluginSpec::normalizeConfig(spec.manifest.settingsSchema, spec.manifest.defaultConfig, patch);
    assert(std::fabs(merged.at("hoverOpacity").asNumber() - 0.85) < 1e-6);
    assert(merged.at("accentColor").asString() == "#00AAFF");
    assert(merged.at("mode").asString() == "soft");
    assert(merged.at("showIndicator").asBool() == false);
}

static void testRejectionCases() {
    PluginSpec spec;
    std::string err;

    // 1. Bad formatVersion
    assert(!PluginSpec::parse(makeValidBundle("bad-ver", R"(["overlay:render"])", "<div>ok</div>", "2"), spec, err));
    assert(!err.empty());

    // 2. Unauthorized permission
    err.clear();
    assert(!PluginSpec::parse(makeValidBundle("bad-perm", R"(["events:raw-keylogger","overlay:render"])"), spec, err));
    assert(!err.empty());

    // 3. Duplicate permission
    err.clear();
    assert(!PluginSpec::parse(makeValidBundle("dup-perm", R"(["overlay:render","overlay:render"])"), spec, err));

    // 4. interactiveOverlay without overlay:render
    err.clear();
    assert(!PluginSpec::parse(makeValidBundle("bad-io", R"(["events:hover"])", "<div>ok</div>", "1", "\"interactiveOverlay\":true,"), spec, err));

    // 5. Oversized pluginHtml (> 256 KB)
    err.clear();
    std::string hugeHtml(PluginSpec::MaxEntryBytes + 128, 'a');
    assert(!PluginSpec::parse(makeValidBundle("huge-html", R"(["overlay:render"])", hugeHtml), spec, err));

    // 6. Dangerous HTML patterns (including P2-1 ES module imports)
    const char* badHtmls[] = {
        "<script src=\"https://evil.example/x.js\"></script>",
        "<script>fetch('https://evil.example')</script>",
        "<script>eval('1+1')</script>",
        "<script>new Function('return 1')()</script>",
        "<script>window.open('https://evil.example')</script>",
        "<iframe src=\"about:blank\"></iframe>",
        "<meta http-equiv=\"refresh\" content=\"0;url=https://evil.example\">",
        "<script>console.log(window.top)</script>",
        "<script>import('https://evil.example/a.js')</script>",
        "<script type=\"module\">import x from \"https://evil.example/a.js\"</script>",
        "<script type=\"module\">import 'http://evil.example/a.js'</script>",
        "<script type=\"module\">import {a} from '//evil.example/a.js'</script>"
    };
    for (const char* bh : badHtmls) {
        err.clear();
        assert(!PluginSpec::parse(makeValidBundle("bad-html", R"(["overlay:render"])", bh), spec, err));
    }

    // 6b. Non-dangerous UI copy containing capitalized "Fetch" must NOT trigger false positive
    err.clear();
    assert(PluginSpec::parse(
        makeValidBundle("safe-copy", R"(["overlay:render"])", "<div><p>Fetch status ready</p></div>"),
        spec, err));
    assert(err.empty());

    // 7. Desktop-only plugin (webPreview.supported == false) with valid native capabilities succeeds
    err.clear();
    std::string desktopOnly = makeValidBundle(
        "app-focus-mood",
        R"(["cat:visual-state","overlay:render"])",
        "<div>desktop</div>",
        "1",
        "",
        R"({"supported":false,"reason":"仅桌面端","reasonEn":"Desktop only","requiredNativeCapabilities":["os:active-window-process","desktop:auto-skin-switcher"]})",
        R"({})",
        R"([])"
    );
    assert(PluginSpec::parse(desktopOnly, spec, err));
    assert(!spec.manifest.webPreview.supported);
    assert(spec.manifest.hasNativeCapability("os:active-window-process"));
}

static void testLibraryPersistenceAndRuntime() {
    std::string tmpDir = "/tmp/kurocat_plugin_test_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);

    // Import hover-transparent + paw-cover-privacy + pomodoro-timer + typing-combo-fx + caps + theater + app-focus
    std::string idOut, err;
    assert(lib.importBytes(makeValidBundle("hover-transparent"), idOut, err, true));
    assert(idOut == "hover-transparent");
    assert(lib.isEnabled("hover-transparent"));

    // Patch config & reload into a fresh PluginLibrary instance to verify plugins-state.json persistence
    ConfigMap patch;
    patch["hoverOpacity"] = ConfigValue::makeNumber(0.25);
    assert(lib.patchConfig("hover-transparent", patch));

    PluginLibrary lib2;
    lib2.setDirectoryOverride(tmpDir);
    lib2.reload();
    assert(lib2.plugins.size() == 1);
    assert(lib2.isEnabled("hover-transparent"));
    assert(std::fabs(lib2.configFor("hover-transparent").at("hoverOpacity").asNumber() - 0.25) < 1e-6);

    // Runtime hover fade test
    PluginRuntime rt;
    rt.syncWithLibrary(lib2);
    assert(rt.hasActivePlugins());
    rt.onHover(1.0, true, false);
    for (int i = 0; i < 40; ++i) rt.tick(1.0 + i * 0.016, 0.016f);
    assert(rt.visual().opacity < 0.35f);
    assert(rt.overlay().showHoverPill);

    // Disable plugin -> fast-path neutral visual state
    assert(lib2.setEnabled("hover-transparent", false));
    rt.syncWithLibrary(lib2);
    rt.tick(5.0, 0.016f);
    assert(!rt.hasActivePlugins());
    assert(std::fabs(rt.visual().opacity - 1.0f) < 1e-6f);

    // Test paw-cover-privacy + pomodoro + typing-combo + caps + app-focus
    std::string pawBundle = makeValidBundle(
        "paw-cover-privacy",
        R"(["events:password-state","cat:visual-state","overlay:render"])",
        "<div>privacy</div>", "1", "",
        R"({"supported":true})",
        R"({"coverStyle":"peek","badgePosition":"top-center","badgeColor":"#1E5631","hideWhenIdle":false,"showShieldRipple":true})",
        R"([
            {"key":"coverStyle","type":"select","label":"动作","labelEn":"Pose","options":[
                {"value":"paws","label":"双爪","labelEn":"Paws"},
                {"value":"peek","label":"偷瞄","labelEn":"Peek"},
                {"value":"closedEyes","label":"闭眼","labelEn":"Closed"}
            ]},
            {"key":"badgePosition","type":"select","label":"位置","labelEn":"Pos","options":[
                {"value":"top-center","label":"上中","labelEn":"Top"},
                {"value":"bottom-center","label":"下中","labelEn":"Bottom"}
            ]},
            {"key":"badgeColor","type":"color","label":"颜色","labelEn":"Color"},
            {"key":"hideWhenIdle","type":"boolean","label":"隐藏","labelEn":"Hide"},
            {"key":"showShieldRipple","type":"boolean","label":"波纹","labelEn":"Ripple"}
        ])"
    );
    assert(lib2.importBytes(pawBundle, idOut, err, true));
    rt.syncWithLibrary(lib2);
    rt.onPasswordFocus(true);
    rt.tick(6.0, 0.016f);
    assert(rt.visual().privacyCover);
    assert(rt.visual().privacyStyle == PrivacyStyle::Peek);
    assert(rt.overlay().showPrivacyBadge && rt.overlay().privacyActive);

    // Test app category classification
    assert(PluginRuntime::classifyAppCategory("Visual Studio Code") == "code");
    assert(PluginRuntime::classifyAppCategory("Figma") == "design");
    assert(PluginRuntime::classifyAppCategory("Spotify") == "music");
    assert(PluginRuntime::classifyAppCategory("Google Chrome") == "browser");

    // Clean up imported plugins & temp dir
    assert(lib2.remove("hover-transparent"));
    assert(lib2.remove("paw-cover-privacy"));
    assert(lib2.plugins.empty());
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testLocaleIndependentJsonNumbers() {
    // P0 regression: GTK3 sets process locale (e.g. ru_RU.UTF-8 where decimal separator is ',').
    // serializeConfigJson & PluginLibrary::saveState must ALWAYS emit valid RFC 8259 JSON with '.'.
    const char* commaLocales[] = { "ru_RU.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "es_ES.UTF-8" };
    const char* activeLocale = nullptr;
    for (const char* loc : commaLocales) {
        if (std::setlocale(LC_NUMERIC, loc) != nullptr) {
            const lconv* lc = std::localeconv();
            if (lc && lc->decimal_point && lc->decimal_point[0] == ',') {
                activeLocale = loc;
                break;
            }
        }
    }

    ConfigMap cfg;
    cfg["hoverOpacity"] = ConfigValue::makeNumber(0.3);
    cfg["fadeDurationMs"] = ConfigValue::makeNumber(240.0);
    cfg["precise"] = ConfigValue::makeNumber(1.25);
    cfg["nanVal"] = ConfigValue::makeNumber(std::numeric_limits<double>::quiet_NaN());
    cfg["infVal"] = ConfigValue::makeNumber(std::numeric_limits<double>::infinity());

    std::string json = PluginSpec::serializeConfigJson(cfg);
    assert(json.find("0.3") != std::string::npos);
    assert(json.find("0,3") == std::string::npos);
    assert(json.find("1.25") != std::string::npos);
    assert(json.find("1,25") == std::string::npos);
    assert(json.find(":240") != std::string::npos);
    assert(json.find("\"nanVal\":0") != std::string::npos);
    assert(json.find("\"infVal\":0") != std::string::npos);

    skinjson::Value parsed;
    std::string perr;
    assert(skinjson::Parser(json).parseDocument(parsed, perr) && perr.empty());
    assert(std::fabs(parsed.get("hoverOpacity")->n - 0.3) < 1e-6);
    assert(std::fabs(parsed.get("precise")->n - 1.25) < 1e-6);

    // End-to-end saveState + loadState under comma-decimal locale
    std::string tmpDir = "/tmp/kurocat_plugin_locale_test_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    std::string idOut, err;
    assert(lib.importBytes(makeValidBundle("hover-transparent"), idOut, err, true));
    ConfigMap patch;
    patch["hoverOpacity"] = ConfigValue::makeNumber(0.35);
    assert(lib.patchConfig("hover-transparent", patch));

    // Read raw plugins-state.json and ensure no comma decimal leaked
    std::ifstream sf(tmpDir + "/plugins-state.json");
    std::ostringstream sbuf;
    sbuf << sf.rdbuf();
    std::string stateRaw = sbuf.str();
    assert(stateRaw.find("0.35") != std::string::npos);
    assert(stateRaw.find("0,35") == std::string::npos);

    PluginLibrary libReload;
    libReload.setDirectoryOverride(tmpDir);
    libReload.reload();
    assert(libReload.plugins.size() == 1);
    assert(std::fabs(libReload.configFor("hover-transparent").at("hoverOpacity").asNumber() - 0.35) < 1e-6);

    assert(libReload.remove("hover-transparent"));
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());

    std::setlocale(LC_NUMERIC, "C");
    if (activeLocale) {
        std::cout << "Verified P0 locale-independent float JSON under " << activeLocale << ".\n";
    }
}

static bool isValidUtf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if ((c & 0x80) == 0x00) len = 1;
        else if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        else return false;
        if (i + len > s.size()) return false;
        for (size_t k = 1; k < len; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += len;
    }
    return true;
}

static void testAuditP2AndP3Regressions() {
    std::string tmpDir = "/tmp/kurocat_plugin_p2_test_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    std::string idOut, err;

    // P2-4a: Idle static badge (caps-lock-indicator) must produce stable overlayVisualSignature
    std::string capsBundle = makeValidBundle(
        "caps-lock-indicator",
        R"(["events:capslock","overlay:render"])",
        "<div>caps</div>", "1", "",
        R"({"supported":true})",
        R"({"hideWhenOff":false,"badgePosition":"top-left","badgeStyle":"pill","accentColor":"#F59E0B"})",
        R"([
            {"key":"hideWhenOff","type":"boolean","label":"关闭时隐藏","labelEn":"Hide when off"},
            {"key":"badgePosition","type":"select","label":"位置","labelEn":"Pos","options":[
                {"value":"top-left","label":"左上","labelEn":"Top Left"},
                {"value":"top-right","label":"右上","labelEn":"Top Right"}
            ]},
            {"key":"badgeStyle","type":"select","label":"样式","labelEn":"Style","options":[
                {"value":"pill","label":"胶囊","labelEn":"Pill"},
                {"value":"keycap","label":"键帽","labelEn":"Keycap"}
            ]},
            {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"}
        ])"
    );
    assert(lib.importBytes(capsBundle, idOut, err, true));

    PluginRuntime rt;
    rt.syncWithLibrary(lib);
    rt.tick(1.0, 0.016f);
    assert(rt.overlay().showCapsBadge);
    uint64_t sig1 = rt.overlayVisualSignature();
    rt.tick(2.0, 0.016f);
    uint64_t sig2 = rt.overlayVisualSignature();
    assert(sig1 == sig2); // 0 FPS redraw when idle static badge has not changed

    rt.onCapsLock(true);
    rt.tick(2.1, 0.016f);
    uint64_t sig3 = rt.overlayVisualSignature();
    assert(sig3 != sig2); // Changes immediately when CapsLock flips

    // P2-4b: UTF-8 safe truncation for multi-byte CJK / Cyrillic app names
    std::string cjk = "代码编辑器超级长标题测试一二三四五六七八九十甲乙丙丁戊己庚辛";
    std::string cjkCut = PluginRuntime::utf8Truncate(cjk, 24);
    assert(isValidUtf8(cjkCut));
    assert(cjkCut.size() < cjk.size());
    std::string cyr = "Привет мир очень длинное название активного приложения";
    std::string cyrCut = PluginRuntime::utf8Truncate(cyr, 24);
    assert(isValidUtf8(cyrCut));
    assert(cyrCut.size() < cyr.size());

    // P2-4c: app-focus-mood clears lastAppName_ when disabled so re-enable re-fires pill
    std::string appBundle = makeValidBundle(
        "app-focus-mood",
        R"(["cat:visual-state","overlay:render"])",
        "<div>app</div>", "1", "",
        R"({"supported":false,"reason":"仅桌面端","reasonEn":"Desktop only","requiredNativeCapabilities":["os:active-window-process"]})",
        R"({"showBadge":true})",
        R"([{"key":"showBadge","type":"boolean","label":"显示","labelEn":"Show"}])"
    );
    assert(lib.importBytes(appBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onAppFocus(10.0, "Visual Studio Code", "code");
    rt.tick(10.1, 0.016f);
    assert(rt.overlay().showAppFocusPill);
    // Let toast expire (appFocusRemaining_ starts at 2.4s and decays by dt)
    for (int i = 0; i < 60; ++i) rt.tick(10.2 + i * 0.05, 0.05f);
    assert(!rt.overlay().showAppFocusPill);
    // Disable -> re-enable -> same app name must show pill again
    assert(lib.setEnabled("app-focus-mood", false));
    rt.syncWithLibrary(lib);
    assert(lib.setEnabled("app-focus-mood", true));
    rt.syncWithLibrary(lib);
    rt.onAppFocus(25.0, "Visual Studio Code", "code");
    rt.tick(25.1, 0.016f);
    assert(rt.overlay().showAppFocusPill);

    // P3-2: Manually copied file with non-matching filename is cleanly deleted by remove(id)
    assert(lib.remove("caps-lock-indicator"));
    assert(lib.remove("app-focus-mood"));
    std::string manualPath = tmpDir + "/my-custom-downloaded-name.kuroplugin";
    {
        std::ofstream mf(manualPath, std::ios::binary);
        mf << makeValidBundle("hover-transparent");
    }
    lib.reload();
    assert(lib.find("hover-transparent") != nullptr);
    assert(lib.remove("hover-transparent"));
    lib.reload();
    assert(lib.find("hover-transparent") == nullptr);
    std::ifstream checkGone(manualPath);
    assert(!checkGone.good());

    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testEngineHardeningAndAllSevenPlugins() {
    std::string tmpDir = "/tmp/kurocat_plugin_v181_test_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    PluginRuntime rt;
    std::string idOut, err;

    // 1. Pomodoro: paused duration refresh, cosmetic patch preserves pause progress, revision bump & persistence
    std::string pomoBundle = makeValidBundle(
        "pomodoro-timer",
        R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
        "<div>pomo</div>", "1", "\"interactiveOverlay\":true,",
        R"({"supported":true})",
        R"({"mode":"pomodoro","focusMinutes":25,"breakMinutes":5,"countdownMinutes":20,"accentColor":"#B45309","compact":false})",
        R"([
            {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
                {"value":"pomodoro","label":"番茄","labelEn":"Pomodoro"},
                {"value":"countdown","label":"倒计时","labelEn":"Countdown"},
                {"value":"stopwatch","label":"秒表","labelEn":"Stopwatch"}
            ]},
            {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
            {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
            {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Countdown","min":1,"max":720,"step":1},
            {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"},
            {"key":"compact","type":"boolean","label":"紧凑","labelEn":"Compact"}
        ])"
    );
    assert(lib.importBytes(pomoBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    assert(rt.pomodoroStatus() == PomoStatus::Idle);
    assert(std::fabs(rt.pomodoroRemainingSec() - 1500.0) < 1e-6);

    // Start, tick 10s, then pause
    rt.togglePomodoro();
    assert(rt.pomodoroStatus() == PomoStatus::Running);
    uint64_t revStart = rt.stateRevision("pomodoro-timer");
    assert(revStart >= 1);
    for (int i = 0; i < 100; ++i) rt.tick(1.0 + i * 0.1, 0.1f);
    rt.togglePomodoro();
    assert(rt.pomodoroStatus() == PomoStatus::Paused);
    double remWhenPaused = rt.pomodoroRemainingSec();
    assert(remWhenPaused < 1491.0 && remWhenPaused > 1488.0);

    // Cosmetic patch while paused MUST preserve remaining time
    ConfigMap cosmeticPatch;
    cosmeticPatch["accentColor"] = ConfigValue::makeString("#0EA5E9");
    cosmeticPatch["compact"] = ConfigValue::makeBool(true);
    assert(rt.patchPluginConfig(lib, "pomodoro-timer", cosmeticPatch));
    assert(rt.stateRevision("pomodoro-timer") > revStart);
    assert(rt.lastStateSync().pluginId == "pomodoro-timer" && rt.lastStateSync().configChanged);
    assert(std::fabs(rt.pomodoroRemainingSec() - remWhenPaused) < 1e-6);

    // Duration patch while paused MUST immediately refresh duration & remaining time!
    ConfigMap durPatch;
    durPatch["focusMinutes"] = ConfigValue::makeNumber(40.0);
    durPatch["breakMinutes"] = ConfigValue::makeNumber(10.0);
    durPatch["countdownMinutes"] = ConfigValue::makeNumber(15.0);
    uint64_t revBefore = rt.stateRevision("pomodoro-timer");
    assert(rt.patchPluginConfig(lib, "pomodoro-timer", durPatch));
    assert(rt.stateRevision("pomodoro-timer") == revBefore + 1);
    assert(std::fabs(rt.pomodoroDurationSec() - 2400.0) < 1e-6);
    assert(std::fabs(rt.pomodoroRemainingSec() - 2400.0) < 1e-6);

    // Persistence across fresh PluginLibrary + PluginRuntime restart
    PluginLibrary libReload;
    libReload.setDirectoryOverride(tmpDir);
    libReload.reload();
    PluginRuntime rtReload;
    rtReload.syncWithLibrary(libReload);
    assert(std::fabs(rtReload.pomodoroDurationSec() - 2400.0) < 1e-6);
    assert(std::fabs(rtReload.pomodoroRemainingSec() - 2400.0) < 1e-6);
    assert(std::fabs(libReload.configFor("pomodoro-timer").at("breakMinutes").asNumber() - 10.0) < 1e-6);
    assert(std::fabs(libReload.configFor("pomodoro-timer").at("countdownMinutes").asNumber() - 15.0) < 1e-6);

    // 2. CapsLock: signal gating + capsLockKnown + hideWhenOff/badgePosition/badgeStyle keys
    assert(!rt.needsCapsSignal());
    std::string capsBundle = makeValidBundle(
        "caps-lock-indicator",
        R"(["events:capslock","overlay:render"])",
        "<div>caps</div>", "1", "",
        R"({"supported":true})",
        R"({"hideWhenOff":true,"badgePosition":"top-right","badgeStyle":"pill","accentColor":"#F59E0B"})",
        R"([
            {"key":"hideWhenOff","type":"boolean","label":"关闭时隐藏","labelEn":"Hide when off"},
            {"key":"badgePosition","type":"select","label":"位置","labelEn":"Pos","options":[
                {"value":"top-left","label":"左上","labelEn":"Top Left"},
                {"value":"top-right","label":"右上","labelEn":"Top Right"}
            ]},
            {"key":"badgeStyle","type":"select","label":"样式","labelEn":"Style","options":[
                {"value":"pill","label":"胶囊","labelEn":"Pill"},
                {"value":"keycap","label":"键帽","labelEn":"Keycap"}
            ]},
            {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"}
        ])"
    );
    assert(lib.importBytes(capsBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    assert(rt.needsCapsSignal());
    assert(!rt.capsLockKnown());
    rt.onCapsLock(false);
    assert(rt.capsLockKnown() && !rt.capsLockActive());
    rt.tick(1.0, 0.016f);
    assert(!rt.overlay().showCapsBadge); // hideWhenOff == true
    rt.onCapsLock(true);
    rt.tick(1.1, 0.016f);
    assert(rt.overlay().showCapsBadge && rt.overlay().capsActive);
    assert(rt.overlay().capsPosition == "top-right" && rt.overlay().capsStyle == "pill");

    // 3. app-focus-mood: strict native capability gating + Normal mood on browser/other + showBadge=false
    assert(!rt.needsAppFocusSignal());
    std::string unauthAppBundle = makeValidBundle(
        "app-focus-mood",
        R"(["cat:visual-state","overlay:render"])",
        "<div>app</div>", "1", "",
        R"({"supported":true})",
        R"({"showBadge":true})",
        R"([{"key":"showBadge","type":"boolean","label":"显示","labelEn":"Show"}])"
    );
    assert(lib.importBytes(unauthAppBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    assert(!rt.needsAppFocusSignal()); // webPreview.supported=true has NO native capability -> gated off!

    std::string authAppBundle = makeValidBundle(
        "app-focus-mood",
        R"(["cat:visual-state","overlay:render"])",
        "<div>app</div>", "1", "",
        R"({"supported":false,"reason":"仅桌面端","reasonEn":"Desktop only","requiredNativeCapabilities":["os:active-window-process"]})",
        R"({"showBadge":false})",
        R"([{"key":"showBadge","type":"boolean","label":"显示","labelEn":"Show"}])"
    );
    assert(lib.importBytes(authAppBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    assert(rt.needsAppFocusSignal());
    // Upgrade preserved previous showBadge=true; now patch showBadge=false via patchPluginConfig
    assert(lib.configFor("app-focus-mood").at("showBadge").asBool() == true);
    ConfigMap hideBadgePatch;
    hideBadgePatch["showBadge"] = ConfigValue::makeBool(false);
    assert(rt.patchPluginConfig(lib, "app-focus-mood", hideBadgePatch));
    rt.onAppFocus(2.0, "Xcode");
    rt.tick(2.1, 0.016f);
    assert(rt.visual().mood == Mood::Focused);
    assert(!rt.overlay().showAppFocusPill); // showBadge == false respected!
    rt.onAppFocus(3.0, "Figma");
    rt.tick(3.1, 0.016f);
    assert(rt.visual().mood == Mood::Happy);
    rt.onAppFocus(4.0, "Safari");
    rt.tick(4.1, 0.016f);
    assert(rt.visual().mood == Mood::Normal); // browser/other restores calm neutral mood!

    // 4. hover-transparent: restoreDelayMs=0 at nowSec=0.0 restores cleanly + hasActiveAnimation settles to false
    std::string hoverBundle = makeValidBundle(
        "hover-transparent",
        R"(["events:hover","cat:visual-state","overlay:render"])",
        "<div>hover</div>", "1", "",
        R"({"supported":true})",
        R"({"hoverOpacity":0.3,"restoreDelayMs":0,"transitionMs":100,"showIndicator":true})",
        R"([
            {"key":"hoverOpacity","type":"number","label":"透明度","labelEn":"Opacity","min":0.15,"max":0.85,"step":0.05},
            {"key":"restoreDelayMs","type":"number","label":"延迟","labelEn":"Delay","min":0,"max":800,"step":10},
            {"key":"transitionMs","type":"number","label":"过渡","labelEn":"Transition","min":60,"max":800,"step":10},
            {"key":"showIndicator","type":"boolean","label":"显示","labelEn":"Show"}
        ])"
    );
    assert(lib.importBytes(hoverBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onHover(0.0, true, false);
    assert(rt.hasActiveAnimation());
    for (int i = 0; i < 40; ++i) rt.tick(0.0, 0.02f);
    assert(rt.visual().opacity < 0.35f);
    // Leave at nowSec == 0.0 with restoreDelayMs == 0 -> must restore to 1.0f!
    rt.onHover(0.0, false, false);
    for (int i = 0; i < 60; ++i) rt.tick(0.0, 0.02f);
    assert(std::fabs(rt.visual().opacity - 1.0f) < 1e-4f);

    // 5. typing-combo-fx disable clears beat timestamps (no stale KPM on re-enable)
    std::string comboBundle = makeValidBundle(
        "typing-combo-fx",
        R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
        "<div>combo</div>", "1", "",
        R"({"supported":true})",
        R"({"comboTimeoutSec":3,"particleCount":8,"showComboCounter":true,"showKpm":true})",
        R"([
            {"key":"comboTimeoutSec","type":"number","label":"超时","labelEn":"Timeout","min":1.5,"max":6,"step":0.5},
            {"key":"particleCount","type":"number","label":"粒子","labelEn":"Particles","min":4,"max":24,"step":1},
            {"key":"showComboCounter","type":"boolean","label":"连击","labelEn":"Combo"},
            {"key":"showKpm","type":"boolean","label":"KPM","labelEn":"KPM"}
        ])"
    );
    assert(lib.importBytes(comboBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onTypingBeat(10.0, true, false);
    rt.onTypingBeat(10.1, false, false);
    rt.tick(10.2, 0.016f);
    assert(rt.overlay().showComboPill && rt.overlay().comboCount == 2 && rt.overlay().kpm > 0);
    assert(lib.setEnabled("typing-combo-fx", false));
    rt.syncWithLibrary(lib);
    assert(lib.setEnabled("typing-combo-fx", true));
    rt.syncWithLibrary(lib);
    rt.tick(10.5, 0.016f);
    assert(!rt.overlay().showComboPill && rt.overlay().comboCount == 0 && rt.overlay().kpm == 0);

    // 6. skin-swap-theater disable mid-sparkle clears orphaned particles
    assert(lib.setEnabled("typing-combo-fx", false));
    std::string theaterBundle = makeValidBundle(
        "skin-swap-theater",
        R"(["events:skin-swap","cat:visual-state","overlay:render"])",
        "<div>theater</div>", "1", "",
        R"({"supported":true})",
        R"({"transitionStyle":"sparkle","durationSec":4,"bubbleTheme":"warm"})",
        R"([
            {"key":"transitionStyle","type":"select","label":"转场","labelEn":"Style","options":[
                {"value":"curtain","label":"幕布","labelEn":"Curtain"},
                {"value":"sparkle","label":"星光","labelEn":"Sparkle"},
                {"value":"pop","label":"弹跳","labelEn":"Pop"}
            ]},
            {"key":"durationSec","type":"number","label":"时长","labelEn":"Duration","min":2,"max":8,"step":1},
            {"key":"bubbleTheme","type":"select","label":"主题","labelEn":"Theme","options":[
                {"value":"warm","label":"暖","labelEn":"Warm"},
                {"value":"dark","label":"暗","labelEn":"Dark"}
            ]}
        ])"
    );
    assert(lib.importBytes(theaterBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onSkinSwap(20.0, "Black", "Tabby");
    rt.tick(20.1, 0.016f);
    assert(rt.overlay().showTheaterBubble && !rt.overlay().particles.empty());
    assert(lib.setEnabled("skin-swap-theater", false));
    rt.syncWithLibrary(lib);
    rt.tick(20.2, 0.016f);
    assert(!rt.overlay().showTheaterBubble && rt.overlay().particles.empty());

    // Cleanup
    lib.remove("pomodoro-timer");
    lib.remove("caps-lock-indicator");
    lib.remove("app-focus-mood");
    lib.remove("hover-transparent");
    lib.remove("typing-combo-fx");
    lib.remove("skin-swap-theater");
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testCaseInsensitiveUpgradeAndSameFileProtection() {
    std::string tmpDir = "/tmp/kurocat_plugin_case_test_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    assert(mkdir(tmpDir.c_str(), 0755) == 0);

    // 1. Direct isSameUnderlyingFile checks (same path, distinct files, missing file, hardlink)
    std::string fA = tmpDir + "/fileA.bin";
    std::string fB = tmpDir + "/fileB.bin";
    std::string fLink = tmpDir + "/fileA_hardlink.bin";
    { std::ofstream a(fA, std::ios::binary); a << "alpha"; }
    { std::ofstream b(fB, std::ios::binary); b << "beta"; }
    assert(PluginLibrary::isSameUnderlyingFile(fA, fA));
    assert(!PluginLibrary::isSameUnderlyingFile(fA, fB));
    assert(!PluginLibrary::isSameUnderlyingFile(fA, tmpDir + "/does-not-exist.bin"));
    if (link(fA.c_str(), fLink.c_str()) == 0) {
        assert(PluginLibrary::isSameUnderlyingFile(fA, fLink));
        unlink(fLink.c_str());
    }
    std::remove(fA.c_str());
    std::remove(fB.c_str());

    // 2. Case-only filename upgrade (e.g. Hover-Transparent.kuroplugin -> hover-transparent.kuroplugin)
    // On case-insensitive APFS/NTFS, deleting the old path without checking underlying file identity
    // would delete the freshly written canonical file.
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    std::string v1Bundle = makeValidBundle("hover-transparent");
    std::string v1UpperPath = tmpDir + "/Hover-Transparent.kuroplugin";
    {
        std::ofstream mf(v1UpperPath, std::ios::binary);
        mf << v1Bundle;
    }
    lib.reload();
    assert(lib.find("hover-transparent") != nullptr);
    ConfigMap customPatch;
    customPatch["hoverOpacity"] = ConfigValue::makeNumber(0.25);
    assert(lib.patchConfig("hover-transparent", customPatch));

    // Upgrade to v1.2.0
    std::string v2Bundle = v1Bundle;
    size_t vpos = v2Bundle.find("\"version\":\"1.1.0\"");
    assert(vpos != std::string::npos);
    v2Bundle.replace(vpos, 17, "\"version\":\"1.2.0\"");

    PluginImportOutcome out;
    assert(lib.importBytesEx(v2Bundle, out, true));
    assert(out.ok && out.action == PluginImportAction::Updated);
    assert(out.previousVersion == "1.1.0" && out.newVersion == "1.2.0");

    // Verify canonical file survived intact on disk and reloads cleanly with preserved config!
    PluginLibrary libReload;
    libReload.setDirectoryOverride(tmpDir);
    libReload.reload();
    const InstalledPlugin* upgraded = libReload.find("hover-transparent");
    assert(upgraded != nullptr);
    assert(upgraded->spec.manifest.version == "1.2.0");
    assert(upgraded->enabled);
    assert(std::fabs(upgraded->config.at("hoverOpacity").asNumber() - 0.25) < 1e-6);
    {
        std::ifstream canonicalCheck(tmpDir + "/hover-transparent.kuroplugin", std::ios::binary);
        assert(canonicalCheck.good());
    }

    // 3. Distinct custom filename duplicate (different file) IS cleaned up on upgrade
    assert(libReload.remove("hover-transparent"));
    std::string customNamePath = tmpDir + "/downloaded-copy.kuroplugin";
    {
        std::ofstream mf(customNamePath, std::ios::binary);
        mf << v1Bundle;
    }
    libReload.reload();
    assert(libReload.find("hover-transparent") != nullptr);
    PluginImportOutcome out2;
    assert(libReload.importBytesEx(v2Bundle, out2, true));
    assert(out2.ok && out2.action == PluginImportAction::Updated);
    {
        std::ifstream staleCheck(customNamePath);
        assert(!staleCheck.good());
        std::ifstream canonicalCheck(tmpDir + "/hover-transparent.kuroplugin");
        assert(canonicalCheck.good());
    }

    assert(libReload.remove("hover-transparent"));
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testLinuxPasswordFocusWindowDedupAndRequery() {
    using namespace kuro_focus;

    // 0. Verify ATSPI_STATE_FOCUSED (bit 12) bitset decoding matches at-spi2-core wire layout ("au")
    static_assert(PasswordFocusState::FocusedStateBit == 12, "ATSPI_STATE_FOCUSED must be bit 12");
    {
        const uint32_t focusedWords[2] = { 1u << 12, 0u };
        const uint32_t unfocusedWords[2] = { 0x0FFFu, 0xFFFFFFFFu };
        const uint32_t hiBitWords[2] = { 0u, 1u << 5 }; // bit 37
        assert(PasswordFocusState::stateBitSetContains(focusedWords, 2, PasswordFocusState::FocusedStateBit));
        assert(!PasswordFocusState::stateBitSetContains(unfocusedWords, 2, PasswordFocusState::FocusedStateBit));
        assert(PasswordFocusState::stateBitSetContains(hiBitWords, 2, 37));
        assert(!PasswordFocusState::stateBitSetContains(hiBitWords, 2, PasswordFocusState::FocusedStateBit));
        assert(!PasswordFocusState::stateBitSetContains(focusedWords, 1, 37));
        assert(!PasswordFocusState::stateBitSetContains(nullptr, 2, PasswordFocusState::FocusedStateBit));
        assert(!PasswordFocusState::stateBitSetContains(focusedWords, 0, PasswordFocusState::FocusedStateBit));
    }

    PasswordFocusState st;

    // 1. Seed initial active window W100 without disrupting state
    st.seedActiveWindow(100);
    assert(st.hasActiveWindow() && st.lastActiveWindow() == 100);

    // 2. Focus enters password box in W100; async GetRole is in-flight (pending_ == true)
    unsigned gen1 = st.onFocusGained(":1.50", "/org/a11y/pw1");
    assert(st.isPending() && st.suppressKeyVisuals() && !st.isPassword() && !st.isVerifying());

    // 3. Duplicate / late _NET_ACTIVE_WINDOW PropertyNotify for the SAME window W100 -> IGNORED!
    unsigned vGen = 0;
    assert(st.onActiveWindowChanged(100, &vGen) == WindowChangeAction::Ignored);
    assert(st.isPending() && st.generation() == gen1 && !st.isVerifying());
    // In-flight GetRole reply now arrives and confirms password role
    assert(st.onRoleResult(gen1, PasswordFocusState::PasswordTextRole));
    assert(st.isPassword() && st.isRoleConfirmed() && !st.isPending() && !st.isVerifying());

    // 4. Another duplicate PropertyNotify for W100 does NOT disturb confirmed password state
    assert(st.onActiveWindowChanged(100, &vGen) == WindowChangeAction::Ignored);
    assert(st.isPassword() && !st.isVerifying() && st.generation() == gen1);

    // 5. Late _NET_ACTIVE_WINDOW(200) after GetRole=40 already confirmed:
    //    protection MUST NOT drop during verification, and Focused keeps it active!
    unsigned genLate = st.onFocusGained(":1.60", "/org/a11y/pw_late");
    assert(st.onRoleResult(genLate, PasswordFocusState::PasswordTextRole));
    assert(st.isPassword() && st.suppressKeyVisuals() && !st.isPending());

    unsigned verifyGenLate = 0;
    assert(st.onActiveWindowChanged(200, &verifyGenLate) == WindowChangeAction::VerifyFocus);
    assert(verifyGenLate > genLate);
    assert(st.isPassword() && st.suppressKeyVisuals() && st.isVerifying());
    // Duplicate same-window W200 notification while verifying is ignored without bumping generation
    assert(st.onActiveWindowChanged(200, &vGen) == WindowChangeAction::Ignored);
    assert(st.isVerifying() && st.generation() == verifyGenLate);

    unsigned nextGen = 0;
    assert(st.onVerifyStateResult(verifyGenLate, VerifyStateOutcome::Focused, &nextGen) == VerifyNextAction::None);
    assert(st.isPassword() && st.suppressKeyVisuals() && !st.isVerifying() && !st.isPending());

    // 6. Explicit NotFocused (genuine switch away to non-AT-SPI window W300 e.g. xterm):
    //    clears protection and target immediately!
    unsigned verifyGenXterm = 0;
    assert(st.onActiveWindowChanged(300, &verifyGenXterm) == WindowChangeAction::VerifyFocus);
    assert(st.isPassword() && st.suppressKeyVisuals() && st.isVerifying());
    assert(st.onVerifyStateResult(verifyGenXterm, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(!st.isPassword() && !st.suppressKeyVisuals() && !st.isPending() && !st.isVerifying());
    assert(st.sender().empty() && st.path().empty());
    assert(st.lastActiveWindow() == 300);

    // 7. GetState Failed (300ms timeout / malformed reply) MUST NOT clear password protection or target!
    //    Schedules bounded retry under a fresh generation and recovers on Focused OR clears on NotFocused.
    unsigned genTimeout = st.onFocusGained(":1.61", "/org/a11y/pw_timeout");
    assert(st.onRoleResult(genTimeout, PasswordFocusState::PasswordTextRole));
    unsigned vGenTimeout = 0;
    assert(st.onActiveWindowChanged(310, &vGenTimeout) == WindowChangeAction::VerifyFocus);

    unsigned retryGen1 = 0;
    assert(st.onVerifyStateResult(vGenTimeout, VerifyStateOutcome::Failed, &retryGen1) == VerifyNextAction::RetryState);
    assert(retryGen1 > vGenTimeout && st.verifyRetries() == 1);
    assert(st.isPassword() && st.suppressKeyVisuals() && st.isVerifying());
    assert(st.sender() == ":1.61" && st.path() == "/org/a11y/pw_timeout");
    assert(st.shouldRunScheduledVerifyRetry(retryGen1));
    assert(!st.shouldRunScheduledVerifyRetry(vGenTimeout)); // old generation rejected

    // Retry succeeds with Focused -> confirmed protection retained, verifyRetries reset
    assert(st.onVerifyStateResult(retryGen1, VerifyStateOutcome::Focused, &nextGen) == VerifyNextAction::None);
    assert(st.isPassword() && st.suppressKeyVisuals() && !st.isVerifying() && st.verifyRetries() == 0);

    // Retry recovers with NotFocused -> clears cleanly
    unsigned vGenTimeout2 = 0;
    assert(st.onActiveWindowChanged(320, &vGenTimeout2) == WindowChangeAction::VerifyFocus);
    unsigned retryGen2 = 0;
    assert(st.onVerifyStateResult(vGenTimeout2, VerifyStateOutcome::Failed, &retryGen2) == VerifyNextAction::RetryState);
    assert(st.shouldRunScheduledVerifyRetry(retryGen2));
    assert(st.onVerifyStateResult(retryGen2, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(!st.isPassword() && !st.suppressKeyVisuals() && st.sender().empty());

    // 8. Bounded retry exhaustion on confirmed password field preserves protection & target;
    //    subsequent window switch resets verifyRetries and TargetGone clears immediately!
    unsigned genBound = st.onFocusGained(":1.62", "/org/a11y/pw_bound");
    assert(st.onRoleResult(genBound, PasswordFocusState::PasswordTextRole));
    unsigned curGen = 0;
    assert(st.onActiveWindowChanged(330, &curGen) == WindowChangeAction::VerifyFocus);
    for (unsigned i = 0; i < PasswordFocusState::MaxRetries; ++i) {
        unsigned rGen = 0;
        assert(st.onVerifyStateResult(curGen, VerifyStateOutcome::Failed, &rGen) == VerifyNextAction::RetryState);
        assert(rGen > curGen && st.verifyRetries() == i + 1);
        assert(st.isPassword() && st.isVerifying() && st.shouldRunScheduledVerifyRetry(rGen));
        curGen = rGen;
    }
    // Attempt MaxRetries + 1 fails -> bounded stop (None), but confirmed password & target are PRESERVED!
    assert(st.onVerifyStateResult(curGen, VerifyStateOutcome::Failed, &nextGen) == VerifyNextAction::None);
    assert(st.isPassword() && st.suppressKeyVisuals() && !st.isVerifying());
    assert(st.sender() == ":1.62" && st.path() == "/org/a11y/pw_bound");

    // Next window change resets verifyRetries_ to 0 and triggers fresh VerifyFocus; TargetGone clears immediately!
    unsigned vGenGone = 0;
    assert(st.onActiveWindowChanged(340, &vGenGone) == WindowChangeAction::VerifyFocus);
    assert(st.verifyRetries() == 0 && st.isVerifying());
    assert(st.onVerifyStateResult(vGenGone, VerifyStateOutcome::TargetGone, &nextGen) == VerifyNextAction::None);
    assert(!st.isPassword() && !st.suppressKeyVisuals() && !st.isVerifying() && st.sender().empty());

    // 9. GetRole failure does NOT fabricate role=0:
    //    (a) New focus: transient GetRole failure retries with generation guard and recovers on valid role 40.
    unsigned genRoleRetry = st.onFocusGained(":1.65", "/org/a11y/pw_role_retry");
    unsigned roleRetry1 = 0;
    assert(st.onRoleFailed(genRoleRetry, /*targetGone=*/false, &roleRetry1) == RoleFailureAction::RetryRole);
    assert(roleRetry1 > genRoleRetry && st.roleRetries() == 1 && st.isPending() && st.suppressKeyVisuals());
    assert(st.shouldRunScheduledRoleRetry(roleRetry1) && !st.shouldRunScheduledRoleRetry(genRoleRetry));
    assert(!st.onRoleResult(genRoleRetry, PasswordFocusState::PasswordTextRole)); // stale role reply rejected
    assert(st.onRoleResult(roleRetry1, PasswordFocusState::PasswordTextRole));
    assert(st.isPassword() && st.isRoleConfirmed() && !st.isPending() && st.roleRetries() == 0);

    //    (b) Re-focus on SAME already-confirmed password box: exhausting GetRole retries stops retrying
    //        and preserves confirmed password protection (never overwrites with role=0!).
    unsigned genRefocus = st.onFocusGained(":1.65", "/org/a11y/pw_role_retry");
    assert(st.isPassword() && st.isRoleConfirmed() && st.isPending());
    unsigned curRoleGen = genRefocus;
    for (unsigned i = 0; i < PasswordFocusState::MaxRetries; ++i) {
        unsigned rGen = 0;
        assert(st.onRoleFailed(curRoleGen, /*targetGone=*/false, &rGen) == RoleFailureAction::RetryRole);
        assert(rGen > curRoleGen && st.roleRetries() == i + 1 && st.isPassword() && st.isPending());
        curRoleGen = rGen;
    }
    assert(st.onRoleFailed(curRoleGen, /*targetGone=*/false, &nextGen) == RoleFailureAction::None);
    assert(st.isPassword() && st.suppressKeyVisuals() && !st.isPending());
    assert(st.sender() == ":1.65" && st.path() == "/org/a11y/pw_role_retry");

    //    (c) Unconfirmed new focus exhausting GetRole retries clears cleanly (no permanent key suppression),
    //        and targetGone clears immediately without retrying.
    unsigned genUnconf = st.onFocusGained(":1.66", "/org/a11y/unconf");
    assert(!st.isPassword() && !st.isRoleConfirmed() && st.isPending());
    unsigned curUnconfGen = genUnconf;
    for (unsigned i = 0; i < PasswordFocusState::MaxRetries; ++i) {
        unsigned rGen = 0;
        assert(st.onRoleFailed(curUnconfGen, /*targetGone=*/false, &rGen) == RoleFailureAction::RetryRole);
        curUnconfGen = rGen;
    }
    assert(st.onRoleFailed(curUnconfGen, /*targetGone=*/false, &nextGen) == RoleFailureAction::None);
    assert(!st.isPassword() && !st.isPending() && !st.suppressKeyVisuals() && st.sender().empty());

    unsigned genGoneRole = st.onFocusGained(":1.67", "/org/a11y/gone_role");
    assert(st.onRoleFailed(genGoneRole, /*targetGone=*/true, &nextGen) == RoleFailureAction::None);
    assert(!st.isPassword() && !st.isPending() && !st.suppressKeyVisuals() && st.sender().empty());

    // 10. Race: AT-SPI focus arrives BEFORE X11 _NET_ACTIVE_WINDOW while GetRole is STILL in-flight.
    //     VerifyFocus checks GetState first; stale GetRole is rejected; Focused chains GetRole (with retry support).
    unsigned genInFlight = st.onFocusGained(":1.77", "/org/a11y/pw2");
    assert(st.isPending() && st.suppressKeyVisuals() && !st.isRoleConfirmed());
    unsigned verifyGenInFlight = 0;
    assert(st.onActiveWindowChanged(400, &verifyGenInFlight) == WindowChangeAction::VerifyFocus);
    assert(verifyGenInFlight > genInFlight && st.isVerifying() && st.suppressKeyVisuals());
    // Stale GetRole from old generation is discarded
    assert(!st.onRoleResult(genInFlight, PasswordFocusState::PasswordTextRole));
    assert(st.onRoleFailed(genInFlight, false, &nextGen) == RoleFailureAction::None);
    assert(!st.isPassword() && st.isVerifying());
    // Authoritative GetState reports still focused -> requests chained GetRole under chainedRoleGen
    unsigned chainedRoleGen = 0;
    assert(st.onVerifyStateResult(verifyGenInFlight, VerifyStateOutcome::Focused, &chainedRoleGen) ==
           VerifyNextAction::QueryRole);
    assert(chainedRoleGen == verifyGenInFlight && !st.isVerifying() && st.isPending() && st.suppressKeyVisuals());
    // Chained GetRole times out once, retries, then succeeds with PasswordTextRole!
    unsigned chainedRetryGen = 0;
    assert(st.onRoleFailed(chainedRoleGen, false, &chainedRetryGen) == RoleFailureAction::RetryRole);
    assert(st.shouldRunScheduledRoleRetry(chainedRetryGen));
    assert(st.onRoleResult(chainedRetryGen, PasswordFocusState::PasswordTextRole));
    assert(st.isPassword() && st.isRoleConfirmed() && !st.isPending() && !st.isVerifying());

    // 11. Stale scheduled retries MUST be rejected after window change / focus gain / focus loss / deactivate / owner vanish
    //     (a) Stale scheduled VerifyFocus retry invalidated by onActiveWindowChanged
    unsigned vGen500 = 0;
    assert(st.onActiveWindowChanged(500, &vGen500) == WindowChangeAction::VerifyFocus);
    unsigned staleRetry500 = 0;
    assert(st.onVerifyStateResult(vGen500, VerifyStateOutcome::Failed, &staleRetry500) == VerifyNextAction::RetryState);
    assert(st.shouldRunScheduledVerifyRetry(staleRetry500));

    unsigned vGen600 = 0;
    assert(st.onActiveWindowChanged(600, &vGen600) == WindowChangeAction::VerifyFocus);
    assert(vGen600 > staleRetry500);
    // Scheduled retry timer for W500 fires late -> rejected!
    assert(!st.shouldRunScheduledVerifyRetry(staleRetry500));
    assert(st.onVerifyStateResult(staleRetry500, VerifyStateOutcome::Focused, &nextGen) == VerifyNextAction::None);
    assert(st.onVerifyStateResult(staleRetry500, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(st.isVerifying() && st.isPassword());
    // Fresh GetState(vGen600, NotFocused) clears cleanly
    assert(st.onVerifyStateResult(vGen600, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(!st.isPassword() && !st.suppressKeyVisuals() && !st.isVerifying());

    //     (b) Stale scheduled VerifyFocus retry invalidated by onFocusGained
    unsigned genPw = st.onFocusGained(":1.88", "/org/a11y/pw3");
    assert(st.onRoleResult(genPw, PasswordFocusState::PasswordTextRole));
    unsigned vGenStale = 0;
    assert(st.onActiveWindowChanged(700, &vGenStale) == WindowChangeAction::VerifyFocus);
    unsigned staleRetry700 = 0;
    assert(st.onVerifyStateResult(vGenStale, VerifyStateOutcome::Failed, &staleRetry700) == VerifyNextAction::RetryState);
    // User focuses normal text entry before staleRetry700 timer fires
    unsigned genNormal = st.onFocusGained(":1.90", "/org/a11y/normal_entry");
    assert(!st.shouldRunScheduledVerifyRetry(staleRetry700));
    assert(st.onVerifyStateResult(staleRetry700, VerifyStateOutcome::Focused, &nextGen) == VerifyNextAction::None);
    assert(st.onVerifyStateResult(staleRetry700, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(st.onRoleResult(genNormal, /*ATSPI_ROLE_TEXT=*/52));
    assert(!st.isPassword() && !st.isPending() && !st.suppressKeyVisuals());
    // Switching away from non-password field returns Cleared without unnecessary GetState IPC
    assert(st.onActiveWindowChanged(800, &vGen) == WindowChangeAction::Cleared);
    assert(!st.isPassword() && !st.isVerifying() && st.sender().empty());

    //     (c) Stale scheduled retries invalidated by onFocusLost / onWindowDeactivate / onOwnerVanished
    unsigned gen4 = st.onFocusGained(":1.99", "/org/a11y/pw4");
    assert(st.onRoleResult(gen4, PasswordFocusState::PasswordTextRole));
    unsigned vGenLost = 0;
    assert(st.onActiveWindowChanged(900, &vGenLost) == WindowChangeAction::VerifyFocus);
    unsigned staleRetryLost = 0;
    assert(st.onVerifyStateResult(vGenLost, VerifyStateOutcome::Failed, &staleRetryLost) == VerifyNextAction::RetryState);
    st.onFocusLost(":1.99", "/org/a11y/pw4");
    assert(!st.isPassword() && !st.isPending() && !st.isVerifying());
    assert(!st.shouldRunScheduledVerifyRetry(staleRetryLost));
    assert(st.onVerifyStateResult(staleRetryLost, VerifyStateOutcome::Focused, &nextGen) == VerifyNextAction::None);

    unsigned gen5 = st.onFocusGained(":1.100", "/org/a11y/pw5");
    unsigned staleRoleDeact = 0;
    assert(st.onRoleFailed(gen5, false, &staleRoleDeact) == RoleFailureAction::RetryRole);
    assert(st.shouldRunScheduledRoleRetry(staleRoleDeact));
    st.onWindowDeactivate(":1.100");
    assert(!st.isPassword() && !st.isPending() && !st.shouldRunScheduledRoleRetry(staleRoleDeact));

    unsigned gen6 = st.onFocusGained(":1.101", "/org/a11y/pw6");
    unsigned staleRoleVanish = 0;
    assert(st.onRoleFailed(gen6, false, &staleRoleVanish) == RoleFailureAction::RetryRole);
    st.onOwnerVanished(":1.101");
    assert(!st.isPassword() && !st.isPending() && !st.shouldRunScheduledRoleRetry(staleRoleVanish));

    // 12. Unseeded active window tracking (e.g. startup or after hook reset):
    //     - idle -> first window notification is Ignored (captures baseline)
    //     - active password target -> first window notification triggers VerifyFocus so switch to xterm clears
    st.resetActiveWindowTracking();
    assert(!st.hasActiveWindow());
    assert(st.onActiveWindowChanged(1000, &vGen) == WindowChangeAction::Ignored);
    assert(st.hasActiveWindow() && st.lastActiveWindow() == 1000);

    st.resetActiveWindowTracking();
    unsigned gen7 = st.onFocusGained(":1.102", "/org/a11y/pw7");
    assert(st.onRoleResult(gen7, PasswordFocusState::PasswordTextRole));
    unsigned vGenUnseeded = 0;
    assert(st.onActiveWindowChanged(1100, &vGenUnseeded) == WindowChangeAction::VerifyFocus);
    assert(st.isPassword() && st.isVerifying());
    assert(st.onVerifyStateResult(vGenUnseeded, VerifyStateOutcome::NotFocused, &nextGen) == VerifyNextAction::None);
    assert(!st.isPassword() && !st.suppressKeyVisuals());
}

static void testPomodoroDrawerWheelAndPersistence() {
    std::string tmpDir = "/tmp/kurocat_plugin_pomo_test_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    std::string idOut, err;

    std::string pomoBundle = makeValidBundle(
        "pomodoro-timer",
        R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
        "<div>pomo</div>", "1", "\"interactiveOverlay\":true,",
        R"({"supported":true})",
        R"({"mode":"pomodoro","focusMinutes":25,"breakMinutes":5,"countdownMinutes":25,"position":"top-right","compact":false,"accentColor":"#B45309"})",
        R"([
            {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
                {"value":"pomodoro","label":"番茄钟","labelEn":"Pomodoro"},
                {"value":"countdown","label":"倒计时","labelEn":"Countdown"},
                {"value":"stopwatch","label":"秒表","labelEn":"Stopwatch"}
            ]},
            {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
            {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
            {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Countdown","min":1,"max":720,"step":1},
            {"key":"position","type":"select","label":"位置","labelEn":"Position","options":[
                {"value":"top-left","label":"左上","labelEn":"Top Left"},
                {"value":"top-right","label":"右上","labelEn":"Top Right"},
                {"value":"bottom-left","label":"左下","labelEn":"Bottom Left"},
                {"value":"bottom-right","label":"右下","labelEn":"Bottom Right"}
            ]},
            {"key":"compact","type":"boolean","label":"紧凑","labelEn":"Compact"},
            {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"}
        ])"
    );
    assert(lib.importBytes(pomoBundle, idOut, err, true));

    PluginRuntime rt;
    rt.syncWithLibrary(lib);
    rt.tick(1.0, 0.016f);
    assert(rt.overlay().showPomodoro);
    assert(rt.overlay().pomodoroMode == "pomodoro");
    assert(rt.overlay().pomodoroTimeText == "25:00");
    assert(!rt.overlay().pomodoroDrawerOpen);

    // Static idle signature must remain identical across ticks (0 FPS redraw)
    uint64_t idleSig1 = rt.overlayVisualSignature();
    rt.tick(2.0, 0.016f);
    uint64_t idleSig2 = rt.overlayVisualSignature();
    assert(idleSig1 == idleSig2);

    // Click time text -> opens inline time adjustment drawer below top-right card
    auto cx = [](const RectF& r) { return r.x + r.w * 0.5f; };
    auto cy = [](const RectF& r) { return r.y + r.h * 0.5f; };
    assert(rt.handleClick(cx(rt.overlay().pomodoroTimeBtn), cy(rt.overlay().pomodoroTimeBtn), &lib));
    rt.tick(2.1, 0.016f);
    assert(rt.overlay().pomodoroDrawerOpen);
    assert(rt.overlayVisualSignature() != idleSig2);
    const auto& db = rt.overlay().pomodoroDrawerBounds;
    assert(db.y >= rt.overlay().pomodoroBounds.y + rt.overlay().pomodoroBounds.h);
    assert(db.x >= 0.0f && db.x + db.w <= 360.0f && db.y >= 0.0f && db.y + db.h <= 320.0f);
    assert(rt.hitTestInteractive(cx(db), cy(db)));

    // Preset click: 45m (index 2) -> updates timer and persists to PluginLibrary
    assert(rt.overlay().pomodoroPresets[2] == 45);
    assert(rt.handleClick(cx(rt.overlay().pomodoroPresetBtns[2]), cy(rt.overlay().pomodoroPresetBtns[2]), &lib));
    rt.tick(2.2, 0.016f);
    assert(rt.overlay().pomodoroEditMinutes == 45);
    assert(rt.overlay().pomodoroTimeText == "45:00");
    assert(std::fabs(lib.configFor("pomodoro-timer").at("focusMinutes").asNumber() - 45.0) < 1e-6);

    // +5m and -5m buttons
    assert(rt.handleClick(cx(rt.overlay().pomodoroPlusBtn), cy(rt.overlay().pomodoroPlusBtn), &lib));
    rt.tick(2.3, 0.016f);
    assert(rt.overlay().pomodoroEditMinutes == 50);
    assert(rt.overlay().pomodoroTimeText == "50:00");
    assert(rt.handleClick(cx(rt.overlay().pomodoroMinusBtn), cy(rt.overlay().pomodoroMinusBtn), &lib));
    rt.tick(2.4, 0.016f);
    assert(rt.overlay().pomodoroEditMinutes == 45);
    assert(rt.overlay().pomodoroTimeText == "45:00");

    // Toggle focus/break editor pill in drawer -> edits breakMinutes without disrupting focus display
    assert(rt.handleClick(cx(rt.overlay().pomodoroTargetToggleBtn), cy(rt.overlay().pomodoroTargetToggleBtn), &lib));
    rt.tick(2.5, 0.016f);
    assert(rt.overlay().pomodoroEditBreak);
    assert(rt.overlay().pomodoroPresets[0] == 5 && rt.overlay().pomodoroPresets[1] == 10);
    assert(rt.handleClick(cx(rt.overlay().pomodoroPresetBtns[1]), cy(rt.overlay().pomodoroPresetBtns[1]), &lib));
    rt.tick(2.6, 0.016f);
    assert(rt.overlay().pomodoroEditMinutes == 10);
    assert(rt.overlay().pomodoroTimeText == "45:00");
    assert(std::fabs(lib.configFor("pomodoro-timer").at("breakMinutes").asNumber() - 10.0) < 1e-6);

    // Start (via 2-arg backwards-compatible handleClick) closes drawer and starts ticking
    assert(rt.handleClick(cx(rt.overlay().pomodoroToggleBtn), cy(rt.overlay().pomodoroToggleBtn)));
    rt.tick(2.7, 0.016f);
    assert(!rt.overlay().pomodoroDrawerOpen);
    assert(rt.overlay().pomodoroRunning);
    for (int i = 0; i < 100; ++i) rt.tick(2.8 + i * 0.1, 0.1f); // 10s elapsed -> 44:50
    assert(rt.overlay().pomodoroTimeText == "44:50");

    // Pause, then test wheel ±1m and Shift+wheel ±5m while paused!
    assert(rt.handleClick(cx(rt.overlay().pomodoroToggleBtn), cy(rt.overlay().pomodoroToggleBtn), &lib));
    rt.tick(13.0, 0.016f);
    assert(!rt.overlay().pomodoroRunning);
    assert(rt.handleWheel(cx(rt.overlay().pomodoroBounds), cy(rt.overlay().pomodoroBounds), 1, false, &lib));
    rt.tick(13.1, 0.016f);
    assert(rt.overlay().pomodoroTimeText == "46:00");
    assert(std::fabs(lib.configFor("pomodoro-timer").at("focusMinutes").asNumber() - 46.0) < 1e-6);
    assert(rt.handleWheel(cx(rt.overlay().pomodoroBounds), cy(rt.overlay().pomodoroBounds), -1, true, &lib));
    rt.tick(13.2, 0.016f);
    assert(rt.overlay().pomodoroTimeText == "41:00");
    assert(std::fabs(lib.configFor("pomodoro-timer").at("focusMinutes").asNumber() - 41.0) < 1e-6);

    // Wheel outside pomodoro bounds is ignored
    assert(!rt.handleWheel(10.0f, 300.0f, 1, false, &lib));

    // Open drawer then click outside -> closes cleanly and returns false
    assert(rt.handleClick(cx(rt.overlay().pomodoroTimeBtn), cy(rt.overlay().pomodoroTimeBtn), &lib));
    rt.tick(13.3, 0.016f);
    assert(rt.overlay().pomodoroDrawerOpen);
    assert(!rt.handleClick(12.0f, 300.0f, &lib));
    rt.tick(13.4, 0.016f);
    assert(!rt.overlay().pomodoroDrawerOpen);

    // Bottom-right dock placement -> drawer opens ABOVE pomodoroBounds and stays inside 360x320
    ConfigMap posPatch;
    posPatch["position"] = ConfigValue::makeString("bottom-right");
    assert(lib.patchConfig("pomodoro-timer", posPatch));
    rt.syncWithLibrary(lib);
    rt.tick(13.5, 0.016f);
    assert(rt.handleClick(cx(rt.overlay().pomodoroTimeBtn), cy(rt.overlay().pomodoroTimeBtn), &lib));
    rt.tick(13.6, 0.016f);
    assert(rt.overlay().pomodoroDrawerOpen);
    assert(rt.overlay().pomodoroDrawerBounds.y + rt.overlay().pomodoroDrawerBounds.h <= rt.overlay().pomodoroBounds.y);
    assert(rt.overlay().pomodoroDrawerBounds.y >= 0.0f);

    // Mode button cycles pomodoro -> countdown -> stopwatch -> pomodoro and persists
    assert(rt.handleClick(cx(rt.overlay().pomodoroModeBtn), cy(rt.overlay().pomodoroModeBtn), &lib));
    rt.tick(13.7, 0.016f);
    assert(rt.overlay().pomodoroMode == "countdown");
    assert(!rt.overlay().pomodoroDrawerOpen);
    assert(lib.configFor("pomodoro-timer").at("mode").asString() == "countdown");

    assert(rt.handleClick(cx(rt.overlay().pomodoroModeBtn), cy(rt.overlay().pomodoroModeBtn), &lib));
    rt.tick(13.8, 0.016f);
    assert(rt.overlay().pomodoroMode == "stopwatch");
    assert(lib.configFor("pomodoro-timer").at("mode").asString() == "stopwatch");
    // In stopwatch mode, clicking time button does not open drawer and wheel is ignored
    assert(rt.handleClick(cx(rt.overlay().pomodoroTimeBtn), cy(rt.overlay().pomodoroTimeBtn), &lib));
    rt.tick(13.9, 0.016f);
    assert(!rt.overlay().pomodoroDrawerOpen);
    assert(!rt.handleWheel(cx(rt.overlay().pomodoroBounds), cy(rt.overlay().pomodoroBounds), 1, false, &lib));

    // Reload from disk to verify persistence of focusMinutes, breakMinutes, and mode
    PluginLibrary libReload;
    libReload.setDirectoryOverride(tmpDir);
    libReload.reload();
    assert(std::fabs(libReload.configFor("pomodoro-timer").at("focusMinutes").asNumber() - 41.0) < 1e-6);
    assert(std::fabs(libReload.configFor("pomodoro-timer").at("breakMinutes").asNumber() - 10.0) < 1e-6);
    assert(libReload.configFor("pomodoro-timer").at("mode").asString() == "stopwatch");

    assert(libReload.remove("pomodoro-timer"));
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testOfficialVisualEnhancements() {
    std::string tmpDir = "/tmp/kurocat_plugin_vis_test_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    std::string idOut, err;

    // 1. typing-combo-fx: 4 theme particle shapes + soft cap <= 64
    std::string comboBundle = makeValidBundle(
        "typing-combo-fx",
        R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
        "<div>combo</div>", "1", "",
        R"({"supported":true})",
        R"({"theme":"starlight","particleCount":20,"showComboCounter":true,"showKpm":true})",
        R"([
            {"key":"theme","type":"select","label":"主题","labelEn":"Theme","options":[
                {"value":"starlight","label":"星光","labelEn":"Starlight"},
                {"value":"neon","label":"霓虹","labelEn":"Neon"},
                {"value":"sakura","label":"樱花","labelEn":"Sakura"},
                {"value":"ember","label":"余烬","labelEn":"Ember"}
            ]},
            {"key":"particleCount","type":"number","label":"数量","labelEn":"Count","min":4,"max":24,"step":1},
            {"key":"showComboCounter","type":"boolean","label":"连击","labelEn":"Combo"},
            {"key":"showKpm","type":"boolean","label":"KPM","labelEn":"KPM"}
        ])"
    );
    assert(lib.importBytes(comboBundle, idOut, err, true));
    PluginRuntime rt;

    const std::pair<const char*, uint8_t> themeShapes[4] = {
        {"starlight", 0}, {"neon", 1}, {"sakura", 2}, {"ember", 3}
    };
    double t = 1.0;
    for (const auto& ts : themeShapes) {
        ConfigMap p;
        p["theme"] = ConfigValue::makeString(ts.first);
        assert(lib.patchConfig("typing-combo-fx", p));
        // Clear particles by briefly disabling/re-enabling
        assert(lib.setEnabled("typing-combo-fx", false));
        rt.syncWithLibrary(lib);
        assert(lib.setEnabled("typing-combo-fx", true));
        rt.syncWithLibrary(lib);
        for (int k = 0; k < 10; ++k) {
            rt.onTypingBeat(t, k % 2 == 0, false);
            t += 0.02;
        }
        rt.tick(t, 0.016f);
        assert(rt.overlay().comboTheme == ts.first);
        assert(!rt.overlay().particles.empty());
        assert(rt.overlay().particles.size() <= 64);
        for (const auto& sp : rt.overlay().particles) {
            assert(sp.shape == ts.second);
        }
    }

    // 2. caps-lock-indicator: quiet default when showWhenOff is omitted
    std::string quietCapsBundle = makeValidBundle(
        "caps-lock-indicator",
        R"(["events:capslock","overlay:render"])",
        "<div>caps</div>", "1", "",
        R"({"supported":true})",
        R"({})",
        R"([])"
    );
    assert(lib.importBytes(quietCapsBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onCapsLock(false);
    rt.tick(5.0, 0.016f);
    assert(!rt.overlay().showCapsBadge);
    rt.onCapsLock(true);
    rt.tick(5.1, 0.016f);
    assert(rt.overlay().showCapsBadge && rt.overlay().capsActive);

    // 3. paw-cover-privacy: quiet default when hideWhenIdle is omitted
    std::string quietPrivacyBundle = makeValidBundle(
        "paw-cover-privacy",
        R"(["events:password-state","cat:visual-state","overlay:render"])",
        "<div>privacy</div>", "1", "",
        R"({"supported":true})",
        R"({})",
        R"([])"
    );
    assert(lib.importBytes(quietPrivacyBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onPasswordFocus(false);
    rt.tick(6.0, 0.016f);
    assert(!rt.overlay().showPrivacyBadge);
    rt.onPasswordFocus(true);
    rt.tick(6.1, 0.016f);
    assert(rt.overlay().showPrivacyBadge && rt.overlay().privacyActive);

    // 4. app-focus-mood: semantic category stored on OverlaySnapshot
    std::string appBundle = makeValidBundle(
        "app-focus-mood",
        R"(["cat:visual-state","overlay:render"])",
        "<div>app</div>", "1", "",
        R"({"supported":false,"reason":"仅桌面端","reasonEn":"Desktop only","requiredNativeCapabilities":["os:active-window-process"]})",
        R"({})",
        R"([])"
    );
    assert(lib.importBytes(appBundle, idOut, err, true));
    rt.syncWithLibrary(lib);
    rt.onAppFocus(7.0, "Figma");
    rt.tick(7.1, 0.016f);
    assert(rt.overlay().showAppFocusPill);
    assert(rt.overlay().appFocusCategory == "design");
    rt.onAppFocus(7.2, "Spotify");
    rt.tick(7.3, 0.016f);
    assert(rt.overlay().appFocusCategory == "music");
    rt.onAppFocus(7.4, "Google Chrome");
    rt.tick(7.5, 0.016f);
    assert(rt.overlay().appFocusCategory == "browser");

    assert(lib.remove("typing-combo-fx"));
    assert(lib.remove("caps-lock-indicator"));
    assert(lib.remove("paw-cover-privacy"));
    assert(lib.remove("app-focus-mood"));
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testBottomRightStackAndContrastHelpers() {
    auto disjointVertical = [](const RectF& upper, const RectF& lower, float minGap) {
        return (upper.y + upper.h + minGap) <= lower.y + 1e-3f;
    };
    auto inBounds = [](const RectF& r) {
        return r.x >= 0.0f && r.y >= 0.0f && (r.x + r.w) <= 360.0f && (r.y + r.h) <= 320.0f;
    };

    // Sweep every combination of bottom-right overlays across capsScale [0.8 .. 1.5] and styles
    const float scales[] = { 0.8f, 1.0f, 1.25f, 1.5f };
    const char* styles[] = { "keycap", "minimal", "neon" };
    for (float sc : scales) {
        for (const char* st : styles) {
            for (int pomoMode = 0; pomoMode < 3; ++pomoMode) {
                OverlaySnapshot ov;
                ov.hasAnyOverlay = true;
                ov.showCapsBadge = true;
                ov.capsActive = true;
                ov.capsPosition = "bottom-right";
                ov.capsScale = sc;
                ov.capsStyle = st;
                ov.showHoverPill = true;
                ov.hoverOpacityPct = 35;
                ov.showAppFocusPill = true;
                ov.appFocusAlpha = 1.0f;
                ov.appFocusLabel = "Visual Studio Code";
                ov.appFocusCategory = "code";

                if (pomoMode >= 1) {
                    ov.showPomodoro = true;
                    ov.pomodoroPosition = "bottom-right";
                    ov.pomodoroBounds = { 242.0f, 266.0f, 108.0f, 44.0f };
                    if (pomoMode == 2) {
                        ov.pomodoroDrawerOpen = true;
                        ov.pomodoroDrawerBounds = { 202.0f, 205.0f, 148.0f, 56.0f };
                    }
                }

                BottomRightStackLayout stack = computeBottomRightStack(ov);
                assert(stack.hasCaps && stack.hasHover && stack.hasAppFocus);
                assert(inBounds(stack.capsVisual));
                assert(inBounds(stack.hoverVisual));
                assert(inBounds(stack.appFocusVisual));
                // Strict vertical ordering with >= 6px gap: appFocus above hover above caps (above pomodoro)
                assert(disjointVertical(stack.appFocusVisual, stack.hoverVisual, 6.0f));
                assert(disjointVertical(stack.hoverVisual, stack.capsVisual, 6.0f));
                if (pomoMode >= 1) {
                    assert(stack.hasPomodoro);
                    assert(disjointVertical(stack.capsVisual, stack.pomodoroVisual, 6.0f));
                }
            }
        }
    }

    // CapsLock docked elsewhere does NOT occupy the bottom-right stack
    {
        OverlaySnapshot ov;
        ov.showCapsBadge = true;
        ov.capsPosition = "bottom-left";
        ov.capsScale = 1.5f;
        ov.showHoverPill = true;
        ov.showAppFocusPill = true;
        ov.appFocusAlpha = 1.0f;
        BottomRightStackLayout stack = computeBottomRightStack(ov);
        assert(!stack.hasCaps && stack.hasHover && stack.hasAppFocus);
        assert(disjointVertical(stack.appFocusVisual, stack.hoverVisual, 6.0f));
        assert(stack.hoverVisual.y + stack.hoverVisual.h <= 310.01f);
    }

    // Perceptual relative luminance contrast helper (Fix #2)
    assert(isLightColor(parseHexColorRGB("#FFFFFF")));
    assert(isLightColor(parseHexColorRGB("#FEF08A")));
    assert(isLightColor(parseHexColorRGB("#FDE047")));
    assert(!isLightColor(parseHexColorRGB("#1E5631")));
    assert(!isLightColor(parseHexColorRGB("#B45309")));
    assert(!isLightColor(parseHexColorRGB("#000000")));
}

static void testIssue157TypingComboNeverTriggersDizzy() {
    // 1. Reproduce Issue #157: enabling typing-combo-fx and typing continuously for 20s
    // promotes Mood::Excited (3), which previously fed huntIntensity -> fastMouseDuration -> dizzy!
    std::string tmpDir = "/tmp/kuro_plugin_test_157_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir);
    PluginRuntime rt;
    std::string idOut, err;
    std::string comboBundle = makeValidBundle(
        "typing-combo-fx",
        R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
        "<div>combo</div>", "1", "",
        R"({"supported":true})",
        R"({"comboTimeoutSec":3,"particleCount":8,"showComboCounter":true,"showKpm":true})",
        R"([
            {"key":"comboTimeoutSec","type":"number","label":"超时","labelEn":"Timeout","min":1.5,"max":6,"step":0.5},
            {"key":"particleCount","type":"number","label":"粒子","labelEn":"Particles","min":4,"max":24,"step":1},
            {"key":"showComboCounter","type":"boolean","label":"连击","labelEn":"Combo"},
            {"key":"showKpm","type":"boolean","label":"KPM","labelEn":"KPM"}
        ])"
    );
    assert(lib.importBytes(comboBundle, idOut, err, true));
    rt.syncWithLibrary(lib);

    float mouseHuntTarget = 0.0f;
    float fastMouseDuration = 0.0f;
    float dizzyTimer = 0.0f;
    float dizzyValue = 0.0f;
    bool sawExcitedMood = false;

    const float dt = 1.0f / 60.0f;
    double now = 1.0;
    for (int frame = 0; frame < 60 * 20; ++frame) {
        now += dt;
        if (frame % 9 == 0) {
            rt.onTypingBeat(now, (frame % 18) == 0, false);
        }
        rt.tick(now, dt);
        int mood = static_cast<int>(rt.visual().mood);
        if (mood == static_cast<int>(Mood::Excited)) sawExcitedMood = true;

        huntdizzy::StepResult res = huntdizzy::step(
            dt, /*mouseSpeed=*/0.0f, /*alwaysHunt=*/false, /*isScruffDragging=*/false,
            /*petHead=*/0.0f, /*petBody=*/0.0f,
            mood, dizzyValue, /*sleepiness=*/0.0f, /*anger=*/0.0f,
            mouseHuntTarget, fastMouseDuration, dizzyTimer
        );
        dizzyValue += (res.dizzyTarget - dizzyValue) * 0.2f;
        assert(mouseHuntTarget == 0.0f);
        assert(fastMouseDuration == 0.0f);
        assert(dizzyTimer == 0.0f);
        assert(res.dizzyTarget == 0.0f);
        assert(!res.advanceDizzyPhase);
        if (mood == static_cast<int>(Mood::Excited)) {
            assert(std::fabs(res.huntTarget - 0.68f) < 1e-4f);
        }
    }
    assert(sawExcitedMood);
    assert(dizzyValue < 1e-5f);

    // Anger during fast typing overrides excited mood hunt boost cleanly
    huntdizzy::StepResult angryRes = huntdizzy::step(
        dt, 0.0f, false, false, 0.0f, 0.0f,
        static_cast<int>(Mood::Excited), 0.0f, 0.0f, /*anger=*/0.5f,
        mouseHuntTarget, fastMouseDuration, dizzyTimer
    );
    assert(angryRes.huntTarget == 0.0f);
    assert(angryRes.dizzyTarget == 0.0f);

    // 2. Normal sustained rapid mouse shaking (>10s) MUST still trigger pre-dizzy warning & full dizzy!
    mouseHuntTarget = 0.0f;
    fastMouseDuration = 0.0f;
    dizzyTimer = 0.0f;
    dizzyValue = 0.0f;
    bool sawPreDizzy = false;
    bool sawFullDizzy = false;
    for (int frame = 0; frame < 60 * 12; ++frame) {
        huntdizzy::StepResult res = huntdizzy::step(
            dt, /*mouseSpeed=*/2800.0f, false, false, 0.0f, 0.0f,
            static_cast<int>(Mood::Excited), dizzyValue, 0.0f, 0.0f,
            mouseHuntTarget, fastMouseDuration, dizzyTimer
        );
        if (dizzyTimer <= 0.0f && res.dizzyTarget > 0.05f && res.dizzyTarget < 0.55f) sawPreDizzy = true;
        if (dizzyTimer > 0.0f && res.dizzyTarget >= 0.99f) {
            sawFullDizzy = true;
            // While dizzy, Excited pluginMood must NOT fight dizzy by raising huntTarget
            assert(res.huntTarget == 0.0f);
        }
        dizzyValue += (res.dizzyTarget - dizzyValue) * 0.2f;
    }
    assert(sawPreDizzy);
    assert(sawFullDizzy);

    // 3. Single-frame multi-monitor cursor teleport velocity clamping & decay
    float vx = 120000.0f, vy = 0.0f;
    huntdizzy::clampMouseVelocity(vx, vy);
    assert(std::fabs(vx - huntdizzy::MaxSampledMouseSpeed) < 1e-2f);
    for (int i = 0; i < 60; ++i) {
        huntdizzy::decayMouseVelocity(vx, vy, dt);
    }
    assert(vx == 0.0f && vy == 0.0f);

    lib.remove("typing-combo-fx");
    std::remove((tmpDir + "/plugins-state.json").c_str());
    rmdir(tmpDir.c_str());
}

static void testIssue151SkinSwapTracker() {
    SkinSpec black;
    black.id = "builtin:0";
    black.renderStyle = SkinRenderStyle::Standard;
    SkinSpec siamese;
    siamese.id = "builtin:1";
    siamese.renderStyle = SkinRenderStyle::Standard;
    SkinSpec douni;
    douni.id = "custom:douni";
    douni.renderStyle = SkinRenderStyle::Douni;

    skinswap::Tracker tr;
    // Seed initial skin & eye theme (0 = NeonChartreuse, override = false)
    tr.seed(black, /*eyeTheme=*/0, /*overrideSkinIris=*/false);
    assert(!tr.active());

    // Immediate sync (dt = 0) on switch to Siamese (eyeTheme = 1 = SiameseBlue) starts swap immediately
    bool started = tr.update(siamese, 0.0f, true, /*eyeTheme=*/1, /*overrideSkinIris=*/false);
    assert(started);
    assert(tr.active());
    assert(tr.elapsed() == 0.0f);
    assert(tr.fromSkin() != nullptr && tr.fromSkin()->id == "builtin:0");
    assert(tr.fromEyeTheme() == 0);
    assert(!tr.fromOverrideSkinIris());

    // Mid-bump pose verifies both cats are visible and bumping
    assert(!tr.update(siamese, 1.05f, true, 1, false));
    assert(tr.active());
    skinswap::Pose bumpPose = skinswap::poseAt(tr.elapsed());
    assert(bumpPose.newX < 0.0f && bumpPose.oldX > 0.0f);
    assert(bumpPose.newScale < 1.0f && bumpPose.oldScale < 1.0f);

    // Complete after TotalDuration (~2.0s)
    assert(!tr.update(siamese, 1.00f, true, 1, false));
    assert(!tr.active());

    // Disabling skinSwapAnimation mid-swap cancels immediately
    assert(tr.update(black, 0.0f, true, 0, false));
    assert(tr.active());
    assert(!tr.update(black, 0.016f, false, 0, false));
    assert(!tr.active());

    // Switching mid-swap to unsupported style (Douni) cancels immediately
    assert(tr.update(siamese, 0.0f, true, 1, false));
    assert(tr.active());
    assert(!tr.update(douni, 0.016f, true, 1, false));
    assert(!tr.active());
}

static void testIssue173TabletFilterAndArbitration() {
    using namespace tabletfilter;

    // 1. Device-name keyword blacklist (case-insensitive)
    const char* blockedNames[] = {
        "Logitech MX Ergo TrackBall",
        "Kensington Orbit Rollerball",
        "USB Optical Pointing Device",
        "Gaming Mouse Wireless",
        "Precision TouchPad HID",
        "Apple Magic Trackpad",
        "Wacom Intuos Mouse",
        "Virtual Pen Digitizer"
    };
    for (const char* name : blockedNames) {
        assert(hasExcludedDeviceNameKeyword(name));
        DeviceDescriptor d;
        d.vendorId = 0x056A; // Even with whitelisted VID, mouse/trackball name must be excluded
        d.productName = name;
        d.isExternalPhysical = true;
        d.isDigitizerOrVendorTabletInterface = true;
        d.isExplicitPenInterface = true;
        assert(!canStaticEnumActivateTablet(d));
        assert(!canAcceptLivePenEvent(d));
    }

    // 2. Non-tablet mouse/trackball vendor VID blacklist
    const uint32_t blockedVids[] = { 0x046D, 0x047D, 0x056E, 0x1532, 0x1038, 0x1B1C };
    for (uint32_t vid : blockedVids) {
        assert(isBlacklistedNonTabletVid(vid));
        DeviceDescriptor d;
        d.vendorId = vid;
        d.productName = "Composite HID";
        d.isExternalPhysical = true;
        d.isDigitizerOrVendorTabletInterface = true;
        d.isExplicitPenInterface = true;
        assert(!canStaticEnumActivateTablet(d));
        assert(!canAcceptLivePenEvent(d));
    }

    // 3. Whitelisted tablet VIDs pass static hardware enumeration
    const uint32_t allowedVids[] = { 0x056A, 0x256C, 0x28BD, 0x5543, 0x2FEB, 0x0B57, 0x2179, 0x34A0, 0x33F8, 0x2FBB };
    for (uint32_t vid : allowedVids) {
        assert(isWhitelistedTabletVid(vid));
        DeviceDescriptor d;
        d.vendorId = vid;
        d.productName = "Drawing Tablet Pen";
        d.isExternalPhysical = true;
        d.isDigitizerOrVendorTabletInterface = true;
        d.isExplicitPenInterface = true;
        assert(canStaticEnumActivateTablet(d));
        assert(canAcceptLivePenEvent(d));
    }

    // 4. Non-whitelisted composite HID device MUST NOT activate statically, only via live pen event
    {
        DeviceDescriptor composite;
        composite.vendorId = 0x1234;
        composite.productName = "Composite USB Device";
        composite.isExternalPhysical = true;
        composite.isDigitizerOrVendorTabletInterface = true;
        composite.isExplicitPenInterface = true;
        assert(!canStaticEnumActivateTablet(composite));
        assert(canAcceptLivePenEvent(composite));

        ArbitrationState st;
        st.whitelistedHardwarePresent = false;
        assert(!isTabletModeActive(st, 10.0));
        // Live pen event newer than regular mouse activates tablet mode
        st.lastRegularMouseEventTime = 5.0;
        st.lastTabletEventTime = 10.0;
        assert(isTabletModeActive(st, 10.2));
        // As soon as regular mouse input dominates, falls back to mouse mode
        st.lastRegularMouseEventTime = 10.3;
        assert(!isTabletModeActive(st, 10.4));
    }

    // 5. Whitelisted tablet activates initially, holds during brief mouse bump (<= 1.2s),
    //    and smoothly falls back to mouse mode once relative mouse continues > 1.2s without pen events
    {
        ArbitrationState st;
        st.whitelistedHardwarePresent = true;
        st.hardwareDetectedTime = 1.0;
        assert(isTabletModeActive(st, 1.5));

        st.lastTabletEventTime = 10.0;
        st.lastRegularMouseEventTime = 10.8; // within 1.2s grace
        assert(isTabletModeActive(st, 11.0));

        st.lastRegularMouseEventTime = 11.35; // > 1.2s after last pen event
        assert(!isTabletModeActive(st, 11.4));

        // New pen event immediately re-activates tablet mode
        st.lastTabletEventTime = 12.0;
        assert(isTabletModeActive(st, 12.05));
    }

    // 6. XI2 word-boundary "pen" matching: "open" / "independent" / "pencil" MUST NOT false-match
    {
        assert(!containsAsciiWordCaseInsensitive("OpenRGB HID", "pen"));
        assert(!containsAsciiWordCaseInsensitive("OpenInput USB Device", "pen"));
        assert(!containsAsciiWordCaseInsensitive("Independent HID Controller", "pen"));
        assert(!containsAsciiWordCaseInsensitive("Suspend Button", "pen"));
        assert(!containsAsciiWordCaseInsensitive("Pencil Stub", "pen"));
        assert(containsAsciiWordCaseInsensitive("Pen", "pen"));
        assert(containsAsciiWordCaseInsensitive("Wacom Intuos Pen", "pen"));
        assert(containsAsciiWordCaseInsensitive("Pen Tablet", "pen"));
        assert(containsAsciiWordCaseInsensitive("XP-Pen Deco 01 V2", "pen"));
        assert(containsAsciiWordCaseInsensitive("USB Pen-0", "pen"));
        assert(containsAsciiWordCaseInsensitive("OpenInput Pen", "pen"));

        const char* xi2NonTablets[] = {
            "OpenRGB USB HID",
            "OpenInput Controller",
            "Open Source Trackpoint",
            "Independent HID Device",
            "Logitech OpenGaming Trackball",
            "Wacom Intuos Mouse",
            "Virtual Pen Digitizer"
        };
        for (const char* name : xi2NonTablets) {
            assert(!isXI2TabletDeviceName(name));
        }

        const char* xi2Tablets[] = {
            "Wacom Intuos PT S Pen stylus",
            "HUION Huion Tablet Pen",
            "XP-Pen Deco 01 V2",
            "Generic USB Pen",
            "Pen Tablet Stylus",
            "UGEE Eraser",
            "OpenInput Pen"
        };
        for (const char* name : xi2Tablets) {
            assert(isXI2TabletDeviceName(name));
        }
    }
}

static void testIssue173PomodoroPhaseAlert() {
    auto cx = [](const RectF& r) { return r.x + r.w * 0.5f; };
    auto cy = [](const RectF& r) { return r.y + r.h * 0.5f; };

    // 1. Backward-compatible legacy manifest (no soundAlert / autoStartNext in schema)
    {
        std::string tmpDir = "/tmp/kurocat_pomo_alert_legacy_" + std::to_string(std::rand());
        PluginLibrary lib;
        lib.setDirectoryOverride(tmpDir);
        PluginRuntime rt;
        std::string idOut, err;
        std::string legacyBundle = makeValidBundle(
            "pomodoro-timer",
            R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
            "<div>pomo</div>", "1", "\"interactiveOverlay\":true,",
            R"({"supported":true})",
            R"({"mode":"pomodoro","focusMinutes":1,"breakMinutes":1,"countdownMinutes":1,"accentColor":"#B45309","compact":false,"position":"bottom-right"})",
            R"([
                {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
                    {"value":"pomodoro","label":"番茄","labelEn":"Pomodoro"},
                    {"value":"countdown","label":"倒计时","labelEn":"Countdown"},
                    {"value":"stopwatch","label":"秒表","labelEn":"Stopwatch"}
                ]},
                {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
                {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
                {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Countdown","min":1,"max":720,"step":1},
                {"key":"accentColor","type":"color","label":"颜色","labelEn":"Color"},
                {"key":"compact","type":"boolean","label":"紧凑","labelEn":"Compact"},
                {"key":"position","type":"select","label":"位置","labelEn":"Position","options":[
                    {"value":"top-right","label":"右上","labelEn":"Top Right"},
                    {"value":"bottom-right","label":"右下","labelEn":"Bottom Right"}
                ]}
            ])"
        );
        assert(lib.importBytes(legacyBundle, idOut, err, true));
        rt.syncWithLibrary(lib);
        assert(rt.pomodoroSoundAlertEnabled() == true);
        assert(rt.pomodoroAutoStartNextEnabled() == false);

        // Run 60s focus timer to 00:00
        rt.togglePomodoro();
        assert(rt.pomodoroStatus() == PomoStatus::Running);
        double t = 1.0;
        bool sawBounce = false;
        for (int i = 0; i < 605; ++i) {
            rt.tick(t, 0.1f);
            t += 0.1;
            if (rt.visual().bounceTriggered) sawBounce = true;
            if (rt.overlay().pomodoroAlertActive) break;
        }
        assert(sawBounce);
        assert(rt.pomodoroStatus() == PomoStatus::PhaseAlert);
        assert(rt.overlay().pomodoroAlertActive);
        assert(rt.overlay().pomodoroTimeText == "00:00");
        assert(rt.overlay().pomodoroAlertText == "专注完成 · 休息一下");
        assert(rt.visual().mood == Mood::Happy);
        assert(rt.hasActiveAnimation());

        // Bottom-right stack must account for the alert bar without overlapping Caps/Hover pills
        OverlaySnapshot stacked = rt.overlay();
        stacked.showCapsBadge = true;
        stacked.capsActive = true;
        stacked.capsPosition = "bottom-right";
        stacked.showHoverPill = true;
        BottomRightStackLayout br = computeBottomRightStack(stacked);
        assert(br.hasPomodoro && br.hasCaps && br.hasHover);
        assert(br.capsVisual.y + br.capsVisual.h + 5.9f <= br.pomodoroVisual.y);

        // During 15s breathing pulse, phase varies in [0, 1]
        float minPhase = 1.0f, maxPhase = 0.0f;
        for (int i = 0; i < 160; ++i) {
            rt.tick(t, 0.1f);
            t += 0.1;
            minPhase = std::min(minPhase, rt.overlay().pomodoroAlertPhase);
            maxPhase = std::max(maxPhase, rt.overlay().pomodoroAlertPhase);
        }
        assert(minPhase < 0.1f && maxPhase > 0.9f);
        // After 15s (3 breathing cycles), settles to steady highlight 1.0f with 0 idle animation & stable signature
        assert(rt.overlay().pomodoroAlertActive);
        assert(std::fabs(rt.overlay().pomodoroAlertPhase - 1.0f) < 1e-4f);
        assert(!rt.hasActiveAnimation());
        uint64_t sig1 = rt.overlayVisualSignature();
        rt.tick(t + 1.0, 0.1f);
        assert(rt.overlayVisualSignature() == sig1);

        // Clicking primary action button starts Break phase cleanly
        assert(rt.hitTestInteractive(cx(rt.overlay().pomodoroAlertPrimaryBtn), cy(rt.overlay().pomodoroAlertPrimaryBtn)));
        assert(rt.handleClick(cx(rt.overlay().pomodoroAlertPrimaryBtn), cy(rt.overlay().pomodoroAlertPrimaryBtn), &lib));
        rt.tick(t + 1.1, 0.016f);
        assert(!rt.overlay().pomodoroAlertActive);
        assert(rt.pomodoroStatus() == PomoStatus::Running);
        assert(rt.pomodoroBreak() == true);

        // Run 60s break to 00:00 -> Break Over alert -> click dismiss returns to Focus Idle
        for (int i = 0; i < 610; ++i) {
            rt.tick(t + 1.2 + i * 0.1, 0.1f);
            if (rt.overlay().pomodoroAlertActive) break;
        }
        assert(rt.overlay().pomodoroAlertActive);
        assert(rt.overlay().pomodoroAlertText == "休息结束 · 开始专注");
        assert(rt.handleClick(cx(rt.overlay().pomodoroAlertDismissBtn), cy(rt.overlay().pomodoroAlertDismissBtn), &lib));
        rt.tick(t + 70.0, 0.016f);
        assert(!rt.overlay().pomodoroAlertActive);
        assert(rt.pomodoroStatus() == PomoStatus::Idle);
        assert(rt.pomodoroBreak() == false);

        assert(lib.remove("pomodoro-timer"));
        std::remove((tmpDir + "/plugins-state.json").c_str());
        rmdir(tmpDir.c_str());
    }

    // 2. Explicit autoStartNext == true & soundAlert == false + countdown mode
    {
        std::string tmpDir = "/tmp/kurocat_pomo_alert_auto_" + std::to_string(std::rand());
        PluginLibrary lib;
        lib.setDirectoryOverride(tmpDir);
        PluginRuntime rt;
        std::string idOut, err;
        std::string modernBundle = makeValidBundle(
            "pomodoro-timer",
            R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
            "<div>pomo</div>", "1", "\"interactiveOverlay\":true,",
            R"({"supported":true})",
            R"({"mode":"pomodoro","focusMinutes":1,"breakMinutes":1,"countdownMinutes":1,"soundAlert":false,"autoStartNext":true})",
            R"([
                {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
                    {"value":"pomodoro","label":"番茄","labelEn":"Pomodoro"},
                    {"value":"countdown","label":"倒计时","labelEn":"Countdown"}
                ]},
                {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
                {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
                {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Countdown","min":1,"max":720,"step":1},
                {"key":"soundAlert","type":"boolean","label":"提示音","labelEn":"Sound Alert"},
                {"key":"autoStartNext","type":"boolean","label":"自动下一阶段","labelEn":"Auto Start Next"}
            ])"
        );
        assert(lib.importBytes(modernBundle, idOut, err, true));
        rt.syncWithLibrary(lib);
        assert(rt.pomodoroSoundAlertEnabled() == false);
        assert(rt.pomodoroAutoStartNextEnabled() == true);

        rt.togglePomodoro();
        double t = 1.0;
        for (int i = 0; i < 605; ++i) {
            rt.tick(t, 0.1f);
            t += 0.1;
            if (rt.overlay().pomodoroAlertActive) break;
        }
        assert(rt.overlay().pomodoroAlertActive);
        assert(rt.pomodoroStatus() == PomoStatus::PhaseAlert);
        // Still showing alert banner at 4s
        for (int i = 0; i < 40; ++i) { rt.tick(t, 0.1f); t += 0.1; }
        assert(rt.overlay().pomodoroAlertActive);
        // After 8s total, automatically transitions into Running Break phase!
        for (int i = 0; i < 45; ++i) { rt.tick(t, 0.1f); t += 0.1; }
        assert(!rt.overlay().pomodoroAlertActive);
        assert(rt.pomodoroStatus() == PomoStatus::Running);
        assert(rt.pomodoroBreak() == true);

        // Countdown mode stays stopped at 00:00 in PhaseAlert even when autoStartNext == true (Workshop PR #279)
        ConfigMap cdPatch;
        cdPatch["mode"] = ConfigValue::makeString("countdown");
        cdPatch["autoStartNext"] = ConfigValue::makeBool(true);
        assert(rt.patchPluginConfig(lib, "pomodoro-timer", cdPatch));
        rt.togglePomodoro();
        for (int i = 0; i < 605; ++i) {
            rt.tick(t, 0.1f);
            t += 0.1;
            if (rt.overlay().pomodoroAlertActive) break;
        }
        assert(rt.overlay().pomodoroAlertActive);
        assert(rt.overlay().pomodoroTimeText == "00:00");
        assert(rt.overlay().pomodoroAlertText == "倒计时完成");
        // Advance 10s (> 8s): countdown MUST remain stopped at 00:00 in PhaseAlert, never auto-restarting
        for (int i = 0; i < 100; ++i) { rt.tick(t, 0.1f); t += 0.1; }
        assert(rt.overlay().pomodoroAlertActive);
        assert(rt.pomodoroStatus() == PomoStatus::PhaseAlert);
        assert(rt.overlay().pomodoroTimeText == "00:00");

        assert(lib.remove("pomodoro-timer"));
        std::remove((tmpDir + "/plugins-state.json").c_str());
        rmdir(tmpDir.c_str());
    }
}

static void testIssue110WaylandCursorTracking() {
    using namespace wayland_cursor;

    // 1. XQueryPointer over Wayland desktop (child == 0) with changing root coords MUST be accepted
    assert(shouldAcceptXQuerySample(false, 0.0f, 0.0f, 0, 100.0f, 200.0f, 0));
    assert(shouldAcceptXQuerySample(true, 100.0f, 200.0f, 0, 120.0f, 210.0f, 0));
    assert(!shouldAcceptXQuerySample(true, 120.0f, 210.0f, 0, 120.0f, 210.0f, 0));
    assert(shouldAcceptXQuerySample(true, 120.0f, 210.0f, 0, 120.0f, 210.0f, 42));

    // 2. Wayland desktop movement with child == 0 and NO evdev permissions updates cursor smoothly
    State st;
    float relDx = 0.0f, relDy = 0.0f;
    CursorSample s1;
    s1.waylandSession = true;
    s1.hasXCursor = true;
    s1.newXCursor = true;
    s1.xCursorOnWindow = false; // child == 0 (DDE desktop / Wayland surface)
    s1.xCursorX = 800.0f;
    s1.xCursorY = 450.0f;
    s1.rootWidth = 1920;
    s1.rootHeight = 1080;
    resolve(st, s1, relDx, relDy);
    st.initialized = true;
    assert(st.curX == 800.0f && st.curY == 450.0f);
    assert(st.positionExact);
    assert(st.usesX11RootPixels);

    // Next frame stationary over desktop: keeps exact position (petting does not flicker off)
    CursorSample s2 = s1;
    s2.newXCursor = false;
    resolve(st, s2, relDx, relDy);
    assert(st.curX == 800.0f && st.curY == 450.0f);
    assert(st.positionExact);

    // 3. Frozen XWayland coordinates over native Wayland app -> integrates evdev deltas and re-anchors later
    CursorSample s3 = s2;
    s3.evdevDx = 35.0f;
    s3.evdevDy = -20.0f;
    resolve(st, s3, relDx, relDy);
    assert(st.curX == 835.0f && st.curY == 430.0f);
    assert(!st.positionExact);
    assert(relDx == 35.0f && relDy == -20.0f);

    // Local GTK motion overrides in logical pixels with exactness restored
    CursorSample s4 = s2;
    s4.hasLocalCursor = true;
    s4.localX = 410.0f;
    s4.localY = 215.0f;
    resolve(st, s4, relDx, relDy);
    assert(st.curX == 410.0f && st.curY == 215.0f);
    assert(st.positionExact);
    assert(!st.usesX11RootPixels);
}

static void testOfficialWorkshopPluginsIfPresent(const char* workshopDir) {
    if (!workshopDir || !workshopDir[0]) return;
    const char* slugs[] = {
        "app-focus-mood", "caps-lock-indicator", "hover-transparent",
        "paw-cover-privacy", "pomodoro-timer", "skin-swap-theater", "typing-combo-fx"
    };
    int validated = 0;
    for (const char* slug : slugs) {
        std::string base = std::string(workshopDir) + "/community-plugins/" + slug;
        std::ifstream mf(base + "/manifest.json");
        std::ifstream hf(base + "/plugin.html");
        if (!mf.good()) continue;
        std::ostringstream ms, hs;
        ms << mf.rdbuf();
        if (hf.good()) hs << hf.rdbuf();
        std::string bundle = std::string("{\"format\":\"kuroplugin\",\"formatVersion\":1,\"manifest\":")
            + ms.str() + ",\"pluginHtml\":" + PluginSpec::jsonEscape(hs.str()) + "}";
        PluginSpec spec;
        std::string err;
        if (!PluginSpec::parse(bundle, spec, err)) {
            std::cerr << "Official plugin failed parse [" << slug << "]: " << err << "\n";
            std::exit(1);
        }
        assert(spec.manifest.id == slug);
        assert(PluginRuntime::isNativelySupported(slug));
        ++validated;
    }
    if (validated > 0) {
        std::cout << "Validated " << validated << "/7 real official Workshop plugins.\n";
        assert(validated == 7);
    }
}

int main(int argc, char** argv) {
    testValidParseAndConfigNormalization();
    testRejectionCases();
    testLibraryPersistenceAndRuntime();
    testLocaleIndependentJsonNumbers();
    testAuditP2AndP3Regressions();
    testEngineHardeningAndAllSevenPlugins();
    testCaseInsensitiveUpgradeAndSameFileProtection();
    testLinuxPasswordFocusWindowDedupAndRequery();
    testPomodoroDrawerWheelAndPersistence();
    testOfficialVisualEnhancements();
    testBottomRightStackAndContrastHelpers();
    testIssue157TypingComboNeverTriggersDizzy();
    testIssue151SkinSwapTracker();
    testIssue173TabletFilterAndArbitration();
    testIssue173PomodoroPhaseAlert();
    testIssue110WaylandCursorTracking();
    if (argc >= 2) {
        testOfficialWorkshopPluginsIfPresent(argv[1]);
    }
    std::cout << "All plugin-format & runtime tests passed!\n";
    return 0;
}
