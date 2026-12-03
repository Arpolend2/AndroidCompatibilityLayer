import QtQuick 2.0
import AndroidCompatibilityLayer.Preview 1.0

Item {
    id: fade
    objectName: "backBlurFade"
    property var player
    property bool fading: false
    property bool syntheticGlass: false
    property bool darkTheme: false
    property color accentColor: "steelblue"
    anchors.fill: parent
    visible: false

    function start(kind) {
        fading = false
        visible = false
        animation.stop()
        syntheticGlass = kind === "glass"
        opacity = 1
        fading = true
        visible = true
        console.info(syntheticGlass ? "Back preview: synthetic glass fade started"
                                    : "Back preview: blur fade started")
        animation.start()
    }

    function cancel() {
        fading = false
        visible = false
        animation.stop()
        if (player) player.clearBackBlurFade()
    }

    Connections {
        target: fade.player
        onBackPreviewChanged: {
            if (fade.fading && !fade.syntheticGlass && !fade.player.hasBackBlurFade())
                fade.cancel()
        }
    }
    BackFallbackGlass {
        anchors.fill: parent
        requested: fade.visible && fade.syntheticGlass
        darkTheme: fade.darkTheme
        accentColor: fade.accentColor
    }
    Loader {
        anchors.fill: parent
        active: fade.visible && !fade.syntheticGlass
        sourceComponent: Component {
            PreviewSurface {
                backPreview: true
                frozenBackBlur: true
                Component.onCompleted: player = fade.player
            }
        }
    }
    NumberAnimation {
        id: animation
        target: fade
        property: "opacity"
        from: 1
        to: 0
        duration: 500
        onRunningChanged: {
            if (!running && fade.fading) fade.cancel()
        }
    }
    Component.onDestruction: cancel()
}
