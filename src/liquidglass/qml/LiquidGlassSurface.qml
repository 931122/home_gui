import QtQuick

Item {
    id: root

    // ============================================================
    // 公开属性 (Public API - 对标 Android Liquid Glass 2.0 / VisionOS)
    // ============================================================

    // 材质变体定义
    enum MaterialVariant {
        Regular = 0, // 强调可读性，深邃高斯磨砂与微晶吸光基底 (Apple Material Regular)
        Clear   = 1  // 强调极致高透、纯净冰晶、强透镜压缩折射与光谱色散 (Apple Material Clear)
    }

    property int materialVariant: LiquidGlassSurface.MaterialVariant.Regular

    // 背景捕获源
    property Item backgroundSource: null

    // 核心透镜与材质参数
    property real baseOpacity: materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 0.30 : 0.46
    property color tintColor: Qt.rgba(1.0, 1.0, 1.0, 0.12)
    property real tintStrength: materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 0.15 : 0.28
    property real noiseAmount: 0.016
    property real distortionStrength: 0.015
    property real highlightIntensity: 0.85
    property real edgeFresnelPower: 2.2
    property color edgeHighlightColor: Qt.rgba(1.0, 1.0, 1.0, 0.95)
    property real cornerRadius: 14
    property real elevation: 0
    property color shadowColor: Qt.rgba(0, 0, 0, 0.3)

    // 纯净无色散（杜绝任何彩虹杂色边缘）
    property real dispersion: 0.0
    property real refractionHeight: materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 38 : 27
    property real bevelWidth: 18
    property real refractionFalloff: 2.0
    property bool refractionNoFold: false
    property bool refractionOutward: false
    property bool adaptiveLensScale: true
    property real blurAmount: materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 0.42 : 0.82
    property real saturation: 1.18
    property real aberrationIntensity: 1.0
    property bool edgeHighlightEnabled: true
    property real edgeHighlightWidth: 1.5
    property real edgeHighlightOpacity: 1.0
    property bool overlayRimEnabled: true
    property bool backdropBlurEnabled: true
    property bool sensorHighlightEnabled: true
    property bool adaptiveTint: true
    property int downsampleScale: 2
    property string accessibilityMode: "AUTO"
    property bool enableDynamicBackground: true

    // 🌫️ 滚动边缘渐进模糊 (Progressive Blur)
    // 0: 全局均匀, 1: 顶部渐进 (从 top 模糊渐变到 bottom 清晰), 2: 底部渐进
    property int progressiveMode: 0

    // 💡 传感器与倾斜高光 (Sensor / Tilt Vector)
    // 可外接陀螺仪/加速度计，或随触摸/指针倾斜
    property vector2d tilt: Qt.vector2d(0.0, 0.0)
    property vector2d interactionTilt: Qt.vector2d(0.0, 0.0)
    property bool pointerTrackingEnabled: false

    // 🫧 液态融合 (Metaball smin 双玻璃形状黏连合并)
    property vector2d secondaryPos: Qt.vector2d(0, 0)
    property vector2d secondarySize: Qt.vector2d(0, 0)
    property real secondaryRadius: 0
    property real secondaryActive: 0.0
    property real sminFactor: 18.0

    // 👆 按压液态凸起/凹陷幅度
    property real pressBulge: 1.0

    // 🌓 亮度与背景感知 (Luminance Sensing with 0.60 / 0.45 Hysteresis)
    // 0.0 ~ 1.0: 供上层容器或文字图标自适应深浅色反色
    readonly property real detectedLuminance: _calcLuminance
    property bool _isDarkHysteresis: true
    readonly property bool isDarkBackground: _isDarkHysteresis

    onDetectedLuminanceChanged: {
        // 双阈值滞回：高于 0.60 判定为亮色底，低于 0.45 判定为暗色底，中间保持状态防闪烁
        if (detectedLuminance >= 0.60) {
            _isDarkHysteresis = false
        } else if (detectedLuminance <= 0.45) {
            _isDarkHysteresis = true
        }
    }

    // ♿ 无障碍降级与节能模式 (Accessibility / Battery Saver Fallback)
    // 在高对比度或极端低功耗嵌入式平台（如 Linuxfb 单色屏）上退化为原生扁平矩形；移动端（Android/iOS）拥有高性能 GPU，默认始终呈现完整液态玻璃
    readonly property bool isMobilePlatform: Qt.platform.os === "android" || Qt.platform.os === "ios" || (typeof Theme !== "undefined" && Theme && Theme.isMobilePlatform)

    property bool accessibleFallback: accessibilityMode === "FORCE_OPAQUE"
                                      || (accessibilityMode === "AUTO"
                                          && !isMobilePlatform
                                          && ((typeof glassRuntime !== "undefined" && glassRuntime.accessibilityFallback)
                                              || (typeof globalState !== "undefined" && globalState.reducedEffects)))

    // 交互状态追踪
    property bool hovered: false
    property bool pressed: false
    property point pointerPosition: Qt.point(width / 2, height / 2)
    property real scrollSync: 0
    // 0 disables body magnification; values near 0.6 produce the broad lens look.
    property real lensMagnification: materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 0.52 : 0.0

    // 内容插槽
    default property alias content: contentContainer.data

    // 内部计算状态
    property real _effectiveHighlight: highlightIntensity
    property real _effectiveDistortion: distortionStrength

    readonly property point _normalizedPointer: Qt.point(
        pointerPosition.x / Math.max(width, 1),
        pointerPosition.y / Math.max(height, 1)
    )

    // 根据背景染色粗略计算的明度（着色器内部有精确逐像素感知）
    readonly property real _calcLuminance: typeof glassRuntime !== "undefined"
                                             ? glassRuntime.backdropLuminance
                                             : (0.2126 * tintColor.r + 0.7152 * tintColor.g + 0.0722 * tintColor.b)
    readonly property Item _effectiveBackgroundSource: backgroundSource
                                                         ? backgroundSource
                                                         : (typeof glassRuntime !== "undefined" ? glassRuntime.backdropSource : null)
    readonly property real _capturePadding: Math.max(0, refractionHeight) + Math.max(4, bevelWidth)

    onHoveredChanged: updateEffectiveValues()
    onPressedChanged: updateEffectiveValues()
    onHighlightIntensityChanged: updateEffectiveValues()
    onDistortionStrengthChanged: updateEffectiveValues()

    HoverHandler {
        id: pointerTracker
        enabled: root.pointerTrackingEnabled
        onHoveredChanged: {
            root.hovered = hovered
            if (!hovered) {
                root.interactionTilt = Qt.vector2d(0, 0)
            }
        }
        onPointChanged: {
            root.pointerPosition = point.position
            root.interactionTilt = Qt.vector2d(
                (point.position.x / Math.max(root.width, 1) - 0.5) * 2.0,
                (point.position.y / Math.max(root.height, 1) - 0.5) * 2.0
            )
        }
    }

    TapHandler {
        enabled: root.pointerTrackingEnabled
        onPressedChanged: root.pressed = pressed
        onPointChanged: root.pointerPosition = point.position
    }

    // 💧 水滴流体触控折射开关 (Fluid Touch Refraction)
    // true: 开启苹果水滴流体折射。按压时前景（图标、文字）与背景均产生物理弯月面凹陷、表面张力环形波纹与光谱色散。
    // false: 经典微晶玻璃。前景内容以标准 QML 直出渲染（零离屏纹理与零 Shader 混合开销），背景保持静止透镜质感。
    property bool fluidTouchRefraction: true

    // 仿生流体弹性按压与微光波纹状态追踪 (Organic Fluid Spring Physics)
    property real _fluidPressState: (root.pressed && root.fluidTouchRefraction) ? 1.0 : 0.0
    Behavior on _fluidPressState {
        enabled: typeof glassRuntime === "undefined" || glassRuntime.animationsEnabled
        NumberAnimation {
            duration: root.pressed ? 100 : 280
            easing.type: root.pressed ? Easing.OutQuad : Easing.OutBack
            easing.overshoot: 1.25 // 表面张力回弹超调
        }
    }

    property real _fluidHoverState: root.hovered ? 1.0 : 0.0
    Behavior on _fluidHoverState {
        enabled: typeof glassRuntime === "undefined" || glassRuntime.animationsEnabled
        NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
    }

    // 前景内容捕获（仅在按压触发流体折射形变期间启用离屏捕获，静止时零 FBO 直出渲染）
    property Item foregroundSource: null
    readonly property bool _hasForegroundContent: root.fluidTouchRefraction && ((foregroundSource !== null) || (contentContainer.children.length > 0))
    readonly property bool _activeFluidCapture: root._hasForegroundContent && root._fluidPressState > 0.001 && !root.accessibleFallback
    readonly property Item _effectiveForegroundItem: foregroundSource ? foregroundSource : (contentContainer.children.length > 0 ? contentContainer : null)

    // 内容容器（默认插槽：放入 LiquidGlassSurface 内的子组件）
    Item {
        id: contentContainer
        anchors.fill: parent
        z: root._activeFluidCapture ? 0 : 2
    }

    ShaderEffectSource {
        id: contentCapture
        sourceItem: root._activeFluidCapture && root._effectiveForegroundItem ? root._effectiveForegroundItem : defaultBackdropItem
        hideSource: root._activeFluidCapture
        live: root._activeFluidCapture && root.visible
        smooth: true
        recursive: false
        anchors.fill: parent
        visible: false
    }

    function updateEffectiveValues() {
        var baseHighlight = highlightIntensity
        if (pressed) baseHighlight += 0.20
        else if (hovered) baseHighlight += 0.10
        _effectiveHighlight = baseHighlight

        var baseDistortion = distortionStrength
        if (pressed) baseDistortion += 0.015
        else if (hovered) baseDistortion += 0.005
        _effectiveDistortion = baseDistortion
    }

    Behavior on _effectiveHighlight {
        enabled: typeof glassRuntime === "undefined" || glassRuntime.animationsEnabled
        NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
    }
    Behavior on _effectiveDistortion {
        enabled: typeof glassRuntime === "undefined" || glassRuntime.animationsEnabled
        NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
    }

    // ============================================================
    // 0. ♿ 无障碍降级备用层 (High-Contrast Accessible Mode)
    // ============================================================
    Rectangle {
        id: accessibleBed
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.isDarkBackground ? "#111827" : "#f3f4f6"
        border.width: 1
        border.color: root.isDarkBackground ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12)
        visible: root.accessibleFallback
        z: 0
    }

    // ============================================================
    // 1. 苹果原生微晶实体底板 (Crystal Glass Bed)
    // ============================================================
    Rectangle {
        id: crystalBed
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.tintColor
        opacity: Math.max(0.18, root.baseOpacity)
        visible: !root.accessibleFallback
        z: 0

        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: Qt.rgba(
                    Math.min(1.0, root.tintColor.r * 1.25 + 0.08),
                    Math.min(1.0, root.tintColor.g * 1.25 + 0.08),
                    Math.min(1.0, root.tintColor.b * 1.25 + 0.08),
                    Math.min(1.0, root.tintColor.a * 1.20)
                )
            }
            GradientStop {
                position: 1.0
                color: Qt.rgba(
                    root.tintColor.r * 0.75,
                    root.tintColor.g * 0.75,
                    root.tintColor.b * 0.75,
                    root.tintColor.a * 0.85
                )
            }
        }
    }

    // ============================================================
    // 2. 背景捕获与安全回退纹理 (ShaderEffectSource)
    // ============================================================
    Item {
        id: defaultBackdropItem
        anchors.fill: parent
        visible: false
        Rectangle {
            anchors.fill: parent
            color: "#182638"
        }
    }

    readonly property rect _capturedRect: {
        var _sync = root.scrollSync
        if (!root._effectiveBackgroundSource || !root.visible || root.width <= 0 || root.height <= 0) {
            return Qt.rect(0, 0, 1, 1)
        }
        try {
            var pt = root.mapToItem(root._effectiveBackgroundSource, 0, 0)
            return Qt.rect(pt.x - root._capturePadding,
                           pt.y - root._capturePadding,
                           Math.max(1, root.width + root._capturePadding * 2),
                           Math.max(1, root.height + root._capturePadding * 2))
        } catch(e) {
            return Qt.rect(0, 0, 1, 1)
        }
    }

    readonly property bool _backdropIsAnimated: root._effectiveBackgroundSource
                                                ? (root._effectiveBackgroundSource.enableAuroraMotion === undefined
                                                   ? true
                                                   : Boolean(root._effectiveBackgroundSource.enableAuroraMotion))
                                                : false

    on_CapturedRectChanged: {
        if (!bgCapture.live && root.visible && !root.accessibleFallback && root._effectiveBackgroundSource) {
            bgCapture.scheduleUpdate()
        }
    }
    onVisibleChanged: {
        if (root.visible && !bgCapture.live && !root.accessibleFallback && root._effectiveBackgroundSource) {
            bgCapture.scheduleUpdate()
        }
    }
    Component.onCompleted: {
        if (root.visible && !bgCapture.live && !root.accessibleFallback && root._effectiveBackgroundSource) {
            bgCapture.scheduleUpdate()
        }
    }

    ShaderEffectSource {
        id: bgCapture
        sourceItem: root._effectiveBackgroundSource ? root._effectiveBackgroundSource : defaultBackdropItem
        sourceRect: root._effectiveBackgroundSource ? root._capturedRect : Qt.rect(0, 0, 1, 1)
        textureSize: Qt.size(Math.max(1, Math.round((root.width + root._capturePadding * 2) / Math.max(1, root.downsampleScale))),
                             Math.max(1, Math.round((root.height + root._capturePadding * 2) / Math.max(1, root.downsampleScale))))
        smooth: true
        anchors.fill: parent
        recursive: false
        live: root.enableDynamicBackground && root._backdropIsAnimated && !root.accessibleFallback && root.visible
        visible: false
    }

    // ============================================================
    // 3. Liquid Glass 2.0 纯原生单 Pass 透镜光学着色器 (Qt 6 QSB)
    // 真实 SDF 圆角折射 + 三通道物理色散 + 传感器法线高光 + smin 液态融合 + 双材质
    // ============================================================
    ShaderEffect {
        id: glassShader
        anchors.fill: parent
        visible: !root.accessibleFallback
        z: 1

        property var source: bgCapture
        property var contentSource: contentCapture
        property real hasSource: root._effectiveBackgroundSource ? 1.0 : 0.0

        // Kept in the uniform block for shader layout compatibility. Motion comes
        // from the live backdrop capture and sensor/interaction state.
        property real time: 0.0
        property real opacity_: root.baseOpacity
        property color tint: root.tintColor
        property color edgeColor: root.edgeHighlightColor
        property vector2d pointer: Qt.vector2d(root._normalizedPointer.x, root._normalizedPointer.y)
        property vector2d resolution: Qt.vector2d(Math.max(root.width, 1), Math.max(root.height, 1))
        property real tintStr: root.tintStrength
        property real noise: root.noiseAmount
        property real distortion: root._effectiveDistortion
        property real highlight: root._effectiveHighlight
        property real fresnel: root.edgeFresnelPower
        property real hoverState: root._fluidHoverState
        property real pressState: root._fluidPressState
        property real cornerRadius: root.cornerRadius
        property real lensMagnification: root.lensMagnification
        property real refractionHeight: root.refractionHeight
        property real bevelWidth: root.bevelWidth
        property real refractionFalloff: root.refractionFalloff
        property real refractionNoFold: root.refractionNoFold ? 1.0 : 0.0
        property real refractionOutward: root.refractionOutward ? 1.0 : 0.0
        property real adaptiveLensScale: root.adaptiveLensScale ? 1.0 : 0.0
        property real blurAmount: root.backdropBlurEnabled ? root.blurAmount : 0.0
        property real saturation: root.saturation
        property real aberrationIntensity: root.aberrationIntensity
        property real edgeHighlightEnabled: root.edgeHighlightEnabled ? 1.0 : 0.0
        property real edgeHighlightWidth: root.edgeHighlightWidth
        property real edgeHighlightOpacity: root.edgeHighlightOpacity
        property real sensorHighlightEnabled: root.sensorHighlightEnabled ? 1.0 : 0.0
        property real adaptiveTint: root.adaptiveTint ? 1.0 : 0.0
        property real downsampleScale: root.downsampleScale
        property vector2d capturePadding: Qt.vector2d(root._capturePadding, root._capturePadding)
        property real materialStyle: root.materialVariant === LiquidGlassSurface.MaterialVariant.Clear ? 1.0 : 0.0
        property real dispersion: root.dispersion
        property real progressiveMode: root.progressiveMode
        property vector2d tilt: Qt.vector2d(
            root.tilt.x + root.interactionTilt.x + (typeof glassRuntime !== "undefined" ? glassRuntime.tilt.x : 0),
            root.tilt.y + root.interactionTilt.y + (typeof glassRuntime !== "undefined" ? glassRuntime.tilt.y : 0)
        )
        property vector2d secondaryPos: root.secondaryPos
        property vector2d secondarySize: root.secondarySize
        property real secondaryRadius: root.secondaryRadius
        property real secondaryActive: root.secondaryActive
        property real sminFactor: root.sminFactor
        property real pressBulge: root.pressBulge
        property real hasContent: root._activeFluidCapture ? 1.0 : 0.0
        property real _pad0: 0.0

        vertexShader: "qrc:/qt/qml/HomeGui/LiquidGlass/shaders/liquid_glass_surface.vert.qsb"
        fragmentShader: "qrc:/qt/qml/HomeGui/LiquidGlass/shaders/liquid_glass_surface.frag.qsb"
    }


    // ============================================================
    // 5. 360° 物理全反射微晶描边 (360° Specular Rim)
    // ============================================================
    Rectangle {
        id: maskRect
        anchors.fill: parent
        radius: root.cornerRadius
        color: "transparent"
        border.width: 1
        visible: root.overlayRimEnabled && !root.accessibleFallback
        border.color: root.pressed
                    ? Qt.rgba(1.0, 1.0, 1.0, 0.42) 
                    : (root.hovered ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : Qt.rgba(1.0, 1.0, 1.0, 0.16))
        z: 3
    }
}
