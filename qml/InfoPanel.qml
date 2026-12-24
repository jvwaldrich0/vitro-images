// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What is known of the image: its file, its pixels and its camera.
Rectangle {
    id: panel
    required property var app
    readonly property Viewer viewer: app.viewer
    readonly property var it: viewer.info
    radius: 14
    color: app.compact ? Theme.popup : Theme.row
    border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.06)
    MouseArea { anchors.fill: parent }

    function bytes(n) {
        if (!(n >= 0))
            return "";
        const units = ["B", "KiB", "MiB", "GiB"];
        let i = 0;
        for (; n >= 1024 && i < 3; ++i)
            n /= 1024;
        return Number(n).toLocaleString(Qt.locale(), "f", i && n < 100 ? 1 : 0) + " " + units[i];
    }
    function when(date) {
        return date ? date.toLocaleDateString(Qt.locale(), Locale.LongFormat) + ", " + date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : "";
    }
    function place(north, east) {
        const angle = (value, plus, minus) => Math.abs(value).toLocaleString(Qt.locale(), "f", 4) + "° " + (value < 0 ? minus : plus);
        return north === undefined ? "" : angle(north, qsTr("N", "north"), qsTr("S", "south")) + "  " + angle(east, qsTr("E", "east"), qsTr("W", "west"));
    }

    component Group: Row {
        property string glyph
        property string title
        spacing: 8
        height: 26
        Glyph { anchors.verticalCenter: parent.verticalCenter; name: parent.glyph; size: 17; color: Theme.accent }
        Text { anchors.verticalCenter: parent.verticalCenter; text: parent.title; color: Theme.text; font { pixelSize: 13; weight: Font.DemiBold } }
    }
    component Fact: Column {
        property string name
        property string value
        visible: value !== ""
        width: parent.width
        spacing: 1
        Text { text: parent.name; color: Theme.dim; font.pixelSize: 11 }
        TextEdit { width: parent.width; wrapMode: TextEdit.Wrap; readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText; text: parent.value; color: Theme.text; selectionColor: Qt.alpha(Theme.accent, 0.5); font { pixelSize: 13; features: ({ "tnum": 1 }) } }
    }
    component Shot: Rectangle { // one number of the camera
        id: shot
        property string name
        property string value
        visible: value !== ""
        width: (parent.width - 8) / 2
        height: 48
        radius: 10
        color: Theme.action
        Text { x: 10; y: 7; text: shot.name; color: Theme.dim; font.pixelSize: 11 }
        Text { x: 10; y: 23; width: parent.width - 16; elide: Text.ElideRight; text: shot.value; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 14; weight: Font.Medium; features: ({ "tnum": 1 }) } }
    }

    Item {
        id: head
        x: 14
        y: 6
        width: parent.width - 20
        height: 40
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Information"); color: Theme.text; font { pixelSize: 15; weight: Font.DemiBold } }
        GlyphButton { anchors { right: parent.right; verticalCenter: parent.verticalCenter } glyph: "close"; label: qsTr("Close"); onClicked: panel.app.infoOpen = false }
    }
    Flickable {
        id: flick
        anchors { fill: parent; topMargin: 48; bottomMargin: 10; leftMargin: 14; rightMargin: 3 }
        acceptedButtons: Qt.NoButton
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: all.height
        Column {
            id: all
            width: parent.width - 11
            spacing: 9
            Group { glyph: "image"; title: qsTr("Image") }
            Fact { name: qsTr("Name"); value: panel.viewer.name }
            Fact { name: qsTr("Size"); value: panel.viewer.ready ? qsTr("%1 × %2").arg(panel.viewer.size.width).arg(panel.viewer.size.height) + (panel.viewer.size.width * panel.viewer.size.height >= 1e6 ? "  ·  " + qsTr("%1 megapixels").arg((panel.viewer.size.width * panel.viewer.size.height / 1e6).toLocaleString(Qt.locale(), "f", 1)) : "") : "" }
            Fact { name: qsTr("File"); value: panel.it.bytes === undefined ? "" : (panel.it.format ?? "").toUpperCase() + "  ·  " + panel.bytes(panel.it.bytes) }
            Fact { name: qsTr("Colors"); value: panel.it.profile ?? "" }
            Fact { name: qsTr("Changed"); value: panel.when(panel.it.modified) }
            Item { width: 1; height: 2 }
            Group { visible: shots.visible || camera.visible; glyph: "photo-camera"; title: qsTr("Camera") }
            Fact { id: camera; name: qsTr("Model"); value: panel.it.camera ?? "" }
            Fact { name: qsTr("Lens"); value: panel.it.lens ?? "" }
            Fact { name: qsTr("Taken"); value: panel.when(panel.it.taken) }
            Flow {
                id: shots
                visible: !!(panel.it.exposure || panel.it.aperture || panel.it.iso || panel.it.focal)
                width: parent.width
                spacing: 8
                Shot { name: qsTr("Exposure"); value: panel.it.exposure ?? "" }
                Shot { name: qsTr("Aperture"); value: panel.it.aperture ?? "" }
                Shot { name: "ISO"; value: panel.it.iso ?? "" }
                Shot { name: qsTr("Focal length"); value: panel.it.focal ?? "" }
            }
            Fact { name: qsTr("Place"); value: panel.place(panel.it.north, panel.it.east) }
            Fact { name: qsTr("Description"); value: panel.it.imagedescription ?? "" }
            Fact { name: qsTr("Author"); value: panel.it.artist ?? "" }
            Fact { name: qsTr("Rights"); value: panel.it.copyright ?? "" }
            Fact { name: qsTr("Program"); value: panel.it.software ?? "" }
        }
    }
    Thumb { list: flick }
}
