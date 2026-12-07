#include "sc_msim.h"
#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

sc_msim_params sc_msim_defaults(void)
{
    sc_msim_params p = {0};
    p.c = 343; p.seconds = 30;
    /* our room is y < 0, the wall is the line y = 0, the far room y > 0 */
    p.nspk = 2;
    p.spk[0] = (sc_msim_spk){ { 0.5, -0.3 }, 1500, 30 };
    p.spk[1] = (sc_msim_spk){ { 3.5, -0.3 }, 1800, -20 };
    p.nmic = 3;
    p.mic[0] = (sc_msim_mic){ { 1.0, -0.2 }, 48000, -40, 0.0 };
    p.mic[1] = (sc_msim_mic){ { 2.0, -0.2 }, 44100, 60, 0.7 };
    p.mic[2] = (sc_msim_mic){ { 3.0, -0.2 }, 48000, 25, 1.3 };
    p.nwp = 6;
    p.wp[0] = (sc_msim_wp){ { 0.0, 1.5 }, 0 };
    p.wp[1] = (sc_msim_wp){ { 0.0, 1.5 }, 4 };
    p.wp[2] = (sc_msim_wp){ { 4.0, 1.5 }, 9 };      /* along the wall, +x at 0.8 m/s */
    p.wp[3] = (sc_msim_wp){ { 4.0, 4.0 }, 14 };     /* away from the wall, 0.5 m/s */
    p.wp[4] = (sc_msim_wp){ { 1.0, 2.0 }, 20 };     /* diagonal back */
    p.wp[5] = (sc_msim_wp){ { 1.0, 2.0 }, 30 };     /* stand still */
    p.static_amp = 0.15; p.target_dbc = -45; p.noise_dbfs = -80;
    p.clap_t[0] = 2.0; p.clap_t[1] = 28.0; p.clap_pos = (sc_pt){ 2.0, -1.0 }; p.clap_amp = 0.6;
    p.seed = 7;
    return p;
}

sc_pt sc_msim_pos(const sc_msim_params *p, double t)
{
    if (t <= p->wp[0].t) return p->wp[0].pos;
    for (int i = 1; i < p->nwp; i++)
        if (t <= p->wp[i].t) {
            double a = (t - p->wp[i - 1].t) / (p->wp[i].t - p->wp[i - 1].t);
            sc_pt q = { p->wp[i - 1].pos.x + a * (p->wp[i].pos.x - p->wp[i - 1].pos.x),
                        p->wp[i - 1].pos.y + a * (p->wp[i].pos.y - p->wp[i - 1].pos.y) };
            return q;
        }
    return p->wp[p->nwp - 1].pos;
}

sc_pt sc_msim_vel(const sc_msim_params *p, double t)
{
    sc_pt a = sc_msim_pos(p, t - 1e-3), b = sc_msim_pos(p, t + 1e-3);
    sc_pt v = { (b.x - a.x) / 2e-3, (b.y - a.y) / 2e-3 };
    return v;
}

static double dist(sc_pt a, sc_pt b) { return hypot(a.x - b.x, a.y - b.y); }
static double urand(unsigned *s) { *s = *s * 1103515245u + 12345u; return ((*s >> 8) + 0.5) / 16777216.0; }
static double gauss(unsigned *s) { double u1 = urand(s), u2 = urand(s); return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2); }

/* a clap: ~0.5 ms attack, 6 ms decay, white noise (same waveform at every phone) */
static double clap(double tau, unsigned seed)
{
    if (tau < 0 || tau > 0.04) return 0;
    unsigned s = seed + (unsigned)(tau * 96000.0) * 2654435761u;
    double env = (tau < 5e-4 ? tau / 5e-4 : 1) * exp(-tau / 0.006);
    return env * (2 * urand(&s) - 1);
}

float *sc_msim_record(const sc_msim_params *p, int m, uint32_t *n)
{
    const sc_msim_mic *mic = &p->mic[m];
    double rate = mic->fs * (1 + mic->ppm * 1e-6);              /* real samples per true second */
    double len = p->seconds - mic->start_s;
    uint32_t N = (uint32_t)(len * mic->fs);                       /* phone thinks it recorded len s */
    float *x = malloc(sizeof(float) * N);
    if (!x) return NULL;
    double a_t = p->static_amp * pow(10, p->target_dbc / 20), sig = pow(10, p->noise_dbfs / 20);
    double dclap = dist(p->clap_pos, mic->pos);
    unsigned s = p->seed * 7919u + (unsigned)m * 104729u + 1u;
    for (uint32_t i = 0; i < N; i++) {
        double t = mic->start_s + i / rate, v = 0;               /* true time of this sample */
        sc_pt q = sc_msim_pos(p, t);
        for (int k = 0; k < p->nspk; k++) {
            double f = p->spk[k].f0 * (1 + p->spk[k].ppm * 1e-6);
            double d0 = dist(p->spk[k].pos, mic->pos);
            double L = dist(p->spk[k].pos, q) + dist(q, mic->pos);
            v += p->static_amp * sin(2 * M_PI * f * (t - d0 / p->c) + 0.4 * k)
               + a_t * sin(2 * M_PI * f * (t - L / p->c) + 0.4 * k);
        }
        for (int c = 0; c < 2; c++) v += p->clap_amp * clap(t - p->clap_t[c] - dclap / p->c, p->seed + 99u * c);
        x[i] = (float)(v + sig * gauss(&s));
    }
    *n = N;
    return x;
}
