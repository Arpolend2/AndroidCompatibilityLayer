import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Configuration 1.0
import Nemo.KeepAlive 1.2
import AndroidCompatibilityLayer.Preview 1.0
import "AuroraOrientation.js" as AuroraOrientation
import "PreviewNavigation.js" as Navigation

ApplicationWindow {
    id: root
    DisplayBlanking {
        objectName: "androidDisplayBlanking"
        preventBlanking: Qt.application.active && preview.screenAwakeRequested
    }
    readonly property bool systemDark: Theme.colorScheme === Theme.LightOnDark
    readonly property color systemAccent: Theme.highlightColor
    property var splashDiagnosticLog: diagnosticLog
    BackBlurFade {
        id: backBlurFadeOverlay
        parent: pageStack.currentPage ? pageStack.currentPage : pageStack
        player: preview
        darkTheme: root.systemDark
        accentColor: root.systemAccent
        z: 100000
    }
    Loader {
        objectName: "standaloneSplashLoader"
        parent: pageStack.currentPage ? pageStack.currentPage : pageStack
        anchors.fill: parent
        z: 100000
        active: standaloneLaunch && !preview.startupFailed && !standaloneSplash.presented
        sourceComponent: Component {
            StandaloneSplash {
                iconSource: "image://apk-splash/icon"
                fallbackIconSource: preview.coverAppIcon
                startColor: standaloneSplashStart
                endColor: standaloneSplashEnd
                diagnosticLog: root.splashDiagnosticLog
            }
        }
    }
    property var systemOrientationLock: orientationLock.value
    ConfigurationValue {
        id: orientationLock
        key: "/lipstick/orientationLock"
        defaultValue: "dynamic"
    }
    function auroraOrientations() {
        return AuroraOrientation.allowedOrientations(systemOrientationLock, defaultAllowedOrientations,
                                                      Orientation.Portrait, Orientation.Landscape,
                                                      Orientation.PortraitInverted, Orientation.LandscapeInverted)
    }
    allowedOrientations: auroraOrientations()
    readonly property bool showSystemCover: {
        var shortcuts = preview.coverShortcuts
        var hasShortcut = false
        for (var i = 0; i < shortcuts.length; ++i) {
            if (preview.coverShortcutIcon(i)) {
                hasShortcut = true
                break
            }
        }
        return !preview.showStatus &&
            !preview.mediaTitle && !preview.mediaArtist && !preview.mediaArt &&
            preview.mediaState !== 1 && preview.mediaState !== 2 &&
            preview.mediaState !== 3 && preview.mediaState !== 6 &&
            !preview.mediaCanToggle && !preview.mediaCanNext && !preview.mediaCanPrevious &&
            !(preview.mediaState === 0 && preview.coverNotifications.length > 0) &&
            !hasShortcut
    }
    onShowSystemCoverChanged: {
        if (showSystemCover) console.info("Cover: system preview requested")
    }
    cover: showSystemCover ? null : customCoverComponent
    Component {
        id: customCoverComponent
        CoverBackground {
            id: appCover
            objectName: "standaloneCover"
            readonly property var notification: preview.coverNotifications.length > 0 &&
                                                preview.mediaState === 0
                                                ? preview.coverNotifications[0] : null
            readonly property var actions: {
                var result = []
                if (preview.mediaCanPrevious) result.push({ kind: "previous" })
                if (preview.mediaCanToggle) result.push({ kind: "toggle" })
                if (preview.mediaCanNext) result.push({ kind: "next" })
                var shortcuts = preview.coverShortcuts
                for (var i = 0; i < shortcuts.length && result.length < 3; ++i) {
                    var icon = preview.coverShortcutIcon(i)
                    if (icon)
                        result.push({ kind: "shortcut", index: i, label: shortcuts[i], icon: icon })
                }
                return result
            }
            readonly property var shownShortcuts: {
                var result = []
                for (var i = 0; i < actions.length; ++i)
                    if (actions[i].kind === "shortcut") result.push(actions[i])
                return result
            }
            onShownShortcutsChanged: preview.reportCoverShortcutCount(shownShortcuts.length)
            function actionIcon(index) {
                var action = actions[index]
                if (!action) return ""
                if (action.kind === "toggle")
                    return preview.mediaState === 3 ? "image://theme/icon-cover-pause" : "image://theme/icon-cover-play"
                if (action.kind === "next") return "image://theme/icon-cover-next-song"
                if (action.kind === "previous") return "image://theme/icon-cover-previous-song"
                return action.icon
            }
            function triggerAction(index) {
                var action = actions[index]
                if (!action) return
                if (action.kind === "toggle") preview.mediaToggle()
                else if (action.kind === "next") preview.mediaNext()
                else if (action.kind === "previous") preview.mediaPrevious()
                else preview.activateCoverShortcut(action.index)
            }
            Item {
                id: coverContent
                objectName: "coverContent"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: appCover.coverActionArea.top
                anchors.margins: Theme.paddingMedium
                clip: true
                readonly property bool wideMedia: appCover.width > appCover.height && preview.mediaState !== 0
                Item {
                    id: coverImageSlot
                    objectName: "coverImageSlot"
                    width: coverContent.wideMedia
                           ? Math.max(0, Math.min(coverContent.height, coverContent.width * 0.53))
                           : Math.max(0, Math.min(coverContent.width, coverContent.height * 0.38, Theme.dp(128),
                                                  coverContent.height - coverDetails.height
                                                  - (coverDetails.height > 0 ? Theme.paddingSmall : 0)))
                    height: width
                    x: coverContent.wideMedia ? 0 : (coverContent.width - width) / 2
                    y: coverContent.wideMedia ? (coverContent.height - height) / 2
                       : (coverContent.height - height - coverDetails.height
                          - (coverDetails.height > 0 && height > 0 ? Theme.paddingSmall : 0)) / 2
                    Image {
                        id: coverArt
                        objectName: "coverArtwork"
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectFit
                        source: preview.mediaArt
                    }
                    Image {
                        id: coverAppIcon
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectFit
                        visible: coverArt.status !== Image.Ready
                        source: preview.coverAppIcon
                    }
                    Image {
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectFit
                        visible: coverArt.status !== Image.Ready && coverAppIcon.status !== Image.Ready
                        source: "image://theme/icon-m-file-apk"
                    }
                }
                Column {
                    id: coverDetails
                    objectName: "coverDetails"
                    x: coverContent.wideMedia ? coverImageSlot.width + Theme.paddingSmall : 0
                    y: coverContent.wideMedia ? (coverContent.height - height) / 2
                       : coverImageSlot.y + coverImageSlot.height
                         + (coverImageSlot.height > 0 && height > 0 ? Theme.paddingSmall : 0)
                    width: coverContent.wideMedia ? Math.max(0, coverContent.width - x) : coverContent.width
                    spacing: Theme.paddingSmall
                    Label {
                        id: coverTitle
                        objectName: "coverMediaTitle"
                        width: parent.width
                        visible: text.length > 0
                        text: preview.mediaTitle
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeSmall
                    }
                    Label {
                        id: coverArtist
                        objectName: "coverMediaArtist"
                        width: parent.width
                        visible: text.length > 0
                        text: preview.mediaArtist
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall
                    }
                    Label {
                        id: notificationTitle
                        objectName: "coverNotificationTitle"
                        width: parent.width
                        visible: text.length > 0
                        text: appCover.notification ? appCover.notification.title || "" : ""
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeSmall
                    }
                    Label {
                        id: notificationBody
                        objectName: "coverNotificationBody"
                        width: parent.width
                        visible: text.length > 0
                        text: appCover.notification ? appCover.notification.body || "" : ""
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall
                    }
                    Rectangle {
                        id: notificationProgress
                        objectName: "coverNotificationProgress"
                        width: parent.width
                        height: Theme.dp(4)
                        visible: appCover.notification && !appCover.notification.indeterminate &&
                                 appCover.notification.progressMax > 0
                        color: Theme.rgba(Theme.primaryColor, 0.3)
                        Rectangle {
                            height: parent.height
                            width: parent.width * Math.max(0, Math.min(1,
                                appCover.notification && appCover.notification.progressMax > 0
                                ? appCover.notification.progress / appCover.notification.progressMax : 0))
                            color: Theme.highlightColor
                        }
                    }
                    Label {
                        id: notificationIndeterminate
                        width: parent.width
                        visible: appCover.notification && appCover.notification.indeterminate
                        text: qsTr("In progress")
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: Theme.fontSizeExtraSmall
                    }
                    Column {
                        id: shortcutLegend
                        objectName: "coverShortcutLegend"
                        width: parent.width
                        visible: appCover.shownShortcuts.length > 0
                        Repeater {
                            model: appCover.shownShortcuts
                            Label {
                                width: shortcutLegend.width
                                text: modelData.label
                                textFormat: Text.PlainText
                                truncationMode: TruncationMode.Fade
                                font.pixelSize: Theme.fontSizeExtraSmall
                            }
                        }
                    }
                }
            }
            CoverActionList {
                objectName: "coverThreeActions"
                enabled: appCover.actions.length === 3
                CoverAction {
                    objectName: "coverThreeFirst"
                    iconSource: appCover.actionIcon(0)
                    onTriggered: appCover.triggerAction(0)
                }
                CoverAction {
                    objectName: "coverThreeSecond"
                    iconSource: appCover.actionIcon(1)
                    onTriggered: appCover.triggerAction(1)
                }
                CoverAction {
                    objectName: "coverThreeThird"
                    iconSource: appCover.actionIcon(2)
                    onTriggered: appCover.triggerAction(2)
                }
            }
            CoverActionList {
                objectName: "coverTwoActions"
                enabled: appCover.actions.length === 2
                CoverAction {
                    objectName: "coverTwoFirst"
                    iconSource: appCover.actionIcon(0)
                    onTriggered: appCover.triggerAction(0)
                }
                CoverAction {
                    objectName: "coverTwoSecond"
                    iconSource: appCover.actionIcon(1)
                    onTriggered: appCover.triggerAction(1)
                }
            }
            CoverActionList {
                objectName: "coverOneAction"
                enabled: appCover.actions.length === 1
                CoverAction {
                    objectName: "coverOneFirst"
                    iconSource: appCover.actionIcon(0)
                    onTriggered: appCover.triggerAction(0)
                }
            }
        }
    }
    AndroidFilePicker {
        host: pickerHost
        stack: pickerStack
        allowedOrientations: root.auroraOrientations()
    }
    AndroidNativeUi {
        host: preview
        stack: pickerStack
        navigation: pageStack
        allowedOrientations: root.auroraOrientations()
    }

    Connections {
        target: pickerHost
        ignoreUnknownSignals: true
        onShowUninstallInstructions: {
            if (uninstallNotice.packages.indexOf(packageName) !== -1) return
            if (uninstallNotice.packages.length >= 16) {
                console.warn("ACL uninstall: too many pending instructions")
                return
            }
            uninstallNotice.packages = uninstallNotice.packages.concat([packageName])
            console.info("ACL uninstall: removal instructions displayed")
        }
        onUninstallCheckFailed: {
            if (uninstallNotice.packages.indexOf(packageName) === -1)
                uninstallNotice.packages = [packageName].concat(uninstallNotice.packages)
            uninstallNotice.checkFailed = true
        }
    }

    Item {
        id: uninstallNotice
        objectName: "uninstallInstructions"
        parent: pageStack
        anchors.fill: parent
        z: 100001
        property var packages: []
        property bool checkFailed: false
        visible: packages.length > 0
        Rectangle {
            anchors.fill: parent
            color: "#99000000"
            MouseArea { anchors.fill: parent }
        }
        Rectangle {
            id: uninstallPanel
            width: Math.min(parent.width - 2 * Theme.paddingLarge, Theme.dp(560))
            height: Math.min(parent.height - 2 * Theme.paddingLarge, uninstallContent.height + 2 * Theme.paddingLarge)
            anchors.centerIn: parent
            color: Theme.colorScheme === Theme.LightOnDark ? "#303030" : "#f2f2f2"
            radius: Theme.paddingMedium
            SilicaFlickable {
                anchors.fill: parent
                anchors.margins: Theme.paddingLarge
                contentHeight: uninstallContent.height
                clip: true
                VerticalScrollDecorator {}
                Column {
                    id: uninstallContent
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Label {
                        width: parent.width
                        font.pixelSize: Theme.fontSizeLarge
                        text: qsTr("Remove application")
                        wrapMode: Text.Wrap
                    }
                    Label {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: qsTr("To remove %1, delete it from the Aurora application screen, then return here and tap Close.")
                              .arg(uninstallNotice.packages.length ? uninstallNotice.packages[0] : "")
                        wrapMode: Text.WrapAnywhere
                    }
                    Label {
                        width: parent.width
                        visible: uninstallNotice.checkFailed
                        text: qsTr("Could not check removal. Please try again.")
                        wrapMode: Text.Wrap
                    }
                    Button {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Close")
                        onClicked: {
                            if (pickerHost.completeUninstall(uninstallNotice.packages[0])) {
                                uninstallNotice.checkFailed = false
                                uninstallNotice.packages = uninstallNotice.packages.slice(1)
                            } else uninstallNotice.checkFailed = true
                        }
                    }
                }
            }
        }
    }

    Item {
        id: pickerStack
        function push(page, properties) {
            var result = Navigation.pick(page, properties, pickerStack)
            navigationTimer.restart()
            return result
        }
    }

    Timer {
        id: navigationTimer
        interval: 0
        onTriggered: Navigation.update()
    }

    Timer {
        id: frameTimer
        interval: 100
        onTriggered: Navigation.frameTimeout()
    }

    Connections {
        target: preview
        onFrameChanged: Navigation.frameChanged()
        onGestureBackResult: Navigation.gestureBackResult(result)
        onAppBackgrounded: Navigation.appBackgrounded()
        onWindowDeactivationRequested: root.deactivate()
    }

    Connections {
        target: pageStack
        onBusyChanged: navigationTimer.restart()
        onCurrentPageChanged: navigationTimer.restart()
    }

    initialPage: Component {
        Page {
            id: backPage
            allowedOrientations: root.auroraOrientations()
            property bool navigationError: false
            Component.onCompleted: {
                Navigation.initialize(pageStack, backPage, previewPage, preview, pickerHost,
                                      PageStackAction.Immediate, PageStatus.Active, frameTimer,
                                      null, null, backBlurFadeOverlay)
                navigationTimer.restart()
            }
            Component.onDestruction: Navigation.shutdown()
            onStatusChanged: navigationTimer.restart()

            BackFallbackGlass {
                requested: !backPage.navigationError &&
                           (preview.closeOnBackGesture ||
                            !(preview.hasBackPreview || preview.hasCurrentBackFrame))
                darkTheme: root.systemDark
                accentColor: root.systemAccent
            }
            Loader {
                objectName: "backPreviewLoader"
                anchors.fill: parent
                active: !backPage.navigationError && !preview.closeOnBackGesture &&
                        (preview.hasBackPreview || preview.hasCurrentBackFrame)
                sourceComponent: Component {
                    PreviewSurface {
                        backPreview: true
                        player: preview
                    }
                }
            }
            Column {
                anchors.centerIn: parent
                visible: backPage.navigationError
                spacing: Theme.paddingMedium
                Label { text: qsTr("Unable to open Android preview") }
                Button { text: qsTr("Close"); onClicked: { Navigation.shutdown(); preview.close() } }
            }
        }
    }

    Component {
        id: previewPage
        Page {
            id: guestPage
            allowedOrientations: root.auroraOrientations()
            backNavigation: true
            property string diagnosticFileError: ""
            property bool hidingCaptureControls: false
            onStatusChanged: navigationTimer.restart()
            NativeSceneComposition {
                id: nativeScene
                objectName: "nativeSceneLayer"
                anchors.fill: parent
                anchors.bottomMargin: -Math.max(0, pageStack.panelSize - root.bottomMargin)
                player: preview
                available: preview.nativeSceneAvailable
                sceneWidth: preview.nativeSceneWidth
                sceneHeight: preview.nativeSceneHeight
            }
            PreviewSurface {
                anchors.fill: parent
                // Silica shrinks the page for the keyboard; Android handles it as an inset instead.
                anchors.bottomMargin: -Math.max(0, pageStack.panelSize - root.bottomMargin)
                player: preview
                pageOrientation: {
                    switch (guestPage.orientation) {
                    case Orientation.Portrait: return Qt.PortraitOrientation
                    case Orientation.Landscape: return Qt.LandscapeOrientation
                    case Orientation.PortraitInverted: return Qt.InvertedPortraitOrientation
                    case Orientation.LandscapeInverted: return Qt.InvertedLandscapeOrientation
                    default: return Qt.PrimaryOrientation
                    }
                }
                edgeZoneWidth: Theme.dp(preview.backGestureEdgeDp)
            }
            OrientationFrameCover { player: preview }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                width: parent.width - 2 * Theme.horizontalPageMargin
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: preview.showStatus
                text: preview.status
            }
            Rectangle {
                objectName: "standaloneDiagnosticError"
                anchors.top: parent.top
                width: parent.width
                height: diagnosticErrorLabel.height + 2 * Theme.paddingSmall
                color: Theme.rgba(Theme.errorColor, 0.9)
                visible: guestPage.diagnosticFileError.length > 0
                Label {
                    id: diagnosticErrorLabel
                    x: Theme.horizontalPageMargin
                    y: Theme.paddingSmall
                    width: parent.width - 2 * x
                    wrapMode: Text.Wrap
                    text: qsTr("Diagnostic file could not be saved: %1").arg(guestPage.diagnosticFileError)
                }
            }
            Rectangle {
                id: logOverlay
                objectName: "diagnosticOverlay"
                anchors.top: parent.top
                anchors.topMargin: guestPage.diagnosticFileError.length > 0 ? diagnosticErrorLabel.height + 2 * Theme.paddingSmall : 0
                anchors.left: parent.left
                width: Math.min(parent.width, Theme.dp(500))
                height: Math.min(overlayLabel.contentHeight + 2 * Theme.paddingSmall, parent.height * 0.25)
                color: "#99000000"
                visible: overlayLabel.text.length > 0 && !guestPage.hidingCaptureControls
                clip: true
                Label {
                    id: overlayLabel
                    objectName: "diagnosticOverlayText"
                    x: Theme.paddingSmall
                    y: parent.height - height - Theme.paddingSmall
                    width: parent.width - 2 * x
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: "white"
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
            }
            Timer {
                interval: 500
                running: guestPage.status === PageStatus.Active
                repeat: true
                triggeredOnStart: true
                onTriggered: overlayLabel.text = diagnosticLog.overlayText()
            }
            Connections {
                target: preview
                onFrameCaptureStatusChanged: {
                    if (!preview.frameCapturePending)
                        guestPage.hidingCaptureControls = false
                }
            }
            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingSmall
                visible: preview.frameCaptureEnabled && !guestPage.hidingCaptureControls
                Button {
                    objectName: "captureDiagnosticFrames"
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: preview.frameCapturePending ? qsTr("Capturing diagnostic frames...") : qsTr("Save diagnostic frames")
                    enabled: !preview.frameCapturePending
                    onClicked: {
                        guestPage.hidingCaptureControls = true
                        preview.captureFramePair()
                        if (!preview.frameCapturePending)
                            guestPage.hidingCaptureControls = false
                    }
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: preview.frameCaptureStatus.length > 0
                    text: preview.frameCaptureStatus
                }
            }
            Timer {
                interval: 1000
                running: typeof standaloneFileDiagnostics !== "undefined" && standaloneFileDiagnostics
                repeat: true
                triggeredOnStart: true
                onTriggered: guestPage.diagnosticFileError = diagnosticLog.standaloneDiagnosticFileError()
            }
        }
    }
}
