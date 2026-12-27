import QtQuick 2.0
import QtTest 1.0
import "../../qml" as Preview

TestCase {
    name: "OrientationFrameCover"
    when: windowShown
    width: 200
    height: 300
    visible: true

    QtObject {
        id: player
        property bool orientationFramePending: false
    }

    Item {
        width: 200
        height: 300
        Preview.OrientationFrameCover { id: cover; player: player }
    }

    function test_waitAndFade() {
        compare(cover.visible, false)
        player.orientationFramePending = true
        compare(cover.opacity, 1)
        wait(200)
        compare(cover.opacity, 1)
        player.orientationFramePending = false
        wait(50)
        verify(cover.opacity > 0 && cover.opacity < 1)
        tryCompare(cover, "visible", false, 400)
    }

    function test_rotationDuringFade() {
        player.orientationFramePending = true
        compare(cover.opacity, 1)
        player.orientationFramePending = false
        wait(50)
        player.orientationFramePending = true
        compare(cover.opacity, 1)
        wait(200)
        compare(cover.opacity, 1)
        player.orientationFramePending = false
        tryCompare(cover, "visible", false, 400)
    }
}
