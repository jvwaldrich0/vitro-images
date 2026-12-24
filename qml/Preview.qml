// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The small picture of a file, or a drawing while there is none.
Item {
    id: preview
    property alias viewer: small.viewer
    property alias path: small.path
    property alias modified: small.modified
    property alias radius: small.radius
    property alias whole: small.whole
    readonly property alias area: small.area
    Rectangle { anchors.fill: parent; radius: small.radius; color: Theme.action; visible: !small.there }
    Small { id: small; anchors.fill: parent; opacity: there ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Theme.calm } } }
    Glyph { anchors.centerIn: parent; visible: small.broken; name: "broken-image"; size: Math.min(28, parent.width / 2); color: Theme.faint }
}
