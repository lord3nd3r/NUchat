import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// One buffer in its own window. The manager feeds bufferModel (a
// MessageModel of its own) as lines arrive; closing the window or Attach
// hands the buffer back to the main window.
Window {
    id: win
    property string server: ""
    property string channel: ""
    property var bufferModel: null
    property bool darkMode: true
    property string fontFamily: "monospace"
    property int fontSize: 13
    property bool released: false
    signal attachRequested(string server, string channel)

    width: 720; height: 480
    visible: true
    title: (channel === server ? server : channel + " on " + server) + " (detached)"
    color: theme.chatBg

    function reattach() {
        if (released) return
        released = true
        attachRequested(server, channel)
    }
    onClosing: reattach()
    onActiveChanged: if (active) ircManager.clearUnread(server, channel)

    Component.onCompleted: {
        if (bufferModel) {
            bufferModel.setDarkMode(darkMode)
            log.text = bufferModel.allFormattedText()
            Qt.callLater(log.scrollToEnd)
        }
        input.forceActiveFocus()
    }
    onDarkModeChanged: if (bufferModel) bufferModel.setDarkMode(darkMode)

    Connections {
        target: win.bufferModel
        ignoreUnknownSignals: true
        function onMessageAdded(formattedLine) {
            var atEnd = scroll.atEnd()
            log.append(formattedLine)
            if (atEnd) Qt.callLater(log.scrollToEnd)
            if (win.active) ircManager.clearUnread(win.server, win.channel)
        }
        function onCleared() { log.text = "" }
        function onReloaded() {
            log.text = win.bufferModel.allFormattedText()
            Qt.callLater(log.scrollToEnd)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            function atEnd() {
                var f = scroll.contentItem
                return f.contentY >= f.contentHeight - f.height - 4
            }
            TextArea {
                id: log
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.RichText
                color: theme.textPrimary
                selectedTextColor: theme.highlightText
                selectionColor: theme.highlight
                font.family: win.fontFamily
                font.pixelSize: win.fontSize
                background: Rectangle { color: theme.chatBg }
                padding: 8
                function scrollToEnd() {
                    var f = scroll.contentItem
                    f.contentY = Math.max(0, f.contentHeight - f.height)
                }
                onLinkActivated: function(link) {
                    if (link.startsWith("http://") || link.startsWith("https://")
                            || link.startsWith("ftp://") || link.startsWith("irc://")
                            || link.startsWith("ircs://"))
                        ircManager.openExternalUrl(link)
                    else if (link.startsWith("channel://"))
                        ircManager.sendMessageTo(win.server, win.channel,
                                                 "/join " + decodeURIComponent(link.substring(10)))
                }
                HoverHandler { cursorShape: log.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 4
            spacing: 4
            TextField {
                id: input
                Layout.fillWidth: true
                placeholderText: win.channel === win.server ? "Type a /command for " + win.server
                                                            : "Message " + win.channel
                placeholderTextColor: theme.placeholder
                color: theme.menuText
                font.family: win.fontFamily
                font.pixelSize: win.fontSize
                background: Rectangle { color: theme.dialogFieldBg; border.color: theme.dialogFieldBorder; radius: 2 }
                onAccepted: {
                    var lines = text.split(/\r?\n/).filter(function(l) { return l !== "" })
                    if (lines.length > 3) {
                        win.bufferModel.addMessage("error", "Pasting more than 3 lines works only in the main window")
                        return
                    }
                    for (var i = 0; i < lines.length; i++)
                        ircManager.sendMessageTo(win.server, win.channel, lines[i])
                    text = ""
                }
            }
            Button {
                text: "Attach"
                onClicked: win.close()
                background: Rectangle { color: parent.down ? theme.buttonPressed : theme.buttonBg; radius: 3 }
                contentItem: Text { text: parent.text; color: theme.buttonText; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
        }
    }
}
