import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Dialogs

ApplicationWindow {
    id: root

    // ── Scripts and buffers (shared by menus and dialogs) ──
    function fileUrl(path) {
        if (!path) return ""
        var p = path.replace(/\\/g, "/")
        return p.charAt(0) === "/" ? "file://" + p : "file:///" + p
    }
    // Load a .py or .lua file into the matching engine.
    function loadScriptFile(path) {
        if (!path) return
        var lower = path.toLowerCase()
        if (lower.endsWith(".py")) {
            if (typeof pyEngine !== 'undefined' && pyEngine !== null) pyEngine.loadScript(path)
            else msgModel.addMessage("error", "This NUchat was built without Python support: " + path)
        } else if (lower.endsWith(".lua")) {
            if (typeof luaEngine !== 'undefined' && luaEngine !== null) {
                var name = path.split(/[\\/]/).pop()
                luaEngine.loadScript(path)
                if (luaEngine.loadedScripts.indexOf(name) !== -1)
                    msgModel.addMessage("system", "Loaded: " + name)
            } else msgModel.addMessage("error", "This NUchat was built without Lua support: " + path)
        } else {
            msgModel.addMessage("error", "Not a Python (.py) or Lua (.lua) script: " + path)
        }
    }
    function reloadAllScripts() {
        var engines = []
        if (typeof pyEngine !== 'undefined' && pyEngine !== null) { pyEngine.reloadAll(); engines.push("Python") }
        if (typeof luaEngine !== 'undefined' && luaEngine !== null) { luaEngine.reloadAll(); engines.push("Lua") }
        msgModel.addMessage("system", engines.length ? "Reloaded " + engines.join(" and ") + " scripts"
                                                     : "No script engines are built in")
    }
    function openSaveBuffer() {
        saveBufferDialog.selectedFile = fileUrl(homeDir + "/" + ircManager.activeBufferFileName())
        saveBufferDialog.open()
    }
    visible: true
    width: appSettings.value("window/width", 950)
    height: appSettings.value("window/height", 650)
    x: appSettings.value("window/x", (Screen.width - width) / 2)
    y: appSettings.value("window/y", (Screen.height - height) / 2)
    title: {
        if (currentChannel === "" || currentChannel === currentServer)
            return "NUchat"
        var t = "NUchat: " + currentChannel + " on " + currentServer
        if (channelTopic) {
            // Strip HTML tags then IRC control codes (\x02 bold, \x03 color, \x0F reset, \x1D italic, \x1F underline, \x16 reverse)
            var plain = channelTopic.replace(/<[^>]*>/g, '').replace(/[\x02\x03\x0F\x1D\x1F\x16](\d{1,2}(,\d{1,2})?)?/g, '')
            if (plain.trim()) t += " \u2014 " + plain.trim()
        }
        return t
    }
    color: theme.windowBg

    // ── Theme Manager ──
    ThemeManager {
        id: theme
        Component.onCompleted: {
            var saved = appSettings.value("ui/themeIndex", 0)
            if (saved >= 0 && saved < themes.length)
                setTheme(saved)
            updateNickDarkMode()
        }
        onCurrentThemeIndexChanged: {
            appSettings.setValue("ui/themeIndex", currentThemeIndex)
            appSettings.sync()
            updateNickDarkMode()
        }
        function updateNickDarkMode() {
            // Compute perceived brightness of chatBg (0-255 scale)
            var c = chatBg
            var lum = c.r * 0.299 + c.g * 0.587 + c.b * 0.114
            msgModel.setDarkMode(lum < 0.5)
            for (var k in root.detachedWindows)
                root.detachedWindows[k].darkMode = lum < 0.5
        }
    }

    // ── Save window geometry on close ──
    property bool closeConfirmed: false

    function boolPref(key, def) {
        var v = appSettings.value(key, def)
        return v === true || v === "true"
    }

    onClosing: function(close) {
        appSettings.setValue("window/width", root.width)
        appSettings.setValue("window/height", root.height)
        appSettings.setValue("window/x", root.x)
        appSettings.setValue("window/y", root.y)
        appSettings.sync()

        // If minimize-to-tray is enabled, hide instead of closing
        var minToTray = appSettings.value("ui/minimizeToTray", false)
        if ((minToTray === true || minToTray === "true") && typeof notifyMgr !== "undefined") {
            root.hide()
            close.accepted = false
            return
        }
        if (boolPref("ui/confirmClose", true) && !root.closeConfirmed && currentServer !== "") {
            close.accepted = false
            closeConfirmDialog.open()
            return
        }
        // Detached windows would otherwise keep the application running.
        for (var k in root.detachedWindows) {
            var parts = k.split("\n")
            attachBuffer(parts[0], parts[1], true)
        }
        close.accepted = true
    }

    // ── Auto-focus input: refocus when window becomes active ──
    onActiveChanged: {
        if (active && messageInput) messageInput.forceActiveFocus()
        if (active && typeof notifyMgr !== "undefined") notifyMgr.clearUnreadState()
        // When returning to the window, scroll to bottom if the user
        // wasn't intentionally scrolled up before they left.
        if (active && !root.userScrolledUpManual && chatArea) {
            Qt.callLater(chatArea.scrollToBottom)
        }
    }

    // ═══ Configurable Keyboard Shortcuts ═══
    // Shortcuts are stored in appSettings; defaults match HexChat conventions.
    // Users can override them in Preferences > Shortcuts (settings keys: shortcut/*).

    Shortcut {
        sequence: appSettings.value("shortcut/closeTab", "Ctrl+W")
        onActivated: {
            if (currentChannel !== "" && (currentChannel.startsWith("#") || currentChannel.startsWith("&")))
                ircManager.partChannel(currentChannel, "")
            else if (currentServer !== "")
                ircManager.closeServer(currentServer)
        }
    }
    Shortcut {
        sequence: appSettings.value("shortcut/prevTab", "Ctrl+PgUp")
        onActivated: {
            if (serverTree.currentIndex > 0) {
                serverTree.currentIndex--
                sidebarClickAt(serverTree.currentIndex)
            }
        }
    }
    Shortcut {
        sequence: appSettings.value("shortcut/nextTab", "Ctrl+PgDown")
        onActivated: {
            if (serverTree.currentIndex < channelListModel.count - 1) {
                serverTree.currentIndex++
                sidebarClickAt(serverTree.currentIndex)
            }
        }
    }
    Shortcut {
        sequence: appSettings.value("shortcut/joinChannel", "Ctrl+J")
        onActivated: joinChannelDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/quickConnect", "Ctrl+N")
        onActivated: quickConnectDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/disconnect", "Ctrl+D")
        onActivated: {
            if (currentServer) ircManager.disconnectFromServer(currentServer)
        }
    }
    Shortcut {
        sequence: appSettings.value("shortcut/channelList", "Ctrl+L")
        onActivated: channelListDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/rawLog", "Ctrl+R")
        onActivated: rawLogDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/search", "Ctrl+F")
        onActivated: searchDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/preferences", "Ctrl+P")
        onActivated: preferencesDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/networkList", "Ctrl+Shift+N")
        onActivated: networkListDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/nickChange", "Ctrl+Shift+K")
        onActivated: nickChangeDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/away", "Ctrl+Shift+A")
        onActivated: {
            if (ircManager.isAway) ircManager.sendRawCommand("BACK")
            else ircManager.sendRawCommand("AWAY " + (appSettings.value("user/awayMessage", "Away") || "Away"))
        }
    }
    Shortcut {
        sequence: appSettings.value("shortcut/scripts", "Ctrl+Shift+S")
        onActivated: scriptsDialog.open()
    }
    Shortcut {
        sequence: appSettings.value("shortcut/urlGrabber", "Ctrl+Shift+U")
        onActivated: urlGrabberDialog.open()
    }

    // ── Forward keypresses to input when typing anywhere in the window ──
    Item {
        focus: true
        anchors.fill: parent
        Keys.onPressed: function(event) {
            // Don't steal from already-focused input or from modifier-only combos (Ctrl+C etc)
            if (messageInput.activeFocus) return
            if (event.modifiers & Qt.ControlModifier) return
            if (event.modifiers & Qt.AltModifier) return
            // Only forward printable characters and common editing keys
            if (event.text && event.text.length > 0) {
                messageInput.forceActiveFocus()
                messageInput.text += event.text
                messageInput.cursorPosition = messageInput.text.length
                event.accepted = true
            }
        }
        z: -1  // behind everything so it doesn't block clicks
    }

    property string currentChannel: ""
    property string currentServer: ""
    property string pendingAutoJoin: ""

    onCurrentChannelChanged: {
        historyIndex = -1
        historyStash = ""
        if (messageInput) messageInput.forceActiveFocus()
    }

    // ── Command history (Up/Down arrow) ──
    property var commandHistory: []
    property var commandHistoryByChannel: ({})
    property int historyIndex: -1
    property string historyStash: ""  // stash current input when browsing history

    function historyLimit() {
        var n = parseInt(appSettings.value("input/maxHistory", 100), 10)
        if (isNaN(n) || n < 1) n = 100
        return n
    }
    function historyStorageKey() {
        return (currentServer || "") + "\n" + (currentChannel || "")
    }
    function activeCommandHistory() {
        if (!boolPref("input/historyPerChannel", false))
            return commandHistory
        var existing = commandHistoryByChannel[historyStorageKey()]
        return existing ? existing : []
    }
    function pushCommandHistory(txt) {
        var cap = historyLimit()
        if (boolPref("input/historyPerChannel", false)) {
            var key = historyStorageKey()
            var arr = commandHistoryByChannel[key] ? commandHistoryByChannel[key].slice() : []
            if (arr.length === 0 || arr[arr.length - 1] !== txt)
                arr.push(txt)
            if (arr.length > cap)
                arr.splice(0, arr.length - cap)
            commandHistoryByChannel[key] = arr
        } else {
            if (commandHistory.length === 0 || commandHistory[commandHistory.length - 1] !== txt)
                commandHistory.push(txt)
            if (commandHistory.length > cap)
                commandHistory.splice(0, commandHistory.length - cap)
        }
    }
    property string channelTopic: ircManager.channelTopic
    property string channelModes: ""
    property var channelUsers: ircManager.channelUsers
    property var selectedNicks: []       // multi-select nick list (bare nicks, no prefix)
    property int lastClickedNickIndex: -1  // for shift-click range select
    property string selectedNick: selectedNicks.length > 0 ? selectedNicks[0] : ""  // compat: first selected

    // ── Detached buffer windows, keyed "server\nchannel" ──
    property var detachedWindows: ({})
    function detachBuffer(server, channel) {
        if (server === "" || channel === "") {
            msgModel.addMessage("system", "Select a tab to detach first")
            return
        }
        var key = server + "\n" + channel
        var existing = detachedWindows[key]
        if (existing) { existing.raise(); existing.requestActivate(); return }
        var model = ircManager.detachBuffer(server, channel)
        if (!model) return
        var lum = theme.chatBg.r * 0.299 + theme.chatBg.g * 0.587 + theme.chatBg.b * 0.114
        var w = detachedWindowComponent.createObject(null, {
            server: server, channel: channel, bufferModel: model,
            darkMode: lum < 0.5, fontFamily: root.prefFontFamily, fontSize: root.prefFontSize })
        if (!w) { ircManager.attachBuffer(server, channel); return }
        w.attachRequested.connect(function(s, c) { attachBuffer(s, c, false) })
        var m = detachedWindows; m[key] = w; detachedWindows = m
    }
    // closeWindow: true from a menu (closes the window), false when the
    // window itself is closing.
    function attachBuffer(server, channel, closeWindow) {
        var key = server + "\n" + channel
        var w = detachedWindows[key]
        if (!w) {
            if (closeWindow) msgModel.addMessage("system", "This tab is not detached")
            return
        }
        var m = detachedWindows; delete m[key]; detachedWindows = m
        ircManager.attachBuffer(server, channel)
        w.released = true
        if (closeWindow) w.close()
        w.destroy(100)
    }
    Component { id: detachedWindowComponent; DetachedWindow {} }
    Connections {
        target: ircManager
        function onDetachedBufferClosed(server, channel) { attachBuffer(server, channel, true) }
    }

    // DCC CHAT with nick, or with the open query when no nick is selected.
    function offerDirectChat(nick) {
        var who = nick
        if (who === "" && currentChannel !== "" && currentChannel !== currentServer
                && !ircManager.isDccChatTab(currentChannel)
                && "#&!+".indexOf(currentChannel.charAt(0)) < 0)
            who = currentChannel
        if (who === "") {
            msgModel.addMessage("system", "Select a nick in the user list or open a query first (or type /DCC CHAT <nick>)")
            return
        }
        ircManager.offerDccChat(currentServer, who)
    }

    // ── Marker line ("new messages" separator) ──
    property var lastSeenIndex: ({})  // { "server\nchannel": messageCount }
    property bool userScrolledUp: false  // true when user has scrolled up from bottom
    property bool userScrolledUpManual: false  // true only when user *actively* scrolled up (not from unfocused content growth)
    property var collapsedServers: ({})  // { "serverName": true }

    // ── Preference-driven UI visibility ──
    property bool prefShowServerTree:  appSettings.value("ui/showServerTree", true) === true || appSettings.value("ui/showServerTree", true) === "true"
    property bool prefShowUserList:    appSettings.value("ui/showUserList", true) === true || appSettings.value("ui/showUserList", true) === "true"
    property bool prefShowTopicBar:    appSettings.value("ui/showTopicBar", true) === true || appSettings.value("ui/showTopicBar", true) === "true"
    property bool prefShowModeButtons: appSettings.value("ui/showModeButtons", true) === true || appSettings.value("ui/showModeButtons", true) === "true"
    property bool prefShowTimestamps:  appSettings.value("ui/showTimestamps", true) === true || appSettings.value("ui/showTimestamps", true) === "true"
    property bool prefShowNickColors:  appSettings.value("ui/showNickColors", true) === true || appSettings.value("ui/showNickColors", true) === "true"
    property bool prefStripColors:     appSettings.value("ui/stripMircColors", false) === true || appSettings.value("ui/stripMircColors", false) === "true"
    property string prefFontFamily: {
        var idx = parseInt(appSettings.value("ui/fontFamilyIndex", 0)) || 0
        var fonts = ["Monospace", "DejaVu Sans Mono", "Liberation Mono", "Courier New", "Consolas", "Fira Code"]
        return fonts[idx] || "Monospace"
    }
    property int prefFontSize: parseInt(appSettings.value("ui/fontSize", 12)) || 12
    property int prefMaxScrollback: parseInt(appSettings.value("ui/maxScrollback", 2000)) || 2000

    // Helper: run a command for each selected nick
    function forEachSelectedNick(callback) {
        for (var i = 0; i < selectedNicks.length; i++) callback(selectedNicks[i])
    }
    // Helper: strip prefix from nick entry
    function bareNick(entry) { return entry.replace(/^[@%+~&!.]+/, '') }

    // Helper: simulate sidebar click at index
    function sidebarClickAt(idx) {
        if (idx < 0 || idx >= channelListModel.count) return
        var entry = channelListModel.get(idx)
        if (entry.entryType === "channel") {
            var srv = ""
            for (var k = idx - 1; k >= 0; k--) {
                if (channelListModel.get(k).entryType === "server") { srv = channelListModel.get(k).name; break }
            }
            currentServer = srv; currentChannel = entry.name
            ircManager.switchToChannel(srv, entry.name)
            channelTopic = ircManager.channelTopic; channelUsers = ircManager.channelUsers
            channelModes = ircManager.channelModes()
        } else {
            currentServer = entry.name; currentChannel = ""
            ircManager.switchToChannel(entry.name, entry.name)
        }
    }

    // Reconnect timer (disconnects then re-connects after 1s)
    Timer {
        id: reconnectTimer; interval: 1000; repeat: false
        onTriggered: quickConnectDialog.open()
    }

    // ── Flatten tree model into a list for the sidebar ──
    ListModel { id: channelListModel }

    function refreshChannelList() {
        // Cancel any in-progress drag (delegate about to be destroyed)
        if (serverTree.dragFromIndex >= 0) serverTree.cancelDrag()
        channelListModel.clear()
        var rc = treeModel.rowCount()
        for (var i = 0; i < rc; i++) {
            var sIdx = treeModel.index(i, 0)
            var sName = treeModel.data(sIdx)
            channelListModel.append({name: sName, entryType: "server", hasUnread: false, hasHighlight: false})
            if (!root.collapsedServers[sName]) {
                var cc = treeModel.rowCount(sIdx)
                for (var j = 0; j < cc; j++) {
                    var cIdx = treeModel.index(j, 0, sIdx)
                    var chName = treeModel.data(cIdx)
                    channelListModel.append({
                        name: chName, entryType: "channel",
                        hasUnread: ircManager.hasUnread(sName, chName),
                        hasHighlight: ircManager.hasHighlight(sName, chName)
                    })
                }
            }
        }
    }

    function updateUnreadStates() {
        var currentSrv = ""
        for (var i = 0; i < channelListModel.count; i++) {
            var entry = channelListModel.get(i)
            if (entry.entryType === "server") {
                currentSrv = entry.name
            } else {
                channelListModel.setProperty(i, "hasUnread", ircManager.hasUnread(currentSrv, entry.name))
                channelListModel.setProperty(i, "hasHighlight", ircManager.hasHighlight(currentSrv, entry.name))
            }
        }
    }

    Component.onCompleted: {
        refreshChannelList()
        // auto-select first channel if available
        for (var i = 0; i < channelListModel.count; i++) {
            if (channelListModel.get(i).entryType === "channel") {
                serverTree.currentIndex = i
                currentChannel = channelListModel.get(i).name
                break
            }
        }

        // First-launch HexChat migration prompt
        var alreadyAsked = appSettings.value("app/hexchatMigratePrompted", false)
        if ((alreadyAsked !== true && alreadyAsked !== "true")
                && (appSettings.hexchatScriptsExist() || appSettings.hexchatConfigExists())) {
            var noScripts = (typeof pyEngine === "undefined" || pyEngine.loadedScripts.length === 0)
            if (noScripts)
                Qt.callLater(function() { hexchatMigrateDialog.open() })
        }

        // Apply saved timestamp format (default: "hh:mm:ss")
        var tsFmt = appSettings.value("ui/timestampFormat", "hh:mm:ss")
        if (tsFmt) msgModel.setTimestampFormat(tsFmt)
    }

    // ── Menu Bar ──
    menuBar: MenuBar {
        id: mainMenuBar
        background: Rectangle { color: theme.menuBarBg }

        delegate: MenuBarItem {
            id: menuBarDelegate
            contentItem: Text {
                text: menuBarDelegate.text
                color: menuBarDelegate.highlighted ? theme.highlightText : theme.textSecondary
                font.pixelSize: 12
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                color: menuBarDelegate.highlighted ? theme.highlight : "transparent"
            }
        }

        // ═══ NUchat menu (like HexChat app menu) ═══
        Menu {
            title: "NUchat"
            Action { text: "Network List...";         onTriggered: networkListDialog.open() }
            Action { text: "Quick Connect...";        onTriggered: quickConnectDialog.open() }
            MenuSeparator {}
            Action { text: "New Server Tab";          onTriggered: quickConnectDialog.open() }
            Action { text: "New Channel Tab";         onTriggered: joinChannelDialog.open() }
            Action { text: "New Private Tab";         onTriggered: {
                    privateNickDialog.open()
                }
            }
            MenuSeparator {}
            Action { text: "Disconnect";              onTriggered: { if (currentServer) ircManager.disconnectFromServer(currentServer) } }
            Action { text: "Reconnect";               onTriggered: {
                    if (currentServer) {
                        ircManager.disconnectFromServer(currentServer)
                        // Re-connect after a short delay
                        reconnectTimer.start()
                    }
                }
            }
            MenuSeparator {}
            Action { text: "Close Tab";               onTriggered: {
                    if (currentChannel !== "" && (currentChannel.startsWith("#") || currentChannel.startsWith("&"))) {
                        ircManager.partChannel(currentChannel, "")
                    } else if (currentServer !== "") {
                        ircManager.closeServer(currentServer)
                    }
                }
            }
            Action { text: "Quit";                    onTriggered: Qt.quit() }
        }

        // ═══ View ═══
        Menu {
            title: "View"
            Action { text: "Channel List...";         onTriggered: channelListDialog.open() }
            Action { text: "DCC Transfers...";        onTriggered: dccDialog.open() }
            Action { text: "URL Grabber...";          onTriggered: urlGrabberDialog.open() }
            Action { text: "Raw Log...";              onTriggered: rawLogDialog.open() }
            MenuSeparator {}
            Action { text: "Plugins and Scripts...";  onTriggered: scriptsDialog.open() }
            Action { text: "Away Log";               onTriggered: awayLogDialog.open() }
            MenuSeparator {}
            Action { text: "Search Text...";          onTriggered: searchDialog.open() }
            Action { text: "Fullscreen";              onTriggered: { root.visibility = (root.visibility === Window.FullScreen) ? Window.Windowed : Window.FullScreen } }
        }

        // ═══ Server ═══
        Menu {
            title: "Server"
            Action { text: "Connect";                 onTriggered: quickConnectDialog.open() }
            Action { text: "Disconnect";              onTriggered: { if (currentServer) ircManager.disconnectFromServer(currentServer) } }
            Action { text: "Reconnect";               onTriggered: {
                    if (currentServer) {
                        ircManager.disconnectFromServer(currentServer)
                        reconnectTimer.start()
                    }
                }
            }
            MenuSeparator {}
            Action { text: "Join Channel...";         onTriggered: joinChannelDialog.open() }
            Action { text: "Part Channel";            onTriggered: { if (currentChannel !== "") ircManager.partChannel(currentChannel, "") } }
            MenuSeparator {}
            Action { text: "Change Nickname...";      onTriggered: nickChangeDialog.open() }
            Action { text: "Set Away";                onTriggered: ircManager.sendRawCommand("AWAY :Away") }
            Action { text: "Set Back";                onTriggered: ircManager.sendRawCommand("AWAY") }
            MenuSeparator {}
            Action { text: "SASL Authentication...";  onTriggered: networkListDialog.open() }
            Action { text: "Server Password...";      onTriggered: serverPassDialog.open() }
            Action { text: "Send Raw Command...";     onTriggered: rawLogDialog.open() }
        }

        // ═══ Channel ═══
        Menu {
            title: "Channel"
            Action { text: "Set Topic...";            onTriggered: topicDialog.open() }
            Action { text: "Channel Modes...";        onTriggered: channelModeDialog.open() }
            Action { text: "Ban List...";             onTriggered: banListDialog.open() }
            MenuSeparator {}
            Action { text: "Clear Buffer";            onTriggered: msgModel.clear() }
            Action { text: "Save Buffer...";          onTriggered: root.openSaveBuffer() }
            MenuSeparator {}
            Action { text: "Invite User...";          onTriggered: inviteDialog.open() }
            Action { text: "Op User";                 onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +o " + n) }) } }
            Action { text: "DeOp User";               onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " -o " + n) }) } }
            Action { text: "Voice User";              onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +v " + n) }) } }
            Action { text: "DeVoice User";            onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " -v " + n) }) } }
            Action { text: "Kick User...";            onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("KICK " + currentChannel + " " + n + " :Kicked") }) } }
            Action { text: "Ban User...";             onTriggered: { if (currentChannel !== "") forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +b " + n + "!*@*") }) } }
            Action { text: "Kick+Ban...";             onTriggered: {
                    if (currentChannel !== "") forEachSelectedNick(function(n) {
                        ircManager.sendRawCommand("MODE " + currentChannel + " +b " + n + "!*@*")
                        ircManager.sendRawCommand("KICK " + currentChannel + " " + n + " :Banned")
                    })
                }
            }
            MenuSeparator {}
            Action { text: "CTCP Ping";               onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("PRIVMSG " + selectedNick + " :\x01PING " + Date.now() + "\x01") } }
            Action { text: "CTCP Version";            onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("PRIVMSG " + selectedNick + " :\x01VERSION\x01") } }
            Action { text: "CTCP Time";               onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("PRIVMSG " + selectedNick + " :\x01TIME\x01") } }
            Action { text: "CTCP Finger";             onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("PRIVMSG " + selectedNick + " :\x01FINGER\x01") } }
        }

        // ═══ User ═══
        Menu {
            title: "User"
            Action { text: "WHOIS";                   onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("WHOIS " + selectedNick) } }
            Action { text: "DNS Lookup";              onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("USERHOST " + selectedNick) } }
            Action { text: "Ping";                    onTriggered: { if (selectedNick !== "") ircManager.sendRawCommand("PRIVMSG " + selectedNick + " :\x01PING " + Date.now() + "\x01") } }
            MenuSeparator {}
            Action { text: "Send Private Message";    onTriggered: {
                    if (selectedNick !== "") {
                        ircManager.openQuery(currentServer, selectedNick)
                        messageInput.forceActiveFocus()
                    }
                }
            }
            Action { text: "Direct Chat (DCC)";      onTriggered: offerDirectChat(selectedNick) }
            Action { text: "Send File (DCC)...";      onTriggered: dccDialog.open() }
            MenuSeparator {}
            Action { text: "Ignore User";             onTriggered: { if (selectedNick !== "") { ircManager.addIgnore(selectedNick); msgModel.addMessage("system", "Now ignoring: " + selectedNick) } } }
            Action { text: "Unignore User";           onTriggered: { if (selectedNick !== "") { ircManager.removeIgnore(selectedNick); msgModel.addMessage("system", "No longer ignoring: " + selectedNick) } } }
            Action { text: "Ignore List...";          onTriggered: ignoreListDialog.open() }
            MenuSeparator {}
            Action { text: "Notify List...";          onTriggered: notifyListDialog.open() }
        }

        // ═══ Settings ═══
        Menu {
            title: "Settings"
            Action { text: "Preferences...";          onTriggered: preferencesDialog.open() }
            MenuSeparator {}

            Menu {
                id: themeMenu
                title: "Themes"
                Instantiator {
                    model: theme.themeNames
                    delegate: MenuItem {
                        text: (index === theme.currentThemeIndex ? "\u2713 " : "   ") + modelData
                        onTriggered: theme.setTheme(index)
                    }
                    onObjectAdded: function(index, object) { themeMenu.insertItem(index, object) }
                    onObjectRemoved: function(index, object) { themeMenu.removeItem(object) }
                }
            }

            MenuSeparator {}
            Action { text: "Next Theme";              onTriggered: theme.nextTheme() }
            Action { text: "Previous Theme";          onTriggered: theme.prevTheme() }
            MenuSeparator {}
            Action { text: "Auto-Replace...";         onTriggered: preferencesDialog.open() }
            Action { text: "URL Handlers...";         onTriggered: preferencesDialog.open() }
            Action { text: "Text Events...";          onTriggered: preferencesDialog.open() }
            Action { text: "Keyboard Shortcuts...";   onTriggered: preferencesDialog.open() }
            MenuSeparator {}
            Action {
                text: "Identd Server"
                checkable: true
                checked: ircManager.identdRunning
                onTriggered: {
                    var err = ircManager.setIdentdEnabled(!ircManager.identdRunning)
                    msgModel.addMessage(err !== "" ? "error" : "system",
                        err !== "" ? err : (ircManager.identdRunning
                            ? "Identd server on (port " + appSettings.value("identd/port", 113) + "); it answers only for NUchat's connections"
                            : "Identd server off"))
                }
            }
            Action { text: "Perform List...";         onTriggered: preferencesDialog.open() }
        }

        // ═══ Window ═══
        Menu {
            title: "Window"
            Action { text: "Previous Tab";            onTriggered: { if (serverTree.currentIndex > 0) { serverTree.currentIndex--; sidebarClickAt(serverTree.currentIndex) } } }
            Action { text: "Next Tab";                onTriggered: { if (serverTree.currentIndex < channelListModel.count - 1) { serverTree.currentIndex++; sidebarClickAt(serverTree.currentIndex) } } }
            MenuSeparator {}
            Action { text: "Detach Tab";              onTriggered: detachBuffer(currentServer, currentChannel !== "" ? currentChannel : currentServer) }
            Action { text: "Attach Tab";              onTriggered: attachBuffer(currentServer, currentChannel !== "" ? currentChannel : currentServer, true) }
            MenuSeparator {}
            Action { text: "Close Tab";               onTriggered: {
                    if (currentChannel !== "" && (currentChannel.startsWith("#") || currentChannel.startsWith("&"))) {
                        ircManager.partChannel(currentChannel, "")
                    } else if (currentServer !== "") {
                        ircManager.closeServer(currentServer)
                    }
                }
            }
            Action { text: "Close All Tabs";          onTriggered: ircManager.disconnectAll() }
        }


        // ═══ Scripts ═══
        Menu {
            title: "Scripts"

            Action { text: "Loaded Scripts..."; onTriggered: scriptsDialog.open() }
            MenuSeparator {}
            Action { text: "Load Script..."; onTriggered: scriptFileDialog.open() }
            Action { text: "Reload All Scripts"; onTriggered: root.reloadAllScripts() }
            MenuSeparator {}
            Action { text: "Open Scripts Folder"; onTriggered: Qt.openUrlExternally(root.fileUrl(userScriptsDir)) }
        }

        // ═══ Services ═══
        Menu {
            title: "Services"

            // ── NickServ ──
            Menu {
                title: "NickServ"
                Action { text: "Identify...";      onTriggered: { messageInput.text = "/NS IDENTIFY "; messageInput.forceActiveFocus() } }
                Action { text: "Register...";      onTriggered: { messageInput.text = "/NS REGISTER "; messageInput.forceActiveFocus() } }
                Action { text: "Ghost...";         onTriggered: { messageInput.text = "/NS GHOST "; messageInput.forceActiveFocus() } }
                Action { text: "Release...";       onTriggered: { messageInput.text = "/NS RELEASE "; messageInput.forceActiveFocus() } }
                Action { text: "Set Password...";  onTriggered: { messageInput.text = "/NS SET PASSWORD "; messageInput.forceActiveFocus() } }
                Action { text: "Info...";          onTriggered: { messageInput.text = "/NS INFO "; messageInput.forceActiveFocus() } }
                Action { text: "Help";             onTriggered: ircManager.sendRawCommand("PRIVMSG NickServ :HELP") }
            }

            // ── ChanServ (channel-level only) ──
            Menu {
                title: "ChanServ"
                Action { text: "Info";        onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG ChanServ :INFO " + currentChannel) } }
                Action { text: "Topic...";    onTriggered: { messageInput.text = "/CS TOPIC " + currentChannel + " "; messageInput.forceActiveFocus() } }
                Action { text: "Mode...";     onTriggered: { messageInput.text = "/CS MODE " + currentChannel + " "; messageInput.forceActiveFocus() } }
                MenuSeparator {}
                Menu {
                    title: "Access List"
                    Action { text: "Add..."; onTriggered: { messageInput.text = "/CS ACCESS " + currentChannel + " ADD "; messageInput.forceActiveFocus() } }
                    Action { text: "Del..."; onTriggered: { messageInput.text = "/CS ACCESS " + currentChannel + " DEL "; messageInput.forceActiveFocus() } }
                    Action { text: "List";   onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG ChanServ :ACCESS " + currentChannel + " LIST") } }
                }
                Menu {
                    title: "Transfer / Suspend"
                    Action { text: "Transfer..."; onTriggered: { messageInput.text = "/CS TRANSFER " + currentChannel + " "; messageInput.forceActiveFocus() } }
                    Action { text: "Suspend";     onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG ChanServ :SUSPEND " + currentChannel) } }
                }
                Action { text: "Help"; onTriggered: ircManager.sendRawCommand("PRIVMSG ChanServ :HELP") }
            }

            // ── OperServ (channel/server admin only) ──
            Menu {
                title: "OperServ"
                Menu {
                    title: "Channel Status"
                    Action { text: "List Bans";  onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG OperServ :LISTBANS " + currentChannel) } }
                    Action { text: "List Modes"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG OperServ :LISTMODES " + currentChannel) } }
                    Action { text: "List Users"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("PRIVMSG OperServ :LIST " + currentChannel) } }
                }
                Menu {
                    title: "Extended"
                    Action { text: "AKILL...";  onTriggered: { messageInput.text = "/OS AKILL "; messageInput.forceActiveFocus() } }
                    Action { text: "RAKILL..."; onTriggered: { messageInput.text = "/OS RAKILL "; messageInput.forceActiveFocus() } }
                    Action { text: "SET...";    onTriggered: { messageInput.text = "/OS SET "; messageInput.forceActiveFocus() } }
                    Action { text: "GET...";    onTriggered: { messageInput.text = "/OS GET "; messageInput.forceActiveFocus() } }
                }
                Action { text: "Help"; onTriggered: ircManager.sendRawCommand("PRIVMSG OperServ :HELP") }
            }

            // ── HostServ ──
            Menu {
                title: "HostServ"
                Action { text: "Request vHost..."; onTriggered: { messageInput.text = "/HS REQUEST "; messageInput.forceActiveFocus() } }
                Action { text: "On";               onTriggered: ircManager.sendRawCommand("PRIVMSG HostServ :ON") }
                Action { text: "Off";              onTriggered: ircManager.sendRawCommand("PRIVMSG HostServ :OFF") }
                Action { text: "Info...";          onTriggered: { messageInput.text = "/HS INFO "; messageInput.forceActiveFocus() } }
                Action { text: "Help";             onTriggered: ircManager.sendRawCommand("PRIVMSG HostServ :HELP") }
            }

            // ── MemoServ ──
            Menu {
                title: "MemoServ"
                Action { text: "Send..."; onTriggered: { messageInput.text = "/MS SEND "; messageInput.forceActiveFocus() } }
                Action { text: "Read..."; onTriggered: { messageInput.text = "/MS READ "; messageInput.forceActiveFocus() } }
                Action { text: "List";    onTriggered: ircManager.sendRawCommand("PRIVMSG MemoServ :LIST") }
                Action { text: "Del...";  onTriggered: { messageInput.text = "/MS DEL "; messageInput.forceActiveFocus() } }
                Action { text: "Help";    onTriggered: ircManager.sendRawCommand("PRIVMSG MemoServ :HELP") }
            }

            // ── BotServ ──
            Menu {
                title: "BotServ"
                Action { text: "Add Bot..."; onTriggered: { messageInput.text = "/BS ADD "; messageInput.forceActiveFocus() } }
                Action { text: "Del Bot..."; onTriggered: { messageInput.text = "/BS DEL "; messageInput.forceActiveFocus() } }
                Action { text: "List Bots";  onTriggered: ircManager.sendRawCommand("PRIVMSG BotServ :LIST") }
                Action { text: "Help";       onTriggered: ircManager.sendRawCommand("PRIVMSG BotServ :HELP") }
            }

            MenuSeparator {}

            // ── Channel Settings (mode shortcuts) ──
            Menu {
                title: "Channel Settings"
                Action { text: "Invite Only (+i)";   onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +i") } }
                Action { text: "Moderated (+m)";     onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +m") } }
                Action { text: "Secret (+s)";        onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +s") } }
                Action { text: "Topic Lock (+t)";    onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +t") } }
                Action { text: "No External (+n)";   onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +n") } }
                Action { text: "Registered (+r)";    onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " +r") } }
                Action { text: "Set Key (+k)...";    onTriggered: { messageInput.text = "/MODE " + currentChannel + " +k "; messageInput.forceActiveFocus() } }
                Action { text: "Set Limit (+l)...";  onTriggered: { messageInput.text = "/MODE " + currentChannel + " +l "; messageInput.forceActiveFocus() } }
                MenuSeparator {}
                Action { text: "Remove Invite Only"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " -i") } }
                Action { text: "Remove Moderated";   onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " -m") } }
                Action { text: "Remove Secret";      onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " -s") } }
                Action { text: "Remove Key";         onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " -k *") } }
                Action { text: "Remove Limit";       onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel + " -l") } }
            }

            MenuSeparator {}

            // ── Network Info ──
            Menu {
                title: "Network Info"
                Action { text: "Links";    onTriggered: ircManager.sendRawCommand("LINKS") }
                Action { text: "Lusers";   onTriggered: ircManager.sendRawCommand("LUSERS") }
                Action { text: "MOTD";     onTriggered: ircManager.sendRawCommand("MOTD") }
                Action { text: "Admin";    onTriggered: ircManager.sendRawCommand("ADMIN") }
                Action { text: "Stats..."; onTriggered: { messageInput.text = "/STATS "; messageInput.forceActiveFocus() } }
                Action { text: "Trace..."; onTriggered: { messageInput.text = "/TRACE "; messageInput.forceActiveFocus() } }
                Action { text: "Version";  onTriggered: ircManager.sendRawCommand("VERSION") }
                Action { text: "Time";     onTriggered: ircManager.sendRawCommand("TIME") }
            }

            // ── Channel Stats ──
            Menu {
                title: "Channel Stats"
                Action { text: "Modes"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("MODE " + currentChannel) } }
                Action { text: "Topic"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("TOPIC " + currentChannel) } }
                Action { text: "Who";   onTriggered: { if (currentChannel) ircManager.sendRawCommand("WHO " + currentChannel) } }
                Action { text: "Names"; onTriggered: { if (currentChannel) ircManager.sendRawCommand("NAMES " + currentChannel) } }
            }

            // ── Oper Commands ──
            Menu {
                title: "Oper Commands"
                Action { text: "Oper...";    onTriggered: { messageInput.text = "/OPER "; messageInput.forceActiveFocus() } }
                Action { text: "Rehash";     onTriggered: ircManager.sendRawCommand("REHASH") }
                Action { text: "Restart";    onTriggered: ircManager.sendRawCommand("RESTART") }
                Action { text: "SQuit...";   onTriggered: { messageInput.text = "/SQUIT "; messageInput.forceActiveFocus() } }
                Action { text: "GLINE...";   onTriggered: { messageInput.text = "/GLINE "; messageInput.forceActiveFocus() } }
                Action { text: "Kill...";    onTriggered: { messageInput.text = "/KILL "; messageInput.forceActiveFocus() } }
                Action { text: "Wallops..."; onTriggered: { messageInput.text = "/WALLOPS "; messageInput.forceActiveFocus() } }
            }
        }

        // ═══ Help ═══
        Menu {
            title: "Help"
            Action { text: "Documentation";           onTriggered: Qt.openUrlExternally("https://github.com/lord3nd3r/NUchat") }
            Action { text: "Keyboard Shortcuts";     onTriggered: {
                    var s = function(key, def) { return appSettings.value(key, def) || def }
                    var lines = [
                        s("shortcut/closeTab","Ctrl+W") + ": Close Tab",
                        s("shortcut/prevTab","Ctrl+PgUp") + ": Previous Tab",
                        s("shortcut/nextTab","Ctrl+PgDown") + ": Next Tab",
                        s("shortcut/joinChannel","Ctrl+J") + ": Join Channel",
                        s("shortcut/quickConnect","Ctrl+N") + ": Quick Connect",
                        s("shortcut/disconnect","Ctrl+D") + ": Disconnect",
                        s("shortcut/channelList","Ctrl+L") + ": Channel List",
                        s("shortcut/rawLog","Ctrl+R") + ": Raw Log",
                        s("shortcut/search","Ctrl+F") + ": Search",
                        s("shortcut/preferences","Ctrl+P") + ": Preferences",
                        s("shortcut/networkList","Ctrl+Shift+N") + ": Network List",
                        s("shortcut/nickChange","Ctrl+Shift+K") + ": Change Nick",
                        s("shortcut/away","Ctrl+Shift+A") + ": Toggle Away",
                        s("shortcut/scripts","Ctrl+Shift+S") + ": Scripts",
                        s("shortcut/urlGrabber","Ctrl+Shift+U") + ": URL Grabber"
                    ]
                    msgModel.addMessage("system", "Keyboard Shortcuts:  " + lines.join("  |  "))
                }
            }
            Action { text: "Report a Bug";            onTriggered: Qt.openUrlExternally("https://github.com/lord3nd3r/NUchat/issues") }
            MenuSeparator {}
            Action { text: "Check for Updates";       onTriggered: Qt.openUrlExternally("https://github.com/lord3nd3r/NUchat/releases") }
            Action { text: "About NUchat...";         onTriggered: aboutDialog.open() }
        }
    }

    // ── Main Layout ──
    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ═══ LEFT SIDEBAR ═══
        Rectangle {
            id: sidebarPanel
            Layout.preferredWidth: 180
            Layout.fillHeight: true
            color: theme.sidebarBg
            visible: root.prefShowServerTree

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Sidebar header
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    color: theme.sidebarHeaderBg
                    Text {
                        anchors.centerIn: parent
                        text: "SERVERS"
                        color: theme.textMuted
                        font.pixelSize: 10
                        font.bold: true
                        font.letterSpacing: 1.5
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.separator
                }

                ListView {
                    id: serverTree
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: channelListModel
                    clip: true
                    currentIndex: -1
                    boundsBehavior: Flickable.StopAtBounds
                    focus: false  // don't steal focus from input by default
                    keyNavigationEnabled: false  // we handle keys ourselves

                    // ── Keyboard navigation for sidebar ──
                    Keys.onUpPressed: function(event) {
                        if (currentIndex > 0) {
                            currentIndex--
                            sidebarClickAt(currentIndex)
                        }
                        event.accepted = true
                    }
                    Keys.onDownPressed: function(event) {
                        if (currentIndex < channelListModel.count - 1) {
                            currentIndex++
                            sidebarClickAt(currentIndex)
                        }
                        event.accepted = true
                    }
                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_PageUp) {
                            var newIdx = Math.max(0, currentIndex - 10)
                            currentIndex = newIdx
                            sidebarClickAt(currentIndex)
                            event.accepted = true
                        } else if (event.key === Qt.Key_PageDown) {
                            var newIdx2 = Math.min(channelListModel.count - 1, currentIndex + 10)
                            currentIndex = newIdx2
                            sidebarClickAt(currentIndex)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Home) {
                            currentIndex = 0
                            sidebarClickAt(currentIndex)
                            event.accepted = true
                        } else if (event.key === Qt.Key_End) {
                            currentIndex = channelListModel.count - 1
                            sidebarClickAt(currentIndex)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            // Enter returns focus to the message input
                            messageInput.forceActiveFocus()
                            event.accepted = true
                        }
                    }

                    // ── Drag-and-drop state for channel reordering ──
                    property int dragFromIndex: -1
                    property int dropToIndex: -1

                    function cancelDrag() {
                        dragFromIndex = -1
                        dropToIndex = -1
                        sidebarDragProxy.visible = false
                        sidebarDragOverlay.enabled = false
                    }

                    function finishDrag() {
                        if (dragFromIndex >= 0 && dropToIndex >= 0 && dragFromIndex !== dropToIndex) {
                            var range = channelRange(dragFromIndex)
                            if (range.first >= 0) {
                                var fromLocal = dragFromIndex - range.first
                                var toLocal = dropToIndex - range.first
                                if (fromLocal >= 0 && toLocal >= 0 && toLocal <= range.last - range.first) {
                                    treeModel.moveChannel(range.serverName, fromLocal, toLocal)
                                    refreshChannelList()
                                    currentIndex = dropToIndex
                                    sidebarClickAt(currentIndex)
                                }
                            }
                        }
                        cancelDrag()
                    }

                    // Floating drag proxy label
                    Rectangle {
                        id: sidebarDragProxy
                        visible: false
                        width: serverTree.width - 10
                        height: 24
                        radius: 3
                        color: Qt.rgba(theme.selectedBg.r, theme.selectedBg.g, theme.selectedBg.b, 0.85)
                        border.color: theme.highlight
                        border.width: 1
                        z: 100
                        property string text: ""
                        Text {
                            anchors.centerIn: parent
                            text: sidebarDragProxy.text
                            color: theme.selectedText
                            font.pixelSize: 12
                        }
                    }

                    // ── Full-sidebar drag overlay (captures mouse during drag) ──
                    MouseArea {
                        id: sidebarDragOverlay
                        anchors.fill: parent
                        z: 50
                        enabled: false
                        cursorShape: Qt.ClosedHandCursor
                        preventStealing: true

                        onPositionChanged: function(mouse) {
                            if (serverTree.dragFromIndex < 0) return
                            sidebarDragProxy.y = mouse.y - 12
                            var cy = mouse.y + serverTree.contentY
                            var hoverIdx = serverTree.indexAtContentY(cy)
                            if (hoverIdx >= 0) {
                                var srcRange = serverTree.channelRange(serverTree.dragFromIndex)
                                if (hoverIdx >= srcRange.first && hoverIdx <= srcRange.last
                                    && channelListModel.get(hoverIdx).entryType === "channel") {
                                    serverTree.dropToIndex = hoverIdx
                                }
                            }
                        }
                        onReleased: serverTree.finishDrag()
                        onCanceled: serverTree.cancelDrag()
                    }

                    // Helper: find the flat-model index range of channels belonging to the same server as flatIndex
                    function channelRange(flatIndex) {
                        var serverIdx = -1
                        for (var k = flatIndex; k >= 0; k--) {
                            if (channelListModel.get(k).entryType === "server") { serverIdx = k; break }
                        }
                        if (serverIdx < 0) return { first: -1, last: -1, serverIdx: -1, serverName: "" }
                        var first = serverIdx + 1
                        var last = first
                        while (last < channelListModel.count && channelListModel.get(last).entryType === "channel")
                            last++
                        return { first: first, last: last - 1, serverIdx: serverIdx, serverName: channelListModel.get(serverIdx).name }
                    }

                    // Compute flat-model index from a content Y coordinate (servers=30px, channels=26px)
                    function indexAtContentY(cy) {
                        var y = 0
                        for (var i = 0; i < channelListModel.count; i++) {
                            var h = (channelListModel.get(i).entryType === "server") ? 30 : 26
                            if (cy >= y && cy < y + h) return i
                            y += h
                        }
                        return -1
                    }

                    delegate: Rectangle {
                        required property int index
                        required property string name
                        required property string entryType
                        required property bool hasUnread
                        required property bool hasHighlight
                        width: serverTree.width
                        height: entryType === "server" ? 30 : 26
                        color: serverTree.currentIndex === index ? theme.selectedBg
                             : delegateMouse.containsMouse ? theme.hoverBg : "transparent"
                        opacity: (serverTree.dragFromIndex === index) ? 0.4 : 1.0

                        // ── Drop indicator line (channels only) ──
                        Rectangle {
                            anchors.left: parent.left; anchors.right: parent.right
                            anchors.top: parent.top
                            height: 2; color: theme.highlight; z: 10
                            visible: serverTree.dropToIndex === index
                                     && serverTree.dragFromIndex !== -1
                                     && serverTree.dragFromIndex !== index
                                     && entryType === "channel"
                        }

                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: entryType === "server" ? 8 : 6
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4

                            // ── Drag handle (channels only) ──
                            Text {
                                visible: entryType === "channel"
                                text: "\u2807"
                                color: "#666"
                                font.pixelSize: 14
                                width: 14
                                verticalAlignment: Text.AlignVCenter

                                MouseArea {
                                    id: chDragArea
                                    anchors.fill: parent
                                    cursorShape: Qt.OpenHandCursor
                                    enabled: entryType === "channel"

                                    onPressed: function(mouse) {
                                        serverTree.dragFromIndex = index
                                        serverTree.currentIndex = index
                                        sidebarDragProxy.text = name
                                        var delegateRect = chDragArea.parent.parent.parent
                                        sidebarDragProxy.y = delegateRect.mapToItem(serverTree, 0, 0).y
                                        sidebarDragProxy.visible = true
                                        sidebarDragOverlay.enabled = true
                                    }
                                }
                            }

                            // Icon/bullet (server caret or channel dot)
                            Text {
                                visible: entryType === "server"
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.collapsedServers[name] ? "\u25B8" : "\u25BE"
                                color: theme.textMuted
                                font.pixelSize: 10
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        var c = root.collapsedServers
                                        if (c[name]) {
                                            delete c[name]
                                        } else {
                                            c[name] = true
                                        }
                                        root.collapsedServers = c
                                        root.refreshChannelList()
                                    }
                                }
                            }
                            Text {
                                visible: entryType === "channel"
                                anchors.verticalCenter: parent.verticalCenter
                                text: "\u2022"
                                color: theme.nickVoice
                                font.pixelSize: 10
                            }

                            Text {
                                id: channelLabel
                                anchors.verticalCenter: parent.verticalCenter
                                text: name
                                color: {
                                    if (serverTree.currentIndex === index) return theme.selectedText
                                    if (hasHighlight) return "#ff4444"   // red for nick mention / PM
                                    if (hasUnread) return "#ffffff"      // bright white for unread
                                    return theme.textSecondary
                                }
                                font.pixelSize: 12
                                font.bold: entryType === "server" || hasUnread || hasHighlight

                                // Highlighted channels are shown in red/bold; no looping
                                // animation (an infinite animation forces the window to
                                // redraw every frame and pegged the CPU).
                            }
                        }

                        MouseArea {
                            id: delegateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            z: -1
                            acceptedButtons: Qt.NoButton // Let TapHandlers do the clicking
                        }

                        TapHandler {
                            acceptedButtons: Qt.LeftButton
                            onTapped: {
                                serverTree.currentIndex = index
                                if (entryType === "channel") {
                                    var srvLeft = ""
                                    for (var l = index - 1; l >= 0; l--) {
                                        if (channelListModel.get(l).entryType === "server") {
                                            srvLeft = channelListModel.get(l).name
                                            break
                                        }
                                    }
                                    root.currentServer = srvLeft
                                    root.currentChannel = name
                                    ircManager.switchToChannel(srvLeft, name)
                                    root.channelTopic = ircManager.channelTopic
                                    root.channelUsers = ircManager.channelUsers
                                } else {
                                    root.currentServer = name
                                    root.currentChannel = ""
                                    ircManager.switchToChannel(name, name)
                                }
                            }
                        }

                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: {
                                if (entryType === "channel") {
                                    var srv = ""
                                    for (var k = index - 1; k >= 0; k--) {
                                        if (channelListModel.get(k).entryType === "server") {
                                            srv = channelListModel.get(k).name
                                            break
                                        }
                                    }
                                    treeChannelMenu.targetServer = srv
                                    treeChannelMenu.targetChannel = name
                                    treeChannelMenu.popup()
                                } else {
                                    treeServerMenu.targetServer = name
                                    treeServerMenu.popup()
                                }
                            }
                        }
                    }
                }
            }
        }

        // Sidebar / chat separator
        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: theme.separator
            visible: sidebarPanel.visible
        }

        // ═══ CENTER: Chat Area ═══
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ── Topic bar (mIRC-style: click to edit raw topic, Enter to set) ──
            Rectangle {
                id: topicBarRect
                Layout.fillWidth: true
                Layout.minimumHeight: 30
                Layout.maximumHeight: 60
                Layout.preferredHeight: topicEditing ? topicEditField.implicitHeight + 12
                                                     : topicText.implicitHeight + 12
                color: theme.topicBg
                visible: root.prefShowTopicBar

                property bool topicEditing: false

                function canEditTopic() {
                    return currentChannel !== "" &&
                           (currentChannel.startsWith('#') || currentChannel.startsWith('&'))
                }

                function startTopicEdit() {
                    if (!canEditTopic()) return
                    topicEditing = true
                    // Edit the RAW topic (mIRC control codes intact), not the
                    // rendered HTML — exactly what gets sent back to the server
                    topicEditField.text = ircManager.channelTopicRaw()
                    topicEditField.forceActiveFocus()
                    topicEditField.selectAll()
                }

                // ── Display mode: rendered topic (colors, formatting, links) ──
                Text {
                    id: topicText
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !topicBarRect.topicEditing
                    text: {
                        if (currentChannel === "") return "No channel selected"
                        var t = root.channelTopic
                        var m = root.channelModes
                        var header = currentChannel
                        if (m && m !== "") header += " <font color='" + theme.textMuted + "'>(" + m + ")</font>"
                        if (t && t !== "") header += " — " + t
                        return header
                    }
                    textFormat: Text.RichText
                    color: theme.textMuted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight

                    MouseArea {
                        id: topicMouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: topicText.linkAt(mouseX, mouseY) !== ""
                                     ? Qt.PointingHandCursor
                                     : (topicBarRect.canEditTopic() ? Qt.IBeamCursor : Qt.ArrowCursor)
                        onClicked: function(mouse) {
                            // Links stay clickable; clicking anywhere else
                            // enters inline edit mode (mIRC topic box behavior)
                            var link = topicText.linkAt(mouse.x, mouse.y)
                            if (link !== "") {
                                ircManager.openExternalUrl(link)
                                return
                            }
                            topicBarRect.startTopicEdit()
                        }
                    }
                }

                // ── Edit mode: raw topic, Enter sets / Esc cancels ──
                TextField {
                    id: topicEditField
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    visible: topicBarRect.topicEditing
                    color: theme.textPrimary
                    font.pixelSize: 12
                    placeholderText: "Enter new topic (empty clears it)..."
                    placeholderTextColor: theme.textMuted
                    background: Rectangle {
                        color: Qt.darker(theme.topicBg, 1.2)
                        border.color: theme.accent
                        border.width: 1
                        radius: 3
                    }

                    Keys.onReturnPressed: {
                        var newTopic = text.trim()
                        if (newTopic !== "") {
                            ircManager.sendMessage(currentChannel, "/topic " + newTopic)
                        } else if (ircManager.channelTopicRaw() !== "") {
                            // Empty input clears an existing topic
                            ircManager.sendRawCommand("TOPIC " + currentChannel + " :")
                        }
                        topicBarRect.topicEditing = false
                        messageInput.forceActiveFocus()
                    }
                    Keys.onEnterPressed: Keys.onReturnPressed(event)
                    Keys.onEscapePressed: {
                        topicBarRect.topicEditing = false
                        messageInput.forceActiveFocus()
                    }
                    onActiveFocusChanged: {
                        if (!activeFocus) topicBarRect.topicEditing = false
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: theme.separator
                visible: topicBarRect.visible
            }

            // ── Message area ──
            ScrollView {
                id: chatScrollView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                TextArea {
                    id: chatArea
                    readOnly: true
                    activeFocusOnPress: false  // never steal focus from messageInput
                    selectByMouse: true
                    selectedTextColor: theme.highlightText
                    selectionColor: theme.highlight
                    color: theme.textPrimary
                    font.family: root.prefFontFamily
                    font.pixelSize: root.prefFontSize
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.RichText
                    background: Rectangle { color: theme.chatBg }
                    padding: 8

                    onLinkActivated: function(link) {
                        if (link.startsWith("nick://")) {
                            var nick = decodeURIComponent(link.substring(7))
                            nickContextMenu.targetNick = nick
                            nickContextMenu.popup()
                        } else if (link.startsWith("channel://")) {
                            var ch = decodeURIComponent(link.substring(10))
                            channelJoinMenu.targetChannel = ch
                            channelJoinMenu.popup()
                        } else if (link.startsWith("eventgroup://")) {
                            var gid = parseInt(link.substring(13))
                            var oldContentY = chatScrollView.contentItem.contentY
                            var oldCursor = chatArea.cursorPosition
                            var wasAtBottom = !root.userScrolledUp
                            
                            // Temporarily suspend auto-scrolling
                            chatArea.pendingScrollToBottom = true
                            
                            msgModel.toggleEventGroup(gid)
                            chatArea.text = msgModel.allFormattedText()
                            chatArea.cursorPosition = oldCursor
                            
                            Qt.callLater(function() {
                                if (!wasAtBottom) {
                                    chatScrollView.contentItem.contentY = oldContentY
                                } else {
                                    chatArea.startScrollSettle()
                                }
                                chatArea.pendingScrollToBottom = false
                            })
                        } else {
                            ircManager.openExternalUrl(link)
                        }
                    }

                    // Change cursor to hand when hovering a link
                    HoverHandler {
                        cursorShape: chatArea.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
                    }

                    // Forward typing to the message input
                    Keys.onPressed: function(event) {
                        if (event.modifiers & Qt.ControlModifier) return
                        if (event.modifiers & Qt.AltModifier) return
                        if (event.text && event.text.length > 0) {
                            messageInput.forceActiveFocus()
                            messageInput.text += event.text
                            messageInput.cursorPosition = messageInput.text.length
                            event.accepted = true
                        }
                    }

                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: function(eventPoint) {
                            var px = eventPoint.position.x
                            var py = eventPoint.position.y

                            // Check for link under cursor first
                            var link = chatArea.linkAt(px, py)
                            if (link && link !== "") {
                                if (link.startsWith("nick://")) {
                                    nickContextMenu.targetNick = decodeURIComponent(link.substring(7))
                                    nickContextMenu.popup()
                                } else if (link.startsWith("channel://")) {
                                    channelJoinMenu.targetChannel = decodeURIComponent(link.substring(10))
                                    channelJoinMenu.popup()
                                } else {
                                    chatLinkMenu.targetUrl = link
                                    chatLinkMenu.popup()
                                }
                                return
                            }

                            // If not over nick or link, show appropriate options
                            if (currentChannel !== "" && !currentChannel.startsWith("#") && !currentChannel.startsWith("&")) {
                                queryContextMenu.targetNick = currentChannel
                                queryContextMenu.popup()
                            } else {
                                channelContextMenu.popup()
                            }
                        }
                    }

                    Connections {
                        target: msgModel
                        function onMessageAdded(formattedLine) {
                            // Live incoming message — fast single-line append
                            chatArea.append(formattedLine)
                            chatArea.docMessages++
                            // Bound QTextDocument memory. MessageModel already caps itself
                            // at the scrollback limit, so count MESSAGES (TextEdit.lineCount
                            // counts wrapped visual lines and would fire on nearly every
                            // message once the buffer is full) and only rebuild the document
                            // after a batch of extra messages, so the O(n) cost is amortised.
                            var cap = Math.max(100, root.prefMaxScrollback)
                            if (chatArea.docMessages > cap + Math.max(100, Math.floor(cap / 4))) {
                                var oldContentY = chatScrollView.contentItem.contentY
                                var oldCursor = chatArea.cursorPosition
                                var wasAtBottom = !root.userScrolledUp
                                chatArea.text = msgModel.allFormattedText()
                                chatArea.docMessages = msgModel.messageCount()
                                chatArea.cursorPosition = oldCursor
                                if (wasAtBottom) {
                                    chatArea.startScrollSettle()
                                } else {
                                    chatScrollView.contentItem.contentY = oldContentY
                                }
                            } else if (!root.userScrolledUp) {
                                // Single-line append: one deferred scroll is enough.
                                // The 50 ms settle timer is only needed after a full
                                // text reload, and restarting it on every live message
                                // kept it ticking constantly in busy channels.
                                if (!chatArea.pendingScrollToBottom)
                                    Qt.callLater(chatArea.scrollToBottom)
                            }
                        }
                        function onCleared() {
                            chatArea.text = ""
                            chatArea.docMessages = 0
                        }
                        function onReloaded() {
                            var fullText = msgModel.allFormattedText()
                            // Channel switch: set entire text in one shot.
                            chatArea.text = fullText
                            chatArea.docMessages = msgModel.messageCount()
                            // Immediately position cursor at end — prevents Qt's
                            // internal ensureVisible(0) from scrolling to top
                            // after the text assignment resets cursorPosition.
                            chatArea.cursorPosition = chatArea.length
                            root.userScrolledUp = false
                            chatArea.startScrollSettle()
                        }
                    }

                    // True while a channel-switch text load or live append is
                    // still being laid out.  Cleared by scrollSettleTimer once
                    // content height has been stable long enough.
                    property bool pendingScrollToBottom: false
                    // Messages currently represented in the document (upper bound;
                    // collapsed event groups count as their individual messages).
                    property int docMessages: 0

                    // Keep scrolling on every contentHeight change while pending.
                    onContentHeightChanged: {
                        if (pendingScrollToBottom) {
                            scrollToBottom()
                        }
                    }

                    // Repeating timer: polls every 50 ms and forces scroll to
                    // bottom until the content height has been stable for 500 ms
                    // (10 consecutive ticks).  This is far more reliable than a
                    // one-shot timer because Qt's rich-text engine can finish
                    // layout across multiple event-loop iterations without
                    // emitting intermediate contentHeight changes.
                    Timer {
                        id: scrollSettleTimer
                        interval: 50
                        repeat: true
                        property int stableCount: 0
                        property real lastHeight: -1
                        onTriggered: {
                            chatArea.scrollToBottom()
                            var f = chatScrollView.contentItem
                            if (Math.abs(f.contentHeight - lastHeight) < 1) {
                                stableCount++
                                if (stableCount >= 10) { // stable for 500 ms
                                    chatArea.pendingScrollToBottom = false
                                    stableCount = 0
                                    lastHeight = -1
                                    stop()
                                }
                            } else {
                                stableCount = 0
                                lastHeight = f.contentHeight
                            }
                        }
                    }

                    function startScrollSettle() {
                        pendingScrollToBottom = true
                        scrollSettleTimer.stableCount = 0
                        scrollSettleTimer.lastHeight = -1
                        scrollToBottom()
                        scrollSettleTimer.restart()
                    }

                    // Scroll the Flickable to the absolute bottom.  Uses both
                    // contentY (immediate) and cursorPosition (tells Qt's
                    // internal layout to make the end visible).
                    function scrollToBottom() {
                        var f = chatScrollView.contentItem
                        f.contentY = Math.max(0, f.contentHeight - f.height)
                        // Position cursor at end so Qt keeps the bottom
                        // visible, but preserve messageInput focus — on some
                        // Qt builds setting cursorPosition grabs activeFocus.
                        var hadInputFocus = messageInput.activeFocus
                        chatArea.cursorPosition = chatArea.length
                        if (hadInputFocus) messageInput.forceActiveFocus()
                        root.userScrolledUp = false
                        root.userScrolledUpManual = false
                    }

                    Component.onCompleted: {
                        text = msgModel.allFormattedText()
                        cursorPosition = length
                        startScrollSettle()
                    }
                }

                // ── Scroll position tracking ──
                Connections {
                    target: chatScrollView.contentItem
                    function onContentYChanged() {
                        // During a reload/channel-switch, ignore contentY
                        // changes — the layout is still settling and these
                        // intermediate positions are not user-initiated scrolls.
                        if (chatArea.pendingScrollToBottom) return

                        var f = chatScrollView.contentItem
                        var atBottom = (f.contentY + f.height) >= (f.contentHeight - 20)
                        root.userScrolledUp = !atBottom
                        // Only mark as "manually scrolled" when the window
                        // is focused — prevents false positives from content
                        // growing while tabbed away.
                        if (root.active) {
                            root.userScrolledUpManual = !atBottom
                        }
                    }
                }

                // ── Jump to bottom button ──
                Rectangle {
                    id: jumpToBottomBtn
                    width: 140; height: 32
                    radius: 16
                    color: theme.buttonBg
                    border.color: theme.accent; border.width: 1
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    visible: root.userScrolledUp
                    opacity: root.userScrolledUp ? 0.9 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 200 } }
                    z: 10

                    Row {
                        anchors.centerIn: parent; spacing: 6
                        Text { text: "↓"; color: theme.accent; font.pixelSize: 14; font.bold: true }
                        Text { text: "New messages"; color: theme.buttonText; font.pixelSize: 11 }
                    }

                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: chatArea.scrollToBottom()
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: theme.separator
            }

            // ── Input bar ──
            Rectangle {
                Layout.fillWidth: true
                Layout.minimumHeight: 42
                Layout.preferredHeight: Math.min(Math.max(messageInput.contentHeight + 12, 42), 120)
                Layout.maximumHeight: 120
                color: theme.nickListBg

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 4

                    TextArea {
                        id: messageInput
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        placeholderText: currentChannel !== ""
                            ? "Message " + currentChannel + "..."
                            : "Type /join #channel..."
                        placeholderTextColor: theme.placeholder
                        color: theme.textInput
                        font.family: root.prefFontFamily
                        font.pixelSize: root.prefFontSize
                        enabled: currentChannel !== "" || currentServer !== ""
                        wrapMode: TextEdit.Wrap
                        background: Rectangle {
                            color: theme.inputBg
                            border.color: messageInput.activeFocus ? theme.inputBorderFocus : theme.inputBorder
                            border.width: 1
                            radius: 3
                        }

                        property var currentMisspelledWordInfo: null
                        property var spellCheckerObj: null

                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: function(eventPoint) {
                                messageInput.currentMisspelledWordInfo = null;
                                suggestionsInstantiator.model = [];
                                
                                if (messageInput.spellCheckerObj) {
                                    var pos = messageInput.positionAt(eventPoint.position.x, eventPoint.position.y);
                                    var txt = messageInput.text;
                                    var start = pos;
                                    while (start > 0 && txt.charAt(start - 1).match(/[a-zA-Z]/)) start--;
                                    var end = pos;
                                    while (end < txt.length && txt.charAt(end).match(/[a-zA-Z]/)) end++;
                                    if (start < end) {
                                        var word = txt.substring(start, end);
                                        if (!messageInput.spellCheckerObj.isCorrect(word)) {
                                            messageInput.currentMisspelledWordInfo = { start: start, end: end };
                                            var sugs = messageInput.spellCheckerObj.suggestions(word);
                                            sugs = sugs.slice(0, 5); // limit to 5 suggestions
                                            if (sugs.length === 0) sugs = ["(No spelling suggestions)"];
                                            suggestionsInstantiator.model = sugs;
                                        }
                                    }
                                }
                                inputContextMenu.popup()
                            }
                        }

                        // Use a Loader to load SpellHighlighter conditionally
                        Loader {
                            active: appSettings.value("input/spellCheck", true) === true || appSettings.value("input/spellCheck", true) === "true"
                            sourceComponent: Component {
                                Item {
                                    property var spellCheckFactory: Qt.createQmlObject('import QtQuick 2.15; import NUchat 1.0; SpellHighlighter { spellChecker: SpellChecker {} enabled: true }', messageInput, "SpellHighlighterLoader")
                                    Component.onCompleted: {
                                        if (spellCheckFactory) {
                                            spellCheckFactory.textDocument = messageInput.textDocument
                                            messageInput.spellCheckerObj = spellCheckFactory.spellChecker;
                                        }
                                    }
                                }
                            }
                        }

                        Menu {
                            id: inputContextMenu
                            palette.base: theme.menuBg
                            palette.text: theme.menuText
                            palette.highlight: theme.menuHighlight
                            palette.highlightedText: theme.menuHighlightText

                            Instantiator {
                                id: suggestionsInstantiator
                                model: []
                                delegate: MenuItem {
                                    text: modelData
                                    font.bold: true
                                    enabled: modelData !== "(No spelling suggestions)"
                                    onTriggered: {
                                        var wordInfo = messageInput.currentMisspelledWordInfo;
                                        if (wordInfo) {
                                            messageInput.remove(wordInfo.start, wordInfo.end);
                                            messageInput.insert(wordInfo.start, modelData);
                                        }
                                    }
                                }
                                onObjectAdded: function(index, object) { inputContextMenu.insertItem(index, object) }
                                onObjectRemoved: function(index, object) { inputContextMenu.removeItem(object) }
                            }

                            MenuSeparator { visible: suggestionsInstantiator.model.length > 0 }

                            Action { text: "Cut"; enabled: messageInput.selectedText.length > 0; onTriggered: messageInput.cut() }
                            Action { text: "Copy"; enabled: messageInput.selectedText.length > 0; onTriggered: messageInput.copy() }
                            Action { text: "Paste"; enabled: messageInput.canPaste; onTriggered: messageInput.paste() }
                            Action { text: "Delete"; enabled: messageInput.selectedText.length > 0; onTriggered: messageInput.remove(messageInput.selectionStart, messageInput.selectionEnd) }
                            MenuSeparator {}
                            Action { text: "Select All"; enabled: messageInput.length > 0; onTriggered: messageInput.selectAll() }
                        }

                        // Tab completion for nicknames
                        property string tabPrefix: ""
                        property int tabIndex: -1
                        property var tabMatches: []
                        property int tabWordStart: -1
                        property string tabInserted: ""

                        Keys.onTabPressed: function(event) {
                            event.accepted = true
                            if (!boolPref("input/tabCompletion", true)) return
                            if (!channelUsers || channelUsers.length === 0) return
                            var txt = messageInput.text
                            var curPos = messageInput.cursorPosition

                            var isCycling = false;
                            if (messageInput.tabMatches.length > 0 && messageInput.tabWordStart >= 0 && messageInput.tabWordStart <= curPos) {
                                var expectedText = txt.substring(messageInput.tabWordStart, curPos);
                                if (expectedText === messageInput.tabInserted) {
                                    isCycling = true;
                                }
                            }

                            if (!isCycling) {
                                var before = txt.substring(0, curPos)
                                var wordStart = before.lastIndexOf(' ') + 1
                                var partial = before.substring(wordStart)
                                if (partial === "") return

                                messageInput.tabPrefix = partial
                                messageInput.tabWordStart = wordStart
                                messageInput.tabIndex = 0
                                var matches = []
                                var lp = partial.toLowerCase()
                                for (var i = 0; i < channelUsers.length; i++) {
                                    var nick = channelUsers[i].replace(/^[@%+~&!.]+/, '')
                                    if (nick.toLowerCase().indexOf(lp) === 0)
                                        matches.push(nick)
                                }
                                messageInput.tabMatches = matches
                            } else {
                                messageInput.tabIndex = (messageInput.tabIndex + 1) % messageInput.tabMatches.length
                            }

                            if (messageInput.tabMatches.length === 0) return
                            var completion = messageInput.tabMatches[messageInput.tabIndex]
                            var suf = appSettings.value("input/completionSuffix", ":")
                            if (suf === undefined || suf === null) suf = ":"
                            var suffix = (messageInput.tabWordStart === 0) ? (suf + " ") : " "
                            messageInput.tabInserted = completion + suffix
                            
                            var after = txt.substring(curPos)
                            messageInput.text = txt.substring(0, messageInput.tabWordStart) + messageInput.tabInserted + after
                            messageInput.cursorPosition = messageInput.tabWordStart + messageInput.tabInserted.length
                        }

                        Keys.onPressed: function(event) {
                            // mIRC formatting control codes
                            if (event.modifiers & Qt.ControlModifier) {
                                var ctrl = ""
                                if (event.key === Qt.Key_K) ctrl = "\x03"      // Color
                                else if (event.key === Qt.Key_B) ctrl = "\x02" // Bold
                                else if (event.key === Qt.Key_U) ctrl = "\x1F" // Underline
                                else if (event.key === Qt.Key_I) ctrl = "\x1D" // Italic
                                else if (event.key === Qt.Key_O) ctrl = "\x0F" // Reset
                                if (ctrl !== "") {
                                    event.accepted = true
                                    var pos = messageInput.cursorPosition
                                    messageInput.text = messageInput.text.substring(0, pos) + ctrl + messageInput.text.substring(pos)
                                    messageInput.cursorPosition = pos + 1
                                    return
                                }
                            }

                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                if (event.modifiers & Qt.ShiftModifier) {
                                    return
                                }
                                if (event.modifiers === Qt.NoModifier || event.modifiers === Qt.KeypadModifier) {
                                    event.accepted = true
                                    sendMessage()
                                    return
                                }
                            }

                            // Reset tab completion on non-Tab keys
                            if (event.key !== Qt.Key_Tab && event.key !== Qt.Key_Up && event.key !== Qt.Key_Down && event.key !== Qt.Key_Shift) {
                                messageInput.tabPrefix = ""
                                messageInput.tabMatches = []
                                messageInput.tabIndex = -1
                                messageInput.tabWordStart = -1
                                messageInput.tabInserted = ""
                            }
                            // Up arrow: browse history backwards
                            if (event.key === Qt.Key_Up) {
                                event.accepted = true
                                var histUp = activeCommandHistory()
                                if (histUp.length === 0) return
                                if (historyIndex === -1) {
                                    historyStash = messageInput.text
                                    historyIndex = histUp.length - 1
                                } else if (historyIndex > 0) {
                                    historyIndex--
                                }
                                messageInput.text = histUp[historyIndex]
                                messageInput.cursorPosition = messageInput.text.length
                                return
                            }
                            // Down arrow: browse history forwards
                            if (event.key === Qt.Key_Down) {
                                event.accepted = true
                                var histDown = activeCommandHistory()
                                if (historyIndex === -1) return
                                if (historyIndex < histDown.length - 1) {
                                    historyIndex++
                                    messageInput.text = histDown[historyIndex]
                                } else {
                                    historyIndex = -1
                                    messageInput.text = historyStash
                                    historyStash = ""
                                }
                                messageInput.cursorPosition = messageInput.text.length
                                return
                            }
                        }
                    }

                    Button {
                        id: sendButton
                        text: "Send"
                        Layout.preferredWidth: 60
                        Layout.fillHeight: true
                        enabled: messageInput.text !== "" && (currentChannel !== "" || messageInput.text.startsWith("/"))
                        onClicked: sendMessage()

                        background: Rectangle {
                            color: sendButton.enabled
                                ? (sendButton.down ? theme.buttonPressed : theme.buttonBg)
                                : theme.buttonDisabled
                            radius: 3
                        }
                        contentItem: Text {
                            text: sendButton.text
                            color: sendButton.enabled ? theme.buttonText : theme.buttonTextDisabled
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // ── Lag meter / status bar ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 18
                color: Qt.darker(theme.chatBg, 1.15)

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8; anchors.rightMargin: 8
                    spacing: 12

                    Text {
                        text: currentChannel !== "" ? currentChannel : currentServer
                        color: theme.textMuted; font.pixelSize: 10; elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: {
                            var lag = ircManager.lagMs
                            if (lag < 0) return "Lag: --"
                            return "Lag: " + lag + "ms"
                        }
                        color: {
                            var lag = ircManager.lagMs
                            if (lag < 0) return theme.textMuted
                            if (lag < 100) return "#6a9955"   // green
                            if (lag < 300) return "#e5c07b"   // yellow
                            return "#f44747"                   // red
                        }
                        font.pixelSize: 10; font.bold: true
                    }
                }
            }
        }

        // Chat / nicklist separator
        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: theme.separator
            visible: root.prefShowUserList && currentChannel !== "" && currentChannel.startsWith("#")
        }

        // ═══ RIGHT: Nick List ═══
        Rectangle {
            id: nickListPanel
            Layout.preferredWidth: 160
            Layout.fillHeight: true
            color: theme.nickListBg
            visible: root.prefShowUserList && currentChannel !== "" && currentChannel.startsWith("#")

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Header
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    color: theme.nickListHeaderBg
                    Text {
                        anchors.centerIn: parent
                        text: channelUsers ? channelUsers.length + " USERS" : "USERS"
                        color: theme.textMuted
                        font.pixelSize: 10
                        font.bold: true
                        font.letterSpacing: 1.5
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.separator
                }

                // Nick list
                ListView {
                    id: nickList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: channelUsers || []

                    delegate: Rectangle {
                        required property int index
                        required property string modelData
                        width: nickList.width
                        height: 22
                        property string bareN: modelData.replace(/^[@%+~&!.]+/, '')
                        property bool isSelected: root.selectedNicks.indexOf(bareN) !== -1
                        // away-notify / account-notify; the revision makes these re-evaluate
                        property bool isAway: ircManager.userInfoRevision >= 0 && ircManager.isNickAway(bareN)
                        property string account: ircManager.userInfoRevision >= 0 ? ircManager.nickAccount(bareN) : ""
                        property string awayMsg: isAway ? ircManager.nickAwayMessage(bareN) : ""
                        color: isSelected ? theme.highlight : (nickMouse.containsMouse ? theme.hoverBg : "transparent")

                        ToolTip.visible: nickMouse.containsMouse && (account !== "" || isAway)
                        ToolTip.delay: 600
                        ToolTip.text: (account !== "" ? "Account: " + account : "")
                                      + (account !== "" && isAway ? "\n" : "")
                                      + (isAway ? (awayMsg !== "" ? "Away: " + awayMsg : "Away") : "")

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            opacity: parent.isAway ? 0.45 : 1.0
                            text: modelData
                            color: {
                                // Color by prefix: @ = op, + = voice, % = halfop
                                if (modelData.startsWith("@")) return theme.nickOp
                                if (modelData.startsWith("%")) return theme.nickHalfOp
                                if (modelData.startsWith("+")) return theme.nickVoice
                                if (modelData.startsWith("~")) return theme.nickOwner
                                if (modelData.startsWith("&")) return theme.nickAdmin
                                return theme.nickNormal
                            }
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            width: parent.width - 16
                        }

                        MouseArea {
                            id: nickMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.LeftButton) {
                                    var nick = bareN
                                    var sel = root.selectedNicks.slice()
                                    if (mouse.modifiers & Qt.ControlModifier) {
                                        // Ctrl+click: toggle this nick
                                        var idx = sel.indexOf(nick)
                                        if (idx !== -1) sel.splice(idx, 1); else sel.push(nick)
                                        root.selectedNicks = sel
                                    } else if (mouse.modifiers & Qt.ShiftModifier) {
                                        // Shift+click: range select from last clicked
                                        var users = channelUsers || []
                                        var from = root.lastClickedNickIndex
                                        var to = index
                                        if (from < 0) from = to
                                        var lo = Math.min(from, to), hi = Math.max(from, to)
                                        // keep existing selection from ctrl, add range
                                        for (var r = lo; r <= hi; r++) {
                                            var rn = root.bareNick(users[r])
                                            if (sel.indexOf(rn) === -1) sel.push(rn)
                                        }
                                        root.selectedNicks = sel
                                    } else {
                                        // Plain click: select only this nick
                                        root.selectedNicks = [nick]
                                    }
                                    root.lastClickedNickIndex = index
                                }
                            }
                            onPressed: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    var nick = bareN
                                    // If right-clicked nick isn't selected, select only it
                                    if (root.selectedNicks.indexOf(nick) === -1)
                                        root.selectedNicks = [nick]
                                    root.lastClickedNickIndex = index
                                    nickContextMenu.targetNick = nick
                                    nickContextMenu.popup()
                                }
                            }
                            onDoubleClicked: {
                                var nick = bareN
                                root.selectedNicks = [nick]
                                root.lastClickedNickIndex = index
                                messageInput.text = "/msg " + nick + " "
                                messageInput.forceActiveFocus()
                            }
                        }
                    }
                }

                // ── Channel mode buttons (HexChat-style) ──
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.separator
                    visible: root.prefShowModeButtons
                }
                GridLayout {
                    visible: root.prefShowModeButtons
                    Layout.fillWidth: true
                    Layout.margins: 3
                    columns: 3
                    columnSpacing: 2
                    rowSpacing: 2

                    Repeater {
                        model: [
                            { label: "Op",   cmd: "+o" },
                            { label: "DeOp", cmd: "-o" },
                            { label: "Ban",  cmd: "ban" },
                            { label: "Kick", cmd: "kick" },
                            { label: "Voice",   cmd: "+v" },
                            { label: "DeVoice", cmd: "-v" }
                        ]
                        delegate: Button {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 24
                            text: modelData.label
                            enabled: root.selectedNicks.length > 0 && currentChannel.startsWith("#")
                            onClicked: {
                                root.forEachSelectedNick(function(nick) {
                                    if (modelData.cmd === "kick")
                                        ircManager.sendRawCommand("KICK " + currentChannel + " " + nick)
                                    else if (modelData.cmd === "ban")
                                        ircManager.sendRawCommand("MODE " + currentChannel + " +b " + nick + "!*@*")
                                    else
                                        ircManager.sendRawCommand("MODE " + currentChannel + " " + modelData.cmd + " " + nick)
                                })
                            }
                            background: Rectangle {
                                color: parent.enabled ? (parent.down ? theme.buttonPressed : theme.buttonBg) : theme.buttonDisabled
                                radius: 2
                            }
                            contentItem: Text {
                                text: parent.text; color: parent.enabled ? theme.buttonText : theme.buttonTextDisabled
                                font.pixelSize: 10; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Nick right-click context menu (nick list + chat area) ──
    Menu {
        id: nickContextMenu
        property string targetNick: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        MenuItem { text: "Open Query"; onTriggered: { ircManager.openQuery(currentServer, nickContextMenu.targetNick); messageInput.forceActiveFocus() } }
        MenuItem { text: "Direct Chat (DCC)"; onTriggered: offerDirectChat(nickContextMenu.targetNick) }
        MenuSeparator {}
        MenuItem { text: "WHOIS"; onTriggered: ircManager.sendRawCommand("WHOIS " + nickContextMenu.targetNick) }
        MenuItem { text: "CTCP Version"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + nickContextMenu.targetNick + " :\x01VERSION\x01") }
        MenuItem { text: "CTCP Ping"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + nickContextMenu.targetNick + " :\x01PING " + Date.now() + "\x01") }
        MenuItem { text: "CTCP Time"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + nickContextMenu.targetNick + " :\x01TIME\x01") }
        MenuItem { text: "CTCP Finger"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + nickContextMenu.targetNick + " :\x01FINGER\x01") }
        MenuSeparator {}
        MenuItem { text: "Op"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +o " + n) }) }
        MenuItem { text: "DeOp"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " -o " + n) }) }
        MenuItem { text: "HalfOp"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +h " + n) }) }
        MenuItem { text: "DeHalfOp"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " -h " + n) }) }
        MenuItem { text: "Voice"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +v " + n) }) }
        MenuItem { text: "DeVoice"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " -v " + n) }) }
        MenuSeparator { visible: currentChannel.startsWith("#") || currentChannel.startsWith("&") }
        MenuItem { text: "Invite..."; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: { inviteNickField.text = nickContextMenu.targetNick; inviteDialog.open() } }
        MenuItem { text: "Slap"; onTriggered: forEachSelectedNick(function(n) { ircManager.sendMessage(currentChannel !== "" ? currentChannel : nickContextMenu.targetNick, "/me slaps " + n + " around a bit with a large trout") }) }
        MenuSeparator { visible: currentChannel.startsWith("#") || currentChannel.startsWith("&") }
        MenuItem { text: "Kick"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("KICK " + currentChannel + " " + n) }) }
        MenuItem { text: "Ban"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +b " + n + "!*@*") }) }
        MenuItem { text: "Kick + Ban"; visible: currentChannel.startsWith("#") || currentChannel.startsWith("&"); onTriggered: forEachSelectedNick(function(n) { ircManager.sendRawCommand("MODE " + currentChannel + " +b " + n + "!*@*"); ircManager.sendRawCommand("KICK " + currentChannel + " " + n) }) }
        MenuItem { text: "Ignore"; onTriggered: forEachSelectedNick(function(n) { ircManager.addIgnore(n); msgModel.addMessage("system", "Now ignoring: " + n) }) }
        MenuSeparator { visible: currentChannel.startsWith("#") || currentChannel.startsWith("&") }

        // ── ChanServ nick operations ──
        Menu {
            title: "ChanServ"
            enabled: currentChannel.startsWith("#") || currentChannel.startsWith("&")
            Action { text: "Op";      onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :OP " + currentChannel + " " + n) }) } }
            Action { text: "DeOp";    onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :DEOP " + currentChannel + " " + n) }) } }
            Action { text: "HalfOp";  onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :HALFOP " + currentChannel + " " + n) }) } }
            Action { text: "Voice";   onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :VOICE " + currentChannel + " " + n) }) } }
            Action { text: "DeVoice"; onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :DEVOICE " + currentChannel + " " + n) }) } }
            MenuSeparator {}
            Action { text: "Kick";      onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :KICK " + currentChannel + " " + n) }) } }
            Action { text: "Ban";       onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :BAN " + currentChannel + " " + n) }) } }
            Action { text: "Unban";     onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :UNBAN " + currentChannel + " " + n) }) } }
            Action { text: "Kick+Ban";  onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :KICKBAN " + currentChannel + " " + n) }) } }
            Action { text: "Quiet";     onTriggered: { if (currentChannel) forEachSelectedNick(function(n) { ircManager.sendRawCommand("PRIVMSG ChanServ :QUIET " + currentChannel + " " + n) }) } }
        }

        // ── OperServ nick operations ──
        Menu {
            title: "OperServ"
            Action { text: "Kill...";   onTriggered: { messageInput.text = "/KILL " + nickContextMenu.targetNick + " "; messageInput.forceActiveFocus() } }
            Action { text: "AKILL...";  onTriggered: { messageInput.text = "/OS AKILL ADD " + nickContextMenu.targetNick + "!*@* "; messageInput.forceActiveFocus() } }
            Action { text: "GLINE...";  onTriggered: { messageInput.text = "/GLINE " + nickContextMenu.targetNick + "!*@* "; messageInput.forceActiveFocus() } }
            Action { text: "KLINE...";  onTriggered: { messageInput.text = "/KLINE " + nickContextMenu.targetNick + "!*@* "; messageInput.forceActiveFocus() } }
        }
    }

    // ── Channel right-click menu ──
    Menu {
        id: channelContextMenu

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action { text: "Set Topic...";            onTriggered: topicDialog.open() }
        Action { text: "Channel Modes...";        onTriggered: channelModeDialog.open() }
        Action { text: "Ban List...";             onTriggered: banListDialog.open() }
        MenuSeparator {}
        Action { text: "Clear Buffer";            onTriggered: msgModel.clear() }
        Action { text: "Save Buffer...";          onTriggered: root.openSaveBuffer() }
        MenuSeparator {}
        Action { text: "Invite User...";          onTriggered: inviteDialog.open() }
        Action { text: "Part Channel";            onTriggered: { if (currentChannel !== "") ircManager.partChannel(currentChannel, "") } }
    }

    // ── Sidebar Server right-click menu ──
    Menu {
        id: treeServerMenu
        property string targetServer: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action { text: "Connect";    onTriggered: quickConnectDialog.open() }
        Action { text: "Disconnect"; onTriggered: { if (treeServerMenu.targetServer !== "") ircManager.disconnectFromServer(treeServerMenu.targetServer) } }
        Action { text: "Reconnect";  onTriggered: {
                if (treeServerMenu.targetServer !== "") {
                    ircManager.disconnectFromServer(treeServerMenu.targetServer)
                    reconnectTimer.start()
                }
            }
        }
        Action { text: "Close"; onTriggered: { if (treeServerMenu.targetServer !== "") ircManager.closeServer(treeServerMenu.targetServer) } }
    }

    // ── Sidebar Channel right-click menu ──
    Menu {
        id: treeChannelMenu
        property string targetServer: ""
        property string targetChannel: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action { text: "Close"; onTriggered: { if (treeChannelMenu.targetChannel !== "") ircManager.closeChannel(treeChannelMenu.targetServer, treeChannelMenu.targetChannel) } }
        Action {
            text: root.detachedWindows[treeChannelMenu.targetServer + "\n" + treeChannelMenu.targetChannel] ? "Attach Tab" : "Detach Tab"
            onTriggered: {
                if (root.detachedWindows[treeChannelMenu.targetServer + "\n" + treeChannelMenu.targetChannel])
                    attachBuffer(treeChannelMenu.targetServer, treeChannelMenu.targetChannel, true)
                else
                    detachBuffer(treeChannelMenu.targetServer, treeChannelMenu.targetChannel)
            }
        }
        MenuSeparator {}
        Action {
            text: "Clear Buffer"
            onTriggered: {
                // If closing the active buffer, clear msgModel
                if (root.currentServer === treeChannelMenu.targetServer && root.currentChannel === treeChannelMenu.targetChannel) {
                    msgModel.clear()
                }
            }
        }
    }

    // ── WHOIS channel link menu ──
    Menu {
        id: channelJoinMenu
        property string targetChannel: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action {
            text: "Join " + channelJoinMenu.targetChannel
            onTriggered: ircManager.joinChannel(channelJoinMenu.targetChannel, "")
        }
        Action {
            text: "Copy Name"
            onTriggered: imgDownloader.copyToClipboard(channelJoinMenu.targetChannel)
        }
    }

    // ── Chat area link right-click menu ──
    Menu {
        id: chatLinkMenu
        property string targetUrl: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action {
            text: "Open URL"
            onTriggered: ircManager.openExternalUrl(chatLinkMenu.targetUrl)
        }
        Action {
            text: "Copy Link"
            onTriggered: imgDownloader.copyToClipboard(chatLinkMenu.targetUrl)
        }
        MenuSeparator {}
        Action {
            text: "Download Image"
            enabled: {
                var u = chatLinkMenu.targetUrl.toLowerCase()
                return u.endsWith(".png") || u.endsWith(".jpg") || u.endsWith(".jpeg")
                    || u.endsWith(".gif") || u.endsWith(".webp") || u.endsWith(".bmp")
                    || u.endsWith(".svg") || u.endsWith(".tiff")
            }
            onTriggered: {
                if (imgDownloader.saveImageToDownloads(chatLinkMenu.targetUrl)) {
                    msgModel.addMessage("system", "Image saved to Downloads")
                } else {
                    // Not cached yet — download first, then try save
                    imgDownloader.download(chatLinkMenu.targetUrl)
                    msgModel.addMessage("system", "Downloading image… will save when ready")
                }
            }
        }
    }

    // ── Query right-click menu (PM tabs) ──
    Menu {
        id: queryContextMenu
        property string targetNick: ""

        palette.base: theme.menuBg
        palette.text: theme.menuText
        palette.highlight: theme.menuHighlight
        palette.highlightedText: theme.menuHighlightText

        Action { text: "WHOIS"; onTriggered: ircManager.sendRawCommand("WHOIS " + queryContextMenu.targetNick) }
        Action { text: "CTCP Version"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + queryContextMenu.targetNick + " :\x01VERSION\x01") }
        Action { text: "CTCP Ping"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + queryContextMenu.targetNick + " :\x01PING " + Date.now() + "\x01") }
        Action { text: "CTCP Time"; onTriggered: ircManager.sendRawCommand("PRIVMSG " + queryContextMenu.targetNick + " :\x01TIME\x01") }
        MenuSeparator {}
        Action { text: "Slap"; onTriggered: ircManager.sendMessage(queryContextMenu.targetNick, "/me slaps " + queryContextMenu.targetNick + " around a bit with a large trout") }
        Action { text: "Ignore"; onTriggered: { ircManager.addIgnore(queryContextMenu.targetNick); msgModel.addMessage("system", "Now ignoring: " + queryContextMenu.targetNick) } }
        MenuSeparator {}
        Action { text: "Clear Buffer"; onTriggered: msgModel.clear() }
        Action { text: "Close Query"; onTriggered: ircManager.closeChannel(currentServer, queryContextMenu.targetNick) }
    }

    // ── Send message function ──
    property string pendingPasteText: ""

    function sendMessage() {
        var txt = messageInput.text
        if (txt === "") return

        // ── Paste flood protection ──
        // Slash-initial pastes are included: a multi-line blob of commands
        // can flood a channel the same way ordinary text can.
        var lines = txt.split(/\r?\n/).filter(function(l) { return l !== "" })
        if (lines.length > 3) {
            root.pendingPasteText = txt
            pasteFloodDialog.lineCount = lines.length
            pasteFloodDialog.open()
            return
        }

        doSendMessage(txt)
    }

    function doSendMessage(txt) {
        pushCommandHistory(txt)
        historyIndex = -1
        historyStash = ""
        var target = currentChannel !== "" ? currentChannel : (currentServer !== "" ? currentServer : "")
        var lines = txt.split(/\r?\n/)
        for (var i = 0; i < lines.length; i++) {
            var line = lines[i]
            if (line === "") continue
            if (line.startsWith("/")) {
                ircManager.sendMessage(target, line)
            } else if (currentChannel !== "") {
                ircManager.sendMessage(currentChannel, line)
            }
        }
        messageInput.text = ""
        messageInput.forceActiveFocus()
    }

    // ── Paste flood confirmation dialog ──
    Dialog {
        id: pasteFloodDialog
        title: "Paste Flood Warning"
        modal: true; anchors.centerIn: parent
        width: 400
        property int lineCount: 0

        background: Rectangle { color: theme.dialogBg; border.color: theme.dialogBorder; border.width: 1; radius: 6 }
        header: Rectangle {
            height: 36; color: theme.dialogHeaderBg; radius: 6
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 6; color: theme.dialogHeaderBg }
            Text { anchors.centerIn: parent; text: "⚠ Paste Flood Warning"; color: "#e5c07b"; font.pixelSize: 14; font.bold: true }
        }

        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 12
            Text {
                text: "You are about to send " + pasteFloodDialog.lineCount + " lines.\nThis may get you kicked for flooding."
                color: theme.textPrimary; font.pixelSize: 13; wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: "Cancel"
                    onClicked: { pasteFloodDialog.close(); root.pendingPasteText = "" }
                    background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Send Anyway"
                    onClicked: {
                        pasteFloodDialog.close()
                        root.doSendMessage(root.pendingPasteText)
                        root.pendingPasteText = ""
                    }
                    background: Rectangle { color: parent.down ? "#a02020" : "#802020"; radius: 3 }
                    contentItem: Text { text: parent.text; color: "#fff"; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
    }

    // ── IRC event handlers ──
    Connections {
        target: ircManager
        function onServerRegistered(serverName) {
            root.currentServer = serverName
            refreshChannelList()
            // Auto-select the server row in the sidebar (mirrors onChannelJoined / onChannelParted)
            for (var i = 0; i < channelListModel.count; i++) {
                if (channelListModel.get(i).name === serverName &&
                    channelListModel.get(i).entryType === "server") {
                    serverTree.currentIndex = i
                    break
                }
            }
            // Auto-join pending channel after registration
            if (root.pendingAutoJoin !== "") {
                ircManager.joinChannel(root.pendingAutoJoin, "")
                root.pendingAutoJoin = ""
            }
        }
        function onChannelJoined(serverName, channel) {
            root.currentServer = serverName
            root.currentChannel = channel
            refreshChannelList()
            // Auto-select the joined channel in the sidebar
            for (var i = 0; i < channelListModel.count; i++) {
                if (channelListModel.get(i).name === channel &&
                    channelListModel.get(i).entryType === "channel") {
                    serverTree.currentIndex = i
                    break
                }
            }
        }
        function onChannelAdded(serverName, channel) {
            refreshChannelList()
        }
        function onChannelParted(serverName, channel) {
            refreshChannelList()
            if (root.currentServer === serverName && root.currentChannel === channel) {
                root.currentChannel = ""
                ircManager.switchToChannel(serverName, serverName)
                for (var i = 0; i < channelListModel.count; i++) {
                    if (channelListModel.get(i).name === serverName &&
                        channelListModel.get(i).entryType === "server") {
                        serverTree.currentIndex = i
                        break
                    }
                }
            }
        }
        function onServerClosed(serverName) {
            refreshChannelList()
            if (root.currentServer === serverName) {
                root.currentChannel = ""
                root.pendingAutoJoin = ""  // Discard any pending auto-join for a server that is now gone
                // Select a fallback server row if available (mirrors onChannelParted)
                var selected = false
                for (var i = 0; i < channelListModel.count; i++) {
                    if (channelListModel.get(i).entryType === "server") {
                        var next = channelListModel.get(i).name
                        root.currentServer = next
                        ircManager.switchToChannel(next, next)
                        serverTree.currentIndex = i
                        selected = true
                        break
                    }
                }
                if (!selected) {
                    root.currentServer = ""
                }
            }
        }
        function onUnreadStateChanged() {
            updateUnreadStates()
        }
        function onCurrentNickChanged(nick) {
            // Could update a nick display somewhere
        }
        function onChannelTopicChanged(topic) {
            root.channelTopic = topic
        }
        function onChannelUsersChanged(users) {
            root.channelUsers = users
        }
        function onChannelModesChanged(modes) {
            root.channelModes = modes
        }
    }

    Dialog {
        id: closeConfirmDialog
        title: "Quit NUchat"
        modal: true
        anchors.centerIn: parent
        width: 360
        standardButtons: Dialog.Yes | Dialog.No
        contentItem: Text {
            text: "Close NUchat?"
            color: "#ddd"
            wrapMode: Text.WordWrap
            font.pixelSize: 13
        }
        onAccepted: {
            root.closeConfirmed = true
            root.close()
        }
    }

    // ── Dialogs ──
    NetworkListDialog   { id: networkListDialog }
    QuickConnectDialog  { id: quickConnectDialog }
    JoinChannelDialog   { id: joinChannelDialog }
    NickChangeDialog    { id: nickChangeDialog }
    ChannelListDialog   { id: channelListDialog }
    DccDialog           { id: dccDialog }
    RawLogDialog        { id: rawLogDialog }
    UrlGrabberDialog    { id: urlGrabberDialog }
    AwayLogDialog       { id: awayLogDialog }
    IgnoreListDialog    { id: ignoreListDialog }
    NotifyListDialog    { id: notifyListDialog; currentServer: root.currentServer }
    SearchDialog        { id: searchDialog }
    BanListDialog       { id: banListDialog }
    ChannelModeDialog   { id: channelModeDialog }
    TopicDialog         { id: topicDialog }
    AboutDialog         { id: aboutDialog }
    PreferencesDialog   { id: preferencesDialog }
    ScriptsDialog       { id: scriptsDialog }

    HexChatMigrateDialog {
        id: hexchatMigrateDialog
        onDone: { /* nothing extra needed */ }
    }

    // ── Native file browser for loading Python or Lua scripts ──
    FileDialog {
        id: scriptFileDialog
        title: "Load Script"
        nameFilters: ["Scripts (*.py *.lua)", "Python scripts (*.py)", "Lua scripts (*.lua)", "All files (*)"]
        currentFolder: root.fileUrl(userScriptsDir)
        onAccepted: root.loadScriptFile(ircManager.localPath(selectedFile))
    }

    // Script engine messages (loaded, unloaded, errors) go to the open buffer.
    Connections {
        target: (typeof pyEngine !== 'undefined' && pyEngine !== null) ? pyEngine : null
        function onScriptMessage(msg) { msgModel.addMessage("system", msg) }
    }
    Connections {
        target: (typeof luaEngine !== 'undefined' && luaEngine !== null) ? luaEngine : null
        function onScriptMessage(msg) { msgModel.addMessage("system", msg) }
    }

    // ── Save Buffer: the open buffer as plain text with timestamps ──
    FileDialog {
        id: saveBufferDialog
        title: "Save Buffer"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: ["Text files (*.txt)", "All files (*)"]
        onAccepted: {
            var err = ircManager.saveActiveBuffer(selectedFile)
            if (err === "")
                msgModel.addMessage("system", "Buffer saved to " + ircManager.localPath(selectedFile))
            else
                msgModel.addMessage("error", "Could not save the buffer: " + err)
        }
    }

    // ── Inline mini-dialogs ──

    // Private message dialog
    Dialog {
        id: privateNickDialog; title: "Private Message"; width: 340; height: 140; modal: true; anchors.centerIn: parent
        background: Rectangle { color: theme.dialogBg; border.color: theme.dialogBorder; border.width: 1; radius: 6 }
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 10
            RowLayout {
                spacing: 10; Layout.fillWidth: true
                Text { text: "Nickname:"; color: theme.textSecondary; font.pixelSize: 12 }
                TextField {
                    id: pmNickField; Layout.fillWidth: true; placeholderText: "nick"; placeholderTextColor: theme.placeholder
                    color: theme.menuText; font.pixelSize: 12; background: Rectangle { color: theme.dialogFieldBg; border.color: theme.dialogFieldBorder; radius: 2 }
                    onAccepted: pmOkBtn.clicked()
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8; Item { Layout.fillWidth: true }
                Button {
                    id: pmOkBtn; text: "OK"
                    onClicked: {
                        if (pmNickField.text !== "") {
                            ircManager.openQuery(currentServer, pmNickField.text)
                            messageInput.forceActiveFocus()
                            privateNickDialog.close()
                        }
                    }
                    background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Cancel"
                    onClicked: privateNickDialog.close()
                    background: Rectangle { color: parent.down ? theme.dialogBorder : theme.buttonDisabled; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
    }

    // Incoming DCC CHAT offer: never accepted without the user saying so.
    Dialog {
        id: dccChatOfferDialog; title: "DCC CHAT Offer"; width: 420; height: 170; modal: true; anchors.centerIn: parent
        property string offerServer: ""
        property string offerNick: ""
        property string offerPeer: ""
        property bool answered: false
        background: Rectangle { color: theme.dialogBg; border.color: theme.dialogBorder; border.width: 1; radius: 6 }
        onClosed: {
            if (!answered && offerNick !== "")
                msgModel.addMessage("system", "DCC CHAT offer from " + offerNick + " left pending: /DCC ACCEPT " + offerNick + " or /DCC CLOSE " + offerNick)
        }
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 10
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap; color: theme.menuText; font.pixelSize: 12
                text: dccChatOfferDialog.offerNick + " on " + dccChatOfferDialog.offerServer
                      + " wants a direct chat with you from " + dccChatOfferDialog.offerPeer
                      + ". Accepting connects straight to that address (bypassing the IRC server)."
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8; Item { Layout.fillWidth: true }
                Button {
                    text: "Accept"
                    onClicked: {
                        dccChatOfferDialog.answered = true
                        ircManager.acceptDccChat(dccChatOfferDialog.offerServer, dccChatOfferDialog.offerNick)
                        dccChatOfferDialog.close()
                    }
                    background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Decline"
                    onClicked: {
                        dccChatOfferDialog.answered = true
                        ircManager.closeDccChat(dccChatOfferDialog.offerServer, dccChatOfferDialog.offerNick)
                        dccChatOfferDialog.close()
                    }
                    background: Rectangle { color: parent.down ? theme.dialogBorder : theme.buttonDisabled; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
    }
    Connections {
        target: ircManager
        function onDccChatOffered(server, nick, peer) {
            if (dccChatOfferDialog.opened)
                return // the server tab has the /DCC ACCEPT hint for this one
            dccChatOfferDialog.offerServer = server
            dccChatOfferDialog.offerNick = nick
            dccChatOfferDialog.offerPeer = peer
            dccChatOfferDialog.answered = false
            dccChatOfferDialog.open()
        }
    }

    // Invite user dialog
    Dialog {
        id: inviteDialog; title: "Invite User"; width: 340; height: 140; modal: true; anchors.centerIn: parent
        background: Rectangle { color: theme.dialogBg; border.color: theme.dialogBorder; border.width: 1; radius: 6 }
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 10
            RowLayout {
                spacing: 10; Layout.fillWidth: true
                Text { text: "Nickname:"; color: theme.textSecondary; font.pixelSize: 12 }
                TextField {
                    id: inviteNickField; Layout.fillWidth: true; placeholderText: "nick to invite"; placeholderTextColor: theme.placeholder
                    color: theme.menuText; font.pixelSize: 12; background: Rectangle { color: theme.dialogFieldBg; border.color: theme.dialogFieldBorder; radius: 2 }
                    onAccepted: inviteOkBtn.clicked()
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8; Item { Layout.fillWidth: true }
                Button {
                    id: inviteOkBtn; text: "Invite"
                    onClicked: {
                        if (inviteNickField.text !== "" && currentChannel !== "") {
                            ircManager.sendRawCommand("INVITE " + inviteNickField.text + " " + currentChannel)
                            inviteDialog.close()
                        }
                    }
                    background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Cancel"
                    onClicked: inviteDialog.close()
                    background: Rectangle { color: parent.down ? theme.dialogBorder : theme.buttonDisabled; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
    }

    // Server password dialog
    Dialog {
        id: serverPassDialog; title: "Server Password"; width: 340; height: 140; modal: true; anchors.centerIn: parent
        background: Rectangle { color: theme.dialogBg; border.color: theme.dialogBorder; border.width: 1; radius: 6 }
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 10
            RowLayout {
                spacing: 10; Layout.fillWidth: true
                Text { text: "Password:"; color: theme.textSecondary; font.pixelSize: 12 }
                TextField {
                    id: serverPassField; Layout.fillWidth: true; echoMode: TextInput.Password
                    placeholderText: "server password"; placeholderTextColor: theme.placeholder
                    color: theme.menuText; font.pixelSize: 12; background: Rectangle { color: theme.dialogFieldBg; border.color: theme.dialogFieldBorder; radius: 2 }
                    onAccepted: passOkBtn.clicked()
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8; Item { Layout.fillWidth: true }
                Button {
                    id: passOkBtn; text: "Send"
                    onClicked: {
                        if (serverPassField.text !== "") {
                            ircManager.sendRawCommand("PASS " + serverPassField.text)
                            serverPassDialog.close()
                        }
                    }
                    background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Cancel"
                    onClicked: serverPassDialog.close()
                    background: Rectangle { color: parent.down ? theme.dialogBorder : theme.buttonDisabled; radius: 3 }
                    contentItem: Text { text: parent.text; color: theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
    }

}
