import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SARScope 1.0

ApplicationWindow {
    id: win
    width: 1280
    height: 840
    minimumWidth: 1000
    minimumHeight: 660
    visible: true
    title: "SARScope · approach #4: chirp ranging + SAR imaging through a wall"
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
    component SliderRow: RowLayout {
        property alias label: lbl.text
        property alias from: sl.from
        property alias to: sl.to
        property double value
        property string unit: " m"
        signal moved(double v)
        Label { id: lbl; color: win.dim; Layout.preferredWidth: 70 }
        Slider { id: sl; value: parent.value; stepSize: 0.05; Layout.fillWidth: true; enabled: !sar.busy; onMoved: parent.moved(value) }
        Label { text: parent.value.toFixed(2) + parent.unit; color: win.dim; Layout.preferredWidth: 52 }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Mic"; tip: "Microphone. Keep it next to the speaker and move both together along the wall." }
            ComboBox { id: inBox; Layout.preferredWidth: 250; model: sar.inputDevices; currentIndex: sar.defaultInput; enabled: !sar.audioOn }
            Hint { text: "Speaker"; tip: "Plays the chirp (a short rising sweep)." }
            ComboBox { id: outBox; Layout.preferredWidth: 250; model: sar.outputDevices; currentIndex: sar.defaultOutput; enabled: !sar.audioOn }
            Button { text: "Refresh"; enabled: !sar.audioOn; onClicked: sar.refreshDevices() }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Simulate"
                checked: sar.simulate
                enabled: !sar.busy && !sar.audioOn
                onToggled: { sar.simulate = checked; sar.clearScan() }
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "No audio: a pretend wall with hidden objects behind it, scanned with the same imaging code."
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Hint { text: "Sweep"; tip: "Chirp frequency range (Hz). Lower goes through walls better; a wider band gives sharper distance." }
            SpinBox { from: 200; to: 20000; stepSize: 500; value: sar.f0; editable: true; enabled: !sar.busy; onValueModified: sar.f0 = value }
            Label { text: "→"; color: win.dim }
            SpinBox { from: 500; to: 22000; stepSize: 500; value: sar.f1; editable: true; enabled: !sar.busy; onValueModified: sar.f1 = value }
            Hint { text: "Positions"; tip: "How many spots along the wall to measure." }
            SpinBox { from: 5; to: 101; value: sar.nPos; enabled: !sar.busy; onValueModified: sar.nPos = value }
            Hint { text: "Step (cm)"; tip: "Distance between spots. 2 cm is a good start; smaller = fewer ghosts." }
            SpinBox { from: 1; to: 10; value: sar.stepCm; enabled: !sar.busy; onValueModified: sar.stepCm = value }
            Hint { text: "Pings/spot"; tip: "Pings averaged at each spot (live only). More = less noise, slower." }
            SpinBox { from: 1; to: 8; value: sar.avg; enabled: !sar.busy; onValueModified: sar.avg = value }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Remove wall"
                checked: sar.removeWall
                onToggled: sar.removeWall = checked
                ToolTip.visible: hovered; ToolTip.delay: 400
                ToolTip.text: "Subtract what is the same at every position (direct sound + the flat wall). Without it the wall hides everything."
            }
            Hint { text: "Contrast"; tip: "Dynamic range of the picture in dB." }
            Slider { from: 10; to: 50; value: sar.dbRange; Layout.preferredWidth: 100; onMoved: sar.dbRange = value }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            Panel {
                Layout.preferredWidth: 310
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6

                    // ---------- simulation controls ----------
                    ColumnLayout {
                        visible: sar.simulate
                        Layout.fillWidth: true
                        spacing: 6
                        Caption { text: "Pretend scene" }
                        SliderRow { label: "Wall at"; from: 0.2; to: 1.5; value: sar.simWall; onMoved: v => sar.simWall = v }
                        Caption { text: "Hidden object 1" }
                        SliderRow { label: "along"; from: -0.3; to: 1.3; value: sar.t1x; onMoved: v => sar.t1x = v }
                        SliderRow { label: "distance"; from: 0.5; to: 3.8; value: sar.t1y; onMoved: v => sar.t1y = v }
                        CheckBox { text: "Hidden object 2"; checked: sar.t2on; enabled: !sar.busy; onToggled: sar.t2on = checked }
                        SliderRow { visible: sar.t2on; label: "along"; from: -0.3; to: 1.3; value: sar.t2x; onMoved: v => sar.t2x = v }
                        SliderRow { visible: sar.t2on; label: "distance"; from: 0.5; to: 3.8; value: sar.t2y; onMoved: v => sar.t2y = v }
                        Button {
                            Layout.fillWidth: true
                            text: sar.busy ? "Scanning… " + sar.positionsDone + "/" + sar.nPos : "Run simulated scan"
                            highlighted: !sar.busy
                            enabled: !sar.busy
                            onClicked: sar.runSimScan()
                        }
                    }

                    // ---------- live controls ----------
                    ColumnLayout {
                        visible: !sar.simulate
                        Layout.fillWidth: true
                        spacing: 6
                        Caption { text: "Live scan" }
                        Button {
                            Layout.fillWidth: true
                            text: sar.audioOn ? "Turn audio off" : "Turn audio on"
                            highlighted: !sar.audioOn
                            enabled: !sar.busy
                            onClicked: sar.audioOn ? sar.closeAudio() : sar.openAudio(inBox.currentIndex, outBox.currentIndex)
                        }
                        Button { Layout.fillWidth: true; text: "Test ping"; enabled: sar.audioOn && !sar.busy; onClicked: sar.testPing()
                            ToolTip.visible: hovered; ToolTip.text: "One chirp: checks that the mic hears the speaker. Look for signal-to-noise 40 dB or more." }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: "#d9e3ee"
                            text: sar.positionsDone >= sar.nPos ? "Scan complete."
                                  : "Spot " + (sar.positionsDone + 1) + " of " + sar.nPos + ": put the mic + speaker at "
                                    + (sar.nextX * 100).toFixed(0) + " cm along your tape line, facing the wall, then:"
                        }
                        Button {
                            Layout.fillWidth: true
                            text: sar.busy ? "Measuring…" : "Measure here"
                            highlighted: sar.audioOn && !sar.busy
                            enabled: sar.audioOn && !sar.busy && sar.positionsDone < sar.nPos
                            onClicked: sar.measureHere()
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Button { Layout.fillWidth: true; text: "Undo last"; enabled: !sar.busy && sar.positionsDone > 0; onClicked: sar.undoLast() }
                            Button { Layout.fillWidth: true; text: "Clear scan"; enabled: !sar.busy && sar.positionsDone > 0; onClicked: sar.clearScan() }
                        }
                        Label {
                            text: sar.lastSnr > 0 ? "last ping: direct sound " + sar.lastDirectMs.toFixed(1) + " ms, SNR " + sar.lastSnr.toFixed(1) + " dB" : ""
                            color: win.dim; font.pixelSize: 11
                        }
                    }

                    Item { height: 6 }
                    Caption { text: "Result" }
                    Label {
                        text: sar.hasImage ? "Brightest spot:\n" + (sar.peakX * 100).toFixed(0) + " cm along, " + sar.peakY.toFixed(2) + " m away" : "—"
                        color: sar.hasImage ? "#ffffff" : win.dim
                        font.pixelSize: 18; font.bold: true
                    }
                    Label { text: sar.positionsDone + " positions measured"; color: win.dim }
                    Item { height: 6 }
                    Caption { text: "Echoes in the last ping" }
                    Label { text: sar.echoes; color: win.dim; font.family: "Menlo"; font.pixelSize: 11 }
                    Item { Layout.fillHeight: true }
                }
            }

            Panel {
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 3
                SarImageView {
                    id: imgView
                    anchors.fill: parent; anchors.margins: 1; source: sar
                    MouseArea {
                        anchors.fill: parent
                        enabled: sar.simulate && !sar.busy
                        cursorShape: enabled ? Qt.CrossCursor : Qt.ArrowCursor
                        onClicked: mouse => {
                            const m = imgView.toMetres(mouse.x, mouse.y)
                            if (m.x > -1 && m.y > 0.3) sar.moveTargetTo(m.x, m.y)
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 2
                spacing: 8
                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    BScanView { anchors.fill: parent; anchors.margins: 1; source: sar }
                }
                Panel {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    ProfileView { anchors.fill: parent; anchors.margins: 1; source: sar }
                }
            }
        }

        Label { Layout.fillWidth: true; text: sar.status; color: win.dim; elide: Text.ElideRight }
    }
}
