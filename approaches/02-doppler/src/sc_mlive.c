#include "sc_mlive.h"
#include "sc_doppler.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define HMAX 1024
#define TRUTH_N 64

typedef struct { int present; sc_pt p0, p1; double limb_ph, speed; } person;
typedef struct { double t; sc_pt p, v; } truth;

struct sc_mlive {
    sc_mlive_cfg c;
    sc_doppler *d[SC_ML_PAIRS];
    float *buf[SC_ML_DEV];
    uint32_t hop_n, in_hop;
    double n_done;                       /* samples generated so far */
    double win;                          /* detector window, s */
    double st_ph[SC_ML_DEV][SC_ML_DEV];  /* phase of the direct sound, speaker s at phone m */
    double spk_ph[SC_ML_DEV];
    person pp[SC_ML_PEOPLE];
    unsigned rng;
    truth tr[TRUTH_N]; int ntr;
    sc_pair_obs hist[HMAX]; int nh;
    sc_pt prev, prev_v; int have_prev; double prev_t;
};

static double dist(sc_pt a, sc_pt b) { double dx = a.x - b.x, dy = a.y - b.y; return sqrt(dx * dx + dy * dy); }
static double urand(unsigned *s) { *s = *s * 1103515245u + 12345u; return ((*s >> 8) + 0.5) / 16777216.0; }

sc_mlive_cfg sc_mlive_defaults(void)
{
    sc_mlive_cfg c;
    memset(&c, 0, sizeof c);
    c.c = 343; c.fs = 48000;
    c.nspk = 2;
    c.spk[0] = (sc_pt){ -1.5, -1.2 }; c.f0[0] = 1500;
    c.spk[1] = (sc_pt){  1.3, -1.5 }; c.f0[1] = 1900;
    c.nmic = 2;
    c.mic[0] = (sc_pt){ -1.0, -0.05 };
    c.mic[1] = (sc_pt){  1.0, -0.05 };
    c.static_amp = 0.15; c.target_dbc = -45; c.own_room_db = 20; c.noise_dbfs = -70; c.limbs = 0.4;
    c.hop = 0.1; c.track_s = 1.0; c.detect_db = 15; c.min_votes = 0;
    c.area = (sc_vel_area){ -3, 0.3, 3, 5, 0.1, 0 };
    c.seed = 11;
    return c;
}

const sc_mlive_cfg *sc_mlive_config(const sc_mlive *e) { return &e->c; }

void sc_mlive_destroy(sc_mlive *e)
{
    if (!e) return;
    for (int k = 0; k < SC_ML_PAIRS; k++) sc_doppler_destroy(e->d[k]);
    for (int m = 0; m < SC_ML_DEV; m++) free(e->buf[m]);
    free(e);
}

sc_mlive *sc_mlive_create(const sc_mlive_cfg *cfg)
{
    if (cfg->nspk < 1 || cfg->nspk > SC_ML_DEV || cfg->nmic < 1 || cfg->nmic > SC_ML_DEV || cfg->fs < 8000) return NULL;
    sc_mlive *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->c = *cfg;
    if (e->c.hop <= 0) e->c.hop = 0.1;
    if (e->c.track_s <= 0) e->c.track_s = 1.0;
    e->hop_n = (uint32_t)(e->c.hop * e->c.fs + 0.5);
    for (int s = 0; s < cfg->nspk; s++) {
        e->spk_ph[s] = 0.4 * s;
        for (int m = 0; m < cfg->nmic; m++) {
            sc_dop_params p = sc_doppler_defaults(cfg->fs);
            p.f0 = cfg->f0[s]; p.c = cfg->c;
            if (cfg->detect_db > 0) p.detect_db = cfg->detect_db;
            if (!(e->d[s * cfg->nmic + m] = sc_doppler_create(&p))) { sc_mlive_destroy(e); return NULL; }
            e->st_ph[s][m] = -2 * M_PI * cfg->f0[s] * dist(cfg->spk[s], cfg->mic[m]) / cfg->c + e->spk_ph[s];
        }
    }
    for (int m = 0; m < cfg->nmic; m++)
        if (!(e->buf[m] = malloc(sizeof(float) * e->hop_n))) { sc_mlive_destroy(e); return NULL; }
    e->win = sc_doppler_params(e->d[0])->nfft / sc_doppler_bb_rate(e->d[0]);
    e->rng = cfg->seed * 2654435761u + 1u;
    return e;
}

void sc_mlive_set_person(sc_mlive *e, int i, sc_pt p, int present)
{
    if (i < 0 || i >= SC_ML_PEOPLE) return;
    person *q = &e->pp[i];
    if (present && !q->present) q->p0 = p;
    q->present = present;
    q->p1 = p;
}

/* One chunk of n samples (positions move from a0 to a1 of the way p0 -> p1). */
static void synth(sc_mlive *e, uint32_t n, double a0, double a1, double steps_total)
{
    const sc_mlive_cfg *c = &e->c;
    double sig = pow(10, c->noise_dbfs / 20) * 1.7320508;         /* uniform sum -> unit variance */
    double amp_p[SC_ML_PEOPLE], limb_a[SC_ML_PEOPLE], gait_dph = 2 * M_PI * 1.8 / c->fs;
    for (int k = 0; k < SC_ML_PEOPLE; k++) {
        person *q = &e->pp[k];
        double behind = q->p1.y > 0 ? 0 : c->own_room_db;
        amp_p[k] = c->static_amp * pow(10, (c->target_dbc + behind) / 20);
        double sp = q->speed > 1 ? 1 : q->speed;
        limb_a[k] = 0.15 * sp;                                     /* arm/leg swing, m */
    }
    (void)steps_total;
    for (uint32_t i = 0; i < n; i++) {
        double t = (e->n_done + i) / c->fs;
        double a = a0 + (a1 - a0) * (i + 1) / n;
        sc_pt q[SC_ML_PEOPLE]; double dl[SC_ML_PEOPLE];
        for (int k = 0; k < SC_ML_PEOPLE; k++) {
            person *pp = &e->pp[k];
            if (!pp->present) continue;
            q[k].x = pp->p0.x + a * (pp->p1.x - pp->p0.x);
            q[k].y = pp->p0.y + a * (pp->p1.y - pp->p0.y);
            if (pp->speed > 0.05) pp->limb_ph += gait_dph;
            dl[k] = 2 * limb_a[k] * sin(pp->limb_ph);
        }
        for (int m = 0; m < c->nmic; m++) {
            double v = 0;
            for (int s = 0; s < c->nspk; s++) {
                double w = 2 * M_PI * c->f0[s];
                v += c->static_amp * sin(w * t + e->st_ph[s][m]);
                for (int k = 0; k < SC_ML_PEOPLE; k++) {
                    if (!e->pp[k].present) continue;
                    double r1 = dist(q[k], c->spk[s]), r2 = dist(q[k], c->mic[m]);
                    double g = 4 / (r1 * r2 + 0.25);                /* 1 at 2 m + 2 m */
                    if (g > 6) g = 6;
                    double L = r1 + r2, A = amp_p[k] * g;
                    v += A * sin(w * (t - L / c->c) + e->spk_ph[s]);
                    if (c->limbs > 0)
                        v += A * c->limbs * sin(w * (t - (L + dl[k]) / c->c) + e->spk_ph[s] + 1.0);
                }
            }
            double u = urand(&e->rng) + urand(&e->rng) + urand(&e->rng) + urand(&e->rng) - 2;
            e->buf[m][e->in_hop + i] = (float)(v + sig * u);
        }
    }
}

static truth truth_at(const sc_mlive *e, double t)
{
    truth best = e->tr[0]; double bd = 1e300;
    for (int i = 0; i < e->ntr && i < TRUTH_N; i++) {
        double d = fabs(e->tr[i].t - t);
        if (d < bd) { bd = d; best = e->tr[i]; }
    }
    return best;
}

static int analyse(sc_mlive *e, sc_mlive_frame *f)
{
    const sc_mlive_cfg *c = &e->c;
    int S = c->nspk, M = c->nmic, K = S * M;
    int need = c->min_votes > 0 ? c->min_votes : (K + 1) / 2;
    if (need < 2 && K >= 2) need = 2;
    if (need > K) need = K;
    memset(f, 0, sizeof *f);
    f->npairs = K;
    double t_end = e->n_done / c->fs;
    f->t = t_end - e->win / 2;
    for (int k = 0; k < K; k++) {
        sc_dop_frame fr;
        if (sc_doppler_analyze(e->d[k], &fr)) return 0;
        f->v_pair[k] = fr.v_mps; f->snr[k] = fr.snr_db; f->moving[k] = fr.motion;
        f->votes += fr.motion;
    }
    truth tr = truth_at(e, f->t);
    f->p_true = tr.p; f->v_true_xy = tr.v;
    f->speed_min = 1e9; f->speed_max = 0;
    for (int i = 0; i < e->ntr && i < TRUTH_N; i++)
        if (fabs(e->tr[i].t - e->hop_n / c->fs / 2 - f->t) <= e->win / 2 + 1e-9) {
            double sp = sqrt(e->tr[i].v.x * e->tr[i].v.x + e->tr[i].v.y * e->tr[i].v.y);
            if (sp < f->speed_min) f->speed_min = sp;
            if (sp > f->speed_max) f->speed_max = sp;
        }
    if (f->speed_min > f->speed_max) f->speed_min = f->speed_max = 0;
    for (int s = 0; s < S; s++)
        for (int m = 0; m < M; m++)
            f->v_true[s * M + m] = e->pp[0].present ? sc_bistatic_speed(c->spk[s], c->mic[m], tr.p, tr.v) : 0;
    f->motion = f->votes >= need;
    if (!f->motion) e->nh = 0;
    if (f->motion) {
        int keep = 0;
        for (int i = 0; i < e->nh; i++) if (f->t - e->hist[i].t <= c->track_s) e->hist[keep++] = e->hist[i];
        e->nh = keep;
        for (int s = 0; s < S; s++)
            for (int m = 0; m < M; m++)
                if (f->moving[s * M + m] && e->nh < HMAX) {
                    sc_pair_obs *o = &e->hist[e->nh++];
                    o->spk = c->spk[s]; o->mic = c->mic[m]; o->v_meas = f->v_pair[s * M + m];
                    o->weight = 1; o->t = f->t;
                }
        sc_pt pred = e->prev;
        if (e->have_prev) { double dt = f->t - e->prev_t; pred.x += e->prev_v.x * dt; pred.y += e->prev_v.y * dt; }
        if (sc_vel_solve(e->hist, e->nh, &c->area, e->have_prev && f->t - e->prev_t < 1.0 ? &pred : NULL, &f->fix) == 0) {
            f->fix_ok = 1; e->prev = f->fix.p; e->prev_v = f->fix.v; e->prev_t = f->t; e->have_prev = 1;
        }
    }
    return 1;
}

int sc_mlive_step(sc_mlive *e, double dt, sc_mlive_frame *out, int max)
{
    const sc_mlive_cfg *c = &e->c;
    if (dt <= 0) return 0;
    double target = floor((e->n_done / c->fs + dt) * c->fs + 0.5);
    uint32_t N = (uint32_t)(target - e->n_done), done = 0;
    int nf = 0;
    for (int k = 0; k < SC_ML_PEOPLE; k++) {
        person *q = &e->pp[k];
        q->speed = q->present ? dist(q->p0, q->p1) / dt : 0;
    }
    sc_pt vel0 = { (e->pp[0].p1.x - e->pp[0].p0.x) / dt, (e->pp[0].p1.y - e->pp[0].p0.y) / dt };
    while (done < N) {
        uint32_t n = e->hop_n - e->in_hop;
        if (n > N - done) n = N - done;
        double a0 = (double)done / N, a1 = (double)(done + n) / N;
        synth(e, n, a0, a1, N);
        e->in_hop += n; done += n;
        if (e->in_hop == e->hop_n) {
            for (int m = 0; m < c->nmic; m++)
                for (int s = 0; s < c->nspk; s++) sc_doppler_push(e->d[s * c->nmic + m], e->buf[m], e->hop_n);
            e->n_done += n;
            e->in_hop = 0;
            person *p = &e->pp[0];
            truth tr = { e->n_done / c->fs, { p->p0.x + a1 * (p->p1.x - p->p0.x), p->p0.y + a1 * (p->p1.y - p->p0.y) },
                         p->present ? vel0 : (sc_pt){ 0, 0 } };
            e->tr[e->ntr % TRUTH_N] = tr; e->ntr++;
            if (e->ntr >= 2 * TRUTH_N) e->ntr -= TRUTH_N;
            sc_mlive_frame f;
            if (analyse(e, &f) && nf < max) out[nf++] = f;
        } else e->n_done += n;
    }
    for (int k = 0; k < SC_ML_PEOPLE; k++) e->pp[k].p0 = e->pp[k].p1;
    return nf;
}

const double *sc_mlive_spectrum(const sc_mlive *e, int pair, int *nbins, double *mps_per_bin)
{
    if (pair < 0 || pair >= e->c.nspk * e->c.nmic) return NULL;
    double df;
    const double *s = sc_doppler_spectrum(e->d[pair], &df);
    *nbins = sc_doppler_params(e->d[pair])->nfft;
    *mps_per_bin = sc_doppler_hz_to_mps(e->d[pair], df);
    return s;
}

/* ---------------- scenarios ---------------- */

typedef struct { double t, x, y; } wp;
#define END { -1, 0, 0 }
static const wp W_along[]   = { { 0, -2.5, 1.5 }, { 2, -2.5, 1.5 }, { 8.25, 2.5, 1.5 }, { 11, 2.5, 1.5 }, END };
static const wp W_toward[]  = { { 0, 0, 4 }, { 2, 0, 4 }, { 6, 0, 1 }, { 7, 0, 1 }, { 11, 0, 4 }, { 13, 0, 4 }, END };
static const wp W_diag[]    = { { 0, -2.5, 4 }, { 2, -2.5, 4 }, { 7, 1.5, 1 }, { 9, 1.5, 1 }, END };
static const wp W_stopgo[]  = { { 0, -2.5, 2 }, { 2, -2.5, 2 }, { 4.5, -0.5, 2 }, { 7.5, -0.5, 2 }, { 10.5, 2, 2 }, { 13, 2, 2 }, END };
static const wp W_still[]   = { { 0, 0, 2 }, { 14, 0, 2 }, END };
static const wp W_ourroom[] = { { 0, -2.5, -2 }, { 2, -2.5, -2 }, { 8, 2.5, -2 }, { 14, 2.5, -2 }, END };
static const wp W_two_b[]   = { { 0, 1.5, 4 }, { 2, 1.5, 4 }, { 6, 1.5, 1.2 }, { 11, 1.5, 1.2 }, END };
static const wp W_tour[]    = { { 0, -2, 1.5 }, { 3, -2, 1.5 }, { 8, 2, 1.5 }, { 13, 2, 4 }, { 19, -1, 2 }, { 24, -1, 2 }, END };

typedef struct { sc_mlive_scen_info info; const wp *p[SC_ML_PEOPLE]; } scen;
static const scen SC[] = {
    { { "Walk along the wall", "Left to right at 0.8 m/s, 1.5 m behind the wall", 11, 0, 0 }, { W_along } },
    { { "Toward and away", "Walks up to the wall, pauses, walks back", 13, 0, 0 }, { W_toward } },
    { { "Diagonal", "From the far left corner toward the wall on the right", 9, 0, 0 }, { W_diag } },
    { { "Stop and go", "Walks, stands 3 s, walks on", 13, 0, 0 }, { W_stopgo } },
    { { "Thick wall", "Walk along the wall, echo 15 dB weaker (-60 dBc)", 11, -60, 0 }, { W_along } },
    { { "Noisy room", "Walk along the wall, loud background noise (-50 dBFS)", 11, 0, -50 }, { W_along } },
    { { "Someone in OUR room", "Person behind the wall stands still; someone walks on our side", 14, 0, 0 }, { W_still, W_ourroom } },
    { { "Two people", "One walks along the wall, another comes toward it", 11, 0, 0 }, { W_along, W_two_b } },
    { { "Full tour", "Along, away, diagonal back, stop", 24, 0, 0 }, { W_tour } },
    { { "Empty room", "Nobody there: should stay QUIET", 10, 0, 0 }, { 0 } },
};
#define NSC ((int)(sizeof SC / sizeof SC[0]))

int sc_mlive_nscen(void) { return NSC; }
const sc_mlive_scen_info *sc_mlive_scen(int id) { return id >= 0 && id < NSC ? &SC[id].info : NULL; }

void sc_mlive_scen_apply(int id, sc_mlive_cfg *cfg)
{
    if (id < 0 || id >= NSC) return;
    if (SC[id].info.target_dbc != 0) cfg->target_dbc = SC[id].info.target_dbc;
    if (SC[id].info.noise_dbfs != 0) cfg->noise_dbfs = SC[id].info.noise_dbfs;
}

int sc_mlive_scen_pos(int id, int i, double t, sc_pt *p)
{
    if (id < 0 || id >= NSC || i < 0 || i >= SC_ML_PEOPLE || !SC[id].p[i]) return 0;
    const wp *w = SC[id].p[i];
    if (t <= w[0].t) { *p = (sc_pt){ w[0].x, w[0].y }; return 1; }
    int k = 1;
    for (; w[k].t >= 0; k++)
        if (t <= w[k].t) {
            double a = (t - w[k - 1].t) / (w[k].t - w[k - 1].t);
            *p = (sc_pt){ w[k - 1].x + a * (w[k].x - w[k - 1].x), w[k - 1].y + a * (w[k].y - w[k - 1].y) };
            return 1;
        }
    *p = (sc_pt){ w[k - 1].x, w[k - 1].y };
    return 1;
}

/* ---------------- score ---------------- */

void sc_mlive_score_add(sc_mlive_score *s, const sc_mlive_frame *f)
{
    if (f->speed_min > 0.3) {                 /* walking during the whole window */
        s->moving_frames++;
        s->detected += f->motion;
        if (f->fix_ok) {
            double a = atan2(f->fix.v.y, f->fix.v.x) - atan2(f->v_true_xy.y, f->v_true_xy.x);
            while (a > M_PI) a -= 2 * M_PI;
            while (a < -M_PI) a += 2 * M_PI;
            if (s->nhead < 4096) s->head_err[s->nhead++] = fabs(a) * 180 / M_PI;
            if (s->npos < 4096) s->pos_err[s->npos++] = dist(f->fix.p, f->p_true);
        }
    } else if (f->speed_max < 0.05) {         /* standing still during the whole window */
        s->still_frames++;
        s->false_alarms += f->motion;
    }
}

static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double median(const double *v, int n)
{
    if (n <= 0) return NAN;
    double *t = malloc(sizeof(double) * n);
    if (!t) return NAN;
    memcpy(t, v, sizeof(double) * n);
    qsort(t, n, sizeof(double), cmpd);
    double m = n % 2 ? t[n / 2] : 0.5 * (t[n / 2 - 1] + t[n / 2]);
    free(t);
    return m;
}

void sc_mlive_score_get(const sc_mlive_score *s, double *det, double *fa, double *head, double *pos)
{
    *det = s->moving_frames ? 100.0 * s->detected / s->moving_frames : NAN;
    *fa = s->still_frames ? 100.0 * s->false_alarms / s->still_frames : NAN;
    *head = median(s->head_err, s->nhead);
    *pos = median(s->pos_err, s->npos);
}
