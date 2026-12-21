// KuroCat unified drag-and-drop asset router for macOS.
// Mirrors shared/AssetDrop.hpp (Windows / Linux) with identical limits and semantics:
// - Lightweight header sniffing <= 4 KB
// - Batch limit <= 16 files
// - Plugin bundle hard cap <= 512 KB
// - Reserved `.kuroacc` slot feedback
// - Consolidated single feedback for batch drops (non-blocking toast for success/info)
import Foundation

enum KuroAssetKind: String, Equatable {
    case skin
    case keyboard
    case plugin
    case accessory
    case unsupported
}

/// Decoupled drag-hover state exposed to the rendering/visual layer.
/// Only mutated while an OS file drag hovers over the cat window; 0 overhead otherwise.
struct DropHoverState: Equatable {
    var active: Bool = false
    var assetKind: KuroAssetKind = .unsupported
    var fileCount: Int = 0
    var hasSupportedAsset: Bool = false
}

enum DropItemStatus: Equatable {
    case succeeded
    case updated
    case reservedAccessory
    case unsupported
    case failed
}

struct DropItemResult {
    var kind: KuroAssetKind = .unsupported
    var status: DropItemStatus = .unsupported
    var fileName: String = ""
    var displayName: String = ""
    var previousVersion: String = ""
    var newVersion: String = ""
    var detail: String = ""
}

struct DropBatchSummary {
    var totalSubmitted: Int = 0
    var processedCount: Int = 0
    var truncatedCount: Int = 0
    var succeededCount: Int = 0
    var skinCount: Int = 0
    var keyboardCount: Int = 0
    var pluginInstalledCount: Int = 0
    var pluginUpdatedCount: Int = 0
    var accessoryCount: Int = 0
    var unsupportedCount: Int = 0
    var failedCount: Int = 0
    var items: [DropItemResult] = []
}

enum DropFeedbackSeverity: Equatable {
    case silent
    case info
    case warning
    case error
}

struct DropFeedback {
    var severity: DropFeedbackSeverity = .silent
    var shouldShowModal: Bool = false
    var title: String = ""
    var message: String = ""
}

enum KuroDropRouter {
    static let maxSniffBytes = 4096
    static let maxBatchFiles = 16
    static let maxPluginBytes = PluginSpec.maxBundleBytes

    static var reservedAccessoryMessage: String {
        L(
            "配饰直拖安装即将支持，请留意后续版本",
            "Drag-and-drop accessory installation is coming soon. Stay tuned for a future update.",
            "Установка аксессуаров перетаскиванием скоро появится в следующем обновлении."
        )
    }

    private struct JsonHeadHints {
        var looksLikeJsonObject = false
        var formatValue = ""
        var hasColorsObject = false
    }

    private static func skipBomAndWs(_ bytes: [UInt8], from start: Int) -> Int {
        var i = start
        if i == 0 && bytes.count >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF {
            i = 3
        }
        while i < bytes.count {
            let b = bytes[i]
            if b == 0x20 || b == 0x09 || b == 0x0A || b == 0x0D { i += 1 } else { break }
        }
        return i
    }

    private static func readJsonString(_ bytes: [UInt8], index: inout Int) -> String? {
        guard index < bytes.count, bytes[index] == 0x22 else { return nil } // '"'
        index += 1
        var out: [UInt8] = []
        while index < bytes.count {
            let b = bytes[index]
            index += 1
            if b == 0x5C { // '\'
                guard index < bytes.count else { return nil }
                out.append(bytes[index])
                index += 1
                continue
            }
            if b == 0x22 { // '"'
                return String(bytes: out, encoding: .utf8) ?? ""
            }
            out.append(b)
        }
        return nil
    }

    private static func inspectJsonHeader(_ data: Data) -> JsonHeadHints {
        var hints = JsonHeadHints()
        let bytes = Array(data.prefix(maxSniffBytes))
        var pos = skipBomAndWs(bytes, from: 0)
        guard pos < bytes.count, bytes[pos] == 0x7B else { return hints } // '{'
        hints.looksLikeJsonObject = true

        var depth = 0
        var expectKey = false
        while pos < bytes.count {
            pos = skipBomAndWs(bytes, from: pos)
            guard pos < bytes.count else { break }
            let b = bytes[pos]
            if b == 0x7B { // '{'
                depth += 1
                pos += 1
                if depth == 1 { expectKey = true }
            } else if b == 0x7D { // '}'
                depth -= 1
                pos += 1
                if depth <= 0 { break }
            } else if b == 0x5B { // '['
                depth += 1
                pos += 1
            } else if b == 0x5D { // ']'
                depth -= 1
                pos += 1
            } else if b == 0x2C { // ','
                pos += 1
                if depth == 1 { expectKey = true }
            } else if b == 0x22 { // '"'
                guard let tok = readJsonString(bytes, index: &pos) else { break }
                if depth == 1 && expectKey {
                    expectKey = false
                    pos = skipBomAndWs(bytes, from: pos)
                    if pos < bytes.count, bytes[pos] == 0x3A { // ':'
                        pos += 1
                        pos = skipBomAndWs(bytes, from: pos)
                        if tok == "format", pos < bytes.count, bytes[pos] == 0x22 {
                            if let val = readJsonString(bytes, index: &pos) {
                                hints.formatValue = val.lowercased()
                            }
                        } else if tok == "colors", pos < bytes.count, bytes[pos] == 0x7B {
                            hints.hasColorsObject = true
                        }
                    }
                }
            } else {
                pos += 1
            }
        }
        return hints
    }

    static func sniffAssetKind(fileName: String, headerData: Data) -> KuroAssetKind {
        let lower = (fileName as NSString).lastPathComponent.lowercased()
        if lower.hasSuffix(".kuroplugin.json") || lower.hasSuffix(".kuroplugin") {
            return .plugin
        }
        if lower.hasSuffix(".kuroacc.json") || lower.hasSuffix(".kuroacc") {
            return .accessory
        }
        if lower.hasSuffix(".kurocat") {
            return .skin
        }
        if lower.hasSuffix(".kurokb") {
            return .keyboard
        }
        if lower.hasSuffix(".json") {
            let hints = inspectJsonHeader(headerData)
            guard hints.looksLikeJsonObject else { return .unsupported }
            if hints.formatValue == "kuroplugin" { return .plugin }
            if hints.formatValue == "kurocat" { return .skin }
            if hints.formatValue == "kuroacc" { return .accessory }
            if hints.hasColorsObject { return .keyboard }
        }
        return .unsupported
    }

    static func sniffAssetKind(url: URL) -> KuroAssetKind {
        let name = url.lastPathComponent
        let lower = name.lowercased()
        if lower.hasSuffix(".kuroplugin.json") || lower.hasSuffix(".kuroplugin") { return .plugin }
        if lower.hasSuffix(".kuroacc.json") || lower.hasSuffix(".kuroacc") { return .accessory }
        if lower.hasSuffix(".kurocat") { return .skin }
        if lower.hasSuffix(".kurokb") { return .keyboard }
        guard lower.hasSuffix(".json") else { return .unsupported }
        guard let fh = try? FileHandle(forReadingFrom: url) else { return .unsupported }
        defer { try? fh.close() }
        let head = (try? fh.read(upToCount: maxSniffBytes)) ?? Data()
        return sniffAssetKind(fileName: name, headerData: head)
    }

    static func buildHoverState(urls: [URL]) -> DropHoverState {
        guard !urls.isEmpty else { return DropHoverState() }
        let capped = urls.prefix(maxBatchFiles)
        var state = DropHoverState(active: true, assetKind: .unsupported, fileCount: capped.count, hasSupportedAsset: false)
        for url in capped {
            let kind = sniffAssetKind(url: url)
            if kind != .unsupported {
                if !state.hasSupportedAsset {
                    state.assetKind = kind
                    state.hasSupportedAsset = true
                }
            }
        }
        return state
    }

    static func formatVersionTransition(previous: String, current: String) -> String {
        if !previous.isEmpty && !current.isEmpty && previous != current {
            return "v\(previous) → v\(current)"
        }
        if !current.isEmpty { return "v\(current)" }
        return ""
    }

    static func routeBatch(
        urls: [URL],
        onSkin: (URL) -> DropItemResult,
        onKeyboard: (URL) -> DropItemResult,
        onPlugin: (URL) -> DropItemResult
    ) -> DropBatchSummary {
        var summary = DropBatchSummary()
        summary.totalSubmitted = urls.count
        let limit = min(urls.count, maxBatchFiles)
        summary.processedCount = limit
        summary.truncatedCount = urls.count - limit

        for i in 0..<limit {
            let url = urls[i]
            let kind = sniffAssetKind(url: url)
            var res: DropItemResult
            switch kind {
            case .skin:
                res = onSkin(url)
            case .keyboard:
                res = onKeyboard(url)
            case .plugin:
                res = onPlugin(url)
            case .accessory:
                res = DropItemResult(
                    kind: .accessory,
                    status: .reservedAccessory,
                    fileName: url.lastPathComponent,
                    detail: reservedAccessoryMessage
                )
            case .unsupported:
                res = DropItemResult(
                    kind: .unsupported,
                    status: .unsupported,
                    fileName: url.lastPathComponent
                )
            }
            res.kind = kind
            if res.fileName.isEmpty { res.fileName = url.lastPathComponent }

            switch res.status {
            case .succeeded:
                summary.succeededCount += 1
                switch kind {
                case .skin: summary.skinCount += 1
                case .keyboard: summary.keyboardCount += 1
                case .plugin: summary.pluginInstalledCount += 1
                default: break
                }
            case .updated:
                summary.succeededCount += 1
                if kind == .plugin { summary.pluginUpdatedCount += 1 }
            case .reservedAccessory:
                summary.accessoryCount += 1
            case .unsupported:
                summary.unsupportedCount += 1
            case .failed:
                summary.failedCount += 1
            }
            summary.items.append(res)
        }
        return summary
    }

    static func formatBatchFeedback(_ s: DropBatchSummary) -> DropFeedback {
        guard s.processedCount > 0 else { return DropFeedback() }

        // Single-file concise feedback
        if s.processedCount == 1 && s.truncatedCount == 0, let it = s.items.first {
            switch it.status {
            case .reservedAccessory:
                return DropFeedback(
                    severity: .info,
                    shouldShowModal: false,
                    title: L("KuroCat 配饰", "KuroCat Accessories", "Аксессуары KuroCat"),
                    message: reservedAccessoryMessage
                )
            case .unsupported:
                return DropFeedback(
                    severity: .info,
                    shouldShowModal: false,
                    title: "KuroCat",
                    message: L(
                        "不支持此文件格式，请拖入 .kurocat / .kurokb / .kuroplugin 文件",
                        "Unsupported file format. Drop a .kurocat, .kurokb, or .kuroplugin file.",
                        "Неподдерживаемый формат. Перетащите .kurocat, .kurokb или .kuroplugin."
                    )
                )
            case .failed:
                let title: String
                switch it.kind {
                case .plugin: title = L("导入插件失败", "Plugin Import Failed", "Ошибка импорта плагина")
                case .keyboard: title = L("无法导入这个键盘皮肤", "Failed to Import Keyboard Skin", "Не удалось импортировать скин клавиатуры")
                default: title = L("无法导入这个皮肤", "Couldn't Import This Skin", "Не удалось импортировать скин")
                }
                let reason = it.detail.isEmpty ? L("文件校验未通过", "Validation failed", "Проверка файла не пройдена") : it.detail
                let msg = it.fileName.isEmpty
                    ? reason
                    : L("「\(it.fileName)」：\(reason)", "“\(it.fileName)”: \(reason)", "«\(it.fileName)»: \(reason)")
                return DropFeedback(severity: .error, shouldShowModal: true, title: title, message: msg)
            case .succeeded, .updated:
                let name = it.displayName.isEmpty ? it.fileName : it.displayName
                switch it.kind {
                case .plugin:
                    let msg: String
                    if it.status == .updated {
                        let ver = formatVersionTransition(previous: it.previousVersion, current: it.newVersion)
                        let verSuffix = ver.isEmpty ? "" : " (\(ver))"
                        msg = L("已更新插件「\(name)」\(verSuffix)", "Updated plugin “\(name)”\(verSuffix)", "Плагин обновлён: «\(name)»\(verSuffix)")
                    } else {
                        let verSuffix = it.newVersion.isEmpty ? "" : " (v\(it.newVersion))"
                        msg = L("已启用插件「\(name)」\(verSuffix)", "Plugin enabled: \(name)\(verSuffix)", "Плагин включён: \(name)\(verSuffix)")
                    }
                    return DropFeedback(
                        severity: .info,
                        shouldShowModal: false,
                        title: L("KuroCat 插件", "KuroCat Plugins", "Плагины KuroCat"),
                        message: msg
                    )
                case .keyboard:
                    let msg = it.detail.isEmpty
                        ? L("已换上键盘皮肤「\(name)」", "Now using keyboard skin “\(name)”", "Установлен скин клавиатуры «\(name)»")
                        : it.detail
                    return DropFeedback(
                        severity: .info,
                        shouldShowModal: false,
                        title: L("KuroCat 键盘皮肤", "KuroCat Keyboard Skin", "Скин клавиатуры KuroCat"),
                        message: msg
                    )
                default:
                    let msg = it.detail.isEmpty
                        ? L("已换上「\(name)」", "Now wearing “\(name)”", "Надет скин «\(name)»")
                        : it.detail
                    return DropFeedback(
                        severity: .info,
                        shouldShowModal: false,
                        title: L("KuroCat 换装间", "KuroCat Dressing Room", "Гардероб KuroCat"),
                        message: msg
                    )
                }
            }
        }

        // Multi-file merged summary
        if s.succeededCount > 0 {
            var parts: [String] = []
            let totalPlugins = s.pluginInstalledCount + s.pluginUpdatedCount
            if totalPlugins > 0 {
                if s.pluginUpdatedCount > 0 && s.pluginInstalledCount > 0 {
                    parts.append(L(
                        "插件新装 \(s.pluginInstalledCount)/更新 \(s.pluginUpdatedCount)",
                        "plugins installed \(s.pluginInstalledCount)/updated \(s.pluginUpdatedCount)",
                        "плагинов устан. \(s.pluginInstalledCount)/обновл. \(s.pluginUpdatedCount)"
                    ))
                } else if s.pluginUpdatedCount > 0 {
                    parts.append(L("更新插件 \(s.pluginUpdatedCount)", "plugins updated \(s.pluginUpdatedCount)", "обновлено плагинов \(s.pluginUpdatedCount)"))
                } else {
                    parts.append(L("插件 \(s.pluginInstalledCount)", "plugins \(s.pluginInstalledCount)", "плагинов \(s.pluginInstalledCount)"))
                }
            }
            if s.skinCount > 0 {
                parts.append(L("皮肤 \(s.skinCount)", "skins \(s.skinCount)", "скинов \(s.skinCount)"))
            }
            if s.keyboardCount > 0 {
                parts.append(L("键盘 \(s.keyboardCount)", "keyboards \(s.keyboardCount)", "клавиатур \(s.keyboardCount)"))
            }
            let sep = L("、", ", ", ", ")
            var msg = L("已导入 \(s.succeededCount) 项", "Imported \(s.succeededCount) item(s)", "Импортировано: \(s.succeededCount)")
            if !parts.isEmpty { msg += " (\(parts.joined(separator: sep)))" }
            if s.accessoryCount > 0 {
                msg += L("；配饰 \(s.accessoryCount) 项即将支持", "; \(s.accessoryCount) accessory file(s) coming soon", "; аксессуары (\(s.accessoryCount)) скоро появятся")
            }
            if s.failedCount > 0 {
                msg += L("；\(s.failedCount) 项失败", "; \(s.failedCount) failed", "; ошибок: \(s.failedCount)")
            }
            if s.unsupportedCount > 0 {
                msg += L("；\(s.unsupportedCount) 项不支持", "; \(s.unsupportedCount) unsupported", "; не подд.: \(s.unsupportedCount)")
            }
            if s.truncatedCount > 0 {
                msg += L("（单次上限 16 个，已忽略其余 \(s.truncatedCount) 个）", " (16-file limit; skipped \(s.truncatedCount) extra)", " (лимит 16 файлов; пропущено \(s.truncatedCount))")
            }
            return DropFeedback(
                severity: (s.failedCount > 0 || s.truncatedCount > 0) ? .warning : .info,
                shouldShowModal: false,
                title: L("KuroCat 批量导入", "KuroCat Batch Import", "Пакетный импорт KuroCat"),
                message: msg
            )
        }

        if s.failedCount > 0 {
            var body = L("共有 \(s.failedCount) 个文件导入失败：", "\(s.failedCount) file(s) failed to import:", "Не удалось импортировать файлов: \(s.failedCount):")
            var listed = 0
            for it in s.items where it.status == .failed {
                if listed < 4 {
                    body += "\n• \(it.fileName): \(it.detail)"
                }
                listed += 1
            }
            if listed > 4 {
                body += "\n• " + L("其余 \(listed - 4) 项已省略", "...and \(listed - 4) more", "и ещё \(listed - 4)")
            }
            if s.accessoryCount > 0 {
                body += "\n\n" + reservedAccessoryMessage
            }
            return DropFeedback(
                severity: .error,
                shouldShowModal: true,
                title: L("批量导入失败", "Import Failed", "Ошибка импорта"),
                message: body
            )
        }

        if s.accessoryCount > 0 {
            return DropFeedback(
                severity: .info,
                shouldShowModal: false,
                title: L("KuroCat 配饰", "KuroCat Accessories", "Аксессуары KuroCat"),
                message: reservedAccessoryMessage
            )
        }

        return DropFeedback(
            severity: .info,
            shouldShowModal: false,
            title: "KuroCat",
            message: L(
                "未识别到可导入的 KuroCat 资源（支持 .kurocat / .kurokb / .kuroplugin）",
                "No supported KuroCat assets found (.kurocat, .kurokb, .kuroplugin).",
                "Поддерживаемые файлы KuroCat не найдены (.kurocat, .kurokb, .kuroplugin)."
            )
        )
    }
}
