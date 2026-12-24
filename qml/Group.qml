// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The files of one kind have one choice of what they become.
Item {
    id: group
    required property var app
    required property string section
    readonly property var about: app.queue.groups[section]
    readonly property int kind: Number(section)
    width: ListView.view.width - 14
    height: column.height + 22
    function set(what, value) { app.queue.choose(kind, what, value); }
    function pick(chip, what, values, name, hint) {
        app.menu(values.map(v => ({ name: name(v), symbol: hint ? hint(v) : "", act: () => group.set(what, v) })), values.indexOf(about[what]), app.below(chip));
    }
    function chooseFormat() { pick(format, "to", about.targets, app.formatName, app.formatHint); }

    Column {
        id: column
        y: 12
        x: 4
        width: parent.width - 8
        spacing: 8
        Row {
            spacing: 8
            Glyph { anchors.verticalCenter: parent.verticalCenter; name: group.app.kindGlyph(group.kind); size: 18; color: Theme.dim }
            Text { text: group.app.kindName(group.kind); color: Theme.text; font { pixelSize: 15; weight: Font.DemiBold } Accessible.role: Accessible.Heading; Accessible.name: text }
        }
        Flow {
            visible: !!group.about
            width: parent.width
            spacing: 6
            Chip { id: format; set: true; tint: Theme.accent; glyph: "sync"; text: qsTr("Convert to %1").arg(group.app.formatName(group.about?.to ?? "")); onClicked: group.chooseFormat() }
            Chip { visible: (group.about?.codecs.length ?? 0) > 1; text: group.app.codecName(group.about?.codec ?? ""); onClicked: group.pick(this, "codec", group.about.codecs, group.app.codecName, group.app.codecHint) }
            Chip { visible: (group.about?.qualities.length ?? 0) > 1; text: group.app.qualityName(group.about?.quality ?? 0, group.about?.unit ?? ""); onClicked: group.pick(this, "quality", group.about.qualities, v => group.app.qualityName(v, group.about.unit)) }
            Chip { visible: (group.about?.sizes.length ?? 0) > 1; text: group.app.sizeName(group.about?.size ?? 0, group.about?.unit ?? ""); onClicked: group.pick(this, "size", group.about.sizes, v => group.app.sizeName(v, group.about.unit)) }
            Chip { visible: group.about?.strips ?? false; set: group.about?.strip ?? false; tint: Theme.accent; glyph: set ? "visibility-off" : ""; text: set ? qsTr("Without metadata") : qsTr("With metadata"); onClicked: group.set("strip", !set) }
            Chip { visible: group.about?.gpus ?? false; set: group.about?.gpu ?? false; tint: Theme.accent; glyph: "bolt"; text: qsTr("Graphics card"); onClicked: group.set("gpu", !set) }
        }
    }
}
