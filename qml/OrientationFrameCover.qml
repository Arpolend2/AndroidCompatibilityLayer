import QtQuick 2.0

Rectangle {
    id: cover
    objectName: "orientationFrameCover"
    property var player
    readonly property bool waiting: player && player.orientationFramePending
    anchors.fill: parent
    color: "black"
    opacity: waiting ? 1 : 0
    visible: opacity > 0
    z: 50

    onWaitingChanged: {
        fadeIn.stop()
        if (waiting)
            opacity = 1
        else if (opacity > 0)
            fadeIn.start()
    }

    NumberAnimation {
        id: fadeIn
        target: cover
        property: "opacity"
        from: 1
        to: 0
        duration: 140
    }
}
