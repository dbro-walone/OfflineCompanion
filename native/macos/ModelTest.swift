import Foundation

// A private loopback fixture only. Do not consult preferences or the Keychain.
func runModelTest(base: String, completion: @escaping (Bool) -> Void) {
    guard let url = URLComponents(string: base), url.scheme == "http", url.host == "127.0.0.1",
          let port = url.port, base == "http://127.0.0.1:\(port)" else { completion(false); return }
    let bridge = ModelBridge(memoryOnly: true)
    var cfg: [String: Any] = ["name": "CI", "base": base, "model": "mock", "key": "fixture-api", "stream": true]
    var phase = 0
    var ended = false
    func end(_ success: Bool) {
        if ended { return }
        ended = true
        bridge.shutdown()
        print("Model self-test stage \(phase): \(success ? "PASS" : "FAIL")")
        completion(success)
    }
    func send(_ id: String) {
        bridge.handle(["type": "ai.send", "id": id, "messages": [["role": "user", "content": id]]])
    }
    bridge.post = { event in
        guard Thread.isMainThread, !String(describing: event).contains("fixture-api") else { end(false); return }
        let kind = event["type"] as? String ?? ""
        let id = event["id"] as? String ?? ""
        let text = event["text"] as? String ?? ""
        switch (phase, kind, id) {
        case (0, "model.config", ""):
            guard let obj = event["config"] as? [String: Any], obj["hasKey"] as? Bool == true, obj["key"] == nil else {
                end(false); return
            }
            phase = 1; send("stream")
        case (1, "ai.delta", "stream") where text == "你好":
            phase = 2; sendProbe()
        case (2, "model.test", "") where event["ok"] as? Bool == true:
            phase = 3
        case (3, "ai.done", "stream"):
            phase = 4; send("stop")
        case (4, "ai.delta", "stop"):
            bridge.handle(["type": "ai.stop", "id": "stop"])
            phase = 5; send("json")
        case (5, "ai.delta", "json") where text == "OK":
            phase = 6
        case (6, "ai.done", "json"):
            phase = 7; send("redirect")
        case (7, "ai.error", "redirect") where text.contains("302"):
            phase = 8; send("failure")
        case (8, "ai.error", "failure") where text.contains("401"):
            phase = 9; end(true)
        default:
            print("Unexpected event \(kind) at stage \(phase)")
            end(false)
        }
    }
    func sendProbe() {
        cfg["base"] = base + "/other"
        cfg["stream"] = false
        cfg["key"] = ""
        bridge.handle(["type": "model.test", "config": cfg])
    }
    bridge.handle(["type": "model.save", "config": cfg])
    DispatchQueue.main.asyncAfter(deadline: .now() + 25) { end(false) }
}
