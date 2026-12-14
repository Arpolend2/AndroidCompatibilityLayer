import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0 as Aurora
import AndroidCompatibilityLayer.Preview 1.0

Item {
    id: root
    property bool available: false
    property var player: null
    property int sceneWidth: 0
    property int sceneHeight: 0
    property real sceneScale: sceneWidth > 0 && sceneHeight > 0
                              ? Math.min(width / sceneWidth, height / sceneHeight) : 1
    visible: available
    clip: true

    Item {
        id: sceneContent
        objectName: "nativeSceneContent"
        width: root.sceneWidth
        height: root.sceneHeight
        clip: true
        transformOrigin: Item.TopLeft
        scale: root.sceneScale
        x: (root.width - width * scale) / 2
        y: (root.height - height * scale) / 2

        SceneComposition {
            id: composition
            property var boundPlayer: null
            function bindPlayer() {
                if (boundPlayer === root.player) return
                if (boundPlayer) boundPlayer.detachNativeSceneComposition(composition)
                boundPlayer = root.player
                if (boundPlayer) boundPlayer.attachNativeSceneComposition(composition)
            }
            anchors.fill: parent
            fontFamily: Theme.fontFamily
            panelPrimaryColor: Theme.primaryColor
            panelHighlightColor: Theme.highlightColor
            controlComponent: controlDelegate
            textComponent: textDelegate
            refreshComponent: refreshDelegate
            Connections {
                target: root
                onPlayerChanged: composition.bindPlayer()
            }
            Component.onCompleted: bindPlayer()
            Component.onDestruction: {
                if (boundPlayer) boundPlayer.detachNativeSceneComposition(composition)
            }
        }
    }

    Component {
        id: refreshDelegate
        Item {
            id: refreshRoot
            property bool androidBusy: false
            Aurora.PullToRefresh.refreshHandler: function() {
                if (!androidBusy)
                    unmatchedRefreshCompletion.restart()
            }
            Timer {
                id: unmatchedRefreshCompletion
                interval: 0
                onTriggered: {
                    if (!androidBusy)
                        refreshRoot.Aurora.PullToRefresh.refreshCompletedCustom("", "")
                }
            }
            onAndroidBusyChanged: {
                if (androidBusy)
                    Aurora.PullToRefresh.fireRefresh()
                else
                    Aurora.PullToRefresh.refreshCompletedCustom("", "")
            }
        }
    }

    Component {
        id: textDelegate
        Item {
            id: textControl
            objectName: "nativeSceneText"
            property var command: ({
                text: "", x: 0, baseline: 0, fontFamily: "", fontSize: 1,
                textScaleX: 1, letterSpacing: 0, alignment: 0, fakeBold: false,
                semanticRole: 0, semanticBounds: [0, 0, 0, 0],
                clip: [0, 0, 0, 0], matrix: [1, 0, 0, 1, 0, 0], opacity: 1, color: "transparent"
            })
            readonly property bool pageHeaderFits: pageHeaderLoader.status === Loader.Ready
                                                    && pageHeaderLoader.item.titleFits
            onPageHeaderFitsChanged: {
                if (pageHeaderFits)
                    console.log("Native scene: semantic PageHeader ready")
            }
            opacity: command.opacity
            transform: SceneMatrixTransform { matrix: textControl.command.matrix }
            Item {
                x: textControl.command.clip[0]
                y: textControl.command.clip[1]
                width: Math.max(0, textControl.command.clip[2])
                height: Math.max(0, textControl.command.clip[3])
                clip: true
                Label {
                    id: textLabel
                    objectName: "nativeSceneLabel"
                    visible: !textControl.pageHeaderFits
                    text: textControl.command.text
                    textFormat: Text.PlainText
                    font.family: textControl.command.fontFamily
                    font.pixelSize: textControl.command.fontSize
                    font.weight: textControl.command.fakeBold ? Font.Bold : Font.Normal
                    font.letterSpacing: textControl.command.letterSpacing
                    color: textControl.command.color
                    x: textControl.command.x - textControl.command.clip[0]
                       - (textControl.command.alignment === 1 ? width / 2
                          : textControl.command.alignment === 2 ? width : 0)
                    y: textControl.command.baseline - textControl.command.clip[1] - baselineOffset
                    width: implicitWidth
                    height: implicitHeight
                    transform: Scale {
                        origin.x: 0
                        origin.y: 0
                        xScale: textControl.command.textScaleX > 0 ? textControl.command.textScaleX : 1
                    }
                }
                Item {
                    x: textControl.command.semanticBounds[0] - textControl.command.clip[0]
                    y: textControl.command.semanticBounds[1] - textControl.command.clip[1]
                    width: Math.max(0, textControl.command.semanticBounds[2])
                    height: Math.max(0, textControl.command.semanticBounds[3])
                    clip: true
                    Loader {
                        id: pageHeaderLoader
                        active: textControl.command.semanticRole === 1
                        y: (parent.height - height) / 2
                        width: parent.width
                        sourceComponent: Component {
                            PageHeader {
                                objectName: "nativeScenePageHeader"
                                enabled: false
                                readonly property bool titleFits: titleProbe.implicitWidth <= width
                                    && titleProbe.implicitHeight + 2 * Theme.paddingSmall <= textControl.command.semanticBounds[3]
                                width: pageHeaderLoader.width
                                leftMargin: 0
                                rightMargin: 0
                                title: textControl.command.text
                                titleColor: textControl.command.color
                                visible: titleFits
                                Label {
                                    id: titleProbe
                                    visible: false
                                    text: textControl.command.text
                                    textFormat: Text.PlainText
                                    font.family: Theme.fontFamilyHeading
                                    font.pixelSize: Theme.fontSizeLarge
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: controlDelegate
        Item {
            id: control
            objectName: "nativeSceneControl"
            property bool controlReady: controlLoader.status === Loader.Ready && controlLoader.item !== null
                                        && (command.kind !== 16 || controlLoader.item.panelReady)
            property var command: ({
                rect: [0, 0, 0, 0], clip: [0, 0, 0, 0], matrix: [1, 0, 0, 1, 0, 0],
                opacity: 1, kind: 0, flags: 0, value: 0
            })
            opacity: command.opacity
            transform: SceneMatrixTransform { matrix: control.command.matrix }
            Item {
                x: control.command.clip[0]
                y: control.command.clip[1]
                width: Math.max(0, control.command.clip[2])
                height: Math.max(0, control.command.clip[3])
                clip: true
                Item {
                    x: -control.command.clip[0]
                    y: -control.command.clip[1]
                    width: control.width
                    height: control.height
                    Loader {
                        id: controlLoader
                        objectName: "nativeSceneControlLoader"
                        property var itemCommand: control.command
                        x: control.command.rect[0]
                        y: control.command.rect[1]
                        width: Math.max(0, control.command.rect[2])
                        height: Math.max(0, control.command.rect[3])
                        sourceComponent: control.command.kind === 1 ? nativeButton
                                         : control.command.kind === 2 ? nativeSwitch
                                         : control.command.kind === 3 ? nativeRadio
                                         : control.command.kind === 4 ? nativeCheckBox
                                         : control.command.kind === 5 ? nativeProgress
                                         : control.command.kind === 6 ? nativeSlider
                                         : control.command.kind === 7 ? nativeTextField
                                         : control.command.kind === 8 ? nativeComboBox
                                         : control.command.kind === 9 ? nativeHighlight
                                         : control.command.kind === 10 ? nativeBusy
                                         : control.command.kind === 16 ? nativePanel
                                         : control.command.kind === 17 ? nativePanelHighlight
                                         : control.command.kind === 18 ? nativeWidgetBusy
                                         : control.command.kind === 19 ? nativeWidgetProgress
                                         : control.command.kind === 20 ? nativeWidgetProgressCircle
                                         : control.command.kind === 21 ? nativeWebView : null
                    }
                }
            }
        }
    }
    Component {
        id: nativePanel
        Item {
            clip: true
            readonly property bool panelReady: typeof __silica_applicationwindow_instance !== "undefined"
                                               && __silica_applicationwindow_instance !== null
                                               && panel.height > 0
            Aurora.AppBar {
                id: panel
                objectName: "nativeSceneAppBar"
                width: parent.width
                enabled: false
                background: true
                divider: false
                transform: Scale {
                    yScale: panel.height > 0 ? panel.parent.height / panel.height : 1
                }
            }
        }
    }
    Component {
        id: nativePanelHighlight
        BackgroundItem {
            objectName: "nativeScenePanelHighlight"
            anchors.fill: parent
            enabled: false
            down: parent && (parent.itemCommand.flags & 2) !== 0
        }
    }
    Component {
        id: nativeButton
        Button {
            anchors.fill: parent
            text: ""
            down: parent && (parent.itemCommand.flags & 2) !== 0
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
            focus: false
            activeFocusOnTab: false
            focusOnClick: false
            color: parent && (parent.itemCommand.flags & 2) !== 0
                   ? Theme.highlightColor : Theme.primaryColor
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
        BackgroundItem {
            objectName: "nativeSceneBackgroundItem"
            anchors.fill: parent
            enabled: false
            highlighted: parent && (parent.itemCommand.flags & 2) !== 0
        }
    }
    Component {
        id: nativeWidgetBusy
        BusyIndicator {
            objectName: "nativeSceneWidgetBusy"
            anchors.centerIn: parent
            size: parent && parent.itemCommand.value < 32 ? BusyIndicatorSize.Small
                  : parent && parent.itemCommand.value >= 64 ? BusyIndicatorSize.Large : BusyIndicatorSize.Medium
            scale: parent ? Math.min(1, parent.width / Math.max(1, implicitWidth),
                                     parent.height / Math.max(1, implicitHeight)) : 1
            running: true
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
    Component {
        id: nativeWidgetProgress
        Item {
            id: widgetProgress
            readonly property var state: parent ? parent.itemCommand : null
            anchors.fill: parent
            clip: true
            ProgressBar {
                objectName: "nativeSceneWidgetSecondaryProgress"
                anchors.fill: parent
                leftMargin: 0
                rightMargin: 0
                minimumValue: 0
                maximumValue: 1
                value: widgetProgress.state ? Math.max(0, Math.min(1, widgetProgress.state.secondary)) : 0
                glowEffect: false
                opacity: 0.4
                visible: widgetProgress.state && (widgetProgress.state.flags & 2) === 0 && value > 0
            }
            ProgressBar {
                objectName: "nativeSceneWidgetProgress"
                anchors.fill: parent
                leftMargin: 0
                rightMargin: 0
                minimumValue: 0
                maximumValue: 1
                value: widgetProgress.state ? Math.max(0, Math.min(1, widgetProgress.state.value)) : 0
                indeterminate: widgetProgress.state && (widgetProgress.state.flags & 2) !== 0
                // Determinate values such as rating bars stay static; only indeterminate progress moves.
                glowEffect: false
                enabled: widgetProgress.state && (widgetProgress.state.flags & 1) !== 0
            }
        }
    }
    Component {
        id: nativeWidgetProgressCircle
        Item {
            id: widgetProgressCircle
            readonly property var circleCommand: parent ? parent.itemCommand : null
            anchors.fill: parent
            ProgressCircle {
                objectName: "nativeSceneWidgetProgressCircle"
                anchors.centerIn: parent
                width: Math.min(parent.width, parent.height)
                height: width
                minimumValue: 0
                maximumValue: 1
                value: widgetProgressCircle.circleCommand
                       ? Math.max(0, Math.min(1, widgetProgressCircle.circleCommand.value)) : 0
                enabled: !!widgetProgressCircle.circleCommand && (widgetProgressCircle.circleCommand.flags & 1) !== 0
                opacity: enabled ? 1 : Theme.opacityLow
            }
        }
    }
    Component {
        id: nativeWebView
        Item {
            id: mount
            readonly property var browser: parent && parent.itemCommand ? parent.itemCommand.webViewItem : null
            readonly property real browserDpr: parent && parent.itemCommand.secondary > 0 ? parent.itemCommand.secondary : 1
            property Item mounted: null
            function detach() {
                if (mounted && mounted.parent === mount) mounted.parent = mounted.parking
                mounted = null
            }
            onBrowserChanged: {
                detach()
                if (browser) {
                    mounted = browser
                    mounted.parent = mount
                }
            }
            Component.onDestruction: detach()
        }
    }
    Component {
        id: nativeBusy
        BusyIndicator {
            anchors.centerIn: parent
            size: BusyIndicatorSize.Medium
            opacity: parent ? Math.max(0, Math.min(1, parent.itemCommand.secondary)) : 0
            scale: Math.min(1, parent.width / Math.max(1, implicitWidth),
                            parent.height / Math.max(1, implicitHeight))
            running: true
            enabled: parent && (parent.itemCommand.flags & 1) !== 0
        }
    }
}
