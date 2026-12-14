import QtQuick 2.0
import ru.auroraos.WebView 1.0 as SDK

Item {
    id: mock
    property string url: ""
    property string title: ""
    property string userAgent: ""
    onUserAgentChanged: if (!SDK.PreferenceManager.acceptUserAgent && userAgent) userAgent = ""
    property string navigationUserAgent: ""
    onUrlChanged: navigationUserAgent = userAgent
    property real dpr: 1
    property rect renderRect
    property int scriptCalls: 0
    property bool renderStopped: false
    property string lastInjectedScript: ""
    property string lastRunScript: ""
    property var success
    property var lastFind: []
    property bool findCleared: false
    property QtObject webViewImpl: QtObject {
        signal findResultAvailable(int identifier, int count, rect selectionRect, int activeMatchOrdinal, bool finalUpdate)
        function find(text, forward, matchCase, next) { mock.lastFind = [text, forward, matchCase, next] }
        function stopFinding(clear) { mock.findCleared = clear }
    }
    property bool loading: false
    signal documentAvailable()
    signal loadingProgressChanged(real progress)
    signal loadStart()
    signal loadFinished(int httpStatusCode)
    signal loadError(string url, int errorCode)
    signal rendererTerminated()
    function canGoBack() { return false }
    function canGoForward() { return false }
    function stopLoad() {}
    function stopRender() { renderStopped = true }
    function startRender() { renderStopped = false }
    function runJavaScript(script, callback, error) {
        // Aurora's Q_INVOKABLE has no default arguments: QML throws when either callback is missing.
        if (arguments.length !== 3) throw new Error("Insufficient arguments")
        ++scriptCalls
        lastRunScript = script
        success = callback
    }
}
