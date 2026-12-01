/* Approach #3: micro-motion / vital signs by echo phase tracking. Plain C11, no Qt, no audio.

   Idea: play one or more steady tones. Everything in the room that does not move (the direct
   speaker->mic path, the wall, furniture) adds a constant phasor to the received tone. A breathing
   chest changes its round-trip path by a few mm, which turns its small echo phasor back and forth:
       dphi = 4*pi*dx / lambda
   So we I/Q-demodulate each tone, remove the static part, and look for a slow periodic wobble.

   Pipeline per tone:
     mic -> mix with e^{-j2*pi*f*t} -> boxcar to 100 Hz (z, complex baseband, stored for 120 s)
     analysis on the last window_s seconds, decimated to 10 Hz:
       1. remove clock drift: estimate the common rotation of z and de-rotate
          (Mac speaker + iPhone mic over Continuity run on different clocks)
       2. w = z / baseline(z) - 1, baseline = centred moving average over baseline_s
          (removes the static echoes, keeps only the moving part, relative to the static level)
       3. project w onto its principal axis (PCA) -> real signal s(t) ~ chest displacement.
          If the echo phasor turns a large arc (> 1.2 rad, e.g. 18 kHz tone and 5 mm breathing),
          instead fit a circle to z and use the unwrapped angle around its centre (true phase,
          gives chest motion in mm).
       4. spectrum of s: breathing peak in [br_lo, br_hi], heart peak in [hr_lo, hr_hi]
          (excluding breathing harmonics), SNR = peak power / median power 0.05-4 Hz
     The tone with the best breathing SNR wins.  */
#ifndef SC_VITALS_H
#define SC_VITALS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SC_VT_MAX_TONES 4
#define SC_VT_BB_RATE   100.0  /* stored complex baseband rate, Hz (nominal) */
#define SC_VT_AN_RATE   10.0   /* analysis rate, Hz */

typedef struct {
    int    ntones;
    double tones_hz[SC_VT_MAX_TONES];
    double window_s;     /* analysis window (default 30 s; 20-60 is sensible) */
    double baseline_s;   /* static-removal window (default 12 s) */
    double br_lo, br_hi; /* breathing band, Hz (0.1-0.7 = 6-42 breaths/min) */
    double hr_lo, hr_hi; /* heart band, Hz (0.8-2.0 = 48-120 beats/min) */
    double detect_db;    /* breathing counts as detected above this SNR (default 12 dB) */
} sc_vitals_params;

sc_vitals_params sc_vitals_defaults(void);

#define SC_VT_SPEC_N 256  /* spectrum points returned, 0..SC_VT_SPEC_MAX_HZ */
#define SC_VT_SPEC_MAX_HZ 3.0

typedef struct {
    int    valid;             /* enough data for an estimate */
    double seconds;           /* length of data analysed */
    int    best;              /* index of the tone used */
    /* per tone diagnostics */
    double level_db[SC_VT_MAX_TONES];   /* received tone level, dBFS */
    double mod_db[SC_VT_MAX_TONES];     /* rms of the moving part relative to the static echo, dB */
    double snr_db[SC_VT_MAX_TONES];     /* breathing SNR per tone */
    double drift_ppm[SC_VT_MAX_TONES];  /* speaker/mic clock mismatch seen on the tone */
    int    method[SC_VT_MAX_TONES];     /* 0 = small-arc projection (PCA), 1 = circle fit + unwrapped angle */
    double depth_mm[SC_VT_MAX_TONES];   /* method 1 only: peak-to-peak path change / 2 = chest motion, mm */
    /* results from the best tone */
    int    breathing;         /* 1 = breathing detected (snr >= detect_db) */
    double breath_bpm, breath_snr_db;
    double heart_bpm, heart_snr_db;     /* experimental */
    int    heart_found;       /* heart SNR >= detect_db */
    double phase_mrad;        /* rms phase wobble of the total received tone, milliradians */
    double motion;            /* >1 means large motion in the last 2 s (estimate unreliable) */
    /* traces of the best tone at SC_VT_AN_RATE, oldest first; pointers owned by sc_vitals */
    int    ntrace;
    const float *raw;         /* s(t), normalised to max |s| = 1 */
    const float *breath;      /* s band-passed to the breathing band, same scale */
    const float *heart;       /* s band-passed to the heart band, scaled x4 for display */
    /* power spectrum of s, dB re max, SC_VT_SPEC_N points from 0 to SC_VT_SPEC_MAX_HZ */
    const float *spec;
    /* last iq_n baseband points of the best tone (z / |baseline|), for an I/Q plot */
    int    iq_n;
    const float *iq_re, *iq_im;
} sc_vitals_result;

typedef struct sc_vitals sc_vitals;

sc_vitals *sc_vitals_create(double sample_rate, const sc_vitals_params *p);
void       sc_vitals_destroy(sc_vitals *v);
void       sc_vitals_reset(sc_vitals *v);
/* Feed mono mic samples (any block size). Cheap: a few multiplies per sample and tone. */
void       sc_vitals_push(sc_vitals *v, const float *x, uint32_t n);
double     sc_vitals_seconds(const sc_vitals *v);
/* Analyse the last window_s seconds. Returns 0 and fills *r (r->valid = 0 if < 8 s of data). */
int        sc_vitals_analyze(sc_vitals *v, sc_vitals_result *r);
const sc_vitals_params *sc_vitals_get_params(const sc_vitals *v);

/* Sum of the tones, continuous across calls (phase kept in *phase[SC_VT_MAX_TONES]). amp is the
   total peak amplitude, split equally between tones. Used for playback and the WAV reference. */
void sc_vitals_gen_tones(const sc_vitals_params *p, double sample_rate, double amp,
                         double *phase, float *out, uint32_t n);

/* ---- synthetic scene, for tests, demos and the app's simulator ---- */
typedef struct {
    double sample_rate;
    double direct_amp;     /* speaker->mic leakage + wall echo, linear (e.g. 0.3) */
    double chest_amp;      /* chest echo amplitude, linear (e.g. 0.003 = -40 dB re direct) */
    double range_m;        /* chest distance */
    double breath_hz, breath_mm;   /* e.g. 0.25 Hz (15/min), 5 mm peak */
    double heart_hz, heart_mm;     /* e.g. 1.2 Hz, 0.3 mm peak */
    double noise_rms;      /* white noise at the mic */
    double drift_ppm;      /* mic clock vs speaker clock */
    double c;              /* speed of sound */
    /* state */
    uint64_t n; uint32_t rng;
} sc_vitals_sim;

sc_vitals_sim sc_vitals_sim_defaults(double sample_rate);
/* Mic signal for the scene, given the tones being played (amplitudes as sc_vitals_gen_tones). */
void sc_vitals_sim_run(sc_vitals_sim *s, const sc_vitals_params *p, double amp, float *out, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
