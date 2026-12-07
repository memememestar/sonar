/* heartbeat: command-line HeartScope. Heart rate from an ultrasonic tone reflected off the chest.
   Prototype for a hackathon, tested only on synthetic signals. NOT a medical device.

   heartbeat --list                          list audio devices
   heartbeat [options]                       live: play tones, listen, print heart rate
   heartbeat --file rec.wav [options]        offline: analyse a recording (stereo: L mic, R tones)
   heartbeat --demo out.wav [scene]          write a synthetic recording to test the pipeline

   Options:  --mic N --spk N       device numbers from --list (default: system default)
             --tones 16000,16500   tone frequencies in Hz (1-4, multiples of 50 Hz apart)
             --amp 0.2             speaker amplitude 0..1
             --window 20           analysis window, seconds (10-60)
             --seconds S           stop after S seconds (live) / demo length (default 40)
             --record f.wav        live: save stereo WAV (L = mic, R = tones) for later --file
             --csv f.csv           one line per estimate (unix_s column = wall clock, for comparing
                                   with a Garmin watch: see reference/README.md)
             --t0 UNIX             --file: wall-clock time of the recording's first sample
   Demo scene: --bpm 72 --breath 15 (/min) --depth 4 (mm) --hold (breath held) --heart-mm 0.2
               --echo-db -20 (chest echo re static) --drift 0 (ppm) --noise 0.002 --empty */
#include "hb_heart.h"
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

static int parse_tones(const char *s, hb_params *p)
{
    p->ntones = 0;
    while (*s && p->ntones < SC_VT_MAX_TONES) {
        char *e; double f = strtod(s, &e);
        if (e == s || f <= 0) return -1;
        p->tones_hz[p->ntones++] = f;
        if (*e != ',') break;
        s = e + 1;
    }
    return p->ntones ? 0 : -1;
}

/* last 6 s of the pulse trace as a sparkline (peak per column, scaled min..max) */
static void sparkline(const hb_result *r, int w, char *out)
{
    static const char *bars[] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
    double col[64];
    out[0] = 0;
    int span = (int)(6 * HB_RATE);
    if (span > r->ntrace) span = r->ntrace;
    if (span < w || w > 64) return;
    double lo = 1e9, hi = -1e9;
    for (int c = 0; c < w; c++) {
        int i0 = r->ntrace - span + c * span / w, i1 = r->ntrace - span + (c + 1) * span / w;
        col[c] = -1e9;
        for (int i = i0; i < i1; i++) if (r->pulse[i] > col[c]) col[c] = r->pulse[i];
        if (col[c] < lo) lo = col[c];
        if (col[c] > hi) hi = col[c];
    }
    for (int c = 0; c < w; c++) {
        int b = (int)((col[c] - lo) / (hi - lo + 1e-12) * 7.999);
        strcat(out, bars[b < 0 ? 0 : b > 7 ? 7 : b]);
    }
}

static void print_status(double t, const hb_result *r)
{
    if (!r->valid) { printf("t=%5.1fs  collecting data (needs 10 s, keep still)...\n", t); fflush(stdout); return; }
    char sp[512];
    sparkline(r, 30, sp);
    static const char *q[] = { "no reading", "weak", "GOOD" };
    if (r->quality) printf("t=%5.1fs  ♥ %5.1f bpm  [%s]  %s", t, r->bpm, q[r->quality], sp);
    else            printf("t=%5.1fs  ♥   --- bpm  [%s]  %s", t, q[0], sp);
    printf("  | SNR %4.1f dB  regularity %.2f  (spectrum %5.1f / autocorr %5.1f)", r->snr_db, r->acf, r->bpm_spec, r->bpm_acf);
    printf("  breathing %s%4.1f/min", r->breathing ? "" : "?", r->breath_bpm);
    printf("  | tone %.0f Hz %5.1f dBFS drift %5.2f ppm%s\n", r->tone_hz, r->level_db, r->drift_ppm, r->motion ? "  MOTION" : "");
    if (!r->quality && r->breathing) printf("          tip: hold your breath for ~15 s, or move the computer closer to the chest\n");
    if (r->level_db < -60) printf("          warning: the mic barely hears the tone; turn the volume up or move the speaker closer\n");
    fflush(stdout);
}

/* Wall-clock time (Unix seconds) of sample 0, so rows can be lined up with a reference
   device (e.g. a Garmin watch logged by reference/garmin_hr.py). Live: set at start.
   --file: from --t0 (default 0 = unknown). */
static double g_t0 = 0, g_window = 20;
static double wall_now(void)
{
#ifdef _WIN32
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return ((((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 1e7) - 11644473600.0;
#else
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}

static FILE *csv_open(const char *path)
{
    if (!path) return NULL;
    FILE *f = fopen(path, "w");
    if (f) fprintf(f, "unix_s,window_s,t_s,quality,bpm,bpm_spectrum,bpm_autocorr,snr_db,regularity,breathing,breath_per_min,motion,tone_hz,level_dbfs,drift_ppm\n");
    else fprintf(stderr, "cannot write %s\n", path);
    return f;
}
static void csv_row(FILE *f, double t, const hb_result *r)
{
    if (!f || !r->valid) return;
    fprintf(f, "%.3f,%.1f,%.2f,%d,%.2f,%.2f,%.2f,%.2f,%.3f,%d,%.2f,%d,%.0f,%.2f,%.3f\n", g_t0 > 0 ? g_t0 + t : 0, g_window, t, r->quality, r->bpm, r->bpm_spec, r->bpm_acf,
            r->snr_db, r->acf, r->breathing, r->breath_bpm, r->motion, r->tone_hz, r->level_db, r->drift_ppm);
    fflush(f);
}

/* find up to 4 tones in the reference channel of a recording */
static int detect_tones(const float *ref, uint64_t n, double fs, hb_params *p)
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
        if (pw[b] < mx * 0.01) break;
        double a = log(pw[b - 1] + 1e-30), c = log(pw[b] + 1e-30), d = log(pw[b + 1] + 1e-30);
        double o = (a - 2 * c + d) != 0 ? 0.5 * (a - d) / (a - 2 * c + d) : 0;
        double fhz = (b + o) * fs / N;
        if (fabs(fhz - round(fhz)) < 0.4) fhz = round(fhz);
        p->tones_hz[p->ntones++] = fhz;
        int w = (int)(30.0 * N / fs);
        for (int i = b - w; i <= b + w; i++) if (i >= 0 && i < N / 2) pw[i] = 0;
    }
    sc_fft_destroy(f); free(re); free(im); free(pw);
    return p->ntones ? 0 : -1;
}

static void print_summary(const hb_result *r)
{
    printf("\nfinal result: ");
    if (r->quality == HB_GOOD) printf("%.0f beats per minute (good reading)\n", r->bpm);
    else if (r->quality == HB_WEAK) printf("%.0f beats per minute (weak reading, double-check)\n", r->bpm);
    else printf("no reliable reading\n");
    printf("(hackathon prototype, not a medical device; always compare with a pulse oximeter or a manual count)\n");
}

static int run_file(const char *path, hb_params p, int tones_given, const char *csv)
{
    float *data; uint64_t frames; uint32_t ch, sr;
    if (sc_wav_read(path, &data, &frames, &ch, &sr) != 0) { fprintf(stderr, "cannot read %s\n", path); return 1; }
    float *mic = malloc(frames * sizeof(float)), *ref = ch > 1 ? malloc(frames * sizeof(float)) : NULL;
    for (uint64_t i = 0; i < frames; i++) { mic[i] = data[i * ch]; if (ref) ref[i] = data[i * ch + 1]; }
    free(data);
    if (!tones_given && ref && detect_tones(ref, frames, sr, &p) != 0) { fprintf(stderr, "no tones found in channel 2; use --tones\n"); return 1; }
    printf("%s: %.1f s at %u Hz, %u channel(s); tones:", path, (double)frames / sr, sr, ch);
    for (int k = 0; k < p.ntones; k++) printf(" %.0f", p.tones_hz[k]);
    printf(" Hz\n");
    hb *h = hb_create(sr, &p);
    if (!h) { fprintf(stderr, "unsupported sample rate\n"); return 1; }
    FILE *cf = csv_open(csv);
    hb_result r;
    memset(&r, 0, sizeof r);
    uint32_t step = sr * 2;
    for (uint64_t i = 0; i < frames; i += step) {
        uint32_t n = (uint32_t)(frames - i < step ? frames - i : step);
        hb_push(h, mic + i, n);
        hb_analyze(h, &r);
        print_status((double)(i + n) / sr, &r);
        csv_row(cf, (double)(i + n) / sr, &r);
    }
    print_summary(&r);
    if (cf) fclose(cf);
    hb_destroy(h); free(mic); free(ref);
    return 0;
}

static int run_demo(const char *path, hb_params p, double secs, double amp, hb_sim sim)
{
    const double fs = sim.sample_rate;
    sc_vitals_params vp = hb_tone_params(&p);
    sc_wav w;
    if (sc_wav_open(&w, path, (uint32_t)fs, 2) != 0) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    float mic[4800], ref[4800], st[9600];
    double ph[SC_VT_MAX_TONES] = { 0 };
    for (int b = 0; b < (int)(secs * 10); b++) {
        hb_sim_run(&sim, &p, amp, mic, 4800);
        sc_vitals_gen_tones(&vp, fs, amp, ph, ref, 4800);
        for (int i = 0; i < 4800; i++) { st[2 * i] = mic[i]; st[2 * i + 1] = ref[i]; }
        sc_wav_write(&w, st, 4800);
    }
    sc_wav_close(&w);
    printf("wrote %s: %.0f s simulated patient (heart %.0f bpm, %.2f mm; breathing %.0f/min, %.1f mm; echo %.0f dB; drift %.0f ppm)\n",
           path, secs, sim.heart_bpm, sim.heart_mm, sim.breath_hz * 60, sim.breath_mm,
           sim.chest_amp > 0 ? 20 * log10(sim.chest_amp / sim.direct_amp) : -INFINITY, sim.drift_ppm);
    printf("analyse it with: heartbeat --file %s\n", path);
    return 0;
}

static int run_live(int mic, int spk, hb_params p, double amp, double secs, const char *rec, const char *csv)
{
    sc_vitals_params vp = hb_tone_params(&p);
    if (vt_audio_init() != 0) { fprintf(stderr, "%s\n", vt_audio_last_error()); return 1; }
    if (vt_audio_start(mic, spk, 48000, &vp, amp) != 0) { fprintf(stderr, "%s\n", vt_audio_last_error()); return 1; }
    const uint32_t sr = vt_audio_sample_rate();
    printf("mic: %s\nspeaker: %s\nsample rate %u Hz, tones:", mic >= 0 ? vt_audio_capture_name(mic) : "(default)",
           spk >= 0 ? vt_audio_playback_name(spk) : "(default)", sr);
    for (int k = 0; k < p.ntones; k++) printf(" %.0f", p.tones_hz[k]);
    printf(" Hz, amp %.2f. Ctrl-C to stop.\n", amp);
    if (sr < 2.2 * p.tones_hz[p.ntones - 1]) printf("warning: %u Hz is too low for %.0f Hz tones; use a mic at 44.1/48 kHz\n", sr, p.tones_hz[p.ntones - 1]);
    hb *h = hb_create(sr, &p);
    if (!h) { fprintf(stderr, "unsupported sample rate\n"); return 1; }
    sc_wav w = { 0 };
    if (rec && sc_wav_open(&w, rec, sr, 2) != 0) { fprintf(stderr, "cannot write %s\n", rec); rec = NULL; }
    FILE *cf = csv_open(csv);
    g_t0 = wall_now();
    signal(SIGINT, on_sigint);
    static float buf[65536], st[131072], ref[65536];
    double ph[SC_VT_MAX_TONES] = { 0 }, t = 0, next = 1;
    hb_result r;
    memset(&r, 0, sizeof r);
    while (!g_stop && (secs <= 0 || t < secs)) {
        sleep_ms(50);
        uint32_t n;
        while ((n = vt_audio_read(buf, 65536)) > 0) {
            hb_push(h, buf, n);
            if (rec) {
                sc_vitals_gen_tones(&vp, sr, amp, ph, ref, n);
                for (uint32_t i = 0; i < n; i++) { st[2 * i] = buf[i]; st[2 * i + 1] = ref[i]; }
                sc_wav_write(&w, st, n);
            }
            t += (double)n / sr;
        }
        if (t >= next) {
            next = t + 1;
            hb_analyze(h, &r);
            print_status(t, &r);
            csv_row(cf, t, &r);
        }
    }
    vt_audio_set_amp(0);
    sleep_ms(250);
    vt_audio_stop();
    if (rec) { sc_wav_close(&w); printf("recording saved to %s (to re-analyse with wall-clock times: --file %s --t0 %.3f)\n", rec, rec, g_t0); }
    if (vt_audio_dropped()) printf("warning: %llu samples dropped\n", (unsigned long long)vt_audio_dropped());
    print_summary(&r);
    if (cf) fclose(cf);
    hb_destroy(h);
    vt_audio_shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    hb_params p = hb_defaults();
    hb_sim sim = hb_sim_defaults(48000);
    int mic = -1, spk = -1, list = 0, tones_given = 0;
    double amp = 0.2, secs = 0;
    const char *file = NULL, *demo = NULL, *rec = NULL, *csv = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *nx = i + 1 < argc ? argv[i + 1] : NULL;
#define ARG(name) (!strcmp(a, name) && nx && (i++, 1))
        if (!strcmp(a, "--list")) list = 1;
        else if (!strcmp(a, "--empty")) sim.chest_amp = 0;
        else if (!strcmp(a, "--hold")) sim.breath_mm = 0;
        else if (ARG("--mic")) mic = atoi(nx);
        else if (ARG("--spk")) spk = atoi(nx);
        else if (ARG("--tones")) { if (parse_tones(nx, &p)) { fprintf(stderr, "bad --tones\n"); return 2; } tones_given = 1; }
        else if (ARG("--amp")) amp = atof(nx);
        else if (ARG("--window")) p.window_s = atof(nx);
        else if (ARG("--seconds")) secs = atof(nx);
        else if (ARG("--record")) rec = nx;
        else if (ARG("--csv")) csv = nx;
        else if (ARG("--t0")) g_t0 = atof(nx);
        else if (ARG("--file")) file = nx;
        else if (ARG("--demo")) demo = nx;
        else if (ARG("--bpm")) sim.heart_bpm = atof(nx);
        else if (ARG("--heart-mm")) sim.heart_mm = atof(nx);
        else if (ARG("--breath")) sim.breath_hz = atof(nx) / 60;
        else if (ARG("--depth")) sim.breath_mm = atof(nx);
        else if (ARG("--echo-db")) sim.chest_amp = sim.direct_amp * pow(10, atof(nx) / 20);
        else if (ARG("--drift")) sim.drift_ppm = atof(nx);
        else if (ARG("--noise")) sim.noise_rms = atof(nx);
        else {
            fprintf(stderr, "unknown option %s\n"
                            "usage: heartbeat [--list] [--mic N] [--spk N] [--tones f1,f2] [--amp A] [--window S]\n"
                            "                  [--seconds S] [--record f.wav] [--csv f.csv]\n"
                            "       heartbeat --file rec.wav [--tones ...] [--csv f.csv] [--t0 UNIX]\n"
                            "       heartbeat --demo out.wav [--seconds 40] [--bpm 72] [--breath 15] [--depth 4] [--hold]\n"
                            "                  [--heart-mm 0.2] [--echo-db -20] [--drift 0] [--noise 0.002] [--empty]\n", a);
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
    g_window = p.window_s;
    if (demo) return run_demo(demo, p, secs > 0 ? secs : 40, amp, sim);
    if (file) return run_file(file, p, tones_given, csv);
    return run_live(mic, spk, p, amp, secs, rec, csv);
}
