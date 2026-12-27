import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0 as Aurora

Item {
    id: root
    objectName: "playStorePage"
    property color pageBackground: "transparent"
    property int allowedOrientations: Orientation.All
    property var detailsPage: null
    property bool popularRequested: false
    property bool showingPopular: true
    property bool closing: false
    property string submittedSearch: ""
    property bool refreshPending: false
    signal closeRequested()
    signal downloadStarting(var app)
    signal downloadAccepted()
    signal downloadRejected()
    Component.onCompleted: loadPopularWhenReady()

    Timer {
        id: closeAfterAcceptance
        interval: 16
        repeat: true
        onTriggered: {
            if (catalogStack.depth > 1 || catalogStack.busy || catalogStack.acceptAnimationRunning)
                return
            stop()
            root.closeRequested()
        }
    }

    Timer {
        id: finishRefresh
        interval: 0
        onTriggered: {
            if (root.refreshPending && !probe.playStoreBrowsingBusy) {
                root.refreshPending = false
                storeScroll.Aurora.PullToRefresh.refreshCompletedCustom("", "")
            }
        }
    }

    function loadPopularWhenReady() {
        if (!closing && !popularRequested && showingPopular && !probe.playStoreBrowsingBusy) {
            popularRequested = true
            probe.loadPopularPlayStoreApps()
        }
    }

    function stopBrowsing() {
        if (closing) return
        closing = true
        probe.cancelPlayStoreBrowsing()
    }

    function submitSearch() {
        submittedSearch = searchField.text.trim()
        showingPopular = false
        probe.searchPlayStore(submittedSearch)
    }

    function refreshList() {
        if (closing || probe.playStoreBrowsingBusy || (!showingPopular && !submittedSearch)) {
            storeScroll.Aurora.PullToRefresh.refreshCompletedCustom("", "")
            return
        }
        refreshPending = true
        if (showingPopular)
            probe.refreshPopularPlayStoreApps()
        else
            probe.searchPlayStore(submittedSearch)
        finishRefresh.restart()
    }

    function showSearch() {
        if (catalogStack.depth > 1)
            catalogStack.pop(searchPage, PageStackAction.Immediate)
    }

    Connections {
        target: probe
        onPlayStoreChanged: {
            root.loadPopularWhenReady()
            if (root.refreshPending && !probe.playStoreBrowsingBusy)
                finishRefresh.restart()
        }
        onExternalInstallBusyChanged: root.loadPopularWhenReady()
    }

    function openApp(app) {
        if (catalogStack.busy || catalogStack.depth !== 1) return
        detailsPage = catalogStack.push(appDetailsComponent, { "app": app })
        if (detailsPage)
            probe.loadPlayStoreScreenshots(app.packageName)
        else
            console.error("Cannot open application details in catalog")
    }

    PageStack {
        id: catalogStack
        objectName: "playStoreAppPage"
        clip: true
        anchors.fill: parent
        Component.onCompleted: push(searchPage, {}, PageStackAction.Immediate)
    }

    Page {
        id: searchPage
        readonly property var pageStack: catalogStack
        backgroundColor: root.pageBackground
        allowedOrientations: root.allowedOrientations
        Aurora.AppBar {
            id: searchAppBar
            objectName: "playStoreSearchAppBar"
            anchors.top: parent.top
            width: parent.width
            monochrome: true
            SearchField {
                id: searchField
                objectName: "playStoreSearch"
                width: parent.width
                height: Theme.dp(72)
                placeholderText: qsTr("Search Google Play")
                EnterKey.enabled: (!probe.playStoreBrowsingBusy || root.showingPopular) && text.trim().length > 0
                EnterKey.onClicked: root.submitSearch()
            }
        }
        SilicaFlickable {
            id: storeScroll
            objectName: "playStoreSearchScroll"
            anchors.top: searchAppBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            contentHeight: content.height + Theme.paddingLarge
            clip: true
            Aurora.PullToRefresh.enabled: !root.closing &&
                                          (!probe.playStoreBrowsingBusy || root.refreshPending)
            Aurora.PullToRefresh.refreshHandler: root.refreshList

            Column {
                id: content
                width: parent.width
                spacing: Theme.paddingMedium

                Label {
                    objectName: "playStoreStatus"
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * x
                    visible: text.length > 0 && !probe.playStoreBrowsingBusy
                    text: probe.playStoreBrowsingStatus
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: palette.secondaryColor
                }

                Column {
                    width: parent.width
                    spacing: Theme.paddingMedium
                    SectionHeader {
                        objectName: "playStorePopularHeading"
                        visible: root.showingPopular
                        text: qsTr("Popular free apps")
                    }
                    BusyIndicator {
                        objectName: "playStoreProgress"
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: BusyIndicatorSize.Medium
                        running: probe.playStoreBrowsingBusy
                        visible: running
                    }
                    Repeater {
                        id: playStoreResults
                        model: root.popularRequested || !root.showingPopular ? probe.playStoreResults : []
                        delegate: Item {
                            objectName: "playStoreResult"
                            width: parent.width
                            height: Math.max(resultIcon.height, resultText.height) + 2 * Theme.paddingMedium

                            Image {
                                id: resultIcon
                                objectName: "playStoreResultIcon"
                                x: Theme.horizontalPageMargin
                                anchors.verticalCenter: parent.verticalCenter
                                width: Theme.iconSizeLarge
                                height: width
                                asynchronous: true
                                fillMode: Image.PreserveAspectFit
                                source: modelData.iconUrl || "image://theme/icon-m-file-apk"
                                onStatusChanged: {
                                    if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                        source = "image://theme/icon-m-file-apk"
                                }
                            }
                            Column {
                                id: resultText
                                x: resultIcon.x + resultIcon.width + Theme.paddingMedium
                                width: Math.max(0, parent.width - x - Theme.horizontalPageMargin)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Theme.paddingSmall
                                Label {
                                    width: parent.width
                                    text: modelData.title
                                    textFormat: Text.PlainText
                                    truncationMode: TruncationMode.Fade
                                }
                                Label {
                                    width: parent.width
                                    text: modelData.developer || modelData.packageName
                                    textFormat: Text.PlainText
                                    color: palette.secondaryColor
                                    font.pixelSize: Theme.fontSizeExtraSmall
                                    truncationMode: TruncationMode.Fade
                                }
                            }
                            MouseArea {
                                objectName: "playStoreResultTap"
                                anchors.fill: parent
                                onClicked: root.openApp(modelData)
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                height: 1
                                color: palette.secondaryColor
                                opacity: Theme.opacityLow
                            }
                        }
                    }
                }
            }
            VerticalScrollDecorator {}
        }
    }

    Component {
        id: appDetailsComponent
        Dialog {
            id: appDialog
            objectName: "playStoreAppDialog"
            property var app
            readonly property var pageStack: catalogStack
            Component.onDestruction: {
                if (root.detailsPage === appDialog)
                    root.detailsPage = null
            }
            backgroundColor: root.pageBackground
            allowedOrientations: root.allowedOrientations
            forwardNavigation: false
            canAccept: !!app && !probe.playStoreBusy && !probe.externalInstallBusy
            SplitActionBar {
                id: downloadAppBar
                objectName: "playStoreDownloadHeader"
                anchors.top: parent.top
                width: parent.width
                portrait: appDialog.isPortrait
                cancelObjectName: "cancelPlayStoreDownload"
                actionObjectName: "playStoreDownloadButton"
                actionText: qsTr("Download")
                actionEnabled: appDialog.canAccept && !catalogStack.busy
                actionKeepAppearance: !!appDialog.app && (probe.playStoreBusy || probe.externalInstallBusy)
                cancelEnabled: !catalogStack.busy
                onCanceled: catalogStack.pop(searchPage, PageStackAction.Immediate)
                onTriggered: {
                    root.downloadStarting(appDialog.app)
                    probe.downloadPlayStoreApp(appDialog.app.packageName)
                    if (probe.playStoreBusy) {
                        root.downloadAccepted()
                        catalogStack.pop(searchPage, PageStackAction.Immediate)
                        closeAfterAcceptance.start()
                    } else root.downloadRejected()
                }
            }
            SilicaFlickable {
                objectName: "playStoreDetailsScroll"
                anchors.top: downloadAppBar.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                clip: true
                contentHeight: detailsContent.height + Theme.paddingLarge
                VerticalScrollDecorator {}
                Column {
                    id: detailsContent
                    objectName: "playStoreDetails"
                    width: parent.width
                    spacing: Theme.paddingMedium
                    BusyIndicator {
                        objectName: "playStoreDetailsProgress"
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: BusyIndicatorSize.Medium
                        running: probe.playStoreBrowsingBusy
                        visible: running
                    }
                    Label {
                        objectName: "playStoreDetailsStatus"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        visible: text.length > 0 && !probe.playStoreBrowsingBusy
                        text: probe.playStoreBrowsingStatus
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: palette.secondaryColor
                    }
                    Row {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        spacing: Theme.paddingMedium
                        Image {
                            id: detailIcon
                            property string remoteIcon: appDialog.app && appDialog.app.iconUrl
                                                        ? appDialog.app.iconUrl : ""
                            property bool iconFailed: false
                            width: Theme.iconSizeLarge
                            height: width
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            source: remoteIcon && !iconFailed ? remoteIcon : "image://theme/icon-m-file-apk"
                            onRemoteIconChanged: iconFailed = false
                            onStatusChanged: {
                                if (status === Image.Error && source.toString() !== "image://theme/icon-m-file-apk")
                                    iconFailed = true
                            }
                        }
                        Column {
                            width: Math.max(0, parent.width - detailIcon.width - parent.spacing)
                            spacing: Theme.paddingSmall
                            Label {
                                width: parent.width
                                text: appDialog.app ? appDialog.app.title : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: Theme.fontSizeMedium
                            }
                            Label {
                                width: parent.width
                                text: appDialog.app ? appDialog.app.developer : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                                font.pixelSize: Theme.fontSizeExtraSmall
                            }
                            Label {
                                width: parent.width
                                text: appDialog.app ? appDialog.app.packageName : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: palette.secondaryColor
                                font.pixelSize: Theme.fontSizeExtraSmall
                            }
                        }
                    }
                    SilicaFlickable {
                        id: screenshotsGallery
                        objectName: "playStoreScreenshots"
                        property int failedCount: 0
                        readonly property int screenshotCount: screenshotItems.count
                        x: Theme.horizontalPageMargin
                        width: Math.max(0, parent.width - 2 * x)
                        height: screenshotItems.count > failedCount
                                ? Math.min(Theme.itemSizeHuge * 2, Math.max(Theme.itemSizeLarge, root.height * 0.4)) : 0
                        contentWidth: screenshotRow.width
                        contentHeight: height
                        flickableDirection: Flickable.HorizontalFlick
                        interactive: contentWidth > width
                        clip: true
                        Row {
                            id: screenshotRow
                            height: parent.height
                            spacing: Theme.paddingSmall
                            Repeater {
                                id: screenshotItems
                                model: appDialog.app && probe.playStoreScreenshotsPackage === appDialog.app.packageName
                                       ? probe.playStoreScreenshots : []
                                delegate: Rectangle {
                                    id: screenshotCard
                                    objectName: "playStoreScreenshotCard"
                                    property bool failed: false
                                    Component.onDestruction: if (failed) screenshotsGallery.failedCount--
                                    height: screenshotsGallery.height
                                    width: screenshot.status === Image.Error ? 0
                                           : Math.min(screenshotsGallery.width,
                                                      Math.max(height * 0.4,
                                                               height * (screenshot.sourceSize.height > 0
                                                                         ? screenshot.sourceSize.width / screenshot.sourceSize.height
                                                                         : 0.56)))
                                    visible: width > 0
                                    radius: Theme.paddingSmall
                                    color: "transparent"
                                    clip: true
                                    Image {
                                        id: screenshot
                                        objectName: "playStoreScreenshotImage"
                                        anchors.fill: parent
                                        asynchronous: true
                                        fillMode: Image.PreserveAspectFit
                                        source: modelData
                                        onStatusChanged: {
                                            var isFailed = status === Image.Error
                                            if (isFailed !== screenshotCard.failed) {
                                                screenshotsGallery.failedCount += isFailed ? 1 : -1
                                                screenshotCard.failed = isFailed
                                                if (isFailed)
                                                    probe.reportPlayStoreScreenshotFailure()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Label {
                        objectName: "playStoreScreenshotsError"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        text: appDialog.app && probe.playStoreScreenshotsPackage === appDialog.app.packageName
                              ? (probe.playStoreScreenshotsError ||
                                 (screenshotsGallery.screenshotCount > 0 &&
                                  screenshotsGallery.failedCount === screenshotsGallery.screenshotCount
                                  ? qsTr("Could not load app screenshots.") : "")) : ""
                        visible: text.length > 0
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: palette.secondaryColor
                    }
                    SectionHeader { text: qsTr("About this app") }
                    Label {
                        objectName: "playStoreDescription"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        text: appDialog.app && appDialog.app.description
                              ? appDialog.app.description : qsTr("No description available.")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
