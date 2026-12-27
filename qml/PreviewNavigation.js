var stack = null
var basePage = null
var pageComponent = null
var player = null
var pickerHost = null
var immediate = null
var activeStatus = null
var guestPage = null
var armed = false
var moving = false
var closing = false
var pendingPicker = null
var waitingForFrame = false
var waitingForResult = false
var backInFlight = false
var minimizeWhenReady = false
var frameTimer = null
var backFadeOverlay = null
var returnedDuringWait = false
var fallbackFadeKind = ""
var frameReceivedDuringWait = false
var framePreview = false
var guestProperties = null
var backgroundAction = null
var rootReturnPending = false

function initialize(pageStack, base, component, preview, host, immediateAction, active, timer, properties, onBackground, fadeOverlay) {
    stack = pageStack
    basePage = base
    pageComponent = component
    player = preview
    pickerHost = host
    immediate = immediateAction
    activeStatus = active
    frameTimer = timer
    backFadeOverlay = fadeOverlay
    guestProperties = properties
    backgroundAction = onBackground
    rootReturnPending = false
    guestPage = null
    armed = false
    moving = false
    closing = false
    pendingPicker = null
    waitingForFrame = false
    waitingForResult = false
    backInFlight = false
    minimizeWhenReady = false
    framePreview = false
    returnedDuringWait = false
    fallbackFadeKind = ""
    frameReceivedDuringWait = false
}

function update() {
    if (closing || !stack || basePage.navigationError)
        return

    if (waitingForFrame || stack.busy)
        return

    if (rootReturnPending) {
        rootReturnPending = false
        shutdown()
        if (backgroundAction)
            backgroundAction()
        return
    }

    if (minimizeWhenReady && guestPage && stack.currentPage !== basePage) {
        minimizeWhenReady = false
        if (backgroundAction) {
            backgroundAction()
            return
        } else if (player.backLeaveToManager)
            player.returnToManagerAfterBack()
        else
            player.minimizeAfterBack()
    }

    if (guestPage && stack.currentPage === guestPage && guestPage.status === activeStatus) {
        moving = false
        armed = true
    }

    if (stack.currentPage === basePage && basePage.status === activeStatus && !moving) {
        moving = true
        if (!guestPage) {
            guestPage = stack.pushAttached(pageComponent, guestProperties)
            if (!guestPage) {
                moving = false
                basePage.navigationError = true
                console.error("Could not create Android preview page")
                if (pendingPicker) {
                    pickerHost.showFailed(pendingPicker.properties.requestToken)
                    pendingPicker = null
                }
                return
            }
        } else if (armed) {
            armed = false
            if (player.closeOnBackGesture) {
                shutdown()
                player.closeToManager()
                return
            }
            waitingForFrame = true
            waitingForResult = true
            if (backFadeOverlay)
                backFadeOverlay.cancel()
            returnedDuringWait = false
            fallbackFadeKind = ""
            frameReceivedDuringWait = false
            framePreview = player.hasBackPreview || player.hasCurrentBackFrame
            if (!framePreview)
                fallbackFadeKind = "glass"
            frameTimer.interval = 5000
            frameTimer.restart()
            var accepted = player.requestGestureBack()
            if (accepted)
                backInFlight = true
            if (!accepted || pendingPicker)
                finishWaiting()
            return
        }
        stack.navigateForward(immediate)
    }

    if (pendingPicker && guestPage && stack.currentPage === guestPage &&
            guestPage.status === activeStatus && !stack.busy) {
        var request = pendingPicker
        pendingPicker = null
        if (!stack.push(request.page, request.properties)) {
            console.error("Could not open Android file picker")
            pickerHost.showFailed(request.properties.requestToken)
        }
    }
}

function finishWaiting() {
    if (!waitingForFrame)
        return
    waitingForFrame = false
    waitingForResult = false
    frameTimer.stop()
    player.endGestureFrameWait()
    if (backFadeOverlay && backFadeOverlay.visible)
        backFadeOverlay.cancel()
    framePreview = false
    fallbackFadeKind = ""
    frameReceivedDuringWait = false
    moving = false
    if (returnedDuringWait) {
        returnedDuringWait = false
        armed = true
    }
    update()
}

function frameChanged() {
    if (waitingForFrame && player.hasFrameAfterGestureBack()) {
        frameReceivedDuringWait = true
        if (framePreview && !waitingForResult)
            finishWaiting()
    }
}

function startPostBackWait(interval) {
    waitingForResult = false
    frameTimer.interval = interval || 500
    frameTimer.restart()
}

function gestureBackResult(result) {
    if (!backInFlight || closing)
        return
    backInFlight = false
    if (waitingForFrame && player.hasFrameAfterGestureBack())
        frameReceivedDuringWait = true
    if (result === 1) {
        minimizeWhenReady = true
        if (waitingForFrame)
            finishWaiting()
        else
            update()
        return
    }
    if (!waitingForFrame || !waitingForResult)
        return
    waitingForResult = false
    if (result === 0 && player.backNavigationRootState === 2 && backgroundAction) {
        console.info("Back preview: confirmed root, returning to manager")
        rootReturnPending = true
        if (waitingForFrame)
            finishWaiting()
        else
            update()
        return
    }
    if (result === 0) {
        if (framePreview) {
            if (frameReceivedDuringWait)
                finishWaiting()
            else
                startPostBackWait(5000)
            return
        }
        var fadeKind = fallbackFadeKind
        fallbackFadeKind = ""
        startPostBackWait()
        if (fadeKind && backFadeOverlay) {
            backFadeOverlay.start(fadeKind)
            if (!stack.busy && stack.currentPage === basePage && guestPage) {
                returnedDuringWait = true
                stack.navigateForward(immediate)
            }
        }
    } else if (result === 2) {
        finishWaiting()
    } else if (result !== 0) {
        console.error("Unexpected Android Back result: " + result)
        finishWaiting()
    } else {
        finishWaiting()
    }
}

function appBackgrounded() {
    if (closing || !player.backLeaveToManager)
        return
    backInFlight = false
    minimizeWhenReady = true
    if (waitingForFrame)
        finishWaiting()
    else
        update()
}

function frameTimeout() {
    if (!waitingForFrame || closing)
        return
    if (waitingForResult)
        console.warn("Back preview: Back result wait timed out")
    else if (!frameReceivedDuringWait) {
        console.warn("Back preview: fresh frame wait timed out")
    }
    finishWaiting()
}

function pick(page, properties, proxy) {
    if (closing || pendingPicker || (basePage && basePage.navigationError))
        return null
    if (stack && guestPage && stack.currentPage === guestPage &&
            guestPage.status === activeStatus && !stack.busy)
        return stack.push(page, properties)
    pendingPicker = { page: page, properties: properties }
    if (waitingForFrame)
        finishWaiting()
    return proxy
}

function shutdown() {
    closing = true
    rootReturnPending = false
    if (waitingForFrame)
        player.endGestureFrameWait()
    waitingForFrame = false
    waitingForResult = false
    backInFlight = false
    minimizeWhenReady = false
    frameReceivedDuringWait = false
    if (frameTimer)
        frameTimer.stop()
    if (backFadeOverlay)
        backFadeOverlay.cancel()
    framePreview = false
    returnedDuringWait = false
    pendingPicker = null
}
