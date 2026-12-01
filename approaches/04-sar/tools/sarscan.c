/* sarscan: command-line acoustic VNA + SAR test bench (approach #4).

     sarscan devices                              list audio devices
     sarscan ping     [options]                   live chirp measurement: S21 + range profile
     sarscan scan     --dir D --n N --step S      stepped SAR scan, one position at a time
     sarscan analyze  FILE.wav ...                VNA analysis of saved pings (also SoundScope's)
     sarscan image    --dir D [--bg D2|--meansub] backprojection image of a scan
     sarscan simulate --dir D [--targets ...]     write a synthetic scan (no hardware needed)

   Run without arguments for the option list. Plain C11, no Qt. */
#include "sc_audio.h"
#include "sc_dsp.h"
#include "sc_ping.h"
#include "sc_sar.h"
#include "sc_vna.h"
#include "sc_wav.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define mkdir(d, m) _mkdir(d)
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------ options */
static int g_argc;
static char **g_argv;

static const char *opt_s(const char *name, const char *def)
{
    for (int i = 2; i < g_argc - 1; i++)
        if (!strcmp(g_argv[i], name)) return g_argv[i + 1];
    return def;
}
static double opt_d(const char *name, double def)
{
    const char *s = opt_s(name, NULL);
    return s ? atof(s) : def;
}
static int opt_flag(const char *name)
{
    for (int i = 2; i < g_argc; i++)
        if (!strcmp(g_argv[i], name)) return 1;
    return 0;
}

/* Scan / measurement configuration, stored as key=value in DIR/scan.cfg */
typedef struct {
    double f0, f1, length_s, range_m, c;
    double spk_dx, spk_dy, mic_dx, mic_dy;
    double sample_rate;
    int    avg;
} cfg_t;

static cfg_t cfg_defaults(void)
{
    cfg_t c = { 2000, 8000, 0.1, 4.0, 343.0, 0, 0, 0, 0, 48000, 4 };
    return c;
}

static void cfg_from_opts(cfg_t *c)
{
    c->f0 = opt_d("--f0", c->f0); c->f1 = opt_d("--f1", c->f1);
    c->length_s = opt_d("--len", c->length_s); c->range_m = opt_d("--range", c->range_m);
    c->c = opt_d("--c", c->c);
    c->spk_dx = opt_d("--spk-dx", c->spk_dx); c->spk_dy = opt_d("--spk-dy", c->spk_dy);
    c->mic_dx = opt_d("--mic-dx", c->mic_dx); c->mic_dy = opt_d("--mic-dy", c->mic_dy);
    c->avg = (int)opt_d("--avg", c->avg);
    if (c->avg < 1) c->avg = 1;
}

static int cfg_write(const char *dir, const cfg_t *c)
{
    char p[1024]; snprintf(p, sizeof p, "%s/scan.cfg", dir);
    FILE *f = fopen(p, "w");
    if (!f) return -1;
    fprintf(f, "f0=%g\nf1=%g\nlength_s=%g\nrange_m=%g\nc=%g\nspk_dx=%g\nspk_dy=%g\nmic_dx=%g\nmic_dy=%g\nsample_rate=%g\navg=%d\n",
            c->f0, c->f1, c->length_s, c->range_m, c->c, c->spk_dx, c->spk_dy, c->mic_dx, c->mic_dy, c->sample_rate, c->avg);
    return fclose(f);
}

static int cfg_read(const char *dir, cfg_t *c)
{
    char p[1024], line[256]; snprintf(p, sizeof p, "%s/scan.cfg", dir);
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0; double v = atof(eq + 1);
        if (!strcmp(line, "f0")) c->f0 = v;
        else if (!strcmp(line, "f1")) c->f1 = v;
        else if (!strcmp(line, "length_s")) c->length_s = v;
        else if (!strcmp(line, "range_m")) c->range_m = v;
        else if (!strcmp(line, "c")) c->c = v;
        else if (!strcmp(line, "spk_dx")) c->spk_dx = v;
        else if (!strcmp(line, "spk_dy")) c->spk_dy = v;
        else if (!strcmp(line, "mic_dx")) c->mic_dx = v;
        else if (!strcmp(line, "mic_dy")) c->mic_dy = v;
        else if (!strcmp(line, "sample_rate")) c->sample_rate = v;
        else if (!strcmp(line, "avg")) c->avg = (int)v;
    }
    fclose(f);
    return 0;
}

static void ensure_dir(const char *d)
{
    if (mkdir(d, 0755) != 0 && errno != EEXIST) fprintf(stderr, "cannot create %s\n", d);
}

/* ------------------------------------------------------------------ helpers */
static int save_capture(const char *path, const float *rx, const float *ref, uint32_t n, uint32_t sr)
{
    sc_wav w;
    if (sc_wav_open(&w, path, sr, 2)) return -1;
    float buf[2048];
    for (uint32_t i = 0; i < n;) {
        uint32_t m = n - i > 1024 ? 1024 : n - i;
        for (uint32_t j = 0; j < m; j++) { buf[2 * j] = rx[i + j]; buf[2 * j + 1] = ref[i + j]; }
        sc_wav_write(&w, buf, m);
        i += m;
    }
    return sc_wav_close(&w);
}

/* Load a stereo capture (L = mic, R = reference) and turn it into an aligned S21. */
static int load_vna(const char *path, double f0, double f1, sc_vna *v)
{
    float *d; uint64_t fr; uint32_t ch, sr;
    if (sc_wav_read(path, &d, &fr, &ch, &sr)) { fprintf(stderr, "cannot read %s\n", path); return -1; }
    if (ch < 2) { fprintf(stderr, "%s: need stereo (L = mic, R = reference chirp)\n", path); free(d); return -1; }
    float *rx = malloc(sizeof(float) * fr), *ref = malloc(sizeof(float) * fr);
    int r = -1;
    if (rx && ref) {
        for (uint64_t i = 0; i < fr; i++) { rx[i] = d[i * ch]; ref[i] = d[i * ch + 1]; }
        r = sc_vna_measure(v, rx, ref, (uint32_t)fr, sr, f0, f1);
        if (!r) r = sc_vna_align(v, -10);
        if (!r && !opt_flag("--no-norm")) {
            double amp = v->direct_amp, snr = v->snr_db;
            sc_vna_normalize(v);          /* direct path = 1 at phase 0: removes gain drift */
            v->direct_amp = amp; v->snr_db = snr;
        }
    }
    free(d); free(rx); free(ref);
    return r;
}

static int write_s21_csv(const char *path, const sc_vna *v)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "freq_hz,re,im,mag_db,phase_rad\n");
    int step = v->nb > 4000 ? v->nb / 4000 : 1;     /* keep the file small */
    for (int k = 0; k < v->nb; k += step)
        fprintf(f, "%.3f,%.6e,%.6e,%.3f,%.5f\n", (v->k0 + k) * v->df, v->hr[k], v->hi[k],
                20 * log10(hypot(v->hr[k], v->hi[k]) + 1e-15), atan2(v->hi[k], v->hr[k]));
    return fclose(f);
}

static int write_profile_csv(const char *path, const sc_profile *p, double c)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "t_s,dist_m,re,im,mag_db\n");
    for (int i = 0; i < p->n; i++) {
        double t = p->t0 + i * p->dt;
        fprintf(f, "%.7f,%.4f,%.6e,%.6e,%.3f\n", t, c * t / 2, p->re[i], p->im[i],
                20 * log10(hypot(p->re[i], p->im[i]) + 1e-15));
    }
    return fclose(f);
}

/* Print echoes and an ASCII range profile. Distances are one way, beyond the direct path. */
static void report_profile(const sc_vna *v, const sc_profile *p, double c, double range_m)
{
    double *mag = malloc(sizeof(double) * p->n);
    if (!mag) return;
    int j0 = (int)lround(-p->t0 / p->dt);
    if (j0 < 0) j0 = 0;
    for (int i = 0; i < p->n; i++) mag[i] = hypot(p->re[i], p->im[i]);
    double bw = v->f1 - v->f0, res = c / (2 * bw);
    printf("direct arrival %.2f ms after send, level %.1f dB, SNR %.1f dB, range resolution %.1f cm\n",
           v->direct_s * 1000, 20 * log10(v->direct_amp + 1e-15), v->snr_db, res * 100);
    sc_echo e[8];
    double sep = 2 * res; if (sep < 0.05) sep = 0.05;
    int ne = sc_find_echoes(mag, (uint32_t)p->n, (uint32_t)j0, 1.0 / p->dt, c, 0.10, range_m, sep, -60, e, 8);
    printf("strongest echoes (one-way distance beyond the direct path):\n");
    for (int i = 0; i < ne; i++) printf("  %6.3f m  %6.1f dB\n", e[i].metres, e[i].db);
    /* ASCII plot: 60 columns of distance, 12 rows of dB */
    const int W = 60, H = 12; const double top = 0, span = 60;
    double colmax[60];
    for (int x = 0; x < W; x++) colmax[x] = -200;
    double ref = mag[j0] > 0 ? mag[j0] : 1e-15;
    for (int i = j0; i < p->n; i++) {
        double dist = c * (p->t0 + i * p->dt) / 2;
        int x = (int)(dist / range_m * W);
        if (x < 0 || x >= W) continue;
        double db = 20 * log10(mag[i] / ref + 1e-15);
        if (db > colmax[x]) colmax[x] = db;
    }
    printf("\n  dB re direct\n");
    for (int y = 0; y < H; y++) {
        double lvl = top - span * (y + 1) / H;
        printf("%5.0f |", lvl);
        for (int x = 0; x < W; x++) putchar(colmax[x] >= lvl ? '#' : ' ');
        putchar('\n');
    }
    printf("      +"); for (int x = 0; x < W; x++) putchar(x % 15 == 0 ? '+' : '-'); putchar('\n');
    printf("       0");
    for (int k = 1; k < 4; k++) printf("%15.2f", range_m * k / 4);
    printf("   m\n");
    free(mag);
}

static int find_device(int capture, const char *name)
{
    if (!name) return -1;
    char *end; long idx = strtol(name, &end, 10);
    if (*end == 0) return (int)idx;
    int n = capture ? sc_audio_capture_count() : sc_audio_playback_count();
    for (int i = 0; i < n; i++) {
        const char *d = capture ? sc_audio_capture_name(i) : sc_audio_playback_name(i);
        if (strstr(d, name)) return i;
    }
    fprintf(stderr, "no %s device matching \"%s\", using default\n", capture ? "input" : "output", name);
    return -1;
}

static void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

static int audio_open(void)
{
    if (sc_audio_init()) { fprintf(stderr, "audio init failed: %s\n", sc_audio_last_error()); return -1; }
    int cap = find_device(1, opt_s("--mic", NULL)), pb = find_device(0, opt_s("--spk", NULL));
    if (sc_audio_start(cap, pb, (uint32_t)opt_d("--rate", 0))) {
        fprintf(stderr, "audio start failed: %s\n", sc_audio_last_error()); return -1;
    }
    printf("mic: %s | speaker: %s | %u Hz\n",
           cap >= 0 ? sc_audio_capture_name(cap) : "default", pb >= 0 ? sc_audio_playback_name(pb) : "default",
           sc_audio_sample_rate());
    sleep_ms(300);    /* let the devices settle */
    return 0;
}

/* One live chirp: returns the capture (rx, ref) of length n. */
static int capture_ping(const cfg_t *c, float **rx, float **ref, uint32_t *n)
{
    sc_ping job; memset(&job, 0, sizeof job);
    sc_ping_params pp = sc_ping_defaults();
    pp.f0 = c->f0; pp.f1 = c->f1; pp.length_s = c->length_s; pp.range_m = c->range_m; pp.c = c->c;
    pp.latency_pad_s = opt_d("--latency", 0.6);
    for (int t = 0; sc_ping_begin(&job, &pp) != 0; t++) {
        if (t > 300) { fprintf(stderr, "speaker busy or audio stopped\n"); return -1; }
        sleep_ms(10);
    }
    while (!sc_ping_ready(&job)) sleep_ms(10);
    if (sc_ping_finish(&job)) { sc_ping_free(&job); return -1; }
    *n = job.n;
    *rx = malloc(sizeof(float) * job.n); *ref = malloc(sizeof(float) * job.n);
    if (!*rx || !*ref) { sc_ping_free(&job); return -1; }
    memcpy(*rx, job.rx, sizeof(float) * job.n);
    memcpy(*ref, job.ref, sizeof(float) * job.n);
    float pk = 0;
    for (uint32_t i = 0; i < job.n; i++) if (fabsf(job.rx[i]) > pk) pk = fabsf(job.rx[i]);
    if (pk > 0.98f) fprintf(stderr, "warning: mic clipped (peak %.2f), turn the volume down\n", pk);
    if (pk < 0.01f) fprintf(stderr, "warning: very quiet capture (peak %.4f), turn the volume up\n", pk);
    sc_ping_free(&job);
    sleep_ms(150);    /* let the room ring down */
    return 0;
}

/* Average `avg` live pings into one aligned S21. Saves each ping to wav_fmt (printf with %d) if given. */
static int measure_avg(const cfg_t *c, int avg, const char *wav_fmt, sc_vna *out, double *stability)
{
    sc_vna acc; memset(&acc, 0, sizeof acc);
    double amp_sum = 0;
    for (int a = 0; a < avg; a++) {
        float *rx, *ref; uint32_t n;
        if (capture_ping(c, &rx, &ref, &n)) { sc_vna_free(&acc); return -1; }
        if (wav_fmt) {
            char p[1024]; snprintf(p, sizeof p, wav_fmt, a);
            save_capture(p, rx, ref, n, sc_audio_sample_rate());
        }
        sc_vna v;
        int r = sc_vna_measure(&v, rx, ref, n, sc_audio_sample_rate(), c->f0, c->f1);
        free(rx); free(ref);
        if (r || sc_vna_align(&v, -10)) { sc_vna_free(&acc); return -1; }
        printf("    ping %d: direct %.1f ms, SNR %.1f dB\n", a + 1, v.direct_s * 1000, v.snr_db);
        amp_sum += v.direct_amp;
        if (a == 0) sc_vna_copy(&acc, &v); else sc_vna_accumulate(&acc, &v, 1.0);
        sc_vna_free(&v);
    }
    for (int k = 0; k < acc.nb; k++) { acc.hr[k] /= avg; acc.hi[k] /= avg; }
    double sum_amp = amp_sum / avg;
    sc_vna tmp; sc_vna_copy(&tmp, &acc);
    sc_vna_align(&tmp, -10);          /* amplitude of the averaged direct peak */
    if (stability) *stability = sum_amp > 0 ? tmp.direct_amp / sum_amp : 0;
    acc.direct_amp = tmp.direct_amp; acc.snr_db = tmp.snr_db;
    sc_vna_free(&tmp);
    *out = acc;
    return 0;
}

/* ------------------------------------------------------------------ commands */
static int cmd_devices(void)
{
    if (sc_audio_init()) { fprintf(stderr, "audio init failed\n"); return 1; }
    printf("Inputs (--mic NUMBER or part of the name):\n");
    for (int i = 0; i < sc_audio_capture_count(); i++)
        printf("  %d  %s%s\n", i, sc_audio_capture_name(i), sc_audio_capture_is_default(i) ? "  (default)" : "");
    printf("Outputs (--spk NUMBER or part of the name):\n");
    for (int i = 0; i < sc_audio_playback_count(); i++)
        printf("  %d  %s%s\n", i, sc_audio_playback_name(i), sc_audio_playback_is_default(i) ? "  (default)" : "");
    sc_audio_shutdown();
    return 0;
}

static void analyse_and_report(const sc_vna *v, const cfg_t *c, const char *outdir, const char *tag)
{
    sc_profile p;
    double tmax = 2 * c->range_m / c->c;
    if (sc_vna_profile(v, -0.002, tmax, 4, 1, &p)) return;
    report_profile(v, &p, c->c, c->range_m);
    if (outdir) {
        char a[1024], b[1024];
        snprintf(a, sizeof a, "%s/%s_s21.csv", outdir, tag);
        snprintf(b, sizeof b, "%s/%s_profile.csv", outdir, tag);
        write_s21_csv(a, v); write_profile_csv(b, &p, c->c);
        printf("wrote %s and %s\n", a, b);
    }
    sc_profile_free(&p);
}

static int cmd_ping(void)
{
    cfg_t c = cfg_defaults(); c.avg = 1; cfg_from_opts(&c);
    const char *out = opt_s("--out", NULL);
    if (out) ensure_dir(out);
    if (audio_open()) return 1;
    int repeat = (int)opt_d("--repeat", 1);
    for (int r = 0; r < repeat; r++) {
        char fmt[1024], tag[64];
        snprintf(tag, sizeof tag, "ping%03d", r);
        if (out) snprintf(fmt, sizeof fmt, "%s/%s_%%d.wav", out, tag);
        sc_vna v; double stab;
        printf("\n== ping %d/%d (%g-%g Hz, %g ms, average of %d) ==\n", r + 1, repeat, c.f0, c.f1, c.length_s * 1000, c.avg);
        if (measure_avg(&c, c.avg, out ? fmt : NULL, &v, &stab)) { sc_audio_shutdown(); return 1; }
        if (c.avg > 1) printf("    coherence of the averaged direct path: %.2f (1.00 = perfectly stable)\n", stab);
        analyse_and_report(&v, &c, out, tag);
        sc_vna_free(&v);
    }
    sc_audio_shutdown();
    return 0;
}

static int cmd_analyze(void)
{
    cfg_t c = cfg_defaults(); c.f1 = 20000; cfg_from_opts(&c);
    const char *out = opt_s("--out", NULL);
    if (out) ensure_dir(out);
    int count = 0;
    for (int i = 2; i < g_argc; i++) {
        if (g_argv[i][0] == '-' && g_argv[i][1] == '-') { i++; continue; }
        sc_vna v;
        printf("\n== %s (%g-%g Hz) ==\n", g_argv[i], c.f0, c.f1);
        if (load_vna(g_argv[i], c.f0, c.f1, &v)) continue;
        char tag[64]; snprintf(tag, sizeof tag, "file%02d", count++);
        analyse_and_report(&v, &c, out, tag);
        sc_vna_free(&v);
    }
    if (!count) fprintf(stderr, "give one or more stereo ping WAV files\n");
    return count ? 0 : 1;
}

static int cmd_scan(void)
{
    const char *dir = opt_s("--dir", NULL);
    if (!dir) { fprintf(stderr, "scan needs --dir\n"); return 1; }
    cfg_t c = cfg_defaults(); cfg_from_opts(&c);
    int npos = (int)opt_d("--n", 21);
    double step = opt_d("--step", 0.02), x0 = opt_d("--x0", 0);
    ensure_dir(dir);
    double lam = c.c / c.f1;
    printf("Scan: %d positions, step %.1f cm, aperture %.2f m, %g-%g Hz, %d pings per position\n",
           npos, step * 100, step * (npos - 1), c.f0, c.f1, c.avg);
    printf("Spatial sampling: step/wavelength at f1 = %.2f. For ghost-free images keep it below\n"
           "about 0.25 for targets up to +-90 deg, 0.5 for +-30 deg (wavelength at f1 = %.1f cm).\n",
           step / lam, lam * 100);
    if (audio_open()) return 1;
    c.sample_rate = sc_audio_sample_rate();
    cfg_write(dir, &c);
    char pp[1024]; snprintf(pp, sizeof pp, "%s/positions.csv", dir);
    FILE *pos = fopen(pp, "w");
    if (!pos) { fprintf(stderr, "cannot write %s\n", pp); return 1; }
    fprintf(pos, "index,x_m,ping,file\n");
    char line[64];
    for (int k = 0; k < npos;) {
        double x = x0 + k * step;
        printf("\n[%d/%d] Move the sensor to x = %.3f m, keep still, press Enter (s = skip, q = quit): ",
               k + 1, npos, x);
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin) || line[0] == 'q') break;
        if (line[0] == 's') { k++; continue; }
        char fmt[1024]; snprintf(fmt, sizeof fmt, "%s/p%03d_%%d.wav", dir, k);
        sc_vna v; double stab;
        if (measure_avg(&c, c.avg, fmt, &v, &stab)) { fprintf(stderr, "measurement failed, try again\n"); continue; }
        printf("    direct SNR %.1f dB, ping-to-ping coherence %.2f%s\n", v.snr_db, stab,
               stab < 0.8 ? "  <- unstable, consider redoing (press r next)" : "");
        sc_vna_free(&v);
        printf("    Enter = next position, r = redo this one: ");
        fflush(stdout);
        if (fgets(line, sizeof line, stdin) && line[0] == 'r') continue;
        for (int a = 0; a < c.avg; a++) fprintf(pos, "%d,%.4f,%d,p%03d_%d.wav\n", k, x, a, k, a);
        fflush(pos);
        k++;
    }
    fclose(pos);
    sc_audio_shutdown();
    printf("\nDone. Make the image with:  sarscan image --dir %s --meansub\n", dir);
    return 0;
}

/* ---- loading a scan ---- */
typedef struct { int n; int *index; double *x; sc_vna *v; } scan_t;

static void scan_free(scan_t *s)
{
    for (int i = 0; i < s->n; i++) sc_vna_free(&s->v[i]);
    free(s->index); free(s->x); free(s->v);
    memset(s, 0, sizeof *s);
}

static int scan_load(const char *dir, const cfg_t *c, scan_t *s)
{
    memset(s, 0, sizeof *s);
    char pp[1024], line[512]; snprintf(pp, sizeof pp, "%s/positions.csv", dir);
    FILE *f = fopen(pp, "r");
    if (!f) { fprintf(stderr, "cannot read %s\n", pp); return -1; }
    int cap = 0, *cnt = NULL;
    if (!fgets(line, sizeof line, f)) { fclose(f); return -1; }
    while (fgets(line, sizeof line, f)) {
        int idx, ping; double x; char file[256];
        if (sscanf(line, "%d,%lf,%d,%255[^,\r\n]", &idx, &x, &ping, file) != 4) continue;
        char wp[1024]; snprintf(wp, sizeof wp, "%s/%s", dir, file);
        sc_vna v;
        if (load_vna(wp, c->f0, c->f1, &v)) continue;
        int j = 0;
        while (j < s->n && s->index[j] != idx) j++;
        if (j == s->n) {
            if (s->n == cap) {
                cap = cap ? 2 * cap : 64;
                s->index = realloc(s->index, sizeof(int) * cap); s->x = realloc(s->x, sizeof(double) * cap);
                s->v = realloc(s->v, sizeof(sc_vna) * cap); cnt = realloc(cnt, sizeof(int) * cap);
            }
            s->index[j] = idx; s->x[j] = x; s->v[j] = v; cnt[j] = 1; s->n++;
        } else {
            sc_vna_accumulate(&s->v[j], &v, 1.0); cnt[j]++;
            sc_vna_free(&v);
        }
    }
    fclose(f);
    for (int j = 0; j < s->n; j++)
        for (int k = 0; k < s->v[j].nb; k++) { s->v[j].hr[k] /= cnt[j]; s->v[j].hi[k] /= cnt[j]; }
    free(cnt);
    return s->n > 0 ? 0 : -1;
}

static int write_matrix_csv(const char *path, const double *m, int nx, int ny, double x0, double y0, double dx, double dy)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "# rows: y from %g step %g; columns: x from %g step %g; values: magnitude\n", y0, dy, x0, dx);
    for (int iy = 0; iy < ny; iy++) {
        for (int ix = 0; ix < nx; ix++) fprintf(f, ix ? ",%.5e" : "%.5e", m[(long)iy * nx + ix]);
        fputc('\n', f);
    }
    return fclose(f);
}

static int cmd_image(void)
{
    const char *dir = opt_s("--dir", NULL);
    if (!dir) { fprintf(stderr, "image needs --dir\n"); return 1; }
    cfg_t c = cfg_defaults();
    if (cfg_read(dir, &c)) fprintf(stderr, "no %s/scan.cfg, using defaults/options\n", dir);
    cfg_from_opts(&c);
    scan_t s;
    printf("loading %s ...\n", dir);
    if (scan_load(dir, &c, &s)) { fprintf(stderr, "no usable captures in %s\n", dir); return 1; }
    printf("%d positions, x from %.3f to %.3f m\n", s.n, s.x[0], s.x[s.n - 1]);

    const char *bgdir = opt_s("--bg", NULL);
    if (bgdir) {
        scan_t b;
        cfg_t cb = c;
        if (scan_load(bgdir, &cb, &b)) { fprintf(stderr, "cannot load background %s\n", bgdir); return 1; }
        int used = 0;
        for (int j = 0; j < s.n; j++)
            for (int i = 0; i < b.n; i++)
                if (b.index[i] == s.index[j]) { sc_vna_accumulate(&s.v[j], &b.v[i], -1.0); used++; break; }
        printf("subtracted background scan %s (%d of %d positions matched)\n", bgdir, used, s.n);
        scan_free(&b);
    }
    if (opt_flag("--meansub")) {
        /* The direct path and reflections from surfaces parallel to the scan line (the wall!)
           look the same at every position, so subtracting the mean over positions removes them. */
        int nb = s.v[0].nb;
        for (int k = 0; k < nb; k++) {
            double mr = 0, mi = 0;
            for (int j = 0; j < s.n; j++) { mr += s.v[j].hr[k]; mi += s.v[j].hi[k]; }
            mr /= s.n; mi /= s.n;
            for (int j = 0; j < s.n; j++) { s.v[j].hr[k] -= mr; s.v[j].hi[k] -= mi; }
        }
        printf("subtracted the mean over positions (removes direct path and the flat wall echo)\n");
    }

    sc_sar_params p = sc_sar_defaults();
    p.c = c.c; p.spk_dx = c.spk_dx; p.spk_dy = c.spk_dy; p.mic_dx = c.mic_dx; p.mic_dy = c.mic_dy;
    double xmid = 0.5 * (s.x[0] + s.x[s.n - 1]), half = 0.5 * fabs(s.x[s.n - 1] - s.x[0]) + 0.5;
    p.x0 = opt_d("--xmin", xmid - half); p.x1 = opt_d("--xmax", xmid + half);
    p.y0 = opt_d("--ymin", 0.2); p.y1 = opt_d("--ymax", c.range_m);
    p.res = opt_d("--res", 0.01);
    p.extra_delay_s = opt_d("--wall-delay-us", 0) * 1e-6;
    p.rcomp = opt_flag("--rcomp");
    double range_db = opt_d("--db", 25);
    const char *out = opt_s("--out", dir);
    ensure_dir(out);

    sc_profile *prof = calloc(s.n, sizeof(sc_profile));
    double tmax = 2.0 * hypot(p.x1 - p.x0 + 1, p.y1 + 1) / p.c;
    int window = opt_flag("--rect") ? 0 : 1;
    for (int j = 0; j < s.n; j++) sc_vna_profile(&s.v[j], -0.002, tmax, 4, window, &prof[j]);

    /* B-scan: |profile| vs position and one-way distance */
    int nr = (int)(c.range_m / 0.01) + 1;
    double *bs = malloc(sizeof(double) * nr * s.n);
    for (int ir = 0; ir < nr; ir++)
        for (int j = 0; j < s.n; j++) {
            double re, im; sc_profile_at(&prof[j], 2 * ir * 0.01 / c.c, &re, &im);
            bs[(long)ir * s.n + j] = hypot(re, im);
        }
    char a[1024];
    snprintf(a, sizeof a, "%s/bscan.bmp", out); sc_write_bmp_db(a, bs, s.n, nr, range_db, 4);
    snprintf(a, sizeof a, "%s/bscan.csv", out); write_matrix_csv(a, bs, s.n, nr, s.x[0], 0, s.n > 1 ? (s.x[s.n - 1] - s.x[0]) / (s.n - 1) : 0, 0.01);
    free(bs);

    sc_sar_image img;
    clock_t t0 = clock();
    if (sc_sar_backproject(&p, s.n, s.x, prof, &img)) { fprintf(stderr, "backprojection failed\n"); return 1; }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    long np = (long)img.nx * img.ny;
    double *mag = malloc(sizeof(double) * np);
    for (long i = 0; i < np; i++) mag[i] = hypot(img.re[i], img.im[i]);
    double px, py, pv = sc_sar_image_peak(&img, &px, &py);
    printf("image %dx%d px (%.1f cm), x %.2f..%.2f m, y %.2f..%.2f m, %.2f s\n", img.nx, img.ny, p.res * 100,
           p.x0, p.x1, p.y0, p.y1, secs);
    printf("brightest point: x = %.3f m, y = %.3f m (level %.2e)\n", px, py, pv);
    snprintf(a, sizeof a, "%s/image.bmp", out); sc_write_bmp_db(a, mag, img.nx, img.ny, range_db, 2);
    printf("wrote %s (y up, x right, %g dB range)\n", a, range_db);
    snprintf(a, sizeof a, "%s/image.csv", out); write_matrix_csv(a, mag, img.nx, img.ny, p.x0, p.y0, p.res, p.res);
    printf("wrote %s/bscan.bmp and the CSV files; plot with python/plot_sar.py %s\n", out, out);
    free(mag); sc_sar_image_free(&img);
    for (int j = 0; j < s.n; j++) sc_profile_free(&prof[j]);
    free(prof); scan_free(&s);
    return 0;
}

/* ---- simulation ---- */
static double gauss(unsigned *s)
{
    double u1, u2;
    do { *s = *s * 1664525u + 1013904223u; u1 = (*s >> 8) / 16777216.0; } while (u1 <= 0);
    *s = *s * 1664525u + 1013904223u; u2 = (*s >> 8) / 16777216.0;
    return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}
static double urand(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (*s >> 8) / 16777216.0; }

static int cmd_simulate(void)
{
    const char *dir = opt_s("--dir", NULL);
    if (!dir) { fprintf(stderr, "simulate needs --dir\n"); return 1; }
    cfg_t c = cfg_defaults();
    c.mic_dx = 0.10; c.avg = 1;                  /* default: mic 10 cm from the speaker */
    cfg_from_opts(&c);
    int npos = (int)opt_d("--n", 51);
    double step = opt_d("--step", 0.02), x0 = opt_d("--x0", 0);
    double wall = opt_d("--wall", 0.6);          /* wall face at y = wall (0 = no wall) */
    double tw = opt_d("--wall-t", 0.3);          /* one-way amplitude transmission at 2 kHz */
    double noise = opt_d("--noise", 1e-3), poserr = opt_d("--pos-err", 0);
    int empty = opt_flag("--empty");
    unsigned seed = (unsigned)opt_d("--seed", empty ? 7 : 1);
    const double sr = 48000;
    c.sample_rate = sr;
    double tx[16], ty[16], ta[16]; int nt = 0;
    const char *ts = opt_s("--targets", "0.25,1.4;0.75,2.0");
    while (!empty && ts && *ts && nt < 16) {
        double a = 1;
        int got = sscanf(ts, "%lf,%lf,%lf", &tx[nt], &ty[nt], &a);
        if (got < 2) break;
        ta[nt++] = a;
        ts = strchr(ts, ';'); if (ts) ts++;
    }
    ensure_dir(dir);
    cfg_write(dir, &c);
    char pp[1024]; snprintf(pp, sizeof pp, "%s/positions.csv", dir);
    FILE *pos = fopen(pp, "w");
    if (!pos) return 1;
    fprintf(pos, "index,x_m,ping,file\n");

    uint32_t nc; float *chirp = sc_chirp(sr, c.f0, c.f1, c.length_s, 0.9, &nc);
    uint32_t pre = (uint32_t)(0.05 * sr);
    uint32_t n = pre + nc + (uint32_t)((2 * c.range_m / c.c + 0.3 + 0.2) * sr);
    int N = 1; while ((uint32_t)N < n) N <<= 1;
    sc_fft *f = sc_fft_create(N);
    double *Rr = calloc(N, sizeof(double)), *Ri = calloc(N, sizeof(double));
    double *Xr = malloc(sizeof(double) * N), *Xi = malloc(sizeof(double) * N);
    float *ref = calloc(n, sizeof(float)), *rx = malloc(sizeof(float) * n);
    for (uint32_t i = 0; i < nc; i++) { ref[pre + i] = chirp[i]; Rr[pre + i] = chirp[i]; }
    sc_fft_run(f, Rr, Ri, 0);

    printf("simulating %d positions (step %.1f cm), %s, wall at y = %.2f m, %d targets\n",
           npos, step * 100, empty ? "EMPTY (background)" : "with targets", wall, nt);
    for (int k = 0; k < npos; k++) {
        for (int a = 0; a < c.avg; a++) {
            double xk = x0 + k * step + poserr * gauss(&seed);     /* true position (with error) */
            double latency = 0.05 + 0.15 * urand(&seed);           /* like a Continuity mic */
            double sx = xk + c.spk_dx, sy = c.spk_dy, mx = xk + c.mic_dx, my = c.mic_dy;
            double d = hypot(sx - mx, sy - my);
            /* paths: direct, wall (image source), targets (through the wall twice) */
            double pt[20], pa[20]; int pth[20]; int np = 0;
            pt[np] = d / c.c; pa[np] = 0.1 / fmax(d, 0.05); pth[np++] = 0;
            if (wall > 0) {
                double L = hypot(sx - mx, 2 * wall - sy - my);
                pt[np] = L / c.c; pa[np] = 0.8 * 0.1 / L; pth[np++] = 0;
            }
            for (int t = 0; t < nt; t++) {
                double rs = hypot(tx[t] - sx, ty[t] - sy), rm = hypot(tx[t] - mx, ty[t] - my);
                pt[np] = (rs + rm) / c.c; pa[np] = ta[t] * 0.01 / (rs * rm);
                pth[np++] = (wall > 0 && ty[t] > wall) ? 1 : 0;
            }
            for (int b = 0; b <= N / 2; b++) {
                double fr = b * sr / N, gr = 0, gi = 0;
                double T = fr > 0 ? fmin(1.0, tw * 2000.0 / fr) : 1.0;   /* mass law: falls as 1/f */
                for (int q = 0; q < np; q++) {
                    double amp = pa[q] * (pth[q] ? T * T : 1.0);
                    double ph = -2 * M_PI * fr * (pt[q] + latency);
                    gr += amp * cos(ph); gi += amp * sin(ph);
                }
                Xr[b] = Rr[b] * gr - Ri[b] * gi; Xi[b] = Rr[b] * gi + Ri[b] * gr;
                if (b > 0 && b < N / 2) { Xr[N - b] = Xr[b]; Xi[N - b] = -Xi[b]; }
            }
            sc_fft_run(f, Xr, Xi, 1);
            for (uint32_t i = 0; i < n; i++) rx[i] = (float)(Xr[i] + noise * gauss(&seed));
            char wp[1024]; snprintf(wp, sizeof wp, "%s/p%03d_%d.wav", dir, k, a);
            save_capture(wp, rx, ref, n, (uint32_t)sr);
            fprintf(pos, "%d,%.4f,%d,p%03d_%d.wav\n", k, x0 + k * step, a, k, a);
        }
    }
    fclose(pos);
    sc_fft_destroy(f); free(Rr); free(Ri); free(Xr); free(Xi); free(ref); free(rx); free(chirp);
    for (int t = 0; t < nt; t++) printf("  target %d at x = %.2f m, y = %.2f m\n", t + 1, tx[t], ty[t]);
    printf("wrote %s\n", dir);
    return 0;
}

static void usage(void)
{
    printf(
"sarscan - acoustic VNA + SAR test bench\n\n"
"  sarscan devices\n"
"  sarscan ping     [--mic M] [--spk S] [--avg N] [--repeat N] [--out DIR]\n"
"  sarscan scan     --dir DIR --n 41 --step 0.02 [--x0 0] [--avg 4] [--mic M] [--spk S]\n"
"  sarscan analyze  ping.wav ... [--out DIR]          (default band 2-20 kHz, as SoundScope)\n"
"  sarscan image    --dir DIR [--meansub] [--bg EMPTYDIR] [--xmin --xmax --ymin --ymax --res]\n"
"  sarscan simulate --dir DIR [--targets \"x,y[,amp];x,y\"] [--wall 0.6] [--empty] [--pos-err 0.003]\n\n"
"Chirp / geometry options (all commands; scan and simulate store them in DIR/scan.cfg):\n"
"  --f0 2000 --f1 8000     sweep band, Hz        --len 0.1     chirp length, s\n"
"  --range 4               max distance, m       --c 343       speed of sound, m/s\n"
"  --spk-dx/--spk-dy, --mic-dx/--mic-dy   speaker and mic offsets from the scan position, m\n"
"  --latency 0.6           extra capture time for device latency (Continuity mic), s\n"
"Image options: --db 25 (dynamic range), --rcomp (spreading-loss compensation), --rect (no window),\n"
"  --wall-delay-us 0 (extra delay to remove), --out DIR (default: the scan directory),\n"
"  --no-norm (keep each capture's own gain instead of scaling the direct path to 1)\n"
"Devices: --mic / --spk take a number from `sarscan devices` or part of the name (e.g. iPhone).\n");
}

int main(int argc, char **argv)
{
    g_argc = argc; g_argv = argv;
    if (argc < 2) { usage(); return 1; }
    const char *cmd = argv[1];
    if (!strcmp(cmd, "devices")) return cmd_devices();
    if (!strcmp(cmd, "ping")) return cmd_ping();
    if (!strcmp(cmd, "scan")) return cmd_scan();
    if (!strcmp(cmd, "analyze")) return cmd_analyze();
    if (!strcmp(cmd, "image")) return cmd_image();
    if (!strcmp(cmd, "simulate")) return cmd_simulate();
    usage();
    return 1;
}
