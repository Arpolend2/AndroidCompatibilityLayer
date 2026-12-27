import QtQuick 2.0

Item {
    id: parking
    visible: false
    property var host
    property bool directTouchInput: false
    property var browsers: ({})
    property var factory: null

    function discard(id) {
        var browser = browsers[id]
        if (!browser) return
        delete browsers[id]
        browser.eventHost = null
        host.setNativeWebViewItem(id, null)
        browser.destroy()
    }

    function fail(id) {
        console.warn("Native WebView: request failed")
        if (!host.nativeUiAction(id, 4, 0)) console.warn("Native WebView: failure not delivered")
        discard(id)
    }

    function startBrowser(id) {
        var browser = browsers[id]
        if (!browser || !browser.startupPending) return
        if (Date.now() >= browser.startupDeadline) {
            console.warn("Native WebView: startup timed out")
            fail(id)
            return
        }
        if (!browser.profileReady) return
        browser.userAgent = browser.startupUserAgent
        if (browser.userAgent !== browser.startupUserAgent) return
        if (!host.setNativeWebViewItem(id, browser)) {
            fail(id)
            return
        }
        browser.startupPending = false
        browser.eventHost = host
        console.info("Native WebView: Android User-Agent selected")
        console.info("Native WebView: startup ready")
        var pending = browser.startupCommands
        browser.startupCommands = []
        browser.startupBytes = 0
        for (var i = 0; i < pending.length; ++i) {
            try {
                if (browser.applyCommand(pending[i])) continue
            } catch (error) {
                console.warn("Native WebView: invalid command")
            }
            fail(id)
            return
        }
    }

    function downloadTarget() {
        // Aurora's DownloadHandler is global; prefer the shown, then loading, then newest browser.
        var best = null
        var bestScore = -1
        var bestId = -1
        for (var key in browsers) {
            var browser = browsers[key]
            if (!browser || !browser.eventHost) continue
            var score = (browser.parent !== parking ? 2 : 0) + (browser.loading ? 1 : 0)
            var id = Number(key)
            if (score > bestScore || (score === bestScore && id > bestId)) {
                best = browser
                bestScore = score
                bestId = id
            }
        }
        return best
    }

    function receive(operation, id, payload) {
        if (operation === 12) {
            if (!host.nativeWebViewProfileRequest(id, payload))
                host.nativeWebViewProfileResult(id, '{"ok":false}')
            return
        }
        if (operation === 11) {
            discard(id)
            host.nativeUiClosed(id)
            return
        }
        var accepted = false
        try {
            var command = JSON.parse(payload)
            if (operation === 9 && !browsers[id] && typeof command.userAgent === "string" && command.userAgent.length) {
                if (!factory) factory = Qt.createComponent(Qt.resolvedUrl("NativeSceneWebView.qml"))
                if (factory.status === Component.Ready) {
                    var browser = factory.createObject(parking, {parking: parking, requestId: id,
                                                                  startupUserAgent: command.userAgent})
                    if (browser) {
                        browsers[id] = browser
                        browser.startupDeadline = Date.now() + 30000
                        browser.startupPending = true
                        console.info("Native WebView: waiting for browser startup")
                        startBrowser(id)
                        if (!browsers[id]) return
                        accepted = true
                    }
                } else {
                    console.error("Native WebView component unavailable:", factory.errorString())
                }
            } else if (operation === 10 && browsers[id]) {
                var target = browsers[id]
                if (target.startupPending) {
                    if (target.startupCommands.length < 256 && target.startupBytes + payload.length <= 4 * 1024 * 1024) {
                        target.startupCommands.push(command)
                        target.startupBytes += payload.length
                        accepted = true
                    } else console.warn("Native WebView: startup command queue full")
                } else accepted = target.applyCommand(command)
            }
        } catch (error) {
            // The input can contain HTML, scripts or credentials; never log it.
            console.warn("Native WebView: invalid command")
        }
        if (!accepted) {
            fail(id)
        }
    }

    function clear() {
        for (var id in browsers) discard(Number(id))
    }
}
