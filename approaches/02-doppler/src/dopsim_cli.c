/* dopsim: run the live multi-phone Doppler simulator on the scenario pack, without a window.
   Same engine as the web page (web-sim/). */
#include "sc_mlive.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    printf("usage: dopsim [--all] [--scenario N] [--csv out.csv] [--list]\n"
           "  --list          list the scenarios\n"
           "  --all           run every scenario and print a score table (default)\n"
           "  --scenario N    run one scenario (number from --list)\n"
           "  --csv FILE      with --scenario: write every 0.1 s update (truth + estimate)\n"
           "  --dbc X         echo level behind the wall, dBc (default -45)\n"
           "  --noise X       microphone noise, dBFS (default -70)\n");
}

static void run(int id, const sc_mlive_cfg *base, FILE *csv, double *r)
{
    sc_mlive_cfg c = *base;
    sc_mlive_scen_apply(id, &c);
    sc_mlive *e = sc_mlive_create(&c);
    if (!e) { fprintf(stderr, "bad config\n"); exit(1); }
    static sc_mlive_score sc;
    memset(&sc, 0, sizeof sc);
    double dt = 0.02, T = sc_mlive_scen(id)->seconds;
    sc_mlive_frame fr[8];
    if (csv) fprintf(csv, "t,votes,motion,fix_ok,x,y,vx,vy,x_true,y_true,vx_true,vy_true\n");
    for (double t = 0; t < T; t += dt) {
        for (int i = 0; i < SC_ML_PEOPLE; i++) {
            sc_pt p; int on = sc_mlive_scen_pos(id, i, t + dt, &p);
            sc_mlive_set_person(e, i, p, on);
        }
        int n = sc_mlive_step(e, dt, fr, 8);
        for (int k = 0; k < n; k++) {
            if (fr[k].t > 1.5) sc_mlive_score_add(&sc, &fr[k]);      /* detectors need ~1.3 s to fill */
            if (csv) fprintf(csv, "%.2f,%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", fr[k].t, fr[k].votes,
                             fr[k].motion, fr[k].fix_ok, fr[k].fix.p.x, fr[k].fix.p.y, fr[k].fix.v.x, fr[k].fix.v.y,
                             fr[k].p_true.x, fr[k].p_true.y, fr[k].v_true_xy.x, fr[k].v_true_xy.y);
        }
    }
    sc_mlive_score_get(&sc, &r[0], &r[1], &r[2], &r[3]);
    sc_mlive_destroy(e);
}

static void cell(double v, const char *fmt)
{
    if (isnan(v)) printf("%8s", "-"); else printf(fmt, v);
}

int main(int argc, char **argv)
{
    int one = -1; const char *csvp = NULL;
    sc_mlive_cfg c = sc_mlive_defaults();
    for (int i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--list")) {
            for (int k = 0; k < sc_mlive_nscen(); k++) printf("%2d  %-22s %s\n", k, sc_mlive_scen(k)->name, sc_mlive_scen(k)->what);
            return 0;
        } else if (!strcmp(argv[i], "--all")) one = -1;
        else if (!strcmp(argv[i], "--scenario") && v) { one = atoi(v); i++; }
        else if (!strcmp(argv[i], "--csv") && v) { csvp = v; i++; }
        else if (!strcmp(argv[i], "--dbc") && v) { c.target_dbc = atof(v); i++; }
        else if (!strcmp(argv[i], "--noise") && v) { c.noise_dbfs = atof(v); i++; }
        else { usage(); return strcmp(argv[i], "-h") && strcmp(argv[i], "--help") ? 2 : 0; }
    }
    if (one >= sc_mlive_nscen()) { fprintf(stderr, "no scenario %d (see --list)\n", one); return 2; }
    FILE *csv = NULL;
    if (csvp && one >= 0 && !(csv = fopen(csvp, "w"))) { perror(csvp); return 1; }
    printf("%-2s  %-22s %8s %8s %8s %8s\n", "#", "scenario", "detect%", "false%", "head", "pos");
    for (int k = 0; k < sc_mlive_nscen(); k++) {
        if (one >= 0 && k != one) continue;
        double r[4];
        run(k, &c, csv, r);
        printf("%2d  %-22s", k, sc_mlive_scen(k)->name);
        cell(r[0], "%7.0f%%"); cell(r[1], "%7.0f%%"); cell(r[2], "%7.0f\xc2\xb0"); cell(r[3], "%6.2f m");
        printf("\n");
    }
    printf("detect%% = updates calling MOTION while someone walks; false%% = MOTION while everyone behind the\n"
           "wall stands still; head = median direction error; pos = median position error (window centre).\n");
    if (csv) fclose(csv);
    return 0;
}
