#include "sc_wav.h"
#include <stdlib.h>
#include <string.h>

static void put16(unsigned char *p, uint16_t v) { p[0] = v & 255; p[1] = v >> 8; }
static void put32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 255; }
static uint16_t get16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static void header(unsigned char h[44], uint32_t sr, uint32_t ch, uint64_t frames)
{
    uint32_t bytes = (uint32_t)(frames * ch * 4);
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + bytes); memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16); put16(h + 20, 3); put16(h + 22, (uint16_t)ch); put32(h + 24, sr);
    put32(h + 28, sr * ch * 4); put16(h + 32, (uint16_t)(ch * 4)); put16(h + 34, 32);
    memcpy(h + 36, "data", 4); put32(h + 40, bytes);
}

int sc_wav_open(sc_wav *w, const char *path, uint32_t sr, uint32_t ch)
{
    memset(w, 0, sizeof *w);
    w->fp = fopen(path, "wb");
    if (!w->fp) return -1;
    w->channels = ch; w->sample_rate = sr;
    unsigned char h[44]; header(h, sr, ch, 0);
    return fwrite(h, 1, 44, w->fp) == 44 ? 0 : -1;
}

int sc_wav_write(sc_wav *w, const float *x, uint32_t frames)
{
    if (!w->fp) return -1;
    /* WAV is little-endian; every platform we target (arm64, x86-64) is too */
    size_t n = (size_t)frames * w->channels;
    if (fwrite(x, sizeof(float), n, w->fp) != n) return -1;
    w->frames += frames;
    return 0;
}

int sc_wav_close(sc_wav *w)
{
    if (!w->fp) return -1;
    unsigned char h[44]; header(h, w->sample_rate, w->channels, w->frames);
    int ok = fseek(w->fp, 0, SEEK_SET) == 0 && fwrite(h, 1, 44, w->fp) == 44;
    ok = (fclose(w->fp) == 0) && ok;
    w->fp = NULL;
    return ok ? 0 : -1;
}

int sc_wav_read(const char *path, float **data, uint64_t *frames, uint32_t *channels, uint32_t *sample_rate)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    unsigned char h[12], ck[8];
    if (fread(h, 1, 12, fp) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(fp); return -1; }
    uint16_t fmt = 0, ch = 0, bits = 0; uint32_t sr = 0;
    while (fread(ck, 1, 8, fp) == 8) {
        uint32_t sz = get32(ck + 4);
        if (!memcmp(ck, "fmt ", 4)) {
            unsigned char f[40]; uint32_t rd = sz < 40 ? sz : 40;
            if (fread(f, 1, rd, fp) != rd) break;
            if (sz > rd) fseek(fp, sz - rd, SEEK_CUR);
            fmt = get16(f); ch = get16(f + 2); sr = get32(f + 4); bits = get16(f + 14);
            if (fmt == 0xFFFE && rd >= 26) fmt = get16(f + 24);   /* extensible: subformat */
        } else if (!memcmp(ck, "data", 4)) {
            if (!ch || (!(fmt == 3 && bits == 32) && !(fmt == 1 && bits == 16))) break;
            uint64_t n = sz / (bits / 8);
            float *out = malloc(sizeof(float) * (n ? n : 1));
            if (!out) break;
            if (bits == 32) { if (fread(out, 4, n, fp) != n) { free(out); break; } }
            else for (uint64_t i = 0; i < n; i++) { unsigned char b[2]; if (fread(b, 1, 2, fp) != 2) break; out[i] = (int16_t)get16(b) / 32768.0f; }
            fclose(fp);
            *data = out; *frames = n / ch; *channels = ch; *sample_rate = sr;
            return 0;
        } else fseek(fp, sz + (sz & 1), SEEK_CUR);
    }
    fclose(fp);
    return -1;
}
