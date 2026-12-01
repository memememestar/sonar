/* Synthetic CW Doppler scene for tests and demos (no hardware needed).
   Strong static echo (wall + speaker->mic leakage) plus one person whose range follows
   a 4-part script: stand still, walk toward the sensor, walk away, stand still. */
#ifndef SC_DOPSIM_H
#define SC_DOPSIM_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double fs, f0, c;
    double seconds;
    double static_amp;   /* amplitude of the static echo (the "wall"), e.g. 0.3 */
    double target_dbc;   /* person's echo relative to the static echo, e.g. -50 */
    double noise_dbfs;   /* white noise RMS, dBFS, e.g. -80 */
    double speed;        /* walking speed, m/s */
    double range0;       /* starting distance, m */
    unsigned seed;
} sc_dopsim_params;

sc_dopsim_params sc_dopsim_defaults(void);
/* True radial velocity at time t (+ = approaching). */
double sc_dopsim_velocity(const sc_dopsim_params *p, double t);
/* malloc'd mono signal, length in *n */
float *sc_dopsim_make(const sc_dopsim_params *p, uint32_t *n);

#ifdef __cplusplus
}
#endif
#endif
