// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Chooses the part of the image that stays.
Item {
    id: tool
    required property var app
    required property var canvas
    readonly property bool on: app.cropping
    readonly property rect area: canvas.area // of the image, in the canvas
    property rect part: Qt.rect(0, 0, 1, 1) // of the image, from 0 to 1
    property int shape: 0
    readonly property var shapes: [{ name: qsTr("Free"), ratio: 0 }, { name: qsTr("Original"), ratio: size.width / size.height }, { name: "1:1", ratio: 1 }, { name: "4:3", ratio: 4 / 3 }, { name: "3:2", ratio: 3 / 2 }, { name: "16:9", ratio: 16 / 9 }]
    property bool tall: false
    readonly property size size: app.viewer.size
    readonly property real ratio: { const r = shapes[shape].ratio; return r && tall ? 1 / r : r; } // 0 is any
    readonly property rect box: Qt.rect(canvas.x + area.x + part.x * area.width, canvas.y + area.y + part.y * area.height, part.width * area.width, part.height * area.height)
    visible: opacity > 0
    enabled: on
    opacity: on ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.calm } }
    onOnChanged: if (on) { canvas.fit(); shape = 0; tall = size.height > size.width; part = Qt.rect(0, 0, 1, 1); forceActiveFocus(); }
    onRatioChanged: if (on && ratio) adjust()
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Crop")

    function clamp(x, a, b) { return Math.max(a, Math.min(b, x)); }
    // the largest of this shape in the middle of what is chosen
    function adjust() {
        const r = ratio * size.height / size.width, mx = part.x + part.width / 2, my = part.y + part.height / 2;
        let h = Math.max(part.height, part.width / r), w = h * r;
        const k = Math.min(1, 1 / w, 1 / h);
        w *= k;
        h *= k;
        part = Qt.rect(clamp(mx - w / 2, 0, 1 - w), clamp(my - h / 2, 0, 1 - h), w, h);
    }
    // an edge or a corner goes to this point: x and y are -1, 0 or 1
    function drag(from, x, y, dx, dy) {
        if (!x && !y) {
            part = Qt.rect(clamp(from.x + dx, 0, 1 - from.width), clamp(from.y + dy, 0, 1 - from.height), from.width, from.height);
            return;
        }
        const least = Math.min(1, 16 / Math.max(1, area.width)), low = Math.min(1, 16 / Math.max(1, area.height));
        let l = from.x, t = from.y, r = l + from.width, b = t + from.height;
        if (x < 0) l = clamp(l + dx, 0, r - least);
        if (x > 0) r = clamp(r + dx, l + least, 1);
        if (y < 0) t = clamp(t + dy, 0, b - low);
        if (y > 0) b = clamp(b + dy, t + low, 1);
        if (ratio) {
            const k = ratio * size.height / size.width; // width for each height, in parts
            let w = r - l, h = b - t;
            if (!y || (x && w / h > k)) h = w / k; else w = h * k;
            // what doesn't move holds it, and an edge grows to both sides
            const mx = from.x + from.width / 2, my = from.y + from.height / 2;
            const wide = x < 0 ? r : x > 0 ? 1 - l : 2 * Math.min(mx, 1 - mx), high = y < 0 ? b : y > 0 ? 1 - t : 2 * Math.min(my, 1 - my);
            const s = Math.min(1, wide / w, high / h);
            w *= s;
            h *= s;
            l = x < 0 ? r - w : x > 0 ? l : mx - w / 2;
            t = y < 0 ? b - h : y > 0 ? t : my - h / 2;
            r = l + w;
            b = t + h;
        }
        part = Qt.rect(l, t, r - l, b - t);
    }
    function apply() {
        const all = part.width > 0.9999 && part.height > 0.9999;
        const seen = part;
        app.cropping = false;
        if (!all)
            app.viewer.cut(seen);
    }
    Keys.onReturnPressed: apply()
    Keys.onEnterPressed: apply()
    Keys.onPressed: event => {
        const by = { [Qt.Key_Left]: [-1, 0], [Qt.Key_Right]: [1, 0], [Qt.Key_Up]: [0, -1], [Qt.Key_Down]: [0, 1] }[event.key];
        if (!by)
            return;
        const s = event.modifiers & Qt.ControlModifier ? 10 : 1, x = by[0] * s / size.width, y = by[1] * s / size.height;
        event.modifiers & Qt.ShiftModifier ? drag(part, by[0] ? 1 : 0, by[1] ? 1 : 0, x, y) : drag(part, 0, 0, x, y);
        event.accepted = true;
    }

    component Shade: Rectangle { color: Theme.dark ? "#a6101013" : "#b0f0f0f4" }
    Item {
        x: tool.canvas.x + tool.area.x
        y: tool.canvas.y + tool.area.y
        width: tool.area.width
        height: tool.area.height
        readonly property real t: tool.part.y * height
        readonly property real b: (tool.part.y + tool.part.height) * height
        Shade { width: parent.width; height: parent.t }
        Shade { y: parent.b; width: parent.width; height: parent.height - y }
        Shade { y: parent.t; width: tool.part.x * parent.width; height: parent.b - parent.t }
        Shade { x: (tool.part.x + tool.part.width) * parent.width; y: parent.t; width: parent.width - x; height: parent.b - parent.t }
    }
    MouseArea { anchors { fill: parent; topMargin: 50 } } // the image doesn't move below
    Item {
        id: frame
        x: tool.box.x
        y: tool.box.y
        width: tool.box.width
        height: tool.box.height
        Rectangle { anchors { fill: parent; margins: -1 } color: "transparent"; border { width: 1; color: "#ffffff" } }
        Repeater { // thirds
            model: 4
            Rectangle {
                required property int index
                readonly property bool flat: index > 1
                visible: held.any
                color: "#80ffffff"
                x: flat ? 0 : parent.width * (index + 1) / 3
                y: flat ? parent.height * (index - 1) / 3 : 0
                width: flat ? parent.width : 1
                height: flat ? 1 : parent.height
            }
        }
        QtObject { id: held; property bool any: false }
        component Hold: MouseArea {
            id: hold
            required property int sx
            required property int sy
            property point from
            property rect was
            preventStealing: true
            onPressed: mouse => { from = mapToItem(tool, mouse.x, mouse.y); was = tool.part; held.any = true; tool.forceActiveFocus(); }
            onReleased: held.any = false
            onCanceled: held.any = false
            onPositionChanged: mouse => {
                const now = mapToItem(tool, mouse.x, mouse.y);
                if (pressed)
                    tool.drag(was, sx, sy, (now.x - from.x) / tool.area.width, (now.y - from.y) / tool.area.height);
            }
        }
        Hold { sx: 0; sy: 0; anchors.fill: parent; cursorShape: Qt.SizeAllCursor; onDoubleClicked: tool.apply() }
        Repeater {
            model: [[0, -1], [0, 1], [-1, 0], [1, 0], [-1, -1], [1, -1], [-1, 1], [1, 1]]
            Hold {
                id: grip
                required property var modelData
                sx: modelData[0]
                sy: modelData[1]
                x: sx < 0 ? -14 : sx > 0 ? frame.width - 14 : 14
                y: sy < 0 ? -14 : sy > 0 ? frame.height - 14 : 14
                width: sx ? 28 : frame.width - 28
                height: sy ? 28 : frame.height - 28
                cursorShape: sx && sy ? (sx === sy ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor) : sx ? Qt.SizeHorCursor : Qt.SizeVerCursor
                Rectangle { // corners
                    visible: grip.sx && grip.sy
                    x: grip.sx < 0 ? 11 : -3
                    y: grip.sy < 0 ? 11 : 13
                    width: 20
                    height: 4
                    radius: 2
                    color: "#ffffff"
                }
                Rectangle {
                    visible: grip.sx && grip.sy
                    x: grip.sx < 0 ? 11 : 13
                    y: grip.sy < 0 ? 11 : -3
                    width: 4
                    height: 20
                    radius: 2
                    color: "#ffffff"
                }
                Rectangle { // edges
                    visible: !(grip.sx && grip.sy)
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: -grip.sx
                    anchors.verticalCenterOffset: -grip.sy
                    width: grip.sx ? 4 : 22
                    height: grip.sx ? 22 : 4
                    radius: 2
                    color: "#ffffff"
                }
            }
        }
    }
    Rectangle { // how many pixels stay
        x: tool.clamp(tool.box.x + (tool.box.width - width) / 2, 8, tool.width - width - 8)
        y: tool.box.y + 10
        visible: tool.box.height > 60
        width: pixels.width + 20
        height: 24
        radius: 12
        color: "#b0000000"
        Text { id: pixels; anchors.centerIn: parent; color: "#ffffff"; font { pixelSize: 11; features: ({ "tnum": 1 }) } text: qsTr("%1 × %2").arg(Math.round(tool.part.width * tool.size.width)).arg(Math.round(tool.part.height * tool.size.height)) }
    }
    Item {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 14; rightMargin: 14 }
        height: 62
        Row {
            id: few
            visible: !tool.app.compact
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Repeater {
                model: tool.shapes
                Chip { required property var modelData; required property int index; text: modelData.name; set: tool.shape === index; tint: Theme.accent; onClicked: tool.shape = index }
            }
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: few.visible ? few.width + 6 : 0
            spacing: 6
            Chip { visible: !few.visible; text: tool.shapes[tool.shape].name; set: true; tint: Theme.accent; onClicked: tool.app.pick(tool.shapes.map(s => ({ name: s.name })), tool.shape, mapToItem(null, 0, -220), i => tool.shape = i) }
            GlyphButton { visible: tool.ratio > 0 && tool.ratio !== 1; above: true; glyph: "rotate-right"; label: tool.tall ? qsTr("Landscape") : qsTr("Portrait"); onClicked: tool.tall = !tool.tall }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            PillButton { text: qsTr("Cancel"); onClicked: tool.app.cropping = false }
            PillButton { primary: true; glyph: "crop"; text: qsTr("Crop"); onClicked: tool.apply() }
        }
    }
}
