/* vitals: command-line front end for approach #3 (breathing detection by echo phase tracking).

   vitals --list                                  list audio devices
   vitals [options]                               live: play tones, listen, print breathing rate
   vitals --file rec.wav [options]                offline: analyse a recording (stereo: L mic, R tones)
   vitals --demo out.wav [scene options]          write a synthetic recording to test the pipeline

   Options:  --mic N --spk N   device numbers from --list (default: system default)
             --tones 1500,1700 tone frequencies in Hz (1-4 tones; default 1500,1700)
             --amp 0.3         total speaker amplitude 0..1
             --window 30       analysis window in seconds
             --seconds S       stop after S seconds (live) / demo length
             --record f.wav    live: save stereo WAV (L = mic, R = tones played) for later --file
             --csv f.csv       write one line per estimate (time, rate, SNR, ...)
             --trace f.csv     write the final analysis window (t, raw, breathing, heart)
   Demo scene: --chest-db -40 (echo level re static) --rate 15 (breaths/min) --depth 5 (mm, peak)
               --drift 0 (ppm) --noise 0.002 --heart 72 --empty (nobody there) */
#include "sc_dsp.h"
#include "sc_vitals.h"
#include "sc_wav.h"
#include "vt_audio.h"
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

static volatile sig_atomic_t g_stop;
static void on_sigint(int s) { (void)s; g_stop = 1; }

static void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
#endif
}

static int parse_tones(const char *s, sc_vitals_params *p)
{
    p->ntones = 0;
    while (*s && p->ntones < SC_VT_MAX_TONES) {
        char *e; double f = strtod(s, &e);
        if (e == s || f <= 0) return -1;
        p->tones_hz[p->ntones++] = f;
        s = *e == ',' ? e + 1 : e;
        if (*e != ',') break;
    }
    return p->ntones ? 0 : -1;
}

/* last `w` points of the breathing trace as a sparkline */
static void sparkline(const sc_vitals_result *r, int w, char *out)
{
    static const char *bars[] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
    out[0] = 0;
    if (!r->ntrace) return;
    int span = (int)(20 * SC_VT_AN_RATE);     /* last 20 s */
    if (span > r->ntrace) span = r->ntrace;
    double mx = 1e-9;
    for (int i = r->ntrace - span; i < r->ntrace; i++) if (fabs(r->breath[i]) > mx) mx = fabs(r->breath[i]);
    for (int c = 0; c < w; c++) {
        int i = r->ntrace - span + (int)((double)c * span / w);
        int b = (int)((r->breath[i] / mx + 1) / 2 * 7.999);
        strcat(out, bars[b < 0 ? 0 : b > 7 ? 7 : b]);
    }
}

static void print_status(double t, const sc_vitals_params *p, const sc_vitals_result *r)
{
    if (!r->valid) { printf("t=%5.1fs  collecting data (needs 8 s)...\n", t); return; }
    char sp[256];
    sparkline(r, 40, sp);
    int k = r->best;
    printf("t=%5.1fs  %s %5.1f/min  SNR %5.1f dB  %s  heart %s%5.1f/min (%4.1f dB)  | %.0f Hz %5.1f dBFS mod %6.1f dB drift %5.1f ppm%s%s\n",
           t, r->breathing ? "BREATHING" : "no breath", r->breath_bpm, r->breath_snr_db, sp,
           r->heart_found ? "" : "?", r->heart_bpm, r->heart_snr_db,
           p->tones_hz[k], r->level_db[k], r->mod_db[k], r->drift_ppm[k],
           r->method[k] ? "  phase-wrap mode" : "", r->motion > 1 ? "  MOTION" : "");
    if (r->method[k]) printf("          chest motion %.1f mm peak-to-peak\n", r->depth_mm[k]);
    fflush(stdout);
}

static void csv_row(FILE *f, double t, const sc_vitals_result *r)
{
    if (!f || !r->valid) return;
    int k = r->best;
    fprintf(f, "%.2f,%d,%.2f,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%.2f,%.2f\n", t, r->breathing, r->breath_bpm, r->breath_snr_db,
            r->heart_bpm, r->heart_snr_db, k, r->level_db[k], r->mod_db[k], r->drift_ppm[k], r->motion);
    fflush(f);
}
static FILE *csv_open(const char *path)
{
    if (!path) return NULL;
    FILE *f = fopen(path, "w");
    if (f) fprintf(f, "t_s,breathing,breath_per_min,breath_snr_db,heart_per_min,heart_snr_db,tone,level_dbfs,mod_db,drift_ppm,motion\n");
    else fprintf(stderr, "cannot write %s\n", path);
    return f;
}
static void write_trace(const char *path, const sc_vitals_result *r)
{
    if (!path || !r->valid) return;
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fprintf(f, "t_s,raw,breathing,heart_x4\n");
    for (int i = 0; i < r->ntrace; i++)
        fprintf(f, "%.2f,%.5f,%.5f,%.5f\n", (i - r->ntrace) / SC_VT_AN_RATE, r->raw[i], r->breath[i], r->heart[i]);
    fclose(f);
    printf("trace written to %s\n", path);
}

/* find up to 4 tones in the reference channel */
static int detect_tones(const float *ref, uint64_t n, double fs, sc_vitals_params *p)
{
    const int N = 32768;
    if (n < (uint64_t)N) return -1;
    sc_fft *f = sc_fft_create(N);
    double *re = calloc(N, sizeof(double)), *im = calloc(N, sizeof(double)), *pw = calloc(N / 2, sizeof(double));
    for (int i = 0; i < N; i++) re[i] = ref[i] * (0.5 - 0.5 * cos(2 * M_PI * i / N));
    sc_fft_run(f, re, im, 0);
    double mx = 0;
    for (int i = 0; i < N / 2; i++) { pw[i] = re[i] * re[i] + im[i] * im[i]; if (pw[i] > mx) mx = pw[i]; }
    p->ntones = 0;
    for (int it = 0; it < SC_VT_MAX_TONES; it++) {
        int b = 1;
        for (int i = 2; i < N / 2 - 1; i++) if (pw[i] > pw[b]) b = i;
        if (pw[b] < mx * 0.01) break;                       /* -20 dB re strongest */
        double a = log(pw[b - 1] + 1e-30), c = log(pw[b] + 1e-30), d = log(pw[b + 1] + 1e-30);
        double o = (a - 2 * c + d) != 0 ? 0.5 * (a - d) / (a - 2 * c + d) : 0;
        double fhz = (b + o) * fs / N;
        if (fabs(fhz - round(fhz)) < 0.4) fhz = round(fhz);   /* tones are normally whole Hz */
        p->tones_hz[p->ntones++] = fhz;
        int w = (int)(30.0 * N / fs);                       /* clear +-30 Hz */
        for (int i = b - w; i <= b + w; i++) if (i >= 0 && i < N / 2) pw[i] = 0;
    }
    sc_fft_destroy(f); free(re); free(im); free(pw);
    return p->ntones ? 0 : -1;
}

static int run_file(const char *path, sc_vitals_params p, int tones_given, const char *csv, const char *trace)
{
    float *data; uint64_t frames; uint32_t ch, sr;
    if (sc_wav_read(path, &data, &frames, &ch, &sr) != 0) { fprintf(stderr, "cannot read %s\n", path); return 1; }
    float *mic = malloc(frames * sizeof(float)), *ref = ch > 1 ? malloc(frames * sizeof(float)) : NULL;
    for (uint64_t i = 0; i < frames; i++) { mic[i] = data[i * ch]; if (ref) ref[i] = data[i * ch + 1]; }
    free(data);
    if (!tones_given && ref) {
        if (detect_tones(ref, frames, sr, &p) != 0) { fprintf(stderr, "no tones found in channel 2; use --tones\n"); return 1; }
    }
    printf("%s: %.1f s at %u Hz, %u channel(s); tones:", path, (double)frames / sr, sr, ch);
    for (int k = 0; k < p.ntones; k++) printf(" %.1f", p.tones_hz[k]);
    printf(" Hz\n");
    sc_vitals *v = sc_vitals_create(sr, &p);
    FILE *cf = csv_open(csv);
    sc_vitals_result r;
    memset(&r, 0, sizeof r);
    uint32_t step = sr * 5;                                 /* report every 5 s of recording */
    for (uint64_t i = 0; i < frames; i += step) {
        uint32_t n = (uint32_t)(frames - i < step ? frames - i : step);
        sc_vitals_push(v, mic + i, n);
        sc_vitals_analyze(v, &r);
        print_status((double)(i + n) / sr, &p, &r);
        csv_row(cf, (double)(i + n) / sr, &r);
    }
    write_trace(trace, &r);
    if (cf) fclose(cf);
    sc_vitals_destroy(v); free(mic); free(ref);
    return 0;
}

static int run_demo(const char *path, sc_vitals_params p, double secs, double amp, sc_vitals_sim sim)
{
    const double fs = sim.sample_rate;
    sc_wav w;
    if (sc_wav_open(&w, path, (uint32_t)fs, 2) != 0) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    float mic[4800], ref[4800], st[9600];
    double ph[SC_VT_MAX_TONES] = { 0 };
    for (int b = 0; b < (int)(secs * 10); b++) {
        sc_vitals_sim_run(&sim, &p, amp, mic, 4800);
        sc_vitals_gen_tones(&p, fs, amp, ph, ref, 4800);
        for (int i = 0; i < 4800; i++) { st[2 * i] = mic[i]; st[2 * i + 1] = ref[i]; }
        sc_wav_write(&w, st, 4800);
    }
    sc_wav_close(&w);
    printf("wrote %s: %.0f s synthetic scene (chest echo %.1f dB re static, %.1f breaths/min, %.1f mm, drift %.0f ppm)\n",
           path, secs, sim.chest_amp > 0 ? 20 * log10(sim.chest_amp / sim.direct_amp) : -INFINITY,
           sim.breath_hz * 60, sim.breath_mm, sim.drift_ppm);
    printf("analyse it with: vitals --file %s\n", path);
    return 0;
}

static int run_live(int mic, int spk, sc_vitals_params p, double amp, double secs, const char *rec, const char *csv, const char *trace)
{
    if (vt_audio_init() != 0) { fprintf(stderr, "%s\n", vt_audio_last_error()); return 1; }
    if (vt_audio_start(mic, spk, 0, &p, amp) != 0) { fprintf(stderr, "%s\n", vt_audio_last_error()); return 1; }
    const uint32_t sr = vt_audio_sample_rate();
    printf("mic: %s\nspeaker: %s\nsample rate %u Hz, tones:", mic >= 0 ? vt_audio_capture_name(mic) : "(default)",
           spk >= 0 ? vt_audio_playback_name(spk) : "(default)", sr);
    for (int k = 0; k < p.ntones; k++) printf(" %.0f", p.tones_hz[k]);
    printf(" Hz, amp %.2f. Ctrl-C to stop.\n", amp);
    sc_vitals *v = sc_vitals_create(sr, &p);
    sc_wav w = { 0 };
    if (rec && sc_wav_open(&w, rec, sr, 2) != 0) { fprintf(stderr, "cannot write %s\n", rec); rec = NULL; }
    FILE *cf = csv_open(csv);
    signal(SIGINT, on_sigint);
    static float buf[65536], st[131072];
    double ph[SC_VT_MAX_TONES] = { 0 }, t = 0, next = 1;
    sc_vitals_result r;
    memset(&r, 0, sizeof r);
    while (!g_stop && (secs <= 0 || t < secs)) {
        sleep_ms(50);
        uint32_t n;
        while ((n = vt_audio_read(buf, 65536)) > 0) {
            sc_vitals_push(v, buf, n);
            if (rec) {
                static float ref[65536];
                sc_vitals_gen_tones(&p, sr, amp, ph, ref, n);
                for (uint32_t i = 0; i < n; i++) { st[2 * i] = buf[i]; st[2 * i + 1] = ref[i]; }
                sc_wav_write(&w, st, n);
            }
            t += (double)n / sr;
        }
        if (t >= next) {
            next = t + 1;
            sc_vitals_analyze(v, &r);
            print_status(t, &p, &r);
            csv_row(cf, t, &r);
        }
    }
    vt_audio_set_amp(0);
    sleep_ms(250);
    vt_audio_stop();
    if (rec) { sc_wav_close(&w); printf("recording saved to %s\n", rec); }
    if (vt_audio_dropped()) printf("warning: %llu samples dropped\n", (unsigned long long)vt_audio_dropped());
    write_trace(trace, &r);
    if (cf) fclose(cf);
    sc_vitals_destroy(v);
    vt_audio_shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    sc_vitals_params p = sc_vitals_defaults();
    sc_vitals_sim sim = sc_vitals_sim_defaults(48000);
    int mic = -1, spk = -1, list = 0, tones_given = 0;
    double amp = 0.3, secs = 0;
    const char *file = NULL, *demo = NULL, *rec = NULL, *csv = NULL, *trace = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *nx = i + 1 < argc ? argv[i + 1] : NULL;
#define ARG(name) (!strcmp(a, name) && nx && (i++, 1))
        if (!strcmp(a, "--list")) list = 1;
        else if (!strcmp(a, "--empty")) sim.chest_amp = 0;
        else if (ARG("--mic")) mic = atoi(nx);
        else if (ARG("--spk")) spk = atoi(nx);
        else if (ARG("--tones")) { if (parse_tones(nx, &p)) { fprintf(stderr, "bad --tones\n"); return 2; } tones_given = 1; }
        else if (ARG("--amp")) amp = atof(nx);
        else if (ARG("--window")) p.window_s = atof(nx);
        else if (ARG("--seconds")) secs = atof(nx);
        else if (ARG("--record")) rec = nx;
        else if (ARG("--csv")) csv = nx;
        else if (ARG("--trace")) trace = nx;
        else if (ARG("--file")) file = nx;
        else if (ARG("--demo")) demo = nx;
        else if (ARG("--chest-db")) sim.chest_amp = sim.direct_amp * pow(10, atof(nx) / 20);
        else if (ARG("--rate")) sim.breath_hz = atof(nx) / 60;
        else if (ARG("--depth")) sim.breath_mm = atof(nx);
        else if (ARG("--drift")) sim.drift_ppm = atof(nx);
        else if (ARG("--noise")) sim.noise_rms = atof(nx);
        else if (ARG("--heart")) sim.heart_hz = atof(nx) / 60;
        else {
            fprintf(stderr, "unknown option %s\nusage: vitals [--list] [--mic N] [--spk N] [--tones f1,f2] [--amp A] [--window S]\n"
                            "              [--seconds S] [--record f.wav] [--csv f.csv] [--trace f.csv]\n"
                            "       vitals --file rec.wav [--tones ...]\n"
                            "       vitals --demo out.wav [--seconds 60] [--chest-db -40] [--rate 15] [--depth 5] [--drift 0] [--empty]\n", a);
            return 2;
        }
    }
    if (list) {
        if (vt_audio_init() != 0) { fprintf(stderr, "%s\n", vt_audio_last_error()); return 1; }
        printf("Microphones:\n");
        for (int i = 0; i < vt_audio_capture_count(); i++) printf("  %d: %s%s\n", i, vt_audio_capture_name(i), i == vt_audio_capture_default() ? "  (default)" : "");
        printf("Speakers:\n");
        for (int i = 0; i < vt_audio_playback_count(); i++) printf("  %d: %s%s\n", i, vt_audio_playback_name(i), i == vt_audio_playback_default() ? "  (default)" : "");
        vt_audio_shutdown();
        return 0;
    }
    if (demo) return run_demo(demo, p, secs > 0 ? secs : 60, amp, sim);
    if (file) return run_file(file, p, tones_given, csv, trace);
    return run_live(mic, spk, p, amp, secs, rec, csv, trace);
}
