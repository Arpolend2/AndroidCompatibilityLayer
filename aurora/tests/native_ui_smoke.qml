import QtQuick 2.0
import Sailfish.Silica 1.0
import "../../qml"

ApplicationWindow {
    id: root
    width: 800
    height: 400
    visible: true
    property var bridge
    property var menu: null
    property int depthBefore: 0
    property string anchorBefore: ""
    property real shortMenuHeight: 0
    property real tallMenuHeight: 0
    property int step: 0
    property bool failed: false
    function check(condition, message) {
        if (!condition) {
            console.error("TEST_FAIL: " + message)
            failed = true
        }
    }
    function menuChild(name) {
        return root.bridge && root.bridge.activeMenu ? root.find(root.bridge.activeMenu, name) : null
    }
    readonly property string pixel: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGP4DwQACfsD/fteaysAAAAASUVORK5CYII="
    function contextMenu(revision) {
        return {kind: "menu", title: "Context", nested: false, revision: revision,
                anchor: {x: 600, y: 40, width: 120, height: 60, screenWidth: 800, screenHeight: 400},
                items: [{title: "First", enabled: true, checkable: true, checked: true, radio: true, icon: pixel},
                        {title: "Disabled", enabled: false, checkable: false, checked: false, icon: pixel},
                        {title: "Check", enabled: true, checkable: true, checked: false, radio: false},
                        {title: "<b>Markup</b> &lt; text", enabled: true, checkable: false, checked: false,
                         submenu: true},
                        {title: "", enabled: true, scrollDirection: 1}]}
    }
    function anchoredRect(page) {
        if (!page) return "missing"
        var scale = Math.min(page.width / 800, page.height / 400)
        return Math.round((page.width - 800 * scale) / 2 + 600 * scale) + ","
                + Math.round((page.height - 400 * scale) / 2 + 40 * scale) + " " + Math.round(120 * scale) + "x"
                + Math.round(60 * scale)
    }
    function noPopup() {
        return !find(pageStack.currentPage, "nativeUiPopupMenu") && !find(pageStack.currentPage, "nativeUiMenuAnchor")
    }
    function rect(item) {
        return item ? Math.round(item.x) + "," + Math.round(item.y) + " " + Math.round(item.width) + "x"
                      + Math.round(item.height) : "missing"
    }
    function inside(item, page) {
        return !!item && !!page && item.x >= 0 && item.y >= 0 && item.x + item.width <= page.width
                && item.y + item.height <= page.height
    }
    function findText(item, text) {
        if (!item) return null
        if (item.text === text && item.textFormat !== undefined) return item
        var children = item.children
        if (!children) return null
        for (var i = 0; i < children.length; i++) {
            var result = findText(children[i], text)
            if (result) return result
        }
        return null
    }
    function tap(item) {
        var children = item ? item.children : []
        for (var i = 0; i < children.length; i++) {
            if (String(children[i]).indexOf("QQuickMouseArea") === 0) {
                children[i].clicked(null)
                return true
            }
        }
        return false
    }
    function layoutInfo(item) {
        if (!item) return "missing"
        var itemContentHeight = item.contentHeight === undefined ? "n/a" : item.contentHeight
        return "y=" + item.y + ", height=" + item.height + ", implicitHeight=" + item.implicitHeight
                + ", contentHeight=" + itemContentHeight
    }
    function find(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        var children = item.children
        if (!children) return null
        for (var i = 0; i < children.length; i++) {
            var result = find(children[i], name)
            if (result) return result
        }
        return null
    }
    function findClock(item) {
        if (!item) return null
        if (String(item).indexOf("TimePicker_QMLTYPE") === 0) return item
        var children = item.children
        if (!children) return null
        for (var i = 0; i < children.length; i++) {
            var result = findClock(children[i])
            if (result) return result
        }
        return null
    }
    function findCalendar(item) {
        if (!item) return null
        if (String(item).indexOf("DatePicker_QMLTYPE") === 0) return item
        var children = item.children
        if (!children) return null
        for (var i = 0; i < children.length; i++) {
            var result = findCalendar(children[i])
            if (result) return result
        }
        return null
    }
    Item { id: fakeYearPage }
    Item {
        id: fakeDatePage
        property bool isDatePicker: true
        property bool isDialog: true
        property var _yearSelectionPage: fakeYearPage
        property int closes: 0
        function close() { closes++; root.bridge.pageGone(fakeDatePage) }
    }
    QtObject {
        id: fakeNavigation
        property bool busy: true
        property var currentPage: fakeYearPage
        property int pops: 0
        function pop() { pops++; currentPage = fakeDatePage }
        function completeAnimation() {}
        function find(predicate) { return predicate(fakeDatePage) ? fakeDatePage : null }
    }
    QtObject {
        id: fakeHost
        property bool ready: false
        property int actionId: 0
        property int action: 0
        property int value: 0
        property int closed: 0
        property int editorId: 0
        property int imeId: 0
        signal nativeUiRequest(int operation, int id, string payload)
        signal nativeUiHostLost()
        function setNativeUiReady(value) { ready = value }
        function nativeUiAction(id, op, arg) { actionId = id; action = op; value = arg; return true }
        function nativeUiClosed(id) { closed = id }
        function attachNativeTextInput(editor, id, state) {
            editorId = id
            editor.text = state.text
            editor.select(state.selectionStart, state.selectionEnd)
            return true
        }
        function nativeTextImeAction(id) { imeId = id }
    }
    Component { id: coverPage; Page {} }
    initialPage: Component {
        Page {
            allowedOrientations: Orientation.All
            Item {
                id: testStack
                function push(component, properties) {
                    return pageStack.push(component, properties, PageStackAction.Immediate)
                }
            }
            AndroidNativeUi {
                id: ui
                host: fakeHost
                stack: testStack
                navigation: pageStack
                Component.onCompleted: root.bridge = ui
            }
        }
    }
    Timer {
        interval: 400
        repeat: true
        running: true
        onTriggered: {
            switch (root.step++) {
            case 0:
                root.check(fakeHost.ready && root.bridge, "bridge ready")
                root.depthBefore = pageStack.depth
                fakeHost.nativeUiRequest(1, 21, JSON.stringify(root.contextMenu(1)))
                break
            case 1:
                var page = pageStack.currentPage
                root.menu = root.bridge.activeMenu
                var menu = root.menu
                root.check(menu && String(menu).indexOf("PopupMenu_QMLTYPE") === 0 && menu.opened
                           && root.find(page, "nativeUiPopupMenu") === menu, "menu opens as an Aurora popup")
                root.check(!root.bridge.activePage && pageStack.depth === root.depthBefore,
                           "menu does not push a page")
                root.check(menu && root.rect(menu.anchorItem) === root.anchoredRect(page),
                           "menu anchors to the Android view (" + root.rect(menu && menu.anchorItem) + ")")
                root.check(menu && menu.headerText === "Context", "context menu header")
                var first = root.menuChild("nativeUiMenuItem0")
                var disabled = root.menuChild("nativeUiMenuItem1")
                var checkable = root.menuChild("nativeUiMenuItem2")
                var markup = root.menuChild("nativeUiMenuItem3")
                var nextItems = root.menuChild("nativeUiMenuItem4")
                root.check(first && first.enabled && disabled && !disabled.enabled
                           && Math.abs(disabled.opacity - Theme.opacityLow) < 0.01, "menu enabled states")
                root.check(first && !first._checkable
                           && String(first.secondaryIcon.source).indexOf("icon-m-accept") >= 0,
                           "checked radio item shows the Aurora accept icon")
                root.check(checkable && checkable._checkable && !checkable._checked,
                           "checkable item uses the Aurora switch")
                root.check(first && first.icon.status === Image.Ready && disabled
                           && disabled.icon.status === Image.Ready, "menu icons load")
                var markupLabel = root.findText(markup, "<b>Markup</b> &lt; text")
                root.check(markupLabel && markupLabel.textFormat === Text.PlainText
                           && String(markup.secondaryIcon.source).indexOf("icon-m-right") >= 0,
                           "menu text is plain and submenu shows an arrow")
                root.check(nextItems && nextItems.text === "Next items"
                           && String(nextItems.icon.source).indexOf("icon-m-down") >= 0,
                           "Compose paging control is rendered as a native Aurora menu item")
                var headerLabel = root.findText(menu, "Context")
                root.check(headerLabel && headerLabel.textFormat === Text.PlainText, "menu header is plain text")
                fakeHost.nativeUiRequest(4, 40, JSON.stringify({text: "Native toast"}))
                var toast = root.bridge.toastItem
                root.check(root.bridge.toastId === 40 && toast && toast.notice.text === "Native toast"
                           && toast.parent && toast.parent.parent === page && menu && toast.parent.z > menu.z
                           && menu.opened, "toast opens over native menu")
                if (toast) {
                    root.check(toast.width > 0 && toast.height > 0 && toast.x >= 0 && toast.y >= 0
                               && toast.x + toast.width <= page.width && toast.y + toast.height <= page.height,
                               "toast fits the current orientation")
                }
                fakeHost.nativeUiRequest(5, 40, "")
                root.check(!root.bridge.toastId && !root.bridge.toastItem && fakeHost.closed === 40
                           && root.bridge.activeMenu === menu && menu.opened, "toast cancel leaves menu open")
                root.check(root.tap(nextItems) && fakeHost.action === 1 && fakeHost.value === 65540 && menu
                           && menu.opened, "scroll arrow uses the current menu revision and keeps the popup open")
                root.check(root.tap(first) && fakeHost.action === 1 && fakeHost.value === 65536 && menu
                           && menu.opened, "menu selection keeps the popup until Android closes it")
                fakeHost.nativeUiRequest(2, 21, JSON.stringify({
                    kind: "menu", title: "Sub", nested: true, revision: 2,
                    items: [{title: "Child", enabled: true, checkable: false, checked: false}]}))
                break
            case 2:
                var nested = root.bridge.activeMenu
                var back = root.menuChild("nativeUiMenuBack")
                var child = root.menuChild("nativeUiMenuItem0")
                root.check(nested && nested === root.menu && nested.opened && nested.headerText === ""
                           && back && back.visible && back.text === "Sub" && child && child.text === "Child"
                           && !root.menuChild("nativeUiMenuItem1"), "nested menu replaces rows in the same popup")
                root.check(root.tap(back) && fakeHost.action === 3 && fakeHost.value === -3 && nested
                           && nested.opened, "nested back reports its displayed revision")
                fakeHost.nativeUiRequest(2, 21, JSON.stringify(root.contextMenu(3)))
                break
            case 3:
                var restored = root.bridge.activeMenu
                var restoredBack = root.menuChild("nativeUiMenuBack")
                root.check(restored && restored === root.menu && restored.opened && restored.headerText === "Context"
                           && restoredBack && !restoredBack.visible && root.menuChild("nativeUiMenuItem3"),
                           "parent menu restored after nested back")
                fakeHost.nativeUiRequest(3, 21, "")
                root.check(fakeHost.closed === 21 && !root.bridge.activeId && !root.bridge.activeMenu,
                           "CLOSE releases the menu request")
                break
            case 4:
                root.check(root.noPopup(), "closed menu is destroyed")
                root.menu = null
                fakeHost.nativeUiRequest(1, 22, JSON.stringify({
                    kind: "dialog", title: "Title", message: "Message", cancelable: false,
                    icon: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGP4DwQACfsD/fteaysAAAAASUVORK5CYII=",
                    choiceRevision: 1, choiceMode: 1, choices: [{text: "Option", checked: true, enabled: true}],
                    buttons: [{index: 0, text: "OK", enabled: true},
                              {index: 1, text: "No", enabled: false}]}))
                break
            case 5:
                var dialog = root.bridge.activePage
                root.check(dialog && dialog.objectName === "nativeUiDialog", "dialog opened")
                root.check(dialog && (dialog.width > dialog.height) === (root.width > root.height), "dialog orientation")
                root.check(dialog && !dialog.backNavigation && !dialog.canAccept, "non-cancelable")
                var dialogIcon = root.find(dialog, "nativeUiDialogIcon")
                root.check(dialogIcon && dialogIcon.visible && dialogIcon.width > 0
                           && dialogIcon.status === Image.Ready && dialogIcon.width <= dialog.width,
                           "dialog icon loads and fits the current orientation")
                var choice = root.find(dialog, "nativeUiChoice0")
                root.check(choice && choice.enabled, "native dialog choice")
                root.check(choice && root.find(choice, "nativeUiSingleChoiceIndicator")
                           && root.find(choice, "nativeUiSingleChoiceIndicator").visible,
                           "single choice uses a native selection icon")
                if (choice) choice.clicked(null)
                root.check(fakeHost.action === 1 && fakeHost.value === 65539, "dialog choice action")
                var button = root.find(dialog, "nativeUiButton0")
                var disabledButton = root.find(dialog, "nativeUiButton1")
                root.check(button && button.enabled && disabledButton && !disabledButton.enabled, "dialog enabled states")
                if (button) button.clicked(null)
                root.check(fakeHost.action === 1 && fakeHost.value === 0, "dialog button")
                fakeHost.nativeUiRequest(2, 22, JSON.stringify({
                    kind: "dialog", title: "Title", message: "Message", cancelable: false,
                    choiceRevision: 2, choiceMode: 2, choices: [{text: "Option", checked: true, enabled: true}],
                    buttons: []}))
                break
            case 6:
                var multiSwitch = root.find(root.bridge.activePage, "nativeUiMultiChoiceSwitch")
                root.check(multiSwitch && multiSwitch.visible && multiSwitch.checked,
                           "multiple choice uses a checked native switch")
                if (multiSwitch) multiSwitch.clicked(null)
                root.check(fakeHost.action === 1 && fakeHost.value === 131075 && multiSwitch.checked,
                           "switch sends action without overriding Android state")
                pageStack.completeAnimation()
                fakeHost.nativeUiRequest(3, 22, "")
                break
            case 7:
                pageStack.completeAnimation()
                if (root.bridge.activeId) {
                    root.step--
                    break
                }
                root.check(fakeHost.closed === 22 && !root.bridge.activeId, "dialog closed")
                fakeHost.action = 0
                fakeHost.nativeUiRequest(1, 23, JSON.stringify({
                    kind: "menu", nested: false, revision: 1,
                    items: [{title: "Only", enabled: true, checkable: false, checked: false}]}))
                break
            case 8:
                var centered = root.bridge.activeMenu
                var centerPage = pageStack.currentPage
                var centerRect = Math.round(centerPage.width / 2) + "," + Math.round(centerPage.height / 2) + " 1x1"
                root.check(centered && centered.opened && centered.headerText === ""
                           && root.rect(centered.anchorItem) === centerRect,
                           "menu without an anchor is centered (" + root.rect(centered && centered.anchorItem) + ")")
                if (centered) centered.close()
                break
            case 9:
                root.check(fakeHost.action === 3 && fakeHost.value === -1 && root.bridge.activeId === 23
                           && root.bridge.activeMenu && !root.bridge.activeMenu.opened,
                           "outside tap reports Back and waits for Android")
                break
            case 10:
                fakeHost.nativeUiRequest(3, 23, "")
                root.check(fakeHost.closed === 23 && !root.bridge.activeId && !root.bridge.activeMenu,
                           "back closure acknowledged")
                fakeHost.nativeUiRequest(1, 24, JSON.stringify({
                    kind: "menu", nested: false, revision: 1,
                    items: [{title: "Only", enabled: true, checkable: false, checked: false}]}))
                fakeHost.nativeUiRequest(3, 24, "")
                root.check(fakeHost.closed === 24 && !root.bridge.activeId && !root.bridge.activeMenu,
                           "close immediately after open")
                break
            case 11:
                pageStack.completeAnimation()
                break
            case 12:
                pageStack.completeAnimation()
                break
            case 13:
                root.check(root.noPopup(), "dismissed menus are destroyed")
                fakeHost.action = 0
                fakeHost.nativeUiRequest(1, 25, JSON.stringify(root.contextMenu(1)))
                break
            case 14:
                var rotating = root.bridge.activeMenu
                root.check(rotating && rotating.opened, "menu opened before rotation")
                root.anchorBefore = root.rect(rotating && rotating.anchorItem)
                var previousWidth = root.width
                root.width = root.height
                root.height = previousWidth
                break
            case 15:
                var rotated = root.bridge.activeMenu
                var rotatedPage = pageStack.currentPage
                var rotatedAnchor = root.rect(rotated && rotated.anchorItem)
                root.check(rotated && rotated.opened && (rotatedPage.width > rotatedPage.height) === (root.width > root.height)
                           && rotatedAnchor !== root.anchorBefore && rotatedAnchor === root.anchoredRect(rotatedPage)
                           && root.inside(rotated.anchorItem, rotatedPage),
                           "menu anchor follows rotation (" + root.anchorBefore + " -> " + rotatedAnchor + ")")
                fakeHost.nativeUiHostLost()
                break
            case 16:
                pageStack.completeAnimation()
                break
            case 17:
                root.check(!root.bridge.activeId && !root.bridge.activeMenu && fakeHost.closed === 24
                           && fakeHost.action === 0 && root.noPopup(),
                           "process loss removes the popup without a stale callback")
                fakeHost.nativeUiRequest(1, 26, JSON.stringify(root.contextMenu(1)))
                break
            case 18:
                root.check(root.bridge.activeMenu && root.bridge.activeMenu.opened, "menu opened before page change")
                pageStack.push(coverPage, {}, PageStackAction.Immediate)
                break
            case 19:
                root.check(fakeHost.action === 3 && fakeHost.value === -1 && root.bridge.activeId === 26
                           && root.bridge.activeMenu && !root.bridge.activeMenu.opened,
                           "page change dismisses the popup and reports Back")
                pageStack.pop()
                break
            case 20:
                pageStack.completeAnimation()
                fakeHost.nativeUiRequest(3, 26, "")
                break
            case 21:
                pageStack.completeAnimation()
                break
            case 22:
                pageStack.completeAnimation()
                break
            case 23:
                root.check(fakeHost.closed === 26 && !root.bridge.activeId && root.noPopup(),
                           "menu dismissed by a page change closes")
                root.width = 2000
                root.height = 1200
                fakeHost.action = 0
                fakeHost.nativeUiRequest(1, 27, JSON.stringify({
                    kind: "timePicker", revision: 1, hour: 13, minute: 30,
                    is24: true, enabled: true, acceptEnabled: true, cancelable: true}))
                break
            case 24:
                var timePage = root.bridge.activePage
                var clock = root.findClock(timePage)
                root.check(timePage && timePage.objectName === "nativeUiTimePicker" && clock,
                           "native time picker opens")
                if (timePage && clock) {
                    var top = clock.mapToItem(timePage, 0, 0).y
                    root.check(top >= 0 && top + clock.height <= timePage.height,
                               "time picker fits KVADRA landscape")
                }
                root.width = 1200
                root.height = 2000
                break
            case 25:
                var rotatedTimePage = root.bridge.activePage
                var rotatedClock = root.findClock(rotatedTimePage)
                root.check(rotatedTimePage && rotatedClock && rotatedClock.hour === 13 && rotatedClock.minute === 30,
                           "time selection survives rotation")
                if (rotatedTimePage && rotatedClock) {
                    var rotatedTop = rotatedClock.mapToItem(rotatedTimePage, 0, 0).y
                    root.check(rotatedTop >= 0 && rotatedTop + rotatedClock.height <= rotatedTimePage.height,
                               "time picker fits KVADRA portrait")
                    rotatedClock.hour = 23
                    rotatedClock.minute = 59
                    rotatedTimePage.accept()
                }
                break
            case 26:
                root.check(fakeHost.action === 1 && fakeHost.value === 65536 + 23 * 60 + 59,
                           "time picker returns accepted value and revision")
                fakeHost.nativeUiRequest(3, 27, "")
                pageStack.completeAnimation()
                break
            case 27:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 27, "time picker closes")
                root.width = 2000
                root.height = 1200
                fakeHost.nativeUiRequest(1, 28, JSON.stringify({
                    kind: "datePicker", revision: 1, year: 2024, month: 1, day: 29,
                    minDay: 2024 * 512 + 32 + 29, maxDay: 2024 * 512 + 64 + 1,
                    acceptEnabled: true, cancelable: true}))
                break
            case 28:
                var datePage = root.bridge.activePage
                root.check(datePage && datePage.objectName === "nativeUiDatePicker"
                           && datePage.selectedDate.getFullYear() === 2024
                           && datePage.selectedDate.getMonth() === 1
                           && datePage.selectedDate.getDate() === 29, "native leap date opens")
                var calendar = root.findCalendar(datePage)
                root.check(calendar && datePage.canAccept, "minimum date is selectable")
                if (calendar) {
                    calendar.date = new Date(2024, 1, 28, 12, 0, 0)
                    root.check(!datePage.canAccept, "date before minimum cannot be accepted")
                    calendar.date = new Date(2024, 2, 2, 12, 0, 0)
                    root.check(!datePage.canAccept, "date after maximum cannot be accepted")
                    calendar.date = new Date(2024, 2, 1, 12, 0, 0)
                    root.check(datePage.canAccept, "maximum date is selectable")
                    calendar.date = new Date(2024, 1, 29, 12, 0, 0)
                }
                root.width = 1200
                root.height = 2000
                break
            case 29:
                var rotatedDate = root.bridge.activePage
                root.check(rotatedDate && rotatedDate.selectedDate.getDate() === 29,
                           "native date survives rotation")
                if (rotatedDate) rotatedDate.accept()
                break
            case 30:
                root.check(fakeHost.action === 1 && fakeHost.value === 8388608 + 2024 * 512 + 32 + 29,
                           "native date returns accepted leap day")
                fakeHost.nativeUiRequest(3, 28, "")
                pageStack.completeAnimation()
                break
            case 31:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 28, "date picker closes")
                root.bridge.navigation = fakeNavigation
                root.bridge.activeId = 29
                root.bridge.activePage = fakeDatePage
                root.bridge.closing = true
                root.bridge.finishClose()
                root.check(fakeNavigation.pops === 0, "CLOSE waits for busy stack")
                fakeNavigation.busy = false
                break
            case 32:
                root.check(fakeNavigation.pops === 1 && fakeDatePage.closes === 1
                           && fakeHost.closed === 29, "CLOSE removes simulated year and date pages")
                root.bridge.navigation = pageStack
                fakeHost.nativeUiRequest(1, 30, JSON.stringify({
                    kind: "progress", revision: 1, title: "Work", message: "Loading",
                    cancelable: true, spinner: true, indeterminate: true, max: 100, value: 0,
                    choices: [], buttons: [{index: 0, text: "OK", enabled: true}]}))
                break
            case 33:
                var progressPage = root.bridge.activePage
                var busy = root.find(progressPage, "nativeUiProgressBusy")
                root.check(busy && busy.visible && busy.running, "native spinner is visible")
                fakeHost.nativeUiRequest(2, 30, JSON.stringify({
                    kind: "progress", revision: 2, title: "Work", message: "Loading",
                    cancelable: true, spinner: false, indeterminate: false, max: 200, value: 80,
                    choices: [], buttons: [{index: 0, text: "OK", enabled: true}]}))
                break
            case 34:
                var progressBar = root.find(root.bridge.activePage, "nativeUiProgressBar")
                root.check(progressBar && progressBar.visible && progressBar.maximumValue === 200
                           && progressBar.value === 80 && !progressBar.indeterminate,
                           "native progress bar receives updates")
                var progressButton = root.find(root.bridge.activePage, "nativeUiButton0")
                if (progressButton) progressButton.clicked(null)
                root.check(fakeHost.action === 1 && fakeHost.value === 131072, "progress button carries revision")
                fakeHost.nativeUiRequest(3, 30, "")
                pageStack.completeAnimation()
                break
            case 35:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 30, "progress dialog closes")
                root.width = 2000
                root.height = 1200
                var longItems = []
                for (var itemIndex = 0; itemIndex < 120; itemIndex++)
                    longItems.push({title: "Choice " + itemIndex, enabled: itemIndex !== 11,
                                    checkable: true, checked: itemIndex === 3, submenu: false})
                fakeHost.nativeUiRequest(1, 31, JSON.stringify({
                    kind: "menu", nested: false, header: false, revision: 1, items: longItems}))
                break
            case 36:
                var longMenu = root.bridge.activeMenu
                var longPage = pageStack.currentPage
                var longDisabled = root.menuChild("nativeUiMenuItem11")
                var longChecked = root.menuChild("nativeUiMenuItem3")
                root.check(longMenu && longMenu.opened && !root.bridge.activePage && longMenu.headerText === ""
                           && longPage.width > longPage.height, "long menu opens as a landscape popup")
                root.check(root.menuChild("nativeUiMenuItem119") && longDisabled && !longDisabled.enabled
                           && longChecked && longChecked._checked, "long menu keeps all rows and their states")
                root.check(root.inside(longMenu, longPage),
                           "long menu stays inside the landscape page (" + root.rect(longMenu) + ")")
                var oldWidth = root.width
                root.width = root.height
                root.height = oldWidth
                break
            case 37:
                longMenu = root.bridge.activeMenu
                longPage = pageStack.currentPage
                root.check(longMenu && longMenu.opened && longPage.width < longPage.height
                           && root.menuChild("nativeUiMenuItem119") && root.inside(longMenu, longPage),
                           "long menu survives rotation to portrait (" + root.rect(longMenu) + ")")
                break
            case 38:
                fakeHost.nativeUiRequest(3, 31, "")
                break
            case 39:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 31, "long menu closes")
                root.width = 2000
                root.height = 1200
                var longChoices = []
                for (var choiceIndex = 0; choiceIndex < 120; choiceIndex++)
                    longChoices.push({text: "Option " + choiceIndex, enabled: choiceIndex !== 11,
                                      checked: choiceIndex === 3})
                fakeHost.nativeUiRequest(1, 32, JSON.stringify({
                    kind: "dialog", title: "Long list", message: "", cancelable: true,
                    choiceRevision: 1, choiceMode: 1, choices: longChoices, buttons: []}))
                break
            case 40:
                var longDialog = root.bridge.activePage
                var dialogFlickable = root.find(longDialog, "nativeUiDialogFlickable")
                var dialogColumnItem = root.find(longDialog, "nativeUiDialogColumn")
                var dialogRow0 = root.find(longDialog, "nativeUiChoice0")
                var dialogRow119 = root.find(longDialog, "nativeUiChoice119")
                var dialogGeometry = "page=" + (longDialog ? longDialog.width + "x" + longDialog.height : "missing")
                        + ", flickable=" + (dialogFlickable
                                           ? dialogFlickable.contentHeight + "/" + dialogFlickable.height
                                           : "missing")
                        + ", column={" + root.layoutInfo(dialogColumnItem) + ", childrenRect="
                        + (dialogColumnItem ? dialogColumnItem.childrenRect.height : "missing") + "}"
                        + ", row0={" + root.layoutInfo(dialogRow0) + "}, row119={"
                        + root.layoutInfo(dialogRow119) + "}"
                root.check(longDialog && longDialog.width > longDialog.height && dialogFlickable
                           && dialogFlickable.contentHeight > dialogFlickable.height,
                           "long AlertDialog list scrolls in landscape (" + dialogGeometry + ")")
                root.check(dialogRow0 && dialogRow119 && dialogRow119.y > dialogRow0.y,
                           "long AlertDialog rows are laid out (" + dialogGeometry + ")")
                var disabledChoice = root.find(longDialog, "nativeUiChoice11")
                root.check(disabledChoice && !disabledChoice.enabled,
                           "long AlertDialog list preserves disabled rows")
                oldWidth = root.width
                root.width = root.height
                root.height = oldWidth
                break
            case 41:
                longDialog = root.bridge.activePage
                dialogFlickable = root.find(longDialog, "nativeUiDialogFlickable")
                dialogColumnItem = root.find(longDialog, "nativeUiDialogColumn")
                dialogRow0 = root.find(longDialog, "nativeUiChoice0")
                dialogRow119 = root.find(longDialog, "nativeUiChoice119")
                dialogGeometry = "page=" + (longDialog ? longDialog.width + "x" + longDialog.height : "missing")
                        + ", flickable=" + (dialogFlickable
                                           ? dialogFlickable.contentHeight + "/" + dialogFlickable.height
                                           : "missing")
                        + ", column={" + root.layoutInfo(dialogColumnItem) + ", childrenRect="
                        + (dialogColumnItem ? dialogColumnItem.childrenRect.height : "missing") + "}"
                        + ", row0={" + root.layoutInfo(dialogRow0) + "}, row119={"
                        + root.layoutInfo(dialogRow119) + "}"
                root.check(longDialog && longDialog.width < longDialog.height && dialogFlickable
                           && dialogFlickable.contentHeight > dialogFlickable.height,
                           "long AlertDialog list scrolls in portrait after rotation (" + dialogGeometry + ")")
                fakeHost.nativeUiRequest(3, 32, "")
                break
            case 42:
                pageStack.completeAnimation()
                break
            case 43:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 32, "long AlertDialog list closes")
                fakeHost.actionId = 0
                fakeHost.action = 0
                fakeHost.value = -1
                fakeHost.nativeUiRequest(1, 33, JSON.stringify({
                    kind: "dialog", title: "Invalid icon", message: "", cancelable: true,
                    icon: "data:image/png;base64,AAAA",
                    choiceRevision: 1, choiceMode: 0, choices: [], buttons: []}))
                break
            case 44:
                var invalidIconDialog = root.bridge.activePage
                var invalidIcon = root.find(invalidIconDialog, "nativeUiDialogIcon")
                root.check(invalidIconDialog && invalidIconDialog.requestId === 33
                           && invalidIcon && invalidIcon.visible && invalidIcon.status === Image.Error,
                           "invalid dialog icon produces a real Image.Error")
                root.check(fakeHost.actionId === 33 && fakeHost.action === 4 && fakeHost.value === 0,
                           "invalid dialog icon sends FAILED for the matching request")
                fakeHost.nativeUiRequest(3, 33, "")
                pageStack.completeAnimation()
                break
            case 45:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 33, "failed icon dialog closes")
                root.width = 2000
                root.height = 1200
                fakeHost.nativeUiRequest(1, 34, JSON.stringify({
                    kind: "dialog", title: "Input", message: "", cancelable: true,
                    choices: [], buttons: [], editor: {text: "Editable", selectionStart: 2, selectionEnd: 4,
                        composingStart: -1, composingEnd: -1, inputType: 1, revision: 1, ack: 0,
                        enabled: true, hint: "Native hint", error: "Validation error"}}))
                break
            case 46:
                var editorPage = root.bridge.activePage
                var field = root.find(editorPage, "nativeUiDialogInput")
                root.check(editorPage && editorPage.width > editorPage.height && field && field.visible
                           && field.text === "Editable" && field.label === "Native hint"
                           && field.description === "Validation error" && field.width <= editorPage.width
                           && fakeHost.editorId === 34, "native editor fits landscape with hint and error")
                editorPage.reject()
                root.check(fakeHost.actionId === 34 && fakeHost.action === 3
                           && root.bridge.activePage === editorPage && pageStack.currentPage === editorPage,
                           "native editor cancellation waits for Android instead of destroying input")
                root.width = 1200
                root.height = 2000
                break
            case 47:
                editorPage = root.bridge.activePage
                field = root.find(editorPage, "nativeUiDialogInput")
                root.check(editorPage && editorPage.width < editorPage.height && field
                           && field.text === "Editable" && field.width <= editorPage.width,
                           "native editor preserves text and fits portrait after rotation")
                fakeHost.nativeUiRequest(3, 34, "")
                pageStack.completeAnimation()
                break
            case 48:
                pageStack.completeAnimation()
                if (root.bridge.activeId) { root.step--; break }
                root.check(fakeHost.closed === 34, "native editor closes after Android acknowledgement")
                fakeHost.nativeUiRequest(1, 35, JSON.stringify({
                    kind: "textEditor", anchor: {x: 400, y: 600, width: 300, height: 72,
                                                  screenWidth: 2000, screenHeight: 1200,
                                                  paddingLeft: 24, paddingRight: 24, textSize: 32},
                    icons: [{source: "image://theme/icon-m-search", x: 8, y: 12, width: 24, height: 24}],
                    editor: {text: "Editable", selectionStart: 2, selectionEnd: 4,
                             composingStart: -1, composingEnd: -1, inputType: 1, revision: 1, ack: 0,
                             enabled: true, hint: "Native hint", error: ""}}))
                break
            case 49:
                var appEditor = root.bridge.activeTextEditor
                var appField = root.find(appEditor, "nativeUiAppTextInput")
                var appIcon = root.find(appEditor, "nativeUiAppTextIcon")
                var currentPage = pageStack.currentPage
                var mapped = root.bridge.textAnchorRect(root.bridge.pendingModel.anchor,
                                                         currentPage.width, currentPage.height)
                root.check(appEditor && appField && appIcon && appIcon.source.toString() === "image://theme/icon-m-search"
                           && Math.abs(appIcon.x - 8 * appEditor.width / 300) < 0.1
                           && Math.abs(appIcon.y - 12 * appEditor.height / 72) < 0.1
                           && appField.text === "Editable"
                           && appField.placeholderText === "Native hint"
                           && appField.selectionStart === 2 && appField.selectionEnd === 4
                           && fakeHost.editorId === 35 && !root.bridge.activePage
                           && pageStack.depth === root.depthBefore
                           && root.rect(appEditor) === Math.round(mapped.x) + "," + Math.round(mapped.y) + " "
                               + Math.round(mapped.width) + "x" + Math.round(mapped.height)
                           && root.inside(appEditor, currentPage),
                           "native TextField overlays the Android editor without pushing a page in portrait")
                appField.select(1, 4)
                fakeHost.action = 0
                appField.focus = false
                var previousWidth = root.width
                break
            case 50:
                appEditor = root.bridge.activeTextEditor
                appField = root.find(appEditor, "nativeUiAppTextInput")
                appIcon = root.find(appEditor, "nativeUiAppTextIcon")
                root.check(appEditor && appField && !appField.focus && !root.bridge.actionSent
                           && fakeHost.action !== 2 && appField.selectionStart === 1 && appField.selectionEnd === 4,
                           "temporary focus loss during text selection does not dismiss or reset the editor")
                appField.forceActiveFocus()
                var previousWidth = root.width
                root.width = root.height
                root.height = previousWidth
                break
            case 51:
                appEditor = root.bridge.activeTextEditor
                appField = root.find(appEditor, "nativeUiAppTextInput")
                currentPage = pageStack.currentPage
                mapped = root.bridge.textAnchorRect(root.bridge.pendingModel.anchor,
                                                     currentPage.width, currentPage.height)
                root.check(appEditor && appField && appIcon && currentPage.width > currentPage.height
                           && Math.abs(appIcon.x - 8 * appEditor.width / 300) < 0.1
                           && Math.abs(appIcon.y - 12 * appEditor.height / 72) < 0.1
                           && fakeHost.action !== 2 && !root.bridge.actionSent
                           && root.rect(appEditor) === Math.round(mapped.x) + "," + Math.round(mapped.y) + " "
                               + Math.round(mapped.width) + "x" + Math.round(mapped.height)
                           && root.inside(appEditor, currentPage),
                           "native TextField geometry follows rotation to landscape (rect=" + root.rect(appEditor)
                           + ", expected=" + Math.round(mapped.x) + "," + Math.round(mapped.y) + " "
                           + Math.round(mapped.width) + "x" + Math.round(mapped.height)
                           + ", focus=" + (appField ? appField.focus : "missing") + ", page="
                           + currentPage.width + "x" + currentPage.height + ")")
                fakeHost.nativeUiRequest(3, 35, "")
                break
            case 52:
                root.check(fakeHost.closed === 35 && !root.bridge.activeId && !root.bridge.activeTextEditor
                           && !root.find(pageStack.currentPage, "nativeUiAppTextEditor"),
                           "native app text editor closes without a stale QML overlay")
                fakeHost.nativeUiRequest(1, 36, JSON.stringify({
                    kind: "textEditor", anchor: {x: 400, y: 600, width: 300, height: 180,
                                                  screenWidth: 2000, screenHeight: 1200,
                                                  paddingLeft: 0, paddingRight: 0, textSize: 0},
                    editor: {text: "first\nsecond", selectionStart: 6, selectionEnd: 12,
                             composingStart: -1, composingEnd: -1, inputType: 1, revision: 1, ack: 0,
                             enabled: true, multiline: true, hint: "Multiline", error: ""}}))
                break
            case 53:
                var multilineEditor = root.bridge.activeTextEditor
                var multilineField = root.find(multilineEditor, "nativeUiAppTextArea")
                currentPage = pageStack.currentPage
                mapped = root.bridge.textAnchorRect(root.bridge.pendingModel.anchor,
                                                     currentPage.width, currentPage.height)
                root.check(multilineEditor && multilineField && multilineField.text === "first\nsecond"
                           && multilineField.selectionStart === 6 && multilineField.selectionEnd === 12
                           && multilineField._editor && fakeHost.editorId === 36
                           && root.rect(multilineEditor) === Math.round(mapped.x) + "," + Math.round(mapped.y) + " "
                               + Math.round(mapped.width) + "x" + Math.round(mapped.height)
                           && root.inside(multilineEditor, currentPage),
                           "multiline app editor uses Silica TextArea and preserves selection in landscape")
                var previousWidth = root.width
                root.width = root.height
                root.height = previousWidth
                break
            case 54:
                multilineEditor = root.bridge.activeTextEditor
                multilineField = root.find(multilineEditor, "nativeUiAppTextArea")
                currentPage = pageStack.currentPage
                mapped = root.bridge.textAnchorRect(root.bridge.pendingModel.anchor,
                                                     currentPage.width, currentPage.height)
                root.check(multilineEditor && multilineField && currentPage.width < currentPage.height
                           && multilineField.text === "first\nsecond"
                           && root.rect(multilineEditor) === Math.round(mapped.x) + "," + Math.round(mapped.y) + " "
                               + Math.round(mapped.width) + "x" + Math.round(mapped.height)
                           && root.inside(multilineEditor, currentPage),
                           "multiline app editor follows rotation to portrait")
                fakeHost.nativeUiRequest(3, 36, "")
                break
            case 55:
                root.check(fakeHost.closed === 36 && !root.bridge.activeId && !root.bridge.activeTextEditor
                           && !root.find(pageStack.currentPage, "nativeUiAppTextEditor"),
                           "multiline app text editor closes without a stale QML overlay")
                fakeHost.nativeUiRequest(1, 37, JSON.stringify({
                    kind: "menu", nested: false, header: false, revision: 1,
                    items: [{title: "Only", enabled: true, checkable: false, checked: false}]}))
                break
            case 56:
                var resizedMenu = root.bridge.activeMenu
                root.shortMenuHeight = resizedMenu ? resizedMenu.height : 0
                root.check(resizedMenu && resizedMenu.opened && root.menuChild("nativeUiMenuItem0")
                           && !root.menuChild("nativeUiMenuItem1") && root.shortMenuHeight > 0,
                           "single-row menu starts at its measured content height")
                fakeHost.nativeUiRequest(2, 37, JSON.stringify({
                    kind: "menu", nested: false, header: false, revision: 2,
                    items: [{title: "One", enabled: true, checkable: false, checked: false},
                            {title: "Two", enabled: true, checkable: false, checked: false},
                            {title: "Three", enabled: true, checkable: false, checked: false},
                            {title: "Four", enabled: true, checkable: false, checked: false}]}))
                break
            case 57:
                resizedMenu = root.bridge.activeMenu
                root.tallMenuHeight = resizedMenu ? resizedMenu.height : 0
                root.check(resizedMenu && resizedMenu.opened && root.menuChild("nativeUiMenuItem3")
                           && root.tallMenuHeight > root.shortMenuHeight,
                           "menu height grows when Compose adds rows")
                fakeHost.nativeUiRequest(2, 37, JSON.stringify({
                    kind: "menu", nested: false, header: false, revision: 3,
                    items: [{title: "Only", enabled: true, checkable: false, checked: false}]}))
                break
            case 58:
                resizedMenu = root.bridge.activeMenu
                root.check(resizedMenu && resizedMenu.opened && root.menuChild("nativeUiMenuItem0")
                           && !root.menuChild("nativeUiMenuItem1")
                           && resizedMenu.height < root.tallMenuHeight,
                           "menu height shrinks when Compose removes rows")
                fakeHost.nativeUiRequest(3, 37, "")
                break
            case 59:
                root.check(fakeHost.closed === 37 && !root.bridge.activeId && !root.bridge.activeMenu,
                           "resized popup closes cleanly")
                if (!root.failed) console.log("TEST_PASS: native UI orientation", root.width, root.height)
                Qt.quit()
            }
        }
    }
}
