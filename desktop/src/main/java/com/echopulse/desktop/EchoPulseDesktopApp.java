package com.echopulse.desktop;

import com.echopulse.desktop.DesktopScopePanels.CardiacIqPanel;
import com.echopulse.desktop.DesktopScopePanels.ImpulseResponsePanel;
import com.echopulse.desktop.DesktopScopePanels.RrSeriesPanel;
import com.echopulse.desktop.DesktopScopePanels.SimpleWavePanel;
import com.echopulse.desktop.DesktopSonarModels.FmcwBandPreset;
import com.echopulse.desktop.DesktopSonarModels.SonarConfig;
import com.echopulse.desktop.DesktopSonarModels.VitalTelemetry;

import javax.swing.BorderFactory;
import javax.swing.Box;
import javax.swing.BoxLayout;
import javax.swing.JButton;
import javax.swing.JCheckBox;
import javax.swing.JComboBox;
import javax.swing.JFrame;
import javax.swing.JLabel;
import javax.swing.JPanel;
import javax.swing.JProgressBar;
import javax.swing.JSlider;
import javax.swing.JTabbedPane;
import javax.swing.SwingUtilities;
import javax.swing.UIManager;
import java.awt.BorderLayout;
import java.awt.Color;
import java.awt.Dimension;
import java.awt.FlowLayout;
import java.awt.Font;
import java.awt.GridLayout;
import java.awt.event.WindowAdapter;
import java.awt.event.WindowEvent;
import java.util.Locale;

/**
 * EchoPulse Desktop (Windows / macOS / Linux) active ultrasonic sonar heart-rhythm
 * and breathing monitor implementing Wang et al. (Communications Biology, 2021)
 * with smooth click-free Cosine-FM ultrasonic transmission.
 */
public final class EchoPulseDesktopApp extends JFrame {

    private static final Color BG_ROOT = new Color(0x07131F);
    private static final Color BG_PANEL = new Color(0x0D1B2A);
    private static final Color BORDER = new Color(0x1E334A);
    private static final Color TEXT_MAIN = new Color(0xECF4FC);
    private static final Color TEXT_MUTED = new Color(0x8FA7BF);
    private static final Color CORAL = new Color(0xFF5A79);
    private static final Color CYAN = new Color(0x22E1FF);
    private static final Color TEAL = new Color(0x2EE59D);

    private final DesktopAudioTransceiver transceiver = new DesktopAudioTransceiver();

    private final JLabel statusLabel = new JLabel("Standby — Ready for 48 kHz Smooth Ultrasonic Sonar");
    private final JLabel hrValueLabel = new JLabel("--");
    private final JLabel hrSubLabel = new JLabel("R-R: -- ms  |  Analyzing");
    private final JLabel brValueLabel = new JLabel("--");
    private final JLabel brSubLabel = new JLabel("SDNN: -- ms  |  RMSSD: -- ms");
    private final JLabel snrLabel = new JLabel("Carrier SNR: -- dB   |   Beamformer SINR: -- dB   |   Mics: --");
    private final JProgressBar beamProgress = new JProgressBar(0, 100);

    private final JButton startStopBtn = new JButton("Start Smooth Sonar");
    private final JButton retrainBtn = new JButton("Retrain Beamformer (H)");

    private final JComboBox<FmcwBandPreset> bandCombo = new JComboBox<>(FmcwBandPreset.values());
    private final JComboBox<String> speakerCombo = new JComboBox<>();
    private final JComboBox<String> micCombo = new JComboBox<>();
    private final JSlider cutoffSlider = new JSlider(6, 15, 10);
    private final JLabel cutoffValLabel = new JLabel("1.0 m");
    private final JSlider gainSlider = new JSlider(15, 100, 35);
    private final JLabel gainValLabel = new JLabel("35%");
    private final JCheckBox stereoCheck = new JCheckBox("Prefer Stereo Dual-Mic Array", true);

    private final CardiacIqPanel cardiacPanel = new CardiacIqPanel();
    private final RrSeriesPanel rrPanel = new RrSeriesPanel();
    private final SimpleWavePanel breathPanel = new SimpleWavePanel(TEAL, "Chest Respiration Displacement (0.12 - 0.58 Hz)", false);
    private final ImpulseResponsePanel impulsePanel = new ImpulseResponsePanel();
    private final SimpleWavePanel spectrumPanel = new SimpleWavePanel(CYAN, "Ultrasonic Reflection Spectrum (16 - 23 kHz)", true);

    public EchoPulseDesktopApp() {
        super("EchoPulse Desktop — Active Ultrasonic Heart & Breathing Monitor");
        setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        setMinimumSize(new Dimension(1020, 680));
        setSize(1180, 760);
        setLocationRelativeTo(null);
        getContentPane().setBackground(BG_ROOT);
        setLayout(new BorderLayout(12, 12));

        populateAudioDevices();

        add(buildHeaderBar(), BorderLayout.NORTH);
        add(buildCenterContent(), BorderLayout.CENTER);
        add(buildControlSidebar(), BorderLayout.EAST);
        add(buildFooterBar(), BorderLayout.SOUTH);

        addWindowListener(new WindowAdapter() {
            @Override
            public void windowClosing(WindowEvent e) {
                transceiver.stop();
            }
        });
    }

    private void populateAudioDevices() {
        for (String out : DesktopAudioTransceiver.listOutputMixers()) speakerCombo.addItem(out);
        for (String in : DesktopAudioTransceiver.listInputMixers()) micCombo.addItem(in);
    }

    private JPanel buildHeaderBar() {
        JPanel header = new JPanel(new BorderLayout(12, 6));
        header.setBackground(BG_PANEL);
        header.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createMatteBorder(0, 0, 1, 0, BORDER),
                BorderFactory.createEmptyBorder(12, 16, 12, 16)
        ));

        JLabel title = new JLabel("EchoPulse Desktop");
        title.setForeground(TEXT_MAIN);
        title.setFont(new Font(Font.SANS_SERIF, Font.BOLD, 20));

        statusLabel.setForeground(CYAN);
        statusLabel.setFont(new Font(Font.SANS_SERIF, Font.PLAIN, 13));

        JPanel left = new JPanel();
        left.setOpaque(false);
        left.setLayout(new BoxLayout(left, BoxLayout.Y_AXIS));
        left.add(title);
        left.add(Box.createVerticalStrut(3));
        left.add(statusLabel);

        JPanel actions = new JPanel(new FlowLayout(FlowLayout.RIGHT, 10, 0));
        actions.setOpaque(false);

        stylePrimaryButton(startStopBtn, CYAN, BG_ROOT);
        styleSecondaryButton(retrainBtn);
        retrainBtn.setEnabled(false);

        startStopBtn.addActionListener(e -> toggleSonar());
        retrainBtn.addActionListener(e -> transceiver.recalibrateBeamformer());

        actions.add(retrainBtn);
        actions.add(startStopBtn);

        header.add(left, BorderLayout.WEST);
        header.add(actions, BorderLayout.EAST);
        return header;
    }

    private JPanel buildCenterContent() {
        JPanel center = new JPanel(new BorderLayout(12, 12));
        center.setOpaque(false);
        center.setBorder(BorderFactory.createEmptyBorder(0, 14, 0, 0));

        // Top vital cards row
        JPanel cards = new JPanel(new GridLayout(1, 2, 12, 0));
        cards.setOpaque(false);
        cards.add(buildVitalCard("HEART RHYTHM (BPM)", hrValueLabel, hrSubLabel, CORAL));
        cards.add(buildVitalCard("BREATHING (BrPM) & HRV", brValueLabel, brSubLabel, TEAL));

        // Tabbed live oscilloscopes
        JTabbedPane tabs = new JTabbedPane();
        tabs.setBackground(BG_PANEL);
        tabs.setForeground(TEXT_MAIN);
        tabs.addTab("I/Q Cardiac Beats", cardiacPanel);
        tabs.addTab("R-R Series (ms)", rrPanel);
        tabs.addTab("Respiration Wave", breathPanel);
        tabs.addTab("Echo Impulse (<2 m)", impulsePanel);
        tabs.addTab("Ultrasonic Spectrum", spectrumPanel);

        center.add(cards, BorderLayout.NORTH);
        center.add(tabs, BorderLayout.CENTER);
        return center;
    }

    private JPanel buildVitalCard(String heading, JLabel bigVal, JLabel subVal, Color accent) {
        JPanel card = new JPanel();
        card.setLayout(new BoxLayout(card, BoxLayout.Y_AXIS));
        card.setBackground(BG_PANEL);
        card.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createLineBorder(BORDER, 1),
                BorderFactory.createEmptyBorder(14, 16, 14, 16)
        ));

        JLabel title = new JLabel(heading);
        title.setForeground(TEXT_MUTED);
        title.setFont(new Font(Font.SANS_SERIF, Font.BOLD, 12));

        bigVal.setForeground(accent);
        bigVal.setFont(new Font(Font.MONOSPACED, Font.BOLD, 44));

        subVal.setForeground(TEXT_MAIN);
        subVal.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 12));

        card.add(title);
        card.add(Box.createVerticalStrut(4));
        card.add(bigVal);
        card.add(Box.createVerticalStrut(4));
        card.add(subVal);
        return card;
    }

    private JPanel buildControlSidebar() {
        JPanel side = new JPanel();
        side.setLayout(new BoxLayout(side, BoxLayout.Y_AXIS));
        side.setBackground(BG_PANEL);
        side.setPreferredSize(new Dimension(310, 0));
        side.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createMatteBorder(0, 1, 0, 0, BORDER),
                BorderFactory.createEmptyBorder(14, 14, 14, 14)
        ));

        side.add(sectionTitle("ACOUSTIC SETTINGS"));
        side.add(Box.createVerticalStrut(10));

        side.add(fieldLabel("Smooth Ultrasonic Sweep Band"));
        bandCombo.setMaximumSize(new Dimension(Integer.MAX_VALUE, 32));
        side.add(bandCombo);
        side.add(Box.createVerticalStrut(12));

        side.add(fieldLabel("Windows Speaker Output"));
        speakerCombo.setMaximumSize(new Dimension(Integer.MAX_VALUE, 32));
        side.add(speakerCombo);
        side.add(Box.createVerticalStrut(12));

        side.add(fieldLabel("Windows Microphone Input"));
        micCombo.setMaximumSize(new Dimension(Integer.MAX_VALUE, 32));
        side.add(micCombo);
        side.add(Box.createVerticalStrut(14));

        JPanel cutRow = new JPanel(new BorderLayout());
        cutRow.setOpaque(false);
        cutRow.setMaximumSize(new Dimension(Integer.MAX_VALUE, 20));
        cutRow.add(fieldLabel("Echo Cutoff (Eq. 5)"), BorderLayout.WEST);
        cutoffValLabel.setForeground(CYAN);
        cutRow.add(cutoffValLabel, BorderLayout.EAST);
        side.add(cutRow);
        cutoffSlider.setOpaque(false);
        cutoffSlider.addChangeListener(e -> cutoffValLabel.setText(String.format(Locale.US, "%.1f m", cutoffSlider.getValue() / 10.0)));
        side.add(cutoffSlider);
        side.add(Box.createVerticalStrut(10));

        JPanel gainRow = new JPanel(new BorderLayout());
        gainRow.setOpaque(false);
        gainRow.setMaximumSize(new Dimension(Integer.MAX_VALUE, 20));
        gainRow.add(fieldLabel("Smooth TX Level"), BorderLayout.WEST);
        gainValLabel.setForeground(CYAN);
        gainRow.add(gainValLabel, BorderLayout.EAST);
        side.add(gainRow);
        gainSlider.setOpaque(false);
        gainSlider.addChangeListener(e -> gainValLabel.setText(gainSlider.getValue() + "%"));
        side.add(gainSlider);
        side.add(Box.createVerticalStrut(10));

        stereoCheck.setOpaque(false);
        stereoCheck.setForeground(TEXT_MAIN);
        side.add(stereoCheck);
        side.add(Box.createVerticalStrut(16));

        side.add(sectionTitle("BEAMFORMER CONVERGENCE"));
        side.add(Box.createVerticalStrut(6));
        beamProgress.setStringPainted(true);
        beamProgress.setMaximumSize(new Dimension(Integer.MAX_VALUE, 22));
        side.add(beamProgress);
        side.add(Box.createVerticalStrut(14));

        JLabel guide = new JLabel(
                "<html><body style='width:255px; color:#8FA7BF; font-size:11px;'>"
                        + "<b>Placement Guide (Wang et al., 2021):</b><br/>"
                        + "Sit 40-60 cm directly in front of your laptop/desktop speakers and microphone in a quiet room. "
                        + "Stay still for ~6 s while the Max-SINR beamformer locks onto your chest reflections.<br/><br/>"
                        + "<i>Experimental wellness tool — not a medical device.</i>"
                        + "</body></html>"
        );
        side.add(guide);
        side.add(Box.createVerticalGlue());
        return side;
    }

    private JPanel buildFooterBar() {
        JPanel footer = new JPanel(new BorderLayout());
        footer.setBackground(BG_PANEL);
        footer.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createMatteBorder(1, 0, 0, 0, BORDER),
                BorderFactory.createEmptyBorder(8, 16, 8, 16)
        ));
        snrLabel.setForeground(TEXT_MUTED);
        snrLabel.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 12));
        footer.add(snrLabel, BorderLayout.WEST);
        return footer;
    }

    private void toggleSonar() {
        if (transceiver.isRunning()) {
            transceiver.stop();
            startStopBtn.setText("Start Smooth Sonar");
            stylePrimaryButton(startStopBtn, CYAN, BG_ROOT);
            retrainBtn.setEnabled(false);
            statusLabel.setText("Standby");
            beamProgress.setValue(0);
        } else {
            SonarConfig cfg = new SonarConfig(
                    (FmcwBandPreset) bandCombo.getSelectedItem(),
                    cutoffSlider.getValue() / 10.0f,
                    gainSlider.getValue() / 100.0f,
                    stereoCheck.isSelected(),
                    (String) speakerCombo.getSelectedItem(),
                    (String) micCombo.getSelectedItem()
            );
            startStopBtn.setText("Stop Sonar");
            stylePrimaryButton(startStopBtn, CORAL, Color.WHITE);
            retrainBtn.setEnabled(true);
            transceiver.start(cfg, telemetry -> SwingUtilities.invokeLater(() -> applyTelemetry(telemetry, cfg)));
        }
    }

    private void applyTelemetry(VitalTelemetry t, SonarConfig cfg) {
        if (t.errorMessage != null) {
            statusLabel.setText("Error: " + t.errorMessage);
            startStopBtn.setText("Start Smooth Sonar");
            stylePrimaryButton(startStopBtn, CYAN, BG_ROOT);
            retrainBtn.setEnabled(false);
            return;
        }
        statusLabel.setText(t.lockState.label + "  (" + t.elapsedSeconds + " s)");
        hrValueLabel.setText(t.heartRateBpm != null ? String.valueOf(t.heartRateBpm) : "--");
        String rrTxt = (t.meanRrIntervalMs != null) ? (t.meanRrIntervalMs + " ms") : "-- ms";
        hrSubLabel.setText("Mean R-R: " + rrTxt + "  |  " + t.rhythmRegularity.label + "  |  Beats: " + t.detectedBeatCount);

        brValueLabel.setText(t.breathingRateBrpm != null ? String.format(Locale.US, "%.1f", t.breathingRateBrpm) : "--");
        String sdnnTxt = (t.sdnnMs != null) ? (t.sdnnMs + " ms") : "--";
        String rmssdTxt = (t.rmssdMs != null) ? (t.rmssdMs + " ms") : "--";
        brSubLabel.setText("SDNN: " + sdnnTxt + "  |  RMSSD: " + rmssdTxt + "  |  " + t.breathPhase);

        beamProgress.setValue(Math.round(t.beamformerProgress * 100f));
        beamProgress.setString(t.beamformerTrained
                ? String.format(Locale.US, "Locked (SINR %.1f dB, %d iters)", t.beamformerSinrDb, t.beamformerIterations)
                : String.format(Locale.US, "Calibrating %d%%", Math.round(t.beamformerProgress * 100f)));

        snrLabel.setText(String.format(
                Locale.US,
                "Carrier SNR: %.1f dB   |   Beamformer SINR: %.1f dB   |   Mics: %d ch @ 48 kHz   |   Band: %s",
                t.carrierSnrDb, t.beamformerSinrDb, t.activeMicChannels, cfg.bandPreset.displayLabel
        ));

        cardiacPanel.updateData(t.cardiacInPhaseWave, t.cardiacQuadratureWave, t.beatSegmentFractions);
        rrPanel.updateData(t.rrIntervalsMs);
        breathPanel.updateWave(t.respirationWave, 0f, 0f);
        impulsePanel.updateData(t.impulseResponseProfile, t.impulseMaxDistanceMeters, cfg.echoRangeCutoffMeters);

        float span = DesktopUltrasonicEngine.SPECTRUM_MAX_HZ - DesktopUltrasonicEngine.SPECTRUM_MIN_HZ;
        float bStart = (cfg.startFreqHz() - DesktopUltrasonicEngine.SPECTRUM_MIN_HZ) / span;
        float bEnd = (cfg.endFreqHz() - DesktopUltrasonicEngine.SPECTRUM_MIN_HZ) / span;
        spectrumPanel.updateWave(t.ultrasonicSpectrumDb, bStart, bEnd);
    }

    private static JLabel sectionTitle(String text) {
        JLabel l = new JLabel(text);
        l.setForeground(CYAN);
        l.setFont(new Font(Font.SANS_SERIF, Font.BOLD, 12));
        return l;
    }

    private static JLabel fieldLabel(String text) {
        JLabel l = new JLabel(text);
        l.setForeground(TEXT_MAIN);
        l.setFont(new Font(Font.SANS_SERIF, Font.PLAIN, 12));
        return l;
    }

    private static void stylePrimaryButton(JButton b, Color bg, Color fg) {
        b.setBackground(bg);
        b.setForeground(fg);
        b.setFocusPainted(false);
        b.setFont(new Font(Font.SANS_SERIF, Font.BOLD, 13));
        b.setBorder(BorderFactory.createEmptyBorder(8, 16, 8, 16));
    }

    private static void styleSecondaryButton(JButton b) {
        b.setBackground(new Color(0x162A40));
        b.setForeground(TEXT_MAIN);
        b.setFocusPainted(false);
        b.setFont(new Font(Font.SANS_SERIF, Font.PLAIN, 12));
        b.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createLineBorder(BORDER, 1),
                BorderFactory.createEmptyBorder(7, 12, 7, 12)
        ));
    }

    public static void main(String[] args) {
        try {
            UIManager.setLookAndFeel(UIManager.getCrossPlatformLookAndFeelClassName());
        } catch (Exception ignored) {
        }
        SwingUtilities.invokeLater(() -> new EchoPulseDesktopApp().setVisible(true));
    }
}
