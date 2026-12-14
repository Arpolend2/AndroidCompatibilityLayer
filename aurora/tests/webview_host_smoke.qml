import QtQuick 2.0
import ru.auroraos.WebView 1.0 as SDK
import "../../qml" as Production

Item {
    id: test
    width: 800
    height: 480
    property bool failed: false
    property var events: []
    property int lost: 0
    property var bridgeCalls: []
    property bool allowGpu: true
    property bool rejectResult: false
    property real browserDpr: 2
    property var profileReplies: []
    property var cookieRequests: []
    property var cookieResults: []
    property var inputRequests: []
    property var touchRequests: []
    property var wheelRequests: []
    property bool acceptCookies: true
    property QtObject downloadItem: QtObject {
        property string url: "https://example.test/download"
        property string originalURL: ""
        property string contentDisposition: "attachment; filename=test.txt"
        property string mimeType: "text/plain"
        property int totalBytes: 42
        property bool cancelled: false
        function cancel() { cancelled = true }
    }
    readonly property string androidUa: "Mozilla/5.0 (Linux; Android 14; Test Build/ABC; wv) AppleWebKit/537.36 (KHTML, like Gecko) Version/4.0 Chrome/123.4.5678.90 Mobile Safari/537.36"
    function open(id) { bridge.receive(9, id, JSON.stringify({userAgent: androidUa})) }
    function setNativeWebViewItem(id, browser) { return !browser || allowGpu }
    function nativeUiClosed(id) {}
    function nativeWebViewCall(id, payload) {
        bridgeCalls.push([id, payload])
        var call = JSON.parse(payload)
        if (call.kind === "navigation") return JSON.stringify({ok: true, value: call.url === "test:auth"})
        return '{"ok":true,"value":"bridge-result"}'
    }
    function nativeWebViewInput(id, command) { inputRequests.push([id, command]); return true }
    function nativeWebViewTouch(id, phase, pointer, x, y) {
        touchRequests.push([id, phase, pointer, x, y])
        return true
    }
    function nativeWebViewWheel(id, x, y, vertical, horizontal) {
        wheelRequests.push([id, x, y, vertical, horizontal])
        return true
    }
    function nativeWebViewProfileRequest(id, payload) { cookieRequests.push([id, payload]); return acceptCookies }
    function nativeWebViewProfileResult(id, payload) { cookieResults.push([id, payload]); return true }
    function nativeUiAction(id, action, value) {
        if (action === 4) lost++
        if (action === 6) profileReplies.push([id, value])
        return true
    }
    function nativeUiTextAction(id, payload) {
        var event = JSON.parse(payload)
        if (rejectResult && event.type === "javascriptResult") return false
        event.id = id
        events.push(event)
        return true
    }
    function check(ok, reason) { if (!ok) throw new Error(reason) }
    Production.AndroidWebViewHost { id: bridge; host: test }
    Timer {
        interval: 1
        running: true
        onTriggered: {
            try {
                bridge.receive(12, 41, '{"action":"getCookie","url":"https://example.test/"}')
                check(cookieRequests.length === 1 && !Object.keys(bridge.browsers).length,
                      "profile request depended on an open browser")
                open(41)
                open(42)
                var a = bridge.browsers[41], b = bridge.browsers[42]
                check(a && b && a !== b, "two distinct browsers")
                check(a.lastInjectedScript.indexOf("observeFormSubmission") >= 0,
                      "form submission diagnostics missing without Android interfaces")
                check(a.lastInjectedScript.indexOf("observePageDiagnostic") >= 0 &&
                      a.lastInjectedScript.indexOf("unhandledrejection") >= 0 &&
                      a.lastInjectedScript.indexOf("navigation.addEventListener('navigate'") >= 0 &&
                      a.lastInjectedScript.indexOf("XMLHttpRequest.prototype.send") >= 0,
                      "page interaction diagnostics missing")
                bridge.receive(10, 41, '{"action":"loadUrl","url":"https://example.test/first"}')
                check(a.startupPending && !a.url && !lost, "navigation was not queued during startup")
                SDK.PreferenceManager.isReady = true
                check(SDK.PreferenceManager.thirdPartyCookiesAllowed,
                      "third-party cookies were not enabled for the Android WebView")
                SDK.PreferenceManager.acceptUserAgent = false
                bridge.startBrowser(41)
                check(a.startupPending && !a.url && !lost, "browser was discarded before accepting its UA")
                SDK.PreferenceManager.acceptUserAgent = true
                bridge.startBrowser(41)
                bridge.startBrowser(42)
                check(!a.startupPending && a.url === "https://example.test/first" &&
                      a.navigationUserAgent === androidUa, "queued navigation lost its Android UA")
                events = []
                SDK.PreferenceManager.isReady = false
                check(SDK.DownloadHandler.downloadRequestsAllowed, "Aurora download requests were not enabled")
                bridge.receive(10, 41, '{"action":"addJavascriptInterface","name":"testBridge","methods":["ping"]}')
                check(a.lastInjectedScript.indexOf("testBridge") >= 0 &&
                      a.lastInjectedScript.indexOf("ping") >= 0, "Android interface injection script missing")
                var nativeHandler
                for (var childIndex = 0; childIndex < a.children.length; ++childIndex)
                    if (typeof a.children[childIndex].invokeAndroidBridge === "function")
                        nativeHandler = a.children[childIndex]
                check(nativeHandler, "JavaScriptHandler extension missing")
                var bridgeReply = nativeHandler.invokeAndroidBridge('{"sessionId":41}')
                check(bridgeReply.ok && bridgeReply.value === "bridge-result" &&
                      bridgeCalls.length === 1 && bridgeCalls[0][0] === 41,
                      "JavaScriptHandler did not synchronously call the Android bridge")
                bridge.receive(10, 41, '{"action":"removeJavascriptInterface","name":"testBridge"}')
                check(a.lastInjectedScript.indexOf("testBridge") < 0, "removed interface remained in future page script")
                check(a.lastInjectedScript.indexOf("observeFormSubmission") >= 0,
                      "form submission diagnostics lost on interface removal")
                bridge.receive(10, 41, '{"action":"registerWebMessagePort","port":5,"token":"port-token"}')
                check(bridge.browsers[41] === a && a.lastInjectedScript.indexOf("__aclWebMessagePorts") >= 0 &&
                      a.lastInjectedScript.indexOf("port-token") >= 0, "WebMessagePort injection missing")
                bridge.receive(10, 41, JSON.stringify({action: "postWebMessage", origin: "*",
                                                       data: "to page", ports: [{port: 5, token: "port-token"}]}))
                check(bridge.browsers[41] === a && a.lastRunScript.indexOf("to page") >= 0 &&
                      a.lastRunScript.indexOf("port-token") >= 0,
                      "WebMessage was not dispatched to the page")
                bridge.receive(10, 41, '{"action":"unregisterWebMessagePort","port":5,"token":"port-token"}')
                check(bridge.browsers[41] === a, "WebMessagePort removal discarded browser")
                bridge.receive(10, 41, JSON.stringify({action: "addWebMessageListener", name: "youtubewebview",
                                                       rules: ["https://consent.youtube.com", "https://*.youtube.com"]}))
                check(a.listenerScript.indexOf("youtubewebview") >= 0 &&
                      a.listenerScript.indexOf("kind:'webMessageListener'") >= 0 &&
                      a.lastInjectedScript.indexOf("youtubewebview") >= 0 &&
                      a.lastRunScript.indexOf("youtubewebview") >= 0, "WebMessageListener injection missing")
                bridge.receive(10, 41, '{"action":"replyWebMessageListener","name":"youtubewebview","data":"ack"}')
                check(a.lastRunScript.indexOf("__aclReceiveListenerMessage") >= 0 &&
                      a.lastRunScript.indexOf("ack") >= 0, "WebMessageListener reply missing")
                bridge.receive(10, 41, '{"action":"removeWebMessageListener","name":"youtubewebview"}')
                check(a.listenerScript === "" && a.lastInjectedScript.indexOf("youtubewebview") < 0,
                      "removed WebMessageListener remained in future page script")
                var listenerRun = a.lastRunScript
                bridge.receive(10, 41, '{"action":"replyWebMessageListener","name":"youtubewebview","data":"late"}')
                check(a.lastRunScript === listenerRun, "reply delivered to removed WebMessageListener")
                bridge.receive(10, 41, '{"action":"readProfile"}')
                check(!profileReplies.length, "uninitialized preferences returned as effective")
                SDK.PreferenceManager.isReady = true
                SDK.PreferenceManager.javascriptEnabled = false
                SDK.PreferenceManager.thirdPartyCookiesAllowed = false
                check(SDK.PreferenceManager.thirdPartyCookiesAllowed,
                      "third-party cookie policy was not kept enabled")
                bridge.receive(10, 42, '{"action":"readProfile"}')
                check(JSON.stringify(profileReplies) === "[[41,7],[42,6]]", "profile read was stale or misrouted")
                bridge.receive(10, 41, '{"action":"evaluateJavaScript","script":"1","callbackId":7}')
                bridge.receive(10, 41, '{"action":"clearCache"}')
                check(SDK.BrowsingDataManager.cacheClearCount === 1 &&
                      !SDK.BrowsingDataManager.lastSiteData && SDK.BrowsingDataManager.lastHttpCache,
                      "cache clear targeted the wrong data")
                bridge.receive(10, 41, '{"action":"pause"}')
                check(a.renderStopped, "pause did not stop rendering")
                bridge.receive(10, 41, '{"action":"resume"}')
                check(!a.renderStopped, "resume did not restart rendering")
                a.parent = test
                check(a.width === 800 && a.height === 480 && a.dpr === 2, "landscape")
                test.width = 480
                test.height = 800
                check(a.renderRect.width === 480 && a.renderRect.height === 800, "portrait")
                function touchEvent(phase, points) {
                    bridge.receive(10, 41, JSON.stringify({action: "touch", phase: phase, points: points}))
                }
                touchEvent("begin", [{id: 5, x: 10, y: 7}])
                check(JSON.stringify(touchRequests) === '[[41,"press",5,10,7]]', "touch begin was not delivered")
                touchEvent("press", [{id: 9, x: 1, y: 12}])
                touchEvent("move", [{id: 9, x: 6, y: 2}, {id: 5, x: -1, y: 11}])
                touchEvent("release", [{id: 9, x: 500, y: 10}])
                touchEvent("cancel", [])
                touchEvent("invalid", [])
                check(JSON.stringify(touchRequests) ===
                      '[[41,"press",5,10,7],[41,"press",9,1,12],[41,"move",9,6,2],[41,"move",5,-1,11],[41,"release",9,500,10],[41,"cancel",5,-1,11]]',
                      "multi-touch: " + JSON.stringify(touchRequests))
                bridge.receive(10, 41, '{"action":"wheel","x":10,"y":7,"vertical":-0.5,"horizontal":0.25}')
                check(JSON.stringify(wheelRequests) === '[[41,10,7,-0.5,0.25]]',
                      "wheel event or one of its axes was not routed to the browser")
                var scriptCallsBeforeRemount = a.scriptCalls
                a.parent = a.parking
                a.parent = test
                check(a.scriptCalls === scriptCallsBeforeRemount && b.scriptCalls === 0, "remount replayed a command")
                a.success("one")
                check(events[0].id === 41 && events[0].result === '"one"', "result encoding")
                rejectResult = true
                bridge.receive(10, 42, '{"action":"evaluateJavaScript","script":"2","callbackId":8}')
                b.success(2)
                check(events[1].type === "javascriptError" && events[1].callbackId === 8 &&
                      events[1].id === 42 && !lost, "undeliverable result")
                bridge.receive(10, 42, '{"action":"loadUrl","url":"file:///local"}')
                check(events[2].type === "loadError" && !b.url && !lost, "disallowed direct navigation")
                var filter
                for (var i = 0; i < b.children.length; ++i)
                    if (typeof b.children[i].beforeUrlLoad === "function") filter = b.children[i]
                check(filter && !filter.nativeSchemeHandling &&
                      !filter.beforeUrlLoad({scheme: "file", url: "file:///local"}, false, true) &&
                      filter.beforeUrlLoad({scheme: "https", host: "example.org", url: "https://example.org/"}, false, true),
                      "redirect scheme filter")
                check(!filter.beforeUrlLoad({scheme: "test", url: "test:auth"}, true, false) &&
                      JSON.parse(bridgeCalls[bridgeCalls.length - 1][1]).url === "test:auth",
                      "application did not receive custom-scheme navigation")
                check(!filter.beforeUrlLoad({scheme: "test", url: "test:other"}, true, false),
                      "unsupported scheme was accepted when Android did not intercept it")
                var bHandler
                for (var h = 0; h < b.children.length; ++h)
                    if (typeof b.children[h].observeFormSubmission === "function") bHandler = b.children[h]
                check(bHandler, "form submission handler missing")
                bHandler.observeFormSubmission(JSON.stringify({method: "post"}))
                check(!filter.beforeUrlLoad({scheme: "test", url: "test:auth"}, true, false) &&
                      JSON.parse(bridgeCalls[bridgeCalls.length - 1][1]).url === "test:auth",
                      "form POST changed the Android navigation callback")
                bHandler.observePageDiagnostic(JSON.stringify({type: "observer-ready"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "click"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "request-error", source: "fetch", status: 0}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "request-error", source: "xmlhttprequest", status: 503}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "script-error"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "promise-rejected"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "resource-error"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "resource-observer-unavailable"}))
                bHandler.observePageDiagnostic('{"type":"request-error","source":"bad","status":999}')
                var budget = b.traceBudget
                bHandler.observePageDiagnostic(JSON.stringify({type: "trace", text: "navigate type=push\nforged"}))
                bHandler.observePageDiagnostic(JSON.stringify({type: "trace", text: 42}))
                check(b.traceBudget === budget - 1, "page trace was not rate-limited or validated")
                check(b.safeUrl("https://consent.youtube.com/save?continue=secret#x") ===
                      "https://consent.youtube.com/save?~" && b.safeUrl("data:text/html,secret") === "data:" &&
                      b.safeUrl("javascript:alert(1)") === "javascript:", "diagnostic URL leaked private parts")
                b.tracePopup("tab", {url: "https://example.org/?q", isUserGesture: true, webViewId: 7})
                b.tracePopup("popup", null)
                acceptCookies = false
                bridge.receive(12, 41, '{"action":"getCookie","url":"https://example.test/"}')
                check(cookieResults.length === 1 && !lost && bridge.browsers[41],
                      "failed profile request closed the browser with the same ID")
                b.rendererTerminated()
                b.rendererTerminated()
                check(lost === 1 && !b.eventHost, "renderer failure delivered more than once")
                bridge.clear()
                open(41)
                a.success("late")
                check(events.length === 3 && bridge.browsers[41] !== a && !bridge.browsers[42],
                      "callback crossed a host restart")
                SDK.DownloadHandler.downloadRequested(downloadItem)
                check(downloadItem.cancelled && events[events.length - 1].type === "download" &&
                      events[events.length - 1].url === downloadItem.url, "download was not routed to Android")
                allowGpu = false
                open(43)
                check(lost === 2 && !bridge.browsers[43] && bridge.browsers[41], "GPU admission")
                bridge.receive(11, 41, "")
                check(!bridge.browsers[41], "close")
                allowGpu = true
                open(44)
                var encoded = "data:text/html;base64,PGgxPkE8L2gxPg=="
                bridge.receive(10, 44, JSON.stringify({action: "loadUrl", url: encoded}))
                check(bridge.browsers[44].url === encoded && bridge.browsers[44].navigationUserAgent === androidUa,
                      "first navigation lost its Android UA or opaque HTML encoding")
                bridge.receive(10, 44, '{"action":"loadUrl","url":"data:image/svg+xml,test"}')
                check(bridge.browsers[44].url === "data:image/svg+xml,test" &&
                      events[events.length - 1].type !== "loadError", "data URL navigation was rejected")
                open(45)
                var custom = androidUa + " Example/1.0"
                bridge.receive(10, 44, JSON.stringify({action: "userAgent", value: custom}))
                bridge.receive(10, 44, '{"action":"loadUrl","url":"https://example.test/custom"}')
                check(bridge.browsers[44].navigationUserAgent === custom && bridge.browsers[45].userAgent === androidUa,
                      "UA override crossed browsers")
                bridge.receive(10, 44, JSON.stringify({action: "userAgent", value: androidUa}))
                bridge.receive(10, 44, '{"action":"loadUrl","url":"https://example.test/reset"}')
                check(bridge.browsers[44].navigationUserAgent === androidUa, "reset exposed native UA on navigation")
                var active = bridge.browsers[44]
                var activeFilter
                for (var entry = 0; entry < active.children.length; ++entry)
                    if (typeof active.children[entry].beforeUrlLoad === "function") activeFilter = active.children[entry]
                var previousCalls = bridgeCalls.length
                check(activeFilter.beforeUrlLoad({scheme: "https", host: "example.test", url: "https://example.test/reset"},
                                                 false, false) && bridgeCalls.length === previousCalls,
                      "explicit loadUrl was incorrectly passed to shouldOverrideUrlLoading")
                bridge.receive(10, 44, '{"action":"find","text":"example","forward":true,"next":false}')
                check(JSON.stringify(active.lastFind) === '["example",true,false,false]', "find arguments")
                active.webViewImpl.findResultAvailable(1, 3, Qt.rect(0, 0, 0, 0), 2, true)
                check(events[events.length - 1].type === "findResult" && events[events.length - 1].ordinal === 1,
                      "find ordinal is not Android zero-based")
                bridge.receive(10, 44, '{"action":"clearMatches"}')
                check(active.findCleared && events[events.length - 1].count === 0, "find cleanup")
                bridge.receive(10, 44, '{"action":"input","operation":"keyboard","visible":true}')
                check(inputRequests.length === 1 && inputRequests[0][0] === 44, "native input routing")
                bridge.receive(11, 44, "")
                bridge.receive(11, 45, "")
                SDK.PreferenceManager.isReady = false
                open(46)
                bridge.receive(10, 46, '{"action":"loadUrl","url":"https://example.test/closed"}')
                bridge.receive(11, 46, "")
                check(!bridge.browsers[46] && lost === 2, "closing a pending browser failed")
                open(47)
                bridge.browsers[47].startupDeadline = Date.now() - 1
                bridge.startBrowser(47)
                check(!bridge.browsers[47] && lost === 3, "startup timeout did not fail the session")
            } catch (error) {
                console.error("WebView host:", error.message)
                test.failed = true
            }
            Qt.quit()
        }
    }
}
