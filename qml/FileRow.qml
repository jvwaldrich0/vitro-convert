// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One file: what it is, what gets lost, how far it is, or what came out.
Rectangle {
    id: row
    required property var app
    required property int index
    required property var key
    required property string name
    required property string place
    required property string kind
    required property int stage
    required property real part
    required property string facts
    required property list<string> lost
    required property string problem
    required property string detail
    required property string warning
    required property string made
    required property real bytes
    required property real before
    required property bool copied
    required property string small
    readonly property bool current: ListView.isCurrentItem
    readonly property bool working: stage === Queue.Working
    readonly property string line: {
        switch (stage) {
        case Queue.Looking: return qsTr("Reading…");
        case Queue.Unfit: return app.problemText(problem);
        case Queue.Ready: return problem ? app.problemText(problem) : facts;
        case Queue.Waiting: return qsTr("Waiting") + "  ·  " + facts;
        case Queue.Working: return part >= 0 ? Math.floor(part * 100) + " %" : qsTr("Converting…");
        case Queue.Done: return "→ " + made + "  ·  " + app.queue.size(bytes) + gain;
        case Queue.Stopped: return qsTr("Stopped");
        default: return app.problemText(problem);
        }
    }
    readonly property string gain: {
        if (!before || !bytes || Number(kind) > 5)
            return "";
        const by = Math.round((bytes / before - 1) * 100);
        return by < 0 ? "  ·  " + qsTr("%1 % smaller").arg(-by) : "";
    }
    readonly property bool bad: stage === Queue.Failed || stage === Queue.Unfit || (stage === Queue.Ready && problem !== "")
    readonly property string note: {
        if (stage === Queue.Done && warning === "short")
            return qsTr("It ends before the original does: the original may be damaged");
        if (stage === Queue.Done && warning === "damaged")
            return qsTr("The original is damaged, and a part may be missing");
        if (bad || stage === Queue.Stopped)
            return "";
        return lost.map(app.lostText).join("  ·  ");
    }
    width: ListView.view.width - 14
    height: Math.max(58, words.height + 20)
    radius: 13
    color: current && ListView.view.activeFocus ? Theme.hover : area.containsMouse ? Qt.alpha(Theme.hover, 0.06) : Theme.row
    border.width: current && ListView.view.activeFocus ? 1.5 : 0
    border.color: Theme.accent
    Accessible.role: Accessible.ListItem
    Accessible.name: name + ", " + line + (note ? ", " + note : "")
    Component.onCompleted: app.queue.see(key)
    onStageChanged: app.queue.see(key)
    Connections { target: row.app.queue; enabled: row.small === ""; function onChanged() { row.app.queue.see(row.key); } }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: mouse => {
            row.ListView.view.currentIndex = row.index;
            row.ListView.view.forceActiveFocus();
            if (mouse.button === Qt.RightButton)
                row.app.rowMenu(row, mapToItem(null, mouse.x, mouse.y));
        }
        onDoubleClicked: if (row.stage === Queue.Done) row.app.queue.open(row.key)
    }
    Rectangle {
        id: picture
        x: 9
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 40
        radius: 8.5
        color: row.small ? "transparent" : Theme.action
        Image { anchors.fill: parent; source: row.small; smooth: true; mipmap: true }
        Glyph { visible: !row.small; anchors.centerIn: parent; name: row.app.kindGlyph(Number(row.kind)); size: 20; color: Theme.dim }
        Rectangle {
            visible: row.stage === Queue.Done || row.bad
            anchors { right: parent.right; bottom: parent.bottom; margins: -5 }
            width: 18
            height: 18
            radius: 9
            color: Theme.sheet
            Glyph { anchors.centerIn: parent; size: 16; name: row.stage === Queue.Done ? (row.warning ? "warning" : "check-circle") : "error"; color: row.stage === Queue.Done ? (row.warning ? Theme.warning : Theme.good) : row.stage === Queue.Failed ? Theme.danger : Theme.warning }
        }
    }
    Column {
        id: words
        anchors { left: picture.right; leftMargin: 13; right: actions.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
        spacing: 3
        Text { width: parent.width; elide: Text.ElideMiddle; maximumLineCount: 1; text: row.name.replace(/[\r\n]+/g, " "); textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 13; weight: Font.Medium } }
        Item {
            visible: row.working
            width: parent.width
            height: 6
            Rectangle { anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter } height: 5; radius: 2.5; color: Theme.track
                Rectangle { visible: row.part >= 0; width: Math.max(5, parent.width * Math.max(0, row.part)); height: 5; radius: 2.5; color: Theme.accent; Behavior on width { NumberAnimation { duration: Theme.slow } } }
            }
        }
        Text { width: parent.width; elide: row.stage === Queue.Done ? Text.ElideMiddle : Text.ElideRight; wrapMode: row.bad ? Text.Wrap : Text.NoWrap; maximumLineCount: row.bad ? 3 : 1; text: row.line.replace(/[\r\n]+/g, " "); textFormat: Text.PlainText; color: row.stage === Queue.Failed ? Theme.danger : Theme.dim; font.pixelSize: 12; font.features: { "tnum": 1 } }
        Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: row.note; textFormat: Text.PlainText; color: Theme.warning; font.pixelSize: 11 }
    }
    Row {
        id: actions
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { visible: row.copied && row.stage === Queue.Ready && !row.problem && row.width > 460; anchors.verticalCenter: parent.verticalCenter; rightPadding: 6; text: qsTr("copied without loss"); color: Theme.faint; font.pixelSize: 11 }
        GlyphButton { visible: row.stage === Queue.Done; glyph: "open-in-new"; label: qsTr("Open"); onClicked: row.app.queue.open(row.key) }
        GlyphButton { visible: row.stage === Queue.Done; glyph: "folder-open"; label: qsTr("Show in its folder"); onClicked: row.app.queue.show(row.key) }
        GlyphButton { visible: row.stage === Queue.Failed && row.detail !== ""; glyph: "info"; label: qsTr("What the engine said"); onClicked: row.app.explain(row) }
        GlyphButton { visible: row.stage === Queue.Failed || row.stage === Queue.Stopped; glyph: "refresh"; label: qsTr("Try again"); onClicked: row.app.queue.retry(row.key) }
        GlyphButton { visible: row.stage === Queue.Working || row.stage === Queue.Waiting; glyph: "stop-circle"; label: qsTr("Stop"); onClicked: row.app.queue.cancel(row.key) }
        GlyphButton { visible: !row.working && row.stage !== Queue.Waiting; opacity: area.containsMouse || row.current || activeFocus ? 1 : 0.45; glyph: "close"; label: qsTr("Take off the list"); onClicked: row.app.queue.remove(row.key) }
    }
}
