import QtQuick 2.0

Item {
    property string javascript: ""
    property string injectionPoint: ""
    onJavascriptChanged: if (parent) parent.lastInjectedScript = javascript
}
