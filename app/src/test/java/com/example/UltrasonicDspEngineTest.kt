package com.example

import com.example.sonar.FmcwBandPreset
import com.example.sonar.HeartbeatSegmenter
import com.example.sonar.MixedRadixFftPlan
import com.example.sonar.SonarConfig
import com.example.sonar.SonarLockState
import com.example.sonar.UltrasonicDspEngine
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.sin

class UltrasonicDspEngineTest {

    @Test
    fun mixedRadix2400FftRoundTripIsExact() {
        val n = UltrasonicDspEngine.CHIRP_SAMPLES
        val plan = MixedRadixFftPlan(n)
        val origR = DoubleArray(n) { i -> cos(2.0 * PI * 937.0 * i / n) + 0.4 * sin(2.0 * PI * 1051.0 * i / n) }
        val origI = DoubleArray(n) { i -> 0.3 * cos(2.0 * PI * 42.0 * i / n) }

        val r = origR.copyOf()
        val im = origI.copyOf()
        plan.transform(r, im, inverse = false)
        plan.transform(r, im, inverse = true)

        var maxErr = 0.0
        for (i in 0 until n) {
            val e = maxOf(abs(r[i] - origR[i]), abs(im[i] - origI[i]))
            if (e > maxErr) maxErr = e
        }
        assertTrue("Expected mixed-radix 2400 round-trip error < 1e-10, got $maxErr", maxErr < 1e-10)
    }

    @Test
    fun rotationInvariantSegmenterRecoversIrregularBeatsUnderBreathingRotation() {
        val fs = 100.0
        val segmenter = HeartbeatSegmenter(fs)

        // Irregular AFib-like beat intervals (ms): 620, 940, 560, 860, 680, 920
        val trueRrMs = listOf(620, 940, 560, 860, 680, 920)
        val beatTimesSec = ArrayList<Double>()
        var tCur = 0.45
        beatTimesSec.add(tCur)
        for (rr in trueRrMs) {
            tCur += rr / 1000.0
            beatTimesSec.add(tCur)
        }
        val totalSamples = ((tCur + 0.50) * fs).toInt()
        val sigRe = DoubleArray(totalSamples)
        val sigIm = DoubleArray(totalSamples)

        // Synthesize realistic pulsatile heartbeat waveforms modulated by a slow breathing rotation exp(j*phi_breath(t))
        for (k in 0 until totalSamples) {
            val t = k / fs
            var pulse = 0.0
            for (bt in beatTimesSec) {
                val dt = t - bt
                // Biphasic apical impulse shape (~120 ms width)
                pulse += exp(-(dt * dt) / (2.0 * 0.045 * 0.045)) -
                    0.45 * exp(-((dt - 0.09) * (dt - 0.09)) / (2.0 * 0.055 * 0.055))
            }
            // Residual breathing rotation shifts energy back and forth between In-Phase & Quadrature (Fig. 2!)
            val rotAngle = 1.9 * sin(2.0 * PI * 0.23 * t)
            sigRe[k] = pulse * cos(rotAngle)
            sigIm[k] = pulse * sin(rotAngle)
        }

        val result = segmenter.segment(sigRe, sigIm)
        assertTrue(
            "Expected >= 4 segmented R-R intervals, got ${result.rrIntervalsMs}",
            result.rrIntervalsMs.size >= 4
        )
        assertTrue(
            "Expected high segmentation confidence, got ${result.confidence}",
            result.confidence > 0.45f
        )

        // Verify mean R-R and variability (irregularity SDNN > 90 ms) are captured
        val meanTrue = trueRrMs.average()
        val meanEst = result.rrIntervalsMs.average()
        assertTrue(
            "Mean R-R error too large: est=$meanEst ms vs true=$meanTrue ms (RRs=${result.rrIntervalsMs})",
            abs(meanEst - meanTrue) < 85.0
        )
        val estMin = result.rrIntervalsMs.min()
        val estMax = result.rrIntervalsMs.max()
        assertTrue(
            "Expected irregular R-R spread >= 180 ms, got range [$estMin..$estMax] (${result.rrIntervalsMs})",
            (estMax - estMin) >= 180
        )
    }

    @Test
    fun smoothFmcwWaveformHasZeroBoundaryClickAndSilentAudibleBand() {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ
        val n = UltrasonicDspEngine.CHIRP_SAMPLES
        val preset = FmcwBandPreset.SMOOTH_18_5_21_1
        val wave = UltrasonicDspEngine.generateSmoothFmcwPeriod(
            startHz = preset.startHz.toDouble(),
            bandwidthHz = preset.bandwidthHz.toDouble(),
            sampleRate = sampleRate.toDouble(),
            length = n
        )

        // Check exact periodic C-infinity continuity across the 50 ms wrap boundary:
        // cos(2*pi*fc*(-t) - beta*sin(-2*pi*t/T)) == cos(phi(t)) => wave[n - k] == wave[k]
        for (k in 1..8) {
            val wrapErr = abs(wave[n - k] - wave[k])
            assertTrue(
                "Expected seamless periodic wrap at offset $k, got error $wrapErr",
                wrapErr < 1e-10
            )
        }

        // Verify audible band (20 Hz .. 16 kHz) has essentially zero leakage (< -75 dB vs passband)
        val fft = MixedRadixFftPlan(n)
        val re = wave.copyOf()
        val im = DoubleArray(n)
        fft.transform(re, im, inverse = false)

        val binHz = sampleRate.toDouble() / n.toDouble()
        val audibleEndBin = (16_000.0 / binHz).toInt()
        val passStartBin = (preset.startHz / binHz).toInt()
        val passEndBin = (preset.endHz / binHz).toInt()

        var maxAudible = 0.0
        for (k in 1..audibleEndBin) {
            val mag = kotlin.math.hypot(re[k], im[k])
            if (mag > maxAudible) maxAudible = mag
        }
        var maxPass = 0.0
        for (k in passStartBin..passEndBin) {
            val mag = kotlin.math.hypot(re[k], im[k])
            if (mag > maxPass) maxPass = mag
        }
        val rejectionDb = 20.0 * kotlin.math.log10((maxPass / maxAudible.coerceAtLeast(1e-12)))
        assertTrue(
            "Expected audible band (<16 kHz) rejection > 75 dB, got $rejectionDb dB",
            rejectionDb > 75.0
        )
    }

    @Test
    fun fullFmcwPipelineExtractsHeartRateRrAndBreathingThroughDistantEchoes() {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ
        val chirpLen = UltrasonicDspEngine.CHIRP_SAMPLES // 2400 = 50 ms
        val preset = FmcwBandPreset.SMOOTH_18_5_21_1

        // Precompute looping smooth C-infinity Cosine-FM waveform
        val txChirp = UltrasonicDspEngine.generateSmoothFmcwPeriod(
            startHz = preset.startHz.toDouble(),
            bandwidthHz = preset.bandwidthHz.toDouble(),
            sampleRate = sampleRate.toDouble(),
            length = chirpLen
        )

        val engine = UltrasonicDspEngine(sampleRate)
        val config = SonarConfig(
            bandPreset = preset,
            echoRangeCutoffMeters = 1.0f
        )
        engine.reset(config, "UnitTest", micChannelCount = 2)

        // Acoustic geometry:
        // - Direct path: 0 m (lag 0)
        // - Subject chest at 0.50 m -> round-trip delay = 1.0 / 343 = 2.915 ms (~140 samples)
        //   Breathing: 15.0 BrPM (0.25 Hz), 3.5 mm displacement
        //   Heartbeat: 75 BPM (800 ms R-R), 0.7 mm pulsatile motion
        // - Distant interferer at 1.45 m (> 1.0 m cutoff!) -> lag ~406 samples, moving at 114 BPM
        val targetBrpm = 15.0
        val targetRespHz = targetBrpm / 60.0
        val targetBpm = 75.0
        val targetHeartHz = targetBpm / 60.0
        val centerLambdaMm = 343_000.0 / 20_000.0

        val framesPerChunk = UltrasonicDspEngine.HOP_SAMPLES * 4 // 40 ms stereo
        val totalSeconds = 11
        val totalChunks = (totalSeconds * sampleRate) / framesPerChunk
        val pcmStereo = ShortArray(framesPerChunk * 2)

        var sampleIdx = 0L
        var lastTelemetry = engine.processAudioFrame(ShortArray(0), 0)

        for (chunk in 0 until totalChunks) {
            for (f in 0 until framesPerChunk) {
                val t = sampleIdx.toDouble() / sampleRate

                // Physiological chest displacement (mm)
                val respDispMm = 3.5 * sin(2.0 * PI * targetRespHz * t)
                val heartDispMm = 0.70 * sin(2.0 * PI * targetHeartHz * t) +
                    0.25 * sin(4.0 * PI * targetHeartHz * t)
                val totalChestDispMm = respDispMm + heartDispMm

                // Round-trip propagation sample delay for chest at 0.50 m + chest micro-displacement
                val chestDelaySamples = (2.0 * (0.50 + totalChestDispMm / 1000.0) / 343.0) * sampleRate

                // Distant interferer at 1.45 m (> 1.0 m echo suppression cutoff!)
                val distantDispMm = 4.0 * sin(2.0 * PI * 1.9 * t)
                val distantDelaySamples = (2.0 * (1.45 + distantDispMm / 1000.0) / 343.0) * sampleRate

                // Helper to sample looping chirp with fractional linear interpolation
                fun sampleDelayedTx(delaySamples: Double): Double {
                    var pos = (sampleIdx.toDouble() - delaySamples) % chirpLen
                    if (pos < 0.0) pos += chirpLen
                    val i0 = pos.toInt() % chirpLen
                    val i1 = (i0 + 1) % chirpLen
                    val frac = pos - pos.toInt()
                    return txChirp[i0] * (1.0 - frac) + txChirp[i1] * frac
                }

                val direct = 0.50 * sampleDelayedTx(0.0)
                // Mic 0 & Mic 1 have slight 4 cm spatial separation (like smart speaker array)
                val chestMic0 = 0.24 * sampleDelayedTx(chestDelaySamples)
                val chestMic1 = 0.24 * sampleDelayedTx(chestDelaySamples + 5.6)
                val distantEcho = 0.28 * sampleDelayedTx(distantDelaySamples)

                val s0 = (direct + chestMic0 + distantEcho).coerceIn(-0.98, 0.98)
                val s1 = (direct + chestMic1 + distantEcho).coerceIn(-0.98, 0.98)

                pcmStereo[f * 2] = (s0 * 28_000.0).toInt().toShort()
                pcmStereo[f * 2 + 1] = (s1 * 28_000.0).toInt().toShort()
                sampleIdx++
            }
            lastTelemetry = engine.processAudioFrame(pcmStereo, pcmStereo.size)
        }

        assertTrue("Beamformer should have converged", lastTelemetry.beamformerTrained)
        assertTrue(
            "Expected carrier SNR > 8 dB, got ${lastTelemetry.carrierSnrDb}",
            lastTelemetry.carrierSnrDb > 8f
        )
        assertTrue(
            "Expected LOCKED state, got ${lastTelemetry.lockState}",
            lastTelemetry.lockState == SonarLockState.LOCKED
        )
        assertNotNull("Expected breathing rate estimate", lastTelemetry.breathingRateBrpm)
        assertNotNull("Expected heart rate estimate", lastTelemetry.heartRateBpm)
        assertNotNull("Expected mean R-R interval", lastTelemetry.meanRrIntervalMs)

        val brErr = abs(lastTelemetry.breathingRateBrpm!! - targetBrpm)
        val hrErr = abs(lastTelemetry.heartRateBpm!! - targetBpm)
        assertTrue(
            "Breathing rate ${lastTelemetry.breathingRateBrpm} too far from $targetBrpm BrPM",
            brErr < 2.5
        )
        assertTrue(
            "Heart rate ${lastTelemetry.heartRateBpm} BPM (mean RR ${lastTelemetry.meanRrIntervalMs} ms, " +
                "RRs=${lastTelemetry.rrIntervalsMs}, SINR=${lastTelemetry.beamformerSinrDb} dB, " +
                "conf=${lastTelemetry.heartConfidence}) too far from $targetBpm BPM",
            hrErr < 8.0
        )
    }

    @Test
    fun multiPathMaxSinrBeamformerSeparatesHeartFromBreathingAndDistantEchoes() {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ
        val chirpLen = UltrasonicDspEngine.CHIRP_SAMPLES
        val preset = FmcwBandPreset.PAPER_18_22

        val txChirp = UltrasonicDspEngine.generateSmoothFmcwPeriod(
            startHz = preset.startHz.toDouble(),
            bandwidthHz = preset.bandwidthHz.toDouble(),
            sampleRate = sampleRate.toDouble(),
            length = chirpLen
        )

        val engine = UltrasonicDspEngine(sampleRate)
        engine.reset(
            SonarConfig(bandPreset = preset, echoRangeCutoffMeters = 1.0f),
            "MultiPathTest",
            micChannelCount = 2
        )

        // Wang et al. Eq. 6 multi-path torso model:
        // - Precordial apical heart path at 0.44 m: 68 BPM (882 ms R-R), 0.7 mm pulse + 0.6 mm residual breath
        // - Abdominal/lung breathing path at 0.62 m: 14 BrPM, 2.5 mm breath (spatially distinct!)
        // - Distant interferer at 1.50 m (> 1.0 m cutoff!)
        val targetBpm = 68.0
        val targetHeartHz = targetBpm / 60.0
        val targetRespHz = 14.0 / 60.0

        val framesPerChunk = UltrasonicDspEngine.HOP_SAMPLES * 4
        val totalChunks = (11 * sampleRate) / framesPerChunk
        val pcmStereo = ShortArray(framesPerChunk * 2)

        var sampleIdx = 0L
        var lastTelemetry = engine.processAudioFrame(ShortArray(0), 0)

        for (chunk in 0 until totalChunks) {
            for (f in 0 until framesPerChunk) {
                val t = sampleIdx.toDouble() / sampleRate

                val heartDispMm = 0.70 * sin(2.0 * PI * targetHeartHz * t) +
                    0.25 * sin(4.0 * PI * targetHeartHz * t)
                val precordialDispMm = 0.60 * sin(2.0 * PI * targetRespHz * t) + heartDispMm
                val lungRespDispMm = 2.5 * sin(2.0 * PI * targetRespHz * t)
                val distantDispMm = 4.0 * sin(2.0 * PI * 1.9 * t)

                val heartDelay = (2.0 * (0.44 + precordialDispMm / 1000.0) / 343.0) * sampleRate
                val lungDelay = (2.0 * (0.62 + lungRespDispMm / 1000.0) / 343.0) * sampleRate
                val distantDelay = (2.0 * (1.50 + distantDispMm / 1000.0) / 343.0) * sampleRate

                fun sampleDelayedTx(delaySamples: Double): Double {
                    var pos = (sampleIdx.toDouble() - delaySamples) % chirpLen
                    if (pos < 0.0) pos += chirpLen
                    val i0 = pos.toInt() % chirpLen
                    val i1 = (i0 + 1) % chirpLen
                    val frac = pos - pos.toInt()
                    return txChirp[i0] * (1.0 - frac) + txChirp[i1] * frac
                }

                val direct = 0.45 * sampleDelayedTx(0.0)
                val heartMic0 = 0.22 * sampleDelayedTx(heartDelay)
                val heartMic1 = 0.22 * sampleDelayedTx(heartDelay + 4.2)
                val lungMic0 = 0.20 * sampleDelayedTx(lungDelay)
                val lungMic1 = 0.20 * sampleDelayedTx(lungDelay + 7.8)
                val distantEcho = 0.25 * sampleDelayedTx(distantDelay)

                val s0 = (direct + heartMic0 + lungMic0 + distantEcho).coerceIn(-0.98, 0.98)
                val s1 = (direct + heartMic1 + lungMic1 + distantEcho).coerceIn(-0.98, 0.98)

                pcmStereo[f * 2] = (s0 * 28_000.0).toInt().toShort()
                pcmStereo[f * 2 + 1] = (s1 * 28_000.0).toInt().toShort()
                sampleIdx++
            }
            lastTelemetry = engine.processAudioFrame(pcmStereo, pcmStereo.size)
        }

        assertTrue("Beamformer should converge", lastTelemetry.beamformerTrained)
        assertTrue(
            "Expected positive Max-SINR beamformer SINR on multi-path chest, got ${lastTelemetry.beamformerSinrDb} dB",
            lastTelemetry.beamformerSinrDb > 0.5f
        )
        assertNotNull("Expected heart rate estimate", lastTelemetry.heartRateBpm)
        val hrErr = abs(lastTelemetry.heartRateBpm!! - targetBpm)
        assertTrue(
            "Multi-path heart rate ${lastTelemetry.heartRateBpm} BPM (mean RR ${lastTelemetry.meanRrIntervalMs} ms, " +
                "SINR=${lastTelemetry.beamformerSinrDb} dB, RRs=${lastTelemetry.rrIntervalsMs}) too far from $targetBpm BPM",
            hrErr < 8.0
        )
    }
}
