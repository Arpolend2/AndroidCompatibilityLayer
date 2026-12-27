import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.KeepAlive 1.2
import AndroidCompatibilityLayer.Preview 1.0

Page {
    id: page
    DisplayBlanking {
        objectName: "androidDisplayBlanking"
        preventBlanking: Qt.application.active && page.status === PageStatus.Active &&
                         !!page.player && page.player.screenAwakeRequested
    }
    property var player
    property var stack
    property bool storeMode: false
    property var navigationPicker: null
    signal closed()
    Component.onCompleted: {
        if (storeMode && !player.setStorePageActive(true))
            console.error("Could not resume Aurora Store")
    }
    Component.onDestruction: {
        if (pickerStack.pending)
            player.canceled(pickerStack.pending.properties.requestToken)
        if (storeMode) {
            if (!player.setStorePageActive(false))
                console.error("Could not pause Aurora Store")
        } else {
            player.stop()
        }
        closed()
    }
    AndroidFilePicker {
        host: page.player
        stack: pickerStack
        allowedOrientations: page.allowedOrientations
    }
    AndroidNativeUi {
        host: page.player
        stack: pickerStack
        navigation: page.stack
        allowedOrientations: page.allowedOrientations
    }
    Item {
        id: pickerStack
        property var pending: null
        function push(component, properties) {
            if (page.navigationPicker)
                return page.navigationPicker(component, properties, pickerStack)
            if (pending) return null
            if (page.stack.currentPage === page && page.status === PageStatus.Active && !page.stack.busy)
                return page.stack.push(component, properties)
            pending = { "component": component, "properties": properties }
            pickerTimer.restart()
            return pickerStack
        }
    }
    Timer {
        id: pickerTimer
        interval: 0
        onTriggered: {
            if (!pickerStack.pending || page.stack.busy || page.stack.currentPage !== page ||
                    page.status !== PageStatus.Active) return
            var request = pickerStack.pending
            pickerStack.pending = null
            if (!page.stack.push(request.component, request.properties))
                page.player.showFailed(request.properties.requestToken)
        }
    }
    Connections {
        target: page.stack
        onBusyChanged: pickerTimer.restart()
        onCurrentPageChanged: pickerTimer.restart()
    }
    onStatusChanged: pickerTimer.restart()
    NativeSceneComposition {
        objectName: "embeddedNativeScene"
        anchors.fill: parent
        player: page.player
        available: page.player ? page.player.nativeSceneAvailable : false
        sceneWidth: page.player ? page.player.nativeSceneWidth : 0
        sceneHeight: page.player ? page.player.nativeSceneHeight : 0
    }
    PreviewSurface {
        objectName: "embeddedPreviewSurface"
        anchors.fill: parent
        player: page.player
        edgeZoneWidth: Theme.dp(page.player.backGestureEdgeDp)
        pageOrientation: {
            switch (page.orientation) {
            case Orientation.Portrait: return Qt.PortraitOrientation
            case Orientation.Landscape: return Qt.LandscapeOrientation
            case Orientation.PortraitInverted: return Qt.InvertedPortraitOrientation
            case Orientation.LandscapeInverted: return Qt.InvertedLandscapeOrientation
            default: return Qt.PrimaryOrientation
            }
        }
    }
    OrientationFrameCover { player: page.player }
    Loader {
        objectName: "embeddedSplashLoader"
        anchors.fill: parent
        active: page.player && !page.player.splashPresented
        sourceComponent: Component {
            StandaloneSplash {
                iconSource: page.storeMode
                    ? Qt.resolvedUrl(Theme.colorScheme === Theme.LightOnDark
                                     ? "icons/cover-aurora-store-light.svg"
                                     : "icons/cover-aurora-store-dark.svg")
                    : ""
            }
        }
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        width: parent.width - 2 * Theme.horizontalPageMargin
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        visible: page.player && page.player.splashPresented && page.player.showStatus
        text: page.player ? page.player.status : ""
    }
}
