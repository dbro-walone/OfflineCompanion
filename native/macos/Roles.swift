import Cocoa
import ImageIO

/// Roles stay outside the public build. Only decode bounded PNG layers used by
/// the shared rig. Never run plug-ins or accept remote resources from role files.
struct MacRole {
    let parts: [String: NSImage]
    let desk: Bool

    private static let keys = Set([
        "helmet","glance","happy","cap","sip","sleep","jacket","upperArm","forearm",
        "trouser","boot","glove","wavePalm","cup","blink","smile","focus","turn","purse","press","grip"
    ])

    static func load(_ directory: URL, desk: Bool) -> MacRole? {
        let file = directory.appendingPathComponent(desk ? "Desk.role" : "Standing.role")
        guard file.isFileURL,
              let attrs = try? file.resourceValues(forKeys: [.fileSizeKey,.isRegularFileKey,.isSymbolicLinkKey]),
              attrs.isRegularFile == true, attrs.isSymbolicLink != true,
              let size = attrs.fileSize, size > 0, size <= 16*1024*1024,
              let data = try? Data(contentsOf: file),
              let obj = try? JSONSerialization.jsonObject(with: data) as? [String:Any],
              obj["renderStyle"] as? String == "pilot", obj["formatVersion"] as? Int == 2,
              ((obj["partTextureOptions"] as? [String:Any])?["deskPose"] as? Bool ?? false) == desk,
              let layers = obj["partTextures"] as? [String:String] else { return nil }
        var result = [String:NSImage]()
        for key in keys {
            guard let base64 = layers[key],
                  let png = Data(base64Encoded: base64),
                  png.starts(with: [137,80,78,71,13,10,26,10]),
                  let source = CGImageSourceCreateWithData(png as CFData,nil),
                  let info = CGImageSourceCopyPropertiesAtIndex(source,0,nil) as? [CFString:Any],
                  let w = info[kCGImagePropertyPixelWidth] as? Int,
                  let h = info[kCGImagePropertyPixelHeight] as? Int,
                  (1...512).contains(w), (1...512).contains(h),
                  let image = CGImageSourceCreateImageAtIndex(source,0,[kCGImageSourceShouldCacheImmediately:true] as CFDictionary)
            else { return nil }
            result[key] = NSImage(cgImage: image, size: NSSize(width: w, height: h))
        }
        return MacRole(parts: result, desk: desk)
    }

    static func pair(_ directory: URL) -> [MacRole]? {
        guard let primary = load(directory, desk: true) else { return nil }
        var list = [primary]
        if let secondary = load(directory, desk: false) { list.append(secondary) }
        return list
    }

    static func locate() -> [MacRole]? {
        let app = Bundle.main.bundleURL
        let defaults = UserDefaults.standard
        var paths = [app.deletingLastPathComponent().appendingPathComponent("Roles")]
        if let resource = Bundle.main.resourceURL { paths.append(resource.appendingPathComponent("Roles")) }
        if let saved = defaults.string(forKey:"selectedFolder") { paths.append(URL(fileURLWithPath:saved)) }
        for url in paths {
            if let roles = pair(url) { return roles }
        }
        // Finder may isolate an app launched directly from Downloads. The user can
        // explicitly select the unpacked package directory without changing security settings.
        NSApp.activate(ignoringOtherApps: true)
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.allowsMultipleSelection = false
        panel.title = "选择旺仔造型"
        panel.message = "请选择下载包内的 Roles 文件夹，或包含它的上一级文件夹。"
        panel.prompt = "载入旺仔"
        while panel.runModal() == .OK, let url = panel.url {
            for folder in [url,url.appendingPathComponent("Roles")] {
                if let roles = pair(folder) {
                    defaults.set(folder.path, forKey:"selectedFolder")
                    return roles
                }
            }
            let alert = NSAlert()
            alert.messageText = "没有找到完整的伏案版造型"
            alert.informativeText = "请完整解压下载包，并选择内含 Desk.role 的 Roles 文件夹。"
            alert.runModal()
        }
        return nil
    }
}
