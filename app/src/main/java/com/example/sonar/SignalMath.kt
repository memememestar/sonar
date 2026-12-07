package com.example.sonar

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.ln
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Zero-allocation precomputed Mixed-Radix Cooley-Tukey FFT plan supporting composite sizes
 * factored into {2, 3, 5} (specifically N = 2400 = 2^5 * 3 * 5^2 for exact 50 ms FMCW chirps
 * at 48 kHz without zero-padding spectral leakage).
 */
class MixedRadixFftPlan(val n: Int) {
    private val factors: IntArray
    private val bufR = DoubleArray(n)
    private val bufI = DoubleArray(n)
    private val fwdCos: Array<DoubleArray>
    private val fwdSin: Array<DoubleArray>
    private val invCos: Array<DoubleArray>
    private val invSin: Array<DoubleArray>

    // Small fixed DFT tables for radices 2, 3, 5
    private val cos3 = cos(2.0 * PI / 3.0)
    private val sin3 = sin(2.0 * PI / 3.0)
    private val cos5a = cos(2.0 * PI / 5.0)
    private val sin5a = sin(2.0 * PI / 5.0)
    private val cos5b = cos(4.0 * PI / 5.0)
    private val sin5b = sin(4.0 * PI / 5.0)

    init {
        val list = ArrayList<Int>()
        var rem = n
        while (rem % 2 == 0) { list.add(2); rem /= 2 }
        while (rem % 3 == 0) { list.add(3); rem /= 3 }
        while (rem % 5 == 0) { list.add(5); rem /= 5 }
        require(rem == 1) { "MixedRadixFftPlan requires 2,3,5-smooth size, got $n (rem=$rem)" }
        factors = list.toIntArray()

        // Precompute Stockham stage twiddle factors
        fwdCos = Array(factors.size) { DoubleArray(n) }
        fwdSin = Array(factors.size) { DoubleArray(n) }
        invCos = Array(factors.size) { DoubleArray(n) }
        invSin = Array(factors.size) { DoubleArray(n) }

        var m = 1
        for (stage in factors.indices) {
            val r = factors[stage]
            val q = n / (r * m)
            val fc = fwdCos[stage]
            val fs = fwdSin[stage]
            val ic = invCos[stage]
            val isin = invSin[stage]
            // Twiddle for k in 0 until m, p in 0 until r: exp(-j * 2*pi * p * k / (r * m))
            val denom = (r * m).toDouble()
            for (k in 0 until m) {
                for (p in 0 until r) {
                    val idx = k * r + p
                    val ang = 2.0 * PI * p * k / denom
                    val c = cos(ang)
                    val s = sin(ang)
                    fc[idx] = c
                    fs[idx] = -s
                    ic[idx] = c
                    isin[idx] = s
                }
            }
            m *= r
            @Suppress("UNUSED_VARIABLE")
            val unused = q
        }
    }

    /**
     * Computes in-place Stockham auto-sort Mixed-Radix FFT (or IFFT when [inverse] = true).
     * Zero allocations per call.
     */
    fun transform(real: DoubleArray, imag: DoubleArray, inverse: Boolean = false) {
        require(real.size == n && imag.size == n)
        var inR = real
        var inI = imag
        var outR = bufR
        var outI = bufI

        val sgn = if (inverse) 1.0 else -1.0
        val twCosTable = if (inverse) invCos else fwdCos
        val twSinTable = if (inverse) invSin else fwdSin

        var m = 1
        for (stage in factors.indices) {
            val r = factors[stage]
            val q = n / (r * m)
            val tc = twCosTable[stage]
            val ts = twSinTable[stage]

            when (r) {
                2 -> {
                    for (k in 0 until m) {
                        val c1 = tc[k * 2 + 1]
                        val s1 = ts[k * 2 + 1]
                        for (j in 0 until q) {
                            val i0 = j * m + k
                            val i1 = (j + q) * m + k
                            val x0r = inR[i0]; val x0i = inI[i0]
                            val t1r = inR[i1]; val t1i = inI[i1]
                            val x1r = t1r * c1 - t1i * s1
                            val x1i = t1r * s1 + t1i * c1

                            val o0 = (2 * j) * m + k
                            val o1 = (2 * j + 1) * m + k
                            outR[o0] = x0r + x1r; outI[o0] = x0i + x1i
                            outR[o1] = x0r - x1r; outI[o1] = x0i - x1i
                        }
                    }
                }
                3 -> {
                    val s3 = sgn * sin3
                    for (k in 0 until m) {
                        val c1 = tc[k * 3 + 1]; val s1 = ts[k * 3 + 1]
                        val c2 = tc[k * 3 + 2]; val s2 = ts[k * 3 + 2]
                        for (j in 0 until q) {
                            val i0 = j * m + k
                            val i1 = (j + q) * m + k
                            val i2 = (j + 2 * q) * m + k

                            val x0r = inR[i0]; val x0i = inI[i0]
                            val r1 = inR[i1]; val im1 = inI[i1]
                            val r2 = inR[i2]; val im2 = inI[i2]
                            val x1r = r1 * c1 - im1 * s1; val x1i = r1 * s1 + im1 * c1
                            val x2r = r2 * c2 - im2 * s2; val x2i = r2 * s2 + im2 * c2

                            val t1r = x1r + x2r; val t1i = x1i + x2i
                            val t2r = x0r + cos3 * t1r; val t2i = x0i + cos3 * t1i
                            val t3r = s3 * (x1r - x2r); val t3i = s3 * (x1i - x2i)

                            val o0 = (3 * j) * m + k
                            val o1 = (3 * j + 1) * m + k
                            val o2 = (3 * j + 2) * m + k
                            outR[o0] = x0r + t1r; outI[o0] = x0i + t1i
                            outR[o1] = t2r - t3i; outI[o1] = t2i + t3r
                            outR[o2] = t2r + t3i; outI[o2] = t2i - t3r
                        }
                    }
                }
                5 -> {
                    val s5a = sgn * sin5a
                    val s5b = sgn * sin5b
                    for (k in 0 until m) {
                        val c1 = tc[k * 5 + 1]; val s1 = ts[k * 5 + 1]
                        val c2 = tc[k * 5 + 2]; val s2 = ts[k * 5 + 2]
                        val c3 = tc[k * 5 + 3]; val s3 = ts[k * 5 + 3]
                        val c4 = tc[k * 5 + 4]; val s4 = ts[k * 5 + 4]
                        for (j in 0 until q) {
                            val x0r = inR[j * m + k]; val x0i = inI[j * m + k]
                            val a1r = inR[(j + q) * m + k]; val a1i = inI[(j + q) * m + k]
                            val a2r = inR[(j + 2 * q) * m + k]; val a2i = inI[(j + 2 * q) * m + k]
                            val a3r = inR[(j + 3 * q) * m + k]; val a3i = inI[(j + 3 * q) * m + k]
                            val a4r = inR[(j + 4 * q) * m + k]; val a4i = inI[(j + 4 * q) * m + k]

                            val x1r = a1r * c1 - a1i * s1; val x1i = a1r * s1 + a1i * c1
                            val x2r = a2r * c2 - a2i * s2; val x2i = a2r * s2 + a2i * c2
                            val x3r = a3r * c3 - a3i * s3; val x3i = a3r * s3 + a3i * c3
                            val x4r = a4r * c4 - a4i * s4; val x4i = a4r * s4 + a4i * c4

                            val t1r = x1r + x4r; val t1i = x1i + x4i
                            val t2r = x2r + x3r; val t2i = x2i + x3i
                            val t3r = x1r - x4r; val t3i = x1i - x4i
                            val t4r = x2r - x3r; val t4i = x2i - x3i

                            val m1r = x0r + cos5a * t1r + cos5b * t2r
                            val m1i = x0i + cos5a * t1i + cos5b * t2i
                            val m2r = x0r + cos5b * t1r + cos5a * t2r
                            val m2i = x0i + cos5b * t1i + cos5a * t2i

                            val n1r = s5a * t3r + s5b * t4r
                            val n1i = s5a * t3i + s5b * t4i
                            val n2r = s5b * t3r - s5a * t4r
                            val n2i = s5b * t3i - s5a * t4i

                            val base = 5 * j
                            outR[base * m + k] = x0r + t1r + t2r
                            outI[base * m + k] = x0i + t1i + t2i
                            outR[(base + 1) * m + k] = m1r - n1i
                            outI[(base + 1) * m + k] = m1i + n1r
                            outR[(base + 2) * m + k] = m2r - n2i
                            outI[(base + 2) * m + k] = m2i + n2r
                            outR[(base + 3) * m + k] = m2r + n2i
                            outI[(base + 3) * m + k] = m2i - n2r
                            outR[(base + 4) * m + k] = m1r + n1i
                            outI[(base + 4) * m + k] = m1i - n1r
                        }
                    }
                }
            }

            // Ping-pong buffers
            val tmpR = inR; inR = outR; outR = tmpR
            val tmpI = inI; inI = outI; outI = tmpI
            m *= r
        }

        if (inR !== real) {
            inR.copyInto(real)
            inI.copyInto(imag)
        }

        if (inverse) {
            val invN = 1.0 / n
            for (i in 0 until n) {
                real[i] *= invN
                imag[i] *= invN
            }
        }
    }
}

object SignalMath {

    fun fftRadix2(real: DoubleArray, imag: DoubleArray, inverse: Boolean = false) {
        val n = real.size
        require(n > 0 && (n and (n - 1)) == 0) { "Radix-2 FFT size must be power of 2" }

        var j = 0
        for (i in 1 until n) {
            var bit = n shr 1
            while ((j and bit) != 0) {
                j = j xor bit
                bit = bit shr 1
            }
            j = j xor bit
            if (i < j) {
                val tr = real[i]; real[i] = real[j]; real[j] = tr
                val ti = imag[i]; imag[i] = imag[j]; imag[j] = ti
            }
        }

        val sign = if (inverse) 1.0 else -1.0
        var len = 2
        while (len <= n) {
            val angle = sign * 2.0 * PI / len
            val wLenR = cos(angle)
            val wLenI = sin(angle)
            var i = 0
            while (i < n) {
                var wR = 1.0
                var wI = 0.0
                val half = len shr 1
                for (k in 0 until half) {
                    val uR = real[i + k]
                    val uI = imag[i + k]
                    val vR = real[i + k + half] * wR - imag[i + k + half] * wI
                    val vI = real[i + k + half] * wI + imag[i + k + half] * wR
                    real[i + k] = uR + vR
                    imag[i + k] = uI + vI
                    real[i + k + half] = uR - vR
                    imag[i + k + half] = uI - vI
                    val nextWR = wR * wLenR - wI * wLenI
                    wI = wR * wLenI + wI * wLenR
                    wR = nextWR
                }
                i += len
            }
            len = len shl 1
        }

        if (inverse) {
            val invN = 1.0 / n
            for (i in 0 until n) {
                real[i] *= invN
                imag[i] *= invN
            }
        }
    }

    fun parabolicPeakOffset(magnitudes: DoubleArray, peakBin: Int): Double {
        if (peakBin <= 0 || peakBin >= magnitudes.lastIndex) return 0.0
        val alpha = ln(magnitudes[peakBin - 1].coerceAtLeast(1e-12))
        val beta = ln(magnitudes[peakBin].coerceAtLeast(1e-12))
        val gamma = ln(magnitudes[peakBin + 1].coerceAtLeast(1e-12))
        val denom = (alpha - 2.0 * beta + gamma)
        if (kotlin.math.abs(denom) < 1e-12) return 0.0
        return (0.5 * (alpha - gamma) / denom).coerceIn(-0.5, 0.5)
    }

    fun median(values: List<Double>): Double {
        if (values.isEmpty()) return 0.0
        val sorted = values.sorted()
        val mid = sorted.size / 2
        return if (sorted.size % 2 == 0) {
            (sorted[mid - 1] + sorted[mid]) * 0.5
        } else {
            sorted[mid]
        }
    }
}

class BiquadFilter(
    private val b0: Double,
    private val b1: Double,
    private val b2: Double,
    private val a1: Double,
    private val a2: Double
) {
    private var z1 = 0.0
    private var z2 = 0.0

    fun process(input: Double): Double {
        val out = b0 * input + z1
        z1 = b1 * input - a1 * out + z2
        z2 = b2 * input - a2 * out
        return out
    }

    fun reset() {
        z1 = 0.0
        z2 = 0.0
    }

    companion object {
        fun lowPass(sampleRate: Double, cutoffHz: Double, q: Double = 0.70710678): BiquadFilter {
            val w0 = 2.0 * PI * cutoffHz / sampleRate
            val cosW0 = cos(w0)
            val sinW0 = sin(w0)
            val alpha = sinW0 / (2.0 * q)
            val a0 = 1.0 + alpha
            return BiquadFilter(
                b0 = ((1.0 - cosW0) * 0.5) / a0,
                b1 = (1.0 - cosW0) / a0,
                b2 = ((1.0 - cosW0) * 0.5) / a0,
                a1 = (-2.0 * cosW0) / a0,
                a2 = (1.0 - alpha) / a0
            )
        }

        fun highPass(sampleRate: Double, cutoffHz: Double, q: Double = 0.70710678): BiquadFilter {
            val w0 = 2.0 * PI * cutoffHz / sampleRate
            val cosW0 = cos(w0)
            val sinW0 = sin(w0)
            val alpha = sinW0 / (2.0 * q)
            val a0 = 1.0 + alpha
            return BiquadFilter(
                b0 = ((1.0 + cosW0) * 0.5) / a0,
                b1 = -(1.0 + cosW0) / a0,
                b2 = ((1.0 + cosW0) * 0.5) / a0,
                a1 = (-2.0 * cosW0) / a0,
                a2 = (1.0 - alpha) / a0
            )
        }
    }
}

class ButterworthHighPass4(
    sampleRate: Double,
    cutoffHz: Double
) {
    private val hp1 = BiquadFilter.highPass(sampleRate, cutoffHz, q = 0.5411961)
    private val hp2 = BiquadFilter.highPass(sampleRate, cutoffHz, q = 1.3065630)

    fun process(sample: Double): Double = hp2.process(hp1.process(sample))

    fun reset() {
        hp1.reset()
        hp2.reset()
    }
}

class ButterworthLowPass4(
    sampleRate: Double,
    cutoffHz: Double
) {
    private val lp1 = BiquadFilter.lowPass(sampleRate, cutoffHz, q = 0.5411961)
    private val lp2 = BiquadFilter.lowPass(sampleRate, cutoffHz, q = 1.3065630)

    fun process(sample: Double): Double = lp2.process(lp1.process(sample))

    fun reset() {
        lp1.reset()
        lp2.reset()
    }
}

class CascadedBandpassFilter(
    sampleRate: Double,
    lowCutHz: Double,
    highCutHz: Double
) {
    private val hp = ButterworthHighPass4(sampleRate, lowCutHz)
    private val lp = ButterworthLowPass4(sampleRate, highCutHz)

    fun process(sample: Double): Double = lp.process(hp.process(sample))

    fun reset() {
        hp.reset()
        lp.reset()
    }
}

fun filterBatchLowPass(input: DoubleArray, sampleRate: Double, cutoffHz: Double): DoubleArray {
    val n = input.size
    if (n == 0) return DoubleArray(0)
    val f = ButterworthLowPass4(sampleRate, cutoffHz)
    return DoubleArray(n) { i -> f.process(input[i]) }
}

fun filterBatchHighPass(input: DoubleArray, sampleRate: Double, cutoffHz: Double): DoubleArray {
    val n = input.size
    if (n == 0) return DoubleArray(0)
    val f = ButterworthHighPass4(sampleRate, cutoffHz)
    return DoubleArray(n) { i -> f.process(input[i]) }
}

fun filterBatchBandPass(
    input: DoubleArray,
    sampleRate: Double,
    lowCutHz: Double,
    highCutHz: Double
): DoubleArray {
    val n = input.size
    if (n == 0) return DoubleArray(0)
    val f = CascadedBandpassFilter(sampleRate, lowCutHz, highCutHz)
    return DoubleArray(n) { i -> f.process(input[i]) }
}

fun filterZeroPhaseLowPass(input: DoubleArray, sampleRate: Double, cutoffHz: Double): DoubleArray {
    val n = input.size
    if (n < 4) return input.copyOf()
    val pad = minOf(64, n - 1)
    val extLen = n + 2 * pad
    val buf = DoubleArray(extLen)
    for (i in 0 until pad) {
        buf[pad - 1 - i] = 2.0 * input[0] - input[i + 1]
    }
    for (i in 0 until n) {
        buf[pad + i] = input[i]
    }
    for (i in 0 until pad) {
        buf[pad + n + i] = 2.0 * input[n - 1] - input[n - 2 - i]
    }
    val fwd = BiquadFilter.lowPass(sampleRate, cutoffHz)
    // Pre-seed steady state at left edge
    repeat(32) { fwd.process(buf[0]) }
    for (i in 0 until extLen) {
        buf[i] = fwd.process(buf[i])
    }
    val bwd = BiquadFilter.lowPass(sampleRate, cutoffHz)
    repeat(32) { bwd.process(buf[extLen - 1]) }
    for (i in extLen - 1 downTo 0) {
        buf[i] = bwd.process(buf[i])
    }
    return buf.copyOfRange(pad, pad + n)
}

fun filterZeroPhaseHighPass(input: DoubleArray, sampleRate: Double, cutoffHz: Double): DoubleArray {
    val n = input.size
    if (n < 4) return input.copyOf()
    val pad = minOf(64, n - 1)
    val extLen = n + 2 * pad
    val buf = DoubleArray(extLen)
    for (i in 0 until pad) {
        buf[pad - 1 - i] = 2.0 * input[0] - input[i + 1]
    }
    for (i in 0 until n) {
        buf[pad + i] = input[i]
    }
    for (i in 0 until pad) {
        buf[pad + n + i] = 2.0 * input[n - 1] - input[n - 2 - i]
    }
    val fwd = BiquadFilter.highPass(sampleRate, cutoffHz)
    repeat(32) { fwd.process(buf[0]) }
    for (i in 0 until extLen) {
        buf[i] = fwd.process(buf[i])
    }
    val bwd = BiquadFilter.highPass(sampleRate, cutoffHz)
    repeat(32) { bwd.process(buf[extLen - 1]) }
    for (i in extLen - 1 downTo 0) {
        buf[i] = bwd.process(buf[i])
    }
    return buf.copyOfRange(pad, pad + n)
}

fun stdDevOf(values: List<Double>): Double {
    if (values.size < 2) return 0.0
    val mean = values.average()
    var sumSq = 0.0
    for (v in values) {
        val d = v - mean
        sumSq += d * d
    }
    return sqrt(sumSq / (values.size - 1))
}
