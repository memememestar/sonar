/* dopmulti: CW Doppler with several unsynchronised phones and several speakers (approach 2, multi).

   dopmulti --tone FILE --f0 1500 [--seconds 600]   tone WAV to play on one speaker (e.g. a JBL)
   dopmulti --sim DIR                                synthetic scene: DIR/phone*.wav + DIR/scene.txt
   dopmulti SCENE.txt [--csv FILE] [--hop 0.1] [--detect 15] [--votes N]

   SCENE.txt (metres; x along the wall, y away from us through the wall; the wall is y = 0):
     speaker JBL1   0.5 -0.3  1500         name, x, y, tone Hz
     speaker JBL2   3.5 -0.3  1800
     mic     dana   1.0 -0.2  dana.wav     name, x, y, recording (paths relative to SCENE.txt)
     mic     omer   2.0 -0.2  omer.wav
     area    -0.5 0.3 5 5                  optional: xmin ymin xmax ymax where someone can walk
   Every recording must contain the same clap (ideally one near the start and one near the end).  */
#include "sc_msim.h"
#include "sc_mrun.h"
#include "sc_wav.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir_p(d) _mkdir(d)
#else
#include <sys/stat.h>
#define mkdir_p(d) mkdir(d, 0755)
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void usage(void)
{
    puts("dopmulti: CW Doppler with several phones (synced by a clap) and several speaker tones\n"
         "\n"
         "  dopmulti --tone FILE --f0 HZ [--seconds S]   write a tone WAV to play on a speaker\n"
         "  dopmulti --sim DIR                           write a synthetic 2-speaker, 3-phone scene\n"
         "  dopmulti SCENE.txt [options]                 sync the recordings and track motion\n"
         "\n"
         "  --csv FILE     log every update (per-pair speeds, votes, velocity, position)\n"
         "  --hop S        seconds between updates (default 0.1)\n"
         "  --detect DB    per-pair motion threshold above the noise floor (default 15)\n"
         "  --votes N      pairs that must agree for MOTION (default: half of the pairs)\n"
         "  --track S      solve over the last S seconds at once, assuming a straight walk (1.0)\n"
         "  --prior W      how strongly a track keeps its predicted position (default 0 = off)\n"
         "  --quiet        only print the sync report and the summary\n"
         "\n"
         "Scene file format: see the top of src/dopmulti_cli.c or README-multi.md.");
}

/* ---------- --tone ---------- */
static int make_tone(const char *path, double f0, double seconds)
{
    const uint32_t fs = 48000;
    sc_wav w;
    if (sc_wav_open(&w, path, fs, 1)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    float buf[4800];
    uint64_t N = (uint64_t)(seconds * fs), i = 0;
    double fade = 0.05 * fs;
    while (i < N) {
        uint32_t n = 0;
        for (; n < 4800 && i < N; n++, i++) {
            double g = 0.5;
            if (i < fade) g *= i / fade;
            if (N - i < fade) g *= (N - i) / fade;
            buf[n] = (float)(g * sin(2 * M_PI * f0 * (double)i / fs));
        }
        sc_wav_write(&w, buf, n);
    }
    sc_wav_close(&w);
    printf("wrote %s: %.0f Hz, %.0f s. Play it on one speaker at a moderate volume.\n", path, f0, seconds);
    return 0;
}

/* ---------- --sim ---------- */
static int make_sim(const char *dir)
{
    mkdir_p(dir);
    sc_msim_params p = sc_msim_defaults();
    char path[512];
    snprintf(path, sizeof path, "%s/scene.txt", dir);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return 1; }
    fprintf(f, "# synthetic scene from dopmulti --sim. Metres: x along the wall, y through it (wall at y = 0)\n");
    for (int s = 0; s < p.nspk; s++) fprintf(f, "speaker JBL%d %.2f %.2f %.0f\n", s + 1, p.spk[s].pos.x, p.spk[s].pos.y, p.spk[s].f0);
    for (int m = 0; m < p.nmic; m++) fprintf(f, "mic phone%d %.2f %.2f phone%d.wav\n", m + 1, p.mic[m].pos.x, p.mic[m].pos.y, m + 1);
    fprintf(f, "area -0.5 0.3 5 5\n");
    fclose(f);
    for (int m = 0; m < p.nmic; m++) {
        uint32_t n; float *x = sc_msim_record(&p, m, &n);
        sc_wav w;
        snprintf(path, sizeof path, "%s/phone%d.wav", dir, m + 1);
        if (!x || sc_wav_open(&w, path, (uint32_t)p.mic[m].fs, 1)) { fprintf(stderr, "cannot write %s\n", path); free(x); return 1; }
        sc_wav_write(&w, x, n); sc_wav_close(&w); free(x);
        printf("wrote %s: %.1f kHz, clock %+.0f ppm, started %.1f s late\n", path, p.mic[m].fs / 1000, p.mic[m].ppm, p.mic[m].start_s);
    }
    snprintf(path, sizeof path, "%s/truth.csv", dir);
    f = fopen(path, "w");
    if (f) {
        fprintf(f, "t,x,y,vx,vy\n");
        for (double t = 0; t <= p.seconds; t += 0.1) {
            sc_pt q = sc_msim_pos(&p, t), v = sc_msim_vel(&p, t);
            fprintf(f, "%.2f,%.3f,%.3f,%.3f,%.3f\n", t, q.x, q.y, v.x, v.y);
        }
        fclose(f);
    }
    printf("Script: still 0-4 s at (0, 1.5); walk along the wall to (4, 1.5) by 9 s; away to (4, 4) by 14 s;\n"
           "diagonally back to (1, 2) by 20 s; still. Claps at 2 s and 28 s.\nNow run: dopmulti %s/scene.txt\n", dir);
    return 0;
}

/* ---------- scene ---------- */
typedef struct {
    sc_mrun_in in;
    char spk_name[SC_MRUN_MAX][32], mic_name[SC_MRUN_MAX][32];
    float *data[SC_MRUN_MAX];
} scene;

static int load_scene(const char *path, scene *sc)
{
    memset(sc, 0, sizeof *sc);
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }
    char dir[512] = "";
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *bs = strrchr(path, '\\'); if (bs && (!slash || bs > slash)) slash = bs;
#endif
    if (slash) { size_t l = (size_t)(slash - path + 1); if (l >= sizeof dir) l = sizeof dir - 1; memcpy(dir, path, l); dir[l] = 0; }
    char line[1024]; int ln = 0;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *h = strchr(line, '#'); if (h) *h = 0;
        char kw[32], name[32], file[512]; double x, y, v, w;
        if (sscanf(line, "%31s", kw) != 1) continue;
        if (!strcmp(kw, "speaker") && sscanf(line, "%*s %31s %lf %lf %lf", name, &x, &y, &v) == 4 && sc->in.nspk < SC_MRUN_MAX) {
            int s = sc->in.nspk++;
            strcpy(sc->spk_name[s], name); sc->in.spk[s] = (sc_pt){ x, y }; sc->in.f0[s] = v;
        } else if (!strcmp(kw, "mic") && sscanf(line, "%*s %31s %lf %lf %511s", name, &x, &y, file) == 4 && sc->in.nmic < SC_MRUN_MAX) {
            int m = sc->in.nmic++;
            strcpy(sc->mic_name[m], name); sc->in.mic[m] = (sc_pt){ x, y };
            char full[1100];
            if (file[0] == '/' || !dir[0]) snprintf(full, sizeof full, "%s", file);
            else snprintf(full, sizeof full, "%s%s", dir, file);
            uint64_t frames; uint32_t ch, sr; float *d;
            if (sc_wav_read(full, &d, &frames, &ch, &sr)) {
                fprintf(stderr, "cannot read %s (needs WAV, 16-bit or float; convert with: ffmpeg -i in.m4a out.wav)\n", full);
                fclose(f); return -1;
            }
            if (ch > 1) { for (uint64_t i = 0; i < frames; i++) d[i] = d[i * ch]; }   /* channel 1 */
            sc->data[m] = d; sc->in.x[m] = d; sc->in.n[m] = (uint32_t)frames; sc->in.fs[m] = sr;
        } else if (!strcmp(kw, "area") && sscanf(line, "%*s %lf %lf %lf %lf", &x, &y, &v, &w) == 4) {
            sc->in.has_area = 1;
            sc->in.area = (sc_vel_area){ x, y, v, w, 0.1, 0 };
        } else {
            fprintf(stderr, "%s:%d: cannot parse: %s\n", path, ln, line);
            fclose(f); return -1;
        }
    }
    fclose(f);
    if (!sc->in.nspk || !sc->in.nmic) { fprintf(stderr, "%s: need at least one speaker and one mic line\n", path); return -1; }
    return 0;
}

typedef struct { scene *sc; FILE *csv; int quiet; int frames, motion, fixes; } run_ctx;

static const char *heading(double vx, double vy)
{
    double a = atan2(vy, vx) * 180 / M_PI;   /* 0 = +x along the wall, 90 = away from us */
    if (a > -22.5 && a <= 22.5) return "along wall ->";
    if (a > 22.5 && a <= 67.5) return "away + right";
    if (a > 67.5 && a <= 112.5) return "away from wall";
    if (a > 112.5 && a <= 157.5) return "away + left";
    if (a > 157.5 || a <= -157.5) return "along wall <-";
    if (a > -157.5 && a <= -112.5) return "toward + left";
    if (a > -112.5 && a <= -67.5) return "toward wall";
    return "toward + right";
}

static void on_frame(const sc_mrun_frame *f, void *user)
{
    run_ctx *c = user;
    c->frames++; c->motion += f->motion; c->fixes += f->fix_ok;
    if (!c->quiet) {
        printf("%7.1fs ", f->t);
        for (int k = 0; k < f->npairs; k++) {
            if (f->moving[k]) printf(" %+5.2f", f->v_pair[k]);
            else printf("    . ");
        }
        printf("  %d/%d", f->votes, f->npairs);
        if (f->fix_ok)
            printf("  MOTION %4.2f m/s %-14s at (%4.1f, %4.1f)", hypot(f->fix.v.x, f->fix.v.y), heading(f->fix.v.x, f->fix.v.y),
                   f->fix.p.x, f->fix.p.y);
        else if (f->motion) printf("  MOTION");
        printf("\n");
    }
    if (c->csv) {
        fprintf(c->csv, "%.3f,%d,%d", f->t, f->votes, f->motion);
        for (int k = 0; k < f->npairs; k++) fprintf(c->csv, ",%.4f,%.2f,%d", f->v_pair[k], f->snr[k], f->moving[k]);
        if (f->fix_ok) fprintf(c->csv, ",%.3f,%.3f,%.4f,%.4f,%.4f\n", f->fix.p.x, f->fix.p.y, f->fix.v.x, f->fix.v.y, f->fix.rms);
        else fprintf(c->csv, ",,,,,\n");
    }
}

static int run_scene(const char *path, int argc, char **argv)
{
    scene sc;
    if (load_scene(path, &sc)) return 1;
    run_ctx c = { &sc, NULL, 0, 0, 0, 0 };
    sc.in.hop = 0.1;
    double prior = -1;
    for (int i = 0; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--csv") && v) { c.csv = fopen(v, "w"); if (!c.csv) perror(v); i++; }
        else if (!strcmp(argv[i], "--hop") && v) { sc.in.hop = atof(v); i++; }
        else if (!strcmp(argv[i], "--detect") && v) { sc.in.detect_db = atof(v); i++; }
        else if (!strcmp(argv[i], "--votes") && v) { sc.in.min_votes = atoi(v); i++; }
        else if (!strcmp(argv[i], "--track") && v) { sc.in.track_s = atof(v); i++; }
        else if (!strcmp(argv[i], "--prior") && v) { prior = atof(v); i++; }
        else if (!strcmp(argv[i], "--quiet")) c.quiet = 1;
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (prior >= 0) sc.in.area.prior_w = prior;
    int S = sc.in.nspk, M = sc.in.nmic;
    printf("%d speaker%s, %d phone%s -> %d Doppler pairs\n", S, S > 1 ? "s" : "", M, M > 1 ? "s" : "", S * M);
    sc_mrun_sync sy; char err[256] = "";
    int r = sc_mrun(&sc.in, &sy, NULL, NULL, err, sizeof err);    /* sync report first */
    if (r) { fprintf(stderr, "%s\n", err); return 1; }
    printf("\nSync (phone 1 = %s is the reference):\n", sc.mic_name[0]);
    printf("  phone         rate    claps  1st clap  starts after ref  clock vs ref: claps / tone\n");
    for (int m = 0; m < M; m++) {
        char pc[32] = "   -", pt[32] = "   -";
        if (!isnan(sy.ppm_clap[m])) snprintf(pc, sizeof pc, "%+6.1f ppm", sy.ppm_clap[m]);
        if (!isnan(sy.ppm_tone[m])) snprintf(pt, sizeof pt, "%+6.1f ppm", sy.ppm_tone[m]);
        printf("  %-12s %5.1fk %5d %8.3fs  %+10.4fs        %s / %s\n", sc.mic_name[m], sc.in.fs[m] / 1000, sy.nclaps[m],
               sy.clap_s[m][0], sy.offset_s[m], pc, pt);
    }
    printf("  drift corrected from: %s. Analysing %.1f-%.1f s of %s's recording.\n\n",
           sy.drift_from == 2 ? "first and last clap" :
           sy.drift_from == 3 ? "tone frequencies (the claps disagreed with them: a stray knock, or a phone dropped audio)" : sy.drift_from == 1 ? "tone frequencies (only one clap)" : "nothing (one clap, no tone)",
           sy.t_start, sy.t_end, sc.mic_name[0]);
    if (!c.quiet) {
        printf("   time ");
        for (int s = 0; s < S; s++) for (int m = 0; m < M; m++) {
            printf(" s%dm%d ", s + 1, m + 1);
        }
        printf("  votes  (pair speeds m/s, + = path shrinking; s = speaker, m = phone)\n");
    }
    if (c.csv) {
        fprintf(c.csv, "t,votes,motion");
        for (int s = 0; s < S; s++) for (int m = 0; m < M; m++) fprintf(c.csv, ",v_s%dm%d,snr_s%dm%d,mov_s%dm%d", s + 1, m + 1, s + 1, m + 1, s + 1, m + 1);
        fprintf(c.csv, ",x,y,vx,vy,rms\n");
    }
    sc_mrun(&sc.in, &sy, on_frame, &c, err, sizeof err);
    printf("\nMOTION in %d of %d updates; velocity solved in %d.%s\n", c.motion, c.frames, c.fixes,
           sc.in.has_area ? "" : " (add an 'area' line to the scene to solve for velocity and position)");
    if (c.csv) fclose(c.csv);
    for (int m = 0; m < M; m++) free(sc.data[m]);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) { usage(); return argc < 2 ? 2 : 0; }
    if (!strcmp(argv[1], "--tone")) {
        double f0 = 1500, sec = 600;
        const char *out = argc > 2 ? argv[2] : NULL;
        for (int i = 3; i + 1 < argc; i += 2) {
            if (!strcmp(argv[i], "--f0")) f0 = atof(argv[i + 1]);
            else if (!strcmp(argv[i], "--seconds")) sec = atof(argv[i + 1]);
        }
        if (!out) { usage(); return 2; }
        return make_tone(out, f0, sec);
    }
    if (!strcmp(argv[1], "--sim")) { if (argc < 3) { usage(); return 2; } return make_sim(argv[2]); }
    return run_scene(argv[1], argc - 2, argv + 2);
}
