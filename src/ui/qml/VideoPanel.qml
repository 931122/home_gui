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
    property bool autoMultiView: false
    property int multiViewMode: 0
    property var unmutedAudioKeys: []
    property var _autoUnmutedKeys: []

    readonly property var cameraModels: (typeof appController !== "undefined" && appController && appController.cameraPreviewModels)
                                        ? appController.cameraPreviewModels
                                        : []
    readonly property int cameraCount: cameraModels ? cameraModels.length : 0
    readonly property string activeCameraKey: (typeof appController !== "undefined" && appController && appController.videoSource)
                                              ? appController.videoSource.toString()
                                              : ""
    readonly property var effectiveUnmutedSources: panel.multiViewActive
                                                 ? panel.unmutedAudioKeys
                                                 : (panel.isKeyUnmuted(panel.activeCameraKey) ? [panel.activeCameraKey] : [])
    readonly property bool canMultiView: (typeof appController !== "undefined" && appController && appController.isDesktop)
                                         && !fullscreen && cameraCount > 1
    readonly property bool multiViewActive: canMultiView && (multiViewMode === 1 || (multiViewMode === 0 && autoMultiView))
    readonly property int activeIndex: (typeof appController !== "undefined" && appController && cameraCount > 0)
                                       ? Math.max(0, Math.min(cameraCount - 1, appController.currentCameraIndex))
                                       : 0
    readonly property string activeTileMainKey: (activeIndex >= 0 && activeIndex < cameraModels.length
                                                 && cameraModels[activeIndex]
                                                 && cameraModels[activeIndex].sharedKey)
                                                ? String(cameraModels[activeIndex].sharedKey)
                                                : ""
    readonly property bool activeVideoMatchesTile: !panel.multiViewActive
                                                   || (panel.activeTileMainKey.length > 0
                                                       && panel.activeCameraKey === panel.activeTileMainKey)
    readonly property int gridColumns: cameraCount <= 1 ? 1 : (cameraCount <= 4 ? 2 : 3)
    readonly property int gridRows: Math.max(1, Math.ceil(cameraCount / gridColumns))
    readonly property real gridGap: dp(6)
    readonly property real innerPad: dp(6)
    readonly property real cellWidth: Math.max(1, (width - innerPad * 2 - gridGap * (gridColumns - 1)) / gridColumns)
    readonly property real cellHeight: Math.max(1, (height - innerPad * 2 - gridGap * (gridRows - 1)) / gridRows)

    function isKeyUnmuted(key) {
        return !!key && panel.unmutedAudioKeys.indexOf(key) >= 0
    }
    function toggleKeyUnmuted(key) {
        if (!key) return
        panel._autoUnmutedKeys = panel._autoUnmutedKeys.filter(function(k) { return k !== key })
        if (panel.isKeyUnmuted(key)) {
            panel.unmutedAudioKeys = panel.unmutedAudioKeys.filter(function(k) { return k !== key })
        } else {
            var next = panel.unmutedAudioKeys.slice()
            next.push(key)
            panel.unmutedAudioKeys = next
        }
    }
    function isKeyTalking(key) {
        return !!key && globalState.activeTalkbackUrls && globalState.activeTalkbackUrls.indexOf(key) >= 0
    }
    function tileX(idx) {
        return Math.round(innerPad + (idx % gridColumns) * (cellWidth + gridGap))
    }
    function tileY(idx) {
        return Math.round(innerPad + Math.floor(idx / gridColumns) * (cellHeight + gridGap))
    }
    function tileW() { return Math.round(cellWidth) }
    function tileH() { return Math.round(cellHeight) }

    signal fullscreenToggleRequested()
    signal cameraSwipeRequested(int offset)

    function dp(value) { return Theme.dp(value) }
    function fs(value) { return Theme.fs(value) }

    function drawSpeakerIcon(ctx, w, h, iconColor, mutedState) {
        ctx.reset()
        ctx.fillStyle = iconColor
        ctx.strokeStyle = iconColor
        ctx.lineWidth = Math.max(1.5, w * 0.10)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"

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
            ctx.beginPath()
            ctx.arc(w * 0.56, h * 0.50, w * 0.18, -Math.PI * 0.32, Math.PI * 0.32)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(w * 0.56, h * 0.50, w * 0.33, -Math.PI * 0.36, Math.PI * 0.36)
            ctx.stroke()
        } else {
            ctx.beginPath()
            ctx.moveTo(w * 0.69, h * 0.36)
            ctx.lineTo(w * 0.90, h * 0.64)
            ctx.moveTo(w * 0.90, h * 0.36)
            ctx.lineTo(w * 0.69, h * 0.64)
            ctx.stroke()
        }
    }

    function drawMicIcon(ctx, w, h, iconColor) {
        ctx.reset()
        ctx.fillStyle = iconColor
        ctx.strokeStyle = iconColor
        ctx.lineWidth = Math.max(1.5, w * 0.10)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"

        var cx = w * 0.50
        var r = w * 0.16
        ctx.beginPath()
        ctx.arc(cx, h * 0.26, r, Math.PI, 0)
        ctx.lineTo(cx + r, h * 0.50)
        ctx.arc(cx, h * 0.50, r, 0, Math.PI)
        ctx.closePath()
        ctx.fill()

        ctx.beginPath()
        ctx.arc(cx, h * 0.49, w * 0.30, 0.08 * Math.PI, 0.92 * Math.PI)
        ctx.stroke()

        ctx.beginPath()
        ctx.moveTo(cx, h * 0.78)
        ctx.lineTo(cx, h * 0.91)
        ctx.moveTo(w * 0.34, h * 0.91)
        ctx.lineTo(w * 0.66, h * 0.91)
        ctx.stroke()
    }

    radius: fullscreen ? 0 : panelRadius
    color: fullscreen ? "black" : Qt.rgba(0.05, 0.09, 0.14, 0.78)
    border.color: fullscreen ? "transparent" : Qt.rgba(1, 1, 1, 0.12)
    border.width: fullscreen ? 0 : 1
    clip: true

    Loader {
        id: videoLoader
        x: panel.multiViewActive ? panel.tileX(panel.activeIndex) : (fullscreen ? 0 : 1)
        y: panel.multiViewActive ? panel.tileY(panel.activeIndex) : (fullscreen ? 0 : 1)
        width: panel.multiViewActive ? panel.tileW() : Math.max(0, panel.width - (fullscreen ? 0 : 2))
        height: panel.multiViewActive ? panel.tileH() : Math.max(0, panel.height - (fullscreen ? 0 : 2))
        active: appController.videoEnabled
        visible: appController.videoEnabled && panel.activeVideoMatchesTile
        source: "qrc:/qml/VideoSurface.qml"
    }

    Binding {
        target: videoLoader.item
        property: "audioMuted"
        value: true
        when: videoLoader.status === Loader.Ready && videoLoader.item !== null
    }

    Binding {
        target: videoLoader.item
        property: "unmutedSources"
        value: panel.effectiveUnmutedSources
        when: videoLoader.status === Loader.Ready && videoLoader.item !== null
    }

    Binding {
        target: videoLoader.item
        property: "multiView"
        value: panel.multiViewActive
        when: videoLoader.status === Loader.Ready && videoLoader.item !== null
    }

    Repeater {
        id: multiViewRepeater
        model: panel.multiViewActive ? panel.cameraCount : 0

        delegate: Rectangle {
            id: tileRect
            readonly property var camData: (index >= 0 && index < panel.cameraModels.length)
                                           ? panel.cameraModels[index]
                                           : null
            readonly property string tileKey: (camData && camData.sharedKey) ? String(camData.sharedKey) : ""
            readonly property bool isActiveTile: index === panel.activeIndex
            readonly property bool tileHasAudio: isActiveTile
                                                 ? (videoLoader.status === Loader.Ready && videoLoader.item !== null && videoLoader.item.hasAudio)
                                                 : tileVideo.sharedHasAudio
            readonly property bool tileHasTalkback: (camData !== null && camData.hasTalkback === true)
                                                    || (isActiveTile && globalState.talkbackAvailable)
            readonly property bool tileAudioUnmuted: panel.isKeyUnmuted(tileKey)
            readonly property bool tileTalking: panel.isKeyTalking(tileKey)
            x: panel.tileX(index)
            y: panel.tileY(index)
            width: panel.tileW()
            height: panel.tileH()
            radius: Math.max(panel.dp(8), panel.cardRadius - panel.dp(4))
            color: (isActiveTile && panel.activeVideoMatchesTile) ? "transparent" : Qt.rgba(0.04, 0.08, 0.13, 0.94)
            border.color: isActiveTile
                          ? Qt.rgba(0.35, 0.74, 1.0, 0.92)
                          : (tileMouse.containsMouse ? Qt.rgba(1.0, 1.0, 1.0, 0.36) : Qt.rgba(1.0, 1.0, 1.0, 0.14))
            border.width: isActiveTile ? 2 : 1
            clip: true
            z: isActiveTile ? 25 : 20

            VideoItem {
                id: tileVideo
                anchors.fill: parent
                anchors.margins: tileRect.border.width
                visible: !tileRect.isActiveTile && tileRect.width > 0 && tileRect.height > 0
                useSharedFrame: true
                autoPlay: visible
                networkOnline: appController.networkOnline
                sharedFrameKey: (!tileRect.isActiveTile && tileRect.camData && tileRect.camData.sharedKey)
                                ? String(tileRect.camData.sharedKey)
                                : ""
            }

            Column {
                anchors.centerIn: parent
                spacing: panel.dp(4)
                visible: (!tileRect.isActiveTile && !tileVideo.framePresented)
                         || (tileRect.isActiveTile && !panel.activeVideoMatchesTile)

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: (tileRect.camData && tileRect.camData.hasUrl === false) ? qsTr("未配置") : qsTr("正在连接...")
                    color: "#7f94a8"
                    font.pixelSize: panel.fs(11)
                    font.bold: true
                }
            }

            // 画面左上角通道标签胶囊
            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: panel.dp(8)
                height: panel.dp(22)
                width: tileLabelRow.implicitWidth + panel.dp(14)
                radius: height / 2
                color: tileRect.isActiveTile ? Qt.rgba(0.10, 0.42, 0.76, 0.84) : Qt.rgba(0.05, 0.09, 0.14, 0.74)
                border.color: tileRect.isActiveTile ? Qt.rgba(0.55, 0.85, 1.0, 0.65) : Qt.rgba(1.0, 1.0, 1.0, 0.16)
                border.width: 1
                z: 5

                Row {
                    id: tileLabelRow
                    anchors.centerIn: parent
                    spacing: panel.dp(5)

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: panel.dp(6)
                        height: panel.dp(6)
                        radius: 3
                        color: tileRect.isActiveTile ? "#2ecc71" : (tileVideo.framePresented ? "#88c0ff" : "#5a7084")
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (tileRect.camData && tileRect.camData.name) ? tileRect.camData.name : (qsTr("通道 ") + (index + 1))
                        color: "#ffffff"
                        font.pixelSize: panel.fs(10)
                        font.bold: tileRect.isActiveTile
                    }
                }
            }

            MouseArea {
                id: tileMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                acceptedButtons: Qt.LeftButton
                z: 10
                onClicked: {
                    if (!tileRect.isActiveTile) {
                        appController.selectCamera(index)
                    }
                }
                onDoubleClicked: {
                    if (!tileRect.isActiveTile) {
                        appController.selectCamera(index)
                    }
                    panel.fullscreenToggleRequested()
                }
            }

            // 每路摄像头画面左下角独立显示各自支持的声音与麦克风对讲按钮
            Row {
                id: tileMediaRow
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: panel.dp(8)
                spacing: panel.dp(6)
                visible: tileRect.tileHasAudio || tileRect.tileHasTalkback
                z: 15

                Rectangle {
                    id: tileAudioBtn
                    width: panel.dp(28)
                    height: panel.dp(28)
                    radius: panel.dp(8)
                    visible: tileRect.tileHasAudio
                    color: tileRect.tileAudioUnmuted
                           ? (tileAudioArea.pressed ? Qt.rgba(0.14, 0.56, 0.92, 0.90) : Qt.rgba(0.10, 0.44, 0.78, 0.84))
                           : (tileAudioArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
                    border.color: tileRect.tileAudioUnmuted ? Qt.rgba(0.45, 0.84, 1.0, 0.72) : Qt.rgba(1.0, 1.0, 1.0, 0.20)
                    border.width: 1
                    scale: tileAudioArea.pressed ? 0.90 : 1.0

                    Behavior on scale { NumberAnimation { duration: 80 } }

                    Canvas {
                        anchors.centerIn: parent
                        width: panel.dp(15)
                        height: panel.dp(15)
                        readonly property bool mutedState: !tileRect.tileAudioUnmuted
                        readonly property color iconColor: tileRect.tileAudioUnmuted ? "#ffffff" : "#c8d9e6"
                        onMutedStateChanged: requestPaint()
                        onIconColorChanged: requestPaint()
                        onPaint: panel.drawSpeakerIcon(getContext("2d"), width, height, iconColor, mutedState)
                    }

                    MouseArea {
                        id: tileAudioArea
                        anchors.fill: parent
                        anchors.margins: -panel.dp(3)
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: panel.toggleKeyUnmuted(tileRect.tileKey)
                    }
                }

                Rectangle {
                    id: tileMicBtn
                    width: panel.dp(28)
                    height: panel.dp(28)
                    radius: panel.dp(8)
                    visible: tileRect.tileHasTalkback
                    color: tileRect.tileTalking
                           ? (tileMicArea.pressed ? Qt.rgba(0.96, 0.28, 0.32, 0.94) : Qt.rgba(0.86, 0.20, 0.24, 0.86))
                           : (tileMicArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
                    border.color: tileRect.tileTalking ? Qt.rgba(1.0, 0.65, 0.65, 0.85) : Qt.rgba(1.0, 1.0, 1.0, 0.20)
                    border.width: 1
                    scale: tileMicArea.pressed ? 0.90 : 1.0

                    Behavior on scale { NumberAnimation { duration: 80 } }

                    Canvas {
                        anchors.centerIn: parent
                        width: panel.dp(15)
                        height: panel.dp(15)
                        readonly property bool talkingState: tileRect.tileTalking
                        readonly property color iconColor: talkingState ? "#ffffff" : "#c8d9e6"
                        onTalkingStateChanged: requestPaint()
                        onIconColorChanged: requestPaint()
                        onPaint: panel.drawMicIcon(getContext("2d"), width, height, iconColor)
                    }

                    MouseArea {
                        id: tileMicArea
                        anchors.fill: parent
                        anchors.margins: -panel.dp(3)
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appController.toggleCameraTalkbackForCamera(index)
                    }
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    height: panel.dp(22)
                    width: tileTalkRow.implicitWidth + panel.dp(12)
                    radius: panel.dp(11)
                    visible: tileRect.tileTalking
                    color: Qt.rgba(0.14, 0.06, 0.08, 0.84)
                    border.color: Qt.rgba(1.0, 0.48, 0.52, 0.55)
                    border.width: 1

                    Row {
                        id: tileTalkRow
                        anchors.centerIn: parent
                        spacing: panel.dp(4)

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: panel.dp(6)
                            height: panel.dp(6)
                            radius: 3
                            color: "#ff4d57"
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: globalState.talkbackStatus.length > 0 ? globalState.talkbackStatus : qsTr("对讲中")
                            color: "#ffffff"
                            font.pixelSize: panel.fs(10)
                            font.bold: true
                        }
                    }
                }
            }
        }
    }

    // 3 路摄像头 2x2 网格的右下对称信息卡片
    Rectangle {
        visible: panel.multiViewActive && panel.cameraCount === 3
        x: panel.tileX(3)
        y: panel.tileY(3)
        width: panel.tileW()
        height: panel.tileH()
        radius: Math.max(panel.dp(8), panel.cardRadius - panel.dp(4))
        color: Qt.rgba(0.06, 0.11, 0.17, 0.72)
        border.color: Qt.rgba(1.0, 1.0, 1.0, 0.10)
        border.width: 1
        z: 18

        Column {
            anchors.centerIn: parent
            spacing: panel.dp(6)
            width: parent.width - panel.dp(24)

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("%1 路并发监控中").arg(panel.cameraCount)
                color: "#d4e6f5"
                font.pixelSize: panel.fs(13)
                font.bold: true
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("单击画面切换云台与语音对讲\n双击画面进入全屏模式")
                color: "#7f96ab"
                font.pixelSize: panel.fs(10)
            }
        }
    }

    MouseArea {
        id: gestureArea
        anchors.fill: parent
        enabled: !panel.multiViewActive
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


    // 桌面端单/多画面手动切换胶囊（右上角）
    Rectangle {
        id: multiViewToggleBtn
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: panel.dp(10)
        height: panel.dp(28)
        width: multiViewToggleRow.implicitWidth + panel.dp(16)
        radius: panel.dp(14)
        visible: panel.canMultiView
        color: panel.multiViewActive
               ? (multiViewToggleArea.pressed ? Qt.rgba(0.16, 0.54, 0.90, 0.90) : Qt.rgba(0.10, 0.40, 0.72, 0.80))
               : (multiViewToggleArea.pressed ? Qt.rgba(0.18, 0.24, 0.34, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.80))
        border.color: panel.multiViewActive ? Qt.rgba(0.50, 0.82, 1.0, 0.72) : Qt.rgba(1.0, 1.0, 1.0, 0.20)
        border.width: 1
        scale: multiViewToggleArea.pressed ? 0.94 : 1.0
        z: 900

        Behavior on scale { NumberAnimation { duration: 80 } }

        Row {
            id: multiViewToggleRow
            anchors.centerIn: parent
            spacing: panel.dp(5)

            Grid {
                anchors.verticalCenter: parent.verticalCenter
                columns: 2
                spacing: panel.dp(2)
                Repeater {
                    model: 4
                    Rectangle {
                        width: panel.dp(4)
                        height: panel.dp(4)
                        radius: 1
                        color: "#ffffff"
                    }
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: panel.multiViewActive ? qsTr("单画面") : qsTr("多画面")
                color: "#ffffff"
                font.pixelSize: panel.fs(10)
                font.bold: true
            }
        }

        MouseArea {
            id: multiViewToggleArea
            anchors.fill: parent
            anchors.margins: -panel.dp(4)
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: panel.multiViewMode = panel.multiViewActive ? -1 : 1
        }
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

    // 左下角音视频交互按钮组（单画面 / 全屏模式显示；多画面模式由每个子画面各自显示）
    Row {
        id: mediaActionRow
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: panel.dp(14)
        spacing: panel.dp(8)
        visible: !panel.multiViewActive
        z: 900

        // 摄像头声音开关（默认静音，仅在当前视频流含音轨且平台支持音频输出时显示）
        Rectangle {
            id: audioToggleBtn
            width: panel.dp(36)
            height: panel.dp(36)
            radius: panel.dp(10)
            readonly property bool unmutedState: panel.isKeyUnmuted(panel.activeCameraKey)
            visible: videoLoader.status === Loader.Ready && videoLoader.item !== null && videoLoader.item.hasAudio
            color: unmutedState
                   ? (audioToggleArea.pressed ? Qt.rgba(0.14, 0.56, 0.92, 0.88) : Qt.rgba(0.10, 0.44, 0.78, 0.80))
                   : (audioToggleArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
            border.color: unmutedState ? Qt.rgba(0.45, 0.84, 1.0, 0.65) : Qt.rgba(1.0, 1.0, 1.0, 0.18)
            border.width: 1
            scale: audioToggleArea.pressed ? 0.90 : 1.0

            Behavior on scale { NumberAnimation { duration: 80 } }

            Canvas {
                id: speakerCanvas
                anchors.centerIn: parent
                width: panel.dp(18)
                height: panel.dp(18)
                readonly property bool mutedState: !audioToggleBtn.unmutedState
                readonly property color iconColor: audioToggleBtn.unmutedState ? "#ffffff" : "#c8d9e6"
                onMutedStateChanged: requestPaint()
                onIconColorChanged: requestPaint()
                onPaint: panel.drawSpeakerIcon(getContext("2d"), width, height, iconColor, mutedState)
            }

            MouseArea {
                id: audioToggleArea
                anchors.fill: parent
                anchors.margins: -panel.dp(4)
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: panel.toggleKeyUnmuted(panel.activeCameraKey)
            }
        }

        // 摄像头语音对讲开关（仅在检测到 RTSP Backchannel 或 TP-Link MULTITRANS 对讲能力时显示）
        Rectangle {
            id: talkbackToggleBtn
            width: panel.dp(36)
            height: panel.dp(36)
            radius: panel.dp(10)
            readonly property bool talkingState: panel.isKeyTalking(panel.activeCameraKey) || globalState.talkbackActive
            visible: globalState.talkbackAvailable
            color: talkingState
                   ? (talkbackArea.pressed ? Qt.rgba(0.96, 0.28, 0.32, 0.94) : Qt.rgba(0.86, 0.20, 0.24, 0.86))
                   : (talkbackArea.pressed ? Qt.rgba(0.16, 0.22, 0.30, 0.92) : Qt.rgba(0.06, 0.11, 0.17, 0.82))
            border.color: talkingState ? Qt.rgba(1.0, 0.65, 0.65, 0.85) : Qt.rgba(1.0, 1.0, 1.0, 0.18)
            border.width: 1
            scale: talkbackArea.pressed ? 0.90 : 1.0

            Behavior on scale { NumberAnimation { duration: 80 } }

            Canvas {
                id: micCanvas
                anchors.centerIn: parent
                width: panel.dp(18)
                height: panel.dp(18)
                readonly property bool talkingState: talkbackToggleBtn.talkingState
                readonly property color iconColor: talkingState ? "#ffffff" : "#c8d9e6"
                onTalkingStateChanged: requestPaint()
                onIconColorChanged: requestPaint()
                onPaint: panel.drawMicIcon(getContext("2d"), width, height, iconColor)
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
            var activeList = globalState.activeTalkbackUrls ? globalState.activeTalkbackUrls : []
            var nextUnmuted = panel.unmutedAudioKeys.slice()
            var nextAuto = panel._autoUnmutedKeys.slice()
            var unmutedChanged = false

            // 某路新开启对讲且原本处于静音时，自动打开该路声音，绝不影响其它摄像头
            for (var i = 0; i < activeList.length; ++i) {
                var k = activeList[i]
                if (nextUnmuted.indexOf(k) < 0) {
                    nextUnmuted.push(k)
                    if (nextAuto.indexOf(k) < 0) {
                        nextAuto.push(k)
                    }
                    unmutedChanged = true
                }
            }

            // 仅把当初因对讲自动取消静音的路在关闭对讲时恢复静音，保留手动打开的所有声音
            var remainAuto = []
            for (var j = 0; j < nextAuto.length; ++j) {
                var ak = nextAuto[j]
                if (activeList.indexOf(ak) >= 0) {
                    remainAuto.push(ak)
                } else {
                    var idx = nextUnmuted.indexOf(ak)
                    if (idx >= 0) {
                        nextUnmuted.splice(idx, 1)
                        unmutedChanged = true
                    }
                }
            }

            panel._autoUnmutedKeys = remainAuto
            if (unmutedChanged) {
                panel.unmutedAudioKeys = nextUnmuted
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
            target: globalState
            function onPtzAvailableChanged() {
                if (!globalState.ptzAvailable && ptzPanel.activePtzDirection.length > 0) {
                    ptzPanel.stopPtz()
                }
            }
        }

        Connections {
            target: panel.Window.window
            ignoreUnknownSignals: true
            function onActiveChanged() {
                if (panel.Window.window && !panel.Window.window.active && ptzPanel.activePtzDirection.length > 0) {
                    ptzPanel.stopPtz()
                }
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
            interval: (ptzPanel.activePtzDirection === "zoom_in" || ptzPanel.activePtzDirection === "zoom_out")
                      ? 3500
                      : 2000
            repeat: true
            onTriggered: {
                if (ptzPanel.activePtzDirection.length > 0) {
                    appController.movePtz(ptzPanel.activePtzDirection)
                }
            }
        }

        function startPtz(dir) {
            if (!globalState.ptzAvailable) {
                return
            }
            activePtzDirection = dir
            appController.movePtz(dir)
            ptzRepeatTimer.restart()
        }

        function stopPtz(expectedDir) {
            if (expectedDir) {
                if (activePtzDirection !== expectedDir) {
                    return
                }
            } else if (activePtzDirection.length === 0) {
                return
            }
            const dirToStop = activePtzDirection
            activePtzDirection = ""
            ptzRepeatTimer.stop()
            if (dirToStop === "zoom_in" || dirToStop === "zoom_out") {
                appController.movePtz("stop_zoom")
            } else if (dirToStop === "up" || dirToStop === "down" || dirToStop === "left" || dirToStop === "right") {
                appController.movePtz("stop_pantilt")
            } else {
                appController.movePtz("stop")
            }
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
                        anchors.margins: -panel.dp(2)
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        enabled: globalState.ptzAvailable && globalState.ptzZoomAvailable
                        onPressed: ptzPanel.startPtz("zoom_out")
                        onReleased: ptzPanel.stopPtz("zoom_out")
                        onCanceled: ptzPanel.stopPtz("zoom_out")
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
                    anchors.margins: -panel.dp(2)
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("up")
                    onReleased: ptzPanel.stopPtz("up")
                    onCanceled: ptzPanel.stopPtz("up")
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
                        anchors.margins: -panel.dp(2)
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        enabled: globalState.ptzAvailable && globalState.ptzZoomAvailable
                        onPressed: ptzPanel.startPtz("zoom_in")
                        onReleased: ptzPanel.stopPtz("zoom_in")
                        onCanceled: ptzPanel.stopPtz("zoom_in")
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
                    anchors.margins: -panel.dp(2)
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("left")
                    onReleased: ptzPanel.stopPtz("left")
                    onCanceled: ptzPanel.stopPtz("left")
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
                    anchors.margins: -panel.dp(2)
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("down")
                    onReleased: ptzPanel.stopPtz("down")
                    onCanceled: ptzPanel.stopPtz("down")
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
                    anchors.margins: -panel.dp(2)
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: globalState.ptzAvailable
                    onPressed: ptzPanel.startPtz("right")
                    onReleased: ptzPanel.stopPtz("right")
                    onCanceled: ptzPanel.stopPtz("right")
                }
            }
        }
    }
}
