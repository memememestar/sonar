import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import VitalScope 1.0

ApplicationWindow {
    id: win
    width: 1200
    height: 820
    minimumWidth: 900
    minimumHeight: 640
    visible: true
    title: "VitalScope · approach #3: breathing through phase tracking"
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
    readonly property color heartC: "#f687b3"
    readonly property color warn: "#f6ad55"
    readonly property color rec: "#f56565"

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

        // ---- devices ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Mic"; tip: "Microphone. An iPhone nearby (same Apple ID) shows up as \"…iPhone Microphone\" and is pre-selected." }
            ComboBox {
                id: inBox
                Layout.preferredWidth: 250
                model: vitals.inputDevices
                currentIndex: vitals.defaultInput
                enabled: !vitals.running
            }
            Hint { text: "Speaker"; tip: "Where the tones are played. Point it at the person (or at the wall they are behind)." }
            ComboBox {
                id: outBox
                Layout.preferredWidth: 250
                model: vitals.outputDevices
                currentIndex: vitals.defaultOutput
                enabled: !vitals.running
            }
            Button { text: "Refresh"; enabled: !vitals.running; onClicked: vitals.refreshDevices() }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Simulate"
                checked: vitals.simulate
                enabled: !vitals.running
                onToggled: vitals.simulate = checked
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "No audio: feed a synthetic scene (static echo + chest echo, 15 breaths/min, 72 beats/min, 15 ppm clock drift) through the same pipeline."
            }
        }

        // ---- signal ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Tones (Hz)"; tip: "1–4 tones, comma separated. 1–2 kHz gets through walls; 17–20 kHz is inaudible and very sensitive but only works in the same room. Keep tones ≥ 200 Hz apart." }
            TextField {
                Layout.preferredWidth: 150
                text: vitals.tones
                enabled: !vitals.running
                onEditingFinished: vitals.tones = text
            }
            Button { text: "Through wall"; enabled: !vitals.running; flat: true; onClicked: vitals.tones = "1500, 1700"
                ToolTip.visible: hovered; ToolTip.text: "Preset 1500 + 1700 Hz" }
            Button { text: "Same room"; enabled: !vitals.running; flat: true; onClicked: vitals.tones = "18000, 18600"
                ToolTip.visible: hovered; ToolTip.text: "Preset 18 + 18.6 kHz (inaudible to most adults)" }
            Hint { text: "Volume"; tip: "Total speaker amplitude. Start at 0.3; raise it if the tone level is below about −40 dBFS. Avoid clipping." }
            Slider { id: ampS; from: 0.02; to: 1; value: vitals.amp; Layout.preferredWidth: 120; onMoved: vitals.amp = value }
            Label { text: vitals.amp.toFixed(2); color: win.dim; Layout.preferredWidth: 32 }
            Hint { text: "Window"; tip: "Seconds analysed. Longer = finer rate and better SNR, but slower to react. 30 s is a good start." }
            SpinBox { from: 15; to: 90; stepSize: 5; value: vitals.windowS; enabled: !vitals.running; onValueModified: vitals.windowS = value }
            Item { Layout.fillWidth: true }
            Button {
                text: vitals.recording ? "■ Stop rec" : "● Record"
                enabled: vitals.running
                palette.buttonText: vitals.recording ? win.rec : "#d9e3ee"
                onClicked: vitals.recording ? vitals.stopRecording() : vitals.startRecording()
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "Save a stereo WAV (L = mic, R = tones) to " + vitals.saveFolder + ". Analyse it later with: vitals --file <wav>  or  python tools/vitals.py <wav>"
            }
            Button {
                text: vitals.running ? "Stop" : "Start"
                highlighted: !vitals.running
                onClicked: vitals.running ? vitals.stop() : vitals.start(inBox.currentIndex, outBox.currentIndex)
            }
        }

        // ---- main ----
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
                    Caption { text: "Breathing" }
                    Label {
                        text: !vitals.running && !vitals.valid ? "—" : !vitals.valid ? "…" : vitals.breathing ? "DETECTED" : "NOT DETECTED"
                        color: vitals.valid && vitals.breathing ? win.accent : win.dim
                        font.pixelSize: 20; font.bold: true
                    }
                    RowLayout {
                        spacing: 6
                        Label {
                            text: vitals.valid ? vitals.breathRate.toFixed(1) : "--"
                            font.pixelSize: 56; font.bold: true
                            color: vitals.valid && vitals.breathing ? "#ffffff" : "#4a5868"
                        }
                        Label { text: "/min"; color: win.dim; font.pixelSize: 16; Layout.alignment: Qt.AlignBottom; bottomPadding: 12 }
                    }
                    // SNR bar
                    Caption { text: "Confidence (SNR " + (vitals.valid ? vitals.breathSnr.toFixed(1) : "--") + " dB, need " + vitals.detectDb + ")" }
                    Rectangle {
                        Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                        Rectangle {
                            height: parent.height; radius: 4
                            width: parent.width * Math.max(0, Math.min(1, (vitals.valid ? vitals.breathSnr : 0) / 40))
                            color: vitals.breathing ? win.accent : win.warn
                        }
                        Rectangle { x: parent.width * vitals.detectDb / 40; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                    }
                    Item { height: 10 }
                    Caption { text: "Heart (experimental)" }
                    RowLayout {
                        Label {
                            text: vitals.valid ? vitals.heartRate.toFixed(0) : "--"
                            font.pixelSize: 30; font.bold: true
                            color: vitals.valid && vitals.heartFound ? win.heartC : "#4a5868"
                        }
                        Label {
                            text: "/min  " + (vitals.valid ? (vitals.heartFound ? "" : "(not reliable, ") + vitals.heartSnr.toFixed(1) + " dB" + (vitals.heartFound ? "" : ")") : "")
                            color: win.dim; Layout.alignment: Qt.AlignBottom; bottomPadding: 6
                        }
                    }
                    Label {
                        visible: vitals.motion
                        text: "⚠ Large motion: estimate unreliable until the person is still again"
                        color: win.warn; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Item { height: 6 }
                    Caption { text: "Per tone" }
                    Label {
                        text: vitals.details
                        color: win.dim; font.pixelSize: 11; font.family: "Menlo"
                        wrapMode: Text.WrapAnywhere; Layout.fillWidth: true
                    }
                    Item { Layout.fillHeight: true }
                    Panel {
                        visible: vitals.simulate
                        Layout.fillWidth: true
                        implicitHeight: simCol.implicitHeight + 16
                        color: "#0d131b"
                        ColumnLayout {
                            id: simCol
                            anchors.fill: parent; anchors.margins: 8
                            Caption { text: "Simulator" }
                            CheckBox { text: "Person present"; checked: vitals.simPerson; onToggled: vitals.simPerson = checked }
                            RowLayout {
                                Label { text: "Chest echo"; color: win.dim }
                                Slider { from: -80; to: -20; value: vitals.simEchoDb; Layout.fillWidth: true; onMoved: vitals.simEchoDb = value }
                                Label { text: vitals.simEchoDb.toFixed(0) + " dB"; color: win.dim }
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8
                Panel {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 3
                    TraceView { anchors.fill: parent; anchors.margins: 1; source: vitals }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 2
                    spacing: 8
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 2
                        RateSpectrumView { anchors.fill: parent; anchors.margins: 1; source: vitals }
                    }
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
                        IqView { anchors.fill: parent; anchors.margins: 1; source: vitals }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: vitals.status
            color: win.dim
            elide: Text.ElideRight
        }
    }
}
