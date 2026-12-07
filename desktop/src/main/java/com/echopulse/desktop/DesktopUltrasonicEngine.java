package com.echopulse.desktop;

import com.echopulse.desktop.DesktopBeamformerAndSegmenter.HeartbeatSegmenter;
import com.echopulse.desktop.DesktopBeamformerAndSegmenter.MaxSinrBeamformer;
import com.echopulse.desktop.DesktopSignalMath.Butterworth4;
import com.echopulse.desktop.DesktopSignalMath.MixedRadixFftPlan;
import com.echopulse.desktop.DesktopSonarModels.LockState;
import com.echopulse.desktop.DesktopSonarModels.RhythmRegularity;
import com.echopulse.desktop.DesktopSonarModels.SonarConfig;
import com.echopulse.desktop.DesktopSonarModels.VitalTelemetry;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Full desktop active ultrasonic sonar DSP engine implementing Wang et al. (2021)
 * with C-infinity smooth Cosine-FM transmission, 1 m raised-cosine multipath echo
 * suppression, self-supervised Max-SINR beamforming, Kasa phase-unwrapped cardiac
 * linearization, and rotation-invariant R-R / HRV / respiration extraction.
 */
public final class DesktopUltrasonicEngine {

    public static final int SAMPLE_RATE_HZ = 48_000;
    public static final int CHIRP_SAMPLES = 2_400; // 50 ms
    public static final int HOP_SAMPLES = 480;     // 10 ms -> 100 Hz baseband
    public static final double BASEBAND_RATE_HZ = 100.0;
    public static final double SPEED_OF_SOUND_MPS = 343.0;
    public static final int SUBCARRIER_COUNT = 16;
    public static final float SPECTRUM_MIN_HZ = 16_000f;
    public static final float SPECTRUM_MAX_HZ = 23_000f;
    public static final float IMPULSE_DISPLAY_MAX_M = 2.0f;

    private static final int INITIAL_TRAIN_FRAMES = 600;
    private static final int REFINE1_FRAMES = 1_500;
    private static final int FULL_TRAIN_FRAMES = 2_800;
    private static final int MAX_TRAIN_HISTORY = 3_000;
    private static final int SEGMENT_WINDOW = 700;
    private static final int RESP_WINDOW = 1_600;
    private static final int RESP_FFT_SIZE = 2_048;

    public static double[] generateSmoothFmcwPeriod(double startHz, double bandwidthHz, double sampleRate, int length) {
        double tSec = length / sampleRate;
        double centerHz = Math.round((startHz + bandwidthHz * 0.5) / 20.0) * 20.0;
        double beta = bandwidthHz * tSec * 0.5;
        double[] out = new double[length];
        for (int n = 0; n < length; n++) {
            double t = n / sampleRate;
            double phase = 2.0 * Math.PI * centerHz * t - beta * Math.sin(2.0 * Math.PI * t / tSec);
            out[n] = Math.cos(phase);
        }
        return out;
    }

    private final int sampleRate;
    private final MixedRadixFftPlan fft2400 = new MixedRadixFftPlan(CHIRP_SAMPLES);
    private final MaxSinrBeamformer beamformer = new MaxSinrBeamformer(BASEBAND_RATE_HZ);
    private final HeartbeatSegmenter segmenter = new HeartbeatSegmenter(BASEBAND_RATE_HZ);

    private SonarConfig config = new SonarConfig();
    private int channelCount = 1;
    private long startTimeMs = 0L;

    private int fStartBin = 925;
    private int fEndBin = 1055;
    private final double[] refConjRe = new double[CHIRP_SAMPLES];
    private final double[] refConjIm = new double[CHIRP_SAMPLES];
    private final int[] subcarrierBins = new int[SUBCARRIER_COUNT];

    private double[][] micRings = new double[2][CHIRP_SAMPLES];
    private int ringWritePos = 0;
    private int samplesSinceLastHop = 0;
    private long totalAudioSamples = 0L;
    private long blockIndex = 0L;

    private final double[] workRe = new double[CHIRP_SAMPLES];
    private final double[] workIm = new double[CHIRP_SAMPLES];

    private int directPeakIndex = 0;
    private boolean directPeakLocked = false;

    private int totalFeatures = SUBCARRIER_COUNT;
    private double[][] featRingRe = new double[SUBCARRIER_COUNT][MAX_TRAIN_HISTORY];
    private double[][] featRingIm = new double[SUBCARRIER_COUNT][MAX_TRAIN_HISTORY];
    private double[] featMeanRe = new double[SUBCARRIER_COUNT];
    private double[] featMeanIm = new double[SUBCARRIER_COUNT];
    private int featCount = 0;
    private int featWriteIdx = 0;

    private double[] weightsRe = new double[SUBCARRIER_COUNT];
    private double[] weightsIm = new double[SUBCARRIER_COUNT];
    private boolean beamformerTrained = false;
    private boolean beamformerRefined1 = false;
    private boolean beamformerRefined2 = false;
    private float beamformerSinrDb = 0f;
    private int beamformerIterations = 0;

    private final Butterworth4 heartHpRe = Butterworth4.highPass(BASEBAND_RATE_HZ, 50.0 / 60.0);
    private final Butterworth4 heartHpIm = Butterworth4.highPass(BASEBAND_RATE_HZ, 50.0 / 60.0);
    private final Butterworth4 heartLpRe = Butterworth4.lowPass(BASEBAND_RATE_HZ, 8.0);
    private final Butterworth4 heartLpIm = Butterworth4.lowPass(BASEBAND_RATE_HZ, 8.0);

    private final ArrayDeque<Double> beamformedReWin = new ArrayDeque<>(SEGMENT_WINDOW + 16);
    private final ArrayDeque<Double> beamformedImWin = new ArrayDeque<>(SEGMENT_WINDOW + 16);
    private final ArrayDeque<Double> cardiacReWin = new ArrayDeque<>(SEGMENT_WINDOW + 16);
    private final ArrayDeque<Double> cardiacImWin = new ArrayDeque<>(SEGMENT_WINDOW + 16);

    private final Butterworth4 respHp = Butterworth4.highPass(BASEBAND_RATE_HZ, 0.12);
    private final Butterworth4 respLp = Butterworth4.lowPass(BASEBAND_RATE_HZ, 0.58);
    private final ArrayDeque<Double> respRawRe = new ArrayDeque<>(RESP_WINDOW + 16);
    private final ArrayDeque<Double> respRawIm = new ArrayDeque<>(RESP_WINDOW + 16);
    private final ArrayDeque<Double> respWaveWin = new ArrayDeque<>(RESP_WINDOW + 16);
    private final double[] respFftRe = new double[RESP_FFT_SIZE];
    private final double[] respFftIm = new double[RESP_FFT_SIZE];

    private boolean respDcInit = false;
    private double respDcRe = 0.0, respDcIm = 0.0;
    private boolean hasPrevRespPhase = false;
    private double prevRespPhase = 0.0, unwrappedRespPhase = 0.0, baselineDispMm = 0.0, prevRespFilt = 0.0;
    private String lastBreathPhase = "Neutral";
    private float lastDisplacementMm = 0f;
    private double motionEma = 0.0;

    private float[] lastSpectrumDb = new float[0];
    private float[] lastImpulseProfile = new float[0];
    private float lastCarrierSnrDb = 0f;

    private float[] lastSegmentFractions = new float[0];
    private final ArrayDeque<Integer> accumulatedRrMs = new ArrayDeque<>(48);
    private Integer lastHeartRateBpm = null;
    private Integer lastInstantHrBpm = null;
    private Integer lastMeanRrMs = null;
    private Integer lastSdnnMs = null;
    private Integer lastRmssdMs = null;
    private RhythmRegularity lastRegularity = RhythmRegularity.UNKNOWN;
    private float lastHeartConfidence = 0f;
    private int totalBeatsDetected = 0;

    private final ArrayDeque<Double> recentBr = new ArrayDeque<>(5);
    private Double smoothedBr = null;
    private float lastBreathConfidence = 0f;

    private long lastSegBlock = 0L;
    private long lastRespBlock = 0L;

    public DesktopUltrasonicEngine() {
        this(SAMPLE_RATE_HZ);
    }

    public DesktopUltrasonicEngine(int sampleRate) {
        this.sampleRate = sampleRate;
    }

    public synchronized void reset(SonarConfig newConfig, int micChannels) {
        this.config = newConfig;
        this.channelCount = Math.max(1, Math.min(2, micChannels));
        this.startTimeMs = System.currentTimeMillis();

        double f0 = config.startFreqHz();
        double bw = config.bandPreset.bandwidthHz;
        double[] refRe = generateSmoothFmcwPeriod(f0, bw, sampleRate, CHIRP_SAMPLES);
        double[] refIm = new double[CHIRP_SAMPLES];
        fft2400.transform(refRe, refIm, false);

        double binHz = (double) sampleRate / CHIRP_SAMPLES;
        fStartBin = Math.max(1, Math.min(CHIRP_SAMPLES / 2 - 2, (int) Math.round(f0 / binHz)));
        fEndBin = Math.max(fStartBin + 1, Math.min(CHIRP_SAMPLES / 2 - 1, (int) Math.round((f0 + bw) / binHz)));

        int bandSpan = Math.max(1, fEndBin - fStartBin);
        double bandPower = 0.0;
        for (int k = fStartBin; k <= fEndBin; k++) {
            bandPower += refRe[k] * refRe[k] + refIm[k] * refIm[k];
        }
        double rmsBandSq = Math.max(bandPower / (bandSpan + 1), 1e-9);

        Arrays.fill(refConjRe, 0.0);
        Arrays.fill(refConjIm, 0.0);
        for (int k = fStartBin; k <= fEndBin; k++) {
            double u = (double) (k - fStartBin) / bandSpan;
            double hann = 0.5 * (1.0 - Math.cos(2.0 * Math.PI * u));
            double magSq = refRe[k] * refRe[k] + refIm[k] * refIm[k];
            double denom = Math.max(Math.sqrt(magSq + rmsBandSq * 0.04), 1e-9);
            refConjRe[k] = hann * (refRe[k] / denom);
            refConjIm[k] = hann * (-refIm[k] / denom);
        }

        int subMargin = (int) Math.round(bandSpan * 0.12);
        int subStart = Math.min(fEndBin - 1, fStartBin + subMargin);
        int subEnd = Math.max(subStart + 1, fEndBin - subMargin);
        int subSpan = Math.max(1, subEnd - subStart);
        for (int s = 0; s < SUBCARRIER_COUNT; s++) {
            int offset = (int) ((s + 0.5) * subSpan / SUBCARRIER_COUNT);
            subcarrierBins[s] = subStart + Math.max(0, Math.min(subSpan, offset));
        }

        micRings = new double[channelCount][CHIRP_SAMPLES];
        ringWritePos = 0;
        samplesSinceLastHop = 0;
        totalAudioSamples = 0L;
        blockIndex = 0L;
        directPeakIndex = 0;
        directPeakLocked = false;

        totalFeatures = channelCount * SUBCARRIER_COUNT;
        featRingRe = new double[totalFeatures][MAX_TRAIN_HISTORY];
        featRingIm = new double[totalFeatures][MAX_TRAIN_HISTORY];
        featMeanRe = new double[totalFeatures];
        featMeanIm = new double[totalFeatures];
        featCount = 0;
        featWriteIdx = 0;

        weightsRe = new double[totalFeatures];
        weightsIm = new double[totalFeatures];
        Arrays.fill(weightsRe, 1.0 / Math.sqrt(totalFeatures));
        beamformerTrained = false;
        beamformerRefined1 = false;
        beamformerRefined2 = false;
        beamformerSinrDb = 0f;
        beamformerIterations = 0;

        heartHpRe.reset(); heartHpIm.reset();
        heartLpRe.reset(); heartLpIm.reset();
        beamformedReWin.clear(); beamformedImWin.clear();
        cardiacReWin.clear(); cardiacImWin.clear();

        respHp.reset(); respLp.reset();
        respRawRe.clear(); respRawIm.clear(); respWaveWin.clear();
        respDcInit = false; respDcRe = 0.0; respDcIm = 0.0;
        hasPrevRespPhase = false; prevRespPhase = 0.0;
        unwrappedRespPhase = 0.0; baselineDispMm = 0.0; prevRespFilt = 0.0;
        lastBreathPhase = "Neutral"; lastDisplacementMm = 0f; motionEma = 0.0;

        lastSpectrumDb = new float[0];
        lastImpulseProfile = new float[0];
        lastCarrierSnrDb = 0f;

        lastSegmentFractions = new float[0];
        accumulatedRrMs.clear();
        lastHeartRateBpm = null; lastInstantHrBpm = null;
        lastMeanRrMs = null; lastSdnnMs = null; lastRmssdMs = null;
        lastRegularity = RhythmRegularity.UNKNOWN;
        lastHeartConfidence = 0f; totalBeatsDetected = 0;

        recentBr.clear(); smoothedBr = null; lastBreathConfidence = 0f;
        lastSegBlock = 0L; lastRespBlock = 0L;
    }

    public synchronized void triggerBeamformerRecalibration() {
        beamformerTrained = false;
        beamformerRefined1 = false;
        beamformerRefined2 = false;
        directPeakLocked = false;
        accumulatedRrMs.clear();
        totalBeatsDetected = 0;
        featCount = Math.min(featCount, 120);
    }

    public synchronized VitalTelemetry processAudioFrame(short[] pcmSamples, int sampleCount) {
        int frames = sampleCount / channelCount;
        for (int f = 0; f < frames; f++) {
            for (int ch = 0; ch < channelCount; ch++) {
                micRings[ch][ringWritePos] = pcmSamples[f * channelCount + ch] / 32768.0;
            }
            ringWritePos = (ringWritePos + 1) % CHIRP_SAMPLES;
            totalAudioSamples++;
            samplesSinceLastHop++;

            if (totalAudioSamples >= CHIRP_SAMPLES && samplesSinceLastHop >= HOP_SAMPLES) {
                samplesSinceLastHop = 0;
                processFmcwHop();
            }
        }
        return buildTelemetrySnapshot();
    }

    private void processFmcwHop() {
        long curBlock = blockIndex++;
        double hopPhase = 2.0 * Math.PI * ((curBlock % 5L) / 5.0);
        int cutoffSamples = Math.max(40, Math.min(CHIRP_SAMPLES / 4,
                (int) Math.round((2.0 * config.echoRangeCutoffMeters / SPEED_OF_SOUND_MPS) * sampleRate)));

        double[] curSubRe = new double[totalFeatures];
        double[] curSubIm = new double[totalFeatures];
        double respSubRe = 0.0, respSubIm = 0.0;

        for (int ch = 0; ch < channelCount; ch++) {
            double[] ring = micRings[ch];
            for (int i = 0; i < CHIRP_SAMPLES; i++) {
                workRe[i] = ring[(ringWritePos + i) % CHIRP_SAMPLES];
                workIm[i] = 0.0;
            }
            fft2400.transform(workRe, workIm, false);

            if (ch == 0 && (curBlock % 4L == 0L)) {
                updateSpectrum(workRe, workIm);
            }

            for (int k = 0; k < CHIRP_SAMPLES; k++) {
                if (k >= fStartBin && k <= fEndBin) {
                    double yr = workRe[k], yi = workIm[k];
                    double eqR = yr * refConjRe[k] - yi * refConjIm[k];
                    double eqI = yr * refConjIm[k] + yi * refConjRe[k];
                    double syncAng = -hopPhase * k;
                    double cS = Math.cos(syncAng), sS = Math.sin(syncAng);
                    workRe[k] = eqR * cS - eqI * sS;
                    workIm[k] = eqR * sS + eqI * cS;
                } else {
                    workRe[k] = 0.0;
                    workIm[k] = 0.0;
                }
            }

            fft2400.transform(workRe, workIm, true);

            if (ch == 0 && (!directPeakLocked || curBlock < 15L)) {
                int bestIdx = 0;
                double bestSq = -1.0;
                for (int t = 0; t < CHIRP_SAMPLES; t++) {
                    double m2 = workRe[t] * workRe[t] + workIm[t] * workIm[t];
                    if (m2 > bestSq) { bestSq = m2; bestIdx = t; }
                }
                directPeakIndex = bestIdx;
                if (curBlock >= 15L) directPeakLocked = true;
            }

            if (ch == 0 && (curBlock % 4L == 0L)) {
                updateImpulseProfile(workRe, workIm);
            }

            int preMargin = 12;
            int winLen = cutoffSamples + preMargin;
            for (int t = 0; t < CHIRP_SAMPLES; t++) {
                int relLag = (t - directPeakIndex + CHIRP_SAMPLES) % CHIRP_SAMPLES;
                int distLag = (relLag > CHIRP_SAMPLES - preMargin) ? relLag - CHIRP_SAMPLES : relLag;
                if (distLag >= -preMargin && distLag <= cutoffSamples) {
                    double u = (double) (distLag + preMargin) / winLen;
                    double w = 0.5 * (1.0 - Math.cos(2.0 * Math.PI * u));
                    workRe[t] *= w;
                    workIm[t] *= w;
                } else {
                    workRe[t] = 0.0;
                    workIm[t] = 0.0;
                }
            }

            fft2400.transform(workRe, workIm, false);

            int baseOffset = ch * SUBCARRIER_COUNT;
            for (int s = 0; s < SUBCARRIER_COUNT; s++) {
                int bin = subcarrierBins[s];
                double r = workRe[bin], im = workIm[bin];
                int fIdx = baseOffset + s;
                curSubRe[fIdx] = r;
                curSubIm[fIdx] = im;
                featRingRe[fIdx][featWriteIdx] = r;
                featRingIm[fIdx][featWriteIdx] = im;
                if (featCount == 0) {
                    featMeanRe[fIdx] = r;
                    featMeanIm[fIdx] = im;
                } else {
                    featMeanRe[fIdx] += 0.008 * (r - featMeanRe[fIdx]);
                    featMeanIm[fIdx] += 0.008 * (im - featMeanIm[fIdx]);
                }
                if (ch == 0 && s == SUBCARRIER_COUNT / 2) {
                    respSubRe = r;
                    respSubIm = im;
                }
            }
        }

        featWriteIdx = (featWriteIdx + 1) % MAX_TRAIN_HISTORY;
        if (featCount < MAX_TRAIN_HISTORY) featCount++;

        processRespirationSample(respSubRe, respSubIm);

        if (!beamformerTrained && featCount >= INITIAL_TRAIN_FRAMES) {
            runBeamformerOptimization(INITIAL_TRAIN_FRAMES, 180);
            beamformerTrained = true;
        } else if (beamformerTrained && !beamformerRefined1 && featCount >= REFINE1_FRAMES) {
            runBeamformerOptimization(REFINE1_FRAMES, 220);
            beamformerRefined1 = true;
        } else if (beamformerRefined1 && !beamformerRefined2 && featCount >= FULL_TRAIN_FRAMES) {
            runBeamformerOptimization(FULL_TRAIN_FRAMES, 260);
            beamformerRefined2 = true;
        }

        double sRe = 0.0, sIm = 0.0;
        for (int c = 0; c < totalFeatures; c++) {
            double dr = curSubRe[c] - featMeanRe[c];
            double di = curSubIm[c] - featMeanIm[c];
            sRe += weightsRe[c] * dr - weightsIm[c] * di;
            sIm += weightsRe[c] * di + weightsIm[c] * dr;
        }

        if (beamformedReWin.size() >= SEGMENT_WINDOW) {
            beamformedReWin.removeFirst();
            beamformedImWin.removeFirst();
        }
        beamformedReWin.addLast(sRe);
        beamformedImWin.addLast(sIm);

        double hRe = heartLpRe.process(heartHpRe.process(sRe));
        double hIm = heartLpIm.process(heartHpIm.process(sIm));
        if (cardiacReWin.size() >= SEGMENT_WINDOW) {
            cardiacReWin.removeFirst();
            cardiacImWin.removeFirst();
        }
        cardiacReWin.addLast(hRe);
        cardiacImWin.addLast(hIm);

        if (beamformerTrained && (curBlock - lastSegBlock >= 50L)) {
            lastSegBlock = curBlock;
            updateCardiacSegmentation();
        }
        if (respRawRe.size() >= 500 && (curBlock - lastRespBlock >= 50L)) {
            lastRespBlock = curBlock;
            updateRespirationRate();
        }
    }

    private void runBeamformerOptimization(int frameCount, int maxIters) {
        int count = Math.min(frameCount, featCount);
        double[][] batchRe = new double[totalFeatures][count];
        double[][] batchIm = new double[totalFeatures][count];
        int oldest = (featWriteIdx - count + MAX_TRAIN_HISTORY) % MAX_TRAIN_HISTORY;
        for (int c = 0; c < totalFeatures; c++) {
            for (int t = 0; t < count; t++) {
                int src = (oldest + t) % MAX_TRAIN_HISTORY;
                batchRe[c][t] = featRingRe[c][src];
                batchIm[c][t] = featRingIm[c][src];
            }
        }

        MaxSinrBeamformer.TrainingResult res = beamformer.optimize(batchRe, batchIm, maxIters);
        weightsRe = res.weightsRe;
        weightsIm = res.weightsIm;
        beamformerSinrDb = res.sinrDb;
        beamformerIterations = res.iterations;

        int replayCount = Math.min(SEGMENT_WINDOW, count);
        int replayStart = count - replayCount;
        heartHpRe.reset(); heartHpIm.reset();
        heartLpRe.reset(); heartLpIm.reset();
        beamformedReWin.clear(); beamformedImWin.clear();
        cardiacReWin.clear(); cardiacImWin.clear();

        double[] mRe = new double[totalFeatures];
        double[] mIm = new double[totalFeatures];
        for (int c = 0; c < totalFeatures; c++) {
            double sr = 0.0, si = 0.0;
            for (int t = replayStart; t < count; t++) { sr += batchRe[c][t]; si += batchIm[c][t]; }
            mRe[c] = sr / replayCount;
            mIm[c] = si / replayCount;
        }

        for (int t = replayStart; t < count; t++) {
            double sRe = 0.0, sIm = 0.0;
            for (int c = 0; c < totalFeatures; c++) {
                double dr = batchRe[c][t] - mRe[c];
                double di = batchIm[c][t] - mIm[c];
                sRe += weightsRe[c] * dr - weightsIm[c] * di;
                sIm += weightsRe[c] * di + weightsIm[c] * dr;
            }
            beamformedReWin.addLast(sRe);
            beamformedImWin.addLast(sIm);
            cardiacReWin.addLast(heartLpRe.process(heartHpRe.process(sRe)));
            cardiacImWin.addLast(heartLpIm.process(heartHpIm.process(sIm)));
        }
        accumulatedRrMs.clear();
        updateCardiacSegmentation();
    }

    private void updateCardiacSegmentation() {
        int n = Math.min(beamformedReWin.size(), beamformedImWin.size());
        if (n < 350) return;
        if (lastCarrierSnrDb < 4.0f || motionEma > 0.72) {
            lastHeartConfidence *= 0.8f;
            return;
        }

        double[] rawRe = toDoubleArray(beamformedReWin, n);
        double[] rawIm = toDoubleArray(beamformedImWin, n);

        boolean usePhaseLinearization = beamformerSinrDb < 0.5f && respRawRe.size() >= n && respRawIm.size() >= n;
        double[] cleanRe;
        double[] cleanIm;

        if (usePhaseLinearization) {
            double[] rAll = toDoubleArray(respRawRe, respRawRe.size());
            double[] iAll = toDoubleArray(respRawIm, respRawIm.size());
            int off = rAll.length - n;
            double[] subRe = Arrays.copyOfRange(rAll, off, off + n);
            double[] subIm = Arrays.copyOfRange(iAll, off, off + n);
            double[] center = fitKasaCircleCenter(subRe, subIm);

            double[] unwrapped = unwrapAroundCenter(subRe, subIm, center[0], center[1]);
            double slope = (unwrapped[n - 1] - unwrapped[0]) / Math.max(1, n - 1);
            for (int i = 0; i < n; i++) unwrapped[i] -= unwrapped[0] + slope * i;

            cleanRe = unwrapped;
            cleanIm = new double[n];
            for (int i = 0; i < n; i++) {
                double prev = (i > 0) ? unwrapped[i - 1] : unwrapped[0];
                double next = (i < n - 1) ? unwrapped[i + 1] : unwrapped[n - 1];
                cleanIm[i] = (next - prev) * (BASEBAND_RATE_HZ / (4.0 * Math.PI * 1.25));
            }
        } else {
            cleanRe = rawRe;
            cleanIm = rawIm;
        }

        double[] filtRe = DesktopSignalMath.filterZeroPhaseLowPass(
                DesktopSignalMath.filterZeroPhaseHighPass(cleanRe, BASEBAND_RATE_HZ, 50.0 / 60.0),
                BASEBAND_RATE_HZ, 6.0);
        double[] filtIm = DesktopSignalMath.filterZeroPhaseLowPass(
                DesktopSignalMath.filterZeroPhaseHighPass(cleanIm, BASEBAND_RATE_HZ, 50.0 / 60.0),
                BASEBAND_RATE_HZ, 6.0);

        cardiacReWin.clear();
        cardiacImWin.clear();
        for (int i = 0; i < n; i++) {
            cardiacReWin.addLast(filtRe[i]);
            cardiacImWin.addLast(filtIm[i]);
        }

        int edgeTrim = (n > 450) ? 25 : 0;
        double[] reArr = Arrays.copyOfRange(filtRe, edgeTrim, n - edgeTrim);
        double[] imArr = usePhaseLinearization
                ? new double[reArr.length]
                : Arrays.copyOfRange(filtIm, edgeTrim, n - edgeTrim);

        HeartbeatSegmenter.SegmentationResult seg = segmenter.segment(reArr, imArr, !usePhaseLinearization);
        lastSegmentFractions = new float[seg.boundaryIndices.length];
        for (int i = 0; i < seg.boundaryIndices.length; i++) {
            lastSegmentFractions[i] = Math.max(0f, Math.min(1f, (float) (seg.boundaryIndices[i] + edgeTrim) / n));
        }

        float snrFactor = Math.max(0.2f, Math.min(1f, (lastCarrierSnrDb - 3.5f) / 14f));
        float motionFactor = Math.max(0.15f, Math.min(1f, 1f - (float) motionEma * 0.85f));
        float conf = Math.max(0f, Math.min(1f, seg.confidence * snrFactor * motionFactor));
        lastHeartConfidence = 0.65f * lastHeartConfidence + 0.35f * conf;

        if (seg.rrIntervalsMs.size() >= 2 && conf >= 0.22f) {
            int newestRr = (seg.rrIntervalsMs.size() >= 3)
                    ? seg.rrIntervalsMs.get(seg.rrIntervalsMs.size() - 2)
                    : seg.rrIntervalsMs.get(seg.rrIntervalsMs.size() - 1);

            if (accumulatedRrMs.isEmpty()) {
                for (int rr : seg.rrIntervalsMs) {
                    if (accumulatedRrMs.size() >= 40) accumulatedRrMs.removeFirst();
                    accumulatedRrMs.addLast(rr);
                    totalBeatsDetected++;
                }
            } else {
                if (accumulatedRrMs.size() >= 40) accumulatedRrMs.removeFirst();
                accumulatedRrMs.addLast(newestRr);
                totalBeatsDetected++;
            }

            List<Integer> list = (accumulatedRrMs.size() >= 5) ? new ArrayList<>(accumulatedRrMs) : seg.rrIntervalsMs;
            double sum = 0.0;
            for (int v : list) sum += v;
            double meanRr = sum / list.size();
            int avgHr = Math.max(45, Math.min(160, (int) Math.round(60_000.0 / meanRr)));
            int instHr = Math.max(45, Math.min(160, (int) Math.round(60_000.0 / newestRr)));
            double sdnnD = DesktopSignalMath.stdDev(list);
            int sdnn = (int) Math.round(sdnnD);

            double sumDiffSq = 0.0;
            for (int i = 1; i < list.size(); i++) {
                double d = list.get(i) - list.get(i - 1);
                sumDiffSq += d * d;
            }
            int rmssd = (list.size() > 1) ? (int) Math.round(Math.sqrt(sumDiffSq / (list.size() - 1))) : 0;
            double cv = (meanRr > 1.0) ? sdnnD / meanRr : 0.0;
            RhythmRegularity reg;
            if (list.size() < 4) reg = RhythmRegularity.UNKNOWN;
            else if (sdnn >= 75 || (rmssd >= 85 && cv >= 0.11)) reg = RhythmRegularity.IRREGULAR;
            else if (sdnn >= 38 || cv >= 0.055) reg = RhythmRegularity.VARIABLE;
            else reg = RhythmRegularity.REGULAR;

            lastHeartRateBpm = avgHr;
            lastInstantHrBpm = instHr;
            lastMeanRrMs = (int) Math.round(meanRr);
            lastSdnnMs = sdnn;
            lastRmssdMs = rmssd;
            lastRegularity = reg;
        }
    }

    private void processRespirationSample(double rawRe, double rawIm) {
        if (!respDcInit) {
            respDcRe = rawRe;
            respDcIm = rawIm;
            respDcInit = true;
        } else {
            respDcRe += 0.0015 * (rawRe - respDcRe);
            respDcIm += 0.0015 * (rawIm - respDcIm);
        }
        double dynRe = rawRe - respDcRe, dynIm = rawIm - respDcIm;
        double dynMag = Math.hypot(dynRe, dynIm);
        double wrapped = (dynMag > 1e-8) ? Math.atan2(dynIm, dynRe) : prevRespPhase;
        double delta = 0.0;
        if (hasPrevRespPhase) {
            delta = wrapped - prevRespPhase;
            while (delta > Math.PI) delta -= 2.0 * Math.PI;
            while (delta < -Math.PI) delta += 2.0 * Math.PI;
        } else {
            hasPrevRespPhase = true;
        }
        prevRespPhase = wrapped;

        motionEma = 0.94 * motionEma + 0.06 * Math.min(1.5, Math.abs(delta) / 1.1);
        unwrappedRespPhase += Math.max(-0.8, Math.min(0.8, delta));
        double dispMm = (config.wavelengthMm() / (4.0 * Math.PI)) * unwrappedRespPhase;
        baselineDispMm += 0.002 * (dispMm - baselineDispMm);
        double relDisp = dispMm - baselineDispMm;
        lastDisplacementMm = (float) relDisp;

        double filtDisp = respLp.process(respHp.process(relDisp));
        double slope = filtDisp - prevRespFilt;
        prevRespFilt = filtDisp;
        if (Math.abs(filtDisp) < 0.015 && Math.abs(slope) < 0.0015) lastBreathPhase = "Neutral";
        else if (slope > 0.0005) lastBreathPhase = "Inhaling";
        else if (slope < -0.0005) lastBreathPhase = "Exhaling";

        if (respRawRe.size() >= RESP_WINDOW) {
            respRawRe.removeFirst();
            respRawIm.removeFirst();
            respWaveWin.removeFirst();
        }
        respRawRe.addLast(rawRe);
        respRawIm.addLast(rawIm);
        respWaveWin.addLast(filtDisp);
    }

    private void updateRespirationRate() {
        int n = Math.min(respRawRe.size(), respRawIm.size());
        if (n < 400 || lastCarrierSnrDb < 4.0f) return;

        double[] rAll = toDoubleArray(respRawRe, n);
        double[] iAll = toDoubleArray(respRawIm, n);
        int dsLen = n / 2;
        double[] xs = new double[dsLen], ys = new double[dsLen];
        for (int i = 0; i < dsLen; i++) { xs[i] = rAll[i * 2]; ys[i] = iAll[i * 2]; }

        double[] center = fitKasaCircleCenter(xs, ys);
        double[] phaseSig = unwrapAroundCenter(xs, ys, center[0], center[1]);
        double slope = (phaseSig[dsLen - 1] - phaseSig[0]) / Math.max(1, dsLen - 1);
        double meanP = 0.0;
        for (int i = 0; i < dsLen; i++) {
            phaseSig[i] -= phaseSig[0] + slope * i;
            meanP += phaseSig[i];
        }
        meanP /= dsLen;

        Arrays.fill(respFftRe, 0.0);
        Arrays.fill(respFftIm, 0.0);
        double energy = 0.0;
        double invDen = 1.0 / Math.max(1, dsLen - 1);
        for (int i = 0; i < dsLen; i++) {
            double v = phaseSig[i] - meanP;
            energy += v * v;
            respFftRe[i] = v * 0.5 * (1.0 - Math.cos(2.0 * Math.PI * i * invDen));
        }
        if (Math.sqrt(energy / dsLen) < 1e-4) return;

        DesktopSignalMath.fftRadix2(respFftRe, respFftIm, false);
        double binHz = 50.0 / RESP_FFT_SIZE;
        int minBin = Math.max(1, (int) (0.12 / binHz));
        int maxBin = Math.min(RESP_FFT_SIZE / 2 - 2, (int) (0.55 / binHz));
        int noiseEnd = Math.min(RESP_FFT_SIZE / 2 - 1, (int) (1.10 / binHz));
        int bandLen = maxBin - minBin + 1;
        double[] mags = new double[bandLen];
        int peakIdx = 0;
        double peakMag = 0.0;
        for (int k = 0; k < bandLen; k++) {
            double m = Math.hypot(respFftRe[minBin + k], respFftIm[minBin + k]);
            mags[k] = m;
            if (m > peakMag) { peakMag = m; peakIdx = k; }
        }

        int peakGlobal = minBin + peakIdx;
        int excl = Math.max(4, (int) (0.14 / binHz));
        double outSum = 0.0;
        int outCount = 0;
        for (int b = minBin; b <= noiseEnd; b++) {
            if (Math.abs(b - peakGlobal) > excl) {
                outSum += Math.hypot(respFftRe[b], respFftIm[b]);
                outCount++;
            }
        }
        double noiseMean = (outCount > 0) ? Math.max(outSum / outCount, 1e-9) : 1e-9;
        float rawConf = (float) Math.max(0.0, Math.min(1.0, ((peakMag / noiseMean) - 1.8) / 4.5));
        float snrFactor = Math.max(0.2f, Math.min(1f, (lastCarrierSnrDb - 3.5f) / 14f));
        float conf = Math.max(0f, Math.min(1f, rawConf * snrFactor));
        lastBreathConfidence = 0.7f * lastBreathConfidence + 0.3f * conf;

        if (conf >= 0.25f) {
            double offset = DesktopSignalMath.parabolicPeakOffset(mags, peakIdx);
            double brpm = (minBin + peakIdx + offset) * binHz * 60.0;
            if (recentBr.size() >= 5) recentBr.removeFirst();
            recentBr.addLast(brpm);
            double med = DesktopSignalMath.median(toDoubleArray(recentBr, recentBr.size()));
            smoothedBr = (smoothedBr == null) ? med : (smoothedBr * 0.70 + med * 0.30);
        }
    }

    private void updateSpectrum(double[] fftRe, double[] fftIm) {
        double binHz = (double) sampleRate / CHIRP_SAMPLES;
        int dispStart = Math.max(1, (int) (SPECTRUM_MIN_HZ / binHz));
        int dispEnd = Math.min(CHIRP_SAMPLES / 2 - 1, (int) (SPECTRUM_MAX_HZ / binHz));
        int step = 3;
        List<Float> outDb = new ArrayList<>();
        List<Double> inBand = new ArrayList<>();
        List<Double> outBand = new ArrayList<>();
        for (int bin = dispStart; bin <= dispEnd; bin += step) {
            double mag = Math.hypot(fftRe[bin], fftIm[bin]) / (CHIRP_SAMPLES * 0.5);
            double db = Math.max(-96.0, Math.min(0.0, 20.0 * Math.log10(Math.max(mag, 1e-6))));
            outDb.add((float) db);
            if (bin >= fStartBin && bin <= fEndBin) inBand.add(db);
            else outBand.add(db);
        }
        double sigMed = inBand.isEmpty() ? -90.0 : DesktopSignalMath.median(inBand.stream().mapToDouble(Double::doubleValue).toArray());
        double noiseMed = outBand.isEmpty() ? -90.0 : DesktopSignalMath.median(outBand.stream().mapToDouble(Double::doubleValue).toArray());
        double snr = Math.max(0.0, Math.min(55.0, sigMed - noiseMed));
        lastCarrierSnrDb = (float) (0.75 * lastCarrierSnrDb + 0.25 * snr);

        lastSpectrumDb = new float[outDb.size()];
        for (int i = 0; i < outDb.size(); i++) lastSpectrumDb[i] = outDb.get(i);
    }

    private void updateImpulseProfile(double[] impRe, double[] impIm) {
        int maxLag = Math.max(64, Math.min(CHIRP_SAMPLES / 2,
                (int) Math.round((2.0 * IMPULSE_DISPLAY_MAX_M / SPEED_OF_SOUND_MPS) * sampleRate)));
        int bins = 80;
        double[] raw = new double[bins];
        double maxVal = 1e-6;
        for (int b = 0; b < bins; b++) {
            int s0 = (b * maxLag) / bins;
            int s1 = Math.max(s0 + 1, ((b + 1) * maxLag) / bins);
            double peak = 0.0;
            for (int lag = s0; lag < s1; lag++) {
                int idx = (directPeakIndex + lag) % CHIRP_SAMPLES;
                peak = Math.max(peak, Math.hypot(impRe[idx], impIm[idx]));
            }
            raw[b] = peak;
            if (peak > maxVal) maxVal = peak;
        }
        float[] prof = new float[bins];
        for (int b = 0; b < bins; b++) prof[b] = (float) Math.max(0.0, Math.min(1.0, raw[b] / maxVal));
        lastImpulseProfile = prof;
    }

    private VitalTelemetry buildTelemetrySnapshot() {
        int elapsedSec = (int) Math.max(0L, (System.currentTimeMillis() - startTimeMs) / 1000L);
        float motionNorm = (float) Math.max(0.0, Math.min(1.0, motionEma));
        float progress = Math.max(0f, Math.min(1f, (float) featCount / INITIAL_TRAIN_FRAMES));
        LockState lock;
        if (lastCarrierSnrDb < 4.0f && elapsedSec >= 2) lock = LockState.WEAK_ECHO;
        else if (motionNorm > 0.72f) lock = LockState.MOTION_ARTIFACT;
        else if (!beamformerTrained) lock = LockState.CALIBRATING;
        else if (lastHeartRateBpm != null || smoothedBr != null) lock = LockState.LOCKED;
        else lock = LockState.CALIBRATING;

        float[][] dual = normalizeDual(cardiacReWin, cardiacImWin, 180);
        Float br = (smoothedBr == null) ? null : (float) (Math.round(smoothedBr * 10.0) / 10.0);
        Integer latestRr = accumulatedRrMs.isEmpty() ? null : accumulatedRrMs.peekLast();

        return new VitalTelemetry(
                true, lock,
                lastHeartRateBpm, lastInstantHrBpm, latestRr, lastMeanRrMs, lastSdnnMs, lastRmssdMs,
                totalBeatsDetected, lastRegularity, Math.max(0f, Math.min(1f, lastHeartConfidence)),
                br, Math.max(0f, Math.min(1f, lastBreathConfidence)), lastBreathPhase,
                lastCarrierSnrDb, beamformerSinrDb, progress, beamformerTrained, beamformerIterations,
                lastDisplacementMm, motionNorm, channelCount, elapsedSec,
                dual[0], dual[1], lastSegmentFractions, new ArrayList<>(accumulatedRrMs),
                lastImpulseProfile, IMPULSE_DISPLAY_MAX_M, decimateNormalized(respWaveWin, 160, 6),
                lastSpectrumDb, null
        );
    }

    private static double[] fitKasaCircleCenter(double[] xs, double[] ys) {
        int n = xs.length;
        double mx = 0.0, my = 0.0;
        for (int i = 0; i < n; i++) { mx += xs[i]; my += ys[i]; }
        mx /= n; my /= n;
        double suu = 0, suv = 0, svv = 0, suuu = 0, svvv = 0, suvv = 0, svuu = 0;
        for (int i = 0; i < n; i++) {
            double u = xs[i] - mx, v = ys[i] - my;
            double u2 = u * u, v2 = v * v;
            suu += u2; suv += u * v; svv += v2;
            suuu += u2 * u; svvv += v2 * v;
            suvv += u * v2; svuu += v * u2;
        }
        double det = suu * svv - suv * suv;
        double spread = Math.max(Math.sqrt((suu + svv) / n), 1e-9);
        double cx = mx, cy = my;
        if (Math.abs(det) > 1e-18) {
            double rhs1 = 0.5 * (suuu + suvv);
            double rhs2 = 0.5 * (svvv + svuu);
            double a = (rhs1 * svv - rhs2 * suv) / det;
            double b = (suu * rhs2 - suv * rhs1) / det;
            if (Math.hypot(a, b) <= spread * 6.0) { cx = mx + a; cy = my + b; }
        }
        return new double[]{cx, cy};
    }

    private static double[] unwrapAroundCenter(double[] xs, double[] ys, double cx, double cy) {
        int n = xs.length;
        double[] out = new double[n];
        double prev = Math.atan2(ys[0] - cy, xs[0] - cx);
        double acc = prev;
        out[0] = acc;
        for (int i = 1; i < n; i++) {
            double ang = Math.atan2(ys[i] - cy, xs[i] - cx);
            double d = ang - prev;
            while (d > Math.PI) d -= 2.0 * Math.PI;
            while (d < -Math.PI) d += 2.0 * Math.PI;
            acc += d;
            prev = ang;
            out[i] = acc;
        }
        return out;
    }

    private static double[] toDoubleArray(ArrayDeque<Double> q, int limit) {
        double[] out = new double[limit];
        int i = 0;
        for (Double d : q) {
            if (i >= limit) break;
            out[i++] = d;
        }
        return out;
    }

    private static float[][] normalizeDual(ArrayDeque<Double> rQ, ArrayDeque<Double> iQ, int maxPoints) {
        int n = Math.min(rQ.size(), iQ.size());
        if (n < 2) return new float[][]{new float[0], new float[0]};
        double[] rA = toDoubleArray(rQ, n);
        double[] iA = toDoubleArray(iQ, n);
        int stride = Math.max(1, n / maxPoints);
        int count = (n + stride - 1) / stride;
        float[] outR = new float[count];
        float[] outI = new float[count];
        double maxAbs = 1e-5;
        int p = 0;
        for (int idx = 0; idx < n && p < count; idx += stride, p++) {
            maxAbs = Math.max(maxAbs, Math.max(Math.abs(rA[idx]), Math.abs(iA[idx])));
        }
        p = 0;
        for (int idx = 0; idx < n && p < count; idx += stride, p++) {
            outR[p] = (float) Math.max(-1.0, Math.min(1.0, rA[idx] / maxAbs));
            outI[p] = (float) Math.max(-1.0, Math.min(1.0, iA[idx] / maxAbs));
        }
        return new float[][]{outR, outI};
    }

    private static float[] decimateNormalized(ArrayDeque<Double> q, int maxPoints, int stride) {
        if (q.isEmpty()) return new float[0];
        double[] all = toDoubleArray(q, q.size());
        int take = Math.min(all.length, maxPoints * stride);
        int start = all.length - take;
        int count = (take + stride - 1) / stride;
        float[] out = new float[count];
        double maxAbs = 1e-4;
        for (int idx = start; idx < all.length; idx += stride) maxAbs = Math.max(maxAbs, Math.abs(all[idx]));
        int p = 0;
        for (int idx = start; idx < all.length && p < count; idx += stride, p++) {
            out[p] = (float) Math.max(-1.0, Math.min(1.0, all[idx] / maxAbs));
        }
        return out;
    }
}
