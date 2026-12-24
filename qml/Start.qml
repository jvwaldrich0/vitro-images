// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick

// When nothing is open.
Item {
    id: start
    required property var app
    signal asked(bool folder)
    Column {
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 40)
        spacing: 8
        Image { anchors.horizontalCenter: parent.horizontalCenter; source: "qrc:/icon.svg"; sourceSize: Qt.size(96 * Screen.devicePixelRatio, 96 * Screen.devicePixelRatio); width: 96; height: 96 }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Drop an image or a folder here"); wrapMode: Text.Wrap; color: Theme.text; font { pixelSize: 19; weight: Font.DemiBold } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("or choose where to begin"); wrapMode: Text.Wrap; color: Theme.dim; font.pixelSize: 13 }
        Item { width: 1; height: 8 }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: a.width + b.width + c.width + 16 <= start.width - 40 ? 3 : 1
            horizontalItemAlignment: Grid.AlignHCenter
            spacing: 8
            PillButton { id: a; primary: true; glyph: "image"; text: qsTr("Open an image…"); onClicked: start.asked(false) }
            PillButton { id: b; glyph: "folder-open"; text: qsTr("Open a folder…"); onClicked: start.asked(true) }
            PillButton { id: c; glyph: "photo-library"; text: qsTr("Pictures"); onClicked: start.app.viewer.open(StandardPaths.writableLocation(StandardPaths.PicturesLocation)) }
        }
    }
}
