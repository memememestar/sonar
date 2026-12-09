/* Tiny math.h for the WebAssembly build of the simulator (no libc there). */
#ifndef WASM_MATH_H
#define WASM_MATH_H
#define NAN (__builtin_nan(""))
#define INFINITY (__builtin_inf())
#define isnan(x) __builtin_isnan(x)
#define isfinite(x) __builtin_isfinite(x)
static inline double sqrt(double x) { return __builtin_sqrt(x); }
static inline double fabs(double x) { return __builtin_fabs(x); }
static inline double floor(double x) { return __builtin_floor(x); }
static inline double ceil(double x) { return __builtin_ceil(x); }
static inline double hypot(double x, double y) { return __builtin_sqrt(x * x + y * y); }
static inline long lround(double x) { return (long)(x < 0 ? x - 0.5 : x + 0.5); }
static inline long long llround(double x) { return (long long)(x < 0 ? x - 0.5 : x + 0.5); }
static inline double round(double x) { return (double)llround(x); }
double sin(double x);
double cos(double x);
double atan2(double y, double x);
double exp(double x);
double log(double x);
double log10(double x);
double pow(double x, double y);
#endif
