import Foundation
import Security

private typealias ModelObject = [String: Any]

private struct ModelIssue: Error {
    let text: String
    init(_ text: String) { self.text = text }
}

private struct ModelSettings: Codable {
    var name = ""
    var base = ""
    var model = ""
    var stream = true
    var credential: String?

    var publicFields: ModelObject {
        ["name": name, "base": base, "model": model, "stream": stream, "hasKey": credential != nil]
    }

    func endpoint() throws -> URL {
        guard let components = URLComponents(string: base),
              ["https", "http"].contains(components.scheme?.lowercased() ?? ""),
              let host = components.host, !host.isEmpty, components.user == nil,
              components.password == nil, components.query == nil, components.fragment == nil,
              !base.contains("\\"), base.rangeOfCharacter(from: .whitespacesAndNewlines) == nil,
              base.rangeOfCharacter(from: .controlCharacters) == nil,
              let url = components.url else {
            throw ModelIssue("请填写 HTTP(S) 地址，不包含账号、参数或片段。")
        }
        if url.path.hasSuffix("/chat/completions") { return url }
        let root = components.path.isEmpty ? url.appendingPathComponent("v1") : url
        return root.appendingPathComponent("chat/completions")
    }

    func updating(_ input: ModelObject) throws -> (ModelSettings, String?) {
        func field(_ key: String) -> String {
            (input[key] as? String ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        }
        var address = field("base")
        while address.hasSuffix("/") { address.removeLast() }
        var next = ModelSettings(name: field("name"), base: address, model: field("model"),
                                 stream: input["stream"] as? Bool ?? true)
        guard next.base.count <= 2048, next.name.count <= 128, !next.model.isEmpty,
              next.model.count <= 512, next.model.rangeOfCharacter(from: .controlCharacters) == nil else {
            throw ModelIssue("请检查模型地址和模型 ID。")
        }
        _ = try next.endpoint()
        let key = field("key")
        guard key.utf8.count <= 8192, key.utf8.allSatisfy({ $0 > 32 && $0 < 127 }) else {
            throw ModelIssue("请检查密钥是否包含空格或非法字符。")
        }
        if input["clearKey"] as? Bool == true { return (next, nil) }
        if !key.isEmpty { return (next, key) }
        if next.base == base { next.credential = credential }
        return (next, nil)
    }
}

// Bind the secret to the exact saved address inside the Keychain record as
// well as in preferences. An edited defaults file cannot redirect a saved key.
private final class ModelStore {
    private struct Secret: Codable { let base: String; let key: String }
    private let preference = "wangzai.office.model.v1"
    private let memoryOnly: Bool
    private var ephemeral: [String: Secret] = [:]
    init(memoryOnly: Bool) { self.memoryOnly = memoryOnly }

    func read() -> ModelSettings {
        guard !memoryOnly, let data = UserDefaults.standard.data(forKey: preference),
              let value = try? JSONDecoder().decode(ModelSettings.self, from: data) else { return ModelSettings() }
        return value
    }

    private func query(_ id: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword,
         kSecAttrService as String: "Wangzai.Office.ChatCompletions",
         kSecAttrAccount as String: id]
    }

    func key(for settings: ModelSettings) throws -> String {
        guard let id = settings.credential else { return "" }
        let secret: Secret?
        if memoryOnly { secret = ephemeral[id] }
        else {
            var q = query(id)
            q[kSecReturnData as String] = true
            q[kSecMatchLimit as String] = kSecMatchLimitOne
            var item: CFTypeRef?
            guard SecItemCopyMatching(q as CFDictionary, &item) == errSecSuccess, let bytes = item as? Data else {
                throw ModelIssue("无法读取钥匙串。请允许访问或重新填写 API Key。")
            }
            secret = try? JSONDecoder().decode(Secret.self, from: bytes)
        }
        guard let saved = secret, saved.base == settings.base else {
            throw ModelIssue("密钥与地址不匹配，请重新填写 API Key。")
        }
        return saved.key
    }

    func save(_ settings: ModelSettings, key: String?, replacing previous: ModelSettings) throws -> ModelSettings {
        var next = settings
        if let key = key {
            let id = UUID().uuidString
            let record = Secret(base: next.base, key: key)
            if memoryOnly { ephemeral[id] = record }
            else {
                var q = query(id)
                q[kSecValueData as String] = try JSONEncoder().encode(record)
                q[kSecAttrLabel as String] = "旺仔办公 · 模型 API Key"
                guard SecItemAdd(q as CFDictionary, nil) == errSecSuccess else {
                    throw ModelIssue("无法将密钥保存到本机钥匙串。请检查访问权限。")
                }
            }
            next.credential = id
        }
        if !memoryOnly {
            UserDefaults.standard.set(try JSONEncoder().encode(next), forKey: preference)
        }
        if let old = previous.credential, old != next.credential {
            if memoryOnly { ephemeral.removeValue(forKey: old) }
            else { SecItemDelete(query(old) as CFDictionary) }
        }
        return next
    }
}

final class ModelBridge {
    var post: (([String: Any]) -> Void)?
    private let worker = DispatchQueue(label: "Wangzai.Model", qos: .userInitiated)
    private let store: ModelStore
    private var settings: ModelSettings?
    private var active: [String: ModelRequest] = [:]
    private var closed = false

    init(memoryOnly: Bool = false) { store = ModelStore(memoryOnly: memoryOnly) }

    func handle(_ msg: [String: Any]) {
        worker.async { [weak self] in self?.process(msg) }
    }

    func shutdown() {
        post = nil
        worker.async { [self] in
            closed = true
            for request in active.values { request.cancel() }
            active.removeAll()
        }
    }

    private func emit(_ event: ModelObject) {
        DispatchQueue.main.async { [weak self] in self?.post?(event) }
    }

    private func process(_ msg: ModelObject) {
        guard !closed, let type = msg["type"] as? String else { return }
        let id = msg["id"] ?? ""
        let current = settings ?? store.read()
        settings = current
        do {
            switch type {
            case "model.get", "model.save":
                var next = current
                if type == "model.save" {
                    let (config, key) = try current.updating(msg["config"] as? ModelObject ?? [:])
                    next = try store.save(config, key: key, replacing: current)
                    settings = next
                }
                emit(["type": "model.config", "config": next.publicFields, "saved": type == "model.save"])
            case "model.test":
                let (config, key) = try current.updating(msg["config"] as? ModelObject ?? [:])
                try start(config, secret: key, messages: [["role": "user", "content": "请只回复 OK。"]], id: nil)
            case "ai.send":
                guard id is String || id is NSNumber, !current.model.isEmpty else {
                    throw ModelIssue("请先在设置中配置模型。")
                }
                guard let incoming = msg["messages"] as? [ModelObject], (1...200).contains(incoming.count) else {
                    throw ModelIssue("请先输入内容，或新建对话。")
                }
                var safe: [[String: String]] = []
                var length = 0
                for item in incoming {
                    guard let role = item["role"] as? String, ["system", "assistant", "user"].contains(role),
                          let text = item["content"] as? String else { throw ModelIssue("消息格式无效。") }
                    length += text.utf16.count
                    guard length <= 512000 else { throw ModelIssue("内容过长，请分段发送。") }
                    safe.append(["role": role, "content": text])
                }
                try start(current, secret: nil, messages: safe, id: id)
            case "ai.stop":
                if let job = active["chat"], job.identifier == String(describing: id) {
                    active.removeValue(forKey: "chat")?.cancel()
                }
            default: return
            }
        } catch {
            let text = (error as? ModelIssue)?.text ?? "无法处理模型配置，请检查输入。"
            if type == "model.test" { emit(["type": "model.test", "ok": false, "text": text]) }
            else if type == "ai.send" { emit(["type": "ai.error", "id": id, "text": text]) }
            else { emit(["type": "model.error", "text": text]) }
        }
    }

    private func start(_ settings: ModelSettings, secret: String?, messages: [[String: String]], id: Any?) throws {
        let url = try settings.endpoint()
        let token = try secret ?? store.key(for: settings)
        let probe = id == nil
        let slot = probe ? "test" : "chat"
        let payload: ModelObject = ["model": settings.model, "messages": messages, "stream": settings.stream]
        var request = URLRequest(url: url)
        request.httpMethod = "POST"
        request.httpBody = try JSONSerialization.data(withJSONObject: payload)
        request.setValue("application/json; charset=utf-8", forHTTPHeaderField: "Content-Type")
        request.setValue(settings.stream ? "text/event-stream, application/json" : "application/json", forHTTPHeaderField: "Accept")
        if !token.isEmpty { request.setValue("Bearer " + token, forHTTPHeaderField: "Authorization") }
        active.removeValue(forKey: slot)?.cancel()
        let job = ModelRequest(identifier: String(describing: id ?? ""))
        job.delta = { [weak self] text in
            if let id = id { self?.emit(["type": "ai.delta", "id": id, "text": text]) }
        }
        job.finish = { [weak self, weak job] error in
            guard let self = self, let job = job, self.active[slot] === job else { return }
            self.active.removeValue(forKey: slot)
            if let id = id {
                self.emit(["type": error == nil ? "ai.done" : "ai.error", "id": id, "text": error ?? ""])
            } else {
                self.emit(["type": "model.test", "ok": error == nil, "text": error ?? "连接成功，模型已回复。"])
            }
        }
        active[slot] = job
        job.start(request, queue: worker, timeout: probe ? 45 : 240)
    }
}

// All delegate methods, cancellation and parser state run on ModelBridge.worker.
// The session retains its delegate until an explicit finish/cancel invalidates it.
private final class ModelRequest: NSObject, URLSessionDataDelegate, @unchecked Sendable {
    let identifier: String
    var delta: ((String) -> Void)?
    var finish: ((String?) -> Void)?
    private var session: URLSession?
    private var bytes = Data()
    private var total = 0
    private var fields: [String] = []
    private var plain = false
    private var received = false
    private var finished = false

    init(identifier: String) {
        self.identifier = identifier
        super.init()
    }

    func start(_ request: URLRequest, queue: DispatchQueue, timeout: TimeInterval) {
        let config = URLSessionConfiguration.ephemeral
        config.urlCache = nil
        config.urlCredentialStorage = nil
        config.httpCookieStorage = nil
        config.httpShouldSetCookies = false
        config.timeoutIntervalForRequest = timeout
        config.timeoutIntervalForResource = timeout
        let callbacks = OperationQueue()
        callbacks.maxConcurrentOperationCount = 1
        callbacks.underlyingQueue = queue
        let client = URLSession(configuration: config, delegate: self, delegateQueue: callbacks)
        session = client
        client.dataTask(with: request).resume()
    }

    func cancel() {
        delta = nil
        finish = nil
        session?.invalidateAndCancel()
        session = nil
    }

    private func complete(_ error: String? = nil) {
        let callback = finish
        cancel()
        callback?(error)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
        complete("HTTP \(response.statusCode) · 模型地址发生跳转，请填写最终地址。")
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive response: URLResponse,
                    completionHandler: @escaping (URLSession.ResponseDisposition) -> Void) {
        let code = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard self.session != nil, (200..<300).contains(code) else {
            completionHandler(.cancel)
            let msg: String
            switch code {
            case 300..<400: msg = "模型地址发生跳转，请填写最终地址。"
            case 401, 403: msg = "请检查密钥和模型权限。"
            case 404: msg = "找不到接口或模型，请检查地址和模型 ID。"
            case 429: msg = "请求受限，请稍后重试。"
            case 400, 422: msg = "请求参数不兼容，请检查模型 ID 或关闭流式输出。"
            default: msg = "模型请求失败，请检查服务。"
            }
            complete("HTTP \(code) · \(msg)")
            return
        }
        completionHandler(.allow)
    }

    private func parse(_ value: String) throws {
        let data = value.trimmingCharacters(in: .whitespacesAndNewlines)
        if data.isEmpty { return }
        if data == "[DONE]" {
            complete(received ? nil : "模型没有返回正文，请检查模型 ID。")
            return
        }
        guard let object = try JSONSerialization.jsonObject(with: Data(data.utf8)) as? ModelObject,
              object["error"] == nil || object["error"] is NSNull else {
            throw ModelIssue("模型服务返回错误，请检查模型配置。")
        }
        guard let choice = (object["choices"] as? [ModelObject])?.first else { return }
        if let reason = choice["finish_reason"] as? String, !reason.isEmpty {
            if reason == "length" { throw ModelIssue("输出达到长度限制，请缩短输入。") }
            finished = true
        }
        let part = (choice["delta"] as? ModelObject) ?? (choice["message"] as? ModelObject)
        let value = part?["content"]
        let text = (value as? String) ?? (value as? [ModelObject])?.compactMap { $0["text"] as? String }.joined() ?? ""
        if !text.isEmpty { received = true; delta?(text) }
    }

    private func flush() throws {
        let text = fields.joined(separator: "\n")
        fields.removeAll(keepingCapacity: true)
        try parse(text)
    }

    private func line(_ raw: String) throws {
        let line = raw.trimmingCharacters(in: CharacterSet(charactersIn: "\r\u{FEFF}"))
        if plain || (fields.isEmpty && line.trimmingCharacters(in: .whitespaces).hasPrefix("{")) {
            plain = true
            fields.append(line)
        } else if line.hasPrefix("data:") {
            fields.append(String(line.dropFirst(5)))
        } else if line.isEmpty && !fields.isEmpty {
            try flush()
        }
    }

    private func invalid(_ error: Error) {
        complete((error as? ModelIssue)?.text ?? "响应格式不兼容，请检查接口或关闭流式输出。")
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive data: Data) {
        guard self.session != nil else { return }
        total += data.count
        guard total <= 16 * 1024 * 1024 else { complete("模型回复过长，请缩小提问范围。"); return }
        do {
            // Split on LF before decoding to preserve UTF-8 across packet boundaries.
            var start = data.startIndex
            for i in data.indices where data[i] == 10 {
                bytes.append(contentsOf: data[start..<i])
                try line(String(decoding: bytes, as: UTF8.self))
                if self.session == nil { return }
                bytes.removeAll(keepingCapacity: true)
                start = data.index(after: i)
            }
            bytes.append(contentsOf: data[start...])
        } catch { invalid(error) }
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        guard self.session != nil else { return }
        if let problem = error {
            complete((problem as? URLError)?.code == .timedOut ? "模型响应超时，请稍后重试。" : "连接中断，请检查服务地址、网络和证书。")
            return
        }
        do {
            if !bytes.isEmpty { try line(String(decoding: bytes, as: UTF8.self)) }
            if !fields.isEmpty { try flush() }
            guard self.session != nil else { return }
            if !received { complete("模型没有返回正文，请检查模型 ID。") }
            else if !plain && !finished { complete("流式回复意外中断，请重试。") }
            else { complete() }
        } catch { invalid(error) }
    }
}
