/* Approach 1: room resonance presence detection (40-100 Hz). Plain C11, no audio I/O here.

   The speaker plays a periodic multisine: one sine on every 2nd FFT bin between fmin and fmax,
   with Schroeder phases (low crest factor), repeating every N samples. In steady state every
   N-sample window of the microphone is one full period, so an FFT of it gives the room's response
   |H(f)| exactly on those bins, with no window and no leakage. The bins between the tones carry
   no signal and give the noise floor.

   A baseline of readings taken in the empty room gives a mean and spread per frequency. Each new
   reading is compared against it (z-score averaged over all bins); a person who enters changes the
   room modes and pushes the score up. */
#ifndef RES_CORE_H
#define RES_CORE_H
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double fmin, fmax;     /* band, Hz (default 40-100) */
    int    nfft_log2;      /* period N = 2^nfft_log2 samples (default 16: 65536 = 1.37 s at 48 kHz) */
    double amp;            /* peak amplitude of the probe signal, 0..1 (default 0.5) */
    int    avg_periods;    /* periods averaged per reading (default 2) */
    int    every;          /* excite every n-th bin; the bins in between measure noise (default 2) */
} res_params;

res_params res_defaults(void);

/* ---------------- probe: signal generator + analyser ---------------- */
typedef struct res_probe res_probe;

res_probe   *res_probe_create(const res_params *p, uint32_t sample_rate);
void         res_probe_destroy(res_probe *r);
uint32_t     res_probe_period(const res_probe *r);       /* N samples */
const float *res_probe_signal(const res_probe *r);       /* one period, N samples, loop it */
int          res_probe_bins(const res_probe *r);         /* number of excited frequencies */
double       res_probe_freq(const res_probe *r, int i);  /* Hz of excited bin i */
double       res_probe_seconds_per_reading(const res_probe *r);

typedef struct {
    double *level_db;  /* res_probe_bins() values: mic level at each probe frequency, dBFS */
    double  noise_db;  /* mean level of the empty bins in the band */
    double  snr_db;    /* mean signal level - noise_db */
    double  mean_db;   /* mean of level_db */
} res_reading;

/* Feed exactly one period (N samples). Returns 1 and fills *out (level_db points into the probe,
   valid until the next completed reading) when avg_periods periods have been averaged, else 0. */
int  res_probe_feed(res_probe *r, const float *period, res_reading *out);
void res_probe_reset(res_probe *r);

/* ---------------- detector: empty-room baseline + comparison ---------------- */
typedef struct res_detector res_detector;

typedef struct {
    double rms_db;     /* RMS change vs baseline over all bins, dB */
    double z;          /* RMS of change / baseline spread per bin (about 1 when nothing changed) */
    double threshold;  /* z above which a reading counts as "changed" */
    int    changed;    /* this reading is above threshold */
    int    present;    /* debounced state: 1 = presence detected */
    int    worst_bin;  /* bin with the largest |z| */
} res_score;

/* normalize = 1 removes the mean dB change across the band from each reading, so a change in
   speaker volume or mic gain does not look like a person. */
res_detector *res_detector_create(int bins, int normalize);
void          res_detector_destroy(res_detector *d);
void          res_detector_add_baseline(res_detector *d, const double *level_db);
int           res_detector_baseline_count(const res_detector *d);
/* Compute mean/spread/threshold from the baseline readings (needs >= 3). z_min: lowest threshold
   allowed; threshold_override > 0 forces a value. Returns 0 on success. */
int           res_detector_finish_baseline(res_detector *d, double z_min, double threshold_override);
double        res_detector_threshold(const res_detector *d);
/* Compare one reading. delta_db (may be NULL) receives the per-bin change after normalisation. */
res_score     res_detector_score(res_detector *d, const double *level_db, double *delta_db);
/* Slowly track drift while the room is judged empty: mu += rate * (x - mu). 0 = off (default). */
void          res_detector_set_adapt(res_detector *d, double rate);
const double *res_detector_mean(const res_detector *d);
const double *res_detector_spread(const res_detector *d);

/* Baseline file (text). Saves params, frequencies, mean, spread, threshold. */
int           res_detector_save(const res_detector *d, const res_probe *r, const char *path);
/* Loads a baseline; checks that its frequencies match the probe. Returns NULL on error. */
res_detector *res_detector_load(const char *path, const res_probe *r, int normalize);

/* ---------------- simulated room (for tests and demos without hardware) ---------------- */
typedef struct res_room res_room;

/* A room with a handful of resonant modes (parallel 2nd-order resonators) plus a direct path and
   white noise at noise_rms. */
res_room *res_room_create(uint32_t sample_rate, double noise_rms, unsigned seed);
void      res_room_destroy(res_room *m);
/* Person present: every mode frequency is scaled by (1 + shift) and its Q by q_scale. */
void      res_room_set_person(res_room *m, double shift, double q_scale);
void      res_room_process(res_room *m, const float *in, float *out, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
