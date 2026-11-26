#include "sc_audio.h"
#include "miniaudio.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RING_BITS 21                       /* 2M samples, ~43 s at 48 kHz */
#define RING (1u << RING_BITS)
#define PLAY_MAX (48000u * 4u)             /* up to ~4 s of test signal */

static ma_context g_ctx;
static int g_ctx_ok;
static ma_device_info *g_cap, *g_pb;
static ma_uint32 g_ncap, g_npb;
static ma_device g_cdev, g_pdev;
static int g_cdev_ok, g_pdev_ok;
static char g_err[256];

static float *g_ring;
static _Atomic uint64_t g_frames;

static float *g_play;
static uint32_t g_play_len;
static _Atomic uint32_t g_play_pos;
static _Atomic int g_play_state;           /* 0 idle, 1 queued/playing */
static _Atomic uint32_t g_tone_freq_bits, g_tone_amp_bits;
static double g_tone_phase;

static void set_err(const char *what, ma_result r)
{
    snprintf(g_err, sizeof g_err, "%s: %s", what, ma_result_description(r));
}
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

int sc_audio_init(void)
{
    if (g_ctx_ok) return 0;
    ma_result r = ma_context_init(NULL, 0, NULL, &g_ctx);
    if (r != MA_SUCCESS) { set_err("audio init", r); return -1; }
    g_ctx_ok = 1;
    g_ring = calloc(RING, sizeof(float));
    g_play = calloc(PLAY_MAX, sizeof(float));
    if (!g_ring || !g_play) { snprintf(g_err, sizeof g_err, "out of memory"); return -1; }
    return sc_audio_refresh_devices();
}

void sc_audio_shutdown(void)
{
    sc_audio_stop();
    if (g_ctx_ok) ma_context_uninit(&g_ctx);
    g_ctx_ok = 0;
    free(g_ring); g_ring = NULL;
    free(g_play); g_play = NULL;
}

int sc_audio_refresh_devices(void)
{
    if (!g_ctx_ok) return -1;
    ma_result r = ma_context_get_devices(&g_ctx, &g_pb, &g_npb, &g_cap, &g_ncap);
    if (r != MA_SUCCESS) { set_err("list devices", r); g_ncap = g_npb = 0; return -1; }
    return 0;
}

int sc_audio_capture_count(void) { return (int)g_ncap; }
const char *sc_audio_capture_name(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? g_cap[i].name : ""; }
int sc_audio_capture_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? (int)g_cap[i].isDefault : 0; }
int sc_audio_playback_count(void) { return (int)g_npb; }
const char *sc_audio_playback_name(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? g_pb[i].name : ""; }
int sc_audio_playback_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? (int)g_pb[i].isDefault : 0; }

static void on_capture(ma_device *d, void *out, const void *in, ma_uint32 n)
{
    (void)d; (void)out;
    if (!in) return;
    const float *x = (const float *)in;
    uint64_t f = atomic_load_explicit(&g_frames, memory_order_relaxed);
    for (ma_uint32 i = 0; i < n; i++) g_ring[(f + i) & (RING - 1)] = x[i];
    atomic_store_explicit(&g_frames, f + n, memory_order_release);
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
    if (atomic_load_explicit(&g_play_state, memory_order_acquire) == 1) {
        uint32_t p = atomic_load(&g_play_pos);
        for (ma_uint32 i = 0; i < n && p < g_play_len; i++, p++) y[i] += g_play[p];
        atomic_store(&g_play_pos, p);
        if (p >= g_play_len) atomic_store_explicit(&g_play_state, 0, memory_order_release);
    }
}

int sc_audio_start(int cap, int pb, uint32_t sample_rate)
{
    if (!g_ctx_ok && sc_audio_init() != 0) return -1;
    sc_audio_stop();
    atomic_store(&g_frames, 0);
    atomic_store(&g_play_state, 0);

    ma_device_config cc = ma_device_config_init(ma_device_type_capture);
    cc.capture.format = ma_format_f32;
    cc.capture.channels = 1;                         /* downmix to mono */
    cc.capture.pDeviceID = (cap >= 0 && (ma_uint32)cap < g_ncap) ? &g_cap[cap].id : NULL;
    cc.sampleRate = sample_rate;                     /* 0 = native */
    cc.dataCallback = on_capture;
    cc.performanceProfile = ma_performance_profile_low_latency;
    ma_result r = ma_device_init(&g_ctx, &cc, &g_cdev);
    if (r != MA_SUCCESS) { set_err("open microphone", r); return -1; }
    g_cdev_ok = 1;

    ma_device_config pc = ma_device_config_init(ma_device_type_playback);
    pc.playback.format = ma_format_f32;
    pc.playback.channels = 1;                        /* upmixed to all speakers */
    pc.playback.pDeviceID = (pb >= 0 && (ma_uint32)pb < g_npb) ? &g_pb[pb].id : NULL;
    pc.sampleRate = g_cdev.sampleRate;               /* same rate as capture */
    pc.dataCallback = on_playback;
    pc.performanceProfile = ma_performance_profile_low_latency;
    r = ma_device_init(&g_ctx, &pc, &g_pdev);
    if (r != MA_SUCCESS) { set_err("open speaker", r); sc_audio_stop(); return -1; }
    g_pdev_ok = 1;

    if ((r = ma_device_start(&g_cdev)) != MA_SUCCESS) { set_err("start microphone", r); sc_audio_stop(); return -1; }
    if ((r = ma_device_start(&g_pdev)) != MA_SUCCESS) { set_err("start speaker", r); sc_audio_stop(); return -1; }
    g_err[0] = 0;
    return 0;
}

void sc_audio_stop(void)
{
    if (g_pdev_ok) { ma_device_uninit(&g_pdev); g_pdev_ok = 0; }
    if (g_cdev_ok) { ma_device_uninit(&g_cdev); g_cdev_ok = 0; }
    atomic_store(&g_tone_amp_bits, fbits(0));
}

int sc_audio_running(void) { return g_cdev_ok && ma_device_is_started(&g_cdev); }
uint32_t sc_audio_sample_rate(void) { return g_cdev_ok ? g_cdev.sampleRate : 0; }
const char *sc_audio_last_error(void) { return g_err; }
uint64_t sc_audio_frames(void) { return atomic_load_explicit(&g_frames, memory_order_acquire); }
uint32_t sc_audio_ring_capacity(void) { return RING; }

int sc_audio_read(uint64_t start, uint32_t n, float *out)
{
    uint64_t f = sc_audio_frames();
    if (!g_ring || start + n > f || f - start > RING - 4096) return -1;
    for (uint32_t i = 0; i < n; i++) out[i] = g_ring[(start + i) & (RING - 1)];
    return 0;
}

uint64_t sc_audio_play(const float *x, uint32_t n)
{
    if (!g_pdev_ok || atomic_load(&g_play_state) != 0) return SC_NO_FRAME;
    if (n > PLAY_MAX) n = PLAY_MAX;
    memcpy(g_play, x, n * sizeof(float));
    g_play_len = n;
    atomic_store(&g_play_pos, 0);
    uint64_t now = sc_audio_frames();
    atomic_store_explicit(&g_play_state, 1, memory_order_release);
    return now;
}

int sc_audio_play_busy(void) { return atomic_load(&g_play_state) != 0; }

void sc_audio_tone(double freq, double amp)
{
    atomic_store(&g_tone_freq_bits, fbits((float)freq));
    atomic_store(&g_tone_amp_bits, fbits((float)amp));
}
