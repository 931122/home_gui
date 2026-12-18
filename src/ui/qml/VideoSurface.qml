import QtQuick
import HomeGui 1.0

Item {
    id: surfaceRoot
    property alias framePresented: videoItem.framePresented
    property alias hasAudio: videoItem.hasAudio
    property bool audioMuted: true
    property bool multiView: false
    property var unmutedSources: []

    VideoItem {
        id: videoItem
        anchors.fill: parent
        source: appController.videoSource
        backend: appController.videoBackend
        decoder: appController.videoDecoder
        sharedFrameKey: appController.videoSource.toString()
        publishFrames: true
        multiView: surfaceRoot.multiView
        standbySources: globalState.standbyVideoStreamUrls
        unmutedSources: (globalState.intercomRecording
                         || (typeof appController !== "undefined" && (appController.voipActive || appController.isScreenOff)))
                        ? []
                        : surfaceRoot.unmutedSources
        audioDucking: false
        audioMuted: surfaceRoot.audioMuted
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
