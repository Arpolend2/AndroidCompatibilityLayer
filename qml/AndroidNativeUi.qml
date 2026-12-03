import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0 as Aurora

Item {
    id: bridge
    property var host
    property var stack
    property var navigation
    property int allowedOrientations
    property var activePage: null
    property var activeSplitHost: null
    property int activeId: 0
    property var pendingModel: null
    property bool pendingPage: false
    property bool closing: false
    property bool closingStarted: false
    property bool actionSent: false
    property bool hostLost: false
    property var activeMenu: null
    property var activeTextEditor: null
    property var activeAppBar: null
    property int toastId: 0
    property var toastItem: null

    Component.onCompleted: host.setNativeUiReady(true)
    Component.onDestruction: {
        host.setNativeUiReady(false)
        webViews.clear()
    }
    AndroidWebViewHost {
        id: webViews
        host: bridge.host
    }

    function send(id, action, value) {
        if (!host.nativeUiAction(id, action, value))
            console.error("Native UI action was not accepted", id, action)
    }
    function finishClose() {
        if (!closing || closingStarted) return
        if (activeMenu) {
            var menu = activeMenu
            activeMenu = null
            release()
            dismissMenu(menu)
            return
        }
        if (activeTextEditor) {
            closingStarted = true
            var editor = activeTextEditor
            activeTextEditor = null
            editor.enabled = false
            editor.visible = false
            editor.destroy()
            release()
            return
        }
        if (activeSplitHost) {
            if (!activePage) {
                if (!pendingPage) {
                    var pendingSplitHost = activeSplitHost
                    activeSplitHost = null
                    pendingSplitHost.destroy()
                    release()
                }
                return
            }
            closingStarted = true
            var splitHost = activeSplitHost
            activeSplitHost = null
            activePage = null
            splitHost.destroy()
            release()
            return
        }
        if (!activePage) {
            if (!pendingPage) release()
            return
        }
        if (!navigation) return
        if (navigation.busy) {
            if (!closeWait.running && !closeWait.expired) closeWait.start()
            return
        }
        closeWait.stop()
        closeWait.expired = false
        if (activePage.isDatePicker && activePage._yearSelectionPage &&
                navigation.currentPage === activePage._yearSelectionPage) {
            navigation.pop()
            return
        }
        if (navigation.currentPage !== activePage) return
        closingStarted = true
        if (activePage.isDialog) activePage.close()
        else navigation.pop()
    }
    function inspectPage() {
        if (activeMenu && navigation && !navigation.busy && activeMenu.parent !== navigation.currentPage) {
            leaveMenu()
            return
        }
        if (activeSplitHost) {
            if (!navigation || navigation.busy || activeSplitHost.originPage !== navigation.currentPage) return
            finishClose()
            return
        }
        if (!activePage || !navigation || navigation.busy) return
        var page = activePage
        var found = navigation.find(function(candidate) { return candidate === page })
        if (found) {
            finishClose()
            return
        }
        pageGone(page)
    }
    function pageGone(page) {
        if (activePage !== page) return
        activePage = null
        if (closing) release()
        else if (!actionSent) {
            actionSent = true
            send(activeId, 3, -1)
        }
    }
    function splitHostGone(splitHost) {
        if (activeSplitHost !== splitHost) return
        activeSplitHost = null
        if (closing) release()
        else if (!actionSent) {
            pendingPage = false
            actionSent = true
            send(activeId, 3, -1)
        }
    }
    function mapScreenRect(source, pageWidth, pageHeight, collapseTall) {
        var rect = { x: pageWidth / 2, y: pageHeight / 2, width: 1, height: 1 }
        var screenWidth = source ? Number(source.screenWidth) : 0
        var screenHeight = source ? Number(source.screenHeight) : 0
        if (source && screenWidth > 0 && screenHeight > 0 && Number(source.width) > 0 && Number(source.height) > 0) {
            var scale = Math.min(pageWidth / screenWidth, pageHeight / screenHeight)
            rect.x = (pageWidth - screenWidth * scale) / 2 + (Number(source.x) || 0) * scale
            rect.y = (pageHeight - screenHeight * scale) / 2 + (Number(source.y) || 0) * scale
            rect.width = Number(source.width) * scale
            rect.height = Number(source.height) * scale
            if (collapseTall && rect.height > pageHeight / 2) {
                rect.y += rect.height / 2
                rect.height = 1
            }
        }
        rect.width = Math.max(1, Math.min(rect.width, pageWidth))
        rect.height = Math.max(1, Math.min(rect.height, pageHeight))
        rect.x = Math.max(0, Math.min(rect.x, pageWidth - rect.width))
        rect.y = Math.max(0, Math.min(rect.y, pageHeight - rect.height))
        return rect
    }
    function menuAnchorRect(source, pageWidth, pageHeight) {
        return mapScreenRect(source, pageWidth, pageHeight, true)
    }
    function textAnchorRect(source, pageWidth, pageHeight) {
        return mapScreenRect(source, pageWidth, pageHeight, false)
    }
    function plainText(item) {
        if (!item) return
        if (item.textFormat !== undefined && item.truncationMode !== undefined) item.textFormat = Text.PlainText
        for (var i = 0; i < item.children.length; i++) plainText(item.children[i])
    }
    function openMenu(id, data) {
        var page = navigation && navigation.currentPage ? navigation.currentPage : null
        var anchor = page ? menuAnchor.createObject(page, { source: data.anchor || null }) : null
        var menu = anchor ? menuPopup.createObject(page, { requestId: id, model: data, anchorItem: anchor }) : null
        if (!menu) {
            if (anchor) anchor.destroy()
            console.error("Cannot create native menu", id)
            send(id, 4, 0)
            return
        }
        activeMenu = menu
        menu.placementPending = true
        menu.layoutPending = true
        menu.open(anchor)
    }
    function openTextEditor(id, data) {
        var editor = navigation && navigation.currentPage
                ? textEditor.createObject(toastLayer, { requestId: id, model: data }) : null
        if (!editor) {
            console.error("Cannot create native text editor", id)
            send(id, 4, 0)
            return
        }
        activeTextEditor = editor
    }
    function openTabletDialog(id, data) {
        var page = navigation && navigation.currentPage ? navigation.currentPage : null
        if (!page) return false
        var splitHost = tabletDialogHost.createObject(page, {
            requestId: id, model: data, originPage: page
        })
        if (!splitHost) {
            console.error("Cannot create tablet dialog SplitView", id)
            return false
        }
        return true
    }
    function textEditorGone(editor) {
        if (activeTextEditor !== editor) return
        activeTextEditor = null
        if (closing) release()
        else if (!actionSent) {
            actionSent = true
            send(activeId, 2, 0)
        }
    }
    function placeMenu() {
        var menu = activeMenu
        if (!menu || closing || menu.disposed || menu.hiding) return
        if (!menu.opened) {
            menu.placementPending = true
            return
        }
        menu.placementPending = false
        // PopupPage samples its initial layout on show; restore it after asynchronous Compose rows arrive.
        var collapsedHeight = menu._pinnedToScreen
                ? Math.max(Screen.height, Screen.width) * 0.3333
                : Math.min(menu.preferredHeight, menu.implicitHeight)
        if (collapsedHeight > 0) menu._collapsedHeight = collapsedHeight
        if (menu.layoutPending && menu._currentPage && menu._currentPage._defaultState)
            menu._currentPage._defaultState()
        menu.layoutPending = false
        menu.open(menu.anchorItem)
    }
    function menuReshaped(menu) {
        var model = menu.model || {}
        var shape = (model.items ? model.items.length : 0) + ":" + !!model.nested + ":"
                + (model.header !== false && !model.nested ? model.title || "" : "")
        if (shape === menu.shape) return
        var initial = menu.shape === ""
        menu.shape = shape
        if (menu === activeMenu) {
            menu.layoutPending = true
            if (!initial) menuPlacement.restart()
        }
    }
    function menuSelect(menu, index) {
        if (menu === activeMenu && !menu.hiding && !closing && !actionSent)
            send(menu.requestId, 1, menu.model.revision * 65536 + index)
    }
    function menuBack(menu) {
        if (menu === activeMenu && !menu.hiding && !closing && !actionSent)
            send(menu.requestId, 3, -menu.model.revision - 1)
    }
    function menuClosed(menu) {
        if (menu !== activeMenu) {
            disposeMenu(menu)
            return
        }
        if (!closing && !actionSent) {
            actionSent = true
            send(activeId, 3, -1)
        }
    }
    function menuGone(menu) {
        if (activeMenu !== menu) return
        activeMenu = null
        if (closing) release()
        else if (!actionSent) {
            actionSent = true
            send(activeId, 3, -1)
        }
    }
    function leaveMenu() {
        var menu = activeMenu
        if (!closing && !actionSent) {
            actionSent = true
            send(activeId, 3, -1)
        }
        dismissMenu(menu)
    }
    function dismissMenu(menu) {
        if (!menu || menu.disposed) return
        if (menu.opened && !menu.hiding) menu.close()
        else if (!menu.opened) disposeMenu(menu)
    }
    function disposeMenu(menu) {
        if (!menu || menu.disposed) return
        menu.disposed = true
        var anchor = menu.anchorItem
        menu.destroy()
        if (anchor) anchor.destroy()
    }
    function release() {
        var id = activeId
        activePage = null
        activeSplitHost = null
        activeTextEditor = null
        activeId = 0
        pendingModel = null
        pendingPage = false
        closing = false
        closingStarted = false
        actionSent = false
        closeWait.stop()
        closeWait.expired = false
        if (id && !hostLost) host.nativeUiClosed(id)
    }
    function receive(operation, id, payload) {
        if (operation === 9 || operation === 10 || operation === 11 || operation === 12) {
            webViews.receive(operation, id, payload)
            return
        }
        if (operation === 8) {
            if (activeAppBar && activeAppBar.requestId === id) {
                activeAppBar.destroy()
                activeAppBar = null
            }
            if (!hostLost) host.nativeUiClosed(id)
            return
        }
        if (operation === 6 || operation === 7) {
            var barData
            try { barData = JSON.parse(payload) }
            catch (error) {
                console.error("Invalid native AppBar model", error)
                send(id, 4, 0)
                return
            }
            if (!barData || !barData.anchor || !Array.isArray(barData.items)) {
                console.error("Invalid native AppBar contents", id)
                send(id, 4, 0)
                return
            }
            if (operation === 7) {
                if (activeAppBar && activeAppBar.requestId === id)
                    activeAppBar.model = barData
                else console.error("Native AppBar update for unknown request", id)
                return
            }
            if (activeAppBar || !navigation || !navigation.currentPage) {
                console.error("Native AppBar cannot be displayed", id)
                send(id, 4, 0)
                return
            }
            hostLost = false
            activeAppBar = appBarOverlay.createObject(toastLayer, {
                requestId: id, model: barData, originPage: navigation.currentPage
            })
            if (!activeAppBar) {
                console.error("Cannot create native AppBar", id)
                send(id, 4, 0)
            }
            return
        }
        if (operation === 5) {
            if (toastId === id) {
                if (toastItem) toastItem.destroy()
                toastItem = null
                toastId = 0
            }
            if (!hostLost) host.nativeUiClosed(id)
            return
        }
        if (operation === 4) {
            var toastData
            try { toastData = JSON.parse(payload) }
            catch (error) {
                console.error("Invalid native toast model", error)
                send(id, 4, 0)
                return
            }
            if (toastId || !toastData || typeof toastData.text !== "string") {
                console.error("Native toast cannot be displayed", id)
                send(id, 4, 0)
                return
            }
            toastId = id
            toastNotice.text = toastData.text
            var component = Qt.createComponent("file:///usr/lib/qt5/qml/Sailfish/Silica/private/NoticeItem.qml")
            if (component.status === Component.Ready)
                toastItem = component.createObject(toastLayer,
                        { notice: toastNotice, enabled: false, objectName: "nativeUiToast" })
            if (!toastItem) {
                console.error("Cannot create native toast:", component.errorString())
                send(id, 4, 0)
            }
            return
        }
        if (operation === 3) {
            if (activeId === id) {
                closing = true
                finishClose()
            }
            return
        }
        var data
        try { data = JSON.parse(payload) }
        catch (error) {
            console.error("Invalid native UI model", error)
            if (operation === 1 && !activeId) activeId = id
            send(id, 4, 0)
            return
        }
        if (operation === 2) {
            if (activeId === id) {
                pendingModel = data
                if (activeMenu) activeMenu.model = data
                else if (activeTextEditor) activeTextEditor.model = data
                else if (activePage) activePage.model = data
            } else console.error("Native UI update for unknown request", id)
            return
        }
        if (operation !== 1 || activeId || (data.kind !== "menu" && data.kind !== "dialog" && data.kind !== "progress"
                                             && data.kind !== "timePicker" && data.kind !== "datePicker"
                                             && data.kind !== "textEditor")) {
            console.error("Native UI request cannot be displayed", id)
            if (operation === 1 && !activeId) activeId = id
            send(id, 4, 0)
            return
        }
        var component = data.kind === "timePicker" ? timePickerPage
                      : data.kind === "datePicker" ? datePickerPage : dialogPage
        activeId = id
        pendingModel = data
        pendingPage = data.kind !== "menu" && data.kind !== "textEditor"
        closing = false
        closingStarted = false
        actionSent = false
        hostLost = false
        if (data.kind === "menu") openMenu(id, data)
        else if (data.kind === "textEditor") openTextEditor(id, data)
        else if (component === dialogPage && Screen.sizeCategory >= Screen.Large) {
            if (!openTabletDialog(id, data)) {
                pendingPage = false
                send(id, 4, 0)
            }
        } else if (!stack.push(component, { requestId: id, model: data })) {
            pendingPage = false
            send(id, 4, 0)
        }
    }
    function attach(page) {
        if (activeId !== page.requestId) {
            console.error("Native UI page has a stale request", page.requestId)
            return
        }
        activePage = page
        pendingPage = false
        page.model = pendingModel
        finishClose()
    }
    Connections {
        target: bridge.host
        onNativeUiRequest: bridge.receive(operation, id, payload)
        onNativeUiHostLost: {
            bridge.hostLost = true
            webViews.clear()
            if (bridge.activeAppBar) bridge.activeAppBar.destroy()
            bridge.activeAppBar = null
            if (bridge.toastItem) bridge.toastItem.destroy()
            bridge.toastItem = null
            bridge.toastId = 0
            if (bridge.activeId) {
                bridge.closing = true
                bridge.finishClose()
            }
        }
    }
    Notice { id: toastNotice; anchor: Notice.Bottom }
    Item {
        id: toastLayer
        parent: bridge.navigation && bridge.navigation.currentPage ? bridge.navigation.currentPage : null
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        z: bridge.activeMenu && bridge.activeMenu.contentItem && bridge.activeMenu.contentItem.parent
           && bridge.activeMenu.contentItem.parent.parent === parent
           ? Math.min(100000, bridge.activeMenu.contentItem.parent.z - 1) : 100000
    }
    Component {
        id: appBarOverlay
        Item {
            id: appBarItem
            objectName: "nativeUiAppBarOverlay"
            property int requestId
            property var model: ({})
            property var originPage
            property bool acknowledged: false
            property bool failed: false
            readonly property var targetRect: bridge.mapScreenRect(model.anchor,
                                                                    parent ? parent.width : 0,
                                                                    parent ? parent.height : 0, false)
            x: targetRect.x
            y: targetRect.y
            width: targetRect.width
            height: targetRect.height
            z: 1
            visible: acknowledged && !failed && bridge.navigation
                     && bridge.navigation.currentPage === originPage
                     && (bridge.activeId === 0 || bridge.activeMenu !== null)
            enabled: bridge.activeMenu === null
            onEnabledChanged: {
                if (enabled && acknowledged && !failed) {
                    appBar.open()
                    console.info("Native UI: Aurora AppBar restored after popup")
                }
            }
            onVisibleChanged: {
                if (visible && enabled && acknowledged && !failed && !appBar.opened) {
                    appBar.open()
                    console.info("Native UI: Aurora AppBar restored on return")
                }
            }
            function findGesture(item) {
                if (item.verticalGesture !== undefined && item.horizontalGesture !== undefined
                        && item.activeIndex !== undefined) return item
                for (var i = 0; i < item.children.length; i++) {
                    var found = findGesture(item.children[i])
                    if (found) return found
                }
                return null
            }
            function findGestureSpace(item, found) {
                if (!item || found.length > 1) return
                if (item.zoneDiameter !== undefined && item.zoneDiameterMax !== undefined
                        && item.zoneCenterPadding !== undefined) found.push(item)
                var children = item.children
                if (!children) return
                for (var i = 0; i < children.length; i++) findGestureSpace(children[i], found)
            }
            function gesturePoint(gesture, space) {
                return space.mapToItem(parent, gesture.horizontalGesture.currentCoordinate,
                                       gesture.verticalGesture.currentCoordinate)
            }
            function selectAction(button, mouse, index) {
                var value = model.revision * 65536 + index
                var gesture = findGesture(appBar)
                var point = null
                if (gesture && gesture.status !== 0 && gesture.activeIndex >= 0) {
                    var root = parent
                    while (root.parent) root = root.parent
                    var spaces = []
                    findGestureSpace(root.safeZone || root, spaces)
                    if (spaces.length === 1 && gesture.horizontalGesture && gesture.verticalGesture
                            && isFinite(gesture.horizontalGesture.currentCoordinate)
                            && isFinite(gesture.verticalGesture.currentCoordinate)) {
                        point = gesturePoint(gesture, spaces[0])
                        console.info("Native UI: Aurora AppBar gesture coordinates mapped")
                    } else {
                        console.warn("Native UI: Aurora AppBar gesture coordinate space unavailable")
                    }
                } else if (mouse && isFinite(mouse.x) && isFinite(mouse.y)) {
                    point = button.mapToItem(parent, mouse.x, mouse.y)
                }
                if (!point) {
                    bridge.send(requestId, 1, value)
                    return
                }
                var screenWidth = Number(model.anchor.screenWidth)
                var screenHeight = Number(model.anchor.screenHeight)
                if (!(screenWidth > 0 && screenHeight > 0 && parent.width > 0 && parent.height > 0)) {
                    console.warn("Native UI: Aurora AppBar gesture coordinate space unavailable")
                    bridge.send(requestId, 1, value)
                    return
                }
                var scale = Math.min(parent.width / screenWidth, parent.height / screenHeight)
                var x = Math.max(0, Math.min(screenWidth - 1,
                        Math.round((point.x - (parent.width - screenWidth * scale) / 2) / scale)))
                var y = Math.max(0, Math.min(screenHeight - 1,
                        Math.round((point.y - (parent.height - screenHeight * scale) / 2) / scale)))
                if (!bridge.host.nativeUiTextAction(requestId, JSON.stringify({value: value, x: x, y: y})))
                    console.error("Native AppBar action point was not accepted", requestId)
            }
            function checkIcons() {
                if (failed) return false
                var waiting = false
                var logo = appBar.iconContainer.imageItem
                if (String(logo.source) !== "") {
                    if (logo.status === Image.Error) {
                        failed = true
                        console.error("Native AppBar logo failed", requestId)
                        bridge.send(requestId, 4, 0)
                        return false
                    }
                    if (logo.status !== Image.Ready) waiting = true
                }
                for (var i = 0; i < appBar.content.length; i++) {
                    var child = appBar.content[i]
                    if (child.objectName !== "nativeUiAppBarButton" || String(child.icon.source) === "") continue
                    if (child.icon.status === Image.Error) {
                        failed = true
                        console.error("Native AppBar icon failed", requestId)
                        bridge.send(requestId, 4, 0)
                        return false
                    }
                    if (child.icon.status !== Image.Ready) waiting = true
                }
                return !waiting
            }
            function checkButtonLayout() {
                if (!model.strictLayout) return true
                if (!model.items || actionsRepeater.count !== model.items.length || appBar.width <= 0) return false
                var previousRight = -1
                for (var i = 0; i < actionsRepeater.count; i++) {
                    var button = actionsRepeater.itemAt(i)
                    if (!button || button.width <= 0 || button.height <= 0) return false
                    var left = button.mapToItem(appBar, 0, 0).x
                    var right = button.mapToItem(appBar, button.width, 0).x
                    if (left < -0.5 || right > appBar.width + 0.5 || right <= left
                            || left < previousRight - 0.5) return false
                    previousRight = right
                }
                return true
            }
            Aurora.AppBar {
                id: appBar
                objectName: "nativeUiAppBar"
                width: appBarItem.width
                background: true
                headerText: appBarItem.model.title || ""
                subHeaderText: appBarItem.model.subtitle || ""
                iconContainer.imageItem.source: appBarItem.model.logo || ""
                transform: Scale { yScale: appBar.height > 0 ? appBarItem.height / appBar.height : 1 }
                Aurora.AppBarSpacer {}
                Repeater {
                    id: actionsRepeater
                    model: appBarItem.model.items || []
                    delegate: Aurora.AppBarButton {
                        id: actionButton
                        objectName: "nativeUiAppBarButton"
                        text: modelData.icon ? "" : (modelData.text || "")
                        context: modelData.description || modelData.text || ""
                        icon.source: modelData.icon || ""
                        icon.opacity: modelData.iconAlpha === undefined ? 1 : modelData.iconAlpha / 255
                        icon.transform: Scale {
                            origin.x: actionButton.icon.width / 2
                            xScale: modelData.iconMirrored === true ? -1 : 1
                        }
                        enabled: modelData.enabled === true
                        onClicked: appBarItem.selectAction(actionButton, mouse, index)
                        Connections {
                            target: icon
                            onStatusChanged: appBarItem.checkIcons()
                        }
                        Connections {
                            target: appBar.iconContainer.imageItem
                            onStatusChanged: appBarItem.checkIcons()
                        }
                        Component.onCompleted: bridge.plainText(actionButton)
                    }
                }
            }
            Connections {
                target: appBarItem.findGesture(appBar)
                onStatusChanged: {
                    if (target.status === 0) appBarRestore.restart()
                }
            }
            Timer {
                id: appBarRestore
                interval: 0
                onTriggered: {
                    var gesture = appBarItem.findGesture(appBar)
                    if (appBarItem.visible && appBarItem.enabled && appBarItem.acknowledged
                            && !appBarItem.failed && !appBar.opened
                            && (!gesture || gesture.status === 0)) {
                        appBar.open()
                        console.info("Native UI: Aurora AppBar restored on return")
                    }
                }
            }
            Timer {
                interval: 50
                repeat: true
                running: true
                onTriggered: {
                    if (appBarItem.failed) { stop(); return }
                    if (!appBarItem.checkIcons()) return
                    if (!appBarItem.checkButtonLayout()) return
                    if (!bridge.navigation || bridge.navigation.currentPage !== appBarItem.originPage
                            || bridge.activeId !== 0 || !appBar._pageActive) return
                    stop()
                    if (appBar.height <= 0 || !appBarItem.originPage
                            || !bridge.host.nativeUiAction(appBarItem.requestId, 1, -1)) {
                        console.error("Native AppBar did not become ready", appBarItem.requestId)
                        bridge.send(appBarItem.requestId, 4, 0)
                    } else {
                        appBarItem.acknowledged = true
                        bridge.plainText(appBar)
                        console.info("Native UI: Aurora AppBar ready")
                    }
                }
            }
            Timer {
                property int invalidChecks: 0
                interval: 50
                repeat: true
                running: appBarItem.model.strictLayout === true && !appBarItem.failed
                onTriggered: {
                    if (appBarItem.checkButtonLayout()) invalidChecks = 0
                    else if (++invalidChecks >= 4) {
                        appBarItem.failed = true
                        console.error("Native AppBar buttons do not fit", appBarItem.requestId)
                        bridge.send(appBarItem.requestId, 4, 0)
                    }
                }
            }
        }
    }
    Component {
        id: textEditor
        Item {
            id: textEditorItem
            objectName: "nativeUiAppTextEditor"
            clip: true
            property int requestId
            property var model: ({})
            property var page: bridge.navigation ? bridge.navigation.currentPage : null
            property real textScale: 1.0
            function place() {
                if (!page || !model || !model.anchor) return
                var rect = bridge.textAnchorRect(model.anchor, page.width, page.height)
                var screenWidth = Number(model.anchor.screenWidth) || 0
                var screenHeight = Number(model.anchor.screenHeight) || 0
                textScale = screenWidth > 0 && screenHeight > 0
                        ? Math.min(page.width / screenWidth, page.height / screenHeight) : 1.0
                x = rect.x
                y = rect.y
                width = rect.width
                height = rect.height
            }
            function geometryChanged() {
                place()
                if (bridge.activeTextEditor === textEditorItem && textEditorItem.model.editor.keyboardVisible !== false) {
                    geometryTimer.restart()
                    if (appTextInputLoader.item) appTextInputLoader.item.forceActiveFocus()
                }
            }
            onModelChanged: place()
            onPageChanged: place()
            Connections {
                target: textEditorItem.page
                onWidthChanged: textEditorItem.geometryChanged()
                onHeightChanged: textEditorItem.geometryChanged()
            }
            Loader {
                id: appTextInputLoader
                anchors.fill: parent
                sourceComponent: textEditorItem.model.editor && textEditorItem.model.editor.multiline
                                 ? appTextAreaComponent : appTextFieldComponent
                onLoaded: {
                    if (!bridge.host.attachNativeTextInput(item._editor, textEditorItem.requestId,
                                                           textEditorItem.model.editor)) {
                        bridge.send(textEditorItem.requestId, 4, 0)
                        return
                    }
                    item.forceActiveFocus()
                }
            }
            Repeater {
                model: textEditorItem.model.icons || []
                Image {
                    objectName: "nativeUiAppTextIcon"
                    x: Number(modelData.x) * textEditorItem.width / Math.max(1, Number(textEditorItem.model.anchor.width))
                    y: Number(modelData.y) * textEditorItem.height / Math.max(1, Number(textEditorItem.model.anchor.height))
                    width: Number(modelData.width) * textEditorItem.width / Math.max(1, Number(textEditorItem.model.anchor.width))
                    height: Number(modelData.height) * textEditorItem.height / Math.max(1, Number(textEditorItem.model.anchor.height))
                    source: modelData.source
                    fillMode: Image.PreserveAspectFit
                }
            }
            Component {
                id: appTextFieldComponent
                TextField {
                    objectName: "nativeUiAppTextInput"
                    anchors.fill: parent
                    enabled: !!textEditorItem.model.editor && textEditorItem.model.editor.enabled
                    labelVisible: false
                    placeholderText: textEditorItem.model.editor ? textEditorItem.model.editor.hint : ""
                    description: textEditorItem.model.editor ? textEditorItem.model.editor.error : ""
                    textMargin: 0
                    textLeftMargin: Math.max(0, Number(textEditorItem.model.anchor.paddingLeft || 0)
                                              * textEditorItem.textScale)
                    textRightMargin: Math.max(0, Number(textEditorItem.model.anchor.paddingRight || 0)
                                               * textEditorItem.textScale)
                    font.pixelSize: Number(textEditorItem.model.anchor.textSize || 0) > 0
                            ? Math.max(1, Math.round(Number(textEditorItem.model.anchor.textSize)
                                                     * textEditorItem.textScale)) : Theme.fontSizeMedium
                    EnterKey.onClicked: bridge.host.nativeTextImeAction(textEditorItem.requestId)
                }
            }
            Component {
                id: appTextAreaComponent
                TextArea {
                    objectName: "nativeUiAppTextArea"
                    anchors.fill: parent
                    enabled: !!textEditorItem.model.editor && textEditorItem.model.editor.enabled
                    labelVisible: false
                    placeholderText: textEditorItem.model.editor ? textEditorItem.model.editor.hint : ""
                    description: textEditorItem.model.editor ? textEditorItem.model.editor.error : ""
                    textMargin: 0
                    textLeftMargin: Math.max(0, Number(textEditorItem.model.anchor.paddingLeft || 0)
                                              * textEditorItem.textScale)
                    textRightMargin: Math.max(0, Number(textEditorItem.model.anchor.paddingRight || 0)
                                               * textEditorItem.textScale)
                    font.pixelSize: Number(textEditorItem.model.anchor.textSize || 0) > 0
                            ? Math.max(1, Math.round(Number(textEditorItem.model.anchor.textSize)
                                                     * textEditorItem.textScale)) : Theme.fontSizeMedium
                    EnterKey.onClicked: bridge.host.nativeTextImeAction(textEditorItem.requestId)
                }
            }
            Timer {
                id: geometryTimer
                interval: 300
                onTriggered: {
                    if (bridge.activeTextEditor === textEditorItem && !bridge.closing
                            && textEditorItem.model.editor.keyboardVisible !== false
                            && appTextInputLoader.item && !appTextInputLoader.item.focus)
                        appTextInputLoader.item.forceActiveFocus()
                }
            }
            Component.onCompleted: place()
            Component.onDestruction: bridge.textEditorGone(textEditorItem)
        }
    }
    Connections {
        target: bridge.navigation
        onBusyChanged: { bridge.finishClose(); inspectTimer.restart() }
        onCurrentPageChanged: { bridge.finishClose(); inspectTimer.restart() }
    }
    Timer { id: inspectTimer; interval: 0; onTriggered: bridge.inspectPage() }
    Timer {
        id: closeWait
        property bool expired: false
        interval: 2000
        onTriggered: {
            expired = true
            if (!bridge.closing || !bridge.navigation) return
            if (bridge.navigation.busy) bridge.navigation.completeAnimation()
            if (bridge.navigation.busy)
                console.warn("Native UI close is waiting for the page stack")
            else bridge.finishClose()
        }
    }
    Timer { id: menuPlacement; interval: 0; onTriggered: bridge.placeMenu() }
    Component {
        id: menuAnchor
        Item {
            id: anchorItem
            objectName: "nativeUiMenuAnchor"
            property var source: null
            readonly property var rect: bridge.menuAnchorRect(source, parent ? parent.width : 0,
                                                              parent ? parent.height : 0)
            enabled: false
            x: rect.x
            y: rect.y
            width: rect.width
            height: rect.height
            onRectChanged: if (bridge.activeMenu && bridge.activeMenu.anchorItem === anchorItem) menuPlacement.restart()
        }
    }
    Component {
        id: menuPopup
        Aurora.PopupMenu {
            id: menuItem
            objectName: "nativeUiPopupMenu"
            property int requestId
            property var model: ({})
            property Item anchorItem
            property bool hiding: false
            property bool disposed: false
            property bool placementPending: false
            property bool layoutPending: false
            property string shape: ""
            headerText: menuItem.model.header !== false && !menuItem.model.nested ? menuItem.model.title || "" : ""
            onModelChanged: bridge.menuReshaped(menuItem)
            onAboutToShow: hiding = false
            onOpened: {
                console.log("ACL aurora-style: popup menu opened id=" + requestId
                            + " rows=" + (model.items ? model.items.length : 0))
                if (placementPending && bridge.activeMenu === menuItem) bridge.placeMenu()
            }
            onAboutToHide: hiding = true
            onClosed: bridge.menuClosed(menuItem)
            Component.onCompleted: {
                bridge.plainText(menuItem)
                bridge.menuReshaped(menuItem)
            }
            Component.onDestruction: bridge.menuGone(menuItem)
            Aurora.PopupMenuItem {
                objectName: "nativeUiMenuBack"
                visible: !!menuItem.model.nested
                text: menuItem.model.title || qsTr("Back")
                icon.source: "image://theme/icon-m-left"
                closeOnClick: false
                onClicked: bridge.menuBack(menuItem)
            }
            Repeater {
                model: menuItem.model.items || []
                Aurora.PopupMenuItem {
                    id: menuRow
                    objectName: "nativeUiMenuItem" + index
                    text: modelData.scrollDirection < 0 ? qsTr("Previous items")
                         : modelData.scrollDirection > 0 ? qsTr("Next items") : modelData.title
                    enabled: modelData.enabled
                    icon.source: modelData.scrollDirection < 0 ? "image://theme/icon-m-up"
                                : modelData.scrollDirection > 0 ? "image://theme/icon-m-down"
                                : modelData.icon || ""
                    icon.color: undefined
                    secondaryIcon.source: modelData.submenu ? "image://theme/icon-m-right"
                                        : modelData.checkable && modelData.radio && modelData.checked
                                          ? "image://theme/icon-m-accept" : ""
                    _checkable: modelData.checkable && !modelData.radio
                    _checked: modelData.checkable && !modelData.radio && modelData.checked
                    closeOnClick: false
                    onClicked: bridge.menuSelect(menuItem, index)
                    Component.onCompleted: bridge.plainText(menuRow)
                }
            }
        }
    }
    Component {
        id: datePickerPage
        DatePickerDialog {
            id: datePageItem
            objectName: "nativeUiDatePicker"
            property int requestId
            property var model
            readonly property bool isDialog: true
            readonly property bool isDatePicker: true
            allowedOrientations: bridge.allowedOrientations
            date: new Date(model.year, model.month, model.day, 12, 0, 0)
            backNavigation: model.cancelable
            readonly property int selectedDay: selectedDate.getFullYear() * 512
                                               + selectedDate.getMonth() * 32 + selectedDate.getDate()
            canAccept: model.acceptEnabled && !isNaN(selectedDate.getTime())
                       && selectedDay >= model.minDay && selectedDay <= model.maxDay
            Component.onCompleted: bridge.attach(datePageItem)
            onStatusChanged: { bridge.finishClose(); inspectTimer.restart() }
            onAccepted: {
                bridge.actionSent = true
                bridge.send(requestId, 1, model.revision * 8388608 + date.getFullYear() * 512
                            + date.getMonth() * 32 + date.getDate())
            }
            onRejected: {
                bridge.actionSent = true
                bridge.send(requestId, 3, 0)
            }
            Component.onDestruction: bridge.pageGone(datePageItem)
        }
    }
    Component {
        id: timePickerPage
        TimePickerDialog {
            id: timePageItem
            objectName: "nativeUiTimePicker"
            property int requestId
            property var model
            readonly property bool isDialog: true
            allowedOrientations: bridge.allowedOrientations
            hour: model.hour
            minute: model.minute
            hourMode: model.is24 ? DateTime.TwentyFourHours : DateTime.TwelveHours
            backNavigation: model.cancelable
            canAccept: model.acceptEnabled && model.enabled
            Component.onCompleted: bridge.attach(timePageItem)
            onStatusChanged: { bridge.finishClose(); inspectTimer.restart() }
            onAccepted: {
                bridge.actionSent = true
                bridge.send(requestId, 1, model.revision * 65536 + hour * 60 + minute)
            }
            onRejected: {
                bridge.actionSent = true
                bridge.send(requestId, 3, 0)
            }
            Component.onDestruction: {
                if (bridge.activePage === timePageItem) {
                    if (!bridge.closing && !bridge.actionSent)
                        bridge.send(requestId, 2, 0)
                    bridge.activePage = null
                    if (bridge.closing) bridge.release()
                }
            }
        }
    }
    Component {
        id: tabletDialogHost
        Item {
            id: splitDialogHost
            objectName: "nativeUiTabletDialogSplitHost"
            property int requestId
            property var model: ({})
            property var originPage
            anchors.fill: parent
            z: 100001

            function updateDisplayMode() {
                if (splitView.count < 2) return
                var activeItems = Screen.sizeCategory >= Screen.Large && width > height ? 2 : 1
                splitView.setMinActiveItems(1, Aurora.SplitView.Immediate)
                splitView.setMaxActiveItems(activeItems, Aurora.SplitView.Immediate)
                splitView.setMinActiveItems(activeItems, Aurora.SplitView.Immediate)
            }

            Component.onCompleted: {
                bridge.activeSplitHost = splitDialogHost
                splitView.push(dialogSplitBackground, {}, 6, Aurora.SplitView.Immediate)
                splitView.push(dialogPage, {
                    requestId: requestId, model: model, splitPane: true
                }, 6, Aurora.SplitView.Immediate)
                updateDisplayMode()
            }
            Component.onDestruction: bridge.splitHostGone(splitDialogHost)
            onWidthChanged: updateDisplayMode()
            onHeightChanged: updateDisplayMode()

            Aurora.SplitView {
                id: splitView
                anchors.fill: parent
                splitter: Rectangle {
                    color: Theme.rgba(Theme.highlightColor, Theme.opacityLow)
                    width: Theme.dp(2)
                }
                onCountChanged: splitDialogHost.updateDisplayMode()
            }
        }
    }
    Component {
        id: dialogSplitBackground
        Item { objectName: "nativeUiTabletDialogSplitBackground" }
    }
    Component {
        id: dialogPage
        Dialog {
            id: dialogPageItem
            objectName: "nativeUiDialog"
            property int requestId
            property var model
            property bool splitPane: false
            readonly property bool isDialog: true
            function reject() {
                if (!model.editor) {
                    if (splitPane) {
                        if (!model.cancelable || bridge.actionSent) return
                        bridge.actionSent = true
                        bridge.send(requestId, 3, 0)
                    } else bridge.navigation.navigateBack()
                    return
                }
                if (!model.cancelable || bridge.actionSent) return
                bridge.actionSent = true
                bridge.send(requestId, 3, 0)
            }
            allowedOrientations: bridge.allowedOrientations
            backNavigation: model.cancelable
            canAccept: false
            Component.onCompleted: {
                bridge.attach(dialogPageItem)
                if (model.editor) {
                    if (!bridge.host.attachNativeTextInput(nativeDialogInput._editor, requestId, model.editor))
                        bridge.send(requestId, 4, 0)
                    else nativeDialogInput.forceActiveFocus()
                }
            }
            onStatusChanged: { bridge.finishClose(); inspectTimer.restart() }
            onRejected: {
                if (bridge.actionSent) return
                bridge.actionSent = true
                bridge.send(requestId, 3, 0)
            }
            Component.onDestruction: {
                if (bridge.activePage === dialogPageItem) {
                    if (!bridge.closing && !bridge.actionSent)
                        bridge.send(requestId, 2, 0)
                    bridge.activePage = null
                    if (bridge.closing) bridge.release()
                }
            }
            SilicaFlickable {
                objectName: "nativeUiDialogFlickable"
                anchors.fill: parent
                contentHeight: dialogColumn.height
                VerticalScrollDecorator {}
                Column {
                    id: dialogColumn
                    objectName: "nativeUiDialogColumn"
                    width: parent.width
                    height: childrenRect.height
                    spacing: Theme.paddingMedium
                    DialogHeader {
                        title: dialogPageItem.model.title
                        acceptText: ""
                        cancelText: dialogPageItem.model.cancelable ? defaultCancelText : ""
                    }
                    Icon {
                        objectName: "nativeUiDialogIcon"
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: visible ? Theme.iconSizeMedium : 0
                        height: width
                        visible: !!dialogPageItem.model.icon
                        source: dialogPageItem.model.icon || ""
                        color: undefined
                        fillMode: Image.PreserveAspectFit
                        onStatusChanged: {
                            if (status === Image.Error && visible)
                                bridge.send(dialogPageItem.requestId, 4, 0)
                        }
                    }
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * Theme.horizontalPageMargin
                        text: dialogPageItem.model.message
                        visible: text.length > 0
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    BusyIndicator {
                        objectName: "nativeUiProgressBusy"
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: BusyIndicatorSize.Medium
                        running: dialogPageItem.model.kind === "progress" && dialogPageItem.model.spinner
                        visible: running
                    }
                    TextField {
                        id: nativeDialogInput
                        objectName: "nativeUiDialogInput"
                        width: parent.width
                        visible: !!dialogPageItem.model.editor
                        enabled: visible && dialogPageItem.model.editor.enabled
                        label: visible ? dialogPageItem.model.editor.hint : ""
                        placeholderText: label
                        description: visible ? dialogPageItem.model.editor.error : ""
                        EnterKey.onClicked: bridge.host.nativeTextImeAction(dialogPageItem.requestId)
                    }
                    ProgressBar {
                        objectName: "nativeUiProgressBar"
                        width: parent.width
                        visible: dialogPageItem.model.kind === "progress" && !dialogPageItem.model.spinner
                        indeterminate: visible && dialogPageItem.model.indeterminate
                        minimumValue: 0
                        maximumValue: visible ? dialogPageItem.model.max : 100
                        value: visible ? dialogPageItem.model.value : 0
                    }
                    SilicaListView {
                        id: dialogChoices
                        objectName: "nativeUiDialogChoices"
                        width: dialogColumn.width
                        height: dialogPageItem.model.choices.length * Theme.itemSizeSmall
                        interactive: false
                        model: dialogPageItem.model.choices
                        delegate: ListItem {
                            objectName: "nativeUiChoice" + index
                            width: dialogChoices.width
                            height: contentHeight
                            enabled: modelData.enabled
                            onClicked: bridge.send(dialogPageItem.requestId, 1,
                                                   dialogPageItem.model.choiceRevision * 65536 + 3 + index)
                            Label {
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * Theme.horizontalPageMargin - choiceCheck.width
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.text
                                textFormat: Text.PlainText
                                truncationMode: TruncationMode.Fade
                            }
                            Switch {
                                id: choiceCheck
                                objectName: "nativeUiMultiChoiceSwitch"
                                visible: dialogPageItem.model.choiceMode === 2
                                automaticCheck: false
                                checked: modelData.checked
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: bridge.send(dialogPageItem.requestId, 1,
                                                       dialogPageItem.model.choiceRevision * 65536 + 3 + index)
                            }
                            Icon {
                                objectName: "nativeUiSingleChoiceIndicator"
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                source: "image://theme/icon-m-accept"
                                visible: dialogPageItem.model.choiceMode === 1 && modelData.checked
                            }
                        }
                    }
                    SilicaListView {
                        id: dialogButtons
                        objectName: "nativeUiDialogButtons"
                        width: dialogColumn.width
                        height: dialogPageItem.model.buttons.length * Theme.itemSizeExtraSmall
                        interactive: false
                        model: dialogPageItem.model.buttons
                        delegate: Button {
                            objectName: "nativeUiButton" + modelData.index
                            width: dialogButtons.width
                            height: implicitHeight
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.text
                            enabled: modelData.enabled
                            onClicked: bridge.send(dialogPageItem.requestId, 1,
                                                   dialogPageItem.model.kind === "progress"
                                                   ? dialogPageItem.model.revision * 65536 + modelData.index
                                                   : modelData.index)
                        }
                    }
                }
            }
        }
    }
}
