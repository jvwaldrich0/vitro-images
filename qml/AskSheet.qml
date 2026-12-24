// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Asks before something that can't be undone.
Sheet {
    id: sheet
    property string text
    property string warning
    property string yes
    property var done: null
    cardWidth: 400
    light: true
    glyph: "warning"
    tint: Theme.warning
    first: no
    function answer() { sheet.open = false; sheet.done(); }
    function show(title, text, warning, yes, done) {
        sheet.title = title;
        sheet.text = text;
        sheet.warning = warning;
        sheet.yes = yes;
        sheet.done = done;
        open = true;
    }
    component Words: Text {
        visible: text !== ""
        width: parent.width
        wrapMode: Text.Wrap
        lineHeight: 1.12
        textFormat: Text.PlainText
        color: Theme.text
        font.pixelSize: 13
    }
    Words { text: sheet.text }
    Words { text: sheet.warning; color: Theme.warning }
    buttons: [
        PillButton { id: no; text: qsTr("Cancel"); onClicked: sheet.dismiss(); KeyNavigation.right: end },
        PillButton { id: end; text: sheet.yes; primary: true; danger: true; onClicked: sheet.answer(); KeyNavigation.left: no }
    ]
}
