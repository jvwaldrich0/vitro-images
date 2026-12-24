// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The other images of the folder, in one line.
Item {
    id: strip
    required property var app
    readonly property Viewer viewer: app.viewer
    ListView {
        id: list
        anchors { fill: parent; topMargin: 10; bottomMargin: 10 }
        // in the middle while they are few
        leftMargin: Math.max(0, (width - count * 70 + 6) / 2)
        rightMargin: leftMargin
        orientation: ListView.Horizontal
        clip: true
        spacing: 6
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 280
        reuseItems: true
        model: strip.viewer.folder
        currentIndex: strip.viewer.index
        highlightRangeMode: contentWidth > width ? ListView.ApplyRange : ListView.NoHighlightRange
        preferredHighlightBegin: width / 2 - 32
        preferredHighlightEnd: width / 2 + 32
        highlightMoveDuration: Theme.slow
        onWidthChanged: Qt.callLater(positionViewAtIndex, currentIndex, ListView.Center)
        WheelHandler { onWheel: event => { list.contentX = Math.max(list.originX - list.leftMargin, Math.min(list.originX + list.contentWidth + list.rightMargin - list.width, list.contentX - (event.angleDelta.y || event.angleDelta.x))); } }
        delegate: Item {
            id: one
            required property int index
            required property string path
            required property string name
            required property real modified
            readonly property bool now: index === strip.viewer.index
            width: 64
            height: 64
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.selected: now
            Accessible.onPressAction: strip.viewer.go(index)
            Rectangle { anchors.fill: parent; radius: 12; color: "transparent"; border { width: 2.5; color: Theme.accent } opacity: one.now ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Theme.calm } } }
            Preview {
                anchors.centerIn: parent
                width: 54
                height: 54
                radius: 8
                viewer: strip.viewer
                path: one.path
                modified: one.modified
                opacity: one.now || over.containsMouse ? 1 : 0.62
                Behavior on opacity { NumberAnimation { duration: Theme.calm } }
            }
            MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: strip.viewer.go(one.index) }
        }
    }
}
