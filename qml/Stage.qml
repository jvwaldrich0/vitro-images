// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One image, with what can be done to it above and the others of the folder below.
Item {
    id: stage
    required property var app
    readonly property Viewer viewer: app.viewer
    readonly property alias canvas: canvas
    readonly property bool dragging: ghost.Drag.active
    readonly property bool full: app.full
    readonly property bool awake: !full || rest.running || touch.hovered || app.sheetOpen // in the full screen everything hides
    readonly property bool stripShown: app.stripOpen && !app.cropping && viewer.folder.count > 1
    readonly property real side: app.infoOpen && !full && !app.cropping ? (app.compact ? 0 : 284) : 0

    Timer { id: rest; interval: 2200 }
    HoverHandler { property point last; onPointChanged: { const p = point.position; if (Math.hypot(p.x - last.x, p.y - last.y) > 3) { last = Qt.point(p.x, p.y); rest.restart(); } } }

    Rectangle {
        id: back
        anchors { fill: canvas }
        visible: !stage.full
        radius: 10
        color: Theme.stage
    }
    Easel {
        id: canvas
        readonly property int gap: stage.full ? 0 : 8
        x: gap
        y: stage.full ? 0 : 50
        width: parent.width - 2 * gap - shift
        height: parent.height - y - (stage.full ? 0 : low)
        property real shift: stage.side
        property real low: stage.stripShown ? 84 : app.cropping ? 66 : gap
        Behavior on shift { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        Behavior on low { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        readonly property var app: stage.app
        viewer: stage.viewer
        radius: stage.full ? 0 : 10
        margin: app.cropping ? 24 : 0
        pace: Theme.calm
        fade: app.slides ? 600 * Theme.pace : 0
        board: Theme.board
        Accessible.role: Accessible.Graphic
        Accessible.name: stage.viewer.name
        opacity: stage.viewer.wrong ? 0 : 1

        WheelHandler {
            enabled: !stage.app.cropping
            acceptedDevices: PointerDevice.Mouse
            onWheel: event => canvas.zoomTo(canvas.zoom * Math.pow(1.25, event.angleDelta.y / 120), Qt.point(event.x, event.y))
        }
        WheelHandler {
            enabled: !stage.app.cropping
            acceptedDevices: PointerDevice.TouchPad
            onWheel: event => {
                const by = event.pixelDelta.x || event.pixelDelta.y ? event.pixelDelta : Qt.point(event.angleDelta.x / 2, event.angleDelta.y / 2);
                if (event.modifiers & Qt.ControlModifier)
                    canvas.zoomNow(canvas.zoom * Math.pow(1.006, by.y), Qt.point(event.x, event.y));
                else
                    canvas.pan(by.x, by.y);
            }
        }
        PinchHandler {
            target: null
            enabled: !stage.app.cropping
            onScaleChanged: delta => canvas.zoomNow(canvas.zoom * delta, centroid.position)
            onTranslationChanged: delta => canvas.pan(delta.x, delta.y)
        }
        MouseArea {
            id: area
            anchors.fill: parent
            enabled: !stage.app.cropping
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton | Qt.BackButton | Qt.ForwardButton
            hoverEnabled: true
            cursorShape: stage.full && !stage.awake ? Qt.BlankCursor : canvas.roomy ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
            property point last
            property point start
            property point speed
            property real when
            onPressed: mouse => {
                canvas.forceActiveFocus();
                last = start = Qt.point(mouse.x, mouse.y);
                speed = Qt.point(0, 0);
                when = Date.now();
                if (mouse.button === Qt.BackButton)
                    stage.viewer.step(-1);
                else if (mouse.button === Qt.ForwardButton)
                    stage.viewer.step(1);
                else if (mouse.button === Qt.MiddleButton)
                    canvas.fitted ? canvas.zoomTo(1, Qt.point(mouse.x, mouse.y)) : canvas.fit();
            }
            onPositionChanged: mouse => {
                if (!(pressedButtons & Qt.LeftButton))
                    return;
                const x = mouse.x - last.x, y = mouse.y - last.y;
                if (canvas.roomy) {
                    const now = Date.now(), ms = Math.max(1, now - when);
                    speed = Qt.point(speed.x * 0.6 + x / ms * 400, speed.y * 0.6 + y / ms * 400);
                    when = now;
                    last = Qt.point(mouse.x, mouse.y);
                    canvas.pan(x, y);
                } else if (Math.hypot(mouse.x - start.x, mouse.y - start.y) > 12 && stage.viewer.ready) {
                    ghost.path = stage.viewer.path;
                    ghost.Drag.active = true;
                }
            }
            onReleased: mouse => { if (mouse.button === Qt.LeftButton && canvas.roomy && Date.now() - when < 60) canvas.glide(speed.x, speed.y); }
            onClicked: mouse => { if (mouse.button === Qt.RightButton) stage.app.menu(mapToItem(null, mouse.x, mouse.y)); }
            onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) stage.app.toFull(!stage.full); }
        }
        Item { // what goes along with the mouse, to other programs
            id: ghost
            property string path
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: Qt.CopyAction
            Drag.mimeData: ({ "text/uri-list": stage.viewer.url })
            Drag.onDragFinished: Drag.active = false
        }
    }
    Column { // when it can't be shown
        visible: stage.viewer.wrong !== ""
        anchors.centerIn: canvas
        width: Math.min(340, canvas.width - 40)
        spacing: 10
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; name: "broken-image"; size: 52; color: stage.full ? "#80ffffff" : Theme.faint }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: stage.viewer.wrong ? stage.app.why(stage.viewer.wrong) : ""; color: stage.full ? "#f5f5f7" : Theme.dim; font.pixelSize: 14 }
        PillButton { visible: stage.viewer.wrong !== "missing"; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Open with…"); glyph: "open-in-new"; onClicked: stage.app.openWith(mapToItem(null, 0, height + 4)) }
    }
    Rectangle { // only when it takes long
        id: busy
        property bool late: false
        Timer { running: stage.viewer.loading || stage.viewer.saving; interval: 350; onRunningChanged: if (!running) busy.late = false; onTriggered: busy.late = true }
        anchors { horizontalCenter: canvas.horizontalCenter; verticalCenter: canvas.verticalCenter }
        visible: late
        width: 44
        height: 44
        radius: 22
        color: Theme.float
        Rectangle { anchors { fill: parent; margins: 11 } radius: 11; color: "transparent"; border { width: 2.5; color: Theme.line } }
        Item { anchors { fill: parent; margins: 11 } RotationAnimation on rotation { running: busy.late; loops: Animation.Infinite; from: 0; to: 360; duration: 900 } Rectangle { x: 8; width: 6; height: 6; radius: 3; color: Theme.accent; y: -1.5 } }
    }

    // over the image
    component Round: Rectangle {
        id: round
        property alias glyph: sign.name
        property string label
        signal clicked
        width: 40
        height: 40
        radius: 20
        color: over.containsMouse ? Qt.lighter(Theme.float, Theme.dark ? 1.35 : 1) : Theme.float
        border.color: Theme.line
        opacity: over.containsMouse ? 1 : 0.85
        scale: over.pressed ? 0.92 : 1
        Behavior on scale { NumberAnimation { duration: Theme.quick } }
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.onPressAction: clicked()
        Glyph { id: sign; anchors.centerIn: parent; size: 24 }
        MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: round.clicked() }
    }
    component Arrow: Item {
        id: arrow
        required property int by
        readonly property bool can: stage.viewer.index >= 0 && stage.viewer.index + by >= 0 && stage.viewer.index + by < stage.viewer.folder.count
        x: by < 0 ? canvas.x : canvas.x + canvas.width - width
        y: canvas.y + canvas.height * 0.2
        width: 72
        height: canvas.height * 0.6
        visible: can && !stage.app.cropping
        HoverHandler { id: near }
        Round {
            anchors.centerIn: parent
            glyph: arrow.by < 0 ? "chevron-left" : "chevron-right"
            label: arrow.by < 0 ? qsTr("Previous") : qsTr("Next")
            visible: opacity > 0
            opacity: near.hovered ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.calm } }
            onClicked: stage.viewer.step(arrow.by)
        }
    }
    Arrow { by: -1 }
    Arrow { by: 1 }

    Rectangle { // how large it is seen
        id: scaler
        visible: opacity > 0
        opacity: stage.viewer.ready && !stage.app.cropping && stage.awake ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        anchors { right: canvas.right; rightMargin: 12; bottom: canvas.bottom; bottomMargin: stage.full && stage.stripShown ? 96 : 12 }
        width: tools.width + 12
        height: 38
        radius: 19
        color: Theme.float
        border.color: Theme.line
        MouseArea { anchors.fill: parent }
        Row {
            id: tools
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            GlyphButton { visible: stage.viewer.moving; above: true; glyph: stage.viewer.playing ? "pause" : "play-arrow"; label: stage.viewer.playing ? qsTr("Pause") : qsTr("Play"); onClicked: stage.viewer.playing = !stage.viewer.playing }
            GlyphButton { above: true; glyph: "remove"; label: qsTr("Smaller"); enabled: canvas.zoom > canvas.least * 1.001; onClicked: canvas.zoomTo(canvas.zoom / 1.25) }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: 48
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("%1%").arg(canvas.zoom < 0.0995 ? (canvas.zoom * 100).toLocaleString(Qt.locale(), "f", 1) : Math.round(canvas.zoom * 100))
                color: Theme.text
                font { pixelSize: 12; weight: Font.Medium; features: ({ "tnum": 1 }) }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Size: %1").arg(text)
                MouseArea { anchors { fill: parent; margins: -6 } onClicked: stage.app.pick([25, 50, 100, 200, 400].map(n => ({ name: qsTr("%1%").arg(n) })), [25, 50, 100, 200, 400].indexOf(Math.round(canvas.zoom * 100)), mapToItem(null, -60, -190), i => canvas.zoomTo([0.25, 0.5, 1, 2, 4][i])) }
            }
            GlyphButton { above: true; glyph: "add"; label: qsTr("Larger"); enabled: canvas.zoom < canvas.most; onClicked: canvas.zoomTo(canvas.zoom * 1.25) }
            GlyphButton { above: true; glyph: "fit-screen"; label: canvas.fitted ? qsTr("Real size") : qsTr("Fit in the window"); active: !canvas.fitted; onClicked: canvas.fitted ? canvas.zoomTo(1) : canvas.fit() }
        }
    }
    Rectangle { // it was too much for the memory
        visible: stage.viewer.limited > 0 && !canvas.fitted
        anchors { left: canvas.left; leftMargin: 12; bottom: canvas.bottom; bottomMargin: 12 }
        width: small.width + 24
        height: 30
        radius: 15
        color: Theme.float
        Text { id: small; anchors.centerIn: parent; text: qsTr("Too large for the memory: shown with %1% of its pixels").arg(stage.viewer.limited); color: Theme.dim; font.pixelSize: 12 }
    }

    Rectangle { // what was changed and isn't saved
        id: changes
        readonly property bool on: stage.viewer.changed && !stage.app.cropping && !stage.viewer.saving && stage.awake
        visible: opacity > 0
        opacity: on ? 1 : 0
        anchors.horizontalCenter: canvas.horizontalCenter
        y: canvas.y + (stage.full ? 60 : 12) - (on ? 0 : 10)
        Behavior on y { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        width: choices.width + 16
        height: 44
        radius: 22
        color: Theme.float
        border.color: Theme.line
        MouseArea { anchors.fill: parent }
        Row {
            id: choices
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            GlyphButton { anchors.verticalCenter: parent.verticalCenter; width: 32; height: 32; glyph: "undo"; label: qsTr("Undo"); enabled: stage.viewer.canUndo; onClicked: stage.viewer.undo() }
            GlyphButton { anchors.verticalCenter: parent.verticalCenter; width: 32; height: 32; glyph: "redo"; label: qsTr("Redo"); enabled: stage.viewer.canRedo; onClicked: stage.viewer.redo() }
            PillButton { height: 30; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Replace…"); visible: stage.viewer.canReplace; onClicked: stage.app.replace() }
            PillButton { height: 30; anchors.verticalCenter: parent.verticalCenter; primary: true; text: qsTr("Save a copy…"); onClicked: stage.app.saveAs() }
        }
    }

    CropTool { id: crop; app: stage.app; canvas: canvas; anchors.fill: parent }

    Item { // above
        id: bar
        width: parent.width
        height: 50
        y: stage.awake ? 0 : -height
        Behavior on y { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        HoverHandler { id: touch; enabled: stage.full }
        Rectangle { visible: stage.full; anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.62) }
        readonly property color ink: stage.full ? "#f5f5f7" : Theme.text
        readonly property color pale: stage.full ? "#b0f5f5f7" : Theme.dim
        Column {
            x: stage.full ? 16 : stage.app.compact ? 84 : 92
            anchors.verticalCenter: parent.verticalCenter
            width: actions.x - x - 8
            Text { width: parent.width; elide: Text.ElideMiddle; text: stage.viewer.name; textFormat: Text.PlainText; color: bar.ink; font { pixelSize: 14; weight: Font.DemiBold } }
            Text {
                width: parent.width
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: bar.pale
                font { pixelSize: 11; features: ({ "tnum": 1 }) }
                text: [stage.viewer.folder.count > 1 && stage.viewer.index >= 0 ? qsTr("%1 of %2").arg(stage.viewer.index + 1).arg(stage.viewer.folder.count) : "", stage.viewer.ready ? qsTr("%1 × %2").arg(stage.viewer.size.width).arg(stage.viewer.size.height) : ""].filter(t => t).join("  ·  ")
            }
        }
        Row {
            id: actions
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 2
            enabled: !stage.app.cropping
            component Act: GlyphButton { width: 32; height: 32; size: 18; tint: bar.pale }
            Act { glyph: "grid-view"; label: qsTr("The folder"); onClicked: { stage.app.toFull(false); stage.app.toGrid(); } }
            Act { glyph: "rotate-right"; label: qsTr("Turn right"); enabled: stage.viewer.ready; onClicked: stage.viewer.turn(1) }
            Act { glyph: "crop"; label: qsTr("Crop"); enabled: stage.viewer.ready && !stage.viewer.moving; onClicked: stage.app.cropping = true }
            Act { visible: !stage.full; glyph: "info"; label: qsTr("Information"); active: stage.app.infoOpen; onClicked: stage.app.infoOpen = !stage.app.infoOpen }
            Act { visible: !stage.app.compact; glyph: stage.app.slides ? "pause" : "slideshow"; label: stage.app.slides ? qsTr("Stop the slideshow") : qsTr("Slideshow"); active: stage.app.slides; onClicked: stage.app.present(!stage.app.slides) }
            Act { visible: !stage.app.compact; glyph: "delete"; label: qsTr("Move to the trash"); onClicked: stage.app.trash(stage.viewer.path) }
            Act { visible: !stage.app.compact; glyph: stage.full ? "fullscreen-exit" : "fullscreen"; label: stage.full ? qsTr("Leave the full screen") : qsTr("Full screen"); onClicked: stage.app.toFull(!stage.full) }
            Act { glyph: "more-horiz"; label: qsTr("More"); onClicked: stage.app.menu(mapToItem(null, 0, height + 4)) }
        }
    }

    Rectangle { visible: stage.full && strip.visible; anchors { fill: strip; topMargin: -4 } color: Qt.rgba(0, 0, 0, 0.62); opacity: strip.opacity }
    Strip {
        id: strip
        app: stage.app
        x: 8
        width: canvas.width - (stage.full ? 16 : 0)
        height: 84
        y: parent.height - height + (stage.stripShown && stage.awake ? 0 : height)
        visible: opacity > 0
        opacity: stage.stripShown && stage.awake ? 1 : 0
        Behavior on y { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
    }
    InfoPanel {
        id: info
        app: stage.app
        readonly property bool on: stage.app.infoOpen && !stage.full && !stage.app.cropping
        width: stage.app.compact ? Math.min(320, parent.width - 16) : 276
        x: parent.width - (on ? width + 8 : 0)
        y: 50
        height: parent.height - 58
        visible: opacity > 0
        opacity: on ? 1 : 0
        Behavior on x { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
    }
}
