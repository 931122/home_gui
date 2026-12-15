import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HomeGui 1.0

Rectangle {
    id: panel

    property real scaleUnit: 1.0
    property int panelRadius: dp(18)
    property int cardRadius: dp(14)
    property bool fullscreen: false
    property bool isPortrait: false
    property bool audioMuted: true
    property bool _autoUnmutedForTalkback: false

    signal fullscreenToggleRequested()
    signal cameraSwipeRequested(int offset)

    function dp(value) { return Theme.dp(value) }
    function fs(value) { return Theme.fs(value) }

    radius: fullscreen ? 0 : panelRadius
    color: fullscreen ? "black" : Qt.rgba(0.05, 0.09, 0.14, 0.78)
    border.color: fullscreen ? "transparent" : Qt.rgba(1, 1, 1, 0.12)
    border.width: fullscreen ? 0 : 1
    clip: true

    Loader {
        id: videoLoader
        anchors.fill: parent
        anchors.margins: fullscreen ? 0 : 1
        active: appController.videoEnabled
        source: "qrc:/qml/VideoSurface.qml"
    }

    Binding {
        target: videoLoader.item
        property: "audioMuted"
        value: panel.audioMuted
        when: videoLoader.status === Loader.Ready && videoLoader.item !== null
    }

    MouseArea {
        id: gestureArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        property real pressX: 0
        property real pressY: 0
        property double pressTimestamp: 0
        property bool swipeLocked: false
        property real swipeThreshold: panel.dp(88)
        property real verticalTolerance: panel.dp(42)
        property int maxSwipeDuration: 650

        Timer {
            id: swipeCooldownTimer
            interval: 420
            repeat: false
            onTriggered: gestureArea.swipeLocked = false
        }

        onPressed: (mouse) => {
            pressX = mouse.x
            pressY = mouse.y
            pressTimestamp = Date.now()
        }
        onReleased: (mouse) => {
            const dx = mouse.x - pressX
            const dy = mouse.y - pressY
            const elapsed = Date.now() - pressTimestamp
            if (swipeLocked
                    || elapsed > maxSwipeDuration
                    || Math.abs(dx) < swipeThreshold
                    || Math.abs(dy) > verticalTolerance
                    || Math.abs(dx) <= Math.abs(dy) * 1.35) {
                return
            }
            swipeLocked = true
            swipeCooldownTimer.restart()
            panel.cameraSwipeRequested(dx < 0 ? 1 : -1)
        }
        onCanceled: pressTimestamp = 0
        onDoubleClicked: panel.fullscreenToggleRequested()
    }


    // 退出全屏悬浮胶囊（苹果微晶流光玻璃胶囊）
    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: panel.dp(14)
        width: panel.dp(102)
        height: panel.dp(34)
        radius: panel.dp(17)
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: exitFullscreenArea.pressed ? Qt.rgba(0.92, 0.28, 0.28, 0.90) : Qt.rgba(0.14, 0.19, 0.28, 0.88)
            }
            GradientStop {
                position: 1.0
                color: exitFullscreenArea.pressed ? Qt.rgba(0.72, 0.16, 0.20, 0.90) : Qt.rgba(0.06, 0.09, 0.14, 0.88)
            }
        }
        border.color: exitFullscreenArea.pressed ? Qt.rgba(1.0, 0.55, 0.55, 0.85) : Qt.rgba(1.0, 1.0, 1.0, 0.22)
        border.width: 1
        scale: exitFullscreenArea.pressed ? 0.92 : 1.0
        clip: true
        opacity: fullscreen ? 1.0 : 0.0
        visible: opacity > 0.01
        z: 900

        Behavior on scale { NumberAnimation { duration: 90 } }

        RowLayout {
            anchors.centerIn: parent
            spacing: panel.dp(4)
            Image {
                source: "qrc:/icons/close.svg"
                width: panel.dp(12)
                height: panel.dp(12)
                sourceSize: Qt.size(width, height)
                smooth: true
            }
            Text {
                text: qsTr("退出全屏")
                color: "#ffffff"
                font.pixelSize: panel.fs(11)
                font.bold: true
            }
        }

        MouseArea {
            id: exitFullscreenArea
            anchors.fill: parent
            anchors.margins: -panel.dp(6)
            onClicked: panel.fullscreenToggleRequested()
        }
    }

    // 左下角音视频交互按钮组（扬声器监听 + 麦克风语音对讲）
    Row {
        id: mediaActionRow
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: panel.dp(14)
        spacing: panel.dp(8)
        z: 900

        // 摄像头声音开关（默认静音，仅在当前视频流含音轨且平台支持音频输出时显示）
        Rectangle {
            id: audioToggleBtn
            width: panel.dp(36)
            height: panel.dp(36)
            radius: panel.dp(10)
            visible: videoLoader.status === Loader.Ready && videoLoader.item !== null && videoLoader.item.hasAudio
            color: !panel.audioMuted
                   ? (audioToggleArea.pressed ? Qt.rgba(0.14, 0.56, 0.92, 0.88) : Qt.rgba(0.10, 0.44, 0.78, 0.80))
                   : (audioToggleArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
            border.color: !panel.audioMuted ? Qt.rgba(0.45, 0.84, 1.0, 0.65) : Qt.rgba(1.0, 1.0, 1.0, 0.18)
            border.width: 1
            scale: audioToggleArea.pressed ? 0.90 : 1.0

            Behavior on scale { NumberAnimation { duration: 80 } }

            Canvas {
                id: speakerCanvas
                anchors.centerIn: parent
                width: panel.dp(18)
                height: panel.dp(18)
                readonly property bool mutedState: panel.audioMuted
                readonly property color iconColor: !mutedState ? "#ffffff" : "#c8d9e6"
                onMutedStateChanged: requestPaint()
                onIconColorChanged: requestPaint()
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.reset()
                    var w = width
                    var h = height
                    ctx.fillStyle = iconColor
                    ctx.strokeStyle = iconColor
                    ctx.lineWidth = Math.max(1.5, w * 0.10)
                    ctx.lineCap = "round"
                    ctx.lineJoin = "round"

                    // 扬声器主体
                    ctx.beginPath()
                    ctx.moveTo(w * 0.12, h * 0.37)
                    ctx.lineTo(w * 0.34, h * 0.37)
                    ctx.lineTo(w * 0.56, h * 0.18)
                    ctx.lineTo(w * 0.56, h * 0.82)
                    ctx.lineTo(w * 0.34, h * 0.63)
                    ctx.lineTo(w * 0.12, h * 0.63)
                    ctx.closePath()
                    ctx.fill()

                    if (!mutedState) {
                        // 声波弧线
                        ctx.beginPath()
                        ctx.arc(w * 0.56, h * 0.50, w * 0.18, -Math.PI * 0.32, Math.PI * 0.32)
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.arc(w * 0.56, h * 0.50, w * 0.33, -Math.PI * 0.36, Math.PI * 0.36)
                        ctx.stroke()
                    } else {
                        // 静音叉号
                        ctx.beginPath()
                        ctx.moveTo(w * 0.69, h * 0.36)
                        ctx.lineTo(w * 0.90, h * 0.64)
                        ctx.moveTo(w * 0.90, h * 0.36)
                        ctx.lineTo(w * 0.69, h * 0.64)
                        ctx.stroke()
                    }
                }
            }

            MouseArea {
                id: audioToggleArea
                anchors.fill: parent
                anchors.margins: -panel.dp(4)
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    panel._autoUnmutedForTalkback = false
                    panel.audioMuted = !panel.audioMuted
                }
            }
        }

        // 摄像头语音对讲开关（仅在检测到 RTSP Backchannel 或 TP-Link MULTITRANS 对讲能力时显示）
        Rectangle {
            id: talkbackToggleBtn
            width: panel.dp(36)
            height: panel.dp(36)
            radius: panel.dp(10)
            visible: globalState.talkbackAvailable
            color: globalState.talkbackActive
                   ? (talkbackArea.pressed ? Qt.rgba(0.96, 0.28, 0.32, 0.94) : Qt.rgba(0.86, 0.20, 0.24, 0.86))
                   : (talkbackArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
            border.color: globalState.talkbackActive ? Qt.rgba(1.0, 0.65, 0.65, 0.85) : Qt.rgba(1.0, 1.0, 1.0, 0.18)
            border.width: 1
            scale: talkbackArea.pressed ? 0.90 : 1.0

            Behavior on scale { NumberAnimation { duration: 80 } }

            Canvas {
                id: micCanvas
                anchors.centerIn: parent
                width: panel.dp(18)
                height: panel.dp(18)
                readonly property bool talkingState: globalState.talkbackActive
                readonly property color iconColor: talkingState ? "#ffffff" : "#c8d9e6"
                onTalkingStateChanged: requestPaint()
                onIconColorChanged: requestPaint()
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.reset()
                    var w = width
                    var h = height
                    ctx.fillStyle = iconColor
                    ctx.strokeStyle = iconColor
                    ctx.lineWidth = Math.max(1.5, w * 0.10)
                    ctx.lineCap = "round"
                    ctx.lineJoin = "round"

                    // 麦克风拾音头胶囊
                    var cx = w * 0.50
                    var r = w * 0.16
                    ctx.beginPath()
                    ctx.arc(cx, h * 0.26, r, Math.PI, 0)
                    ctx.lineTo(cx + r, h * 0.50)
                    ctx.arc(cx, h * 0.50, r, 0, Math.PI)
                    ctx.closePath()
                    ctx.fill()

                    // U 型托架
                    ctx.beginPath()
                    ctx.arc(cx, h * 0.49, w * 0.30, 0.08 * Math.PI, 0.92 * Math.PI)
                    ctx.stroke()

                    // 底座立柱与横脚
                    ctx.beginPath()
                    ctx.moveTo(cx, h * 0.78)
                    ctx.lineTo(cx, h * 0.91)
                    ctx.moveTo(w * 0.34, h * 0.91)
                    ctx.lineTo(w * 0.66, h * 0.91)
                    ctx.stroke()
                }
            }

            MouseArea {
                id: talkbackArea
                anchors.fill: parent
                anchors.margins: -panel.dp(4)
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: appController.toggleCameraTalkback()
            }
        }

        // 对讲状态悬浮胶囊
        Rectangle {
            id: talkbackStatusPill
            anchors.verticalCenter: parent.verticalCenter
            height: panel.dp(28)
            width: talkbackStatusRow.implicitWidth + panel.dp(18)
            radius: panel.dp(14)
            visible: globalState.talkbackActive
            color: Qt.rgba(0.14, 0.06, 0.08, 0.82)
            border.color: Qt.rgba(1.0, 0.48, 0.52, 0.55)
            border.width: 1

            Row {
                id: talkbackStatusRow
                anchors.centerIn: parent
                spacing: panel.dp(6)

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: panel.dp(7)
                    height: panel.dp(7)
                    radius: width / 2
                    color: "#ff4d57"

                    SequentialAnimation on opacity {
                        running: globalState.talkbackActive
                        loops: Animation.Infinite
                        NumberAnimation { from: 1.0; to: 0.28; duration: 600 }
                        NumberAnimation { from: 0.28; to: 1.0; duration: 600 }
                    }
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: globalState.talkbackStatus.length > 0 ? globalState.talkbackStatus : qsTr("语音对讲中...")
                    color: "#ffffff"
                    font.pixelSize: panel.fs(11)
                    font.bold: true
                }
            }
        }
    }

    onVisibleChanged: {
        if (!visible && globalState.talkbackActive) {
            appController.stopCameraTalkback()
        }
    }

    Connections {
        target: globalState
        function onTalkbackStateChanged() {
            if (globalState.talkbackActive) {
                if (panel.audioMuted) {
                    panel._autoUnmutedForTalkback = true
                    panel.audioMuted = false
                }
            } else if (panel._autoUnmutedForTalkback) {
                panel._autoUnmutedForTalkback = false
                panel.audioMuted = true
            }
        }
    }

    Connections {
        target: panel.Window.window
        ignoreUnknownSignals: true
        function onVisibilityChanged(visibility) {
            if ((visibility === Window.Hidden || visibility === Window.Minimized) && globalState.talkbackActive) {
                appController.stopCameraTalkback()
            }
        }
    }

    Rectangle {
        id: ptzPanel
        x: panelMargin
        y: panelMargin
        width: panel.dp(136)
        height: panel.dp(96)
        property real panelMargin: panel.dp(16)
        property bool userMoved: false
        radius: panel.cardRadius
        color: Qt.rgba(0.06, 0.11, 0.17, 0.82)
        border.color: Qt.rgba(1, 1, 1, 0.16)
        border.width: 1
        clip: true
        z: 900
        visible: globalState.onvifAvailable

        function snapToBottomRight() {
            if (!parent) {
                return
            }
            x = Math.max(panelMargin, parent.width - width - panelMargin)
            y = Math.max(panelMargin, parent.height - height - panelMargin)
        }

        Component.onCompleted: snapToBottomRight()

        onVisibleChanged: {
            if (!visible && activePtzDirection.length > 0) {
                stopPtz()
            }
        }

        Connections {
            target: ptzPanel.parent
            function onWidthChanged() {
                if (ptzPanel.userMoved) {
                    ptzPanel.x = Math.max(ptzPanel.panelMargin,
                                          Math.min(ptzPanel.x, ptzPanel.parent.width - ptzPanel.width - ptzPanel.panelMargin))
                } else {
                    ptzPanel.snapToBottomRight()
                }
            }
            function onHeightChanged() {
                if (ptzPanel.userMoved) {
                    ptzPanel.y = Math.max(ptzPanel.panelMargin,
                                          Math.min(ptzPanel.y, ptzPanel.parent.height - ptzPanel.height - ptzPanel.panelMargin))
                } else {
                    ptzPanel.snapToBottomRight()
                }
            }
        }

        onXChanged: {
            if (!parent) {
                return
            }
            x = Math.max(panelMargin, Math.min(x, parent.width - width - panelMargin))
        }
        onYChanged: {
            if (!parent) {
                return
            }
            y = Math.max(panelMargin, Math.min(y, parent.height - height - panelMargin))
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.OpenHandCursor
            drag.target: parent
            drag.axis: Drag.XAndYAxis
            drag.minimumX: parent.panelMargin
            drag.maximumX: parent.parent.width - parent.width - parent.panelMargin
            drag.minimumY: parent.panelMargin
            drag.maximumY: parent.parent.height - parent.height - parent.panelMargin
            onPressed: parent.userMoved = true
        }

        property string activePtzDirection: ""

        Timer {
            id: ptzRepeatTimer
            interval: 2000
            repeat: true
            onTriggered: {
                if (ptzPanel.activePtzDirection.length > 0) {
                    appController.movePtz(ptzPanel.activePtzDirection)
                }
            }
        }

        function startPtz(dir) {
            activePtzDirection = dir
            appController.movePtz(dir)
            ptzRepeatTimer.restart()
        }

        function stopPtz() {
            activePtzDirection = ""
            ptzRepeatTimer.stop()
            appController.movePtz("stop")
        }

        GridLayout {
            anchors.centerIn: parent
            columns: 3
            rowSpacing: panel.dp(6)
            columnSpacing: panel.dp(6)
            z: 1

            // 缩小（上箭头左侧）
            Item {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)

                Rectangle {
                    anchors.fill: parent
                    visible: globalState.ptzZoomAvailable
                    radius: panel.dp(8)
                    gradient: Gradient {
                        GradientStop {
                            position: 0.0
                            color: zoomOutKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (zoomOutKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                        }
                        GradientStop {
                            position: 1.0
                            color: zoomOutKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (zoomOutKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                        }
                    }
                    border.color: zoomOutKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                    border.width: 1
                    scale: zoomOutKeyArea.pressed ? 0.90 : 1.0
                    clip: true

                    Behavior on scale { NumberAnimation { duration: 80 } }

                    Rectangle {
                        anchors.centerIn: parent
                        width: panel.dp(12)
                        height: panel.dp(2)
                        radius: panel.dp(1)
                        color: (globalState.ptzAvailable && globalState.ptzZoomAvailable)
                               ? (zoomOutKeyArea.pressed ? "#ffffff" : "#e0effa")
                               : "#526573"
                    }

                    MouseArea {
                        id: zoomOutKeyArea
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: globalState.ptzAvailable && globalState.ptzZoomAvailable
                        onPressed: ptzPanel.startPtz("zoom_out")
                        onReleased: ptzPanel.stopPtz()
                        onCanceled: ptzPanel.stopPtz()
                    }
                }
            }

            // 上（苹果微光玻璃纽扣）
            Rectangle {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)
                radius: panel.dp(8)
                gradient: Gradient {
                    GradientStop {
                        position: 0.0
                        color: upKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (upKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                    }
                    GradientStop {
                        position: 1.0
                        color: upKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (upKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                    }
                }
                border.color: upKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                border.width: 1
                scale: upKeyArea.pressed ? 0.90 : 1.0
                clip: true

                Behavior on scale { NumberAnimation { duration: 80 } }

                Canvas {
                    anchors.centerIn: parent
                    width: panel.dp(12)
                    height: panel.dp(10)
                    readonly property color arrowColor: globalState.ptzAvailable ? (upKeyArea.pressed ? "#ffffff" : "#e0effa") : "#526573"
                    onArrowColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = arrowColor
                        ctx.beginPath()
                        ctx.moveTo(width / 2, 0)
                        ctx.lineTo(width, height)
                        ctx.lineTo(0, height)
                        ctx.closePath()
                        ctx.fill()
                    }
                }

                MouseArea {
                    id: upKeyArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("up")
                    onReleased: ptzPanel.stopPtz()
                    onCanceled: ptzPanel.stopPtz()
                }
            }

            // 放大（上箭头右侧）
            Item {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)

                Rectangle {
                    anchors.fill: parent
                    visible: globalState.ptzZoomAvailable
                    radius: panel.dp(8)
                    gradient: Gradient {
                        GradientStop {
                            position: 0.0
                            color: zoomInKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (zoomInKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                        }
                        GradientStop {
                            position: 1.0
                            color: zoomInKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (zoomInKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                        }
                    }
                    border.color: zoomInKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                    border.width: 1
                    scale: zoomInKeyArea.pressed ? 0.90 : 1.0
                    clip: true

                    Behavior on scale { NumberAnimation { duration: 80 } }

                    Item {
                        anchors.centerIn: parent
                        width: panel.dp(12)
                        height: panel.dp(12)

                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width
                            height: panel.dp(2)
                            radius: panel.dp(1)
                            color: (globalState.ptzAvailable && globalState.ptzZoomAvailable)
                                   ? (zoomInKeyArea.pressed ? "#ffffff" : "#e0effa")
                                   : "#526573"
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: panel.dp(2)
                            height: parent.height
                            radius: panel.dp(1)
                            color: (globalState.ptzAvailable && globalState.ptzZoomAvailable)
                                   ? (zoomInKeyArea.pressed ? "#ffffff" : "#e0effa")
                                   : "#526573"
                        }
                    }

                    MouseArea {
                        id: zoomInKeyArea
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: globalState.ptzAvailable && globalState.ptzZoomAvailable
                        onPressed: ptzPanel.startPtz("zoom_in")
                        onReleased: ptzPanel.stopPtz()
                        onCanceled: ptzPanel.stopPtz()
                    }
                }
            }

            // 左（苹果微光玻璃纽扣）
            Rectangle {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)
                radius: panel.dp(8)
                gradient: Gradient {
                    GradientStop {
                        position: 0.0
                        color: leftKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (leftKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                    }
                    GradientStop {
                        position: 1.0
                        color: leftKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (leftKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                    }
                }
                border.color: leftKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                border.width: 1
                scale: leftKeyArea.pressed ? 0.90 : 1.0
                clip: true

                Behavior on scale { NumberAnimation { duration: 80 } }

                Canvas {
                    anchors.centerIn: parent
                    width: panel.dp(10)
                    height: panel.dp(12)
                    readonly property color arrowColor: globalState.ptzAvailable ? (leftKeyArea.pressed ? "#ffffff" : "#e0effa") : "#526573"
                    onArrowColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = arrowColor
                        ctx.beginPath()
                        ctx.moveTo(0, height / 2)
                        ctx.lineTo(width, 0)
                        ctx.lineTo(width, height)
                        ctx.closePath()
                        ctx.fill()
                    }
                }

                MouseArea {
                    id: leftKeyArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("left")
                    onReleased: ptzPanel.stopPtz()
                    onCanceled: ptzPanel.stopPtz()
                }
            }

            // 下（苹果微光玻璃纽扣）
            Rectangle {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)
                radius: panel.dp(8)
                gradient: Gradient {
                    GradientStop {
                        position: 0.0
                        color: downKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (downKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                    }
                    GradientStop {
                        position: 1.0
                        color: downKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (downKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                    }
                }
                border.color: downKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                border.width: 1
                scale: downKeyArea.pressed ? 0.90 : 1.0
                clip: true

                Behavior on scale { NumberAnimation { duration: 80 } }

                Canvas {
                    anchors.centerIn: parent
                    width: panel.dp(12)
                    height: panel.dp(10)
                    readonly property color arrowColor: globalState.ptzAvailable ? (downKeyArea.pressed ? "#ffffff" : "#e0effa") : "#526573"
                    onArrowColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = arrowColor
                        ctx.beginPath()
                        ctx.moveTo(width / 2, height)
                        ctx.lineTo(width, 0)
                        ctx.lineTo(0, 0)
                        ctx.closePath()
                        ctx.fill()
                    }
                }

                MouseArea {
                    id: downKeyArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("down")
                    onReleased: ptzPanel.stopPtz()
                    onCanceled: ptzPanel.stopPtz()
                }
            }

            // 右（苹果微光玻璃纽扣）
            Rectangle {
                implicitWidth: panel.dp(34)
                implicitHeight: panel.dp(34)
                radius: panel.dp(8)
                gradient: Gradient {
                    GradientStop {
                        position: 0.0
                        color: rightKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.28) : (rightKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.16) : Qt.rgba(1.0, 1.0, 1.0, 0.09))
                    }
                    GradientStop {
                        position: 1.0
                        color: rightKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.12) : (rightKeyArea.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.06) : Qt.rgba(1.0, 1.0, 1.0, 0.03))
                    }
                }
                border.color: rightKeyArea.pressed ? Qt.rgba(1.0, 1.0, 1.0, 0.45) : Qt.rgba(1.0, 1.0, 1.0, 0.15)
                border.width: 1
                scale: rightKeyArea.pressed ? 0.90 : 1.0
                clip: true

                Behavior on scale { NumberAnimation { duration: 80 } }

                Canvas {
                    anchors.centerIn: parent
                    width: panel.dp(10)
                    height: panel.dp(12)
                    readonly property color arrowColor: globalState.ptzAvailable ? (rightKeyArea.pressed ? "#ffffff" : "#e0effa") : "#526573"
                    onArrowColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = arrowColor
                        ctx.beginPath()
                        ctx.moveTo(width, height / 2)
                        ctx.lineTo(0, 0)
                        ctx.lineTo(0, height)
                        ctx.closePath()
                        ctx.fill()
                    }
                }

                MouseArea {
                    id: rightKeyArea
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("right")
                    onReleased: ptzPanel.stopPtz()
                    onCanceled: ptzPanel.stopPtz()
                }
            }
        }
    }
}
