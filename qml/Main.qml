// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property Queue queue
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < 620
    readonly property bool sheetOpen: question.open || picker.open || about.open
    readonly property bool dragging: drop.containsDrag
    readonly property var current: list.currentItem

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (queue.busy ? Math.floor(queue.part * 100) + " % — " : "") + "Vitro Convert"
    width: 860
    height: 640
    minimumWidth: 340
    minimumHeight: 420
    visible: true
    onClosing: event => {
        if (!queue.busy)
            return Qt.quit();
        event.accepted = false;
        question.ask(qsTr("It is still converting"), qsTr("%n file(s) left.", "", queue.left), [{ name: qsTr("Go on in the background"), note: qsTr("The window closes, and a notice tells when it is done."), glyph: "sync", act: () => window.hide() }, { name: qsTr("Stop and close"), note: qsTr("What isn't done is dropped. The originals stay as they are."), glyph: "stop-circle", danger: true, act: () => Qt.quit() }], "sync");
    }

    function come() {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
    }
    function rest() { list.forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, current, at) { picker.show(all, current, i => all[i].act(), at); }
    function below(item) { return item.mapToItem(null, 0, item.height + 4); }
    function pickFiles() { files.active = true; files.item.open(); }
    function pickFolder() { folder.active = true; folder.item.open(); }

    // ---- Words
    function kindName(kind) { return [qsTr("Can't be converted"), qsTr("Pictures"), qsTr("Animations"), qsTr("Videos"), qsTr("Sound"), qsTr("PDF"), qsTr("Documents"), qsTr("Sheets"), qsTr("Slides")][kind] ?? ""; }
    function kindGlyph(kind) { return ["description", "image", "repeat", "movie", "music-note", "description", "subject", "table-rows", "slideshow"][kind] ?? "description"; }
    function formatName(to) { return ({ txt: qsTr("text"), md: "Markdown", webp: "WebP", opus: "Opus", ogg: "Ogg Vorbis", jxl: "JPEG XL", webm: "WebM", apng: qsTr("animated PNG") })[to] ?? to.toUpperCase(); }
    function formatHint(to) { return ({ jpeg: qsTr("photos, opens anywhere"), png: qsTr("no loss, transparency"), webp: qsTr("web"), avif: qsTr("very small"), jxl: qsTr("small and faithful"), heic: "iPhone", tiff: qsTr("print"), ico: qsTr("icons"), mp4: qsTr("plays anywhere"), mkv: qsTr("holds everything"), webm: qsTr("web"), mov: "Apple", mp3: qsTr("plays anywhere"), m4a: "AAC", opus: qsTr("small, good"), flac: qsTr("no loss"), wav: qsTr("no loss, large") })[to] ?? ""; }
    function codecName(codec) { return ({ h264: "H.264", hevc: "H.265", av1: "AV1", vp9: "VP9" })[codec] ?? codec; }
    function codecHint(codec) { return ({ h264: qsTr("plays anywhere"), hevc: qsTr("smaller, slower"), av1: qsTr("smallest, newer players"), vp9: qsTr("slow") })[codec] ?? ""; }
    function qualityName(quality, unit) { return [qsTr("Small file"), qsTr("Balanced"), qsTr("High quality"), unit === "lines" ? qsTr("Copy when it fits") : qsTr("No loss")][quality]; }
    function sizeName(size, unit) {
        if (unit === "dots")
            return qsTr("%1 dots per inch").arg(size || 150);
        return size ? unit === "lines" ? qsTr("Up to %1p").arg(size) : qsTr("Up to %1 px").arg(size) : unit === "auto" ? qsTr("Size by the quality") : qsTr("Original size");
    }
    function lostText(word) {
        return ({ alpha: qsTr("Transparency becomes white"), edges: qsTr("Soft transparent edges become hard"), sounds: qsTr("Only the main sound track is kept"), sound: qsTr("There will be no sound"), texts: qsTr("Subtitles that are pictures are left out"), fonts: qsTr("The fonts of the subtitles are left out"), cover: qsTr("The cover is left out"), videos: qsTr("Only the first picture track is kept"), animation: qsTr("Only the first picture is kept"), hdr: qsTr("HDR becomes normal brightness"), depth: qsTr("Fewer shades of color"), stereo: qsTr("Surround becomes stereo"), pictures: qsTr("Pictures in the text are left out"), data: qsTr("Date, place and camera data are left out"), sheets: qsTr("Only the first sheet is kept") })[word] ?? word;
    }
    function toolName(tool) { return ({ ffmpeg: "FFmpeg", magick: "ImageMagick", gs: "Ghostscript", poppler: "Poppler", rsvg: "librsvg", office: "LibreOffice", pandoc: "Pandoc" })[tool] ?? tool; }
    function problemText(problem) {
        if (problem.startsWith("missing:"))
            return qsTr("It needs %1, which isn't installed").arg(toolName(problem.slice(8)));
        return ({ unknown: qsTr("This kind of file can't be converted"), unreadable: qsTr("It can't be read"), damaged: qsTr("It is damaged, or it isn't what its name says"), locked: qsTr("It is protected with a password"), empty: qsTr("The file is empty"), gone: qsTr("It isn't there anymore"), unconfined: qsTr("The engines can't be shut in on this system"), stuck: qsTr("The engine stopped answering"), toobig: qsTr("The result got too large"), memory: qsTr("It needs more memory than it may take"), engine: qsTr("The engine isn't there anymore"), nospace: qsTr("There is no room on the disk"), nofolder: qsTr("The folder for the result isn't there"), readonly: qsTr("Nothing can be written in the folder for the result"), changed: qsTr("The original changed meanwhile"), notext: qsTr("There is no text in it, only pictures of pages"), write: qsTr("The result couldn't be written"), large: qsTr("It is too large for this format"), silent: qsTr("There is no sound in it"), target: qsTr("It can't become this format") })[problem] ?? qsTr("It couldn't be converted");
    }
    function timeLeft(seconds) {
        if (seconds < 0)
            return "";
        const minutes = Math.round(seconds / 60);
        return seconds < 50 ? qsTr("less than a minute left") : minutes < 60 ? qsTr("about %n minute(s) left", "", Math.max(1, minutes)) : qsTr("about %1 h %2 min left").arg(Math.floor(minutes / 60)).arg(minutes % 60);
    }

    // ---- What can be done
    function rowMenu(row, at) {
        const q = queue, key = row.key, done = row.stage === Queue.Done, over = done || row.stage === Queue.Failed || row.stage === Queue.Stopped, going = row.stage === Queue.Working || row.stage === Queue.Waiting;
        menu([...(done ? [{ name: qsTr("Open"), glyph: "open-in-new", act: () => q.open(key) }] : []), { name: qsTr("Show in its folder"), glyph: "folder-open", act: () => q.show(key) }, ...(over ? [{ name: done ? qsTr("Convert it again") : qsTr("Try again"), glyph: "refresh", act: () => { if (!done) return q.retry(key); q.again(key); } }] : []), going ? { name: qsTr("Stop"), glyph: "stop-circle", line: true, act: () => q.cancel(key) } : { name: qsTr("Take off the list"), glyph: "close", line: true, act: () => q.remove(key) }], -1, at);
    }
    function explain(row) { question.ask(problemText(row.problem), row.detail, [{ name: qsTr("Try again"), glyph: "refresh", act: () => queue.retry(row.key) }], "error"); }
    function chooseFolder(at) {
        menu([{ name: qsTr("Beside the originals"), glyph: "description", act: () => queue.folder = "" }, ...(queue.folder ? [{ name: folderName(queue.folder), glyph: "folder", act: () => {} }] : []), { name: qsTr("Choose a folder…"), glyph: "create-new-folder", line: true, act: () => { target.active = true; target.item.open(); } }], queue.folder ? 1 : 0, at);
    }
    function folderName(path) { return path.split("/").pop() || path; }
    function start() { if (queue.ready && queue.confined) { queue.start(); rest(); } }
    function more(at) {
        menu([{ name: qsTr("Add files…"), symbol: "Ctrl+O", glyph: "add", act: pickFiles }, { name: qsTr("Add a folder…"), symbol: "Ctrl+Shift+O", glyph: "folder", act: pickFolder }, { name: qsTr("Clear what is done"), symbol: "Ctrl+L", glyph: "check", off: !queue.done, line: true, act: () => queue.clear(false) }, { name: qsTr("Clear the list"), glyph: "delete-sweep", off: !queue.count, act: () => queue.clear(true) }, { name: qsTr("What it can convert…"), glyph: "info", line: true, act: () => about.open = true }], -1, at);
    }
    Loader { id: files; active: false; sourceComponent: FileDialog { title: qsTr("Choose files to convert"); fileMode: FileDialog.OpenFiles; onAccepted: window.queue.addUrls(selectedFiles) } }
    Loader { id: folder; active: false; sourceComponent: FolderDialog { title: qsTr("Choose a folder with files to convert"); onAccepted: window.queue.addUrls([selectedFolder]) } }
    Loader {
        id: target
        active: false
        sourceComponent: FolderDialog {
            title: qsTr("Choose where the results go")
            onAccepted: {
                const path = window.queue.local(selectedFolder);
                window.queue.canWrite(path) ? window.queue.folder = path : window.toast(qsTr("Nothing can be written in this folder"), "error");
            }
        }
    }
    Connections {
        target: window.queue
        function onEnded(good, bad, stopped) {
            if (!window.visible) // it was left alone to end; what went wrong is worth a window
                return bad ? window.showMinimized() : Qt.quit();
            if (stopped)
                return window.toast(qsTr("Stopped. The originals are as they were."), "stop-circle");
            bad ? window.toast(qsTr("%n file(s) couldn't be converted", "", bad), "error") : window.toast(qsTr("%n file(s) converted", "", good), "check-circle", good === 1 ? qsTr("Open") : qsTr("Open the folder"), () => window.queue.openResults());
        }
        function onRefused(files) { window.toast(qsTr("%n file(s) left out: they can't be converted", "", files), "info"); }
    }
    Component.onCompleted: rest()
    Frame { id: frame; window: window; radius: 12 }

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Open]; onActivated: window.pickFiles() }
    Key { sequence: "Ctrl+Shift+O"; onActivated: window.pickFolder() }
    Key { sequences: ["Ctrl+Return", "Ctrl+Enter"]; onActivated: window.start() }
    Key { sequence: "Ctrl+."; onActivated: window.queue.cancelAll() }
    Key { sequences: [StandardKey.Refresh, "Ctrl+R"]; onActivated: window.queue.retryAll() }
    Key { sequence: "Ctrl+D"; onActivated: if (window.queue.count) window.chooseFolder(window.below(where)) }
    Key { sequence: "Ctrl+L"; onActivated: window.queue.clear(false) }
    Key { sequence: "F10"; onActivated: window.more(window.below(dots)) }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); window.rest(); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 48)
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }

    Item {
        id: main
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { fill: parent; margins: 12; topMargin: 10 }
        Text { x: 72; height: 30; verticalAlignment: Text.AlignVCenter; text: "Vitro Convert"; color: Theme.text; font { pixelSize: 15; weight: Font.DemiBold } }
        Row {
            anchors.right: parent.right
            y: 1
            spacing: 2
            GlyphButton { glyph: "add"; label: qsTr("Add files"); onClicked: window.pickFiles() }
            GlyphButton { id: dots; glyph: "more-horiz"; label: qsTr("More"); onClicked: window.more(window.below(this)) }
        }
        Rectangle { // what has to be known
            id: bar
            readonly property string words: !window.queue.confined ? qsTr("This system can't shut the engines in (Linux 6.2 with Landlock is needed), so nothing is converted.") : window.queue.lacking.map(tool => qsTr("%1 isn't installed. The package is %2.").arg(window.toolName(tool)).arg(window.queue.package(tool))).join("\n")
            y: 40
            width: parent.width
            height: words ? told.height + 18 : 0
            visible: words !== ""
            radius: 12
            color: Qt.alpha(Theme.warning, 0.14)
            border.color: Qt.alpha(Theme.warning, 0.35)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: words
            Glyph { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; name: "warning"; color: Theme.warning }
            Text { id: told; x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 54; wrapMode: Text.Wrap; text: bar.words; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 12 }
        }
        Start { app: window; visible: !window.queue.count; anchors { fill: parent; topMargin: bar.y + bar.height } }
        ListView {
            id: list
            visible: count > 0
            anchors { left: parent.left; right: parent.right; rightMargin: -6; top: parent.top; topMargin: bar.y + bar.height + (bar.visible ? 4 : 0); bottom: foot.top; bottomMargin: 8 }
            clip: true
            acceptedButtons: Qt.NoButton // the mouse moves the window or chooses; the wheel moves the list
            boundsBehavior: Flickable.StopAtBounds
            spacing: 5
            model: window.queue
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            reuseItems: false
            section.property: "kind"
            section.delegate: Group { app: window }
            delegate: FileRow { app: window }
            onCountChanged: if (currentIndex < 0 && count) currentIndex = 0
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Files")
            Keys.onDeletePressed: if (currentItem) window.queue.remove(currentItem.key)
            Keys.onReturnPressed: if (currentItem?.stage === Queue.Done) window.queue.open(currentItem.key)
            Keys.onMenuPressed: if (currentItem) window.rowMenu(currentItem, window.below(currentItem))
        }
        Thumb { list: list }
        Item {
            id: foot
            visible: window.queue.count > 0
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: visible ? 34 + (total.visible ? 24 : 0) : 0
            Item { // all of them
                id: total
                visible: window.queue.busy
                width: parent.width
                height: 20
                Rectangle {
                    y: 2
                    width: parent.width
                    height: 6
                    radius: 3
                    color: Theme.track
                    Rectangle { width: Math.max(6, parent.width * window.queue.part); height: 6; radius: 3; color: Theme.accent; Behavior on width { NumberAnimation { duration: Theme.slow } } }
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: qsTr("All files") + ", " + Math.floor(window.queue.part * 100) + " %"
                }
            }
            Item {
                y: total.visible ? 24 : 0
                width: parent.width
                height: 34
                Chip {
                    id: where
                    visible: !window.queue.busy
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: "folder"
                    text: window.queue.folder ? window.folderName(window.queue.folder) : qsTr("Beside the originals")
                    onClicked: window.chooseFolder(window.below(where))
                }
                Text {
                    visible: window.queue.busy
                    anchors { left: parent.left; leftMargin: 2; right: act.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideRight
                    text: [qsTr("%n file(s) left", "", window.queue.left), Math.floor(window.queue.part * 100) + " %", window.timeLeft(window.queue.seconds)].filter(t => t).join("  ·  ")
                    color: Theme.dim
                    font { pixelSize: 12; features: { "tnum": 1 } }
                }
                Row {
                    id: act
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: 8
                    PillButton { visible: window.queue.failed > 0 && !window.queue.busy && !window.compact; glyph: "refresh"; text: qsTr("Try the failed again"); onClicked: window.queue.retryAll() }
                    PillButton { visible: window.queue.busy; glyph: "stop-circle"; text: qsTr("Stop all"); onClicked: window.queue.cancelAll() }
                    PillButton { visible: !window.queue.busy || window.queue.ready > 0; enabled: window.queue.ready > 0 && window.queue.confined; primary: true; text: window.queue.ready > 1 ? qsTr("Convert %n file(s)", "", window.queue.ready) : qsTr("Convert"); onClicked: window.start() }
                }
            }
        }
    }
    WindowButtons { x: 18; y: 18.5; window: window }

    DropArea {
        id: drop
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: drag => { drag.accepted = drag.hasUrls && !window.sheetOpen; }
        onDropped: drop => {
            const urls = Array.from(drop.urls); // a copy: it is empty after the drop
            drop.accept(Qt.CopyAction); // never a move: the originals stay
            Qt.callLater(() => window.queue.addUrls(urls));
        }
        Rectangle { anchors { fill: parent; margins: 6 } visible: drop.containsDrag; radius: 9; color: Qt.alpha(Theme.accent, 0.12); border { width: 2; color: Theme.accent } }
    }

    Toast { id: note; z: 60; lift: 24 + foot.height }
    AskSheet { id: question; app: window }
    Sheet { // the engines
        id: about
        title: qsTr("What it can convert")
        subtitle: qsTr("The work is done by programs of the system")
        glyph: "info"
        light: true
        z: 40
        onDismissed: window.rest()
        onAccepted: dismiss()
        Repeater {
            model: [["ffmpeg", qsTr("Videos, sound and animations")], ["magick", qsTr("Pictures")], ["rsvg", qsTr("SVG drawings")], ["poppler", qsTr("PDF to pictures and text")], ["gs", qsTr("Smaller PDF, and PostScript")], ["office", qsTr("Documents, sheets and slides")], ["pandoc", qsTr("Markdown, HTML and EPUB")]]
            Item {
                id: tool
                required property var modelData
                readonly property bool here: { window.queue.groups; return window.queue.has(modelData[0]); }
                width: parent.width
                height: 40
                Glyph { anchors.verticalCenter: parent.verticalCenter; size: 18; name: tool.here ? "check-circle" : "close"; color: tool.here ? Theme.good : Theme.faint }
                Column {
                    x: 30
                    width: parent.width - 30
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: tool.modelData[1]; color: tool.here ? Theme.text : Theme.dim; font.pixelSize: 13 }
                    Text { width: parent.width; elide: Text.ElideRight; text: window.toolName(tool.modelData[0]) + (tool.here ? "" : "  ·  " + qsTr("not installed, the package is %1").arg(window.queue.package(tool.modelData[0]))); color: Theme.dim; font.pixelSize: 11 }
                }
            }
        }
        buttons: PillButton { text: qsTr("Close"); onClicked: about.dismiss() }
    }
    Picker { id: picker; onClosed: window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
