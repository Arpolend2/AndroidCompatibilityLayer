import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import Aurora.Controls 1.0 as Aurora

Column {
    id: root
    property var navigationView
    property int allowedOrientations: Orientation.All
    property color pageBackground: "transparent"
    property string accountRequestError: ""

    Timer {
        id: finishApkImport
        property var pane
        property var returnPage
        interval: 16
        repeat: true
        onTriggered: {
            if (pane && (pane.depth > 1 || pane.busy || pane.acceptAnimationRunning)) return
            stop()
            if (root.navigationView && returnPage)
                root.navigationView.pop(returnPage)
            pane = null
            returnPage = null
        }
    }

    function openApkPicker() {
        if (!navigationView) {
            console.error("Google services settings have no SplitView")
            return
        }
        if (navigationView.lastActiveItem &&
                navigationView.lastActiveItem.objectName === "microgApkPickerPane") return
        var pane = navigationView.push(apkPicker, { "returnPage": navigationView.lastActiveItem }, 4)
        if (!pane)
            console.error("Cannot open Google services APK picker in SplitView")
    }

    function openMicrogRemoval() {
        if (!navigationView) {
            console.error("Google services settings have no SplitView")
            return
        }
        if (navigationView.lastActiveItem &&
                navigationView.lastActiveItem.objectName === "removeMicrogPane") return
        var pane = navigationView.push(removeMicrogConfirmation, {
            "returnPage": navigationView.lastActiveItem
        }, Aurora.SplitView.Animated)
        if (!pane)
            console.error("Cannot open microG removal confirmation in SplitView")
    }

    Component.onCompleted: probe.refreshMicrogAccounts()
    Connections {
        target: sharedMicrogAuth
        ignoreUnknownSignals: true
        onAuthenticationUiChanged: {
            if (!sharedMicrogAuth.authenticationUiActive) probe.refreshMicrogAccounts()
        }
        onAuthenticationRequestFailed: root.accountRequestError = message
    }
    Timer {
        interval: 3000
        repeat: true
        running: root.parent ? root.parent.visible : false
        onTriggered: probe.refreshMicrogAccounts()
    }

    SectionHeader { text: qsTr("Google services") }
    Column {
        objectName: "microgSection"
        width: parent.width
        ErrorNotice {
            objectName: "microgAccountsError"
            text: probe.microgAccountsError
        }
        Repeater {
            objectName: "microgAccountsRepeater"
            model: probe.microgAccountProfiles
            delegate: Item {
                objectName: "microgAccountItem"
                width: parent.width
                height: Theme.itemSizeMedium
                Item {
                    id: avatar
                    objectName: "microgAccountAvatar"
                    readonly property bool usingFallback: accountPhoto.status !== Image.Ready
                    x: Theme.horizontalPageMargin
                    width: Theme.iconSizeLarge
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    Image {
                        id: accountPhoto
                        objectName: "microgAccountPhoto"
                        anchors.fill: parent
                        source: modelData.photo
                        asynchronous: true
                        cache: false
                        fillMode: Image.PreserveAspectCrop
                        visible: status === Image.Ready
                        layer.enabled: visible
                        layer.effect: ShaderEffect {
                            property variant source
                            fragmentShader: "
                                varying highp vec2 qt_TexCoord0;
                                uniform sampler2D source;
                                uniform lowp float qt_Opacity;
                                void main() {
                                    highp float r = length(qt_TexCoord0 - vec2(0.5));
                                    lowp float alpha = 1.0 - smoothstep(0.49, 0.5, r);
                                    gl_FragColor = texture2D(source, qt_TexCoord0) * alpha * qt_Opacity;
                                }"
                        }
                    }
                    Icon {
                        objectName: "microgAccountFallbackIcon"
                        anchors.fill: parent
                        visible: avatar.usingFallback
                        source: "image://theme/icon-l-user-light"
                        color: palette.primaryColor
                    }
                }
                Label {
                    objectName: "microgAccountName"
                    anchors.left: avatar.right
                    anchors.leftMargin: Theme.paddingMedium
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.horizontalPageMargin
                    anchors.bottom: parent.verticalCenter
                    wrapMode: Text.NoWrap
                    truncationMode: TruncationMode.Fade
                    text: modelData.displayName || qsTr("Google account")
                }
                Label {
                    objectName: "microgAccountEmail"
                    anchors.left: avatar.right
                    anchors.leftMargin: Theme.paddingMedium
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.horizontalPageMargin
                    anchors.top: parent.verticalCenter
                    font.pixelSize: Theme.fontSizeSmall
                    color: palette.secondaryColor
                    wrapMode: Text.NoWrap
                    truncationMode: TruncationMode.Fade
                    text: modelData.email
                }
            }
        }
        BackgroundItem {
            objectName: "addMicrogAccount"
            visible: probe.googleServicesProvider === "microg"
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            height: Theme.itemSizeSmall
            enabled: !probe.microgBusy && !sharedMicrogAuth.authenticationUiActive &&
                     !sharedMicrogAuth.microgUiRequestPending
            Accessible.name: addAccountLabel.text
            Accessible.role: Accessible.Button
            onClicked: root.accountRequestError = sharedMicrogAuth.requestGoogleAccount()
            Icon {
                id: addAccountIcon
                objectName: "addMicrogAccountIcon"
                anchors.left: parent.left
                anchors.leftMargin: Theme.paddingSmall
                anchors.verticalCenter: parent.verticalCenter
                source: "image://theme/icon-m-add"
                width: Theme.iconSizeMedium
                height: width
                color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                opacity: parent.enabled ? 1 : Theme.opacityLow
            }
            Label {
                id: addAccountLabel
                objectName: "addMicrogAccountLabel"
                anchors.left: addAccountIcon.right
                anchors.leftMargin: Theme.paddingSmall
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                text: qsTr("Add Google account")
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                truncationMode: TruncationMode.Fade
                color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                opacity: parent.enabled ? 1 : Theme.opacityLow
            }
        }
        ErrorNotice {
            objectName: "microgAccountRequestError"
            text: root.accountRequestError
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            color: palette.secondaryColor
            text: qsTr("microG is an open-source compatibility implementation, not Google's software; it supports only some Google APIs.")
        }
        Item {
            id: actions
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            height: compact ? (showConfigure ? 3 : 2) * Theme.itemSizeSmall : Theme.itemSizeSmall
            readonly property bool compact: width < Theme.dp(520)
            property bool showConfigure: probe.googleServicesProvider === "microg"
            property int actionCount: showConfigure ? 4 : 2
            property real buttonWidth: compact ? width : (width - (actionCount - 1) * Theme.paddingMedium) / actionCount
            property real configureWidth: compact ? (width - Theme.paddingMedium) / 2 : buttonWidth
            BackgroundItem {
                objectName: "openGoogleServices"
                visible: actions.showConfigure
                anchors.left: parent.left
                width: actions.configureWidth
                height: Theme.itemSizeSmall
                enabled: !probe.microgBusy && !sharedMicrogAuth.microgUiRequestPending &&
                         !sharedMicrogAuth.authenticationUiActive
                Accessible.name: configureLabel.text
                Accessible.role: Accessible.Button
                onClicked: root.accountRequestError = sharedMicrogAuth.requestMicrogSettings()
                Icon {
                    id: configureIcon
                    objectName: "actionIcon"
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-setting"
                    width: Theme.iconSizeMedium
                    height: width
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                }
                Label {
                    id: configureLabel
                    objectName: "actionLabel"
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: configureIcon.right
                    anchors.right: parent.right
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.rightMargin: Theme.paddingSmall
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Theme.fontSizeSmall
                    minimumPixelSize: 10
                    fontSizeMode: Text.Fit
                    wrapMode: Text.WordWrap
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                    text: qsTr("Configure")
                }
            }
            BackgroundItem {
                objectName: "removeMicrog"
                visible: actions.showConfigure
                x: actions.configureWidth + Theme.paddingMedium
                width: actions.configureWidth
                height: Theme.itemSizeSmall
                enabled: !probe.microgBusy && !sharedMicrogAuth.microgUiRequestPending &&
                         !sharedMicrogAuth.authenticationUiActive
                Accessible.name: removeLabel.text
                Accessible.role: Accessible.Button
                onClicked: root.openMicrogRemoval()
                Icon {
                    id: removeIcon
                    objectName: "actionIcon"
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-delete"
                    width: Theme.iconSizeMedium
                    height: width
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                }
                Label {
                    id: removeLabel
                    objectName: "actionLabel"
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: removeIcon.right
                    anchors.right: parent.right
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.rightMargin: Theme.paddingSmall
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Theme.fontSizeSmall
                    minimumPixelSize: 10
                    fontSizeMode: Text.Fit
                    wrapMode: Text.WordWrap
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                    text: qsTr("Remove")
                }
            }
            BackgroundItem {
                objectName: "downloadGoogleServices"
                x: !actions.compact && actions.showConfigure ? 2 * (actions.buttonWidth + Theme.paddingMedium) : 0
                y: actions.compact && actions.showConfigure ? Theme.itemSizeSmall : 0
                width: actions.buttonWidth
                height: Theme.itemSizeSmall
                enabled: !probe.microgBusy
                Accessible.name: downloadLabel.text
                Accessible.role: Accessible.Button
                onClicked: probe.updateMicrog("")
                Rectangle {
                    id: downloadFill
                    objectName: "microgDownloadProgress"
                    readonly property bool indeterminate: probe.microgDownloadProgress < 0
                    readonly property real progress: indeterminate ? 1
                        : Math.min(100, Math.max(0, probe.microgDownloadProgress)) / 100
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: parent.width * progress
                    visible: probe.microgDownloadActive
                    color: Theme.rgba(palette.highlightBackgroundColor, Theme.highlightBackgroundOpacity)
                    Behavior on width { NumberAnimation { duration: 200 } }
                    SequentialAnimation on opacity {
                        running: downloadFill.visible && downloadFill.indeterminate
                        loops: Animation.Infinite
                        alwaysRunToEnd: false
                        NumberAnimation { from: 1; to: Theme.opacityLow; duration: 700 }
                        NumberAnimation { from: Theme.opacityLow; to: 1; duration: 700 }
                    }
                    onIndeterminateChanged: if (!indeterminate) opacity = 1
                }
                Icon {
                    id: downloadIcon
                    objectName: "actionIcon"
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-download"
                    width: Theme.iconSizeMedium
                    height: width
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                }
                Label {
                    id: downloadLabel
                    objectName: "actionLabel"
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: downloadIcon.right
                    anchors.right: parent.right
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.rightMargin: Theme.paddingSmall
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Theme.fontSizeSmall
                    minimumPixelSize: 10
                    fontSizeMode: Text.Fit
                    wrapMode: Text.WordWrap
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                    text: qsTr("Download from GitHub")
                }
            }
            BackgroundItem {
                objectName: "selectGoogleServicesApk"
                anchors.right: parent.right
                y: actions.compact ? (actions.showConfigure ? 2 : 1) * Theme.itemSizeSmall : 0
                width: actions.buttonWidth
                height: Theme.itemSizeSmall
                enabled: !probe.microgBusy
                Accessible.name: apkLabel.text
                Accessible.role: Accessible.Button
                onClicked: root.openApkPicker()
                Icon {
                    id: apkIcon
                    objectName: "actionIcon"
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-file-folder"
                    width: Theme.iconSizeMedium
                    height: width
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                }
                Label {
                    id: apkLabel
                    objectName: "actionLabel"
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: apkIcon.right
                    anchors.right: parent.right
                    anchors.leftMargin: Theme.paddingSmall
                    anchors.rightMargin: Theme.paddingSmall
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Theme.fontSizeSmall
                    minimumPixelSize: 10
                    fontSizeMode: Text.Fit
                    wrapMode: Text.WordWrap
                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                    opacity: parent.enabled ? 1 : Theme.opacityLow
                    text: qsTr("Choose APK file")
                }
            }
        }
        Button {
            objectName: "removeGoogleServicesCompanionApk"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: probe.googleServicesCompanionApkPath.length > 0
            text: qsTr("Remove imported copy")
            onClicked: probe.setGoogleServicesCompanionApkPath("")
        }
        Label {
            objectName: "microgStatus"
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            color: palette.secondaryColor
            textFormat: Text.PlainText
            text: probe.microgStatus
            visible: text.length > 0 && !probe.microgDownloadActive
        }
    }

    Component {
        id: removeMicrogConfirmation
        PageStack {
            id: removalPane
            objectName: "removeMicrogPane"
            clip: true
            property var returnPage
            forwardNavigation: !!currentPage && currentPage.forwardNavigation
            Component.onCompleted: push(removalDialog, {}, PageStackAction.Immediate)
            Component {
                id: removalDialog
                Dialog {
                    id: removalConfirmation
                    objectName: "removeMicrogDialog"
                    readonly property var pageStack: removalPane
                    backgroundColor: root.pageBackground
                    allowedOrientations: root.allowedOrientations
                    forwardNavigation: false
                    canAccept: !probe.microgBusy && !sharedMicrogAuth.microgUiRequestPending &&
                               !sharedMicrogAuth.authenticationUiActive
                    SplitActionBar {
                        id: microgRemovalBar
                        objectName: "removeMicrogBar"
                        anchors.top: parent.top
                        width: parent.width
                        portrait: removalConfirmation.isPortrait
                        cancelObjectName: "cancelRemoveMicrog"
                        actionObjectName: "confirmRemoveMicrog"
                        actionText: qsTr("Remove")
                        actionEnabled: removalConfirmation.canAccept
                        onCanceled: root.navigationView.pop(removalPane.returnPage)
                        onTriggered: {
                            if (probe.removeMicrog())
                                root.navigationView.pop(removalPane.returnPage)
                        }
                    }
                    SilicaFlickable {
                        anchors.top: microgRemovalBar.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        contentHeight: removalContent.height + Theme.paddingLarge
                        clip: true
                        VerticalScrollDecorator {}
                        Column {
                            id: removalContent
                            width: parent.width
                            Label {
                                objectName: "removeMicrogTitle"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: qsTr("Remove microG?")
                                color: palette.primaryColor
                                font.pixelSize: Theme.fontSizeLarge
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "removeMicrogWarning"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: qsTr("The managed microG APK will be removed. Account data and the original APK are kept.")
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: apkPicker
        PageStack {
            id: pickerStack
            objectName: "microgApkPickerPane"
            clip: true
            readonly property var pageStack: pickerStack
            property var returnPage
            property var filePicker: null
            Component.onCompleted: push(filePickerComponent, {}, PageStackAction.Immediate)
            Component {
                id: filePickerComponent
                FilePickerPage {
                    id: picker
                    objectName: "microgApkPicker"
                    readonly property var pageStack: pickerStack
                    backgroundColor: root.pageBackground
                    allowedOrientations: root.allowedOrientations
                    property bool selected: false
                    popOnSelection: false
                    title: qsTr("Select microG or Companion APK")
                    nameFilters: [ "*.apk", "*.APK" ]
                    Component.onCompleted: pickerStack.filePicker = picker
                    Component.onDestruction: if (pickerStack.filePicker === picker) pickerStack.filePicker = null
                    onSelectedContentPropertiesChanged: {
                        if (!selected && selectedContentProperties && selectedContentProperties.filePath) {
                            selected = true
                            var confirmation = pickerStack.push(localConfirmation, {
                                "apkPath": selectedContentProperties.filePath
                            })
                            if (!confirmation) {
                                selected = false
                                console.error("Cannot open Google services APK import confirmation")
                            }
                        }
                    }
                }
            }
            Component {
                id: localConfirmation
                Dialog {
                    id: localImportDialog
                    objectName: "microgApkImportDialog"
                    readonly property var pageStack: pickerStack
                    backgroundColor: root.pageBackground
                    allowedOrientations: root.allowedOrientations
                    property string apkPath
                    canAccept: apkPath.length > 0 && !probe.microgBusy && !probe.externalInstallBusy
                    onAccepted: {
                        finishApkImport.pane = pickerStack
                        finishApkImport.returnPage = pickerStack.returnPage
                        finishApkImport.start()
                        probe.installGoogleServicesApk(apkPath)
                    }
                    onRejected: if (pickerStack.filePicker) pickerStack.filePicker.selected = false
                    SplitActionBar {
                        id: microgImportBar
                        objectName: "microgApkImportBar"
                        anchors.top: parent.top
                        width: parent.width
                        portrait: localImportDialog.isPortrait
                        cancelObjectName: "cancelMicrogApkImport"
                        actionObjectName: "confirmMicrogApkImport"
                        actionText: qsTr("Import")
                        actionEnabled: localImportDialog.canAccept && !pickerStack.busy
                        cancelEnabled: !pickerStack.busy
                        onCanceled: pickerStack.navigateBack()
                        onTriggered: localImportDialog.accept()
                    }
                    SilicaFlickable {
                        anchors.top: microgImportBar.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        contentHeight: importContent.height + Theme.paddingLarge
                        clip: true
                        VerticalScrollDecorator {}
                        Column {
                            id: importContent
                            width: parent.width
                            Label {
                                objectName: "microgApkImportTitle"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: qsTr("Import microG or Companion")
                                color: palette.primaryColor
                                font.pixelSize: Theme.fontSizeLarge
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "microgApkImportWarning"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                wrapMode: Text.Wrap
                                text: qsTr("The APK signature is not verified. Only install a file you trust. Continue?")
                            }
                        }
                    }
                }
            }
        }
    }
}
