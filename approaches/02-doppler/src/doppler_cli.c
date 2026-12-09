/* doppler: live CW Doppler motion detector in the terminal (approach 2).
   Plays a steady tone, listens, and prints one line per update with a scrolling
   Doppler "waterfall": left of | = moving away, right of | = moving toward the mic.

   doppler --list
   doppler [--mic TEXT] [--spk TEXT] [--f0 1500] [--amp 0.3] [--seconds 0] [--rec] [--csv FILE]
   doppler --wav FILE [--f0 1500] [--csv FILE]       offline, on a recording
   doppler --synth FILE [--f0 1500] [--speed 1] [--target-dbc -50] [--seconds 12]
   Two microphones (each gets its own detector, printed as lines A and B):
   doppler --mic TEXT --mic2 TEXT      two separate devices (e.g. Mac mic + iPhone)
   doppler --mic TEXT --stereo         channels 1 and 2 of one device (shared clock)
   doppler --wav STEREO.wav --two      offline, both channels of a stereo recording          */
#include "sc_audio.h"
#include "sc_audio2.h"
#include "sc_wav.h"
#include "sc_doppler.h"
#include "sc_dopsim.h"
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#define usleep(us) Sleep((DWORD)((us) / 1000))
#define localtime_r(t, tm) localtime_s((tm), (t))
#else
#include <unistd.h>
#endif

static volatile sig_atomic_t g_stop;
static void on_sigint(int s) { (void)s; g_stop = 1; }

typedef struct {
    const char *mic, *mic2, *spk, *wav, *synth, *csv;
    double f0, amp, seconds, hop, vmax, speed, target_dbc, detect_db, rate;
    int rec, list, width, stereo, two, chA, chB;
} opts;

static void usage(void)
{
    puts("doppler: continuous-wave Doppler motion detector (approach 2)\n"
         "\n"
         "  doppler --list                      list microphones and speakers\n"
         "  doppler [options]                   live: play tone, show motion\n"
         "  doppler --wav FILE [options]        analyse a recording (mono or channel 0)\n"
         "  doppler --synth FILE [options]      write a synthetic test recording\n"
         "\n"
         "  --mic TEXT        microphone whose name contains TEXT (default: system default)\n"
         "  --spk TEXT        speaker whose name contains TEXT (default: system default)\n"
         "  --f0 HZ           tone frequency (default 1500)\n"
         "  --amp A           tone amplitude 0..1 (default 0.3)\n"
         "  --rate HZ         ask for this sample rate (default: microphone's native rate)\n"
         "  --seconds S       stop after S seconds (default 0 = until Ctrl-C; synth: 12)\n"
         "  --hop S           seconds between output lines (default 0.1)\n"
         "  --vmax M/S        waterfall range, +-M/S (default 2)\n"
         "  --detect DB       motion threshold above noise floor (default 15)\n"
         "  --rec             also save the microphone to doppler-<time>-f<f0>.wav\n"
         "  --csv FILE        log every update to a CSV file\n"
         "  --mic2 TEXT       second microphone (a different device)\n"
         "  --stereo          mic A and B are two channels of the --mic device\n"
         "  --ch A,B          with --stereo: which channels, 1-based (default 1,2)\n"
         "  --two             with --wav: analyse channels 1 and 2 separately\n"
         "  --speed M/S       synth: walking speed (default 1)\n"
         "  --target-dbc DB   synth: person's echo vs the static echo (default -50)\n");
}

static int parse(opts *o, int argc, char **argv)
{
    memset(o, 0, sizeof *o);
    o->f0 = 1500; o->amp = 0.3; o->hop = 0.1; o->vmax = 2; o->speed = 1; o->target_dbc = -50;
    o->detect_db = 15; o->width = 41; o->seconds = -1; o->chA = 0; o->chB = 1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = (i + 1 < argc) ? argv[i + 1] : NULL;
#define ARG(name) (strcmp(a, name) == 0 && v && (i++, 1))
        if (!strcmp(a, "--list")) o->list = 1;
        else if (!strcmp(a, "--rec")) o->rec = 1;
        else if (!strcmp(a, "--stereo")) o->stereo = 1;
        else if (!strcmp(a, "--two")) o->two = 1;
        else if (ARG("--mic2")) o->mic2 = v;
        else if (ARG("--ch")) { if (sscanf(v, "%d,%d", &o->chA, &o->chB) != 2) { fprintf(stderr, "--ch wants A,B\n"); return -1; } o->chA--; o->chB--; }
        else if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(); exit(0); }
        else if (ARG("--mic")) o->mic = v;
        else if (ARG("--spk")) o->spk = v;
        else if (ARG("--wav")) o->wav = v;
        else if (ARG("--synth")) o->synth = v;
        else if (ARG("--csv")) o->csv = v;
        else if (ARG("--f0")) o->f0 = atof(v);
        else if (ARG("--amp")) o->amp = atof(v);
        else if (ARG("--rate")) o->rate = atof(v);
        else if (ARG("--seconds")) o->seconds = atof(v);
        else if (ARG("--hop")) o->hop = atof(v);
        else if (ARG("--vmax")) o->vmax = atof(v);
        else if (ARG("--detect")) o->detect_db = atof(v);
        else if (ARG("--speed")) o->speed = atof(v);
        else if (ARG("--target-dbc")) o->target_dbc = atof(v);
        else { fprintf(stderr, "unknown or incomplete option: %s\n\n", a); usage(); return -1; }
#undef ARG
    }
    if (o->amp < 0 || o->amp > 1) { fprintf(stderr, "--amp must be 0..1\n"); return -1; }
    if (o->hop < 0.02) o->hop = 0.02;
    return 0;
}

/* ---------------- output ---------------- */
static FILE *g_csv;
static int g_csv_two;   /* two-mic mode: first column says which mic */

static void csv_open(const char *path)
{
    if (!path) return;
    g_csv = fopen(path, "w");
    if (!g_csv) { perror(path); return; }
    fprintf(g_csv, "%st,carrier_dbfs,phase_rad,fd_hz,v_mps,peak_dbfs,peak_dbc,floor_dbfs,snr_db,band_dbc,motion\n", g_csv_two ? "mic," : "");
}

static void print_header(const opts *o, const sc_doppler *d)
{
    const sc_dop_params *p = sc_doppler_params(d);
    double df = sc_doppler_bb_rate(d) / p->nfft;
    printf("tone %.0f Hz | baseband %.1f Hz | window %.2f s | resolution %.3f m/s | detect >= %.0f dB\n",
           p->f0, sc_doppler_bb_rate(d), p->nfft / sc_doppler_bb_rate(d),
           sc_doppler_hz_to_mps(d, df), p->detect_db);
    printf("     time  carrier    %-*s  speed\n", o->width + 2, "");
    printf("                     [%-*s|%*s]\n", o->width / 2, "<- away", o->width / 2, "toward ->");
}

static void print_frame(const opts *o, const sc_doppler *d, const sc_dop_frame *f, const char *tag)
{
    static const char shade[] = " .:-=+*#%@";
    double df; const double *sp = sc_doppler_spectrum(d, &df);
    const sc_dop_params *p = sc_doppler_params(d);
    int N = p->nfft, W = o->width;
    char line[256];
    for (int c = 0; c < W; c++) {
        double v0 = -o->vmax + 2 * o->vmax * c / W, v1 = -o->vmax + 2 * o->vmax * (c + 1) / W;
        double best = -400;
        for (int i = 0; i < N; i++) {
            double fhz = (i - N / 2) * df, v = sc_doppler_hz_to_mps(d, fhz);
            if (v >= v0 && v < v1 && fabs(fhz) >= p->min_hz && sp[i] > best) best = sp[i];
        }
        int lvl = (best < -300) ? 0 : (int)((best - f->floor_db) / 3.0);
        if (lvl < 0) lvl = 0;
        if (lvl > 9) lvl = 9;
        line[c] = (c == W / 2 && lvl == 0) ? '|' : shade[lvl];
    }
    line[W] = 0;
    const char *warn = "";
    if (f->carrier_db > -3) warn = "  CLIPPING? lower --amp";
    else if (f->carrier_db < -70) warn = "  tone not heard";
    if (f->motion)
        printf("%s%8.1fs %6.1fdB  [%s]  %+5.2f m/s %-6s snr %4.1f  MOTION%s\n", tag, f->t, f->carrier_db, line,
               f->v_mps, f->v_mps > 0 ? "toward" : "away", f->snr_db, warn);
    else
        printf("%s%8.1fs %6.1fdB  [%s]  %-17s snr %4.1f%s\n", tag, f->t, f->carrier_db, line, "  -", f->snr_db, warn);
    fflush(stdout);
    if (g_csv)
        fprintf(g_csv, "%s%.3f,%.2f,%.4f,%.3f,%.4f,%.2f,%.2f,%.2f,%.2f,%.2f,%d\n", tag[0] == 'A' ? "A," : tag[0] == 'B' ? "B," : "", f->t, f->carrier_db, f->phase,
                f->fd_hz, f->v_mps, f->peak_db, f->peak_dbc, f->floor_db, f->snr_db, f->band_dbc, f->motion);
}

static sc_doppler *make_detector(const opts *o, double fs)
{
    sc_dop_params p = sc_doppler_defaults(fs);
    p.f0 = o->f0; p.detect_db = o->detect_db;
    sc_doppler *d = sc_doppler_create(&p);
    if (!d) fprintf(stderr, "bad parameters (f0 %.0f Hz, sample rate %.0f Hz)\n", o->f0, fs);
    return d;
}

/* ---------------- modes ---------------- */
static int run_synth(const opts *o)
{
    sc_dopsim_params sp = sc_dopsim_defaults();
    sp.f0 = o->f0; sp.speed = o->speed; sp.target_dbc = o->target_dbc;
    if (o->seconds > 0) sp.seconds = o->seconds;
    uint32_t n; float *x = sc_dopsim_make(&sp, &n);
    sc_wav w;
    if (!x || sc_wav_open(&w, o->synth, (uint32_t)sp.fs, 1)) { fprintf(stderr, "cannot write %s\n", o->synth); return 1; }
    sc_wav_write(&w, x, n); sc_wav_close(&w); free(x);
    printf("wrote %s: %.0f s at %.0f Hz, tone %.0f Hz. Person echo %.0f dB below the wall echo.\n"
           "Script: still 0-%.0fs, toward at %.1f m/s, away at %.1f m/s, still from %.0fs.\n",
           o->synth, sp.seconds, sp.fs, sp.f0, -sp.target_dbc, sp.seconds / 4, sp.speed, sp.speed, sp.seconds * 3 / 4);
    return 0;
}

static int run_wav(const opts *o)
{
    float *data; uint64_t frames; uint32_t ch, sr;
    if (sc_wav_read(o->wav, &data, &frames, &ch, &sr)) { fprintf(stderr, "cannot read %s\n", o->wav); return 1; }
    sc_doppler *d = make_detector(o, sr);
    if (!d) { free(data); return 1; }
    uint32_t hop = (uint32_t)(o->hop * sr);
    float *buf = malloc(sizeof(float) * hop);
    print_header(o, d);
    int moving = 0, total = 0;
    for (uint64_t s = 0; s + hop <= frames; s += hop) {
        for (uint32_t i = 0; i < hop; i++) buf[i] = data[(s + i) * ch];
        sc_doppler_push(d, buf, hop);
        sc_dop_frame f;
        if (sc_doppler_analyze(d, &f) == 0) { print_frame(o, d, &f, ""); total++; moving += f.motion; }
    }
    printf("%d of %d updates showed motion\n", moving, total);
    free(buf); free(data); sc_doppler_destroy(d);
    return 0;
}

static int find_dev(int count, const char *(*name)(int), const char *want)
{
    if (!want) return -1;
    for (int i = 0; i < count; i++) if (strstr(name(i), want)) return i;
    fprintf(stderr, "no device matching \"%s\", using the default\n", want);
    return -1;
}

static int run_list(void)
{
    if (sc_audio_init()) { fprintf(stderr, "%s\n", sc_audio_last_error()); return 1; }
    puts("Microphones:");
    for (int i = 0; i < sc_audio_capture_count(); i++)
        printf("  %s%s\n", sc_audio_capture_name(i), sc_audio_capture_is_default(i) ? "  (default)" : "");
    puts("Speakers:");
    for (int i = 0; i < sc_audio_playback_count(); i++)
        printf("  %s%s\n", sc_audio_playback_name(i), sc_audio_playback_is_default(i) ? "  (default)" : "");
    sc_audio_shutdown();
    return 0;
}

static int run_live(const opts *o)
{
    if (sc_audio_init()) { fprintf(stderr, "%s\n", sc_audio_last_error()); return 1; }
    int cap = find_dev(sc_audio_capture_count(), sc_audio_capture_name, o->mic);
    int pb = find_dev(sc_audio_playback_count(), sc_audio_playback_name, o->spk);
    if (sc_audio_start(cap, pb, (uint32_t)o->rate)) { fprintf(stderr, "%s\n", sc_audio_last_error()); return 1; }
    double fs = sc_audio_sample_rate();
    printf("mic: %s | speaker: %s | %.0f Hz\n", cap >= 0 ? sc_audio_capture_name(cap) : "default",
           pb >= 0 ? sc_audio_playback_name(pb) : "default", fs);
    sc_doppler *d = make_detector(o, fs);
    if (!d) { sc_audio_stop(); return 1; }

    sc_wav w; int recording = 0;
    if (o->rec) {
        char path[128]; time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv);
        snprintf(path, sizeof path, "doppler-%04d%02d%02d-%02d%02d%02d-f%.0f.wav", tmv.tm_year + 1900,
                 tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec, o->f0);
        if (sc_wav_open(&w, path, (uint32_t)fs, 1) == 0) { recording = 1; printf("recording to %s\n", path); }
        else fprintf(stderr, "cannot write %s\n", path);
    }
    sc_audio_tone(o->f0, o->amp);
    print_header(o, d);

    /* skip the first 0.3 s (speaker start-up) */
    while (!g_stop && sc_audio_frames() < (uint64_t)(0.3 * fs)) usleep(10000);
    uint64_t rd = sc_audio_frames();
    uint32_t hop = (uint32_t)(o->hop * fs), have = 0;
    float *buf = malloc(sizeof(float) * 8192);
    double t_end = o->seconds > 0 ? o->seconds : 1e30;
    while (!g_stop) {
        uint64_t f = sc_audio_frames();
        if (f - rd > sc_audio_ring_capacity() / 2) { fprintf(stderr, "fell behind, skipping\n"); rd = f; }
        while (f > rd) {
            uint32_t n = (uint32_t)((f - rd) > 8192 ? 8192 : (f - rd));
            if (sc_audio_read(rd, n, buf)) break;
            sc_doppler_push(d, buf, n);
            if (recording) sc_wav_write(&w, buf, n);
            rd += n; have += n;
        }
        if (have >= hop) {
            have = 0;
            sc_dop_frame fr;
            if (sc_doppler_analyze(d, &fr) == 0) print_frame(o, d, &fr, "");
            if (fr.t >= t_end) break;
        }
        usleep(10000);
    }
    sc_audio_tone(0, 0);
    sc_audio_stop();
    if (recording) sc_wav_close(&w);
    free(buf); sc_doppler_destroy(d); sc_audio_shutdown();
    return 0;
}

/* ---------------- two microphones ---------------- */
static int run_wav2(const opts *o)
{
    float *data; uint64_t frames; uint32_t ch, sr;
    if (sc_wav_read(o->wav, &data, &frames, &ch, &sr)) { fprintf(stderr, "cannot read %s\n", o->wav); return 1; }
    if (ch < 2) { fprintf(stderr, "%s is mono; --two needs a stereo recording\n", o->wav); free(data); return 1; }
    sc_doppler *d[2] = { make_detector(o, sr), make_detector(o, sr) };
    if (!d[0] || !d[1]) { free(data); return 1; }
    uint32_t hop = (uint32_t)(o->hop * sr);
    float *buf = malloc(sizeof(float) * hop);
    print_header(o, d[0]);
    int moving[2] = {0, 0}, total = 0;
    for (uint64_t s = 0; s + hop <= frames; s += hop) {
        sc_dop_frame f[2]; int ok = 1;
        for (int k = 0; k < 2; k++) {
            for (uint32_t i = 0; i < hop; i++) buf[i] = data[(s + i) * ch + (k ? o->chB : o->chA) % ch];
            sc_doppler_push(d[k], buf, hop);
            ok &= sc_doppler_analyze(d[k], &f[k]) == 0;
        }
        if (!ok) continue;
        print_frame(o, d[0], &f[0], "A "); print_frame(o, d[1], &f[1], "B ");
        total++; moving[0] += f[0].motion; moving[1] += f[1].motion;
    }
    printf("motion in %d (A) and %d (B) of %d updates\n", moving[0], moving[1], total);
    free(buf); free(data); sc_doppler_destroy(d[0]); sc_doppler_destroy(d[1]);
    return 0;
}

static int run_live2(const opts *o)
{
    if (sc_audio2_init()) { fprintf(stderr, "%s\n", sc_audio2_last_error()); return 1; }
    int capA = find_dev(sc_audio2_capture_count(), sc_audio2_capture_name, o->mic);
    int capB = o->stereo ? SC_AUDIO2_SAME : find_dev(sc_audio2_capture_count(), sc_audio2_capture_name, o->mic2);
    int pb = find_dev(sc_audio2_playback_count(), sc_audio2_playback_name, o->spk);
    if (!o->stereo && capA == capB) {
        fprintf(stderr, "--mic and --mic2 are the same device; use --stereo to take two channels of it\n");
        return 1;
    }
    if (sc_audio2_start(capA, o->chA, capB, o->chB, pb, (uint32_t)o->rate)) { fprintf(stderr, "%s\n", sc_audio2_last_error()); return 1; }
    double fs = sc_audio2_sample_rate();
    const char *na = capA >= 0 ? sc_audio2_capture_name(capA) : "default";
    if (o->stereo) {
        printf("mic A: %s ch %d | mic B: same device ch %d | shared clock | %.0f Hz\n", na, o->chA + 1, o->chB + 1, fs);
        if (sc_audio2_device_channels() < 2)
            printf("WARNING: this device has only %d channel, so B is a copy of A. Use a stereo mic or --mic2.\n",
                   sc_audio2_device_channels());
    } else {
        printf("mic A: %s | mic B: %s | separate clocks | %.0f Hz\n", na, capB >= 0 ? sc_audio2_capture_name(capB) : "default", fs);
    }
    printf("speaker: %s\n", pb >= 0 ? sc_audio2_playback_name(pb) : "default");
    sc_doppler *d[2] = { make_detector(o, fs), make_detector(o, fs) };
    if (!d[0] || !d[1]) { sc_audio2_stop(); return 1; }

    sc_wav w; int recording = 0;
    if (o->rec) {
        char path[128]; time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv);
        snprintf(path, sizeof path, "doppler2-%04d%02d%02d-%02d%02d%02d-f%.0f.wav", tmv.tm_year + 1900,
                 tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec, o->f0);
        if (sc_wav_open(&w, path, (uint32_t)fs, 2) == 0) { recording = 1; printf("recording A+B (stereo) to %s\n", path); }
        else fprintf(stderr, "cannot write %s\n", path);
    }
    sc_audio2_tone(o->f0, o->amp);
    print_header(o, d[0]);

    while (!g_stop && (sc_audio2_frames(0) < (uint64_t)(0.3 * fs) || sc_audio2_frames(1) < (uint64_t)(0.3 * fs))) usleep(10000);
    /* start both at "now": with separate devices this lines them up to within one audio buffer */
    uint64_t rd[2] = { sc_audio2_frames(0), sc_audio2_frames(1) };
    uint32_t hop = (uint32_t)(o->hop * fs), have = 0;
    float *buf[2] = { malloc(sizeof(float) * 8192), malloc(sizeof(float) * 8192) };
    float *st = malloc(sizeof(float) * 2 * 8192);
    double t_end = o->seconds > 0 ? o->seconds : 1e30;
    while (!g_stop) {
        uint64_t f0 = sc_audio2_frames(0) - rd[0], f1 = sc_audio2_frames(1) - rd[1];
        uint64_t avail = f0 < f1 ? f0 : f1;   /* consume both mics in lock-step */
        if (avail > sc_audio2_ring_capacity() / 2) { fprintf(stderr, "fell behind, skipping\n"); rd[0] += avail; rd[1] += avail; avail = 0; }
        while (avail > 0) {
            uint32_t n = (uint32_t)(avail > 8192 ? 8192 : avail);
            if (sc_audio2_read(0, rd[0], n, buf[0]) || sc_audio2_read(1, rd[1], n, buf[1])) break;
            for (int k = 0; k < 2; k++) { sc_doppler_push(d[k], buf[k], n); rd[k] += n; }
            if (recording) { for (uint32_t i = 0; i < n; i++) { st[2 * i] = buf[0][i]; st[2 * i + 1] = buf[1][i]; } sc_wav_write(&w, st, n); }
            avail -= n; have += n;
        }
        if (have >= hop) {
            have = 0;
            sc_dop_frame fr[2];
            if (sc_doppler_analyze(d[0], &fr[0]) == 0 && sc_doppler_analyze(d[1], &fr[1]) == 0) {
                print_frame(o, d[0], &fr[0], "A ");
                print_frame(o, d[1], &fr[1], "B ");
                if (fr[0].t >= t_end) break;
            }
        }
        usleep(10000);
    }
    sc_audio2_tone(0, 0);
    sc_audio2_stop();
    if (recording) sc_wav_close(&w);
    free(buf[0]); free(buf[1]); free(st);
    sc_doppler_destroy(d[0]); sc_doppler_destroy(d[1]); sc_audio2_shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    opts o;
    if (parse(&o, argc, argv)) return 2;
    signal(SIGINT, on_sigint);
    g_csv_two = o.mic2 || o.stereo || o.two;
    csv_open(o.csv);
    int r;
    if (o.list) r = run_list();
    else if (o.synth) r = run_synth(&o);
    else if (o.wav) r = o.two ? run_wav2(&o) : run_wav(&o);
    else if (o.mic2 || o.stereo) r = run_live2(&o);
    else r = run_live(&o);
    if (g_csv) fclose(g_csv);
    return r;
}
