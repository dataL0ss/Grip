import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property bool editingShiftLayer: false
    property bool pressToSelect: true
    property string selectedKey: "P1"
    property bool backView: true

    readonly property var friendlyNames: ({
        "P1": "P1 — Outer Left Paddle",
        "P2": "P2 — Inner Left Paddle",
        "P3": "P3 — Inner Right Paddle",
        "P4": "P4 — Outer Right Paddle",
        "S1": "S1 — Left SAX Side Button",
        "S2": "S2 — Right SAX Side Button",
        "G1": "G1 — Mechanical G-Key 1",
        "G2": "G2 — Mechanical G-Key 2",
        "G3": "G3 — Mechanical G-Key 3",
        "G4": "G4 — Mechanical G-Key 4",
        "G5": "G5 — Mechanical G-Key 5",
        "PROFILE": "Profile Button",
        "A": "A Button", "B": "B Button", "X": "X Button", "Y": "Y Button",
        "LB": "Left Bumper (LB)", "RB": "Right Bumper (RB)",
        "LS": "Left Stick Click (L3)", "RS": "Right Stick Click (R3)",
        "VIEW": "View Button", "MENU": "Menu Button", "HOME": "Home / SCUF Button",
        "DUP": "D-Pad Up", "DDOWN": "D-Pad Down", "DLEFT": "D-Pad Left", "DRIGHT": "D-Pad Right"
    })

    readonly property var bindingKinds: [
        { id: "gamepad", label: "Gamepad" },
        { id: "keyboard", label: "Keyboard" },
        { id: "macro", label: "Macro" },
        { id: "shift", label: "Shift Layer" },
        { id: "sniper", label: "Sniper Aim" },
        { id: "profile_cycle", label: "Cycle Profile" },
        { id: "audio_mute", label: "Audio Mute" },
        { id: "mic_mute", label: "Mic Mute" },
        { id: "volume_up", label: "Vol +" },
        { id: "volume_down", label: "Vol -" },
        { id: "none", label: "Disabled" }
    ]

    readonly property var gamepadTargets: [
        "A", "B", "X", "Y", "LB", "RB", "LS", "RS",
        "DUP", "DDOWN", "DLEFT", "DRIGHT", "VIEW", "MENU", "HOME"
    ]

    function currentMap() {
        var p = Backend.profileData
        if (!p) return ({})
        return editingShiftLayer ? (p.shift_bindings || ({})) : (p.bindings || ({}))
    }

    function currentEntry() {
        return currentMap()[selectedKey] || ({ kind: "none", target: "", macro: [] })
    }

    function updateBinding(btnKey, kind, target, macroArr) {
        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
        var field = editingShiftLayer ? "shift_bindings" : "bindings"
        if (!copy[field]) copy[field] = {}
        var obj = { kind: kind, target: target }
        if (kind === "macro") obj.macro = macroArr || []
        copy[field][btnKey] = obj
        Backend.saveProfileMap(copy)
    }

    function addMacroStep(keyStr, pressBool, delayMs) {
        var cur = currentEntry()
        var arr = cur.macro ? JSON.parse(JSON.stringify(cur.macro)) : []
        arr.push({ key: keyStr, press: pressBool, delay_ms: delayMs })
        updateBinding(selectedKey, "macro", "", arr)
    }

    function removeMacroStep(idx) {
        var cur = currentEntry()
        var arr = cur.macro ? JSON.parse(JSON.stringify(cur.macro)) : []
        arr.splice(idx, 1)
        updateBinding(selectedKey, "macro", "", arr)
    }

    // Press any physical SCUF button to auto-select it on the interactive diagram!
    property var prevPressed: []
    Connections {
        target: Backend
        function onLiveFrameChanged() {
            if (!root.pressToSelect || !root.visible) return
            var now = Backend.pressedButtons
            for (var i = 0; i < now.length; i++) {
                var btn = now[i]
                if (root.prevPressed.indexOf(btn) === -1) {
                    root.selectedKey = btn
                    if (btn === "P1" || btn === "P2" || btn === "P3" || btn === "P4") {
                        root.backView = true
                    } else {
                        root.backView = false
                    }
                    break
                }
            }
            root.prevPressed = now.slice()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 14

        // Top Bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                spacing: 2
                Text { text: "Interactive Mappings & Macros"; color: Theme.foreground; font.pixelSize: 22; font.bold: true }
                Text { text: "Click any control on the controller—or press it physically—to inspect and rebind"; color: Theme.muted; font.pixelSize: 12 }
            }
            Item { Layout.fillWidth: true }

            CheckBox {
                text: "Press-to-Select"
                checked: root.pressToSelect
                onToggled: root.pressToSelect = checked
                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
            }

            RowLayout {
                spacing: 6
                Button {
                    text: "Base Layer"
                    onClicked: root.editingShiftLayer = false
                    background: Rectangle { radius: 6; color: !root.editingShiftLayer ? Theme.accent : Theme.surfaceAlt }
                    contentItem: Text { text: parent.text; color: !root.editingShiftLayer ? Theme.background : Theme.foreground; font.pixelSize: 12; font.bold: !root.editingShiftLayer; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter }
                }
                Button {
                    text: "Shift Layer"
                    onClicked: root.editingShiftLayer = true
                    background: Rectangle { radius: 6; color: root.editingShiftLayer ? Theme.accent : Theme.surfaceAlt }
                    contentItem: Text { text: parent.text; color: root.editingShiftLayer ? Theme.background : Theme.foreground; font.pixelSize: 12; font.bold: root.editingShiftLayer; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter }
                }
            }
        }

        // Main Split: Interactive Visual Controller (Left) + Binding Inspector (Right)
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            // Left: Visual Controller + Quick Extra-Button Strip
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 12
                    color: Theme.surface
                    border.color: Theme.border

                    ControllerVisual {
                        anchors.fill: parent
                        anchors.margins: 10
                        interactive: true
                        showBadges: true
                        manageBackView: false
                        backView: root.backView
                        onBackViewRequested: function(b) { root.backView = b }
                        selectedButton: root.selectedKey
                        bindingMap: root.currentMap()
                        onButtonSelected: function(k) { root.selectedKey = k }
                    }
                }

                // Quick-select chips for the 12 SCUF extra buttons
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: chipFlow.implicitHeight + 16
                    radius: 10
                    color: Theme.surface
                    border.color: Theme.border

                    Flow {
                        id: chipFlow
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6
                        Repeater {
                            model: ["P1", "P2", "P3", "P4", "S1", "S2", "G1", "G2", "G3", "G4", "G5", "PROFILE"]
                            delegate: Rectangle {
                                required property string modelData
                                height: 28; width: 56; radius: 6
                                property bool sel: root.selectedKey === modelData
                                color: sel ? Theme.accent : Theme.surfaceAlt
                                border.color: sel ? Theme.accent : Theme.border
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: sel ? Theme.background : Theme.foreground
                                    font.pixelSize: 11; font.bold: true
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.selectedKey = modelData
                                        root.backView = (modelData === "P1" || modelData === "P2" || modelData === "P3" || modelData === "P4")
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Right: Dedicated Inspector Panel
            Rectangle {
                Layout.preferredWidth: 330
                Layout.fillHeight: true
                radius: 12
                color: Theme.surface
                border.color: Theme.border

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 14
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        property var entry: root.currentEntry()

                        Text {
                            text: (root.editingShiftLayer ? "SHIFT LAYER · " : "BASE LAYER · ") + root.selectedKey
                            color: Theme.accent
                            font.pixelSize: 11; font.bold: true
                        }
                        Text {
                            text: root.friendlyNames[root.selectedKey] || root.selectedKey
                            color: Theme.foreground
                            font.pixelSize: 16; font.bold: true
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

                        Text { text: "ACTION TYPE"; color: Theme.muted; font.pixelSize: 10; font.bold: true }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: root.bindingKinds
                                delegate: Rectangle {
                                    required property var modelData
                                    property bool active: (root.currentEntry().kind || "none") === modelData.id
                                    height: 28; width: kLbl.implicitWidth + 16; radius: 6
                                    color: active ? Theme.accent : Theme.surfaceAlt
                                    border.color: active ? Theme.accent : Theme.border
                                    Text {
                                        id: kLbl; anchors.centerIn: parent
                                        text: modelData.label
                                        color: active ? Theme.background : Theme.foreground
                                        font.pixelSize: 11; font.bold: active
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            var k = modelData.id
                                            var cur = root.currentEntry()
                                            if ((cur.kind || "none") === k) return
                                            var defT = (k === "gamepad") ? "A"
                                                     : (k === "keyboard" ? "KEY_SPACE" : "")
                                            root.updateBinding(root.selectedKey, k, defT, k === "macro" ? (cur.macro || []) : [])
                                        }
                                    }
                                }
                            }
                        }

                        // Visual Gamepad Button Picker
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: (root.currentEntry().kind || "") === "gamepad"
                            spacing: 8
                            Text { text: "TARGET XBOX BUTTON"; color: Theme.muted; font.pixelSize: 10; font.bold: true }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: root.gamepadTargets
                                    delegate: Rectangle {
                                        required property string modelData
                                        property bool sel: (root.currentEntry().target || "") === modelData
                                        height: 30; width: 58; radius: 6
                                        color: sel ? Theme.success : Theme.surfaceAlt
                                        border.color: sel ? Theme.success : Theme.border
                                        Text {
                                            anchors.centerIn: parent; text: modelData
                                            color: sel ? Theme.background : Theme.foreground
                                            font.pixelSize: 11; font.bold: true
                                        }
                                        MouseArea {
                                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                            onClicked: root.updateBinding(root.selectedKey, "gamepad", modelData)
                                        }
                                    }
                                }
                            }
                        }

                        // Keyboard Combo Editor
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: (root.currentEntry().kind || "") === "keyboard"
                            spacing: 8
                            Text { text: "KEYBOARD KEY OR COMBO"; color: Theme.muted; font.pixelSize: 10; font.bold: true }
                            TextField {
                                Layout.fillWidth: true
                                text: root.currentEntry().target || ""
                                placeholderText: "e.g. KEY_F12 or KEY_LEFTCTRL+KEY_C"
                                color: Theme.foreground
                                placeholderTextColor: Theme.muted
                                font.pixelSize: 12
                                onEditingFinished: root.updateBinding(root.selectedKey, "keyboard", text.trim())
                                background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: parent.activeFocus ? Theme.accent : Theme.border }
                            }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Repeater {
                                    model: ["KEY_SPACE", "KEY_ESC", "KEY_TAB", "KEY_F12", "KEY_LEFTCTRL+KEY_C", "KEY_LEFTALT+KEY_TAB"]
                                    delegate: Rectangle {
                                        required property string modelData
                                        height: 24; width: pk.implicitWidth + 12; radius: 5; color: Theme.surfaceAlt; border.color: Theme.border
                                        Text { id: pk; anchors.centerIn: parent; text: modelData.replace(/KEY_/g, ""); color: Theme.muted; font.pixelSize: 10 }
                                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.updateBinding(root.selectedKey, "keyboard", modelData) }
                                    }
                                }
                            }
                        }

                        // Interactive Macro Editor
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: (root.currentEntry().kind || "") === "macro"
                            spacing: 8
                            Text { text: "MACRO SEQUENCE"; color: Theme.muted; font.pixelSize: 10; font.bold: true }

                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                TextField {
                                    id: macroKeyInput
                                    Layout.fillWidth: true
                                    placeholderText: "A or KEY_E"
                                    color: Theme.foreground; placeholderTextColor: Theme.muted; font.pixelSize: 11
                                    background: Rectangle { radius: 5; color: Theme.surfaceAlt; border.color: Theme.border }
                                }
                                TextField {
                                    id: macroDelayInput
                                    Layout.preferredWidth: 54
                                    text: "35"
                                    color: Theme.foreground; font.pixelSize: 11
                                    background: Rectangle { radius: 5; color: Theme.surfaceAlt; border.color: Theme.border }
                                }
                                Button {
                                    text: "+ Tap"
                                    onClicked: {
                                        var k = macroKeyInput.text.trim()
                                        if (!k) return
                                        var d = Math.max(10, parseInt(macroDelayInput.text) || 35)
                                        var cur = root.currentEntry()
                                        var arr = cur.macro ? JSON.parse(JSON.stringify(cur.macro)) : []
                                        arr.push({ key: k, press: true, delay_ms: d })
                                        arr.push({ key: k, press: false, delay_ms: d })
                                        root.updateBinding(root.selectedKey, "macro", "", arr)
                                        macroKeyInput.text = ""
                                    }
                                    background: Rectangle { radius: 5; color: Theme.accent }
                                    contentItem: Text { text: parent.text; color: Theme.background; font.pixelSize: 11; font.bold: true; leftPadding: 8; rightPadding: 8; verticalAlignment: Text.AlignVCenter }
                                }
                            }

                            Repeater {
                                model: root.currentEntry().macro || []
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true; height: 28; radius: 5; color: Theme.surfaceAlt
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                                        Text {
                                            text: (modelData.press ? "↓ " : "↑ ") + modelData.key + "  (" + modelData.delay_ms + " ms)"
                                            color: modelData.press ? Theme.success : Theme.muted
                                            font.pixelSize: 11; Layout.fillWidth: true
                                        }
                                        Text {
                                            text: "✕"; color: Theme.danger; font.pixelSize: 11
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.removeMacroStep(index) }
                                        }
                                    }
                                }
                            }
                        }

                        // Sniper Speed Slider (shown when Sniper selected or always handy at bottom)
                        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Sniper Aim Speed"; color: Theme.muted; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: Math.round((Backend.profileData.sniper_scale !== undefined ? Backend.profileData.sniper_scale : 0.40) * 100) + "%"
                                    color: Theme.accent; font.pixelSize: 12; font.bold: true
                                }
                            }
                            Slider {
                                Layout.fillWidth: true
                                from: 0.10; to: 0.90; stepSize: 0.05
                                value: Backend.profileData.sniper_scale !== undefined ? Backend.profileData.sniper_scale : 0.40
                                onMoved: {
                                    var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
                                    copy.sniper_scale = Math.round(value * 100) / 100
                                    Backend.saveProfileMap(copy)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
