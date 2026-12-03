import QtQuick 2.0
import AndroidCompatibilityLayer.Preview 1.0

Rectangle {
    width: 96
    height: 32
    color: "#0000ff"

    SceneBitmap {
        x: 0
        y: 0
        width: 32
        height: 32
        image: fixtureImage
        sourceRect: Qt.rect(0, 0, 1, 2)
        bitmapId: 77
        bitmapVersion: 5
        smooth: false
    }

    SceneBitmap {
        x: 32
        y: 0
        width: 32
        height: 32
        image: fixtureImage
        sourceRect: Qt.rect(1, 0, 1, 2)
        bitmapId: 77
        bitmapVersion: 5
        smooth: false
    }

    SceneBitmap {
        objectName: "eglBitmap"
        x: 64
        y: 0
        width: 32
        height: 32
        image: fixtureImage
        nativeFrame: fixtureEglFrame
    }
}
