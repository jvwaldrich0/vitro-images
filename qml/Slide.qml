// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A bar to drag. The value only follows what is told while nobody drags it.
Item {
    id: slide
    property real value: 0 // 0 to 1
    property color tint: Theme.accent
    property color track: Theme.line
    property string label
    property bool live: false // tells while it is dragged
    readonly property bool dragging: area.pressed
    readonly property real shown: dragging ? drag : held.running ? drag : Math.max(0, Math.min(1, value))
    property real drag: 0
    signal moved(real value)
    implicitWidth: 120
    implicitHeight: 20
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: label
    Keys.onLeftPressed: step(-0.05)
    Keys.onRightPressed: step(0.05)

    function step(by) {
        drag = Math.max(0, Math.min(1, shown + by));
        held.restart();
        moved(drag);
    }
    Timer { id: held; interval: 700 } // until the device answers with the new value

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: area.containsMouse || slide.dragging || slide.activeFocus ? 7 : 5
        radius: height / 2
        color: slide.track
        Behavior on height { NumberAnimation { duration: Theme.quick } }
        Rectangle {
            width: Math.max(parent.height, parent.width * slide.shown)
            height: parent.height
            radius: height / 2
            color: slide.tint
        }
    }
    Rectangle {
        visible: slide.enabled && (area.containsMouse || slide.dragging || slide.activeFocus)
        x: slide.shown * (parent.width - width)
        anchors.verticalCenter: parent.verticalCenter
        width: 14
        height: 14
        radius: 7
        color: "#ffffff"
        border.color: Qt.rgba(0, 0, 0, 0.2)
    }
    MouseArea {
        id: area
        anchors { fill: parent; topMargin: -4; bottomMargin: -4 }
        hoverEnabled: true
        preventStealing: true
        function follow(x) {
            slide.drag = Math.max(0, Math.min(1, x / width));
            if (slide.live)
                tell.start();
        }
        onPressed: mouse => follow(mouse.x)
        onPositionChanged: mouse => { if (pressed) follow(mouse.x); }
        onReleased: { tell.stop(); held.restart(); slide.moved(slide.drag); }
    }
    Timer { id: tell; interval: 90; onTriggered: slide.moved(slide.drag) }
}
