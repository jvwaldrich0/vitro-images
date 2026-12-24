// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A copy beside the original.
Sheet {
    id: sheet
    required property var app
    property var kinds: []
    property int kind: 0
    readonly property string file: name.text.trim() + "." + (kinds[kind] ?? "")
    readonly property bool taken: open && app.viewer.exists(file)
    readonly property bool good: name.text.trim() !== "" && !name.text.includes("/") && !name.text.trim().startsWith(".") && !taken
    title: qsTr("Save a copy")
    subtitle: qsTr("In the same folder. The original stays as it is.")
    glyph: "save-as"
    first: name.input
    cardWidth: 420
    function show() {
        kinds = app.viewer.kinds();
        kind = 0;
        name.text = app.viewer.freeName(kinds[0]);
        open = true;
    }
    function save() {
        if (!good)
            return;
        open = false;
        app.viewer.save(file);
    }
    onAccepted: save()
    TextBox { id: name; width: parent.width; label: qsTr("Name"); atRight: false; unit: "." + (sheet.kinds[sheet.kind] ?? ""); onAccepted: sheet.save() }
    Row {
        spacing: 6
        Repeater {
            model: sheet.kinds
            Chip { required property string modelData; required property int index; text: ({ jpg: "JPEG", png: "PNG", webp: "WebP" })[modelData]; set: sheet.kind === index; tint: Theme.accent; onClicked: sheet.kind = index }
        }
    }
    Text { width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 12; color: sheet.taken ? Theme.warning : Theme.dim; text: sheet.taken ? qsTr("There is a file with this name already.") : ({ jpg: qsTr("Small, for photos. What is transparent gets white."), png: qsTr("Exact, for drawings and screenshots."), webp: qsTr("Smaller than JPEG, but older programs may not open it.") })[sheet.kinds[sheet.kind]] ?? "" }
    buttons: [
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() },
        PillButton { primary: true; text: qsTr("Save"); enabled: sheet.good; onClicked: sheet.save() }
    ]
}
