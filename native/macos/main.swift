import Cocoa
import Foundation

private let prefs = UserDefaults.standard

private final class DesktopOverlay: NSPanel {
    var pressed: (() -> Void)?
    var tapped: (() -> Void)?
    var context: ((NSEvent) -> Void)?
    var zoom: ((CGFloat) -> Void)?
    var moved: (() -> Void)?
    private var start: NSPoint?
    private var origin = NSPoint.zero
    private var dragging = false
    var trackingClick: Bool {start != nil}
    override var canBecomeKey: Bool {false}
    override var canBecomeMain: Bool {false}

    override func sendEvent(_ event: NSEvent) {
        switch event.type {
        case .leftMouseDown:
            if event.modifierFlags.contains(.control) {context?(event); return}
            if event.clickCount == 2 {start = nil; pressed?(); return}
            start = NSEvent.mouseLocation
            dragging = false
            origin = frame.origin
        case .leftMouseDragged:
            guard let initial = start else {return}
            let p = NSEvent.mouseLocation
            let dx = p.x-initial.x, dy = p.y-initial.y
            if dragging || abs(dx)+abs(dy) > 3 {
                if !dragging {(contentView as? PetView)?.isDragging = true}
                dragging = true
                setFrameOrigin(NSPoint(x:origin.x+dx,y:origin.y+dy))
            }
        case .leftMouseUp:
            guard start != nil else {return}
            start = nil
            if dragging {
                (contentView as? PetView)?.isDragging = false
                moved?()
            } else {tapped?()}
            dragging = false
        case .rightMouseDown: context?(event)
        case .scrollWheel:
            if event.momentumPhase == [] && event.scrollingDeltaY != 0 {
                let unit: CGFloat = event.hasPreciseScrollingDeltas ? 0.0025 : 0.05
                zoom?(max(-0.10,min(0.10,event.scrollingDeltaY*unit)))
            }
        default: super.sendEvent(event)
        }
    }
}

private final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate {
    private var window: DesktopOverlay!
    private var pet: PetView!
    private var panel: OfficePanel!
    private let controls = MacInput()
    private var status: NSStatusItem?
    private var pointerTimer: Timer?
    private var menu: NSMenu!
    private var roles: [MacRole] = []
    private var useDesk = true
    private var scale: CGFloat = 1
    private var lastPointer = NSPoint(x:-1e6,y:-1e6)
    private var lastDown = false
    private var passthrough = false
    private var autorise = true
    private var smoke = false

    func applicationDidFinishLaunching(_ note: Notification) {
        smoke = CommandLine.arguments.contains("--smoke")
        if !smoke, let bundle = Bundle.main.bundleIdentifier,
           let existing = NSRunningApplication.runningApplications(withBundleIdentifier:bundle)
                .first(where: {$0.processIdentifier != ProcessInfo.processInfo.processIdentifier}) {
            existing.activate(options:[.activateIgnoringOtherApps])
            NSApp.terminate(nil); return
        }
        let loaded = smoke ? MacRole.pair(Bundle.main.bundleURL.deletingLastPathComponent().appendingPathComponent("Roles")) : MacRole.locate()
        guard let loaded else {
            if smoke { fputs("Role check failed\n",stderr); exit(2) }
            NSApp.terminate(nil); return
        }
        roles = loaded
        useDesk = smoke || roles.count < 2 || !prefs.bool(forKey:"standing")
        passthrough = !smoke && prefs.bool(forKey:"ignoreMouse")
        autorise = smoke || !prefs.bool(forKey:"unpin")
        let previous = CGFloat(prefs.double(forKey:"scale"))
        scale = smoke ? 1.0 : (0.5...2.0).contains(previous) ? previous : 0.88
        let frame = NSRect(x:0,y:0,width:360*scale,height:320*scale)
        window = DesktopOverlay(contentRect:frame, styleMask:[.borderless,.nonactivatingPanel],backing:.buffered,defer:false)
        window.title = "旺仔"
        window.isReleasedWhenClosed = false
        window.isOpaque = false
        window.backgroundColor = .clear
        window.hasShadow = false
        window.hidesOnDeactivate = false
        window.isFloatingPanel = true
        window.level = autorise ? .floating : .normal
        window.collectionBehavior = [.canJoinAllSpaces,.fullScreenAuxiliary,.stationary,.ignoresCycle]
        pet = PetView(frame:frame)
        pet.autoresizingMask = [.width,.height]
        window.contentView = pet
        pet.autonomous = !prefs.bool(forKey:"quietMode")
        applyRole()
        resetPosition()
        if !smoke, let saved = prefs.string(forKey:"origin") {
            let origin = NSPointFromString(saved)
            if origin.x.isFinite && origin.y.isFinite {window.setFrameOrigin(origin)}
            clampPosition()
        }
        window.pressed = { [weak self] in self?.panel?.toggle() }
        window.tapped = { [weak self] in self?.pet.cue(3) }
        window.zoom = { [weak self] delta in if let self {self.resize(self.scale + delta)} }
        window.moved = { [weak self] in self?.clampPosition() }
        window.context = { [weak self] event in
            guard let self else {return}
            NSMenu.popUpContextMenu(self.menu, with:event, for:self.pet)
        }
        window.orderFrontRegardless()
        panel = OfficePanel(anchor:{ [weak self] in self?.window.frame ?? .zero },
                            motion:{ [weak self] code in self?.pet.cue(code) }, testing:smoke)
        panel.focusChanged = { [weak self] active in self?.pet.setFocus(active) }
        setupMenu()
        if !smoke {
            controls.key = { [weak self] code in
                guard let self, self.window.isVisible else {return}
                self.pet.strike(code)
            }
            controls.office = { [weak self] in self?.panel.toggle() }
            panel.hotkeyAvailable = controls.start()
            let timer = Timer(timeInterval:1.0/60, repeats:true) { [weak self] _ in self?.samplePointer() }
            timer.tolerance = 0.003
            RunLoop.main.add(timer,forMode:.common)
            pointerTimer = timer
            samplePointer()
            if !prefs.bool(forKey:"welcomeShown") {
                prefs.set(true,forKey:"welcomeShown")
                pet.cue(1)
            }
        }
        panel.start()
        if smoke { runSmoke() }
    }

    private func samplePointer() {
        if !window.isVisible {return}
        let global = NSEvent.mouseLocation
        let local = pet.convert(window.convertPoint(fromScreen:global),from:nil)
        let transparent = !window.trackingClick && (passthrough || !pet.containsPet(local))
        if window.ignoresMouseEvents != transparent {window.ignoresMouseEvents = transparent}
        let down = NSEvent.pressedMouseButtons & 7 != 0
        guard !window.trackingClick, global != lastPointer || down != lastDown else {return}
        lastPointer = global
        lastDown = down
        let w = max(1,window.frame.width)
        pet.pointer(x:(global.x-window.frame.midX)/w,y:(window.frame.midY-global.y)/w,down:down)
    }

    private func resetPosition() {
        guard let area = NSScreen.main?.visibleFrame else {return}
        window.setFrameOrigin(NSPoint(x:area.maxX-window.frame.width-16,y:area.minY+8))
    }
    private func clampPosition() {
        let box = window.frame
        let screen = NSScreen.screens.first(where:{$0.frame.contains(NSPoint(x:box.midX,y:box.midY))}) ?? window.screen ?? NSScreen.main
        guard let area = screen?.visibleFrame else {return}
        let x = max(area.minX,min(box.minX,area.maxX-box.width))
        let y = max(area.minY,min(box.minY,area.maxY-box.height))
        window.setFrameOrigin(NSPoint(x:x,y:y))
        if !smoke {prefs.set(NSStringFromPoint(window.frame.origin),forKey:"origin")}
        lastPointer = NSPoint(x:-1e6,y:-1e6)
    }
    private func resize(_ newScale:CGFloat) {
        scale = min(2,max(0.5,newScale))
        let current = window.frame
        window.setFrame(NSRect(x:current.midX-180*scale,y:current.minY,width:360*scale,height:320*scale),display:true)
        clampPosition()
        if !smoke {prefs.set(Double(scale),forKey:"scale")}
    }
    private func applyRole() {
        let role = roles[useDesk ? 0 : 1]
        pet.setRole(role.parts,desk:role.desk)
    }

    private func setupMenu() {
        // Keep standard Cocoa edit commands available to WebKit in a menu-bar app.
        let main = NSMenu()
        let appMenu = NSMenu()
        main.addItem(withTitle:"旺仔",action:nil,keyEquivalent:"").submenu = appMenu
        appMenu.addItem(withTitle:"退出旺仔",action:#selector(NSApplication.terminate(_:)),keyEquivalent:"q")
        let edit = NSMenu(title:"编辑")
        main.addItem(withTitle:"编辑",action:nil,keyEquivalent:"").submenu = edit
        for (name,action,shortcut) in [("撤销","undo:","z"),("剪切","cut:","x"),("复制","copy:","c"),("粘贴","paste:","v"),("全选","selectAll:","a")] {
            edit.addItem(withTitle:name,action:NSSelectorFromString(action),keyEquivalent:shortcut)
        }
        NSApp.mainMenu = main
        menu = NSMenu()
        menu.delegate = self
        if !smoke {
            let item = NSStatusBar.system.statusItem(withLength:NSStatusItem.squareLength)
            if let head = roles.first?.parts["smile"]?.copy() as? NSImage {
                head.size = NSSize(width:21,height:21)
                item.button?.image = head
            } else {item.button?.title = "旺"}
            item.button?.toolTip = "旺仔 · 快捷办公"
            item.menu = menu
            status = item
        }
    }
    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        func add(_ name:String,_ code:Int, selected:Bool=false, to target:NSMenu?=nil) {
            let item = (target ?? menu).addItem(withTitle:name,action:#selector(choose(_:)),keyEquivalent:"")
            item.target = self
            item.tag = code
            item.state = selected ? .on : .off
        }
        add(panel.hotkeyAvailable ? "快捷办公    ⌥ W" : "快捷办公",1)
        add("称呼设置…",2)
        menu.addItem(.separator())
        add("伏案版",3,selected:useDesk)
        if roles.count > 1 {add("全身版",4,selected:!useDesk)}
        let sizes = NSMenu()
        for n in [50,75,100,125,150,175,200] {add("\(n)%",1000+n,selected:abs(scale-CGFloat(n)/100)<0.01,to:sizes)}
        menu.addItem(withTitle:"大小   \(Int((scale*100).rounded()))%",action:nil,keyEquivalent:"").submenu = sizes
        let actions = NSMenu()
        for (title,index) in [("挥挥手",1),("喝一口",2),("笑一笑",3),("看一看",4),("专注",6)] {add(title,200+index,to:actions)}
        menu.addItem(withTitle:"和旺仔玩",action:nil,keyEquivalent:"").submenu = actions
        menu.addItem(.separator())
        add(controls.enabled ? "全局键盘互动" : "开启全局键盘互动…",5, selected:controls.enabled)
        add("自主互动",6,selected:pet.autonomous)
        add("置于最前",7,selected:autorise)
        add("鼠标穿透",8,selected:passthrough)
        add("回到主屏幕",9)
        add(window.isVisible ? "隐藏旺仔" : "显示旺仔",10)
        menu.addItem(.separator())
        add("退出旺仔",11)
    }
    @objc private func choose(_ item:NSMenuItem) {
        switch item.tag {
        case 1:panel.show("home")
        case 2:panel.show("address")
        case 3,4:
            useDesk = item.tag == 3
            prefs.set(!useDesk,forKey:"standing")
            applyRole()
        case 5: controls.toggle()
        case 6: pet.autonomous.toggle();prefs.set(!pet.autonomous,forKey:"quietMode")
        case 7:
            autorise.toggle()
            window.level = autorise ? .floating : .normal
            prefs.set(!autorise,forKey:"unpin")
        case 8:
            passthrough.toggle()
            prefs.set(passthrough,forKey:"ignoreMouse")
            samplePointer()
        case 9: resetPosition();clampPosition();window.orderFrontRegardless()
        case 10:
            if window.isVisible {window.orderOut(nil)} else {window.orderFrontRegardless()}
        case 11:NSApp.terminate(nil)
        case 201...206:pet.cue(item.tag-200)
        case 1050...1200:resize(CGFloat(item.tag-1000)/100)
        default:break
        }
    }
    func applicationDidChangeScreenParameters(_ notification:Notification) {
        if window != nil {clampPosition()}
    }
    func applicationShouldHandleReopen(_ sender:NSApplication,hasVisibleWindows flag:Bool)->Bool {
        if window != nil {window.orderFrontRegardless(); clampPosition()}
        return true
    }
    func applicationWillTerminate(_ notification:Notification) {
        pointerTimer?.invalidate()
        controls.stop()
        panel?.shutdown()
        if let status {NSStatusBar.system.removeStatusItem(status)}
    }

    private func runSmoke() {
        guard roles.count == 2 else {exit(3)}
        for desk in [false,true] {
            useDesk = desk
            applyRole()
            for code in [1,2,3,4,6] {
                pet.cue(code)
                pet.strike(12)
                pet.pointer(x:0.28,y:0.20,down:true)
                pet.pointer(x:0.27,y:0.20,down:false)
            }
            guard let rep = pet.bitmapImageRepForCachingDisplay(in:pet.bounds) else {exit(4)}
            pet.cacheDisplay(in:pet.bounds,to:rep)
            guard rep.pixelsWide>100, let data=rep.representation(using:.png,properties:[:]),data.count>1500 else {exit(5)}
        }
        print("PASS both role renders and keyboard, pointer and office event dispatch")
        var ticks = 0
        Timer.scheduledTimer(withTimeInterval:0.20,repeats:true){[weak self] timer in
            ticks += 1
            guard let self else {exit(6)}
            if self.panel.ready {
                timer.invalidate()
                self.panel.smoke { passed in
                    if passed {print("PASS live WebKit office panel and local data")}
                    self.panel.shutdown()
                    exit(passed ? 0 : 7)
                }
            } else if ticks > 120 {exit(8)}
        }
    }
}

if CommandLine.arguments.count == 3 && CommandLine.arguments[1] == "--model-test" {
    runModelTest(base:CommandLine.arguments[2]) { ok in exit(ok ? 0 : 1) }
    // Keep the run loop alive even without application windows.
    _ = Timer.scheduledTimer(withTimeInterval: 28, repeats: false) { _ in exit(1) }
    RunLoop.main.run()
    exit(1)
}
let application = NSApplication.shared
private let delegate = AppDelegate()
application.setActivationPolicy(.accessory)
application.delegate = delegate
application.run()
