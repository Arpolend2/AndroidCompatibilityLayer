import QtQuick 2.6
import Sailfish.Silica 1.0

Item {
    id: root
    objectName: "libraryDownloadIndicator"
    property bool paused: false
    property real offset: 0
    width: Theme.itemSizeExtraSmall
    height: width

    Icon {
        objectName: "libraryDownloadIndicatorIcon"
        anchors.centerIn: parent
        width: root.paused ? Theme.iconSizeSmall : root.width
        height: width
        source: root.paused ? "image://theme/icon-cover-pause" : "image://theme/icon-m-download"
        transform: Translate { y: root.paused ? 0 : root.offset }
    }

    SequentialAnimation on offset {
        objectName: "libraryDownloadAnimation"
        running: root.visible && !root.paused
        loops: Animation.Infinite
        NumberAnimation { from: -Theme.dp(4); to: Theme.dp(4); duration: 650; easing.type: Easing.InOutSine }
        NumberAnimation { from: Theme.dp(4); to: -Theme.dp(4); duration: 650; easing.type: Easing.InOutSine }
    }
}
