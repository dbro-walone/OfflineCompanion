import Cocoa
import Carbon.HIToolbox

/// Global monitoring is off until explicitly chosen. Only a virtual key
/// position enters the hand animator. No characters, buffering or IPC.
final class MacInput {
    private var tap: CFMachPort?
    private var source: CFRunLoopSource?
    private var local: Any?
    private var hotKey: EventHotKeyRef?
    private var handler: EventHandlerRef?
    var office: (() -> Void)?
    var key: ((UInt16) -> Void)?
    var enabled: Bool { tap != nil }

    func start() -> Bool {
        local = NSEvent.addLocalMonitorForEvents(matching: [.keyDown]) { [weak self] e in
            if self?.tap == nil && !IsSecureEventInputEnabled() { self?.key?(e.keyCode) }
            return e
        }
        if UserDefaults.standard.bool(forKey:"keyMotion") { connect() }
        var event = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
        let status = InstallEventHandler(GetApplicationEventTarget(), { _, input, raw in
            guard let raw, let input else {return OSStatus(eventNotHandledErr)}
            var id = EventHotKeyID()
            guard GetEventParameter(input, EventParamName(kEventParamDirectObject),
                    EventParamType(typeEventHotKeyID), nil, numericCast(MemoryLayout<EventHotKeyID>.size), nil, &id) == noErr,
                    id.signature == 0x575A4149, id.id == 1 else {return OSStatus(eventNotHandledErr)}
            Unmanaged<MacInput>.fromOpaque(raw).takeUnretainedValue().office?()
            return noErr
        }, 1, &event, Unmanaged.passUnretained(self).toOpaque(), &handler)
        guard status == noErr else { return false }
        let id = EventHotKeyID(signature: 0x575A4149, id: 1)
        return RegisterEventHotKey(UInt32(kVK_ANSI_W), UInt32(optionKey), id,
                                    GetApplicationEventTarget(), 0, &hotKey) == noErr
    }

    func connect() {
        guard tap == nil, CGPreflightListenEventAccess() else {return}
        let mask = CGEventMask(1) << CGEventType.keyDown.rawValue
        let ptr = Unmanaged.passUnretained(self).toOpaque()
        guard let newTap = CGEvent.tapCreate(tap:.cgSessionEventTap, place:.tailAppendEventTap,
                options:.listenOnly, eventsOfInterest:mask, callback:{ _,type,event,data in
            if let data {
                let input = Unmanaged<MacInput>.fromOpaque(data).takeUnretainedValue()
                if type == .keyDown && !IsSecureEventInputEnabled() {
                    let code = event.getIntegerValueField(.keyboardEventKeycode)
                    if (0...127).contains(code) {input.key?(UInt16(code))}
                } else if type == .tapDisabledByTimeout, let live = input.tap {
                    CGEvent.tapEnable(tap:live,enable:true)
                }
            }
            return Unmanaged.passUnretained(event)
        },userInfo:ptr), let src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault,newTap,0) else {return}
        tap = newTap
        source = src
        CFRunLoopAddSource(CFRunLoopGetMain(),src,.commonModes)
        CGEvent.tapEnable(tap:newTap,enable:true)
    }

    func toggle() {
        if enabled {
            UserDefaults.standard.set(false,forKey:"keyMotion")
            disconnect()
            return
        }
        let prompt = NSAlert()
        prompt.messageText = "让旺仔跟着你打字？"
        prompt.informativeText = "开启后，旺仔可以在你使用其他 App 时根据按键位置做动作。只在本机驱动双手，不保存或发送按键。可在旺仔菜单随时关闭。"
        prompt.addButton(withTitle:"允许键盘互动")
        prompt.addButton(withTitle:"取消")
        NSApp.activate(ignoringOtherApps:true)
        guard prompt.runModal() == .alertFirstButtonReturn else {return}
        UserDefaults.standard.set(true,forKey:"keyMotion")
        if !CGPreflightListenEventAccess() { _ = CGRequestListenEventAccess() }
        connect()
        if !enabled {
            let alert = NSAlert()
            alert.messageText = "请在系统设置中允许输入监控"
            alert.informativeText = "在「隐私与安全 → 输入监控」中开启旺仔并重新打开应用。未授权时，在旺仔的办公浮窗里打字也能互动。"
            alert.addButton(withTitle:"打开系统设置")
            alert.addButton(withTitle:"稍后")
            if alert.runModal() == .alertFirstButtonReturn,
               let url = URL(string:"x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent") {
                NSWorkspace.shared.open(url)
            }
        }
    }
    private func disconnect() {
        if let tap {CGEvent.tapEnable(tap:tap,enable:false)}
        if let source {CFRunLoopRemoveSource(CFRunLoopGetMain(),source,.commonModes)}
        if let tap {CFMachPortInvalidate(tap)}
        source = nil
        tap = nil
    }
    func stop() {
        disconnect()
        if let local {NSEvent.removeMonitor(local)}
        if let hotKey {UnregisterEventHotKey(hotKey)}
        if let handler {RemoveEventHandler(handler)}
        key = nil
        office = nil
    }
}
