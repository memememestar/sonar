package com.echopulse.desktop;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Random;

/**
 * Self-Supervised Max-SINR Beamformer (Wang et al. Eqs. 7-10) and
 * Rotation-Invariant Dynamic Programming Heartbeat Segmenter (Eqs. 11-15)
 * for EchoPulse Desktop.
 */
public final class DesktopBeamformerAndSegmenter {

    private DesktopBeamformerAndSegmenter() {}

    public static final class MaxSinrBeamformer {
        private static final double K_COHERENCE = 2.0;
        private static final double GAMMA_PEAK_REG = 0.2;
        private static final double DROPOUT_PROB = 0.6;
        private static final double RESP_CUTOFF_HZ = 50.0 / 60.0;
        private static final double HEART_LOW_HZ = 55.0 / 60.0;
        private static final double HEART_HIGH_HZ = 150.0 / 60.0;
        private static final double NOISE_CUTOFF_HZ = 150.0 / 60.0;

        private final double sampleRateHz;

        public MaxSinrBeamformer(double sampleRateHz) {
            this.sampleRateHz = sampleRateHz;
        }

        public static final class TrainingResult {
            public final double[] weightsRe;
            public final double[] weightsIm;
            public final float sinrDb;
            public final int iterations;

            public TrainingResult(double[] weightsRe, double[] weightsIm, float sinrDb, int iterations) {
                this.weightsRe = weightsRe;
                this.weightsIm = weightsIm;
                this.sinrDb = sinrDb;
                this.iterations = iterations;
            }
        }

        public TrainingResult optimize(double[][] channelRe, double[][] channelIm, int maxIterations) {
            int cCount = channelRe.length;
            if (cCount == 0 || channelRe[0].length < 150) {
                double[] w = new double[cCount];
                Arrays.fill(w, 1.0 / Math.max(1, cCount));
                return new TrainingResult(w, new double[cCount], 0f, 0);
            }
            int tCount = channelRe[0].length;
            int evalStart = Math.min(50, tCount / 5);
            int evalLen = Math.max(1, tCount - evalStart);

            double[] normScale = new double[cCount];
            double[][] respRe = new double[cCount][evalLen];
            double[][] respIm = new double[cCount][evalLen];
            double[][] heartRe = new double[cCount][evalLen];
            double[][] heartIm = new double[cCount][evalLen];
            double[][] noiseRe = new double[cCount][evalLen];
            double[][] noiseIm = new double[cCount][evalLen];

            for (int c = 0; c < cCount; c++) {
                double[] rawR = channelRe[c];
                double[] rawI = channelIm[c];
                double meanR = 0.0, meanI = 0.0;
                for (int t = 0; t < tCount; t++) {
                    meanR += rawR[t];
                    meanI += rawI[t];
                }
                meanR /= tCount;
                meanI /= tCount;

                double[] cR = new double[tCount];
                double[] cI = new double[tCount];
                double power = 0.0;
                for (int t = 0; t < tCount; t++) {
                    cR[t] = rawR[t] - meanR;
                    cI[t] = rawI[t] - meanI;
                    power += cR[t] * cR[t] + cI[t] * cI[t];
                }
                double rms = Math.max(Math.sqrt(power / tCount), 1e-7);
                normScale[c] = rms;
                double inv = 1.0 / rms;
                for (int t = 0; t < tCount; t++) {
                    cR[t] *= inv;
                    cI[t] *= inv;
                }

                double[] rR = DesktopSignalMath.filterBatchLowPass(cR, sampleRateHz, RESP_CUTOFF_HZ);
                double[] rI = DesktopSignalMath.filterBatchLowPass(cI, sampleRateHz, RESP_CUTOFF_HZ);
                double[] hR = DesktopSignalMath.filterBatchBandPass(cR, sampleRateHz, HEART_LOW_HZ, HEART_HIGH_HZ);
                double[] hI = DesktopSignalMath.filterBatchBandPass(cI, sampleRateHz, HEART_LOW_HZ, HEART_HIGH_HZ);
                double[] nR = DesktopSignalMath.filterBatchHighPass(cR, sampleRateHz, NOISE_CUTOFF_HZ);
                double[] nI = DesktopSignalMath.filterBatchHighPass(cI, sampleRateHz, NOISE_CUTOFF_HZ);

                System.arraycopy(rR, evalStart, respRe[c], 0, evalLen);
                System.arraycopy(rI, evalStart, respIm[c], 0, evalLen);
                System.arraycopy(hR, evalStart, heartRe[c], 0, evalLen);
                System.arraycopy(hI, evalStart, heartIm[c], 0, evalLen);
                System.arraycopy(nR, evalStart, noiseRe[c], 0, evalLen);
                System.arraycopy(nI, evalStart, noiseIm[c], 0, evalLen);
            }

            double[] wRe = new double[cCount];
            double[] wIm = new double[cCount];
            for (int c = 0; c < cCount; c++) {
                double hPow = 1e-9, iPow = 1e-9;
                for (int t = 0; t < evalLen; t++) {
                    hPow += heartRe[c][t] * heartRe[c][t] + heartIm[c][t] * heartIm[c][t];
                    iPow += respRe[c][t] * respRe[c][t] + respIm[c][t] * respIm[c][t]
                            + noiseRe[c][t] * noiseRe[c][t] + noiseIm[c][t] * noiseIm[c][t];
                }
                wRe[c] = Math.sqrt(hPow / iPow);
            }
            normalizeWeights(wRe, wIm);

            double[] sHeartRe = new double[evalLen], sHeartIm = new double[evalLen];
            double[] sRespRe = new double[evalLen], sRespIm = new double[evalLen];
            double[] sNoiseRe = new double[evalLen], sNoiseIm = new double[evalLen];
            double[] gradRe = new double[cCount], gradIm = new double[cCount];

            Random rng = new Random(42L);
            double stepSize = 0.45;
            double bestObj = Double.NEGATIVE_INFINITY;
            double[] bestWRe = Arrays.copyOf(wRe, cCount);
            double[] bestWIm = Arrays.copyOf(wIm, cCount);
            double bestSinrLinear = 1.0;
            double lastImprove = Double.NEGATIVE_INFINITY;
            int executedIters = 0;

            for (int iter = 0; iter < maxIterations; iter++) {
                executedIters = iter + 1;
                Arrays.fill(sHeartRe, 0.0); Arrays.fill(sHeartIm, 0.0);
                Arrays.fill(sRespRe, 0.0); Arrays.fill(sRespIm, 0.0);
                Arrays.fill(sNoiseRe, 0.0); Arrays.fill(sNoiseIm, 0.0);

                for (int c = 0; c < cCount; c++) {
                    double wr = wRe[c], wi = wIm[c];
                    for (int t = 0; t < evalLen; t++) {
                        sHeartRe[t] += wr * heartRe[c][t] - wi * heartIm[c][t];
                        sHeartIm[t] += wr * heartIm[c][t] + wi * heartRe[c][t];
                        sRespRe[t] += wr * respRe[c][t] - wi * respIm[c][t];
                        sRespIm[t] += wr * respIm[c][t] + wi * respRe[c][t];
                        sNoiseRe[t] += wr * noiseRe[c][t] - wi * noiseIm[c][t];
                        sNoiseIm[t] += wr * noiseIm[c][t] + wi * noiseRe[c][t];
                    }
                }

                double heartE = 0.0, cohSum = 0.0, respE = 0.0, noiseE = 0.0, maxHeartSq = 0.0;
                int maxIdx = 0;
                for (int t = 0; t < evalLen; t++) {
                    double hr = sHeartRe[t], hi = sHeartIm[t];
                    double hSq = hr * hr + hi * hi;
                    heartE += hSq;
                    cohSum += Math.abs(hr * hi);
                    if (hSq > maxHeartSq) {
                        maxHeartSq = hSq;
                        maxIdx = t;
                    }
                    respE += sRespRe[t] * sRespRe[t] + sRespIm[t] * sRespIm[t];
                    noiseE += sNoiseRe[t] * sNoiseRe[t] + sNoiseIm[t] * sNoiseIm[t];
                }

                double peakWeight = GAMMA_PEAK_REG * evalLen * 0.08;
                double num = Math.max(heartE + K_COHERENCE * cohSum, 1e-12);
                double den = Math.max(respE + noiseE + peakWeight * maxHeartSq, 1e-12);
                double obj = Math.log(num) - Math.log(den);

                if (obj > bestObj) {
                    bestObj = obj;
                    bestWRe = Arrays.copyOf(wRe, cCount);
                    bestWIm = Arrays.copyOf(wIm, cCount);
                    bestSinrLinear = heartE / Math.max(respE + noiseE, 1e-12);
                }

                if (iter > 0 && iter % 45 == 0) {
                    if (bestObj <= lastImprove + 1e-4) {
                        stepSize *= 0.5;
                        if (stepSize < 0.025) break;
                    }
                    lastImprove = bestObj;
                }

                double invNum = 1.0 / num, invDen = 1.0 / den;
                double gradNormSq = 0.0;
                for (int c = 0; c < cCount; c++) {
                    if (rng.nextDouble() > DROPOUT_PROB) {
                        gradRe[c] = 0.0;
                        gradIm[c] = 0.0;
                        continue;
                    }
                    double dNumR = 0.0, dNumI = 0.0, dDenR = 0.0, dDenI = 0.0;
                    for (int t = 0; t < evalLen; t++) {
                        double hr = sHeartRe[t], hi = sHeartIm[t];
                        double hRc = heartRe[c][t], hIc = heartIm[c][t];
                        dNumR += 2.0 * (hr * hRc + hi * hIc);
                        dNumI += 2.0 * (hi * hRc - hr * hIc);
                        double sgn = (hr * hi >= 0.0) ? K_COHERENCE : -K_COHERENCE;
                        dNumR += sgn * (hi * hRc + hr * hIc);
                        dNumI += sgn * (hr * hRc - hi * hIc);

                        double rr = sRespRe[t], ri = sRespIm[t];
                        double nr = sNoiseRe[t], ni = sNoiseIm[t];
                        dDenR += 2.0 * (rr * respRe[c][t] + ri * respIm[c][t] + nr * noiseRe[c][t] + ni * noiseIm[c][t]);
                        dDenI += 2.0 * (ri * respRe[c][t] - rr * respIm[c][t] + ni * noiseRe[c][t] - nr * noiseIm[c][t]);
                    }
                    dDenR += 2.0 * peakWeight * (sHeartRe[maxIdx] * heartRe[c][maxIdx] + sHeartIm[maxIdx] * heartIm[c][maxIdx]);
                    dDenI += 2.0 * peakWeight * (sHeartIm[maxIdx] * heartRe[c][maxIdx] - sHeartRe[maxIdx] * heartIm[c][maxIdx]);

                    gradRe[c] = dNumR * invNum - dDenR * invDen;
                    gradIm[c] = dNumI * invNum - dDenI * invDen;
                    gradNormSq += gradRe[c] * gradRe[c] + gradIm[c] * gradIm[c];
                }

                double scale = stepSize / Math.max(Math.sqrt(gradNormSq), 1e-9);
                for (int c = 0; c < cCount; c++) {
                    wRe[c] += gradRe[c] * scale;
                    wIm[c] += gradIm[c] * scale;
                }
                normalizeWeights(wRe, wIm);
            }

            for (int c = 0; c < cCount; c++) {
                bestWRe[c] /= normScale[c];
                bestWIm[c] /= normScale[c];
            }
            normalizeWeights(bestWRe, bestWIm);

            float sinrDb = (float) Math.max(-15.0, Math.min(35.0, 10.0 * Math.log10(Math.max(bestSinrLinear, 1e-3))));
            return new TrainingResult(bestWRe, bestWIm, sinrDb, executedIters);
        }

        private static void normalizeWeights(double[] re, double[] im) {
            double sq = 0.0;
            for (int i = 0; i < re.length; i++) sq += re[i] * re[i] + im[i] * im[i];
            double norm = Math.max(Math.sqrt(sq), 1e-12);
            for (int i = 0; i < re.length; i++) {
                re[i] /= norm;
                im[i] /= norm;
            }
        }
    }

    public static final class HeartbeatSegmenter {
        private static final int MIN_RR_MS = 380;
        private static final int MAX_RR_MS = 1320;
        private static final int GRID_STEP = 2;

        private final double sampleRateHz;

        public HeartbeatSegmenter(double sampleRateHz) {
            this.sampleRateHz = sampleRateHz;
        }

        public static final class SegmentationResult {
            public final int[] boundaryIndices;
            public final List<Integer> rrIntervalsMs;
            public final float averageDistance;
            public final float confidence;

            public SegmentationResult(int[] boundaryIndices, List<Integer> rrIntervalsMs, float averageDistance, float confidence) {
                this.boundaryIndices = boundaryIndices;
                this.rrIntervalsMs = rrIntervalsMs;
                this.averageDistance = averageDistance;
                this.confidence = confidence;
            }
        }

        public double rotationInvariantDistance(
                double[] s1Re, double[] s1Im, double[] s2Re, double[] s2Im, boolean allowRotation
        ) {
            int len1 = s1Re.length, len2 = s2Re.length;
            if (len1 < 4 || len2 < 4) return 2.0;
            int targetLen = Math.max(len1, len2);
            double[] aR = (len1 == targetLen) ? s1Re : interpolateLinear(s1Re, targetLen);
            double[] aI = (len1 == targetLen) ? s1Im : interpolateLinear(s1Im, targetLen);
            double[] bR = (len2 == targetLen) ? s2Re : interpolateLinear(s2Re, targetLen);
            double[] bI = (len2 == targetLen) ? s2Im : interpolateLinear(s2Im, targetLen);

            double meanAR = 0.0, meanAI = 0.0, meanBR = 0.0, meanBI = 0.0;
            for (int i = 0; i < targetLen; i++) {
                meanAR += aR[i]; meanAI += aI[i];
                meanBR += bR[i]; meanBI += bI[i];
            }
            meanAR /= targetLen; meanAI /= targetLen;
            meanBR /= targetLen; meanBI /= targetLen;

            double dotRe = 0.0, dotIm = 0.0, energyA = 0.0, energyB = 0.0;
            for (int i = 0; i < targetLen; i++) {
                double ar = aR[i] - meanAR, ai = aI[i] - meanAI;
                double br = bR[i] - meanBR, bi = bI[i] - meanBI;
                dotRe += ar * br + ai * bi;
                dotIm += ai * br - ar * bi;
                energyA += ar * ar + ai * ai;
                energyB += br * br + bi * bi;
            }
            if (energyA < 1e-10 || energyB < 1e-10) return 2.0;

            double theta = allowRotation ? Math.atan2(dotIm, dotRe) : 0.0;
            double cosT = Math.cos(theta), sinT = Math.sin(theta);
            double scaleB = Math.sqrt(energyA / energyB);
            double diffSq = 0.0, sumSq = 0.0;
            for (int i = 0; i < targetLen; i++) {
                double ar = aR[i] - meanAR, ai = aI[i] - meanAI;
                double br = (bR[i] - meanBR) * scaleB, bi = (bI[i] - meanBI) * scaleB;
                double rotBR = br * cosT - bi * sinT;
                double rotBI = br * sinT + bi * cosT;
                double dr = ar - rotBR, di = ai - rotBI;
                double sr = ar + rotBR, si = ai + rotBI;
                diffSq += dr * dr + di * di;
                sumSq += sr * sr + si * si;
            }
            if (sumSq < 1e-12) return 2.0;
            return Math.max(0.0, Math.min(2.0, diffSq / sumSq));
        }

        public SegmentationResult segment(double[] signalRe, double[] signalIm, boolean allowRotation) {
            int n = Math.min(signalRe.length, signalIm.length);
            int minLen = Math.max(20, (int) Math.round((MIN_RR_MS / 1000.0) * sampleRateHz));
            int maxLen = (int) Math.round((MAX_RR_MS / 1000.0) * sampleRateHz);
            if (n < minLen * 3) {
                return new SegmentationResult(new int[0], Collections.emptyList(), 2f, 0f);
            }

            double powerSum = 0.0;
            for (int i = 0; i < n; i++) powerSum += signalRe[i] * signalRe[i] + signalIm[i] * signalIm[i];
            double rms = Math.sqrt(powerSum / n);
            if (rms < 1e-9) {
                return new SegmentationResult(new int[0], Collections.emptyList(), 2f, 0f);
            }
            double invRms = 1.0 / rms;
            double[] normRe = new double[n];
            double[] normIm = new double[n];
            for (int i = 0; i < n; i++) {
                normRe[i] = signalRe[i] * invRms;
                normIm[i] = signalIm[i] * invRms;
            }

            int gridCount = (n / GRID_STEP) + 1;
            int minStepG = Math.max(1, minLen / GRID_STEP);
            int maxStepG = Math.max(minStepG + 1, maxLen / GRID_STEP);
            int lenRange = maxStepG - minStepG + 1;

            double inf = 1e9;
            double[][] dp = new double[gridCount][lenRange];
            int[][] prevLenIdx = new int[gridCount][lenRange];
            int[][] beatCountAt = new int[gridCount][lenRange];
            for (int g = 0; g < gridCount; g++) {
                Arrays.fill(dp[g], inf);
                Arrays.fill(prevLenIdx[g], -1);
            }

            int maxStartG = Math.min(gridCount - minStepG - 1, maxStepG / 2);
            for (int startG = 0; startG <= maxStartG; startG += 2) {
                for (int lIdx = 0; lIdx < lenRange; lIdx++) {
                    int endG = startG + minStepG + lIdx;
                    if (endG < gridCount) {
                        int sIdx = startG * GRID_STEP;
                        int eIdx = Math.min(n - 1, endG * GRID_STEP);
                        double envPenalty = 0.015 * (
                                (normRe[sIdx] * normRe[sIdx] + normIm[sIdx] * normIm[sIdx])
                                        + (normRe[eIdx] * normRe[eIdx] + normIm[eIdx] * normIm[eIdx])
                        );
                        if (envPenalty < dp[endG][lIdx]) {
                            dp[endG][lIdx] = envPenalty;
                            prevLenIdx[endG][lIdx] = -2 - startG;
                            beatCountAt[endG][lIdx] = 1;
                        }
                    }
                }
            }

            int[] activePrevs = new int[4];
            for (int midG = minStepG; midG < gridCount - minStepG; midG++) {
                int best1 = -1, best2 = -1, best3 = -1, bestInit = -1;
                double c1 = inf, c2 = inf, c3 = inf, cInit = inf;
                for (int pIdx = 0; pIdx < lenRange; pIdx++) {
                    int b = beatCountAt[midG][pIdx];
                    if (b <= 0) continue;
                    if (b == 1) {
                        if (dp[midG][pIdx] < cInit) { cInit = dp[midG][pIdx]; bestInit = pIdx; }
                    } else {
                        double c = dp[midG][pIdx] / (b - 1.0);
                        if (c < c1) {
                            c3 = c2; best3 = best2;
                            c2 = c1; best2 = best1;
                            c1 = c; best1 = pIdx;
                        } else if (c < c2) {
                            c3 = c2; best3 = best2;
                            c2 = c; best2 = pIdx;
                        } else if (c < c3) {
                            c3 = c; best3 = pIdx;
                        }
                    }
                }
                int activeCount = 0;
                if (best1 >= 0) activePrevs[activeCount++] = best1;
                if (best2 >= 0) activePrevs[activeCount++] = best2;
                if (best3 >= 0) activePrevs[activeCount++] = best3;
                if (bestInit >= 0) activePrevs[activeCount++] = bestInit;
                if (activeCount == 0) continue;

                for (int a = 0; a < activeCount; a++) {
                    int pIdx = activePrevs[a];
                    int prevStartG = midG - (minStepG + pIdx);
                    if (prevStartG < 0) continue;
                    double[] sPrevRe = slice(normRe, prevStartG, midG, n);
                    double[] sPrevIm = slice(normIm, prevStartG, midG, n);
                    int prevBeats = beatCountAt[midG][pIdx];
                    double prevCost = dp[midG][pIdx];

                    for (int lIdx = 0; lIdx < lenRange; lIdx++) {
                        int endG = midG + minStepG + lIdx;
                        if (endG >= gridCount) break;
                        double[] sCurRe = slice(normRe, midG, endG, n);
                        double[] sCurIm = slice(normIm, midG, endG, n);
                        double dist = rotationInvariantDistance(sPrevRe, sPrevIm, sCurRe, sCurIm, allowRotation);

                        int newBeats = prevBeats + 1;
                        double newCost = (prevBeats == 1 ? 0.0 : prevCost) + dist;
                        double normNew = newCost / (newBeats - 1.0);
                        int curB = beatCountAt[endG][lIdx];
                        double normCur = (curB <= 0) ? inf : (curB == 1 ? dp[endG][lIdx] : dp[endG][lIdx] / (curB - 1.0));
                        if (normNew < normCur) {
                            dp[endG][lIdx] = newCost;
                            prevLenIdx[endG][lIdx] = pIdx;
                            beatCountAt[endG][lIdx] = newBeats;
                        }
                    }
                }
            }

            int bestEndG = -1, bestEndL = -1;
            double bestAvg = inf;
            int minTermG = Math.max(minStepG * 2, gridCount - maxStepG);
            for (int endG = minTermG; endG < gridCount; endG++) {
                for (int lIdx = 0; lIdx < lenRange; lIdx++) {
                    int b = beatCountAt[endG][lIdx];
                    if (b >= 3) {
                        double avg = dp[endG][lIdx] / (b - 1.0);
                        if (avg < bestAvg) {
                            bestAvg = avg;
                            bestEndG = endG;
                            bestEndL = lIdx;
                        }
                    }
                }
            }
            if (bestEndG < 0) {
                return new SegmentationResult(new int[0], Collections.emptyList(), 2f, 0f);
            }

            List<Integer> gridBounds = new ArrayList<>();
            int curG = bestEndG, curL = bestEndL;
            while (curL >= 0 && curG >= 0) {
                gridBounds.add(curG);
                int prevL = prevLenIdx[curG][curL];
                curG -= (minStepG + curL);
                if (prevL <= -2) {
                    gridBounds.add(Math.max(0, curG));
                    break;
                }
                curL = prevL;
            }
            Collections.reverse(gridBounds);

            int[] sampleBounds = new int[gridBounds.size()];
            for (int i = 0; i < gridBounds.size(); i++) {
                sampleBounds[i] = Math.max(0, Math.min(n - 1, gridBounds.get(i) * GRID_STEP));
            }

            List<Double> midpoints = new ArrayList<>();
            for (int i = 0; i < sampleBounds.length - 1; i++) {
                if (sampleBounds[i + 1] > sampleBounds[i]) {
                    midpoints.add(0.5 * (sampleBounds[i] + sampleBounds[i + 1]));
                }
            }

            List<Integer> rrList = new ArrayList<>();
            for (int i = 0; i < midpoints.size() - 1; i++) {
                int rrMs = (int) Math.round(((midpoints.get(i + 1) - midpoints.get(i)) / sampleRateHz) * 1000.0);
                if (rrMs >= MIN_RR_MS && rrMs <= MAX_RR_MS) {
                    rrList.add(rrMs);
                }
            }

            float avgDist = (float) Math.max(0.0, Math.min(2.0, bestAvg));
            float conf = Math.max(0f, Math.min(1f, (0.95f - avgDist) / 0.78f));
            return new SegmentationResult(sampleBounds, rrList, avgDist, conf);
        }

        private static double[] slice(double[] src, int g0, int g1, int n) {
            int a = Math.max(0, Math.min(n, g0 * GRID_STEP));
            int b = Math.max(a, Math.min(n, g1 * GRID_STEP));
            return Arrays.copyOfRange(src, a, b);
        }

        private static double[] interpolateLinear(double[] src, int targetLen) {
            if (src.length == targetLen) return src;
            double[] out = new double[targetLen];
            double scale = (src.length - 1.0) / Math.max(1, targetLen - 1);
            for (int i = 0; i < targetLen; i++) {
                double pos = i * scale;
                int idx0 = Math.max(0, Math.min(src.length - 2, (int) pos));
                double frac = pos - idx0;
                out[i] = src[idx0] * (1.0 - frac) + src[idx0 + 1] * frac;
            }
            return out;
        }
    }
}
