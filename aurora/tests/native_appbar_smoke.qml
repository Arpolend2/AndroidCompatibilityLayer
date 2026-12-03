import QtQuick 2.0
import Sailfish.Silica 1.0
import "../../qml"

ApplicationWindow {
    id: root
    width: 800
    height: 400
    visible: true
    property var bridge
    property int step: 0
    property bool failed: false
    property bool menuChecked: false
    property string failureMessage: ""
    readonly property string pixel: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGP4DwQACfsD/fteaysAAAAASUVORK5CYII="
    property var model: ({
        title: "Title", subtitle: "Subtitle", revision: 1, logo: pixel,
        anchor: {x: 0, y: 0, width: 800, height: 72, screenWidth: 800, screenHeight: 400},
        items: [{text: "First", description: "First action", icon: pixel, enabled: true},
                {text: "Disabled", description: "", icon: "", enabled: false}]
    })
    function check(condition, message) {
        if (!condition) {
            failed = true
            failureMessage += message + "; "
            console.error("TEST_FAIL: " + message)
        }
    }
    function findGesture(item) {
        if (!item) return null
        if (item.gestureEnabled !== undefined && item.activeButtonsCount !== undefined) return item
        for (var i = 0; i < item.children.length; i++) {
            var found = findGesture(item.children[i])
            if (found) return found
        }
        return null
    }
    function find(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (var i = 0; i < item.children.length; i++) {
            var found = find(item.children[i], name)
            if (found) return found
        }
        return null
    }
    QtObject {
        id: fakeHost
        property bool ready: false
        property int actionId: 0
        property int action: 0
        property int value: 0
        property int closed: 0
        property var actionPoint: null
        signal nativeUiRequest(int operation, int id, string payload)
        signal nativeUiHostLost()
        function setNativeUiReady(value) { ready = value }
        function nativeUiAction(id, op, arg) { actionId = id; action = op; value = arg; return true }
        function nativeUiTextAction(id, payload) {
            var data = JSON.parse(payload)
            actionPoint = data
            return nativeUiAction(id, 1, data.value)
        }
        function nativeUiClosed(id) { closed = id }
    }
    initialPage: Component {
        Page {
            allowedOrientations: Orientation.All
            AndroidNativeUi {
                id: ui
                host: fakeHost
                stack: pageStack
                navigation: pageStack
                Component.onCompleted: root.bridge = ui
            }
        }
    }
    Timer {
        interval: 300
        repeat: true
        running: true
        onTriggered: {
            switch (root.step++) {
            case 0:
                root.check(fakeHost.ready && root.bridge, "bridge ready")
                fakeHost.nativeUiRequest(6, 100, JSON.stringify(root.model))
                break
            case 1:
                var overlay = root.bridge.activeAppBar
                var bar = root.find(overlay, "nativeUiAppBar")
                var button = root.find(overlay, "nativeUiAppBarButton")
                root.check(overlay && bar && button && bar.enabled && overlay.visible
                           && bar.headerText === "Title" && bar.subHeaderText === "Subtitle"
                           && button.icon.status === Image.Ready
                           && bar.iconContainer.imageItem.status === Image.Ready
                           && fakeHost.actionId === 100 && fakeHost.action === 1 && fakeHost.value === -1,
                           "real AppBar is ready with its buttons and header")
                if (bar) bar._updateActiveButtons()
                var gesture = root.findGesture(bar)
                root.check(gesture && gesture.gestureEnabled && gesture.activeButtonsCount === 1,
                           "native pulley gesture is enabled with exactly one eligible action")
                var sceneRoot = overlay.parent
                while (sceneRoot.parent) sceneRoot = sceneRoot.parent
                var spaces = []
                overlay.findGestureSpace(sceneRoot.safeZone || sceneRoot, spaces)
                if (gesture && gesture.verticalGesture)
                    root.check(spaces.length === 1, "attached Aurora pulley coordinate space is discoverable")
                var testZone = Qt.createQmlObject('import QtQuick 2.0; Item { property real zoneDiameter: 1; property real zoneDiameterMax: 2; property real zoneCenterPadding: 1 }', root.safeZone)
                spaces = []
                overlay.findGestureSpace(root.safeZone, spaces)
                root.check(spaces.indexOf(testZone) >= 0, "Aurora gesture space is found under the safe zone")
                testZone.destroy()
                var space = Qt.createQmlObject('import QtQuick 2.0; Item { width: 400; height: 300; x: 90; y: 30; scale: 0.8 }', overlay.parent)
                var angles = [0, 90, 180, 270]
                for (var n = 0; n < angles.length; n++) {
                    space.rotation = angles[n]
                    var target = Qt.point(185, 110)
                    var local = space.mapFromItem(overlay.parent, target.x, target.y)
                    var mapped = overlay.gesturePoint({
                        horizontalGesture: {currentCoordinate: local.x},
                        verticalGesture: {currentCoordinate: local.y}
                    }, space)
                    root.check(Math.abs(mapped.x - target.x) < 0.01 && Math.abs(mapped.y - target.y) < 0.01,
                               "gesture coordinates map through rotation " + angles[n])
                }
                space.destroy()
                if (bar && gesture && gesture.status === 0) {
                    bar.close()
                    gesture.statusChanged()
                }
                if (button) button.clicked(null)
                root.check(fakeHost.actionId === 100 && fakeHost.action === 1 && fakeHost.value === 65536,
                           "button action carries its model revision")
                if (button) {
                    var expected = button.mapToItem(overlay.parent, button.width / 2, button.height / 2)
                    overlay.selectAction(button, {x: button.width / 2, y: button.height / 2}, 0)
                    var scale = Math.min(overlay.parent.width / 800, overlay.parent.height / 400)
                    var expectedX = Math.max(0, Math.min(799,
                            Math.round((expected.x - (overlay.parent.width - 800 * scale) / 2) / scale)))
                    var expectedY = Math.max(0, Math.min(399,
                            Math.round((expected.y - (overlay.parent.height - 400 * scale) / 2) / scale)))
                    root.check(fakeHost.actionPoint && fakeHost.actionPoint.x === expectedX
                               && fakeHost.actionPoint.y === expectedY && fakeHost.value === 65536,
                               "native button forwards its release in Android screen coordinates: "
                               + JSON.stringify(fakeHost.actionPoint) + " expected=" + expectedX + "," + expectedY)
                }
                root.model = {
                    title: "Updated", subtitle: "", revision: 2, logo: root.pixel,
                    anchor: root.model.anchor,
                    items: [{text: "Updated action", description: "", icon: "", enabled: true}]
                }
                fakeHost.nativeUiRequest(7, 100, JSON.stringify(root.model))
                break
            case 2:
                overlay = root.bridge.activeAppBar
                bar = root.find(overlay, "nativeUiAppBar")
                button = root.find(overlay, "nativeUiAppBarButton")
                root.check(bar && bar.opened, "idle gesture restores a collapsed native AppBar")
                root.check(bar && bar.headerText === "Updated" && button && button.text === "Updated action",
                           "updates replace title and actions")
                if (button) button.clicked(null)
                root.check(fakeHost.value === 131072, "updated action uses new revision")
                fakeHost.nativeUiRequest(1, 200, JSON.stringify({
                    kind: "menu", revision: 1,
                    anchor: {x: 400, y: 1, width: 1, height: 1, screenWidth: 800, screenHeight: 400},
                    items: [{title: "Menu action", enabled: true}]
                }))
                break
            case 3:
                overlay = root.bridge.activeAppBar
                var menu = root.bridge.activeMenu
                var menuButton = root.find(menu, "nativeUiMenuItem0")
                root.check(overlay && overlay.visible && !overlay.enabled && menu && menu.opened && menuButton,
                           "native AppBar remains visible without input while the popup is open")
                root.check(menu && menu.contentItem.parent.parent === overlay.parent.parent
                           && menu.contentItem.parent.z > overlay.parent.z,
                           "popup content is stacked above the native AppBar")
                if (menuButton) menuButton.clicked(null)
                root.check(fakeHost.actionId === 200 && fakeHost.action === 1 && fakeHost.value === 65536,
                           "popup selection is forwarded while the AppBar is visible")
                bar = root.find(overlay, "nativeUiAppBar")
                if (bar) bar.close()
                fakeHost.nativeUiRequest(3, 200, "")
                root.check(overlay.visible && overlay.enabled && bar && bar.opened,
                           "closing the popup restores both AppBar input and its native open state")
                root.menuChecked = true
                root.bridge.activeId = 200
                root.check(!overlay.visible, "modal native UI hides AppBar")
                if (bar) bar.close()
                root.bridge.activeId = 0
                root.check(overlay.visible && bar && bar.opened,
                           "returning to the page restores the native AppBar open state")
                root.width = 400
                root.height = 800
                break
            case 4:
                overlay = root.bridge.activeAppBar
                root.check(overlay && overlay.visible && overlay.width > 0 && overlay.height > 0
                           && overlay.x >= 0 && overlay.y >= 0
                           && overlay.x + overlay.width <= overlay.parent.width
                           && overlay.y + overlay.height <= overlay.parent.height,
                           "AppBar remains within the page after rotation")
                fakeHost.nativeUiRequest(8, 100, "")
                root.check(!root.bridge.activeAppBar && fakeHost.closed === 100, "AppBar closes independently")
                fakeHost.nativeUiRequest(6, 101, JSON.stringify(root.model))
                break
            case 5:
                root.check(root.bridge.activeAppBar && fakeHost.actionId === 101, "AppBar can reopen")
                fakeHost.action = 0
                root.model.logo = "data:image/png;base64,AAAA"
                root.model.revision = 3
                fakeHost.nativeUiRequest(7, 101, JSON.stringify(root.model))
                break
            case 6:
                root.check(fakeHost.actionId === 101 && fakeHost.action === 4,
                           "invalid logo reports failure instead of leaving a broken native bar")
                fakeHost.nativeUiHostLost()
                root.check(!root.bridge.activeAppBar, "host loss removes AppBar")
                fakeHost.action = 0
                root.model = {
                    title: "Title", subtitle: "", revision: 1, logo: "", strictLayout: true,
                    anchor: {x: 0, y: 0, width: 400, height: 72, screenWidth: 400, screenHeight: 800},
                    items: [{text: "First action", description: "", icon: "", enabled: true}]
                }
                fakeHost.nativeUiRequest(6, 102, JSON.stringify(root.model))
                break
            case 7:
                root.check(root.bridge.activeAppBar && root.bridge.activeAppBar.visible
                           && fakeHost.actionId === 102 && fakeHost.value === -1,
                           "strict layout accepts a fitting text button")
                fakeHost.action = 0
                root.model.items[0].text =
                        "A very long action label that cannot fit on this AppBar and must retain the Android panel"
                root.model.revision = 2
                fakeHost.nativeUiRequest(7, 102, JSON.stringify(root.model))
                break
            case 8:
                root.check(fakeHost.actionId === 102 && fakeHost.action === 4
                           && !root.bridge.activeAppBar.visible,
                           "strict layout rejects buttons outside the bar")
                fakeHost.nativeUiHostLost()
                root.width = 800
                root.height = 400
                root.model = {
                    title: "Title", subtitle: "", revision: 1, logo: "", strictLayout: true,
                    anchor: {x: 0, y: 0, width: 800, height: 72, screenWidth: 800, screenHeight: 400},
                    items: [{text: "Back", description: "", icon: "", enabled: true},
                            {text: "More", description: "", icon: "", enabled: true}]
                }
                fakeHost.nativeUiRequest(6, 103, JSON.stringify(root.model))
                break
            case 9:
                root.check(root.bridge.activeAppBar && root.bridge.activeAppBar.visible
                           && fakeHost.actionId === 103 && fakeHost.value === -1,
                           "strict layout accepts fitting buttons in landscape")
                root.check(root.menuChecked, "popup scenario completed")
                fakeHost.nativeUiRequest(1, 201, JSON.stringify({
                    kind: "menu", revision: 1,
                    anchor: {x: 400, y: 1, width: 1, height: 1, screenWidth: 800, screenHeight: 400},
                    items: [{title: "Landscape action", enabled: true}]
                }))
                break
            case 10:
                overlay = root.bridge.activeAppBar
                menu = root.bridge.activeMenu
                root.check(overlay && overlay.visible && !overlay.enabled && menu && menu.opened
                           && menu.contentItem.parent.parent === overlay.parent.parent
                           && menu.contentItem.parent.z > overlay.parent.z,
                           "landscape popup stays above the native AppBar")
                bar = root.find(overlay, "nativeUiAppBar")
                if (bar) bar.close()
                fakeHost.nativeUiRequest(3, 201, "")
                root.check(overlay.visible && overlay.enabled && bar && bar.opened,
                           "landscape AppBar reopens after closing popup")
                fakeHost.nativeUiHostLost()
                if (!root.failed) console.log("TEST_PASS: native AppBar")
                Qt.quit()
            }
        }
    }
}
