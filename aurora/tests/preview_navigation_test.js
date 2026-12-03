var fs = new ActiveXObject("Scripting.FileSystemObject")
var source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()

var errors = []
var console = { error: function(message) { errors.push(message) },
                info: function() {}, warn: function() {} }
var backs = 0
var closes = 0
var minimizes = 0
var managerReturns = 0
var newFrame = false
var canBack = true
var failures = []
var blurCaptured = false
var blurStarted = 0
var glassStarted = 0
var playerMock = {
    closeOnBackGesture: false,
    backLeaveToManager: false,
    hasBackPreview: false,
    hasBlurredCurrentFrame: false,
    captureBackBlurFade: function() { blurCaptured = true; return true },
    hasBackBlurFade: function() { return blurCaptured },
    clearBackBlurFade: function() { blurCaptured = false },
    requestGestureBack: function() {
        ++backs
        newFrame = false
        return canBack
    },
    minimizeAfterBack: function() { ++minimizes; return true },
    returnToManagerAfterBack: function() { ++managerReturns },
    hasFrameAfterGestureBack: function() { return newFrame },
    endGestureFrameWait: function() {},
    close: function() { ++closes },
    closeToManager: function() { ++closes }
}
var timerMock = {
    running: false,
    interval: 500,
    now: 0,
    deadline: 0,
    restart: function() { this.running = true; this.deadline = this.now + this.interval },
    stop: function() { this.running = false },
    advance: function(ms) {
        this.now += ms
        if (this.running && this.now >= this.deadline) {
            this.running = false
            frameTimeout()
            if (fadeOverlayMock.lastKind === "blur")
                playerMock.clearBackBlurFade()
        }
    }
}
var hostMock = { showFailed: function(token) { failures.push(token) } }
var fadeOverlayMock = {
    lastKind: "",
    cancel: function() { this.lastKind = "" },
    start: function(kind) {
        this.lastKind = kind
        if (kind === "glass") ++glassStarted
        else ++blurStarted
    }
}
var base = { status: 1 }
var guest = {
    status: 0,
    startBackBlurFade: function() { ++blurStarted },
    cancelBackBlurFade: function() { playerMock.clearBackBlurFade() }
}
var pushed = []
var failPush = false
var stackMock = {
    busy: false,
    currentPage: base,
    pushAttached: function() { return guest },
    navigateForward: function() {
        this.currentPage = guest
        this.busy = true
        base.status = 0
    },
    push: function(page, properties) {
        if (failPush) return null
        pushed.push(properties.requestToken)
        this.currentPage = page
        guest.status = 0
        return page
    }
}
var proxy = {}
var component = {}
var picker = {}

function check(condition, message) {
    if (!condition) {
        WScript.Echo("FAIL: " + message)
        WScript.Quit(1)
    }
}

function guestReady() {
    stackMock.busy = false
    stackMock.currentPage = guest
    guest.status = 1
    update()
}

function backFinished() {
    guest.status = 0
    base.status = 1
    stackMock.currentPage = base
    stackMock.busy = false
    update()
}

initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
check(backs === 0 && guestPage === guest, "startup should not send back")

stackMock.busy = true
base.status = 2
update()
base.status = 0
guestReady()
check(backs === 0, "cancelled gesture must not send back")

stackMock.busy = true
base.status = 2
update()
base.status = 0
guestReady()
check(backs === 0 && !timerMock.running, "repeated cancelled gesture must not send back or start waiting")

stackMock.busy = true
check(pick(picker, { requestToken: "first" }, proxy) === proxy, "picker should wait for transition")
backFinished()
check(backs === 1 && pushed.length === 0 && !timerMock.running,
      "queued picker interrupts frame wait after completed gesture")
guestReady()
check(pushed.length === 1 && pushed[0] === "first", "queued picker should open on preview")
gestureBackResult(1)
check(minimizes === 1 && stackMock.currentPage === picker,
      "late background result must minimize without dismissing the picker")

guestReady()
check(backs === 1, "returning from picker must not send back")
backFinished()
check(backs === 2 && stackMock.currentPage === base && timerMock.running && timerMock.interval === 5000,
      "completed gesture waits for the Back result with a bounded watchdog")
frameChanged()
check(stackMock.currentPage === base && timerMock.running, "old frame notification must not end wait")
newFrame = true
frameChanged()
check(stackMock.currentPage === base && timerMock.running, "frame must wait for the Back result")
gestureBackResult(0)
check(stackMock.currentPage === guest && timerMock.running && timerMock.interval === 500 &&
      fadeOverlayMock.lastKind === "glass",
      "Back result fades glass over the guest page for a full 500 ms despite an already-arrived frame")
timerMock.advance(500)
check(stackMock.currentPage === guest && !timerMock.running, "500 ms wait restores preview")
guestReady()
check(backs === 2 && guestPage === guest, "repeated gesture should reuse preview")

backFinished()
check(backs === 3 && timerMock.running && timerMock.interval === 5000,
      "another gesture waits for its result")
check(pick(picker, { requestToken: "during-wait" }, proxy) === proxy,
      "picker during wait is queued")
check(!timerMock.running && stackMock.currentPage === guest, "picker interrupts wait")
guestReady()
check(pushed.length === 2 && pushed[1] === "during-wait", "picker opens after wait interrupted")
gestureBackResult(0)
guestReady()
check(backs === 3, "picker return must not send back")

backFinished()
check(timerMock.running, "root Back waits for its result")
gestureBackResult(1)
check(stackMock.currentPage === guest && minimizes === 1, "restore preview before minimizing")
guestReady()
check(minimizes === 2, "root Back minimizes after the guest page is active")

backFinished()
gestureBackResult(0)
check(timerMock.running && timerMock.interval === 500 && stackMock.currentPage === guest,
      "successful Back without a new frame starts the 500 ms fade over the guest page")
newFrame = true
frameChanged()
check(timerMock.running && stackMock.currentPage === guest,
      "first new frame does not shorten the 500 ms wait")
timerMock.advance(500)
check(!timerMock.running && stackMock.currentPage === guest,
      "full 500 ms wait restores preview")
guestReady()

stackMock.busy = true
check(pick(picker, { requestToken: "failed" }, proxy) === proxy, "queue picker")
failPush = true
guestReady()
check(failures.length === 1 && failures[0] === "failed", "queued picker failure must be reported")

backFinished()
check(backs === 6 && timerMock.running, "wait before explicit shutdown")
shutdown()
guestReady()
frameTimeout()
check(backs === 6 && closes === 0 && !timerMock.running && failures.length === 1 && pick(picker, {}, proxy) === null,
      "closing must stop navigation and picker dispatch")

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
backFinished()
check(timerMock.running && timerMock.interval === 5000, "Back result watchdog must be armed")
gestureBackResult(0)
check(timerMock.running && timerMock.interval === 500 && stackMock.currentPage === guest,
      "500 ms frame deadline starts after the Back result")
newFrame = true
frameChanged()
check(timerMock.running && stackMock.currentPage === guest,
      "fresh frame does not bypass the 500 ms deadline")
timerMock.advance(500)
check(!timerMock.running && stackMock.currentPage === guest,
      "fresh frame is shown after the complete 500 ms deadline")
guestReady()
backFinished()
check(timerMock.running && timerMock.interval === 5000, "next gesture resets the result watchdog")
frameTimeout()
check(closes === 0 && !timerMock.running && stackMock.currentPage === guest,
      "missing Back result eventually restores the current preview without closing")
guestReady()
gestureBackResult(1)
check(minimizes === 3, "late background result after timeout must still minimize")
newFrame = true
frameChanged()
frameTimeout()
check(closes === 0 && stackMock.currentPage === guest,
      "late frame or timeout must not close or restart navigation")
guestReady()
backFinished()
check(backs === 9 && timerMock.running && stackMock.currentPage === base,
      "another gesture works after timeout")
gestureBackResult(0)
check(timerMock.running && timerMock.interval === 500,
      "later Back result starts a fresh 500 ms deadline")
frameTimeout()
check(closes === 0 && stackMock.currentPage === guest && !timerMock.running,
      "frame timeout restores the preview after the result")

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base
canBack = false
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
backFinished()
check(!timerMock.running && stackMock.currentPage === guest,
      "stopped player must not wait for a frame")

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
var brokenStack = {
    busy: false,
    currentPage: base,
    pushAttached: function() { return null }
}
initialize(brokenStack, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
check(pick(picker, { requestToken: "startup" }, proxy) === proxy, "queue during startup")
update()
check(base.navigationError && failures.length === 2 && failures[1] === "startup",
      "preview creation failure must report queued picker and expose close")
check(pick(picker, {}, proxy) === null, "failed preview must reject picker")

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base
canBack = true
playerMock.backLeaveToManager = true
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
var storeBacks = backs
backFinished()
check(backs === storeBacks + 1 && closes === 0, "Store Back must reach Android")
newFrame = true
gestureBackResult(0)
guestReady()
timerMock.advance(500)
guestReady()
check(managerReturns === 0 && closes === 0, "handled Store Back must stay in Store")
backFinished()
gestureBackResult(1)
check(managerReturns === 0 && stackMock.currentPage === guest, "restore Store before returning to manager")
guestReady()
check(managerReturns === 1 && closes === 0, "Store LEAVE returns to manager without closing")
backFinished()
frameTimeout()
guestReady()
gestureBackResult(1)
check(managerReturns === 2 && closes === 0, "late Store LEAVE still returns to manager")
backFinished()
gestureBackResult(0)
frameTimeout()
guestReady()
appBackgrounded()
check(managerReturns === 3 && closes === 0, "Store background notification returns to manager after TAKEN")
backFinished()
appBackgrounded()
check(managerReturns === 3 && stackMock.currentPage === guest, "background during Back restores Store first")
guestReady()
gestureBackResult(0)
check(managerReturns === 4 && closes === 0, "late Back result must not repeat the manager return")
playerMock.backLeaveToManager = false
appBackgrounded()
check(managerReturns === 4, "background notification must not alter other previews")

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base
timerMock.now = 0
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
backFinished()
timerMock.advance(400)
check(timerMock.running && stackMock.currentPage === base,
      "preview must remain visible while waiting for the Back result")
gestureBackResult(0)
check(timerMock.interval === 500 && timerMock.running && stackMock.currentPage === guest,
      "the full 500 ms deadline starts after the result")
newFrame = true
frameChanged()
timerMock.advance(499)
check(timerMock.running && stackMock.currentPage === guest,
      "the 500 ms fade continues for 499 ms even after a new frame")
timerMock.advance(1)
check(!timerMock.running && stackMock.currentPage === guest,
      "preview is released at 500 ms after the result")
guestReady()
newFrame = true
frameChanged()
check(stackMock.currentPage === guest && !timerMock.running,
      "a late frame must not restart the wait")

guestReady()
playerMock.hasBlurredCurrentFrame = true
backFinished()
check(blurCaptured && blurStarted === 0 && stackMock.currentPage === base,
      "blur is frozen before Back while its preview remains visible")
gestureBackResult(0)
check(blurStarted === 1 && blurCaptured && stackMock.currentPage === guest &&
      timerMock.running && timerMock.interval === 500 && fadeOverlayMock.lastKind === "blur",
      "handled Back fades the blur over the live guest page during the full 500 ms wait")
guestReady()
check(timerMock.running && !armed, "Back stays disarmed while the 500 ms fade runs")
timerMock.advance(500)
check(!timerMock.running && stackMock.currentPage === guest && armed,
      "the guest page is armed after the 500 ms fade")
check(!blurCaptured, "completed fade releases the frozen blur")
guestReady()
backFinished()
newFrame = true
frameChanged()
check(stackMock.currentPage === base, "a frame before the result waits for Back")
gestureBackResult(0)
check(blurStarted === 2 && stackMock.currentPage === guest && timerMock.running &&
      timerMock.interval === 500,
      "blur fades over the guest page for 500 ms even when the frame arrived first")
backFinished()
check(stackMock.currentPage === base && timerMock.running,
      "a Back swipe during the fade waits for the 500 ms deadline")
var backsBeforeQueuedBack = backs
timerMock.advance(500)
check(backs === backsBeforeQueuedBack + 1 && blurStarted === 2 && timerMock.interval === 5000,
      "a Back swipe during the fade is sent after the 500 ms deadline")
gestureBackResult(0)
check(blurStarted === 3 && stackMock.currentPage === guest, "the queued Back fades too")
timerMock.advance(500)
guestReady()
playerMock.hasBlurredCurrentFrame = false
var glassCountBeforeFallback = glassStarted
backFinished()
gestureBackResult(0)
check(glassStarted === glassCountBeforeFallback + 1 && blurStarted === 3 && fadeOverlayMock.lastKind === "glass" &&
      stackMock.currentPage === guest && timerMock.running && timerMock.interval === 500,
      "synthetic glass fallback fades over the guest page when no blurred frame exists")
timerMock.advance(500)
guestReady()
playerMock.hasBackPreview = true
backFinished()
gestureBackResult(0)
check(!blurCaptured && blurStarted === 3 && stackMock.currentPage === base &&
      timerMock.running && timerMock.interval === 500 &&
      glassStarted === glassCountBeforeFallback + 1,
      "a real previous-screen preview is not faded but still waits 500 ms")
timerMock.advance(500)
newFrame = true
frameChanged()
guestReady()
playerMock.hasBackPreview = false
playerMock.hasBlurredCurrentFrame = true
backFinished()
blurCaptured = false
gestureBackResult(0)
check(blurStarted === 3 && glassStarted === glassCountBeforeFallback + 1 &&
      stackMock.currentPage === base && timerMock.running,
      "an invalidated blur must not start a fade but still waits 500 ms")
timerMock.advance(500)
newFrame = true
frameChanged()
guestReady()
backFinished()
gestureBackResult(1)
check(!blurCaptured && blurStarted === 3,
      "backgrounding discards the frozen blur without animation")
guestReady()
playerMock.hasBlurredCurrentFrame = false

source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base
playerMock.closeOnBackGesture = true
var backsBeforeMicrog = backs
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
stackMock.busy = true
update()
guestReady()
check(closes === 0 && backs === backsBeforeMicrog, "cancelled microG gesture must not close")
backFinished()
check(closes === 1 && backs === backsBeforeMicrog && !timerMock.running,
      "microG gesture must close without sending Android Back")
backFinished()
check(closes === 1, "closing microG must happen once")
WScript.Echo("preview navigation tests passed")
