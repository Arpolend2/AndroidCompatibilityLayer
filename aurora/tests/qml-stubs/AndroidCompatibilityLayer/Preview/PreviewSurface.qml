import QtQuick 2.0
Rectangle {
    objectName: "backBlurFakeSurface"
    property bool backPreview: false
    property bool frozenBackBlur: false
    property var player
    property bool safeBinding: false
    onPlayerChanged: if (player) safeBinding = backPreview && frozenBackBlur
    color: "red"
}
