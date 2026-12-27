import QtQuick 2.0
import QtTest 1.0
import "../../qml" as Preview

TestCase {
    name: "BackGlassFade"
    when: windowShown
    visible: true
    width: 200
    height: 300

    Rectangle {
        id: canvas
        width: 120
        height: 200
        color: "blue"
        Preview.BackBlurFade { id: fade }
    }

    function test_syntheticGlassFades() {
        fade.start("glass")
        verify(fade.visible)
        var glass = findChild(fade, "backFallbackGlass")
        verify(glass && glass.requested)
        wait(45)
        verify(fade.opacity > 0 && fade.opacity < 1)
        tryCompare(fade, "visible", false, 700)
    }
    function test_landscapeAndCancel() {
        canvas.width = 200
        canvas.height = 120
        compare(fade.width, 200)
        compare(fade.height, 120)
        fade.start("glass")
        fade.cancel()
        compare(fade.visible, false)
    }
}
