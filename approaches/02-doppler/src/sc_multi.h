/* Multi-phone, multi-speaker CW Doppler ("multistatic") helpers. Plain C11, portable (Android too).

   Idea (Meir's): friends' phones each record a normal WAV, unsynchronised. A clap (or any sharp
   sound) heard by all of them lines the recordings up afterwards; a second clap, or the known tone
   itself, measures each phone's clock drift. Two (or more) speakers play DIFFERENT steady tones.
   Speaker delay (Bluetooth!) does not matter: CW Doppler only looks at frequency.

   Every (speaker, mic) pair is its own Doppler sensor. A person at p moving with velocity v changes
   the bistatic path L = |p - spk| + |p - mic|, and the pair's detector reports
       v_pair = -(dL/dt) / 2 = -v . (u_spk + u_mic) / 2      (u = unit vector from device to person)
   (for speaker == mic this is the usual radial speed). Several pairs at different places give
   several projections of v, so v (direction + speed) and roughly p can be solved for. */
#ifndef SC_MULTI_H
#define SC_MULTI_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { double x, y; } sc_pt;

/* ---- synchronisation ---- */

/* Find sharp broadband onsets (claps, knocks, clicks) in x. Writes up to max onset positions, in
   samples (fractional), to pos; returns how many. Onsets closer than min_gap_s are merged. Steady
   tones below ~3 kHz are ignored (second difference + adaptive threshold). */
int    sc_clap_find(const float *x, uint32_t n, double fs, double *pos, int max, double min_gap_s);

/* Measured frequency of the steady tone near f0 minus f0 (Hz, sub-mHz precision over tens of
   seconds), from the phase slope of the demodulated carrier. A recorder whose clock runs fast by
   e ppm sees the tone lower by f0 * e * 1e-6 Hz. Returns 0 if the tone is not found. */
double sc_tone_offset_hz(const float *x, uint32_t n, double fs, double f0);

/* Resample: out[i] = x(a + b * i) (windowed-sinc interpolation, 0 near/outside the ends). */
void   sc_resample(const float *x, uint32_t n, double a, double b, float *out, uint32_t nout);

/* ---- geometry ---- */

/* The value a (speaker, mic) pair's Doppler detector reports (v_mps, + = path shrinking) for a
   person at p with velocity v. */
double sc_bistatic_speed(sc_pt spk, sc_pt mic, sc_pt p, sc_pt v);

/* One pair's reading. t: when (s). Observations from the last second or two can be solved together:
   the person is assumed to walk in a straight line at constant velocity over that span, and the way
   each pair's reading changes as the angles change is what pins down the position. */
typedef struct { sc_pt spk, mic; double v_meas; double weight; double t; } sc_pair_obs;

typedef struct {
    double xmin, ymin, xmax, ymax;   /* where the person can be (e.g. the room behind the wall) */
    double step;                     /* grid step, m (default 0.1) */
    double prior_w;                  /* weight of "stay near the predicted position", 1/(m/s)^2 per m^2 */
} sc_vel_area;

typedef struct { sc_pt p, v; double rms; int used; } sc_vel_fix;

/* Least-squares velocity (and the position, at the latest observation time, that explains the pairs
   best) from k >= 3 pair observations. If pred is non-NULL the search prefers positions near *pred.
   Returns 0 ok, -1 not enough pairs. */
int    sc_vel_solve(const sc_pair_obs *obs, int k, const sc_vel_area *area, const sc_pt *pred, sc_vel_fix *out);

#ifdef __cplusplus
}
#endif
#endif
