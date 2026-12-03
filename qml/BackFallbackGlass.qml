import QtQuick 2.0
import Sailfish.Silica 1.0

Rectangle {
    id: glass
    objectName: "backFallbackGlass"
    property bool requested: false
    property bool darkTheme: Theme.colorScheme === Theme.LightOnDark
    property color accentColor: Theme.highlightColor
    anchors.fill: parent
    visible: requested
    clip: true
    onVisibleChanged: {
        if (visible) console.info("Back preview: synthetic glass fallback")
    }
    gradient: Gradient {
        GradientStop { position: 0.0; color: glass.darkTheme ? "#263a4a" : "#cbdce7" }
        GradientStop { position: 0.5; color: glass.darkTheme ? "#354956" : "#dce5e9" }
        GradientStop { position: 1.0; color: glass.darkTheme ? "#182b3b" : "#b9ccd8" }
    }
    Rectangle {
        objectName: "backFallbackAccentOne"
        width: parent.width * 1.8
        height: parent.height * 0.85
        x: -parent.width * 0.4
        y: parent.height * 0.05
        rotation: -24
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 0.5; color: Theme.rgba(glass.accentColor, 0.22) }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
    Rectangle {
        objectName: "backFallbackAccentTwo"
        width: parent.width * 1.8
        height: parent.height * 0.7
        x: -parent.width * 0.3
        y: parent.height * 0.35
        rotation: 28
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 0.5; color: glass.darkTheme ? "#303e5663" : "#60ffffff" }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
}
