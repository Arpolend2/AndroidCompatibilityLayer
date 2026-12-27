import QtQuick 2.0
import Nemo.Notifications 1.0
import "ErrorNotices.js" as ErrorNotices

Item {
    id: root
    objectName: "errorNotice"
    property string text: ""
    property string lastPublished: ""
    visible: false
    width: 0
    height: 0

    function show(message) {
        var body = (message || "").trim()
        if (!body.length || !ErrorNotices.claim(body, Date.now()))
            return
        lastPublished = body
        notification.body = body
        notification.previewBody = body
        notification.replacesId = 0
        notification.publish()
    }

    // Errors already present when a page opens were reported when they occurred.
    onTextChanged: publishTimer.restart()

    // Coalesce bindings that briefly pass through several values in one update.
    Timer {
        id: publishTimer
        interval: 100
        onTriggered: root.show(root.text)
    }
    Notification {
        id: notification
        appName: qsTr("Android App Manager")
        appIcon: "ru.androidcompatibilitylayer.appmanager"
        summary: qsTr("Error")
        previewSummary: summary
    }
}
