import QtQuick 2.0

Item {
    id: icicles
    property date currentDate: new Date()
    readonly property int month: currentDate.getMonth() + 1
    readonly property int day: currentDate.getDate()
    visible: (month === 12 && day >= 25) || (month === 1 && day <= 7)
    clip: true
    function refreshDate() {
        var now = new Date()
        currentDate = now
        dateTimer.interval = 60050 - now.getSeconds() * 1000 - now.getMilliseconds()
        dateTimer.restart()
    }
    Component.onCompleted: refreshDate()

    Timer {
        id: dateTimer
        onTriggered: icicles.refreshDate()
    }
    Connections {
        target: Qt.application
        onStateChanged: if (Qt.application.state === Qt.ApplicationActive) icicles.refreshDate()
    }

    Canvas {
        objectName: "iciclesImage"
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            if (width <= 0 || height <= 0) return
            var scale = height / 28
            ctx.scale(scale, scale)
            for (var x = 0; x < width / scale; x += 192) {
                ctx.save()
                ctx.translate(x, 0)
                ctx.beginPath()
                ctx.moveTo(0, 0)
                ctx.lineTo(192, 0)
                var edge = [
                    192, 5, 188, 6, 185, 17, 182, 7, 177, 5, 172, 9,
                    170, 26, 166, 8, 161, 5, 155, 7, 152, 19, 148, 6,
                    143, 5, 138, 9, 136, 22, 132, 7, 126, 5, 122, 8,
                    119, 28, 115, 9, 109, 5, 105, 8, 102, 20, 98, 7,
                    92, 5, 88, 10, 85, 25, 82, 8, 77, 5, 73, 8,
                    70, 19, 66, 7, 61, 5, 57, 8, 54, 25, 50, 8,
                    45, 5, 40, 9, 38, 20, 35, 7, 31, 5, 27, 7,
                    24, 19, 21, 7, 16, 5, 12, 8, 9, 22, 6, 7, 0, 5
                ]
                for (var i = 0; i < edge.length; i += 2)
                    ctx.lineTo(edge[i], edge[i + 1])
                ctx.closePath()
                ctx.fillStyle = "#d9f3ff"
                ctx.fill()
                ctx.strokeStyle = "#90c8e3"
                ctx.lineWidth = 1
                ctx.lineJoin = "round"
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(3, 2)
                ctx.lineTo(189, 2)
                ctx.strokeStyle = "#ffffff"
                ctx.lineWidth = 1.5
                ctx.stroke()
                ctx.restore()
            }
        }
    }
}
