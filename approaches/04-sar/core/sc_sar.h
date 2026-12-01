/* Acoustic SAR: delay-and-sum backprojection of range profiles taken at known positions
   along a straight line. Plain C11.

   Coordinates (metres): the sensor moves along the x axis (y = 0). y points away from the
   sensor, towards the wall and whatever is behind it. At scan position x_k the speaker is at
   (x_k + spk_dx, spk_dy) and the mic at (x_k + mic_dx, mic_dy). Profiles must be aligned so
   the direct speaker->mic arrival is at t = 0 (sc_vna_align). */
#ifndef SC_SAR_H
#define SC_SAR_H
#include "sc_vna.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double c;                       /* speed of sound, m/s */
    double spk_dx, spk_dy;          /* speaker offset from the scan position, m */
    double mic_dx, mic_dy;          /* mic offset from the scan position, m */
    double extra_delay_s;           /* constant extra delay to subtract (e.g. wall), s */
    double x0, x1, y0, y1, res;     /* image grid, m */
    int    rcomp;                   /* 1: multiply by Rs*Rm (spreading loss compensation) */
} sc_sar_params;

typedef struct {
    int     nx, ny;
    double  x0, y0, res;
    double *re, *im;                /* ny rows of nx pixels, row 0 = y0 */
} sc_sar_image;

sc_sar_params sc_sar_defaults(void);
/* Round-trip delay (relative to the direct path) for a point at (x, y) seen from position xk. */
double sc_sar_delay(const sc_sar_params *p, double xk, double x, double y);
int  sc_sar_backproject(const sc_sar_params *p, int npos, const double *xpos,
                        const sc_profile *prof, sc_sar_image *img);
void sc_sar_image_free(sc_sar_image *img);
/* Pixel of maximum |I|; returns its value. */
double sc_sar_image_peak(const sc_sar_image *img, double *x, double *y);

/* Write a magnitude image as a 24-bit BMP (y increases upwards), dB scale with the given dynamic
   range, colour map from black through purple and orange to yellow. width/height = nx/ny * scale. */
int  sc_write_bmp_db(const char *path, const double *mag, int nx, int ny, double range_db, int scale);

#ifdef __cplusplus
}
#endif
#endif
