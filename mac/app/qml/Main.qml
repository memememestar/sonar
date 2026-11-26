import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SoundScope 1.0

ApplicationWindow {
    id: win
    width: 1200
    height: 920
    minimumWidth: 760
    minimumHeight: 640
    visible: true
    title: "SoundScope"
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
    readonly property color rec: "#f56565"

    component Panel: Rectangle {
        color: win.panel
        border.color: win.line
        radius: 8
    }
    component Caption: Label {
        color: win.dim
        font.pixelSize: 11
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.8
    }
    // small "?" button that opens the help window at a given section
    component HelpBtn: ToolButton {
        property int section: 0
        text: "?"
        font.bold: true
        implicitWidth: 26; implicitHeight: 22
        onClicked: { helpPopup.section = section; helpPopup.open() }
        ToolTip.visible: hovered; ToolTip.delay: 300; ToolTip.text: "Explain this section"
    }
    // dim label that also shows a tooltip on hover
    component HintLabel: Label {
        property string tip: ""
        color: win.dim
        HoverHandler { id: hh }
        ToolTip.visible: tip !== "" && hh.hovered
        ToolTip.delay: 450
        ToolTip.text: tip
    }
    component Mono: Label {
        font.family: "Menlo"
        font.pixelSize: 13
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // ---- device bar ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            HintLabel { text: "Mic"; tip: "Where the sound comes from. An iPhone nearby (same Apple ID, Wi-Fi + Bluetooth on) shows up as \"…iPhone Microphone\". Press Refresh if it is missing." }
            ComboBox {
                id: inputBox
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Input device to analyse. Choose before pressing Start (locked while running)."
                Layout.preferredWidth: 260
                model: analyzer.inputDevices
                currentIndex: analyzer.defaultInput
                enabled: !analyzer.running
            }
            HintLabel { text: "Speaker"; tip: "Where the ping chirp and the test tone are played. Use the Mac speakers or any connected output." }
            ComboBox {
                id: outputBox
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Output device for the ping chirp and the test tone."
                Layout.preferredWidth: 220
                model: analyzer.outputDevices
                currentIndex: analyzer.defaultOutput
                enabled: !analyzer.running
            }
            Button {
                text: "Refresh"
                enabled: !analyzer.running
                onClicked: analyzer.refreshDevices()
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Re-scan audio devices, e.g. after the iPhone appears."
            }
            Button {
                text: analyzer.running ? "Stop" : "Start"
                highlighted: !analyzer.running
                onClicked: analyzer.running ? analyzer.stop() : analyzer.start(inputBox.currentIndex, outputBox.currentIndex)
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Start or stop listening to the microphone. Everything else needs this running."
            }
            Item { Layout.fillWidth: true }
            Button {
                text: analyzer.recording ? "■ Stop  " + analyzer.recordSeconds.toFixed(1) + " s" : "● Record WAV"
                enabled: analyzer.running
                palette.button: analyzer.recording ? win.rec : "#1c2633"
                onClicked: analyzer.recording ? analyzer.stopRecording() : analyzer.startRecording()
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Record the raw mic signal to a 32-bit float WAV in ~/Music/SoundScope for offline analysis."
            }
            Button {
                text: analyzer.frozen ? "Resume" : "Freeze"
                enabled: analyzer.running
                onClicked: analyzer.frozen = !analyzer.frozen
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Freeze the plots so you can inspect them. Audio keeps being captured."
            }
            Button {
                text: "Open folder"; onClicked: analyzer.openSaveFolder()
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                ToolTip.text: "Open ~/Music/SoundScope in Finder (recordings and saved pings)."
            }
            Button {
                text: "Help"
                onClicked: { helpPopup.section = 0; helpPopup.open() }
                ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.text: "How SoundScope works and what every control does"
            }
        }
        Label {
            Layout.fillWidth: true
            text: analyzer.status
            color: win.dim
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            visible: !analyzer.running
            color: win.accent
            wrapMode: Text.WordWrap
            text: "Getting started: 1) pick your Mic (the iPhone if you want it), 2) press Start, 3) whistle or play a sound and watch the spectrum. Then try Ping to measure echoes. Hover any control for a hint, or press Help / ? for the full explanation."
        }

        // ---- spectrum ----
        Panel {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 3
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6
                RowLayout {
                    Caption { text: "Spectrum · dBFS (hover for cursor)" }
                    HelpBtn { section: 1 }
                    Label { color: win.dim; font.pixelSize: 11; text: "how loud each frequency is right now · left = low pitch, right = high" }
                    Item { Layout.fillWidth: true }
                    Mono { text: analyzer.peakText }
                }
                SpectrumView {
                    source: analyzer
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
                RowLayout {
                    spacing: 14
                    HintLabel { text: "FFT"; tip: "FFT size = how many samples are analysed at once. Bigger = finer frequency detail (smaller Δf) but slower reaction (longer window). 8192 at 48 kHz ≈ 5.9 Hz resolution, 171 ms window." }
                    ComboBox {
                        model: [1024, 2048, 4096, 8192, 16384, 32768]
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Bigger FFT = finer frequency resolution, slower response."
                        currentIndex: 3
                        onActivated: analyzer.fftSize = model[currentIndex]
                    }
                    HintLabel { text: "Axis"; tip: "Log spreads frequencies like a piano keyboard (good for music/voice). Linear gives equal space per Hz (good for looking at 15–24 kHz ultrasound)." }
                    ComboBox {
                        model: ["Log", "Linear"]
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Frequency axis scale."
                        onActivated: analyzer.logAxis = (currentIndex === 0)
                    }
                    HintLabel { text: "Floor"; tip: "Bottom of the dB scale. 0 dBFS is the loudest the input can represent; lower numbers are quieter. Raise the floor to zoom in on loud content." }
                    ComboBox {
                        model: [-160, -140, -120, -100, -80]
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Lowest dB level shown."
                        currentIndex: 1
                        onActivated: analyzer.floorDb = model[currentIndex]
                    }
                    HintLabel { text: "Smooth"; tip: "Averages successive spectra. More smoothing = calmer, less noisy curve but slower to react." }
                    Slider {
                        from: 0; to: 0.97; value: 0.6
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Amount of averaging between frames (0 = none)."
                        Layout.preferredWidth: 140
                        onMoved: analyzer.smoothing = value
                    }
                    CheckBox {
                        text: "Peak hold"
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Keep the highest level reached at each frequency (thin line). Toggle to reset it."
                        onToggled: { analyzer.peakHold = checked; analyzer.resetHold() }
                    }
                    Item { Layout.fillWidth: true }
                    Mono {
                        color: win.dim
                        font.pixelSize: 12
                        text: analyzer.running
                              ? (analyzer.sampleRate / 1000).toFixed(1) + " kHz · Δf " + (analyzer.sampleRate / analyzer.fftSize).toFixed(1)
                                + " Hz · window " + (1000 * analyzer.fftSize / analyzer.sampleRate).toFixed(0) + " ms"
                              : ""
                    }
                }
            }
        }

        // ---- spectrogram ----
        Panel {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 2
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6
                RowLayout {
                    Caption { text: "Spectrogram" }
                    HelpBtn { section: 2 }
                    Label { color: win.dim; font.pixelSize: 11; text: "spectrum history scrolling in time · bright = loud · bottom = low frequency, top = Nyquist" }
                }
                SpectrogramView {
                    source: analyzer
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
            }
        }

        // ---- ping ----
        Panel {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 2.4
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6
                RowLayout {
                    Caption { text: "Chirp ping · echo profile" }
                    HelpBtn { section: 3 }
                    Item { Layout.fillWidth: true }
                    Mono { text: analyzer.hasPing ? analyzer.pingText : "–" }
                }
                RowLayout {
                    spacing: 10
                    HintLabel { text: "f0 Hz"; tip: "Start frequency of the chirp (also the frequency of the test tone)." }
                    SpinBox { id: f0; from: 20; to: 96000; stepSize: 100; value: 2000; editable: true }
                    HintLabel { text: "f1 Hz"; tip: "End frequency of the chirp. Bandwidth |f1−f0| sets range resolution: c/(2·B), about 1 cm for 2–20 kHz. Must stay below half the sample rate." }
                    SpinBox { id: f1; from: 20; to: 96000; stepSize: 100; value: 20000; editable: true }
                    HintLabel { text: "ms"; tip: "Chirp length. Longer chirps carry more energy (better signal-to-noise, see weaker echoes) without hurting resolution, but the direct sound lasts longer." }
                    SpinBox { id: dur; from: 1; to: 2000; value: 20; editable: true }
                    HintLabel { text: "range m"; tip: "How far beyond the direct path to look for echoes, in metres (one-way). The app listens long enough for sound to go there and back." }
                    SpinBox { id: range; from: 1; to: 60; value: 6; editable: true }
                    ComboBox {
                        model: ["Preset…", "Audible 2–20 kHz", "Near-ultrasonic 17–22 kHz", "Low 0.3–6 kHz"]
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Ready-made chirp settings. Near-ultrasonic is almost inaudible but needs a mic/speaker that handle 17–22 kHz."
                        onActivated: {
                            if (currentIndex === 1) { f0.value = 2000; f1.value = 20000; dur.value = 20 }
                            if (currentIndex === 2) { f0.value = 17000; f1.value = 22000; dur.value = 40 }
                            if (currentIndex === 3) { f0.value = 300; f1.value = 6000; dur.value = 50 }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
                RowLayout {
                    spacing: 8
                    Button {
                        text: "Ping"
                        enabled: analyzer.running
                        highlighted: true
                        onClicked: analyzer.ping(f0.value, f1.value, dur.value, range.value)
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Play one chirp, record the result and plot the echo profile below."
                    }
                    Button {
                        text: analyzer.autoPing ? "Stop auto" : "Auto ping"
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Ping repeatedly so you can move objects or yourself and watch echoes change."
                        enabled: analyzer.running
                        onClicked: {
                            if (!analyzer.autoPing) analyzer.ping(f0.value, f1.value, dur.value, range.value)
                            analyzer.autoPing = !analyzer.autoPing
                        }
                    }
                    Button {
                        text: analyzer.toneOn ? "Stop tone" : "Tone at f0"
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Play a steady sine at f0 on the speaker. Useful to test whether the mic hears a given frequency. Turn it off before pinging."
                        enabled: analyzer.running
                        onClicked: analyzer.setTone(!analyzer.toneOn, f0.value)
                    }
                    Button {
                        text: "Save last ping"
                        ToolTip.visible: hovered; ToolTip.delay: 450; ToolTip.timeout: 15000
                        ToolTip.text: "Save a stereo WAV (left = mic, right = reference chirp) for tools/analyze.py."
                        enabled: analyzer.hasPing
                        onClicked: analyzer.savePing()
                    }
                    Label {
                        Layout.fillWidth: true
                        color: win.dim
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        text: "Plays a chirp f0→f1 and cross-correlates the mic signal with it (matched filter). Each sharp peak is a copy of the chirp arriving at a different time. 0 m = direct speaker→mic path; peaks to the right are reflections, placed at distance c·Δt/2 (c ≈ 343 m/s). Labelled peaks are ≥10 dB above the noise."
                    }
                }
                EchoView {
                    source: analyzer
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
            }
        }
    }

    // ---- help window ----
    Popup {
        id: helpPopup
        property int section: 0
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(win.width - 60, 860)
        height: win.height - 80
        modal: true
        focus: true
        padding: 14
        onOpened: tabs.currentIndex = section
        background: Rectangle { color: "#121821"; border.color: win.accent; radius: 10 }
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Label { text: "SoundScope help"; font.pixelSize: 18; font.bold: true; color: win.accent }
                Item { Layout.fillWidth: true }
                Button { text: "Close"; onClicked: helpPopup.close() }
            }
            TabBar {
                id: tabs
                Layout.fillWidth: true
                TabButton { text: "Overview" }
                TabButton { text: "Spectrum" }
                TabButton { text: "Spectrogram" }
                TabButton { text: "Ping / echoes" }
                TabButton { text: "iPhone & tips" }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: tabs.currentIndex
                ScrollView {
                    clip: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        padding: 4
                        wrapMode: Text.WordWrap
                        textFormat: Text.RichText
                        color: "#d9e3ee"
                        font.pixelSize: 14
                        lineHeight: 1.15
                        text: "<h2>What SoundScope does</h2> <p>SoundScope listens to a microphone and shows you <b>which frequencies</b> are in the sound, live. It can also act like a tiny <b>sonar</b>: it plays a short sweep (a <i>chirp</i>) from a speaker, listens for the copies that bounce back off walls and objects, and turns their arrival times into <b>distances</b>. That echo measurement is the building block for trying to \"see\" objects (and, with enough work, behind thin walls) using sound.</p> <h3>Getting started</h3> <ol> <li>Choose the <b>Mic</b> at the top. Your iPhone appears as \"…iPhone Microphone\" when it is nearby; press <b>Refresh</b> if not.</li> <li>Press <b>Start</b>. The status line shows the real sample rate.</li> <li>Whistle, talk or play music: a peak moves in the <b>Spectrum</b>, and a bright trace scrolls in the <b>Spectrogram</b>.</li> <li>Choose a <b>Speaker</b>, then press <b>Ping</b> in the bottom panel to measure echoes.</li> </ol> <h3>How it works inside</h3> <p>Audio arrives as a stream of numbers (samples), e.g. 48,000 per second. Every few milliseconds the app takes the latest block of samples, multiplies it by a smooth <i>Hann window</i> (to avoid false frequencies from the cut edges) and runs a <b>Fast Fourier Transform (FFT)</b>. The FFT rewrites the block as a sum of sine waves and tells you how strong each one is. That list of strengths is the spectrum.</p> <p>The highest frequency you can measure is <b>half the sample rate</b> (the <i>Nyquist</i> frequency): 24 kHz at 48 kHz. Human hearing stops around 16–20 kHz, so 17–24 kHz is \"near-ultrasonic\": inaudible to most adults but still usable by ordinary speakers and mics.</p> <p>The signal processing is written in plain C (core/), the window in Qt/QML. Hover over any control for a short hint, or use the ? buttons next to each panel.</p>"
                    }
                }
                ScrollView {
                    clip: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        padding: 4
                        wrapMode: Text.WordWrap
                        textFormat: Text.RichText
                        color: "#d9e3ee"
                        font.pixelSize: 14
                        lineHeight: 1.15
                        text: "<h2>Spectrum</h2> <p>The top plot shows how loud each frequency is <b>right now</b>. The horizontal axis is frequency (Hz); the vertical axis is level in <b>dBFS</b> (decibels relative to full scale). 0 dBFS is the loudest the input can carry; −20 dB is 10× smaller in amplitude, −40 dB 100× smaller, and so on. Hover the plot for a cursor that reads out frequency and level. The text at the top right names the strongest peak.</p> <h3>Controls</h3> <ul> <li><b>FFT</b>: how many samples go into one analysis. Bigger means finer frequency resolution (Δf = sample rate ÷ FFT size) but a longer window, so the display reacts more slowly. The numbers at the bottom right show Δf and window length.</li> <li><b>Axis</b>: <i>Log</i> gives each octave the same width, like a piano, which suits voice and music. <i>Linear</i> gives each Hz the same width, which suits looking closely at 15–24 kHz.</li> <li><b>Floor</b>: the quietest level drawn. Raise it to zoom in on loud content.</li> <li><b>Smooth</b>: averages successive spectra to calm down noise.</li> <li><b>Peak hold</b>: keeps the maximum level seen at each frequency, useful to catch short sounds. Toggle it off and on to reset.</li> </ul> <p><b>Try it:</b> press <b>Tone at f0</b> in the Ping panel with f0 = 1000 Hz and you will see a sharp spike at 1 kHz. Move f0 up to 18–20 kHz to check whether your mic still hears it.</p>"
                    }
                }
                ScrollView {
                    clip: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        padding: 4
                        wrapMode: Text.WordWrap
                        textFormat: Text.RichText
                        color: "#d9e3ee"
                        font.pixelSize: 14
                        lineHeight: 1.15
                        text: "<h2>Spectrogram</h2> <p>The spectrogram is the spectrum <b>over time</b>. Each new spectrum is drawn as one thin column of colour and the picture scrolls, so time runs left to right. Height is frequency (bottom = 0 Hz, top = Nyquist) and colour is loudness (dark = quiet, bright = loud).</p> <ul> <li>A steady tone is a <b>horizontal line</b>.</li> <li>A whistle that rises in pitch is a <b>rising curve</b>.</li> <li>A clap or click is a <b>vertical stripe</b>, because it contains all frequencies at once.</li> <li>A chirp ping is a short <b>diagonal stroke</b> from f0 to f1.</li> </ul> <p>Use it to see whether the mic is passing high frequencies, whether there is background noise (a constant hum line, e.g. 50/60 Hz mains or fan noise), and whether the iPhone link is cutting out (gaps).</p>"
                    }
                }
                ScrollView {
                    clip: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        padding: 4
                        wrapMode: Text.WordWrap
                        textFormat: Text.RichText
                        color: "#d9e3ee"
                        font.pixelSize: 14
                        lineHeight: 1.15
                        text: "<h2>Chirp ping and echo profile</h2> <p>This is the sonar. Press <b>Ping</b> and the app:</p> <ol> <li>plays a <b>chirp</b> on the speaker: a tone that sweeps from <b>f0</b> to <b>f1</b> over the chosen number of <b>ms</b>;</li> <li>records the mic during and after it (long enough for sound to travel to the chosen <b>range</b> and back, plus extra for iPhone delay);</li> <li><b>cross-correlates</b> the recording with the chirp it sent (a <i>matched filter</i>). This slides the known chirp along the recording and measures how well they line up at each delay. Wherever a copy of the chirp arrives (directly, or after bouncing off something) the result has a sharp <b>peak</b>, even if the echo is buried in noise;</li> <li>converts delay to distance and draws the <b>echo profile</b>.</li> </ol> <h3>Reading the plot</h3> <p><b>0 m</b> is the strongest early peak: sound going straight from speaker to mic. This is used as the time reference, so latency from Continuity or audio buffers does not matter. Peaks to the right are reflections. A peak at <i>d</i> metres means the sound travelled about 2·<i>d</i> metres further than the direct path (there and back), using d = c·Δt/2 with c ≈ 343 m/s. Peaks at least 10 dB above the noise floor are labelled with their distance. The readout at the top right shows the direct-path delay in ms and the detected echoes.</p> <h3>Choosing settings</h3> <ul> <li><b>Bandwidth</b> (f1 − f0) sets sharpness: resolution ≈ c / (2·bandwidth). 2–20 kHz gives about 1 cm in theory; 17–22 kHz about 3.4 cm. Real rooms are blurrier.</li> <li><b>Length</b> (ms) sets sensitivity: a longer chirp puts more energy into the room so weaker echoes stand out, without hurting resolution.</li> <li><b>range m</b>: how far to look. Larger means a longer recording.</li> <li>Presets: <i>Audible 2–20 kHz</i> (best resolution, you will hear it), <i>Near-ultrasonic 17–22 kHz</i> (quiet to humans, needs a mic that passes those frequencies and a sample rate of at least 48 kHz), <i>Low 0.3–6 kHz</i> (passes through and around obstacles better, coarser).</li> </ul> <h3>Towards seeing through walls</h3> <p>Sound reflects strongly at any change of material (air → plasterboard → air → stud). A thin wall gives a peak at the wall's distance, and anything behind it that reflects enough gives later, weaker peaks. Lower frequencies get through walls better; higher frequencies give finer detail, so it is a trade-off. Try: ping a bare wall, then put an object behind it (or move one) and compare the profiles. <b>Auto ping</b> repeats so you can watch peaks move. Keep the speaker and mic still between pings, and turn off <b>Tone</b> while pinging, because it raises the noise floor.</p> <p><b>Save last ping</b> writes a stereo WAV (left = mic, right = the chirp sent) that tools/analyze.py can process further, e.g. time-gating to keep only reflections from 0.8–1.6 m.</p>"
                    }
                }
                ScrollView {
                    clip: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        padding: 4
                        wrapMode: Text.WordWrap
                        textFormat: Text.RichText
                        color: "#d9e3ee"
                        font.pixelSize: 14
                        lineHeight: 1.15
                        text: "<h2>Using the iPhone microphone</h2> <ol> <li>Mac and iPhone signed in to the same Apple ID, with Wi-Fi and Bluetooth on, iPhone close by and unlocked.</li> <li>Press <b>Refresh</b>, choose \"…iPhone Microphone\" under <b>Mic</b>, press <b>Start</b>.</li> </ol> <p>Check three things early, because they decide whether the iPhone is good enough for ultrasonic tests:</p> <ul> <li><b>Sample rate</b> (status line). Below 44.1 kHz, frequencies above about 20 kHz are impossible; the app warns you.</li> <li><b>Voice processing</b>. Continuity can apply call-style noise suppression that removes steady tones and quiet sounds. Play <b>Tone at f0</b> at 18 kHz and compare the iPhone mic with the Mac's built-in mic.</li> <li><b>Latency</b>, often 50–200 ms. The ping measures relative to the direct path, so it still works, and the readout shows the delay.</li> </ul> <h3>Files</h3> <p><b>Record WAV</b> and <b>Save last ping</b> write to ~/Music/SoundScope (press <b>Open folder</b>). Files are 32-bit float WAV, so nothing is lost to rounding.</p> <h3>Troubleshooting</h3> <ul> <li>Flat line at the bottom: microphone permission denied. Enable SoundScope in System Settings › Privacy &amp; Security › Microphone, then restart the app.</li> <li>Ping shows no clear 0 m peak: speaker too quiet, wrong speaker chosen, or the mic cannot hear f0–f1. Try the Audible preset and turn the volume up.</li> <li>Device list locked: press Stop first.</li> </ul>"
                    }
                }
            }
        }
    }
    Shortcut { sequences: [StandardKey.HelpContents, "F1"]; onActivated: { helpPopup.section = 0; helpPopup.open() } }
}
