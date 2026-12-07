package com.example.sonar

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Full implementation of the active ultrasonic sonar cardiac & respiratory monitoring pipeline
 * from Wang, Nguyen, Sridhar & Gollakota (Communications Biology, 2021):
 * "Using smart speakers to contactlessly monitor heart rhythms".
 *
 * Processing Stages:
 * 1. Linear FMCW Chirp Reference (Eq. 1): 18–22 kHz, T = 50 ms (2400 samples @ 48 kHz).
 * 2. Audible Filtering & Frequency-Domain Equalization (Eqs. 2–3):
 *    Sliding DFT (T = 50 ms, hop ΔT = 10 ms -> 100 Hz baseband) retaining only [f0, f0 + F],
 *    canceling chirp phase phi(f) and sliding offset +j 2*pi*f*(ΔT/T)*i.
 * 3. Channel Impulse Response & Raised-Cosine Multipath Echo Suppression (Eqs. 4–5):
 *    IDFT -> align direct path to t = 0 -> multiply by raised-cosine window of length Td = 2D/c
 *    (D = 1.0 m default) to eliminate distant echoes > 1 m -> DFT back to subcarriers Psi_hat(f).
 * 4. Self-Supervised Adaptive Maximum-SINR Beamformer (Eqs. 7–10):
 *    Combines complex subcarriers across microphones & frequencies via gradient ascent with
 *    k = 2.0, gamma = 0.2, dropout p = 0.6 to maximize cardiac SINR while suppressing breathing.
 * 5. High-Pass (>50 CPM) Complex Cardiac Extraction & Rotation-Invariant Beat Segmentation (Eqs. 11–15):
 *    Segments individual regular or irregular heartbeats across in-phase & quadrature components,
 *    extracting beat-to-beat R–R intervals (ms), HRV (SDNN, RMSSD), and rhythm regularity.
 * 6. Concurrent Respiration Extraction (0.12–0.60 Hz) from near-range phase trajectory.
 */
class UltrasonicDspEngine(
    private val sampleRate: Int = SAMPLE_RATE_HZ
) {
    companion object {
        const val SAMPLE_RATE_HZ = 48_000
        const val CHIRP_SAMPLES = 2_400            // T = 50 ms at 48 kHz
        const val HOP_SAMPLES = 480                // ΔT = 10 ms -> 100 Hz output rate
        const val BASEBAND_RATE_HZ = 100.0
        const val SPEED_OF_SOUND_MPS = 343.0
        const val SUBCARRIER_COUNT = 16            // Evenly spaced ultrasonic subcarriers per mic
        const val SPECTRUM_MIN_HZ = 16_000f
        const val SPECTRUM_MAX_HZ = 23_000f
        const val IMPULSE_DISPLAY_MAX_M = 2.0f

        private const val BEAMFORMER_INITIAL_TRAIN_FRAMES = 600   // 6.0 s fast initial lock
        private const val BEAMFORMER_REFINEMENT_FRAMES = 1_500    // 15.0 s refinement
        private const val BEAMFORMER_FULL_TRAIN_FRAMES = 2_800    // ~28 s full paper calibration
        private const val MAX_TRAINING_HISTORY = 3_000            // 30 s @ 100 Hz
        private const val SEGMENT_WINDOW_FRAMES = 700             // 7.0 s @ 100 Hz
        private const val RESP_WINDOW_FRAMES = 1_600              // 16.0 s @ 100 Hz
        private const val RESP_FFT_SIZE = 2_048

        /**
         * Generates one 50 ms (2400-sample @ 48 kHz) C-infinity smooth, constant-envelope
         * Cosine-FM ultrasonic sweep spanning [startHz, startHz + bandwidthHz].
         *
         * Because frequency sweeps smoothly f0 -> f0+F -> f0 with center frequency snapped
         * to the 20 Hz periodic grid, phase and all derivatives match seamlessly across every
         * 50 ms boundary — completely eliminating audible 20 Hz sawtooth buzzing/clicking!
         */
        fun generateSmoothFmcwPeriod(
            startHz: Double,
            bandwidthHz: Double,
            sampleRate: Double = SAMPLE_RATE_HZ.toDouble(),
            length: Int = CHIRP_SAMPLES
        ): DoubleArray {
            val tSec = length.toDouble() / sampleRate
            val centerHz = ((startHz + bandwidthHz * 0.5) / 20.0).roundToInt() * 20.0
            val beta = (bandwidthHz * tSec) * 0.5
            return DoubleArray(length) { n ->
                val t = n.toDouble() / sampleRate
                val phase = 2.0 * PI * centerHz * t - beta * sin(2.0 * PI * t / tSec)
                cos(phase)
            }
        }
    }

    private val fft2400 = MixedRadixFftPlan(CHIRP_SAMPLES)
    private val beamformer = MaxSinrBeamformer(BASEBAND_RATE_HZ)
    private val segmenter = HeartbeatSegmenter(BASEBAND_RATE_HZ)

    private var config: SonarConfig = SonarConfig()
    private var activeMicLabel: String = "Unprocessed"
    private var channelCount: Int = 1
    private var startTimeMs: Long = 0L

    // Reference FMCW chirp phase cancellation factors exp(-j * phi_FMCW(f))
    private var fStartBin = 900
    private var fEndBin = 1100
    private var refConjRe = DoubleArray(CHIRP_SAMPLES)
    private var refConjIm = DoubleArray(CHIRP_SAMPLES)
    private var subcarrierBins = IntArray(SUBCARRIER_COUNT)

    // Sliding 50 ms ring buffers per mic channel
    private var micRings = Array(2) { DoubleArray(CHIRP_SAMPLES) }
    private var ringWritePos = 0
    private var samplesSinceLastHop = 0
    private var totalAudioSamples = 0L
    private var blockIndex = 0L

    // Reusable FFT work arrays (zero allocation per hop)
    private val workRe = DoubleArray(CHIRP_SAMPLES)
    private val workIm = DoubleArray(CHIRP_SAMPLES)

    // Direct speaker-to-mic peak alignment index in circular impulse response
    private var directPeakIndex = 0
    private var directPeakLocked = false

    // Subcarrier feature history for self-supervised Max-SINR beamformer (C = channelCount * SUBCARRIER_COUNT)
    private var totalFeatures = SUBCARRIER_COUNT
    private var featRingRe = Array(SUBCARRIER_COUNT) { DoubleArray(MAX_TRAINING_HISTORY) }
    private var featRingIm = Array(SUBCARRIER_COUNT) { DoubleArray(MAX_TRAINING_HISTORY) }
    private var featMeanRe = DoubleArray(SUBCARRIER_COUNT)
    private var featMeanIm = DoubleArray(SUBCARRIER_COUNT)
    private var featCount = 0
    private var featWriteIdx = 0

    // Learned complex beamforming weights H
    private var weightsRe = DoubleArray(SUBCARRIER_COUNT) { 1.0 / sqrt(SUBCARRIER_COUNT.toDouble()) }
    private var weightsIm = DoubleArray(SUBCARRIER_COUNT)
    private var beamformerTrained = false
    private var beamformerRefined1 = false
    private var beamformerRefined2 = false
    private var beamformerSinrDb = 0f
    private var beamformerIterations = 0

    // Paper Page 10: High-pass filter above 50 CPM (0.833 Hz) on real & imag of beamformed S
    // Plus gentle anti-aliasing LPF at 8 Hz to reject ultrasonic jitter while preserving sharp beat edges
    private val heartHpRe = ButterworthHighPass4(BASEBAND_RATE_HZ, 50.0 / 60.0)
    private val heartHpIm = ButterworthHighPass4(BASEBAND_RATE_HZ, 50.0 / 60.0)
    private val heartLpRe = ButterworthLowPass4(BASEBAND_RATE_HZ, 8.0)
    private val heartLpIm = ButterworthLowPass4(BASEBAND_RATE_HZ, 8.0)

    // Sliding raw beamformed & filtered complex cardiac buffers at 100 Hz
    private val beamformedReWindow = ArrayDeque<Double>(SEGMENT_WINDOW_FRAMES + 16)
    private val beamformedImWindow = ArrayDeque<Double>(SEGMENT_WINDOW_FRAMES + 16)
    private val cardiacReWindow = ArrayDeque<Double>(SEGMENT_WINDOW_FRAMES + 16)
    private val cardiacImWindow = ArrayDeque<Double>(SEGMENT_WINDOW_FRAMES + 16)

    // Respiration extraction state (Kasa circle-fit phase demodulation on central echo-suppressed subcarrier)
    private val respFilterRe = CascadedBandpassFilter(BASEBAND_RATE_HZ, 0.12, 0.58)
    private val respRawRe = ArrayDeque<Double>(RESP_WINDOW_FRAMES + 16)
    private val respRawIm = ArrayDeque<Double>(RESP_WINDOW_FRAMES + 16)
    private val respWaveWindow = ArrayDeque<Double>(RESP_WINDOW_FRAMES + 16)
    private val respFftRe = DoubleArray(RESP_FFT_SIZE)
    private val respFftIm = DoubleArray(RESP_FFT_SIZE)
    private var respDcRe = 0.0
    private var respDcIm = 0.0
    private var respDcInit = false
    private var prevRespPhase = 0.0
    private var hasPrevRespPhase = false
    private var unwrappedRespPhase = 0.0
    private var baselineDispMm = 0.0
    private var prevRespFiltered = 0.0
    private var lastBreathPhase = BreathPhase.NEUTRAL
    private var lastDisplacementMm = 0f
    private var motionEma = 0.0

    // Visual telemetry caches
    private val iqTrail = ArrayDeque<IQPoint>(100)
    private var lastSpectrumDb: List<Float> = emptyList()
    private var lastImpulseProfile: List<Float> = emptyList()
    private var lastCarrierSnrDb = 0f
    private var lastEchoAmplitude = 0f

    // Vital outputs
    private var lastSegmentFractions: List<Float> = emptyList()
    private var accumulatedRrMs = ArrayDeque<Int>(48)
    private var lastWindowRrMs: List<Int> = emptyList()
    private var lastHeartRateBpm: Int? = null
    private var lastInstantHrBpm: Int? = null
    private var lastMeanRrMs: Int? = null
    private var lastSdnnMs: Int? = null
    private var lastRmssdMs: Int? = null
    private var lastRegularity = RhythmRegularity.UNKNOWN
    private var lastHeartConfidence = 0f
    private var totalBeatsDetected = 0

    private val recentBr = ArrayDeque<Double>(5)
    private var smoothedBr: Double? = null
    private var lastBreathConfidence = 0f

    private var lastSegmentationBlock = 0L
    private var lastRespEstimateBlock = 0L

    fun reset(newConfig: SonarConfig, micSourceLabel: String, micChannelCount: Int) {
        config = newConfig
        activeMicLabel = micSourceLabel
        channelCount = micChannelCount.coerceIn(1, 2)
        startTimeMs = System.currentTimeMillis()

        // Precompute smooth C-infinity Cosine-FM reference waveform & its DFT for Eq. 3 equalization
        val f0 = config.startFreqHz.toDouble()
        val bw = config.bandPreset.bandwidthHz.toDouble()
        val refRe = generateSmoothFmcwPeriod(f0, bw, sampleRate.toDouble(), CHIRP_SAMPLES)
        val refIm = DoubleArray(CHIRP_SAMPLES)
        fft2400.transform(refRe, refIm, inverse = false)

        val binHz = sampleRate.toDouble() / CHIRP_SAMPLES.toDouble() // exact 20.0 Hz/bin!
        fStartBin = (f0 / binHz).roundToInt().coerceIn(1, CHIRP_SAMPLES / 2 - 2)
        fEndBin = ((f0 + bw) / binHz).roundToInt().coerceIn(fStartBin + 1, CHIRP_SAMPLES / 2 - 1)

        // Compute passband RMS magnitude for soft-whitened Hann conjugate equalization
        // (prevents noise amplification at minor FM spectral dips while preserving >65 dB echo rejection)
        var bandPowerSum = 0.0
        val bandSpan = (fEndBin - fStartBin).coerceAtLeast(1)
        for (k in fStartBin..fEndBin) {
            bandPowerSum += refRe[k] * refRe[k] + refIm[k] * refIm[k]
        }
        val rmsBandSq = (bandPowerSum / (bandSpan + 1)).coerceAtLeast(1e-9)

        refConjRe.fill(0.0)
        refConjIm.fill(0.0)
        for (k in fStartBin..fEndBin) {
            val u = (k - fStartBin).toDouble() / bandSpan.toDouble()
            val hann = 0.5 * (1.0 - cos(2.0 * PI * u))
            val magSq = refRe[k] * refRe[k] + refIm[k] * refIm[k]
            val denom = sqrt(magSq + rmsBandSq * 0.04).coerceAtLeast(1e-9)
            refConjRe[k] = hann * (refRe[k] / denom)
            refConjIm[k] = hann * (-refIm[k] / denom)
        }

        // Select SUBCARRIER_COUNT evenly spaced bins inside the central 76% of the tapered band
        val subMargin = (bandSpan * 0.12).roundToInt()
        val subStart = (fStartBin + subMargin).coerceAtMost(fEndBin - 1)
        val subEnd = (fEndBin - subMargin).coerceAtLeast(subStart + 1)
        val subSpan = (subEnd - subStart).coerceAtLeast(1)
        for (s in 0 until SUBCARRIER_COUNT) {
            subcarrierBins[s] = subStart + ((s + 0.5) * subSpan / SUBCARRIER_COUNT).toInt()
                .coerceIn(0, subSpan)
        }

        // Reset buffers
        micRings = Array(channelCount) { DoubleArray(CHIRP_SAMPLES) }
        ringWritePos = 0
        samplesSinceLastHop = 0
        totalAudioSamples = 0L
        blockIndex = 0L
        directPeakIndex = 0
        directPeakLocked = false

        totalFeatures = channelCount * SUBCARRIER_COUNT
        featRingRe = Array(totalFeatures) { DoubleArray(MAX_TRAINING_HISTORY) }
        featRingIm = Array(totalFeatures) { DoubleArray(MAX_TRAINING_HISTORY) }
        featMeanRe = DoubleArray(totalFeatures)
        featMeanIm = DoubleArray(totalFeatures)
        featCount = 0
        featWriteIdx = 0

        val initW = 1.0 / sqrt(totalFeatures.toDouble())
        weightsRe = DoubleArray(totalFeatures) { initW }
        weightsIm = DoubleArray(totalFeatures)
        beamformerTrained = false
        beamformerRefined1 = false
        beamformerRefined2 = false
        beamformerSinrDb = 0f
        beamformerIterations = 0

        heartHpRe.reset(); heartHpIm.reset()
        heartLpRe.reset(); heartLpIm.reset()
        beamformedReWindow.clear(); beamformedImWindow.clear()
        cardiacReWindow.clear(); cardiacImWindow.clear()

        respFilterRe.reset()
        respRawRe.clear(); respRawIm.clear()
        respWaveWindow.clear()
        respDcInit = false; respDcRe = 0.0; respDcIm = 0.0
        hasPrevRespPhase = false; prevRespPhase = 0.0
        unwrappedRespPhase = 0.0; baselineDispMm = 0.0
        prevRespFiltered = 0.0; lastBreathPhase = BreathPhase.NEUTRAL
        lastDisplacementMm = 0f; motionEma = 0.0

        iqTrail.clear()
        lastSpectrumDb = emptyList()
        lastImpulseProfile = emptyList()
        lastCarrierSnrDb = 0f
        lastEchoAmplitude = 0f

        lastSegmentFractions = emptyList()
        accumulatedRrMs.clear()
        lastWindowRrMs = emptyList()
        lastHeartRateBpm = null
        lastInstantHrBpm = null
        lastMeanRrMs = null
        lastSdnnMs = null
        lastRmssdMs = null
        lastRegularity = RhythmRegularity.UNKNOWN
        lastHeartConfidence = 0f
        totalBeatsDetected = 0

        recentBr.clear()
        smoothedBr = null
        lastBreathConfidence = 0f
        lastSegmentationBlock = 0L
        lastRespEstimateBlock = 0L
    }

    /**
     * Triggers fresh self-supervised Max-SINR beamformer retraining from the most recent window.
     */
    fun triggerBeamformerRecalibration() {
        beamformerTrained = false
        beamformerRefined1 = false
        beamformerRefined2 = false
        directPeakLocked = false
        accumulatedRrMs.clear()
        totalBeatsDetected = 0
        featCount = min(featCount, 120)
    }

    /**
     * Processes an interleaved PCM 16-bit audio buffer from AudioRecord (mono or stereo at 48 kHz).
     */
    fun processAudioFrame(pcmSamples: ShortArray, sampleCount: Int): VitalTelemetry {
        val frames = sampleCount / channelCount
        for (f in 0 until frames) {
            for (ch in 0 until channelCount) {
                micRings[ch][ringWritePos] = pcmSamples[f * channelCount + ch] / 32768.0
            }
            ringWritePos = (ringWritePos + 1) % CHIRP_SAMPLES
            totalAudioSamples++
            samplesSinceLastHop++

            // Process every ΔT = 10 ms (480 samples) once first full 50 ms block is buffered
            if (totalAudioSamples >= CHIRP_SAMPLES && samplesSinceLastHop >= HOP_SAMPLES) {
                samplesSinceLastHop = 0
                processFmcwHop()
            }
        }
        return buildTelemetrySnapshot()
    }

    /**
     * Executes Eqs. 2–5 (DFT -> Audible Filtering -> Chirp Equalization -> Impulse Response ->
     * Raised-Cosine 1m Echo Suppression -> Subcarrier Extraction) at 100 Hz.
     */
    private fun processFmcwHop() {
        val curBlock = blockIndex
        blockIndex++

        // Sliding window timing offset fraction: (i * ΔT mod T) / T = (curBlock % 5) / 5.0
        val hopShiftPhaseFactor = 2.0 * PI * ((curBlock % 5L).toDouble() / 5.0)
        val cutoffSamples = ((2.0 * config.echoRangeCutoffMeters / SPEED_OF_SOUND_MPS) * sampleRate)
            .roundToInt()
            .coerceIn(40, CHIRP_SAMPLES / 4)

        val currentSubRe = DoubleArray(totalFeatures)
        val currentSubIm = DoubleArray(totalFeatures)

        var sumRespRe = 0.0
        var sumRespIm = 0.0

        for (ch in 0 until channelCount) {
            val ring = micRings[ch]
            // 1. Copy chronological 50 ms block (2400 samples) into FFT work buffer
            for (i in 0 until CHIRP_SAMPLES) {
                workRe[i] = ring[(ringWritePos + i) % CHIRP_SAMPLES]
                workIm[i] = 0.0
            }

            // 2. Eq. 2: DFT of 50 ms block Y^(i,j)(f)
            fft2400.transform(workRe, workIm, inverse = false)

            // Update 16-23 kHz ultrasonic spectrum & carrier SNR on mic 0 periodically
            if (ch == 0 && (curBlock % 4L == 0L)) {
                updateUltrasonicSpectrumMetrics(workRe, workIm)
            }

            // 3. Eq. 3: Filter out audible frequencies & perform frequency-domain equalization:
            //    Psi(f) = exp(-j*phi(f) + j*2*pi*f*(ΔT/T)*i) * Y(f)  for f in [f0, f0 + F]
            for (k in 0 until CHIRP_SAMPLES) {
                if (k in fStartBin..fEndBin) {
                    val yr = workRe[k]
                    val yi = workIm[k]
                    // Multiply by exp(-j*phi(f))
                    val eqR = yr * refConjRe[k] - yi * refConjIm[k]
                    val eqI = yr * refConjIm[k] + yi * refConjRe[k]

                    // Multiply by sliding window timing sync correction exp(-j * 2*pi*k*(i*ΔT/T))
                    val syncAng = -hopShiftPhaseFactor * k
                    val cSync = cos(syncAng)
                    val sSync = sin(syncAng)
                    workRe[k] = eqR * cSync - eqI * sSync
                    workIm[k] = eqR * sSync + eqI * cSync
                } else {
                    workRe[k] = 0.0
                    workIm[k] = 0.0
                }
            }

            // 4. Eq. 4: Inverse DFT -> time-domain acoustic channel impulse response psi^(i,j)(t)
            fft2400.transform(workRe, workIm, inverse = true)

            // Lock direct speaker-to-mic peak lag t_direct so echo suppression aligns with range 0 m
            if (ch == 0 && (!directPeakLocked || curBlock < 15L)) {
                var bestIdx = 0
                var bestMagSq = -1.0
                for (t in 0 until CHIRP_SAMPLES) {
                    val m2 = workRe[t] * workRe[t] + workIm[t] * workIm[t]
                    if (m2 > bestMagSq) {
                        bestMagSq = m2
                        bestIdx = t
                    }
                }
                directPeakIndex = bestIdx
                if (curBlock >= 15L) directPeakLocked = true
            }

            // Save impulse response magnitude vs distance (0..2.0 m) for visualization on mic 0
            if (ch == 0 && (curBlock % 4L == 0L)) {
                updateImpulseProfileVisualization(workRe, workIm)
            }

            // Track near-range echo amplitude
            if (ch == 0) {
                var nearEnergy = 0.0
                val chestStartLag = ((2.0 * 0.15 / SPEED_OF_SOUND_MPS) * sampleRate).roundToInt()
                val chestEndLag = min(cutoffSamples, ((2.0 * 0.85 / SPEED_OF_SOUND_MPS) * sampleRate).roundToInt())
                for (lag in chestStartLag..chestEndLag) {
                    val idx = (directPeakIndex + lag) % CHIRP_SAMPLES
                    nearEnergy += hypot(workRe[idx], workIm[idx])
                }
                val avgNear = nearEnergy / max(1, chestEndLag - chestStartLag + 1)
                val normAmp = (avgNear * 65.0).coerceIn(0.0, 1.0)
                lastEchoAmplitude = (0.85 * lastEchoAmplitude + 0.15 * normAmp).toFloat()
            }

            // 5. Eq. 5: Multipath Echo Suppression using Raised-Cosine Window W(t) of length Td = 2D/c
            //    Preserve lags [-12 .. +cutoffSamples] around direct path; smoothly taper to 0 at D
            val preMargin = 12
            val winLen = cutoffSamples + preMargin
            for (t in 0 until CHIRP_SAMPLES) {
                val relLag = (t - directPeakIndex + CHIRP_SAMPLES) % CHIRP_SAMPLES
                val distLag = if (relLag > CHIRP_SAMPLES - preMargin) relLag - CHIRP_SAMPLES else relLag
                if (distLag in -preMargin..cutoffSamples) {
                    // Raised cosine window centered at Td/2 with roll-off factor 1 (Eq. 5)
                    val u = (distLag + preMargin).toDouble() / winLen.toDouble()
                    val w = 0.5 * (1.0 - cos(2.0 * PI * u))
                    workRe[t] *= w
                    workIm[t] *= w
                } else {
                    workRe[t] = 0.0
                    workIm[t] = 0.0
                }
            }

            // 6. DFT of echo-suppressed impulse response -> Psi_hat^(i,j)(f)
            fft2400.transform(workRe, workIm, inverse = false)

            // Extract SUBCARRIER_COUNT complex frequency channels for beamforming
            val baseOffset = ch * SUBCARRIER_COUNT
            for (s in 0 until SUBCARRIER_COUNT) {
                val bin = subcarrierBins[s]
                val r = workRe[bin]
                val im = workIm[bin]
                val fIdx = baseOffset + s
                currentSubRe[fIdx] = r
                currentSubIm[fIdx] = im

                // Store into training ring for self-supervised Max-SINR optimization
                featRingRe[fIdx][featWriteIdx] = r
                featRingIm[fIdx][featWriteIdx] = im

                // Slow static clutter offset C_{j,f} tracker
                if (featCount == 0) {
                    featMeanRe[fIdx] = r
                    featMeanIm[fIdx] = im
                } else {
                    featMeanRe[fIdx] += 0.008 * (r - featMeanRe[fIdx])
                    featMeanIm[fIdx] += 0.008 * (im - featMeanIm[fIdx])
                }

                // Use single central echo-suppressed subcarrier (~20 kHz) for respiration phase
                // tracking (avoids multi-frequency phase cancellation for chest distance d > 0)
                if (ch == 0 && s == SUBCARRIER_COUNT / 2) {
                    sumRespRe = r
                    sumRespIm = im
                }
            }
        }

        featWriteIdx = (featWriteIdx + 1) % MAX_TRAINING_HISTORY
        if (featCount < MAX_TRAINING_HISTORY) featCount++

        // Record central echo-suppressed subcarrier sample before beamformer triggers
        processRespirationSample(sumRespRe, sumRespIm)

        // 7. Self-Supervised Adaptive Max-SINR Beamformer Training Schedule
        //    Fast initial convergence at 6 s, refinement at 15 s, full 28 s training per paper!
        if (!beamformerTrained && featCount >= BEAMFORMER_INITIAL_TRAIN_FRAMES) {
            runBeamformerOptimization(BEAMFORMER_INITIAL_TRAIN_FRAMES, maxIters = 180)
            beamformerTrained = true
        } else if (beamformerTrained && !beamformerRefined1 && featCount >= BEAMFORMER_REFINEMENT_FRAMES) {
            runBeamformerOptimization(BEAMFORMER_REFINEMENT_FRAMES, maxIters = 220)
            beamformerRefined1 = true
        } else if (beamformerRefined1 && !beamformerRefined2 && featCount >= BEAMFORMER_FULL_TRAIN_FRAMES) {
            runBeamformerOptimization(BEAMFORMER_FULL_TRAIN_FRAMES, maxIters = 260)
            beamformerRefined2 = true
        }

        // 8. Apply Beamforming Matrix H: S(i) = sum_c h_c * (Psi_hat_c(i) - C_c)
        var sRe = 0.0
        var sIm = 0.0
        for (c in 0 until totalFeatures) {
            val dr = currentSubRe[c] - featMeanRe[c]
            val di = currentSubIm[c] - featMeanIm[c]
            sRe += weightsRe[c] * dr - weightsIm[c] * di
            sIm += weightsRe[c] * di + weightsIm[c] * dr
        }

        if (beamformedReWindow.size >= SEGMENT_WINDOW_FRAMES) {
            beamformedReWindow.removeFirst()
            beamformedImWindow.removeFirst()
        }
        beamformedReWindow.addLast(sRe)
        beamformedImWindow.addLast(sIm)

        // 9. Paper Page 10: Extract complex heart rhythm signal S_heart by applying a
        //    high-pass filter (>50 CPM = 0.833 Hz) to BOTH real & imag of beamformed S
        val hRe = heartLpRe.process(heartHpRe.process(sRe))
        val hIm = heartLpIm.process(heartHpIm.process(sIm))

        if (cardiacReWindow.size >= SEGMENT_WINDOW_FRAMES) {
            cardiacReWindow.removeFirst()
            cardiacImWindow.removeFirst()
        }
        cardiacReWindow.addLast(hRe)
        cardiacImWindow.addLast(hIm)

        // 10. Run Rotation-Invariant Heartbeat Segmentation every 0.5 s once beamformer is active
        if (beamformerTrained && (curBlock - lastSegmentationBlock >= 50L)) {
            lastSegmentationBlock = curBlock
            updateCardiacSegmentationAndHrv()
        }

        // 12. Update respiration rate every 0.5 s after 5 s warmup
        if (respRawRe.size >= 500 && (curBlock - lastRespEstimateBlock >= 50L)) {
            lastRespEstimateBlock = curBlock
            updateRespirationRate()
        }
    }

    private fun runBeamformerOptimization(frameCount: Int, maxIters: Int) {
        val count = min(frameCount, featCount)
        val batchRe = Array(totalFeatures) { DoubleArray(count) }
        val batchIm = Array(totalFeatures) { DoubleArray(count) }

        val oldestIdx = (featWriteIdx - count + MAX_TRAINING_HISTORY) % MAX_TRAINING_HISTORY
        for (c in 0 until totalFeatures) {
            for (t in 0 until count) {
                val src = (oldestIdx + t) % MAX_TRAINING_HISTORY
                batchRe[c][t] = featRingRe[c][src]
                batchIm[c][t] = featRingIm[c][src]
            }
        }

        val result = beamformer.optimize(batchRe, batchIm, maxIterations = maxIters)
        weightsRe = result.weightsRe
        weightsIm = result.weightsIm
        beamformerSinrDb = result.sinrDb
        beamformerIterations = result.iterations

        // Replay recent 7 seconds through the newly optimized beamformer H so the cardiac
        // buffer immediately reflects the crisp high-SINR waveform!
        val replayCount = min(SEGMENT_WINDOW_FRAMES, count)
        val replayStart = count - replayCount
        heartHpRe.reset(); heartHpIm.reset()
        heartLpRe.reset(); heartLpIm.reset()
        beamformedReWindow.clear(); beamformedImWindow.clear()
        cardiacReWindow.clear(); cardiacImWindow.clear()

        // Compute mean over replay block for static clutter subtraction
        val mRe = DoubleArray(totalFeatures)
        val mIm = DoubleArray(totalFeatures)
        for (c in 0 until totalFeatures) {
            var sr = 0.0; var si = 0.0
            for (t in replayStart until count) {
                sr += batchRe[c][t]; si += batchIm[c][t]
            }
            mRe[c] = sr / replayCount
            mIm[c] = si / replayCount
        }

        for (t in replayStart until count) {
            var sRe = 0.0; var sIm = 0.0
            for (c in 0 until totalFeatures) {
                val dr = batchRe[c][t] - mRe[c]
                val di = batchIm[c][t] - mIm[c]
                sRe += weightsRe[c] * dr - weightsIm[c] * di
                sIm += weightsRe[c] * di + weightsIm[c] * dr
            }
            beamformedReWindow.addLast(sRe)
            beamformedImWindow.addLast(sIm)
            cardiacReWindow.addLast(heartLpRe.process(heartHpRe.process(sRe)))
            cardiacImWindow.addLast(heartLpIm.process(heartHpIm.process(sIm)))
        }

        accumulatedRrMs.clear()
        updateCardiacSegmentationAndHrv()
    }

    private fun updateCardiacSegmentationAndHrv() {
        val n = min(beamformedReWindow.size, beamformedImWindow.size)
        if (n < 350) return

        // Reject segmentation if carrier SNR is absent or gross body motion dominates
        if (lastCarrierSnrDb < 4.0f || motionEma > 0.72) {
            lastHeartConfidence *= 0.8f
            return
        }

        val rawRe = DoubleArray(n)
        val rawIm = DoubleArray(n)
        run {
            var k = 0
            val rIt = beamformedReWindow.iterator()
            val iIt = beamformedImWindow.iterator()
            while (k < n && rIt.hasNext() && iIt.hasNext()) {
                rawRe[k] = rIt.next()
                rawIm[k] = iIt.next()
                k++
            }
        }

        // Decide between direct Wang et al. complex Max-SINR beamformed output (when spatial /
        // subcarrier beamforming achieves positive SINR on multi-path chest reflections) vs.
        // Kasa circle-fit phase-unwrapped linearization (when co-located heavy breathing on a
        // 1-2 mic smartphone makes linear beamforming SINR < 0 dB with Bessel sideband folding).
        val cleanRe: DoubleArray
        val cleanIm: DoubleArray

        val usePhaseLinearization = beamformerSinrDb < 0.5f && respRawRe.size >= n && respRawIm.size >= n
        if (usePhaseLinearization) {
            // Take the latest n samples of the central echo-suppressed subcarrier (~20 kHz)
            val subRe = DoubleArray(n)
            val subIm = DoubleArray(n)
            val offset = respRawRe.size - n
            val rList = respRawRe.toList()
            val iList = respRawIm.toList()
            var mx = 0.0; var my = 0.0
            for (i in 0 until n) {
                val x = rList[offset + i]
                val y = iList[offset + i]
                subRe[i] = x; subIm[i] = y
                mx += x; my += y
            }
            mx /= n; my /= n

            // Kasa closed-form circle fit recovers exact static clutter center (cx, cy)
            var suu = 0.0; var suv = 0.0; var svv = 0.0
            var suuu = 0.0; var svvv = 0.0; var suvv = 0.0; var svuu = 0.0
            for (i in 0 until n) {
                val u = subRe[i] - mx; val v = subIm[i] - my
                val u2 = u * u; val v2 = v * v
                suu += u2; suv += u * v; svv += v2
                suuu += u2 * u; svvv += v2 * v
                suvv += u * v2; svuu += v * u2
            }
            val det = suu * svv - suv * suv
            val spread = sqrt((suu + svv) / n).coerceAtLeast(1e-9)
            var cx = mx; var cy = my
            if (abs(det) > 1e-18) {
                val rhs1 = 0.5 * (suuu + suvv)
                val rhs2 = 0.5 * (svvv + svuu)
                val a = (rhs1 * svv - rhs2 * suv) / det
                val b = (suu * rhs2 - suv * rhs1) / det
                if (hypot(a, b) <= spread * 6.0) {
                    cx = mx + a; cy = my + b
                }
            }

            // Unwrap phase around circle center -> exact linear (resp + heart) chest displacement
            val unwrapped = DoubleArray(n)
            var prevAng = atan2(subIm[0] - cy, subRe[0] - cx)
            var accAng = prevAng
            unwrapped[0] = accAng
            for (i in 1 until n) {
                val ang = atan2(subIm[i] - cy, subRe[i] - cx)
                var d = ang - prevAng
                while (d > PI) d -= 2.0 * PI
                while (d < -PI) d += 2.0 * PI
                accAng += d
                prevAng = ang
                unwrapped[i] = accAng
            }
            // Remove linear drift
            val slope = (unwrapped[n - 1] - unwrapped[0]) / (n - 1).coerceAtLeast(1)
            for (i in 0 until n) unwrapped[i] -= unwrapped[0] + slope * i

            // Build analytic quadrature pair via zero-phase HPF (>50 CPM) + scaled velocity
            cleanRe = unwrapped
            cleanIm = DoubleArray(n) { i ->
                val prev = if (i > 0) unwrapped[i - 1] else unwrapped[0]
                val next = if (i < n - 1) unwrapped[i + 1] else unwrapped[n - 1]
                (next - prev) * (BASEBAND_RATE_HZ / (4.0 * PI * 1.25))
            }
        } else {
            cleanRe = rawRe
            cleanIm = rawIm
        }

        // Paper Page 10: High-pass (>50 CPM = 0.833 Hz) & gentle 6 Hz LPF on both I & Q
        val filtRe = filterZeroPhaseLowPass(
            filterZeroPhaseHighPass(cleanRe, BASEBAND_RATE_HZ, 50.0 / 60.0),
            BASEBAND_RATE_HZ,
            6.0
        )
        val filtIm = filterZeroPhaseLowPass(
            filterZeroPhaseHighPass(cleanIm, BASEBAND_RATE_HZ, 50.0 / 60.0),
            BASEBAND_RATE_HZ,
            6.0
        )

        // Update displayed I/Q cardiac waveform buffer with the crisp zero-phase cardiac trace
        cardiacReWindow.clear()
        cardiacImWindow.clear()
        for (i in 0 until n) {
            cardiacReWindow.addLast(filtRe[i])
            cardiacImWindow.addLast(filtIm[i])
        }

        // Trim 0.25 s at each edge to discard any residual boundary taper
        val edgeTrim = if (n > 450) 25 else 0
        val reArr = filtRe.copyOfRange(edgeTrim, n - edgeTrim)
        val imArr = if (usePhaseLinearization) {
            DoubleArray(reArr.size)
        } else {
            filtIm.copyOfRange(edgeTrim, n - edgeTrim)
        }

        val segResult = segmenter.segment(
            signalRe = reArr,
            signalIm = imArr,
            allowRotation = !usePhaseLinearization
        )

        // Map boundary positions onto 0..1 normalized display range for Fig. 2 dotted vertical lines
        lastSegmentFractions = segResult.boundaryIndices.map {
            ((it + edgeTrim).toFloat() / n.toFloat()).coerceIn(0f, 1f)
        }

        val snrFactor = ((lastCarrierSnrDb - 3.5f) / 14f).coerceIn(0.2f, 1f)
        val motionFactor = (1.0f - motionEma.toFloat() * 0.85f).coerceIn(0.15f, 1f)
        val conf = (segResult.confidence * snrFactor * motionFactor).coerceIn(0f, 1f)
        lastHeartConfidence = (0.65f * lastHeartConfidence + 0.35f * conf)

        if (segResult.rrIntervalsMs.size >= 2 && conf >= 0.22f) {
            lastWindowRrMs = segResult.rrIntervalsMs
            // Prefer interior beat interval over rightmost window edge to avoid boundary jitter
            val newestRr = if (segResult.rrIntervalsMs.size >= 3) {
                segResult.rrIntervalsMs[segResult.rrIntervalsMs.size - 2]
            } else {
                segResult.rrIntervalsMs.last()
            }
            if (accumulatedRrMs.isEmpty()) {
                segResult.rrIntervalsMs.forEach { rr ->
                    if (accumulatedRrMs.size >= 40) accumulatedRrMs.removeFirst()
                    accumulatedRrMs.addLast(rr)
                    totalBeatsDetected++
                }
            } else {
                if (accumulatedRrMs.size >= 40) accumulatedRrMs.removeFirst()
                accumulatedRrMs.addLast(newestRr)
                totalBeatsDetected++
            }

            val analysisList = if (accumulatedRrMs.size >= 5) {
                accumulatedRrMs.toList()
            } else {
                segResult.rrIntervalsMs
            }

            val rrDoubles = analysisList.map { it.toDouble() }
            val meanRr = rrDoubles.average()
            val avgHr = (60_000.0 / meanRr).roundToInt().coerceIn(45, 160)
            val instHr = (60_000.0 / newestRr.toDouble()).roundToInt().coerceIn(45, 160)

            // SDNN (Standard Deviation of R-R intervals)
            val sdnn = stdDevOf(rrDoubles).roundToInt()

            // RMSSD (Root Mean Square of Successive R-R Differences)
            var sumDiffSq = 0.0
            var diffCount = 0
            for (i in 1 until rrDoubles.size) {
                val d = rrDoubles[i] - rrDoubles[i - 1]
                sumDiffSq += d * d
                diffCount++
            }
            val rmssd = if (diffCount > 0) sqrt(sumDiffSq / diffCount).roundToInt() else 0

            // Rhythm irregularity heuristic informed by paper page 5:
            // AFib shows wide beat-to-beat R-R variation (SDNN ~95-233 ms, CV > 12%),
            // whereas regular sinus rhythm has low beat-to-beat jitter.
            val cv = if (meanRr > 1.0) stdDevOf(rrDoubles) / meanRr else 0.0
            val regularity = when {
                analysisList.size < 4 -> RhythmRegularity.UNKNOWN
                sdnn >= 75 || (rmssd >= 85 && cv >= 0.11) -> RhythmRegularity.IRREGULAR
                sdnn >= 38 || cv >= 0.055 -> RhythmRegularity.VARIABLE
                else -> RhythmRegularity.REGULAR
            }

            lastHeartRateBpm = avgHr
            lastInstantHrBpm = instHr
            lastMeanRrMs = meanRr.roundToInt()
            lastSdnnMs = sdnn
            lastRmssdMs = rmssd
            lastRegularity = regularity
        }
    }

    private fun processRespirationSample(rawRe: Double, rawIm: Double) {
        if (!respDcInit) {
            respDcRe = rawRe
            respDcIm = rawIm
            respDcInit = true
        } else {
            // Slow static-clutter tracker (~8s time constant at 100 Hz) so it sits at circle center
            respDcRe += 0.0015 * (rawRe - respDcRe)
            respDcIm += 0.0015 * (rawIm - respDcIm)
        }

        val dynRe = rawRe - respDcRe
        val dynIm = rawIm - respDcIm
        val dynMag = hypot(dynRe, dynIm)

        // Record normalized I/Q constellation trail every 2nd frame (~50 Hz)
        if (blockIndex % 2L == 0L) {
            val scale = max(dynMag * 1.4, 1e-4)
            val p = IQPoint(
                i = (dynRe / scale).coerceIn(-1.15, 1.15).toFloat(),
                q = (dynIm / scale).coerceIn(-1.15, 1.15).toFloat()
            )
            if (iqTrail.size >= 90) iqTrail.removeFirst()
            iqTrail.addLast(p)
        }

        val wrapped = if (dynMag > 1e-8) atan2(dynIm, dynRe) else prevRespPhase
        var delta = 0.0
        if (hasPrevRespPhase) {
            delta = wrapped - prevRespPhase
            while (delta > PI) delta -= 2.0 * PI
            while (delta < -PI) delta += 2.0 * PI
        } else {
            hasPrevRespPhase = true
        }
        prevRespPhase = wrapped

        // Motion artifact detection from large sudden phase jumps
        val stepNorm = (abs(delta) / 1.1).coerceIn(0.0, 1.5)
        motionEma = 0.94 * motionEma + 0.06 * stepNorm

        val gatedDelta = delta.coerceIn(-0.8, 0.8)
        unwrappedRespPhase += gatedDelta

        val dispMm = (config.wavelengthMm.toDouble() / (4.0 * PI)) * unwrappedRespPhase
        baselineDispMm += 0.002 * (dispMm - baselineDispMm)
        val relDisp = dispMm - baselineDispMm
        lastDisplacementMm = relDisp.toFloat()

        val filtDisp = respFilterRe.process(relDisp)
        val slope = filtDisp - prevRespFiltered
        prevRespFiltered = filtDisp
        lastBreathPhase = when {
            abs(filtDisp) < 0.015 && abs(slope) < 0.0015 -> BreathPhase.NEUTRAL
            slope > 0.0005 -> BreathPhase.INHALING
            slope < -0.0005 -> BreathPhase.EXHALING
            else -> lastBreathPhase
        }

        if (respRawRe.size >= RESP_WINDOW_FRAMES) {
            respRawRe.removeFirst()
            respRawIm.removeFirst()
            respWaveWindow.removeFirst()
        }
        respRawRe.addLast(rawRe)
        respRawIm.addLast(rawIm)
        respWaveWindow.addLast(filtDisp)
    }

    private fun updateRespirationRate() {
        val n = min(respRawRe.size, respRawIm.size)
        if (n < 400 || lastCarrierSnrDb < 4.0f) return

        // Downsample 100 Hz complex subcarrier by 2 -> 50 Hz
        val dsLen = n / 2
        val xs = DoubleArray(dsLen)
        val ys = DoubleArray(dsLen)
        val listRe = respRawRe.toList()
        val listIm = respRawIm.toList()
        var mx = 0.0; var my = 0.0
        for (i in 0 until dsLen) {
            val x = listRe[i * 2]
            val y = listIm[i * 2]
            xs[i] = x; ys[i] = y
            mx += x; my += y
        }
        mx /= dsLen; my /= dsLen

        // Kasa closed-form algebraic circle fit to recover exact static clutter center (cx, cy)
        // Eliminates Bessel 2nd-harmonic distortion on large (~3+ rad) chest breathing arcs!
        var suu = 0.0; var suv = 0.0; var svv = 0.0
        var suuu = 0.0; var svvv = 0.0; var suvv = 0.0; var svuu = 0.0
        for (i in 0 until dsLen) {
            val u = xs[i] - mx
            val v = ys[i] - my
            val u2 = u * u
            val v2 = v * v
            suu += u2; suv += u * v; svv += v2
            suuu += u2 * u; svvv += v2 * v
            suvv += u * v2; svuu += v * u2
        }
        val det = suu * svv - suv * suv
        val rhs1 = 0.5 * (suuu + suvv)
        val rhs2 = 0.5 * (svvv + svuu)
        val spread = sqrt((suu + svv) / dsLen).coerceAtLeast(1e-9)
        var cx = mx
        var cy = my
        if (abs(det) > 1e-18) {
            val a = (rhs1 * svv - rhs2 * suv) / det
            val b = (suu * rhs2 - suv * rhs1) / det
            val offsetDist = hypot(a, b)
            // Sanity-clamp circle center within 6x cloud spread so noisy collinear arcs stay stable
            if (offsetDist <= spread * 6.0) {
                cx = mx + a
                cy = my + b
            }
        }

        // Unwrap phase around fitted circle center -> exact linear chest breathing waveform!
        val phaseSignal = DoubleArray(dsLen)
        var prevAng = atan2(ys[0] - cy, xs[0] - cx)
        var accAng = prevAng
        phaseSignal[0] = accAng
        for (i in 1 until dsLen) {
            val ang = atan2(ys[i] - cy, xs[i] - cx)
            var d = ang - prevAng
            while (d > PI) d -= 2.0 * PI
            while (d < -PI) d += 2.0 * PI
            accAng += d
            prevAng = ang
            phaseSignal[i] = accAng
        }

        // Remove linear trend & DC mean, apply Hann window, and run 2048-pt FFT
        val slopeTrend = (phaseSignal[dsLen - 1] - phaseSignal[0]) / (dsLen - 1).coerceAtLeast(1)
        var meanP = 0.0
        for (i in 0 until dsLen) {
            phaseSignal[i] -= phaseSignal[0] + slopeTrend * i
            meanP += phaseSignal[i]
        }
        meanP /= dsLen

        respFftRe.fill(0.0); respFftIm.fill(0.0)
        var energy = 0.0
        val invDen = 1.0 / (dsLen - 1).coerceAtLeast(1)
        for (i in 0 until dsLen) {
            val v = phaseSignal[i] - meanP
            energy += v * v
            val w = 0.5 * (1.0 - cos(2.0 * PI * i * invDen))
            respFftRe[i] = v * w
        }
        if (sqrt(energy / dsLen) < 1e-4) return

        SignalMath.fftRadix2(respFftRe, respFftIm, inverse = false)

        val binHz = 50.0 / RESP_FFT_SIZE
        val minBin = (0.12 / binHz).toInt().coerceAtLeast(1)
        val maxBin = (0.55 / binHz).toInt().coerceAtMost(RESP_FFT_SIZE / 2 - 2)
        val noiseEndBin = (1.10 / binHz).toInt().coerceAtMost(RESP_FFT_SIZE / 2 - 1)
        val bandLen = maxBin - minBin + 1
        val mags = DoubleArray(bandLen)
        var peakIdx = 0
        var peakMag = 0.0
        for (k in 0 until bandLen) {
            val mag = hypot(respFftRe[minBin + k], respFftIm[minBin + k])
            mags[k] = mag
            if (mag > peakMag) {
                peakMag = mag
                peakIdx = k
            }
        }

        val peakBinGlobal = minBin + peakIdx
        val lobeExclusionBins = (0.14 / binHz).toInt().coerceAtLeast(4)
        var outLobeSum = 0.0
        var outLobeCount = 0
        for (b in minBin..noiseEndBin) {
            if (abs(b - peakBinGlobal) > lobeExclusionBins) {
                outLobeSum += hypot(respFftRe[b], respFftIm[b])
                outLobeCount++
            }
        }
        val noiseMean = if (outLobeCount > 0) (outLobeSum / outLobeCount).coerceAtLeast(1e-9) else 1e-9
        val peakToNoise = peakMag / noiseMean
        val rawConf = ((peakToNoise - 1.8) / 4.5).toFloat().coerceIn(0f, 1f)
        val snrFactor = ((lastCarrierSnrDb - 3.5f) / 14f).coerceIn(0.2f, 1f)
        val conf = (rawConf * snrFactor).coerceIn(0f, 1f)
        lastBreathConfidence = 0.7f * lastBreathConfidence + 0.3f * conf

        if (conf >= 0.25f) {
            val offset = SignalMath.parabolicPeakOffset(mags, peakIdx)
            val freqHz = (minBin + peakIdx + offset) * binHz
            val brpm = freqHz * 60.0
            if (recentBr.size >= 5) recentBr.removeFirst()
            recentBr.addLast(brpm)
            val med = SignalMath.median(recentBr.toList())
            smoothedBr = smoothedBr?.let { it * 0.70 + med * 0.30 } ?: med
        }
    }

    private fun updateUltrasonicSpectrumMetrics(fftRe: DoubleArray, fftIm: DoubleArray) {
        val binHz = sampleRate.toDouble() / CHIRP_SAMPLES.toDouble() // 20 Hz/bin
        val dispStart = (SPECTRUM_MIN_HZ / binHz).toInt().coerceAtLeast(1)
        val dispEnd = (SPECTRUM_MAX_HZ / binHz).toInt().coerceAtMost(CHIRP_SAMPLES / 2 - 1)
        val step = 3 // ~117 display points across 16–23 kHz

        val outDb = ArrayList<Float>((dispEnd - dispStart) / step + 2)
        val inBandDb = ArrayList<Double>()
        val outBandDb = ArrayList<Double>()

        var bin = dispStart
        while (bin <= dispEnd) {
            val mag = hypot(fftRe[bin], fftIm[bin]) / (CHIRP_SAMPLES * 0.5)
            val db = (20.0 * log10(mag.coerceAtLeast(1e-6))).coerceIn(-96.0, 0.0)
            outDb.add(db.toFloat())
            if (bin in fStartBin..fEndBin) {
                inBandDb.add(db)
            } else {
                outBandDb.add(db)
            }
            bin += step
        }

        val signalMedian = if (inBandDb.isNotEmpty()) SignalMath.median(inBandDb) else -90.0
        val noiseMedian = if (outBandDb.isNotEmpty()) SignalMath.median(outBandDb) else -90.0
        val snr = (signalMedian - noiseMedian).coerceIn(0.0, 55.0)
        lastCarrierSnrDb = (0.75 * lastCarrierSnrDb + 0.25 * snr).toFloat()
        lastSpectrumDb = outDb
    }

    private fun updateImpulseProfileVisualization(impRe: DoubleArray, impIm: DoubleArray) {
        // Show 0.0 m .. 2.0 m round-trip distance profile (2.0 m -> 560 samples at 48 kHz)
        val maxLagSamples = ((2.0 * IMPULSE_DISPLAY_MAX_M / SPEED_OF_SOUND_MPS) * sampleRate)
            .roundToInt()
            .coerceIn(64, CHIRP_SAMPLES / 2)
        val displayBins = 80
        val profile = ArrayList<Float>(displayBins)
        var maxVal = 1e-6
        val raw = DoubleArray(displayBins)

        for (b in 0 until displayBins) {
            val s0 = (b * maxLagSamples) / displayBins
            val s1 = max(s0 + 1, ((b + 1) * maxLagSamples) / displayBins)
            var peak = 0.0
            for (lag in s0 until s1) {
                val idx = (directPeakIndex + lag) % CHIRP_SAMPLES
                val m = hypot(impRe[idx], impIm[idx])
                if (m > peak) peak = m
            }
            raw[b] = peak
            if (peak > maxVal) maxVal = peak
        }
        for (b in 0 until displayBins) {
            profile.add((raw[b] / maxVal).toFloat().coerceIn(0f, 1f))
        }
        lastImpulseProfile = profile
    }

    private fun buildTelemetrySnapshot(): VitalTelemetry {
        val elapsedSec = ((System.currentTimeMillis() - startTimeMs) / 1000L).toInt().coerceAtLeast(0)
        val motionNorm = motionEma.toFloat().coerceIn(0f, 1f)
        val trainProgress = (featCount.toFloat() / BEAMFORMER_INITIAL_TRAIN_FRAMES.toFloat()).coerceIn(0f, 1f)

        val lockState = when {
            lastCarrierSnrDb < 4.0f && elapsedSec >= 2 -> SonarLockState.WEAK_ECHO
            motionNorm > 0.72f -> SonarLockState.MOTION_ARTIFACT
            !beamformerTrained -> SonarLockState.CALIBRATING_BEAMFORMER
            lastHeartRateBpm != null || smoothedBr != null -> SonarLockState.LOCKED
            else -> SonarLockState.CALIBRATING_BEAMFORMER
        }

        val (normCardRe, normCardIm) = normalizeDualTrace(cardiacReWindow, cardiacImWindow, maxPoints = 160)

        return VitalTelemetry(
            isRunning = true,
            lockState = lockState,
            heartRateBpm = lastHeartRateBpm,
            instantHeartRateBpm = lastInstantHrBpm,
            latestRrIntervalMs = accumulatedRrMs.lastOrNull() ?: lastWindowRrMs.lastOrNull(),
            meanRrIntervalMs = lastMeanRrMs,
            sdnnMs = lastSdnnMs,
            rmssdMs = lastRmssdMs,
            detectedBeatCount = totalBeatsDetected,
            rhythmRegularity = lastRegularity,
            heartConfidence = lastHeartConfidence.coerceIn(0f, 1f),
            breathingRateBrpm = smoothedBr?.let { (it * 10.0).roundToInt() / 10f },
            breathConfidence = lastBreathConfidence.coerceIn(0f, 1f),
            breathPhase = lastBreathPhase,
            carrierSnrDb = lastCarrierSnrDb,
            beamformerSinrDb = beamformerSinrDb,
            beamformerProgress = trainProgress,
            beamformerTrained = beamformerTrained,
            beamformerIterations = beamformerIterations,
            echoAmplitude = lastEchoAmplitude,
            chestDisplacementMm = lastDisplacementMm,
            motionIndex = motionNorm,
            activeMicSourceLabel = activeMicLabel,
            activeMicChannelCount = channelCount,
            elapsedSeconds = elapsedSec,
            cardiacInPhaseWave = normCardRe,
            cardiacQuadratureWave = normCardIm,
            beatSegmentFractions = lastSegmentFractions,
            rrIntervalsMs = accumulatedRrMs.toList(),
            impulseResponseProfile = lastImpulseProfile,
            impulseMaxDistanceMeters = IMPULSE_DISPLAY_MAX_M,
            respirationWave = decimateTailNormalized(respWaveWindow, maxPoints = 150, stride = 6),
            ultrasonicSpectrumDb = lastSpectrumDb,
            spectrumFreqStartHz = SPECTRUM_MIN_HZ,
            spectrumFreqEndHz = SPECTRUM_MAX_HZ,
            iqTrail = iqTrail.toList(),
            errorMessage = null
        )
    }

    private fun normalizeDualTrace(
        reBuf: ArrayDeque<Double>,
        imBuf: ArrayDeque<Double>,
        maxPoints: Int
    ): Pair<List<Float>, List<Float>> {
        val n = min(reBuf.size, imBuf.size)
        if (n < 2) return emptyList<Float>() to emptyList()
        val reList = reBuf.toList()
        val imList = imBuf.toList()
        val skip = if (n > 450) 50 else 0
        val avail = n - skip
        val stride = max(1, avail / maxPoints)

        val outRe = ArrayList<Double>(maxPoints)
        val outIm = ArrayList<Double>(maxPoints)
        var maxAbs = 1e-5
        var idx = skip
        while (idx < n) {
            val r = reList[idx]
            val im = imList[idx]
            outRe.add(r)
            outIm.add(im)
            val a = max(abs(r), abs(im))
            if (a > maxAbs) maxAbs = a
            idx += stride
        }
        return outRe.map { (it / maxAbs).toFloat().coerceIn(-1f, 1f) } to
            outIm.map { (it / maxAbs).toFloat().coerceIn(-1f, 1f) }
    }

    private fun decimateTailNormalized(
        source: ArrayDeque<Double>,
        maxPoints: Int,
        stride: Int
    ): List<Float> {
        if (source.isEmpty()) return emptyList()
        val list = source.toList()
        val takeCount = min(list.size, maxPoints * stride)
        val start = list.size - takeCount
        val sampled = ArrayList<Double>(maxPoints)
        var maxAbs = 1e-4
        var idx = start
        while (idx < list.size) {
            val v = list[idx]
            sampled.add(v)
            val a = abs(v)
            if (a > maxAbs) maxAbs = a
            idx += stride
        }
        return sampled.map { (it / maxAbs).toFloat().coerceIn(-1f, 1f) }
    }
}
