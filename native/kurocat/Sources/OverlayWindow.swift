import Foundation
import AppKit

extension CatRenderer {
    static func drawDropHoverOverlay(ctx: CGContext, state: DropHoverState, phase: CGFloat = 0) {
        guard state.active else { return }
        drawDropHoverOverlay(
            ctx: ctx,
            active: state.active,
            kindTag: state.assetKind.rawValue,
            fileCount: state.fileCount,
            hasSupportedAsset: state.hasSupportedAsset,
            phase: phase
        )
    }
}

private struct RenderedPose {
    struct ForegroundAppearance: Equatable {
        let coat: CatCoatTheme
        let skinId: String
        let eyes: EyeColorTheme
        let tabletKeyboard: KeyboardTheme?
        let size: CGSize
        let flipped: Bool
        let rotationDeg: CGFloat
        let whiteOutline: Bool
        let outlineColor: String
        let overrideSkinIris: Bool
        let tabletActive: Bool
    }

    struct Appearance: Equatable {
        let foreground: ForegroundAppearance
        let keyboard: KeyboardTheme
        let keyboardSkinId: String
        let showsLegends: Bool
        let levelKeyboard: Bool
        let marqueeMode: Int
        let captureMode: Int
        let showEditControls: Bool
        let language: String
    }

    let appearance: Appearance
    let marqueeBucket: Int
    let hasEffects: Bool
    let head: CGPoint
    let tail: CGPoint
    let tailBend: CGPoint
    let leftPaw: CGPoint
    let rightPaw: CGPoint
    let eyeClosure: CGFloat
    let headTurn: CGPoint
    let headTilt: CGFloat
    let eyeGaze: CGPoint
    let mouseOffset: CGPoint
    let mousePressLeft: CGFloat
    let mousePressRight: CGFloat
    let mousePressMiddle: CGFloat
    let trackpadActive: Bool
    let pawOnMouse: Bool
    let hindFoot: CGPoint
    let hindFootActive: CGFloat
    let yawnAmount: CGFloat
    let earFold: CGFloat
    let earTwitch: CGFloat
    let pupilScale: CGFloat
    let bodyTilt: CGFloat
    let bodySquash: CGFloat
    let lieIntensity: CGFloat
    let anger: CGFloat
    let dizzy: CGFloat
    let petIntensity: CGFloat
    let douniLoaf: CGFloat
    let douniMouse: CGFloat
    let douniLeftRaise: CGFloat
    let douniRightRaise: CGFloat
    let douniLeftTarget: CGPoint
    let douniRightTarget: CGPoint
    let douniBreath: CGFloat
    let douniAccentBucket: Int
    let hunt: CGFloat
    let tabletNib: CGPoint
    let tabletPress: CGFloat
    let pluginOpacity: CGFloat
    let pluginCoverProgress: CGFloat
    let pluginPrivacyStyle: Int
    let pluginMood: Int
    let skinSwapMs: Int
    let toastActive: Bool
    let toastProgress: CGFloat
    let showPermissionPill: Bool
    let permissionPillText: String
    let dropHoverState: DropHoverState

    init(physics: CatPhysics, settings: CatSettings, skin: SkinSpec, size: CGSize,
         showPermissionPill: Bool, permissionPillText: String,
         toastActive: Bool = false, toastProgress: CGFloat = 0,
         dropHoverState: DropHoverState = DropHoverState()) {
        let coat = settings.coatTheme
        let tabletActive = physics.isTabletActive
        let kbTheme = settings.keyboardTheme
        let fgAppearance = ForegroundAppearance(
            coat: coat,
            skinId: skin.id,
            eyes: settings.eyeTheme,
            tabletKeyboard: tabletActive ? kbTheme : nil,
            size: size,
            flipped: settings.flipHorizontal,
            rotationDeg: settings.rotationDeg,
            whiteOutline: settings.whiteOutline,
            outlineColor: settings.outlineColor,
            overrideSkinIris: settings.overrideSkinIris,
            tabletActive: tabletActive
        )
        appearance = Appearance(
            foreground: fgAppearance,
            keyboard: kbTheme,
            keyboardSkinId: settings.activeKeyboardSkin.id,
            showsLegends: settings.showKeyLegends,
            levelKeyboard: settings.levelKeyboard,
            marqueeMode: settings.marqueeMode.rawValue,
            captureMode: settings.obsCaptureMode,
            showEditControls: settings.isEditMode,
            language: settings.language
        )

        let scruff = physics.scruffDrag.value
        let loaf = physics.douniLoafBlend.value
        let asleep = physics.sleepiness >= 0.95
        let usesDouniDesk = (skin.renderStyle == .douni || skin.renderStyle == .beagle)
        let keyboardVisible = usesDouniDesk ? (loaf < 0.99 && scruff < 0.99) : (scruff * 2.6 < 0.99)
        marqueeBucket = (settings.showsKeyboardMarquee && keyboardVisible && !physics.holdsGamepad)
            ? CatRenderer.marqueeBucket(phase: physics.marqueePhase, asleep: asleep)
            : -1

        let pet = max(physics.petHeadIntensity, physics.petBodyIntensity)
        hasEffects = !physics.sparkles.isEmpty
            || !physics.floatingKeycaps.isEmpty || !physics.keyGlow.isEmpty
            || !physics.tabletTrail.isEmpty || physics.kbSparkTimer > 0.005
            || physics.angerIntensity.value > 0.02 || physics.dizzyIntensity.value > 0.02
            || physics.scruffDizzyIntensity.value > 0.02
            || physics.huntIntensity.value > 0.02
            || scruff > 0.02 || physics.isChangingLie
            || abs(physics.scruffSwing.value) > 0.01 || abs(physics.scruffSwingY.value) > 0.01
            || abs(physics.scruffTailSwing.value) > 0.01
            || (loaf > 0.005 && loaf < 0.995)
            || abs(physics.douniLoafBlend.velocity) > 0.02
            || abs(physics.douniLeftRaise.velocity) > 0.05 || abs(physics.douniRightRaise.velocity) > 0.05
            || abs(physics.douniMouseBlend.velocity) > 0.05
            || abs(physics.kbImpactY.value) > 0.01 || abs(physics.kbImpactTilt.value) > 0.01
            || pet > 0.02
            || physics.isSkinSwapping
            || toastActive

        head = CatRenderer.headPosition(physics, skin: skin)
        let tailCurve = CatRenderer.tailCurve(physics)
        tail = tailCurve.tip
        tailBend = tailCurve.control2
        leftPaw = physics.leftPaw.point
        rightPaw = physics.rightPaw.point
        eyeClosure = physics.effectiveEyeClosure
        headTurn = CGPoint(x: physics.headYaw.value, y: physics.headPitch.value)
        headTilt = physics.headTilt.value
        eyeGaze = physics.eyeGaze.point
        mouseOffset = physics.mouseOffset.point
        mousePressLeft = physics.mousePressLeft.value
        mousePressRight = physics.mousePressRight.value
        mousePressMiddle = physics.mousePressMiddle.value
        trackpadActive = physics.isTrackpadActive
        pawOnMouse = physics.leftPawOnMouse
        hindFoot = physics.hindFoot.point
        hindFootActive = physics.hindFootActive.value
        yawnAmount = physics.yawnAmount
        earFold = physics.earFold.value
        earTwitch = physics.earTwitch.value
        pupilScale = physics.pupilScale.value
        bodyTilt = physics.bodyTilt.value
        bodySquash = physics.bodySquash.value
        lieIntensity = physics.lieIntensity.value
        anger = physics.angerIntensity.value
        dizzy = max(physics.dizzyIntensity.value, physics.scruffDizzyIntensity.value)
        petIntensity = pet
        douniLoaf = loaf
        douniMouse = physics.douniMouseBlend.value
        douniLeftRaise = physics.douniLeftRaise.value
        douniRightRaise = physics.douniRightRaise.value
        douniLeftTarget = physics.douniLeftKeyTarget.point
        douniRightTarget = physics.douniRightKeyTarget.point
        if usesDouniDesk && loaf > 0.85 {
            douniBreath = sin(physics.time * (asleep ? 1.7 : 2.3))
            douniAccentBucket = (asleep || pet > 0.05) ? Int((physics.time * (asleep ? 15.0 : 24.0)).rounded()) : 0
        } else {
            douniBreath = 0
            douniAccentBucket = 0
        }
        hunt = physics.huntIntensity.value
        tabletNib = physics.tabletNib.point
        tabletPress = physics.tabletPenPress.value
        pluginOpacity = physics.pluginOpacity
        pluginCoverProgress = physics.pluginFrontPawCoverProgress
        pluginPrivacyStyle = physics.pluginPrivacyStyle
        pluginMood = physics.pluginMood
        skinSwapMs = physics.skinSwap.map { Int(($0.elapsed * 1000).rounded()) } ?? -1
        self.toastActive = toastActive
        self.toastProgress = toastProgress
        self.showPermissionPill = showPermissionPill
        self.permissionPillText = showPermissionPill ? permissionPillText : ""
        self.dropHoverState = dropHoverState
    }

    func foregroundDiffers(from previous: RenderedPose) -> Bool {
        if appearance.foreground != previous.appearance.foreground || hasEffects || previous.hasEffects
            || pawOnMouse != previous.pawOnMouse || douniAccentBucket != previous.douniAccentBucket
            || pluginPrivacyStyle != previous.pluginPrivacyStyle || pluginMood != previous.pluginMood
            || skinSwapMs != previous.skinSwapMs
            || abs(pluginOpacity - previous.pluginOpacity) > 0.004
            || abs(pluginCoverProgress - previous.pluginCoverProgress) > 0.004 {
            return true
        }
        func distance(_ a: CGPoint, _ b: CGPoint) -> CGFloat { hypot(a.x - b.x, a.y - b.y) }
        // Estimate how far visible features moved in canvas coordinates, then convert to screen points.
        let movement = max(distance(head, previous.head),
                           distance(tail, previous.tail),
                           distance(tailBend, previous.tailBend),
                           distance(leftPaw, previous.leftPaw),
                           distance(rightPaw, previous.rightPaw),
                           abs(eyeClosure - previous.eyeClosure) * 40,
                           distance(headTurn, previous.headTurn) * 24,
                           abs(headTilt - previous.headTilt) * 52,
                           distance(eyeGaze, previous.eyeGaze) * 10,
                           distance(mouseOffset, previous.mouseOffset),
                           distance(hindFoot, previous.hindFoot) * max(hindFootActive, previous.hindFootActive),
                           abs(hindFootActive - previous.hindFootActive) * 30,
                           abs(yawnAmount - previous.yawnAmount) * 25,
                           abs(earFold - previous.earFold) * 25,
                           abs(earTwitch - previous.earTwitch) * 18,
                           abs(pupilScale - previous.pupilScale) * 20,
                           abs(bodyTilt - previous.bodyTilt) * 45,
                           abs(bodySquash - previous.bodySquash) * 40,
                           abs(lieIntensity - previous.lieIntensity) * 60,
                           abs(anger - previous.anger) * 20,
                           abs(dizzy - previous.dizzy) * 25,
                           abs(petIntensity - previous.petIntensity) * 15,
                           abs(douniLoaf - previous.douniLoaf) * 90,
                           abs(douniMouse - previous.douniMouse) * 50,
                           abs(douniLeftRaise - previous.douniLeftRaise) * 55,
                           abs(douniRightRaise - previous.douniRightRaise) * 55,
                           distance(douniLeftTarget, previous.douniLeftTarget) * 0.4,
                           distance(douniRightTarget, previous.douniRightTarget) * 0.4,
                           abs(douniBreath - previous.douniBreath) * 15,
                           abs(hunt - previous.hunt) * 40,
                           distance(tabletNib, previous.tabletNib),
                           abs(tabletPress - previous.tabletPress) * 20)
        let scale = max(appearance.foreground.size.width / CatPhysics.canvasSize.width,
                        appearance.foreground.size.height / CatPhysics.canvasSize.height)
        return movement * scale >= 0.65
    }

    func visiblyDiffers(from previous: RenderedPose) -> Bool {
        if marqueeBucket != previous.marqueeBucket
            || appearance != previous.appearance
            || toastActive != previous.toastActive
            || abs(toastProgress - previous.toastProgress) > 0.004
            || showPermissionPill != previous.showPermissionPill
            || permissionPillText != previous.permissionPillText
            || trackpadActive != previous.trackpadActive
            || dropHoverState != previous.dropHoverState {
            return true
        }
        let scale = max(appearance.foreground.size.width / CatPhysics.canvasSize.width,
                        appearance.foreground.size.height / CatPhysics.canvasSize.height)
        let pressMovement = max(abs(mousePressLeft - previous.mousePressLeft),
                                abs(mousePressRight - previous.mousePressRight),
                                abs(mousePressMiddle - previous.mousePressMiddle)) * 20
        if pressMovement * scale >= 0.65 {
            return true
        }
        return foregroundDiffers(from: previous)
    }
}

final class CatCanvasView: NSView {
    private static let fgColorSpace = CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB()
    private enum ActiveCursor { case arrow, openHand, pointingHand, crosshair, closedHand }

    let physics = CatPhysics()
    var onRequestPermission: (() -> Void)?
    var onRightClickMenu: ((NSEvent) -> Void)?
    var onUserInteraction: (() -> Void)?
    /// A `.kurocat` / `.kurokb` / `.kuroplugin` dropped onto the cat is imported right away.
    var onDropSkinFiles: (([URL]) -> Void)?
    /// Decoupled drag-hover state exposed for the visual layer (only mutated during active OS drags).
    private(set) var dropHoverState = DropHoverState()
    var onDropHoverStateChanged: ((DropHoverState) -> Void)?
    var onPluginHover: ((Bool, String) -> Void)?
    var onLayoutDidChange: (() -> Void)?
    var hitTestInteractivePlugin: ((NSPoint) -> Bool)?

    private var lastHoverCanvasPt: CGPoint?
    private var isDragging = false
    private var pendingDoubleClickToggle = false
    private var doubleClickDownScreenPt: CGPoint = .zero
    private var isRotating = false
    private var rotateStartMouseAngle: CGFloat = 0
    private var rotateStartDeg: CGFloat = 0
    private var rotateDragged = false
    private var activeResizeCorner: Int = -1 // -1 = none, 0=TL, 1=TR, 2=BL, 3=BR
    private var resizeAnchorScreenPt: CGPoint = .zero
    private var resizeStartFrame: CGRect = .zero
    private var dragStartScreenPt: CGPoint = .zero
    private var dragStartWindowOrigin: CGPoint = .zero
    private var activeCursor: ActiveCursor = .arrow
    private var lastHoverWasInside = false
    private var lastDrawnPose: RenderedPose?
    private var cachedForegroundImage: CGImage?
    private var cachedForegroundPose: RenderedPose?
    private var cachedForegroundBackingScale: CGFloat = 0

    // MARK: - Toast (drawn directly on the canvas, above the cat's head)
    private var toastText: String? = nil
    private var toastProgress: CGFloat = 0
    private var toastPhase: Double = 0
    private let toastFadeIn: Double = 0.4
    private let toastHold: Double = 4.2
    private let toastFadeOut: Double = 0.4
    var toastActive: Bool { toastText != nil }
    var forceClickThroughForModal = false

    var isDraggingOrResizing: Bool { isDragging || isRotating || activeResizeCorner >= 0 }

    override var isFlipped: Bool { true }
    override var isOpaque: Bool { false }
    override var acceptsFirstResponder: Bool { false }

    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        wantsLayer = true
        layerContentsRedrawPolicy = .onSetNeedsDisplay
    }

    required init?(coder: NSCoder) {
        super.init(coder: coder)
        wantsLayer = true
        layerContentsRedrawPolicy = .onSetNeedsDisplay
    }

    override func layout() {
        super.layout()
        onLayoutDidChange?()
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.clear(bounds)

        let scaleX = bounds.width / CatPhysics.canvasSize.width
        let scaleY = bounds.height / CatPhysics.canvasSize.height
        ctx.saveGState()
        let usePluginAlpha = physics.pluginOpacity < 0.995
        if usePluginAlpha {
            ctx.setAlpha(max(0.12, min(1.0, physics.pluginOpacity)))
            ctx.beginTransparencyLayer(auxiliaryInfo: nil)
        }
        ctx.scaleBy(x: scaleX, y: scaleY)

        let settings = CatSettings.shared
        let skin = settings.activeSkin
        let status = InputEngine.shared.status
        let showPill = status.needsAttention
        let pillText = status.permissionPillText
        let currentPose = RenderedPose(physics: physics, settings: settings, skin: skin, size: bounds.size,
                                       showPermissionPill: showPill, permissionPillText: pillText,
                                       toastActive: toastActive, toastProgress: toastProgress,
                                       dropHoverState: dropHoverState)

        if physics.sleepiness >= 0.95,
           CatRenderer.canSplitLayers(physics: physics, skin: skin),
           settings.showsKeyboardMarquee,
           !currentPose.hasEffects {
            let backingScale = window?.backingScaleFactor ?? NSScreen.main?.backingScaleFactor ?? 2.0
            let needRebuild: Bool = {
                guard cachedForegroundImage != nil,
                      let fgPose = cachedForegroundPose,
                      cachedForegroundBackingScale == backingScale else { return true }
                return currentPose.foregroundDiffers(from: fgPose)
            }()
            if needRebuild {
                cachedForegroundImage = renderForegroundBitmap(backingScale: backingScale)
                cachedForegroundPose = currentPose
                cachedForegroundBackingScale = backingScale
            }
            if let fgImage = cachedForegroundImage {
                CatRenderer.drawBackdrop(in: ctx, physics: physics)
                ctx.saveGState()
                ctx.translateBy(x: 0, y: CatPhysics.canvasSize.height)
                ctx.scaleBy(x: 1, y: -1)
                ctx.draw(fgImage, in: CGRect(origin: .zero, size: CatPhysics.canvasSize))
                ctx.restoreGState()
                CatRenderer.drawOverlays(in: ctx, showPermissionPill: showPill, permissionPillText: pillText)
                if dropHoverState.active {
                    CatRenderer.drawDropHoverOverlay(ctx: ctx, state: dropHoverState)
                }
                if toastActive, let text = toastText {
                    drawToastPill(in: ctx, text: text, alpha: toastProgress)
                }
                lastDrawnPose = currentPose
                if usePluginAlpha { ctx.endTransparencyLayer() }
                ctx.restoreGState()
                return
            }
        }

        cachedForegroundImage = nil
        cachedForegroundPose = nil
        CatRenderer.draw(in: ctx, physics: physics, showPermissionPill: showPill,
                         permissionPillText: pillText)
        if dropHoverState.active {
            CatRenderer.drawDropHoverOverlay(ctx: ctx, state: dropHoverState)
        }
        if toastActive, let text = toastText {
            drawToastPill(in: ctx, text: text, alpha: toastProgress)
        }
        lastDrawnPose = currentPose
        if usePluginAlpha { ctx.endTransparencyLayer() }
        ctx.restoreGState()
    }

    private func renderForegroundBitmap(backingScale: CGFloat) -> CGImage? {
        let scale = bounds.width / CatPhysics.canvasSize.width
        let pxW = max(1, Int((CatPhysics.canvasSize.width * scale * backingScale).rounded()))
        let pxH = max(1, Int((CatPhysics.canvasSize.height * scale * backingScale).rounded()))
        guard let offCtx = CGContext(data: nil, width: pxW, height: pxH,
                                     bitsPerComponent: 8, bytesPerRow: 0,
                                     space: Self.fgColorSpace,
                                     bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        offCtx.translateBy(x: 0, y: CGFloat(pxH))
        offCtx.scaleBy(x: CGFloat(pxW) / CatPhysics.canvasSize.width,
                       y: -CGFloat(pxH) / CatPhysics.canvasSize.height)
        CatRenderer.drawForeground(in: offCtx, physics: physics)
        return offCtx.makeImage()
    }

    func poseNeedsDisplay() -> Bool {
        guard let previous = lastDrawnPose else { return true }
        let settings = CatSettings.shared
        let status = InputEngine.shared.status
        let current = RenderedPose(physics: physics, settings: settings, skin: settings.activeSkin, size: bounds.size,
                                   showPermissionPill: status.needsAttention,
                                   permissionPillText: status.permissionPillText,
                                   toastActive: toastActive, toastProgress: toastProgress,
                                   dropHoverState: dropHoverState)
        return current.visiblyDiffers(from: previous)
    }

    func canvasPoint(fromScreenPoint screenPt: CGPoint) -> CGPoint? {
        guard let win = window else { return nil }
        let frame = win.frame
        guard frame.contains(screenPt) else { return nil }
        let localX = (screenPt.x - frame.minX) / frame.width * CatPhysics.canvasSize.width
        // Convert bottom-up screen Y to flipped top-down canvas Y
        let localY = (frame.maxY - screenPt.y) / frame.height * CatPhysics.canvasSize.height
        return CGPoint(x: localX, y: localY)
    }

    func dismissEditBox() {
        guard CatSettings.shared.isEditMode, !isDraggingOrResizing else { return }
        CatSettings.shared.isEditMode = false
        needsDisplay = true
        updateHoverAndClickThrough()
    }

    /// Updates smart click-through, cursor shape, and head petting strokes.
    func updateHoverAndClickThrough() {
        guard let win = window else { return }
        let obsHidden = (CatSettings.shared.obsCaptureMode > 0 && CatSettings.shared.obsHideDesktop)
        if forceClickThroughForModal || obsHidden {
            if lastHoverWasInside || lastHoverCanvasPt != nil {
                lastHoverWasInside = false
                lastHoverCanvasPt = nil
                physics.updateTailHover(canvasPoint: nil)
                onPluginHover?(false, "none")
            }
            if !win.ignoresMouseEvents {
                win.ignoresMouseEvents = true
            }
            setCursorIfNeeded(.arrow)
            return
        }
        if isDraggingOrResizing {
            if lastHoverWasInside || lastHoverCanvasPt != nil {
                lastHoverWasInside = false
                lastHoverCanvasPt = nil
                physics.updateTailHover(canvasPoint: nil)
                onPluginHover?(false, "none")
            }
            if win.ignoresMouseEvents {
                win.ignoresMouseEvents = false
            }
            return
        }

        let screenPt = NSEvent.mouseLocation
        guard let pt = canvasPoint(fromScreenPoint: screenPt) else {
            if lastHoverWasInside || lastHoverCanvasPt != nil {
                lastHoverWasInside = false
                lastHoverCanvasPt = nil
                physics.updateTailHover(canvasPoint: nil)
                onPluginHover?(false, "none")
            }
            if !win.ignoresMouseEvents {
                win.ignoresMouseEvents = true
            }
            setCursorIfNeeded(.arrow)
            return
        }
        lastHoverWasInside = true

        if CatSettings.shared.isEditMode {
            if lastHoverCanvasPt != nil {
                lastHoverCanvasPt = nil
                physics.updateTailHover(canvasPoint: nil)
            }
            onPluginHover?(false, "none")
            let editHit = CatRenderer.hitTestEditOverlay(point: pt)
            let shouldIgnore = (editHit < 0)
            if win.ignoresMouseEvents != shouldIgnore {
                win.ignoresMouseEvents = shouldIgnore
            }
            if editHit == 20 {
                setCursorIfNeeded(.pointingHand)
            } else if editHit >= 0 && editHit <= 3 {
                setCursorIfNeeded(.crosshair)
            } else if editHit == 12 {
                setCursorIfNeeded(.openHand)
            } else {
                setCursorIfNeeded(.arrow)
            }
            return
        }

        let catPt = CatRenderer.canvasPointToCatSpace(pt, flipped: CatSettings.shared.flipHorizontal, rotationDeg: CatSettings.shared.rotationDeg)
        let showPill = InputEngine.shared.status.needsAttention
        let zone = CatRenderer.hitTest(point: catPt, physics: physics, showPermissionPill: showPill)
        physics.updateTailHover(canvasPoint: catPt)
        if onPluginHover != nil {
            let zoneStr = CatRenderer.hitTestPluginHoverZone(point: catPt, physics: physics)
            onPluginHover?(true, zoneStr)
        }

        // Check whether the cursor sits over an interactive plugin overlay (e.g. Pomodoro timer; excludes toastLabel)
        let localInView = convert(win.convertPoint(fromScreen: screenPt), from: nil)
        let overInteractivePlugin = hitTestInteractivePlugin?(localInView) ?? false

        // Petting triggers strictly on the cat's head (never on keyboard or torso)!
        if zone == .head {
            let skipPetForHunt = ((CatSettings.shared.activeSkin.renderStyle == .douni || CatSettings.shared.activeSkin.renderStyle == .beagle) && physics.huntIntensity.value > 0.20)
            if !skipPetForHunt, let prev = lastHoverCanvasPt {
                let delta = hypot(catPt.x - prev.x, catPt.y - prev.y)
                if delta > 1.2 && delta < 80 {
                    physics.registerPetStroke(canvasPoint: catPt, delta: delta, isHead: true)
                    onUserInteraction?()
                }
            }
            lastHoverCanvasPt = catPt
        } else {
            lastHoverCanvasPt = nil
        }

        // Smart Click-Through logic (hold Option ⌥ to temporarily unlock Full Click-Through!)
        let optionHeld = NSEvent.modifierFlags.contains(.option)
        if CatSettings.shared.fullClickThrough && !optionHeld {
            // Keep permission pill clickable only if permission isn't granted yet
            let shouldIgnore = (zone != .permissionPill) && !overInteractivePlugin
            if win.ignoresMouseEvents != shouldIgnore {
                win.ignoresMouseEvents = shouldIgnore
            }
            setCursorIfNeeded(overInteractivePlugin ? .pointingHand : .arrow)
        } else {
            let shouldIgnore = (zone == .none) && !overInteractivePlugin
            if win.ignoresMouseEvents != shouldIgnore {
                win.ignoresMouseEvents = shouldIgnore
            }
            if overInteractivePlugin {
                setCursorIfNeeded(.pointingHand)
            } else if zone == .head || zone == .body {
                setCursorIfNeeded(.openHand)
            } else if zone == .permissionPill {
                setCursorIfNeeded(.pointingHand)
            } else {
                setCursorIfNeeded(.arrow)
            }
        }
    }

    private func setCursorIfNeeded(_ target: ActiveCursor) {
        guard activeCursor != target else { return }
        activeCursor = target
        switch target {
        case .arrow: NSCursor.arrow.set()
        case .openHand: NSCursor.openHand.set()
        case .pointingHand: NSCursor.pointingHand.set()
        case .crosshair: NSCursor.crosshair.set()
        case .closedHand: NSCursor.closedHand.set()
        }
    }

    override func mouseDown(with event: NSEvent) {
        onUserInteraction?()
        pendingDoubleClickToggle = false
        guard let win = window else { return }
        let screenPt = NSEvent.mouseLocation
        let showPill = InputEngine.shared.status.needsAttention

        if let pt = canvasPoint(fromScreenPoint: screenPt) {
            if CatSettings.shared.isEditMode {
                let hit = CatRenderer.hitTestEditOverlay(point: pt)
                if hit == 20 {
                    if event.clickCount == 2 {
                        CatSettings.shared.rotationDeg = 0
                        UserDefaults.standard.synchronize()
                        needsDisplay = true
                        return
                    }
                    isRotating = true
                    rotateDragged = false
                    rotateStartDeg = CatSettings.shared.rotationDeg
                    let center = CGPoint(x: win.frame.midX, y: win.frame.midY)
                    rotateStartMouseAngle = atan2(-(screenPt.y - center.y), screenPt.x - center.x)
                    setCursorIfNeeded(.closedHand)
                    return
                }
                if hit >= 0 && hit <= 3 {
                    activeResizeCorner = hit
                    resizeStartFrame = win.frame
                    // Anchor the opposite corner in screen space (AppKit Y is bottom-up)
                    let f = win.frame
                    switch hit {
                    case 0: resizeAnchorScreenPt = CGPoint(x: f.maxX, y: f.minY) // dragging TL -> anchor BR
                    case 1: resizeAnchorScreenPt = CGPoint(x: f.minX, y: f.minY) // dragging TR -> anchor BL
                    case 2: resizeAnchorScreenPt = CGPoint(x: f.maxX, y: f.maxY) // dragging BL -> anchor TR
                    default: resizeAnchorScreenPt = CGPoint(x: f.minX, y: f.maxY) // dragging BR -> anchor TL
                    }
                    return
                }
                if hit < 0 {
                    dismissEditBox()
                    return
                }
            }

            let catPt = CatRenderer.canvasPointToCatSpace(pt, flipped: CatSettings.shared.flipHorizontal, rotationDeg: CatSettings.shared.rotationDeg)
            let zone = CatRenderer.hitTest(point: catPt, physics: physics, showPermissionPill: showPill)
            if zone == .permissionPill {
                onRequestPermission?()
                return
            }

            // Double-clicking toggles the clean resize & direction edit box; if the user keeps
            // holding and drags past 4pt on the second click, seamlessly start scruff-drag instead.
            if event.clickCount == 2 && (zone == .head || zone == .body || CatSettings.shared.isEditMode) {
                pendingDoubleClickToggle = true
                doubleClickDownScreenPt = screenPt
                dragStartScreenPt = screenPt
                dragStartWindowOrigin = win.frame.origin
                return
            }
        }

        isDragging = true
        dragStartScreenPt = screenPt
        dragStartWindowOrigin = win.frame.origin
        physics.setDragging(true, dragDx: 0)
        setCursorIfNeeded(.closedHand)
    }

    override func mouseDragged(with event: NSEvent) {
        onUserInteraction?()
        guard let win = window else { return }
        let currentScreenPt = NSEvent.mouseLocation
        if pendingDoubleClickToggle {
            if hypot(currentScreenPt.x - doubleClickDownScreenPt.x, currentScreenPt.y - doubleClickDownScreenPt.y) >= 4.0 {
                pendingDoubleClickToggle = false
                isDragging = true
                physics.setDragging(true, dragDx: 0)
                setCursorIfNeeded(.closedHand)
            } else {
                return
            }
        }
        if isRotating {
            let center = CGPoint(x: win.frame.midX, y: win.frame.midY)
            let curAngle = atan2(-(currentScreenPt.y - center.y), currentScreenPt.x - center.x)
            var deltaDeg = (curAngle - rotateStartMouseAngle) * 180.0 / .pi
            while deltaDeg > 180 { deltaDeg -= 360 }
            while deltaDeg < -180 { deltaDeg += 360 }
            if abs(deltaDeg) > 2.0 { rotateDragged = true }
            var deg = rotateStartDeg + deltaDeg
            while deg > 180 { deg -= 360 }
            while deg < -180 { deg += 360 }
            // Soft magnetic snap near cardinal angles (0°, ±90°, ±180°)
            for snap in [-180.0, -90.0, 0.0, 90.0, 180.0] as [CGFloat] {
                if abs(deg - snap) < 5.0 { deg = (snap == -180.0) ? 180.0 : snap; break }
            }
            CatSettings.shared.rotationDeg = deg
            needsDisplay = true
            return
        }
        if activeResizeCorner >= 0 {
            let dx = abs(currentScreenPt.x - resizeAnchorScreenPt.x)
            let dy = abs(currentScreenPt.y - resizeAnchorScreenPt.y)
            let sx = dx / CatPhysics.canvasSize.width
            let sy = dy / CatPhysics.canvasSize.height
            let newScale = max(0.45, min(2.50, max(sx, sy)))
            let newW = CatPhysics.canvasSize.width * newScale
            let newH = CatPhysics.canvasSize.height * newScale
            let originX = (activeResizeCorner == 0 || activeResizeCorner == 2)
                ? (resizeAnchorScreenPt.x - newW)
                : resizeAnchorScreenPt.x
            let originY = (activeResizeCorner == 2 || activeResizeCorner == 3)
                ? (resizeAnchorScreenPt.y - newH)
                : resizeAnchorScreenPt.y
            CatSettings.shared.scale = newScale
            win.setFrame(CGRect(x: originX, y: originY, width: newW, height: newH), display: true)
            needsDisplay = true
            return
        }
        guard isDragging else { return }
        let prevX = win.frame.origin.x
        let prevY = win.frame.origin.y
        let newOrigin = CGPoint(
            x: dragStartWindowOrigin.x + (currentScreenPt.x - dragStartScreenPt.x),
            y: dragStartWindowOrigin.y + (currentScreenPt.y - dragStartScreenPt.y)
        )
        let rawDx = newOrigin.x - prevX
        let rawDy = -(newOrigin.y - prevY)
        // Transform world drag velocity into cat-local orientation so trailing inertia matches world motion at any angle!
        let rad = -CatSettings.shared.rotationDeg * .pi / 180.0
        let localDx = rawDx * cos(rad) - rawDy * sin(rad)
        let localDy = rawDx * sin(rad) + rawDy * cos(rad)
        physics.setDragging(true, dragDx: CatSettings.shared.flipHorizontal ? -localDx : localDx, dragDy: localDy)
        win.setFrameOrigin(newOrigin)
    }

    override func mouseUp(with event: NSEvent) {
        onUserInteraction?()
        guard let win = window else { return }
        if pendingDoubleClickToggle {
            pendingDoubleClickToggle = false
            CatSettings.shared.isEditMode.toggle()
            needsDisplay = true
            return
        }
        if isRotating {
            isRotating = false
            if !rotateDragged {
                CatSettings.shared.flipHorizontal.toggle()
            }
            UserDefaults.standard.synchronize()
            setCursorIfNeeded(.pointingHand)
            needsDisplay = true
            return
        }
        if activeResizeCorner >= 0 {
            activeResizeCorner = -1
            UserDefaults.standard.set(Double(win.frame.origin.x), forKey: "KuroCat.PosX")
            UserDefaults.standard.set(Double(win.frame.origin.y), forKey: "KuroCat.PosY")
            UserDefaults.standard.synchronize()
            return
        }
        guard isDragging else { return }
        isDragging = false
        physics.setDragging(false)
        setCursorIfNeeded(.openHand)
        // Save position immediately so restarts always preserve exact coordinates
        UserDefaults.standard.set(Double(win.frame.origin.x), forKey: "KuroCat.PosX")
        UserDefaults.standard.set(Double(win.frame.origin.y), forKey: "KuroCat.PosY")
        UserDefaults.standard.synchronize()
    }

    override func rightMouseDown(with event: NSEvent) {
        onUserInteraction?()
        onRightClickMenu?(event)
    }

    override func scrollWheel(with event: NSEvent) {
        let optionHeld = NSEvent.modifierFlags.contains(.option)
        if CatSettings.shared.fullClickThrough && !optionHeld { return }
        if event.momentumPhase != [] { return }
        let raw = event.scrollingDeltaY
        guard abs(raw) > 0.01 else { return }
        let delta: CGFloat = event.hasPreciseScrollingDeltas
            ? max(-0.18, min(0.18, raw * 0.0045))
            : max(-0.20, min(0.20, raw * 0.06))
        guard abs(delta) > 0.0005 else { return }
        onUserInteraction?()
        let newScale = max(0.45, min(2.50, CatSettings.shared.scale * (1.0 + delta)))
        (window as? OverlayWindow)?.applyScale(newScale)
    }

    override func magnify(with event: NSEvent) {
        let optionHeld = NSEvent.modifierFlags.contains(.option)
        if CatSettings.shared.fullClickThrough && !optionHeld { return }
        onUserInteraction?()
        let factor = max(0.5, min(1.5, 1.0 + event.magnification))
        let newScale = max(0.45, min(2.50, CatSettings.shared.scale * factor))
        (window as? OverlayWindow)?.applyScale(newScale)
    }

    // MARK: Drag & drop of .kurocat skins onto the cat

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        wantsLayer = true
        layerContentsRedrawPolicy = .onSetNeedsDisplay
        registerForDraggedTypes([.fileURL])
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        cachedForegroundImage = nil
        cachedForegroundPose = nil
        needsDisplay = true
    }

    private func updateDropHoverState(_ newState: DropHoverState) {
        guard dropHoverState != newState else { return }
        dropHoverState = newState
        onDropHoverStateChanged?(newState)
        needsDisplay = true
        if newState.active { onUserInteraction?() }
    }

    private static func fileURLs(from info: NSDraggingInfo, kurocatOnly: Bool) -> [URL] {
        let objects = info.draggingPasteboard.readObjects(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true])
        let urls = (objects as? [URL]) ?? []
        if !kurocatOnly { return urls }
        return urls.filter { KuroDropRouter.sniffAssetKind(url: $0) != .unsupported }
    }

    override func draggingEntered(_ sender: NSDraggingInfo) -> NSDragOperation {
        let optionHeld = NSEvent.modifierFlags.contains(.option)
        if CatSettings.shared.fullClickThrough && !optionHeld {
            updateDropHoverState(DropHoverState())
            return []
        }
        let urls = Self.fileURLs(from: sender, kurocatOnly: false)
        let hover = KuroDropRouter.buildHoverState(urls: urls)
        updateDropHoverState(hover)
        return hover.hasSupportedAsset ? .copy : []
    }

    override func draggingUpdated(_ sender: NSDraggingInfo) -> NSDragOperation {
        let optionHeld = NSEvent.modifierFlags.contains(.option)
        if CatSettings.shared.fullClickThrough && !optionHeld {
            updateDropHoverState(DropHoverState())
            return []
        }
        return dropHoverState.hasSupportedAsset ? .copy : draggingEntered(sender)
    }

    override func draggingExited(_ sender: NSDraggingInfo?) {
        updateDropHoverState(DropHoverState())
    }

    override func draggingEnded(_ sender: NSDraggingInfo) {
        updateDropHoverState(DropHoverState())
    }

    override func performDragOperation(_ sender: NSDraggingInfo) -> Bool {
        let urls = Self.fileURLs(from: sender, kurocatOnly: false)
        updateDropHoverState(DropHoverState())
        guard !urls.isEmpty else { return false }
        // Import after the drag session ends so an error alert never blocks the drag source.
        DispatchQueue.main.async { [weak self] in self?.onDropSkinFiles?(urls) }
        return true
    }

    // MARK: - Toast API (drag-drop & install feedback pill)

    func showToast(text: String) {
        toastText = text
        toastPhase = 0
        toastProgress = 0
        onUserInteraction?()
        needsDisplay = true
    }

    /// Called every frame from the render loop. Returns true while toast is alive.
    @discardableResult
    func tickToast(dt: CGFloat) -> Bool {
        guard toastActive else { return false }
        toastPhase += Double(dt)

        if toastPhase < toastFadeIn {
            toastProgress = CGFloat(toastPhase / toastFadeIn)
        } else if toastPhase < toastFadeIn + toastHold {
            toastProgress = 1.0
        } else if toastPhase < toastFadeIn + toastHold + toastFadeOut {
            let fadeOutElapsed = toastPhase - (toastFadeIn + toastHold)
            toastProgress = CGFloat(1.0 - fadeOutElapsed / toastFadeOut)
        } else {
            toastText = nil
            toastProgress = 0
            toastPhase = 0
            return false
        }
        return true
    }

    private func drawToastPill(in ctx: CGContext, text: String, alpha: CGFloat) {
        guard alpha > 0.01 else { return }

        let canvasW = CatPhysics.canvasSize.width
        let para = NSMutableParagraphStyle()
        para.alignment = .center
        para.lineBreakMode = .byTruncatingTail
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 14, weight: .semibold),
            .foregroundColor: NSColor.white,
            .paragraphStyle: para
        ]
        let attrStr = NSAttributedString(string: text, attributes: attrs)
        let sz = attrStr.size()

        let padX: CGFloat = 14
        let padY: CGFloat = 8
        let pillW = min(canvasW - 16, sz.width + padX * 2)
        let pillH = sz.height + padY * 2

        let x = max(8, min((canvasW - pillW) * 0.5, canvasW - pillW - 8))
        let rect = CGRect(
            x: x,
            y: 10,
            width: pillW,
            height: pillH
        )
        let cornerRadius = rect.height / 2

        ctx.saveGState()
        ctx.setAlpha(max(0, min(1, alpha)))
        ctx.setShadow(offset: CGSize(width: 0, height: -2), blur: 8,
                      color: NSColor.black.withAlphaComponent(0.35).cgColor)

        let path = CGPath(roundedRect: rect, cornerWidth: cornerRadius,
                          cornerHeight: cornerRadius, transform: nil)
        ctx.setFillColor(NSColor(calibratedWhite: 0.08, alpha: 0.90).cgColor)
        ctx.addPath(path)
        ctx.fillPath()

        ctx.setShadow(offset: CGSize.zero, blur: 0)
        ctx.setStrokeColor(NSColor(calibratedWhite: 0.45, alpha: 0.55).cgColor)
        ctx.setLineWidth(1.0)
        let inner = rect.insetBy(dx: 0.5, dy: 0.5)
        let innerPath = CGPath(roundedRect: inner, cornerWidth: cornerRadius - 0.5,
                               cornerHeight: cornerRadius - 0.5, transform: nil)
        ctx.addPath(innerPath)
        ctx.strokePath()

        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: true)
        let textRect = CGRect(x: rect.minX + padX, y: rect.midY - sz.height / 2,
                              width: max(0, rect.width - padX * 2), height: sz.height)
        attrStr.draw(in: textRect)
        NSGraphicsContext.restoreGraphicsState()

        ctx.restoreGState()
    }
}

final class OverlayWindow: NSPanel {
    let catView = CatCanvasView()

    init() {
        let scale = CatSettings.shared.scale
        let size = CGSize(
            width: CatPhysics.canvasSize.width * scale,
            height: CatPhysics.canvasSize.height * scale
        )
        let origin = OverlayWindow.initialOrigin(for: size)

        super.init(
            contentRect: CGRect(origin: origin, size: size),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )

        isOpaque = false
        backgroundColor = .clear
        hasShadow = false
        isMovable = false
        hidesOnDeactivate = false
        becomesKeyOnlyIfNeeded = true
        acceptsMouseMovedEvents = true
        ignoresMouseEvents = true

        applyWindowLevelAndBehavior()
        applyOBSMode()

        catView.frame = CGRect(origin: .zero, size: size)
        catView.autoresizingMask = [.width, .height]
        contentView = catView
    }

    func applyOBSMode() {
        let mode = CatSettings.shared.obsCaptureMode
        let hideDesktop = (mode > 0 && CatSettings.shared.obsHideDesktop)
        title = "KuroCat"
        sharingType = .readOnly
        if mode == 2 {
            isOpaque = true
            backgroundColor = NSColor(calibratedRed: 0.0, green: 1.0, blue: 0.0, alpha: 1.0)
        } else {
            isOpaque = false
            backgroundColor = .clear
        }
        if hideDesktop {
            if CatSettings.shared.isEditMode {
                CatSettings.shared.isEditMode = false
            }
            // Tuck behind desktop/all apps while staying rendered so OBS Window Capture stays live!
            level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.desktopIconWindow)) - 1)
            collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle]
            ignoresMouseEvents = true
            orderBack(nil)
        } else {
            applyWindowLevelAndBehavior()
        }
        catView.needsDisplay = true
    }

    func applyWindowLevelAndBehavior() {
        if CatSettings.shared.obsCaptureMode > 0 && CatSettings.shared.obsHideDesktop {
            level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.desktopIconWindow)) - 1)
            collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle]
            ignoresMouseEvents = true
            return
        }
        if CatSettings.shared.fullScreenOverlay {
            // popUpMenuWindow (101) stays reliably above WPS/Keynote slideshows, fullscreen apps and Dock
            // while remaining below Spotlight and system Force Quit dialogs.
            level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.popUpMenuWindow)))
            collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
        } else {
            level = .floating
            collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle]
        }
    }

    func applyScale(_ newScale: CGFloat) {
        CatSettings.shared.scale = newScale
        let oldFrame = frame
        let newSize = CGSize(
            width: CatPhysics.canvasSize.width * newScale,
            height: CatPhysics.canvasSize.height * newScale
        )
        // Anchor bottom-center so scaling feels grounded
        let newOrigin = CGPoint(
            x: oldFrame.midX - newSize.width * 0.5,
            y: oldFrame.minY
        )
        setFrame(CGRect(origin: newOrigin, size: newSize), display: true)
        catView.needsDisplay = true
        UserDefaults.standard.set(Double(newOrigin.x), forKey: "KuroCat.PosX")
        UserDefaults.standard.set(Double(newOrigin.y), forKey: "KuroCat.PosY")
    }

    func resetPosition() {
        let origin = OverlayWindow.defaultOrigin(for: frame.size)
        setFrameOrigin(origin)
        catView.needsDisplay = true
        UserDefaults.standard.set(Double(origin.x), forKey: "KuroCat.PosX")
        UserDefaults.standard.set(Double(origin.y), forKey: "KuroCat.PosY")
    }

    /// Frame the physics engine treats as the cat's drawing area.
    var physicsFrameInScreen: CGRect { frame }

    private static func initialOrigin(for size: CGSize) -> CGPoint {
        let d = UserDefaults.standard
        if d.object(forKey: "KuroCat.PosX") != nil && d.object(forKey: "KuroCat.PosY") != nil {
            let x = CGFloat(d.double(forKey: "KuroCat.PosX"))
            let y = CGFloat(d.double(forKey: "KuroCat.PosY"))
            let saved = CGPoint(x: x, y: y)
            // Ensure saved origin is still on a connected display
            let rect = CGRect(origin: saved, size: size)
            if let screen = NSScreen.screens.first(where: { $0.frame.intersects(rect) }) {
                if CatSettings.shared.lastSeenChangelogVersion == "1.7.2" {
                    let vis = screen.visibleFrame
                    let clampedX = min(max(saved.x, vis.minX), max(vis.minX, vis.maxX - size.width))
                    let clampedY = min(max(saved.y, vis.minY), max(vis.minY, vis.maxY - size.height))
                    if clampedX != saved.x || clampedY != saved.y {
                        d.set(Double(clampedX), forKey: "KuroCat.PosX")
                        d.set(Double(clampedY), forKey: "KuroCat.PosY")
                    }
                    return CGPoint(x: clampedX, y: clampedY)
                }
                return saved
            }
        }
        return defaultOrigin(for: size)
    }

    private static func defaultOrigin(for size: CGSize) -> CGPoint {
        let screen = NSScreen.main?.visibleFrame ?? CGRect(x: 0, y: 0, width: 1440, height: 900)
        return CGPoint(
            x: screen.maxX - size.width - 28,
            y: screen.minY + 18
        )
    }
}

private final class FlippedView: NSView {
    override var isFlipped: Bool { true }
}

// MARK: - Unified KuroCat Settings (Minimal Pure-White / Dark Adaptive UI, Vector-Only)

private enum KuroUITheme {
    private static func adaptive(light: NSColor, dark: NSColor) -> NSColor {
        NSColor(name: nil) { appearance in
            let match = appearance.bestMatch(from: [.darkAqua, .aqua])
            return match == .darkAqua ? dark : light
        }
    }

    static let windowBg = adaptive(
        light: NSColor(srgbRed: 1.000, green: 1.000, blue: 1.000, alpha: 1), // #FFFFFF
        dark:  NSColor(srgbRed: 0.094, green: 0.094, blue: 0.102, alpha: 1)  // #18181A
    )
    static let cardBg = adaptive(
        light: NSColor(srgbRed: 1.000, green: 1.000, blue: 1.000, alpha: 1), // #FFFFFF
        dark:  NSColor(srgbRed: 0.125, green: 0.125, blue: 0.137, alpha: 1)  // #202023
    )
    static let surfaceMuted = adaptive(
        light: NSColor(srgbRed: 0.957, green: 0.957, blue: 0.965, alpha: 1), // #F4F4F6
        dark:  NSColor(srgbRed: 0.165, green: 0.165, blue: 0.180, alpha: 1)  // #2A2A2E
    )
    static let surfaceHover = adaptive(
        light: NSColor(srgbRed: 0.918, green: 0.918, blue: 0.933, alpha: 1), // #EAEAEF
        dark:  NSColor(srgbRed: 0.212, green: 0.212, blue: 0.231, alpha: 1)  // #36363B
    )
    static let border = adaptive(
        light: NSColor(srgbRed: 0.902, green: 0.902, blue: 0.922, alpha: 1), // #E6E6EB
        dark:  NSColor(srgbRed: 0.212, green: 0.212, blue: 0.235, alpha: 1)  // #36363C
    )
    static let divider = adaptive(
        light: NSColor(srgbRed: 0.941, green: 0.941, blue: 0.953, alpha: 1), // #F0F0F3
        dark:  NSColor(srgbRed: 0.176, green: 0.176, blue: 0.196, alpha: 1)  // #2D2D32
    )
    static let ink = adaptive(
        light: NSColor(srgbRed: 0.075, green: 0.075, blue: 0.086, alpha: 1), // #131316
        dark:  NSColor(srgbRed: 0.961, green: 0.961, blue: 0.969, alpha: 1)  // #F5F5F7
    )
    static let secondaryInk = adaptive(
        light: NSColor(srgbRed: 0.431, green: 0.431, blue: 0.451, alpha: 1), // #6E6E73
        dark:  NSColor(srgbRed: 0.596, green: 0.596, blue: 0.624, alpha: 1)  // #98989F
    )
    static let accent = adaptive(
        light: NSColor(srgbRed: 0.094, green: 0.094, blue: 0.106, alpha: 1), // #18181B
        dark:  NSColor(srgbRed: 0.941, green: 0.941, blue: 0.953, alpha: 1)  // #F0F0F3
    )
    static let accentForeground = adaptive(
        light: NSColor.white,
        dark:  NSColor(srgbRed: 0.075, green: 0.075, blue: 0.086, alpha: 1)
    )
    static let accentDown = adaptive(
        light: NSColor(srgbRed: 0.196, green: 0.196, blue: 0.216, alpha: 1), // #323237
        dark:  NSColor(srgbRed: 0.820, green: 0.820, blue: 0.840, alpha: 1)
    )
    static let accentSoft = adaptive(
        light: NSColor(srgbRed: 0.949, green: 0.949, blue: 0.961, alpha: 1), // #F2F2F5
        dark:  NSColor(srgbRed: 0.188, green: 0.188, blue: 0.212, alpha: 1)  // #303036
    )
    static let danger = adaptive(
        light: NSColor(srgbRed: 0.863, green: 0.149, blue: 0.149, alpha: 1), // #DC2626
        dark:  NSColor(srgbRed: 0.937, green: 0.267, blue: 0.267, alpha: 1)  // #EF4444
    )
    static let dangerSoft = adaptive(
        light: NSColor(srgbRed: 0.996, green: 0.949, blue: 0.949, alpha: 1), // #FEF2F2
        dark:  NSColor(srgbRed: 0.251, green: 0.118, blue: 0.122, alpha: 1)  // #401E1F
    )
    static let switchOff = adaptive(
        light: NSColor(srgbRed: 0.855, green: 0.855, blue: 0.878, alpha: 1), // #DADAE0
        dark:  NSColor(srgbRed: 0.267, green: 0.267, blue: 0.290, alpha: 1)  // #44444A
    )
    static let tabActiveBg = adaptive(
        light: NSColor.white,
        dark:  NSColor(srgbRed: 0.235, green: 0.235, blue: 0.259, alpha: 1)
    )
}

private final class SettingsCardView: NSView {
    var fillColor: NSColor = KuroUITheme.cardBg
    var strokeColor: NSColor = KuroUITheme.border
    var cornerRadius: CGFloat = 10

    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        let rect = bounds.insetBy(dx: 0.5, dy: 0.5)
        let path = NSBezierPath(roundedRect: rect, xRadius: cornerRadius, yRadius: cornerRadius)
        fillColor.setFill()
        path.fill()
        strokeColor.setStroke()
        path.lineWidth = 1.0
        path.stroke()
    }
}

private final class KuroBadgePillView: NSView {
    private let text: String
    private let bg: NSColor
    private let fg: NSColor
    override var isFlipped: Bool { true }

    init(frame: NSRect, text: String, bg: NSColor, fg: NSColor) {
        self.text = text
        self.bg = bg
        self.fg = fg
        super.init(frame: frame)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func draw(_ dirtyRect: NSRect) {
        let path = NSBezierPath(roundedRect: bounds.insetBy(dx: 0.5, dy: 0.5), xRadius: 6, yRadius: 6)
        bg.setFill()
        path.fill()
        let attrs: [NSAttributedString.Key: Any] = [.font: NSFont.monospacedDigitSystemFont(ofSize: 10.5, weight: .medium), .foregroundColor: fg]
        let sz = (text as NSString).size(withAttributes: attrs)
        (text as NSString).draw(at: NSPoint(x: bounds.midX - sz.width * 0.5, y: bounds.midY - sz.height * 0.5), withAttributes: attrs)
    }
}

private final class KuroThemedButton: NSButton {
    enum Variant { case primary, secondary, danger, dangerSolid }

    var variant: Variant = .secondary { didSet { needsDisplay = true } }
    var fontSize: CGFloat = 12

    override func resetCursorRects() {
        if isEnabled { addCursorRect(bounds, cursor: .pointingHand) }
    }

    override func draw(_ dirtyRect: NSRect) {
        let r = bounds.insetBy(dx: 0.5, dy: 0.5)
        let rad: CGFloat = 7
        let path = NSBezierPath(roundedRect: r, xRadius: rad, yRadius: rad)

        let bg: NSColor
        let fg: NSColor
        var stroke: NSColor? = nil
        if !isEnabled {
            bg = KuroUITheme.surfaceMuted.withAlphaComponent(0.6)
            fg = KuroUITheme.secondaryInk.withAlphaComponent(0.45)
            stroke = KuroUITheme.border.withAlphaComponent(0.6)
        } else {
            switch variant {
            case .primary:
                bg = isHighlighted ? KuroUITheme.accentDown : KuroUITheme.accent
                fg = KuroUITheme.accentForeground
            case .secondary:
                bg = isHighlighted ? KuroUITheme.surfaceHover : KuroUITheme.cardBg
                fg = KuroUITheme.ink
                stroke = KuroUITheme.border
            case .danger:
                bg = isHighlighted ? KuroUITheme.danger.withAlphaComponent(0.14) : KuroUITheme.cardBg
                fg = KuroUITheme.danger
                stroke = KuroUITheme.danger.withAlphaComponent(0.32)
            case .dangerSolid:
                bg = isHighlighted ? KuroUITheme.danger.blended(withFraction: 0.16, of: .black) ?? KuroUITheme.danger : KuroUITheme.danger
                fg = .white
            }
        }
        bg.setFill()
        path.fill()
        if let stroke {
            stroke.setStroke()
            path.lineWidth = 1.0
            path.stroke()
        }

        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: fontSize, weight: (variant == .primary || variant == .dangerSolid) ? .medium : .regular),
            .foregroundColor: fg
        ]
        let sz = (title as NSString).size(withAttributes: attrs)
        (title as NSString).draw(at: NSPoint(x: bounds.midX - sz.width * 0.5, y: bounds.midY - sz.height * 0.5 - 0.5), withAttributes: attrs)
    }
}

/// Minimal monochrome vector toggle switch (zero bitmap overhead).
private final class KuroSwitchControl: NSControl {
    var isOn: Bool = false { didSet { needsDisplay = true } }
    override var isEnabled: Bool { didSet { needsDisplay = true } }
    override var isFlipped: Bool { true }

    init(isOn: Bool, target: AnyObject?, action: Selector?) {
        self.isOn = isOn
        super.init(frame: NSRect(x: 0, y: 0, width: 36, height: 20))
        self.target = target
        self.action = action
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func resetCursorRects() {
        if isEnabled { addCursorRect(bounds, cursor: .pointingHand) }
    }

    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        isOn.toggle()
        if let action { NSApp.sendAction(action, to: target, from: self) }
    }

    override func draw(_ dirtyRect: NSRect) {
        let track = bounds.insetBy(dx: 0.5, dy: 0.5)
        let path = NSBezierPath(roundedRect: track, xRadius: track.height * 0.5, yRadius: track.height * 0.5)
        let trackColor = isOn ? KuroUITheme.accent : KuroUITheme.switchOff
        (isEnabled ? trackColor : trackColor.withAlphaComponent(0.45)).setFill()
        path.fill()

        let d: CGFloat = bounds.height - 4
        let knobX = isOn ? (bounds.width - d - 2) : 2
        let knob = NSBezierPath(ovalIn: NSRect(x: knobX, y: 2, width: d, height: d))
        let knobColor = isOn ? KuroUITheme.accentForeground : NSColor.white
        knobColor.withAlphaComponent(isEnabled ? 0.98 : 0.72).setFill()
        knob.fill()
    }
}

/// Minimalist circular color swatch dot for inline outline color selection.
private final class KuroColorSwatchControl: NSView {
    let hex: String
    var isSelected: Bool = false { didSet { needsDisplay = true } }
    var isEnabled: Bool = true { didSet { needsDisplay = true; window?.invalidateCursorRects(for: self) } }
    var onSelect: ((String) -> Void)?
    override var isFlipped: Bool { true }

    init(hex: String, frame: NSRect) {
        self.hex = hex
        super.init(frame: frame)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func resetCursorRects() {
        if isEnabled { addCursorRect(bounds, cursor: .pointingHand) }
    }

    override func mouseDown(with event: NSEvent) {
        guard isEnabled else { return }
        onSelect?(hex)
    }

    override func draw(_ dirtyRect: NSRect) {
        let alpha: CGFloat = isEnabled ? 1.0 : 0.35
        if isSelected {
            let ringRect = bounds.insetBy(dx: 1.0, dy: 1.0)
            let ring = NSBezierPath(ovalIn: ringRect)
            KuroUITheme.accent.withAlphaComponent(alpha).setStroke()
            ring.lineWidth = 1.6
            ring.stroke()
        }
        let dotInset: CGFloat = isSelected ? 3.5 : 2.5
        let dotRect = bounds.insetBy(dx: dotInset, dy: dotInset)
        let dot = NSBezierPath(ovalIn: dotRect)
        OutlineColor.nsColor(hex, alpha: alpha).setFill()
        dot.fill()

        let rim = NSBezierPath(ovalIn: dotRect.insetBy(dx: 0.4, dy: 0.4))
        KuroUITheme.ink.withAlphaComponent(0.24 * alpha).setStroke()
        rim.lineWidth = 0.8
        rim.stroke()
    }
}

private final class KuroTabBarView: NSView {
    var titles: [String] = [] { didSet { needsDisplay = true } }
    var selectedIndex: Int = 0 { didSet { needsDisplay = true } }
    var onSelect: ((Int) -> Void)?
    override var isFlipped: Bool { true }

    override func resetCursorRects() {
        addCursorRect(bounds, cursor: .pointingHand)
    }

    override func mouseDown(with event: NSEvent) {
        guard !titles.isEmpty else { return }
        let pt = convert(event.locationInWindow, from: nil)
        let segW = bounds.width / CGFloat(titles.count)
        let idx = max(0, min(titles.count - 1, Int(pt.x / segW)))
        if idx != selectedIndex {
            selectedIndex = idx
            onSelect?(idx)
        }
    }

    override func draw(_ dirtyRect: NSRect) {
        let bg = NSBezierPath(roundedRect: bounds.insetBy(dx: 0.5, dy: 0.5), xRadius: 9, yRadius: 9)
        KuroUITheme.surfaceMuted.setFill()
        bg.fill()

        guard !titles.isEmpty else { return }
        let pad: CGFloat = 3
        let segW = (bounds.width - pad * 2) / CGFloat(titles.count)
        for (i, title) in titles.enumerated() {
            let segRect = NSRect(x: pad + CGFloat(i) * segW, y: pad, width: segW, height: bounds.height - pad * 2)
            let active = (i == selectedIndex)
            if active {
                NSGraphicsContext.saveGraphicsState()
                let shadow = NSShadow()
                shadow.shadowColor = NSColor.black.withAlphaComponent(0.08)
                shadow.shadowOffset = NSSize(width: 0, height: -1)
                shadow.shadowBlurRadius = 2.5
                shadow.set()
                let pill = NSBezierPath(roundedRect: segRect.insetBy(dx: 0.5, dy: 0.5), xRadius: 6.5, yRadius: 6.5)
                KuroUITheme.tabActiveBg.setFill()
                pill.fill()
                NSGraphicsContext.restoreGraphicsState()

                let pillStroke = NSBezierPath(roundedRect: segRect.insetBy(dx: 0.5, dy: 0.5), xRadius: 6.5, yRadius: 6.5)
                KuroUITheme.border.withAlphaComponent(0.8).setStroke()
                pillStroke.lineWidth = 0.75
                pillStroke.stroke()
            }
            let attrs: [NSAttributedString.Key: Any] = [
                .font: NSFont.systemFont(ofSize: 12.5, weight: active ? .semibold : .regular),
                .foregroundColor: active ? KuroUITheme.ink : KuroUITheme.secondaryInk
            ]
            let sz = (title as NSString).size(withAttributes: attrs)
            (title as NSString).draw(at: NSPoint(x: segRect.midX - sz.width * 0.5, y: segRect.midY - sz.height * 0.5 - 0.5), withAttributes: attrs)
        }
    }
}

/// Lightweight text link button for the Settings footer bar.
private final class KuroLinkButton: NSButton {
    private var hovered = false
    private var tracking: NSTrackingArea?

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(
            rect: bounds,
            options: [.mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect],
            owner: self,
            userInfo: nil
        )
        addTrackingArea(area)
        tracking = area
    }

    override func mouseEntered(with event: NSEvent) {
        hovered = true
        needsDisplay = true
    }

    override func mouseExited(with event: NSEvent) {
        hovered = false
        needsDisplay = true
    }

    override func resetCursorRects() {
        if isEnabled { addCursorRect(bounds, cursor: .pointingHand) }
    }

    override func draw(_ dirtyRect: NSRect) {
        let color = (hovered || isHighlighted) ? KuroUITheme.ink : KuroUITheme.secondaryInk
        var attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 11.5, weight: .regular),
            .foregroundColor: color
        ]
        if hovered {
            attrs[.underlineStyle] = NSUnderlineStyle.single.rawValue
        }
        let sz = (title as NSString).size(withAttributes: attrs)
        (title as NSString).draw(
            at: NSPoint(x: bounds.midX - sz.width * 0.5, y: bounds.midY - sz.height * 0.5 - 0.5),
            withAttributes: attrs
        )
    }
}

/// Clickable disclosure header for the collapsible "Animation & Bubble Details" card.
private final class KuroDisclosureHeaderView: NSView {
    var isExpanded: Bool = false { didSet { needsDisplay = true } }
    var title: String = "" { didSet { needsDisplay = true } }
    var subtitle: String = "" { didSet { needsDisplay = true } }
    var onToggle: (() -> Void)?
    private var hovered = false
    private var tracking: NSTrackingArea?
    override var isFlipped: Bool { true }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(
            rect: bounds,
            options: [.mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect],
            owner: self,
            userInfo: nil
        )
        addTrackingArea(area)
        tracking = area
    }

    override func mouseEntered(with event: NSEvent) {
        hovered = true
        needsDisplay = true
    }

    override func mouseExited(with event: NSEvent) {
        hovered = false
        needsDisplay = true
    }

    override func resetCursorRects() {
        addCursorRect(bounds, cursor: .pointingHand)
    }

    override func mouseDown(with event: NSEvent) {
        onToggle?()
    }

    override func draw(_ dirtyRect: NSRect) {
        if hovered {
            let bg = NSBezierPath(roundedRect: bounds.insetBy(dx: 2, dy: 2), xRadius: 8, yRadius: 8)
            KuroUITheme.surfaceHover.withAlphaComponent(0.65).setFill()
            bg.fill()
        }
        let titleAttrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 13, weight: .semibold),
            .foregroundColor: KuroUITheme.ink
        ]
        (title as NSString).draw(at: NSPoint(x: 16, y: 10), withAttributes: titleAttrs)

        let subAttrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 11, weight: .regular),
            .foregroundColor: KuroUITheme.secondaryInk
        ]
        let subRect = NSRect(x: 16, y: 29, width: bounds.width - 56, height: 15)
        (subtitle as NSString).draw(in: subRect, withAttributes: subAttrs)

        let chevron = isExpanded ? "▾" : "▸"
        let chevAttrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 14, weight: .semibold),
            .foregroundColor: KuroUITheme.secondaryInk
        ]
        let sz = (chevron as NSString).size(withAttributes: chevAttrs)
        (chevron as NSString).draw(at: NSPoint(x: bounds.width - 16 - sz.width, y: bounds.midY - sz.height * 0.5 - 1), withAttributes: chevAttrs)
    }
}

/// Color swatch dot showing a skin's body & iris colors in the batch skin manager sheet.
private final class SkinSwatchDotView: NSView {
    private let coatColor: NSColor
    private let eyeColor: NSColor?

    init(frame: NSRect, coatColor: NSColor, eyeColor: NSColor?) {
        self.coatColor = coatColor
        self.eyeColor = eyeColor
        super.init(frame: frame)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func draw(_ dirtyRect: NSRect) {
        let r = bounds.insetBy(dx: 1, dy: 1)
        let circle = NSBezierPath(ovalIn: r)
        coatColor.setFill()
        circle.fill()
        KuroUITheme.border.setStroke()
        circle.lineWidth = 1
        circle.stroke()
        if let eye = eyeColor {
            let dot = NSBezierPath(ovalIn: NSRect(x: r.midX - 3, y: r.midY - 3, width: 6, height: 6))
            eye.setFill()
            dot.fill()
        }
    }
}

/// Selectable row inside the batch skin management sheet.
private final class SkinBatchRowView: NSView {
    var isSelectedRow: Bool = false { didSet { needsDisplay = true } }
    var onToggle: (() -> Void)?
    override var isFlipped: Bool { true }

    override func mouseDown(with event: NSEvent) {
        onToggle?()
    }

    override func draw(_ dirtyRect: NSRect) {
        let rect = bounds.insetBy(dx: 0.5, dy: 0.5)
        let path = NSBezierPath(roundedRect: rect, xRadius: 8, yRadius: 8)
        (isSelectedRow ? KuroUITheme.surfaceHover : KuroUITheme.cardBg).setFill()
        path.fill()
        (isSelectedRow ? KuroUITheme.accent.withAlphaComponent(0.45) : KuroUITheme.border).setStroke()
        path.lineWidth = isSelectedRow ? 1.2 : 1.0
        path.stroke()
    }
}

/// Lightweight in-place modal Sheet for batch-deleting imported `.kurocat` skins.
final class SkinBatchSheetController: NSObject, NSSearchFieldDelegate {
    var onBatchDelete: (([String]) -> Bool)?
    var onDismiss: (() -> Void)?

    private(set) var sheetWindow: NSWindow?
    private weak var parentWindow: NSWindow?
    private var selectedIds: Set<String> = []
    private var query: String = ""
    private var searchField: NSSearchField?
    private var listDoc: FlippedView?
    private var countLabel: NSTextField?
    private var deleteBtn: KuroThemedButton?

    private func tr(_ zh: String, _ en: String, _ ru: String) -> String {
        L(zh, en, ru)
    }

    func buildWindow(initialSelectedIds: Set<String> = []) -> NSWindow {
        selectedIds = initialSelectedIds
        query = ""
        let winW: CGFloat = 452
        let winH: CGFloat = 446
        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: winW, height: winH),
            styleMask: [.titled],
            backing: .buffered,
            defer: false
        )
        win.isReleasedWhenClosed = false
        win.backgroundColor = KuroUITheme.windowBg
        sheetWindow = win
        rebuildUI(in: win)
        return win
    }

    func presentAsSheet(on parent: NSWindow) {
        parentWindow = parent
        let win = buildWindow()
        parent.beginSheet(win) { [weak self] _ in
            self?.cleanup()
            self?.onDismiss?()
        }
    }

    private func cleanup() {
        selectedIds.removeAll()
        query = ""
        searchField = nil
        listDoc = nil
        countLabel = nil
        deleteBtn = nil
        sheetWindow?.contentView = nil
        sheetWindow = nil
    }

    private func filteredSkins() -> [SkinSpec] {
        let all = SkinLibrary.shared.skins
        let q = query.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        guard !q.isEmpty else { return all }
        return all.filter {
            SkinLibrary.shared.displayName(for: $0).lowercased().contains(q)
                || $0.name.lowercased().contains(q)
                || $0.author.lowercased().contains(q)
                || $0.id.lowercased().contains(q)
        }
    }

    func controlTextDidChange(_ obj: Notification) {
        query = searchField?.stringValue ?? ""
        rebuildListRows()
    }

    private func makeBtn(_ title: String, variant: KuroThemedButton.Variant, action: Selector, frame: NSRect) -> KuroThemedButton {
        let btn = KuroThemedButton(title: title, target: self, action: action)
        btn.isBordered = false
        btn.variant = variant
        btn.fontSize = 11.5
        btn.frame = frame
        return btn
    }

    private func rebuildUI(in win: NSWindow) {
        let winW: CGFloat = 452
        let winH: CGFloat = 446
        let padX: CGFloat = 18
        let innerW = winW - padX * 2
        let root = FlippedView(frame: NSRect(x: 0, y: 0, width: winW, height: winH))

        let titleLbl = NSTextField(labelWithString: tr("批量管理自定义皮肤", "Batch Manage Custom Skins", "Управление скинами"))
        titleLbl.font = .systemFont(ofSize: 16, weight: .semibold)
        titleLbl.textColor = KuroUITheme.ink
        titleLbl.frame = NSRect(x: padX, y: 14, width: innerW, height: 22)
        root.addSubview(titleLbl)

        let subLbl = NSTextField(labelWithString: tr(
            "勾选不需要的 .kurocat 皮肤一次删除；内置 4 款基础猫不可删除",
            "Check imported .kurocat skins to delete at once; built-in 4 cats stay safe",
            "Отметьте скины .kurocat для удаления; 4 встроенных кота защищены"
        ))
        subLbl.font = .systemFont(ofSize: 11.5)
        subLbl.textColor = KuroUITheme.secondaryInk
        subLbl.lineBreakMode = .byTruncatingTail
        subLbl.frame = NSRect(x: padX, y: 38, width: innerW, height: 16)
        root.addSubview(subLbl)

        let sf = NSSearchField(frame: NSRect(x: padX, y: 62, width: innerW, height: 26))
        sf.placeholderString = tr("搜索皮肤名称或作者…", "Filter by skin name or author…", "Поиск по имени или автору…")
        sf.delegate = self
        root.addSubview(sf)
        searchField = sf

        let toolY: CGFloat = 96
        root.addSubview(makeBtn(tr("全选", "Select All", "Выбрать все"), variant: .secondary, action: #selector(onSelectAll), frame: NSRect(x: padX, y: toolY, width: 72, height: 24)))
        root.addSubview(makeBtn(tr("取消全选", "Clear", "Сбросить"), variant: .secondary, action: #selector(onClearAll), frame: NSRect(x: padX + 78, y: toolY, width: 78, height: 24)))

        let cnt = NSTextField(labelWithString: "")
        cnt.font = .systemFont(ofSize: 11.5, weight: .medium)
        cnt.textColor = KuroUITheme.secondaryInk
        cnt.alignment = .right
        cnt.frame = NSRect(x: padX + 164, y: toolY + 4, width: innerW - 164, height: 16)
        root.addSubview(cnt)
        countLabel = cnt

        let scrollY: CGFloat = 128
        let scrollH: CGFloat = winH - scrollY - 56
        let scroll = NSScrollView(frame: NSRect(x: padX, y: scrollY, width: innerW, height: scrollH))
        scroll.hasVerticalScroller = true
        scroll.autohidesScrollers = true
        scroll.drawsBackground = false
        scroll.borderType = .noBorder
        let doc = FlippedView(frame: NSRect(x: 0, y: 0, width: innerW, height: scrollH))
        scroll.documentView = doc
        root.addSubview(scroll)
        listDoc = doc

        let div = NSView(frame: NSRect(x: padX, y: winH - 48, width: innerW, height: 1))
        div.wantsLayer = true
        div.layer?.backgroundColor = KuroUITheme.divider.cgColor
        root.addSubview(div)

        root.addSubview(makeBtn(tr("关闭", "Close", "Закрыть"), variant: .secondary, action: #selector(onClose), frame: NSRect(x: padX, y: winH - 38, width: 82, height: 28)))
        let del = makeBtn(tr("删除选中", "Delete Selected", "Удалить"), variant: .danger, action: #selector(onConfirmDelete), frame: NSRect(x: winW - padX - 134, y: winH - 38, width: 134, height: 28))
        root.addSubview(del)
        deleteBtn = del

        win.contentView = root
        rebuildListRows()
    }

    private func rebuildListRows() {
        guard let doc = listDoc else { return }
        doc.subviews.forEach { $0.removeFromSuperview() }
        let innerW = doc.bounds.width
        let skins = filteredSkins()
        let total = SkinLibrary.shared.skins.count
        let activeId = CatSettings.shared.customSkin

        if skins.isEmpty {
            let emptyText = total == 0
                ? tr("还没有导入自定义皮肤（内置 4 款猫不可删）", "No imported custom skins yet", "Нет импортированных скинов")
                : tr("没有匹配的皮肤", "No matching skins", "Нет совпадений")
            let lbl = NSTextField(labelWithString: emptyText)
            lbl.alignment = .center
            lbl.font = .systemFont(ofSize: 12.5)
            lbl.textColor = KuroUITheme.secondaryInk
            lbl.frame = NSRect(x: 12, y: 96, width: innerW - 24, height: 20)
            doc.addSubview(lbl)
            doc.frame = NSRect(x: 0, y: 0, width: innerW, height: 220)
        } else {
            let rowH: CGFloat = 46
            let gap: CGFloat = 6
            for (idx, sk) in skins.enumerated() {
                let ry = CGFloat(idx) * (rowH + gap)
                let isSel = selectedIds.contains(sk.id)
                let row = SkinBatchRowView(frame: NSRect(x: 0, y: ry, width: innerW, height: rowH))
                row.isSelectedRow = isSel
                let skinId = sk.id
                row.onToggle = { [weak self] in
                    guard let self else { return }
                    if self.selectedIds.contains(skinId) { self.selectedIds.remove(skinId) }
                    else { self.selectedIds.insert(skinId) }
                    self.rebuildListRows()
                }

                let check = NSButton(checkboxWithTitle: "", target: self, action: #selector(onRowCheck(_:)))
                check.state = isSel ? .on : .off
                check.identifier = NSUserInterfaceItemIdentifier(skinId)
                check.frame = NSRect(x: 10, y: 13, width: 20, height: 20)
                row.addSubview(check)

                let coatCol: NSColor
                if sk.renderStyle == .beagle {
                    coatCol = NSColor(srgbRed: 0.78, green: 0.56, blue: 0.37, alpha: 1)
                } else if sk.renderStyle == .douni {
                    coatCol = NSColor(srgbRed: 0.96, green: 0.95, blue: 0.93, alpha: 1)
                } else {
                    coatCol = sk.palette.body.srgbNS
                }
                row.addSubview(SkinSwatchDotView(frame: NSRect(x: 34, y: 14, width: 18, height: 18), coatColor: coatCol, eyeColor: sk.palette.iris?.srgbNS))

                let isWearing = (sk.id == activeId)
                let nameLbl = NSTextField(labelWithString: SkinLibrary.shared.displayName(for: sk))
                nameLbl.font = .systemFont(ofSize: 13, weight: .semibold)
                nameLbl.textColor = KuroUITheme.ink
                nameLbl.lineBreakMode = .byTruncatingTail
                nameLbl.frame = NSRect(x: 60, y: 6, width: innerW - (isWearing ? 128 : 74), height: 18)
                row.addSubview(nameLbl)

                if isWearing {
                    row.addSubview(KuroBadgePillView(
                        frame: NSRect(x: innerW - 64, y: 7, width: 52, height: 17),
                        text: tr("正在穿", "Active", "Надет"),
                        bg: KuroUITheme.accent,
                        fg: KuroUITheme.accentForeground
                    ))
                }

                let authorPart = sk.author.isEmpty ? tr("无署名", "Anonymous", "Без автора") : sk.author
                let sub = NSTextField(labelWithString: "\(authorPart) · \(sk.id.prefix(8))")
                sub.font = .systemFont(ofSize: 11)
                sub.textColor = KuroUITheme.secondaryInk
                sub.lineBreakMode = .byTruncatingTail
                sub.frame = NSRect(x: 60, y: 25, width: innerW - 74, height: 15)
                row.addSubview(sub)

                doc.addSubview(row)
            }
            let totalH = CGFloat(skins.count) * (rowH + gap)
            doc.frame = NSRect(x: 0, y: 0, width: innerW, height: max(220, totalH))
        }

        let selCount = selectedIds.count
        countLabel?.stringValue = tr("已选 \(selCount) / \(total)", "\(selCount) / \(total) selected", "Выбрано: \(selCount) / \(total)")
        deleteBtn?.title = selCount > 0
            ? tr("删除选中 (\(selCount))", "Delete (\(selCount))", "Удалить (\(selCount))")
            : tr("删除选中", "Delete Selected", "Удалить")
        deleteBtn?.isEnabled = (selCount > 0)
    }

    @objc private func onRowCheck(_ sender: NSButton) {
        guard let id = sender.identifier?.rawValue else { return }
        if sender.state == .on { selectedIds.insert(id) }
        else { selectedIds.remove(id) }
        rebuildListRows()
    }

    @objc private func onSelectAll() {
        for sk in filteredSkins() { selectedIds.insert(sk.id) }
        rebuildListRows()
    }

    @objc private func onClearAll() {
        selectedIds.removeAll()
        rebuildListRows()
    }

    @objc private func onClose() {
        if let parent = parentWindow, let sheet = sheetWindow {
            parent.endSheet(sheet)
        } else {
            sheetWindow?.close()
        }
    }

    @objc private func onConfirmDelete() {
        let ids = Array(selectedIds)
        guard !ids.isEmpty else { return }
        if onBatchDelete?(ids) == true {
            let valid = Set(SkinLibrary.shared.skins.map { $0.id })
            selectedIds = selectedIds.intersection(valid)
            rebuildListRows()
        }
    }
}

/// Consolidated KuroCat Preferences window (3 tabs: Appearance & Sound | Interaction & System | Support Author, progressive disclosure for detail toggles, in-place batch skin sheet).
final class SettingsWindowController: NSWindowController, NSWindowDelegate {
    var onSettingsChanged: (() -> Void)?
    var onScaleChanged: ((CGFloat) -> Void)?
    var onResetPoseAndPosition: (() -> Void)?
    var onDeleteSkin: ((String) -> Void)?
    var onBatchDeleteSkins: (([String]) -> Bool)?
    var onImportSkinFiles: (() -> Void)?
    var onImportKeyboardSkin: (() -> Void)?
    var onDeleteKeyboardSkin: ((String) -> Void)?
    var onOpenSkinsFolder: (() -> Void)?
    var onOpenSkinWorkshop: (() -> Void)?
    var onOpenWebsite: (() -> Void)?
    var onOpenGitHub: (() -> Void)?
    var onApplyWindowLevel: (() -> Void)?
    var onApplyOBSMode: (() -> Void)?
    var onAutoHideChanged: (() -> Void)?
    var getAutoStart: (() -> Bool)?
    var setAutoStart: ((Bool) -> Void)?
    var onLanguageChanged: (() -> Void)?

    private var activeTab: Int = 0
    private var detailsExpanded: Bool = false
    private var batchSheet: SkinBatchSheetController?

    private var skinPopup: NSPopUpButton?
    private var eyePopup: NSPopUpButton?
    private var kbPopup: NSPopUpButton?
    private var marqueeSwitch: KuroSwitchControl?
    private var marqueeModePopup: NSPopUpButton?
    private var keySoundPopup: NSPopUpButton?
    private var keySoundSlider: NSSlider?
    private var keySoundValLabel: NSTextField?
    private var purrPopup: NSPopUpButton?

    private var whiteOutlineSwitch: KuroSwitchControl?
    private var outlineSwatches: [KuroColorSwatchControl] = []
    private var outlineColorWell: NSColorWell?
    private var scaleSlider: NSSlider?
    private var scaleValLabel: NSTextField?
    private var rotSlider: NSSlider?
    private var rotValLabel: NSTextField?
    private var flipSwitch: KuroSwitchControl?
    private var levelKeyboardSwitch: KuroSwitchControl?

    private var autoHeadphonesSwitch: KuroSwitchControl?
    private var alwaysHuntSwitch: KuroSwitchControl?
    private var gamepadPopup: NSPopUpButton?
    private var tabletPopup: NSPopUpButton?
    private var trackpadPopup: NSPopUpButton?
    private var fullscreenOverlaySwitch: KuroSwitchControl?
    private var autoHideSwitch: KuroSwitchControl?
    private var clickThroughSwitch: KuroSwitchControl?
    private var autoStartSwitch: KuroSwitchControl?
    private var obsPopup: NSPopUpButton?
    private var obsHideSwitch: KuroSwitchControl?
    private var langSeg: NSSegmentedControl?

    // Collapsible detail switches
    private var keyBadgesSwitch: KuroSwitchControl?
    private var mouseBadgesSwitch: KuroSwitchControl?
    private var legendsSwitch: KuroSwitchControl?
    private var skinSwapSwitch: KuroSwitchControl?
    private var typingLimbPopup: NSPopUpButton?
    private var dragAnimSwitch: KuroSwitchControl?
    private var angerSwitch: KuroSwitchControl?
    private var petInteractionSwitch: KuroSwitchControl?

    private var skinIds: [String] = []
    private var kbIds: [String] = []

    init() {
        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 520, height: 536),
            styleMask: [.titled, .closable],
            backing: .buffered,
            defer: false
        )
        win.isReleasedWhenClosed = false
        win.level = .floating
        win.titlebarAppearsTransparent = true
        win.isMovableByWindowBackground = true
        win.backgroundColor = KuroUITheme.windowBg
        super.init(window: win)
        win.delegate = self
        win.center()
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    private func tr(_ zh: String, _ en: String, _ ru: String) -> String {
        L(zh, en, ru)
    }

    private static func marqueeModeTitles() -> [String] {
        let zh = ["循环播放全部（自动轮换）", "单向扫描（左 → 右）", "循环环绕（无缝衔接）", "涟漪扩散（中心向两侧）"]
        let en = ["Cycle All (Auto-Rotate)", "Single Sweep (L → R)", "Loop Wrap (Seamless)", "Ripple (Center → Edges)"]
        let ru = ["Все по кругу (автосмена)", "Одна волна (слева направо)", "Бесшовный цикл", "Рябь (от центра к краям)"]
        return KeyboardMarqueeMode.allCases.enumerated().map { i, _ in L(zh[i], en[i], ru[i]) }
    }

    func windowWillClose(_ notification: Notification) {
        clearControlRefs()
        batchSheet = nil
        window?.contentView = nil
    }

    private func clearControlRefs() {
        skinPopup = nil; eyePopup = nil; kbPopup = nil
        marqueeSwitch = nil; marqueeModePopup = nil
        keySoundPopup = nil; keySoundSlider = nil; keySoundValLabel = nil; purrPopup = nil
        if let well = outlineColorWell {
            well.deactivate()
            well.target = nil
            well.action = nil
        }
        whiteOutlineSwitch = nil; outlineSwatches = []; outlineColorWell = nil
        scaleSlider = nil; scaleValLabel = nil; rotSlider = nil; rotValLabel = nil
        flipSwitch = nil; levelKeyboardSwitch = nil

        autoHeadphonesSwitch = nil; alwaysHuntSwitch = nil
        gamepadPopup = nil; tabletPopup = nil; trackpadPopup = nil
        fullscreenOverlaySwitch = nil; autoHideSwitch = nil
        clickThroughSwitch = nil; autoStartSwitch = nil
        obsPopup = nil; obsHideSwitch = nil; langSeg = nil

        keyBadgesSwitch = nil; mouseBadgesSwitch = nil; legendsSwitch = nil
        skinSwapSwitch = nil; typingLimbPopup = nil
        dragAnimSwitch = nil; angerSwitch = nil; petInteractionSwitch = nil
    }

    func syncWindowLevel() {
        guard let window else { return }
        window.level = CatSettings.shared.fullScreenOverlay
            ? NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.popUpMenuWindow)) + 1)
            : .floating
        window.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
    }

    func present() {
        syncWindowLevel()
        rebuildUI()
        NSApp.activate(ignoringOtherApps: true)
        showWindow(nil)
        window?.makeKeyAndOrderFront(nil)
        window?.orderFrontRegardless()
    }

    func selectTab(_ tab: Int) {
        activeTab = max(0, min(2, tab))
        rebuildUI()
    }

    func setDetailsExpanded(_ expanded: Bool) {
        detailsExpanded = expanded
        rebuildUI()
    }

    func refresh() {
        guard window?.isVisible == true else { return }
        rebuildUI()
    }

    private func makeBtn(_ title: String, variant: KuroThemedButton.Variant, action: Selector, frame: NSRect, fontSize: CGFloat = 11.5) -> KuroThemedButton {
        let btn = KuroThemedButton(title: title, target: self, action: action)
        btn.isBordered = false
        btn.variant = variant
        btn.fontSize = fontSize
        btn.frame = frame
        return btn
    }

    private func makeLinkBtn(_ title: String, action: Selector, x: CGFloat, y: CGFloat, height: CGFloat) -> (KuroLinkButton, CGFloat) {
        let attrs: [NSAttributedString.Key: Any] = [.font: NSFont.systemFont(ofSize: 11.5, weight: .regular)]
        let w = ceil((title as NSString).size(withAttributes: attrs).width) + 6
        let btn = KuroLinkButton(title: title, target: self, action: action)
        btn.isBordered = false
        btn.frame = NSRect(x: x, y: y, width: w, height: height)
        return (btn, w)
    }

    private func resizeWindowKeepingTop(to contentSize: NSSize) {
        guard let win = window else { return }
        let targetFrame = win.frameRect(forContentRect: NSRect(origin: .zero, size: contentSize))
        let oldFrame = win.frame
        if abs(oldFrame.size.width - targetFrame.size.width) < 0.5 && abs(oldFrame.size.height - targetFrame.size.height) < 0.5 {
            return
        }
        var newOriginY = oldFrame.maxY - targetFrame.size.height
        if let screen = win.screen ?? NSScreen.main {
            let vis = screen.visibleFrame
            if newOriginY < vis.minY + 12 {
                newOriginY = vis.minY + 12
            }
        }
        let nextFrame = NSRect(x: oldFrame.origin.x, y: newOriginY, width: targetFrame.size.width, height: targetFrame.size.height)
        win.setFrame(nextFrame, display: true, animate: false)
    }

    func rebuildUI() {
        guard let win = window else { return }
        clearControlRefs()
        let s = CatSettings.shared
        win.title = tr("KuroCat 设置", "KuroCat Settings", "Настройки KuroCat")
        win.backgroundColor = KuroUITheme.windowBg

        let winW: CGFloat = 520
        let padX: CGFloat = 20
        let cardW: CGFloat = winW - padX * 2
        activeTab = max(0, min(2, activeTab))

        let baseWinH: CGFloat = 536
        let detailRowH: CGFloat = 37
        let detailRowsCount: CGFloat = 5
        let detailExpandedExtraH: CGFloat = detailRowsCount * detailRowH + 8
        let winH: CGFloat = (activeTab == 1 && detailsExpanded) ? (baseWinH + detailExpandedExtraH) : baseWinH
        resizeWindowKeepingTop(to: NSSize(width: winW, height: winH))

        let root = FlippedView(frame: NSRect(x: 0, y: 0, width: winW, height: winH))
        let ver = AppDelegate.currentVersion

        // MARK: Minimal Typographic Header
        let titleLbl = NSTextField(labelWithString: tr("KuroCat 设置", "KuroCat Settings", "Настройки KuroCat"))
        titleLbl.font = .systemFont(ofSize: 17, weight: .semibold)
        titleLbl.textColor = KuroUITheme.ink
        titleLbl.frame = NSRect(x: padX, y: 10, width: 260, height: 22)
        root.addSubview(titleLbl)

        let activeName = s.activeSkin.localizedName
        let customCount = SkinLibrary.shared.skins.count
        let subText = customCount > 0
            ? tr("当前皮肤：\(activeName) · 已导入 \(customCount) 款", "Active: \(activeName) · \(customCount) imported", "Текущий: \(activeName) · импортировано: \(customCount)")
            : tr("当前皮肤：\(activeName)", "Active: \(activeName)", "Текущий: \(activeName)")
        let subLbl = NSTextField(labelWithString: subText)
        subLbl.font = .systemFont(ofSize: 12)
        subLbl.textColor = KuroUITheme.secondaryInk
        subLbl.lineBreakMode = .byTruncatingTail
        subLbl.frame = NSRect(x: padX, y: 33, width: cardW - 70, height: 16)
        root.addSubview(subLbl)

        let verPill = KuroBadgePillView(
            frame: NSRect(x: winW - padX - 52, y: 12, width: 52, height: 20),
            text: "v\(ver)",
            bg: KuroUITheme.surfaceMuted,
            fg: KuroUITheme.secondaryInk
        )
        root.addSubview(verPill)

        // MARK: 3-Tab Minimal Segmented Switcher
        let tabBar = KuroTabBarView(frame: NSRect(x: padX, y: 56, width: cardW, height: 30))
        tabBar.titles = [
            tr("外观与声音", "Appearance & Sound", "Вид и звук"),
            tr("互动与系统", "Interaction & System", "Поведение и система"),
            tr("赞赏作者", "Support Author", "Поддержать")
        ]
        tabBar.selectedIndex = activeTab
        tabBar.onSelect = { [weak self] idx in
            self?.activeTab = idx
            self?.rebuildUI()
        }
        root.addSubview(tabBar)

        func addRowDivider(in parent: NSView, yPos: CGFloat) {
            let div = NSView(frame: NSRect(x: 16, y: yPos, width: cardW - 32, height: 1))
            div.wantsLayer = true
            div.layer?.backgroundColor = KuroUITheme.divider.cgColor
            parent.addSubview(div)
        }

        func addMidDivider(in parent: NSView, yPos: CGFloat, rowH: CGFloat) {
            let div = NSView(frame: NSRect(x: 240, y: yPos + 9, width: 1, height: rowH - 18))
            div.wantsLayer = true
            div.layer?.backgroundColor = KuroUITheme.divider.cgColor
            parent.addSubview(div)
        }

        func makeLabel(_ text: String, x: CGFloat = 16, yPos: CGFloat, rowH: CGFloat, width: CGFloat = 260) -> NSTextField {
            let lbl = NSTextField(labelWithString: text)
            lbl.font = .systemFont(ofSize: 12.5, weight: .regular)
            lbl.textColor = KuroUITheme.ink
            lbl.lineBreakMode = .byTruncatingTail
            lbl.frame = NSRect(x: x, y: yPos + (rowH - 18) * 0.5, width: width, height: 18)
            return lbl
        }

        func makeSwitch(_ on: Bool, action: Selector, x: CGFloat = cardW - 16 - 36, yPos: CGFloat, rowH: CGFloat) -> KuroSwitchControl {
            let sw = KuroSwitchControl(isOn: on, target: self, action: action)
            sw.frame = NSRect(x: x, y: yPos + (rowH - 20) * 0.5, width: 36, height: 20)
            return sw
        }

        let cardY: CGFloat = 96

        if activeTab == 0 {
            // 10 compact rows x 37.6pt + 6pt = 382pt (fits 536pt cleanly with zero scroll)
            let rowH: CGFloat = 37.6
            let cardH: CGFloat = 10 * rowH + 6
            let card = SettingsCardView(frame: NSRect(x: padX, y: cardY, width: cardW, height: cardH))
            root.addSubview(card)

            // Row 0: Cat Skin + [Delete] (when custom active) + [Batch Manage...]
            let r0: CGFloat = 3
            let hasCustomActive = !s.customSkin.isEmpty && SkinLibrary.shared.skin(id: s.customSkin) != nil
            let batchTitle = customCount > 0
                ? tr("批量管理 (\(customCount))…", "Manage (\(customCount))…", "Скины (\(customCount))…")
                : tr("批量管理…", "Manage…", "Управление…")
            let batchW: CGFloat = customCount > 0 ? 104 : 88
            let delW: CGFloat = 52
            let popupW: CGFloat = hasCustomActive ? (360 - batchW - delW - 12) : (360 - batchW - 6)
            card.addSubview(makeLabel(tr("猫咪皮肤", "Cat Skin", "Скин кота"), yPos: r0, rowH: rowH, width: 82))
            let popup = NSPopUpButton(frame: NSRect(x: 104, y: r0 + 6.5, width: popupW, height: 24), pullsDown: false)
            skinIds = []
            for coat in CatCoatTheme.allCases {
                popup.addItem(withTitle: coat.localizedName)
                skinIds.append("coat:\(coat.rawValue)")
            }
            for sk in SkinLibrary.shared.skins {
                popup.addItem(withTitle: SkinLibrary.shared.displayName(for: sk))
                skinIds.append("custom:\(sk.id)")
            }
            if !s.customSkin.isEmpty, let idx = skinIds.firstIndex(of: "custom:\(s.customSkin)") {
                popup.selectItem(at: idx)
            } else if let idx = skinIds.firstIndex(of: "coat:\(s.coatTheme.rawValue)") {
                popup.selectItem(at: idx)
            }
            popup.target = self
            popup.action = #selector(onSkinSelected)
            card.addSubview(popup)
            skinPopup = popup
            if hasCustomActive {
                let delX = 104 + popupW + 6
                card.addSubview(makeBtn(tr("删除", "Delete", "Удалить"), variant: .danger, action: #selector(onTapDeleteSkin), frame: NSRect(x: delX, y: r0 + 6.5, width: delW, height: 24)))
            }
            let batchBtn = makeBtn(batchTitle, variant: .secondary, action: #selector(onTapBatchManageSkins), frame: NSRect(x: cardW - 16 - batchW, y: r0 + 6.5, width: batchW, height: 24))
            card.addSubview(batchBtn)
            addRowDivider(in: card, yPos: r0 + rowH)

            // Row 1: Eye Color (6 colors)
            let r1 = r0 + rowH
            card.addSubview(makeLabel(tr("瞳色", "Eye Color", "Цвет глаз"), yPos: r1, rowH: rowH, width: 82))
            let eyeP = NSPopUpButton(frame: NSRect(x: 104, y: r1 + 6.5, width: 360, height: 24), pullsDown: false)
            for eye in EyeColorTheme.allCases { eyeP.addItem(withTitle: eye.localizedName) }
            if let idx = EyeColorTheme.allCases.firstIndex(of: s.eyeTheme) { eyeP.selectItem(at: idx) }
            eyeP.target = self
            eyeP.action = #selector(onEyeSelected)
            card.addSubview(eyeP)
            eyePopup = eyeP
            addRowDivider(in: card, yPos: r1 + rowH)

            // Row 2: Keyboard Theme + [Import...] + [Delete] when custom .kurokb active
            let r2 = r0 + rowH * 2
            card.addSubview(makeLabel(tr("键盘配色", "Keyboard", "Клавиатура"), yPos: r2, rowH: rowH, width: 82))
            KeyboardSkinLibrary.shared.reload()
            let hasCustomKB = !s.customKeyboard.isEmpty && KeyboardSkinLibrary.shared.skin(id: s.customKeyboard) != nil
            let kbP = NSPopUpButton(frame: NSRect(x: 104, y: r2 + 6.5, width: hasCustomKB ? 236 : 284, height: 24), pullsDown: false)
            kbIds = []
            for kb in KeyboardTheme.allCases {
                kbP.addItem(withTitle: kb.localizedName)
                kbIds.append("theme:\(kb.rawValue)")
            }
            for kb in KeyboardSkinLibrary.shared.skins {
                kbP.addItem(withTitle: kb.name)
                kbIds.append("custom:\(kb.id)")
            }
            if !s.customKeyboard.isEmpty, let idx = kbIds.firstIndex(of: "custom:\(s.customKeyboard)") {
                kbP.selectItem(at: idx)
            } else if let idx = kbIds.firstIndex(of: "theme:\(s.keyboardTheme.rawValue)") {
                kbP.selectItem(at: idx)
            }
            kbP.target = self
            kbP.action = #selector(onKBSelected)
            card.addSubview(kbP)
            kbPopup = kbP
            if hasCustomKB {
                card.addSubview(makeBtn(tr("导入…", "Import…", "Импорт…"), variant: .secondary, action: #selector(onTapImportKB), frame: NSRect(x: 346, y: r2 + 6.5, width: 60, height: 24)))
                card.addSubview(makeBtn(tr("删除", "Delete", "Удалить"), variant: .danger, action: #selector(onTapDeleteKB), frame: NSRect(x: 412, y: r2 + 6.5, width: 52, height: 24)))
            } else {
                card.addSubview(makeBtn(tr("导入…", "Import…", "Импорт…"), variant: .secondary, action: #selector(onTapImportKB), frame: NSRect(x: 394, y: r2 + 6.5, width: 70, height: 24)))
            }
            addRowDivider(in: card, yPos: r2 + rowH)

            // Row 3: Keyboard Glow (Marquee Switch + Mode Dropdown in 1 compact row!)
            let r3 = r0 + rowH * 3
            card.addSubview(makeLabel(tr("键盘流光", "RGB Glow", "Подсветка"), yPos: r3, rowH: rowH, width: 82))
            let mmP = NSPopUpButton(frame: NSRect(x: 104, y: r3 + 6.5, width: 312, height: 24), pullsDown: false)
            mmP.addItems(withTitles: Self.marqueeModeTitles())
            mmP.selectItem(at: KeyboardMarqueeMode.allCases.firstIndex(of: s.marqueeMode) ?? 0)
            mmP.target = self
            mmP.action = #selector(onMarqueeModeSelected)
            mmP.isEnabled = s.keyboardMarquee
            mmP.alphaValue = s.keyboardMarquee ? 1.0 : 0.48
            card.addSubview(mmP)
            marqueeModePopup = mmP
            let marqSw = makeSwitch(s.keyboardMarquee, action: #selector(onToggleMarquee), yPos: r3, rowH: rowH)
            card.addSubview(marqSw)
            marqueeSwitch = marqSw
            addRowDivider(in: card, yPos: r3 + rowH)

            // Row 4: Outline toggle + 5 swatches + native color well
            let r4 = r0 + rowH * 4
            card.addSubview(makeLabel(tr("轮廓描边", "Outline", "Обводка"), yPos: r4, rowH: rowH, width: 120))
            outlineSwatches = []
            let normHex = OutlineColor.normalizeHex(s.outlineColor)
            let swatchSize: CGFloat = 20
            let swatchGap: CGFloat = 7
            let swatchStartX: CGFloat = 176
            let swatchY = r4 + (rowH - swatchSize) * 0.5
            for (i, preset) in OutlineColor.presets.enumerated() {
                let sw = KuroColorSwatchControl(
                    hex: preset.hex,
                    frame: NSRect(x: swatchStartX + CGFloat(i) * (swatchSize + swatchGap), y: swatchY, width: swatchSize, height: swatchSize)
                )
                sw.isSelected = (normHex == preset.hex)
                sw.isEnabled = s.whiteOutline
                sw.toolTip = "\(preset.localizedName) (\(preset.hex))"
                sw.onSelect = { [weak self] hex in self?.selectOutlineColor(hex) }
                card.addSubview(sw)
                outlineSwatches.append(sw)
            }
            let wellX = swatchStartX + CGFloat(OutlineColor.presets.count) * (swatchSize + swatchGap) + 4
            let well = NSColorWell(frame: NSRect(x: wellX, y: r4 + (rowH - 22) * 0.5, width: 38, height: 22))
            if #available(macOS 13.0, *) { well.colorWellStyle = .minimal }
            if #available(macOS 14.0, *) { well.supportsAlpha = false }
            well.color = OutlineColor.nsColor(normHex, alpha: 1.0)
            well.isEnabled = s.whiteOutline
            well.alphaValue = s.whiteOutline ? 1.0 : 0.35
            well.toolTip = tr("自定义描边颜色", "Custom outline color", "Свой цвет обводки")
            well.target = self
            well.action = #selector(onOutlineColorWellChanged(_:))
            card.addSubview(well)
            outlineColorWell = well
            let outlineSw = makeSwitch(s.whiteOutline, action: #selector(onToggleWhiteOutline), yPos: r4, rowH: rowH)
            card.addSubview(outlineSw)
            whiteOutlineSwitch = outlineSw
            addRowDivider(in: card, yPos: r4 + rowH)

            // Row 5: Scale (0.45...2.50) + value + [Reset Pose]
            let r5 = r0 + rowH * 5
            card.addSubview(makeLabel(tr("桌宠大小", "Scale", "Размер"), yPos: r5, rowH: rowH, width: 82))
            let sSl = NSSlider(value: Double(s.scale), minValue: 0.45, maxValue: 2.50, target: self, action: #selector(onScaleSliderChanged))
            sSl.trackFillColor = KuroUITheme.accent
            sSl.frame = NSRect(x: 104, y: r5 + 8.5, width: 222, height: 20)
            card.addSubview(sSl)
            scaleSlider = sSl
            let sVal = NSTextField(labelWithString: "\(Int((s.scale * 100).rounded()))%")
            sVal.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
            sVal.textColor = KuroUITheme.secondaryInk
            sVal.alignment = .right
            sVal.frame = NSRect(x: 330, y: r5 + 10, width: 42, height: 18)
            card.addSubview(sVal)
            scaleValLabel = sVal
            card.addSubview(makeBtn(tr("重置姿势", "Reset Pose", "Сбросить"), variant: .secondary, action: #selector(onTapResetPose), frame: NSRect(x: 378, y: r5 + 6.5, width: 86, height: 24)))
            addRowDivider(in: card, yPos: r5 + rowH)

            // Row 6: Tilt Angle (-180°...180°) + [Reset 0°]
            let r6 = r0 + rowH * 6
            card.addSubview(makeLabel(tr("倾斜角度", "Tilt Angle", "Наклон"), yPos: r6, rowH: rowH, width: 82))
            let rSl = NSSlider(value: Double(s.rotationDeg), minValue: -180.0, maxValue: 180.0, target: self, action: #selector(onRotationChanged))
            rSl.trackFillColor = KuroUITheme.accent
            rSl.frame = NSRect(x: 104, y: r6 + 8.5, width: 222, height: 20)
            card.addSubview(rSl)
            rotSlider = rSl
            let rVal = NSTextField(labelWithString: "\(Int(s.rotationDeg.rounded()))°")
            rVal.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
            rVal.textColor = KuroUITheme.secondaryInk
            rVal.alignment = .right
            rVal.frame = NSRect(x: 330, y: r6 + 10, width: 42, height: 18)
            card.addSubview(rVal)
            rotValLabel = rVal
            card.addSubview(makeBtn(tr("回正 0°", "Reset 0°", "На 0°"), variant: .secondary, action: #selector(onResetRotation), frame: NSRect(x: 378, y: r6 + 6.5, width: 86, height: 24)))
            addRowDivider(in: card, yPos: r6 + rowH)

            // Row 7: Flip Horizontal | Level Keyboard
            let r7 = r0 + rowH * 7
            card.addSubview(makeLabel(tr("水平翻转", "Flip Horizontal", "Отразить"), x: 16, yPos: r7, rowH: rowH, width: 174))
            let flipSw = makeSwitch(s.flipHorizontal, action: #selector(onToggleFlip), x: 194, yPos: r7, rowH: rowH)
            card.addSubview(flipSw)
            flipSwitch = flipSw
            addMidDivider(in: card, yPos: r7, rowH: rowH)
            card.addSubview(makeLabel(tr("水平键盘", "Level Keyboard", "Ровная клав."), x: 252, yPos: r7, rowH: rowH, width: 170))
            let lvlSw = makeSwitch(s.levelKeyboard, action: #selector(onToggleLevelKeyboard), x: 428, yPos: r7, rowH: rowH)
            card.addSubview(lvlSw)
            levelKeyboardSwitch = lvlSw
            addRowDivider(in: card, yPos: r7 + rowH)

            // Row 8: Keyboard Sound
            let r8 = r0 + rowH * 8
            card.addSubview(makeLabel(tr("键盘音效", "Key Sound", "Звук клавиш"), yPos: r8, rowH: rowH, width: 82))
            let soundP = NSPopUpButton(frame: NSRect(x: 104, y: r8 + 6.5, width: 360, height: 24), pullsDown: false)
            soundP.addItems(withTitles: [
                tr("关闭", "Off", "Выкл."),
                tr("红轴（线性 · 沉稳）", "Linear (Red Switch)", "Линейные (красные)"),
                tr("茶轴（段落 · 温润）", "Tactile (Brown Switch)", "Тактильные (коричневые)"),
                tr("青轴（清脆 · 咔哒）", "Clicky (Blue Switch)", "Кликающие (синие)"),
                tr("麻将音（厚润 · 咯哒）", "Mahjong (Marbly Thock)", "Маджонг (гулкий клик)")
            ])
            soundP.selectItem(at: max(0, min(4, s.keySoundProfile)))
            soundP.target = self
            soundP.action = #selector(onKeySoundSelected)
            card.addSubview(soundP)
            keySoundPopup = soundP
            addRowDivider(in: card, yPos: r8 + rowH)

            // Row 9: Purr & Shared Volume (purrPopup + single volume slider)
            let r9 = r0 + rowH * 9
            card.addSubview(makeLabel(tr("呼噜与音量", "Purr & Vol", "Мурлыканье"), yPos: r9, rowH: rowH, width: 82))
            let purrP = NSPopUpButton(frame: NSRect(x: 104, y: r9 + 6.5, width: 168, height: 24), pullsDown: false)
            purrP.addItems(withTitles: [
                tr("关闭", "Off", "Выкл."),
                tr("摸头与睡觉", "Pet & Sleep", "Поглаживание и сон"),
                tr("常驻白噪音", "Always On", "Постоянно")
            ])
            purrP.selectItem(at: max(0, min(2, s.purrMode)))
            purrP.target = self
            purrP.action = #selector(onPurrSelected)
            card.addSubview(purrP)
            purrPopup = purrP

            let hasPurrVol = UserDefaults.standard.object(forKey: "KuroCat.PurrVolume") != nil
            let initialVol = (s.keySoundProfile == 0 && s.purrMode != 0 && hasPurrVol) ? s.purrVolume : s.keySoundVolume
            let volSl = NSSlider(value: Double(initialVol), minValue: 0, maxValue: 100, target: self, action: #selector(onKeySoundVolumeChanged))
            volSl.trackFillColor = KuroUITheme.accent
            volSl.frame = NSRect(x: 280, y: r9 + 8.5, width: 138, height: 20)
            volSl.isEnabled = (s.keySoundProfile != 0 || s.purrMode != 0)
            card.addSubview(volSl)
            keySoundSlider = volSl

            let volVal = NSTextField(labelWithString: "\(initialVol)%")
            volVal.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
            volVal.textColor = KuroUITheme.secondaryInk
            volVal.alignment = .right
            volVal.frame = NSRect(x: 422, y: r9 + 10, width: 42, height: 18)
            card.addSubview(volVal)
            keySoundValLabel = volVal

        } else if activeTab == 1 {
            // MARK: Tab 1 — Core Interaction & System Card (7 rows) + Progressive Disclosure Details Card
            let rowH: CGFloat = 43.5
            let topCardH: CGFloat = 7 * rowH + 6 // 310.5pt
            let card = SettingsCardView(frame: NSRect(x: padX, y: cardY, width: cardW, height: topCardH))
            root.addSubview(card)

            // Row 0: Auto Headphones | Always Hunt
            let r0: CGFloat = 3
            card.addSubview(makeLabel(tr("听歌自动戴耳机", "Music Headphones", "Наушники под музыку"), x: 16, yPos: r0, rowH: rowH, width: 174))
            let hpSw = makeSwitch(s.autoHeadphonesOnMusic, action: #selector(onToggleAutoHeadphones), x: 194, yPos: r0, rowH: rowH)
            card.addSubview(hpSw)
            autoHeadphonesSwitch = hpSw
            addMidDivider(in: card, yPos: r0, rowH: rowH)
            card.addSubview(makeLabel(tr("始终狩猎姿态", "Always Hunt Pose", "Поза охоты"), x: 252, yPos: r0, rowH: rowH, width: 170))
            let huntSw = makeSwitch(s.alwaysHunt, action: #selector(onToggleAlwaysHunt), x: 428, yPos: r0, rowH: rowH)
            card.addSubview(huntSw)
            alwaysHuntSwitch = huntSw
            addRowDivider(in: card, yPos: r0 + rowH)

            // Row 1: Gamepad Mode
            let r1 = r0 + rowH
            card.addSubview(makeLabel(tr("手柄模式", "Gamepad", "Геймпад"), yPos: r1, rowH: rowH, width: 88))
            let gamepad = NSPopUpButton(frame: NSRect(x: 110, y: r1 + 9.5, width: 354, height: 24), pullsDown: false)
            gamepad.addItems(withTitles: [
                tr("自动询问", "Ask Automatically", "Спрашивать при подключении"),
                "Xbox",
                "PlayStation",
                "Nintendo Switch",
                tr("关闭手柄模式", "Off", "Выключено")
            ])
            gamepad.selectItem(at: max(0, min(4, s.gamepadMode)))
            gamepad.target = self
            gamepad.action = #selector(onGamepadModeSelected(_:))
            card.addSubview(gamepad)
            gamepadPopup = gamepad
            addRowDivider(in: card, yPos: r1 + rowH)

            // Row 2: Tablet | Trackpad
            let r2 = r0 + rowH * 2
            card.addSubview(makeLabel(tr("数位板", "Tablet", "Планш."), x: 16, yPos: r2, rowH: rowH, width: 56))
            let tabP = NSPopUpButton(frame: NSRect(x: 74, y: r2 + 9.5, width: 158, height: 24), pullsDown: false)
            tabP.addItems(withTitles: [
                tr("自动检测", "Auto-Detect", "Авто"),
                tr("始终数位板", "Always Tablet", "Всегда планшет"),
                tr("始终鼠标", "Always Mouse", "Всегда мышь")
            ])
            tabP.selectItem(at: max(0, min(2, s.tabletMode)))
            tabP.target = self
            tabP.action = #selector(onTabletSelected)
            card.addSubview(tabP)
            tabletPopup = tabP
            addMidDivider(in: card, yPos: r2, rowH: rowH)
            card.addSubview(makeLabel(tr("触控板", "Trackpad", "Трекп."), x: 248, yPos: r2, rowH: rowH, width: 62))
            let padP = NSPopUpButton(frame: NSRect(x: 312, y: r2 + 9.5, width: 152, height: 24), pullsDown: false)
            padP.addItems(withTitles: [
                tr("自动检测", "Auto-Detect", "Авто"),
                tr("始终触控板", "Always Trackpad", "Всегда трекпад"),
                tr("始终鼠标", "Always Mouse", "Всегда мышь")
            ])
            padP.selectItem(at: max(0, min(2, s.trackpadMode)))
            padP.target = self
            padP.action = #selector(onTrackpadSelected)
            card.addSubview(padP)
            trackpadPopup = padP
            addRowDivider(in: card, yPos: r2 + rowH)

            // Row 3: Over Fullscreen | Auto-Hide Fullscreen
            let r3 = r0 + rowH * 3
            card.addSubview(makeLabel(tr("全屏上方置顶", "Over Fullscreen", "Поверх полн. экрана"), x: 16, yPos: r3, rowH: rowH, width: 174))
            let fsSw = makeSwitch(s.fullScreenOverlay, action: #selector(onToggleFullscreenOverlay), x: 194, yPos: r3, rowH: rowH)
            card.addSubview(fsSw)
            fullscreenOverlaySwitch = fsSw
            addMidDivider(in: card, yPos: r3, rowH: rowH)
            card.addSubview(makeLabel(tr("全屏自动隐藏", "Auto-Hide Fullscreen", "Скрывать в полн."), x: 252, yPos: r3, rowH: rowH, width: 170))
            let ahSw = makeSwitch(s.autoHideFullscreen, action: #selector(onToggleAutoHide), x: 428, yPos: r3, rowH: rowH)
            card.addSubview(ahSw)
            autoHideSwitch = ahSw
            addRowDivider(in: card, yPos: r3 + rowH)

            // Row 4: Click-Through | Launch at Login
            let r4 = r0 + rowH * 4
            card.addSubview(makeLabel(tr("鼠标穿透 (⌥拖动)", "Click-Through (⌥)", "Пропуск кликов (⌥)"), x: 16, yPos: r4, rowH: rowH, width: 174))
            let ctSw = makeSwitch(s.fullClickThrough, action: #selector(onToggleClickThrough), x: 194, yPos: r4, rowH: rowH)
            card.addSubview(ctSw)
            clickThroughSwitch = ctSw
            addMidDivider(in: card, yPos: r4, rowH: rowH)
            card.addSubview(makeLabel(tr("开机自动启动", "Launch at Login", "Автозапуск"), x: 252, yPos: r4, rowH: rowH, width: 170))
            let asSw = makeSwitch(getAutoStart?() ?? false, action: #selector(onToggleAutoStart), x: 428, yPos: r4, rowH: rowH)
            card.addSubview(asSw)
            autoStartSwitch = asSw
            addRowDivider(in: card, yPos: r4 + rowH)

            // Row 5: OBS Capture + Hide Desktop
            let r5 = r0 + rowH * 5
            card.addSubview(makeLabel(tr("OBS 捕获", "OBS Capture", "Захват OBS"), yPos: r5, rowH: rowH, width: 88))
            let obsP = NSPopUpButton(frame: NSRect(x: 110, y: r5 + 9.5, width: 196, height: 24), pullsDown: false)
            obsP.addItems(withTitles: [
                tr("关闭（正常悬浮）", "Off (Normal)", "Выкл. (обычно)"),
                tr("OBS 透明窗口", "Transparent Window", "Прозрачное окно"),
                tr("OBS 绿幕 (#00FF00)", "Green Screen (#00FF00)", "Хромакей (#00FF00)")
            ])
            obsP.selectItem(at: max(0, min(2, s.obsCaptureMode)))
            obsP.target = self
            obsP.action = #selector(onOBSSelected)
            card.addSubview(obsP)
            obsPopup = obsP

            let hideLbl = NSTextField(labelWithString: tr("隐藏桌面小猫", "Hide Desktop", "Скрыть на столе"))
            hideLbl.font = .systemFont(ofSize: 12, weight: .regular)
            hideLbl.textColor = KuroUITheme.secondaryInk
            hideLbl.alignment = .right
            hideLbl.lineBreakMode = .byTruncatingTail
            hideLbl.frame = NSRect(x: 312, y: r5 + 13, width: 110, height: 17)
            card.addSubview(hideLbl)
            let ohSw = makeSwitch(s.obsHideDesktop, action: #selector(onToggleOBSHide), x: 428, yPos: r5, rowH: rowH)
            ohSw.isEnabled = (s.obsCaptureMode > 0)
            card.addSubview(ohSw)
            obsHideSwitch = ohSw
            addRowDivider(in: card, yPos: r5 + rowH)

            // Row 6: Language
            let r6 = r0 + rowH * 6
            card.addSubview(makeLabel("语言 / Language / Язык", yPos: r6, rowH: rowH, width: 190))
            let lgSeg = NSSegmentedControl(labels: ["简体中文", "English", "Русский"], trackingMode: .selectOne, target: self, action: #selector(onLangChanged))
            lgSeg.selectedSegment = AppLanguage.allCases.firstIndex(of: s.appLanguage) ?? 0
            lgSeg.frame = NSRect(x: cardW - 16 - 230, y: r6 + 9.5, width: 230, height: 24)
            card.addSubview(lgSeg)
            langSeg = lgSeg

            // MARK: Progressive Disclosure Card — Animation & Bubble Detail Toggles
            let discY: CGFloat = cardY + topCardH + 10
            let headerH: CGFloat = 54
            let discH: CGFloat = detailsExpanded ? (headerH + detailExpandedExtraH) : headerH
            let discCard = SettingsCardView(frame: NSRect(x: padX, y: discY, width: cardW, height: discH))
            root.addSubview(discCard)

            let discHeader = KuroDisclosureHeaderView(frame: NSRect(x: 0, y: 0, width: cardW, height: headerH))
            discHeader.isExpanded = detailsExpanded
            discHeader.title = tr("动作与气泡细节微调", "Animation & Bubble Details", "Детали анимации и подсказок")
            discHeader.subtitle = detailsExpanded
                ? tr("点击收起细节开关（所有设置实时生效并保存）", "Click to collapse (all toggles save immediately)", "Нажмите, чтобы свернуть (сохраняется сразу)")
                : tr("气泡字符 · 尾巴打字 · 拎起挣扎 · 快打生气 · 换肤动画 · 摸头互动", "Keycap legends · Tail typing · Scruff drag · Fast-type anger · Swap & pet", "Символы · Хвост · За шкирку · Злость · Смена скина · Поглаживание")
            discHeader.onToggle = { [weak self] in
                guard let self else { return }
                self.detailsExpanded.toggle()
                self.rebuildUI()
            }
            discCard.addSubview(discHeader)

            if detailsExpanded {
                addRowDivider(in: discCard, yPos: headerH)
                let d0: CGFloat = headerH + 4

                // Detail Row 0: Key Badges | Mouse Click Badges (independent!)
                discCard.addSubview(makeLabel(tr("按键提示气泡", "Key Badges", "Пузырьки клавиш"), x: 16, yPos: d0, rowH: detailRowH, width: 174))
                let kbSw = makeSwitch(s.showKeyBadges, action: #selector(onToggleKeyBadges), x: 194, yPos: d0, rowH: detailRowH)
                discCard.addSubview(kbSw)
                keyBadgesSwitch = kbSw
                addMidDivider(in: discCard, yPos: d0, rowH: detailRowH)
                discCard.addSubview(makeLabel(tr("鼠标点击提示", "Mouse Badges", "Клики мыши"), x: 252, yPos: d0, rowH: detailRowH, width: 170))
                let mbSw = makeSwitch(s.showMouseBadges, action: #selector(onToggleMouseBadges), x: 428, yPos: d0, rowH: detailRowH)
                discCard.addSubview(mbSw)
                mouseBadgesSwitch = mbSw
                addRowDivider(in: discCard, yPos: d0 + detailRowH)

                // Detail Row 1: Show Keycap Legends | Skin Swap Animation
                let d1 = d0 + detailRowH
                discCard.addSubview(makeLabel(tr("显示键盘字符", "Keycap Legends", "Символы клавиш"), x: 16, yPos: d1, rowH: detailRowH, width: 174))
                let legSw = makeSwitch(s.showKeyLegends, action: #selector(onToggleLegends), x: 194, yPos: d1, rowH: detailRowH)
                discCard.addSubview(legSw)
                legendsSwitch = legSw
                addMidDivider(in: discCard, yPos: d1, rowH: detailRowH)
                discCard.addSubview(makeLabel(tr("换肤顶头动画", "Skin Swap Anim", "Смена скина"), x: 252, yPos: d1, rowH: detailRowH, width: 170))
                let swSw = makeSwitch(s.skinSwapAnimation, action: #selector(onToggleSkinSwap), x: 428, yPos: d1, rowH: detailRowH)
                discCard.addSubview(swSw)
                skinSwapSwitch = swSw
                addRowDivider(in: discCard, yPos: d1 + detailRowH)

                // Detail Row 2: Multi-Key Typing Style (Hind Foot + Tail / Foot Only / Tail Only / Two Front Paws Only)
                let d2 = d0 + detailRowH * 2
                discCard.addSubview(makeLabel(tr("多键打字方式", "Multi-Key Typing", "Многоклавишный"), yPos: d2, rowH: detailRowH, width: 110))
                let limbP = NSPopUpButton(frame: NSRect(x: 128, y: d2 + 6.5, width: 336, height: 24), pullsDown: false)
                limbP.addItems(withTitles: [
                    tr("后脚 + 尾巴（3键后脚 / 4键尾巴）", "Hind Foot + Tail (3-Key / 4-Key)", "Задняя лапа + хвост (3 / 4 клавиши)"),
                    tr("仅后脚打字（关闭尾巴打字）", "Hind Foot Only (No Tail)", "Только задняя лапа (без хвоста)"),
                    tr("仅尾巴打字", "Tail Typing Only", "Только хвост"),
                    tr("仅两只前爪打字（关闭后脚与尾巴）", "Two Front Paws Only", "Только две передние лапы")
                ])
                let limbIdx: Int = s.footEasterEgg && s.tailEasterEgg ? 0 : (s.footEasterEgg ? 1 : (s.tailEasterEgg ? 2 : 3))
                limbP.selectItem(at: limbIdx)
                limbP.target = self
                limbP.action = #selector(onTypingLimbSelected)
                discCard.addSubview(limbP)
                typingLimbPopup = limbP
                addRowDivider(in: discCard, yPos: d2 + detailRowH)

                // Detail Row 3: Scruff-Drag Struggle Animation | Fast-Typing Angry Expression
                let d3 = d0 + detailRowH * 3
                discCard.addSubview(makeLabel(tr("拎起挣扎动画", "Scruff Lift Anim", "Аним. за шкирку"), x: 16, yPos: d3, rowH: detailRowH, width: 174))
                let drSw = makeSwitch(s.enableDragAnimation, action: #selector(onToggleDragAnim), x: 194, yPos: d3, rowH: detailRowH)
                discCard.addSubview(drSw)
                dragAnimSwitch = drSw
                addMidDivider(in: discCard, yPos: d3, rowH: detailRowH)
                discCard.addSubview(makeLabel(tr("快打生气表情", "Fast-Type Anger", "Злость при наборе"), x: 252, yPos: d3, rowH: detailRowH, width: 170))
                let angSw = makeSwitch(s.enableAnger, action: #selector(onToggleAnger), x: 428, yPos: d3, rowH: detailRowH)
                discCard.addSubview(angSw)
                angerSwitch = angSw
                addRowDivider(in: discCard, yPos: d3 + detailRowH)

                // Detail Row 4: Head Petting Interaction
                let d4 = d0 + detailRowH * 4
                discCard.addSubview(makeLabel(tr("摸头互动反应（抚摸头部眯眼呼噜）", "Head Petting Reaction", "Реакция на поглаживание головы"), x: 16, yPos: d4, rowH: detailRowH, width: 390))
                let petSw = makeSwitch(s.petInteraction, action: #selector(onTogglePetInteraction), x: 428, yPos: d4, rowH: detailRowH)
                discCard.addSubview(petSw)
                petInteractionSwitch = petSw
            }

        } else {
            // MARK: Tab 2 — Support Author (Warm, restrained native card with embedded WeChat Reward QR)
            let cardH: CGFloat = 382
            let card = SettingsCardView(frame: NSRect(x: padX, y: cardY, width: cardW, height: cardH))
            root.addSubview(card)

            let heading = NSTextField(labelWithString: tr("感谢喜欢 KuroCat 🐾", "Thank you for loving KuroCat 🐾", "Спасибо за любовь к KuroCat 🐾"))
            heading.font = .systemFont(ofSize: 16, weight: .semibold)
            heading.textColor = KuroUITheme.ink
            heading.alignment = .center
            heading.frame = NSRect(x: 20, y: 14, width: cardW - 40, height: 22)
            card.addSubview(heading)

            let note = NSTextField(wrappingLabelWithString: tr(
                "KuroCat 完全免费开源、无广告、零隐私收集。如果这只小猫陪伴了你的日常工作、学习与直播，欢迎微信扫码请作者喝杯咖啡，助力持续维护更新 ☕",
                "KuroCat is free, open-source, ad-free, and zero-telemetry. If this little cat keeps you company during work, study, or streams, scan with WeChat to buy the author a coffee ☕",
                "KuroCat полностью бесплатен, с открытым исходным кодом и без телеметрии. Если котёнок радует вас во время работы или стримов, поддержите автора через WeChat ☕"
            ))
            note.font = .systemFont(ofSize: 11.5)
            note.textColor = KuroUITheme.secondaryInk
            note.alignment = .center
            note.frame = NSRect(x: 28, y: 39, width: cardW - 56, height: 42)
            card.addSubview(note)

            // Crisp pure-white rounded frame so QR stays 100% scannable even in macOS Dark Mode
            let qrFrameW: CGFloat = 240
            let qrFrameH: CGFloat = 258
            let qrFrame = NSView(frame: NSRect(x: (cardW - qrFrameW) * 0.5, y: 86, width: qrFrameW, height: qrFrameH))
            qrFrame.wantsLayer = true
            qrFrame.layer?.backgroundColor = NSColor.white.cgColor
            qrFrame.layer?.cornerRadius = 14
            qrFrame.layer?.borderWidth = 1
            qrFrame.layer?.borderColor = NSColor(srgbRed: 0.89, green: 0.89, blue: 0.91, alpha: 1).cgColor
            qrFrame.layer?.masksToBounds = true
            card.addSubview(qrFrame)

            if let qrImg = RewardQrPng.image {
                let imgView = NSImageView(frame: NSRect(x: 6, y: 5, width: qrFrameW - 12, height: qrFrameH - 10))
                imgView.image = qrImg
                imgView.imageScaling = .scaleProportionallyUpOrDown
                qrFrame.addSubview(imgView)
            }

            let caption = NSTextField(labelWithString: tr(
                "打开微信扫一扫赞赏 · 也欢迎去 GitHub 点颗 ⭐ Star",
                "Scan with WeChat · Stars on GitHub are also warmly appreciated ⭐",
                "Сканируйте в WeChat · Будем рады звёздочке на GitHub ⭐"
            ))
            caption.font = .systemFont(ofSize: 11)
            caption.textColor = KuroUITheme.secondaryInk
            caption.alignment = .center
            caption.frame = NSRect(x: 20, y: 352, width: cardW - 40, height: 18)
            card.addSubview(caption)
        }

        // MARK: Fixed Footer Bar (always visible across all 3 tabs)
        let footerLine = NSView(frame: NSRect(x: padX, y: winH - 48, width: cardW, height: 1))
        footerLine.wantsLayer = true
        footerLine.layer?.backgroundColor = KuroUITheme.divider.cgColor
        root.addSubview(footerLine)

        let footerY: CGFloat = winH - 38
        let footerH: CGFloat = 28
        var linkX: CGFloat = padX
        let links: [(String, Selector)] = [
            (tr("官网", "Website", "Сайт"), #selector(onTapOpenWebsite)),
            (tr("皮肤工坊", "Workshop", "Мастерская"), #selector(onTapOpenSkinWorkshop)),
            (tr("GitHub ⭐", "GitHub ⭐", "GitHub ⭐"), #selector(onTapOpenGitHub)),
            (tr("皮肤目录", "Skins Folder", "Папка скинов"), #selector(onTapOpenSkinsFolder))
        ]
        for (idx, item) in links.enumerated() {
            let (btn, w) = makeLinkBtn(item.0, action: item.1, x: linkX, y: footerY, height: footerH)
            root.addSubview(btn)
            linkX += w + (idx + 1 < links.count ? 8 : 0)
        }

        let importFooterBtn = makeBtn(
            tr("导入皮肤…", "Import Skin…", "Импорт скина…"),
            variant: .primary,
            action: #selector(onTapImportSkinFiles),
            frame: NSRect(x: winW - padX - 122, y: footerY, width: 122, height: footerH),
            fontSize: 12
        )
        root.addSubview(importFooterBtn)

        win.contentView = root
    }

    @objc private func onSkinSelected() {
        guard let popup = skinPopup else { return }
        let idx = popup.indexOfSelectedItem
        guard idx >= 0 && idx < skinIds.count else { return }
        let token = skinIds[idx]
        if token.hasPrefix("custom:") {
            CatSettings.shared.overrideSkinIris = false
            CatSettings.shared.customSkin = String(token.dropFirst(7))
        } else if token.hasPrefix("coat:"), let coat = CatCoatTheme(rawValue: String(token.dropFirst(5))) {
            CatSettings.shared.overrideSkinIris = false
            CatSettings.shared.customSkin = ""
            CatSettings.shared.coatTheme = coat
            switch coat {
            case .classicBlack: CatSettings.shared.eyeTheme = .neonChartreuse
            case .siamese: CatSettings.shared.eyeTheme = .siameseBlue
            case .shorthair: CatSettings.shared.eyeTheme = .referenceHazel
            case .orangeWhite: CatSettings.shared.eyeTheme = .warmAmber
            }
            if let eIdx = EyeColorTheme.allCases.firstIndex(of: CatSettings.shared.eyeTheme) {
                eyePopup?.selectItem(at: eIdx)
            }
        }
        onSettingsChanged?()
        rebuildUI()
    }

    @objc private func onTapDeleteSkin() {
        let id = CatSettings.shared.customSkin
        guard !id.isEmpty else { return }
        onDeleteSkin?(id)
    }

    @objc private func onTapBatchManageSkins() {
        guard let win = window else { return }
        let sheet = SkinBatchSheetController()
        sheet.onBatchDelete = { [weak self] ids in
            self?.onBatchDeleteSkins?(ids) ?? false
        }
        sheet.onDismiss = { [weak self] in
            self?.batchSheet = nil
            self?.rebuildUI()
        }
        batchSheet = sheet
        sheet.presentAsSheet(on: win)
    }

    @objc private func onEyeSelected() {
        guard let popup = eyePopup else { return }
        let idx = popup.indexOfSelectedItem
        guard idx >= 0 && idx < EyeColorTheme.allCases.count else { return }
        CatSettings.shared.overrideSkinIris = true
        CatSettings.shared.eyeTheme = EyeColorTheme.allCases[idx]
        onSettingsChanged?()
        rebuildUI()
    }

    @objc private func onKBSelected() {
        guard let popup = kbPopup else { return }
        let idx = popup.indexOfSelectedItem
        guard idx >= 0 && idx < kbIds.count else { return }
        let token = kbIds[idx]
        if token.hasPrefix("custom:") {
            CatSettings.shared.customKeyboard = String(token.dropFirst(7))
        } else if token.hasPrefix("theme:"), let kb = KeyboardTheme(rawValue: String(token.dropFirst(6))) {
            CatSettings.shared.customKeyboard = ""
            CatSettings.shared.keyboardTheme = kb
        }
        onSettingsChanged?()
        rebuildUI()
    }

    @objc private func onTapImportKB() { onImportKeyboardSkin?() }

    @objc private func onTapDeleteKB() {
        let id = CatSettings.shared.customKeyboard
        guard !id.isEmpty else { return }
        onDeleteKeyboardSkin?(id)
    }

    @objc private func onToggleMarquee() {
        let on = (marqueeSwitch?.isOn == true)
        CatSettings.shared.keyboardMarquee = on
        marqueeModePopup?.isEnabled = on
        marqueeModePopup?.alphaValue = on ? 1.0 : 0.48
        onSettingsChanged?()
    }

    @objc private func onMarqueeModeSelected() {
        guard let popup = marqueeModePopup else { return }
        let idx = popup.indexOfSelectedItem
        guard idx >= 0 && idx < KeyboardMarqueeMode.allCases.count else { return }
        CatSettings.shared.marqueeMode = KeyboardMarqueeMode.allCases[idx]
        onSettingsChanged?()
    }

    @objc private func onToggleWhiteOutline() {
        let on = (whiteOutlineSwitch?.isOn == true)
        CatSettings.shared.whiteOutline = on
        for sw in outlineSwatches { sw.isEnabled = on }
        if !on { outlineColorWell?.deactivate() }
        outlineColorWell?.isEnabled = on
        outlineColorWell?.alphaValue = on ? 1.0 : 0.35
        onSettingsChanged?()
    }

    private func selectOutlineColor(_ hex: String) {
        let norm = OutlineColor.normalizeHex(hex)
        CatSettings.shared.outlineColor = norm
        for sw in outlineSwatches { sw.isSelected = (sw.hex == norm) }
        outlineColorWell?.color = OutlineColor.nsColor(norm, alpha: 1.0)
        onSettingsChanged?()
    }

    @objc private func onOutlineColorWellChanged(_ sender: Any?) {
        guard let well = sender as? NSColorWell, well === outlineColorWell, well.isEnabled else { return }
        let norm = OutlineColor.hexString(from: well.color)
        CatSettings.shared.outlineColor = norm
        for sw in outlineSwatches { sw.isSelected = (sw.hex == norm) }
        onSettingsChanged?()
    }

    @objc private func onScaleSliderChanged() {
        guard let sl = scaleSlider else { return }
        let sc = CGFloat(sl.doubleValue)
        scaleValLabel?.stringValue = "\(Int((sc * 100).rounded()))%"
        onScaleChanged?(sc)
    }

    @objc private func onTapResetPose() {
        CatSettings.shared.rotationDeg = 0
        CatSettings.shared.flipHorizontal = false
        UserDefaults.standard.synchronize()
        onResetPoseAndPosition?()
        rebuildUI()
    }

    @objc private func onRotationChanged() {
        guard let sl = rotSlider else { return }
        var deg = CGFloat(sl.doubleValue)
        for snap in [-180.0, -90.0, 0.0, 90.0, 180.0] as [CGFloat] {
            if abs(deg - snap) < 4.0 { deg = snap; break }
        }
        CatSettings.shared.rotationDeg = deg
        rotValLabel?.stringValue = "\(Int(deg.rounded()))°"
        onSettingsChanged?()
    }

    @objc private func onResetRotation() {
        CatSettings.shared.rotationDeg = 0
        rotSlider?.doubleValue = 0
        rotValLabel?.stringValue = "0°"
        UserDefaults.standard.synchronize()
        onSettingsChanged?()
    }

    @objc private func onToggleFlip() {
        CatSettings.shared.flipHorizontal = (flipSwitch?.isOn == true)
        UserDefaults.standard.synchronize()
        onSettingsChanged?()
    }

    @objc private func onToggleLevelKeyboard() {
        CatSettings.shared.levelKeyboard = (levelKeyboardSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onKeySoundSelected() {
        let idx = max(0, min(4, keySoundPopup?.indexOfSelectedItem ?? 0))
        CatSettings.shared.keySoundProfile = idx
        keySoundSlider?.isEnabled = (idx != 0 || CatSettings.shared.purrMode != 0)
        KeySoundEngine.shared.configure(profile: idx, volume: CatSettings.shared.keySoundVolume)
        if idx != 0 {
            keySoundSlider?.doubleValue = Double(CatSettings.shared.keySoundVolume)
            keySoundValLabel?.stringValue = "\(CatSettings.shared.keySoundVolume)%"
            KeySoundEngine.shared.preview()
        }
        onSettingsChanged?()
    }

    @objc private func onPurrSelected() {
        let idx = max(0, min(2, purrPopup?.indexOfSelectedItem ?? 0))
        CatSettings.shared.purrMode = idx
        keySoundSlider?.isEnabled = (CatSettings.shared.keySoundProfile != 0 || idx != 0)
        KeySoundEngine.shared.configurePurr(mode: idx, volume: CatSettings.shared.purrVolume)
        if idx != 0 {
            if CatSettings.shared.keySoundProfile == 0 {
                keySoundSlider?.doubleValue = Double(CatSettings.shared.purrVolume)
                keySoundValLabel?.stringValue = "\(CatSettings.shared.purrVolume)%"
            }
            KeySoundEngine.shared.previewPurr()
        }
        onSettingsChanged?()
    }

    @objc private func onKeySoundVolumeChanged() {
        guard let sl = keySoundSlider else { return }
        let vol = Int(sl.doubleValue.rounded())
        CatSettings.shared.keySoundVolume = vol
        CatSettings.shared.purrVolume = vol
        keySoundValLabel?.stringValue = "\(vol)%"
        KeySoundEngine.shared.configure(profile: CatSettings.shared.keySoundProfile, volume: vol)
        KeySoundEngine.shared.configurePurr(mode: CatSettings.shared.purrMode, volume: vol)
        if NSApp.currentEvent?.type == .leftMouseUp {
            if CatSettings.shared.keySoundProfile != 0 {
                KeySoundEngine.shared.preview()
            } else if CatSettings.shared.purrMode != 0 {
                KeySoundEngine.shared.previewPurr()
            }
        }
    }

    @objc private func onToggleAutoHeadphones() {
        CatSettings.shared.autoHeadphonesOnMusic = (autoHeadphonesSwitch?.isOn == true)
    }

    @objc private func onToggleAlwaysHunt() {
        CatSettings.shared.alwaysHunt = (alwaysHuntSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onGamepadModeSelected(_ sender: NSPopUpButton) {
        CatSettings.shared.gamepadMode = max(0, min(4, sender.indexOfSelectedItem))
        onSettingsChanged?()
    }

    @objc private func onTabletSelected() {
        guard let popup = tabletPopup else { return }
        CatSettings.shared.tabletMode = max(0, min(2, popup.indexOfSelectedItem))
        onSettingsChanged?()
    }

    @objc private func onTrackpadSelected() {
        guard let popup = trackpadPopup else { return }
        CatSettings.shared.trackpadMode = max(0, min(2, popup.indexOfSelectedItem))
        onSettingsChanged?()
    }

    @objc private func onToggleFullscreenOverlay() {
        CatSettings.shared.fullScreenOverlay = (fullscreenOverlaySwitch?.isOn == true)
        onApplyWindowLevel?()
    }

    @objc private func onToggleAutoHide() {
        CatSettings.shared.autoHideFullscreen = (autoHideSwitch?.isOn == true)
        onAutoHideChanged?()
    }

    @objc private func onToggleClickThrough() {
        CatSettings.shared.fullClickThrough = (clickThroughSwitch?.isOn == true)
    }

    @objc private func onToggleAutoStart() {
        setAutoStart?(autoStartSwitch?.isOn == true)
    }

    @objc private func onOBSSelected() {
        guard let popup = obsPopup else { return }
        let mode = max(0, min(2, popup.indexOfSelectedItem))
        CatSettings.shared.obsCaptureMode = mode
        if mode == 0 {
            CatSettings.shared.obsHideDesktop = false
            obsHideSwitch?.isOn = false
        }
        obsHideSwitch?.isEnabled = (mode > 0)
        onApplyOBSMode?()
    }

    @objc private func onToggleOBSHide() {
        CatSettings.shared.obsHideDesktop = (obsHideSwitch?.isOn == true)
        onApplyOBSMode?()
    }

    @objc private func onLangChanged() {
        guard let seg = langSeg else { return }
        let langs = AppLanguage.allCases
        CatSettings.shared.language = langs[min(max(seg.selectedSegment, 0), langs.count - 1)].rawValue
        onLanguageChanged?()
        rebuildUI()
    }

    // Detail switches
    @objc private func onToggleKeyBadges() {
        CatSettings.shared.showKeyBadges = (keyBadgesSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onToggleMouseBadges() {
        CatSettings.shared.showMouseBadges = (mouseBadgesSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onToggleLegends() {
        CatSettings.shared.showKeyLegends = (legendsSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onToggleSkinSwap() {
        CatSettings.shared.skinSwapAnimation = (skinSwapSwitch?.isOn == true)
        UserDefaults.standard.synchronize()
        onSettingsChanged?()
    }

    @objc private func onTypingLimbSelected() {
        guard let popup = typingLimbPopup else { return }
        let idx = popup.indexOfSelectedItem
        CatSettings.shared.footEasterEgg = (idx == 0 || idx == 1)
        CatSettings.shared.tailEasterEgg = (idx == 0 || idx == 2)
        onSettingsChanged?()
    }

    @objc private func onToggleDragAnim() {
        CatSettings.shared.enableDragAnimation = (dragAnimSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onToggleAnger() {
        CatSettings.shared.enableAnger = (angerSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onTogglePetInteraction() {
        CatSettings.shared.petInteraction = (petInteractionSwitch?.isOn == true)
        onSettingsChanged?()
    }

    @objc private func onTapImportSkinFiles() { onImportSkinFiles?() }
    @objc private func onTapOpenSkinsFolder() { onOpenSkinsFolder?() }
    @objc private func onTapOpenSkinWorkshop() { onOpenSkinWorkshop?() }
    @objc private func onTapOpenWebsite() { onOpenWebsite?() }
    @objc private func onTapOpenGitHub() { onOpenGitHub?() }
}
