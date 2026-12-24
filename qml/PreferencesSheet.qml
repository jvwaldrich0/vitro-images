// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    glyph: "settings"
    light: true
    title: qsTr("Preferences")
    subtitle: "Vitro Images " + Qt.application.version
    component Choice: Item {
        id: choice
        property string text
        default property alias content: end.data
        width: parent.width
        height: 34
        Text { anchors { left: parent.left; right: end.left; rightMargin: 12; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: choice.text; color: Theme.text; font.pixelSize: 13 }
        Row { id: end; anchors { right: parent.right; verticalCenter: parent.verticalCenter } }
    }
    Choice {
        text: qsTr("Slideshow")
        Chip {
            readonly property var steps: [2, 3, 5, 8, 15, 30]
            function name(s) { return qsTr("Next after %1 s").arg(s); }
            set: true
            tint: Theme.accent
            text: name(sheet.app.interval)
            onClicked: sheet.app.pick(steps.map(s => ({ name: name(s) })), steps.indexOf(sheet.app.interval), mapToItem(null, 0, height + 4), i => sheet.app.interval = steps[i])
        }
    }
    Choice { text: qsTr("Other images below the open one"); Toggle { label: parent.parent.text; on: sheet.app.stripOpen; onToggled: on => sheet.app.stripOpen = on } }
    Choice { text: qsTr("Information beside it"); Toggle { label: parent.parent.text; on: sheet.app.infoOpen; onToggled: on => sheet.app.infoOpen = on } }
    buttons: PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.open = false }
}
