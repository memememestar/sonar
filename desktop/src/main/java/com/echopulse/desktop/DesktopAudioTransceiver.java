package com.echopulse.desktop;

import com.echopulse.desktop.DesktopSonarModels.SonarConfig;
import com.echopulse.desktop.DesktopSonarModels.VitalTelemetry;

import javax.sound.sampled.AudioFormat;
import javax.sound.sampled.AudioSystem;
import javax.sound.sampled.DataLine;
import javax.sound.sampled.Line;
import javax.sound.sampled.Mixer;
import javax.sound.sampled.SourceDataLine;
import javax.sound.sampled.TargetDataLine;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

/**
 * Full-duplex 48 kHz Windows/macOS/Linux audio transceiver using javax.sound.sampled.
 * Emits the C-infinity smooth Cosine-FM ultrasonic sweep with 150 ms cosine fade-in/out
 * and clean headroom while capturing Stereo (or Mono fallback) microphone reflections.
 */
public final class DesktopAudioTransceiver {

    private final DesktopUltrasonicEngine engine = new DesktopUltrasonicEngine(DesktopUltrasonicEngine.SAMPLE_RATE_HZ);
    private volatile boolean running = false;
    private Thread txThread;
    private Thread rxThread;
    private volatile SourceDataLine activeOutLine;
    private volatile TargetDataLine activeInLine;

    public boolean isRunning() {
        return running;
    }

    public void recalibrateBeamformer() {
        if (running) {
            engine.triggerBeamformerRecalibration();
        }
    }

    public static List<String> listOutputMixers() {
        List<String> names = new ArrayList<>();
        names.add("System Default Speaker");
        AudioFormat fmt = new AudioFormat(DesktopUltrasonicEngine.SAMPLE_RATE_HZ, 16, 1, true, false);
        Line.Info info = new DataLine.Info(SourceDataLine.class, fmt);
        for (Mixer.Info mi : AudioSystem.getMixerInfo()) {
            try {
                Mixer m = AudioSystem.getMixer(mi);
                if (m.isLineSupported(info)) {
                    names.add(mi.getName());
                }
            } catch (Exception ignored) {
            }
        }
        return names;
    }

    public static List<String> listInputMixers() {
        List<String> names = new ArrayList<>();
        names.add("System Default Microphone");
        AudioFormat mono = new AudioFormat(DesktopUltrasonicEngine.SAMPLE_RATE_HZ, 16, 1, true, false);
        AudioFormat stereo = new AudioFormat(DesktopUltrasonicEngine.SAMPLE_RATE_HZ, 16, 2, true, false);
        Line.Info monoInfo = new DataLine.Info(TargetDataLine.class, mono);
        Line.Info stereoInfo = new DataLine.Info(TargetDataLine.class, stereo);
        for (Mixer.Info mi : AudioSystem.getMixerInfo()) {
            try {
                Mixer m = AudioSystem.getMixer(mi);
                if (m.isLineSupported(stereoInfo) || m.isLineSupported(monoInfo)) {
                    names.add(mi.getName());
                }
            } catch (Exception ignored) {
            }
        }
        return names;
    }

    public synchronized void start(SonarConfig config, Consumer<VitalTelemetry> listener) {
        stop();
        running = true;

        try {
            AudioFormat txFmt = new AudioFormat(DesktopUltrasonicEngine.SAMPLE_RATE_HZ, 16, 1, true, false);
            SourceDataLine outLine = openOutputLine(config.outputMixerName, txFmt);
            if (outLine == null) {
                running = false;
                listener.accept(VitalTelemetry.idle("No 48 kHz speaker output device available."));
                return;
            }

            InputOpenResult inRes = openInputLine(config.inputMixerName, config.preferStereoMics);
            if (inRes == null) {
                outLine.close();
                running = false;
                listener.accept(VitalTelemetry.idle("No 48 kHz microphone input device available."));
                return;
            }

            activeOutLine = outLine;
            activeInLine = inRes.line;
            engine.reset(config, inRes.channels);

            txThread = new Thread(() -> runTxLoop(outLine, config), "EchoPulse-TX");
            txThread.setPriority(Thread.MAX_PRIORITY);
            txThread.setDaemon(true);

            rxThread = new Thread(() -> runRxLoop(inRes.line, inRes.channels, listener), "EchoPulse-RX");
            rxThread.setPriority(Thread.MAX_PRIORITY);
            rxThread.setDaemon(true);

            txThread.start();
            rxThread.start();
        } catch (Exception e) {
            running = false;
            listener.accept(VitalTelemetry.idle("Audio initialization failed: " + e.getMessage()));
        }
    }

    public synchronized void stop() {
        running = false;
        SourceDataLine out = activeOutLine;
        TargetDataLine in = activeInLine;
        activeOutLine = null;
        activeInLine = null;
        if (in != null) {
            try { in.stop(); in.close(); } catch (Exception ignored) {}
        }
        if (out != null) {
            try { out.stop(); out.flush(); out.close(); } catch (Exception ignored) {}
        }
        if (txThread != null) { txThread.interrupt(); txThread = null; }
        if (rxThread != null) { rxThread.interrupt(); rxThread = null; }
    }

    private void runTxLoop(SourceDataLine line, SonarConfig config) {
        int chirpLen = DesktopUltrasonicEngine.CHIRP_SAMPLES;
        double[] unit = DesktopUltrasonicEngine.generateSmoothFmcwPeriod(
                config.startFreqHz(), config.bandPreset.bandwidthHz, DesktopUltrasonicEngine.SAMPLE_RATE_HZ, chirpLen);
        double maxAmp = 18_000.0 * config.transmitGain;

        int batchPeriods = 4; // 200 ms per write -> zero underrun crackles
        byte[] steadyBytes = new byte[chirpLen * batchPeriods * 2];
        for (int p = 0; p < batchPeriods; p++) {
            for (int n = 0; n < chirpLen; n++) {
                short s = (short) Math.max(-32767, Math.min(32767, (int) (unit[n] * maxAmp)));
                int byteIdx = (p * chirpLen + n) * 2;
                steadyBytes[byteIdx] = (byte) (s & 0xFF);
                steadyBytes[byteIdx + 1] = (byte) ((s >> 8) & 0xFF);
            }
        }

        int rampSamples = chirpLen * 3; // 150 ms smooth cosine fade-in / fade-out
        byte[] fadeInBytes = new byte[rampSamples * 2];
        byte[] fadeOutBytes = new byte[rampSamples * 2];
        for (int i = 0; i < rampSamples; i++) {
            double x = unit[i % chirpLen];
            double envIn = 0.5 * (1.0 - Math.cos(Math.PI * i / rampSamples));
            double envOut = 0.5 * (1.0 + Math.cos(Math.PI * i / rampSamples));
            short sIn = (short) Math.max(-32767, Math.min(32767, (int) (x * maxAmp * envIn)));
            short sOut = (short) Math.max(-32767, Math.min(32767, (int) (x * maxAmp * envOut)));
            fadeInBytes[i * 2] = (byte) (sIn & 0xFF);
            fadeInBytes[i * 2 + 1] = (byte) ((sIn >> 8) & 0xFF);
            fadeOutBytes[i * 2] = (byte) (sOut & 0xFF);
            fadeOutBytes[i * 2 + 1] = (byte) ((sOut >> 8) & 0xFF);
        }

        try {
            line.start();
            line.write(fadeInBytes, 0, fadeInBytes.length);
            while (running && line.isOpen()) {
                line.write(steadyBytes, 0, steadyBytes.length);
            }
            if (line.isOpen()) {
                line.write(fadeOutBytes, 0, fadeOutBytes.length);
                line.drain();
            }
        } catch (Exception ignored) {
        } finally {
            try { line.stop(); line.close(); } catch (Exception ignored) {}
        }
    }

    private void runRxLoop(TargetDataLine line, int channels, Consumer<VitalTelemetry> listener) {
        int framesPerRead = DesktopUltrasonicEngine.HOP_SAMPLES * 4; // 40 ms
        int bytesPerRead = framesPerRead * channels * 2;
        byte[] raw = new byte[bytesPerRead];
        short[] pcm = new short[framesPerRead * channels];
        long lastUiEmitMs = 0L;

        try {
            line.start();
            while (running && line.isOpen()) {
                int read = line.read(raw, 0, raw.length);
                if (read > 0) {
                    int samples = read / 2;
                    for (int i = 0; i < samples; i++) {
                        int lo = raw[i * 2] & 0xFF;
                        int hi = raw[i * 2 + 1];
                        pcm[i] = (short) ((hi << 8) | lo);
                    }
                    VitalTelemetry snap = engine.processAudioFrame(pcm, samples);
                    long now = System.currentTimeMillis();
                    if (now - lastUiEmitMs >= 65L) {
                        lastUiEmitMs = now;
                        listener.accept(snap);
                    }
                }
            }
        } catch (Exception e) {
            if (running) {
                running = false;
                listener.accept(VitalTelemetry.idle("Microphone capture interrupted: " + e.getMessage()));
            }
        } finally {
            try { line.stop(); line.close(); } catch (Exception ignored) {}
        }
    }

    private static SourceDataLine openOutputLine(String preferredMixer, AudioFormat fmt) throws Exception {
        DataLine.Info info = new DataLine.Info(SourceDataLine.class, fmt);
        SourceDataLine line = null;
        if (preferredMixer != null && !preferredMixer.startsWith("System Default")) {
            for (Mixer.Info mi : AudioSystem.getMixerInfo()) {
                if (mi.getName().equals(preferredMixer)) {
                    Mixer m = AudioSystem.getMixer(mi);
                    if (m.isLineSupported(info)) {
                        line = (SourceDataLine) m.getLine(info);
                        break;
                    }
                }
            }
        }
        if (line == null && AudioSystem.isLineSupported(info)) {
            line = (SourceDataLine) AudioSystem.getLine(info);
        }
        if (line != null) {
            // 300 ms hardware buffer for zero-glitch continuous output
            line.open(fmt, DesktopUltrasonicEngine.CHIRP_SAMPLES * 6 * 2);
        }
        return line;
    }

    private static final class InputOpenResult {
        final TargetDataLine line;
        final int channels;
        InputOpenResult(TargetDataLine line, int channels) {
            this.line = line;
            this.channels = channels;
        }
    }

    private static InputOpenResult openInputLine(String preferredMixer, boolean preferStereo) {
        int[] candidates = preferStereo ? new int[]{2, 1} : new int[]{1};
        for (int ch : candidates) {
            AudioFormat fmt = new AudioFormat(DesktopUltrasonicEngine.SAMPLE_RATE_HZ, 16, ch, true, false);
            DataLine.Info info = new DataLine.Info(TargetDataLine.class, fmt);
            try {
                TargetDataLine line = null;
                if (preferredMixer != null && !preferredMixer.startsWith("System Default")) {
                    for (Mixer.Info mi : AudioSystem.getMixerInfo()) {
                        if (mi.getName().equals(preferredMixer)) {
                            Mixer m = AudioSystem.getMixer(mi);
                            if (m.isLineSupported(info)) {
                                line = (TargetDataLine) m.getLine(info);
                                break;
                            }
                        }
                    }
                }
                if (line == null && AudioSystem.isLineSupported(info)) {
                    line = (TargetDataLine) AudioSystem.getLine(info);
                }
                if (line != null) {
                    line.open(fmt, DesktopUltrasonicEngine.CHIRP_SAMPLES * ch * 6 * 2);
                    return new InputOpenResult(line, ch);
                }
            } catch (Exception ignored) {
            }
        }
        return null;
    }
}
