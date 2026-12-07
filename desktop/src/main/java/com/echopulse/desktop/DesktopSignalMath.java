package com.echopulse.desktop;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Pure Java DSP primitives for EchoPulse Desktop:
 * - Zero-allocation Stockham Mixed-Radix FFT supporting N = 2400 (50 ms @ 48 kHz)
 * - In-place Radix-2 FFT
 * - 4th-order Butterworth & zero-phase forward-backward (filtfilt) filters
 */
public final class DesktopSignalMath {

    private DesktopSignalMath() {}

    public static final class MixedRadixFftPlan {
        private final int n;
        private final int[] radices;
        private final double[] scratchRe;
        private final double[] scratchIm;

        public MixedRadixFftPlan(int n) {
            this.n = n;
            this.radices = factorize(n);
            this.scratchRe = new double[n];
            this.scratchIm = new double[n];
        }

        public void transform(double[] real, double[] imag, boolean inverse) {
            double sign = inverse ? 1.0 : -1.0;
            double[] srcR = real;
            double[] srcI = imag;
            double[] dstR = scratchRe;
            double[] dstI = scratchIm;

            int m = 1;
            for (int r : radices) {
                int l = n / (m * r);
                switch (r) {
                    case 2:
                        passRadix2(srcR, srcI, dstR, dstI, m, l, sign);
                        break;
                    case 3:
                        passRadix3(srcR, srcI, dstR, dstI, m, l, sign);
                        break;
                    case 4:
                        passRadix4(srcR, srcI, dstR, dstI, m, l, sign);
                        break;
                    case 5:
                        passRadix5(srcR, srcI, dstR, dstI, m, l, sign);
                        break;
                    default:
                        throw new IllegalStateException("Unsupported radix " + r);
                }
                double[] tr = srcR; srcR = dstR; dstR = tr;
                double[] ti = srcI; srcI = dstI; dstI = ti;
                m *= r;
            }

            if (srcR != real) {
                System.arraycopy(srcR, 0, real, 0, n);
                System.arraycopy(srcI, 0, imag, 0, n);
            }
            if (inverse) {
                double invN = 1.0 / n;
                for (int i = 0; i < n; i++) {
                    real[i] *= invN;
                    imag[i] *= invN;
                }
            }
        }

        private void passRadix2(double[] sr, double[] si, double[] dr, double[] di, int m, int l, double sign) {
            double baseAngle = sign * 2.0 * Math.PI / (2 * m);
            for (int j = 0; j < m; j++) {
                double ang = baseAngle * j;
                double wr = Math.cos(ang);
                double wi = Math.sin(ang);
                for (int k = 0; k < l; k++) {
                    int idx0 = k * m + j;
                    int idx1 = (k + l) * m + j;
                    double aR = sr[idx0], aI = si[idx0];
                    double bR = sr[idx1] * wr - si[idx1] * wi;
                    double bI = sr[idx1] * wi + si[idx1] * wr;
                    int out0 = (2 * k) * m + j;
                    int out1 = out0 + m;
                    dr[out0] = aR + bR;
                    di[out0] = aI + bI;
                    dr[out1] = aR - bR;
                    di[out1] = aI - bI;
                }
            }
        }

        private void passRadix3(double[] sr, double[] si, double[] dr, double[] di, int m, int l, double sign) {
            double c3 = -0.5;
            double s3 = sign * 0.8660254037844386;
            double baseAngle = sign * 2.0 * Math.PI / (3 * m);
            for (int j = 0; j < m; j++) {
                double a1 = baseAngle * j;
                double w1r = Math.cos(a1), w1i = Math.sin(a1);
                double w2r = w1r * w1r - w1i * w1i;
                double w2i = 2.0 * w1r * w1i;
                for (int k = 0; k < l; k++) {
                    int i0 = k * m + j;
                    int i1 = (k + l) * m + j;
                    int i2 = (k + 2 * l) * m + j;

                    double x0r = sr[i0], x0i = si[i0];
                    double x1r = sr[i1] * w1r - si[i1] * w1i;
                    double x1i = sr[i1] * w1i + si[i1] * w1r;
                    double x2r = sr[i2] * w2r - si[i2] * w2i;
                    double x2i = sr[i2] * w2i + si[i2] * w2r;

                    double t1r = x1r + x2r, t1i = x1i + x2i;
                    double t2r = x0r + c3 * t1r, t2i = x0i + c3 * t1i;
                    double t3r = s3 * (x1r - x2r), t3i = s3 * (x1i - x2i);

                    int o0 = (3 * k) * m + j;
                    dr[o0] = x0r + t1r;
                    di[o0] = x0i + t1i;
                    dr[o0 + m] = t2r - t3i;
                    di[o0 + m] = t2i + t3r;
                    dr[o0 + 2 * m] = t2r + t3i;
                    di[o0 + 2 * m] = t2i - t3r;
                }
            }
        }

        private void passRadix4(double[] sr, double[] si, double[] dr, double[] di, int m, int l, double sign) {
            double baseAngle = sign * 2.0 * Math.PI / (4 * m);
            for (int j = 0; j < m; j++) {
                double a1 = baseAngle * j;
                double w1r = Math.cos(a1), w1i = Math.sin(a1);
                double w2r = w1r * w1r - w1i * w1i;
                double w2i = 2.0 * w1r * w1i;
                double w3r = w2r * w1r - w2i * w1i;
                double w3i = w2r * w1i + w2i * w1r;
                for (int k = 0; k < l; k++) {
                    int i0 = k * m + j;
                    int i1 = (k + l) * m + j;
                    int i2 = (k + 2 * l) * m + j;
                    int i3 = (k + 3 * l) * m + j;

                    double x0r = sr[i0], x0i = si[i0];
                    double x1r = sr[i1] * w1r - si[i1] * w1i;
                    double x1i = sr[i1] * w1i + si[i1] * w1r;
                    double x2r = sr[i2] * w2r - si[i2] * w2i;
                    double x2i = sr[i2] * w2i + si[i2] * w2r;
                    double x3r = sr[i3] * w3r - si[i3] * w3i;
                    double x3i = sr[i3] * w3i + si[i3] * w3r;

                    double t0r = x0r + x2r, t0i = x0i + x2i;
                    double t1r = x0r - x2r, t1i = x0i - x2i;
                    double t2r = x1r + x3r, t2i = x1i + x3i;
                    double t3r = x1r - x3r, t3i = x1i - x3i;

                    int o0 = (4 * k) * m + j;
                    dr[o0] = t0r + t2r;
                    di[o0] = t0i + t2i;
                    dr[o0 + 2 * m] = t0r - t2r;
                    di[o0 + 2 * m] = t0i - t2i;
                    if (sign > 0.0) {
                        dr[o0 + m] = t1r - t3i;
                        di[o0 + m] = t1i + t3r;
                        dr[o0 + 3 * m] = t1r + t3i;
                        di[o0 + 3 * m] = t1i - t3r;
                    } else {
                        dr[o0 + m] = t1r + t3i;
                        di[o0 + m] = t1i - t3r;
                        dr[o0 + 3 * m] = t1r - t3i;
                        di[o0 + 3 * m] = t1i + t3r;
                    }
                }
            }
        }

        private void passRadix5(double[] sr, double[] si, double[] dr, double[] di, int m, int l, double sign) {
            double c51 = 0.30901699437494745;
            double c52 = -0.8090169943749475;
            double s51 = sign * 0.9510565162951535;
            double s52 = sign * 0.5877852522924731;
            double baseAngle = sign * 2.0 * Math.PI / (5 * m);
            for (int j = 0; j < m; j++) {
                double a1 = baseAngle * j;
                double w1r = Math.cos(a1), w1i = Math.sin(a1);
                double w2r = w1r * w1r - w1i * w1i;
                double w2i = 2.0 * w1r * w1i;
                double w3r = w2r * w1r - w2i * w1i;
                double w3i = w2r * w1i + w2i * w1r;
                double w4r = w2r * w2r - w2i * w2i;
                double w4i = 2.0 * w2r * w2i;
                for (int k = 0; k < l; k++) {
                    int i0 = k * m + j;
                    int i1 = (k + l) * m + j;
                    int i2 = (k + 2 * l) * m + j;
                    int i3 = (k + 3 * l) * m + j;
                    int i4 = (k + 4 * l) * m + j;

                    double x0r = sr[i0], x0i = si[i0];
                    double x1r = sr[i1] * w1r - si[i1] * w1i;
                    double x1i = sr[i1] * w1i + si[i1] * w1r;
                    double x2r = sr[i2] * w2r - si[i2] * w2i;
                    double x2i = sr[i2] * w2i + si[i2] * w2r;
                    double x3r = sr[i3] * w3r - si[i3] * w3i;
                    double x3i = sr[i3] * w3i + si[i3] * w3r;
                    double x4r = sr[i4] * w4r - si[i4] * w4i;
                    double x4i = sr[i4] * w4i + si[i4] * w4r;

                    double a1r = x1r + x4r, a1i = x1i + x4i;
                    double a2r = x2r + x3r, a2i = x2i + x3i;
                    double b1r = x1r - x4r, b1i = x1i - x4i;
                    double b2r = x2r - x3r, b2i = x2i - x3i;

                    int o0 = (5 * k) * m + j;
                    dr[o0] = x0r + a1r + a2r;
                    di[o0] = x0i + a1i + a2i;

                    double m1r = x0r + c51 * a1r + c52 * a2r;
                    double m1i = x0i + c51 * a1i + c52 * a2i;
                    double m2r = x0r + c52 * a1r + c51 * a2r;
                    double m2i = x0i + c52 * a1i + c51 * a2i;

                    double n1r = s51 * b1r + s52 * b2r;
                    double n1i = s51 * b1i + s52 * b2i;
                    double n2r = s52 * b1r - s51 * b2r;
                    double n2i = s52 * b1i - s51 * b2i;

                    dr[o0 + m] = m1r - n1i;
                    di[o0 + m] = m1i + n1r;
                    dr[o0 + 4 * m] = m1r + n1i;
                    di[o0 + 4 * m] = m1i - n1r;
                    dr[o0 + 2 * m] = m2r - n2i;
                    di[o0 + 2 * m] = m2i + n2r;
                    dr[o0 + 3 * m] = m2r + n2i;
                    di[o0 + 3 * m] = m2i - n2r;
                }
            }
        }

        private static int[] factorize(int value) {
            List<Integer> list = new ArrayList<>();
            int rem = value;
            while (rem % 4 == 0) { list.add(4); rem /= 4; }
            while (rem % 2 == 0) { list.add(2); rem /= 2; }
            while (rem % 3 == 0) { list.add(3); rem /= 3; }
            while (rem % 5 == 0) { list.add(5); rem /= 5; }
            if (rem != 1) {
                throw new IllegalArgumentException("FFT length " + value + " must factor into {2,3,5}");
            }
            int[] out = new int[list.size()];
            for (int i = 0; i < list.size(); i++) out[i] = list.get(i);
            return out;
        }
    }

    public static void fftRadix2(double[] real, double[] imag, boolean inverse) {
        int n = real.length;
        int j = 0;
        for (int i = 1; i < n; i++) {
            int bit = n >> 1;
            while ((j & bit) != 0) {
                j ^= bit;
                bit >>= 1;
            }
            j ^= bit;
            if (i < j) {
                double tr = real[i]; real[i] = real[j]; real[j] = tr;
                double ti = imag[i]; imag[i] = imag[j]; imag[j] = ti;
            }
        }
        double sign = inverse ? 1.0 : -1.0;
        for (int len = 2; len <= n; len <<= 1) {
            double ang = sign * 2.0 * Math.PI / len;
            double wLenR = Math.cos(ang), wLenI = Math.sin(ang);
            int half = len >> 1;
            for (int i = 0; i < n; i += len) {
                double wR = 1.0, wI = 0.0;
                for (int k = 0; k < half; k++) {
                    double uR = real[i + k], uI = imag[i + k];
                    double vR = real[i + k + half] * wR - imag[i + k + half] * wI;
                    double vI = real[i + k + half] * wI + imag[i + k + half] * wR;
                    real[i + k] = uR + vR;
                    imag[i + k] = uI + vI;
                    real[i + k + half] = uR - vR;
                    imag[i + k + half] = uI - vI;
                    double nextWR = wR * wLenR - wI * wLenI;
                    wI = wR * wLenI + wI * wLenR;
                    wR = nextWR;
                }
            }
        }
        if (inverse) {
            double invN = 1.0 / n;
            for (int i = 0; i < n; i++) {
                real[i] *= invN;
                imag[i] *= invN;
            }
        }
    }

    public static final class Biquad {
        private final double b0, b1, b2, a1, a2;
        private double z1, z2;

        private Biquad(double b0, double b1, double b2, double a1, double a2) {
            this.b0 = b0; this.b1 = b1; this.b2 = b2; this.a1 = a1; this.a2 = a2;
        }

        public double process(double x) {
            double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        public void reset() {
            z1 = 0.0;
            z2 = 0.0;
        }

        public static Biquad lowPass(double fs, double fc, double q) {
            double w0 = 2.0 * Math.PI * fc / fs;
            double c = Math.cos(w0), s = Math.sin(w0);
            double alpha = s / (2.0 * q);
            double a0 = 1.0 + alpha;
            return new Biquad(((1.0 - c) * 0.5) / a0, (1.0 - c) / a0, ((1.0 - c) * 0.5) / a0, (-2.0 * c) / a0, (1.0 - alpha) / a0);
        }

        public static Biquad highPass(double fs, double fc, double q) {
            double w0 = 2.0 * Math.PI * fc / fs;
            double c = Math.cos(w0), s = Math.sin(w0);
            double alpha = s / (2.0 * q);
            double a0 = 1.0 + alpha;
            return new Biquad(((1.0 + c) * 0.5) / a0, -(1.0 + c) / a0, ((1.0 + c) * 0.5) / a0, (-2.0 * c) / a0, (1.0 - alpha) / a0);
        }
    }

    public static final class Butterworth4 {
        private final Biquad s1, s2;

        private Butterworth4(Biquad s1, Biquad s2) {
            this.s1 = s1; this.s2 = s2;
        }

        public static Butterworth4 lowPass(double fs, double fc) {
            return new Butterworth4(Biquad.lowPass(fs, fc, 0.5411961), Biquad.lowPass(fs, fc, 1.3065630));
        }

        public static Butterworth4 highPass(double fs, double fc) {
            return new Butterworth4(Biquad.highPass(fs, fc, 0.5411961), Biquad.highPass(fs, fc, 1.3065630));
        }

        public double process(double x) {
            return s2.process(s1.process(x));
        }

        public void reset() {
            s1.reset();
            s2.reset();
        }
    }

    public static double[] filterBatchLowPass(double[] input, double fs, double fc) {
        Butterworth4 f = Butterworth4.lowPass(fs, fc);
        double[] out = new double[input.length];
        for (int i = 0; i < input.length; i++) out[i] = f.process(input[i]);
        return out;
    }

    public static double[] filterBatchHighPass(double[] input, double fs, double fc) {
        Butterworth4 f = Butterworth4.highPass(fs, fc);
        double[] out = new double[input.length];
        for (int i = 0; i < input.length; i++) out[i] = f.process(input[i]);
        return out;
    }

    public static double[] filterBatchBandPass(double[] input, double fs, double lowHz, double highHz) {
        Butterworth4 hp = Butterworth4.highPass(fs, lowHz);
        Butterworth4 lp = Butterworth4.lowPass(fs, highHz);
        double[] out = new double[input.length];
        for (int i = 0; i < input.length; i++) out[i] = lp.process(hp.process(input[i]));
        return out;
    }

    public static double[] filterZeroPhaseLowPass(double[] input, double fs, double fc) {
        int n = input.length;
        if (n < 4) return Arrays.copyOf(input, n);
        int pad = Math.min(64, n - 1);
        int ext = n + 2 * pad;
        double[] buf = new double[ext];
        for (int i = 0; i < pad; i++) buf[pad - 1 - i] = 2.0 * input[0] - input[i + 1];
        System.arraycopy(input, 0, buf, pad, n);
        for (int i = 0; i < pad; i++) buf[pad + n + i] = 2.0 * input[n - 1] - input[n - 2 - i];

        Biquad fwd = Biquad.lowPass(fs, fc, 0.70710678);
        for (int i = 0; i < 32; i++) fwd.process(buf[0]);
        for (int i = 0; i < ext; i++) buf[i] = fwd.process(buf[i]);

        Biquad bwd = Biquad.lowPass(fs, fc, 0.70710678);
        for (int i = 0; i < 32; i++) bwd.process(buf[ext - 1]);
        for (int i = ext - 1; i >= 0; i--) buf[i] = bwd.process(buf[i]);
        return Arrays.copyOfRange(buf, pad, pad + n);
    }

    public static double[] filterZeroPhaseHighPass(double[] input, double fs, double fc) {
        int n = input.length;
        if (n < 4) return Arrays.copyOf(input, n);
        int pad = Math.min(64, n - 1);
        int ext = n + 2 * pad;
        double[] buf = new double[ext];
        for (int i = 0; i < pad; i++) buf[pad - 1 - i] = 2.0 * input[0] - input[i + 1];
        System.arraycopy(input, 0, buf, pad, n);
        for (int i = 0; i < pad; i++) buf[pad + n + i] = 2.0 * input[n - 1] - input[n - 2 - i];

        Biquad fwd = Biquad.highPass(fs, fc, 0.70710678);
        for (int i = 0; i < 32; i++) fwd.process(buf[0]);
        for (int i = 0; i < ext; i++) buf[i] = fwd.process(buf[i]);

        Biquad bwd = Biquad.highPass(fs, fc, 0.70710678);
        for (int i = 0; i < 32; i++) bwd.process(buf[ext - 1]);
        for (int i = ext - 1; i >= 0; i--) buf[i] = bwd.process(buf[i]);
        return Arrays.copyOfRange(buf, pad, pad + n);
    }

    public static double parabolicPeakOffset(double[] mags, int peakBin) {
        if (peakBin <= 0 || peakBin >= mags.length - 1) return 0.0;
        double alpha = Math.log(Math.max(mags[peakBin - 1], 1e-12));
        double beta = Math.log(Math.max(mags[peakBin], 1e-12));
        double gamma = Math.log(Math.max(mags[peakBin + 1], 1e-12));
        double denom = alpha - 2.0 * beta + gamma;
        if (Math.abs(denom) < 1e-12) return 0.0;
        return Math.max(-0.5, Math.min(0.5, 0.5 * (alpha - gamma) / denom));
    }

    public static double median(double[] values) {
        if (values.length == 0) return 0.0;
        double[] copy = Arrays.copyOf(values, values.length);
        Arrays.sort(copy);
        int mid = copy.length / 2;
        return (copy.length % 2 == 0) ? 0.5 * (copy[mid - 1] + copy[mid]) : copy[mid];
    }

    public static double stdDev(List<Integer> values) {
        if (values.size() < 2) return 0.0;
        double sum = 0.0;
        for (int v : values) sum += v;
        double mean = sum / values.size();
        double sq = 0.0;
        for (int v : values) {
            double d = v - mean;
            sq += d * d;
        }
        return Math.sqrt(sq / (values.size() - 1));
    }
}
