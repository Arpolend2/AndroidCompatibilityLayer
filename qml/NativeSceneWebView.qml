import QtQuick 2.0
import ru.auroraos.WebView 1.0

WebView {
    id: browser
    objectName: "nativeSceneWebView"
    property int requestId: 0
    property Item parking
    property var eventHost: null
    property var pressed: ({})
    property bool startupPending: false
    property string startupUserAgent: ""
    property double startupDeadline: 0
    property var startupCommands: []
    property int startupBytes: 0
    property bool waitingForProfile: false
    property string appNavigation: ""
    property bool finding: false
    property bool posting: false
    readonly property bool profileReady: PreferenceManager.isReady
    onProfileReadyChanged: if (profileReady && waitingForProfile) reportProfile()
    Component.onCompleted: {
        // Aurora declines every download unless requests are allowed; each one is handed to Android.
        if (typeof DownloadHandler !== "undefined" && !DownloadHandler.downloadRequestsAllowed)
            DownloadHandler.downloadRequestsAllowed = true
    }
    anchors.fill: parent
    dpr: parent && parent !== parking ? parent.browserDpr : 1
    renderRect: Qt.rect(0, 0, width, height)

    Timer {
        interval: 200
        repeat: true
        running: browser.startupPending
        onTriggered: browser.parking.startBrowser(browser.requestId)
    }

    // PreviewSurface gives Android first hit-test, including views drawn above this one.
    TouchInput { enabled: true; visible: false }
    KeyboardInput { enabled: true }
    Connections {
        target: browser.eventHost && typeof browser.eventHost.nativeWebViewInputSourceFor === "function"
                ? browser.eventHost.nativeWebViewInputSourceFor(browser.requestId) : null
        onShowKeyboard: browser.eventHost.nativeWebViewInputState(browser.requestId, true)
        onHideKeyboard: browser.eventHost.nativeWebViewInputState(browser.requestId, false)
        onKeyboardTextChanged: browser.eventHost.nativeWebViewInputRefresh(browser.requestId)
        onKeyboardCursorPositionChanged: browser.eventHost.nativeWebViewInputRefresh(browser.requestId)
    }
    Connections {
        target: typeof browser.webViewImpl !== "undefined" ? browser.webViewImpl : null
        onFindResultAvailable: if (browser.finding)
            browser.report("findResult", {count: Math.max(0, count),
                                           ordinal: Math.max(0, activeMatchOrdinal - 1), complete: finalUpdate})
    }
    TextSelection { enabled: true }
    JavaScriptString {
        javascript: browser.interfaceScript
        // Qt 5.6 validates enum literals by key name; the numeric value makes the component fail to load.
        injectionPoint: "ON_MAIN_FRAME_DOCUMENT_AVAILABLE"
    }
    Connections {
        target: typeof DownloadHandler !== "undefined" ? DownloadHandler : null
        onDownloadRequested: browser.handleDownload(downloadItem)
    }
    JavaScriptHandler {
        function invokeAndroidBridge(data) {
            return browser.dispatchJavascriptInterface(data)
        }
    }
    LoadRequestExtension {
        enabled: true
        nativeSchemeHandling: false
        function beforeUrlLoad(address, userGesture, isRedirect) {
            if (!address) return false
            if (address.scheme === "file") return false
            var web = (address.scheme === "http" || address.scheme === "https") && !!address.host
            // The generated page of an Android postUrl() submits exactly one form to the app's URL.
            if (browser.posting && web && !isRedirect) return true
            if (!isRedirect && !userGesture && browser.appNavigation === address.url) {
                browser.appNavigation = ""
                return web || address.url === "about:blank" || address.scheme === "data"
            }
            var allowed = web || address.url === "about:blank" ||
                    (address.scheme === "data" && /^data:text\/html[;,]/i.test(address.url))
            var response = browser.dispatchJavascriptInterface(JSON.stringify({
                kind: "navigation", sessionId: browser.requestId, url: address.url,
                gesture: !!userGesture, redirect: !!isRedirect
            }))
            if (!response.ok || typeof response.value !== "boolean") {
                console.warn("Native WebView: navigation callback unavailable")
                return false
            }
            return allowed && !response.value
        }
    }

    function failSession() {
        var host = eventHost
        eventHost = null
        if (host && !host.nativeUiAction(requestId, 4, 0))
            console.warn("Native WebView: failure not delivered")
    }

    function reportProfile() {
        waitingForProfile = !profileReady
        if (waitingForProfile || !eventHost) return
        var flags = (PreferenceManager.javascriptEnabled ? 1 : 0) |
                    (PreferenceManager.imageLoadingEnabled ? 2 : 0) |
                    (PreferenceManager.thirdPartyCookiesAllowed ? 4 : 0)
        if (!eventHost.nativeUiAction(requestId, 6, flags))
            console.warn("Native WebView: system profile unavailable")
    }

    function report(type, fields) {
        if (!eventHost) return
        fields.type = type
        if (eventHost.nativeUiTextAction(requestId, JSON.stringify(fields))) return
        console.warn("Native WebView: event not delivered")
        // A result may exceed the transport limit; complete just its callback with null.
        if (type === "javascriptResult" && eventHost &&
                eventHost.nativeUiTextAction(requestId, JSON.stringify({type: "javascriptError",
                                                                       callbackId: fields.callbackId}))) return
        failSession()
    }

    function handleDownload(item) {
        if (!eventHost || !item || !parking || typeof parking.downloadTarget !== "function" ||
                parking.downloadTarget() !== browser) return
        var address = String(item.url || item.originalURL || "")
        var length = typeof item.totalBytes === "number" && item.totalBytes >= 0 ? item.totalBytes : -1
        // Android apps download through their own DownloadListener; Aurora must not save a copy.
        item.cancel()
        if (!address.length || /^file:/i.test(address)) {
            console.warn("Native WebView: download ignored; unsupported URL")
            return
        }
        report("download", {url: address, userAgent: String(userAgent || ""),
                            contentDisposition: String(item.contentDisposition || ""),
                            mimeType: String(item.mimeType || ""), contentLength: length})
    }

    function postingEvent() {
        if (!posting) return false
        if (!/^https?:/i.test(String(url))) return true
        posting = false
        report("loadStart", {url: String(url)})
        return false
    }

    function postForm(target, fields) {
        if (typeof target !== "string" || !/^https?:\/\/[^\/?#]/i.test(target) || !Array.isArray(fields))
            return false
        for (var i = 0; i < fields.length; ++i) {
            var field = fields[i]
            if (!Array.isArray(field) || field.length !== 2 || typeof field[0] !== "string" ||
                    typeof field[1] !== "string") return false
        }
        if (!PreferenceManager.javascriptEnabled) {
            console.warn("Native WebView: POST requires JavaScript")
            report("loadError", {url: target, code: -1})
            return true
        }
        var data = JSON.stringify({action: target, fields: fields})
                .replace(/</g, "\\u003c").replace(/\u2028/g, "\\u2028").replace(/\u2029/g, "\\u2029")
        posting = true
        appNavigation = "about:blank"
        loadHtml("<!doctype html><meta charset=utf-8><body><script>(function(){var d=" + data + ";"
                 + "var f=document.createElement('form');f.method='post';f.action=d.action;"
                 + "f.enctype='application/x-www-form-urlencoded';f.acceptCharset='UTF-8';"
                 + "for(var i=0;i<d.fields.length;++i){var e=document.createElement('input');"
                 + "e.type='hidden';e.name=d.fields[i][0];e.value=d.fields[i][1];f.appendChild(e);}"
                 + "document.body.appendChild(f);f.submit();})();</script></body>")
        return true
    }
    property var javascriptInterfaces: ({})
    property var javascriptWebMessagePorts: ({})
    property string interfaceScript: ""

    function rebuildInterfaceScript() {
        var source = "(function(){"
        var names = Object.keys(javascriptInterfaces).sort()
        var ports = Object.keys(javascriptWebMessagePorts).sort()
        if (ports.length) {
            source += "var ports=window.__aclWebMessagePorts||(window.__aclWebMessagePorts={});"
            source += "window.__aclReceiveWebMessage=window.__aclReceiveWebMessage||function(id,token,data){"
                    + "var p=ports[id];if(!p||p.token!==token)return false;"
                    + "var e=new Event('message');Object.defineProperties(e,{data:{value:data},"
                    + "origin:{value:location.origin},source:{value:window},ports:{value:[]}});"
                    + "if(typeof p.onmessage==='function')p.onmessage.call(p,e);"
                    + "for(var i=0;i<p.listeners.length;++i)p.listeners[i].call(p,e);return true;};"
            for (var k = 0; k < ports.length; ++k) {
                var portId = Number(ports[k])
                var token = JSON.stringify(javascriptWebMessagePorts[ports[k]])
                source += "(function(id,token){var old=ports[id];if(old&&old.token===token)return;"
                        + "var p={token:token,onmessage:null,listeners:[],start:function(){},"
                        + "postMessage:function(data){executeNative('invokeAndroidBridge',JSON.stringify({"
                        + "sessionId:" + requestId + ",kind:'webMessage',port:id,token:token,"
                        + "data:data==null?null:String(data)}));},"
                        + "close:function(){if(ports[id]===p)delete ports[id];},"
                        + "addEventListener:function(type,fn){if(type==='message'&&typeof fn==='function')p.listeners.push(fn);},"
                        + "removeEventListener:function(type,fn){if(type!=='message')return;"
                        + "var i=p.listeners.indexOf(fn);if(i>=0)p.listeners.splice(i,1);}};ports[id]=p;})("
                        + portId + "," + token + ");"
            }
        }
        for (var i = 0; i < names.length; ++i) {
            var name = names[i]
            var bridgeName = JSON.stringify(name)
            source += "var bridge=Object.create(null);"
            var methods = javascriptInterfaces[name]
            for (var j = 0; j < methods.length; ++j) {
                var method = methods[j]
                var methodLiteral = JSON.stringify(method)
                var request = JSON.stringify({sessionId: requestId, name: name, method: method})
                source += "Object.defineProperty(bridge," + methodLiteral + ",{enumerable:true,value:function(){"
                        + "var call=JSON.parse(" + JSON.stringify(request) + ");"
                        + "call.args=Array.prototype.slice.call(arguments);"
                        + "var result=executeNative('invokeAndroidBridge',JSON.stringify(call));"
                        + "if(!result||!result.ok)throw new Error('Android WebView interface call failed');"
                        + "return result.value;}});"
            }
            source += "Object.defineProperty(window," + bridgeName
                    + ",{value:bridge,writable:false,configurable:true});"
        }
        source += "})();"
        interfaceScript = names.length || ports.length ? source : ""
    }

    function dispatchJavascriptInterface(data) {
        if (!eventHost || typeof eventHost.nativeWebViewCall !== "function" || typeof data !== "string")
            return {ok: false}
        try {
            if (JSON.parse(data).sessionId !== requestId) return {ok: false}
        } catch (error) {
            console.warn("Native WebView: invalid bridge request")
            return {ok: false}
        }
        var response = eventHost.nativeWebViewCall(requestId, data)
        if (typeof response !== "string" || !response.length) return {ok: false}
        try {
            return JSON.parse(response)
        } catch (error) {
            console.warn("Native WebView: invalid JavaScript bridge response")
            return {ok: false}
        }
    }

    function cancelTouches() {
        var delivered = true
        for (var id in pressed) {
            var point = pressed[id]
            if (!eventHost || typeof eventHost.nativeWebViewTouch !== "function" ||
                    !eventHost.nativeWebViewTouch(requestId, "cancel", Number(id), point.x, point.y))
                delivered = false
        }
        pressed = ({})
        return delivered
    }

    function deliverTouch(phase, points) {
        if (!Array.isArray(points)) return false
        if (phase === "cancel") {
            return cancelTouches()
        }
        if (phase !== "begin" && phase !== "press" && phase !== "move" && phase !== "release") return false
        if (!points.length || points.length > 32 || (phase !== "move" && points.length !== 1)) return false
        if (phase === "begin" && !cancelTouches()) return false
        var ids = {}
        for (var i = 0; i < points.length; ++i) {
            var p = points[i]
            if (!p || typeof p.id !== "number" || p.id !== Math.floor(p.id) || p.id < 0 || p.id > 31 ||
                    ids[p.id] || typeof p.x !== "number" || !isFinite(p.x) ||
                    typeof p.y !== "number" || !isFinite(p.y)) return false
            if (!!pressed[p.id] !== (phase === "move" || phase === "release")) return false
            ids[p.id] = true
        }
        for (var j = 0; j < points.length; ++j) {
            var point = points[j]
            var nativePhase = phase === "begin" || phase === "press" ? "press" : phase
            if (!eventHost || typeof eventHost.nativeWebViewTouch !== "function" ||
                    !eventHost.nativeWebViewTouch(requestId, nativePhase, point.id, point.x, point.y))
                return false
            if (phase === "release") {
                delete pressed[point.id]
            } else {
                pressed[point.id] = point
            }
        }
        return true
    }

    function applyCommand(command) {
        switch (command.action) {
        case "readProfile": reportProfile(); break
        case "loadUrl":
            if (typeof command.url !== "string") return false
            posting = false
            if (!/^https?:\/\//i.test(command.url) && command.url !== "about:blank" &&
                    !/^data:/i.test(command.url)) {
                report("loadError", {url: command.url, code: -301})
                break
            }
            appNavigation = command.url
            if (url === command.url) reload()
            else url = command.url
            break
        case "loadHtml":
            if (typeof command.html !== "string" || command.baseUrl) return false
            posting = false
            appNavigation = "about:blank"
            loadHtml(command.html)
            break
        case "postUrl": return postForm(command.url, command.fields)
        case "clearCache":
            if (typeof BrowsingDataManager !== "undefined" && BrowsingDataManager.ready)
                BrowsingDataManager.clearOverallBrowsingData(false, true)
            else console.warn("Native WebView: cache clearing unavailable")
            break
        case "evaluateJavaScript":
            if (typeof command.script !== "string" || typeof command.callbackId !== "number" ||
                    command.callbackId !== Math.floor(command.callbackId) ||
                    command.callbackId < 0 || command.callbackId > 2147483647) return false
            var token = command.callbackId
            runJavaScript(command.script, function(value) {
                if (!token || !browser.eventHost) return
                var result
                try {
                    result = JSON.stringify(value)
                } catch (error) {
                    browser.report("javascriptError", {callbackId: token})
                    return
                }
                browser.report("javascriptResult", {callbackId: token, result: result || "null"})
            }, function() {
                if (token) browser.report("javascriptError", {callbackId: token})
            })
            break
        case "back": posting = false; goBack(); break
        case "forward": posting = false; goForward(); break
        case "reload": posting = false; appNavigation = url; reload(); break
        case "stop": posting = false; stopLoad(); break
        case "pause": stopRender(); break
        case "resume": startRender(); break
        case "input":
            if (!eventHost || typeof eventHost.nativeWebViewInput !== "function") return false
            if (!eventHost.nativeWebViewInput(requestId, command))
                report("inputError", {generation: typeof command.generation === "number" ? command.generation : 0})
            break
        case "find":
            if (typeof command.text !== "string" || typeof command.forward !== "boolean" ||
                    typeof command.next !== "boolean") return false
            finding = command.text.length > 0
            if (finding) webViewImpl.find(command.text, command.forward, false, command.next)
            else {
                webViewImpl.stopFinding(true)
                report("findResult", {count: 0, ordinal: 0, complete: true})
            }
            break
        case "clearMatches":
            finding = false
            webViewImpl.stopFinding(true)
            report("findResult", {count: 0, ordinal: 0, complete: true})
            break
        case "addJavascriptInterface":
            if (typeof command.name !== "string" || !command.name.length ||
                    !Array.isArray(command.methods)) return false
            var methodNames = []
            for (var methodIndex = 0; methodIndex < command.methods.length; ++methodIndex) {
                if (typeof command.methods[methodIndex] !== "string" || !command.methods[methodIndex].length)
                    return false
                if (methodNames.indexOf(command.methods[methodIndex]) < 0)
                    methodNames.push(command.methods[methodIndex])
            }
            javascriptInterfaces[command.name] = methodNames
            rebuildInterfaceScript()
            break
        case "removeJavascriptInterface":
            if (typeof command.name !== "string" || !command.name.length) return false
            delete javascriptInterfaces[command.name]
            rebuildInterfaceScript()
            break
        case "registerWebMessagePort":
            if (typeof command.port !== "number" || command.port <= 0 ||
                    typeof command.token !== "string" || !command.token.length) return false
            javascriptWebMessagePorts[command.port] = command.token
            rebuildInterfaceScript()
            if (interfaceScript) runJavaScript(interfaceScript)
            break
        case "unregisterWebMessagePort":
            if (typeof command.port !== "number" || typeof command.token !== "string") return false
            if (javascriptWebMessagePorts[command.port] === command.token)
                delete javascriptWebMessagePorts[command.port]
            rebuildInterfaceScript()
            break
        case "postWebMessage":
            if (typeof command.origin !== "string" || !Array.isArray(command.ports) ||
                    (command.data !== null && typeof command.data !== "string")) return false
            for (var portIndex = 0; portIndex < command.ports.length; ++portIndex) {
                var entry = command.ports[portIndex]
                if (!entry || typeof entry.port !== "number" ||
                        javascriptWebMessagePorts[entry.port] !== entry.token) return false
            }
            var message = JSON.stringify({origin: command.origin, data: command.data, ports: command.ports})
            runJavaScript("(function(m){if(m.origin!=='*'&&m.origin!==location.origin)return;"
                    + "var transferred=[];for(var i=0;i<m.ports.length;++i)"
                    + "transferred.push(window.__aclWebMessagePorts[m.ports[i].port]);"
                    + "var e=new Event('message');Object.defineProperties(e,{data:{value:m.data},"
                    + "origin:{value:m.origin==='*'?'null':m.origin},source:{value:null},ports:{value:transferred}});"
                    + "window.dispatchEvent(e);})(" + message + ")")
            break
        case "postWebMessagePort":
            if (typeof command.port !== "number" || typeof command.token !== "string" ||
                    (command.data !== null && typeof command.data !== "string")) return false
            runJavaScript("if(window.__aclReceiveWebMessage)window.__aclReceiveWebMessage("
                    + command.port + "," + JSON.stringify(command.token) + ","
                    + JSON.stringify(command.data) + ")")
            break
        case "userAgent":
            if (typeof command.value !== "string" || !command.value.length) return false
            userAgent = command.value
            if (userAgent !== command.value) {
                console.warn("Native WebView: User-Agent rejected")
                return false
            }
            break
        case "touch":
            if (!deliverTouch(command.phase, command.points))
                console.warn("Native WebView: touch ignored")
            break
        default: return false
        }
        return true
    }

    onUrlChanged: if (!postingEvent()) report("urlChanged", {url: url, back: canGoBack(), forward: canGoForward()})
    onTitleChanged: if (!postingEvent()) report("titleChanged", {title: title})
    onLoadStart: {
        appNavigation = ""
        if (posting) postingEvent()
        else report("loadStart", {url: browser.url})
    }
    onLoadingProgressChanged: if (!postingEvent()) report("progress", {progress: progress})
    onLoadFinished: if (!postingEvent()) report("loadFinished", {url: browser.url, statusCode: httpStatusCode,
                                                                back: canGoBack(), forward: canGoForward()})
    onLoadError: { posting = false; report("loadError", {url: url, code: errorCode}) }
    onRendererTerminated: failSession()
}
