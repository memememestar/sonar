package com.echopulse.desktop;

import com.echopulse.desktop.DesktopBeamformerAndSegmenter.HeartbeatSegmenter;
import com.echopulse.desktop.DesktopSignalMath.MixedRadixFftPlan;
import com.echopulse.desktop.DesktopSonarModels.FmcwBandPreset;
import com.echopulse.desktop.DesktopSonarModels.LockState;
import com.echopulse.desktop.DesktopSonarModels.SonarConfig;
import com.echopulse.desktop.DesktopSonarModels.VitalTelemetry;
import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

public class DesktopDspTest {

    @Test
    public void mixedRadix2400RoundTripIsExact() {
        int n = DesktopUltrasonicEngine.CHIRP_SAMPLES;
        MixedRadixFftPlan plan = new MixedRadixFftPlan(n);
        double[] origR = new double[n];
        double[] origI = new double[n];
        for (int i = 0; i < n; i++) {
            origR[i] = Math.cos(2.0 * Math.PI * 937.0 * i / n) + 0.4 * Math.sin(2.0 * Math.PI * 1051.0 * i / n);
            origI[i] = 0.3 * Math.cos(2.0 * Math.PI * 42.0 * i / n);
        }
        double[] r = origR.clone();
        double[] im = origI.clone();
        plan.transform(r, im, false);
        plan.transform(r, im, true);
        double maxErr = 0.0;
        for (int i = 0; i < n; i++) {
            maxErr = Math.max(maxErr, Math.max(Math.abs(r[i] - origR[i]), Math.abs(im[i] - origI[i])));
        }
        assertTrue("Expected mixed-radix 2400 round-trip error < 1e-10, got " + maxErr, maxErr < 1e-10);
    }

    @Test
    public void smoothCosineFmWaveformIsClickFreeAndAudiblySilent() {
        int fs = DesktopUltrasonicEngine.SAMPLE_RATE_HZ;
        int n = DesktopUltrasonicEngine.CHIRP_SAMPLES;
        FmcwBandPreset preset = FmcwBandPreset.SMOOTH_18_5_21_1;
        double[] wave = DesktopUltrasonicEngine.generateSmoothFmcwPeriod(preset.startHz, preset.bandwidthHz, fs, n);

        for (int k = 1; k <= 8; k++) {
            double err = Math.abs(wave[n - k] - wave[k]);
            assertTrue("Expected seamless periodic loop wrap at offset " + k + ", got " + err, err < 1e-10);
        }

        MixedRadixFftPlan fft = new MixedRadixFftPlan(n);
        double[] re = wave.clone();
        double[] im = new double[n];
        fft.transform(re, im, false);

        double binHz = (double) fs / n;
        int audibleEnd = (int) (16_000.0 / binHz);
        int passStart = (int) (preset.startHz / binHz);
        int passEnd = (int) (preset.endHz() / binHz);

        double maxAudible = 0.0, maxPass = 0.0;
        for (int k = 1; k <= audibleEnd; k++) maxAudible = Math.max(maxAudible, Math.hypot(re[k], im[k]));
        for (int k = passStart; k <= passEnd; k++) maxPass = Math.max(maxPass, Math.hypot(re[k], im[k]));

        double rejectionDb = 20.0 * Math.log10(maxPass / Math.max(maxAudible, 1e-12));
        assertTrue("Expected audible band (<16 kHz) rejection > 75 dB, got " + rejectionDb + " dB", rejectionDb > 75.0);
    }

    @Test
    public void rotationInvariantSegmenterRecoversIrregularBeats() {
        double fs = 100.0;
        HeartbeatSegmenter segmenter = new HeartbeatSegmenter(fs);
        int[] trueRr = {620, 940, 560, 860, 680, 920};
        List<Double> beatTimes = new ArrayList<>();
        double tCur = 0.45;
        beatTimes.add(tCur);
        for (int rr : trueRr) {
            tCur += rr / 1000.0;
            beatTimes.add(tCur);
        }
        int totalSamples = (int) ((tCur + 0.50) * fs);
        double[] sigRe = new double[totalSamples];
        double[] sigIm = new double[totalSamples];

        for (int k = 0; k < totalSamples; k++) {
            double t = k / fs;
            double pulse = 0.0;
            for (double bt : beatTimes) {
                double dt = t - bt;
                pulse += Math.exp(-(dt * dt) / (2.0 * 0.045 * 0.045))
                        - 0.45 * Math.exp(-((dt - 0.09) * (dt - 0.09)) / (2.0 * 0.055 * 0.055));
            }
            double rot = 1.9 * Math.sin(2.0 * Math.PI * 0.23 * t);
            sigRe[k] = pulse * Math.cos(rot);
            sigIm[k] = pulse * Math.sin(rot);
        }

        HeartbeatSegmenter.SegmentationResult res = segmenter.segment(sigRe, sigIm, true);
        assertTrue("Expected >= 4 R-R intervals, got " + res.rrIntervalsMs, res.rrIntervalsMs.size() >= 4);
        assertTrue("Expected confidence > 0.45, got " + res.confidence, res.confidence > 0.45f);
        double estMean = res.rrIntervalsMs.stream().mapToInt(Integer::intValue).average().orElse(0.0);
        double trueMean = 763.3;
        assertTrue("Mean R-R error too large: " + estMean + " vs " + trueMean, Math.abs(estMean - trueMean) < 85.0);
    }

    @Test
    public void fullDesktopFmcwPipelineExtractsHeartRateAndBreathingThroughDistantEchoes() {
        int fs = DesktopUltrasonicEngine.SAMPLE_RATE_HZ;
        int chirpLen = DesktopUltrasonicEngine.CHIRP_SAMPLES;
        FmcwBandPreset preset = FmcwBandPreset.SMOOTH_18_5_21_1;
        double[] tx = DesktopUltrasonicEngine.generateSmoothFmcwPeriod(preset.startHz, preset.bandwidthHz, fs, chirpLen);

        DesktopUltrasonicEngine engine = new DesktopUltrasonicEngine(fs);
        engine.reset(new SonarConfig(preset, 1.0f, 0.35f, true, null, null), 2);

        double targetBrpm = 15.0, targetRespHz = targetBrpm / 60.0;
        double targetBpm = 75.0, targetHeartHz = targetBpm / 60.0;

        int framesPerChunk = DesktopUltrasonicEngine.HOP_SAMPLES * 4;
        int totalChunks = (11 * fs) / framesPerChunk;
        short[] pcmStereo = new short[framesPerChunk * 2];

        long sampleIdx = 0L;
        VitalTelemetry last = VitalTelemetry.idle(null);

        for (int c = 0; c < totalChunks; c++) {
            for (int f = 0; f < framesPerChunk; f++) {
                double t = (double) sampleIdx / fs;
                double respMm = 3.5 * Math.sin(2.0 * Math.PI * targetRespHz * t);
                double heartMm = 0.70 * Math.sin(2.0 * Math.PI * targetHeartHz * t)
                        + 0.25 * Math.sin(4.0 * Math.PI * targetHeartHz * t);
                double chestDelay = (2.0 * (0.50 + (respMm + heartMm) / 1000.0) / 343.0) * fs;

                double distantMm = 4.0 * Math.sin(2.0 * Math.PI * 1.9 * t);
                double distantDelay = (2.0 * (1.45 + distantMm / 1000.0) / 343.0) * fs;

                double direct = 0.50 * sampleDelayed(tx, sampleIdx, 0.0, chirpLen);
                double chest0 = 0.24 * sampleDelayed(tx, sampleIdx, chestDelay, chirpLen);
                double chest1 = 0.24 * sampleDelayed(tx, sampleIdx, chestDelay + 5.6, chirpLen);
                double distant = 0.28 * sampleDelayed(tx, sampleIdx, distantDelay, chirpLen);

                double s0 = Math.max(-0.98, Math.min(0.98, direct + chest0 + distant));
                double s1 = Math.max(-0.98, Math.min(0.98, direct + chest1 + distant));
                pcmStereo[f * 2] = (short) (s0 * 28_000.0);
                pcmStereo[f * 2 + 1] = (short) (s1 * 28_000.0);
                sampleIdx++;
            }
            last = engine.processAudioFrame(pcmStereo, pcmStereo.length);
        }

        assertTrue("Beamformer should converge", last.beamformerTrained);
        assertTrue("Expected LOCKED state, got " + last.lockState, last.lockState == LockState.LOCKED);
        assertNotNull("Expected breathing rate", last.breathingRateBrpm);
        assertNotNull("Expected heart rate", last.heartRateBpm);
        assertTrue("Breathing rate " + last.breathingRateBrpm + " too far from " + targetBrpm,
                Math.abs(last.breathingRateBrpm - targetBrpm) < 2.5);
        assertTrue("Heart rate " + last.heartRateBpm + " too far from " + targetBpm,
                Math.abs(last.heartRateBpm - targetBpm) < 8.0);
    }

    @Test
    public void multiPathMaxSinrBeamformerSeparatesHeartFromBreathing() {
        int fs = DesktopUltrasonicEngine.SAMPLE_RATE_HZ;
        int chirpLen = DesktopUltrasonicEngine.CHIRP_SAMPLES;
        FmcwBandPreset preset = FmcwBandPreset.PAPER_18_22;
        double[] tx = DesktopUltrasonicEngine.generateSmoothFmcwPeriod(preset.startHz, preset.bandwidthHz, fs, chirpLen);

        DesktopUltrasonicEngine engine = new DesktopUltrasonicEngine(fs);
        engine.reset(new SonarConfig(preset, 1.0f, 0.35f, true, null, null), 2);

        double targetBpm = 68.0, targetHeartHz = targetBpm / 60.0, targetRespHz = 14.0 / 60.0;
        int framesPerChunk = DesktopUltrasonicEngine.HOP_SAMPLES * 4;
        int totalChunks = (11 * fs) / framesPerChunk;
        short[] pcmStereo = new short[framesPerChunk * 2];

        long sampleIdx = 0L;
        VitalTelemetry last = VitalTelemetry.idle(null);

        for (int c = 0; c < totalChunks; c++) {
            for (int f = 0; f < framesPerChunk; f++) {
                double t = (double) sampleIdx / fs;
                double heartMm = 0.70 * Math.sin(2.0 * Math.PI * targetHeartHz * t)
                        + 0.25 * Math.sin(4.0 * Math.PI * targetHeartHz * t);
                double precordialMm = 0.60 * Math.sin(2.0 * Math.PI * targetRespHz * t) + heartMm;
                double lungMm = 2.5 * Math.sin(2.0 * Math.PI * targetRespHz * t);
                double distantMm = 4.0 * Math.sin(2.0 * Math.PI * 1.9 * t);

                double heartDelay = (2.0 * (0.44 + precordialMm / 1000.0) / 343.0) * fs;
                double lungDelay = (2.0 * (0.62 + lungMm / 1000.0) / 343.0) * fs;
                double distantDelay = (2.0 * (1.50 + distantMm / 1000.0) / 343.0) * fs;

                double direct = 0.45 * sampleDelayed(tx, sampleIdx, 0.0, chirpLen);
                double h0 = 0.22 * sampleDelayed(tx, sampleIdx, heartDelay, chirpLen);
                double h1 = 0.22 * sampleDelayed(tx, sampleIdx, heartDelay + 4.2, chirpLen);
                double l0 = 0.20 * sampleDelayed(tx, sampleIdx, lungDelay, chirpLen);
                double l1 = 0.20 * sampleDelayed(tx, sampleIdx, lungDelay + 7.8, chirpLen);
                double dist = 0.25 * sampleDelayed(tx, sampleIdx, distantDelay, chirpLen);

                pcmStereo[f * 2] = (short) (Math.max(-0.98, Math.min(0.98, direct + h0 + l0 + dist)) * 28_000.0);
                pcmStereo[f * 2 + 1] = (short) (Math.max(-0.98, Math.min(0.98, direct + h1 + l1 + dist)) * 28_000.0);
                sampleIdx++;
            }
            last = engine.processAudioFrame(pcmStereo, pcmStereo.length);
        }

        assertTrue("Expected positive Max-SINR beamformer SINR, got " + last.beamformerSinrDb + " dB",
                last.beamformerSinrDb > 0.5f);
        assertNotNull("Expected heart rate estimate", last.heartRateBpm);
        assertTrue("Multi-path heart rate " + last.heartRateBpm + " too far from " + targetBpm,
                Math.abs(last.heartRateBpm - targetBpm) < 8.0);
    }

    private static double sampleDelayed(double[] tx, long sampleIdx, double delaySamples, int len) {
        double pos = (sampleIdx - delaySamples) % len;
        if (pos < 0.0) pos += len;
        int i0 = ((int) pos) % len;
        int i1 = (i0 + 1) % len;
        double frac = pos - (int) pos;
        return tx[i0] * (1.0 - frac) + tx[i1] * frac;
    }
}
