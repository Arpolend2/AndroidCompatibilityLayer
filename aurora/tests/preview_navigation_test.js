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
var glassStarted = 0
var otherFadeStarted = 0
var playerMock = {
    closeOnBackGesture: false,
    androidUiOnly: false,
    backNavigationRootState: 0,
    backLeaveToManager: false,
    hasBackPreview: false,
    hasCurrentBackFrame: false,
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
        }
    }
}
var hostMock = { showFailed: function(token) { failures.push(token) } }
var fadeOverlayMock = {
    lastKind: "",
    visible: false,
    cancel: function() {
        this.lastKind = ""
        this.visible = false
    },
    start: function(kind) {
        this.lastKind = kind
        this.visible = true
        if (kind === "glass") ++glassStarted
        else ++otherFadeStarted
    }
}
var base = { status: 1 }
var guest = { status: 0 }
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
playerMock.hasCurrentBackFrame = true
var oldFadeStarts = otherFadeStarted
backFinished()
check(!fadeOverlayMock.visible && stackMock.currentPage === base && timerMock.interval === 5000,
      "current frame remains visible without capturing blur")
gestureBackResult(0)
check(timerMock.running && timerMock.interval === 5000 && stackMock.currentPage === base,
      "current frame waits for the actual new frame rather than a fixed delay")
newFrame = true
frameChanged()
check(!timerMock.running && stackMock.currentPage === guest && otherFadeStarted === oldFadeStarts,
      "new frame immediately replaces current preview without blur")
guestReady()
backFinished()
newFrame = true
frameChanged()
gestureBackResult(0)
check(!timerMock.running && stackMock.currentPage === guest,
      "a frame that arrives before the result is released immediately")
guestReady()
playerMock.hasCurrentBackFrame = false
playerMock.hasBackPreview = true
backFinished()
gestureBackResult(0)
check(timerMock.running && timerMock.interval === 5000 && stackMock.currentPage === base,
      "previous screen waits for a new frame without a blur animation")
newFrame = true
frameChanged()
check(!timerMock.running && stackMock.currentPage === guest &&
      otherFadeStarted === oldFadeStarts,
      "previous screen is replaced immediately on the new frame")
guestReady()
backFinished()
newFrame = true
frameChanged()
gestureBackResult(0)
check(!timerMock.running && stackMock.currentPage === guest,
      "previous preview handles a frame arriving before the Back result")
guestReady()
backFinished()
gestureBackResult(0)
frameTimeout()
check(!timerMock.running && stackMock.currentPage === guest,
      "a missing new frame still times out")
guestReady()
playerMock.hasBackPreview = false


source = fs.OpenTextFile(WScript.Arguments(0), 1)
eval(source.ReadAll())
source.Close()
base.status = 1
base.navigationError = false
guest.status = 0
stackMock.busy = false
stackMock.currentPage = base

playerMock.androidUiOnly = true
playerMock.hasBackPreview = true
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, null, fadeOverlayMock)
update()
guestReady()
backFinished()
newFrame = true
frameChanged()
gestureBackResult(0)
check(stackMock.currentPage === guest && !timerMock.running,
      "Android-only mode releases the previous frame immediately")
guestReady()
playerMock.hasBackPreview = false
playerMock.backNavigationRootState = 2
var managerReturnsBeforeRoot = managerReturns
stackMock.currentPage = base
initialize(stackMock, base, component, playerMock, hostMock, 2, 1, timerMock,
           null, function() { ++managerReturns }, fadeOverlayMock)
guestPage = guest
armed = true
moving = false
stackMock.busy = false
base.status = 1
guest.status = 0
update()
gestureBackResult(0)
check(managerReturns === managerReturnsBeforeRoot + 1 && !timerMock.running && closing,
      "confirmed root Back returns directly to the manager from Android-only mode")
playerMock.backNavigationRootState = 0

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
