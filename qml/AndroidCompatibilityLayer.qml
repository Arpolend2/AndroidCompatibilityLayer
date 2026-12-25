import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import Nemo.Configuration 1.0
import Nemo.Notifications 1.0
import AndroidCompatibilityLayer.MicroG 1.0
import AndroidCompatibilityLayer.Preview 1.0
import "AuroraOrientation.js" as AuroraOrientation
import "PreviewNavigation.js" as StoreNavigation

ApplicationWindow {
    id: window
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
    property var launcherPage: null
    property var yandexFormComponent: null
    property var storeDownloadCards: []
    property bool storeDownloadAwaitingImport: false
    property bool libraryImportCompleted: false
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
    readonly property var libraryApps: {
        var result = []
        var apps = probe.installedApps
        for (var i = 0; i < apps.length; ++i)
            if (apps[i].package !== "com.aurora.store") result.push(apps[i])
        return result
    }
    function libraryIsVisible(current, applicationActive) {
        return applicationActive && current && current.objectName === "launcherPage" &&
                current.section === 0 && !probe.installConfirmationVisible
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
        onCurrentPageChanged: storeLibraryCloseTimer.restart()
    }
    Connections {
        target: storePreview
        onStoreAutoCloseInterrupted: window.reopenStoreAfterAutoClose = !!window.storeBackPage
        onStoreDownloadsChanged: window.updateStoreDownloadCards()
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
            logActions.message = qsTr("Aurora WebView is unavailable.")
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
            logActions.message = qsTr("Aurora WebView is unavailable.")
        }
    }
    function synchronizeAuthenticationPage() {
        if (sharedMicrogAuth.authenticationUiActive) {
            if (authenticationPage) return
            authenticationReturnPage = pageStack.currentPage
            authenticationPage = pageStack.push(authenticationPageComponent)
            if (!authenticationPage) {
                authenticationReturnPage = null
                sharedMicrogAuth.authenticationBack()
            }
        } else if (authenticationPage) {
            var returnPage = authenticationReturnPage
            authenticationPage = null
            authenticationReturnPage = null
            if (returnPage && pageStack.currentPage !== returnPage)
                pageStack.pop(returnPage, PageStackAction.Immediate)
            else if (pageStack.currentPage)
                pageStack.pop()
        }
    }
    allowedOrientations: auroraOrientations()
    Component.onCompleted: {
        probe.setInstallUiReady(true)
        probe.checkManagerUpdateAtStart()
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
            function openOfficialStore() {
                if (probe.officialStoreBusy) return
                probe.activateManager()
                probe.openOfficialStore()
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
                    onTriggered: managerCover.openOfficialStore()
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
                    onTriggered: managerCover.openOfficialStore()
                }
            }
        }
    }
    DownloadNotification { id: microgDownloadNotification; title: qsTr("microG") }
    DownloadNotification { id: storeDownloadNotification; title: qsTr("Aurora Store") }
    StandaloneRpmNotification {
        objectName: "standaloneRpmNotification"
        busy: probe.standaloneRpmBusy
        appPackage: probe.standaloneRpmPackage
        status: probe.standaloneRpmStatus
        detailsVisible: window.rpmDetailsAreVisible(pageStack.currentPage,
                                                     Qt.application.state === Qt.ApplicationActive,
                                                     appPackage)
    }
    Notification {
        id: rpmErrorBanner
        objectName: "rpmErrorBanner"
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        previewSummary: qsTr("Android App Manager")
    }
    Notification {
        id: libraryAddedBanner
        objectName: "libraryAddedBanner"
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        previewSummary: qsTr("Android App Manager")
    }
    Notification {
        id: signatureBanner
        objectName: "signatureBanner"
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        previewSummary: qsTr("Android App Manager")
        previewBody: qsTr("Only add apps you trust. APK signatures are not verified.")
    }
    Notification {
        id: managerUpdateBanner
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
        onAuthenticationUiChanged: window.synchronizeAuthenticationPage()
    }
    Connections {
        target: probe
        onExternalInstallBusyChanged: {
            if (probe.libraryImportActive) {
                window.libraryImportCompleted = false
                storeDownloadGraceTimer.stop()
            } else {
                window.libraryImportCompleted = false
                if (window.storeDownloadAwaitingImport) {
                    window.storeDownloadCards = []
                    window.storeDownloadAwaitingImport = false
                }
            }
        }
        onPreviewRunningChanged: {
            if (window.reopenStoreAfterAutoClose && !probe.isAppRunning("com.aurora.store")) {
                window.reopenStoreAfterAutoClose = false
                if (window.storeBackPage) probe.openOfficialStore()
            }
        }
        onManagerUpdateAvailable: {
            managerUpdateBanner.previewBody = message
            managerUpdateBanner.replacesId = 0
            managerUpdateBanner.publish()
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
        onOfficialStoreDownloadNotification: storeDownloadNotification.publishUpdate(message, percent, complete)
        onOfficialStoreLaunchFailed: {
            coverActionBanner.previewBody = message
            coverActionBanner.replacesId = 0
            coverActionBanner.publish()
        }
        onSignatureReminder: {
            signatureBanner.replacesId = 0
            signatureBanner.publish()
        }
        onLibraryAppAddedNotice: {
            if (probe.libraryImportActive) window.libraryImportCompleted = true
            if (window.storeDownloadAwaitingImport) {
                window.storeDownloadCards = []
                window.storeDownloadAwaitingImport = false
                storeDownloadGraceTimer.stop()
            }
            var current = pageStack.currentPage
            if (window.libraryIsVisible(current, Qt.application.state === Qt.ApplicationActive))
                return
            libraryAddedBanner.previewBody = qsTr("Added %1 to the library.").arg(appPackage)
            libraryAddedBanner.replacesId = 0
            libraryAddedBanner.publish()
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
    Rectangle {
        id: launchInstallBanner
        objectName: "launchInstallBanner"
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        z: 9000
        visible: offered
        color: window.palette.overlayBackgroundColor
        height: Math.min(parent.height, launchInstallContent.height + launchInstallActions.height
                                       + 3 * Theme.paddingMedium)
        property bool offered: false
        property string appPackage: ""
        property string errorMessage: ""
        SilicaFlickable {
            id: launchInstallScroll
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: launchInstallActions.top
            contentHeight: launchInstallContent.height + 2 * Theme.paddingMedium
            clip: true
            VerticalScrollDecorator {}
            Column {
                id: launchInstallContent
                x: Theme.horizontalPageMargin
                y: Theme.paddingMedium
                width: launchInstallScroll.width - 2 * x
                spacing: Theme.paddingSmall
                Label {
                    width: parent.width
                    text: qsTr("Could not launch %1. Install it as an RPM?").arg(launchInstallBanner.appPackage)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label {
                    width: parent.width
                    visible: text.length > 0
                    text: launchInstallBanner.errorMessage
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontSizeExtraSmall
                }
            }
        }
        onAppPackageChanged: launchInstallScroll.contentY = 0
        onOfferedChanged: if (offered) launchInstallScroll.contentY = 0
        Row {
            id: launchInstallActions
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.horizontalPageMargin
            anchors.rightMargin: Theme.horizontalPageMargin
            anchors.bottomMargin: Theme.paddingMedium
            spacing: Theme.paddingMedium
            Button {
                objectName: "dismissLaunchInstall"
                width: (parent.width - parent.spacing) / 2
                text: qsTr("Cancel")
                onClicked: launchInstallBanner.offered = false
            }
            Button {
                objectName: "confirmLaunchInstall"
                width: (parent.width - parent.spacing) / 2
                text: qsTr("Install as RPM")
                enabled: !probe.standaloneRpmBusy
                onClicked: {
                    var appPackage = launchInstallBanner.appPackage
                    launchInstallBanner.offered = false
                    probe.installStandaloneRpm(appPackage)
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
                color: window.palette.overlayBackgroundColor
            }
            BackFallbackGlass {
                objectName: "storeBackFallbackGlass"
                requested: !storeBackPage.navigationError &&
                           (storeBackPage.targetPreview.androidUiOnly === true ||
                            !(storeBackPage.targetPreview.hasBackPreview || storeBackPage.targetPreview.hasBlurredCurrentFrame))
                darkTheme: window.systemDark
                accentColor: window.systemAccent
            }
            Loader {
                objectName: "storeBackPreviewLoader"
                anchors.fill: parent
                active: !storeBackPage.navigationError && storeBackPage.targetPreview.androidUiOnly !== true &&
                        (storeBackPage.targetPreview.hasBackPreview || storeBackPage.targetPreview.hasBlurredCurrentFrame)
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
            backNavigation: false
            Keys.onEscapePressed: sharedMicrogAuth.authenticationBack()
            PageHeader { id: authenticationHeader; title: qsTr("Google sign-in") }
            SharedMicrogAuthSurface {
                id: authenticationSurface
                objectName: "sharedMicrogAuthenticationSurface"
                anchors.top: authenticationHeader.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: cancelAuthentication.top
                host: sharedMicrogAuth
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
                    anchors.centerIn: parent
                    visible: !sharedMicrogAuth.authenticationFrameAvailable
                    text: qsTr("Waiting for the Google sign-in screen...")
                    color: "white"
                }
            }
            AndroidWebViewHost {
                id: authenticationWebViews
                host: sharedMicrogAuth
            }
            Connections {
                target: sharedMicrogAuth
                onAuthenticationWebViewRequest: authenticationWebViews.receive(operation, webViewId, payload)
            }
            Button {
                id: cancelAuthentication
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.paddingMedium
                text: qsTr("Cancel sign-in")
                onClicked: sharedMicrogAuth.cancelAuthentication()
            }
        }
    }
    Rectangle {
        objectName: "installConfirmation"
        parent: pageStack.currentPage ? pageStack.currentPage : window.contentItem
        anchors.fill: parent
        z: 10000
        visible: probe.installConfirmationVisible
        color: window.palette.overlayBackgroundColor
        MouseArea { anchors.fill: parent }
        SilicaFlickable {
            id: installScroll
            objectName: "installConfirmationScroll"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: installActions.top
            clip: true
            contentHeight: installContent.height + 2 * Theme.paddingLarge
            VerticalScrollDecorator {}
            Column {
                id: installContent
                x: Theme.horizontalPageMargin
                y: Theme.paddingLarge
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingMedium
                Label { width: parent.width; text: probe.installConfirmationIsUpdate ? qsTr("Update this app?") : qsTr("Install requested APK?"); wrapMode: Text.Wrap }
                Label { width: parent.width; text: probe.installConfirmationLabel; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                Label { width: parent.width; text: probe.installConfirmationPackage; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                Label { width: parent.width; text: qsTr("Version: %1").arg(probe.installConfirmationVersion) }
                Label {
                    objectName: "installWarning"
                    width: parent.width
                    text: probe.installConfirmationIsBundle
                          ? qsTr("Only install apps you trust. Signatures are not verified, and some incomplete bundles may not be detected. Android apps are not isolated from this app's data.")
                          : qsTr("Only install apps you trust. Signatures are not verified; split APKs are not supported, and some incomplete APKs may not be detected. Android apps are not isolated from this app's data.")
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeExtraSmall
                }
            }
        }
        Row {
            id: installActions
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: Theme.paddingMedium
            spacing: Theme.paddingMedium
            Button {
                objectName: "cancelInstall"
                width: (installActions.width - installActions.spacing) / 2
                text: qsTr("Cancel")
                onClicked: probe.answerInstall(probe.installConfirmationToken, false)
            }
            Button {
                objectName: "confirmInstall"
                width: (installActions.width - installActions.spacing) / 2
                text: probe.installConfirmationIsUpdate ? qsTr("Update") : qsTr("Install")
                onClicked: probe.answerInstall(probe.installConfirmationToken, true)
            }
        }
        onVisibleChanged: if (visible) installScroll.contentY = 0
    }
    initialPage: Component {
        Page {
            id: launcher
            objectName: "launcherPage"
            backgroundColor: window.pageBackground
            allowedOrientations: window.auroraOrientations()
            property bool busy: probe.externalInstallBusy
            property int section: 0
            onSectionChanged: storeLibraryCloseTimer.restart()
            property var apps: window.libraryApps
            Component.onCompleted: window.launcherPage = launcher
            Component.onDestruction: window.launcherPage = null
            function openApkPicker() {
                if (busy || probe.installConfirmationVisible) return
                probe.activateManager()
                section = 0
                if (pageStack.currentPage !== launcher)
                    pageStack.pop(launcher, PageStackAction.Immediate)
                pageStack.push(apkPicker)
            }
            function saveLogFromCover() {
                if (logActions.canAct) logActions.saveLog()
                coverActionBanner.previewBody = logActions.canAct ? logActions.message : qsTr("No log available to save.")
                coverActionBanner.replacesId = 0
                coverActionBanner.publish()
            }

            SideMouseNavigation {
                stack: pageStack
                rootPage: launcher
                section: launcher.section
                sectionCount: 3
                blocked: probe.installConfirmationVisible
                immediateAction: PageStackAction.Immediate
                onSectionRequested: {
                    launcher.section = section
                    scroll.contentY = 0
                }
            }

            Connections {
                target: probe
                onExternalInstallNotice: {
                    launcher.section = 0
                    if (pageStack.currentPage !== launcher)
                        pageStack.pop(launcher, PageStackAction.Immediate)
                }
                onControllerCloseBlocked: {
                    launcher.section = 0
                    if (pageStack.currentPage !== launcher)
                        pageStack.pop(launcher, PageStackAction.Immediate)
                }
            }

            Component {
                id: apkPicker
                FilePickerPage {
                    backgroundColor: window.pageBackground
                    title: qsTr("Select APK or bundle")
                    nameFilters: [ "*.apk", "*.APK", "*.apks", "*.APKS", "*.xapk", "*.XAPK" ]
                    onSelectedContentPropertiesChanged: {
                        if (selectedContentProperties && selectedContentProperties.filePath)
                            probe.installApk(selectedContentProperties.filePath)
                    }
                }
            }

            Component {
                id: detailedLogDialog
                Dialog {
                    objectName: "detailedLogDialog"
                    backgroundColor: window.pageBackground
                    allowedOrientations: window.auroraOrientations()
                    onAccepted: probe.setDetailedLogEnabled(true)
                    SilicaFlickable {
                        anchors.fill: parent
                        contentHeight: detailedWarningContent.height + Theme.paddingLarge
                        Column {
                            id: detailedWarningContent
                            width: parent.width
                            DialogHeader { title: qsTr("Enable detailed logs?"); acceptText: qsTr("Enable") }
                            Label {
                                objectName: "detailedLogWarning"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: qsTr("Detailed logs may contain passwords, tokens, app data, paths and network addresses. Standalone snapshots are stored in a shared organization folder. Turning logging off clears the current and shared logs, but keeps files exported to Documents. Running apps may briefly recreate snapshots. Review logs before sharing.")
                                wrapMode: Text.Wrap
                            }
                        }
                        VerticalScrollDecorator {}
                    }
                }
            }

            Component {
                id: clearLogFolderDialog
                Dialog {
                    objectName: "clearLogFolderDialog"
                    backgroundColor: window.pageBackground
                    allowedOrientations: window.auroraOrientations()
                    onAccepted: logActions.message = probe.clearSavedLogs()
                    SilicaFlickable {
                        anchors.fill: parent
                        contentHeight: clearLogContent.height + Theme.paddingLarge
                        Column {
                            id: clearLogContent
                            width: parent.width
                            DialogHeader { title: qsTr("Clear log folder?"); acceptText: qsTr("Delete") }
                            Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: qsTr("This clears the current manager log and deletes saved manager and standalone files in Documents and shared organization snapshots. Close running diagnostic apps first; active apps may recreate snapshot files.")
                                wrapMode: Text.Wrap
                            }
                        }
                        VerticalScrollDecorator {}
                    }
                }
            }

            Component {
                id: removeFromLibrary
                Dialog {
                    backgroundColor: window.pageBackground
                    property string appName
                    property string appPackage
                    property var detailsPage
                    allowedOrientations: window.auroraOrientations()
                    onAccepted: if (probe.removeApp(appPackage)) detailsPage.removed = true
                    Column {
                        width: parent.width
                        DialogHeader { title: qsTr("Remove from library?"); acceptText: qsTr("Remove") }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            text: qsTr("Remove the saved APK, cached RPMs and manager data for %1? Installed standalone RPMs are not removed. This cannot be undone.").arg(appName)
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }
                }
            }

            Component {
                id: libraryDownload
                Item {
                    objectName: "libraryDownloadItem"
                    width: (libraryGrid.width - (libraryGrid.columns - 1) * libraryGrid.spacing) / libraryGrid.columns
                    height: Theme.itemSizeLarge
                    Item {
                        id: downloadIcon
                        x: Theme.paddingSmall
                        width: Theme.iconSizeMedium
                        height: width
                        anchors.verticalCenter: parent.verticalCenter
                        ProgressCircle {
                            objectName: "libraryDownloadProgress"
                            anchors.fill: parent
                            visible: !window.storeDownloadAwaitingImport && modelData.max > 0 && !modelData.indeterminate
                            minimumValue: 0
                            maximumValue: 1
                            value: Math.max(0, Math.min(1, modelData.progress / modelData.max))
                        }
                        BusyIndicator {
                            objectName: "libraryDownloadSpinner"
                            anchors.centerIn: parent
                            size: BusyIndicatorSize.Medium
                            scale: Math.min(1, parent.width / Math.max(1, implicitWidth),
                                            parent.height / Math.max(1, implicitHeight))
                            running: window.storeDownloadAwaitingImport || !(modelData.max > 0 && !modelData.indeterminate)
                            visible: running
                        }
                    }
                    Column {
                        x: downloadIcon.x + downloadIcon.width + Theme.paddingMedium
                        width: parent.width - x - Theme.paddingSmall
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.paddingSmall
                        Label {
                            width: parent.width
                            text: modelData.title || qsTr("Downloading...")
                            textFormat: Text.PlainText
                            truncationMode: TruncationMode.Fade
                            color: palette.primaryColor
                        }
                        Label {
                            width: parent.width
                            text: window.storeDownloadAwaitingImport ? qsTr("Adding application to library...")
                                  : (modelData.text || (probe.libraryImportActive && !window.storeDownloadCards.length
                                                        ? "" : qsTr("Downloading...")))
                            visible: text.length > 0
                            textFormat: Text.PlainText
                            truncationMode: TruncationMode.Fade
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: palette.secondaryColor
                        }
                    }
                }
            }

            Component {
                id: libraryApp
                ListItem {
                    id: appItem
                    objectName: "installedAppItem"
                    width: (libraryGrid.width - (libraryGrid.columns - 1) * libraryGrid.spacing) / libraryGrid.columns
                    contentHeight: Theme.itemSizeLarge
                    onClicked: pageStack.push(appPage, {
                        "appName": modelData.label || modelData.package,
                        "appPackage": modelData.package,
                        "appInfo": modelData
                    })
                    Image {
                        id: appIcon
                        objectName: "libraryAppIcon"
                        x: Theme.paddingSmall
                        width: Theme.iconSizeMedium
                        height: width
                        anchors.verticalCenter: parent.verticalCenter
                        fillMode: Image.PreserveAspectFit
                        source: modelData.icon || "image://theme/icon-m-file-apk"
                        onStatusChanged: {
                            if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                source = "image://theme/icon-m-file-apk"
                        }
                    }
                    Column {
                        x: appIcon.x + appIcon.width + Theme.paddingMedium
                        width: parent.width - x - Theme.paddingSmall
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.paddingSmall
                        Label {
                            width: parent.width
                            text: modelData.label || modelData.package
                            textFormat: Text.PlainText
                            truncationMode: TruncationMode.Fade
                            color: appItem.highlighted ? palette.highlightColor : palette.primaryColor
                        }
                        Label {
                            width: parent.width
                            text: modelData.package
                            textFormat: Text.PlainText
                            truncationMode: TruncationMode.Fade
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: palette.secondaryColor
                        }
                        Label {
                            width: parent.width
                            text: qsTr("In library")
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: palette.secondaryColor
                        }
                    }
                }
            }

            Component {
                id: appPage
                Page {
                    id: detailsPage
                    objectName: "appDetailsPage"
                    backgroundColor: window.pageBackground
                    property string appName
                    property string appPackage
                    property var appInfo: ({})
                    property var permissionGroups: []
                    property bool removed: false
                    allowedOrientations: window.auroraOrientations()
                    Component.onCompleted: permissionGroups = probe.appPermissionGroups(appPackage, appInfo)
                    onStatusChanged: if (status === PageStatus.Active && removed)
                                         pageStack.pop(launcher, PageStackAction.Immediate)

                    SilicaFlickable {
                        objectName: "appDetailsScroll"
                        anchors.fill: parent
                        contentHeight: appContent.height + Theme.paddingLarge
                        VerticalScrollDecorator {}
                        PullDownMenu {
                            objectName: "appDetailsPulleyMenu"
                            MenuItem {
                                objectName: "installAsRpm"
                                text: qsTr("Install as RPM")
                                enabled: !probe.standaloneRpmBusy
                                onClicked: probe.installStandaloneRpm(detailsPage.appPackage)
                            }
                            MenuItem {
                                objectName: "removeFromLibrary"
                                text: qsTr("Remove from library")
                                enabled: !probe.standaloneRpmBusy && (!probe.previewRunning || !probe.isAppRunning(detailsPage.appPackage))
                                onClicked: pageStack.push(removeFromLibrary, {
                                    "appName": detailsPage.appName,
                                    "appPackage": detailsPage.appPackage,
                                    "detailsPage": detailsPage
                                })
                            }
                        }
                        Column {
                            id: appContent
                            width: parent.width
                            spacing: Theme.paddingMedium

                            PageHeader { title: qsTr("App") }
                            Row {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                spacing: Theme.paddingMedium
                                Image {
                                    width: Theme.iconSizeLarge
                                    height: width
                                    fillMode: Image.PreserveAspectFit
                                    source: appInfo.icon || "image://theme/icon-m-file-apk"
                                    onStatusChanged: {
                                        if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                            source = "image://theme/icon-m-file-apk"
                                    }
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Column {
                                    width: parent.width - Theme.iconSizeLarge - Theme.paddingMedium
                                    Label {
                                        width: parent.width
                                        text: appName
                                        font.pixelSize: Theme.fontSizeLarge
                                        textFormat: Text.PlainText
                                        truncationMode: TruncationMode.Fade
                                    }
                                    Label {
                                        width: parent.width
                                        text: appPackage
                                        textFormat: Text.PlainText
                                        truncationMode: TruncationMode.Fade
                                        font.pixelSize: Theme.fontSizeExtraSmall
                                        color: palette.secondaryColor
                                    }
                                    Label {
                                        text: qsTr("In library")
                                        font.pixelSize: Theme.fontSizeExtraSmall
                                        color: palette.highlightColor
                                    }
                                }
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
                            SectionHeader { text: qsTr("App permissions") }
                            Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                                text: qsTr("These choices apply to newly created RPMs, not apps already installed. They control supported Android permission checks and selected device bridges; they are not a security sandbox.")
                            }
                            Repeater {
                                objectName: "permissionsRepeater"
                                model: detailsPage.permissionGroups
                                TextSwitch {
                                    objectName: "permissionSwitch"
                                    width: parent.width
                                    text: modelData.title
                                    checked: modelData.allowed
                                    automaticCheck: false
                                    enabled: !probe.standaloneRpmBusy
                                    onClicked: {
                                        var allowed = !checked
                                        if (probe.setAppPermission(detailsPage.appPackage, modelData.group, allowed))
                                            checked = allowed
                                    }
                                }
                            }
                            Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                visible: detailsPage.permissionGroups.length === 0 && !probe.appResult.length
                                text: qsTr("No supported dangerous permissions requested.")
                                wrapMode: Text.Wrap
                            }
                            SectionHeader { text: qsTr("About") }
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
                                color: palette.secondaryColor
                                font.pixelSize: Theme.fontSizeExtraSmall
                                wrapMode: Text.Wrap
                                text: qsTr("Removing the saved APK does not remove installed standalone RPMs or their data.")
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
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: navigation.top
                clip: true
                contentHeight: content.height + Theme.paddingLarge
                VerticalScrollDecorator {}
                PullDownMenu {
                    objectName: "mainPulleyMenu"
                    visible: launcher.section === 0 || launcher.section === 1
                    MenuItem {
                        objectName: "openOfficialStore"
                        visible: launcher.section === 0
                        enabled: !probe.officialStoreBusy
                        text: qsTr("Open Aurora Store")
                        onClicked: probe.openOfficialStore()
                    }
                    MenuItem {
                        objectName: "installApk"
                        visible: launcher.section === 0
                        enabled: !launcher.busy
                        text: qsTr("Add APK or bundle")
                        onClicked: launcher.openApkPicker()
                    }
                    MenuItem {
                        objectName: "toggleDetailedLog"
                        visible: launcher.section === 1
                        text: probe.detailedLogEnabled ? qsTr("Disable and clear logs") : qsTr("Enable logs")
                        onClicked: {
                            if (probe.detailedLogEnabled)
                                probe.setDetailedLogEnabled(false)
                            else
                                pageStack.push(detailedLogDialog)
                        }
                    }
                    MenuItem {
                        objectName: "holdDetailedLog"
                        visible: launcher.section === 1 && probe.detailedLogEnabled
                        text: probe.detailedLogPaused ? qsTr("Resume logs") : qsTr("Hold logs")
                        onClicked: probe.setDetailedLogPaused(!probe.detailedLogPaused)
                    }
                    MenuItem {
                        objectName: "clearLogFolder"
                        visible: launcher.section === 1 && probe.detailedLogEnabled
                        text: qsTr("Clear log folder")
                        onClicked: pageStack.push(clearLogFolderDialog)
                    }
                    MenuItem {
                        objectName: "reportToYandex"
                        visible: launcher.section === 1 && probe.detailedLogEnabled
                        text: qsTr("Send to developer")
                        onClicked: logActions.openYandexForm()
                    }
                    MenuItem {
                        objectName: "saveLog"
                        visible: launcher.section === 1 && probe.detailedLogEnabled
                        enabled: logActions.canAct
                        text: qsTr("Save to file")
                        onClicked: logActions.saveLog()
                    }
                }

                Column {
                    id: content
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Column {
                        width: parent.width
                        spacing: Theme.paddingMedium
                        visible: launcher.section === 0
                        Item { width: parent.width; height: Theme.paddingMedium }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: launcher.apps.length === 0 && window.storeDownloadCards.length === 0 &&
                                     !probe.libraryImportActive
                            wrapMode: Text.Wrap
                            color: palette.secondaryColor
                            text: qsTr("No Apps Yet\nPick an Android app's APK to add it to the library.")
                        }
                        Grid {
                            id: libraryGrid
                            objectName: "libraryGrid"
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            columns: Screen.sizeCategory >= Screen.Large ? 2 : 1
                            spacing: Theme.paddingMedium
                            Repeater {
                                objectName: "storeDownloadsRepeater"
                                model: window.storeDownloadCards
                                delegate: libraryDownload
                            }
                            Repeater {
                                objectName: "libraryImportRepeater"
                                model: probe.libraryImportActive && !window.libraryImportCompleted &&
                                       window.storeDownloadCards.length === 0
                                       ? [{ "title": qsTr("Adding application to library..."), "text": "",
                                            "max": 0, "progress": 0, "indeterminate": true }] : []
                                delegate: libraryDownload
                            }
                            Repeater {
                                objectName: "installedAppsRepeater"
                                model: launcher.apps
                                delegate: libraryApp
                            }
                        }
                    }

                    Label {
                        objectName: "detailedLogError"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        visible: launcher.section === 1 && probe.detailedLogError.length > 0
                        text: probe.detailedLogError
                        wrapMode: Text.Wrap
                        color: palette.highlightColor
                    }
                    Column {
                        id: logContent
                        objectName: "logContent"
                        width: parent.width
                        visible: launcher.section === 1 && probe.detailedLogEnabled
                        spacing: Theme.paddingMedium
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: probe.detailedLogPaused
                            text: qsTr("Detailed logging is paused. Other processes may take a moment to stop recording. Logging resumes when the manager restarts.")
                            wrapMode: Text.Wrap
                            color: palette.highlightColor
                        }
                        Item { width: parent.width; height: Theme.paddingMedium }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            text: qsTr("How to send a log")
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: [
                                qsTr("1. With logging enabled, reproduce the error in the app."),
                                qsTr("2. In the manager, select “Save to file”. This saves the manager log and available standalone app logs as one .txt file in Documents."),
                                qsTr("3. Select “Send to developer” to open the Yandex form, then attach the saved file and select “Submit”.")
                            ]
                            delegate: Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                text: modelData
                                wrapMode: Text.Wrap
                            }
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: probe.logStorageError.length > 0
                            text: qsTr("Automatic log storage failed: %1").arg(probe.logStorageError)
                            wrapMode: Text.Wrap
                            color: palette.highlightColor
                        }
                        LogActions {
                            id: logActions
                            width: parent.width
                            logAvailable: probe.detailedLogEnabled && probe.coreLogAvailable
                            logText: probe.coreLog
                            onLogAvailableChanged: if (!logAvailable) message = ""
                            onOpenYandexFormRequested: window.openYandexFormPage()
                        }
                        Rectangle {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            height: 1
                            color: Theme.secondaryColor
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: !probe.coreLogAvailable
                            wrapMode: Text.Wrap
                            color: palette.highlightColor
                            text: qsTr("Log capture could not be started.")
                        }
                        TextField {
                            id: logSearch
                            objectName: "logSearch"
                            width: parent.width
                            label: qsTr("Search log")
                            placeholderText: qsTr("Search log")
                            property string submitted: ""
                            EnterKey.iconSource: "image://theme/icon-m-search"
                            EnterKey.onClicked: {
                                submitted = text
                                probe.setLogQuery(text)
                            }
                            onTextChanged: if (!text && submitted) {
                                submitted = ""
                                probe.setLogQuery("")
                            }
                        }
                        Label {
                            objectName: "coreLogText"
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            font.pixelSize: Theme.fontSizeExtraSmall
                            text: probe.coreLog
                                  ? probe.coreLog
                                  : (logSearch.submitted ? qsTr("No matching log lines.") : qsTr("No core messages yet."))
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: probe.coreLogHasMore
                            text: qsTr("Scroll down to load older entries.")
                            color: palette.secondaryColor
                            font.pixelSize: Theme.fontSizeExtraSmall
                            wrapMode: Text.Wrap
                        }
                        Connections {
                            target: scroll
                            onAtYEndChanged: {
                                if (scroll.atYEnd && logContent.visible && probe.coreLogHasMore)
                                    probe.loadMoreLog()
                            }
                        }
                    }
                    Column {
                        id: settingsContent
                        objectName: "settingsContent"
                        property string linkError: ""
                        width: parent.width
                        visible: launcher.section === 2
                        Item { width: parent.width; height: Theme.paddingMedium }
                        TextSwitch {
                            objectName: "autoInstallRpm"
                            text: qsTr("Automatically install apps as RPM")
                            description: qsTr("Create an RPM when an app is added to the library. The system installer may ask for confirmation.")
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
                        SectionHeader { objectName: "managerUpdateHeading"; text: qsTr("Updates") }
                        TextSwitch {
                            objectName: "autoCheckManagerUpdate"
                            text: qsTr("Check at startup")
                            description: qsTr("Check GitHub at most once every six hours. Download and installation remain manual.")
                            checked: probe.autoCheckManagerUpdate
                            automaticCheck: false
                            onClicked: probe.setAutoCheckManagerUpdate(!checked)
                        }
                        BackgroundItem {
                            objectName: "checkManagerUpdate"
                            width: parent.width
                            enabled: !probe.managerUpdateBusy
                            onClicked: probe.checkManagerUpdate()
                            Icon {
                                id: updateIcon
                                x: Theme.horizontalPageMargin
                                anchors.verticalCenter: parent.verticalCenter
                                source: "image://theme/icon-m-refresh"
                            }
                            Label {
                                anchors.left: updateIcon.right
                                anchors.leftMargin: Theme.paddingMedium
                                anchors.right: parent.right
                                anchors.rightMargin: Theme.horizontalPageMargin
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Check now")
                                truncationMode: TruncationMode.Fade
                                color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                            }
                        }
                        ProgressBar {
                            objectName: "managerUpdateProgress"
                            width: parent.width
                            visible: probe.managerUpdateBusy
                            indeterminate: probe.managerUpdateProgress < 0
                            value: Math.max(0, probe.managerUpdateProgress) / 100
                            valueText: indeterminate ? "" : qsTr("%1%").arg(probe.managerUpdateProgress)
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            text: probe.managerUpdateStatus
                            visible: text.length > 0
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: palette.secondaryColor
                        }
                        Label {
                            objectName: "managerUpdateDescription"
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            wrapMode: Text.Wrap
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: palette.secondaryColor
                            text: qsTr("New manager versions come from GitHub releases, including prereleases. The RPM is checked before the system installer opens.")
                        }
                        GoogleServicesSettings {
                            objectName: "googleServicesSettings"
                            width: parent.width
                            pageStack: window.pageStack
                            pageBackground: window.pageBackground
                        }
                        OfficialStoreSettings {
                            width: parent.width
                            pageStack: window.pageStack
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
                            onClicked: settingsContent.linkError = Qt.openUrlExternally("https://github.com/Arpolend2/AndroidCompatibilityLayer")
                                ? "" : qsTr("Could not open the link.")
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
                            text: qsTr("- games work!!!1!;\n- integrated Megler updates: IPC, accounts, camera, audio and MediaCodec;\n- updated GPU surface and WebView handling;\n- moved the runtime into a shared library;\n- removed unnecessary directories and font files from the package;\n- reduced the package size by about 5 times")
                            textFormat: Text.PlainText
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
                                { name: "zlib", url: "https://zlib.net/" },
                                { name: "SQLite", url: "https://sqlite.org/" },
                                { name: "stb_vorbis", url: "https://github.com/nothings/stb" },
                                { name: "minimp3", url: "https://github.com/lieff/minimp3" },
                                { name: "Qt", url: "https://www.qt.io/" },
                                { name: "Mozilla CA certificates", url: "https://curl.se/docs/caextract.html" }
                            ]
                            delegate: BackgroundItem {
                                objectName: "usedProjectLink"
                                width: parent.width
                                onClicked: settingsContent.linkError = Qt.openUrlExternally(modelData.url)
                                    ? "" : qsTr("Could not open the link.")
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
                                onClicked: settingsContent.linkError = Qt.openUrlExternally(modelData.url)
                                    ? "" : qsTr("Could not open the link.")
                                Label {
                                    x: Theme.horizontalPageMargin
                                    width: parent.width - 2 * x
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.name
                                    color: parent.highlighted ? palette.highlightColor : palette.primaryColor
                                }
                            }
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: settingsContent.linkError.length > 0
                            text: settingsContent.linkError
                            wrapMode: Text.Wrap
                            color: palette.highlightColor
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            visible: probe.runtimeSettingsError.length > 0
                            text: probe.runtimeSettingsError
                            textFormat: Text.PlainText
                            color: palette.highlightColor
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            Rectangle {
                objectName: "navigationBackground"
                anchors.fill: navigation
                color: window.palette.overlayBackgroundColor
            }
            Row {
                id: navigation
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Theme.itemSizeLarge
                Repeater {
                    model: [
                        { "title": qsTr("Library"), "icon": "icon-m-file-apk" },
                        { "title": qsTr("Log"), "icon": "icon-m-document" },
                        { "title": qsTr("Settings"), "icon": "icon-m-setting" }
                    ]
                    BackgroundItem {
                        width: navigation.width / 3
                        height: navigation.height
                        onClicked: {
                            launcher.section = index
                            scroll.contentY = 0
                        }
                        Column {
                            anchors.centerIn: parent
                            spacing: Theme.paddingSmall
                            Icon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                source: "image://theme/" + modelData.icon
                                opacity: launcher.section === index ? 1 : 0.6
                            }
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.title
                                font.pixelSize: Theme.fontSizeExtraSmall
                                color: launcher.section === index ? palette.highlightColor : palette.secondaryColor
                            }
                        }
                    }
                }
            }
        }
    }
}
