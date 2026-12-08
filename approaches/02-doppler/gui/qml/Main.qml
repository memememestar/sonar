import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DopplerScope 1.0

ApplicationWindow {
    id: win
    width: 1200
    height: 820
    minimumWidth: 900
    minimumHeight: 640
    visible: true
    title: "DopplerScope · approach #2: motion through Doppler shift"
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

        // ---- devices ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Mic"; tip: "Microphone that listens for the echo." }
            ComboBox { id: inBox; Layout.preferredWidth: 250; model: doppler.inputDevices; currentIndex: doppler.defaultInput; enabled: !doppler.running }
            Hint { text: "Speaker"; tip: "Plays the steady tone. Point it at the area you want to watch." }
            ComboBox { id: outBox; Layout.preferredWidth: 250; model: doppler.outputDevices; currentIndex: doppler.defaultOutput; enabled: !doppler.running }
            Button { text: "Refresh"; enabled: !doppler.running; onClicked: doppler.refreshDevices() }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Simulate"
                checked: doppler.simulate
                enabled: !doppler.running
                onToggled: doppler.simulate = checked
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "No audio: a pretend person walks back and forth in front of a wall, through the same detector."
            }
        }

        // ---- signal ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Tone (Hz)"; tip: "The steady tone. 1000–2000 Hz goes through walls; higher = finer speed but less wall penetration." }
            SpinBox { from: 300; to: 20000; stepSize: 100; value: doppler.tone; editable: true; enabled: !doppler.running; onValueModified: doppler.tone = value }
            Button { text: "Through wall"; flat: true; enabled: !doppler.running; onClicked: doppler.tone = 1500 }
            Button { text: "Same room"; flat: true; enabled: !doppler.running; onClicked: doppler.tone = 18000
                ToolTip.visible: hovered; ToolTip.text: "18 kHz: inaudible to most adults, very sensitive, but does not pass walls" }
            Hint { text: "Volume"; tip: "Speaker level. Raise it if the tone level is below about −50 dBFS; lower it if it says clipping." }
            Slider { from: 0.02; to: 1; value: doppler.amp; Layout.preferredWidth: 120; onMoved: doppler.amp = value }
            Label { text: doppler.amp.toFixed(2); color: win.dim; Layout.preferredWidth: 32 }
            Hint { text: "Sensitivity"; tip: "How far above the noise (dB) a moving echo must be to count as motion. Lower = more sensitive, more false alarms." }
            SpinBox { from: 6; to: 40; value: doppler.detectDb; enabled: !doppler.running; onValueModified: doppler.detectDb = value }
            Item { Layout.fillWidth: true }
            Button {
                text: doppler.running ? "Stop" : "Start"
                highlighted: !doppler.running
                onClicked: doppler.running ? doppler.stop() : doppler.start(inBox.currentIndex, outBox.currentIndex)
            }
        }

        // ---- main: graphs on the left, motion readout on top, waterfall below ----
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            ColumnLayout {
                Layout.preferredWidth: 420
                Layout.fillWidth: false
                Layout.fillHeight: true
                spacing: 8
                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    SpeedTraceView { anchors.fill: parent; anchors.margins: 1; source: doppler }
                }
                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    DopSpectrumView { anchors.fill: parent; anchors.margins: 1; source: doppler }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                Panel {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(motionRow.implicitHeight + 28, 200)
                    RowLayout {
                        id: motionRow
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 24

                        ColumnLayout {
                            Layout.preferredWidth: 230
                            Layout.alignment: Qt.AlignTop
                            spacing: 4
                            Caption { text: "Motion" }
                            Label {
                                text: !doppler.running && !doppler.valid ? "—" : !doppler.valid ? "…" : doppler.motion ? "MOVING" : "STILL"
                                color: doppler.motion ? win.accent : win.dim
                                font.pixelSize: 22; font.bold: true
                            }
                            Label {
                                text: doppler.motion ? (doppler.speed > 0 ? "▲ toward" : "▼ away") : " "
                                color: doppler.speed > 0 ? win.accent : win.pink
                                font.pixelSize: 18
                            }
                            RowLayout {
                                spacing: 6
                                Label {
                                    text: doppler.motion ? Math.abs(doppler.speed).toFixed(2) : "--"
                                    font.pixelSize: 56; font.bold: true
                                    color: doppler.motion ? "#ffffff" : "#4a5868"
                                }
                                Label { text: "m/s"; color: win.dim; font.pixelSize: 16; Layout.alignment: Qt.AlignBottom; bottomPadding: 12 }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 6
                            Caption { text: "Strength (SNR " + (doppler.valid ? doppler.snr.toFixed(1) : "--") + " dB, need " + doppler.detectDb + ")" }
                            Rectangle {
                                Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                                Rectangle {
                                    height: parent.height; radius: 4
                                    width: parent.width * Math.max(0, Math.min(1, (doppler.valid ? doppler.snr : 0) / 50))
                                    color: doppler.motion ? win.accent : win.warn
                                }
                                Rectangle { x: parent.width * doppler.detectDb / 50; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                            }
                            Item { height: 6 }
                            Caption { text: "Details" }
                            Label {
                                text: doppler.details
                                color: win.dim; font.pixelSize: 11; font.family: "Menlo"
                                wrapMode: Text.Wrap; Layout.fillWidth: true
                            }
                        }

                        Panel {
                            visible: doppler.simulate
                            Layout.preferredWidth: 300
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: simCol.implicitHeight + 16
                            color: "#0d131b"
                            ColumnLayout {
                                id: simCol
                                anchors.fill: parent; anchors.margins: 8
                                Caption { text: "Simulator: the pretend person" }
                                ComboBox {
                                    Layout.fillWidth: true
                                    model: ["Walk back and forth (auto)", "Stand still", "Walk toward the mic", "Walk away", "Nobody there"]
                                    currentIndex: doppler.simMode
                                    onActivated: doppler.simMode = currentIndex
                                }
                                RowLayout {
                                    Label { text: "Speed"; color: win.dim }
                                    Slider { from: 0.1; to: 2; value: doppler.simSpeed; Layout.fillWidth: true; onMoved: doppler.simSpeed = value }
                                    Label { text: doppler.simSpeed.toFixed(1) + " m/s"; color: win.dim }
                                }
                                RowLayout {
                                    Label { text: "Echo"; color: win.dim }
                                    Slider { from: -90; to: -20; value: doppler.simEchoDb; Layout.fillWidth: true; onMoved: doppler.simEchoDb = value
                                        ToolTip.visible: hovered; ToolTip.text: "How weak the person's echo is compared with the wall echo. Through a wall: −50 dB or weaker." }
                                    Label { text: doppler.simEchoDb.toFixed(0) + " dB"; color: win.dim }
                                }
                                Label {
                                    text: "really: " + (doppler.simTrueSpeed === 0 ? "standing still" : (doppler.simTrueSpeed > 0 ? "walking toward" : "walking away"))
                                          + " · " + doppler.simRange.toFixed(1) + " m away"
                                    color: win.dim; font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    WaterfallView { anchors.fill: parent; anchors.margins: 1; source: doppler }
                }
            }
        }

        Label { Layout.fillWidth: true; text: doppler.status; color: win.dim; elide: Text.ElideRight }
    }
}
