package com.example.sonar

import kotlin.math.abs
import kotlin.math.ln
import kotlin.math.max
import kotlin.math.sqrt
import kotlin.random.Random

/**
 * Self-Supervised Adaptive Maximum-SINR Beamformer implementing Wang et al. (2021) Eqs. 7–10.
 *
 * Combines complex echo-suppressed FMCW frequency responses across microphones and subcarriers:
 *   S(t) = sum_c h_c * Psi_c(t)
 *
 * Maximizes the self-supervised objective (Eq. 10) using stochastic gradient ascent with dropout:
 *   L(H) = log( ||Re(S_heart)||^2 + ||Im(S_heart)||^2 + k * sum |Re(S_heart) * Im(S_heart)| )
 *        - log( ||S_resp||^2 + ||S_noise||^2 + gamma * max(|S_heart|^2) )
 *
 * Hyperparameters directly from paper Methods:
 *   - k = 2.0 (in-phase / quadrature coherence constraint)
 *   - gamma = 0.2 (envelope peak regularization penalizing abrupt motion impulses)
 *   - dropout probability p = 0.6 (probabilistic weight update preventing noise overfitting)
 *   - Resp band: < 50 CPM (0.833 Hz)
 *   - Heart band: 55–150 CPM (0.917–2.50 Hz)
 *   - Noise band: > 150 CPM (2.50 Hz)
 */
class MaxSinrBeamformer(
    private val sampleRateHz: Double = 100.0
) {
    data class TrainingResult(
        val weightsRe: DoubleArray,
        val weightsIm: DoubleArray,
        val sinrDb: Float,
        val iterations: Int
    )

    companion object {
        private const val K_COHERENCE = 2.0
        private const val GAMMA_PEAK_REG = 0.2
        private const val DROPOUT_UPDATE_PROB = 0.6
        private const val RESP_CUTOFF_HZ = 50.0 / 60.0      // 50 CPM
        private const val HEART_LOW_HZ = 55.0 / 60.0        // 55 CPM (allows 50-60 BPM per paper)
        private const val HEART_HIGH_HZ = 150.0 / 60.0      // 150 CPM
        private const val NOISE_CUTOFF_HZ = 150.0 / 60.0    // > 150 CPM
    }

    /**
     * Trains complex beamforming weights H = (weightsRe, weightsIm) over a batch of C channels
     * (microphones x ultrasonic subcarriers) and T time frames at 100 Hz.
     *
     * Note: Because filtering is linear, we filter each complex channel once into resp, heart,
     * and noise subspaces, making exact analytic gradient ascent super fast on mobile CPUs.
     */
    fun optimize(
        channelRe: Array<DoubleArray>,
        channelIm: Array<DoubleArray>,
        maxIterations: Int = 260,
        seed: Int = 42
    ): TrainingResult {
        val cCount = channelRe.size
        if (cCount == 0 || channelRe[0].size < 150) {
            return TrainingResult(DoubleArray(cCount) { 1.0 / max(1, cCount) }, DoubleArray(cCount), 0f, 0)
        }
        val tCount = channelRe[0].size
        // Trim initial filter transient (first 50 samples = 0.5 s) from objective evaluation
        val evalStart = minOf(50, tCount / 5)
        val evalLen = (tCount - evalStart).coerceAtLeast(1)

        // 1. Subtract static clutter mean per channel & normalize scale
        val normScale = DoubleArray(cCount)
        val respRe = Array(cCount) { DoubleArray(evalLen) }
        val respIm = Array(cCount) { DoubleArray(evalLen) }
        val heartRe = Array(cCount) { DoubleArray(evalLen) }
        val heartIm = Array(cCount) { DoubleArray(evalLen) }
        val noiseRe = Array(cCount) { DoubleArray(evalLen) }
        val noiseIm = Array(cCount) { DoubleArray(evalLen) }

        for (c in 0 until cCount) {
            val rawR = channelRe[c]
            val rawI = channelIm[c]
            var meanR = 0.0
            var meanI = 0.0
            for (t in 0 until tCount) {
                meanR += rawR[t]
                meanI += rawI[t]
            }
            meanR /= tCount
            meanI /= tCount

            var power = 0.0
            val centeredR = DoubleArray(tCount)
            val centeredI = DoubleArray(tCount)
            for (t in 0 until tCount) {
                val cr = rawR[t] - meanR
                val ci = rawI[t] - meanI
                centeredR[t] = cr
                centeredI[t] = ci
                power += cr * cr + ci * ci
            }
            val rms = sqrt(power / tCount).coerceAtLeast(1e-7)
            normScale[c] = rms
            val invRms = 1.0 / rms
            for (t in 0 until tCount) {
                centeredR[t] *= invRms
                centeredI[t] *= invRms
            }

            // Pre-filter into the three proxy bands (Eq. 8)
            val rR = filterBatchLowPass(centeredR, sampleRateHz, RESP_CUTOFF_HZ)
            val rI = filterBatchLowPass(centeredI, sampleRateHz, RESP_CUTOFF_HZ)
            val hR = filterBatchBandPass(centeredR, sampleRateHz, HEART_LOW_HZ, HEART_HIGH_HZ)
            val hI = filterBatchBandPass(centeredI, sampleRateHz, HEART_LOW_HZ, HEART_HIGH_HZ)
            val nR = filterBatchHighPass(centeredR, sampleRateHz, NOISE_CUTOFF_HZ)
            val nI = filterBatchHighPass(centeredI, sampleRateHz, NOISE_CUTOFF_HZ)

            for (t in 0 until evalLen) {
                val src = t + evalStart
                respRe[c][t] = rR[src]
                respIm[c][t] = rI[src]
                heartRe[c][t] = hR[src]
                heartIm[c][t] = hI[src]
                noiseRe[c][t] = nR[src]
                noiseIm[c][t] = nI[src]
            }
        }

        // 2. Initialize weights H using per-channel heart-to-interference ratio (warm start!)
        val wRe = DoubleArray(cCount)
        val wIm = DoubleArray(cCount)
        for (c in 0 until cCount) {
            var hPow = 1e-9
            var iPow = 1e-9
            for (t in 0 until evalLen) {
                hPow += heartRe[c][t] * heartRe[c][t] + heartIm[c][t] * heartIm[c][t]
                iPow += respRe[c][t] * respRe[c][t] + respIm[c][t] * respIm[c][t] +
                    noiseRe[c][t] * noiseRe[c][t] + noiseIm[c][t] * noiseIm[c][t]
            }
            wRe[c] = sqrt(hPow / iPow)
            wIm[c] = 0.0
        }
        normalizeWeights(wRe, wIm)

        // Preallocated combined signal buffers
        val sHeartRe = DoubleArray(evalLen)
        val sHeartIm = DoubleArray(evalLen)
        val sRespRe = DoubleArray(evalLen)
        val sRespIm = DoubleArray(evalLen)
        val sNoiseRe = DoubleArray(evalLen)
        val sNoiseIm = DoubleArray(evalLen)

        val gradRe = DoubleArray(cCount)
        val gradIm = DoubleArray(cCount)

        val rng = Random(seed)
        var stepSize = 0.45
        var bestObj = Double.NEGATIVE_INFINITY
        var bestWRe = wRe.copyOf()
        var bestWIm = wIm.copyOf()
        var bestSinrLinear = 1.0
        var lastImproveCheck = Double.NEGATIVE_INFINITY
        var executedIters = 0

        // 3. Stochastic Gradient Ascent with Dropout (p = 0.6) & Adaptive Step Decay
        for (iter in 0 until maxIterations) {
            executedIters = iter + 1
            sHeartRe.fill(0.0); sHeartIm.fill(0.0)
            sRespRe.fill(0.0); sRespIm.fill(0.0)
            sNoiseRe.fill(0.0); sNoiseIm.fill(0.0)

            // Forward projection: S = H * Psi
            for (c in 0 until cCount) {
                val wr = wRe[c]
                val wi = wIm[c]
                val hRc = heartRe[c]; val hIc = heartIm[c]
                val rRc = respRe[c]; val rIc = respIm[c]
                val nRc = noiseRe[c]; val nIc = noiseIm[c]
                for (t in 0 until evalLen) {
                    sHeartRe[t] += wr * hRc[t] - wi * hIc[t]
                    sHeartIm[t] += wr * hIc[t] + wi * hRc[t]
                    sRespRe[t] += wr * rRc[t] - wi * rIc[t]
                    sRespIm[t] += wr * rIc[t] + wi * rRc[t]
                    sNoiseRe[t] += wr * nRc[t] - wi * nIc[t]
                    sNoiseIm[t] += wr * nIc[t] + wi * nRc[t]
                }
            }

            // Compute Eq. 10 numerator & denominator
            var heartEnergy = 0.0
            var coherenceSum = 0.0
            var respEnergy = 0.0
            var noiseEnergy = 0.0
            var maxHeartSq = 0.0
            var maxHeartIdx = 0

            for (t in 0 until evalLen) {
                val hr = sHeartRe[t]
                val hi = sHeartIm[t]
                val hSq = hr * hr + hi * hi
                heartEnergy += hSq
                coherenceSum += abs(hr * hi)
                if (hSq > maxHeartSq) {
                    maxHeartSq = hSq
                    maxHeartIdx = t
                }
                val rr = sRespRe[t]; val ri = sRespIm[t]
                respEnergy += rr * rr + ri * ri
                val nr = sNoiseRe[t]; val ni = sNoiseIm[t]
                noiseEnergy += nr * nr + ni * ni
            }

            val num = (heartEnergy + K_COHERENCE * coherenceSum).coerceAtLeast(1e-12)
            val den = (respEnergy + noiseEnergy + GAMMA_PEAK_REG * maxHeartSq * evalLen * 0.08)
                .coerceAtLeast(1e-12)
            val obj = ln(num) - ln(den)

            if (obj > bestObj) {
                bestObj = obj
                bestWRe = wRe.copyOf()
                bestWIm = wIm.copyOf()
                bestSinrLinear = heartEnergy / (respEnergy + noiseEnergy).coerceAtLeast(1e-12)
            }

            // Adaptive step halving every 45 iterations if no improvement (paper: halve when stagnant)
            if (iter > 0 && iter % 45 == 0) {
                if (bestObj <= lastImproveCheck + 1e-4) {
                    stepSize *= 0.5
                    if (stepSize < 0.025) break
                }
                lastImproveCheck = bestObj
            }

            // Analytic gradient dL / d(wRe_c, wIm_c) with dropout p = 0.6
            val invNum = 1.0 / num
            val invDen = 1.0 / den
            val peakWeight = GAMMA_PEAK_REG * evalLen * 0.08

            var gradNormSq = 0.0
            for (c in 0 until cCount) {
                if (rng.nextDouble() > DROPOUT_UPDATE_PROB) {
                    gradRe[c] = 0.0
                    gradIm[c] = 0.0
                    continue
                }

                val hRc = heartRe[c]; val hIc = heartIm[c]
                val rRc = respRe[c]; val rIc = respIm[c]
                val nRc = noiseRe[c]; val nIc = noiseIm[c]

                var dNumR = 0.0
                var dNumI = 0.0
                var dDenR = 0.0
                var dDenI = 0.0

                for (t in 0 until evalLen) {
                    val hr = sHeartRe[t]
                    val hi = sHeartIm[t]

                    // d(||S_heart||^2) / d(wr, wi)
                    dNumR += 2.0 * (hr * hRc[t] + hi * hIc[t])
                    dNumI += 2.0 * (hi * hRc[t] - hr * hIc[t])

                    // d(k * |hr * hi|) / d(wr, wi)
                    val sgn = if (hr * hi >= 0.0) K_COHERENCE else -K_COHERENCE
                    dNumR += sgn * (hi * hRc[t] + hr * hIc[t])
                    dNumI += sgn * (hr * hRc[t] - hi * hIc[t])

                    // d(||S_resp||^2 + ||S_noise||^2) / d(wr, wi)
                    val rr = sRespRe[t]; val ri = sRespIm[t]
                    val nr = sNoiseRe[t]; val ni = sNoiseIm[t]
                    dDenR += 2.0 * (rr * rRc[t] + ri * rIc[t] + nr * nRc[t] + ni * nIc[t])
                    dDenI += 2.0 * (ri * rRc[t] - rr * rIc[t] + ni * nRc[t] - nr * nIc[t])
                }

                // Peak envelope regularization gradient at maxHeartIdx (Eq. 10)
                val pkHr = sHeartRe[maxHeartIdx]
                val pkHi = sHeartIm[maxHeartIdx]
                dDenR += 2.0 * peakWeight * (pkHr * hRc[maxHeartIdx] + pkHi * hIc[maxHeartIdx])
                dDenI += 2.0 * peakWeight * (pkHi * hRc[maxHeartIdx] - pkHr * hIc[maxHeartIdx])

                val gr = dNumR * invNum - dDenR * invDen
                val gi = dNumI * invNum - dDenI * invDen
                gradRe[c] = gr
                gradIm[c] = gi
                gradNormSq += gr * gr + gi * gi
            }

            val gradNorm = sqrt(gradNormSq).coerceAtLeast(1e-9)
            val scale = stepSize / gradNorm
            for (c in 0 until cCount) {
                wRe[c] += gradRe[c] * scale
                wIm[c] += gradIm[c] * scale
            }
            normalizeWeights(wRe, wIm)
        }

        // Rescale optimal weights back to unnormalized subcarrier space
        for (c in 0 until cCount) {
            bestWRe[c] /= normScale[c]
            bestWIm[c] /= normScale[c]
        }
        normalizeWeights(bestWRe, bestWIm)

        val sinrDb = (10.0 * kotlin.math.log10(bestSinrLinear.coerceAtLeast(1e-3))).toFloat()
            .coerceIn(-15f, 35f)

        return TrainingResult(
            weightsRe = bestWRe,
            weightsIm = bestWIm,
            sinrDb = sinrDb,
            iterations = executedIters
        )
    }

    private fun normalizeWeights(wRe: DoubleArray, wIm: DoubleArray) {
        var normSq = 0.0
        for (i in wRe.indices) {
            normSq += wRe[i] * wRe[i] + wIm[i] * wIm[i]
        }
        val norm = sqrt(normSq).coerceAtLeast(1e-12)
        for (i in wRe.indices) {
            wRe[i] /= norm
            wIm[i] /= norm
        }
    }
}
