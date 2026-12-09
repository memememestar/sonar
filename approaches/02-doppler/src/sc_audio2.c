#include "sc_audio2.h"
#include "miniaudio.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RING_BITS 21                       /* 2M samples per mic, ~43 s at 48 kHz */
#define RING (1u << RING_BITS)

static ma_context g_ctx;
static int g_ctx_ok;
static ma_device_info *g_cap, *g_pb;
static ma_uint32 g_ncap, g_npb;
static ma_device g_dev[2], g_pdev;         /* g_dev[1] only used with two separate devices */
static int g_dev_ok[2], g_pdev_ok;
static int g_shared, g_chA, g_chB, g_nch;
static char g_err[256];

static float *g_ring[2];
static _Atomic uint64_t g_frames[2];
static _Atomic uint32_t g_tone_freq_bits, g_tone_amp_bits;
static double g_tone_phase;

static void set_err(const char *what, ma_result r) { snprintf(g_err, sizeof g_err, "%s: %s", what, ma_result_description(r)); }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

int sc_audio2_init(void)
{
    if (g_ctx_ok) return 0;
    ma_result r = ma_context_init(NULL, 0, NULL, &g_ctx);
    if (r != MA_SUCCESS) { set_err("audio init", r); return -1; }
    g_ctx_ok = 1;
    g_ring[0] = calloc(RING, sizeof(float));
    g_ring[1] = calloc(RING, sizeof(float));
    if (!g_ring[0] || !g_ring[1]) { snprintf(g_err, sizeof g_err, "out of memory"); return -1; }
    r = ma_context_get_devices(&g_ctx, &g_pb, &g_npb, &g_cap, &g_ncap);
    if (r != MA_SUCCESS) { set_err("list devices", r); g_ncap = g_npb = 0; return -1; }
    return 0;
}

void sc_audio2_shutdown(void)
{
    sc_audio2_stop();
    if (g_ctx_ok) ma_context_uninit(&g_ctx);
    g_ctx_ok = 0;
    for (int k = 0; k < 2; k++) { free(g_ring[k]); g_ring[k] = NULL; }
}

int sc_audio2_capture_count(void) { return (int)g_ncap; }
const char *sc_audio2_capture_name(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? g_cap[i].name : ""; }
int sc_audio2_capture_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? (int)g_cap[i].isDefault : 0; }
int sc_audio2_playback_count(void) { return (int)g_npb; }
const char *sc_audio2_playback_name(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? g_pb[i].name : ""; }
int sc_audio2_playback_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? (int)g_pb[i].isDefault : 0; }

static void push_ring(int k, const float *x, ma_uint32 n, int stride, int ch)
{
    uint64_t f = atomic_load_explicit(&g_frames[k], memory_order_relaxed);
    float *r = g_ring[k];
    for (ma_uint32 i = 0; i < n; i++) r[(f + i) & (RING - 1)] = x[(size_t)i * stride + ch];
    atomic_store_explicit(&g_frames[k], f + n, memory_order_release);
}

static void on_capture(ma_device *d, void *out, const void *in, ma_uint32 n)
{
    (void)out;
    if (!in) return;
    const float *x = (const float *)in;
    if (g_shared) {                        /* one interleaved device: split channels */
        push_ring(0, x, n, g_nch, g_chA);
        push_ring(1, x, n, g_nch, g_chB);
    } else {
        push_ring(d == &g_dev[0] ? 0 : 1, x, n, 1, 0);
    }
}

static void on_playback(ma_device *d, void *out, const void *in, ma_uint32 n)
{
    (void)in;
    float *y = (float *)out;
    const double sr = d->sampleRate;
    float amp = bitsf(atomic_load(&g_tone_amp_bits)), fr = bitsf(atomic_load(&g_tone_freq_bits));
    for (ma_uint32 i = 0; i < n; i++) {
        float v = 0;
        if (amp > 0) {
            v = amp * (float)sin(g_tone_phase);
            g_tone_phase += 2 * M_PI * fr / sr;
            if (g_tone_phase > 2 * M_PI) g_tone_phase -= 2 * M_PI;
        }
        y[i] = v;
    }
}

static int open_capture(int k, int dev, int channels, uint32_t rate)
{
    ma_device_config cc = ma_device_config_init(ma_device_type_capture);
    cc.capture.format = ma_format_f32;
    cc.capture.channels = (ma_uint32)channels;
    cc.capture.pDeviceID = (dev >= 0 && (ma_uint32)dev < g_ncap) ? &g_cap[dev].id : NULL;
    cc.sampleRate = rate;
    cc.dataCallback = on_capture;
    cc.performanceProfile = ma_performance_profile_low_latency;
    ma_result r = ma_device_init(&g_ctx, &cc, &g_dev[k]);
    if (r != MA_SUCCESS) { set_err(k ? "open microphone B" : "open microphone A", r); return -1; }
    g_dev_ok[k] = 1;
    return 0;
}

int sc_audio2_start(int devA, int chA, int devB, int chB, int pb, uint32_t rate)
{
    if (!g_ctx_ok && sc_audio2_init() != 0) return -1;
    sc_audio2_stop();
    atomic_store(&g_frames[0], 0);
    atomic_store(&g_frames[1], 0);
    if (chA < 0) chA = 0;
    if (chB < 0) chB = 1;
    g_shared = (devB == SC_AUDIO2_SAME);
    g_chA = g_shared ? chA : 0;
    g_chB = g_shared ? chB : 0;
    g_nch = g_shared ? (chA > chB ? chA : chB) + 1 : 1;

    if (open_capture(0, devA, g_nch, rate)) return -1;
    g_nch = (int)g_dev[0].capture.channels;
    if (!g_shared && open_capture(1, devB, 1, g_dev[0].sampleRate)) { sc_audio2_stop(); return -1; }

    ma_device_config pc = ma_device_config_init(ma_device_type_playback);
    pc.playback.format = ma_format_f32;
    pc.playback.channels = 1;
    pc.playback.pDeviceID = (pb >= 0 && (ma_uint32)pb < g_npb) ? &g_pb[pb].id : NULL;
    pc.sampleRate = g_dev[0].sampleRate;
    pc.dataCallback = on_playback;
    pc.performanceProfile = ma_performance_profile_low_latency;
    ma_result r = ma_device_init(&g_ctx, &pc, &g_pdev);
    if (r != MA_SUCCESS) { set_err("open speaker", r); sc_audio2_stop(); return -1; }
    g_pdev_ok = 1;

    for (int k = 0; k < 2; k++)
        if (g_dev_ok[k] && (r = ma_device_start(&g_dev[k])) != MA_SUCCESS) { set_err("start microphone", r); sc_audio2_stop(); return -1; }
    if ((r = ma_device_start(&g_pdev)) != MA_SUCCESS) { set_err("start speaker", r); sc_audio2_stop(); return -1; }
    g_err[0] = 0;
    return 0;
}

void sc_audio2_stop(void)
{
    if (g_pdev_ok) { ma_device_uninit(&g_pdev); g_pdev_ok = 0; }
    for (int k = 0; k < 2; k++) if (g_dev_ok[k]) { ma_device_uninit(&g_dev[k]); g_dev_ok[k] = 0; }
    atomic_store(&g_tone_amp_bits, fbits(0));
}

uint32_t sc_audio2_sample_rate(void) { return g_dev_ok[0] ? g_dev[0].sampleRate : 0; }
int sc_audio2_shared_clock(void) { return g_shared; }
int sc_audio2_device_channels(void) { return g_dev_ok[0] ? (int)g_dev[0].capture.internalChannels : 0; }
const char *sc_audio2_last_error(void) { return g_err; }
uint64_t sc_audio2_frames(int k) { return atomic_load_explicit(&g_frames[k & 1], memory_order_acquire); }
uint32_t sc_audio2_ring_capacity(void) { return RING; }

int sc_audio2_read(int k, uint64_t start, uint32_t n, float *out)
{
    k &= 1;
    uint64_t f = sc_audio2_frames(k);
    if (!g_ring[k] || start + n > f || f - start > RING - 4096) return -1;
    for (uint32_t i = 0; i < n; i++) out[i] = g_ring[k][(start + i) & (RING - 1)];
    return 0;
}

void sc_audio2_tone(double freq, double amp)
{
    atomic_store(&g_tone_freq_bits, fbits((float)freq));
    atomic_store(&g_tone_amp_bits, fbits((float)amp));
}
