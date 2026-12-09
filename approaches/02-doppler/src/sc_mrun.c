#include "sc_mrun.h"
#include "sc_doppler.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int sc_mrun(const sc_mrun_in *in, sc_mrun_sync *sy, sc_mrun_cb cb, void *user, char *err, int errlen)
{
    int S = in->nspk, M = in->nmic;
    if (S < 1 || M < 1 || S > SC_MRUN_MAX || M > SC_MRUN_MAX) { snprintf(err, errlen, "need 1-8 speakers and 1-8 phones"); return -1; }
    for (int m = 0; m < M; m++) sy->ppm_clap[m] = sy->ppm_tone[m] = NAN;

    /* 1. claps. The first clap in every recording is the sync clap. For the drift, use the latest
       clap of phone 1 that every other phone also heard at the same time after its first clap
       (within 20 ms + 300 ppm), so a knock or a bump heard by only some phones is ignored. */
    double c1[SC_MRUN_MAX], c2[SC_MRUN_MAX], cl[SC_MRUN_MAX][16];
    int two = 0;
    for (int m = 0; m < M; m++) {
        int k = sc_clap_find(in->x[m], in->n[m], in->fs[m], cl[m], 16, 1.0);
        sy->nclaps[m] = k;
        if (k < 1) { snprintf(err, errlen, "no clap found in phone %d", m + 1); return -2; }
        c1[m] = c2[m] = cl[m][0];
    }
    for (int j = sy->nclaps[0] - 1; j > 0 && !two; j--) {
        double dref = (cl[0][j] - cl[0][0]) / in->fs[0];
        if (dref < 5) break;
        int all = 1;
        for (int m = 1; m < M && all; m++) {
            int hit = -1;
            for (int i = 1; i < sy->nclaps[m]; i++)
                if (fabs((cl[m][i] - cl[m][0]) / in->fs[m] - dref) < 0.02 + 300e-6 * dref) hit = i;
            if (hit < 0) all = 0; else c2[m] = cl[m][hit];
        }
        if (all) { two = 1; c2[0] = cl[0][j]; }
    }
    for (int m = 0; m < M; m++) { sy->clap_s[m][0] = c1[m] / in->fs[m]; sy->clap_s[m][1] = c2[m] / in->fs[m]; }

    /* 2. clock of each phone vs phone 1. b = phone-m samples per phone-1 sample */
    double b[SC_MRUN_MAX], a[SC_MRUN_MAX], bt[SC_MRUN_MAX];
    int tones_ok = 1, disagree = 0;
    for (int m = 0; m < M; m++) {
        double nominal = in->fs[m] / in->fs[0];
        double ft = 0; int nt = 0;
        for (int s = 0; s < S; s++) {
            double o0 = sc_tone_offset_hz(in->x[0], in->n[0], in->fs[0], in->f0[s]);
            double om = sc_tone_offset_hz(in->x[m], in->n[m], in->fs[m], in->f0[s]);
            if (o0 != 0 && om != 0) { ft += (in->f0[s] + o0) / (in->f0[s] + om); nt++; }
        }
        bt[m] = nt ? nominal * ft / nt : nominal;
        if (nt) sy->ppm_tone[m] = (ft / nt - 1) * 1e6; else tones_ok = 0;
        if (two) {
            b[m] = (c2[m] - c1[m]) / (c2[0] - c1[0]);
            sy->ppm_clap[m] = (b[m] / nominal - 1) * 1e6;
            /* the tone is far more precise than two claps; a big disagreement means a clap was
               mismatched or the phone dropped audio between the claps */
            if (nt && fabs(sy->ppm_clap[m] - sy->ppm_tone[m]) > 50) disagree = 1;
        } else b[m] = bt[m];
    }
    if (two && disagree && tones_ok) { two = 0; for (int m = 0; m < M; m++) b[m] = bt[m]; }
    for (int m = 0; m < M; m++) {
        a[m] = c1[m] - b[m] * c1[0];                  /* phone-m sample = a + b * phone-1 sample */
        sy->offset_s[m] = -a[m] / b[m] / in->fs[0];   /* phone m started this long after phone 1 */
    }
    int any_tone = 0;
    for (int m = 1; m < M; m++) any_tone |= !isnan(sy->ppm_tone[m]);
    sy->drift_from = two ? 2 : (disagree && tones_ok) ? 3 : (any_tone ? 1 : 0);

    /* 3. common span on the phone-1 timeline: after the first clap, until the data ends */
    double fs = in->fs[0];
    double i0 = c1[0] + 0.3 * fs, i1 = 1e300;
    for (int m = 0; m < M; m++) {
        double lo = (0 - a[m]) / b[m], hi = (in->n[m] - 2 - a[m]) / b[m];
        if (lo > i0) i0 = lo;
        if (hi < i1) i1 = hi;
    }
    if (i1 - i0 < 3 * fs) { snprintf(err, errlen, "recordings overlap by less than 3 s after the clap"); return -1; }
    sy->t_start = i0 / fs; sy->t_end = i1 / fs;
    if (!cb) return 0;                                /* sync report only */

    /* 4. detectors */
    sc_doppler *d[SC_MRUN_PAIRS] = {0};
    for (int s = 0; s < S; s++)
        for (int m = 0; m < M; m++) {
            sc_dop_params p = sc_doppler_defaults(fs);
            p.f0 = in->f0[s];
            if (in->detect_db > 0) p.detect_db = in->detect_db;
            if (!(d[s * M + m] = sc_doppler_create(&p))) {
                snprintf(err, errlen, "bad tone %.0f Hz", in->f0[s]);
                for (int i = 0; i < SC_MRUN_PAIRS; i++) sc_doppler_destroy(d[i]);
                return -1;
            }
        }
    double win = sc_doppler_params(d[0])->nfft / sc_doppler_bb_rate(d[0]);
    uint32_t hop = (uint32_t)((in->hop > 0 ? in->hop : 0.1) * fs);
    float *buf = malloc(sizeof(float) * hop);
    int K = S * M, need = in->min_votes > 0 ? in->min_votes : (K + 1) / 2;
    if (need < 2 && K >= 2) need = 2;
    if (need > K) need = K;
    sc_pt prev = {0, 0}, prev_v = {0, 0}; int have_prev = 0; double prev_t = 0;
    double track_s = in->track_s > 0 ? in->track_s : 1.0;
    enum { HMAX = 1024 };
    sc_pair_obs *hist = malloc(sizeof(sc_pair_obs) * HMAX); int nh = 0;

    for (double i = i0; i + hop <= i1; i += hop) {
        for (int m = 0; m < M; m++) {
            sc_resample(in->x[m], in->n[m], a[m] + b[m] * i, b[m], buf, hop);
            for (int s = 0; s < S; s++) sc_doppler_push(d[s * M + m], buf, hop);
        }
        sc_mrun_frame f = {0};
        f.npairs = K;
        int ok = 1;
        for (int k = 0; k < K && ok; k++) {
            sc_dop_frame fr;
            if (sc_doppler_analyze(d[k], &fr)) { ok = 0; break; }
            f.t = (i + hop) / fs - win / 2;
            f.v_pair[k] = fr.v_mps; f.snr[k] = fr.snr_db; f.carrier_db[k] = fr.carrier_db; f.moving[k] = fr.motion;
            f.votes += fr.motion;
        }
        if (!ok) continue;
        /* skip windows that contain the last clap (broadband burst looks like motion) */
        double tc2 = (c2[0]) / fs;
        if (two && f.t + win / 2 + 0.3 > tc2 && f.t - win / 2 - 0.1 < tc2) continue;
        f.motion = f.votes >= need;
        if (!f.motion) nh = 0;                        /* walk interrupted: start a new track */
        if (f.motion && in->has_area) {
            /* append this update's moving pairs, drop readings older than the track span */
            int keep = 0;
            for (int i = 0; i < nh; i++) if (f.t - hist[i].t <= track_s) hist[keep++] = hist[i];
            nh = keep;
            for (int s = 0; s < S; s++)
                for (int m = 0; m < M; m++)
                    if (f.moving[s * M + m] && nh < HMAX) {
                        sc_pair_obs *o = &hist[nh++];
                        o->spk = in->spk[s]; o->mic = in->mic[m]; o->v_meas = f.v_pair[s * M + m];
                        o->weight = 1; o->t = f.t;
                    }
            sc_pt pred = prev;
            if (have_prev) { double dt = f.t - prev_t; pred.x += prev_v.x * dt; pred.y += prev_v.y * dt; }
            if (sc_vel_solve(hist, nh, &in->area, have_prev && f.t - prev_t < 1.0 ? &pred : NULL, &f.fix) == 0) {
                f.fix_ok = 1; prev = f.fix.p; prev_v = f.fix.v; prev_t = f.t; have_prev = 1;
            }
        }
        if (cb) cb(&f, user);
    }
    free(buf); free(hist);
    for (int k = 0; k < K; k++) sc_doppler_destroy(d[k]);
    return 0;
}
