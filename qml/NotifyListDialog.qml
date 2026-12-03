import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Dialog {
    id: dlg
    title: "Notify List"
    width: 600
    height: 440
    modal: true
    anchors.centerIn: parent

    // The network being viewed; preselected in the network box
    property string currentServer: ""

    background: Rectangle { color: "#2b2b2b"; border.color: "#555"; border.width: 1; radius: 6 }
    header: Rectangle {
        height: 36; color: "#252526"; radius: 6
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 6; color: "#252526" }
        Text { anchors.centerIn: parent; text: "Notify List"; color: "#ddd"; font.pixelSize: 14; font.bold: true }
    }

    onOpened: {
        refreshNetworks()
        refreshList()
    }

    // Statuses change while the dialog is open
    Connections {
        target: ircManager
        function onNotifyListChanged() { if (dlg.visible) dlg.refreshList() }
    }

    function refreshNetworks() {
        var names = ["All networks"].concat(ircManager.notifyNetworkNames())
        networkBox.model = names
        // Default to the network being viewed
        var idx = names.indexOf(dlg.currentServer)
        networkBox.currentIndex = idx > 0 ? idx : 0
    }

    function refreshList() {
        var keep = notifyView.currentIndex
        notifyModel.clear()
        var entries = ircManager.notifyEntries()
        for (var i = 0; i < entries.length; i++) {
            notifyModel.append({nick: entries[i].nick,
                                network: entries[i].network,
                                status: entries[i].status,
                                onlineOn: entries[i].onlineOn})
        }
        notifyView.currentIndex = Math.min(keep, notifyModel.count - 1)
    }

    function statusText(status, onlineOn) {
        if (status === "online") return "online" + (onlineOn !== "" ? " (" + onlineOn + ")" : "")
        if (status === "offline") return "offline"
        return "not connected"
    }

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 12; spacing: 8

        Text {
            text: "You are told when these nicks come online or go offline. Uses the server's MONITOR list when it has one, otherwise asks the server (ISON) every minute."
            color: "#999"; font.pixelSize: 11; wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 6
            TextField {
                id: newNickField
                Layout.fillWidth: true
                placeholderText: "nick"
                color: "#ddd"; font.pixelSize: 12
                background: Rectangle { color: "#1e1e1e"; border.color: "#444"; border.width: 1; radius: 3 }
                onAccepted: addBtn.clicked()
            }
            ComboBox {
                id: networkBox
                Layout.preferredWidth: 170
                font.pixelSize: 12
            }
            Button {
                id: addBtn
                text: "Add"
                enabled: newNickField.text.trim() !== ""
                onClicked: {
                    var nick = newNickField.text.trim()
                    if (nick === "") return
                    var net = networkBox.currentIndex <= 0 ? "" : networkBox.currentText
                    ircManager.addNotify(nick, net)
                    newNickField.text = ""
                    refreshList()
                }
                background: Rectangle { color: parent.enabled ? (parent.down ? "#1177bb" : "#0e639c") : "#444"; radius: 3 }
                contentItem: Text { text: parent.text; color: parent.enabled ? "#fff" : "#777"; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
        }

        Rectangle {
            Layout.fillWidth: true; height: 24; color: "#252526"
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                Text { text: "Nick"; color: "#aaa"; font.pixelSize: 11; font.bold: true; Layout.preferredWidth: 150 }
                Text { text: "Network"; color: "#aaa"; font.pixelSize: 11; font.bold: true; Layout.preferredWidth: 130 }
                Text { text: "Status"; color: "#aaa"; font.pixelSize: 11; font.bold: true; Layout.fillWidth: true }
                Item { Layout.preferredWidth: 24 }
            }
        }

        ListView {
            id: notifyView
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; boundsBehavior: Flickable.StopAtBounds
            model: ListModel { id: notifyModel }
            delegate: Rectangle {
                required property int index
                required property string nick
                required property string network
                required property string status
                required property string onlineOn
                width: notifyView.width; height: 28
                color: notifyView.currentIndex === index ? "#264f78" : (index % 2 === 0 ? "#2b2b2b" : "#2e2e2e")
                RowLayout {
                    anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                    Text { text: nick; color: "#ccc"; font.pixelSize: 12; Layout.preferredWidth: 150; elide: Text.ElideRight }
                    Text { text: network === "" ? "all networks" : network; color: "#999"; font.pixelSize: 12; Layout.preferredWidth: 130; elide: Text.ElideRight }
                    Text {
                        text: dlg.statusText(status, onlineOn)
                        color: status === "online" ? "#6a9955" : (status === "offline" ? "#ce9178" : "#777")
                        font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight
                    }
                    Button {
                        text: "✕"
                        implicitWidth: 24; implicitHeight: 22
                        onClicked: {
                            ircManager.removeNotify(nick, network)
                            dlg.refreshList()
                        }
                        background: Rectangle { color: parent.hovered ? "#b33" : "transparent"; radius: 3 }
                        contentItem: Text { text: parent.text; color: "#ccc"; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    }
                }
                MouseArea {
                    anchors.fill: parent; z: -1
                    onClicked: notifyView.currentIndex = index
                }
            }

            Text {
                anchors.centerIn: parent
                visible: notifyModel.count === 0
                text: "Nobody on the notify list"
                color: "#666"
                font.pixelSize: 13
            }
        }

        RowLayout {
            Layout.fillWidth: true; spacing: 8
            Text { text: notifyModel.count + " watched"; color: "#888"; font.pixelSize: 11 }
            Item { Layout.fillWidth: true }
            Button {
                text: "Close"; onClicked: dlg.close()
                background: Rectangle { color: parent.down ? "#555" : "#444"; radius: 3 }
                contentItem: Text { text: parent.text; color: "#ccc"; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            }
        }
    }
}
