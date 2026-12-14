import QtQuick 2.0
import Sailfish.Silica 1.0
import AndroidCompatibilityLayer.Preview 1.0

Item {
    id: root
    property bool available: false
    property int sceneWidth: 0
    property int sceneHeight: 0
    property var commands: []

    visible: available
    clip: true
    property real sceneScale: sceneWidth > 0 && sceneHeight > 0
                              ? Math.min(width / sceneWidth, height / sceneHeight) : 1

    SceneCommandModel {
        id: sceneCommands
        commands: root.commands
    }

    Item {
        id: sceneContent
        objectName: "nativeSceneContent"
        width: root.sceneWidth
        height: root.sceneHeight
        transformOrigin: Item.TopLeft
        scale: root.sceneScale
        x: (root.width - width * scale) / 2
        y: (root.height - height * scale) / 2

        Repeater {
            objectName: "nativeSceneRepeater"
            model: sceneCommands
            onItemAdded: sceneCommands.noteDelegateCreated()
            delegate: Item {
                objectName: "nativeSceneCommand"
                property int commandIndex: index
                property var command: commandData
                property var commandRect: command.rect
                property var commandClip: command.clip
                width: sceneContent.width
                height: sceneContent.height
                opacity: command.opacity
                transform: SceneMatrixTransform {
                    matrix: command.matrix
                }

                Item {
                    x: commandClip[0]
                    y: commandClip[1]
                    width: Math.max(0, commandClip[2])
                    height: Math.max(0, commandClip[3])
                    clip: true

                    Item {
                        x: -commandClip[0]
                        y: -commandClip[1]
                        width: sceneContent.width
                        height: sceneContent.height

                        Loader {
                            objectName: "nativeSceneBitmapLoader"
                            property var itemCommand: command
                            visible: command.type === "bitmap" || command.type === "eglTexture"
                            x: commandRect[0]
                            y: commandRect[1]
                            width: Math.max(0, commandRect[2])
                            height: Math.max(0, commandRect[3])
                            sourceComponent: command.type === "bitmap" || command.type === "eglTexture"
                                             ? nativeSceneBitmap : null
                        }

                        Loader {
                            objectName: "nativeScenePathLoader"
                            property var itemCommand: command
                            visible: command.type === "path"
                            x: 0
                            y: 0
                            width: sceneContent.width
                            height: sceneContent.height
                            sourceComponent: command.type === "path" ? nativeScenePath : null
                        }

                        Rectangle {
                            visible: command.type === "rect" ||
                                     command.type === "roundRect" ||
                                     command.type === "ellipse"
                            x: commandRect[0]
                            y: commandRect[1]
                            width: Math.max(0, commandRect[2])
                            height: Math.max(0, commandRect[3])
                            radius: command.type === "ellipse"
                                    ? Math.min(width, height) / 2
                                    : command.type === "roundRect"
                                      ? Math.min(command.radiusX, command.radiusY) : 0
                            color: visible && command.style !== 1 ? command.color : "transparent"
                            border.color: visible && command.style !== 0 ? command.color : "transparent"
                            border.width: command.style === 1 || command.style === 2
                                          ? Math.max(1, command.strokeWidth) : 0
                        }

                        Label {
                            visible: command.type === "text"
                            text: command.type === "text" ? command.text : ""
                            x: !visible ? 0 : command.alignment === 1 ? command.x - width / 2
                               : command.alignment === 2 ? command.x - width : command.x
                            y: visible ? command.baseline - baselineOffset : 0
                            width: implicitWidth
                            height: implicitHeight
                            color: visible ? command.color : "transparent"
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.pixelSize: visible ? command.fontSize : 1
                            font.weight: command.fakeBold ? Font.Bold : Font.Normal
                            font.letterSpacing: visible ? command.letterSpacing : 0
                            transform: Scale {
                                origin.x: 0
                                origin.y: 0
                                xScale: command.textScaleX > 0 ? command.textScaleX : 1
                            }
                        }

                        Loader {
                            objectName: "nativeSceneControlLoader"
                            property var itemCommand: command
                            visible: command.type === "control"
                            x: commandRect[0]
                            y: commandRect[1]
                            width: Math.max(0, commandRect[2])
                            height: Math.max(0, commandRect[3])
                            sourceComponent: command.type !== "control" ? null
                                             : command.kind === 1 ? nativeButton
                                             : command.kind === 2 ? nativeSwitch
                                             : command.kind === 3 ? nativeRadio
                                             : command.kind === 4 ? nativeCheckBox
                                             : command.kind === 5 ? nativeProgress
                                             : command.kind === 6 ? nativeSlider
                                             : command.kind === 7 ? nativeTextField
                                             : command.kind === 8 ? nativeComboBox
                                             : command.kind === 9 ? nativeHighlight
                                             : command.kind === 10 ? nativeBusy : null
                        }
                    }
                }
            }
        }
    }

    Component {
        id: nativeSceneBitmap
        SceneBitmap {
            id: bitmapItem
            objectName: "nativeSceneBitmap"
            anchors.fill: parent
            Binding {
                target: bitmapItem
                property: "image"
                when: bitmapItem.parent && bitmapItem.parent.itemCommand.type === "bitmap"
                value: bitmapItem.parent ? bitmapItem.parent.itemCommand.image : undefined
            }
            nativeFrame: parent ? parent.itemCommand.eglFrame : null
            sourceRect: parent && parent.itemCommand.sourceRect !== undefined
                        ? parent.itemCommand.sourceRect : Qt.rect(0, 0, 0, 0)
            bitmapId: parent && parent.itemCommand.bitmapId !== undefined ? parent.itemCommand.bitmapId : 0
            bitmapVersion: parent && parent.itemCommand.bitmapVersion !== undefined ? parent.itemCommand.bitmapVersion : 0
            smooth: parent && parent.itemCommand.smooth !== undefined ? parent.itemCommand.smooth : false
        }
    }

    Component {
        id: nativeScenePath
        ScenePath {
            anchors.fill: parent
            pathData: parent && parent.itemCommand.type === "path" ? parent.itemCommand.pathData : []
            fillRule: parent && parent.itemCommand.type === "path" ? parent.itemCommand.fillRule : 0
            color: parent && parent.itemCommand.type === "path" ? parent.itemCommand.color : "transparent"
            style: parent && parent.itemCommand.type === "path" ? parent.itemCommand.style : 0
            strokeWidth: parent && parent.itemCommand.type === "path" ? parent.itemCommand.strokeWidth : 0
            strokeCap: parent && parent.itemCommand.type === "path" ? parent.itemCommand.strokeCap : 0
            strokeJoin: parent && parent.itemCommand.type === "path" ? parent.itemCommand.strokeJoin : 0
            miterLimit: parent && parent.itemCommand.type === "path" ? parent.itemCommand.miterLimit : 4
        }
    }

    Component {
        id: nativeButton
        Button {
            anchors.fill: parent
            text: ""
            highlighted: parent && (parent.itemCommand.flags & 2) !== 0
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeSwitch
        Switch {
            anchors.fill: parent
            checked: parent && (parent.itemCommand.flags & 4) !== 0
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeRadio
        TextSwitch {
            anchors.centerIn: parent
            width: Theme.dp(52)
            height: Theme.itemSizeSmall
            leftMargin: 0
            scale: parent ? Math.min(1, parent.width / width, parent.height / height) : 1
            automaticCheck: false
            checked: parent && (parent.itemCommand.flags & 4) !== 0
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeCheckBox
        TextSwitch {
            anchors.centerIn: parent
            width: Theme.dp(52)
            height: Theme.itemSizeSmall
            leftMargin: 0
            scale: parent ? Math.min(1, parent.width / width, parent.height / height) : 1
            automaticCheck: false
            checked: parent && (parent.itemCommand.flags & 4) !== 0
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeProgress
        ProgressBar {
            anchors.fill: parent
            minimumValue: 0
            maximumValue: 1
            value: parent ? Math.max(0, Math.min(1, parent.itemCommand.value)) : 0
            glowEffect: false
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeSlider
        Slider {
            anchors.fill: parent
            minimumValue: 0
            maximumValue: 1
            value: parent ? Math.max(0, Math.min(1, parent.itemCommand.value)) : 0
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeTextField
        TextField {
            id: fieldVisual
            anchors.fill: parent
            text: ""
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
            Binding {
                target: fieldVisual._backgroundItem
                property: "anchors.topMargin"
                value: fieldVisual._backgroundItem
                       ? fieldVisual._bottomMargin - fieldVisual._backgroundItem.height : 0
            }
        }
    }
    Component {
        id: nativeComboBox
        ComboBox {
            anchors.fill: parent
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
            menu: ContextMenu {}
        }
    }
    Component {
        id: nativeHighlight
        Rectangle {
            anchors.fill: parent
            color: Theme.rgba(Theme.highlightColor, 0.12)
        }
    }
    Component {
        id: nativeBusy
        BusyIndicator {
            anchors.centerIn: parent
            size: BusyIndicatorSize.Medium
            scale: Math.min(1, parent.width / Math.max(1, implicitWidth),
                            parent.height / Math.max(1, implicitHeight))
            running: true
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
}
