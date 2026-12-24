import AppKit

/// Transparent portrait canvas. Animations and event handlers run on AppKit's
/// main run loop. This view has no dependency on WebKit, storage or networking.
final class PetView: NSView {
    override var isFlipped: Bool { true }
    override var isOpaque: Bool { false }
    private let rig = wzCreateRig()!
    private var pose = WZFrame()
    private var images: [String:NSImage] = [:]
    private var desk = true
    private var highlights: [PhysicalKey:TimeInterval] = [:]
    private var mousePressed = false
    private var timer: Timer?
    private var previous = ProcessInfo.processInfo.systemUptime
    private var rate = 0
    var autonomous = true
    var isDragging = false { didSet { wake() } }

    deinit {
        timer?.invalidate()
        wzDestroyRig(rig)
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window == nil {
            timer?.invalidate()
            timer = nil
            rate = 0
        } else {
            wake()
        }
    }

    func setRole(_ parts: [String:NSImage], desk: Bool) {
        self.desk = desk
        images = parts
        highlights.removeAll()
        pose = WZFrame()
        wzReset(rig, desk ? 1 : 0)
        advance()
    }

    func strike(_ keyCode: UInt16) {
        guard let key = PhysicalKey.fromCGKeyCode(keyCode)?.visualKey else { return }
        let p = KeyboardLayout.canvasPoint(for: key)
        highlights[key] = ProcessInfo.processInfo.systemUptime + 0.21
        wzStrike(rig, key.prefersLeftPaw ? 0 : 1, Double(p.x), Double(p.y))
        wake()
    }

    func pointer(x: CGFloat, y: CGFloat, down: Bool) {
        wzPointer(rig, Double(x), Double(y), down ? 1 : 0)
        mousePressed = down
        wake()
    }

    func setFocus(_ active: Bool) {
        wzFocus(rig,active ? 1 : 0)
        wake()
    }

    func cue(_ code: Int) {
        wzCue(rig, Int32(code))
        wake()
    }

    func containsPet(_ point: NSPoint) -> Bool {
        guard bounds.width > 0 && bounds.height > 0 else { return false }
        let x = Double(point.x / bounds.width) * 360
        let y = Double(point.y / bounds.height) * 320
        return wzHit(rig,x,y) != 0 || (x >= 55 && x <= 295 && y >= 235 && y <= 296)
    }

    private func schedule(_ fps: Int) {
        guard window != nil, fps != rate else { return }
        timer?.invalidate()
        rate = fps
        let t = Timer(timeInterval: 1.0 / Double(fps), repeats: true) { [weak self] _ in
            self?.advance()
        }
        t.tolerance = fps < 30 ? 0.006 : 0.0005
        RunLoop.main.add(t, forMode: .common)
        timer = t
    }

    private func wake() {
        if let window = window, !window.isVisible { return }
        if rate < 60 { schedule(60) }
        needsDisplay = true
    }

    private func advance() {
        let now = ProcessInfo.processInfo.systemUptime
        let dt = now - previous
        previous = now
        if let window = window, !window.isVisible, pose.radius > 0 {
            // Keep only a cheap visibility check alive while hidden.
            schedule(4)
            return
        }
        wzAdvance(rig, dt, autonomous ? 1 : 0, isDragging ? 1 : 0, &pose)
        if !highlights.isEmpty { highlights = highlights.filter { $0.value > now } }
        let active = pose.animated != 0 || !highlights.isEmpty
        schedule(active ? min(120, max(60, window?.screen?.maximumFramesPerSecond ?? 60)) : (pose.sleep > 0.999 ? 5 : 20))
        needsDisplay = true
    }

    private var cg: CGContext { NSGraphicsContext.current!.cgContext }
    private func unit(_ t: Double) -> Double { min(1.0, max(0.0,t)) }
    private func smooth(_ t: Double) -> Double {
        let x = unit(t)
        return x*x*(3-2*x)
    }
    private func mix(_ a: WZPoint, _ b: WZPoint, _ t: Double) -> WZPoint {
        WZPoint(x:a.x+(b.x-a.x)*t, y:a.y+(b.y-a.y)*t)
    }
    private func at(_ p: WZPoint, _ angle: Double = 0, _ scaleX: Double = 1, _ draw: () -> Void) {
        let c = cg
        c.saveGState()
        c.translateBy(x:p.x, y:p.y)
        c.rotate(by:angle)
        c.scaleBy(x:scaleX,y:1)
        draw()
        c.restoreGState()
    }
    private func layer(_ name: String, _ width: Double, _ height: Double,
                       _ opacity: Double = 1, top: Double = 0, bottom: Double = 1) {
        guard opacity > 0.001, let image = images[name] else { return }
        let rect = NSRect(x:-width/2, y:-height/2, width:width, height:height)
        let crop = top > 0 || bottom < 1
        let c = cg
        if crop {
            c.saveGState()
            c.clip(to: CGRect(x:-width/2, y:(top-0.5)*height, width:width, height:(bottom-top)*height))
        }
        image.draw(in:rect, from:.zero, operation:.sourceOver,
                   fraction:CGFloat(unit(opacity)), respectFlipped:true, hints:nil)
        if crop { c.restoreGState() }
    }

    private func leg(_ a: WZArm, _ s: Double) {
        let angle = (pose.drag*26 - 11 + pose.sleep*10)*Double.pi/180
        let center = WZPoint(x:a.foot.x+6*s, y:a.foot.y)
        let ankle = WZPoint(x:center.x+s*(-9*cos(angle)+6*sin(angle)), y:center.y-9*sin(angle)-6*cos(angle))
        func shoe(_ top: Double) {
            at(center,0,s) {
                cg.rotate(by:angle)
                layer("boot",39,29,1,top:top)
            }
        }
        shoe(0)
        let length = hypot(a.hip.x-ankle.x, a.hip.y-ankle.y)+11
        at(ankle, atan2(a.hip.x-ankle.x,ankle.y-a.hip.y), s) {
            cg.translateBy(x:0,y:3-length/2)
            layer("trouser",24,length)
        }
        shoe(0.34)
    }
    private func turn(_ a: WZArm,_ s: Double,_ lift: Double) -> Double {
        s*(34*(1-a.press)+97*smooth(lift/0.37))*Double.pi/180
    }
    private func wrist(_ a: WZArm,_ s: Double) -> WZPoint {
        let hold = s < 0 ? pose.grip : 0
        if desk {
            let lift = s < 0 ? pose.lift : 0
            let angle = turn(a,s,lift)
            let rise = 11.5-5.5*smooth(lift/0.37)
            let down = WZPoint(x:a.cuff.x+rise*sin(angle),y:a.cuff.y-rise*cos(angle))
            let up = WZPoint(x:a.cuff.x-6*sin(pose.palmAngle),y:a.cuff.y+6*cos(pose.palmAngle))
            let p = mix(down,up,smooth((lift-0.23)/0.23))
            return mix(p,WZPoint(x:pose.cup.x-32,y:pose.cup.y+4),hold)
        }
        let open = s < 0 ? smooth((pose.palm-0.28)/0.44) : 0
        let down = WZPoint(x:a.hand.x+s*3.1*a.press,y:a.hand.y-11.5-7*a.press)
        let up = WZPoint(x:a.hand.x-7*sin(pose.wrist*open),y:a.hand.y+7*cos(pose.wrist*open))
        return mix(mix(down,up,open),WZPoint(x:pose.cup.x-25,y:pose.cup.y+4),hold)
    }
    private func sleeve(_ a: WZArm,_ s: Double) {
        let size = desk ? 30.0 : 17.0 + 2.5*a.press
        let b = mix(a.shoulder,a.elbow,0.91)
        let length = hypot(a.shoulder.x-b.x,a.shoulder.y-b.y)+size*0.85
        at(mix(a.shoulder,b,0.5),atan2(a.shoulder.x-b.x,b.y-a.shoulder.y),s) {
            layer("upperArm",size+6,length)
        }
        let end = wrist(a,s)
        let d = hypot(end.x-a.elbow.x,end.y-a.elbow.y)
        let len = max(1.58*size,(d+0.53*size)/0.80)
        let edge = (d+0.53*size)/len
        at(end,atan2(a.elbow.x-end.x,end.y-a.elbow.y),s) {
            cg.translateBy(x:0,y:(0.5-edge)*len)
            layer("forearm",size+1,len,1,bottom:edge-0.005)
        }
    }
    private func hand(_ a: WZArm, _ s: Double) {
        let hold = s < 0 ? pose.grip : 0
        if hold >= 0.999 { return }
        if desk {
            let lift = s < 0 ? pose.lift : 0
            let open = smooth((lift-0.23)/0.23)
            let pivot = smooth(lift/0.37)
            at(a.cuff,turn(a,s,lift),s*(1-0.22*pivot)) {
                cg.translateBy(x:0,y:3.8+4*pivot)
                let opacity = unit(2*(1-open))*(1-hold)
                layer("press",37,35,opacity)
                layer("glove",33,40,opacity,bottom:0.27)
            }
            if open > 0 {
                at(a.cuff,pose.palmAngle,s*(0.67+0.33*smooth((lift-0.35)/0.65))) {
                    cg.translateBy(x:0,y:-15)
                    layer("wavePalm",43,51,open)
                }
            }
        } else {
            let open = s < 0 ? smooth((pose.palm-0.28)/0.44) : 0
            at(a.hand,pose.wrist*open,s) {
                cg.saveGState()
                cg.rotate(by:Double.pi*open)
                cg.translateBy(x:3.1*a.press,y:-11*a.press)
                layer("glove",23,29,3*(1-max(max(open,a.press),hold)))
                cg.restoreGState()
                cg.saveGState()
                cg.translateBy(x:0,y:-8*open)
                layer("wavePalm",32,38,open)
                cg.restoreGState()
                cg.translateBy(x:3.1,y:-11*a.press)
                layer("press",25,25,a.press*(1-hold))
                layer("glove",21,26,a.press*(1-hold),bottom:0.27)
            }
        }
    }

    private func face(_ from: String,_ to: String,_ amount: Double,
                      _ mirror: Bool = false,_ dx: Double = 0,_ dy: Double = 0) {
        let t = smooth(amount)
        let a = dx != 0 || dy != 0 ? smooth((t-0.36)/0.28) : t
        let side = pose.radius*2
        if a < 1 {
            at(WZPoint(x:side*dx*t,y:side*dy*t)) {
                layer(from,side,side,4*(1-a))
            }
        }
        if a > 0 {
            at(WZPoint(x:side*dx*(t-1),y:side*dy*(t-1)),0,mirror ? -1 : 1) {
                layer(to,side,side,a)
            }
        }
    }
    private func expression() {
        let p = pose
        let typing = desk && p.attention > 0.75
        if p.sleep > 0.02 {
            if p.sleep < 0.44 { face("helmet","blink",p.sleep/0.44) }
            else { face("blink","sleep",(p.sleep-0.44)/0.23) }
        } else if p.joy > 0.025 {
            if typing && p.joy < 0.5 { face("focus","smile",p.joy*2,false,0,-0.065) }
            else if p.joy < 0.5 { face("helmet","smile",p.joy*2) }
            else { face("smile","happy",2*p.joy-1) }
        } else if p.sip > 0.001 {
            if p.sip < 0.4 && typing { face("focus","turn",p.sip/0.4,false,-0.075,-0.035) }
            else if p.sip < 0.4 { face("helmet","turn",(p.sip-0.12)/0.27,false,-0.04,0.025) }
            else if p.sip < 0.68 { face("turn","purse",(p.sip-0.41)/0.25,false,-0.045,-0.015) }
            else { face("purse","sip",(p.sip-0.71)/0.19,false,-0.02,0) }
        } else if p.cap > 0.001 {
            if p.look > 0.1 { cg.scaleBy(x:-1,y:1) }
            face(abs(p.look)>0.6 ? "glance":"helmet","cap",p.cap)
        } else if p.attention > 0.001 {
            if p.blink > 0.02 && p.attention > 0.85 { face("focus","blink",p.blink) }
            else { face("helmet","focus",p.attention) }
        } else if p.blink > 0.02 {
            if p.look > 0.6 { cg.scaleBy(x:-1,y:1) }
            face(abs(p.look)>0.6 ? "glance":"helmet","blink",p.blink)
        } else {
            face("helmet","glance",abs(p.look),p.look>0)
        }
    }
    private func straw(_ alpha: Double) {
        let c = cg
        c.setLineWidth(desk ? 4.4 : 3.5)
        c.setStrokeColor(red:0.96,green:0.98,blue:1,alpha:alpha)
        c.move(to:CGPoint(x:pose.cup.x,y:pose.cup.y-(desk ? 22 : 17)))
        c.addLine(to:CGPoint(x:pose.straw.x,y:pose.straw.y))
        c.strokePath()
    }

    private func rounded(_ box: CGRect,_ radius: CGFloat,_ rgb: Int,_ alpha: CGFloat = 1) {
        let c = cg
        c.setFillColor(red:CGFloat(rgb>>16)/255,green:CGFloat((rgb>>8)&255)/255,blue:CGFloat(rgb&255)/255,alpha:alpha)
        c.addPath(CGPath(roundedRect:box,cornerWidth:radius,cornerHeight:radius,transform:nil))
        c.fillPath()
    }

    private func keyboard() {
        let c = cg
        c.saveGState()
        c.setShadow(offset:CGSize(width:0,height:-3),blur:7,color:CGColor(gray:0.13,alpha:0.22))
        rounded(CGRect(x:96,y:235,width:199,height:61),9,0x284360)
        c.restoreGState()
        rounded(CGRect(x:97,y:234,width:197,height:58),8,0xc4d3e3)
        rounded(CGRect(x:99,y:235,width:193,height:54),7,0xf2f7fb)
        rounded(CGRect(x:101,y:239,width:189,height:50),5,0x879eb5)
        let now = ProcessInfo.processInfo.systemUptime
        for cap in KeyboardLayout.keycaps {
            let p = KeyboardLayout.canvasPoint(for:cap.key)
            let width = cap.widthUnits*(172 + (p.y-242)*12/45)-1.3
            let a = CGFloat(unit(((highlights[cap.key] ?? 0) - now)/0.21))
            let box = CGRect(x:p.x-width/2,y:p.y-4+a,width:width,height:7.3)
            rounded(box.offsetBy(dx:0,dy:1.1),1.7,0x537294)
            rounded(box,1.7,cap.isAmberAccent ? 0xf5b441 : 0xf6faff)
            if a > 0 { rounded(box,1.7,0x388bfa,min(1,a*1.7)) }
        }
        // The mouse belongs to the same canvas as the contact solver.
        let x = 83.0
        let y = mousePressed ? 261.0 : 259.0
        rounded(CGRect(x:x-16,y:y-10,width:31,height:42),15,0x364d68)
        rounded(CGRect(x:x-15,y:y-11,width:29,height:39),14,0xc5d7e8)
        rounded(CGRect(x:x-13,y:y-10,width:25,height:33),12,mousePressed ? 0x9dd7ff : 0xf7fbff)
        rounded(CGRect(x:x-2.5,y:y-4,width:4,height:8),2,0x467194)
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let context = NSGraphicsContext.current else { return }
        let c = context.cgContext
        c.clear(dirtyRect)
        guard !images.isEmpty else { return }
        c.saveGState()
        defer { c.restoreGState() }
        c.scaleBy(x:bounds.width/360,y:bounds.height/320)
        c.interpolationQuality = .high
        if !desk {
            leg(pose.left,-1)
            leg(pose.right,1)
        }
        at(pose.chest,pose.roll,pose.width) {
            layer("jacket",desk ? 132 : 78,desk ? 107 : 76)
        }
        if pose.parked > 0.001 {
            straw(pose.parked)
            at(pose.cup) { layer("cup",33,51,pose.parked) }
        }
        keyboard()
        sleeve(pose.left,-1)
        sleeve(pose.right,1)
        at(pose.head,pose.angle) { expression() }
        if pose.grip > 0.001 {
            straw(pose.grip)
            at(pose.cup) {
                cg.translateBy(x:desk ? -10 : -8,y:0)
                layer("grip",desk ? 56 : 44,desk ? 60 : 47,pose.grip)
            }
        }
        hand(pose.left,-1)
        hand(pose.right,1)
    }
}
