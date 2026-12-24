// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// All images of the folder.
Item {
    id: grid
    required property var app
    readonly property Viewer viewer: app.viewer
    readonly property var folder: viewer.folder
    readonly property int wide: app.pictureSize
    function enter() {
        view.currentIndex = Math.max(0, folder.find(app.last));
        view.positionViewAtIndex(view.currentIndex, GridView.Contain);
        view.forceActiveFocus();
    }
    Component.onCompleted: enter()
    Connections { target: grid.folder; function onPathChanged() { view.currentIndex = 0; } }

    Column {
        x: grid.app.filled && grid.app.full ? 16 : 92
        y: 0
        height: 50
        width: corner.x - x - 10
        Item {
            width: parent.width
            height: 50
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                Text { width: parent.width; elide: Text.ElideMiddle; text: grid.folder.name; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold } }
                Text { width: parent.width; elide: Text.ElideRight; text: grid.folder.count === 1 ? qsTr("1 image") : qsTr("%1 images").arg(grid.folder.count); color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
            }
        }
    }
    Row {
        id: corner
        anchors { right: parent.right; rightMargin: 10 }
        y: 9
        spacing: 2
        Item { visible: !grid.app.compact; width: 116; height: 32; Slide { anchors { fill: parent; margins: 6 } live: true; label: qsTr("Size of the pictures"); value: (grid.wide - 110) / 190; onMoved: value => grid.app.pictureSize = 110 + value * 190 } }
        GlyphButton { width: 32; height: 32; size: 18; glyph: "swap-vert"; label: qsTr("Order"); onClicked: grid.app.sortMenu(mapToItem(null, -80, height + 4)) }
        GlyphButton { width: 32; height: 32; size: 18; glyph: "slideshow"; label: qsTr("Slideshow"); enabled: grid.folder.count > 0; onClicked: grid.app.present(true) }
        GlyphButton { width: 32; height: 32; size: 18; glyph: "folder-open"; label: qsTr("Open a folder"); onClicked: grid.app.browse(true) }
        GlyphButton { width: 32; height: 32; size: 18; glyph: "settings"; label: qsTr("Preferences"); onClicked: grid.app.prefer() }
    }
    GridView {
        id: view
        readonly property int across: Math.max(2, Math.floor(width / grid.wide))
        anchors { fill: parent; topMargin: 50; leftMargin: 12; rightMargin: 12; bottomMargin: 8 }
        cellWidth: Math.floor(width / across)
        cellHeight: Math.round(cellWidth * 0.82) + 20
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        focus: true
        reuseItems: true
        cacheBuffer: 300
        keyNavigationEnabled: true
        highlightMoveDuration: Theme.quick
        model: grid.folder
        Keys.onReturnPressed: grid.viewer.go(currentIndex)
        Keys.onEnterPressed: grid.viewer.go(currentIndex)
        Keys.onSpacePressed: grid.viewer.go(currentIndex)
        Keys.onDeletePressed: if (currentItem) grid.app.trash(currentItem.path)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                currentIndex = event.key === Qt.Key_Home ? 0 : count - 1;
                event.accepted = true;
            }
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse
            onWheel: event => {
                const least = view.originY, most = Math.max(least, view.originY + view.contentHeight - view.height);
                roll.to = Math.max(least, Math.min(most, (roll.running ? roll.to : view.contentY) - event.angleDelta.y * 1.4));
                roll.restart();
            }
        }
        NumberAnimation { id: roll; target: view; property: "contentY"; duration: Theme.calm; easing.type: Easing.OutCubic }
        delegate: Item {
            id: one
            required property int index
            required property string path
            required property string name
            required property real modified
            readonly property bool now: GridView.isCurrentItem && GridView.view.activeFocus
            width: view.cellWidth
            height: view.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.onPressAction: grid.viewer.go(index)
            Rectangle { anchors { fill: parent; margins: 3 } radius: 14; color: one.now ? Qt.alpha(Theme.accent, 0.24) : over.containsMouse ? Theme.hover : "transparent"; Behavior on color { ColorAnimation { duration: Theme.quick } } }
            Preview {
                x: 10
                y: 10
                width: parent.width - 20
                height: parent.height - 42
                whole: true
                radius: 8
                viewer: grid.viewer
                path: one.path
                modified: one.modified
            }
            Text { x: 10; y: parent.height - 25; width: parent.width - 20; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: one.name; textFormat: Text.PlainText; color: one.now || over.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 11 }
            MouseArea {
                id: over
                anchors.fill: parent
                hoverEnabled: true
                property point start
                onPressed: mouse => { start = Qt.point(mouse.x, mouse.y); view.currentIndex = one.index; view.forceActiveFocus(); }
                onPositionChanged: mouse => { if (pressed && Math.hypot(mouse.x - start.x, mouse.y - start.y) > 12) ghost.Drag.active = true; }
                onClicked: grid.viewer.go(one.index)
            }
            Item { id: ghost; Drag.dragType: Drag.Automatic; Drag.supportedActions: Qt.CopyAction; Drag.mimeData: ({ "text/uri-list": "file://" + one.path.split("/").map(encodeURIComponent).join("/") }); Drag.onDragFinished: Drag.active = false }
        }
    }
    Thumb { list: view }
    Column {
        visible: grid.folder.listed && grid.folder.count === 0
        anchors.centerIn: parent
        spacing: 12
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; name: "photo-library"; size: 52; color: Theme.faint }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("No images in this folder"); color: Theme.dim; font.pixelSize: 14 }
        PillButton { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Open another folder…"); glyph: "folder-open"; onClicked: grid.app.browse(true) }
    }
}
