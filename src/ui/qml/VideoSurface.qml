import QtQuick
import HomeGui 1.0

Item {
    id: surfaceRoot
    property alias framePresented: videoItem.framePresented
    property alias hasAudio: videoItem.hasAudio
    property bool audioMuted: true

    VideoItem {
        id: videoItem
        anchors.fill: parent
        source: appController.videoSource
        backend: appController.videoBackend
        decoder: appController.videoDecoder
        sharedFrameKey: appController.videoSource.toString()
        publishFrames: true
        standbySources: globalState.standbyVideoStreamUrls
        audioMuted: surfaceRoot.audioMuted
                    || globalState.talkbackActive
                    || globalState.intercomRecording
                    || (typeof appController !== "undefined" && (appController.voipActive || appController.isScreenOff))
        autoPlay: appController.videoEnabled && !appController.isScreenOff
        networkOnline: appController.networkOnline

        onActiveDecoderChanged: {
            if (activeDecoder) {
                globalState.activeVideoDecoder = activeDecoder
            }
        }
    }
}
