import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ResonanceScope 1.0

ApplicationWindow {
    id: win
    width: 1200
    height: 820
    minimumWidth: 900
    minimumHeight: 640
    visible: true
    title: "ResonanceScope · approach #1: room presence through low-frequency resonance"
    color: "#0b0f14"

    palette {
        window: "#0b0f14"; windowText: "#d9e3ee"; base: "#0d131b"; alternateBase: "#121821"
        text: "#d9e3ee"; button: "#1c2633"; buttonText: "#d9e3ee"; brightText: "#ffffff"
        highlight: "#4fd1c5"; highlightedText: "#04201d"; placeholderText: "#7d8fa3"
        light: "#2a3646"; midlight: "#223040"; mid: "#1a2430"; dark: "#0a0e13"; shadow: "#000000"
        toolTipBase: "#121821"; toolTipText: "#d9e3ee"
    }

    readonly property color panel: "#121821"
    readonly property color line: "#223040"
    readonly property color dim: "#7d8fa3"
    readonly property color accent: "#4fd1c5"
    readonly property color pink: "#f687b3"
    readonly property color warn: "#f6ad55"

    component Panel: Rectangle { color: win.panel; border.color: win.line; radius: 8 }
    component Caption: Label {
        color: win.dim; font.pixelSize: 11
        font.capitalization: Font.AllUppercase; font.letterSpacing: 0.8
    }
    component Hint: Label {
        property string tip: ""
        color: win.dim
        HoverHandler { id: hh }
        ToolTip.visible: tip !== "" && hh.hovered
        ToolTip.delay: 400
        ToolTip.text: tip
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Mic"; tip: "Microphone. It can be outside the room (e.g. against the door or wall)." }
            ComboBox { id: inBox; Layout.preferredWidth: 250; model: res.inputDevices; currentIndex: res.defaultInput; enabled: !res.running }
            Hint { text: "Speaker"; tip: "Plays a low hum (40–100 Hz). Needs real bass: a laptop speaker is weak here; a Bluetooth/PC speaker or subwoofer is much better." }
            ComboBox { id: outBox; Layout.preferredWidth: 250; model: res.outputDevices; currentIndex: res.defaultOutput; enabled: !res.running }
            Button { text: "Refresh"; enabled: !res.running; onClicked: res.refreshDevices() }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Simulate"
                checked: res.simulate
                enabled: !res.running
                onToggled: res.simulate = checked
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "No audio: a pretend room with resonant modes. You decide when a pretend person is inside."
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Volume"; tip: "Probe level (applied on Start). Raise it if the signal-to-noise is below about 20 dB." }
            Slider { from: 0.05; to: 1; value: res.amp; enabled: !res.running; Layout.preferredWidth: 140; onMoved: res.amp = value }
            Label { text: res.amp.toFixed(2); color: win.dim; Layout.preferredWidth: 32 }
            Hint { text: "Empty-room readings"; tip: "How many readings of the EMPTY room to learn from before monitoring (one every ~2.7 s). More = fewer false alarms." }
            SpinBox { from: 4; to: 40; value: res.readings; enabled: !res.running; onValueModified: res.readings = value }
            Item { Layout.fillWidth: true }
            Button { text: "Re-learn empty room"; enabled: res.running && res.phase === 3; onClicked: res.recalibrate()
                ToolTip.visible: hovered; ToolTip.text: "Throw away the baseline and learn the empty room again (e.g. after a door was opened or furniture moved)." }
            Button {
                text: res.running ? "Stop" : "Start"
                highlighted: !res.running
                onClicked: res.running ? res.stop() : res.start(inBox.currentIndex, outBox.currentIndex)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            Panel {
                Layout.preferredWidth: 300
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6
                    Caption { text: "Room" }
                    Label {
                        text: !res.running ? "—"
                              : res.phase === 1 ? "WARMING UP"
                              : res.phase === 2 ? "LEARNING"
                              : res.present ? "SOMEONE INSIDE" : "EMPTY"
                        color: res.phase === 3 ? (res.present ? win.pink : win.accent) : win.warn
                        font.pixelSize: 30; font.bold: true
                    }
                    Label {
                        visible: res.running && res.phase === 2
                        text: "empty-room reading " + res.calibCount + " of " + res.readings + "\nkeep the room empty"
                        color: win.dim
                    }
                    ProgressBar {
                        visible: res.running && res.phase === 2
                        Layout.fillWidth: true
                        from: 0; to: res.readings; value: res.calibCount
                    }
                    Item { height: 8 }
                    Caption { text: "Presence score (z)" }
                    RowLayout {
                        Label {
                            text: res.phase === 3 && res.z > 0 ? res.z.toFixed(1) : "--"
                            font.pixelSize: 48; font.bold: true
                            color: res.phase === 3 ? (res.present ? win.pink : "#ffffff") : "#4a5868"
                        }
                        Label { text: res.phase === 3 ? "threshold " + res.threshold.toFixed(1) : ""; color: win.dim; Layout.alignment: Qt.AlignBottom; bottomPadding: 10 }
                    }
                    Rectangle {
                        Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                        property double scale: Math.max(res.threshold * 2.5, 5)
                        Rectangle {
                            height: parent.height; radius: 4
                            width: parent.width * Math.max(0, Math.min(1, (res.phase === 3 ? res.z : 0) / parent.scale))
                            color: res.present ? win.pink : win.accent
                        }
                        Rectangle { visible: res.phase === 3; x: parent.width * res.threshold / parent.scale; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                    }
                    Label {
                        text: "About 1 = same as the empty room. Above the threshold = something changed the room."
                        color: win.dim; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true
                    }
                    Item { height: 6 }
                    Caption { text: "Details" }
                    Label {
                        text: res.running ? ("signal-to-noise " + res.snr.toFixed(1) + " dB"
                                            + (res.phase === 3 ? "\nchange " + res.changeDb.toFixed(2) + " dB rms\nbiggest change at " + res.worstHz.toFixed(0) + " Hz" : "")
                                            + "\nnext reading in " + res.nextReadingIn.toFixed(1) + " s"
                                            + "\nrunning " + res.seconds.toFixed(0) + " s") : ""
                        color: win.dim; font.pixelSize: 11; font.family: "Menlo"
                    }
                    Item { Layout.fillHeight: true }
                    Panel {
                        visible: res.simulate
                        Layout.fillWidth: true
                        implicitHeight: simCol.implicitHeight + 16
                        color: "#0d131b"
                        ColumnLayout {
                            id: simCol
                            anchors.fill: parent; anchors.margins: 8
                            Caption { text: "Simulator" }
                            CheckBox { text: "Person in the room"; checked: res.simPerson; onToggled: res.simPerson = checked
                                ToolTip.visible: hovered; ToolTip.text: "Wait until it says MONITORING, then tick this." }
                            RowLayout {
                                Label { text: "Effect size"; color: win.dim }
                                Slider { from: 0.05; to: 1; value: res.simShiftPct; Layout.fillWidth: true; onMoved: res.simShiftPct = value
                                    ToolTip.visible: hovered; ToolTip.text: "How much the person shifts the room's resonances (%). Real people: unknown, that's what the real test measures. 0.2% is the default demo." }
                                Label { text: res.simShiftPct.toFixed(2) + "%"; color: win.dim }
                            }
                            CheckBox { text: "Fast (4× speed)"; checked: res.simFast; onToggled: res.simFast = checked }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8
                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredHeight: 3
                    ScoreHistoryView { anchors.fill: parent; anchors.margins: 1; source: res }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredHeight: 3
                    spacing: 8
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        ResponseView { anchors.fill: parent; anchors.margins: 1; source: res }
                    }
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        ChangeView { anchors.fill: parent; anchors.margins: 1; source: res }
                    }
                }
            }
        }

        Label { Layout.fillWidth: true; text: res.status; color: win.dim; elide: Text.ElideRight }
    }
}
