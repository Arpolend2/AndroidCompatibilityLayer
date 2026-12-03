import QtQuick 2.0
import Sailfish.Silica 1.0
import "../../qml"

ApplicationWindow {
    id: root
    width: 800
    height: 400
    visible: true
    property bool failed: false
    property var bridge
    property int step: 0
    readonly property string pixel: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGP4DwQACfsD/fteaysAAAAASUVORK5CYII="

    function check(condition, message) {
        if (!condition) {
            failed = true
            console.error("TEST_FAIL: " + message)
        }
    }
    function find(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (var i = 0; i < item.children.length; ++i) {
            var found = find(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function model(icons) {
        return {kind: "textEditor",
                anchor: {x: 400, y: 400, width: 300, height: 72,
                         screenWidth: 2000, screenHeight: 1200, paddingLeft: 32, paddingRight: 0, textSize: 32},
                icons: icons,
                editor: {text: "Editable", selectionStart: 2, selectionEnd: 4,
                         composingStart: -1, composingEnd: -1, inputType: 1, revision: 1, ack: 0,
                         enabled: true, hint: "", error: ""}}
    }
    QtObject {
        id: fakeHost
        property int closed: 0
        signal nativeUiRequest(int operation, int id, string payload)
        signal nativeUiHostLost()
        function setNativeUiReady(value) {}
        function nativeUiAction(id, op, arg) { return true }
        function nativeUiClosed(id) { closed = id }
        function attachNativeTextInput(editor, id, state) {
            editor.text = state.text
            editor.select(state.selectionStart, state.selectionEnd)
            return true
        }
        function nativeTextImeAction(id) {}
    }
    initialPage: Component {
        Page {
            allowedOrientations: Orientation.All
            AndroidNativeUi {
                host: fakeHost
                navigation: pageStack
                Component.onCompleted: root.bridge = this
            }
        }
    }
    Timer {
        interval: 400
        repeat: true
        running: true
        onTriggered: {
            var icons = [{source: root.pixel, x: 8, y: 12, width: 24, height: 24}]
            if (!root.bridge) return
            var editor, icon, field, previousWidth
            switch (root.step++) {
            case 0:
                fakeHost.nativeUiRequest(1, 35, JSON.stringify(root.model(icons)))
                break
            case 1:
                editor = root.bridge.activeTextEditor
                icon = root.find(editor, "nativeUiAppTextIcon")
                field = root.find(editor, "nativeUiAppTextInput")
                root.check(editor && icon && field && icon.status === Image.Ready
                           && Math.abs(icon.x - 8 * editor.width / 300) < 0.1
                           && Math.abs(icon.y - 12 * editor.height / 72) < 0.1
                           && field.selectionStart === 2 && field.selectionEnd === 4,
                           "native icon is decoded and positioned without changing selection")
                fakeHost.nativeUiRequest(2, 35, JSON.stringify(root.model([])))
                break
            case 2:
                root.check(!root.find(root.bridge.activeTextEditor, "nativeUiAppTextIcon"),
                           "removed or unrecognized icon is not drawn")
                previousWidth = root.width
                root.width = root.height
                root.height = previousWidth
                fakeHost.nativeUiRequest(2, 35, JSON.stringify(root.model(icons)))
                break
            case 3:
                editor = root.bridge.activeTextEditor
                icon = root.find(editor, "nativeUiAppTextIcon")
                root.check(editor && icon && icon.status === Image.Ready
                           && Math.abs(icon.x - 8 * editor.width / 300) < 0.1
                           && Math.abs(icon.y - 12 * editor.height / 72) < 0.1,
                           "native icon follows orientation and scaling")
                fakeHost.nativeUiRequest(3, 35, "")
                break
            case 4:
                root.check(fakeHost.closed === 35 && !root.bridge.activeTextEditor,
                           "native editor and icons close together")
                if (!root.failed) console.log("TEST_PASS: native text decoration")
                Qt.quit()
            }
        }
    }
}
