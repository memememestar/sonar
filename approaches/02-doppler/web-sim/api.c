/* Flat functions for the web page (WebAssembly). One engine at a time. */
#include "sc_mlive.h"
#include <string.h>

#define WX __attribute__((visibility("default")))
#define STRIDE 96
#define MAXF 32

static sc_mlive_cfg cfg;
static sc_mlive *eng;
static sc_mlive_score score;
static sc_mlive_frame fr[MAXF];
static double packed[MAXF * STRIDE], out4[4], pos2[2];

WX void ml_cfg_reset(void) { cfg = sc_mlive_defaults(); }
WX void ml_cfg_dev(int speaker, int i, double x, double y)
{
    if (i < 0 || i >= SC_ML_DEV) return;
    if (speaker) { cfg.spk[i] = (sc_pt){ x, y }; if (i >= cfg.nspk) cfg.nspk = i + 1; }
    else { cfg.mic[i] = (sc_pt){ x, y }; if (i >= cfg.nmic) cfg.nmic = i + 1; }
}
WX void ml_cfg_count(int nspk, int nmic) { cfg.nspk = nspk; cfg.nmic = nmic; }
WX void ml_cfg_tone(int i, double f0) { if (i >= 0 && i < SC_ML_DEV) cfg.f0[i] = f0; }
/* 0 target_dbc, 1 noise_dbfs, 2 limbs, 3 own_room_db, 4 detect_db, 5 track_s */
WX void ml_cfg_num(int key, double v)
{
    switch (key) {
    case 0: cfg.target_dbc = v; break; case 1: cfg.noise_dbfs = v; break; case 2: cfg.limbs = v; break;
    case 3: cfg.own_room_db = v; break; case 4: cfg.detect_db = v; break; case 5: cfg.track_s = v; break;
    }
}
WX double ml_cfg_get(int key)
{
    switch (key) {
    case 0: return cfg.target_dbc; case 1: return cfg.noise_dbfs; case 2: return cfg.limbs;
    case 3: return cfg.own_room_db; case 4: return cfg.detect_db; case 5: return cfg.track_s;
    }
    return 0;
}
WX void ml_cfg_scenario(int id) { sc_mlive_scen_apply(id, &cfg); }
WX int ml_start(void) { sc_mlive_destroy(eng); eng = sc_mlive_create(&cfg); memset(&score, 0, sizeof score); return eng != 0; }
WX void ml_person(int i, double x, double y, int present) { if (eng) sc_mlive_set_person(eng, i, (sc_pt){ x, y }, present); }

/* frame layout: t votes motion fix_ok fx fy fvx fvy ptx pty vtx vty npairs spmin spmax | v_pair[16] snr[16] moving[16] v_true[16] */
WX int ml_step(double dt)
{
    if (!eng) return 0;
    int n = sc_mlive_step(eng, dt, fr, MAXF);
    for (int k = 0; k < n; k++) {
        const sc_mlive_frame *f = &fr[k];
        double *o = packed + k * STRIDE;
        o[0] = f->t; o[1] = f->votes; o[2] = f->motion; o[3] = f->fix_ok;
        o[4] = f->fix.p.x; o[5] = f->fix.p.y; o[6] = f->fix.v.x; o[7] = f->fix.v.y;
        o[8] = f->p_true.x; o[9] = f->p_true.y; o[10] = f->v_true_xy.x; o[11] = f->v_true_xy.y;
        o[12] = f->npairs; o[13] = f->speed_min; o[14] = f->speed_max;
        for (int j = 0; j < SC_ML_PAIRS; j++) {
            o[16 + j] = f->v_pair[j]; o[32 + j] = f->snr[j]; o[48 + j] = f->moving[j]; o[64 + j] = f->v_true[j];
        }
        if (f->t > 1.5) sc_mlive_score_add(&score, f);
    }
    return n;
}
WX double *ml_frames(void) { return packed; }
WX int ml_stride(void) { return STRIDE; }
WX double *ml_score(void) { sc_mlive_score_get(&score, &out4[0], &out4[1], &out4[2], &out4[3]); return out4; }
WX void ml_score_reset(void) { memset(&score, 0, sizeof score); }

static int nb; static double mpb;
WX const double *ml_spectrum(int pair) { return eng ? sc_mlive_spectrum(eng, pair, &nb, &mpb) : 0; }
WX int ml_spec_n(void) { return nb; }
WX double ml_spec_mps(void) { return mpb; }

WX int ml_nscen(void) { return sc_mlive_nscen(); }
WX const char *ml_scen_name(int id) { return sc_mlive_scen(id)->name; }
WX const char *ml_scen_what(int id) { return sc_mlive_scen(id)->what; }
WX double ml_scen_seconds(int id) { return sc_mlive_scen(id)->seconds; }
WX double *ml_scen_pos(int id, int i, double t)
{
    sc_pt p; int on = sc_mlive_scen_pos(id, i, t, &p);
    pos2[0] = on ? p.x : 1e9; pos2[1] = p.y;
    return pos2;
}
