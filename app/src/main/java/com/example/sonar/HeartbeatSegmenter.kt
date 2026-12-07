package com.example.sonar

import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Rotation-Invariant Complex Heartbeat Segmenter implementing Wang et al. (2021) Eqs. 11–15.
 *
 * Key principle from the paper:
 * Residual respiration motion rotates the complex heartbeat signal back and forth between the
 * in-phase (real) and quadrature (imag) components. By finding beat boundary points where
 * adjacent segments s_i and s_{i+1} minimize the rotation-invariant distance:
 *
 *   exp(j*theta) = sqrt( (s_i . s_{i+1}*) / (s_{i+1} . s_i*) )     [Eq. 11, 14]
 *   d(s_i, s_{i+1}) = ||s_i - s_{i+1}^(rot)||^2 / ||s_i + s_{i+1}^(rot)||^2   [Eq. 15]
 *
 * after linear-interpolation length normalization, this segments BOTH regular and irregular
 * heart rhythms (such as atrial fibrillation) without assuming periodic heartbeats!
 */
class HeartbeatSegmenter(
    private val sampleRateHz: Double = 100.0
) {
    data class SegmentationResult(
        val boundaryIndices: List<Int>,
        val beatMidpoints: List<Double>,
        val rrIntervalsMs: List<Int>,
        val averageDistance: Float,
        val confidence: Float
    )

    companion object {
        // Physiological R-R range: 380 ms (~158 BPM) to 1320 ms (~45 BPM)
        private const val MIN_RR_MS = 380
        private const val MAX_RR_MS = 1320
        // Quantize DP candidate boundary grid to 20 ms (2 samples at 100 Hz) for real-time speed
        // then refine midpoints to exact 10 ms sample resolution!
        private const val GRID_STEP_SAMPLES = 2
    }

    /**
     * Computes rotation-invariant normalized distance d(s1, s2) between two complex segments
     * after interpolating the shorter segment to match the longer segment's length (Eqs. 11-15).
     */
    fun rotationInvariantDistance(
        s1Re: DoubleArray,
        s1Im: DoubleArray,
        s2Re: DoubleArray,
        s2Im: DoubleArray,
        allowRotation: Boolean = true
    ): Double {
        val len1 = s1Re.size
        val len2 = s2Re.size
        if (len1 < 4 || len2 < 4) return 2.0

        val targetLen = max(len1, len2)
        val aR: DoubleArray
        val aI: DoubleArray
        val bR: DoubleArray
        val bI: DoubleArray

        if (len1 == targetLen) {
            aR = s1Re; aI = s1Im
            bR = interpolateLinear(s2Re, targetLen)
            bI = interpolateLinear(s2Im, targetLen)
        } else {
            aR = interpolateLinear(s1Re, targetLen)
            aI = interpolateLinear(s1Im, targetLen)
            bR = s2Re; bI = s2Im
        }

        // Remove per-segment DC bias so residual slow baseline shift doesn't distort rotation
        var meanAR = 0.0; var meanAI = 0.0; var meanBR = 0.0; var meanBI = 0.0
        for (i in 0 until targetLen) {
            meanAR += aR[i]; meanAI += aI[i]
            meanBR += bR[i]; meanBI += bI[i]
        }
        meanAR /= targetLen; meanAI /= targetLen
        meanBR /= targetLen; meanBI /= targetLen

        // Compute inner product z = sum(a_k * conj(b_k)) -> optimal rotation angle theta = arg(z)
        // Note: In Eq. 14, exp(j*theta) = sqrt( (x . y*) / (y . x*) ) = exp(j * arg(x . y*))!
        var dotRe = 0.0
        var dotIm = 0.0
        var energyA = 0.0
        var energyB = 0.0
        for (i in 0 until targetLen) {
            val ar = aR[i] - meanAR
            val ai = aI[i] - meanAI
            val br = bR[i] - meanBR
            val bi = bI[i] - meanBI
            // a * conj(b) = (ar + j ai)(br - j bi) = (ar*br + ai*bi) + j(ai*br - ar*bi)
            dotRe += ar * br + ai * bi
            dotIm += ai * br - ar * bi
            energyA += ar * ar + ai * ai
            energyB += br * br + bi * bi
        }

        if (energyA < 1e-10 || energyB < 1e-10) return 2.0

        val theta = if (allowRotation) atan2(dotIm, dotRe) else 0.0
        val cosT = cos(theta)
        val sinT = sin(theta)

        // Normalize amplitudes mildly so distance compares waveform shape robustly
        val scaleB = sqrt(energyA / energyB)
        var diffSq = 0.0
        var sumSq = 0.0
        for (i in 0 until targetLen) {
            val ar = aR[i] - meanAR
            val ai = aI[i] - meanAI
            val br = (bR[i] - meanBR) * scaleB
            val bi = (bI[i] - meanBI) * scaleB

            val rotBR = br * cosT - bi * sinT
            val rotBI = br * sinT + bi * cosT

            val dr = ar - rotBR
            val di = ai - rotBI
            val sr = ar + rotBR
            val si = ai + rotBI

            diffSq += dr * dr + di * di
            sumSq += sr * sr + si * si
        }

        return if (sumSq < 1e-12) 2.0 else (diffSq / sumSq).coerceIn(0.0, 2.0)
    }

    /**
     * Non-iterative Dynamic Programming segmentation over a complex cardiac signal window.
     * Simultaneously discovers optimal beat boundaries (allowing irregular R-R lengths from
     * 380 ms to 1320 ms) and per-segment phase rotation due to residual breathing motion.
     */
    fun segment(
        signalRe: DoubleArray,
        signalIm: DoubleArray,
        allowRotation: Boolean = true
    ): SegmentationResult {
        val n = min(signalRe.size, signalIm.size)
        val minLen = ((MIN_RR_MS / 1000.0) * sampleRateHz).roundToInt().coerceAtLeast(20)
        val maxLen = ((MAX_RR_MS / 1000.0) * sampleRateHz).roundToInt()

        if (n < minLen * 3) {
            return SegmentationResult(emptyList(), emptyList(), emptyList(), 2f, 0f)
        }

        // Normalize complex signal to unit RMS so boundary costs are scale-invariant
        var powerSum = 0.0
        for (i in 0 until n) {
            powerSum += signalRe[i] * signalRe[i] + signalIm[i] * signalIm[i]
        }
        val rms = sqrt(powerSum / n)
        if (rms < 1e-9) {
            return SegmentationResult(emptyList(), emptyList(), emptyList(), 2f, 0f)
        }
        val invRms = 1.0 / rms
        val normRe = DoubleArray(n) { signalRe[it] * invRms }
        val normIm = DoubleArray(n) { signalIm[it] * invRms }

        // Quantize candidate split points onto a 20 ms grid for real-time DP
        val gridCount = (n / GRID_STEP_SAMPLES) + 1
        val minStepG = max(1, minLen / GRID_STEP_SAMPLES)
        val maxStepG = max(minStepG + 1, maxLen / GRID_STEP_SAMPLES)
        val lenRange = maxStepG - minStepG + 1

        // dp[endG][lenIdx] = cumulative rotation-invariant transition cost reaching `endG`
        // with last segment length = (minStepG + lenIdx) * GRID_STEP_SAMPLES
        val inf = 1e9
        val dp = Array(gridCount) { DoubleArray(lenRange) { inf } }
        val prevLenIdx = Array(gridCount) { IntArray(lenRange) { -1 } }
        val beatCountAt = Array(gridCount) { IntArray(lenRange) { 0 } }

        // Allow the first full beat to start near the beginning (within 0..maxStepG/2)
        val maxStartG = min(gridCount - minStepG - 1, maxStepG / 2)
        for (startG in 0..maxStartG step 2) {
            for (lIdx in 0 until lenRange) {
                val segG = minStepG + lIdx
                val endG = startG + segG
                if (endG < gridCount) {
                    // Slight preference for starting near a local envelope minimum (trough)
                    val sIdx = startG * GRID_STEP_SAMPLES
                    val eIdx = min(n - 1, endG * GRID_STEP_SAMPLES)
                    val envPenalty = 0.015 * (
                        (normRe[sIdx] * normRe[sIdx] + normIm[sIdx] * normIm[sIdx]) +
                            (normRe[eIdx] * normRe[eIdx] + normIm[eIdx] * normIm[eIdx])
                        )
                    if (envPenalty < dp[endG][lIdx]) {
                        dp[endG][lIdx] = envPenalty
                        prevLenIdx[endG][lIdx] = -2 - startG // encodes initial startG
                        beatCountAt[endG][lIdx] = 1
                    }
                }
            }
        }

        fun sliceRe(g0: Int, g1: Int): DoubleArray {
            val a = (g0 * GRID_STEP_SAMPLES).coerceIn(0, n)
            val b = (g1 * GRID_STEP_SAMPLES).coerceIn(a, n)
            return normRe.copyOfRange(a, b)
        }

        fun sliceIm(g0: Int, g1: Int): DoubleArray {
            val a = (g0 * GRID_STEP_SAMPLES).coerceIn(0, n)
            val b = (g1 * GRID_STEP_SAMPLES).coerceIn(a, n)
            return normIm.copyOfRange(a, b)
        }

        // Helper for unbiased mean pairwise distance: sum(d_i) / max(1, beats - 1)
        fun meanCost(g: Int, lIdx: Int): Double {
            val b = beatCountAt[g][lIdx]
            if (b <= 0) return inf
            return if (b == 1) dp[g][lIdx] else dp[g][lIdx] / (b - 1).toDouble()
        }

        // DP transition: compare segment [midG..endG] against previous segment [prevG..midG]
        for (midG in minStepG until gridCount - minStepG) {
            // Keep top 3 incoming states ranked by mean transition cost (not raw cumulative sum!)
            // plus best 1-beat initial state if midG is still in the start region.
            var best1Idx = -1; var best1Cost = inf
            var best2Idx = -1; var best2Cost = inf
            var best3Idx = -1; var best3Cost = inf
            var bestInitIdx = -1; var bestInitCost = inf

            for (pIdx in 0 until lenRange) {
                val b = beatCountAt[midG][pIdx]
                if (b <= 0) continue
                if (b == 1) {
                    val c = dp[midG][pIdx]
                    if (c < bestInitCost) {
                        bestInitCost = c
                        bestInitIdx = pIdx
                    }
                } else {
                    val c = dp[midG][pIdx] / (b - 1).toDouble()
                    if (c < best1Cost) {
                        best3Cost = best2Cost; best3Idx = best2Idx
                        best2Cost = best1Cost; best2Idx = best1Idx
                        best1Cost = c; best1Idx = pIdx
                    } else if (c < best2Cost) {
                        best3Cost = best2Cost; best3Idx = best2Idx
                        best2Cost = c; best2Idx = pIdx
                    } else if (c < best3Cost) {
                        best3Cost = c; best3Idx = pIdx
                    }
                }
            }

            val activePrevs = IntArray(4) { -1 }
            var activeCount = 0
            if (best1Idx >= 0) activePrevs[activeCount++] = best1Idx
            if (best2Idx >= 0) activePrevs[activeCount++] = best2Idx
            if (best3Idx >= 0) activePrevs[activeCount++] = best3Idx
            if (bestInitIdx >= 0) activePrevs[activeCount++] = bestInitIdx
            if (activeCount == 0) continue

            for (a in 0 until activeCount) {
                val pIdx = activePrevs[a]
                val prevCost = dp[midG][pIdx]
                val prevSegG = minStepG + pIdx
                val prevStartG = midG - prevSegG
                if (prevStartG < 0) continue

                val sPrevRe = sliceRe(prevStartG, midG)
                val sPrevIm = sliceIm(prevStartG, midG)
                val prevBeats = beatCountAt[midG][pIdx]

                // Evaluate every 20 ms candidate length so all true R-R intervals are reachable
                for (lIdx in 0 until lenRange) {
                    val curSegG = minStepG + lIdx
                    val endG = midG + curSegG
                    if (endG >= gridCount) break

                    val sCurRe = sliceRe(midG, endG)
                    val sCurIm = sliceIm(midG, endG)
                    val dist = rotationInvariantDistance(
                        sPrevRe,
                        sPrevIm,
                        sCurRe,
                        sCurIm,
                        allowRotation = allowRotation
                    )

                    val newBeats = prevBeats + 1
                    val newCost = (if (prevBeats == 1) 0.0 else prevCost) + dist
                    val normNew = newCost / (newBeats - 1).toDouble()
                    val normCur = meanCost(endG, lIdx)

                    if (normNew < normCur) {
                        dp[endG][lIdx] = newCost
                        prevLenIdx[endG][lIdx] = pIdx
                        beatCountAt[endG][lIdx] = newBeats
                    }
                }
            }
        }

        // Backtrack from the best terminal state near the end of the window
        var bestEndG = -1
        var bestEndLIdx = -1
        var bestAvgCost = inf
        val minTerminalG = max(minStepG * 2, gridCount - maxStepG)
        for (endG in minTerminalG until gridCount) {
            for (lIdx in 0 until lenRange) {
                val beats = beatCountAt[endG][lIdx]
                if (beats >= 3) {
                    val avg = dp[endG][lIdx] / (beats - 1).toDouble()
                    if (avg < bestAvgCost) {
                        bestAvgCost = avg
                        bestEndG = endG
                        bestEndLIdx = lIdx
                    }
                }
            }
        }

        if (bestEndG < 0) {
            return SegmentationResult(emptyList(), emptyList(), emptyList(), 2f, 0f)
        }

        val gridBoundaries = ArrayList<Int>()
        var curG = bestEndG
        var curLIdx = bestEndLIdx
        while (curLIdx >= 0 && curG >= 0) {
            gridBoundaries.add(curG)
            val prevL = prevLenIdx[curG][curLIdx]
            val segG = minStepG + curLIdx
            curG -= segG
            if (prevL <= -2) {
                gridBoundaries.add(curG.coerceAtLeast(0))
                break
            }
            curLIdx = prevL
        }
        gridBoundaries.reverse()

        val sampleBoundaries = gridBoundaries.map { (it * GRID_STEP_SAMPLES).coerceIn(0, n - 1) }

        // Per paper page 11: "Once we identified each beat segment, we chose its midpoint
        // as the timing for the corresponding heartbeat, which we then used to compute
        // the heart rate and R-R intervals."
        val midpoints = ArrayList<Double>()
        for (i in 0 until sampleBoundaries.lastIndex) {
            val a = sampleBoundaries[i]
            val b = sampleBoundaries[i + 1]
            if (b > a) {
                midpoints.add((a + b) * 0.5)
            }
        }

        val rrIntervalsMs = ArrayList<Int>()
        for (i in 0 until midpoints.lastIndex) {
            val rrMs = (((midpoints[i + 1] - midpoints[i]) / sampleRateHz) * 1000.0).roundToInt()
            if (rrMs in MIN_RR_MS..MAX_RR_MS) {
                rrIntervalsMs.add(rrMs)
            }
        }

        // Convert mean rotation-invariant distance into [0..1] segmentation confidence:
        // dist ~ 0.05..0.25 = crisp matching heartbeats; dist >= 0.90 = uncorrelated noise
        val avgDist = bestAvgCost.toFloat().coerceIn(0f, 2f)
        val confidence = ((0.95f - avgDist) / 0.78f).coerceIn(0f, 1f)

        return SegmentationResult(
            boundaryIndices = sampleBoundaries,
            beatMidpoints = midpoints,
            rrIntervalsMs = rrIntervalsMs,
            averageDistance = avgDist,
            confidence = confidence
        )
    }

    private fun interpolateLinear(src: DoubleArray, targetLen: Int): DoubleArray {
        if (src.size == targetLen) return src
        if (src.isEmpty() || targetLen <= 0) return DoubleArray(0)
        if (src.size == 1) return DoubleArray(targetLen) { src[0] }

        val out = DoubleArray(targetLen)
        val scale = (src.size - 1).toDouble() / (targetLen - 1).coerceAtLeast(1)
        for (i in 0 until targetLen) {
            val pos = i * scale
            val idx0 = pos.toInt().coerceIn(0, src.lastIndex - 1)
            val frac = pos - idx0
            out[i] = src[idx0] * (1.0 - frac) + src[idx0 + 1] * frac
        }
        return out
    }
}
