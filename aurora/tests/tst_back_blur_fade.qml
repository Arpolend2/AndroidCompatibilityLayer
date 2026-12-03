import QtQuick 2.0
import QtTest 1.0
import "../../qml" as Preview

TestCase {
    name: "BackBlurFade"
    when: windowShown
    visible: true
    width: 200
    height: 300

    QtObject {
        id: player
        property int cleared: 0
        property bool captured: true
        signal backPreviewChanged()
        function hasBackBlurFade() { return captured }
        function clearBackBlurFade() { ++cleared }
    }
    Rectangle {
        id: canvas
        width: 120
        height: 200
        color: "blue"
        Preview.BackBlurFade { id: fade; player: player }
    }

    function test_fade() {
        compare(fade.visible, false)
        fade.start()
        compare(fade.visible, true)
        compare(fade.opacity, 1)
        var surface = findChild(fade, "backBlurFakeSurface")
        verify(surface && surface.safeBinding, "the blur surface must not replace the live renderer")
        wait(45)
        verify(fade.opacity > 0 && fade.opacity < 1, "blur should be partially transparent")
        var image = grabImage(canvas)
        verify(image.red(10, 10) > 0 && image.blue(10, 10) > 0,
               "blur should blend with the page underneath: red=" + image.red(10, 10) +
               " blue=" + image.blue(10, 10) + " size=" + image.width + "x" + image.height)
        tryCompare(fade, "visible", false, 700)
        verify(player.cleared > 0)
    }
    function test_landscapeAndCancel() {
        canvas.width = 200
        canvas.height = 120
        compare(fade.width, 200)
        compare(fade.height, 120)
        fade.start()
        wait(45)
        var image = grabImage(canvas)
        verify(image.red(10, 10) > 0 && image.blue(10, 10) > 0,
               "landscape blur should blend with the page underneath")
        fade.cancel()
        compare(fade.visible, false)
        verify(player.cleared > 0)
    }
    function test_invalidation() {
        player.captured = true
        fade.start()
        player.captured = false
        player.backPreviewChanged()
        compare(fade.visible, false)
        player.captured = true
    }
    function test_syntheticGlassFades() {
        fade.start("glass")
        compare(fade.syntheticGlass, true)
        var glass = findChild(fade, "backFallbackGlass")
        verify(glass && glass.requested)
        compare(findChild(glass, "backFallbackAccentOne").rotation, -24)
        compare(findChild(glass, "backFallbackAccentTwo").rotation, 28)
        wait(45)
        verify(fade.opacity > 0 && fade.opacity < 1)
        tryCompare(fade, "visible", false, 700)
    }
    function test_hiddenPageReleasesFrame() {
        var clears = player.cleared
        fade.start()
        canvas.visible = false
        wait(150)
        verify(!fade.fading && player.cleared > clears)
        canvas.visible = true
    }
}
