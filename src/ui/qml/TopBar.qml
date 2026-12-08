import QtQuick
import QtQuick.Layouts
import HomeGui 1.0
import HomeGui.LiquidGlass 1.0

Rectangle {
    id: root

    property real scaleUnit: 1.0
    property int panelRadius: dp(18)
    property int chipRadius: dp(10)

    signal cameraClicked()
    signal settingsClicked()
    signal weatherClicked()
    signal calendarClicked()

    function dp(value) { return Theme.dp(value) }
    function fs(value) { return Theme.fs(value) }

    readonly property bool isCompact: width < dp(560)
    readonly property bool isVeryCompact: width < dp(440)

    radius: panelRadius
    color: Qt.rgba(0.12, 0.18, 0.26, 0.52)
    border.color: Qt.rgba(1, 1, 1, 0.15)
    border.width: 1
    clip: true

    function getTopBarWeatherIcon() {
        var cur = appController.weatherCurrent || ({})
        if (cur.icon && cur.icon.length > 0) return cur.icon
        return "qrc:/icons/weather-cloudy.svg"
    }

    function getTopBarWeatherText() {
        var cur = appController.weatherCurrent || ({})
        if (cur.weather && cur.temp) {
            var t = String(cur.temp).replace(/[\u2103°C\s]/g, "").trim()
            return cur.weather + " " + t + "°C"
        }
        var s = String(appController.weatherSummary || "").trim()
        s = s.replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\u2600-\u27BF]|[\uFE00-\uFE0F]/g, "").replace(/\u2103/g, "°C").trim()
        return s || "多云 25°C"
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: root.isVeryCompact ? root.dp(8) : (root.isCompact ? root.dp(12) : root.dp(16))
        anchors.rightMargin: root.isVeryCompact ? root.dp(16) : (root.isCompact ? root.dp(16) : root.dp(20))
        spacing: root.isVeryCompact ? root.dp(4) : (root.isCompact ? root.dp(6) : root.dp(10))

        HeaderActionButton {
            scaleUnit: root.scaleUnit
            cornerRadius: root.chipRadius
            isCapsule: false
            implicitWidth: root.isVeryCompact ? root.dp(36) : (root.isCompact ? root.dp(72) : root.dp(92))
            iconSource: "qrc:/icons/camera.svg"
            label: root.isVeryCompact ? "" : qsTr("Camera")
            boldIcon: true
            onClicked: root.cameraClicked()
        }

        HeaderActionButton {
            visible: true
            scaleUnit: root.scaleUnit
            cornerRadius: root.chipRadius
            isCapsule: false
            implicitWidth: root.isVeryCompact ? root.dp(36) : (root.isCompact ? root.dp(72) : root.dp(92))
            iconSource: "qrc:/icons/settings.svg"
            label: root.isVeryCompact ? "" : qsTr("Settings")
            boldIcon: true
            onClicked: root.settingsClicked()
        }

        Item { Layout.fillWidth: true }

        MouseArea {
            id: weatherArea
            Layout.preferredWidth: root.isVeryCompact ? root.dp(92) : (root.isCompact ? root.dp(108) : root.dp(136))
            Layout.preferredHeight: root.dp(36)
            hoverEnabled: true
            onClicked: root.weatherClicked()

            scale: weatherArea.pressed ? 0.952 : 1.0
            Behavior on scale {
                NumberAnimation {
                    duration: weatherArea.pressed ? 75 : 180
                    easing.type: weatherArea.pressed ? Easing.OutQuad : Easing.OutBack
                    easing.overshoot: 1.12
                }
            }

            LiquidGlassSurface {
                anchors.fill: parent
                cornerRadius: root.chipRadius
                materialVariant: LiquidGlassSurface.MaterialVariant.Clear
                baseOpacity: weatherArea.pressed ? 0.28 : 0.20
                tintColor: Qt.rgba(0.75, 0.88, 1.0, weatherArea.pressed ? 0.18 : 0.10)
                tintStrength: 0.24
                blurAmount: 0.28
                distortionStrength: 0.026
                dispersion: 0.30
                lensMagnification: 0.34
                highlightIntensity: weatherArea.pressed ? 1.0 : (weatherArea.containsMouse ? 0.92 : 0.76)
                hovered: weatherArea.containsMouse
                pressed: weatherArea.pressed
                pointerPosition: Qt.point(weatherArea.mouseX, weatherArea.mouseY)
            }

            Rectangle {
                anchors.fill: parent
                radius: root.chipRadius
                color: "transparent"
                border.width: 1
                border.color: weatherArea.pressed ? Qt.rgba(1, 1, 1, 0.38)
                                                  : (weatherArea.containsMouse ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(1, 1, 1, 0.16))
            }

            Row {
                anchors.centerIn: parent
                spacing: root.dp(6)

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: root.getTopBarWeatherIcon()
                    sourceSize.width: root.dp(20)
                    sourceSize.height: root.dp(20)
                    width: root.dp(20)
                    height: root.dp(20)
                    fillMode: Image.PreserveAspectFit
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 0

                    Text {
                        text: root.getTopBarWeatherText()
                        color: "#98dfff"
                        font.pixelSize: root.isVeryCompact ? root.fs(9.5) : (root.isCompact ? root.fs(10) : root.fs(11))
                        font.bold: true
                    }

                    Text {
                        text: appController.weatherLocation.length > 0 ? appController.weatherLocation : qsTr("Tap to view forecast")
                        color: "#7f9aac"
                        font.pixelSize: root.isVeryCompact ? root.fs(7.5) : (root.isCompact ? root.fs(8) : root.fs(9))
                        elide: Text.ElideRight
                        width: root.isVeryCompact ? root.dp(56) : implicitWidth
                    }
                }
            }
        }

        MouseArea {
            id: calendarArea
            Layout.minimumWidth: timeCol.implicitWidth + root.dp(6)
            Layout.preferredWidth: timeCol.implicitWidth + root.dp(6)
            Layout.preferredHeight: root.dp(36)
            Layout.alignment: Qt.AlignVCenter
            Layout.fillWidth: false
            onClicked: root.calendarClicked()

            Column {
                id: timeCol
                anchors.right: parent.right
                anchors.rightMargin: root.dp(4)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0

                Text {
                    anchors.right: parent.right
                    text: appController.currentDateText
                    color: "#c3d5e2"
                    font.pixelSize: root.isVeryCompact ? root.fs(8.5) : (root.isCompact ? root.fs(9) : root.fs(10))
                    font.bold: true
                    horizontalAlignment: Text.AlignRight
                    renderType: Text.NativeRendering
                }

                Text {
                    anchors.right: parent.right
                    text: appController.currentClockText
                    color: "#f0f6fb"
                    font.pixelSize: root.isVeryCompact ? root.fs(15) : (root.isCompact ? root.fs(16) : root.fs(18))
                    font.bold: true
                    horizontalAlignment: Text.AlignRight
                    renderType: Text.NativeRendering
                }
            }
        }
    }
}
