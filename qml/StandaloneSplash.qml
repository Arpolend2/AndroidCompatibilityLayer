import QtQuick 2.0
import Sailfish.Silica 1.0

Item {
    id: root
    property url iconSource
    property url fallbackIconSource
    property color startColor: Theme.highlightColor
    property color endColor: Theme.overlayBackgroundColor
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
    Item {
        id: iconFrame
        anchors.centerIn: parent
        width: Math.min(Theme.iconSizeExtraLarge, root.width * 0.45, root.height * 0.35)
        height: width
        layer.enabled: true
        layer.effect: ShaderEffect {
            property variant source
            property real cornerRadius: 0.20
            fragmentShader: "
                varying highp vec2 qt_TexCoord0;
                uniform sampler2D source;
                uniform lowp float qt_Opacity;
                uniform highp float cornerRadius;
                void main() {
                    highp vec2 edgeDistance = abs(qt_TexCoord0 - vec2(0.5)) * 2.0;
                    highp vec2 cornerOffset = max(edgeDistance - vec2(1.0 - cornerRadius), vec2(0.0));
                    highp float distanceToCorner = length(cornerOffset) - cornerRadius;
                    highp float mask = 1.0 - smoothstep(-0.012, 0.012, distanceToCorner);
                    gl_FragColor = texture2D(source, qt_TexCoord0) * mask * qt_Opacity;
                }"
        }
        Image {
            id: appIcon
            objectName: "standaloneSplashIcon"
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: Math.max(1, Math.ceil(width))
            sourceSize.height: Math.max(1, Math.ceil(height))
            source: root.iconSource
        }
        Image {
            id: installedIcon
            objectName: "standaloneSplashInstalledIcon"
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            visible: appIcon.status !== Image.Ready
            source: root.fallbackIconSource
        }
        Image {
            objectName: "standaloneSplashGenericIcon"
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            visible: appIcon.status !== Image.Ready && installedIcon.status !== Image.Ready
            source: "image://theme/icon-m-file-apk"
        }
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
