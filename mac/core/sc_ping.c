#include "sc_ping.h"
#include "sc_audio.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

sc_ping_params sc_ping_defaults(void)
{
    sc_ping_params p = { 2000, 20000, 0.02, 6.0, 1.0, 343.0 };
    return p;
}

void sc_ping_free(sc_ping *j)
{
    free(j->chirp); free(j->rx); free(j->ref); free(j->env);
    memset(j, 0, sizeof *j);
}

static void clamp_params(sc_ping_params *p, double sr)
{
    double ny = sr / 2 - 100;
    if (p->f0 < 20) p->f0 = 20;
    if (p->f0 > ny) p->f0 = ny;
    if (p->f1 < 20) p->f1 = 20;
    if (p->f1 > ny) p->f1 = ny;
    if (p->length_s < 0.001) p->length_s = 0.001;
    if (p->length_s > 2) p->length_s = 2;
    if (p->range_m < 0.5) p->range_m = 0.5;
    if (p->range_m > 60) p->range_m = 60;
    if (p->latency_pad_s < 0.1) p->latency_pad_s = 0.1;
    if (p->c <= 0) p->c = 343;
}

int sc_ping_begin(sc_ping *j, const sc_ping_params *p)
{
    sc_ping_free(j);
    j->sample_rate = sc_audio_sample_rate();
    if (!j->sample_rate || !sc_audio_running()) return -1;
    j->p = *p;
    clamp_params(&j->p, j->sample_rate);
    j->chirp = sc_chirp(j->sample_rate, j->p.f0, j->p.f1, j->p.length_s, 0.9, &j->nchirp);
    if (!j->chirp) return -1;
    uint64_t q = sc_audio_play(j->chirp, j->nchirp);
    if (q == SC_NO_FRAME) { sc_ping_free(j); return -1; }
    j->pre = (uint32_t)(0.05 * j->sample_rate);
    j->start_frame = q > j->pre ? q - j->pre : 0;
    j->pre = (uint32_t)(q - j->start_frame);
    j->end_frame = q + j->nchirp + (uint64_t)((2 * j->p.range_m / j->p.c + j->p.latency_pad_s) * j->sample_rate);
    return 0;
}

int sc_ping_ready(const sc_ping *j)
{
    return j->chirp && sc_audio_frames() >= j->end_frame;
}

int sc_ping_finish(sc_ping *j)
{
    uint32_t n = (uint32_t)(j->end_frame - j->start_frame);
    float *rx = malloc(sizeof(float) * n);
    if (!rx) return -1;
    if (sc_audio_read(j->start_frame, n, rx) != 0) { free(rx); return -1; }
    int r = sc_ping_analyze(j, rx, n, j->pre);
    free(rx);
    return r;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int sc_ping_analyze(sc_ping *j, const float *rx, uint32_t n, uint32_t pre)
{
    if (!j->chirp) {
        if (!j->sample_rate) return -1;
        clamp_params(&j->p, j->sample_rate);
        j->chirp = sc_chirp(j->sample_rate, j->p.f0, j->p.f1, j->p.length_s, 0.9, &j->nchirp);
        if (!j->chirp) return -1;
    }
    free(j->rx); free(j->ref); free(j->env);
    j->n = n; j->pre = pre;
    j->rx = malloc(sizeof(float) * n);
    j->ref = calloc(n, sizeof(float));
    j->env = malloc(sizeof(double) * n);
    if (!j->rx || !j->ref || !j->env) return -1;
    memcpy(j->rx, rx, sizeof(float) * n);
    for (uint32_t i = 0; i < j->nchirp && pre + i < n; i++) j->ref[pre + i] = j->chirp[i];
    if (sc_matched_filter(j->rx, n, j->chirp, j->nchirp, j->env) != 0) return -1;

    uint32_t jd = 0;
    for (uint32_t i = 1; i < n; i++) if (j->env[i] > j->env[jd]) jd = i;
    j->jd = jd;
    j->direct_ms = ((double)jd - pre) / j->sample_rate * 1000.0;
    double bw = fabs(j->p.f1 - j->p.f0);
    j->resolution_cm = bw > 0 ? j->p.c / (2 * bw) * 100.0 : 0;

    double *tmp = malloc(sizeof(double) * n);
    if (tmp) {
        memcpy(tmp, j->env, sizeof(double) * n);
        qsort(tmp, n, sizeof(double), cmp_double);
        double med = tmp[n / 2] > 0 ? tmp[n / 2] : 1e-30;
        j->snr_db = 20 * log10(j->env[jd] / med);
        free(tmp);
    }
    double sep = 2 * j->resolution_cm / 100.0;
    if (sep < 0.05) sep = 0.05;
    /* only report echoes at least 10 dB above the median floor (and above -45 dB re direct) */
    double min_db = -j->snr_db + 10.0;
    if (min_db < -45.0) min_db = -45.0;
    j->necho = sc_find_echoes(j->env, n, jd, j->sample_rate, j->p.c, 0.15, j->p.range_m, sep, min_db,
                              j->echoes, SC_PING_MAX_ECHOES);
    return 0;
}
