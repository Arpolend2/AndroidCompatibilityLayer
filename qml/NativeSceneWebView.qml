import QtQuick 2.0
import ru.auroraos.WebView 1.0

WebView {
    id: browser
    objectName: "nativeSceneWebView"
    property int requestId: 0
    property Item parking
    property var eventHost: null
    readonly property bool directPresentation: parking !== null && parking.directTouchInput
    property bool renderRequested: false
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
    property string pendingFragmentUrl: ""
    property int traceBudget: 400
    property int clickWatchStep: 0
    property bool thirdPartyCookiePolicyReported: false
    readonly property bool profileReady: PreferenceManager.isReady
    onProfileReadyChanged: if (profileReady) {
        enforceThirdPartyCookiePolicy()
        if (waitingForProfile) reportProfile()
    }
    Component.onCompleted: {
        // Aurora declines every download unless requests are allowed; each one is handed to Android.
        if (typeof DownloadHandler !== "undefined" && !DownloadHandler.downloadRequestsAllowed)
            DownloadHandler.downloadRequestsAllowed = true
        enforceThirdPartyCookiePolicy()
        rebuildInterfaceScript()
    }
    Connections {
        target: PreferenceManager
        onThirdPartyCookiesAllowedChanged: browser.enforceThirdPartyCookiePolicy()
    }
    anchors.fill: parent
    // The sign-in page has no scene marker to keep detached Android WebViews offscreen.
    visible: !directPresentation || (parent !== null && parent !== parking && renderRequested)
    Binding {
        target: browser
        property: "dpr"
        when: !browser.directPresentation
        value: browser.parent && browser.parent !== browser.parking && browser.parent.browserDpr
               ? browser.parent.browserDpr : 1
    }
    renderRect: Qt.rect(0, 0, width, height)

    Timer {
        interval: 200
        repeat: true
        running: browser.startupPending
        onTriggered: browser.parking.startBrowser(browser.requestId)
    }

    // PreviewSurface gives Android first hit-test; the separate sign-in page has no PreviewSurface.
    TouchInput {
        objectName: "nativeWebViewTouchInput"
        enabled: true
        visible: browser.directPresentation
    }
    KeyboardInput {
        objectName: "nativeWebViewKeyboardInput"
        // The SDK's hideKeyboard handler hides the global panel even without focus.
        parent: !browser.directPresentation || browser.visible ? browser : null
        enabled: true
    }
    Connections {
        target: browser.eventHost && typeof browser.eventHost.nativeWebViewInputSourceFor === "function"
                ? browser.eventHost.nativeWebViewInputSourceFor(browser.requestId) : null
        onShowKeyboard: if (!browser.directPresentation || browser.visible)
            browser.eventHost.nativeWebViewInputState(browser.requestId, true)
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
    // Page message listeners also from the start of the load, before the page's own scripts look for them.
    JavaScriptString {
        javascript: browser.listenerScript
        injectionPoint: "ON_MAIN_FRAME_LOAD_START"
    }
    Connections {
        target: typeof DownloadHandler !== "undefined" ? DownloadHandler : null
        onDownloadRequested: browser.handleDownload(downloadItem)
    }
    Connections {
        target: typeof PopupHandler !== "undefined" ? PopupHandler : null
        onPopupRequested: browser.tracePopup("popup", request)
        onTabRequested: browser.tracePopup("tab", request)
    }
    Timer {
        id: clickWatch
        interval: 5000
        repeat: true
        onTriggered: {
            browser.clickWatchStep++
            console.info("Native WebView: diag after click +" + (browser.clickWatchStep * 5) + "s loading=" +
                         (browser.loading ? 1 : 0) + " progress=" + browser.loadingProgress +
                         " url=" + browser.safeUrl(browser.url))
            if (browser.clickWatchStep >= 3) stop()
        }
    }
    JavaScriptHandler {
        function invokeAndroidBridge(data) {
            return JSON.stringify(browser.dispatchJavascriptInterface(data))
        }
        function observePageDiagnostic(data) {
            var event
            try {
                event = JSON.parse(data)
            } catch (error) {
                console.warn("Native WebView: invalid page diagnostic")
                return
            }
            if (!event || typeof event !== "object" || typeof event.type !== "string") {
                console.warn("Native WebView: invalid page diagnostic")
                return
            }
            switch (event.type) {
            case "observer-ready":
                console.info("Native WebView: page observer active")
                break
            case "click":
                console.info("Native WebView: trusted page click observed")
                browser.startClickWatch()
                break
            case "fragment-navigation":
                if (typeof event.oldUrl !== "string" || typeof event.newUrl !== "string" ||
                        event.oldUrl === event.newUrl ||
                        event.oldUrl.split("#")[0] !== event.newUrl.split("#")[0] || browser.posting)
                    return
                if (event.newUrl === String(browser.url))
                    browser.reportFragmentNavigation(event.newUrl)
                else if (event.oldUrl === String(browser.url))
                    browser.pendingFragmentUrl = event.newUrl
                break
            case "trace":
                browser.trace(event.text)
                break
            case "script-error":
                console.warn("Native WebView: page JavaScript error")
                break
            case "promise-rejected":
                console.warn("Native WebView: page promise rejected")
                break
            case "resource-error":
                console.warn("Native WebView: page resource failed after click")
                break
            case "request-error":
                if (typeof event.status !== "number" || event.status !== Math.floor(event.status) ||
                        event.status < 0 || event.status > 599 ||
                        (event.source !== "fetch" && event.source !== "xmlhttprequest")) {
                    console.warn("Native WebView: invalid page request diagnostic")
                    return
                }
                console.warn("Native WebView: page " + event.source + " response status " + event.status)
                break
            case "resource-observer-unavailable":
                console.warn("Native WebView: page request observer unavailable")
                break
            default:
                console.warn("Native WebView: unknown page diagnostic")
            }
        }
        function observeFormSubmission(data) {
            var form
            try {
                form = JSON.parse(data)
            } catch (error) {
                console.warn("Native WebView: invalid form observation")
                return
            }
            if (!form || typeof form !== "object" || typeof form.method !== "string") {
                console.warn("Native WebView: invalid form observation")
                return
            }
            if (form.method === "post") {
                console.info("Native WebView: POST form submit observed")
            } else if (form.method === "get") {
                console.info("Native WebView: GET form submit observed")
            }
        }
    }
    LoadRequestExtension {
        enabled: true
        nativeSchemeHandling: false
        function beforeUrlLoad(address, userGesture, isRedirect) {
            if (!address) {
                console.warn("Native WebView: diag beforeUrlLoad without address")
                return false
            }
            console.info("Native WebView: diag beforeUrlLoad " + browser.safeUrl(address.url) +
                         " gesture=" + (userGesture ? 1 : 0) + " redirect=" + (isRedirect ? 1 : 0) +
                         " posting=" + (browser.posting ? 1 : 0) +
                         " app=" + (browser.appNavigation === address.url ? 1 : 0))
            if (address.scheme === "file") {
                console.info("Native WebView: diag navigation decision file rejected")
                return false
            }
            var web = (address.scheme === "http" || address.scheme === "https") && !!address.host
            // The generated page of an Android postUrl() submits exactly one form to the app's URL.
            if (browser.posting && web && !isRedirect) {
                console.info("Native WebView: diag navigation decision postUrl result=1")
                return true
            }
            if (!isRedirect && !userGesture && browser.appNavigation === address.url) {
                browser.appNavigation = ""
                var appAllowed = web || address.url === "about:blank" || address.scheme === "data"
                console.info("Native WebView: diag navigation decision app load result=" + (appAllowed ? 1 : 0))
                return appAllowed
            }
            var allowed = web || address.url === "about:blank" ||
                    (address.scheme === "data" && /^data:text\/html[;,]/i.test(address.url))
            var started = Date.now()
            var response = browser.dispatchJavascriptInterface(JSON.stringify({
                kind: "navigation", sessionId: browser.requestId, url: address.url,
                gesture: !!userGesture, redirect: !!isRedirect
            }))
            var elapsed = Date.now() - started
            if (!response.ok || typeof response.value !== "boolean") {
                console.warn("Native WebView: navigation callback unavailable")
                console.info("Native WebView: diag navigation decision android=unavailable ms=" + elapsed + " result=0")
                return false
            }
            console.info("Native WebView: diag navigation decision android=" + (response.value ? 1 : 0) +
                         " allowed=" + (allowed ? 1 : 0) + " ms=" + elapsed +
                         " result=" + (allowed && !response.value ? 1 : 0))
            if (response.value)
                console.info("Native WebView: navigation intercepted by Android")
            else if (!allowed)
                console.info("Native WebView: navigation rejected by scheme filter")
            else if (isRedirect)
                console.info("Native WebView: redirect allowed")
            else
                console.info("Native WebView: navigation allowed")
            return allowed && !response.value
        }
    }

    // Diagnostic URLs keep scheme, host and path only.
    function safeUrl(value) {
        var text = String(value === undefined || value === null ? "" : value)
        var scheme = /^([a-z][a-z0-9+.\-]*):/i.exec(text)
        if (scheme && !/^(?:https?|about)$/i.test(scheme[1])) return scheme[1].toLowerCase() + ":"
        var cut = text.search(/[?#]/)
        if (cut >= 0) text = text.substring(0, cut) + "?~"
        text = text.replace(/[\u0000-\u001f\u007f]+/g, " ")
        return text.length > 160 ? text.substring(0, 160) + "~" : text
    }

    function trace(text) {
        if (typeof text !== "string" || traceBudget <= 0) return
        if (--traceBudget === 0) {
            console.warn("Native WebView: diag page trace limit reached")
            return
        }
        text = text.replace(/[\u0000-\u001f\u007f]+/g, " ")
        console.info("Native WebView trace: " + (text.length > 500 ? text.substring(0, 500) + "~" : text))
    }

    function startClickWatch() {
        clickWatchStep = 0
        clickWatch.restart()
    }

    function tracePopup(kind, request) {
        if (!request) return
        var own = browser["id"]
        console.info("Native WebView: diag " + kind + " requested " + safeUrl(request.url) +
                     " gesture=" + (request.isUserGesture ? 1 : 0) +
                     " view=" + request.webViewId + " own=" + own +
                     " match=" + (request.webViewId === own ? 1 : 0))
    }

    // Aurora's runJavaScript has no default arguments; a call without both callbacks throws in QML.
    function runPageScript(script) {
        runJavaScript(script, function() {}, function() {})
    }

    function probeInjection() {
        runJavaScript("(function(){return JSON.stringify({observer:!!window.__aclPageObserver," +
                      "native:typeof executeNative,ready:document.readyState," +
                      "frames:window.frames.length});})()", function(value) {
            var state
            try {
                state = JSON.parse(String(value))
            } catch (error) {
                console.warn("Native WebView: diag injection probe failed: unreadable result")
                return
            }
            console.info("Native WebView: diag injection probe observer=" + (state.observer ? 1 : 0) +
                         " native=" + state.native + " ready=" + state.ready + " frames=" + state.frames)
            if (!state.observer && state.native === "function" && browser.interfaceScript) {
                console.warn("Native WebView: diag page script missing; injecting after load")
                browser.runPageScript(browser.interfaceScript)
            }
        }, function() {
            console.warn("Native WebView: diag injection probe failed")
        })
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
        enforceThirdPartyCookiePolicy()
        var flags = (PreferenceManager.javascriptEnabled ? 1 : 0) |
                    (PreferenceManager.imageLoadingEnabled ? 2 : 0) |
                    (PreferenceManager.thirdPartyCookiesAllowed ? 4 : 0)
        if (!eventHost.nativeUiAction(requestId, 6, flags))
            console.warn("Native WebView: system profile unavailable")
        console.info("Native WebView: diag profile javascript=" + (flags & 1 ? 1 : 0) +
                     " images=" + (flags & 2 ? 1 : 0) + " thirdPartyCookies=" + (flags & 4 ? 1 : 0))
    }

    function enforceThirdPartyCookiePolicy() {
        if (!profileReady) return
        if (!PreferenceManager.thirdPartyCookiesAllowed) {
            PreferenceManager.thirdPartyCookiesAllowed = true
            if (!PreferenceManager.thirdPartyCookiesAllowed) {
                console.warn("Native WebView: third-party cookie policy could not be enabled")
                return
            }
        }
        if (!thirdPartyCookiePolicyReported) {
            thirdPartyCookiePolicyReported = true
            console.info("Native WebView: third-party cookies enabled")
        }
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

    function reportFragmentNavigation(address) {
        report("loadFinished", {url: address, statusCode: 0, back: canGoBack(), forward: canGoForward()})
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
    // androidx.webkit WebViewCompat.addWebMessageListener: object name -> Chromium origin rules.
    property var javascriptMessageListeners: ({})
    property string listenerScript: ""
    property string interfaceScript: ""
    // Diagnostic page trace: query strings, fragments, form values and request bodies are never reported.
    readonly property string pageObserverScript: [
        "if(!window.__aclPageObserver){window.__aclPageObserver=true;",
        "var clickAt=-1,traceLeft=300,seq=0,pendingFetch=0,pendingXhr=0;",
        "var send=function(e){try{executeNative('observePageDiagnostic',JSON.stringify(e));}catch(error){}};",
        "var report=function(type,source,status){var e={type:type};if(source)e.source=source;",
        "if(typeof status==='number')e.status=status;send(e);};",
        "var trace=function(text){if(traceLeft<=0)return;traceLeft--;send({type:'trace',text:String(text).slice(0,480)});};",
        "var clip=function(v,n){v=String(v==null?'':v).replace(/[\\u0000-\\u001f\\u007f]+/g,' ');",
        "return v.length>n?v.slice(0,n)+'~':v;};",
        "var san=function(u){try{var x=new URL(String(u),location.href);",
        "if(x.protocol!=='http:'&&x.protocol!=='https:'&&x.protocol!=='about:')return x.protocol;",
        "return x.protocol+'//'+x.host+clip(x.pathname,80)+(x.search?'?~':'')+(x.hash?'#~':'');}catch(error){return 'invalid';}};",
        "var why=function(r){try{if(r&&typeof r==='object'&&('message' in r))return clip((r.name||'Error')+': '+r.message,200);",
        "if(r&&typeof r==='object')return clip(JSON.stringify(r),200);return clip(r,200);}catch(error){return 'unprintable';}};",
        "var desc=function(t){try{if(!t||!t.tagName)return t===document?'document':'none';",
        "var s=t.tagName.toLowerCase();if(t.id)s+='#'+clip(t.id,24);",
        "if(typeof t.className==='string'&&t.className.trim())s+='.'+clip(t.className.trim().split(/\\s+/).slice(0,2).join('.'),40);",
        "var a=['type','role','jsname','data-action'];for(var i=0;i<a.length;i++)",
        "if(t.hasAttribute(a[i]))s+='['+a[i]+'='+clip(t.getAttribute(a[i]),24)+']';",
        "if(t.hasAttribute('jsaction'))s+='[jsaction]';if(t.disabled)s+='[disabled]';",
        "if(t.href&&typeof t.href==='string')s+=' href='+san(t.href)+(t.target?' target='+clip(t.target,16):'');",
        "var f=t.form||(t.closest&&t.closest('form'));",
        "if(f)s+=' form='+String(f.method||'get').toLowerCase()+':'+san(f.action)+(f.target?' ftarget='+clip(f.target,16):'');",
        "return s;}catch(error){return 'unknown';}};",
        "var after=function(){return clickAt>=0&&performance.now()-clickAt<=30000;};",
        "var cookies=function(){try{return document.cookie.split(';').map(function(c){return c.split('=')[0].trim();})",
        ".filter(function(c){return c;}).slice(0,24).join(',')||'-';}catch(error){return 'unavailable';}};",
        "var snapshot=function(label){trace('snapshot '+label+' href='+san(location.href)+' ready='+document.readyState",
        "+' visibility='+document.visibilityState+' fetch='+pendingFetch+' xhr='+pendingXhr",
        "+' focus='+desc(document.activeElement)+' cookies='+cookies());};",
        "report('observer-ready');",
        "trace('ready href='+san(location.href)+' ua='+clip(navigator.userAgent,200)+' cookieEnabled='+navigator.cookieEnabled",
        "+' frames='+window.frames.length+' cookies='+cookies()+' navigationApi='+(typeof navigation!=='undefined'));",
        "['pointerdown','pointerup','pointercancel','touchstart','touchend','touchcancel','mousedown','mouseup'].forEach(function(n){",
        "window.addEventListener(n,function(e){if(e.isTrusted)trace('input '+n+' target='+desc(e.target));},true);});",
        "window.addEventListener('click',function(e){if(!e.isTrusted){if(after())trace('synthetic click target='+desc(e.target));return;}",
        "clickAt=performance.now();report('click');",
        "trace('click target='+desc(e.target)+' x='+Math.round(e.clientX)+' y='+Math.round(e.clientY));",
        "setTimeout(function(){trace('click default '+(e.defaultPrevented?'prevented':'continued'));},0);",
        "[2000,6000,15000].forEach(function(d){setTimeout(function(){snapshot('+'+(d/1000)+'s');},d);});},true);",
        "window.addEventListener('error',function(e){if(e.target&&e.target!==window){if(after())report('resource-error');",
        "trace('resource error '+desc(e.target)+' src='+san(e.target.currentSrc||e.target.src||e.target.href||''));}",
        "else{if(after())report('script-error');",
        "trace('script error '+clip(e.message,200)+' at '+san(e.filename||'')+':'+e.lineno+':'+e.colno);}},true);",
        "window.addEventListener('unhandledrejection',function(e){if(after())report('promise-rejected');",
        "trace('promise rejected '+why(e.reason));},true);",
        "document.addEventListener('securitypolicyviolation',function(e){var b=String(e.blockedURI||'');",
        "trace('csp '+clip(e.violatedDirective,40)+' blocked='+(/^[a-z]+:/i.test(b)?san(b):clip(b,24))+' disposition='+e.disposition);},true);",
        "window.addEventListener('beforeunload',function(){trace('beforeunload');},true);",
        "window.addEventListener('pagehide',function(e){trace('pagehide persisted='+(e.persisted?1:0));},true);",
        "window.addEventListener('hashchange',function(e){if(e.isTrusted)send({type:'fragment-navigation',",
        "oldUrl:e.oldURL,newUrl:e.newURL});},true);",
        "document.addEventListener('visibilitychange',function(){trace('visibility '+document.visibilityState);},true);",
        "window.addEventListener('submit',function(e){var f=e.target,s=e.submitter;",
        "var m=s&&s.hasAttribute&&s.hasAttribute('formmethod')?s.formMethod:f.method;",
        "var a=s&&s.hasAttribute&&s.hasAttribute('formaction')?s.formAction:f.action;",
        "trace('submit method='+String(m||'get').toLowerCase()+' action='+san(a)+' target='+clip((s&&s.formTarget)||f.target||'',16)",
        "+' submitter='+desc(s));",
        "setTimeout(function(){trace('submit default '+(e.defaultPrevented?'prevented':'continued'));},0);},true);",
        "try{var formSubmit=HTMLFormElement.prototype.submit;HTMLFormElement.prototype.submit=function(){",
        "trace('form.submit() method='+String(this.method||'get').toLowerCase()+' action='+san(this.action)",
        "+' target='+clip(this.target,16));return formSubmit.apply(this,arguments);};}catch(error){trace('form.submit hook failed');}",
        "if(typeof navigation!=='undefined'&&navigation.addEventListener){",
        "navigation.addEventListener('navigate',function(e){trace('navigate type='+e.navigationType+' dest='+san(e.destination.url)",
        "+' post='+(e.formData?1:0)+' user='+(e.userInitiated?1:0)+' intercept='+(e.canIntercept?1:0)",
        "+' hash='+(e.hashChange?1:0)+' download='+(e.downloadRequest!=null?1:0));",
        "setTimeout(function(){if(e.defaultPrevented)trace('navigate prevented by page');},0);});",
        "navigation.addEventListener('navigateerror',function(e){trace('navigate error '+why(e.error||e.message));});",
        "navigation.addEventListener('navigatesuccess',function(){trace('navigate success');});}",
        "if(typeof window.fetch==='function'){var nativeFetch=window.fetch;window.fetch=function(input,init){",
        "var id=++seq,t0=performance.now(),m='GET',u='',verbose=after();",
        "try{u=typeof input==='string'?input:(input&&input.url)||String(input);",
        "m=String((init&&init.method)||(input&&input.method)||'GET').toUpperCase();}catch(error){}",
        "pendingFetch++;if(verbose)trace('fetch#'+id+' start '+m+' '+san(u));var p;",
        "try{p=nativeFetch.apply(this,arguments);}catch(error){pendingFetch--;trace('fetch#'+id+' threw '+why(error));throw error;}",
        "return p.then(function(r){pendingFetch--;var ms=Math.round(performance.now()-t0);",
        "if(verbose||!r.ok&&r.type!=='opaque')trace('fetch#'+id+' status='+r.status+' type='+r.type",
        "+' redirected='+(r.redirected?1:0)+' ms='+ms+(verbose?'':' '+m+' '+san(u)));",
        "if(after()&&(r.status>=400||(r.status===0&&r.type!=='opaque')))report('request-error','fetch',r.status);return r;},",
        "function(error){pendingFetch--;trace('fetch#'+id+' error '+why(error)+' ms='+Math.round(performance.now()-t0)+' '+m+' '+san(u));",
        "if(after())report('request-error','fetch',0);throw error;});};}",
        "try{var xhrOpen=XMLHttpRequest.prototype.open,xhrSend=XMLHttpRequest.prototype.send;",
        "XMLHttpRequest.prototype.open=function(m,u){this.__aclRequest={m:String(m||'GET').toUpperCase(),u:san(u),",
        "sync:arguments.length>2&&!arguments[2]};return xhrOpen.apply(this,arguments);};",
        "XMLHttpRequest.prototype.send=function(){var x=this,q=x.__aclRequest||{m:'?',u:'?',sync:false},id=++seq,",
        "t0=performance.now(),verbose=after(),done=false;pendingXhr++;",
        "if(verbose)trace('xhr#'+id+' start '+q.m+' '+q.u+(q.sync?' sync':''));",
        "var finish=function(kind){if(done)return;done=true;pendingXhr--;var bad=kind!=='load'||x.status===0||x.status>=400;",
        "if(verbose||bad)trace('xhr#'+id+' '+kind+' status='+x.status+' ms='+Math.round(performance.now()-t0)",
        "+(verbose?'':' '+q.m+' '+q.u));",
        "if(bad&&after())report('request-error','xmlhttprequest',x.status>=400&&x.status<=599?x.status:0);};",
        "['load','error','abort','timeout'].forEach(function(k){x.addEventListener(k,function(){finish(k);});});",
        "try{return xhrSend.apply(this,arguments);}catch(error){trace('xhr#'+id+' threw '+why(error));finish('threw');throw error;}};",
        "}catch(error){trace('xhr hook failed');}",
        "try{if(navigator.sendBeacon){var beacon=navigator.sendBeacon;navigator.sendBeacon=function(u){",
        "var r=beacon.apply(navigator,arguments);trace('beacon '+san(u)+' queued='+r);return r;};}}catch(error){}",
        "try{var openWindow=window.open;window.open=function(u,n){var w=null;",
        "try{w=openWindow.apply(window,arguments);}finally{trace('window.open '+san(u||'about:blank')",
        "+' target='+clip(n||'',16)+' result='+(w?'window':'null'));}return w;};}catch(error){}",
        "['pushState','replaceState'].forEach(function(k){try{var o=history[k];history[k]=function(s,t,u){",
        "if(after())trace('history.'+k+' '+(u==null?'same':san(u)));return o.apply(history,arguments);};}catch(error){}});",
        "['alert','confirm','prompt'].forEach(function(k){try{var o=window[k];window[k]=function(){trace(k+' called');",
        "var r=o.apply(window,arguments);trace(k+' returned '+(k==='prompt'?(r===null?'null':'text'):String(r)));return r;};}catch(error){}});",
        "['error','warn'].forEach(function(k){try{var o=console[k];console[k]=function(){if(after()){var parts=[];",
        "for(var i=0;i<arguments.length&&i<3;i++)parts.push(why(arguments[i]));trace('console.'+k+' '+clip(parts.join(' '),220));}",
        "return o.apply(console,arguments);};}catch(error){}});",
        "}"
    ].join("")

    // Each listener object exists only where the page's origin matches one of its rules, as in Chromium; the Java side
    // checks the origin again. Existing page globals of the same name are left alone.
    function rebuildListenerScript() {
        var listeners = Object.keys(javascriptMessageListeners).sort()
        if (!listeners.length) {
            listenerScript = ""
            return
        }
        var source = "(function(){var objs=window.__aclListenerObjects||(window.__aclListenerObjects={});"
                + "var proto=location.protocol.replace(/:$/,'').toLowerCase(),host=location.hostname.toLowerCase(),"
                + "port=location.port||(proto==='https'?'443':proto==='http'?'80':'');"
                + "var allowed=function(rules){for(var i=0;i<rules.length;++i){var r=rules[i];if(r==='*')return true;"
                + "var m=/^([a-z][a-z0-9+.-]*):\\/\\/([^\\/:]*)(?::(\\d+))?\\/?$/i.exec(r);if(!m)continue;"
                + "var s=m[1].toLowerCase();if(s!==proto)continue;"
                + "var rp=m[3]||(s==='https'?'443':s==='http'?'80':'');if(rp!==port)continue;"
                + "var h=m[2].toLowerCase();if(h===host||(h.indexOf('*.')===0&&host.length>h.length-1&&"
                + "host.slice(host.length-h.length+1)===h.slice(1)))return true;}return false;};"
                + "window.__aclReceiveListenerMessage=function(n,data){var p=objs[n];if(!p)return false;"
                + "var e=new Event('message');Object.defineProperties(e,{data:{value:data},"
                + "origin:{value:location.origin},source:{value:null},ports:{value:[]}});"
                + "if(typeof p.onmessage==='function')p.onmessage.call(p,e);"
                + "for(var i=0;i<p.listeners.length;++i)p.listeners[i].call(p,e);return true;};"
                + "var install=function(name,rules){if(!allowed(rules))return;"
                + "if(objs[name]&&window[name]===objs[name])return;"
                + "if(Object.prototype.hasOwnProperty.call(window,name)&&!objs[name])return;"
                + "var p={onmessage:null,listeners:[],"
                + "postMessage:function(data){executeNative('invokeAndroidBridge',JSON.stringify({"
                + "sessionId:" + requestId + ",kind:'webMessageListener',name:name,"
                + "data:data==null?null:String(data),origin:location.origin,mainFrame:window===window.top}));},"
                + "addEventListener:function(type,fn){if(type==='message'&&typeof fn==='function')p.listeners.push(fn);},"
                + "removeEventListener:function(type,fn){if(type!=='message')return;"
                + "var i=p.listeners.indexOf(fn);if(i>=0)p.listeners.splice(i,1);}};"
                + "objs[name]=p;Object.defineProperty(window,name,{value:p,writable:false,configurable:true});};"
        for (var i = 0; i < listeners.length; ++i)
            source += "install(" + JSON.stringify(listeners[i]) + ","
                    + JSON.stringify(javascriptMessageListeners[listeners[i]]) + ");"
        listenerScript = source + "})();"
    }

    function rebuildInterfaceScript() {
        rebuildListenerScript()
        var source = "(function(){"
        var names = Object.keys(javascriptInterfaces).sort()
        var ports = Object.keys(javascriptWebMessagePorts).sort()
        source += pageObserverScript
        source += "if(!window.__aclFormObserver){window.__aclFormObserver=true;"
                + "var observe=function(f,s){try{"
                + "var m=s&&s.hasAttribute('formmethod')?s.formMethod:f.method;"
                + "m=String(m||'get').toLowerCase();"
                + "if(m==='get'||m==='post')executeNative('observeFormSubmission',"
                + "JSON.stringify({method:m}));"
                + "}catch(error){console.warn('Native WebView: form observation failed');}};"
                + "window.addEventListener('submit',function(e){observe(e.target,e.submitter);},true);"
                + "var submit=HTMLFormElement.prototype.submit;"
                + "HTMLFormElement.prototype.submit=function(){observe(this,null);return submit.apply(this,arguments);};}"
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
        source += listenerScript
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
                        + "var result;try{result=JSON.parse(executeNative('invokeAndroidBridge',JSON.stringify(call)));}"
                        + "catch(error){throw new Error('Android WebView interface response invalid');}"
                        + "if(!result||!result.ok)throw new Error('Android WebView interface call failed');"
                        + "return result.value;}});"
            }
            source += "Object.defineProperty(window," + bridgeName
                    + ",{value:bridge,writable:false,configurable:true});"
        }
        source += "})();"
        interfaceScript = source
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
        case "pause": renderRequested = false; stopRender(); break
        case "resume":
            renderRequested = true
            startRender()
            if (directPresentation) console.info("Native WebView: sign-in browser resumed")
            break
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
            if (interfaceScript) runPageScript(interfaceScript)
            break
        case "unregisterWebMessagePort":
            if (typeof command.port !== "number" || typeof command.token !== "string") return false
            if (javascriptWebMessagePorts[command.port] === command.token)
                delete javascriptWebMessagePorts[command.port]
            rebuildInterfaceScript()
            break
        case "addWebMessageListener":
            if (typeof command.name !== "string" || !command.name.length || !Array.isArray(command.rules)) return false
            for (var ruleIndex = 0; ruleIndex < command.rules.length; ++ruleIndex)
                if (typeof command.rules[ruleIndex] !== "string") return false
            javascriptMessageListeners[command.name] = command.rules.slice(0)
            rebuildInterfaceScript()
            if (interfaceScript) runPageScript(interfaceScript)
            console.info("Native WebView: page message listener " + command.name + " installed in page")
            break
        case "removeWebMessageListener":
            if (typeof command.name !== "string" || !command.name.length) return false
            delete javascriptMessageListeners[command.name]
            rebuildInterfaceScript()
            runPageScript("(function(n){var o=window.__aclListenerObjects;if(o&&o[n]){"
                    + "if(window[n]===o[n])delete window[n];delete o[n];}})(" + JSON.stringify(command.name) + ")")
            break
        case "replyWebMessageListener":
            if (typeof command.name !== "string" || !command.name.length ||
                    (command.data !== null && typeof command.data !== "string")) return false
            // A reply may race with removeWebMessageListener; drop it without failing the session.
            if (!javascriptMessageListeners[command.name]) break
            runPageScript("if(window.__aclReceiveListenerMessage)window.__aclReceiveListenerMessage("
                    + JSON.stringify(command.name) + "," + JSON.stringify(command.data) + ")")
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
            runPageScript("(function(m){if(m.origin!=='*'&&m.origin!==location.origin)return;"
                    + "var transferred=[];for(var i=0;i<m.ports.length;++i)"
                    + "transferred.push(window.__aclWebMessagePorts[m.ports[i].port]);"
                    + "var e=new Event('message');Object.defineProperties(e,{data:{value:m.data},"
                    + "origin:{value:m.origin==='*'?'null':m.origin},source:{value:null},ports:{value:transferred}});"
                    + "window.dispatchEvent(e);})(" + message + ")")
            break
        case "postWebMessagePort":
            if (typeof command.port !== "number" || typeof command.token !== "string" ||
                    (command.data !== null && typeof command.data !== "string")) return false
            runPageScript("if(window.__aclReceiveWebMessage)window.__aclReceiveWebMessage("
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
        case "wheel":
            if (typeof command.x !== "number" || typeof command.y !== "number" ||
                    typeof command.vertical !== "number" || typeof command.horizontal !== "number" ||
                    !eventHost || typeof eventHost.nativeWebViewWheel !== "function" ||
                    !eventHost.nativeWebViewWheel(requestId, command.x, command.y, command.vertical, command.horizontal)) {
                console.warn("Native WebView: wheel ignored")
                return false
            }
            break
        default: return false
        }
        return true
    }

    onUrlChanged: {
        console.info("Native WebView: diag url changed " + safeUrl(url))
        if (!postingEvent()) report("urlChanged", {url: url, back: canGoBack(), forward: canGoForward()})
        if (pendingFragmentUrl) {
            var pending = pendingFragmentUrl
            pendingFragmentUrl = ""
            if (pending === String(url) && !posting) reportFragmentNavigation(pending)
        }
    }
    onTitleChanged: if (!postingEvent()) report("titleChanged", {title: title})
    onLoadingChanged: console.info("Native WebView: diag loading=" + (loading ? 1 : 0))
    onDocumentAvailable: console.info("Native WebView: diag document available " + safeUrl(url))
    onLoadStart: {
        appNavigation = ""
        pendingFragmentUrl = ""
        traceBudget = 400
        console.info("Native WebView: main document load started")
        console.info("Native WebView: diag load start " + safeUrl(url) + " userAgent=" + String(userAgent || "default"))
        if (posting) postingEvent()
        else report("loadStart", {url: browser.url})
    }
    onLoadingProgressChanged: if (!postingEvent()) report("progress", {progress: progress})
    onLoadFinished: {
        console.info("Native WebView: diag load finished " + safeUrl(url) + " status=" + httpStatusCode)
        probeInjection()
        if (postingEvent()) return
        console.info("Native WebView: main document load finished status " + httpStatusCode)
        report("loadFinished", {url: browser.url, statusCode: httpStatusCode,
                                back: canGoBack(), forward: canGoForward()})
    }
    onLoadError: {
        posting = false
        pendingFragmentUrl = ""
        console.warn("Native WebView: main document load failed " + errorCode)
        console.warn("Native WebView: diag load error " + safeUrl(url) + " code=" + errorCode)
        report("loadError", {url: url, code: errorCode})
    }
    onRendererTerminated: failSession()
}
