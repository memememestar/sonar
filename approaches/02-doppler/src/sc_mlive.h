/* Live (streaming) multi-speaker, multi-phone Doppler simulator. Plain C11, portable: the same code
   runs natively (dopsim CLI, tests) and in the browser (web-sim/, compiled to WebAssembly).

   Every call to sc_mlive_step() synthesises the next dt seconds of every phone's microphone signal
   (direct sound of each speaker + echo of each person, with arm/leg micro-Doppler and noise), feeds
   it to one CW Doppler detector per (speaker tone, phone) pair, votes, and solves the walker's
   velocity and position over the last track_s seconds, exactly like the offline dopmulti pipeline.
   Phones are assumed already lined up by the clap (offline sync is tested by dopmulti --sim).

   Coordinates: the wall is the line y = 0, our room (phones, speakers) is y < 0, the room behind
   the wall is y > 0. Metres, seconds. */
#ifndef SC_MLIVE_H
#define SC_MLIVE_H
#include "sc_multi.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SC_ML_DEV 4                      /* max speakers, max phones */
#define SC_ML_PAIRS (SC_ML_DEV * SC_ML_DEV)
#define SC_ML_PEOPLE 3

typedef struct {
    double c, fs;
    int nspk, nmic;
    sc_pt spk[SC_ML_DEV]; double f0[SC_ML_DEV];
    sc_pt mic[SC_ML_DEV];
    double static_amp;    /* direct sound of each speaker at each phone (0.15) */
    double target_dbc;    /* echo of a person behind the wall, both paths 2 m, vs static_amp (-45) */
    double own_room_db;   /* a person on OUR side of the wall is this much louder (no wall: +20) */
    double noise_dbfs;    /* microphone + room noise (-70) */
    double limbs;         /* arm/leg echo vs body echo, 0..1 (0.4): spreads the Doppler peak */
    double hop, track_s, detect_db; int min_votes;
    sc_vel_area area;     /* where the solver may put the person (behind the wall) */
    unsigned seed;
} sc_mlive_cfg;

typedef struct {
    double t;
    int npairs, votes, motion, fix_ok;
    sc_vel_fix fix;                      /* solved velocity + position (if fix_ok) */
    double v_pair[SC_ML_PAIRS], snr[SC_ML_PAIRS]; int moving[SC_ML_PAIRS];   /* pair = spk*nmic+mic */
    double v_true[SC_ML_PAIRS];          /* what each pair should read for person 0 */
    sc_pt p_true, v_true_xy;             /* person 0, at the window centre t */
    double speed_min, speed_max;         /* person 0's speed range over the whole detector window */
} sc_mlive_frame;

typedef struct sc_mlive sc_mlive;

/* 2 JBLs (1500 / 1900 Hz) 1.2-1.5 m back from the wall, 2 phones on the wall 2 m apart. */
sc_mlive_cfg sc_mlive_defaults(void);
sc_mlive    *sc_mlive_create(const sc_mlive_cfg *cfg);
void         sc_mlive_destroy(sc_mlive *e);
const sc_mlive_cfg *sc_mlive_config(const sc_mlive *e);

/* Where person i will be at the END of the next step (moves linearly from the last position).
   present = 0 removes the person. A newly present person appears there without a jump. */
void sc_mlive_set_person(sc_mlive *e, int i, sc_pt p, int present);
/* Synthesise and analyse dt more seconds. Writes up to max new frames (one per hop) and returns
   how many. */
int  sc_mlive_step(sc_mlive *e, double dt, sc_mlive_frame *out, int max);
/* Latest Doppler spectrum of a pair, dBFS, nbins from -bb/2 to +bb/2; *mps_per_bin = speed per bin. */
const double *sc_mlive_spectrum(const sc_mlive *e, int pair, int *nbins, double *mps_per_bin);

/* ---- scenario pack ---- */
typedef struct {
    const char *name, *what;
    double seconds;
    double target_dbc, noise_dbfs;       /* 0 = keep default */
} sc_mlive_scen_info;

int  sc_mlive_nscen(void);
const sc_mlive_scen_info *sc_mlive_scen(int id);
void sc_mlive_scen_apply(int id, sc_mlive_cfg *cfg);          /* scenario's wall / noise settings */
/* Position of person i at time t in scenario id; returns 0 if that person isn't in the scene. */
int  sc_mlive_scen_pos(int id, int i, double t, sc_pt *p);

/* ---- score (same numbers in the CLI and the web page) ---- */
typedef struct {
    int moving_frames, detected, still_frames, false_alarms;
    int nhead, npos;
    double head_err[4096], pos_err[4096];
} sc_mlive_score;
void   sc_mlive_score_add(sc_mlive_score *s, const sc_mlive_frame *f);
/* detection % while walking, false alarm % while standing still, median heading error (deg) and
   median position error (m); NAN where there is no data. */
void   sc_mlive_score_get(const sc_mlive_score *s, double *det_pct, double *fa_pct, double *head_deg, double *pos_m);

#ifdef __cplusplus
}
#endif
#endif
