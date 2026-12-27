import QtQuick 2.0
import QtTest 1.0
import "../../qml" as Manager

TestCase {
    name: "SeasonalIcicles"
    when: windowShown
    visible: true
    width: 480
    height: 100

    Manager.SeasonalIcicles {
        id: icicles
        width: parent.width
        height: 28
    }

    function test_dates_data() {
        return [
            { tag: "before", date: new Date(2025, 11, 24), expected: false },
            { tag: "start", date: new Date(2025, 11, 25), expected: true },
            { tag: "year-end", date: new Date(2025, 11, 31), expected: true },
            { tag: "year-start", date: new Date(2026, 0, 1), expected: true },
            { tag: "end", date: new Date(2026, 0, 7), expected: true },
            { tag: "after", date: new Date(2026, 0, 8), expected: false },
            { tag: "next-year", date: new Date(2026, 11, 25), expected: true }
        ]
    }
    function test_dates(data) {
        icicles.currentDate = data.date
        compare(icicles.visible, data.expected)
    }
    function test_widths() {
        icicles.currentDate = new Date(2025, 11, 25)
        for (var i = 0; i < 2; ++i) {
            width = i ? 854 : 320
            compare(icicles.width, width)
            compare(icicles.height, 28)
            verify(icicles.visible)
        }
    }
    function test_image() {
        icicles.currentDate = new Date(2025, 11, 25)
        var imageItem = findChild(icicles, "iciclesImage")
        verify(imageItem)
        tryCompare(imageItem, "available", true)
        wait(50)
        var image = grabImage(icicles)
        verify(image.width >= 203 && image.height >= 28, "canvas grab must succeed")
        verify(image.alpha(10, 2) > 0, "icicles must be drawn across the bar")
        verify(image.alpha(202, 2) > 0, "the image must repeat across the full width")
    }
}
