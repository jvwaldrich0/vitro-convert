// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Before there is any file.
Item {
    id: start
    required property var app
    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 460)
        spacing: 14
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            Repeater {
                model: [["image", "#ff9f0a"], ["movie", "#bf5af2"], ["music-note", "#ff375f"], ["description", "#0a84ff"]]
                Rectangle {
                    required property var modelData
                    required property int index
                    width: 58
                    height: 58
                    radius: 17
                    color: Qt.alpha(modelData[1], Theme.dark ? 0.18 : 0.14)
                    border.color: Qt.alpha(modelData[1], 0.25)
                    y: start.app.dragging ? (index % 2 ? 5 : -5) : 0
                    Behavior on y { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutBack } }
                    Glyph { anchors.centerIn: parent; name: parent.modelData[0]; size: 28; color: parent.modelData[1] }
                }
            }
        }
        Item { width: 1; height: 2 }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Drop files here to convert them"); color: Theme.text; font { pixelSize: 21; weight: Font.DemiBold } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.15; text: qsTr("Pictures, videos, sound and PDF. The originals stay as they are, and nothing leaves this computer."); color: Theme.dim; font.pixelSize: 13 }
        Item { width: 1; height: 2 }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            PillButton { primary: true; glyph: "add"; text: qsTr("Choose files"); onClicked: start.app.pickFiles() }
            PillButton { glyph: "folder"; text: qsTr("Choose a folder"); onClicked: start.app.pickFolder() }
        }
        Text { // documents need what isn't there on every system
            visible: { start.app.queue.groups; return !start.app.queue.has("office"); }
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Documents need LibreOffice, which isn't installed here. The package is %1.").arg(start.app.queue.package("office"))
            color: Theme.faint
            font.pixelSize: 11
        }
    }
}
