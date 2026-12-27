import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0 as Aurora
import Sailfish.Pickers 1.0
import Nemo.Configuration 1.0
import Nemo.Notifications 1.0
import AndroidCompatibilityLayer.MicroG 1.0
import AndroidCompatibilityLayer.Preview 1.0
import "AuroraOrientation.js" as AuroraOrientation
import "PreviewNavigation.js" as StoreNavigation

ApplicationWindow {
    id: window
    Item {
        parent: pageStack
        anchors.centerIn: parent
        width: pageStack.currentPage ? pageStack.currentPage.width : pageStack.width
        height: pageStack.currentPage ? pageStack.currentPage.height : pageStack.height
        rotation: pageStack.currentPage ? pageStack.currentPage.rotation : 0
        z: 100001
        SeasonalIcicles {
            objectName: "managerSeasonalIcicles"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: Theme.dp(28)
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
    BackBlurFade {
        id: storeBackBlurFadeOverlay
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        player: storePreview
        darkTheme: window.systemDark
        accentColor: window.systemAccent
        z: 100000
    }
    BackBlurFade {
        id: microgBackBlurFadeOverlay
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        player: microgPreview
        darkTheme: window.systemDark
        accentColor: window.systemAccent
        z: 100000
    }
    palette.colorScheme: probe.androidTheme === "light" ? Theme.DarkOnLight
                         : probe.androidTheme === "dark" ? Theme.LightOnDark : Theme.colorScheme
    readonly property color pageBackground: probe.androidTheme === "" ? "transparent" : palette.overlayBackgroundColor
    readonly property bool systemDark: Theme.colorScheme === Theme.LightOnDark
    readonly property color systemAccent: Theme.highlightColor
    property var microgPage: null
    property var microgBackPage: null
    property var microgReturnPage: null
    property var storePage: null
    property var storeBackPage: null
    property var storeReturnPage: null
    property bool storeCloseAfterReturn: false
    property bool storeCloseRequested: false
    property bool reopenStoreAfterAutoClose: false
    property var authenticationPage: null
    property var authenticationReturnPage: null
    property int authenticationPageSerial: 0
    property var launcherPage: null
    property var yandexFormComponent: null
    property var storeDownloadCards: []
    property bool storeDownloadAwaitingImport: false
    property var pendingNativeDownload: null
    property var selectedNativeDownload: null
    property string nativeDownloadDeferredPackage: ""
    property string localImportDeferredPackage: ""
    function updateStoreDownloadCards() {
        if (storePreview.storeDownloads.length) {
            storeDownloadGraceTimer.stop()
            storeDownloadAwaitingImport = false
            storeDownloadCards = storePreview.storeDownloads
        } else if (storeDownloadCards.length) {
            storeDownloadAwaitingImport = true
            if (!probe.libraryImportActive) storeDownloadGraceTimer.restart()
        }
    }
    Timer {
        id: storeDownloadGraceTimer
        interval: 2000
        onTriggered: {
            if (!probe.libraryImportActive && window.storeDownloadAwaitingImport) {
                window.storeDownloadCards = []
                window.storeDownloadAwaitingImport = false
            }
        }
    }
    readonly property var libraryApps: probe.installedApps
    function libraryAppName(app) {
        var name = String(app.displayLabel || "").trim()
        return name.length ? name : qsTr("App")
    }
    function libraryGroupKey(name) {
        var first = name.match(/^([\uD800-\uDBFF][\uDC00-\uDFFF]|.)/)[0].toLocaleUpperCase()
        if (/^[0-9]$/.test(first)) return "#"
        if (/^[\u0021-\u002f\u003a-\u0040\u005b-\u0060\u007b-\u007e]$/.test(first) ||
                first.length > 1) return "&"
        return first
    }
    function libraryAlphabet(groups) {
        var letters = ["&", "#"].concat("ABCDEFGHIJKLMNOPQRSTUVWXYZ".split(""),
                                        "АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ".split(""))
        for (var i = 0; i < groups.length; ++i)
            if (letters.indexOf(groups[i].letter) < 0) letters.push(groups[i].letter)
        return letters
    }
    function groupedLibraryApps(apps, pendingDownload, deferredDownload, deferredImport) {
        var groups = []
        var entries = []
        for (var a = 0; a < apps.length; ++a)
            if (apps[a].package !== deferredImport) entries.push(apps[a])
        if (pendingDownload && pendingDownload.package !== deferredDownload) {
            var alreadyPresent = false
            for (var p = 0; p < entries.length; ++p)
                if (entries[p].package === pendingDownload.package) alreadyPresent = true
            if (!alreadyPresent) entries.push(pendingDownload)
        }
        for (var i = 0; i < entries.length; ++i) {
            var name = libraryAppName(entries[i])
            var letter = libraryGroupKey(name)
            var group = null
            for (var j = 0; j < groups.length; ++j) {
                if (groups[j].letter === letter) {
                    group = groups[j]
                    break
                }
            }
            if (!group) {
                group = { "letter": letter, "apps": [] }
                groups.push(group)
            }
            group.apps.push(entries[i])
        }
        var alphabet = libraryAlphabet(groups)
        groups.sort(function(a, b) { return alphabet.indexOf(a.letter) - alphabet.indexOf(b.letter) })
        for (var k = 0; k < groups.length; ++k)
            groups[k].apps.sort(function(a, b) {
                var order = libraryAppName(a).localeCompare(libraryAppName(b))
                return order || String(a.package).localeCompare(String(b.package))
            })
        return groups
    }
    function updatePendingNativeDownload() {
        var packageName = probe.playStoreDownloadPackage
        var app = null
        if (packageName && probe.playStoreUpdatingPackage !== packageName) {
            if (selectedNativeDownload && selectedNativeDownload.package === packageName)
                app = selectedNativeDownload
            var results = probe.playStoreResults
            for (var i = 0; !app && i < results.length; ++i) {
                if (results[i].packageName === packageName && String(results[i].title || "").trim() &&
                        String(results[i].title).trim() !== packageName) {
                    app = { "package": packageName, "displayLabel": String(results[i].title).trim(),
                            "icon": results[i].iconUrl || "", "nativeDownload": true }
                    break
                }
            }
            if (!app) {
                for (var j = 0; j < libraryApps.length; ++j) {
                    if (libraryApps[j].package === packageName && String(libraryApps[j].displayLabel || "").trim()) {
                        app = { "package": packageName, "displayLabel": libraryApps[j].displayLabel,
                                "icon": libraryApps[j].icon || "", "nativeDownload": true }
                        break
                    }
                }
                if (!app && pendingNativeDownload && pendingNativeDownload.package === packageName)
                    app = pendingNativeDownload
            }
        }
        if (!packageName) selectedNativeDownload = null
        if ((!app && !pendingNativeDownload) ||
                (app && pendingNativeDownload && app.package === pendingNativeDownload.package &&
                 app.displayLabel === pendingNativeDownload.displayLabel && app.icon === pendingNativeDownload.icon))
            return
        pendingNativeDownload = app
    }
    Connections {
        target: probe
        onPlayStoreChanged: {
            window.updatePendingNativeDownload()
            if (window.launcherPage) window.launcherPage.nativeDownloadChanged()
        }
    }

    function closeStoreOnLibraryReturn() {
        if (storeCloseAfterReturn && !storeCloseRequested && launcherPage &&
                pageStack.currentPage === launcherPage && launcherPage.section === 0) {
            storeCloseRequested = true
            storePreview.closeStoreWhenIdle()
        }
    }
    Timer {
        id: storeLibraryCloseTimer
        interval: 0
        onTriggered: window.closeStoreOnLibraryReturn()
    }
    Connections {
        target: pageStack
        onCurrentPageChanged: {
            storeLibraryCloseTimer.restart()
        }
    }
    Connections {
        target: storePreview
        onStoreAutoCloseInterrupted: window.reopenStoreAfterAutoClose = !!window.storeBackPage
        onStoreDownloadsChanged: window.updateStoreDownloadCards()
    }
    function currentManagerPage() {
        return launcherPage && pageStack.currentPage === launcherPage
                ? launcherPage.currentSplitPage : pageStack.currentPage
    }
    function rpmDetailsAreVisible(current, applicationActive, appPackage) {
        return applicationActive && current && current.objectName === "appDetailsPage" &&
                current.appPackage === appPackage && !probe.installConfirmationVisible &&
                !launchInstallBanner.offered
    }
    function openYandexFormPage() {
        if (yandexFormComponent) return
        var component = Qt.createComponent(Qt.resolvedUrl("YandexFormPage.qml"))
        if (component.status === Component.Ready) {
            pageStack.push(component, { "formUrl": probe.yandexLogFormUrl,
                                        "allowedOrientations": auroraOrientations() })
        } else if (component.status === Component.Error) {
            console.warn("Aurora WebView is unavailable:", component.errorString())
            logActions.showError(qsTr("Aurora WebView is unavailable."))
        } else {
            yandexFormComponent = component
            component.statusChanged.connect(finishYandexFormComponentLoad)
        }
    }
    function finishYandexFormComponentLoad() {
        var component = yandexFormComponent
        if (!component || component.status === Component.Loading) return
        component.statusChanged.disconnect(finishYandexFormComponentLoad)
        yandexFormComponent = null
        if (component.status === Component.Ready) {
            pageStack.push(component, { "formUrl": probe.yandexLogFormUrl,
                                        "allowedOrientations": auroraOrientations() })
        } else {
            console.warn("Aurora WebView is unavailable:", component.errorString())
            logActions.showError(qsTr("Aurora WebView is unavailable."))
        }
    }
    function synchronizeAuthenticationPage() {
        if (sharedMicrogAuth.authenticationUiActive) {
            if (authenticationPage) return
            authenticationReturnPage = pageStack.currentPage
            authenticationPage = pageStack.push(authenticationPageComponent,
                                                 { "pageSerial": ++authenticationPageSerial })
            if (!authenticationPage) {
                authenticationReturnPage = null
                sharedMicrogAuth.authenticationBack()
            }
        } else if (authenticationPage) {
            var returnPage = authenticationReturnPage
            var closingPage = authenticationPage
            authenticationPage = null
            authenticationReturnPage = null
            if (returnPage && pageStack.currentPage !== returnPage)
                pageStack.pop(returnPage, PageStackAction.Immediate)
            else if (!returnPage && pageStack.currentPage === closingPage)
                pageStack.pop()
        }
    }
    Timer {
        id: restoreMicrogPage
        interval: 100
        repeat: true
        onTriggered: {
            if (!pageStack.busy) {
                stop()
                window.synchronizeAuthenticationPage()
            }
        }
    }
    Timer {
        id: microgBackCheck
        property int pageSerial: 0
        interval: 50
        repeat: true
        onTriggered: {
            if (pageStack.busy) return
            stop()
            if (pageSerial !== window.authenticationPageSerial ||
                    !sharedMicrogAuth.authenticationUiActive ||
                    !window.authenticationReturnPage || pageStack.currentPage !== window.authenticationReturnPage)
                return
            var closingPage = window.authenticationPage
            var returnPage = window.authenticationReturnPage
            window.authenticationPage = null
            window.authenticationReturnPage = null
            if (closingPage && pageStack.nextPage() === closingPage)
                pageStack.pop(returnPage, PageStackAction.Immediate)
            var settings = sharedMicrogAuth.microgSettingsUi
            var sent = settings ? sharedMicrogAuth.closeMicrogSettings()
                                : sharedMicrogAuth.cancelAuthentication()
            if (!sent) {
                console.warn(settings ? "Could not close the microG settings screen" : "Could not cancel Google sign-in")
                managerErrorNotice.show(settings ? qsTr("Could not close microG settings.")
                                                 : qsTr("Could not cancel sign-in."))
                restoreMicrogPage.start()
            } else {
                microgCloseTimeout.restart()
            }
        }
    }
    Timer {
        id: microgCloseTimeout
        interval: 3000
        onTriggered: {
            if (sharedMicrogAuth.authenticationUiActive) {
                var settings = sharedMicrogAuth.microgSettingsUi
                console.warn(settings ? "Timed out waiting for microG settings to close"
                                      : "Timed out waiting for Google sign-in to close")
                managerErrorNotice.show(settings ? qsTr("Could not close microG settings.")
                                                 : qsTr("Could not cancel sign-in."))
                restoreMicrogPage.start()
            }
        }
    }
    allowedOrientations: auroraOrientations()
    Component.onCompleted: {
        probe.setInstallUiReady(true)
        updatePendingNativeDownload()
        synchronizeAuthenticationPage()
    }
    Component.onDestruction: probe.setInstallUiReady(false)
    cover: Component {
        CoverBackground {
            id: managerCover
            objectName: "managerCover"
            readonly property url storeIcon: Qt.resolvedUrl(window.systemDark ? "icons/cover-aurora-store-light.svg"
                                                                               : "icons/cover-aurora-store-dark.svg")
            function installApk() {
                if (window.launcherPage) window.launcherPage.openApkPicker()
            }
            function openCatalog() {
                if (window.launcherPage) window.launcherPage.openCatalogFromCover()
            }
            Item {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: managerCover.coverActionArea.top
                anchors.margins: Theme.paddingMedium
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 2 * Theme.paddingSmall
                    visible: window.libraryApps.length === 0
                    text: qsTr("No Apps Yet")
                    font.pixelSize: Theme.fontSizeExtraSmall
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                GridView {
                    id: coverAppsGrid
                    objectName: "coverAppsRepeater"
                    anchors.fill: parent
                    clip: true
                    model: window.libraryApps
                    property int columnCount: managerCover.width > managerCover.height ? 2 : 1
                    cellWidth: width / columnCount
                    cellHeight: Theme.itemSizeSmall
                    delegate: Item {
                        width: coverAppsGrid.cellWidth
                        height: coverAppsGrid.cellHeight
                        Image {
                            id: coverAppIcon
                            objectName: "coverAppIcon"
                            x: Theme.paddingSmall
                            width: Theme.iconSizeSmall
                            height: width
                            anchors.verticalCenter: parent.verticalCenter
                            fillMode: Image.PreserveAspectFit
                            source: modelData.icon || "image://theme/icon-m-file-apk"
                            onStatusChanged: {
                                if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                    source = "image://theme/icon-m-file-apk"
                            }
                        }
                        Label {
                            objectName: "coverAppName"
                            x: coverAppIcon.x + coverAppIcon.width + Theme.paddingSmall
                            width: parent.width - x - Theme.paddingSmall
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label || modelData.package
                            textFormat: Text.PlainText
                            truncationMode: TruncationMode.Fade
                            font.pixelSize: Theme.fontSizeExtraSmall
                        }
                    }
                }
            }
            CoverActionList {
                objectName: "coverActionsWithoutLogs"
                enabled: !probe.detailedLogEnabled
                CoverAction {
                    iconSource: "image://theme/icon-cover-new"
                    onTriggered: managerCover.installApk()
                }
                CoverAction {
                    objectName: "coverOpenOfficialStoreWithoutLogs"
                    iconSource: managerCover.storeIcon
                    onTriggered: managerCover.openCatalog()
                }
            }
            CoverActionList {
                objectName: "coverActionsWithLogs"
                enabled: probe.detailedLogEnabled
                CoverAction {
                    objectName: "coverInstallApk"
                    iconSource: "image://theme/icon-cover-new"
                    onTriggered: managerCover.installApk()
                }
                CoverAction {
                    objectName: "coverSaveLog"
                    iconSource: "image://theme/icon-s-export"
                    onTriggered: if (probe.detailedLogEnabled && window.launcherPage) window.launcherPage.saveLogFromCover()
                }
                CoverAction {
                    objectName: "coverOpenOfficialStore"
                    iconSource: managerCover.storeIcon
                    onTriggered: managerCover.openCatalog()
                }
            }
        }
    }
    DownloadNotification { id: microgDownloadNotification; title: qsTr("microG") }

    Notification {
        id: rpmErrorBanner
        objectName: "rpmErrorBanner"
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        previewSummary: qsTr("Android App Manager")
    }

    Notification {
        id: coverActionBanner
        objectName: "coverActionBanner"
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        previewSummary: qsTr("Android App Manager")
    }
    Connections {
        target: sharedMicrogAuth
        onAuthenticationUiChanged: {
            if (!sharedMicrogAuth.authenticationUiActive) microgCloseTimeout.stop()
            window.synchronizeAuthenticationPage()
        }
    }
    ErrorNotice { id: managerErrorNotice; objectName: "managerErrorNotice" }
    Connections {
        target: probe
        ignoreUnknownSignals: true
        onManagerError: managerErrorNotice.show(message)
    }
    Connections {
        target: probe
        ignoreUnknownSignals: true
        onExternalInstallBusyChanged: {
            if (probe.libraryImportActive) {
                storeDownloadGraceTimer.stop()
            } else {
                if (window.storeDownloadAwaitingImport) {
                    window.storeDownloadCards = []
                    window.storeDownloadAwaitingImport = false
                }
                if (window.launcherPage) window.launcherPage.finishFailedLocalImport()
            }
        }
        onLibraryImportCommitting: {
            if (window.launcherPage) window.launcherPage.prepareLocalImportArrival(appPackage)
        }
        onInstalledAppsChanged: {
            if (window.launcherPage) window.launcherPage.cancelNativeArrival()
        }
        onPreviewRunningChanged: {
            if (window.reopenStoreAfterAutoClose && !probe.isAppRunning("com.aurora.store")) {
                window.reopenStoreAfterAutoClose = false
                if (window.storeBackPage) probe.openOfficialStore()
            }
        }
        onMicrogDownloadNotification: microgDownloadNotification.publishUpdate(message, percent, complete)
        onMicrogPreviewRequested: {
            if (!window.microgBackPage) {
                window.microgReturnPage = pageStack.currentPage
                window.microgBackPage = pageStack.push(storeBackPageComponent, { "isStore": false })
                if (!window.microgBackPage) {
                    console.error("Could not open microG settings")
                    window.microgReturnPage = null
                    microgPreview.stop()
                }
            }
        }
        onOfficialStorePreviewRequested: {
            window.storeCloseAfterReturn = false
            window.storeCloseRequested = false
            storePreview.cancelStoreCloseWhenIdle()
            if (window.storePage) {
                if (pageStack.currentPage !== window.storePage &&
                        pageStack.currentPage !== window.storeBackPage)
                    pageStack.pop(window.storePage, PageStackAction.Immediate)
                return
            }
            if (window.storeBackPage) return
            window.storeReturnPage = pageStack.currentPage
            window.storeBackPage = pageStack.push(storeBackPageComponent)
            if (!window.storeBackPage) {
                console.error("Could not open Aurora Store")
                window.storeReturnPage = null
                storePreview.stop()
            }
        }
        onOfficialStoreLaunchFailed: {
            coverActionBanner.previewBody = message
            coverActionBanner.replacesId = 0
            coverActionBanner.publish()
        }
        onLibraryAppAddedNotice: {
            if (window.storeDownloadAwaitingImport) {
                window.storeDownloadCards = []
                window.storeDownloadAwaitingImport = false
                storeDownloadGraceTimer.stop()
            }
        }
        onAutomaticRpmPrepared: {
            if (window.launcherPage) window.launcherPage.localImportRpmFinished(appPackage, success)
        }
        onStandaloneRpmError: {
            var current = pageStack.currentPage
            if (window.rpmDetailsAreVisible(current, Qt.application.state === Qt.ApplicationActive, appPackage))
                return
            rpmErrorBanner.previewBody = message
            rpmErrorBanner.replacesId = 0
            rpmErrorBanner.publish()
        }
        onStandaloneInstallOffered: {
            launchInstallBanner.appPackage = appPackage
            launchInstallBanner.errorMessage = message
            launchInstallBanner.offered = true
        }
    }
    Item {
        id: launchInstallBanner
        objectName: "launchInstallBanner"
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        anchors.fill: parent
        z: 9000
        visible: offered
        property bool offered: false
        property string appPackage: ""
        property string errorMessage: ""
        Timer {
            id: finishLaunchInstall
            property var pane
            property string acceptedPackage: ""
            interval: 16
            repeat: true
            onTriggered: {
                if (pane) return
                stop()
                launchInstallBanner.offered = false
                if (acceptedPackage) probe.installStandaloneRpm(acceptedPackage)
                acceptedPackage = ""
            }
        }
        Loader {
            anchors.fill: parent
            active: launchInstallBanner.offered
            sourceComponent: Component {
                Item {
                    function updateDisplayMode() {
                        if (offerSplitView.count < 2) return
                        var activeItems = width >= Theme.dp(900) ? 2 : 1
                        offerSplitView.setMinActiveItems(1, Aurora.SplitView.Immediate)
                        offerSplitView.setMaxActiveItems(activeItems, Aurora.SplitView.Immediate)
                        offerSplitView.setMinActiveItems(activeItems, Aurora.SplitView.Immediate)
                    }
                    Component.onCompleted: {
                        offerSplitView.push(offerBackground, {}, 6, Aurora.SplitView.Immediate)
                        offerSplitView.push(offerPane, {}, 6, Aurora.SplitView.Immediate)
                        updateDisplayMode()
                    }
                    onWidthChanged: updateDisplayMode()
                    Aurora.SplitView {
                        id: offerSplitView
                        objectName: "launchInstallSplitView"
                        anchors.fill: parent
                        splitter: Rectangle {
                            width: Theme.dp(1)
                            color: palette.secondaryColor
                        }
                    }
                    Component {
                        id: offerBackground
                        Item {}
                    }
                    Component {
                        id: offerPane
                        PageStack {
                            id: offerStack
                            objectName: "launchInstallPane"
                            clip: true
                            forwardNavigation: !!currentPage && currentPage.forwardNavigation
                            Component.onCompleted: push(offerDialog, {}, PageStackAction.Immediate)
                            Component {
                                id: offerDialog
                                Dialog {
                                    id: launchInstallDialog
                                    objectName: "launchInstallDialog"
                                    readonly property var pageStack: offerStack
                                    backgroundColor: window.pageBackground
                                    allowedOrientations: window.auroraOrientations()
                                    forwardNavigation: false
                                    canAccept: !probe.standaloneRpmBusy
                                    onRejected: {
                                        finishLaunchInstall.pane = offerStack
                                        finishLaunchInstall.acceptedPackage = ""
                                        finishLaunchInstall.start()
                                    }
                                    SplitActionBar {
                                        id: launchInstallBar
                                        objectName: "launchInstallBar"
                                        anchors.top: parent.top
                                        width: parent.width
                                        portrait: launchInstallDialog.isPortrait
                                        actionObjectName: "launchInstallButton"
                                        cancelObjectName: "cancelLaunchInstall"
                                        actionText: qsTr("Install")
                                        actionEnabled: launchInstallDialog.canAccept
                                        onCanceled: launchInstallBanner.offered = false
                                        onTriggered: {
                                            finishLaunchInstall.pane = offerStack
                                            finishLaunchInstall.acceptedPackage = launchInstallBanner.appPackage
                                            finishLaunchInstall.start()
                                            launchInstallBanner.offered = false
                                        }
                                    }
                                    SilicaFlickable {
                                        objectName: "launchInstallScroll"
                                        anchors.top: launchInstallBar.bottom
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        contentHeight: launchInstallContent.height + Theme.paddingLarge
                                        clip: true
                                        VerticalScrollDecorator {}
                                        Column {
                                            id: launchInstallContent
                                            width: parent.width
                                            spacing: Theme.paddingSmall
                                            Label {
                                                objectName: "launchInstallTitle"
                                                x: Theme.horizontalPageMargin
                                                width: parent.width - 2 * x
                                                text: qsTr("Install as RPM")
                                                color: palette.primaryColor
                                                font.pixelSize: Theme.fontSizeLarge
                                                font.weight: Font.Medium
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                objectName: "launchInstallMessage"
                                                x: Theme.horizontalPageMargin
                                                width: parent.width - 2 * x
                                                text: qsTr("Could not launch %1. Install it as an RPM?").arg(launchInstallBanner.appPackage)
                                                textFormat: Text.PlainText
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                x: Theme.horizontalPageMargin
                                                width: parent.width - 2 * x
                                                visible: text.length > 0
                                                text: launchInstallBanner.errorMessage
                                                textFormat: Text.PlainText
                                                wrapMode: Text.Wrap
                                                font.pixelSize: Theme.fontSizeExtraSmall
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: microgPageComponent
        EmbeddedMicrogPage {
            allowedOrientations: window.auroraOrientations()
            Component.onCompleted: window.microgPage = this
            onClosed: window.microgPage = null
        }
    }
    Component {
        id: storePageComponent
        EmbeddedMicrogPage {
            allowedOrientations: window.auroraOrientations()
            Component.onCompleted: window.storePage = this
            onClosed: {
                window.storePage = null
                window.storeCloseAfterReturn = true
                storeLibraryCloseTimer.restart()
            }
        }
    }
    Component {
        id: storeBackPageComponent
        Page {
            id: storeBackPage
            property bool isStore: true
            readonly property var targetPreview: isStore ? storePreview : microgPreview
            objectName: isStore ? "storeBackPage" : "microgBackPage"
            allowedOrientations: window.auroraOrientations()
            property bool navigationError: false
            Component.onCompleted: {
                StoreNavigation.initialize(pageStack, storeBackPage, isStore ? storePageComponent : microgPageComponent,
                                           targetPreview, targetPreview, PageStackAction.Immediate,
                                           PageStatus.Active, storeFrameTimer,
                                           { "player": targetPreview, "stack": pageStack, "storeMode": isStore,
                                             "navigationPicker": function(component, properties, proxy) {
                                                 var result = StoreNavigation.pick(component, properties, proxy)
                                                 storeNavigationTimer.restart()
                                                 return result
                                             } },
                                           function() {
                                               var destination = isStore ? window.storeReturnPage : window.microgReturnPage
                                               if (destination) {
                                                   console.info("Embedded preview: returning to manager after Android Back.")
                                                   if (isStore) {
                                                       window.reopenStoreAfterAutoClose = false
                                                       window.storeCloseAfterReturn = true
                                                   }
                                                   pageStack.pop(destination, PageStackAction.Immediate)
                                                   if (isStore) storeLibraryCloseTimer.restart()
                                               } else
                                                   console.error("Cannot return from Android preview: manager page is unavailable")
                                           }, isStore ? storeBackBlurFadeOverlay : microgBackBlurFadeOverlay)
                storeNavigationTimer.restart()
            }
            Component.onDestruction: {
                StoreNavigation.shutdown()
                if (isStore) {
                    window.storeBackPage = null
                    window.storeReturnPage = null
                } else {
                    window.microgBackPage = null
                    window.microgReturnPage = null
                }
            }
            onStatusChanged: storeNavigationTimer.restart()
            Timer {
                id: storeNavigationTimer
                interval: 0
                onTriggered: StoreNavigation.update()
            }
            Timer {
                id: storeFrameTimer
                interval: 100
                onTriggered: StoreNavigation.frameTimeout()
            }
            Connections {
                target: pageStack
                onBusyChanged: storeNavigationTimer.restart()
                onCurrentPageChanged: storeNavigationTimer.restart()
            }
            Connections {
                target: storeBackPage.targetPreview
                onFrameChanged: StoreNavigation.frameChanged()
                onGestureBackResult: StoreNavigation.gestureBackResult(result)
                onAppBackgrounded: StoreNavigation.appBackgrounded()
            }
            Rectangle {
                anchors.fill: parent
                color: storeBackPage.targetPreview.backNavigationRootState === 2
                       ? "transparent" : window.palette.overlayBackgroundColor
            }
            BackFallbackGlass {
                objectName: "storeBackFallbackGlass"
                requested: !storeBackPage.navigationError &&
                           storeBackPage.targetPreview.backNavigationRootState !== 2 &&
                           !(storeBackPage.targetPreview.hasBackPreview || storeBackPage.targetPreview.hasCurrentBackFrame)
                darkTheme: window.systemDark
                accentColor: window.systemAccent
            }
            Loader {
                objectName: "storeBackPreviewLoader"
                anchors.fill: parent
                active: !storeBackPage.navigationError &&
                        storeBackPage.targetPreview.backNavigationRootState !== 2 &&
                        (storeBackPage.targetPreview.hasBackPreview || storeBackPage.targetPreview.hasCurrentBackFrame)
                sourceComponent: Component {
                    PreviewSurface { backPreview: true; player: storeBackPage.targetPreview }
                }
            }
            Column {
                anchors.centerIn: parent
                visible: storeBackPage.navigationError
                Label { text: qsTr("Unable to open Android preview") }
                Button {
                    text: qsTr("Close")
                    onClicked: {
                        storeBackPage.targetPreview.stop()
                        var destination = storeBackPage.isStore ? window.storeReturnPage : window.microgReturnPage
                        if (destination)
                            pageStack.pop(destination, PageStackAction.Immediate)
                    }
                }
            }
        }
    }
    Component {
        id: authenticationPageComponent
        Page {
            id: authenticationPageRoot
            objectName: "sharedMicrogAuthenticationPage"
            allowedOrientations: window.auroraOrientations()
            property bool wasActive: false
            property int pageSerial: 0
            backNavigation: true
            Keys.onEscapePressed: {
                if (!pageStack.busy) pageStack.navigateBack()
            }
            onStatusChanged: {
                if (status === PageStatus.Active) wasActive = true
                else if (wasActive) {
                    microgBackCheck.pageSerial = pageSerial
                    microgBackCheck.restart()
                }
            }
            PageHeader {
                id: authenticationHeader
                title: sharedMicrogAuth.microgSettingsUi ? qsTr("microG settings") : qsTr("Google sign-in")
                leftMargin: cancelAuthentication.visible ? Math.min(width - rightMargin,
                                            cancelAuthentication.width + 2 * Theme.horizontalPageMargin)
                                                         : Theme.horizontalPageMargin
            }
            Button {
                id: cancelAuthentication
                objectName: "cancelMicrogAuthentication"
                anchors.left: parent.left
                anchors.leftMargin: Theme.horizontalPageMargin
                anchors.verticalCenter: authenticationHeader.verticalCenter
                width: Math.min(implicitWidth, Math.max(0, parent.width - 3 * Theme.horizontalPageMargin))
                visible: !sharedMicrogAuth.microgSettingsUi
                text: qsTr("Cancel sign-in")
                Accessible.name: qsTr("Cancel sign-in")
                backgroundColor: "transparent"
                highlightBackgroundColor: "transparent"
                onClicked: if (!pageStack.busy) pageStack.navigateBack()
            }
            NativeSceneComposition {
                objectName: "sharedMicrogNativeScene"
                anchors.top: authenticationHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                player: sharedMicrogAuth
                available: sharedMicrogAuth.authenticationSceneAvailable
                sceneWidth: sharedMicrogAuth.authenticationSceneWidth
                sceneHeight: sharedMicrogAuth.authenticationSceneHeight
            }
            SharedMicrogAuthSurface {
                id: authenticationSurface
                objectName: "sharedMicrogAuthenticationSurface"
                anchors.top: authenticationHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                host: sharedMicrogAuth
                // Silica subtracts max(bottomMargin, panelSize) before laying out this page.
                keyboardInset: Math.max(0, window.pageStack.panelSize - window.bottomMargin)
                pageOrientation: {
                    switch (authenticationPageRoot.orientation) {
                    case Orientation.Portrait: return Qt.PortraitOrientation
                    case Orientation.Landscape: return Qt.LandscapeOrientation
                    case Orientation.PortraitInverted: return Qt.InvertedPortraitOrientation
                    case Orientation.LandscapeInverted: return Qt.InvertedLandscapeOrientation
                    default: return Qt.PrimaryOrientation
                    }
                }
                Component.onCompleted: sharedMicrogAuth.setAuthenticationSurface(
                                           authenticationSurface,
                                           authenticationSurface.width,
                                           authenticationSurface.height)
                onWidthChanged: sharedMicrogAuth.setAuthenticationSurface(
                                    authenticationSurface,
                                    authenticationSurface.width,
                                    authenticationSurface.height)
                onHeightChanged: sharedMicrogAuth.setAuthenticationSurface(
                                     authenticationSurface,
                                     authenticationSurface.width,
                                     authenticationSurface.height)
                Label {
                    objectName: "googleSignInWaiting"
                    anchors.centerIn: parent
                    visible: !sharedMicrogAuth.microgSettingsUi && !sharedMicrogAuth.authenticationFrameAvailable
                    text: qsTr("Waiting for the Google sign-in screen...")
                    color: "white"
                }
            }
            AndroidWebViewHost {
                id: authenticationWebViews
                host: sharedMicrogAuth
                directTouchInput: true
            }
            OrientationFrameCover {
                anchors.fill: authenticationSurface
                player: authenticationSurface
            }
            Connections {
                target: sharedMicrogAuth
                onAuthenticationWebViewRequest: authenticationWebViews.receive(operation, webViewId, payload)
            }
        }
    }
    Item {
        id: installConfirmation
        objectName: "installConfirmation"
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        anchors.fill: parent
        z: 10000
        visible: probe.installConfirmationVisible
        function answer(accepted) {
            if (!visible || finishInstallDecision.running) return
            finishInstallDecision.token = probe.installConfirmationToken
            finishInstallDecision.accepted = accepted
            finishInstallDecision.start()
        }
        Timer {
            id: finishInstallDecision
            interval: 0
            property string token: ""
            property bool accepted: false
            onTriggered: {
                if (probe.installConfirmationVisible && probe.installConfirmationToken === token)
                    probe.answerInstall(token, accepted)
            }
        }
        Loader {
            anchors.fill: parent
            active: installConfirmation.visible
            sourceComponent: Component {
                Item {
                    id: confirmationHost
                    property bool initialized: false
                    function updateDisplayMode() {
                        if (confirmationSplitView.count < 2) return
                        var activeItems = width > height ? 2 : 1
                        confirmationSplitView.setMinActiveItems(1, Aurora.SplitView.Immediate)
                        confirmationSplitView.setMaxActiveItems(activeItems, Aurora.SplitView.Immediate)
                        confirmationSplitView.setMinActiveItems(activeItems, Aurora.SplitView.Immediate)
                    }
                    Component.onCompleted: {
                        confirmationSplitView.push(confirmationBackground, {}, 8, Aurora.SplitView.Immediate)
                        confirmationSplitView.push(confirmationPane, {}, 4, Aurora.SplitView.Immediate)
                        updateDisplayMode()
                        initialized = true
                    }
                    onWidthChanged: updateDisplayMode()
                    onHeightChanged: updateDisplayMode()
                    Aurora.SplitView {
                        id: confirmationSplitView
                        objectName: "installConfirmationSplitView"
                        anchors.fill: parent
                        splitter: width > height ? confirmationSplitter : null
                        onCountChanged: if (confirmationHost.initialized && count < 2) installConfirmation.answer(false)
                    }
                    Component {
                        id: confirmationSplitter
                        Rectangle {
                            width: Theme._lineWidth
                            color: Theme.rgba(Theme.highlightColor, Theme.opacityLow)
                        }
                    }
                    Component {
                        id: confirmationBackground
                        Item {
                            MouseArea { anchors.fill: parent }
                        }
                    }
                    Component {
                        id: confirmationPane
                        PageStack {
                            id: confirmationStack
                            objectName: "installConfirmationPane"
                            clip: true
                            forwardNavigation: !!currentPage && currentPage.forwardNavigation
                            Component.onCompleted: push(confirmationDialog, {}, PageStackAction.Immediate)
                            Component {
                                id: confirmationDialog
                                Dialog {
                                    id: installConfirmationDialog
                                    objectName: "installConfirmationDialog"
                                    readonly property var pageStack: confirmationStack
                                    backgroundColor: window.palette.overlayBackgroundColor
                                    allowedOrientations: window.auroraOrientations()
                                    forwardNavigation: false
                                    onRejected: installConfirmation.answer(false)
                                    SplitActionBar {
                                        id: installConfirmationBar
                                        objectName: "installConfirmationBar"
                                        anchors.top: parent.top
                                        width: parent.width
                                        portrait: installConfirmationDialog.isPortrait
                                        cancelObjectName: "cancelInstall"
                                        actionObjectName: "confirmInstall"
                                        actionText: probe.installConfirmationIsUpdate ? qsTr("Update") : qsTr("Install")
                                        cancelEnabled: !finishInstallDecision.running
                                        actionEnabled: !finishInstallDecision.running
                                        onCanceled: installConfirmation.answer(false)
                                        onTriggered: installConfirmation.answer(true)
                                    }
                                    SilicaFlickable {
                                        objectName: "installConfirmationScroll"
                                        anchors.top: installConfirmationBar.bottom
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        clip: true
                                        contentHeight: installContent.height + Theme.paddingLarge
                                        VerticalScrollDecorator {}
                                        Column {
                                            id: installContent
                                            width: parent.width
                                            spacing: Theme.paddingMedium
                                            Label {
                                                x: Theme.horizontalPageMargin
                                                width: parent.width - 2 * x
                                                text: probe.installConfirmationIsUpdate ? qsTr("Update this app?") : qsTr("Install requested APK?")
                                                color: palette.primaryColor
                                                font.pixelSize: Theme.fontSizeLarge
                                                font.weight: Font.Medium
                                                wrapMode: Text.Wrap
                                            }
                                            Label { x: Theme.horizontalPageMargin; width: parent.width - 2 * x; text: probe.installConfirmationLabel; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                            Label { x: Theme.horizontalPageMargin; width: parent.width - 2 * x; text: probe.installConfirmationPackage; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                            Label { x: Theme.horizontalPageMargin; width: parent.width - 2 * x; text: qsTr("Version: %1").arg(probe.installConfirmationVersion) }
                                            Label {
                                                objectName: "installWarning"
                                                x: Theme.horizontalPageMargin
                                                width: parent.width - 2 * x
                                                text: probe.installConfirmationIsBundle
                                                      ? qsTr("Only install apps you trust. Signatures are not verified, and some incomplete bundles may not be detected. Android apps are not isolated from this app's data.")
                                                      : qsTr("Only install apps you trust. Signatures are not verified; split APKs are not supported, and some incomplete APKs may not be detected. Android apps are not isolated from this app's data.")
                                                wrapMode: Text.Wrap
                                                font.pixelSize: Theme.fontSizeExtraSmall
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    initialPage: Component {
        Page {
            id: launcher
            objectName: "launcherPage"
            backgroundColor: window.pageBackground
            allowedOrientations: window.auroraOrientations()
            backNavigation: managerSplitView.count <= 1 && !alphabetOverlay.visible
            property bool busy: probe.externalInstallBusy
            property int section: 0
            property var catalogPage: null
            property var settingsPage: null
            property var contextMenuApp: null
            readonly property var currentSplitPage: managerSplitView.lastActiveItem
            onSectionChanged: {
                if (section !== 0) cancelNativeArrival()
                storeLibraryCloseTimer.restart()
                if (section === 1 && pageStack.currentPage === launcher) {
                    if (catalogPage) catalogPage.stopBrowsing()
                    catalogPage = null
                    if (managerSplitView.count > 1)
                        managerSplitView.pop(libraryPane, Aurora.SplitView.Immediate)
                    if (!settingsPage)
                        settingsPage = pageStack.push(settingsPageComponent)
                    if (!settingsPage) {
                        console.error("Cannot open manager settings page")
                        section = 0
                    }
                } else if (section === 0 && settingsPage) {
                    settingsPage = null
                    pageStack.pop(launcher)
                }
            }
            property var apps: window.libraryApps
            readonly property var desiredAppGroups: window.groupedLibraryApps(
                apps, window.pendingNativeDownload, window.nativeDownloadDeferredPackage,
                window.localImportDeferredPackage)
            property var appGroups: []
            property bool libraryGroupsReady: false
            property var insertionPositions: ({})
            onDesiredAppGroupsChanged: {
                if (libraryGroupsReady) updateLibraryGroups()
            }
            property bool localApkImport: false
            property bool localImportCancelRequested: false
            property string importAnimationPhase: "idle"
            property string arrivingPackage: ""
            property string nativeArrivalPhase: ""
            property string nativeArrivalPackage: ""
            property string nativeArrivalTarget: ""
            property int nativeArrivalAttempts: 0
            property var nativeArrivalPositions: ({})
            property string nativeArrivalLabel: ""
            property string nativeArrivalIcon: ""
            function captureLibraryPositions() {
                var positions = {}
                for (var i = 0; i < libraryGroups.count; ++i) {
                    var group = libraryGroups.itemAt(i)
                    if (group) group.capturePositions(positions)
                }
                return positions
            }
            function updateLibraryGroups() {
                if (libraryInsertionTimer.running) finishLibraryInsertion()
                var previous = {}
                for (var i = 0; i < appGroups.length; ++i)
                    for (var j = 0; j < appGroups[i].apps.length; ++j)
                        previous[appGroups[i].apps[j].package] = true
                var added = false
                for (var k = 0; k < desiredAppGroups.length; ++k)
                    for (var n = 0; n < desiredAppGroups[k].apps.length; ++n)
                        if (!previous[desiredAppGroups[k].apps[n].package]) added = true
                var animate = added && !nativeArrivalPhase
                var positions = animate ? captureLibraryPositions() : ({})
                appGroups = desiredAppGroups
                if (!animate) return
                insertionPositions = positions
                for (var g = 0; g < libraryGroups.count; ++g) {
                    var group = libraryGroups.itemAt(g)
                    if (group) group.prepareNewItems(positions)
                }
                libraryInsertionTimer.framesRemaining = 2
                libraryInsertionTimer.restart()
            }
            function finishLibraryInsertion() {
                libraryInsertionTimer.stop()
                for (var j = 0; j < libraryGroups.count; ++j) {
                    var animatedGroup = libraryGroups.itemAt(j)
                    if (animatedGroup) {
                        animatedGroup.restorePositions(insertionPositions)
                        animatedGroup.animatePositions()
                        animatedGroup.animateNewItems()
                    }
                }
                insertionPositions = ({})
            }
            function libraryCard(packageName) {
                for (var i = 0; i < libraryGroups.count; ++i) {
                    var group = libraryGroups.itemAt(i)
                    var card = group && group.findCard(packageName)
                    if (card) return card
                }
                return null
            }
            function prepareNativeArrival(app) {
                if (libraryInsertionTimer.running) finishLibraryInsertion()
                cancelNativeArrival()
                if (!app || !app.packageName || !String(app.title || "").trim() ||
                        String(app.title).trim() === app.packageName || importAnimationPhase !== "idle")
                    return
                for (var i = 0; i < apps.length; ++i)
                    if (apps[i].package === app.packageName) return
                nativeArrivalTarget = app.packageName
                nativeArrivalPhase = "preparing"
                window.nativeDownloadDeferredPackage = nativeArrivalTarget
            }
            function acceptNativeArrival() {
                if (nativeArrivalPhase === "preparing") nativeArrivalPhase = "waitingClose"
            }
            function nativeCatalogClosed() {
                if (nativeArrivalPhase !== "waitingClose") return
                nativeArrivalAttempts = 0
                nativeArrivalTimer.restart()
            }
            function nativeDownloadChanged() {
                if (!nativeArrivalPhase || nativeArrivalPhase === "preparing") return
                if (!probe.playStoreBusy || probe.playStoreDownloadPackage !== nativeArrivalTarget ||
                        (nativeArrivalPhase === "flying" &&
                         (!window.pendingNativeDownload ||
                          window.pendingNativeDownload.displayLabel !== nativeArrivalLabel ||
                          window.pendingNativeDownload.icon !== nativeArrivalIcon)))
                    cancelNativeArrival()
            }
            function cancelNativeArrival() {
                if (!nativeArrivalPhase && !nativeArrivalPackage && !window.nativeDownloadDeferredPackage) return
                nativeArrivalTimer.stop()
                nativeCardTimer.stop()
                nativeCardAnimation.stop()
                storeButton.icon.rotation = 0
                storeIconOffset.x = 0
                storeIconOffset.y = 0
                for (var i = 0; i < libraryGroups.count; ++i) {
                    var group = libraryGroups.itemAt(i)
                    if (group) group.resetPositions()
                }
                nativeFlight.visible = false
                nativeArrivalPhase = ""
                nativeArrivalPackage = ""
                nativeArrivalTarget = ""
                nativeArrivalPositions = ({})
                nativeArrivalLabel = ""
                nativeArrivalIcon = ""
                window.nativeDownloadDeferredPackage = ""
            }
            function waitForNativeCatalogClose() {
                if (nativeArrivalPhase !== "waitingClose") return
                if (++nativeArrivalAttempts >= 80 || pageStack.currentPage !== launcher || section !== 0) {
                    cancelNativeArrival()
                    return
                }
                if (nativeArrivalAttempts < 10 || managerSplitView.count !== 1 ||
                        managerSplitView.lastActiveItem !== libraryPane || !libraryPane.visible ||
                        Math.abs(libraryPane.width - managerSplitView.width) > 1 ||
                        !window.pendingNativeDownload ||
                        window.pendingNativeDownload.package !== nativeArrivalTarget) {
                    nativeArrivalTimer.restart()
                    return
                }
                nativeArrivalPositions = captureLibraryPositions()
                nativeArrivalPackage = nativeArrivalTarget
                nativeArrivalPhase = "waitingCard"
                window.nativeDownloadDeferredPackage = ""
                nativeArrivalAttempts = 0
                nativeCardTimer.restart()
            }
            function startNativeCardFlight() {
                if (nativeArrivalPhase !== "waitingCard") return
                if (!window.pendingNativeDownload ||
                        window.pendingNativeDownload.package !== nativeArrivalTarget ||
                        pageStack.currentPage !== launcher || section !== 0) {
                    cancelNativeArrival()
                    return
                }
                var card = libraryCard(nativeArrivalTarget)
                if (!card || card.width <= 0 || card.height <= 0 || scroll.height <= 0) {
                    if (++nativeArrivalAttempts < 30) nativeCardTimer.restart()
                    else cancelNativeArrival()
                    return
                }
                var cardPosition = card.mapToItem(scroll.contentItem, 0, 0)
                if (cardPosition.y < scroll.contentY ||
                        cardPosition.y + card.height > scroll.contentY + scroll.height) {
                    scroll.contentY = Math.max(0, Math.min(cardPosition.y - scroll.height / 2,
                                                           scroll.contentHeight - scroll.height))
                    nativeArrivalPositions = ({})
                }
                for (var i = 0; i < libraryGroups.count; ++i) {
                    var group = libraryGroups.itemAt(i)
                    if (group) group.restorePositions(nativeArrivalPositions)
                }
                var target = card.mapToItem(nativeFlightViewport, 0, 0)
                var start = storeButton.icon.mapToItem(nativeFlightViewport,
                                                       storeButton.icon.width / 2, storeButton.icon.height / 2)
                var iconPosition = card.iconItem.mapToItem(card, 0, 0)
                var titlePosition = card.titleItem.mapToItem(card, 0, 0)
                nativeFlight.width = card.width
                nativeFlight.height = card.height
                nativeFlight.iconX = iconPosition.x
                nativeFlight.iconY = iconPosition.y
                nativeFlight.iconWidth = card.iconItem.width
                nativeFlight.iconSource = card.iconItem.source
                nativeFlight.titleX = titlePosition.x
                nativeFlight.titleY = titlePosition.y
                nativeFlight.titleWidth = card.titleItem.width
                nativeFlight.titleText = card.titleItem.text
                nativeFlight.x = start.x - nativeFlight.width / 2
                nativeFlight.y = -nativeFlight.height
                nativeFlight.destinationX = target.x
                nativeFlight.destinationY = target.y
                nativeArrivalLabel = window.pendingNativeDownload.displayLabel
                nativeArrivalIcon = window.pendingNativeDownload.icon
                nativeArrivalPhase = "flying"
                nativeCardAnimation.start()
            }
            function revealNativeCardFlight() {
                nativeFlight.visible = true
                for (var j = 0; j < libraryGroups.count; ++j) {
                    var animatedGroup = libraryGroups.itemAt(j)
                    if (animatedGroup) animatedGroup.animatePositions()
                }
            }
            function prepareLocalImportArrival(packageName) {
                if (!localApkImport) return
                var existing = false
                for (var i = 0; i < apps.length; ++i) {
                    if (apps[i].package === packageName) {
                        existing = true
                        break
                    }
                }
                arrivingPackage = packageName
                probe.holdAutomaticRpmForAnimation(packageName)
                if (!existing) window.localImportDeferredPackage = packageName
                console.info("APK arrival: waiting for library update")
            }
            function localImportRpmFinished(packageName, success) {
                if (!localApkImport || arrivingPackage !== packageName) return
                resetLocalImport()
                if (success) probe.releaseAutomaticRpmAfterAnimation(packageName)
                else probe.discardAutomaticRpmHandoff(packageName)
            }
            function finishFailedLocalImport() {
                if (localApkImport && !arrivingPackage) resetLocalImport()
            }
            function resetLocalImport() {
                localApkImport = false
                localImportCancelRequested = false
                importAnimationPhase = "idle"
                arrivingPackage = ""
                window.localImportDeferredPackage = ""
            }
            function hasLibraryGroup(letter) {
                for (var i = 0; i < appGroups.length; ++i)
                    if (appGroups[i].letter === letter) return true
                return false
            }
            function openAlphabet() {
                alphabetScroll.contentY = 0
                alphabetOverlay.opened = true
                alphabetOverlay.forceActiveFocus()
            }
            function closeAlphabet() {
                alphabetOverlay.opened = false
                launcher.forceActiveFocus()
            }
            function jumpToLibraryGroup(letter) {
                for (var i = 0; i < libraryGroups.count; ++i) {
                    var group = libraryGroups.itemAt(i)
                    if (group && group.letter === letter) {
                        var y = group.mapToItem(scroll.contentItem, 0, 0).y
                        scroll.contentY = Math.max(0, Math.min(y, scroll.contentHeight - scroll.height))
                        return
                    }
                }
            }
            Component.onCompleted: {
                appGroups = desiredAppGroups
                libraryGroupsReady = true
                window.launcherPage = launcher
            }
            Component.onDestruction: window.launcherPage = null
            Timer {
                id: libraryInsertionTimer
                interval: 16
                repeat: true
                // Allow the positioners to lay out the recreated delegates.
                property int framesRemaining: 0
                onTriggered: {
                    if (--framesRemaining <= 0) launcher.finishLibraryInsertion()
                }
            }
            Timer {
                id: nativeArrivalTimer
                interval: 50
                onTriggered: launcher.waitForNativeCatalogClose()
            }
            Timer {
                id: nativeCardTimer
                interval: 50
                onTriggered: launcher.startNativeCardFlight()
            }
            function openManagerPane(component, properties) {
                var replacing = managerSplitView.count > 1
                if (replacing) {
                    if (catalogPage) catalogPage.stopBrowsing()
                    catalogPage = null
                    managerSplitView.pop(libraryPane, Aurora.SplitView.Immediate)
                }
                return managerSplitView.push(component, properties, 4,
                                             replacing ? Aurora.SplitView.Immediate : Aurora.SplitView.Animated)
            }
            function openApkPicker() {
                if (localApkImport) {
                    if (!localImportCancelRequested) {
                        localImportCancelRequested = true
                        if (!probe.cancelLocalApkImport(arrivingPackage))
                            localImportCancelRequested = false
                    }
                    return
                }
                if (busy || probe.installConfirmationVisible || importAnimationPhase !== "idle") return
                cancelNativeArrival()
                probe.activateManager()
                if (pageStack.currentPage !== launcher)
                    pageStack.pop(launcher, PageStackAction.Immediate)
                if (currentSplitPage && currentSplitPage.objectName === "apkPickerPane") return
                if (settingsPage) {
                    settingsPage = null
                    pageStack.pop(launcher, PageStackAction.Immediate)
                }
                section = 0
                var pane = openManagerPane(apkPicker, {})
                if (!pane)
                    console.error("Cannot open APK picker in SplitView")
            }
            function saveLogFromCover() {
                if (logActions.canAct) {
                    logActions.saveLog()
                    return
                }
                coverActionBanner.previewBody = qsTr("No log available to save.")
                coverActionBanner.replacesId = 0
                coverActionBanner.publish()
            }
            function openCatalogFromCover() {
                if (probe.installConfirmationVisible || sharedMicrogAuth.authenticationUiActive) return
                probe.activateManager()
                if (pageStack.currentPage !== launcher)
                    pageStack.pop(launcher, PageStackAction.Immediate)
                openCatalog()
            }
            function openCatalog() {
                if (catalogPage) {
                    if (currentSplitPage !== catalogPage)
                        managerSplitView.pop(catalogPage, Aurora.SplitView.Immediate)
                    catalogPage.showSearch()
                    return
                }
                if (settingsPage) {
                    settingsPage = null
                    pageStack.pop(launcher, PageStackAction.Immediate)
                    section = 0
                }
                catalogPage = openManagerPane(nativeStorePage, {})
                if (!catalogPage)
                    console.error("Cannot open application catalog in SplitView")
            }
            function closeCatalogPage(operationType) {
                if (!catalogPage) return
                catalogPage.stopBrowsing()
                catalogPage = null
                managerSplitView.pop(libraryPane, operationType === undefined
                                     ? Aurora.SplitView.Animated : operationType)
            }
            function openRemoveFromLibrary(appName, appPackage) {
                if (currentSplitPage && currentSplitPage.objectName === "removeFromLibraryPane") return
                var pane = openManagerPane(removeFromLibrary, {
                    "appName": appName,
                    "appPackage": appPackage,
                    "returnPage": libraryPane
                })
                if (!pane)
                    console.error("Cannot open library removal confirmation in SplitView")
            }

            Aurora.SplitView {
                id: managerSplitView
                objectName: "managerSplitView"
                clip: true
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                readonly property bool multiPanel: (launcher.orientation & Orientation.LandscapeMask) !== 0
                function updateDisplayMode() {
                    setMinActiveItems(1, Aurora.SplitView.Immediate)
                    setMaxActiveItems(multiPanel ? 2 : 1, Aurora.SplitView.Immediate)
                }
                Component.onCompleted: {
                    updateDisplayMode()
                    push(libraryPane, {}, 8, Aurora.SplitView.Immediate)
                }
                onMultiPanelChanged: updateDisplayMode()
                onCountChanged: {
                    if (!launcher.catalogPage) return
                    for (var i = 0; i < count; ++i)
                        if (get(i) === launcher.catalogPage) return
                    launcher.catalogPage.stopBrowsing()
                }
                splitter: multiPanel ? managerSplitter : null
            }
            Component {
                id: managerSplitter
                Rectangle {
                    width: Theme._lineWidth
                    color: Theme.rgba(Theme.highlightColor, Theme.opacityLow)
                }
            }
            Item {
                id: libraryPane
                objectName: "libraryPane"
                onWidthChanged: {
                    if (nativeCardAnimation && nativeCardAnimation.running) launcher.cancelNativeArrival()
                }
                onHeightChanged: {
                    if (nativeCardAnimation && nativeCardAnimation.running) launcher.cancelNativeArrival()
                }
            }

            SideMouseNavigation {
                stack: pageStack
                rootPage: launcher
                section: launcher.section
                sectionCount: 2
                blocked: probe.installConfirmationVisible || alphabetOverlay.visible
                immediateAction: PageStackAction.Immediate
                onSectionRequested: {
                    launcher.section = section
                    scroll.contentY = 0
                }
            }

            Item {
                id: appBarMetrics
                parent: libraryPane
                visible: false
                Label {
                    id: libraryHeaderMeasure
                    text: qsTr("Library")
                    font.pixelSize: Theme.fontSizeLarge
                    font.weight: Font.Medium
                }
                Label { id: storeLabelMeasure; text: qsTr("Store"); font.pixelSize: Theme.fontSizeSmall; rightPadding: Theme.horizontalPageMargin / 2 }
                Label { id: updatesLabelMeasure; text: qsTr("Check updates"); font.pixelSize: Theme.fontSizeSmall; rightPadding: Theme.horizontalPageMargin / 2 }
                Label { id: apkLabelMeasure; text: launcher.localApkImport ? qsTr("Stop import") : qsTr("Add APK"); font.pixelSize: Theme.fontSizeSmall; rightPadding: Theme.horizontalPageMargin / 2 }
                Label { id: logLabelMeasure; text: qsTr("Log"); font.pixelSize: Theme.fontSizeSmall; rightPadding: Theme.horizontalPageMargin / 2 }
                Label { id: settingsLabelMeasure; text: qsTr("Settings"); font.pixelSize: Theme.fontSizeSmall; rightPadding: Theme.horizontalPageMargin / 2 }
            }

            Aurora.AppBar {
                id: managerAppBar
                objectName: "managerAppBar"
                parent: libraryPane
                anchors.top: parent.top
                width: parent.width
                monochrome: true
                headerText: qsTr("Library")
                minimumHeaderWidth: Math.min(libraryHeaderMeasure.contentWidth, Theme.iconSizeSmallPlus)
                readonly property real iconButtonWidth: Math.max(Theme.iconSizeMedium, Theme.dp(72))
                function labeledButtonWidth(label) {
                    return Math.max(Theme.iconSizeMedium, Theme.dp(72) + label.implicitWidth)
                }
                readonly property real titleAndMarginsWidth: libraryHeaderMeasure.contentWidth +
                                                               2 * Theme.horizontalPageMargin +
                                                               Theme.paddingMedium + 2 * Theme.paddingSmall +
                                                               _leftCutoutInset + _rightCutoutInset
                readonly property real navigationLabelsWidth: titleAndMarginsWidth + 3 * iconButtonWidth +
                                                               labeledButtonWidth(settingsLabelMeasure) +
                                                               (probe.detailedLogEnabled
                                                                ? labeledButtonWidth(logLabelMeasure) : 0)
                readonly property real allLabelsWidth: titleAndMarginsWidth +
                                                       labeledButtonWidth(storeLabelMeasure) +
                                                       labeledButtonWidth(updatesLabelMeasure) +
                                                       labeledButtonWidth(apkLabelMeasure) +
                                                       labeledButtonWidth(settingsLabelMeasure) +
                                                       (probe.detailedLogEnabled
                                                        ? labeledButtonWidth(logLabelMeasure) : 0)
                readonly property bool showLibraryActionLabels: width >= allLabelsWidth
                readonly property bool showNavigationLabels: width >= navigationLabelsWidth

                Aurora.AppBarButton {
                    id: storeButton
                    objectName: "openOfficialStore"
                    text: managerAppBar.showLibraryActionLabels ? qsTr("Store") : ""
                    context: managerAppBar.showLibraryActionLabels ? "" : qsTr("Store")
                    icon.source: Qt.resolvedUrl(window.systemDark ? "icons/cover-aurora-store-light.svg"
                                                                   : "icons/cover-aurora-store-dark.svg")
                    icon.transform: Translate { id: storeIconOffset }
                    onClicked: launcher.openCatalog()
                }
                Aurora.AppBarButton {
                    id: checkUpdatesButton
                    objectName: "checkPlayStoreUpdates"
                    text: managerAppBar.showLibraryActionLabels ? qsTr("Check updates") : ""
                    context: managerAppBar.showLibraryActionLabels ? "" : qsTr("Check updates")
                    icon.source: "image://theme/icon-m-sync"
                    onClicked: {
                        if (probe.playStoreUpdatesBusy)
                            probe.cancelPlayStoreUpdatesCheck()
                        else
                            probe.checkPlayStoreUpdates()
                    }
                    NumberAnimation {
                        objectName: "checkPlayStoreUpdatesAnimation"
                        target: checkUpdatesButton.icon
                        property: "rotation"
                        running: probe.playStoreUpdatesBusy
                        from: 0
                        to: 360
                        duration: 1200
                        loops: Animation.Infinite
                        onRunningChanged: if (!running) checkUpdatesButton.icon.rotation = 0
                    }
                }
                Aurora.AppBarButton {
                    id: apkButton
                    objectName: "installApk"
                    enabled: launcher.localApkImport ? !launcher.localImportCancelRequested
                                                     : !launcher.busy && launcher.importAnimationPhase === "idle"
                    Accessible.name: launcher.localApkImport ? qsTr("Stop import") : qsTr("Add APK")
                    Accessible.role: Accessible.Button
                    text: managerAppBar.showLibraryActionLabels ? Accessible.name : ""
                    context: managerAppBar.showLibraryActionLabels ? "" : Accessible.name
                    icon.source: "image://theme/icon-m-add"
                    icon.opacity: launcher.importAnimationPhase === "idle" ? 1 : 0
                    onClicked: launcher.openApkPicker()
                    Binding {
                        // Aurora AppBarButton dims its icon and label through this content row.
                        target: apkButton.icon.parent.parent
                        property: "opacity"
                        value: 1
                    }
                }

                Aurora.AppBarSpacer {}

                Aurora.AppBarButton {
                    id: journalButton
                    objectName: "openLogSection"
                    visible: probe.detailedLogEnabled
                    onVisibleChanged: if (!visible && logActionsMenu) logActionsMenu.close()
                    text: managerAppBar.showNavigationLabels ? qsTr("Log") : ""
                    context: managerAppBar.showNavigationLabels ? "" : qsTr("Log")
                    icon.source: "image://theme/icon-m-document"
                    onClicked: logActionsMenu.open(journalButton)

                    Aurora.PopupMenu {
                        id: logActionsMenu
                        objectName: "logActionsMenu"

                        Aurora.PopupMenuItem {
                            objectName: "holdDetailedLog"
                            text: probe.detailedLogPaused ? qsTr("Resume logs") : qsTr("Hold logs")
                            onClicked: probe.setDetailedLogPaused(!probe.detailedLogPaused)
                        }
                        Aurora.PopupMenuItem {
                            objectName: "reportToYandex"
                            text: qsTr("Send to developer")
                            onClicked: logActions.openYandexForm()
                        }
                        Aurora.PopupMenuItem {
                            objectName: "saveLog"
                            enabled: logActions.canAct
                            text: qsTr("Save to file")
                            onClicked: logActions.saveLog()
                        }
                    }
                }
                Aurora.AppBarButton {
                    objectName: "openSettingsSection"
                    text: managerAppBar.showNavigationLabels ? qsTr("Settings") : ""
                    context: managerAppBar.showNavigationLabels ? "" : qsTr("Settings")
                    icon.source: "image://theme/icon-m-setting"
                    onClicked: launcher.section = 1
                }
            }

            Rectangle {
                objectName: "checkPlayStoreUpdatesBadge"
                parent: checkUpdatesButton.icon.parent
                z: checkUpdatesButton.icon.z + 1
                width: checkUpdatesButton.icon.width * 0.23
                height: width
                radius: width / 2
                x: checkUpdatesButton.icon.x + checkUpdatesButton.icon.width - width
                y: checkUpdatesButton.icon.y
                color: probe.playStoreHasUpdates ? "#ff9f1c" : "#32c76c"
                visible: (probe.playStoreHasUpdates || probe.playStoreUpdatesAllCurrent) &&
                         !probe.playStoreUpdatesBusy
            }

            Item {
                id: importIconSlot
                objectName: "apkImportAnimation"
                parent: libraryPane
                z: managerAppBar.z + 1
                x: {
                    // mapToItem alone does not track the AppBar's layout changes.
                    var iconParent = apkButton.icon.parent
                    var iconRow = iconParent ? iconParent.parent : null
                    var layoutX = apkButton.x + apkButton.width + apkButton.icon.x +
                                  (apkButton.parent ? apkButton.parent.x : 0) +
                                  (iconParent ? iconParent.x : 0) + (iconRow ? iconRow.x : 0) +
                                  managerAppBar.width + libraryPane.width
                    return apkButton.icon.mapToItem(libraryPane, 0, 0).x
                }
                y: managerAppBar.y
                width: apkButton.icon.width
                height: managerAppBar.height
                clip: true
                visible: launcher.importAnimationPhase !== "idle"
                property real iconCenterY: {
                    var iconParent = apkButton.icon.parent
                    var iconRow = iconParent ? iconParent.parent : null
                    var layoutY = apkButton.y + apkButton.icon.y +
                                  (apkButton.parent ? apkButton.parent.y : 0) +
                                  (iconParent ? iconParent.y : 0) + (iconRow ? iconRow.y : 0) +
                                  managerAppBar.height
                    return apkButton.icon.mapToItem(libraryPane, 0, 0).y + apkButton.icon.height / 2 - y
                }
                property real progress: 0
                readonly property real shrinkPosition: Math.max(0, Math.min(1, (progress - 0.10) / 0.17))
                readonly property real shrink: shrinkPosition * shrinkPosition * (3 - 2 * shrinkPosition)
                readonly property real gridFade: Math.max(0, Math.min(1, (0.95 - progress) / 0.07))
                Icon {
                    objectName: "apkImportPlus"
                    x: -width * 13.5 / 64 * importIconSlot.shrink
                    y: importIconSlot.iconCenterY - height / 2 + width * 13.5 / 64 * importIconSlot.shrink
                    width: importIconSlot.width
                    height: width
                    scale: 1 - 0.5 * importIconSlot.shrink
                    opacity: importIconSlot.progress <= 0.27 ? 1 :
                             importIconSlot.progress < 0.30 ? (0.30 - importIconSlot.progress) / 0.03 :
                             importIconSlot.progress <= 0.92 ? 0 : (importIconSlot.progress - 0.92) / 0.08
                    source: "image://theme/icon-m-add"
                }
                Item {
                    id: importGrid
                    objectName: "apkImportGrid"
                    y: importIconSlot.iconCenterY - height / 2
                    width: importIconSlot.width
                    height: width
                    Repeater {
                        model: [
                            { x: 8, y: 36, w: 20, h: 19, start: 0.27, duration: 0.03 },
                            { x: 12, y: 8, w: 12, h: 12, start: 0.30, duration: 0.04 },
                            { x: 28, y: 8, w: 12, h: 12, start: 0.37, duration: 0.04 },
                            { x: 44, y: 8, w: 12, h: 12, start: 0.44, duration: 0.04 },
                            { x: 28, y: 24, w: 12, h: 12, start: 0.51, duration: 0.04 },
                            { x: 44, y: 24, w: 12, h: 12, start: 0.58, duration: 0.04 },
                            { x: 44, y: 40, w: 12, h: 12, start: 0.65, duration: 0.04 }
                        ]
                        Item {
                            x: importGrid.width * modelData.x / 64
                            y: importGrid.height * modelData.y / 64
                            width: importGrid.width * modelData.w / 64
                            height: importGrid.height * modelData.h / 64
                            clip: true
                            opacity: Math.max(0, Math.min(importIconSlot.gridFade,
                                (importIconSlot.progress - modelData.start) / modelData.duration))
                            Image {
                                x: -parent.x
                                y: -parent.y
                                width: importGrid.width
                                height: importGrid.height
                                fillMode: Image.PreserveAspectFit
                                source: "image://theme/icon-m-add-to-grid"
                            }
                        }
                    }
                }
                SequentialAnimation {
                    objectName: "apkImportTransformation"
                    running: launcher.importAnimationPhase === "loading"
                    loops: Animation.Infinite
                    NumberAnimation { target: importIconSlot; property: "progress"; from: 0; to: 0.70; duration: 3640 }
                    NumberAnimation { target: importIconSlot; property: "progress"; from: 0.70; to: 1; duration: 1560 }
                }
            }
            Item {
                id: nativeFlightViewport
                objectName: "nativeStoreArrivalViewport"
                parent: libraryPane
                z: managerAppBar.z + 1
                anchors.top: managerAppBar.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                clip: true
            }
            Item {
                id: nativeFlight
                objectName: "nativeStoreArrivalFlight"
                parent: nativeFlightViewport
                visible: false
                property real destinationX: 0
                property real destinationY: 0
                property real iconX: 0
                property real iconY: 0
                property real iconWidth: 0
                property url iconSource
                property real titleX: 0
                property real titleY: 0
                property real titleWidth: 0
                property string titleText
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.dp(4)
                    color: "transparent"
                    border.width: 0
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: parent.width * Math.max(0, Math.min(100, probe.playStoreProgress)) / 100
                        visible: probe.playStoreProgress >= 0
                        radius: parent.radius
                        color: Theme.rgba(palette.highlightBackgroundColor, Theme.highlightBackgroundOpacity)
                    }
                }
                Image {
                    x: nativeFlight.iconX
                    y: nativeFlight.iconY
                    width: nativeFlight.iconWidth
                    height: width
                    opacity: 0.45
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    source: nativeFlight.iconSource
                }
                Label {
                    x: nativeFlight.titleX
                    y: nativeFlight.titleY
                    width: nativeFlight.titleWidth
                    text: nativeFlight.titleText
                    textFormat: Text.PlainText
                    truncationMode: TruncationMode.Fade
                    color: palette.primaryColor
                }
            }
            SequentialAnimation {
                id: nativeCardAnimation
                NumberAnimation { target: storeButton.icon; property: "rotation"; to: 180; duration: 420; easing.type: Easing.InOutQuad }
                SequentialAnimation {
                    loops: 3
                    ParallelAnimation {
                        NumberAnimation { target: storeButton.icon; property: "rotation"; to: 166; duration: 70 }
                        NumberAnimation { target: storeIconOffset; property: "x"; to: -Theme.dp(3); duration: 70 }
                        NumberAnimation { target: storeIconOffset; property: "y"; to: Theme.dp(2); duration: 70 }
                    }
                    ParallelAnimation {
                        NumberAnimation { target: storeButton.icon; property: "rotation"; to: 194; duration: 70 }
                        NumberAnimation { target: storeIconOffset; property: "x"; to: Theme.dp(3); duration: 70 }
                        NumberAnimation { target: storeIconOffset; property: "y"; to: -Theme.dp(2); duration: 70 }
                    }
                }
                ParallelAnimation {
                    NumberAnimation { target: storeButton.icon; property: "rotation"; to: 180; duration: 100 }
                    NumberAnimation { target: storeIconOffset; property: "x"; to: 0; duration: 100 }
                    NumberAnimation { target: storeIconOffset; property: "y"; to: 0; duration: 100 }
                }
                ScriptAction { script: launcher.revealNativeCardFlight() }
                ParallelAnimation {
                    NumberAnimation { target: nativeFlight; property: "x"; to: nativeFlight.destinationX; duration: 900; easing.type: Easing.OutCubic }
                    NumberAnimation { target: nativeFlight; property: "y"; to: nativeFlight.destinationY; duration: 900; easing.type: Easing.InOutCubic }
                    SequentialAnimation {
                        PauseAnimation { duration: 400 }
                        NumberAnimation { target: storeButton.icon; property: "rotation"; to: 0; duration: 400; easing.type: Easing.InOutQuad }
                    }
                }
                ScriptAction { script: launcher.cancelNativeArrival() }
            }

            Connections {
                target: probe
                onExternalInstallNotice: {
                    launcher.section = 0
                    if (launcher.catalogPage) launcher.closeCatalogPage()
                    if (pageStack.currentPage !== launcher)
                        pageStack.pop(launcher, PageStackAction.Immediate)
                    coverActionBanner.previewBody = probe.result
                    coverActionBanner.replacesId = 0
                    coverActionBanner.publish()
                }
                onControllerCloseBlocked: {
                    launcher.section = 0
                    if (launcher.catalogPage) launcher.closeCatalogPage()
                    if (pageStack.currentPage !== launcher)
                        pageStack.pop(launcher, PageStackAction.Immediate)
                }
            }

            Component {
                id: settingsPageComponent
                Page {
                    id: managerSettingsPage
                    objectName: "settingsPage"
                    backgroundColor: window.pageBackground
                    allowedOrientations: window.auroraOrientations()
                    backNavigation: settingsSplitView.count <= 1
                    Component.onDestruction: {
                        if (launcher.settingsPage === managerSettingsPage) {
                            launcher.settingsPage = null
                            launcher.section = 0
                        }
                    }
                    Aurora.AppBar {
                        id: settingsAppBar
                        objectName: "settingsAppBar"
                        parent: settingsPane
                        anchors.top: parent.top
                        width: parent.width
                        monochrome: true
                        headerText: qsTr("Settings")
                        Aurora.AppBarSpacer {}
                    }
                    Aurora.SplitView {
                        id: settingsSplitView
                        objectName: "settingsSplitView"
                        clip: true
                        anchors.fill: parent
                        readonly property bool multiPanel:
                            (managerSettingsPage.orientation & Orientation.LandscapeMask) !== 0
                        function updateDisplayMode() {
                            setMinActiveItems(1, Aurora.SplitView.Immediate)
                            setMaxActiveItems(multiPanel ? 2 : 1, Aurora.SplitView.Immediate)
                        }
                        Component.onCompleted: {
                            updateDisplayMode()
                            push(settingsPane, {}, 8, Aurora.SplitView.Immediate)
                        }
                        onMultiPanelChanged: updateDisplayMode()
                        splitter: multiPanel ? managerSplitter : null
                    }
                    Item {
                        id: settingsPane
                        objectName: "settingsPane"
                    }
                    SilicaFlickable {
                        id: settingsScroll
                        objectName: "settingsScroll"
                        parent: settingsPane
                        anchors.top: settingsAppBar.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        clip: true
                        contentHeight: settingsLoader.height + Theme.paddingLarge
                        VerticalScrollDecorator {}
                        Loader {
                            id: settingsLoader
                            width: settingsScroll.width
                            height: item ? item.implicitHeight : 0
                            sourceComponent: settingsContentComponent
                            onLoaded: item.navigationView = settingsSplitView
                        }
                    }
                }
            }

            FocusScope {
                id: alphabetOverlay
                objectName: "libraryAlphabetOverlay"
                anchors.fill: parent
                property bool opened: false
                visible: opened || opacity > 0
                opacity: opened ? 1 : 0
                z: 100
                Behavior on opacity {
                    NumberAnimation { duration: 200; easing.type: Easing.InOutQuad }
                }
                Keys.onPressed: {
                    if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
                        launcher.closeAlphabet()
                        event.accepted = true
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    color: "black"
                    opacity: 0.6
                }
                MouseArea {
                    objectName: "dismissLibraryAlphabet"
                    anchors.fill: parent
                    onClicked: launcher.closeAlphabet()
                }
                Rectangle {
                    id: alphabetPanel
                    objectName: "libraryAlphabetPanel"
                    anchors.centerIn: parent
                    width: Math.max(0, Math.min(parent.width - 2 * Theme.paddingLarge, Theme.dp(560)))
                    height: Math.max(0, Math.min(parent.height - 2 * Theme.paddingLarge,
                                                 alphabetGrid.height + 2 * Theme.paddingMedium))
                    radius: Theme.paddingMedium
                    color: Qt.rgba(window.palette.overlayBackgroundColor.r,
                                   window.palette.overlayBackgroundColor.g,
                                   window.palette.overlayBackgroundColor.b, 1)
                    MouseArea { anchors.fill: parent }
                    SilicaFlickable {
                        id: alphabetScroll
                        objectName: "libraryAlphabetScroll"
                        anchors.fill: parent
                        clip: true
                        contentHeight: alphabetGrid.height + 2 * Theme.paddingMedium
                        VerticalScrollDecorator {}
                        Grid {
                            id: alphabetGrid
                            objectName: "libraryAlphabetGrid"
                            x: Theme.paddingMedium
                            y: Theme.paddingMedium
                            width: Math.max(0, parent.width - 2 * x)
                            height: implicitHeight
                            columns: Math.max(1, Math.floor(width / Theme.dp(72)))
                            Repeater {
                                objectName: "libraryAlphabetRepeater"
                                model: window.libraryAlphabet(launcher.appGroups)
                                delegate: BackgroundItem {
                                    id: alphabetLetter
                                    objectName: "libraryAlphabetLetter"
                                    readonly property string letter: modelData
                                    width: alphabetGrid.width / alphabetGrid.columns
                                    height: Theme.itemSizeMedium
                                    enabled: launcher.hasLibraryGroup(letter)
                                    Accessible.name: letter
                                    Accessible.role: Accessible.Button
                                    onClicked: {
                                        if (!alphabetOverlay.opened) return
                                        launcher.jumpToLibraryGroup(letter)
                                        launcher.closeAlphabet()
                                    }
                                    Label {
                                        objectName: "libraryAlphabetLetterText"
                                        anchors.centerIn: parent
                                        text: alphabetLetter.letter
                                        color: alphabetLetter.highlighted ? palette.highlightColor : palette.primaryColor
                                        opacity: alphabetLetter.enabled ? 1 : Theme.opacityLow
                                        font.pixelSize: Theme.fontSizeLarge
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Component {
                id: nativeStorePage
                PlayStorePage {
                    id: storePage
                    pageBackground: window.pageBackground
                    allowedOrientations: window.auroraOrientations()
                    onDownloadStarting: {
                        window.selectedNativeDownload = {
                            "package": app.packageName,
                            "displayLabel": String(app.title || "").trim(),
                            "icon": app.iconUrl || "",
                            "nativeDownload": true
                        }
                        launcher.prepareNativeArrival(app)
                    }
                    onDownloadAccepted: launcher.acceptNativeArrival()
                    onDownloadRejected: {
                        window.selectedNativeDownload = null
                        launcher.cancelNativeArrival()
                    }
                    onCloseRequested: {
                        launcher.closeCatalogPage()
                        launcher.nativeCatalogClosed()
                    }
                    Component.onDestruction: {
                        if (launcher.catalogPage === storePage) {
                            storePage.stopBrowsing()
                            launcher.catalogPage = null
                        }
                    }
                }
            }

            Component {
                id: apkPicker
                PageStack {
                    id: pickerStack
                    objectName: "apkPickerPane"
                    clip: true
                    // Directory pages resolve their stack through this pane's context.
                    readonly property var pageStack: pickerStack
                    Component.onCompleted: push(filePickerComponent, {}, PageStackAction.Immediate)
                    Component {
                        id: filePickerComponent
                        FilePickerPage {
                            objectName: "managerApkPicker"
                            readonly property var pageStack: pickerStack
                            backgroundColor: window.pageBackground
                            allowedOrientations: window.auroraOrientations()
                            property bool selected: false
                            popOnSelection: false
                            title: qsTr("Select APK or bundle")
                            nameFilters: [ "*.apk", "*.APK", "*.apks", "*.APKS", "*.xapk", "*.XAPK" ]
                            onSelectedContentPropertiesChanged: {
                                if (!selected && selectedContentProperties && selectedContentProperties.filePath) {
                                    selected = true
                                    var path = selectedContentProperties.filePath
                                    managerSplitView.pop(libraryPane)
                                    launcher.localApkImport = true
                                    launcher.importAnimationPhase = "loading"
                                    probe.installApk(path)
                                    if (!probe.libraryImportActive && !launcher.arrivingPackage)
                                        launcher.resetLocalImport()
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: removeFromLibrary
                PageStack {
                    id: removalPane
                    objectName: "removeFromLibraryPane"
                    clip: true
                    property string appName
                    property string appPackage
                    property var returnPage
                    forwardNavigation: !!currentPage && currentPage.forwardNavigation
                    Component.onCompleted: push(removalDialog, {}, PageStackAction.Immediate)
                    Component {
                        id: removalDialog
                        Dialog {
                            id: removalConfirmation
                            objectName: "removeFromLibraryDialog"
                            readonly property var pageStack: removalPane
                            backgroundColor: window.pageBackground
                            allowedOrientations: window.auroraOrientations()
                            forwardNavigation: false
                            canAccept: !(probe.standaloneRpmBusy && probe.standaloneRpmPackage === removalPane.appPackage) &&
                                       !(probe.playStoreBusy && probe.playStoreDownloadPackage === removalPane.appPackage) &&
                                       (!probe.previewRunning || !probe.isAppRunning(removalPane.appPackage))
                            property bool submitting: false
                            SplitActionBar {
                                id: removalBar
                                objectName: "removeFromLibraryBar"
                                anchors.top: parent.top
                                width: parent.width
                                portrait: removalConfirmation.isPortrait
                                cancelObjectName: "cancelRemoveFromLibrary"
                                actionObjectName: "removeFromLibraryButton"
                                actionText: qsTr("Remove")
                                actionEnabled: removalConfirmation.canAccept && !removalConfirmation.submitting
                                cancelEnabled: !removalConfirmation.submitting
                                onCanceled: managerSplitView.pop(removalPane.returnPage)
                                onTriggered: {
                                    removalConfirmation.submitting = true
                                    probe.removeApp(removalPane.appPackage)
                                    managerSplitView.pop(removalPane.returnPage)
                                }
                            }
                            SilicaFlickable {
                                anchors.top: removalBar.bottom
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
                                        objectName: "removeFromLibraryTitle"
                                        x: Theme.horizontalPageMargin
                                        width: parent.width - 2 * x
                                        text: qsTr("Remove from library?")
                                        color: palette.primaryColor
                                        font.pixelSize: Theme.fontSizeLarge
                                        font.weight: Font.Medium
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        objectName: "removeFromLibraryWarning"
                                        x: Theme.horizontalPageMargin
                                        width: parent.width - 2 * x
                                        text: qsTr("Remove the saved APK, cached RPMs and manager data for %1? This cannot be undone.").arg(removalPane.appName)
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }
                                }
                            }
                        }
                    }
                }
            }

            ContextMenu {
                id: appActionsMenu
                objectName: "libraryAppActionsMenu"
                onClosed: launcher.contextMenuApp = null
                MenuItem {
                    objectName: "libraryAppInfo"
                    text: qsTr("App info")
                    visible: !!launcher.contextMenuApp && !launcher.contextMenuApp.isDownloadCard &&
                             !launcher.contextMenuApp.updating
                    enabled: !!launcher.contextMenuApp
                    onClicked: if (launcher.contextMenuApp) launcher.contextMenuApp.openDetails()
                }
                MenuItem {
                    objectName: "libraryDownloadCancel"
                    text: qsTr("Cancel download")
                    visible: !!launcher.contextMenuApp && launcher.contextMenuApp.isDownloadCard
                    enabled: visible && probe.playStoreCanCancelDownload
                    onClicked: if (enabled) probe.cancelPlayStoreDownload()
                }
                MenuItem {
                    objectName: "libraryAppCancelUpdate"
                    text: qsTr("Cancel update")
                    visible: !!launcher.contextMenuApp && !launcher.contextMenuApp.isDownloadCard &&
                             launcher.contextMenuApp.updating
                    enabled: visible && probe.playStoreCanCancelDownload
                    onClicked: probe.cancelPlayStoreDownload()
                }
                MenuItem {
                    objectName: "libraryAppDelete"
                    text: qsTr("Delete")
                    visible: !!launcher.contextMenuApp && !launcher.contextMenuApp.isDownloadCard &&
                             launcher.contextMenuApp.standaloneState === 1
                    enabled: !!launcher.contextMenuApp && launcher.contextMenuApp.standaloneState === 1 &&
                             !launcher.contextMenuApp.buildingRpm &&
                             !launcher.contextMenuApp.downloading && !launcher.contextMenuApp.updating &&
                             (!probe.previewRunning || !probe.isAppRunning(launcher.contextMenuApp.appPackage))
                    onClicked: if (launcher.contextMenuApp) launcher.contextMenuApp.removeFromLibrary()
                }
            }

            Component {
                id: libraryApp
                Item {
                    id: appItem
                    objectName: modelData.nativeDownload ? "libraryDownloadItem" : "installedAppItem"
                    readonly property bool isDownloadCard: !!modelData.nativeDownload
                    readonly property string appPackage: modelData.package
                    readonly property var iconItem: appIcon
                    readonly property var titleItem: appTitle
                    property real motionX: 0
                    property real motionY: 0
                    property real appearance: 1
                    opacity: launcher.nativeArrivalPackage === appPackage ? 0 : appearance
                    transform: Translate { x: appItem.motionX; y: appItem.motionY }
                    function prepareMotion(position) {
                        if (!position) return
                        var current = mapToItem(libraryPane, 0, 0)
                        motionX = position.x - current.x
                        motionY = position.y - current.y
                    }
                    function animateMotion() { appMotion.start() }
                    function prepareAppearance() { appearance = 0 }
                    function animateAppearance() { appAppearance.start() }
                    function resetMotion() {
                        appMotion.stop()
                        motionX = 0
                        motionY = 0
                    }
                    ParallelAnimation {
                        id: appMotion
                        NumberAnimation { target: appItem; property: "motionX"; to: 0; duration: 900; easing.type: Easing.OutCubic }
                        NumberAnimation { target: appItem; property: "motionY"; to: 0; duration: 900; easing.type: Easing.OutCubic }
                    }
                    NumberAnimation {
                        id: appAppearance
                        target: appItem
                        property: "appearance"
                        to: 1
                        duration: 450
                        easing.type: Easing.OutCubic
                    }
                    readonly property bool downloading: probe.playStoreDownloadPackage === modelData.package &&
                                                        probe.playStoreUpdatingPackage !== modelData.package
                    width: libraryGrid.cellWidth
                    readonly property real cardHeight: cardContent.implicitHeight + 2 * Theme.paddingSmall
                    height: cardHeight + (launcher.contextMenuApp === appItem ? appActionsMenu.height : 0)
                    z: launcher.contextMenuApp === appItem ? 1 : 0
                    property int standaloneState: 0
                    property int rpmFileState: 0
                    readonly property bool updateAvailable: standaloneState === 2 &&
                                                            probe.playStoreUpdates[modelData.package] !== undefined
                    readonly property bool updating: probe.playStoreUpdatingPackage === modelData.package
                    readonly property bool buildingRpm: (probe.standaloneRpmBuilding &&
                                                         probe.standaloneRpmPackage === modelData.package) ||
                                                        (appItem.standaloneState !== 2 &&
                                                         probe.automaticRpmPending(modelData.package) &&
                                                         appItem.rpmFileState !== 2)
                    readonly property bool checkingRpm: !buildingRpm && probe.standaloneRpmBusy &&
                                                        probe.standaloneRpmChecking(modelData.package)
                    function refreshStandaloneState() {
                        if (modelData.nativeDownload) return
                        standaloneState = probe.standaloneInstallState(modelData.package)
                        rpmFileState = probe.standaloneRpmFileState(modelData.package)
                    }
                    function openContextMenu() {
                        if (launcher.contextMenuApp && launcher.contextMenuApp !== appItem)
                            appActionsMenu.close()
                        launcher.contextMenuApp = appItem
                        appActionsMenu.open(appItem)
                    }
                    function openDetails() {
                        var details = launcher.openManagerPane(appPage, {
                            "appPackage": modelData.package,
                            "appInfo": modelData
                        })
                        if (!details)
                            console.error("Cannot open installed app details in SplitView")
                    }
                    function removeFromLibrary() {
                        launcher.openRemoveFromLibrary(modelData.displayLabel || qsTr("App"), modelData.package)
                    }
                    Component.onCompleted: refreshStandaloneState()
                    Component.onDestruction: if (launcher.contextMenuApp === appItem) appActionsMenu.close()
                    Rectangle {
                        objectName: "libraryAppBackground"
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: appItem.cardHeight
                        radius: Theme.dp(4)
                        color: cardTouch.pressed
                               ? Theme.rgba(palette.highlightBackgroundColor, Theme.highlightBackgroundOpacity)
                               : "transparent"
                        border.width: 0
                        Rectangle {
                            objectName: "libraryAppUpdateFill"
                            readonly property real progress: Math.max(0, Math.min(100, probe.playStoreProgress)) / 100
                            visible: (appItem.updating || appItem.downloading) && probe.playStoreProgress >= 0
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: parent.width * progress
                            radius: parent.radius
                            color: Theme.rgba(palette.highlightBackgroundColor, Theme.highlightBackgroundOpacity)
                        }
                    }
                    Timer {
                        interval: 2000
                        repeat: true
                        running: launcher.section === 0 && Qt.application.state === Qt.ApplicationActive
                        onTriggered: appItem.refreshStandaloneState()
                    }
                    Connections {
                        target: probe
                        onInstalledAppsChanged: appItem.refreshStandaloneState()
                        onStandaloneRpmChanged: appItem.refreshStandaloneState()
                    }
                    Column {
                        id: cardContent
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: Theme.paddingSmall
                        spacing: Theme.paddingSmall
                        Item {
                            width: parent.width
                            height: Math.max(appIcon.height, cardActions.implicitHeight)
                            Button {
                                id: primaryAction
                                objectName: "libraryAppPrimaryAction"
                                anchors.left: parent.left
                                anchors.right: cardActions.left
                                anchors.rightMargin: Theme.paddingSmall
                                height: parent.height
                                backgroundColor: "transparent"
                                property url actionIconSource: cardActions.primaryActionIcon
                                text: ""
                                Accessible.name: cardActions.primaryActionName + ": " +
                                                 window.libraryAppName(modelData)
                                enabled: !appItem.downloading && !probe.standaloneRpmBusy && !probe.standaloneLaunchBusy &&
                                         (appItem.standaloneState === 2 || appItem.standaloneState === 1)
                                function activate() {
                                    if (!enabled) return
                                    if (appItem.standaloneState === 2)
                                        probe.runInstalled(modelData.package)
                                    else if (appItem.standaloneState === 1)
                                        probe.installStandaloneRpm(modelData.package)
                                }
                                onClicked: activate()
                                Image {
                                    id: appIcon
                                    objectName: "libraryAppIcon"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Theme.iconSizeMedium
                                    height: width
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    opacity: appItem.downloading ? 0.45 : 1
                                    readonly property string requestedIcon:
                                        (appItem.downloading && window.pendingNativeDownload &&
                                         window.pendingNativeDownload.package === modelData.package &&
                                         window.pendingNativeDownload.icon) || modelData.icon || ""
                                    property bool iconFailed: false
                                    onRequestedIconChanged: iconFailed = false
                                    source: !iconFailed && requestedIcon ? requestedIcon : "image://theme/icon-m-file-apk"
                                    onStatusChanged: {
                                        if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                            iconFailed = true
                                    }
                                    Image {
                                        id: styledAppIcon
                                        objectName: "libraryAppStyledIcon"
                                        anchors.fill: parent
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        sourceSize.width: Math.ceil(width)
                                        sourceSize.height: Math.ceil(height)
                                        readonly property string originalIcon: modelData.icon || ""
                                        source: probe.nativeUiEnabled && /^data:image\/(png|webp);base64,/.test(originalIcon)
                                                ? "image://library-aurora/" + originalIcon.substring(originalIcon.indexOf(",") + 1)
                                                  .replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "")
                                                : ""
                                        visible: !appItem.downloading && probe.nativeUiEnabled && status === Image.Ready
                                    }
                                }
                                Label {
                                    id: appTitle
                                    objectName: "libraryAppTitle"
                                    anchors.left: appIcon.right
                                    anchors.leftMargin: Theme.paddingMedium
                                    anchors.right: rpmBuildIcon.visible ? rpmBuildIcon.left :
                                                   rpmCheckingIcon.visible ? rpmCheckingIcon.left :
                                                   primaryActionIcon.visible ? primaryActionIcon.left : primaryAction.right
                                    anchors.rightMargin: Theme.paddingSmall
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: window.libraryAppName(modelData)
                                    textFormat: Text.PlainText
                                    truncationMode: TruncationMode.Fade
                                    color: palette.primaryColor
                                }
                                Image {
                                    id: primaryActionIcon
                                    objectName: "libraryAppPrimaryActionIcon"
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Theme.itemSizeExtraSmall
                                    height: width
                                    visible: !appItem.downloading && !appItem.buildingRpm && !appItem.checkingRpm &&
                                             appItem.standaloneState !== 2
                                    fillMode: Image.PreserveAspectFit
                                    source: appItem.rpmFileState === 1
                                            ? Qt.resolvedUrl(palette.colorScheme === Theme.LightOnDark
                                                             ? "icons/rpm-build-light.svg" : "icons/rpm-build-dark.svg")
                                            : primaryAction.actionIconSource
                                }
                                Item {
                                    id: rpmCheckingIcon
                                    objectName: "libraryAppRpmCheckingIcon"
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Theme.itemSizeExtraSmall
                                    height: width
                                    visible: appItem.checkingRpm && !appItem.downloading && !modelData.nativeDownload
                                    property real progress: 0
                                    Repeater {
                                        model: [
                                            { x: 8, y: 36, w: 20, h: 19, step: 0 },
                                            { x: 12, y: 8, w: 12, h: 12, step: 1 },
                                            { x: 28, y: 8, w: 12, h: 12, step: 2 },
                                            { x: 44, y: 8, w: 12, h: 12, step: 3 },
                                            { x: 28, y: 24, w: 12, h: 12, step: 4 },
                                            { x: 44, y: 24, w: 12, h: 12, step: 5 },
                                            { x: 44, y: 40, w: 12, h: 12, step: 6 }
                                        ]
                                        Item {
                                            x: rpmCheckingIcon.width * modelData.x / 64
                                            y: rpmCheckingIcon.height * modelData.y / 64
                                            width: rpmCheckingIcon.width * modelData.w / 64
                                            height: rpmCheckingIcon.height * modelData.h / 64
                                            clip: true
                                            opacity: modelData.step < 2 ? 1 :
                                                Math.max(0, Math.min(1,
                                                    (rpmCheckingIcon.progress - 0.12 - (modelData.step - 2) * 0.13) / 0.04,
                                                    (0.97 - rpmCheckingIcon.progress) / 0.09))
                                            Image {
                                                x: -parent.x
                                                y: -parent.y
                                                width: rpmCheckingIcon.width
                                                height: rpmCheckingIcon.height
                                                fillMode: Image.PreserveAspectFit
                                                source: "image://theme/icon-m-add-to-grid"
                                            }
                                        }
                                    }
                                    SequentialAnimation on progress {
                                        objectName: "libraryAppRpmCheckingAnimation"
                                        running: rpmCheckingIcon.visible
                                        loops: Animation.Infinite
                                        NumberAnimation { from: 0; to: 1; duration: 4000 }
                                    }
                                }
                                Item {
                                    id: rpmBuildIcon
                                    objectName: "libraryAppRpmBuildIcon"
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Theme.itemSizeExtraSmall
                                    height: width
                                    visible: appItem.buildingRpm && !appItem.downloading && !modelData.nativeDownload
                                    Canvas {
                                        anchors.fill: parent
                                        property color strokeColor: palette.primaryColor
                                        onStrokeColorChanged: requestPaint()
                                        onPaint: {
                                            var ctx = getContext("2d")
                                            ctx.clearRect(0, 0, width, height)
                                            ctx.save()
                                            ctx.scale(width / 48, height / 48)
                                            ctx.strokeStyle = strokeColor
                                            ctx.lineWidth = 2.5
                                            ctx.lineCap = "round"
                                            ctx.lineJoin = "round"
                                            ctx.beginPath()
                                            ctx.moveTo(4, 17)
                                            ctx.lineTo(15, 10)
                                            ctx.lineTo(26, 17)
                                            ctx.lineTo(15, 24)
                                            ctx.closePath()
                                            ctx.moveTo(4, 17)
                                            ctx.lineTo(4, 33)
                                            ctx.lineTo(15, 40)
                                            ctx.lineTo(26, 33)
                                            ctx.lineTo(26, 17)
                                            ctx.moveTo(15, 24)
                                            ctx.lineTo(15, 40)
                                            ctx.stroke()
                                            ctx.restore()
                                        }
                                    }
                                    Item {
                                        id: rpmHammer
                                        objectName: "libraryAppRpmHammer"
                                        anchors.fill: parent
                                        property real swing: 0
                                        transform: Rotation {
                                            origin.x: rpmHammer.width * 26.1 / 48
                                            origin.y: rpmHammer.height * 24.9 / 48
                                            angle: rpmHammer.swing
                                        }
                                        Canvas {
                                            anchors.fill: parent
                                            property color strokeColor: palette.primaryColor
                                            onStrokeColorChanged: requestPaint()
                                            onPaint: {
                                                var ctx = getContext("2d")
                                                ctx.clearRect(0, 0, width, height)
                                                ctx.save()
                                                ctx.scale(width / 48, height / 48)
                                                ctx.strokeStyle = strokeColor
                                                ctx.lineWidth = 2.5
                                                ctx.lineCap = "round"
                                                ctx.lineJoin = "round"
                                                ctx.translate(36, 15)
                                                ctx.rotate(Math.PI / 4)
                                                ctx.translate(-36, -15)
                                                ctx.beginPath()
                                                ctx.rect(29, 8, 15, 6)
                                                ctx.moveTo(34, 14)
                                                ctx.lineTo(34, 25)
                                                ctx.lineTo(36, 29)
                                                ctx.lineTo(38, 25)
                                                ctx.lineTo(38, 14)
                                                ctx.stroke()
                                                ctx.restore()
                                            }
                                        }
                                        SequentialAnimation on swing {
                                            objectName: "libraryAppRpmHammerAnimation"
                                            running: rpmBuildIcon.visible
                                            loops: Animation.Infinite
                                            NumberAnimation { from: 0; to: -45; duration: 220; easing.type: Easing.InCubic }
                                            PauseAnimation { duration: 100 }
                                            NumberAnimation { from: -45; to: 0; duration: 350; easing.type: Easing.OutQuad }
                                            PauseAnimation { duration: 430 }
                                        }
                                    }
                                }
                            }
                            Flow {
                                id: cardActions
                                visible: modelData.nativeDownload ||
                                         (!appItem.downloading && (appItem.updateAvailable || appItem.updating))
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                width: modelData.nativeDownload ? Theme.itemSizeExtraSmall :
                                       visible ? Theme.itemSizeExtraSmall : 0
                                property string primaryActionName: appItem.buildingRpm ? qsTr("Building RPM...") :
                                                                   appItem.standaloneState === 2 ? qsTr("Launch") :
                                                                   appItem.standaloneState !== 1 ? qsTr("Status unavailable") :
                                                                   qsTr("Install")
                                property url primaryActionIcon: appItem.standaloneState === 2 ? "image://theme/icon-m-play" :
                                                                appItem.standaloneState !== 1 ? "image://theme/icon-m-warning" :
                                                                "image://theme/icon-m-add-to-grid"
                                DownloadIndicator {
                                    visible: !!modelData.nativeDownload
                                    paused: probe.playStoreDownloadPaused
                                }
                                Button {
                                    id: updateButton
                                    objectName: "libraryAppUpdate"
                                    visible: !modelData.nativeDownload && appItem.updateAvailable && !appItem.updating
                                    width: Theme.itemSizeExtraSmall
                                    preferredWidth: Theme.itemSizeExtraSmall
                                    backgroundColor: "transparent"
                                    text: ""
                                    icon.source: "image://theme/icon-m-sync"
                                    Accessible.name: qsTr("Update")
                                    enabled: !probe.playStoreBusy && !probe.standaloneRpmBusy &&
                                             !probe.standaloneLaunchBusy
                                    function activate() {
                                        if (enabled) probe.downloadPlayStoreUpdate(modelData.package)
                                    }
                                    onClicked: activate()
                                }
                                Item {
                                    objectName: "libraryAppUpdating"
                                    visible: !modelData.nativeDownload && appItem.updating
                                    width: Theme.itemSizeExtraSmall
                                    height: width
                                    Accessible.name: qsTr("Downloading update...")
                                    Image {
                                        objectName: "libraryAppUpdateAnimationIcon"
                                        anchors.fill: parent
                                        source: "image://theme/icon-m-sync"
                                        fillMode: Image.PreserveAspectFit
                                        NumberAnimation on rotation {
                                            objectName: "libraryAppUpdateAnimation"
                                            running: appItem.updating && !probe.playStoreUpdatePaused
                                            from: 0
                                            to: 360
                                            duration: 1200
                                            loops: Animation.Infinite
                                        }
                                    }
                                }
                            }
                        }
                    }
                    MouseArea {
                        id: cardTouch
                        objectName: "libraryAppTouchArea"
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: appItem.cardHeight
                        enabled: !modelData.nativeDownload || probe.playStoreCanPauseDownload ||
                                 probe.playStoreCanCancelDownload
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.nativeDownload
                                         ? (probe.playStoreDownloadPaused ? qsTr("Resume download") : qsTr("Pause download"))
                                         : primaryAction.Accessible.name
                        property bool held: false
                        onPressed: {
                            held = mouse.button === Qt.RightButton
                            if (held) appItem.openContextMenu()
                        }
                        onPressAndHold: {
                            if (held) return
                            held = true
                            appItem.openContextMenu()
                        }
                        onClicked: {
                            if (held) return
                            if (modelData.nativeDownload) {
                                if (probe.playStoreCanPauseDownload) probe.togglePlayStoreDownloadPause()
                                return
                            }
                            if (appItem.updating) {
                                if (probe.playStoreCanPauseUpdate) probe.togglePlayStoreUpdatePause()
                                return
                            }
                            var point = cardActions.mapFromItem(cardTouch, mouse.x, mouse.y)
                            if (cardActions.visible && point.x >= 0 && point.x < cardActions.width &&
                                    point.y >= 0 && point.y < cardActions.height) {
                                if (updateButton.visible) updateButton.activate()
                            } else {
                                primaryAction.activate()
                            }
                        }
                    }
                }
            }

            Component {
                id: appPage
                Item {
                    id: detailsPage
                    objectName: "appDetailsPage"
                    property string appPackage
                    property var appInfo: ({})
                    readonly property bool activeInSplitView: window.currentManagerPage() === detailsPage
                    property int standaloneState: 0
                    function refreshStandaloneState() {
                        standaloneState = probe.standaloneInstallState(appPackage)
                    }
                    Component.onCompleted: refreshStandaloneState()
                    onActiveInSplitViewChanged: if (activeInSplitView) refreshStandaloneState()
                    Timer {
                        interval: 2000
                        repeat: true
                        running: detailsPage.activeInSplitView && Qt.application.state === Qt.ApplicationActive
                        onTriggered: detailsPage.refreshStandaloneState()
                    }

                    SilicaFlickable {
                        objectName: "appDetailsScroll"
                        anchors.fill: parent
                        contentHeight: appContent.height + Theme.paddingLarge
                        VerticalScrollDecorator {}
                        Column {
                            id: appContent
                            width: parent.width
                            spacing: Theme.paddingMedium

                            PageHeader {
                                objectName: "appDetailsHeader"
                                title: qsTr("About")
                            }
                            ProgressBar {
                                objectName: "detailRpmProgress"
                                width: parent.width
                                visible: probe.standaloneRpmBusy && probe.standaloneRpmPackage === detailsPage.appPackage
                                indeterminate: true
                            }
                            Label {
                                objectName: "detailRpmStatus"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                visible: probe.standaloneRpmPackage === detailsPage.appPackage && probe.standaloneRpmStatus.length > 0
                                text: probe.standaloneRpmStatus
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                            }
                            DetailItem {
                                objectName: "standaloneInstallStatus"
                                label: qsTr("Status")
                                value: detailsPage.standaloneState === 2 ? qsTr("Installed") :
                                       detailsPage.standaloneState === 1 ? qsTr("Not installed") :
                                                                          qsTr("Status unavailable")
                            }
                            DetailItem {
                                objectName: "appDetailsPackageId"
                                label: qsTr("Package ID")
                                value: detailsPage.appPackage
                            }
                            DetailItem {
                                label: qsTr("Version")
                                visible: !!appInfo.versionName
                                value: appInfo.versionName || ""
                            }
                            DetailItem {
                                label: qsTr("Version code")
                                visible: appInfo.versionCode > 0
                                value: String(appInfo.versionCode || "")
                            }
                            DetailItem {
                                label: qsTr("Minimum Android SDK")
                                visible: appInfo.minSdk > 0
                                value: String(appInfo.minSdk || "")
                            }
                            DetailItem {
                                label: qsTr("Target Android SDK")
                                visible: appInfo.targetSdk > 0
                                value: String(appInfo.targetSdk || "")
                            }
                            Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                visible: probe.appResult.length > 0
                                text: probe.appResult
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                            }
                        }
                    }
                }
            }

            SilicaFlickable {
                id: scroll
                objectName: "mainScroll"
                parent: libraryPane
                anchors.top: managerAppBar.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                clip: true
                onContentYChanged: {
                    if (nativeCardAnimation.running) launcher.cancelNativeArrival()
                }
                contentHeight: content.height + Theme.paddingLarge
                VerticalScrollDecorator {}

                Column {
                    id: content
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Column {
                        id: libraryBody
                        width: parent.width
                        spacing: Theme.paddingMedium
                        Item { width: parent.width; height: Theme.paddingMedium }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: launcher.apps.length === 0 && window.storeDownloadCards.length === 0 &&
                                     !probe.playStoreDownloadPackage &&
                                     !probe.libraryImportActive
                            wrapMode: Text.Wrap
                            color: palette.secondaryColor
                            text: qsTr("No Apps Yet")
                        }
                        Label {
                            id: importWidthLabel
                            visible: false
                            text: qsTr("Adding application to library...")
                        }
                        Column {
                            id: libraryGrid
                            objectName: "libraryGrid"
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            spacing: 2 * Theme.paddingLarge
                            // Every card has this fixed width regardless of the panel width.
                            property real minimumCardWidth: (Theme.iconSizeMedium + Theme.paddingMedium +
                                                             importWidthLabel.implicitWidth +
                                                             3 * Theme.itemSizeExtraSmall +
                                                             5 * Theme.paddingSmall) / (1.75 * 1.25)
                            readonly property int columns: Math.max(1, Math.floor(
                                (width + spacing) / (minimumCardWidth + spacing)))
                            readonly property real cellWidth: minimumCardWidth
                            Repeater {
                                id: libraryGroups
                                objectName: "libraryGroupsRepeater"
                                model: launcher.appGroups
                                delegate: Column {
                                    id: groupSection
                                    objectName: "libraryGroup"
                                    readonly property var groupData: modelData
                                    readonly property string letter: groupData.letter
                                    width: libraryGrid.width
                                    spacing: Theme.paddingMedium
                                    function capturePositions(positions) {
                                        positions["heading:" + letter] = groupHeading.mapToItem(libraryPane, 0, 0)
                                        positions["headingAppearance:" + letter] = groupHeading.appearance
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card) {
                                                positions["app:" + card.appPackage] = card.mapToItem(libraryPane, 0, 0)
                                                positions["appAppearance:" + card.appPackage] = card.appearance
                                            }
                                        }
                                    }
                                    function restorePositions(positions) {
                                        groupHeading.prepareMotion(positions["heading:" + letter])
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card) card.prepareMotion(positions["app:" + card.appPackage])
                                        }
                                    }
                                    function prepareNewItems(positions) {
                                        if (!positions["heading:" + letter]) groupHeading.prepareAppearance()
                                        else if (positions["headingAppearance:" + letter] < 1)
                                            groupHeading.appearance = positions["headingAppearance:" + letter]
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (!card) continue
                                            if (!positions["app:" + card.appPackage]) card.prepareAppearance()
                                            else if (positions["appAppearance:" + card.appPackage] < 1)
                                                card.appearance = positions["appAppearance:" + card.appPackage]
                                        }
                                    }
                                    function animateNewItems() {
                                        if (groupHeading.appearance < 1) groupHeading.animateAppearance()
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card && card.appearance < 1) card.animateAppearance()
                                        }
                                    }
                                    function animatePositions() {
                                        groupHeading.animateMotion()
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card) card.animateMotion()
                                        }
                                    }
                                    function resetPositions() {
                                        groupHeading.resetMotion()
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card) card.resetMotion()
                                        }
                                    }
                                    function findCard(packageName) {
                                        for (var i = 0; i < groupItems.count; ++i) {
                                            var card = groupItems.itemAt(i)
                                            if (card && card.appPackage === packageName) return card
                                        }
                                        return null
                                    }
                                    BackgroundItem {
                                        id: groupHeading
                                        objectName: "libraryGroupHeading"
                                        width: parent.width
                                        height: Theme.itemSizeSmall
                                        property real motionX: 0
                                        property real motionY: 0
                                        property real appearance: 1
                                        opacity: appearance
                                        transform: Translate { x: groupHeading.motionX; y: groupHeading.motionY }
                                        function prepareMotion(position) {
                                            if (!position) return
                                            var current = mapToItem(libraryPane, 0, 0)
                                            motionX = position.x - current.x
                                            motionY = position.y - current.y
                                        }
                                        function animateMotion() { headingMotion.start() }
                                        function prepareAppearance() { appearance = 0 }
                                        function animateAppearance() { headingAppearance.start() }
                                        function resetMotion() {
                                            headingMotion.stop()
                                            motionX = 0
                                            motionY = 0
                                        }
                                        ParallelAnimation {
                                            id: headingMotion
                                            NumberAnimation { target: groupHeading; property: "motionX"; to: 0; duration: 900; easing.type: Easing.OutCubic }
                                            NumberAnimation { target: groupHeading; property: "motionY"; to: 0; duration: 900; easing.type: Easing.OutCubic }
                                        }
                                        NumberAnimation {
                                            id: headingAppearance
                                            target: groupHeading
                                            property: "appearance"
                                            to: 1
                                            duration: 450
                                            easing.type: Easing.OutCubic
                                        }
                                        Accessible.name: groupSection.letter
                                        Accessible.role: Accessible.Button
                                        onClicked: launcher.openAlphabet()
                                        Label {
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: groupSection.letter
                                            color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                                            font.pixelSize: Theme.fontSizeLarge
                                        }
                                    }
                                    Grid {
                                        id: groupGrid
                                        objectName: "libraryGroupGrid"
                                        width: parent.width
                                        columns: libraryGrid.columns
                                        spacing: libraryGrid.spacing
                                        Repeater {
                                            id: groupItems
                                            objectName: "installedAppsRepeater"
                                            model: groupSection.groupData.apps
                                            delegate: libraryApp
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ErrorNotice {
                        objectName: "detailedLogError"
                        text: probe.detailedLogError
                    }
                    ErrorNotice {
                        objectName: "logStorageError"
                        text: probe.logStorageError.length > 0
                              ? qsTr("Automatic log storage failed: %1").arg(probe.logStorageError) : ""
                    }
                    LogActions {
                        id: logActions
                        width: parent.width
                        visible: logActions.message.length > 0
                        logAvailable: probe.detailedLogEnabled && probe.coreLogAvailable
                        logText: probe.coreLog
                        onLogAvailableChanged: if (!logAvailable) { message = ""; lastError = "" }
                        onOpenYandexFormRequested: window.openYandexFormPage()
                        onLogSaved: {
                            coverActionBanner.previewBody = result
                            coverActionBanner.replacesId = 0
                            coverActionBanner.publish()
                        }
                    }
                    Component {
                        id: settingsContentComponent
                        Column {
                            id: settingsContent
                            objectName: "settingsContent"
                            property var navigationView
                            width: parent.width
                            Item { width: parent.width; height: Theme.paddingMedium }
                            TextSwitch {
                                objectName: "enableDetailedLog"
                                width: parent.width
                                text: qsTr("Enable logs")
                                description: qsTr("Logs may contain passwords and private data; other apps in the organization can access shared logs. Turning logging off clears current and shared logs, but keeps exports in Documents.")
                                checked: probe.detailedLogEnabled
                                automaticCheck: false
                                onClicked: probe.setDetailedLogEnabled(!checked)
                            }
                            TextSwitch {
                                objectName: "autoInstallRpm"
                                text: qsTr("Automatically install apps as RPM")
                                description: qsTr("RPM packages are prepared automatically. Open the system installer after preparation; confirmation may be required.")
                                checked: probe.autoInstallRpm
                                automaticCheck: false
                                onClicked: probe.setAutoInstallRpm(!checked)
                            }
                            TextSwitch {
                                objectName: "nativeUiEnabled"
                                text: qsTr("Additional Aurora elements")
                                description: qsTr("Use additional Aurora controls, dialogs and menus in Android apps. Applies when an app is next opened; recreate standalone RPMs.")
                                checked: probe.nativeUiEnabled
                                automaticCheck: false
                                onClicked: probe.setNativeUiEnabled(!checked)
                            }
                            GoogleServicesSettings {
                                objectName: "googleServicesSettings"
                                width: parent.width
                                navigationView: settingsContent.navigationView
                                allowedOrientations: window.auroraOrientations()
                                pageBackground: window.pageBackground
                            }
                            SectionHeader { objectName: "managerAboutHeading"; text: qsTr("About") }
                            Item {
                                id: aboutHeader
                                objectName: "managerAboutHeader"
                                width: parent.width
                                height: Math.max(aboutIcon.height, aboutText.height)
                                Image {
                                    id: aboutIcon
                                    objectName: "managerAboutIcon"
                                    x: Theme.horizontalPageMargin
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(2 * Theme.iconSizeLarge,
                                                    Math.max(0, parent.width - 2 * Theme.horizontalPageMargin - Theme.paddingMedium) * 0.35)
                                    height: width
                                    source: "icons/manager-about.png"
                                    fillMode: Image.PreserveAspectFit
                                }
                                Item {
                                    id: aboutText
                                    x: aboutIcon.x + aboutIcon.width + Theme.paddingMedium
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.max(0, parent.width - x - Theme.horizontalPageMargin)
                                    height: aboutVersion.height + Theme.paddingSmall + aboutDescription.height
                                    Label {
                                        id: aboutVersion
                                        objectName: "managerAboutVersion"
                                        width: parent.width
                                        text: qsTr("Android App Manager %1").arg(probe.managerVersion)
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        id: aboutDescription
                                        objectName: "managerAboutDescription"
                                        anchors.top: aboutVersion.bottom
                                        anchors.topMargin: Theme.paddingSmall
                                        width: parent.width
                                        text: qsTr("Add Android APKs to a library, launch compatible apps, and create standalone RPMs. Compatibility is experimental.")
                                        wrapMode: Text.Wrap
                                        color: palette.secondaryColor
                                        font.pixelSize: Theme.fontSizeExtraSmall
                                    }
                                }
                            }
                            BackgroundItem {
                                objectName: "managerProjectLink"
                                width: parent.width
                                onClicked: { if (!Qt.openUrlExternally("https://github.com/Arpolend2/AndroidCompatibilityLayer")) settingsLinkError.show(qsTr("Could not open the link.")) }
                                Label {
                                    x: Theme.horizontalPageMargin
                                    width: parent.width - 2 * x
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Project on GitHub")
                                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                                }
                            }
                            SectionHeader {
                                text: qsTr("What's new in this build")
                            }
                            Label {
                                objectName: "managerReleaseNotes"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                readonly property string releaseNotes: qsTr("- added a built-in store: search and download apps from Google Play🛒\n- a completely new design💅\n- update and remove apps without reinstalling .rpm packages🥳\n- seems faster (c)")
                                function emojiImage(fileName) {
                                    var size = Math.ceil(font.pixelSize * 1.15)
                                    return '<img src="' + Qt.resolvedUrl("icons/release-notes/" + fileName) +
                                           '" width="' + size + '" height="' + size + '"/>'
                                }
                                text: releaseNotes.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                                      .replace(/>/g, "&gt;").replace(/🛒/g, emojiImage("emoji_u1f6d2.png"))
                                      .replace(/💅/g, emojiImage("emoji_u1f485.png"))
                                      .replace(/🥳/g, emojiImage("emoji_u1f973.png"))
                                      .replace(/\n/g, "<br/>")
                                textFormat: Text.RichText
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                                font.pixelSize: Theme.fontSizeExtraSmall
                            }
                            SectionHeader { text: qsTr("Used projects") }
                            Repeater {
                                model: [
                                    { name: "Megler", url: "https://github.com/Computershik73/megler-w10m" },
                                    { name: "Husk", url: "https://github.com/Leviidev/Husk" },
                                    { name: "Android Open Source Project", url: "https://source.android.com/" },
                                    { name: "OpenJDK", url: "https://openjdk.org/" },
                                    { name: "Apache Harmony", url: "https://harmony.apache.org/" },
                                    { name: "Apache Xalan", url: "https://xalan.apache.org/" },
                                    { name: "Apache HttpComponents", url: "https://hc.apache.org/" },
                                    { name: "Bouncy Castle", url: "https://www.bouncycastle.org/" },
                                    { name: "OkHttp", url: "https://github.com/square/okhttp" },
                                    { name: "Netty", url: "https://netty.io/" },
                                    { name: "OpenSSL", url: "https://www.openssl.org/" },
                                    { name: "zlib", url: "https://zlib.net/" },
                                    { name: "SQLite", url: "https://sqlite.org/" },
                                    { name: "FFmpeg", url: "https://ffmpeg.org/" },
                                    { name: "ffmpeg_aurora", url: "https://gitflic.ru/project/timosh/ffmpeg_aurora" },
                                    { name: "libxaac", url: "https://android.googlesource.com/platform/external/libxaac" },
                                    { name: "stb_vorbis", url: "https://github.com/nothings/stb" },
                                    { name: "minimp3", url: "https://github.com/lieff/minimp3" },
                                    { name: "Qt", url: "https://www.qt.io/" },
                                    { name: "Noto Emoji", url: "https://github.com/googlefonts/noto-emoji" },
                                    { name: "Mozilla CA certificates", url: "https://curl.se/docs/caextract.html" }
                                ]
                                delegate: BackgroundItem {
                                    objectName: "usedProjectLink"
                                    width: parent.width
                                    onClicked: { if (!Qt.openUrlExternally(modelData.url)) settingsLinkError.show(qsTr("Could not open the link.")) }
                                    Label {
                                        x: Theme.horizontalPageMargin
                                        width: parent.width - 2 * x
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.name
                                        truncationMode: TruncationMode.Fade
                                        color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                                    }
                                }
                            }
                            SectionHeader { text: qsTr("Optional integrations") }
                            Repeater {
                                model: [
                                    { name: "Aurora Store", url: "https://gitlab.com/AuroraOSS/AuroraStore" },
                                    { name: "microG", url: "https://github.com/microg/GmsCore" }
                                ]
                                delegate: BackgroundItem {
                                    objectName: "optionalProjectLink"
                                    width: parent.width
                                    onClicked: { if (!Qt.openUrlExternally(modelData.url)) settingsLinkError.show(qsTr("Could not open the link.")) }
                                    Label {
                                        x: Theme.horizontalPageMargin
                                        width: parent.width - 2 * x
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.name
                                        color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                                    }
                                }
                            }
                            ErrorNotice {
                                id: settingsLinkError
                                objectName: "settingsLinkError"
                            }
                            ErrorNotice {
                                objectName: "runtimeSettingsError"
                                text: probe.runtimeSettingsError
                            }
                        }
                    }
                }
            }

        }
    }
}
