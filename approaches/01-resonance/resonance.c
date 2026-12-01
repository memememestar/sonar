/* resonance: command-line tool for approach 1 (room resonance presence detection, 40-100 Hz).
   Run with no arguments for help. */
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L   /* nanosleep, select under -std=c11 */
#endif
#include "res_audio.h"
#include "res_core.h"
#include "sc_wav.h"
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <sys/select.h>
#include <unistd.h>
#else
#include <conio.h>
#include <windows.h>
#endif

#define WARMUP_PERIODS 2   /* let the room and the device latency settle before measuring */

static const char *USAGE =
"resonance - detect people in a room from changes in its low-frequency resonances (40-100 Hz)\n"
"\n"
"  resonance devices                      list microphones and speakers\n"
"  resonance check     [opts]             play the probe and show signal level / SNR (set volume)\n"
"  resonance run       [opts]             calibrate on the empty room, then monitor (main test)\n"
"  resonance calibrate [opts] --out B     only calibrate, save baseline to file B\n"
"  resonance monitor   [opts] --baseline B   monitor against a saved baseline\n"
"  resonance replay FILE.wav [opts]       run the same analysis on a recording (from --record)\n"
"  resonance simulate FILE.wav [sim opts] make a synthetic recording (no hardware needed)\n"
"\n"
"Devices:  --mic NAME|INDEX   --spk NAME|INDEX   --rate HZ (default: mic's native rate)\n"
"          NAME matches part of the device name, e.g. --mic iphone --spk jbl\n"
"Probe:    --fmin 40 --fmax 100 --amp 0.5 --avg 2 (periods per reading) --nfft-log2 16 --every 2\n"
"Detect:   --readings 12 (calibration readings) --zmin 3 --threshold Z (fixed) --adapt 0\n"
"          --no-normalize (also react to overall level changes)\n"
"Output:   --log PREFIX   writes PREFIX.csv, PREFIX.spectra.csv, PREFIX.baseline.txt\n"
"          --record FILE.wav   save the raw mic signal for replay\n"
"          --seconds S   stop after S seconds (default: until Ctrl+C)\n"
"Sim:      --empty 60 --person 40 --after 40 (seconds)  --shift 0.003 (mode frequency change)\n"
"          --qscale 0.9 (mode Q change)  --noise 0.02 (rms)  --rate 48000\n"
"\n"
"While monitoring, press Enter each time someone walks in or out. That marks the ground truth\n"
"in the log, and the summary at the end compares it with what the detector said.\n";

typedef struct {
    res_params p;
    const char *mic, *spk, *out, *baseline, *log, *record;
    uint32_t rate;
    int readings, normalize;
    double zmin, threshold, adapt, seconds;
    double sim_empty, sim_person, sim_after, sim_shift, sim_qscale, sim_noise;
} opts;

static volatile sig_atomic_t g_stop;
static void on_sigint(int s) { (void)s; g_stop = 1; }

/* ---------------- one measurement session (live or replay) ---------------- */
enum { PH_CHECK, PH_CALIB, PH_MONITOR };
typedef struct {
    const opts *o;
    res_probe *probe;
    res_detector *det;
    int phase, calib_target, stop_after_calib;
    FILE *csv, *spec;
    double *delta;
    int truth;
    /* summary vs ground truth */
    int tp, fp, fn, tn, truth_marks;
    double truth_on_t, latency_sum; int latency_n, waiting_onset;
    int nread;
    double max_abs;
} session;

static void bar(double z, double thr, char *buf, int w)
{
    int n = (int)(w * z / (2 * thr) + 0.5);
    if (n > w) n = w;
    int t = w / 2;
    for (int i = 0; i < w; i++) buf[i] = i < n ? (i >= t ? '#' : '=') : (i == t ? '|' : '.');
    buf[w] = 0;
}

static void open_logs(session *s)
{
    if (!s->o->log) return;
    char path[1024];
    snprintf(path, sizeof path, "%s.csv", s->o->log);
    s->csv = fopen(path, "w");
    snprintf(path, sizeof path, "%s.spectra.csv", s->o->log);
    s->spec = fopen(path, "w");
    if (!s->csv || !s->spec) { fprintf(stderr, "cannot write log files with prefix %s\n", s->o->log); exit(1); }
    fprintf(s->csv, "t_s,phase,snr_db,noise_db,mean_db,rms_change_db,z,threshold,changed,present,truth,worst_hz\n");
    fprintf(s->spec, "t_s,phase");
    for (int i = 0; i < res_probe_bins(s->probe); i++) fprintf(s->spec, ",%.3f", res_probe_freq(s->probe, i));
    fprintf(s->spec, "\n");
}

static const char *phase_name(int ph) { return ph == PH_CHECK ? "check" : ph == PH_CALIB ? "calib" : "monitor"; }

static void finish_calibration(session *s)
{
    if (res_detector_finish_baseline(s->det, s->o->zmin, s->o->threshold) != 0) {
        fprintf(stderr, "calibration failed (need at least 3 readings)\n"); exit(1);
    }
    res_detector_set_adapt(s->det, s->o->adapt);
    printf("\nBaseline ready from %d readings. Threshold z = %.2f.\n",
           res_detector_baseline_count(s->det), res_detector_threshold(s->det));
    const char *bpath = s->o->out;
    char buf[1024];
    if (!bpath && s->o->log) { snprintf(buf, sizeof buf, "%s.baseline.txt", s->o->log); bpath = buf; }
    if (bpath) {
        if (res_detector_save(s->det, s->probe, bpath) == 0) printf("Saved baseline to %s\n", bpath);
        else fprintf(stderr, "could not save baseline to %s\n", bpath);
    }
    if (s->stop_after_calib) { g_stop = 1; return; }
    printf("\nMONITORING. Press Enter when someone walks in or out (marks ground truth). Ctrl+C to stop.\n\n");
    s->phase = PH_MONITOR;
}

static void on_reading(session *s, double t, const res_reading *rd)
{
    const int nb = res_probe_bins(s->probe);
    s->nread++;
    if (s->spec) {
        fprintf(s->spec, "%.3f,%s", t, phase_name(s->phase));
        for (int i = 0; i < nb; i++) fprintf(s->spec, ",%.3f", rd->level_db[i]);
        fprintf(s->spec, "\n");
    }
    if (s->phase == PH_CHECK) {
        /* strongest three peaks = the room modes the probe excites best */
        int pk[3] = { -1, -1, -1 };
        for (int i = 1; i < nb - 1; i++) {
            if (rd->level_db[i] < rd->level_db[i - 1] || rd->level_db[i] < rd->level_db[i + 1]) continue;
            for (int j = 0; j < 3; j++)
                if (pk[j] < 0 || rd->level_db[i] > rd->level_db[pk[j]]) {
                    for (int m = 2; m > j; m--) pk[m] = pk[m - 1];
                    pk[j] = i; break;
                }
        }
        printf("%6.1fs  level %6.1f dBFS  noise %6.1f dBFS  SNR %5.1f dB  peak sample %.2f  modes:",
               t, rd->mean_db, rd->noise_db, rd->snr_db, s->max_abs);
        for (int j = 0; j < 3; j++) if (pk[j] >= 0) printf(" %.1f Hz", res_probe_freq(s->probe, pk[j]));
        printf("\n");
        if (rd->snr_db < 15) printf("         SNR is low: turn the speaker up, use a speaker with real bass, or move it closer.\n");
        if (s->max_abs > 0.9) printf("         Mic is close to clipping: turn the speaker down or lower --amp.\n");
        s->max_abs = 0;
        fflush(stdout);
        return;
    }
    if (s->phase == PH_CALIB) {
        res_detector_add_baseline(s->det, rd->level_db);
        int n = res_detector_baseline_count(s->det);
        printf("%6.1fs  calibrating %2d/%d  SNR %5.1f dB  level %6.1f dBFS\n", t, n, s->calib_target, rd->snr_db, rd->mean_db);
        if (rd->snr_db < 10) printf("         SNR below 10 dB: the result will be unreliable. Try `resonance check`.\n");
        if (s->csv) fprintf(s->csv, "%.3f,calib,%.2f,%.2f,%.2f,,,,,,%d,\n", t, rd->snr_db, rd->noise_db, rd->mean_db, s->truth);
        fflush(stdout);
        if (n >= s->calib_target) finish_calibration(s);
        return;
    }
    res_score sc = res_detector_score(s->det, rd->level_db, s->delta);
    double worst_hz = res_probe_freq(s->probe, sc.worst_bin);
    char b[41]; bar(sc.z, sc.threshold, b, 40);
    printf("%6.1fs  SNR %5.1f dB  change %5.2f dB  z %5.2f  %s  %s  (worst %.0f Hz)%s\n",
           t, rd->snr_db, sc.rms_db, sc.z, b, sc.present ? "PRESENCE" : "empty   ", worst_hz,
           s->truth_marks ? (s->truth ? "  [truth: someone in]" : "  [truth: empty]") : "");
    fflush(stdout);
    if (s->csv)
        fprintf(s->csv, "%.3f,monitor,%.2f,%.2f,%.2f,%.3f,%.3f,%.3f,%d,%d,%d,%.2f\n", t, rd->snr_db, rd->noise_db,
                rd->mean_db, sc.rms_db, sc.z, sc.threshold, sc.changed, sc.present, s->truth, worst_hz);
    if (s->truth_marks) {
        if (s->truth && sc.present) s->tp++;
        else if (!s->truth && sc.present) s->fp++;
        else if (s->truth && !sc.present) s->fn++;
        else s->tn++;
        if (s->waiting_onset && sc.present) { s->latency_sum += t - s->truth_on_t; s->latency_n++; s->waiting_onset = 0; }
    }
}

static void toggle_truth(session *s, double t)
{
    s->truth = !s->truth; s->truth_marks++;
    if (s->truth) { s->truth_on_t = t; s->waiting_onset = 1; }
    else s->waiting_onset = 0;
    printf("         --- marked at %.1fs: %s ---\n", t, s->truth ? "SOMEONE ENTERED" : "ROOM EMPTY AGAIN");
}

static void summary(session *s)
{
    if (s->phase != PH_MONITOR) return;
    int n = s->tp + s->fp + s->fn + s->tn;
    if (!s->truth_marks || !n) { printf("\nNo ground-truth marks, so no accuracy summary. Press Enter at each entry/exit next time.\n"); return; }
    printf("\nAccuracy vs your marks (%d readings):\n", n);
    printf("  someone in, detected      %4d\n  someone in, missed        %4d\n  empty, false alarm        %4d\n  empty, quiet (correct)    %4d\n",
           s->tp, s->fn, s->fp, s->tn);
    printf("  agreement %.0f%%", 100.0 * (s->tp + s->tn) / n);
    if (s->latency_n) printf(", mean detection delay %.1f s", s->latency_sum / s->latency_n);
    printf("\n");
}

static void session_init(session *s, const opts *o, uint32_t sr, int phase)
{
    memset(s, 0, sizeof *s);
    s->o = o; s->phase = phase;
    s->probe = res_probe_create(&o->p, sr);
    if (!s->probe) { fprintf(stderr, "bad probe parameters for sample rate %u\n", sr); exit(1); }
    const int nb = res_probe_bins(s->probe);
    s->delta = calloc(nb, sizeof(double));
    s->calib_target = o->readings;
    if (o->baseline) {
        s->det = res_detector_load(o->baseline, s->probe, o->normalize);
        if (!s->det) { fprintf(stderr, "could not load %s (or it was made with other probe settings / sample rate)\n", o->baseline); exit(1); }
        res_detector_set_adapt(s->det, o->adapt);
        if (phase == PH_CALIB) s->phase = PH_MONITOR;
    } else {
        s->det = res_detector_create(nb, o->normalize);
    }
    printf("Probe: %d tones %.1f-%.1f Hz, period %u samples (%.2f s), one reading every %.1f s, %u Hz\n",
           nb, res_probe_freq(s->probe, 0), res_probe_freq(s->probe, nb - 1), res_probe_period(s->probe),
           (double)res_probe_period(s->probe) / sr, res_probe_seconds_per_reading(s->probe), sr);
    open_logs(s);
}

static void session_free(session *s)
{
    if (s->csv) fclose(s->csv);
    if (s->spec) fclose(s->spec);
    if (s->o->log) printf("Logs: %s.csv, %s.spectra.csv (plot: python plot.py %s)\n", s->o->log, s->o->log, s->o->log);
    res_detector_destroy(s->det); res_probe_destroy(s->probe); free(s->delta);
}

static void feed_period(session *s, const float *x, double t_end)
{
    const uint32_t n = res_probe_period(s->probe);
    for (uint32_t i = 0; i < n; i++) if (fabs(x[i]) > s->max_abs) s->max_abs = fabs(x[i]);
    res_reading rd;
    if (res_probe_feed(s->probe, x, &rd)) on_reading(s, t_end, &rd);
}

/* ---------------- live ---------------- */
static int pick(const char *arg, int capture)
{
    if (!arg) return -1;
    char *end; long v = strtol(arg, &end, 10);
    if (*end == 0) return (int)v;
    int i = capture ? res_audio_find_capture(arg) : res_audio_find_playback(arg);
    if (i < 0) { fprintf(stderr, "no %s matching \"%s\" (see `resonance devices`)\n", capture ? "microphone" : "speaker", arg); exit(1); }
    return i;
}

static void cmd_devices(void)
{
    if (res_audio_init() != 0) { fprintf(stderr, "%s\n", res_audio_last_error()); exit(1); }
    printf("Microphones:\n");
    for (int i = 0; i < res_audio_capture_count(); i++)
        printf("  %2d  %s%s\n", i, res_audio_capture_name(i), res_audio_capture_is_default(i) ? "  (default)" : "");
    printf("Speakers:\n");
    for (int i = 0; i < res_audio_playback_count(); i++)
        printf("  %2d  %s%s\n", i, res_audio_playback_name(i), res_audio_playback_is_default(i) ? "  (default)" : "");
}

/* Number of Enter presses waiting on stdin (non-blocking). */
static int stdin_lines(void)
{
    int lines = 0;
#ifndef _WIN32
    for (;;) {
        fd_set fs; FD_ZERO(&fs); FD_SET(0, &fs);
        struct timeval tv = { 0, 0 };
        if (select(1, &fs, NULL, NULL, &tv) <= 0) break;
        char buf[256];
        ssize_t r = read(0, buf, sizeof buf);
        if (r <= 0) break;
        for (ssize_t i = 0; i < r; i++) lines += buf[i] == '\n';
    }
#else
    while (_kbhit()) { int ch = _getch(); lines += (ch == '\r' || ch == '\n'); }
#endif
    return lines;
}

#ifdef _WIN32
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
static void sleep_ms(int ms) { struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&ts, NULL); }
#endif

static void cmd_live(const opts *o, int phase, int stop_after_calib)
{
    if (res_audio_init() != 0) { fprintf(stderr, "%s\n", res_audio_last_error()); exit(1); }
    int cap = pick(o->mic, 1), pb = pick(o->spk, 0);
    if (res_audio_start(cap, pb, o->rate) != 0) { fprintf(stderr, "%s\n", res_audio_last_error()); exit(1); }
    uint32_t sr = res_audio_sample_rate();
    printf("Mic: %s\nSpeaker: %s\n", cap >= 0 ? res_audio_capture_name(cap) : "system default",
           pb >= 0 ? res_audio_playback_name(pb) : "system default");
    session s; session_init(&s, o, sr, phase);
    s.stop_after_calib = stop_after_calib;
    if (s.phase == PH_CALIB)
        printf("\nCALIBRATING: keep the room EMPTY and quiet for about %.0f s.\n\n",
               (o->readings + 1) * res_probe_seconds_per_reading(s.probe) + WARMUP_PERIODS * (double)res_probe_period(s.probe) / sr);
    else if (s.phase == PH_MONITOR)
        printf("\nMONITORING against %s. Press Enter when someone walks in or out. Ctrl+C to stop.\n\n", o->baseline);
    else
        printf("\nCHECK: adjust speaker volume until SNR is above ~20 dB without clipping. Ctrl+C to stop.\n\n");

    const uint32_t n = res_probe_period(s.probe);
    res_audio_loop(res_probe_signal(s.probe), n);
    sc_wav wav; int rec = 0;
    if (o->record) {
        if (sc_wav_open(&wav, o->record, sr, 1) == 0) rec = 1;
        else fprintf(stderr, "cannot write %s\n", o->record);
    }
    float *x = malloc(sizeof(float) * n);
    uint64_t pos = res_audio_frames() + (uint64_t)WARMUP_PERIODS * n;
    signal(SIGINT, on_sigint);
    while (!g_stop) {
        if (o->seconds > 0 && (double)pos / sr > o->seconds) break;
        for (int k = stdin_lines(); k > 0; k--) {
            if (s.phase == PH_MONITOR) toggle_truth(&s, (double)res_audio_frames() / sr);
            else printf("         (Enter only marks entries/exits while monitoring)\n");
        }
        if (res_audio_frames() < pos + n) { sleep_ms(20); continue; }
        if (res_audio_read(pos, n, x) != 0) { fprintf(stderr, "fell behind the audio stream, resyncing\n"); pos = res_audio_frames(); res_probe_reset(s.probe); continue; }
        if (rec) sc_wav_write(&wav, x, n);
        pos += n;
        feed_period(&s, x, (double)pos / sr);
    }
    res_audio_loop(NULL, 0);
    res_audio_shutdown();
    if (rec) { sc_wav_close(&wav); printf("Recorded mic to %s (replay: resonance replay %s)\n", o->record, o->record); }
    summary(&s);
    session_free(&s);
    free(x);
}

/* ---------------- offline ---------------- */
static void cmd_replay(const char *path, const opts *o)
{
    float *data; uint64_t frames; uint32_t ch, sr;
    if (sc_wav_read(path, &data, &frames, &ch, &sr) != 0) { fprintf(stderr, "cannot read %s\n", path); exit(1); }
    session s; session_init(&s, o, sr, PH_CALIB);
    const uint32_t n = res_probe_period(s.probe);
    float *x = malloc(sizeof(float) * n);
    /* The live tool records from after its warm-up, so every period is usable. Recordings from
       elsewhere (e.g. simulate) also start in steady state. */
    for (uint64_t p = 0; p + n <= frames && !g_stop; p += n) {
        for (uint32_t i = 0; i < n; i++) x[i] = data[(p + i) * ch];
        feed_period(&s, x, (double)(p + n) / sr);
    }
    free(x); free(data);
    session_free(&s);
}

static void cmd_simulate(const char *path, const opts *o)
{
    uint32_t sr = o->rate ? o->rate : 48000;
    res_probe *pr = res_probe_create(&o->p, sr);
    if (!pr) { fprintf(stderr, "bad probe parameters\n"); exit(1); }
    res_room *room = res_room_create(sr, o->sim_noise, 7);
    const uint32_t n = res_probe_period(pr);
    float *y = malloc(sizeof(float) * n);
    sc_wav w;
    if (sc_wav_open(&w, path, sr, 1) != 0) { fprintf(stderr, "cannot write %s\n", path); exit(1); }
    /* settle the resonators first, not recorded */
    for (int i = 0; i < WARMUP_PERIODS; i++) res_room_process(room, res_probe_signal(pr), y, n);
    double total = o->sim_empty + o->sim_person + o->sim_after, t = 0;
    int in = 0;
    while (t < total) {
        int want = t >= o->sim_empty && t < o->sim_empty + o->sim_person;
        if (want != in) { res_room_set_person(room, want ? o->sim_shift : 0, want ? o->sim_qscale : 1); in = want; }
        res_room_process(room, res_probe_signal(pr), y, n);
        sc_wav_write(&w, y, n);
        t += (double)n / sr;
    }
    sc_wav_close(&w);
    printf("Wrote %s: %.0f s empty, person %.0f-%.0f s (mode shift %.2f%%, Q x%.2f), noise %.4f rms\n",
           path, o->sim_empty, o->sim_empty, o->sim_empty + o->sim_person, 100 * o->sim_shift, o->sim_qscale, o->sim_noise);
    printf("Analyse it: resonance replay %s --log sim\n", path);
    free(y); res_room_destroy(room); res_probe_destroy(pr);
}

/* ---------------- main ---------------- */
int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) { fputs(USAGE, stdout); return argc < 2; }
    opts o; memset(&o, 0, sizeof o);
    o.p = res_defaults(); o.readings = 12; o.normalize = 1; o.zmin = 3.0;
    o.sim_empty = 60; o.sim_person = 40; o.sim_after = 40; o.sim_shift = 0.003; o.sim_qscale = 0.9; o.sim_noise = 0.02;
    const char *cmd = argv[1], *file = NULL;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && ++i)
        if (OPT("--mic")) o.mic = v;
        else if (OPT("--spk")) o.spk = v;
        else if (OPT("--rate")) o.rate = (uint32_t)atoi(v);
        else if (OPT("--fmin")) o.p.fmin = atof(v);
        else if (OPT("--fmax")) o.p.fmax = atof(v);
        else if (OPT("--amp")) o.p.amp = atof(v);
        else if (OPT("--avg")) o.p.avg_periods = atoi(v);
        else if (OPT("--nfft-log2")) o.p.nfft_log2 = atoi(v);
        else if (OPT("--every")) o.p.every = atoi(v);
        else if (OPT("--readings")) o.readings = atoi(v);
        else if (OPT("--zmin")) o.zmin = atof(v);
        else if (OPT("--threshold")) o.threshold = atof(v);
        else if (OPT("--adapt")) o.adapt = atof(v);
        else if (OPT("--out")) o.out = v;
        else if (OPT("--baseline")) o.baseline = v;
        else if (OPT("--log")) o.log = v;
        else if (OPT("--record")) o.record = v;
        else if (OPT("--seconds")) o.seconds = atof(v);
        else if (OPT("--empty")) o.sim_empty = atof(v);
        else if (OPT("--person")) o.sim_person = atof(v);
        else if (OPT("--after")) o.sim_after = atof(v);
        else if (OPT("--shift")) o.sim_shift = atof(v);
        else if (OPT("--qscale")) o.sim_qscale = atof(v);
        else if (OPT("--noise")) o.sim_noise = atof(v);
        else if (!strcmp(a, "--no-normalize")) o.normalize = 0;
        else if (a[0] != '-' && !file) file = a;
        else { fprintf(stderr, "unknown or incomplete option: %s\n\n%s", a, USAGE); return 1; }
#undef OPT
    }
    if (!strcmp(cmd, "devices")) cmd_devices();
    else if (!strcmp(cmd, "check")) cmd_live(&o, PH_CHECK, 0);
    else if (!strcmp(cmd, "run")) cmd_live(&o, PH_CALIB, 0);
    else if (!strcmp(cmd, "calibrate")) {
        if (!o.out) { fprintf(stderr, "calibrate needs --out FILE\n"); return 1; }
        o.baseline = NULL; cmd_live(&o, PH_CALIB, 1);
    } else if (!strcmp(cmd, "monitor")) {
        if (!o.baseline) { fprintf(stderr, "monitor needs --baseline FILE (from calibrate or run --log)\n"); return 1; }
        cmd_live(&o, PH_CALIB, 0);
    } else if (!strcmp(cmd, "replay")) {
        if (!file) { fprintf(stderr, "replay needs a WAV file\n"); return 1; }
        cmd_replay(file, &o);
    } else if (!strcmp(cmd, "simulate")) {
        if (!file) { fprintf(stderr, "simulate needs an output WAV path\n"); return 1; }
        cmd_simulate(file, &o);
    } else { fprintf(stderr, "unknown command %s\n\n%s", cmd, USAGE); return 1; }
    return 0;
}
