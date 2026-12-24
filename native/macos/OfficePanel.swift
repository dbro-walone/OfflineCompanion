import AppKit
import WebKit
import CryptoKit

private final class OfficeWindow: NSPanel {
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }
    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        if event.modifierFlags.intersection(.deviceIndependentFlagsMask) == .command,
           event.charactersIgnoringModifiers == "w" {
            performClose(nil)
            return true
        }
        return super.performKeyEquivalent(with: event)
    }
    override func performClose(_ sender: Any?) {
        if delegate?.windowShouldClose?(self) != false { orderOut(sender) }
    }
}

private final class OfficeBubbleButton: NSButton {
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
}

// Shared offline office.html, hosted in an isolated WebKit content process.
// No web origin is granted access to the filesystem or to the model's credentials.
final class OfficePanel: NSObject, WKScriptMessageHandler, WKNavigationDelegate, NSWindowDelegate {
    private let anchor: () -> NSRect
    private let motion: (Int) -> Void
    private let testing: Bool
    private let panel = OfficeWindow(contentRect: NSRect(x: 0, y: 0, width: 474, height: 606),
                                     styleMask: [.borderless], backing: .buffered, defer: false)
    private let bubble = NSPanel(contentRect: .zero, styleMask: [.borderless, .nonactivatingPanel],
                                 backing: .buffered, defer: false)
    private let bubbleButton = OfficeBubbleButton(frame: .zero)
    private let browser: WKWebView
    private let model: ModelBridge
    private let dataQueue = DispatchQueue(label: "wangzai.office.persistence", qos: .utility)
    private let stateFile = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("Wangzai/Office/state.json")
    private var state: String?
    private var timer: Timer?
    private var downMonitor: Any?
    private var dragEvent: NSEvent?
    private var loading = false
    private var closed = false
    private var pinned = false
    private var pending: String?
    private var reminder: String?
    private var progress = ""
    private var queue: [[String: Any]] = []
    private var sending = false
    private(set) var ready = false
    var hotkeyAvailable = true
    var focusChanged: ((Bool) -> Void)?
    private var isFocusing = false

    init(anchor: @escaping () -> NSRect, motion: @escaping (Int) -> Void, testing: Bool = false) {
        self.anchor = anchor
        self.motion = motion
        self.testing = testing
        self.model = ModelBridge(memoryOnly: testing)
        let config = WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        config.preferences.javaScriptCanOpenWindowsAutomatically = false
        browser = WKWebView(frame: NSRect(x: 0, y: 0, width: 474, height: 606), configuration: config)
        super.init()
        panel.delegate = self
        panel.title = "旺仔 · 快捷办公"
        for window in [panel as NSPanel, bubble] {
            window.isReleasedWhenClosed = false
            window.hidesOnDeactivate = false
            window.isFloatingPanel = true
            window.level = .floating
            window.isOpaque = false
            window.backgroundColor = .clear
            window.hasShadow = true
            window.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
            window.contentView?.wantsLayer = true
            window.contentView?.layer?.cornerRadius = 20
            window.contentView?.layer?.masksToBounds = true
        }
        browser.navigationDelegate = self
        browser.autoresizingMask = [.width, .height]
        panel.contentView?.addSubview(browser)
        bubbleButton.autoresizingMask = [.width, .height]
        bubbleButton.isBordered = false
        bubbleButton.target = self
        bubbleButton.action = #selector(bubbleClicked)
        bubbleButton.font = .systemFont(ofSize: 14, weight: .medium)
        bubbleButton.wantsLayer = true
        bubbleButton.layer?.backgroundColor = NSColor(calibratedRed: 0.94, green: 0.97, blue: 1, alpha: 1).cgColor
        bubbleButton.contentTintColor = NSColor(calibratedRed: 0.13, green: 0.25, blue: 0.43, alpha: 1)
        bubbleButton.appearance = NSAppearance(named: .aqua)
        bubbleButton.cell?.wraps = true
        bubble.contentView?.addSubview(bubbleButton)
        model.post = { [weak self] message in self?.send(message) }
    }

    func start() {
        guard !closed, timer == nil else { return }
        if !testing { state = try? String(contentsOf: stateFile, encoding: .utf8) }
        browser.configuration.userContentController.add(self, name: "office")
        downMonitor = NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .leftMouseUp]) { [weak self] event in
            if let owner = self {
                owner.dragEvent = event.type == .leftMouseDown && event.window === owner.panel ? event : nil
            }
            return event
        }
        // Use absolute due times and a native timer. Web timer throttling or sleep
        // must not postpone the next check until the panel becomes visible.
        let clock = Timer(timeInterval: 1, repeats: true) { [weak self] _ in
            guard let owner = self, owner.ready else { return }
            if !owner.queue.contains(where: { $0["type"] as? String == "tick" }) {
                owner.send(["type": "tick"])
            }
            if owner.bubble.isVisible { owner.position(owner.bubble, size: owner.bubble.frame.size) }
        }
        clock.tolerance = 0.12
        RunLoop.main.add(clock, forMode: .common)
        timer = clock
        load()
    }

    private func load() {
        guard !closed, !loading else { return }
        loading = true
        ready = false
        guard let url = Bundle.main.url(forResource: "office", withExtension: "html"),
              var html = try? String(contentsOf: url, encoding: .utf8) else {
            failed()
            return
        }
        html = html.replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "Windows 当前账户", with: "macOS 钥匙串")
            .replacingOccurrences(of: "Alt + W", with: "Option + W")
            .replacingOccurrences(of: "e.ctrlKey?", with: "(e.ctrlKey||e.metaKey)?")
            .replacingOccurrences(of: "localStorage.", with: "bridge.storage.")
            .replacingOccurrences(of: "</style>", with: "input,textarea,.msg,#original{-webkit-user-select:text}body{-webkit-user-select:none}</style>")
        guard let start = html.range(of: "<script>"), let end = html.range(of: "</script>"),
              start.upperBound <= end.lowerBound else { failed(); return }
        let script = Data(html[start.upperBound..<end.lowerBound].utf8)
        let digest = Data(SHA256.hash(data: script)).base64EncodedString()
        html = html.replacingOccurrences(of: "script-src 'unsafe-inline'", with: "script-src 'sha256-\(digest)'")
        // A native store survives app relocation and upgrades. Keep JSON out of
        // the HTML, and never persist model messages or secret form fields here.
        let initial = Data((state ?? "null").utf8).base64EncodedString()
        let source = """
        (() => {
          let saved = new TextDecoder().decode(Uint8Array.from(atob('\(initial)'), c=>c.charCodeAt(0)));
          const send = m => window.webkit.messageHandlers.office.postMessage(m);
          let onMessage = null;
          window.chrome = {webview: {
            postMessage: send,
            addEventListener: (type, listener) => { if(type === 'message') onMessage = listener },
            storage: {
              getItem: () => saved,
              setItem: (_, value) => { saved = value; send({type:'state.save', value}) }
            }
          }};
          window.wangzaiReceive = events => {
            for(const data of events) if(onMessage) onMessage({data});
          };
        })();
        """
        let controller = browser.configuration.userContentController
        controller.removeAllUserScripts()
        controller.addUserScript(WKUserScript(source: source, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        browser.loadHTMLString(html, baseURL: nil)
    }

    private func persist(_ value: String) {
        state = value
        guard !testing else { return }
        let file = stateFile
        dataQueue.async { [weak self] in
            do {
                try FileManager.default.createDirectory(at: file.deletingLastPathComponent(),
                    withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
                try Data(value.utf8).write(to: file, options: .atomic)
            } catch {
                DispatchQueue.main.async { [weak self] in
                    self?.browser.evaluateJavaScript("persistent=false;notify('无法保存到本机，请检查可用空间。','look')")
                }
            }
        }
    }

    private func send(_ event: [String: Any]) {
        guard ready, !closed else { return }
        queue.append(event)
        flush()
    }

    // Only one JS evaluation in flight. A slow WebView cannot flood the
    // native event loop with a separate wakeup for every generated token.
    private func flush() {
        guard ready, !closed, !sending, !queue.isEmpty else { return }
        let batch = queue
        queue.removeAll(keepingCapacity: true)
        guard let bytes = try? JSONSerialization.data(withJSONObject: batch),
              let json = String(data: bytes, encoding: .utf8) else { return }
        sending = true
        browser.evaluateJavaScript("window.wangzaiReceive(\(json));true") { [weak self] _, _ in
            self?.sending = false
            self?.flush()
        }
    }

    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        guard !closed, message.webView === browser, message.frameInfo.isMainFrame,
              let msg = message.body as? [String: Any], let type = msg["type"] as? String else { return }
        if type == "ready" {
            loading = false
            ready = true
            if let page = pending { show(page) }
            return
        }
        guard ready else { return }
        switch type {
        case "state.save":
            if let value = msg["value"] as? String { persist(value) }
        case "motion":
            if !testing, let code = msg["code"] as? Int, (1...6).contains(code) { motion(code) }
        case "pin": pinned = msg["value"] as? Bool ?? false
        case "hide": hide()
        case "drag":
            if let event = dragEvent, panel.isVisible, NSEvent.pressedMouseButtons & 1 != 0 {
                dragEvent = nil
                panel.performDrag(with: event)
            }
        case "focus":
            let time = msg["text"] as? String ?? ""
            let paused = msg["paused"] as? Bool ?? false
            let active = !time.isEmpty && !paused
            if isFocusing != active {
                isFocusing = active
                focusChanged?(active)
            }
            progress = time.isEmpty ? "" : (paused ? "已暂停  " : "专注  ") + time
            refreshBubble()
        case "notify":
            let title = msg["title"] as? String ?? "旺仔提醒"
            let text = (msg["text"] as? String ?? "").replacingOccurrences(of: "\n", with: " ")
            reminder = "\(title.prefix(23))\n\(text.prefix(31))\n点击查看提醒  ›"
            refreshBubble()
        case "notify.clear":
            reminder = nil
            refreshBubble()
        case "model.get", "model.save", "model.test", "ai.send", "ai.stop":
            if !testing { model.handle(msg) }
        default: break
        }
    }

    func toggle() {
        if panel.isVisible { hide() } else { show() }
    }

    func show(_ page: String = "home") {
        guard !closed else { return }
        if timer == nil { start() }
        bubble.orderOut(nil)
        if !panel.isVisible { position(panel, size: NSSize(width: 474, height: 606)) }
        NSApp.activate(ignoringOtherApps: true)
        panel.makeKeyAndOrderFront(nil)
        panel.makeFirstResponder(browser)
        if ready {
            pending = nil
            send(["type": "open", "page": page, "hotkey": hotkeyAvailable])
            send(["type": "tick"])
        } else {
            pending = page
            if !loading { load() }
        }
    }

    private func hide() {
        pending = nil
        panel.orderOut(nil)
        refreshBubble()
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        hide()
        return false
    }

    func windowDidResignKey(_ notification: Notification) {
        guard !pinned, panel.isVisible, !closed else { return }
        DispatchQueue.main.async { [weak self] in
            guard let owner = self, !owner.pinned, !owner.panel.isKeyWindow,
                  owner.panel.isVisible, !owner.closed else { return }
            owner.hide()
        }
    }

    private func position(_ window: NSWindow, size: NSSize) {
        let pet = anchor()
        let screen = NSScreen.screens.first { $0.frame.contains(NSPoint(x: pet.midX, y: pet.midY)) } ?? NSScreen.main
        guard let area = screen?.visibleFrame else { return }
        let width = min(size.width, area.width), height = min(size.height, area.height)
        let left = pet.minX - width - 10
        let x = left >= area.minX ? left : pet.maxX + 10
        let rect = NSRect(x: min(max(area.minX, x), area.maxX - width),
                          y: min(max(area.minY, pet.minY), area.maxY - height), width: width, height: height)
        if window.frame != rect { window.setFrame(rect, display: true) }
    }

    @objc private func bubbleClicked() { show(reminder == nil ? "focus" : "alert") }

    private func refreshBubble() {
        guard !testing, !closed, !panel.isVisible, reminder != nil || !progress.isEmpty else {
            bubble.orderOut(nil)
            return
        }
        bubbleButton.title = reminder ?? progress
        position(bubble, size: reminder == nil ? NSSize(width: 157, height: 44) : NSSize(width: 315, height: 112))
        if let bounds = bubble.contentView?.bounds { bubbleButton.frame = bounds }
        if !bubble.isVisible { bubble.orderFrontRegardless() }
    }

    private func failed() {
        loading = false
        ready = false
        guard !closed else { return }
        browser.loadHTMLString("<meta charset='utf-8'><p>办公界面加载失败，请检查应用资源后重启旺仔。</p>", baseURL: nil)
    }

    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                 decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        let allowed = action.targetFrame?.isMainFrame == true && action.navigationType == .other
            && action.request.url?.absoluteString == "about:blank"
        decisionHandler(allowed ? .allow : .cancel)
    }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        if panel.isVisible { pending = "home" }
        queue.removeAll()
        sending = false
        loading = false
        load()
    }

    // Run this only against the in-memory test instance. Exercise actual DOM
    // handlers and the bridge without altering real tasks or sending requests.
    func smoke(_ completion: @escaping (Bool) -> Void) {
        guard ready, testing, !closed else { completion(false); return }
        let js = """
        (() => {
          if(!document.querySelector('#office textarea#quick') || !window.wangzaiReceive) return false;
          if(parseQuick('20 分钟后提醒我开会').kind!=='task' || parseQuick('专注 25 分钟').minutes!==25) return false;
          document.querySelector('[data-a="new"]').click();
          document.querySelector('#editTitle').value='Mac 自测';
          document.querySelector('[data-a="saveItem"]').click();
          if(JSON.parse(bridge.storage.getItem(key)).tasks[0].title!=='Mac 自测') return false;
          window.wangzaiReceive([{type:'open',page:'address'}]);
          document.querySelector('input[value="mom"]').click();
          document.querySelector('#addressApply').click();
          if(preferredName()!=='妈妈') return false;
          trigger('ai');
          const ok=!!document.querySelector('#prompt');
          go('home');
          return ok && !!document.querySelector('#quick');
        })()
        """
        browser.evaluateJavaScript(js) { result, error in
            if let error = error { NSLog("Office WebKit smoke: %@", error.localizedDescription) }
            completion((result as? Bool) == true && error == nil)
        }
    }

    func shutdown() {
        guard !closed else { return }
        closed = true
        ready = false
        if let monitor = downMonitor { NSEvent.removeMonitor(monitor) }
        downMonitor = nil
        timer?.invalidate()
        timer = nil
        browser.configuration.userContentController.removeScriptMessageHandler(forName: "office")
        browser.stopLoading()
        model.shutdown()
        panel.orderOut(nil)
        bubble.orderOut(nil)
        dataQueue.sync {}
    }
}
