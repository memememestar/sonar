#include "sc_sar.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

sc_sar_params sc_sar_defaults(void)
{
    sc_sar_params p;
    memset(&p, 0, sizeof p);
    p.c = 343.0;
    p.x0 = -0.5; p.x1 = 1.5; p.y0 = 0.2; p.y1 = 3.0; p.res = 0.01;
    return p;
}

void sc_sar_image_free(sc_sar_image *img)
{
    free(img->re); free(img->im);
    memset(img, 0, sizeof *img);
}

double sc_sar_delay(const sc_sar_params *p, double xk, double x, double y)
{
    double sx = xk + p->spk_dx, sy = p->spk_dy, mx = xk + p->mic_dx, my = p->mic_dy;
    double rs = hypot(x - sx, y - sy), rm = hypot(x - mx, y - my), d = hypot(sx - mx, sy - my);
    return (rs + rm - d) / p->c + p->extra_delay_s;
}

int sc_sar_backproject(const sc_sar_params *p, int npos, const double *xpos,
                       const sc_profile *prof, sc_sar_image *img)
{
    memset(img, 0, sizeof *img);
    if (npos < 1 || p->res <= 0 || p->x1 <= p->x0 || p->y1 <= p->y0) return -1;
    img->nx = (int)floor((p->x1 - p->x0) / p->res) + 1;
    img->ny = (int)floor((p->y1 - p->y0) / p->res) + 1;
    img->x0 = p->x0; img->y0 = p->y0; img->res = p->res;
    size_t np = (size_t)img->nx * img->ny;
    img->re = calloc(np, sizeof(double));
    img->im = calloc(np, sizeof(double));
    if (!img->re || !img->im) { sc_sar_image_free(img); return -1; }
    for (int k = 0; k < npos; k++) {
        const sc_profile *pr = &prof[k];
        double sx = xpos[k] + p->spk_dx, mx = xpos[k] + p->mic_dx;
        double d = hypot(sx - mx, p->spk_dy - p->mic_dy);
        for (int iy = 0; iy < img->ny; iy++) {
            double y = p->y0 + iy * p->res;
            double *rr = img->re + (size_t)iy * img->nx, *ri = img->im + (size_t)iy * img->nx;
            for (int ix = 0; ix < img->nx; ix++) {
                double x = p->x0 + ix * p->res;
                double rs = hypot(x - sx, y - p->spk_dy), rm = hypot(x - mx, y - p->mic_dy);
                double t = (rs + rm - d) / p->c + p->extra_delay_s;
                double hr, hi;
                sc_profile_at(pr, t, &hr, &hi);
                if (hr == 0 && hi == 0) continue;
                /* back to passband phase: h(t) * exp(j 2 pi fc t) */
                double ph = 2 * M_PI * pr->fc * t, c = cos(ph), s = sin(ph);
                double g = p->rcomp ? rs * rm : 1.0;
                rr[ix] += g * (hr * c - hi * s);
                ri[ix] += g * (hr * s + hi * c);
            }
        }
    }
    for (size_t i = 0; i < np; i++) { img->re[i] /= npos; img->im[i] /= npos; }
    return 0;
}

double sc_sar_image_peak(const sc_sar_image *img, double *x, double *y)
{
    size_t np = (size_t)img->nx * img->ny, best = 0;
    double bv = -1;
    for (size_t i = 0; i < np; i++) {
        double m = hypot(img->re[i], img->im[i]);
        if (m > bv) { bv = m; best = i; }
    }
    if (x) *x = img->x0 + (best % img->nx) * img->res;
    if (y) *y = img->y0 + (best / img->nx) * img->res;
    return bv;
}

static void colormap(double u, unsigned char *rgb)
{
    /* piecewise-linear "inferno"-like map, u in [0,1] */
    static const double k[6][3] = { {0, 0, 4}, {40, 11, 84}, {101, 21, 110}, {188, 55, 84}, {249, 142, 9}, {252, 255, 164} };
    if (u < 0) u = 0;
    if (u > 1) u = 1;
    double s = u * 5; int i = (int)s; if (i > 4) i = 4;
    double a = s - i;
    for (int c = 0; c < 3; c++) rgb[c] = (unsigned char)lround(k[i][c] * (1 - a) + k[i + 1][c] * a);
}

static void put32(unsigned char *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int sc_write_bmp_db(const char *path, const double *mag, int nx, int ny, double range_db, int scale)
{
    if (scale < 1) scale = 1;
    int w = nx * scale, h = ny * scale, row = (w * 3 + 3) & ~3;
    double mx = 0;
    for (long i = 0; i < (long)nx * ny; i++) if (mag[i] > mx) mx = mag[i];
    if (mx <= 0) mx = 1;
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    unsigned char hd[54] = { 'B', 'M' };
    put32(hd + 2, 54 + (uint32_t)row * h); put32(hd + 10, 54); put32(hd + 14, 40);
    put32(hd + 18, w); put32(hd + 22, h); hd[26] = 1; hd[28] = 24;
    put32(hd + 34, (uint32_t)row * h); put32(hd + 38, 2835); put32(hd + 42, 2835);
    fwrite(hd, 1, 54, fp);
    unsigned char *line = calloc(row, 1);
    if (!line) { fclose(fp); return -1; }
    for (int yy = 0; yy < h; yy++) {         /* BMP rows go bottom-up, matching y up */
        int iy = yy / scale;
        for (int xx = 0; xx < w; xx++) {
            double m = mag[(long)iy * nx + xx / scale];
            double db = 20 * log10(m / mx + 1e-12);
            unsigned char rgb[3];
            colormap(1 + db / range_db, rgb);
            line[xx * 3] = rgb[2]; line[xx * 3 + 1] = rgb[1]; line[xx * 3 + 2] = rgb[0];
        }
        fwrite(line, 1, row, fp);
    }
    free(line);
    return fclose(fp) == 0 ? 0 : -1;
}
