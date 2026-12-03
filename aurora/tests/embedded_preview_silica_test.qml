import QtQuick 2.0
import Sailfish.Silica 1.0
import "../../qml" as Manager

ApplicationWindow {
    id: root
    property var launcher
    property var guest
    property int stops: 0
    property int cancels: 0
    function openGuest() {
        guest = pageStack.push(guestComponent, { "player": player, "stack": pageStack }, PageStackAction.Immediate)
    }
    function openGuestAnimated() {
        guest = pageStack.push(guestComponent, { "player": player, "stack": pageStack }, PageStackAction.Animated)
    }
    function openStore() {
        guest = pageStack.push(guestComponent, { "player": player, "stack": pageStack, "storeMode": true }, PageStackAction.Immediate)
    }
    function openPicker() { player.showPicker("1", ["*"]) }
    QtObject {
        id: player
        property bool showStatus: false
        property string status: ""
        property int backGestureEdgeDp: 32
        property bool nativeSceneAvailable: false
        property bool splashPresented: false
        property int nativeSceneWidth: 0
        property int nativeSceneHeight: 0
        property var composition: null
        signal showPicker(string token, var filters)
        function attachNativeSceneComposition(item) { composition = item }
        function detachNativeSceneComposition(item) { if (composition === item) composition = null }
        function setUiReady(ready) {}
        function setStorePageActive(active) { return true }
        function stop() { root.stops++ }
        function canceled(token) { root.cancels++ }
        function selected(token, path) {}
        function showFailed(token) { throw new Error("picker failed") }
    }
    initialPage: Component {
        Page { Component.onCompleted: root.launcher = this }
    }
    Component {
        id: guestComponent
        Manager.EmbeddedMicrogPage { onClosed: root.guest = null }
    }
}
