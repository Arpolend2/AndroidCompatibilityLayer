pragma Singleton
import QtQuick 2.0

QtObject {
    property bool downloadRequestsAllowed: false
    signal downloadRequested(var downloadItem)
}
