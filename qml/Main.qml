// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property Viewer viewer
    property bool slides: false // the slideshow runs
    property bool cropping: false
    property bool infoOpen: false
    property bool stripOpen: true
    property int interval: 5 // seconds for each image of the slideshow
    property int pictureSize: 168 // in the grid
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool compact: width < 680
    readonly property bool sheetOpen: [ask, saveSheet, preferences, picker].some(s => s.open)
    readonly property bool single: viewer.path !== "" // one image, else the folder
    readonly property bool free: !sheetOpen && !cropping
    readonly property alias canvas: stage.canvas
    property string last // the image that was open
    property int was: Window.Windowed // before it was the full screen

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: single ? viewer.name : viewer.folder.path ? viewer.folder.name : "Vitro Images"
    visible: true
    width: 1080
    height: 720
    minimumWidth: 380
    minimumHeight: 420

    Settings {
        property alias info: window.infoOpen
        property alias strip: window.stripOpen
        property alias interval: window.interval
        property alias pictureSize: window.pictureSize
        property string order: "name"
        property bool backwards: false
        Component.onCompleted: {
            window.viewer.folder.order = order;
            window.viewer.folder.backwards = backwards;
            order = Qt.binding(() => window.viewer.folder.order);
            backwards = Qt.binding(() => window.viewer.folder.backwards);
        }
    }

    function why(what) {
        const all = {
            missing: qsTr("The file isn't there any more."), unreadable: qsTr("The file can't be read."), unknown: qsTr("This isn't an image that can be shown."),
            broken: qsTr("The image is broken."), slow: qsTr("The image took too long, so it was given up."), memory: qsTr("The image needs more memory than there is."),
            unwritable: qsTr("It couldn't be saved here. The original is as it was."), exists: qsTr("There is a file with this name already."),
            changed: qsTr("Another program changed the file, so nothing was saved. It was opened again."), metadata: qsTr("Its camera data can't be kept, so nothing was saved. Save a copy in another format."),
            trash: qsTr("It couldn't be moved to the trash."), restore: qsTr("It couldn't be put back. It is still in the trash."), program: qsTr("The program didn't start."),
            copy: qsTr("The copy for the desktop couldn't be written. The wallpaper is as it was."), wallpaper: qsTr("Plasma didn't change the wallpaper.")
        };
        return all[what] ?? all.broken;
    }
    function toFull(on) {
        if (on === full)
            return;
        if (on) {
            was = visibility;
            showFullScreen();
        } else {
            slides = false;
            was === Window.Maximized ? showMaximized() : showNormal();
        }
    }
    function present(on) {
        if (on && !single)
            viewer.go(0);
        slides = on;
        if (on)
            toFull(true);
    }
    function toGrid() {
        if (single)
            viewer.open("file://" + viewer.folder.path.split("/").map(encodeURIComponent).join("/"));
    }
    function trash(path) {
        const edited = path === viewer.path && viewer.changed;
        if (path)
            edited ? ask.show(qsTr("Move to the trash?"), qsTr("What you changed in this image wasn't saved, and is lost."), "", qsTr("Move to the trash"), () => viewer.trash(path)) : viewer.trash(path);
    }
    function replace() {
        if (!viewer.changed)
            return;
        if (!viewer.canReplace)
            return saveSheet.show();
        ask.show(qsTr("Replace the original?"), qsTr("%1 is written again with your changes. The camera data stays. This can't be undone.").arg(viewer.name), "", qsTr("Replace"), () => viewer.save());
    }
    function browse(folder) { dialog.show(folder); }
    function prefer() { preferences.open = true; }
    function saveAs() { saveSheet.show(); }
    function pick(items, current, at, done) { picker.show(items, current, done, at); }
    function openWith(at) {
        const all = viewer.programs();
        if (!all.length)
            return note.show(qsTr("No other program opens this kind of image."), "info");
        picker.show(all.map(p => ({ name: p.name, icon: p.icon })), -1, i => viewer.openWith(all[i].id), at, qsTr("Open with"));
    }
    function sortMenu(at) {
        const f = viewer.folder, orders = ["name", "date", "size", "kind"], names = [qsTr("Name"), qsTr("Date"), qsTr("Size"), qsTr("Kind")];
        picker.show(names.map(n => ({ name: n })).concat([{ name: f.backwards ? qsTr("Normal order") : qsTr("Reverse order"), glyph: "swap-vert", line: true }]), orders.indexOf(f.order), i => i < 4 ? f.order = orders[i] : f.backwards = !f.backwards, at, qsTr("Order"));
    }
    function menu(at) {
        const has = viewer.ready;
        const all = [
            { name: qsTr("Copy"), symbol: "Ctrl+C", glyph: "content-copy", off: !has, act: () => viewer.copy() },
            { name: qsTr("Copy the path"), symbol: "Ctrl+Shift+C", glyph: "link", act: () => { viewer.copyPath(); note.show(qsTr("Path copied")); } },
            { name: qsTr("Open with…"), symbol: "Ctrl+E", glyph: "open-in-new", act: () => Qt.callLater(() => openWith(at)) },
            { name: qsTr("Show in the folder"), glyph: "folder-open", act: () => viewer.reveal() },
            { name: qsTr("Set as wallpaper"), glyph: "wallpaper", off: !has, act: () => viewer.setWallpaper() },
            { name: qsTr("Turn left"), symbol: "L", glyph: "rotate-left", off: !has, line: true, act: () => viewer.turn(-1) },
            { name: qsTr("Turn right"), symbol: "R", glyph: "rotate-right", off: !has, act: () => viewer.turn(1) },
            { name: qsTr("Mirror"), symbol: "H", glyph: "flip", off: !has, act: () => viewer.mirror(false) },
            { name: qsTr("Crop"), symbol: "C", glyph: "crop", off: !has || viewer.moving, act: () => cropping = true },
            { name: qsTr("Save a copy…"), symbol: "Ctrl+Shift+S", glyph: "save-as", off: !has, act: () => saveSheet.show() },
            { name: qsTr("Slideshow"), symbol: "F5", glyph: "slideshow", line: true, act: () => present(true) },
            { name: stripOpen ? qsTr("Hide the strip") : qsTr("Show the strip"), symbol: "T", glyph: "view-carousel", act: () => stripOpen = !stripOpen },
            { name: qsTr("Preferences"), symbol: "Ctrl+,", glyph: "settings", act: () => preferences.open = true },
            { name: qsTr("Move to the trash"), symbol: "Del", glyph: "delete", danger: true, line: true, act: () => trash(viewer.path) }
        ];
        picker.show(all, -1, i => all[i].act(), at);
    }
    onClosing: close => {
        if (viewer.pending > 0) {
            close.accepted = false;
            ask.show(qsTr("Close without saving?"), viewer.pending > 1 ? qsTr("%1 images have changes that weren't saved.").arg(viewer.pending) : qsTr("One image has changes that weren't saved."), "", qsTr("Close"), () => Qt.quit());
        }
    }
    Component.onCompleted: last = viewer.path
    onSlidesChanged: if (slides && !full) Qt.callLater(() => toFull(true))

    Binding { target: window.viewer; property: "seen"; value: window.visibility !== Window.Minimized && window.visibility !== Window.Hidden }
    Binding { target: window.viewer; property: "asksInfo"; value: window.infoOpen && window.single && !window.full }
    Connections {
        target: window.viewer
        function onPathChanged() { window.cropping = false; if (window.viewer.path) window.last = window.viewer.path; }
        function onFailed(what) {
            note.show(window.why(what), "error");
            if (what === "changed")
                window.viewer.reload();
        }
        function onSaved(name, copy) { note.show(copy ? qsTr("Saved as %1").arg(name) : qsTr("%1 was replaced").arg(name)); }
        function onTrashed(name) { note.show(qsTr("%1 is in the trash").arg(name), "delete", qsTr("Undo"), () => window.viewer.untrash()); }
        function onRestored(path) { note.show(qsTr("%1 is back in the folder").arg(path.split("/").pop())); }
        function onWallpaperSet(name) { note.show(qsTr("%1 is the wallpaper").arg(name), "wallpaper", qsTr("Undo"), () => window.viewer.unsetWallpaper()); }
        function onWallpaperUnset() { note.show(qsTr("The wallpaper from before is back")); }
        function onCopied() { note.show(qsTr("Image copied")); }
    }
    Timer { // the next one waits until this one is seen
        running: window.slides && window.single && !window.viewer.loading && !window.sheetOpen
        interval: window.interval * 1000
        repeat: true
        onTriggered: window.viewer.step(1, true)
    }
    Frame { id: frame; window: window; radius: 12 }
    Loader {
        id: dialog
        property bool folder: false
        active: false
        sourceComponent: folder ? askFolder : askFile
        function show(folder) { dialog.active = false; dialog.folder = folder; dialog.active = true; item.open(); }
        Component { id: askFile; FileDialog { title: qsTr("Open an image"); currentFolder: window.viewer.folder.path ? "file://" + encodeURI(window.viewer.folder.path) : StandardPaths.writableLocation(StandardPaths.PicturesLocation); onAccepted: window.viewer.open(selectedFile) } }
        Component { id: askFolder; FolderDialog { title: qsTr("Open a folder"); currentFolder: StandardPaths.writableLocation(StandardPaths.PicturesLocation); onAccepted: window.viewer.open(selectedFolder) } }
    }

    component Key: Shortcut { enabled: window.free }
    component ImageKey: Shortcut { enabled: window.free && window.single }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Open]; onActivated: dialog.show(false) }
    Key { sequence: "Ctrl+Shift+O"; onActivated: dialog.show(true) }
    Key { sequence: "Ctrl+,"; onActivated: preferences.open = true }
    Key { sequences: ["F11"]; onActivated: window.toFull(!window.full) }
    Key { sequence: "F5"; enabled: window.free && window.viewer.folder.count > 0; onActivated: window.present(!window.slides) }
    ImageKey { sequences: ["Right", "PgDown", "N"]; onActivated: window.viewer.step(1) }
    ImageKey { sequences: ["Left", "PgUp", "Backspace", "P"]; onActivated: window.viewer.step(-1) }
    ImageKey { sequence: "Space"; onActivated: window.slides ? window.slides = false : window.viewer.moving ? window.viewer.playing = !window.viewer.playing : window.viewer.step(1) }
    ImageKey { sequence: "Home"; onActivated: window.viewer.go(0) }
    ImageKey { sequence: "End"; onActivated: window.viewer.go(window.viewer.folder.count - 1) }
    ImageKey { sequences: ["+", "=", "Ctrl++", "Ctrl+="]; onActivated: window.canvas.zoomTo(window.canvas.zoom * 1.25) }
    ImageKey { sequences: ["-", "Ctrl+-"]; onActivated: window.canvas.zoomTo(window.canvas.zoom / 1.25) }
    ImageKey { sequences: ["1", "Ctrl+1"]; onActivated: window.canvas.zoomTo(1) }
    ImageKey { sequences: ["0", "F", "Ctrl+0"]; onActivated: window.canvas.fit() }
    ImageKey { sequence: "Shift+Left"; onActivated: window.canvas.pan(80, 0) }
    ImageKey { sequence: "Shift+Right"; onActivated: window.canvas.pan(-80, 0) }
    ImageKey { sequence: "Shift+Up"; onActivated: window.canvas.pan(0, 80) }
    ImageKey { sequence: "Shift+Down"; onActivated: window.canvas.pan(0, -80) }
    ImageKey { sequences: ["R", "Ctrl+R"]; onActivated: window.viewer.turn(1) }
    ImageKey { sequences: ["L", "Ctrl+L"]; onActivated: window.viewer.turn(-1) }
    ImageKey { sequence: "H"; onActivated: window.viewer.mirror(false) }
    ImageKey { sequence: "V"; onActivated: window.viewer.mirror(true) }
    ImageKey { sequence: "C"; onActivated: if (window.viewer.ready && !window.viewer.moving) window.cropping = true }
    ImageKey { sequence: "I"; onActivated: window.infoOpen = !window.infoOpen }
    ImageKey { sequence: "T"; onActivated: window.stripOpen = !window.stripOpen }
    ImageKey { sequences: [StandardKey.Undo]; onActivated: window.viewer.undo() }
    ImageKey { sequences: [StandardKey.Redo]; onActivated: window.viewer.redo() }
    ImageKey { sequences: [StandardKey.Save]; onActivated: window.replace() }
    ImageKey { sequence: "Ctrl+Shift+S"; onActivated: if (window.viewer.ready) saveSheet.show() }
    ImageKey { sequences: [StandardKey.Copy]; onActivated: window.viewer.copy() }
    ImageKey { sequence: "Ctrl+Shift+C"; onActivated: { window.viewer.copyPath(); note.show(qsTr("Path copied")); } }
    ImageKey { sequence: "Ctrl+E"; onActivated: window.openWith() }
    ImageKey { sequence: "Delete"; onActivated: window.trash(window.viewer.path) }
    ImageKey { sequences: ["G", "Return", "Enter", "Alt+Left"]; onActivated: { window.toFull(false); window.toGrid(); } }
    Shortcut { sequence: "Escape"; enabled: !window.sheetOpen; onActivated: if (window.cropping) window.cropping = false; else if (window.full) window.toFull(false); else window.toGrid() }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: window.full ? "#000000" : Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 48 && !window.full)
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }

    Stage { id: stage; app: window; anchors.fill: parent; visible: opacity > 0; enabled: window.single; opacity: window.single ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Theme.calm } } }
    Loader { // the folder, made when it is first seen
        id: grid
        property bool met: false
        readonly property bool on: !window.single && window.viewer.folder.path !== ""
        onOnChanged: { if (on) met = true; if (on && item) item.enter(); }
        Component.onCompleted: if (on) met = true
        anchors.fill: parent
        active: on || met
        visible: opacity > 0
        enabled: on
        opacity: on ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        sourceComponent: Shelf { app: window }
        focus: on
    }
    Loader { anchors.fill: parent; active: !window.single && window.viewer.folder.path === ""; sourceComponent: Start { app: window; onAsked: folder => dialog.show(folder) } }
    WindowButtons { x: 18; y: 17.5; window: window; visible: !window.full }

    DropArea {
        id: drop
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: drag => { drag.accepted = drag.hasUrls && !stage.dragging && window.free; }
        onDropped: drop => { if (drop.urls.length) window.viewer.open(drop.urls[0]); }
        Rectangle { anchors { fill: parent; margins: 8 } visible: drop.containsDrag; radius: 10; color: Qt.alpha(Theme.accent, 0.16); border { width: 2; color: Theme.accent } }
    }

    Toast { id: note; z: 30; lift: window.single && !window.full && stage.stripShown ? 96 : 24 }
    SaveSheet { id: saveSheet; app: window }
    PreferencesSheet { id: preferences; app: window }
    AskSheet { id: ask }
    Picker { id: picker }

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
