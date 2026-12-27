import QtQuick 2.0

Item {
    id: fade
    objectName: "backBlurFade"
    property var player
    property bool fading: false
    property bool syntheticGlass: true
    property bool darkTheme: false
    property color accentColor: "steelblue"
    anchors.fill: parent
    visible: false

    function start(kind) {
        cancel()
        opacity = 1
        fading = true
        visible = true
        console.info("Back preview: synthetic glass fade started")
        animation.start()
    }

    function cancel() {
        fading = false
        visible = false
        animation.stop()
    }

    BackFallbackGlass {
        anchors.fill: parent
        requested: fade.visible
        darkTheme: fade.darkTheme
        accentColor: fade.accentColor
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
