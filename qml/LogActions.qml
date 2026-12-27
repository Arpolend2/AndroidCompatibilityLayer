import QtQuick 2.0
import Sailfish.Silica 1.0

Column {
    id: root
    objectName: "logActions"
    signal openYandexFormRequested()
    signal logSaved(string result)
    property string logText: ""
    property bool logAvailable: false
    property string message: ""
    property string lastError: ""
    readonly property bool canAct: logAvailable && logText.length > 0
    spacing: Theme.paddingMedium

    function showError(error) {
        message = ""
        lastError = error
        errorNotice.show(error)
    }

    function copyLog() {
        if (!canAct) return
        var report = probe.diagnosticReport()
        Clipboard.text = report
        if (report.length > 0 && Clipboard.text === report)
            message = qsTr("Copied to clipboard.")
        else
            showError(qsTr("Could not copy to clipboard."))
    }

    function shareLog() {
        if (!canAct) return
        message = ""
        lastError = ""
        if (shareLoader.status === Loader.Ready)
            shareLoader.item.share(probe.diagnosticReport())
        else
            shareLoader.source = "LogShareAction.qml"
    }

    function saveLog() {
        if (!canAct) return
        var result = probe.saveCoreLog()
        if (typeof probe.lastLogSaveFailed === "function" && probe.lastLogSaveFailed()) {
            showError(result)
        } else {
            lastError = ""
            message = ""
            logSaved(result)
        }
    }

    function openYandexForm() {
        var error = probe.openYandexLogForm()
        if (error.length === 0) {
            message = ""
            lastError = ""
            openYandexFormRequested()
        } else {
            showError(error)
        }
    }

    ErrorNotice { id: errorNotice }

    Label {
        objectName: "logActionMessage"
        x: Theme.horizontalPageMargin
        width: parent.width - 2 * x
        visible: text.length > 0
        text: root.message
        color: palette.secondaryColor
        wrapMode: Text.Wrap
    }

    Loader {
        id: shareLoader
        onLoaded: {
            if (root.logAvailable && root.logText.length > 0)
                item.share(probe.diagnosticReport())
        }
        onStatusChanged: {
            if (status === Loader.Error)
                root.showError(qsTr("Sharing is unavailable."))
        }
    }
}
