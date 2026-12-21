// Unit tests for shared/AssetDrop.hpp and PluginLibrary upgrade/config-preservation state machine.
#include "AssetDrop.hpp"
#include "PluginLibrary.hpp"
#include "PluginRuntime.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>

using namespace kuro_drop;
using namespace kuro_plugin;

static std::string makePluginBundle(
    const std::string& id,
    const std::string& version,
    const std::string& permsJson = R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
    const std::string& html = "<!DOCTYPE html><html><body><div>pomo</div></body></html>",
    const std::string& defaultCfgJson = R"({"mode":"pomodoro","focusMinutes":25,"breakMinutes":5,"countdownMinutes":25,"accentColor":"#B45309"})",
    const std::string& schemaJson = R"([
        {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
            {"value":"pomodoro","label":"番茄","labelEn":"Pomodoro"},
            {"value":"countdown","label":"倒计时","labelEn":"Countdown"},
            {"value":"stopwatch","label":"秒表","labelEn":"Stopwatch"}
        ]},
        {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
        {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
        {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Timer","min":1,"max":720,"step":1},
        {"key":"accentColor","type":"color","label":"主题色","labelEn":"Accent"}
    ])"
) {
    std::ostringstream oss;
    oss << "{"
        << "\"format\":\"kuroplugin\","
        << "\"formatVersion\":1,"
        << "\"manifest\":{"
        << "\"formatVersion\":1,"
        << "\"id\":\"" << id << "\","
        << "\"name\":\"番茄钟\","
        << "\"nameEn\":\"Pomodoro\","
        << "\"version\":\"" << version << "\","
        << "\"author\":\"KuroCat\","
        << "\"category\":\"productivity\","
        << "\"description\":\"桌面番茄钟\","
        << "\"descriptionEn\":\"Desktop Pomodoro\","
        << "\"permissions\":" << permsJson << ","
        << "\"defaultConfig\":" << defaultCfgJson << ","
        << "\"settingsSchema\":" << schemaJson << ","
        << "\"webPreview\":{\"supported\":true},"
        << "\"entry\":\"plugin.html\""
        << "},"
        << "\"pluginHtml\":" << PluginSpec::jsonEscape(html)
        << "}";
    return oss.str();
}

static void writeFile(const std::string& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    assert(f.good());
    f.write(content.data(), (std::streamsize)content.size());
}

static void testSniffAssetKindFromHeader() {
    // Dedicated and compound extensions
    assert(sniffAssetKindFromHeader("/tmp/cat.kurocat", "") == AssetKind::Skin);
    assert(sniffAssetKindFromHeader("C:\\Downloads\\MY.KUROCAT", "") == AssetKind::Skin);
    assert(sniffAssetKindFromHeader("pastel.kurokb", "") == AssetKind::Keyboard);
    assert(sniffAssetKindFromHeader("pomodoro.kuroplugin", "") == AssetKind::Plugin);
    assert(sniffAssetKindFromHeader("pomodoro.kuroplugin.json", "") == AssetKind::Plugin);
    assert(sniffAssetKindFromHeader("POMODORO.KUROPLUGIN.JSON", "") == AssetKind::Plugin);
    assert(sniffAssetKindFromHeader("hat.kuroacc", "") == AssetKind::Accessory);
    assert(sniffAssetKindFromHeader("hat.kuroacc.json", "") == AssetKind::Accessory);

    // Sniffing generic .json headers (including UTF-8 BOM and whitespace)
    std::string bom = "\xEF\xBB\xBF";
    assert(sniffAssetKindFromHeader("bundle.json", bom + "  { \"format\" : \"kuroplugin\", \"formatVersion\": 1 }") == AssetKind::Plugin);
    assert(sniffAssetKindFromHeader("skin.json", "{\"format\":\"kurocat\",\"name\":\"Mimi\"}") == AssetKind::Skin);
    assert(sniffAssetKindFromHeader("acc.json", "{\n  \"format\": \"kuroacc\",\n  \"name\": \"Bow\"\n}") == AssetKind::Accessory);
    assert(sniffAssetKindFromHeader("kb.json", "{\"name\":\"Cream\",\"colors\":{\"key\":\"#FFF\"}}") == AssetKind::Keyboard);

    // Non-matching .json must stay Unsupported; nested "format" inside sub-object must not confuse top-level sniffer
    assert(sniffAssetKindFromHeader("random.json", "{\"meta\":{\"format\":\"kuroplugin\"}}") == AssetKind::Unsupported);
    assert(sniffAssetKindFromHeader("array.json", "[{\"format\":\"kuroplugin\"}]") == AssetKind::Unsupported);
    assert(sniffAssetKindFromHeader("notes.txt", "{\"format\":\"kuroplugin\"}") == AssetKind::Unsupported);
    assert(sniffAssetKindFromHeader("image.png", "\x89PNG") == AssetKind::Unsupported);

    // Strictly honors <= 4 KB header cap (format appearing after 4096 bytes is NOT read)
    std::string paddedJson = "{\"pad\":\"" + std::string(MaxSniffBytes + 64, 'x') + "\",\"format\":\"kuroplugin\"}";
    assert(sniffAssetKindFromHeader("huge.json", paddedJson) == AssetKind::Unsupported);
}

static void testSniffFileAndHoverState() {
    std::string tmpDir = "/tmp/kurocat_drop_sniff_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    assert(mkdir(tmpDir.c_str(), 0755) == 0);

    std::string pPluginJson = tmpDir + "/pomo.kuroplugin.json";
    std::string pJsonPlugin = tmpDir + "/plain-plugin.json";
    std::string pJsonKb = tmpDir + "/plain-kb.json";
    std::string pAcc = tmpDir + "/scarf.kuroacc";
    std::string pTxt = tmpDir + "/readme.txt";
    writeFile(pPluginJson, makePluginBundle("pomodoro-timer", "1.0.0"));
    writeFile(pJsonPlugin, makePluginBundle("pomodoro-timer", "1.0.0"));
    writeFile(pJsonKb, R"({"name":"Oat","colors":{"key":"#FAF7F0"}})");
    writeFile(pAcc, R"({"format":"kuroacc","name":"Scarf"})");
    writeFile(pTxt, "hello");

    assert(sniffAssetKindFile(pPluginJson) == AssetKind::Plugin);
    assert(sniffAssetKindFile(pJsonPlugin) == AssetKind::Plugin);
    assert(sniffAssetKindFile(pJsonKb) == AssetKind::Keyboard);
    assert(sniffAssetKindFile(pAcc) == AssetKind::Accessory);
    assert(sniffAssetKindFile(pTxt) == AssetKind::Unsupported);

    // Hover state checks
    DropHoverState emptyHover = buildHoverState({});
    assert(!emptyHover.active && !emptyHover.hasSupportedAsset && emptyHover.fileCount == 0);

    DropHoverState unsupportedHover = buildHoverState({pTxt});
    assert(unsupportedHover.active && !unsupportedHover.hasSupportedAsset && unsupportedHover.fileCount == 1);

    DropHoverState mixedHover = buildHoverState({pTxt, pJsonPlugin, pAcc});
    assert(mixedHover.active && mixedHover.hasSupportedAsset);
    assert(mixedHover.assetKind == AssetKind::Plugin);
    assert(mixedHover.fileCount == 3);

    // Hover state caps fileCount at MaxBatchFiles (16)
    std::vector<std::string> many(22, pPluginJson);
    DropHoverState cappedHover = buildHoverState(many);
    assert(cappedHover.active && cappedHover.hasSupportedAsset && cappedHover.fileCount == (int)MaxBatchFiles);

    std::remove(pPluginJson.c_str());
    std::remove(pJsonPlugin.c_str());
    std::remove(pJsonKb.c_str());
    std::remove(pAcc.c_str());
    std::remove(pTxt.c_str());
    rmdir(tmpDir.c_str());
}

static void testPluginUpgradePreservesConfigAndRejectsInvalidSafely() {
    kuro_i18n::currentLanguage() = kuro_i18n::LANG_ZH;
    std::string tmpDir = "/tmp/kurocat_drop_upgrade_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    assert(mkdir(tmpDir.c_str(), 0755) == 0);

    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir + "/plugins");

    // 1. Fresh install v1.0.0 -> Installed + auto-enabled
    PluginImportOutcome out1;
    assert(lib.importBytesEx(makePluginBundle("pomodoro-timer", "1.0.0"), out1, true));
    assert(out1.ok && out1.action == PluginImportAction::Installed);
    assert(out1.pluginId == "pomodoro-timer");
    assert(out1.previousVersion.empty() && out1.newVersion == "1.0.0");
    assert(lib.isEnabled("pomodoro-timer"));

    // User customizes pomodoro durations & temporarily disables plugin
    ConfigMap userCfg;
    userCfg["mode"] = ConfigValue::makeString("countdown");
    userCfg["focusMinutes"] = ConfigValue::makeNumber(45.0);
    userCfg["breakMinutes"] = ConfigValue::makeNumber(12.0);
    userCfg["countdownMinutes"] = ConfigValue::makeNumber(18.0);
    assert(lib.patchConfig("pomodoro-timer", userCfg));
    assert(lib.setEnabled("pomodoro-timer", false));
    assert(!lib.isEnabled("pomodoro-timer"));

    // 2. Upgrade to v1.1.0 (adds a new schema key "compact", keeps user's durations, auto-enables)
    std::string v11DefaultCfg = R"({"mode":"pomodoro","focusMinutes":25,"breakMinutes":5,"countdownMinutes":25,"accentColor":"#B45309","compact":true})";
    std::string v11Schema = R"([
        {"key":"mode","type":"select","label":"模式","labelEn":"Mode","options":[
            {"value":"pomodoro","label":"番茄","labelEn":"Pomodoro"},
            {"value":"countdown","label":"倒计时","labelEn":"Countdown"},
            {"value":"stopwatch","label":"秒表","labelEn":"Stopwatch"}
        ]},
        {"key":"focusMinutes","type":"number","label":"专注","labelEn":"Focus","min":1,"max":720,"step":1},
        {"key":"breakMinutes","type":"number","label":"休息","labelEn":"Break","min":1,"max":120,"step":1},
        {"key":"countdownMinutes","type":"number","label":"倒计时","labelEn":"Timer","min":1,"max":720,"step":1},
        {"key":"accentColor","type":"color","label":"主题色","labelEn":"Accent"},
        {"key":"compact","type":"boolean","label":"紧凑","labelEn":"Compact"}
    ])";
    PluginImportOutcome out2;
    assert(lib.importBytesEx(
        makePluginBundle("pomodoro-timer", "1.1.0",
            R"(["events:typing-rhythm","cat:visual-state","overlay:render"])",
            "<!DOCTYPE html><html><body><div>pomo v1.1</div></body></html>",
            v11DefaultCfg, v11Schema),
        out2, true));
    assert(out2.ok && out2.action == PluginImportAction::Updated);
    assert(out2.previousVersion == "1.0.0" && out2.newVersion == "1.1.0");
    assert(out2.wasDisabled);
    assert(lib.isEnabled("pomodoro-timer"));

    // Verify user config survived migration AND new default key "compact" was added
    ConfigMap migrated = lib.configFor("pomodoro-timer");
    assert(migrated.at("mode").asString() == "countdown");
    assert(std::fabs(migrated.at("focusMinutes").asNumber() - 45.0) < 1e-6);
    assert(std::fabs(migrated.at("breakMinutes").asNumber() - 12.0) < 1e-6);
    assert(std::fabs(migrated.at("countdownMinutes").asNumber() - 18.0) < 1e-6);
    assert(migrated.at("compact").asBool() == true);

    // 3. Invalid / security-rejected / oversized (> 512 KB) upgrade MUST NOT overwrite v1.1.0!
    PluginImportOutcome badOut;
    std::string evilBundle = makePluginBundle(
        "pomodoro-timer", "2.0.0",
        R"(["overlay:render"])",
        "<script>fetch('https://evil.example')</script>");
    assert(!lib.importBytesEx(evilBundle, badOut, true));
    assert(!badOut.ok && badOut.action == PluginImportAction::Failed && !badOut.error.empty());

    std::string hugeFile = tmpDir + "/oversized.kuroplugin";
    writeFile(hugeFile, std::string(MaxPluginBytes + 512, ' '));
    PluginImportOutcome hugeOut;
    assert(!lib.importFileEx(hugeFile, hugeOut, true));
    assert(!hugeOut.ok && !hugeOut.error.empty());

    // Existing v1.1.0 plugin + enabled state + custom config are completely intact!
    const InstalledPlugin* intact = lib.find("pomodoro-timer");
    assert(intact != nullptr);
    assert(intact->spec.manifest.version == "1.1.0");
    assert(intact->enabled);
    assert(std::fabs(intact->config.at("focusMinutes").asNumber() - 45.0) < 1e-6);

    // Clean up
    assert(lib.remove("pomodoro-timer"));
    std::remove(hugeFile.c_str());
    std::remove((tmpDir + "/plugins/plugins-state.json").c_str());
    rmdir((tmpDir + "/plugins").c_str());
    rmdir(tmpDir.c_str());
}

static void testBatchRoutingCapsAndFeedback() {
    std::string tmpDir = "/tmp/kurocat_drop_batch_" + std::to_string((long)getpid()) + "_" + std::to_string(std::rand());
    assert(mkdir(tmpDir.c_str(), 0755) == 0);

    std::string fPlugin = tmpDir + "/pomo.kuroplugin";
    std::string fThirdParty = tmpDir + "/custom-clock.kuroplugin.json";
    std::string fAcc = tmpDir + "/ribbon.kuroacc";
    std::string fUnsupported = tmpDir + "/photo.jpg";
    std::string fBadPlugin = tmpDir + "/broken.kuroplugin";

    writeFile(fPlugin, makePluginBundle("pomodoro-timer", "1.0.0"));
    writeFile(fThirdParty, makePluginBundle("custom-clock", "1.0.0", R"(["overlay:render"])", "<div>clock</div>", R"({})", R"([])"));
    writeFile(fAcc, R"({"format":"kuroacc"})");
    writeFile(fUnsupported, "jpeg");
    writeFile(fBadPlugin, "{broken json");

    PluginLibrary lib;
    lib.setDirectoryOverride(tmpDir + "/plugins");

    auto runDrop = [&](const std::vector<std::string>& paths, int lang) {
        auto summary = routeBatchUtf8(
            paths,
            [](const std::string&, DropItemResult& r) { r.status = DropItemStatus::Succeeded; r.displayName = "Cat"; },
            [](const std::string&, DropItemResult& r) { r.status = DropItemStatus::Succeeded; r.displayName = "KB"; },
            [&](const std::string& p, DropItemResult& r) {
                PluginImportOutcome out;
                if (!lib.importFileEx(p, out, true)) {
                    r.status = DropItemStatus::Failed;
                    r.detail = out.error;
                    return;
                }
                r.status = (out.action == PluginImportAction::Updated) ? DropItemStatus::Updated : DropItemStatus::Succeeded;
                r.displayName = out.displayName;
                r.previousVersion = out.previousVersion;
                r.newVersion = out.newVersion;
                r.thirdPartyHtmlNote = !PluginRuntime::isNativelySupported(out.pluginId);
            },
            lang
        );
        return std::make_pair(summary, formatBatchFeedback(summary, lang));
    };

    // 1. Single accessory drop -> reserved non-blocking message in ZH / EN / RU
    for (int lang : {kuro_i18n::LANG_ZH, kuro_i18n::LANG_EN, kuro_i18n::LANG_RU}) {
        auto [sum, fb] = runDrop({fAcc}, lang);
        assert(sum.accessoryCount == 1 && sum.succeededCount == 0 && sum.failedCount == 0);
        assert(!fb.shouldShowModal && fb.severity == FeedbackSeverity::Info);
        assert(fb.message == reservedAccessoryMessage(lang));
    }

    // 2. Single official plugin install -> non-blocking toast, no third-party note
    {
        auto [sum, fb] = runDrop({fPlugin}, kuro_i18n::LANG_ZH);
        assert(sum.pluginInstalledCount == 1 && !sum.hasThirdPartyHtmlNote);
        assert(!fb.shouldShowModal && fb.severity == FeedbackSeverity::Info);
        assert(fb.message.find("v1.0.0") != std::string::npos);
    }

    // 3. Upgrade same plugin to v1.2.0 -> non-blocking feedback includes "v1.0.0 → v1.2.0"
    writeFile(fPlugin, makePluginBundle("pomodoro-timer", "1.2.0"));
    {
        auto [sum, fb] = runDrop({fPlugin}, kuro_i18n::LANG_EN);
        assert(sum.pluginUpdatedCount == 1);
        assert(!fb.shouldShowModal);
        assert(fb.message.find("v1.0.0 \xE2\x86\x92 v1.2.0") != std::string::npos);
    }

    // 4. Single third-party HTML plugin on Win/Linux -> non-blocking warning with honest notice
    {
        auto [sum, fb] = runDrop({fThirdParty}, kuro_i18n::LANG_ZH);
        assert(sum.pluginInstalledCount == 1 && sum.hasThirdPartyHtmlNote);
        assert(!fb.shouldShowModal && fb.severity == FeedbackSeverity::Warning);
        assert(fb.message.find(thirdPartyHtmlNotice(kuro_i18n::LANG_ZH)) != std::string::npos);
    }

    // 5. Single broken plugin -> single modal error (shouldShowModal == true)
    {
        auto [sum, fb] = runDrop({fBadPlugin}, kuro_i18n::LANG_ZH);
        assert(sum.failedCount == 1 && sum.succeededCount == 0);
        assert(fb.shouldShowModal && fb.severity == FeedbackSeverity::Error);
    }

    // 6. Multi-file batch exceeding 16 files -> strictly caps at 16, reports truncatedCount == 4, single non-blocking summary
    {
        std::vector<std::string> batch20;
        batch20.push_back(fPlugin);
        batch20.push_back(fAcc);
        batch20.push_back(fBadPlugin);
        batch20.push_back(fUnsupported);
        while (batch20.size() < 20) batch20.push_back(fPlugin);
        auto [sum, fb] = runDrop(batch20, kuro_i18n::LANG_ZH);
        assert(sum.totalSubmitted == 20);
        assert(sum.processedCount == 16);
        assert(sum.truncatedCount == 4);
        assert(sum.succeededCount == 13);
        assert(sum.accessoryCount == 1);
        assert(sum.failedCount == 1);
        assert(sum.unsupportedCount == 1);
        assert(!fb.shouldShowModal); // merged into ONE non-blocking summary!
        assert(fb.message.find("16") != std::string::npos);
    }

    // 7. All-failed multi-file batch -> single consolidated modal error
    {
        auto [sum, fb] = runDrop({fBadPlugin, fBadPlugin, fAcc}, kuro_i18n::LANG_EN);
        assert(sum.succeededCount == 0 && sum.failedCount == 2 && sum.accessoryCount == 1);
        assert(fb.shouldShowModal && fb.severity == FeedbackSeverity::Error);
        assert(fb.message.find("2 file(s) failed") != std::string::npos);
    }

    lib.remove("pomodoro-timer");
    lib.remove("custom-clock");
    std::remove(fPlugin.c_str());
    std::remove(fThirdParty.c_str());
    std::remove(fAcc.c_str());
    std::remove(fUnsupported.c_str());
    std::remove(fBadPlugin.c_str());
    std::remove((tmpDir + "/plugins/plugins-state.json").c_str());
    rmdir((tmpDir + "/plugins").c_str());
    rmdir(tmpDir.c_str());
}

int main() {
    testSniffAssetKindFromHeader();
    testSniffFileAndHoverState();
    testPluginUpgradePreservesConfigAndRejectsInvalidSafely();
    testBatchRoutingCapsAndFeedback();
    std::cout << "All asset-drop router & plugin upgrade tests passed!\n";
    return 0;
}
