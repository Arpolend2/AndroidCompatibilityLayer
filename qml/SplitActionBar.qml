import QtQuick 2.6
import Sailfish.Silica 1.0

Item {
    id: root
    property string cancelText: qsTr("Cancel")
    property string actionText
    property bool actionEnabled: true
    property bool actionKeepAppearance: false
    property bool cancelEnabled: true
    property bool portrait: true
    property alias cancelObjectName: cancelButton.objectName
    property alias actionObjectName: actionButton.objectName
    property alias actionItem: actionButton
    signal canceled()
    signal triggered()

    height: Theme._itemSizeHeader

    FontMetrics {
        id: metrics
        font.family: Theme.fontFamilyHeading
        font.pixelSize: Theme.fontSizeLarge
        font.weight: Font.Medium
    }

    readonly property bool smallFont: metrics.boundingRect(cancelText + actionText).width >
                                      width - 2 * Theme.horizontalPageMargin - Theme.paddingMedium
    readonly property real labelSize: portrait && !smallFont ? Theme.fontSizeLarge : Theme.fontSizeMedium

    BackgroundItem {
        id: cancelButton
        width: parent.width / 2
        height: parent.height
        enabled: root.cancelEnabled
        Accessible.name: root.cancelText
        Accessible.role: Accessible.Button
        highlightedColor: "transparent"
        onClicked: if (enabled) root.canceled()
        Label {
            id: cancelLabel
            objectName: "splitActionCancelLabel"
            x: Theme.horizontalPageMargin
            width: Math.max(0, parent.width - x)
            anchors.verticalCenter: parent.verticalCenter
            text: root.cancelText
            textFormat: Text.PlainText
            highlighted: true
            opacity: parent.enabled ? 1 : Theme.opacityLow
            truncationMode: TruncationMode.Fade
            font.family: Theme.fontFamilyHeading
            font.pixelSize: root.labelSize
            font.weight: Font.Medium
        }
    }
    BackgroundItem {
        id: actionButton
        x: parent.width / 2
        width: parent.width - x
        height: parent.height
        enabled: root.actionEnabled
        Accessible.name: root.actionText
        Accessible.role: Accessible.Button
        highlightedColor: "transparent"
        onClicked: if (enabled) root.triggered()
        Label {
            objectName: "splitActionConfirmLabel"
            anchors.right: parent.right
            anchors.rightMargin: Theme.horizontalPageMargin
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - Theme.horizontalPageMargin)
            horizontalAlignment: Text.AlignRight
            text: root.actionText
            textFormat: Text.PlainText
            highlighted: true
            opacity: parent.enabled || root.actionKeepAppearance ? 1 : Theme.opacityLow
            truncationMode: TruncationMode.Fade
            font.family: Theme.fontFamilyHeading
            font.pixelSize: root.labelSize
            font.weight: Font.Medium
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme._lineWidth
        color: cancelLabel.palette.primaryColor
        opacity: Theme.opacityFaint
    }
}
