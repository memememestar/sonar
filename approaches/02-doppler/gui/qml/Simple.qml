// DopplerScope Simple: the judges' view. Same detector, same settings as DopplerScope (Main.qml),
// but no graphs: one big direction indicator, one speed readout and a plain-English status line.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1100
    height: 760
    minimumWidth: 820
    minimumHeight: 600
    visible: true
    title: "DopplerScope Simple · is someone moving, which way, how fast"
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
    readonly property color toward: "#4fd1c5"
    readonly property color away: "#f687b3"
    readonly property color warn: "#f6ad55"
    readonly property color bad: "#fc8181"

    // ---------- what to show ----------
    // The detector updates 10x a second. A single quiet frame in the middle of a walk would make
    // the big arrow flicker, so the last direction is held for a moment after the motion stops.
    property int dir: 0             // +1 toward, -1 away, 0 still
    property real shownSpeed: 0     // smoothed |v|, m/s
    readonly property real holdSec: 0.8
    property real lastMotionT: -100

    Connections {
        target: doppler
        function onUpdated() {
            if (!doppler.valid) { win.dir = 0; win.shownSpeed = 0; return }
            if (doppler.motion) {
                win.lastMotionT = doppler.seconds
                win.dir = doppler.speed > 0 ? 1 : -1
                const v = Math.abs(doppler.speed)
                win.shownSpeed = win.shownSpeed > 0 ? 0.6 * win.shownSpeed + 0.4 * v : v
            } else if (doppler.seconds - win.lastMotionT > win.holdSec) {
                win.dir = 0
                win.shownSpeed = 0
            }
        }
        function onRunningChanged() { if (doppler.running) { win.dir = 0; win.shownSpeed = 0; win.lastMotionT = -100 } }
    }

    // state: 0 idle, 1 calibrating, 2 no signal, 3 too loud, 4 listening (still), 5 motion
    readonly property int state: !doppler.running ? 0
                               : !doppler.valid ? 1
                               : doppler.carrierDb < -70 ? 2
                               : doppler.carrierDb > -3 ? 3
                               : win.dir !== 0 ? 5 : 4
    readonly property var stateText: ["READY", "CALIBRATING", "NO SIGNAL", "TOO LOUD", "LISTENING", "MOTION DETECTED"]
    readonly property var stateHelp: [
        "Press Start. Tick Simulate in Settings to try it without a speaker and mic.",
        "Learning the room. Keep still for a second…",
        "The mic can't hear the speaker's tone. Check the speaker and raise the volume.",
        "The mic is close to clipping. Lower the volume in Settings.",
        "Watching. Nothing is moving right now.",
        "Someone is moving."
    ]
    readonly property var stateColor: [dim, warn, bad, warn, "#9ae6b4", dir > 0 ? toward : away]
    readonly property color dirColor: dir > 0 ? toward : dir < 0 ? away : "#3a4757"

    component Caption: Label {
        color: win.dim; font.pixelSize: 12
        font.capitalization: Font.AllUppercase; font.letterSpacing: 1.0
    }
    component Hint: Label {
        property string tip: ""
        color: win.dim
        HoverHandler { id: hh }
        ToolTip.visible: tip !== "" && hh.hovered
        ToolTip.delay: 400
        ToolTip.text: tip
    }

    // ---------- top bar ----------
    header: Rectangle {
        height: 64
        color: win.panel
        border.color: win.line
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 18; anchors.rightMargin: 14
            spacing: 14
            Label { text: "DopplerScope"; font.pixelSize: 20; font.bold: true }
            Rectangle {
                visible: doppler.simulate
                radius: 4; color: "#2b2210"; border.color: win.warn
                implicitWidth: simTag.implicitWidth + 14; implicitHeight: 24
                Label { id: simTag; anchors.centerIn: parent; text: "SIMULATION"; color: win.warn; font.pixelSize: 11; font.bold: true }
            }
            // status light + word
            Rectangle {
                id: led
                width: 14; height: 14; radius: 7
                color: win.stateColor[win.state]
                SequentialAnimation on opacity {
                    running: win.state === 1 || win.state === 4
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.3; duration: 700 }
                    NumberAnimation { to: 1.0; duration: 700 }
                    onRunningChanged: if (!running) led.opacity = 1
                }
            }
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label { text: win.stateText[win.state]; color: win.stateColor[win.state]; font.pixelSize: 16; font.bold: true }
                Label {
                    Layout.fillWidth: true
                    text: win.state === 0 && doppler.status.indexOf("Could not") === 0 ? doppler.status : win.stateHelp[win.state]
                    color: win.dim; font.pixelSize: 12; elide: Text.ElideRight
                }
            }
            // only in the switchable app (DopplerScope Switch): jump to the full view with graphs
            Button {
                visible: typeof switcher !== "undefined"
                text: "Full view ⇄"
                onClicked: switcher.toggle()
                ToolTip.visible: hovered; ToolTip.delay: 400; ToolTip.text: "Switch to the full DopplerScope with graphs. The run keeps going."
            }
            Button { text: "⚙  Settings"; onClicked: settings.open() }
            Button {
                text: doppler.running ? "■  Stop" : "▶  Start"
                highlighted: !doppler.running
                font.pixelSize: 16; font.bold: true
                implicitWidth: 120; implicitHeight: 42
                onClicked: doppler.running ? doppler.stop() : doppler.start(inBox.currentIndex, outBox.currentIndex)
            }
        }
    }

    // ---------- main: direction + speed ----------
    RowLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 18

        // direction
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 3
            color: win.panel; radius: 12
            border.color: win.dir !== 0 ? win.dirColor : win.line
            border.width: win.dir !== 0 ? 2 : 1
            Behavior on border.color { ColorAnimation { duration: 200 } }

            Caption { text: "Direction"; anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 16 }

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 10
                // two arrows: the active one lights up
                Canvas {
                    id: arrows
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: 260; implicitHeight: 320
                    property int d: win.dir
                    onDChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        const w = width, h = height, cx = w / 2
                        function arrow(up, col) {
                            ctx.beginPath()
                            if (up) {
                                ctx.moveTo(cx, 0); ctx.lineTo(w, h * 0.30); ctx.lineTo(w * 0.68, h * 0.30)
                                ctx.lineTo(w * 0.68, h * 0.46); ctx.lineTo(w * 0.32, h * 0.46); ctx.lineTo(w * 0.32, h * 0.30)
                                ctx.lineTo(0, h * 0.30)
                            } else {
                                ctx.moveTo(cx, h); ctx.lineTo(w, h * 0.70); ctx.lineTo(w * 0.68, h * 0.70)
                                ctx.lineTo(w * 0.68, h * 0.54); ctx.lineTo(w * 0.32, h * 0.54); ctx.lineTo(w * 0.32, h * 0.70)
                                ctx.lineTo(0, h * 0.70)
                            }
                            ctx.closePath()
                            ctx.fillStyle = col
                            ctx.fill()
                        }
                        arrow(true, d > 0 ? String(win.toward) : "#1a2430")
                        arrow(false, d < 0 ? String(win.away) : "#1a2430")
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: win.dir > 0 ? "TOWARD" : win.dir < 0 ? "AWAY" : (doppler.running && doppler.valid ? "STILL" : "—")
                    color: win.dir !== 0 ? win.dirColor : "#4a5868"
                    font.pixelSize: 64; font.bold: true; font.letterSpacing: 2
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: win.dir > 0 ? "moving toward the speaker and mic"
                        : win.dir < 0 ? "moving away from the speaker and mic"
                        : doppler.running && doppler.valid ? "no movement" : " "
                    color: win.dim; font.pixelSize: 16
                }
            }
        }

        // speed
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 2
            color: win.panel; radius: 12; border.color: win.line

            Caption { text: "Speed"; anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 16 }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 28
                anchors.topMargin: 56
                spacing: 14

                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8
                    Label {
                        text: win.dir !== 0 ? win.shownSpeed.toFixed(1) : "0.0"
                        font.pixelSize: 110; font.bold: true
                        color: win.dir !== 0 ? "#ffffff" : "#3a4757"
                    }
                    Label { text: "m/s"; color: win.dim; font.pixelSize: 24; Layout.alignment: Qt.AlignBottom; bottomPadding: 22 }
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: win.dir === 0 ? " "
                        : win.shownSpeed < 0.4 ? "slow step"
                        : win.shownSpeed < 1.3 ? "walking"
                        : win.shownSpeed < 1.8 ? "fast walk"
                        : "running"
                    color: win.dim; font.pixelSize: 18
                }

                // gauge, 0 .. vmax
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    Rectangle {
                        id: track
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                        height: 18; radius: 9; color: "#0d131b"; border.color: win.line
                        Rectangle {
                            height: parent.height; radius: 9
                            width: parent.width * Math.min(1, (win.dir !== 0 ? win.shownSpeed : 0) / Math.max(0.1, doppler.vmax))
                            color: win.dirColor
                            Behavior on width { NumberAnimation { duration: 150 } }
                        }
                    }
                    Repeater {
                        model: Math.round(doppler.vmax * 2) + 1   // tick every 0.5 m/s
                        Label {
                            x: track.width * (index * 0.5) / doppler.vmax - width / 2
                            y: track.height + 6
                            text: index % 2 === 0 ? (index / 2).toFixed(0) : "·"
                            color: win.dim; font.pixelSize: 12
                        }
                    }
                }
                Item { Layout.fillHeight: true }

                // how sure: SNR against the threshold, as a plain bar
                Caption { text: "Signal confidence" }
                Rectangle {
                    Layout.fillWidth: true; height: 8; radius: 4; color: "#0d131b"; border.color: win.line
                    Rectangle {
                        height: parent.height; radius: 4
                        width: parent.width * Math.max(0, Math.min(1, (doppler.running && doppler.valid ? doppler.snr : 0) / 50))
                        color: doppler.motion ? win.dirColor : win.dim
                    }
                    Rectangle { x: parent.width * doppler.detectDb / 50; width: 2; height: parent.height + 6; y: -3; color: "#d9e3ee" }
                }
                Label {
                    text: "white mark = detection threshold (" + doppler.detectDb + " dB)"
                    color: "#56677a"; font.pixelSize: 11
                }
            }
        }
    }

    // ---------- settings: everything the full DopplerScope has ----------
    Drawer {
        id: settings
        edge: Qt.RightEdge
        width: Math.min(440, win.width * 0.9)
        height: win.height
        background: Rectangle { color: "#0f141c"; border.color: win.line }

        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
            ColumnLayout {
                width: settings.width - 36
                x: 18
                spacing: 10
                Item { height: 8 }
                Label { text: "Settings"; font.pixelSize: 20; font.bold: true }
                Label {
                    visible: doppler.running
                    text: "Changes apply right away. Changing the mic, speaker, tone or sensitivity restarts the detector, so it re-calibrates for a second."
                    color: win.warn; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
                }

                Caption { text: "Devices" }
                Hint { text: "Mic"; tip: "Microphone that listens for the echo." }
                ComboBox { id: inBox; Layout.fillWidth: true; model: doppler.inputDevices; currentIndex: doppler.defaultInput; onActivated: doppler.setDevices(inBox.currentIndex, outBox.currentIndex) }
                Hint { text: "Speaker"; tip: "Plays the steady tone. Point it at the area you want to watch." }
                ComboBox { id: outBox; Layout.fillWidth: true; model: doppler.outputDevices; currentIndex: doppler.defaultOutput; onActivated: doppler.setDevices(inBox.currentIndex, outBox.currentIndex) }
                RowLayout {
                    Button { text: "Refresh devices"; enabled: !doppler.running; onClicked: doppler.refreshDevices() }
                    Item { Layout.fillWidth: true }
                    CheckBox {
                        text: "Simulate"
                        checked: doppler.simulate
                                onToggled: doppler.simulate = checked
                        ToolTip.visible: hovered; ToolTip.delay: 400
                        ToolTip.text: "No audio: a pretend person walks back and forth in front of a wall, through the same detector."
                    }
                }

                Caption { text: "Signal" }
                RowLayout {
                    Hint { text: "Tone (Hz)"; tip: "The steady tone. 1000–2000 Hz goes through walls; higher = finer speed but less wall penetration." }
                    Item { Layout.fillWidth: true }
                    SpinBox { from: 300; to: 20000; stepSize: 100; value: doppler.tone; editable: true; onValueModified: doppler.tone = value }
                }
                RowLayout {
                    Button { text: "Through wall (1500 Hz)"; flat: true; onClicked: doppler.tone = 1500 }
                    Button { text: "Same room (18 kHz)"; flat: true; onClicked: doppler.tone = 18000
                        ToolTip.visible: hovered; ToolTip.text: "18 kHz: inaudible to most adults, very sensitive, but does not pass walls" }
                }
                RowLayout {
                    Hint { text: "Volume"; tip: "Speaker level. Raise it if the status says NO SIGNAL; lower it if it says TOO LOUD." }
                    Slider { from: 0.02; to: 1; value: doppler.amp; Layout.fillWidth: true; onMoved: doppler.amp = value }
                    Label { text: doppler.amp.toFixed(2); color: win.dim; Layout.preferredWidth: 36 }
                }
                RowLayout {
                    Hint { text: "Sensitivity (dB)"; tip: "How far above the noise (dB) a moving echo must be to count as motion. Lower = more sensitive, more false alarms." }
                    Item { Layout.fillWidth: true }
                    SpinBox { from: 6; to: 40; value: doppler.detectDb; onValueModified: doppler.detectDb = value }
                }

                // simulator, only when Simulate is on
                Caption { text: "Simulator: the pretend person"; visible: doppler.simulate }
                ComboBox {
                    visible: doppler.simulate
                    Layout.fillWidth: true
                    model: ["Walk back and forth (auto)", "Stand still", "Walk toward the mic", "Walk away", "Nobody there"]
                    currentIndex: doppler.simMode
                    onActivated: doppler.simMode = currentIndex
                }
                RowLayout {
                    visible: doppler.simulate
                    Label { text: "Speed"; color: win.dim }
                    Slider { from: 0.1; to: 2; value: doppler.simSpeed; Layout.fillWidth: true; onMoved: doppler.simSpeed = value }
                    Label { text: doppler.simSpeed.toFixed(1) + " m/s"; color: win.dim }
                }
                RowLayout {
                    visible: doppler.simulate
                    Label { text: "Echo"; color: win.dim }
                    Slider { from: -90; to: -20; value: doppler.simEchoDb; Layout.fillWidth: true; onMoved: doppler.simEchoDb = value
                        ToolTip.visible: hovered; ToolTip.text: "How weak the person's echo is compared with the wall echo. Through a wall: −50 dB or weaker." }
                    Label { text: doppler.simEchoDb.toFixed(0) + " dB"; color: win.dim }
                }
                Label {
                    visible: doppler.simulate && doppler.running
                    text: "really: " + (doppler.simTrueSpeed === 0 ? "standing still" : (doppler.simTrueSpeed > 0 ? "walking toward" : "walking away"))
                          + " · " + doppler.simRange.toFixed(1) + " m away"
                    color: win.dim; font.pixelSize: 12
                }

                Caption { text: "System" }
                Label {
                    text: doppler.details !== "" ? doppler.details : doppler.status
                    color: win.dim; font.pixelSize: 11; font.family: "Menlo"
                    wrapMode: Text.Wrap; Layout.fillWidth: true
                }
                Label {
                    text: doppler.status
                    visible: doppler.details !== ""
                    color: "#56677a"; font.pixelSize: 11
                    wrapMode: Text.Wrap; Layout.fillWidth: true
                }
                Item { height: 12 }
            }
        }
    }
}
