// KuroCat unified drag-and-drop asset router (shared by Windows, Linux & C++ tests).
// Mirrors Sources/AssetDrop.swift on macOS.
// Lightweight sniffing reads at most 4 KB per file, enforces a 16-file batch cap and
// 512 KB plugin hard cap, preserves reserved `.kuroacc` accessory feedback, and merges
// multi-file drops into a single non-blocking summary (avoiding modal storms).
// Header-only, C++17, zero external deps (Debian 10 GCC 8 / MinGW / MSVC clean).
#pragma once
#include "PluginSpec.hpp"
#include "UiLanguage.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace kuro_drop {

static constexpr size_t MaxSniffBytes = 4096;
static constexpr size_t MaxBatchFiles = 16;
static constexpr size_t MaxPluginBytes = kuro_plugin::PluginSpec::MaxBundleBytes; // 512 KB

enum class AssetKind {
    Skin = 0,
    Keyboard = 1,
    Plugin = 2,
    Accessory = 3,
    Unsupported = 4
};

/// Decoupled drag-hover state exposed to the rendering/visual layer.
/// Only mutated while an OS file drag is over the pet window; 0 overhead otherwise.
struct DropHoverState {
    bool active = false;
    AssetKind assetKind = AssetKind::Unsupported;
    int fileCount = 0;
    bool hasSupportedAsset = false;

    bool operator==(const DropHoverState& o) const {
        return active == o.active
            && assetKind == o.assetKind
            && fileCount == o.fileCount
            && hasSupportedAsset == o.hasSupportedAsset;
    }
    bool operator!=(const DropHoverState& o) const { return !(*this == o); }
};

enum class DropItemStatus {
    Succeeded = 0,
    Updated = 1,
    ReservedAccessory = 2,
    Unsupported = 3,
    Failed = 4
};

struct DropItemResult {
    AssetKind kind = AssetKind::Unsupported;
    DropItemStatus status = DropItemStatus::Unsupported;
    std::string fileName;
    std::string displayName;
    std::string previousVersion;
    std::string newVersion;
    std::string detail;
    bool thirdPartyHtmlNote = false;
};

struct DropBatchSummary {
    int totalSubmitted = 0;
    int processedCount = 0;
    int truncatedCount = 0;
    int succeededCount = 0;
    int skinCount = 0;
    int keyboardCount = 0;
    int pluginInstalledCount = 0;
    int pluginUpdatedCount = 0;
    int accessoryCount = 0;
    int unsupportedCount = 0;
    int failedCount = 0;
    bool hasThirdPartyHtmlNote = false;
    std::vector<DropItemResult> items;
};

enum class FeedbackSeverity {
    Silent = 0,
    Info = 1,
    Warning = 2,
    Error = 3
};

struct DropFeedback {
    FeedbackSeverity severity = FeedbackSeverity::Silent;
    bool shouldShowModal = false;
    std::string title;
    std::string message;
};

namespace detail {

inline std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return s;
}

inline bool endsWithAsciiCI(const std::string& s, const char* suffix) {
    std::string low = toLowerAscii(s);
    std::string suf = toLowerAscii(suffix);
    return low.size() >= suf.size() && low.compare(low.size() - suf.size(), suf.size(), suf) == 0;
}

inline std::string baseNameUtf8(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

inline size_t skipBomAndWs(const std::string& s, size_t pos = 0) {
    if (pos == 0 && s.size() >= 3
        && (unsigned char)s[0] == 0xEF
        && (unsigned char)s[1] == 0xBB
        && (unsigned char)s[2] == 0xBF) {
        pos = 3;
    }
    while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
    return pos;
}

inline bool skipJsonString(const std::string& s, size_t& pos, std::string* decodedOut = nullptr) {
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    if (decodedOut) decodedOut->clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '\\') {
            if (pos >= s.size()) return false;
            char esc = s[pos++];
            if (decodedOut) decodedOut->push_back(esc);
            continue;
        }
        if (c == '"') return true;
        if (decodedOut) decodedOut->push_back(c);
    }
    return false;
}

/// Scans top-level keys of a JSON object prefix (<= 4 KB) for `"format": "<value>"`
/// and `"colors": {` without parsing the entire file.
struct JsonHeadHints {
    bool looksLikeJsonObject = false;
    std::string formatValue;
    bool hasColorsObject = false;
};

inline JsonHeadHints inspectJsonHeader(const std::string& rawHead) {
    JsonHeadHints hints;
    const size_t limit = std::min(rawHead.size(), MaxSniffBytes);
    std::string head = rawHead.substr(0, limit);

    size_t pos = skipBomAndWs(head, 0);
    if (pos >= head.size() || head[pos] != '{') return hints;
    hints.looksLikeJsonObject = true;

    int depth = 0;
    bool expectKey = false;
    while (pos < head.size()) {
        pos = skipBomAndWs(head, pos);
        if (pos >= head.size()) break;
        char c = head[pos];
        if (c == '{') {
            ++depth;
            ++pos;
            if (depth == 1) expectKey = true;
            continue;
        }
        if (c == '}') {
            --depth;
            ++pos;
            if (depth <= 0) break;
            continue;
        }
        if (c == '[') {
            ++depth;
            ++pos;
            continue;
        }
        if (c == ']') {
            --depth;
            ++pos;
            continue;
        }
        if (c == ',') {
            ++pos;
            if (depth == 1) expectKey = true;
            continue;
        }
        if (c == '"') {
            std::string tok;
            if (!skipJsonString(head, pos, &tok)) break;
            if (depth == 1 && expectKey) {
                expectKey = false;
                pos = skipBomAndWs(head, pos);
                if (pos < head.size() && head[pos] == ':') {
                    ++pos;
                    pos = skipBomAndWs(head, pos);
                    if (tok == "format" && pos < head.size() && head[pos] == '"') {
                        std::string val;
                        if (skipJsonString(head, pos, &val)) {
                            hints.formatValue = toLowerAscii(val);
                        }
                    } else if (tok == "colors" && pos < head.size() && head[pos] == '{') {
                        hints.hasColorsObject = true;
                    }
                }
            }
            continue;
        }
        ++pos;
    }
    return hints;
}

inline std::string readHeadPosix(const std::string& pathUtf8) {
    FILE* f = std::fopen(pathUtf8.c_str(), "rb");
    if (!f) return {};
    std::string buf(MaxSniffBytes, '\0');
    size_t n = std::fread(&buf[0], 1, MaxSniffBytes, f);
    std::fclose(f);
    buf.resize(n);
    return buf;
}

#ifdef _WIN32
inline std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)std::max(0, n), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)std::max(0, n), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline std::string readHeadWide(const std::wstring& pathWide) {
    HANDLE h = CreateFileW(pathWide.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string buf(MaxSniffBytes, '\0');
    DWORD got = 0;
    BOOL ok = ReadFile(h, &buf[0], (DWORD)MaxSniffBytes, &got, nullptr);
    CloseHandle(h);
    if (!ok) return {};
    buf.resize((size_t)got);
    return buf;
}
#endif

} // namespace detail

inline const char* pickLang(int lang, const char* zh, const char* en, const char* ru) {
    return kuro_i18n::pick(lang < 0 ? kuro_i18n::currentLanguage() : lang, zh, en, ru);
}

inline const char* reservedAccessoryMessage(int lang = -1) {
    return pickLang(lang,
        "配饰直拖安装即将支持，请留意后续版本",
        "Drag-and-drop accessory installation is coming soon. Stay tuned for a future update.",
        "Установка аксессуаров перетаскиванием скоро появится в следующем обновлении.");
}

inline const char* thirdPartyHtmlNotice(int lang = -1) {
    return pickLang(lang,
        "已保存至本地插件库；当前端原生加速官方插件，第三方 HTML 浮层将在后续版本支持",
        "Saved to your local plugin library; this platform natively accelerates official plugins, and third-party HTML overlays will be supported in a future release",
        "Сохранено в локальной библиотеке плагинов; на этой платформе нативно работают официальные плагины, а сторонние HTML-оверлеи появятся в будущих версиях");
}

/// Pure lightweight asset-kind sniffer from filename + first <= 4 KB bytes.
inline AssetKind sniffAssetKindFromHeader(const std::string& fileNameOrPath, const std::string& headerBytes) {
    const std::string base = detail::baseNameUtf8(fileNameOrPath);
    // 1. Compound & dedicated extensions first
    if (detail::endsWithAsciiCI(base, ".kuroplugin.json") || detail::endsWithAsciiCI(base, ".kuroplugin")) {
        return AssetKind::Plugin;
    }
    if (detail::endsWithAsciiCI(base, ".kuroacc.json") || detail::endsWithAsciiCI(base, ".kuroacc")) {
        return AssetKind::Accessory;
    }
    if (detail::endsWithAsciiCI(base, ".kurocat")) {
        return AssetKind::Skin;
    }
    if (detail::endsWithAsciiCI(base, ".kurokb")) {
        return AssetKind::Keyboard;
    }

    // 2. Generic .json (or extensionless JSON sniff): inspect <= 4 KB header
    if (detail::endsWithAsciiCI(base, ".json")) {
        const auto hints = detail::inspectJsonHeader(headerBytes);
        if (!hints.looksLikeJsonObject) return AssetKind::Unsupported;
        if (hints.formatValue == "kuroplugin") return AssetKind::Plugin;
        if (hints.formatValue == "kurocat") return AssetKind::Skin;
        if (hints.formatValue == "kuroacc") return AssetKind::Accessory;
        if (hints.hasColorsObject) return AssetKind::Keyboard;
        return AssetKind::Unsupported;
    }
    return AssetKind::Unsupported;
}

inline AssetKind sniffAssetKindFile(const std::string& pathUtf8) {
    // Fast-path dedicated extensions without any disk I/O during drag hover.
    const std::string base = detail::baseNameUtf8(pathUtf8);
    if (detail::endsWithAsciiCI(base, ".kuroplugin.json") || detail::endsWithAsciiCI(base, ".kuroplugin")) {
        return AssetKind::Plugin;
    }
    if (detail::endsWithAsciiCI(base, ".kuroacc.json") || detail::endsWithAsciiCI(base, ".kuroacc")) {
        return AssetKind::Accessory;
    }
    if (detail::endsWithAsciiCI(base, ".kurocat")) {
        return AssetKind::Skin;
    }
    if (detail::endsWithAsciiCI(base, ".kurokb")) {
        return AssetKind::Keyboard;
    }
    if (!detail::endsWithAsciiCI(base, ".json")) {
        return AssetKind::Unsupported;
    }
#ifdef _WIN32
    std::string head = detail::readHeadWide(detail::utf8ToWide(pathUtf8));
#else
    std::string head = detail::readHeadPosix(pathUtf8);
#endif
    return sniffAssetKindFromHeader(pathUtf8, head);
}

#ifdef _WIN32
inline AssetKind sniffAssetKindFileWide(const std::wstring& pathWide) {
    const std::string pathUtf8 = detail::wideToUtf8(pathWide);
    const std::string base = detail::baseNameUtf8(pathUtf8);
    if (detail::endsWithAsciiCI(base, ".kuroplugin.json") || detail::endsWithAsciiCI(base, ".kuroplugin")) {
        return AssetKind::Plugin;
    }
    if (detail::endsWithAsciiCI(base, ".kuroacc.json") || detail::endsWithAsciiCI(base, ".kuroacc")) {
        return AssetKind::Accessory;
    }
    if (detail::endsWithAsciiCI(base, ".kurocat")) {
        return AssetKind::Skin;
    }
    if (detail::endsWithAsciiCI(base, ".kurokb")) {
        return AssetKind::Keyboard;
    }
    if (!detail::endsWithAsciiCI(base, ".json")) {
        return AssetKind::Unsupported;
    }
    return sniffAssetKindFromHeader(pathUtf8, detail::readHeadWide(pathWide));
}
#endif

/// Computes DropHoverState from a list of dragged file paths (inspects at most MaxBatchFiles).
inline DropHoverState buildHoverState(const std::vector<std::string>& paths) {
    DropHoverState st;
    if (paths.empty()) return st;
    st.active = true;
    st.fileCount = (int)std::min(paths.size(), MaxBatchFiles);
    st.assetKind = AssetKind::Unsupported;
    st.hasSupportedAsset = false;

    const size_t n = std::min(paths.size(), MaxBatchFiles);
    for (size_t i = 0; i < n; ++i) {
        AssetKind k = sniffAssetKindFile(paths[i]);
        if (k != AssetKind::Unsupported) {
            if (!st.hasSupportedAsset) {
                st.assetKind = k;
                st.hasSupportedAsset = true;
            }
        }
    }
    return st;
}

#ifdef _WIN32
inline DropHoverState buildHoverStateWide(const std::vector<std::wstring>& paths) {
    DropHoverState st;
    if (paths.empty()) return st;
    st.active = true;
    st.fileCount = (int)std::min(paths.size(), MaxBatchFiles);
    st.assetKind = AssetKind::Unsupported;
    st.hasSupportedAsset = false;

    const size_t n = std::min(paths.size(), MaxBatchFiles);
    for (size_t i = 0; i < n; ++i) {
        AssetKind k = sniffAssetKindFileWide(paths[i]);
        if (k != AssetKind::Unsupported) {
            if (!st.hasSupportedAsset) {
                st.assetKind = k;
                st.hasSupportedAsset = true;
            }
        }
    }
    return st;
}
#endif

inline std::string formatVersionTransition(const std::string& prevVer, const std::string& newVer) {
    if (!prevVer.empty() && !newVer.empty() && prevVer != newVer) {
        return "v" + prevVer + " \xE2\x86\x92 v" + newVer; // UTF-8 "→"
    }
    if (!newVer.empty()) return "v" + newVer;
    return {};
}

/// Converts a DropBatchSummary into exactly ONE consolidated DropFeedback message
/// (non-blocking toast/balloon on success/partial/reserved, single error dialog only on total failure).
inline DropFeedback formatBatchFeedback(const DropBatchSummary& s, int lang = -1) {
    DropFeedback fb;
    if (s.processedCount <= 0) return fb;

    auto tr = [lang](const char* zh, const char* en, const char* ru) -> std::string {
        return pickLang(lang, zh, en, ru);
    };

    // Single-file concise feedback
    if (s.processedCount == 1 && s.truncatedCount == 0 && s.items.size() == 1) {
        const auto& it = s.items[0];
        if (it.status == DropItemStatus::ReservedAccessory) {
            fb.severity = FeedbackSeverity::Info;
            fb.shouldShowModal = false;
            fb.title = tr("KuroCat 配饰", "KuroCat Accessories", "Аксессуары KuroCat");
            fb.message = reservedAccessoryMessage(lang);
            return fb;
        }
        if (it.status == DropItemStatus::Unsupported) {
            fb.severity = FeedbackSeverity::Info;
            fb.shouldShowModal = false;
            fb.title = "KuroCat";
            fb.message = tr(
                "不支持此文件格式，请拖入 .kurocat / .kurokb / .kuroplugin 文件",
                "Unsupported file format. Drop a .kurocat, .kurokb, or .kuroplugin file.",
                "Неподдерживаемый формат. Перетащите файл .kurocat, .kurokb или .kuroplugin.");
            return fb;
        }
        if (it.status == DropItemStatus::Failed) {
            fb.severity = FeedbackSeverity::Error;
            fb.shouldShowModal = true;
            if (it.kind == AssetKind::Plugin) {
                fb.title = tr("导入插件失败", "Plugin Import Failed", "Ошибка импорта плагина");
            } else if (it.kind == AssetKind::Keyboard) {
                fb.title = tr("无法导入这个键盘皮肤", "Failed to Import Keyboard Skin", "Не удалось импортировать скин клавиатуры");
            } else {
                fb.title = tr("无法导入这个皮肤", "Couldn't Import This Skin", "Не удалось импортировать скин");
            }
            std::string reason = it.detail.empty()
                ? tr("文件校验未通过", "Validation failed", "Проверка файла не пройдена")
                : it.detail;
            fb.message = it.fileName.empty()
                ? reason
                : (tr("「", "\"", "«") + it.fileName + tr("」：", "\": ", "»: ") + reason);
            return fb;
        }

        // Single-file success / update
        fb.severity = it.thirdPartyHtmlNote ? FeedbackSeverity::Warning : FeedbackSeverity::Info;
        fb.shouldShowModal = false;
        const std::string name = it.displayName.empty() ? it.fileName : it.displayName;
        if (it.kind == AssetKind::Plugin) {
            fb.title = tr("KuroCat 插件", "KuroCat Plugins", "Плагины KuroCat");
            if (it.status == DropItemStatus::Updated) {
                std::string verSpan = formatVersionTransition(it.previousVersion, it.newVersion);
                std::string verSuffix = verSpan.empty() ? "" : (" (" + verSpan + ")");
                fb.message = tr("✓ 已更新插件「", "✓ Updated plugin \"", "✓ Плагин обновлён: «")
                    + name + tr("」", "\"", "»") + verSuffix;
            } else {
                std::string verSuffix = it.newVersion.empty() ? "" : (" (v" + it.newVersion + ")");
                fb.message = tr("✓ 已安装并启用插件「", "✓ Installed & enabled plugin \"", "✓ Установлен и включён плагин «")
                    + name + tr("」", "\"", "»") + verSuffix;
            }
            if (it.thirdPartyHtmlNote) {
                fb.message += "\n" + std::string(thirdPartyHtmlNotice(lang));
            }
        } else if (it.kind == AssetKind::Keyboard) {
            fb.title = tr("KuroCat 键盘皮肤", "KuroCat Keyboard Skin", "Скин клавиатуры KuroCat");
            fb.message = it.detail.empty()
                ? (tr("✓ 已换上键盘皮肤「", "✓ Now using keyboard skin \"", "✓ Установлен скин клавиатуры «") + name + tr("」", "\"", "»"))
                : it.detail;
        } else {
            fb.title = tr("KuroCat 换装间", "KuroCat Dressing Room", "Гардероб KuroCat");
            fb.message = it.detail.empty()
                ? (tr("✓ 已换上「", "✓ Now wearing \"", "✓ Надет скин «") + name + tr("」", "\"", "»"))
                : it.detail;
        }
        return fb;
    }

    // Multi-file batch feedback (always merged into ONE summary)
    if (s.succeededCount > 0) {
        fb.severity = (s.failedCount > 0 || s.hasThirdPartyHtmlNote || s.truncatedCount > 0)
            ? FeedbackSeverity::Warning : FeedbackSeverity::Info;
        fb.shouldShowModal = false;
        fb.title = tr("KuroCat 批量导入", "KuroCat Batch Import", "Пакетный импорт KuroCat");

        std::vector<std::string> parts;
        int totalPlugins = s.pluginInstalledCount + s.pluginUpdatedCount;
        if (totalPlugins > 0) {
            if (s.pluginUpdatedCount > 0 && s.pluginInstalledCount > 0) {
                parts.push_back(tr("插件新装 ", "plugins installed ", "плагинов устан. ") + std::to_string(s.pluginInstalledCount)
                    + tr("/更新 ", "/updated ", "/обновл. ") + std::to_string(s.pluginUpdatedCount));
            } else if (s.pluginUpdatedCount > 0) {
                parts.push_back(tr("更新插件 ", "plugins updated ", "обновлено плагинов ") + std::to_string(s.pluginUpdatedCount));
            } else {
                parts.push_back(tr("插件 ", "plugins ", "плагинов ") + std::to_string(s.pluginInstalledCount));
            }
        }
        if (s.skinCount > 0) {
            parts.push_back(tr("皮肤 ", "skins ", "скинов ") + std::to_string(s.skinCount));
        }
        if (s.keyboardCount > 0) {
            parts.push_back(tr("键盘 ", "keyboards ", "клавиатур ") + std::to_string(s.keyboardCount));
        }
        std::string breakdown;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) breakdown += tr("、", ", ", ", ");
            breakdown += parts[i];
        }
        fb.message = tr("✓ 已导入 ", "✓ Imported ", "✓ Импортировано: ") + std::to_string(s.succeededCount)
            + tr(" 项", " item(s)", " шт.");
        if (!breakdown.empty()) fb.message += " (" + breakdown + ")";
        if (s.accessoryCount > 0) {
            fb.message += tr("；配饰 ", "; ", "; аксессуары ") + std::to_string(s.accessoryCount)
                + tr(" 项即将支持", " accessory file(s) coming soon", " скоро появятся");
        }
        if (s.failedCount > 0) {
            fb.message += tr("；", "; ", "; ") + std::to_string(s.failedCount)
                + tr(" 项失败", " failed", " с ошибкой");
        }
        if (s.unsupportedCount > 0) {
            fb.message += tr("；", "; ", "; ") + std::to_string(s.unsupportedCount)
                + tr(" 项不支持", " unsupported", " не подд.");
        }
        if (s.truncatedCount > 0) {
            fb.message += tr("（单次上限 16 个，已忽略其余 ", " (16-file limit; skipped ", " (лимит 16 файлов; пропущено ")
                + std::to_string(s.truncatedCount) + tr(" 个）", " extra)", ")");
        }
        if (s.hasThirdPartyHtmlNote) {
            fb.message += "\n" + std::string(thirdPartyHtmlNotice(lang));
        }
        return fb;
    }

    // 0 succeeded, >= 1 failed -> single consolidated error prompt
    if (s.failedCount > 0) {
        fb.severity = FeedbackSeverity::Error;
        fb.shouldShowModal = true;
        fb.title = tr("批量导入失败", "Import Failed", "Ошибка импорта");
        std::string body = tr("共有 ", "", "Не удалось импортировать файлов: ") + std::to_string(s.failedCount)
            + tr(" 个文件导入失败：", " file(s) failed to import:", ":");
        int listed = 0;
        for (const auto& it : s.items) {
            if (it.status != DropItemStatus::Failed) continue;
            if (listed < 4) {
                body += "\n• " + it.fileName + ": " + it.detail;
            }
            ++listed;
        }
        if (listed > 4) {
            body += "\n• " + tr("其余 ", "...and ", "и ещё ") + std::to_string(listed - 4)
                + tr(" 项已省略", " more", "");
        }
        if (s.accessoryCount > 0) {
            body += "\n\n" + std::string(reservedAccessoryMessage(lang));
        }
        fb.message = body;
        return fb;
    }

    // 0 succeeded, 0 failed, >= 1 accessory
    if (s.accessoryCount > 0) {
        fb.severity = FeedbackSeverity::Info;
        fb.shouldShowModal = false;
        fb.title = tr("KuroCat 配饰", "KuroCat Accessories", "Аксессуары KuroCat");
        fb.message = reservedAccessoryMessage(lang);
        return fb;
    }

    // Only unsupported files
    fb.severity = FeedbackSeverity::Info;
    fb.shouldShowModal = false;
    fb.title = "KuroCat";
    fb.message = tr(
        "未识别到可导入的 KuroCat 资源（支持 .kurocat / .kurokb / .kuroplugin）",
        "No supported KuroCat assets found (.kurocat, .kurokb, .kuroplugin).",
        "Поддерживаемые файлы KuroCat не найдены (.kurocat, .kurokb, .kuroplugin).");
    return fb;
}

/// Processes a batch of dropped UTF-8 paths (enforcing MaxBatchFiles = 16) via platform handlers.
/// Handlers take `(const std::string& path, DropItemResult& result)` and fill result.status/displayName/detail.
template <typename SkinFn, typename KbFn, typename PluginFn>
inline DropBatchSummary routeBatchUtf8(
    const std::vector<std::string>& paths,
    SkinFn&& onSkin,
    KbFn&& onKeyboard,
    PluginFn&& onPlugin,
    int lang = -1
) {
    DropBatchSummary summary;
    summary.totalSubmitted = (int)paths.size();
    const size_t limit = std::min(paths.size(), MaxBatchFiles);
    summary.processedCount = (int)limit;
    summary.truncatedCount = (int)(paths.size() - limit);

    for (size_t i = 0; i < limit; ++i) {
        const std::string& p = paths[i];
        DropItemResult res;
        res.kind = sniffAssetKindFile(p);
        res.fileName = detail::baseNameUtf8(p);

        switch (res.kind) {
            case AssetKind::Skin:
                onSkin(p, res);
                break;
            case AssetKind::Keyboard:
                onKeyboard(p, res);
                break;
            case AssetKind::Plugin:
                onPlugin(p, res);
                break;
            case AssetKind::Accessory:
                res.status = DropItemStatus::ReservedAccessory;
                res.detail = reservedAccessoryMessage(lang);
                break;
            case AssetKind::Unsupported:
                res.status = DropItemStatus::Unsupported;
                break;
        }

        switch (res.status) {
            case DropItemStatus::Succeeded:
                ++summary.succeededCount;
                if (res.kind == AssetKind::Skin) ++summary.skinCount;
                else if (res.kind == AssetKind::Keyboard) ++summary.keyboardCount;
                else if (res.kind == AssetKind::Plugin) ++summary.pluginInstalledCount;
                break;
            case DropItemStatus::Updated:
                ++summary.succeededCount;
                if (res.kind == AssetKind::Plugin) ++summary.pluginUpdatedCount;
                break;
            case DropItemStatus::ReservedAccessory:
                ++summary.accessoryCount;
                break;
            case DropItemStatus::Unsupported:
                ++summary.unsupportedCount;
                break;
            case DropItemStatus::Failed:
                ++summary.failedCount;
                break;
        }
        if (res.thirdPartyHtmlNote) summary.hasThirdPartyHtmlNote = true;
        summary.items.push_back(std::move(res));
    }
    return summary;
}

#ifdef _WIN32
template <typename SkinFn, typename KbFn, typename PluginFn>
inline DropBatchSummary routeBatchWide(
    const std::vector<std::wstring>& paths,
    SkinFn&& onSkin,
    KbFn&& onKeyboard,
    PluginFn&& onPlugin,
    int lang = -1
) {
    DropBatchSummary summary;
    summary.totalSubmitted = (int)paths.size();
    const size_t limit = std::min(paths.size(), MaxBatchFiles);
    summary.processedCount = (int)limit;
    summary.truncatedCount = (int)(paths.size() - limit);

    for (size_t i = 0; i < limit; ++i) {
        const std::wstring& p = paths[i];
        DropItemResult res;
        res.kind = sniffAssetKindFileWide(p);
        res.fileName = detail::baseNameUtf8(detail::wideToUtf8(p));

        switch (res.kind) {
            case AssetKind::Skin:
                onSkin(p, res);
                break;
            case AssetKind::Keyboard:
                onKeyboard(p, res);
                break;
            case AssetKind::Plugin:
                onPlugin(p, res);
                break;
            case AssetKind::Accessory:
                res.status = DropItemStatus::ReservedAccessory;
                res.detail = reservedAccessoryMessage(lang);
                break;
            case AssetKind::Unsupported:
                res.status = DropItemStatus::Unsupported;
                break;
        }

        switch (res.status) {
            case DropItemStatus::Succeeded:
                ++summary.succeededCount;
                if (res.kind == AssetKind::Skin) ++summary.skinCount;
                else if (res.kind == AssetKind::Keyboard) ++summary.keyboardCount;
                else if (res.kind == AssetKind::Plugin) ++summary.pluginInstalledCount;
                break;
            case DropItemStatus::Updated:
                ++summary.succeededCount;
                if (res.kind == AssetKind::Plugin) ++summary.pluginUpdatedCount;
                break;
            case DropItemStatus::ReservedAccessory:
                ++summary.accessoryCount;
                break;
            case DropItemStatus::Unsupported:
                ++summary.unsupportedCount;
                break;
            case DropItemStatus::Failed:
                ++summary.failedCount;
                break;
        }
        if (res.thirdPartyHtmlNote) summary.hasThirdPartyHtmlNote = true;
        summary.items.push_back(std::move(res));
    }
    return summary;
}
#endif

} // namespace kuro_drop
