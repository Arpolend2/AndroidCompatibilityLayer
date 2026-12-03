pragma Singleton
import QtQuick 2.0

QtObject {
    property int colorScheme: LightOnDark
    property int LightOnDark: 1
    property color highlightColor: "steelblue"

    function rgba(color, opacity) {
        return Qt.rgba(color.r, color.g, color.b, opacity)
    }
}
