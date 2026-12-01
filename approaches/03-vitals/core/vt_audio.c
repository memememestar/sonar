#include "vt_audio.h"
#include "miniaudio.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RING (1u << 20)               /* ~21 s at 48 kHz */

static ma_context g_ctx;
static int g_ctx_ok;
static ma_device_info *g_cap, *g_pb;
static ma_uint32 g_ncap, g_npb;
static ma_device g_cdev, g_pdev;
static int g_cdev_ok, g_pdev_ok;
static char g_err[256];

static float *g_ring;
static _Atomic uint64_t g_w, g_r, g_drop;

static sc_vitals_params g_p;
static double g_phase[SC_VT_MAX_TONES], g_amp_now;
static _Atomic uint32_t g_amp_bits;

static void set_err(const char *what, ma_result r) { snprintf(g_err, sizeof g_err, "%s: %s", what, ma_result_description(r)); }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

int vt_audio_init(void)
{
    if (g_ctx_ok) return 0;
    ma_result r = ma_context_init(NULL, 0, NULL, &g_ctx);
    if (r != MA_SUCCESS) { set_err("audio init", r); return -1; }
    g_ctx_ok = 1;
    g_ring = calloc(RING, sizeof(float));
    if (!g_ring) { snprintf(g_err, sizeof g_err, "out of memory"); return -1; }
    return vt_audio_refresh();
}

void vt_audio_shutdown(void)
{
    vt_audio_stop();
    if (g_ctx_ok) ma_context_uninit(&g_ctx);
    g_ctx_ok = 0;
    free(g_ring); g_ring = NULL;
}

int vt_audio_refresh(void)
{
    if (!g_ctx_ok) return -1;
    if (ma_context_get_devices(&g_ctx, &g_pb, &g_npb, &g_cap, &g_ncap) != MA_SUCCESS) { g_ncap = g_npb = 0; return -1; }
    return 0;
}

int vt_audio_capture_count(void) { return (int)g_ncap; }
const char *vt_audio_capture_name(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? g_cap[i].name : ""; }
int vt_audio_playback_count(void) { return (int)g_npb; }
const char *vt_audio_playback_name(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? g_pb[i].name : ""; }
int vt_audio_capture_default(void) { for (ma_uint32 i = 0; i < g_ncap; i++) if (g_cap[i].isDefault) return (int)i; return 0; }
int vt_audio_playback_default(void) { for (ma_uint32 i = 0; i < g_npb; i++) if (g_pb[i].isDefault) return (int)i; return 0; }

static void on_capture(ma_device *d, void *out, const void *in, ma_uint32 n)
{
    (void)d; (void)out;
    if (!in) return;
    const float *x = in;
    uint64_t w = atomic_load_explicit(&g_w, memory_order_relaxed);
    uint64_t r = atomic_load_explicit(&g_r, memory_order_acquire);
    for (ma_uint32 i = 0; i < n; i++) {
        if (w - r >= RING) { atomic_fetch_add(&g_drop, 1); continue; }
        g_ring[w & (RING - 1)] = x[i];
        w++;
    }
    atomic_store_explicit(&g_w, w, memory_order_release);
}

static void on_playback(ma_device *d, void *out, const void *in, ma_uint32 n)
{
    (void)in;
    float *y = out;
    const double sr = d->sampleRate, target = bitsf(atomic_load(&g_amp_bits));
    const double step = 1.0 / (0.2 * sr);           /* 0.2 s fade, avoids clicks */
    const int nt = g_p.ntones;
    for (ma_uint32 i = 0; i < n; i++) {
        if (g_amp_now < target) g_amp_now = fmin(target, g_amp_now + step);
        else if (g_amp_now > target) g_amp_now = fmax(target, g_amp_now - step);
        double v = 0, a = g_amp_now / nt;
        for (int k = 0; k < nt; k++) {
            v += a * sin(g_phase[k]);
            g_phase[k] += 2 * M_PI * g_p.tones_hz[k] / sr;
            if (g_phase[k] > 2 * M_PI) g_phase[k] -= 2 * M_PI;
        }
        y[i] = (float)v;
    }
}

int vt_audio_start(int cap, int pb, uint32_t sample_rate, const sc_vitals_params *p, double amp)
{
    if (!g_ctx_ok && vt_audio_init() != 0) return -1;
    vt_audio_stop();
    g_p = *p;
    if (g_p.ntones < 1) g_p.ntones = 1;
    if (g_p.ntones > SC_VT_MAX_TONES) g_p.ntones = SC_VT_MAX_TONES;
    memset(g_phase, 0, sizeof g_phase);
    g_amp_now = 0;
    atomic_store(&g_amp_bits, fbits((float)amp));
    atomic_store(&g_w, 0); atomic_store(&g_r, 0); atomic_store(&g_drop, 0);

    ma_device_config cc = ma_device_config_init(ma_device_type_capture);
    cc.capture.format = ma_format_f32;
    cc.capture.channels = 1;
    cc.capture.pDeviceID = (cap >= 0 && (ma_uint32)cap < g_ncap) ? &g_cap[cap].id : NULL;
    cc.sampleRate = sample_rate;
    cc.dataCallback = on_capture;
    ma_result r = ma_device_init(&g_ctx, &cc, &g_cdev);
    if (r != MA_SUCCESS) { set_err("open microphone", r); return -1; }
    g_cdev_ok = 1;

    ma_device_config pc = ma_device_config_init(ma_device_type_playback);
    pc.playback.format = ma_format_f32;
    pc.playback.channels = 1;
    pc.playback.pDeviceID = (pb >= 0 && (ma_uint32)pb < g_npb) ? &g_pb[pb].id : NULL;
    pc.sampleRate = g_cdev.sampleRate;
    pc.dataCallback = on_playback;
    r = ma_device_init(&g_ctx, &pc, &g_pdev);
    if (r != MA_SUCCESS) { set_err("open speaker", r); vt_audio_stop(); return -1; }
    g_pdev_ok = 1;

    if ((r = ma_device_start(&g_cdev)) != MA_SUCCESS) { set_err("start microphone", r); vt_audio_stop(); return -1; }
    if ((r = ma_device_start(&g_pdev)) != MA_SUCCESS) { set_err("start speaker", r); vt_audio_stop(); return -1; }
    g_err[0] = 0;
    return 0;
}

void vt_audio_set_amp(double amp) { atomic_store(&g_amp_bits, fbits((float)amp)); }

void vt_audio_stop(void)
{
    if (g_pdev_ok) { ma_device_uninit(&g_pdev); g_pdev_ok = 0; }
    if (g_cdev_ok) { ma_device_uninit(&g_cdev); g_cdev_ok = 0; }
}

uint32_t vt_audio_sample_rate(void) { return g_cdev_ok ? g_cdev.sampleRate : 0; }
const char *vt_audio_last_error(void) { return g_err; }
uint64_t vt_audio_dropped(void) { return atomic_load(&g_drop); }

uint32_t vt_audio_read(float *out, uint32_t max)
{
    if (!g_ring) return 0;
    uint64_t w = atomic_load_explicit(&g_w, memory_order_acquire), r = atomic_load_explicit(&g_r, memory_order_relaxed);
    uint32_t n = (uint32_t)((w - r) < max ? (w - r) : max);
    for (uint32_t i = 0; i < n; i++) out[i] = g_ring[(r + i) & (RING - 1)];
    atomic_store_explicit(&g_r, r + n, memory_order_release);
    return n;
}
