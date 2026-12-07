import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HeartScope 1.0

ApplicationWindow {
    id: win
    width: 1200
    height: 820
    minimumWidth: 900
    minimumHeight: 640
    visible: true
    title: "HeartScope · contactless heart rate (prototype, not a medical device)"
    color: "#0b0f14"

    palette {
        window: "#0b0f14"; windowText: "#d9e3ee"; base: "#0d131b"; alternateBase: "#121821"
        text: "#d9e3ee"; button: "#1c2633"; buttonText: "#d9e3ee"; brightText: "#ffffff"
        highlight: "#f687b3"; highlightedText: "#2a0a18"; placeholderText: "#7d8fa3"
        light: "#2a3646"; midlight: "#223040"; mid: "#1a2430"; dark: "#0a0e13"; shadow: "#000000"
        toolTipBase: "#121821"; toolTipText: "#d9e3ee"
    }

    readonly property color panel: "#121821"
    readonly property color line: "#223040"
    readonly property color dim: "#7d8fa3"
    readonly property color heartC: "#f687b3"
    readonly property color warn: "#f6ad55"
    readonly property color rec: "#f56565"
    readonly property var qText: ["NO READING", "WEAK", "GOOD"]
    readonly property var qColor: ["#4a5868", "#f6ad55", "#f687b3"]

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
            Hint { text: "Mic"; tip: "Microphone. Start with the Mac's own mic (one clock with the speaker). An iPhone over Continuity may filter out high tones: untested." }
            ComboBox {
                id: inBox
                Layout.preferredWidth: 250
                model: heart.inputDevices
                currentIndex: heart.defaultInput
                enabled: !heart.running
            }
            Hint { text: "Speaker"; tip: "Where the tone is played. Face it towards the patient's chest, 20–40 cm away." }
            ComboBox {
                id: outBox
                Layout.preferredWidth: 250
                model: heart.outputDevices
                currentIndex: heart.defaultOutput
                enabled: !heart.running
            }
            Button { text: "Refresh"; enabled: !heart.running; onClicked: heart.refreshDevices() }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Simulate"
                checked: heart.simulate
                enabled: !heart.running
                onToggled: heart.simulate = checked
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "No audio: a simulated patient (breathing, heartbeat pulses, 15 ppm clock drift) goes through the same pipeline. Good for a demo."
            }
        }

        // ---- signal ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Tones (Hz)"; tip: "1–4 tones, comma separated, spaced by multiples of 50 Hz. Default 16000, 16500: MacBook speakers get much weaker above 16 kHz. 17000, 17500 is quieter to the ear but weaker." }
            TextField {
                Layout.preferredWidth: 150
                text: heart.tones
                enabled: !heart.running
                onEditingFinished: heart.tones = text
            }
            Button { text: "Default"; enabled: !heart.running; flat: true; onClicked: heart.tones = "16000, 16500"
                ToolTip.visible: hovered; ToolTip.text: "16 000 + 16 500 Hz: what MacBook speakers play well" }
            Button { text: "17 kHz"; enabled: !heart.running; flat: true; onClicked: heart.tones = "17000, 17500"
                ToolTip.visible: hovered; ToolTip.text: "17 000 + 17 500 Hz, for speakers that are weak at 18 kHz" }
            Hint { text: "Volume"; tip: "Tone amplitude. Start at 0.2 with the Mac volume at 50–70 %. Raise it if the level is below −60 dBFS. Children and animals may hear 16 kHz." }
            Slider { from: 0.02; to: 1; value: heart.amp; Layout.preferredWidth: 120; onMoved: heart.amp = value }
            Label { text: heart.amp.toFixed(2); color: win.dim; Layout.preferredWidth: 32 }
            Hint { text: "Window"; tip: "Seconds analysed per reading. Longer = steadier, slower to react. 20 s is a good start." }
            SpinBox { from: 10; to: 60; stepSize: 5; value: heart.windowS; enabled: !heart.running; onValueModified: heart.windowS = value }
            Item { Layout.fillWidth: true }
            Button {
                text: heart.recording ? "■ Stop rec" : "● Record"
                enabled: heart.running
                palette.buttonText: heart.recording ? win.rec : "#d9e3ee"
                onClicked: heart.recording ? heart.stopRecording() : heart.startRecording()
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "Save a stereo WAV (L = mic, R = tones) to " + heart.saveFolder + ". Analyse it later with: heartbeat --file <wav>"
            }
            Button { text: "Recordings"; flat: true; onClicked: heart.openSaveFolder() }
            Button {
                text: heart.running ? "Stop" : "Start"
                highlighted: !heart.running
                onClicked: heart.running ? heart.stop() : heart.start(inBox.currentIndex, outBox.currentIndex)
            }
        }

        // ---- main ----
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            Panel {
                Layout.preferredWidth: 320
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6
                    Caption { text: "Heart rate" }
                    RowLayout {
                        spacing: 6
                        Label {
                            text: "♥"
                            font.pixelSize: 40
                            color: heart.valid ? win.qColor[heart.quality] : "#4a5868"
                            SequentialAnimation on scale {
                                running: heart.running && heart.quality > 0
                                loops: Animation.Infinite
                                NumberAnimation { to: 1.25; duration: 120 }
                                NumberAnimation { to: 1.0; duration: Math.max(200, 60000 / Math.max(40, heart.bpm) - 120) }
                            }
                        }
                        Label {
                            text: heart.valid && heart.quality > 0 ? heart.bpm.toFixed(0) : "--"
                            font.pixelSize: 64; font.bold: true
                            color: heart.valid && heart.quality > 0 ? "#ffffff" : "#4a5868"
                        }
                        Label { text: "bpm"; color: win.dim; font.pixelSize: 16; Layout.alignment: Qt.AlignBottom; bottomPadding: 14 }
                    }
                    Label {
                        text: !heart.running && !heart.valid ? "—" : !heart.valid ? "COLLECTING… " + heart.seconds.toFixed(0) + " / 10 s" : win.qText[heart.quality]
                        color: heart.valid ? win.qColor[heart.quality] : win.dim
                        font.pixelSize: 20; font.bold: true
                    }
                    Caption { text: "Signal (SNR " + (heart.valid ? heart.snr.toFixed(1) : "--") + " dB, good needs " + heart.goodDb + ")" }
                    Rectangle {
                        Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                        Rectangle {
                            height: parent.height; radius: 4
                            width: parent.width * Math.max(0, Math.min(1, (heart.valid ? heart.snr : 0) / 30))
                            color: win.qColor[heart.valid ? heart.quality : 0]
                        }
                        Rectangle { x: parent.width * heart.goodDb / 30; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                    }
                    Caption { text: "Regularity " + (heart.valid ? heart.regularity.toFixed(2) : "--") + " (good needs 0.40)" }
                    Rectangle {
                        Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                        Rectangle {
                            height: parent.height; radius: 4
                            width: parent.width * Math.max(0, Math.min(1, heart.valid ? heart.regularity : 0))
                            color: win.qColor[heart.valid ? heart.quality : 0]
                        }
                        Rectangle { x: parent.width * 0.4; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                    }
                    Item { height: 6 }
                    Caption { text: "Breathing" }
                    Label {
                        text: heart.valid ? (heart.breathing ? heart.breathRate.toFixed(0) + " /min" : "not seen (breath held?)") : "--"
                        color: "#d9e3ee"; font.pixelSize: 18
                    }
                    Label {
                        visible: heart.hint !== ""
                        text: "⚠ " + heart.hint
                        color: win.warn; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Item { height: 6 }
                    Caption { text: "Details" }
                    Label {
                        text: heart.details
                        color: win.dim; font.pixelSize: 11; font.family: "Menlo"
                        wrapMode: Text.WrapAnywhere; Layout.fillWidth: true
                    }
                    Item { Layout.fillHeight: true }
                    Panel {
                        visible: heart.simulate
                        Layout.fillWidth: true
                        implicitHeight: simCol.implicitHeight + 16
                        color: "#0d131b"
                        ColumnLayout {
                            id: simCol
                            anchors.fill: parent; anchors.margins: 8
                            Caption { text: "Simulated patient" }
                            CheckBox { text: "Patient present"; checked: heart.simPerson; onToggled: heart.simPerson = checked }
                            CheckBox { text: "Holding breath"; checked: heart.simHold; onToggled: heart.simHold = checked }
                            RowLayout {
                                Label { text: "Heart"; color: win.dim }
                                Slider { from: 45; to: 170; value: heart.simBpm; Layout.fillWidth: true; onMoved: heart.simBpm = value }
                                Label { text: heart.simBpm.toFixed(0) + " bpm"; color: win.dim }
                            }
                            RowLayout {
                                Label { text: "Chest echo"; color: win.dim }
                                Slider { from: -40; to: -10; value: heart.simEchoDb; Layout.fillWidth: true; onMoved: heart.simEchoDb = value }
                                Label { text: heart.simEchoDb.toFixed(0) + " dB"; color: win.dim }
                            }
                        }
                    }
                    Label {
                        text: "Prototype, not a medical device. Always compare with a pulse oximeter."
                        color: "#4a5868"; font.pixelSize: 10; wrapMode: Text.WordWrap; Layout.fillWidth: true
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
                    PulseView { anchors.fill: parent; anchors.margins: 1; source: heart }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 2
                    spacing: 8
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
                        TrendView { anchors.fill: parent; anchors.margins: 1; source: heart }
                    }
                    Panel {
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
                        HeartSpectrumView { anchors.fill: parent; anchors.margins: 1; source: heart }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: heart.status
            color: win.dim
            elide: Text.ElideRight
        }
    }
}
