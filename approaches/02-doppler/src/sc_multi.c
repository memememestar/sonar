#include "sc_multi.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int sc_clap_find(const float *x, uint32_t n, double fs, double *pos, int max, double min_gap_s)
{
    if (n < 16 || max <= 0) return 0;
    /* second difference: gain (2 sin(pi f/fs))^2, i.e. -28 dB at 1.5 kHz vs a clap's 5-15 kHz */
    uint32_t B = (uint32_t)(fs * 0.001); if (B < 8) B = 8;      /* 1 ms blocks */
    uint32_t nb = (n - 2) / B;
    if (nb < 8) return 0;
    double *e = malloc(sizeof(double) * nb), *tmp = malloc(sizeof(double) * nb);
    if (!e || !tmp) { free(e); free(tmp); return 0; }
    for (uint32_t b = 0; b < nb; b++) {
        double s = 0;
        for (uint32_t i = b * B; i < (b + 1) * B; i++) { double d = x[i + 2] - 2.0 * x[i + 1] + x[i]; s += d * d; }
        e[b] = s / B;
    }
    memcpy(tmp, e, sizeof(double) * nb);
    qsort(tmp, nb, sizeof(double), cmp_d);
    double floor_e = tmp[nb / 2] + 1e-20, top = tmp[nb - 1];
    free(tmp);
    /* threshold: 25 dB above the median, but at least 1/30 of the loudest block (so a loud clap's
       tail or a second, quieter clap still count, while room noise doesn't) */
    double thr = floor_e * 316.0;
    if (thr < top / 1000.0) thr = top / 1000.0;
    int cnt = 0;
    uint32_t gap = (uint32_t)(min_gap_s * fs / B); if (gap < 1) gap = 1;
    for (uint32_t b = 1; b < nb && cnt < max; b++) {
        if (e[b] < thr || e[b - 1] >= thr) continue;
        /* refine inside the block window: first sample whose |d2| reaches 30% of the local peak */
        uint32_t i0 = b > 2 ? (b - 2) * B : 0, i1 = (b + 10) * B; if (i1 > n - 2) i1 = n - 2;
        double pk = 0;
        for (uint32_t i = i0; i < i1; i++) { double d = fabs(x[i + 2] - 2.0 * x[i + 1] + x[i]); if (d > pk) pk = d; }
        uint32_t on = b * B;
        for (uint32_t i = i0; i < i1; i++) if (fabs(x[i + 2] - 2.0 * x[i + 1] + x[i]) >= 0.3 * pk) { on = i + 1; break; }
        pos[cnt++] = on;
        b += gap;
    }
    free(e);
    return cnt;
}

double sc_tone_offset_hz(const float *x, uint32_t n, double fs, double f0)
{
    /* demodulate, boxcar-average in 20 ms blocks (nulls at multiples of 50 Hz: kills 2*f0 and other
       tones on a 50 Hz grid), unwrap the block phases and fit a line */
    uint32_t B = (uint32_t)(fs / 50.0);
    uint32_t nb = n / B;
    if (nb < 20) return 0;
    double *ph = malloc(sizeof(double) * nb), *mag = malloc(sizeof(double) * nb);
    if (!ph || !mag) { free(ph); free(mag); return 0; }
    double w = 2 * M_PI * f0 / fs;
    for (uint32_t b = 0; b < nb; b++) {
        double re = 0, im = 0;
        for (uint32_t i = b * B; i < (b + 1) * B; i++) { double a = w * i; re += x[i] * cos(a); im -= x[i] * sin(a); }
        ph[b] = atan2(im, re); mag[b] = sqrt(re * re + im * im) / B;
    }
    /* reject blocks that are much louder/quieter than typical (claps, dropouts) */
    double *tmp = malloc(sizeof(double) * nb);
    if (!tmp) { free(ph); free(mag); return 0; }
    memcpy(tmp, mag, sizeof(double) * nb);
    qsort(tmp, nb, sizeof(double), cmp_d);
    double med = tmp[nb / 2];
    free(tmp);
    if (med < 1e-6) { free(ph); free(mag); return 0; }
    /* unwrap along good blocks and fit phase = a + slope * t */
    double prev = 0, acc = 0, st = 0, sp = 0, stt = 0, stp = 0; int m = 0, first = 1;
    for (uint32_t b = 0; b < nb; b++) {
        if (mag[b] < 0.7 * med || mag[b] > 1.4 * med) continue;
        double p = ph[b];
        if (first) { acc = p; first = 0; }
        else { double d = p - prev; while (d > M_PI) d -= 2 * M_PI; while (d < -M_PI) d += 2 * M_PI; acc += d; }
        prev = p;
        double t = (b + 0.5) * B / fs;
        st += t; sp += acc; stt += t * t; stp += t * acc; m++;
    }
    free(ph); free(mag);
    if (m < 10) return 0;
    double den = m * stt - st * st;
    if (den <= 0) return 0;
    return (m * stp - st * sp) / den / (2 * M_PI);
}

void sc_resample(const float *x, uint32_t n, double a, double b, float *out, uint32_t nout)
{
    /* 16-tap Blackman-windowed sinc. Linear interpolation is NOT good enough here: when two clocks
       differ by tens of ppm the fractional position sweeps 0..1 a few times per second, and the
       interpolation's frequency-dependent gain then amplitude-modulates the tone, which shows up as
       fake "motion" sidebands a few Hz from the carrier (-50 dBc for linear, < -100 dBc for this). */
    enum { H = 8 };
    for (uint32_t i = 0; i < nout; i++) {
        double s = a + b * i;
        long k0 = (long)floor(s);
        double fr = s - k0, acc = 0;
        if (k0 - H + 1 < 0 || k0 + H >= (long)n) { out[i] = 0; continue; }
        for (int j = -H + 1; j <= H; j++) {
            double u = j - fr;                                  /* distance from s to sample k0 + j */
            double sinc = fabs(u) < 1e-9 ? 1 : sin(M_PI * u) / (M_PI * u);
            double w = 0.42 + 0.5 * cos(M_PI * u / H) + 0.08 * cos(2 * M_PI * u / H);
            acc += x[k0 + j] * sinc * w;
        }
        out[i] = (float)acc;
    }
}

static sc_pt unit(sc_pt from, sc_pt to)
{
    double dx = to.x - from.x, dy = to.y - from.y, r = sqrt(dx * dx + dy * dy);
    sc_pt u = { 0, 0 };
    if (r > 1e-9) { u.x = dx / r; u.y = dy / r; }
    return u;
}

double sc_bistatic_speed(sc_pt spk, sc_pt mic, sc_pt p, sc_pt v)
{
    sc_pt us = unit(spk, p), um = unit(mic, p);
    return -0.5 * (v.x * (us.x + um.x) + v.y * (us.y + um.y));
}

/* Velocity for a person who is at p at time tref and walked at constant v before that. Robust:
   a pair whose speed is near 0 sits in the detector's clutter notch (|fd| < 2 Hz) and then reports
   some other peak, so readings that disagree by more than SC_OUTLIER m/s are dropped and the fit
   is redone. Returns the truncated cost: sum of w * min(e^2, SC_OUTLIER^2). */
#define SC_MULTI_MAXOBS 1024
#define SC_OUTLIER 0.12
static int ls_v(const double *ax, const double *ay, const sc_pair_obs *o, const unsigned char *use, int k, sc_pt *v)
{
    double a11 = 0, a12 = 0, a22 = 0, b1 = 0, b2 = 0;
    for (int i = 0; i < k; i++) {
        if (!use[i]) continue;
        double w = o[i].weight > 0 ? o[i].weight : 1;
        a11 += w * ax[i] * ax[i]; a12 += w * ax[i] * ay[i]; a22 += w * ay[i] * ay[i];
        b1 += w * ax[i] * o[i].v_meas; b2 += w * ay[i] * o[i].v_meas;
    }
    double det = a11 * a22 - a12 * a12;
    if (fabs(det) < 1e-9 * (a11 + a22) * (a11 + a22) + 1e-15) return -1;
    v->x = (a22 * b1 - a12 * b2) / det;
    v->y = (a11 * b2 - a12 * b1) / det;
    return 0;
}

static double fit_at(const sc_pair_obs *o, int k, sc_pt p, double tref, int moving_pos, sc_pt *v)
{
    static double ax[SC_MULTI_MAXOBS], ay[SC_MULTI_MAXOBS];
    static unsigned char use[SC_MULTI_MAXOBS];
    if (k > SC_MULTI_MAXOBS) k = SC_MULTI_MAXOBS;
    v->x = v->y = 0;
    double cost = 1e30;
    for (int it = 0; it < (moving_pos ? 3 : 1); it++) {
        for (int i = 0; i < k; i++) {
            double dt = o[i].t - tref;
            sc_pt q = { p.x + v->x * dt, p.y + v->y * dt };
            sc_pt us = unit(o[i].spk, q), um = unit(o[i].mic, q);
            ax[i] = -0.5 * (us.x + um.x); ay[i] = -0.5 * (us.y + um.y);
            use[i] = 1;
        }
        if (ls_v(ax, ay, o, use, k, v)) { v->x = v->y = 0; return 1e30; }
        for (int pass = 0; pass < 2; pass++) {          /* drop the readings that disagree, refit */
            int n = 0;
            for (int i = 0; i < k; i++) { use[i] = fabs(ax[i] * v->x + ay[i] * v->y - o[i].v_meas) < SC_OUTLIER * (pass ? 1 : 2); n += use[i]; }
            sc_pt v2;
            if (n >= 3 && ls_v(ax, ay, o, use, k, &v2) == 0) *v = v2;
        }
        cost = 0;
        for (int i = 0; i < k; i++) {
            double w = o[i].weight > 0 ? o[i].weight : 1, e = ax[i] * v->x + ay[i] * v->y - o[i].v_meas;
            cost += w * (fabs(e) < SC_OUTLIER ? e * e : SC_OUTLIER * SC_OUTLIER);
        }
    }
    return cost;
}

int sc_vel_solve(const sc_pair_obs *obs, int k, const sc_vel_area *area, const sc_pt *pred, sc_vel_fix *out)
{
    if (k < 3) return -1;
    double step = area->step > 0 ? area->step : 0.1, best = 1e300, wsum = 0, tref = obs[0].t, tmin = obs[0].t;
    for (int i = 0; i < k; i++) {
        wsum += obs[i].weight > 0 ? obs[i].weight : 1;
        if (obs[i].t > tref) tref = obs[i].t;
        if (obs[i].t < tmin) tmin = obs[i].t;
    }
    int span = tref - tmin > 1e-6;
    sc_vel_fix f = { { 0, 0 }, { 0, 0 }, 0, k };
    for (double y = area->ymin; y <= area->ymax + 1e-9; y += step)
        for (double x = area->xmin; x <= area->xmax + 1e-9; x += step) {
            sc_pt p = { x, y }, v;
            double s = fit_at(obs, k, p, tref, span, &v) / wsum;
            if (pred) { double dx = x - pred->x, dy = y - pred->y; s += area->prior_w * (dx * dx + dy * dy); }
            if (s < best) { best = s; f.p = p; f.v = v; }
        }
    sc_pt v;
    f.rms = sqrt(fit_at(obs, k, f.p, tref, span, &v) / wsum);
    *out = f;
    return 0;
}
