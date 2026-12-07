/* HeartScope core: heart rate from a steady ultrasonic tone reflected off the chest.
   Plain C11, no Qt, no audio. Built on the approach #3 phase tracker (approaches/03-vitals/core).

   Same physics as approach #3 (own demodulator here, at 50 Hz instead of 10 Hz, so the shape of
   each heartbeat pulse is kept), tuned for the heart and for short range (no wall):
     - tones near 18-19 kHz (wavelength ~19 mm), so a 0.2 mm heartbeat movement of the chest
       turns the echo phase by 4*pi*0.2/19 = 0.13 rad, about 12x more than at 1.5 kHz;
     - phone/mic 10-40 cm from the chest, so the chest echo is strong;
     - per tone: I/Q demodulation, clock-drift removal, circle fit -> true echo phase -> chest
       displacement in mm (or a linear proxy when the arc is tiny, e.g. breath held);
     - breathing (fundamental + 5 harmonics) is fitted and subtracted, then the velocity is used;
     - the tone with the clearest heartbeat wins;
     - shorter window (20 s) and a 45-180 /min heart band;
     - heart rate is estimated twice, from the spectrum peak and from the autocorrelation of the
       pulse waveform; they must agree for a "good" reading.
   This is a hackathon prototype, tested only on synthetic signals. Not a medical device. */
#ifndef HB_HEART_H
#define HB_HEART_H
#include <stdint.h>
#include "sc_vitals.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int    ntones;
    double tones_hz[SC_VT_MAX_TONES];  /* default 16000, 16500 (MacBook speakers fade above 16 kHz) */
    double window_s;     /* default 20 s (10-60) */
    double hr_lo, hr_hi; /* heart band, Hz (default 0.75-3.0 = 45-180 /min) */
    double good_db;      /* heart SNR for a "good" reading (default 14 dB; also needs agreement and pulse regularity) */
    double weak_db;      /* below this: no reading (default 10 dB) */
    double agree_bpm;    /* spectrum and autocorrelation must agree within this (default 6 /min) */
} hb_params;

hb_params hb_defaults(void);

enum { HB_NONE = 0, HB_WEAK = 1, HB_GOOD = 2 };

#define HB_RATE      50.0   /* baseband / analysis rate, Hz */
#define HB_MAX_TRACE 3000   /* 60 s at HB_RATE */
#define HB_SPEC_N    256
#define HB_SPEC_MAX_HZ 4.0
typedef struct {
    int    valid;          /* enough data (>= 10 s) */
    double seconds;        /* data analysed */
    int    quality;        /* HB_NONE / HB_WEAK / HB_GOOD */
    double bpm;            /* heart rate, beats/min (0 if quality == HB_NONE) */
    double bpm_spec, bpm_acf;  /* the two independent estimates */
    double snr_db;         /* heart peak vs median spectrum, dB */
    double acf;            /* autocorrelation at the beat period, 0..1 (pulse regularity) */
    int    motion;         /* 1 = patient moved in the last 2 s, reading unreliable */
    double breath_bpm;     /* breathing rate seen at the same time (informative) */
    int    breathing;
    double breath_mm;      /* chest movement from breathing, peak-to-peak mm (phase_mode 1 only) */
    int    phase_mode;     /* 1 = true phase (circle fit), 0 = small-arc linear proxy */
    int    tone;           /* index of the tone used */
    double tone_hz, level_db, drift_ppm;
    /* spectrum of the chest velocity (breathing removed), dB re max, HB_SPEC_N points 0..HB_SPEC_MAX_HZ */
    float  spec[256];
    int    ntrace;         /* pulse trace at HB_RATE (chest velocity, heart band), oldest first, max |x| = 1 */
    float  pulse[HB_MAX_TRACE];
} hb_result;

typedef struct hb hb;
hb  *hb_create(double sample_rate, const hb_params *p);
void hb_destroy(hb *h);
void hb_reset(hb *h);
void hb_push(hb *h, const float *x, uint32_t n);   /* mono mic samples, any block size */
double hb_seconds(const hb *h);
int  hb_analyze(hb *h, hb_result *r);
/* tones as sc_vitals_params, for the tone generator / audio (sc_vitals_gen_tones, vt_audio_start).
   Tones should be multiples of 50 Hz apart. */
sc_vitals_params hb_tone_params(const hb_params *p);

/* ---- synthetic patient for tests and the demo ----
   Chest motion = breathing (sinusoid) + heartbeat as a train of short pulses (not a sinusoid),
   with beat-to-beat jitter. */
typedef struct {
    double sample_rate;
    double direct_amp;    /* speaker->mic leakage + static echoes (e.g. 0.5) */
    double chest_amp;     /* chest echo (e.g. 0.05 = -20 dB, close range) */
    double range_m;       /* mic/speaker to chest, e.g. 0.3 */
    double breath_hz, breath_mm;  /* 0 mm = breath held */
    double heart_bpm, heart_mm;   /* e.g. 72, 0.2 mm peak */
    double jitter;        /* beat-to-beat interval variation, fraction (e.g. 0.03) */
    double noise_rms, drift_ppm, c;
    /* state */
    uint64_t n; uint32_t rng; double next_beat, last_beat;
} hb_sim;
hb_sim hb_sim_defaults(double sample_rate);
void   hb_sim_run(hb_sim *s, const hb_params *p, double amp, float *out, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
