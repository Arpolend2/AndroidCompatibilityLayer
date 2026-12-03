import QtQuick 2.0
import Sailfish.Silica 1.0

Item {
    id: root
    property url iconSource
    property color startColor: Theme.highlightColor
    property color endColor: Theme.overlayBackgroundColor
    property string statusText
    property var diagnosticLog
    clip: true

    Rectangle {
        anchors.fill: parent
        color: Theme.overlayBackgroundColor
    }
    Rectangle {
        objectName: "standaloneSplashGradient"
        property real diagonal: Math.sqrt(root.width * root.width + root.height * root.height)
        width: diagonal * 2
        height: diagonal > 0 ? 2 * root.width * root.height / diagonal : 0
        anchors.centerIn: parent
        rotation: -Math.atan2(root.height, root.width) * 180 / Math.PI
        gradient: Gradient {
            GradientStop { position: 0; color: root.startColor }
            GradientStop { position: 1; color: root.endColor }
        }
        opacity: 0.8
    }
    Image {
        id: appIcon
        objectName: "standaloneSplashIcon"
        anchors.centerIn: parent
        width: Math.min(Theme.iconSizeExtraLarge, root.width * 0.45, root.height * 0.35)
        height: width
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        sourceSize.width: Math.max(1, Math.ceil(width))
        sourceSize.height: Math.max(1, Math.ceil(height))
        source: root.iconSource
    }
    Image {
        anchors.fill: appIcon
        fillMode: Image.PreserveAspectFit
        visible: appIcon.status === Image.Error || appIcon.status === Image.Null
        source: "image://theme/icon-m-file-apk"
    }
    Label {
        objectName: "standaloneSplashStatus"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: appIcon.bottom
        anchors.topMargin: Theme.paddingSmall
        width: Math.max(0, root.width - 2 * Theme.horizontalPageMargin)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: root.statusText
    }
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        width: Math.min(parent.width, Theme.dp(500))
        height: Math.min(logText.contentHeight + 2 * Theme.paddingSmall, parent.height * 0.25)
        color: "#99000000"
        visible: logText.text.length > 0
        clip: true
        Label {
            id: logText
            x: Theme.paddingSmall
            y: parent.height - height - Theme.paddingSmall
            width: parent.width - 2 * x
            font.pixelSize: Theme.fontSizeExtraSmall
            color: "white"
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
        }
    }
    Timer {
        interval: 500
        running: root.visible
        repeat: true
        triggeredOnStart: true
        onTriggered: logText.text = root.diagnosticLog ? root.diagnosticLog.overlayText() : ""
    }
}
