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
                id: flickable
                objectName: "runtimeErrorFlickable"
                anchors.fill: parent
                contentHeight: Math.max(height, content.y + content.height + Theme.paddingLarge)
                Column {
                    id: content
                    objectName: "runtimeErrorContent"
                    x: Theme.horizontalPageMargin
                    y: Math.max(Theme.paddingLarge, (flickable.height - height) / 2)
                    width: Math.max(0, flickable.width - 2 * Theme.horizontalPageMargin)
                    spacing: Theme.paddingLarge
                    Label {
                        width: parent.width
                        color: Theme.errorColor
                        wrapMode: Text.Wrap
                        text: qsTr("The shared ACL runtime is unavailable or incompatible. Update the manager and recreate this app if necessary. The manager and the app must be signed with the same key.")
                    }
                    Label {
                        width: parent.width
                        font.pixelSize: Theme.fontSizeExtraSmall
                        wrapMode: Text.WrapAnywhere
                        text: nativeRuntimeDiagnostic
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
        }
    }
}
