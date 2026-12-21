import AppKit
import CoreGraphics
final class RenderSettings {
 static let shared = RenderSettings()
 var coatTheme = CatCoatTheme.classicBlack
 var eyeTheme = EyeColorTheme.neonChartreuse
 var keyboardTheme = KeyboardTheme.classicMilk
 var activeKeyboardSkin: KeyboardSkinSpec { KeyboardSkinSpec.builtIn(keyboardTheme) }
 var showKeyLegends = false
 var overrideSkin: SkinSpec?
 var activeSkin: SkinSpec { overrideSkin ?? SkinSpec.builtIn(coatTheme) }
 let showKeyBadges = false
 let keyboardMarquee = false
 var showsKeyboardMarquee: Bool { keyboardMarquee && obsCaptureMode != 2 }
 let obsCaptureMode = 0
 var flipHorizontal = false
 let rotationDeg: CGFloat = 0
 var whiteOutline = true
 var outlineColor = "#FFFFFF"
 let overrideSkinIris = false
 let isEditMode = false
 let isEnglish = false
 let scale: CGFloat = 1.0
}
let output = URL(fileURLWithPath: CommandLine.arguments[1])
try! FileManager.default.createDirectory(at:output,withIntermediateDirectories:true)
func frame(_ coat: CatCoatTheme,_ eye:EyeColorTheme,_ state:Int,_ legacy:Bool = false,_ pose:Int = 0,_ occludedMuzzle:Bool = false,_ pointyChin:Bool = false)->CGContext {
 let p=CatPhysics()
 switch state {
 case 1: p.headYaw.value = -1; p.headPitch.value = -0.65; p.headTilt.value = -0.13
 case 2: p.headYaw.value = 1; p.headPitch.value = 0.65; p.headTilt.value = 0.13
 case 12: p.passwordFieldFocused = true
 case 11:
  p.headYaw.value=CGFloat(pose % 3 - 1);p.headPitch.value=CGFloat(pose / 3 - 1)
 case 10:
  p.headYaw.value=1;p.headPitch.value=1;p.headTilt.value=0.07
  p.eyeGaze.x.value=0.88;p.eyeGaze.y.value=0.85
 case 3:
  p.leftPaw.x.value=78;p.leftPaw.y.value=252;p.leftPawOnMouse=true
  p.rightPaw.x.value=240;p.rightPaw.y.value=268;p.rightPawTyping=true
  p.hindFootActive.value=1;p.hindFoot.x.value=164;p.hindFoot.y.value=270
  p.bodyTilt.value=0.12;p.bodySquash.value=0.90;p.tailPhase=2
 case 8,9:
  p.headYaw.value = -0.65;p.headPitch.value = 0.2;p.headTilt.value = -0.08
  if pose > 0 {
   p.headYaw.value = pose % 2 == 0 ? -1 : 1
   p.headPitch.value = pose % 4 < 2 ? -1 : 1
   p.headTilt.value = pose % 2 == 0 ? -0.18 : 0.18
   p.bodyTilt.value = pose % 2 == 0 ? -0.15 : 0.15
   p.bodySquash.value = pose % 4 < 2 ? 0.85 : 1.08
   p.headOffsetY.value = 14
  }
  if state == 8 {
   p.leftPaw.x.value=78;p.leftPaw.y.value=252;p.leftPawOnMouse=true
   if pose > 3 {p.rightPaw.x.value=240;p.rightPaw.y.value=262;p.rightPawTyping=true}
  }
 case 4:p.sleepiness=1;p.earFold.value=0.25
 case 5:p.petHeadIntensity=0.8;p.earFold.value=0.6
 case 6:p.petBodyIntensity=0.8
 case 7:p.huntIntensity.value=1;p.pupilScale.value=1.12;p.eyeGaze.x.value=0.7;p.eyeGaze.y.value = -0.4
 default:break
 }
 let s=RenderSettings.shared;s.coatTheme=coat;s.eyeTheme=eye
 let ctx=CGContext(data:nil,width:720,height:640,bitsPerComponent:8,bytesPerRow:720*4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
 ctx.translateBy(x:0,y:640);ctx.scaleBy(x:2,y:-2)
 if legacy {LegacyRenderer.draw(in:ctx,physics:p,showPermissionPill:false)} else {CurrentRenderer.draw(in:ctx,physics:p,showPermissionPill:false)}
 return ctx
}
func pixels(_ c:CGContext)->[UInt8] {Array(UnsafeBufferPointer(start:c.data!.assumingMemoryBound(to:UInt8.self),count:720*640*4))}
func save(_ c:CGContext,_ name:String){let rep=NSBitmapImageRep(cgImage:c.makeImage()!);try! rep.representation(using:.png,properties:[:])!.write(to:output.appendingPathComponent(name))}
// Password-focus coverage uses the normal seated renderer.
func irisPixels(_ data: [UInt8]) -> Int {
    var count = 0
    for y in 210..<284 {
        for x in 300..<440 {
            let i = (y * 720 + x) * 4
            if data[i + 1] > 150 && Int(data[i + 1]) - Int(data[i + 2]) > 55 { count += 1 }
        }
    }
    return count
}
let openIris = irisPixels(pixels(frame(.classicBlack, .neonChartreuse, 0)))
let closedIris = irisPixels(pixels(frame(.classicBlack, .neonChartreuse, 12)))
precondition(openIris > 0 && closedIris < openIris / 2, "Password focus should close the eyes")

let focusedPhysics = CatPhysics()
let typing = ScriptedFrameInput(now: 100, activeKeys: [.a, .l], orderedKeys: [.a, .l], mouseScreenPos: .zero,
                                mouseVelocity: .zero, leftMouseDown: false, rightMouseDown: false,
                                lastMouseMoveTime: 90, lastMouseClickTime: 90, lastKeyActivityTime: 100)
let testFrame = CGRect(origin: .zero, size: CatPhysics.canvasSize)
focusedPhysics.keyGlow[.a] = 1
focusedPhysics.passwordFieldFocused = true
focusedPhysics.step(dt: 1.0 / 60, windowFrameInScreen: testFrame, scripted: typing)
precondition(focusedPhysics.effectiveEyeClosure == 1 && focusedPhysics.keyGlow.isEmpty)
precondition(!focusedPhysics.leftPawTyping && !focusedPhysics.rightPawTyping, "Protected keys animated the paws")
focusedPhysics.passwordFieldFocused = false
focusedPhysics.step(dt: 1.0 / 60, windowFrameInScreen: testFrame, scripted: typing)
precondition(focusedPhysics.effectiveEyeClosure < 1 && (focusedPhysics.leftPawTyping || focusedPhysics.rightPawTyping),
             "Typing animation should resume when the password field loses focus")
print("PASS: password focus closes the eyes and suppresses key visuals until focus changes")

var n=0
let aboveKeyboard = 720 * 460 * 4
for coat in [CatCoatTheme.siamese] {
 for eye in [EyeColorTheme.neonChartreuse,.siameseBlue,.warmAmber,.iceCyan] {
  for state in [0,1,2,4,5,6,7] {
   let current = pixels(frame(coat,eye,state))
   let old = pixels(frame(coat,eye,state,true))
   // Universal sticker-style white outer outline only extends outside the silhouette, and aligned
   // idle front legs share the typing shoulder root (x: 312...423, y >= 352); all remaining opaque
   // pixels above the keyboard (head, ears, face, neck, back, tail) must stay unchanged.
   for i in stride(from: 0, to: aboveKeyboard, by: 4) where old[i + 3] == 255 {
    let px = i / 4
    let x = px % 720, y = px / 720
    if (312...423).contains(x) && y >= 352 { continue }
    precondition(abs(Int(current[i]) - Int(old[i])) <= 2 && abs(Int(current[i+1]) - Int(old[i+1])) <= 2 && abs(Int(current[i+2]) - Int(old[i+2])) <= 2 && current[i+3] == 255,
                 "Existing skin interior changed: \(coat), \(eye), \(state) at \(i)")
   }
   // Mechanical keycaps intentionally replaced v1.3.5 flat keys; verify the cached keyboard renders cleanly.
   let opaqueKeyboardPixels = stride(from: aboveKeyboard, to: current.count, by: 4).reduce(0) {
    $0 + (current[$1 + 3] > 200 ? 1 : 0)
   }
   precondition(opaqueKeyboardPixels > 15000,
                "Keyboard region missing pixels: \(coat), \(eye), \(state)")
   n += 1
  }
 }
}
for (name,coat) in [("shorthair",CatCoatTheme.shorthair),("orangeWhite",.orangeWhite)] {
 for state in 0..<8 {
  let c=frame(coat,.referenceHazel,state)
  precondition(pixels(c).filter{$0 != 0}.count>10000,"Empty action render")
  save(c,"\(name)-\(state).png")
 }
}
for (name,coat) in [("black",CatCoatTheme.classicBlack),("siamese",.siamese)] {save(frame(coat,coat == .siamese ? .siameseBlue : .neonChartreuse,0),name+".png")}
save(frame(.shorthair,.softAmber,0),"shorthair-amber.png")
print("PASS: \(n) legacy skin/eye/action frames match upstream v1.3.5 above the keyboard and preserve keyboard appearance; rendered 16 new skin/action frames.")

for (name,coat) in [("shorthair",CatCoatTheme.shorthair),("orangeWhite",.orangeWhite)] {
 save(frame(coat,.softAmber,8),name+"-shoulder-after.png")
 save(frame(coat,.softAmber,8,true),name+"-upstream-shoulder.png")
}

for coat in CatCoatTheme.allCases {
 let active = pixels(frame(coat,.softAmber,8)), idle = pixels(frame(coat,.softAmber,9))
 for y in 160..<316 {
  for x in 240..<490 {
   let i=(y*720+x)*4
   precondition(Array(active[i..<i+4]) == Array(idle[i..<i+4]),"Reaching arm changes face pixels: \(coat)")
  }
 }
}
print("PASS: reaching arms leave the face unchanged across all four skins")

for coat in CatCoatTheme.allCases {
 for pose in 1...8 {
  let active=pixels(frame(coat,.referenceHazel,8,false,pose)),idle=pixels(frame(coat,.referenceHazel,9,false,pose))
  let yaw:CGFloat=pose % 2 == 0 ? -1 : 1, tilt:CGFloat=pose % 2 == 0 ? -0.15 : 0.15
  let pitch:CGFloat=pose % 4 < 2 ? -1 : 1
  let cx=184+tilt*36+yaw*7.5,cy=126+14+pitch*4.8
  for y in Int((cy-35)*2)..<Int((cy+32)*2) {
   for x in Int((cx-52)*2)..<Int((cx+52)*2) {
    let i=(y*720+x)*4
    precondition(Array(active[i..<i+4]) == Array(idle[i..<i+4]),"Arm intrudes on turned face: \(coat), pose \(pose)")
   }
  }
 }
}
print("PASS: 32 extreme turn/tilt/squash poses preserve face pixels during mouse and typing actions")

precondition(EyeColorTheme.saved("淡金青绿（参考图）") == .referenceHazel)
for eye in EyeColorTheme.allCases {precondition(EyeColorTheme.saved(eye.rawValue) == eye)}
print("PASS: renamed hazel theme restores both old and current saved settings")

let swatch=CGContext(data:nil,width:1,height:1,bitsPerComponent:8,bytesPerRow:4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
swatch.setFillColor(NSColor(calibratedRed:216.0/255,green:170.0/255,blue:115.0/255,alpha:1).cgColor)
swatch.fill(CGRect(x:0,y:0,width:1,height:1))
let ginger=Array(UnsafeBufferPointer(start:swatch.data!.assumingMemoryBound(to:UInt8.self),count:4))
for pose in 1...8 {
 let buffer=pixels(frame(.orangeWhite,.referenceHazel,9,false,pose))
 let yaw:CGFloat=pose % 2 == 0 ? -1 : 1,tilt:CGFloat=pose % 2 == 0 ? -0.15 : 0.15
 let pitch:CGFloat=pose % 4 < 2 ? -1 : 1,roll:CGFloat=pose % 2 == 0 ? -0.18 : 0.18
 let cx=184+tilt*36+yaw*7.5,cy=126+14+pitch*4.8
 let x = -yaw*38,y:CGFloat = -8
 let px=Int((cx+x*cos(roll)-y*sin(roll))*2),py=Int((cy+x*sin(roll)+y*cos(roll))*2)
 let offset=(py*720+px)*4
 for channel in 0..<4 {precondition(abs(Int(buffer[offset+channel])-Int(ginger[channel])) <= 2,"Orange-white rear head exposed in pose \(pose)")}
}
print("PASS: orange-white rear head remains orange through left/right, pitch and roll poses")

// Turned-down cheek intersected a body spot in v1.3.3; sample its interior, not an antialiased edge.
swatch.setFillColor(NSColor(calibratedRed:242.0/255,green:238.0/255,blue:228.0/255,alpha:1).cgColor)
swatch.fill(CGRect(x:0,y:0,width:1,height:1))
let milk=Array(UnsafeBufferPointer(start:swatch.data!.assumingMemoryBound(to:UInt8.self),count:4))
let chin=pixels(frame(.orangeWhite,.referenceHazel,2))
// Track material points on the moving cheek instead of fixed screen pixels:
// changing its smooth depth legitimately moves the cheek on screen.
let chinPose=CatPhysics();chinPose.headYaw.value=1;chinPose.headPitch.value=0.65;chinPose.headTilt.value=0.13
let chinCenter=CGPoint(x:191.5,y:126+0.65*4.8)
for y in 24...26 {for x in 10...12 {
 let pt=CurrentRenderer.coatMarkPoint(CGPoint(x:x,y:y),headSurface:true,skull:false,coat:.orangeWhite,seatX:184,seatY:226,head:chinCenter,physics:chinPose,whiteSurface:true)
 let i=(Int(pt.y*2)*720+Int(pt.x*2))*4
 for ch in 0..<4 {precondition(abs(Int(chin[i+ch])-Int(milk[ch]))<=2,"Body spot visible through cheek material")}
}}
print("PASS: 9 cheek material points remain opaque white")

let neck=CoatPatterns.orangeWhite.first{$0.head && !$0.skull && $0.rgb==0xF2EEE4 && $0.points.contains{abs($0.x)>46}}!
for side:CGFloat in [-1,1] {
 let pose=CatPhysics();pose.headYaw.value=side
 var edge=neck.points.filter{$0.x*side>=29 && $0.y>=20 && $0.y<=28}
 if side>0 {edge.reverse()}
 var last:CGFloat = -CGFloat.infinity
 for pt in edge {
  let q=CurrentRenderer.coatMarkPoint(pt,headSurface:true,skull:false,coat:.orangeWhite,seatX:0,seatY:0,head:.zero,physics:pose,whiteSurface:true).x*side
  precondition(q>=last-0.001,"White neck contour folds into an orange point")
  last=q
 }
}
print("PASS: left/right white cheek rim has no contour folds")

for coat in [CatCoatTheme.shorthair,.orangeWhite] {
 let marks=CoatPatterns.marks(for:coat)
 let lastBody=marks.lastIndex(where:{!$0.head})!
 let firstPattern=marks.firstIndex(where:{$0.head && !$0.skull && $0.rgb != 0xF2EEE4})!
 precondition(firstPattern>lastBody,"Body element painted above head pattern")
 let face=marks.last!
 precondition(face.head && !face.skull && face.rgb==0xF2EEE4 && face.alpha==1 && face.width==0,"Cheek/chin must be the opaque foreground coat layer")
}
func cheekPath(_ points:[CGPoint])->CGPath {
 let p=CGMutablePath();p.addLines(between:points);p.closeSubpath();return p
}
let roundedCheek=cheekPath(CoatPatterns.shorthair.last!.points)
precondition(roundedCheek.contains(CGPoint(x:0,y:34)),"Rounded chin lost its central arc")
precondition(!roundedCheek.contains(CGPoint(x:14,y:34)),"Shorthair lower chin still has a flat wide edge")
print("PASS: all body marks behind head patterns; opaque foreground cheeks; small rounded shorthair chin")
for coat in [CatCoatTheme.shorthair,.orangeWhite] {
 let now=CoatPatterns.marks(for:coat)
 let old=BaselinePatterns.marks(for:coat)
 let body=now.filter{!$0.head},oldBody=old.filter{!$0.head}
 precondition(body.count==oldBody.count)
 for (index,pair) in zip(body,oldBody).enumerated() {
 let (a,b)=pair
 if coat == .orangeWhite && index == 0 {
  precondition(Array(a.points.prefix(25)) == Array(b.points.prefix(25)),"Rounded inner body-spot boundary changed")
  precondition(a.points.map{$0.x}.max()! > 80,"Outer orange spot does not bleed beyond silhouette")
  continue
 }
 precondition(a.points==b.points && a.rgb==b.rgb && a.width==b.width && a.alpha==b.alpha,"Original body coat artwork changed")}
 let patterns=now.filter{$0.head && !$0.skull && $0.rgb != 0xF2EEE4}
 let oldPatterns=old.filter{$0.head && !$0.skull && $0.rgb != 0xF2EEE4}
 precondition(patterns.count==oldPatterns.count)
 for (a,b) in zip(patterns,oldPatterns) {precondition(a.points==b.points && a.rgb==b.rgb && a.width==b.width && a.alpha==b.alpha,"Original head pattern changed")}
}
print("PASS: rounded body-spot inner edges, tabby stripes and forehead preserved; right outer spot covers silhouette")

let rightDown=pixels(frame(.orangeWhite,.referenceHazel,10))
for y in 313...315 {for x in 429...431 {
 let i=(y*720+x)*4
 for ch in 0..<4 {precondition(abs(Int(rightDown[i+ch])-Int(milk[ch]))<=2,"Body spot exposed in extreme right-down cheek overlap")}
}}
print("PASS: extreme right-down face covers all 9 formerly exposed body-spot pixels")

let frontBody=pixels(frame(.orangeWhite,.referenceHazel,0))
for y in 313...315 {for x in 430...432 {
 let i=(y*720+x)*4
 for ch in 0..<4 {precondition(abs(Int(frontBody[i+ch])-Int(ginger[ch]))<=2,"Extra chin coverage hides front-facing body spot")}
}}
print("PASS: front-facing body spot remains visible while extreme right-down cheek stays opaque")

RenderSettings.shared.showKeyLegends = false
let withoutLegends = pixels(frame(.orangeWhite,.referenceHazel,0))
RenderSettings.shared.showKeyLegends = true
let withLegends = pixels(frame(.orangeWhite,.referenceHazel,0))
precondition(withoutLegends != withLegends,"Keyboard legend toggle has no effect")
for y in 160..<342 { for x in 240..<490 { let i=(y*720+x)*4
 precondition(Array(withoutLegends[i..<i+4]) == Array(withLegends[i..<i+4]),"Keyboard legends change face artwork")
}}
RenderSettings.shared.showKeyLegends = false
print("PASS: keyboard legend toggle changes keys without changing face pixels")

// The nose and both mouth lobes stay visible at all nine full yaw/pitch poses.
func hasInk(_ data:[UInt8],_ at:CGPoint,_ nose:Bool)->Bool {
 let px=Int(at.x*2),py=Int(at.y*2)
 for y in (py-2)...(py+2) {for x in (px-2)...(px+2) {
  let i=(y*720+x)*4; let rgb=Array(data[i..<i+3]).map{Int($0)}
  if nose && rgb[0]>200 && rgb[0]-rgb[1]>35 && rgb[2]-rgb[1]>5 && rgb[2]<200 {return true}
  if !nose && rgb.min()! > 85 && rgb.max()! < 205 && rgb.max()!-rgb.min()! < 20 {return true}
 }}
 return false
}
for (name,coat) in [("shorthair",CatCoatTheme.shorthair),("orangeWhite",.orangeWhite)] {
 for pose in 0..<9 {
  let yaw=CGFloat(pose % 3 - 1),pitch=CGFloat(pose / 3 - 1)
  let c=frame(coat,.referenceHazel,11,false,pose),data=pixels(c)
  let center=CGPoint(x:184+yaw*7.5,y:126+pitch*4.8)
  func location(_ x:CGFloat,_ y:CGFloat)->CGPoint {
   let p=CurrentRenderer.projectHead3D(x:x,y:y,z:30,yawRad:yaw*0.5,pitchRad:pitch*0.36).pt
   return CGPoint(x:center.x+p.x,y:center.y+p.y)
  }
  precondition(hasInk(data,location(0,9.8),true),"Nose lost at pose \(pose), \(coat)")
  precondition(hasInk(data,location(-3.025,17.0875),false),"Left mouth lost at pose \(pose), \(coat)")
  precondition(hasInk(data,location(3.025,17.0875),false),"Right mouth lost at pose \(pose), \(coat)")
  save(c,"\(name)-muzzle-view-\(pose).png")
 }
}
print("PASS: noses and both mouth lobes visible in all 18 extreme yaw/pitch renders")

// MARK: - .kurocat skins (docs/skin-format.md)
let repoRoot = ProcessInfo.processInfo.environment["KUROCAT_ROOT"].map { URL(fileURLWithPath: $0) }
    ?? URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
let templates: [(String, CatCoatTheme, EyeColorTheme)] = [("black", .classicBlack, .neonChartreuse), ("siamese", .siamese, .siameseBlue),
                                                          ("shorthair", .shorthair, .softAmber), ("orangeWhite", .orangeWhite, .referenceHazel)]
for (file, coat, eye) in templates {
 let spec = try! SkinSpec.load(contentsOf: repoRoot.appendingPathComponent("skins/\(file).kurocat"))
 precondition(spec.name == SkinSpec.builtIn(coat).name, "Template name mismatch: \(file)")
 for state in [0, 2, 3, 7] {
  RenderSettings.shared.overrideSkin = nil
  let builtIn = pixels(frame(coat, eye, state))
  RenderSettings.shared.overrideSkin = spec
  let imported = pixels(frame(coat, eye, state))
  var far = 0
  for i in stride(from: 0, to: builtIn.count, by: 4) where (0..<4).contains(where: { abs(Int(builtIn[i + $0]) - Int(imported[i + $0])) > 6 }) { far += 1 }
  precondition(far < 200, "Template \(file) drifts from the built-in coat in state \(state): \(far) px")
 }
}
let demo = try! SkinSpec.load(contentsOf: repoRoot.appendingPathComponent("skins/samples/curve-regions-demo.kurocat"))
precondition(demo.regions.count >= 3 && demo.shape.bodyWidth > 1.2, "Sample skin lost its curve regions / chubby shape")
RenderSettings.shared.overrideSkin = demo
for state in [0, 1, 2, 3, 8] {
 let c = frame(.classicBlack, .softAmber, state, false, state == 8 ? 3 : 0)
 precondition(pixels(c).filter { $0 != 0 }.count > 10000, "Empty sample-skin render")
 save(c, "curve-regions-demo-\(state).png")
}
RenderSettings.shared.overrideSkin = nil
func rejects(_ json: String, _ fragment: String) {
 do { _ = try SkinSpec.parse(Data(json.utf8)); preconditionFailure("Accepted invalid skin: \(json)") }
 catch { precondition(error.localizedDescription.contains(fragment), "Unexpected error for \(json): \(error.localizedDescription)") }
}
rejects("{", "JSON")
rejects("[]", "JSON 对象")
rejects(##"{"name":"x","palette":{"body":"#000000"}}"##, "formatVersion")
rejects(##"{"formatVersion":3,"name":"x","palette":{"body":"#000000"}}"##, "升级")
rejects(##"{"formatVersion":2,"minAppVersion":"bad","name":"x","palette":{"body":"#000000"}}"##, "minAppVersion")
precondition(SkinSpec.compareVersions("1.5.3", "1.5.2") > 0 && SkinSpec.compareVersions("1.5.10", "1.5.9") > 0, "compareVersions broken")
_ = try! SkinSpec.parse(Data(##"{"formatVersion":2,"minAppVersion":"1.5.3","name":"v2","palette":{"body":"#000000"}}"##.utf8))
rejects(##"{"formatVersion":1,"name":"x","palette":{"body":"pink"}}"##, "palette.body")
rejects(##"{"formatVersion":1,"name":"x","palette":{}}"##, "palette.body")
rejects(##"{"formatVersion":1,"name":"x","palette":{"body":"#000000"},"regions":[{"space":123,"fill":"#FFFFFF","anchors":[]}]}"##, "regions[0].space")
rejects(##"{"formatVersion":1,"name":"x","palette":{"body":"#000000"},"shape":{"bodyWidth":"fat"}}"##, "shape.bodyWidth")
let clamped = try! SkinSpec.parse(Data(##"{"formatVersion":1,"name":"  胖  ","palette":{"body":"#112233","hindLeg":"#223344","hindPaw":"#334455"},"shape":{"bodyWidth":9},"unknownField":true,"marks":[{"space":"hindLeg","kind":"polygon","color":"#FFFFFF","points":[[10,0],[50,5],[80,-5]]},{"space":"wing","kind":"polygon","color":"#FFFFFF","points":[[10,0],[50,5],[80,-5]]}]}"##.utf8))
precondition(clamped.shape.bodyWidth == 1.35 && clamped.name == "胖", "Clamping / trimming / unknown-field rules broken")
precondition(clamped.marks.count == 1 && clamped.marks[0].space == .hindLeg && clamped.palette.hindLeg != nil && clamped.palette.hindPaw != nil, "hindLeg support / forward-compat unknown-space skip broken")
print("PASS: 4 .kurocat templates match their built-in coats, curve-regions sample renders, invalid files are rejected in Chinese")

// MARK: - A sleeping cat lying still is not animating
let sitting=CatPhysics()
precondition(!sitting.isChangingLie,"A sitting cat counts as changing its lie")
let lyingStill=CatPhysics();lyingStill.lieIntensity.value=1;lyingStill.lieIntensity.target=1
precondition(!lyingStill.isChangingLie,"A cat lying still counts as changing its lie")
let lyingDown=CatPhysics();lyingDown.lieIntensity.value=0.4;lyingDown.lieIntensity.target=1
precondition(lyingDown.isChangingLie,"Lying down does not count as changing the lie")
let sittingUp=CatPhysics();sittingUp.lieIntensity.value=0.7;sittingUp.lieIntensity.target=0
precondition(sittingUp.isChangingLie,"Sitting up does not count as changing the lie")
let settling=CatPhysics();settling.lieIntensity.value=1;settling.lieIntensity.target=1;settling.lieIntensity.velocity=0.3
precondition(settling.isChangingLie,"A lying cat still in motion does not count as changing the lie")
print("PASS: lying down, sitting up and settling count as lie changes; sitting or lying still does not")

// MARK: - Issue #125: custom black cat skins stay seamless at neck, shoulders & paws when looking up and typing
do {
    func encodeRGBA(_ bytes: [UInt8], w: Int, h: Int) -> String {
        var mutable = bytes
        let cs = CGColorSpace(name: CGColorSpace.sRGB)!
        let ctx = CGContext(data: &mutable, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue)!
        let rep = NSBitmapImageRep(cgImage: ctx.makeImage()!)
        return rep.representation(using: .png, properties: [:])!.base64EncodedString()
    }
    func solidBlackPNG(_ w: Int, _ h: Int) -> String {
        var b = [UInt8](repeating: 0, count: w * h * 4)
        for i in 0..<(w * h) { b[i*4] = 22; b[i*4+1] = 22; b[i*4+2] = 24; b[i*4+3] = 255 }
        return encodeRGBA(b, w: w, h: h)
    }
    func bodyBelowNeutralChinPNG() -> String {
        let w = 144, h = 156
        var b = [UInt8](repeating: 0, count: w * h * 4)
        for py in 0..<h {
            let bodyY = -132.0 + (Double(py) + 0.5) / Double(h) * 156.0
            for px in 0..<w {
                let bodyX = -72.0 + (Double(px) + 0.5) / Double(w) * 144.0
                if bodyY >= Double(SkinPartTexture.neutralJawY(CGFloat(abs(bodyX)))) {
                    let o = (py * w + px) * 4
                    b[o] = 22; b[o+1] = 22; b[o+2] = 24; b[o+3] = 255
                }
            }
        }
        return encodeRGBA(b, w: w, h: h)
    }
    func neutralHeadPNG() -> String {
        let w = 152, h = 132
        var b = [UInt8](repeating: 0, count: w * h * 4)
        for py in 0..<h {
            let hy = -66.0 + (Double(py) + 0.5) / Double(h) * 132.0
            for px in 0..<w {
                let hx = -76.0 + (Double(px) + 0.5) / Double(w) * 152.0
                let ry = hy < 5.0 ? 35.0 : 29.0
                if (hx / 42.5) * (hx / 42.5) + ((hy - 5.0) / ry) * ((hy - 5.0) / ry) <= 1.0 {
                    let o = (py * w + px) * 4
                    b[o] = 22; b[o+1] = 22; b[o+2] = 24; b[o+3] = 255
                }
            }
        }
        return encodeRGBA(b, w: w, h: h)
    }
    func armZeroToTipPNG() -> String {
        let w = 130, h = 28
        var b = [UInt8](repeating: 0, count: w * h * 4)
        for py in 0..<h {
            for px in 0..<w {
                let xCoord = -8.0 + (Double(px) + 0.5) / Double(w) * 130.0
                if xCoord >= 0.0 && xCoord <= 122.0 {
                    let o = (py * w + px) * 4
                    b[o] = 22; b[o+1] = 22; b[o+2] = 24; b[o+3] = 255
                }
            }
        }
        return encodeRGBA(b, w: w, h: h)
    }
    func renderCustom(_ spec: SkinSpec, pitch: CGFloat, yaw: CGFloat, tilt: CGFloat, typing: Bool) -> [UInt8] {
        RenderSettings.shared.overrideSkin = spec
        let p = CatPhysics()
        p.headPitch.value = pitch; p.headYaw.value = yaw; p.headTilt.value = tilt
        if typing {
            p.leftPaw.x.value = 148; p.leftPaw.y.value = 246; p.leftPawTyping = true
            p.rightPaw.x.value = 225; p.rightPaw.y.value = 248; p.rightPawTyping = true
            p.bodySquash.value = 0.92
        }
        let ctx = CGContext(data: nil, width: 720, height: 640, bitsPerComponent: 8, bytesPerRow: 720 * 4,
                            space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        ctx.translateBy(x: 0, y: 640); ctx.scaleBy(x: 2, y: -2)
        CurrentRenderer.draw(in: ctx, physics: p, showPermissionPill: false)
        return pixels(ctx)
    }
    func brightInteriorCount(_ buf: [UInt8], x0: Int, y0: Int, x1: Int, y1: Int) -> Int {
        var count = 0
        for y in (y0 * 2)..<(y1 * 2) {
            for x in (x0 * 2)..<(x1 * 2) {
                let i = (y * 720 + x) * 4
                if buf[i + 3] > 220 && buf[i] > 180 && buf[i + 1] > 180 && buf[i + 2] > 180 { count += 1 }
            }
        }
        return count
    }

    let solidBlack = solidBlackPNG(64, 64)
    let partTexBlack = try! SkinSpec.parse(Data("""
    {"formatVersion":2,"name":"CustomBlackPartTex","palette":{"body":"#FAF7F1","belly":"#FFFFFF","legs":"#FAF7F1","paws":"#FFFFFF","earOuter":"#F4EFE6","tail":"#F4EFE6"},
     "partTextures":{"head":"\(neutralHeadPNG())","body":"\(bodyBelowNeutralChinPNG())","leftArm":"\(armZeroToTipPNG())","rightArm":"\(armZeroToTipPNG())","leftEar":"\(solidBlack)","rightEar":"\(solidBlack)","tail":"\(solidBlack)","leftHindPaw":"\(solidBlack)","rightHindPaw":"\(solidBlack)"}}
    """.utf8))
    let ptUpType = renderCustom(partTexBlack, pitch: -1, yaw: 0.5, tilt: 0.1, typing: true)
    precondition(brightInteriorCount(ptUpType, x0: 148, y0: 142, x1: 222, y1: 185) == 0,
                 "Custom black partTextures skin exposed white neck block when looking up")
    precondition(brightInteriorCount(ptUpType, x0: 142, y0: 170, x1: 230, y1: 228) == 0,
                 "Custom black partTextures skin exposed white shoulder block when typing")
    // Paws above the keyboard outline (y: 239...245 around left paw x: 144...152 and right paw x: 221...229) must have no winding-cancellation white hole
    precondition(brightInteriorCount(ptUpType, x0: 144, y0: 239, x1: 152, y1: 246) == 0 &&
                 brightInteriorCount(ptUpType, x0: 221, y0: 241, x1: 229, y1: 248) == 0,
                 "Custom black partTextures skin exposed white wrist/paw hole when typing")
    RenderSettings.shared.whiteOutline = false
    let ptDown = renderCustom(partTexBlack, pitch: 1, yaw: -0.6, tilt: 0, typing: false)
    RenderSettings.shared.whiteOutline = true
    precondition(brightInteriorCount(ptDown, x0: 148, y0: 96, x1: 222, y1: 122) == 0,
                 "Custom black partTextures skin exposed white crown rim when looking down")

    let marksBlack = try! SkinSpec.parse(Data("""
    {"formatVersion":1,"name":"CustomBlackMarks","palette":{"body":"#FAF7F1","belly":"#FFFFFF","legs":"#FAF7F1","paws":"#161618","earOuter":"#161618","tail":"#161618"},
     "marks":[
       {"space":"head","kind":"polygon","color":"#161618","points":[[-70,-60],[70,-60],[70,40],[-70,40]]},
       {"space":"body","kind":"polygon","color":"#161618","points":[[-50,-92],[-31,-74],[-17,-68],[0,-66],[17,-68],[31,-74],[50,-92],[70,30],[-70,30]]},
       {"space":"leftArm","kind":"polygon","color":"#161618","points":[[0,-12],[25,-12],[50,-12],[75,-12],[100,-12],[100,12],[75,12],[50,12],[25,12],[0,12]]},
       {"space":"rightArm","kind":"polygon","color":"#161618","points":[[0,-12],[25,-12],[50,-12],[75,-12],[100,-12],[100,12],[75,12],[50,12],[25,12],[0,12]]}
     ]}
    """.utf8))
    let mkUpType = renderCustom(marksBlack, pitch: -1, yaw: 0.5, tilt: 0.1, typing: true)
    precondition(brightInteriorCount(mkUpType, x0: 148, y0: 142, x1: 222, y1: 185) == 0,
                 "Custom black marks skin exposed white neck block when looking up")
    precondition(brightInteriorCount(mkUpType, x0: 145, y0: 170, x1: 226, y1: 225) == 0,
                 "Custom black marks skin exposed white shoulder block when typing")

    let bellyBlack = try! SkinSpec.parse(Data("""
    {"formatVersion":1,"name":"CustomBlackWhiteBelly","palette":{"body":"#161618","belly":"#FFFFFF","legs":"#161618","paws":"#141416","earOuter":"#161618","tail":"#161618"}}
    """.utf8))
    let blUpType = renderCustom(bellyBlack, pitch: -1, yaw: 0.5, tilt: 0.1, typing: true)
    precondition(brightInteriorCount(blUpType, x0: 142, y0: 170, x1: 230, y1: 225) == 0,
                 "Custom black skin with white belly / distinct paws exposed white shoulder block when typing")

    RenderSettings.shared.overrideSkin = nil
    print("PASS: Issue #125 custom black skins (partTextures, marks, white belly/paws) stay seamless at neck, shoulders & wrists")
}

// Regression test: configurable outlineColor parsing, fallback, and rendered outer rim color
do {
    precondition(OutlineColor.normalizeHex(nil) == "#FFFFFF")
    precondition(OutlineColor.normalizeHex("") == "#FFFFFF")
    precondition(OutlineColor.normalizeHex("#FFF") == "#FFFFFF")
    precondition(OutlineColor.normalizeHex("1F2328") == "#FFFFFF")
    precondition(OutlineColor.normalizeHex("#GGGGGG") == "#FFFFFF")
    precondition(OutlineColor.normalizeHex("#1f2328") == "#1F2328")
    precondition(OutlineColor.normalizeHex("  #e6a23c\n") == "#E6A23C")

    let whiteCat = try! SkinSpec.parse(Data("""
    {"formatVersion":1,"name":"WhiteCatOutlineCheck","palette":{"body":"#FFFFFF","belly":"#FFFFFF","legs":"#FFFFFF","paws":"#FFFFFF","earOuter":"#FFFFFF","tail":"#FFFFFF"}}
    """.utf8))
    RenderSettings.shared.overrideSkin = whiteCat
    RenderSettings.shared.whiteOutline = true
    RenderSettings.shared.outlineColor = "#E6A23C"
    let ctx = frame(.classicBlack, .neonChartreuse, 0)
    // Scan crown/ear silhouette band for warm gold (#E6A23C: high R, mid G, low B) outer rim pixels
    let ptr = ctx.data!.assumingMemoryBound(to: UInt8.self)
    let w = ctx.width, h = ctx.height, bpr = ctx.bytesPerRow
    var goldRimPixels = 0
    for y in (65 * 2)..<(145 * 2) where y < h {
        for x in (115 * 2)..<(255 * 2) where x < w {
            let off = y * bpr + x * 4
            let a = Int(ptr[off + 3])
            if a < 180 { continue }
            let r = Int(ptr[off]) * 255 / a
            let g = Int(ptr[off + 1]) * 255 / a
            let b = Int(ptr[off + 2]) * 255 / a
            if r > 200 && g > 130 && g < 195 && b < 90 {
                goldRimPixels += 1
            }
        }
    }
    RenderSettings.shared.outlineColor = "#FFFFFF"
    RenderSettings.shared.overrideSkin = nil
    precondition(goldRimPixels > 60, "Expected custom #E6A23C outline pixels on white cat silhouette, got \(goldRimPixels)")
    print("PASS: Configurable outlineColor renders \(goldRimPixels) custom #E6A23C rim pixels on white cat")
}

// Regression test: Issue #157 — typing-combo-fx Excited mood must NEVER trigger dizzy,
// while sustained rapid mouse shaking still triggers dizzy normally.
do {
    let p = CatPhysics()
    p.pluginMood = 3 // excited (as triggered by typing-combo-fx combo >= 15)
    let f = CGRect(origin: .zero, size: CatPhysics.canvasSize)
    var t: CFTimeInterval = 200.0
    let dt: CGFloat = 1.0 / 60.0
    for i in 0..<(60 * 15) {
        t += Double(dt)
        let key: PhysicalKey = (i % 2 == 0) ? .a : .l
        let input = ScriptedFrameInput(
            now: t, activeKeys: [key], orderedKeys: [key],
            mouseScreenPos: CGPoint(x: 180, y: 160), mouseVelocity: .zero,
            leftMouseDown: false, rightMouseDown: false,
            lastMouseMoveTime: 100, lastMouseClickTime: 100, lastKeyActivityTime: t
        )
        p.step(dt: dt, windowFrameInScreen: f, scripted: input)
        precondition(p.dizzyIntensity.value == 0 && p.dizzyIntensity.target == 0,
                     "Issue #157 regression: typing with pluginMood=excited triggered dizzy at frame \(i)")
    }
    precondition(p.huntIntensity.value > 0.50,
                 "Excited typing combo should still show alert/excited pupils, got hunt=\(p.huntIntensity.value)")

    // Sustained rapid mouse shaking (>10s) must still trigger dizzy!
    let pShake = CatPhysics()
    var ts: CFTimeInterval = 400.0
    for _ in 0..<(60 * 11) {
        ts += Double(dt)
        let shakeInput = ScriptedFrameInput(
            now: ts, activeKeys: [], orderedKeys: [],
            mouseScreenPos: CGPoint(x: 180, y: 160), mouseVelocity: CGVector(dx: 2800, dy: 0),
            leftMouseDown: false, rightMouseDown: false,
            lastMouseMoveTime: ts, lastMouseClickTime: 100, lastKeyActivityTime: 100
        )
        pShake.step(dt: dt, windowFrameInScreen: f, scripted: shakeInput)
    }
    precondition(pShake.dizzyIntensity.value > 0.50,
                 "Sustained rapid mouse shaking should still trigger dizzy, got \(pShake.dizzyIntensity.value)")
    print("PASS: Issue #157 typing with pluginMood=excited never triggers dizzy while mouse shaking still triggers dizzy")
}

// Regression test: Issue #151 — head-bump skin swap starts immediately without 1-frame flash,
// wakes sleeping cat, preserves outgoing cat eye color, renders both cats cleanly, and cancels on disable/Douni.
do {
    let savedSwap = CatSettings.shared.skinSwapAnimation
    CatSettings.shared.skinSwapAnimation = true
    defer { CatSettings.shared.skinSwapAnimation = savedSwap }

    let black = SkinSpec.builtIn(.classicBlack)
    let siamese = SkinSpec.builtIn(.siamese)
    var douni = SkinSpec.builtIn(.classicBlack)
    douni.id = "custom:douni-test"
    douni.renderStyle = .douni

    let p = CatPhysics()
    p.seedSkinSwap(black, eyeTheme: .neonChartreuse, overrideSkinIris: false)
    precondition(!p.isSkinSwapping)

    // Sleep cat (idle > 90s, lying flat), then switch skin -> syncSkinSwap starts immediately,
    // wakes cat, resets lieIntensity, and stays awake throughout the full 2.0s head-bump swap even with no input!
    let t0: CFTimeInterval = 200.0
    p.sleepiness = 0.98
    p.lieIntensity.value = 1.0
    p.lieIntensity.target = 1.0
    p.syncSkinSwap(siamese, eyeTheme: .siameseBlue, overrideSkinIris: false, now: t0)
    precondition(p.isSkinSwapping, "Skin swap must start immediately on syncSkinSwap")
    precondition(p.sleepiness == 0 && p.lieIntensity.value == 0, "Skin swap must wake sleeping cat and sit upright")
    precondition(p.skinSwap?.fromSkin.id == "builtin:0" && p.skinSwap?.fromEyeTheme == .neonChartreuse,
                 "Outgoing cat must preserve its original skin and eyeTheme snapshot")

    let savedCoat = CatSettings.shared.coatTheme
    let savedEye = CatSettings.shared.eyeTheme
    let savedCustom = CatSettings.shared.customSkin
    CatSettings.shared.customSkin = ""
    CatSettings.shared.coatTheme = .siamese
    CatSettings.shared.eyeTheme = .siameseBlue
    defer {
        CatSettings.shared.customSkin = savedCustom
        CatSettings.shared.coatTheme = savedCoat
        CatSettings.shared.eyeTheme = savedEye
    }
    let idleFrame = CGRect(x: 400, y: 300, width: 360, height: 320)
    // Simulate 1.05s of stepping with ancient lastKey/lastMouse times (idle > 100s) -> must NOT relapse into sleep!
    for stepIdx in 1...63 {
        let idleInput = ScriptedFrameInput(
            now: t0 + Double(stepIdx) / 60.0,
            activeKeys: [],
            orderedKeys: [],
            mouseScreenPos: CGPoint(x: 900, y: 600),
            mouseVelocity: .zero,
            leftMouseDown: false,
            rightMouseDown: false,
            lastMouseMoveTime: 50.0,
            lastMouseClickTime: 50.0,
            lastKeyActivityTime: 50.0
        )
        p.step(dt: 1.0 / 60.0, windowFrameInScreen: idleFrame, scripted: idleInput)
    }
    precondition(p.isSkinSwapping && p.skinSwap?.phase == .bump,
                 "Expected head-bump phase at t=1.05s, got phase=\(String(describing: p.skinSwap?.phase))")
    precondition(p.sleepiness == 0 && p.lieIntensity.value < 0.05,
                 "Cat must not fall back asleep mid-swap (sleepiness=\(p.sleepiness), lie=\(p.lieIntensity.value))")

    // Render mid-bump frame (t = 1.05s) and verify both incoming (left) and outgoing (right) cats draw pixels
    RenderSettings.shared.coatTheme = .siamese
    RenderSettings.shared.eyeTheme = .siameseBlue
    let bumpCtx = CGContext(data: nil, width: 720, height: 640, bitsPerComponent: 8, bytesPerRow: 720 * 4,
                            space: CGColorSpaceCreateDeviceRGB(),
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    bumpCtx.translateBy(x: 0, y: 640)
    bumpCtx.scaleBy(x: 2, y: -2)
    CurrentRenderer.draw(in: bumpCtx, physics: p, showPermissionPill: false)
    let bumpData = pixels(bumpCtx)
    var leftCatOpaque = 0
    var rightCatOpaque = 0
    for y in (95 * 2)..<(185 * 2) {
        for x in (80 * 2)..<(145 * 2) {
            if bumpData[(y * 720 + x) * 4 + 3] > 200 { leftCatOpaque += 1 }
        }
        for x in (175 * 2)..<(235 * 2) {
            if bumpData[(y * 720 + x) * 4 + 3] > 200 { rightCatOpaque += 1 }
        }
    }
    precondition(leftCatOpaque > 500 && rightCatOpaque > 500,
                 "Expected both cats visible during head-bump swap, got left=\(leftCatOpaque) right=\(rightCatOpaque)")

    // Disabling skinSwapAnimation immediately cancels in-progress swap
    CatSettings.shared.skinSwapAnimation = false
    p.syncSkinSwap(siamese, eyeTheme: .siameseBlue, overrideSkinIris: false)
    precondition(!p.isSkinSwapping, "Disabling skinSwapAnimation should cancel active swap")

    // Switching mid-swap to Douni immediately cancels active swap
    CatSettings.shared.skinSwapAnimation = true
    p.syncSkinSwap(black, eyeTheme: .neonChartreuse, overrideSkinIris: false)
    precondition(p.isSkinSwapping)
    p.syncSkinSwap(douni, eyeTheme: .iceCyan, overrideSkinIris: false)
    precondition(!p.isSkinSwapping, "Switching to Douni should cancel active swap")
    print("PASS: Issue #151 skin swap starts immediately, wakes cat, preserves outgoing eyeTheme, renders head-bump, and cancels cleanly")
}

// Regression test: Issue #182 — Workshop-exported partTextures.leftArm/rightArm with full-bleed
// UV pixels (x in [0, 122]) must stay strictly clipped to (limbPath ∪ pawRect) on the mouse paw
// without leaking a tilted rectangle past the paw tip, while preserving Issue #125 wrist overlap
// (no winding-rule cancellation hole under normal or horizontally flipped rendering, colorpoint or standard).
do {
    func solidPNG(_ r: UInt8, _ g: UInt8, _ b: UInt8, w: Int = 130, h: Int = 28) -> String {
        var bytes = [UInt8](repeating: 0, count: w * h * 4)
        for i in 0..<(w * h) {
            bytes[i * 4] = r; bytes[i * 4 + 1] = g; bytes[i * 4 + 2] = b; bytes[i * 4 + 3] = 255
        }
        let cs = CGColorSpace(name: CGColorSpace.sRGB)!
        let ctx = CGContext(data: &bytes, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue)!
        let rep = NSBitmapImageRep(cgImage: ctx.makeImage()!)
        return rep.representation(using: .png, properties: [:])!.base64EncodedString()
    }

    let magentaArm = solidPNG(255, 0, 255)
    let stdSkin = try! SkinSpec.parse(Data("""
    {"formatVersion":2,"name":"PawClipStd","palette":{"body":"#FAF7F1","legs":"#00FF00","paws":"#00FF00","earOuter":"#FAF7F1","tail":"#FAF7F1"},
     "partTextures":{"leftArm":"\(magentaArm)"}}
    """.utf8))
    let cpSkin = try! SkinSpec.parse(Data("""
    {"formatVersion":2,"name":"PawClipColorpoint","palette":{"body":"#FAF7F1","legs":"#00FF00","paws":"#00FF00","points":"#00FF00","pointsMid":"#00FF00","earOuter":"#FAF7F1","tail":"#FAF7F1"},
     "partTextures":{"leftArm":"\(magentaArm)"}}
    """.utf8))

    for (label, spec) in [("standard", stdSkin), ("colorpoint", cpSkin)] {
        for flip in [false, true] {
            RenderSettings.shared.overrideSkin = spec
            RenderSettings.shared.flipHorizontal = flip
            let p = CatPhysics()
            p.leftPaw.x.value = 78; p.leftPaw.y.value = 252; p.leftPawOnMouse = true
            let ctx = CGContext(data: nil, width: 720, height: 640, bitsPerComponent: 8, bytesPerRow: 720 * 4,
                                space: CGColorSpaceCreateDeviceRGB(),
                                bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
            ctx.translateBy(x: 0, y: 640); ctx.scaleBy(x: 2, y: -2)
            CurrentRenderer.draw(in: ctx, physics: p, showPermissionPill: false)
            let buf = pixels(ctx)

            let pawCenterX = flip ? (360 - 78) : 78
            // 1. Inside the paw/wrist overlap (radius ~5 around paw center), magenta texture must cover green base with zero winding-rule hole
            var greenHolePx = 0
            var magentaPawPx = 0
            for y in ((252 - 5) * 2)..<((252 + 5) * 2) {
                for x in ((pawCenterX - 5) * 2)..<((pawCenterX + 5) * 2) {
                    let i = (y * 720 + x) * 4
                    let r = Int(buf[i]), g = Int(buf[i + 1]), b = Int(buf[i + 2]), a = Int(buf[i + 3])
                    if a > 200 && g > 180 && r < 80 && b < 80 { greenHolePx += 1 }
                    if a > 200 && r > 180 && b > 180 && g < 80 { magentaPawPx += 1 }
                }
            }
            precondition(greenHolePx == 0 && magentaPawPx > 60,
                         "Issue #182/#125 regression (\(label), flip=\(flip)): wrist/paw hole detected (green=\(greenHolePx), magenta=\(magentaPawPx))")

            // 2. Past the mouse paw tip (y in 262..<278, x around paw tip bleed), zero magenta texture may leak outside pawRect
            let bleedX0 = flip ? (360 - 92) : 52
            let bleedX1 = flip ? (360 - 52) : 92
            var leakedMagentaPx = 0
            for y in (262 * 2)..<(278 * 2) {
                for x in (bleedX0 * 2)..<(bleedX1 * 2) {
                    let i = (y * 720 + x) * 4
                    let r = Int(buf[i]), g = Int(buf[i + 1]), b = Int(buf[i + 2]), a = Int(buf[i + 3])
                    if a > 40 && r > 140 && b > 140 && g < 80 { leakedMagentaPx += 1 }
                }
            }
            precondition(leakedMagentaPx == 0,
                         "Issue #182 regression (\(label), flip=\(flip)): arm partTexture leaked \(leakedMagentaPx) px beyond paw tip")
            if !flip && label == "standard" { save(ctx, "issue-182-mouse-paw-clip.png") }
        }
    }
    RenderSettings.shared.flipHorizontal = false
    RenderSettings.shared.overrideSkin = nil

    // 3. Guard against reintroducing nested transparency-layer .destinationIn (breaks under macOS kCGContextTypeDisplayList)
    let rendererSrc = try! String(contentsOf: repoRoot.appendingPathComponent("Sources/CatRenderer.swift"), encoding: .utf8)
    precondition(!rendererSrc.contains("setBlendMode(.destinationIn)"),
                 "Sources/CatRenderer.swift must not use setBlendMode(.destinationIn) (leaks outside tight DisplayList bounds on macOS NSView)")
    print("PASS: Issue #182 mouse-paw partTexture clips cleanly without leak or wrist hole (standard & colorpoint, normal & flipped)")
}

// Regression test: Issue #89 — gaze tracking direction stays 100% invariant when OBS Transparent + Hide Desktop
// is toggled on/off (mouse stationary), tracks all 4 quadrants accurately on macOS Y-up screen coordinates,
// and suppresses hover/petting on the hidden desktop slot.
do {
    let savedObsMode = CatSettings.shared.obsCaptureMode
    let savedObsHide = CatSettings.shared.obsHideDesktop
    let savedFlip = CatSettings.shared.flipHorizontal
    let savedRot = CatSettings.shared.rotationDeg
    defer {
        CatSettings.shared.obsCaptureMode = savedObsMode
        CatSettings.shared.obsHideDesktop = savedObsHide
        CatSettings.shared.flipHorizontal = savedFlip
        CatSettings.shared.rotationDeg = savedRot
    }
    CatSettings.shared.flipHorizontal = false
    CatSettings.shared.rotationDeg = 0

    let frame = CGRect(x: 400, y: 200, width: 360, height: 320) // headScreen ≈ (580, 396) in Y-up AppKit coords
    func settleGaze(cursor: CGPoint, obsMode: Int, hideDesktop: Bool) -> CGPoint {
        CatSettings.shared.obsCaptureMode = obsMode
        CatSettings.shared.obsHideDesktop = hideDesktop
        let ph = CatPhysics()
        for i in 1...60 {
            let input = ScriptedFrameInput(
                now: 10.0 + Double(i) / 60.0,
                activeKeys: [], orderedKeys: [],
                mouseScreenPos: cursor, mouseVelocity: .zero,
                leftMouseDown: false, rightMouseDown: false,
                lastMouseMoveTime: 10.0, lastMouseClickTime: 0, lastKeyActivityTime: 0
            )
            ph.step(dt: 1.0 / 60.0, windowFrameInScreen: frame, scripted: input)
        }
        return ph.eyeGaze.point
    }

    // Cursor upper-right of cat (macOS Y-up: larger Y = higher on screen -> negative eyeGaze.y)
    let cursorUR = CGPoint(x: 920, y: 680)
    let visibleGaze = settleGaze(cursor: cursorUR, obsMode: 1, hideDesktop: false)
    let hiddenGaze = settleGaze(cursor: cursorUR, obsMode: 1, hideDesktop: true)
    precondition(visibleGaze.x > 0.45 && visibleGaze.y < -0.45,
                 "Upper-right cursor must look up-right, got \(visibleGaze)")
    precondition(abs(visibleGaze.x - hiddenGaze.x) < 1e-4 && abs(visibleGaze.y - hiddenGaze.y) < 1e-4,
                 "Issue #89 regression: Hide Desktop changed gaze from \(visibleGaze) to \(hiddenGaze)")

    // Lower-left cursor must look down-left
    let cursorLL = CGPoint(x: 200, y: 120)
    let gazeLL = settleGaze(cursor: cursorLL, obsMode: 1, hideDesktop: true)
    precondition(gazeLL.x < -0.45 && gazeLL.y > 0.45,
                 "Lower-left cursor must look down-left, got \(gazeLL)")

    // Guard: macOS OverlayWindow suppresses hover/petting when obsHideDesktop is active
    let overlaySrc = try! String(contentsOf: repoRoot.appendingPathComponent("Sources/OverlayWindow.swift"), encoding: .utf8)
    precondition(overlaySrc.contains("if forceClickThroughForModal || obsHidden"),
                 "OverlayWindow.updateHoverAndClickThrough must suppress hover/petting when OBS Hide Desktop is active")
    print("PASS: Issue #89 OBS Hide Desktop preserves exact gaze direction and suppresses hidden hover/petting")
}
