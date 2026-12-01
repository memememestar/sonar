#include "sc_dopsim.h"
#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

sc_dopsim_params sc_dopsim_defaults(void)
{
    sc_dopsim_params p = { 48000, 1500, 343, 12, 0.3, -50, -80, 1.0, 3.0, 1 };
    return p;
}

double sc_dopsim_velocity(const sc_dopsim_params *p, double t)
{
    double q = p->seconds / 4;
    if (t < q || t >= 3 * q) return 0;
    return (t < 2 * q) ? p->speed : -p->speed;
}

static double gauss(unsigned *s)
{
    double u1, u2;
    *s = *s * 1103515245u + 12345u; u1 = ((*s >> 8) + 1.0) / 16777217.0;
    *s = *s * 1103515245u + 12345u; u2 = ((*s >> 8) + 1.0) / 16777217.0;
    return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}

float *sc_dopsim_make(const sc_dopsim_params *p, uint32_t *n)
{
    uint32_t N = (uint32_t)(p->seconds * p->fs);
    float *x = malloc(sizeof(float) * N);
    if (!x) return NULL;
    double a_t = p->static_amp * pow(10, p->target_dbc / 20);
    double sig = pow(10, p->noise_dbfs / 20);
    double k = 4 * M_PI * p->f0 / p->c;        /* round-trip phase per metre of range */
    double r = p->range0, dt = 1 / p->fs;
    unsigned s = p->seed ? p->seed : 1;
    for (uint32_t i = 0; i < N; i++) {
        double t = i * dt, w = 2 * M_PI * p->f0 * t;
        double v = p->static_amp * sin(w + 0.7)        /* wall + leakage */
                 + a_t * sin(w - k * r)                 /* person: phase follows range */
                 + sig * gauss(&s);
        x[i] = (float)v;
        r -= sc_dopsim_velocity(p, t) * dt;            /* + velocity = range shrinking */
    }
    *n = N;
    return x;
}
