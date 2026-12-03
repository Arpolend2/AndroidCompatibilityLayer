import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Configuration 1.0
import "AuroraOrientation.js" as AuroraOrientation

ApplicationWindow {
    id: root
    property var systemOrientationLock: orientationLock.value
    ConfigurationValue {
        id: orientationLock
        key: "/lipstick/orientationLock"
        defaultValue: "dynamic"
    }
    function auroraOrientations() {
        return AuroraOrientation.allowedOrientations(systemOrientationLock, defaultAllowedOrientations,
                                                      Orientation.Portrait, Orientation.Landscape,
                                                      Orientation.PortraitInverted, Orientation.LandscapeInverted)
    }
    allowedOrientations: auroraOrientations()
    initialPage: Component {
        Page {
            objectName: "runtimeErrorPage"
            allowedOrientations: root.auroraOrientations()
            SilicaFlickable {
                id: errorFlickable
                objectName: "runtimeErrorFlickable"
                anchors.fill: parent
                contentHeight: Math.max(height, errorContent.y + errorContent.height + Theme.paddingLarge)
                Column {
                    id: errorContent
                    objectName: "runtimeErrorContent"
                    x: Theme.horizontalPageMargin
                    y: Math.max(Theme.paddingLarge, (errorFlickable.height - height) / 2)
                    width: Math.max(0, errorFlickable.width - 2 * Theme.horizontalPageMargin)
                    spacing: Theme.paddingLarge
                    Rectangle {
                        width: parent.width
                        height: message.height + 2 * Theme.paddingMedium
                        color: Theme.rgba(Theme.errorColor, 0.9)
                        Label {
                            id: message
                            x: Theme.paddingMedium
                            y: Theme.paddingMedium
                            width: Math.max(0, parent.width - 2 * x)
                            wrapMode: Text.Wrap
                            text: runtimeIncompatible
                                ? qsTr("The shared Android runtime is incompatible. Recreate the RPM in the manager and reinstall it.")
                                : qsTr("The shared Android runtime is unavailable. This app requires the manager and access to its runtime. The manager and this app must be signed with the same key.")
                        }
                    }
                    Button {
                        objectName: "runtimeErrorClose"
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Close")
                        onClicked: Qt.quit()
                    }
                }
                VerticalScrollDecorator {}
            }
            Rectangle {
                objectName: "diagnosticOverlay"
                anchors.top: parent.top
                anchors.left: parent.left
                width: Math.min(parent.width, Theme.dp(500))
                height: Math.min(overlayLabel.contentHeight + 2 * Theme.paddingSmall, parent.height * 0.25)
                color: "#99000000"
                visible: overlayLabel.text.length > 0
                clip: true
                Label {
                    id: overlayLabel
                    objectName: "diagnosticOverlayText"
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
                running: true
                repeat: true
                triggeredOnStart: true
                onTriggered: overlayLabel.text = diagnosticLog.overlayText()
            }
        }
    }
}
