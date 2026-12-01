#include "res_audio.h"
#include "miniaudio.h"
#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING_BITS 22                         /* 4M samples, ~87 s at 48 kHz */
#define RING (1u << RING_BITS)

static ma_context g_ctx;
static int g_ctx_ok;
static ma_device_info *g_cap, *g_pb;
static ma_uint32 g_ncap, g_npb;
static ma_device g_cdev, g_pdev;
static int g_cdev_ok, g_pdev_ok;
static char g_err[256];
static float *g_ring;
static _Atomic uint64_t g_frames;
static float *_Atomic g_loop;                /* swapped only while playback is idle-safe, see below */
static _Atomic uint32_t g_loop_len;
static uint32_t g_loop_pos;

static void set_err(const char *what, ma_result r) { snprintf(g_err, sizeof g_err, "%s: %s", what, ma_result_description(r)); }

int res_audio_init(void)
{
    if (g_ctx_ok) return 0;
    ma_result r = ma_context_init(NULL, 0, NULL, &g_ctx);
    if (r != MA_SUCCESS) { set_err("audio init", r); return -1; }
    g_ctx_ok = 1;
    g_ring = calloc(RING, sizeof(float));
    if (!g_ring) { snprintf(g_err, sizeof g_err, "out of memory"); return -1; }
    r = ma_context_get_devices(&g_ctx, &g_pb, &g_npb, &g_cap, &g_ncap);
    if (r != MA_SUCCESS) { set_err("list devices", r); g_ncap = g_npb = 0; return -1; }
    return 0;
}

void res_audio_shutdown(void)
{
    res_audio_stop();
    if (g_ctx_ok) ma_context_uninit(&g_ctx);
    g_ctx_ok = 0;
    free(g_ring); g_ring = NULL;
    free(atomic_load(&g_loop)); atomic_store(&g_loop, NULL);
}

int res_audio_capture_count(void) { return (int)g_ncap; }
const char *res_audio_capture_name(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? g_cap[i].name : ""; }
int res_audio_capture_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_ncap) ? (int)g_cap[i].isDefault : 0; }
int res_audio_playback_count(void) { return (int)g_npb; }
const char *res_audio_playback_name(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? g_pb[i].name : ""; }
int res_audio_playback_is_default(int i) { return (i >= 0 && (ma_uint32)i < g_npb) ? (int)g_pb[i].isDefault : 0; }

static int contains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}
int res_audio_find_capture(const char *s) { for (ma_uint32 i = 0; i < g_ncap; i++) if (contains(g_cap[i].name, s)) return (int)i; return -1; }
int res_audio_find_playback(const char *s) { for (ma_uint32 i = 0; i < g_npb; i++) if (contains(g_pb[i].name, s)) return (int)i; return -1; }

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
    (void)d; (void)in;
    float *y = (float *)out;
    float *loop = atomic_load_explicit(&g_loop, memory_order_acquire);
    uint32_t len = atomic_load(&g_loop_len);
    if (!loop || !len) { memset(y, 0, n * sizeof(float)); return; }
    for (ma_uint32 i = 0; i < n; i++) {
        if (g_loop_pos >= len) g_loop_pos = 0;
        y[i] = loop[g_loop_pos++];
    }
}

int res_audio_start(int cap, int pb, uint32_t sample_rate)
{
    if (!g_ctx_ok && res_audio_init() != 0) return -1;
    res_audio_stop();
    atomic_store(&g_frames, 0);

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
    if (r != MA_SUCCESS) { set_err("open speaker", r); res_audio_stop(); return -1; }
    g_pdev_ok = 1;

    if ((r = ma_device_start(&g_cdev)) != MA_SUCCESS) { set_err("start microphone", r); res_audio_stop(); return -1; }
    if ((r = ma_device_start(&g_pdev)) != MA_SUCCESS) { set_err("start speaker", r); res_audio_stop(); return -1; }
    g_err[0] = 0;
    return 0;
}

void res_audio_stop(void)
{
    if (g_pdev_ok) { ma_device_uninit(&g_pdev); g_pdev_ok = 0; }
    if (g_cdev_ok) { ma_device_uninit(&g_cdev); g_cdev_ok = 0; }
}

uint32_t res_audio_sample_rate(void) { return g_cdev_ok ? g_cdev.sampleRate : 0; }
const char *res_audio_last_error(void) { return g_err; }
uint64_t res_audio_frames(void) { return atomic_load_explicit(&g_frames, memory_order_acquire); }

int res_audio_loop(const float *x, uint32_t n)
{
    /* Set up before the device starts or while stopped: swap pointer, free the old one after the
       callback can no longer see it (the stop/start cycle guarantees that here). */
    float *old = atomic_load(&g_loop);
    atomic_store(&g_loop_len, 0);
    atomic_store(&g_loop, NULL);
    if (g_pdev_ok) ma_device_stop(&g_pdev);
    free(old);
    g_loop_pos = 0;
    if (x && n) {
        float *buf = malloc(n * sizeof(float));
        if (!buf) return -1;
        memcpy(buf, x, n * sizeof(float));
        atomic_store(&g_loop, buf);
        atomic_store(&g_loop_len, n);
    }
    if (g_pdev_ok && ma_device_start(&g_pdev) != MA_SUCCESS) return -1;
    return 0;
}

int res_audio_read(uint64_t start, uint32_t n, float *out)
{
    uint64_t f = res_audio_frames();
    if (!g_ring || start + n > f || f - start > RING - 4096) return -1;
    for (uint32_t i = 0; i < n; i++) out[i] = g_ring[(start + i) & (RING - 1)];
    return 0;
}
