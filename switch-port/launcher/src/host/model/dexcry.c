/* See dexcry.h. The disc is opened for each cry (its own handle: any thread) and closed again. */
#include "dexcry.h"
#include "disc.h"
#include "bytes.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define END_MARK 0xffffffffu

/* DSP-ADPCM: 8-byte frames of a header (predictor, scale) and 14 four-bit samples; yn1, yn2: the two samples before */
static void adpcm(const uint8_t* b, size_t n, int count, const int coef[16], int yn1, int yn2, int16_t* out)
{
    int previous = yn1, before = yn2, o = 0;
    for (size_t frame = 0; o < count && frame < n; frame += 8) {
        const int scale = 1 << (b[frame] & 0x0f), p = (b[frame] >> 4) & 7;
        for (int k = 0; k < 14 && o < count; k++) {
            const size_t at = frame + 1 + (size_t)(k >> 1);
            const int byte = at < n ? b[at] : 0;
            int nibble = k & 1 ? byte & 0x0f : byte >> 4;
            if (nibble >= 8) nibble -= 16;
            const double v = floor(((double)nibble * scale * 2048 + (double)coef[p * 2] * previous + (double)coef[p * 2 + 1] * before + 1024) / 2048);
            const int value = v < -32768 ? -32768 : v > 32767 ? 32767 : (int)v;
            before = previous; previous = value;
            out[o++] = (int16_t)value;
        }
    }
    while (o < count) out[o++] = 0;
}

typedef struct { uint8_t* p; uint32_t n; } Data;
static Data entry(Disc* d, const Fsys* a, const FEntry* e)
{
    Data x = {0, 0};
    if (e) x.p = fsys_data(d, a, e, &x.n);
    return x;
}

/* the species' voice (a sound id) by National number; -1: no such species */
static int voice_of(const Data* rel, size_t offset, size_t size, uint32_t count, size_t voice, int national)
{
    for (uint32_t id = 0; id < count; id++) {
        const size_t at = offset + id * size;
        if ((int)be16_at(rel->p, rel->n, at + 0x12) == national) return (int)be16_at(rel->p, rel->n, at + voice);
    }
    return -1;
}

/* Colosseum: the two cry groups, each with its files in common.fsys (by entry id) and its samples */
static const struct { int group; uint32_t pool, project, sdir; const char* samples; } GROUPS[2] = {
    {4, 0x01b90000, 0x01ba0000, 0x01bc0000, "sound/snd_se_nakigoe.samp"},
    {9, 0x01bd0000, 0x01be0000, 0x01c00000, "sound/snd_se_nakigoe2.samp"}};

/* one group's sound effect to its sample: fx -> macro and key -> the macro's StartSample -> the sample directory */
static int musyx(Disc* d, const Data* project, const Data* pool, const Data* sdir, int group, int fx, const char* samples, int menu, DexCry* out)
{
    int macro = -1, key = 0, fx_volume = 127;
    for (size_t at = 0; at + 0x20 <= project->n && be32(project->p + at) != END_MARK;) {
        if ((int)be16(project->p + at + 4) == group && be16(project->p + at + 6) == 1) {
            const size_t start = be32(project->p + at + 0x1c);
            const uint32_t count = be16_at(project->p, project->n, start);
            for (uint32_t i = 0; i < count; i++) {
                const size_t row = start + 4 + i * 10;
                if (row + 10 > project->n) break;
                /* (FX_TAB: id, macro, max voices, priority, volume, pan, key, voice group) */
                if ((int)be16(project->p + row) == fx) { macro = be16(project->p + row + 2); fx_volume = project->p[row + 6]; key = project->p[row + 8]; }
            }
            break;
        }
        const size_t next = be32(project->p + at);
        if (next <= at) break;
        at = next;
    }
    /* The macro up to its first wait after StartSample, as synthmacros.c runs it (the decomp's src/musyx/runtime): SetKey
     * (0x19) sets the note the sample is played at (the menus' cursor: an octave over the FX table's key; not taken for
     * the cries, which follow pokemon-cries.js); VolumeSelect (0x40) on controller 7 scales the MIDI volume by so many
     * percent (the confirm sound: 50) and ScaleVolume (0x0d) the voice's. */
    int id = -1;
    double volume = fx_volume / 127.0, scale = 1;
    for (size_t at = be32_at(pool->p, pool->n, 0); macro >= 0 && at + 8 <= pool->n && be32(pool->p + at) != END_MARK;) {
        const uint32_t next = be32(pool->p + at);
        if (next < 8) break;
        if ((int)be16(pool->p + at + 4) == macro) {
            for (size_t k = at + 8; k + 8 <= at + next && k + 8 <= pool->n; k += 8) {
                const uint32_t word = be32(pool->p + k), op = word & 0x7f;
                if (op == 0x00 || op == 0x01) break;                                  /* End, Stop */
                if (op == 0x10 && id < 0) id = (int)((word >> 8) & 0xffff);           /* StartSample */
                else if ((op == 0x04 || op == 0x07) && id >= 0) break;               /* a wait: what follows comes later */
                else if (menu && op == 0x19 && id < 0) key = (int)((word >> 8) & 0x7f);
                else if (op == 0x40 && ((word >> 8) & 0xff) == 7) scale = (int16_t)(word >> 16) / 100.0;
                else if (op == 0x0d) volume = volume * ((word >> 8) & 0xff) / 127.0 + ((word >> 16) & 0xff) / 127.0;
            }
            break;
        }
        at += next;
    }
    /* what the DSP is given for that volume: hw_volconv.c's curve (musyx_vol_tab), within 4 % of v^2.2 */
    const double v = volume * scale;
    out->gain = (float)pow(v < 0 ? 0 : v > 1 ? 1 : v, 2.2);
    for (size_t at = 0; id >= 0 && at + 0x20 <= sdir->n && be16(sdir->p + at) != 0xffff; at += 0x20) {
        if ((int)be16(sdir->p + at) != id) continue;
        const uint32_t offset = be32(sdir->p + at + 4), info = be32(sdir->p + at + 12), length = be32(sdir->p + at + 16);
        const size_t extra = be32(sdir->p + at + 28);
        const int count = (int)(length & 0xffffff);
        if ((length >> 24) != 0 || !extra || extra + 0x28 > sdir->n || !count || count > 11025 * 30) return 0;
        const DFile* f = disc_file(d, samples);
        const uint32_t bytes = (uint32_t)((count + 13) / 14) * 8;
        if (!f || offset > f->size || bytes > f->size - offset) return 0;
        uint8_t* raw = malloc(bytes);
        out->pcm = malloc((size_t)count * sizeof *out->pcm);
        if (!raw || !out->pcm || !disc_read(d, raw, f->offset + offset, bytes)) { free(raw); free(out->pcm); out->pcm = NULL; return 0; }
        int coef[16];
        for (int i = 0; i < 16; i++) coef[i] = (int16_t)be16(sdir->p + extra + 8 + i * 2);
        adpcm(raw, bytes, count, coef, 0, 0, out->pcm);
        free(raw);
        out->frames = count;
        out->rate = (int)lround((info & 0xffffff) * pow(2, (key - (int)(info >> 24)) / 12.0));
        return out->rate > 0;
    }
    return 0;
}

static int colosseum(Disc* d, const Fsys* common, const Data* rel, int national, DexCry* out)
{
    const int sound = voice_of(rel, 0x121a04, 0x11c, 413, 0x0e, national);
    const size_t row = 0x13fe08 + (size_t)(sound < 0 ? 0 : sound) * 12;
    if (sound < 0 || sound >= 1236 || row + 12 > rel->n || !(rel->p[row] & 0x80)) return 0;
    for (int g = 0; g < 2; g++) {
        if (GROUPS[g].group != rel->p[row + 1]) continue;
        Data project = entry(d, common, fsys_id(common, GROUPS[g].project)), pool = entry(d, common, fsys_id(common, GROUPS[g].pool)),
             sdir = entry(d, common, fsys_id(common, GROUPS[g].sdir));
        const int ok = project.p && pool.p && sdir.p
            && musyx(d, &project, &pool, &sdir, GROUPS[g].group, (int)be16(rel->p + row + 4), GROUPS[g].samples, 0, out);
        free(project.p); free(pool.p); free(sdir.p);
        return ok;
    }
    return 0;
}

/* an "I_SF" stream, its channels' blocks in turn, mixed to mono */
static int stream(const Data* head, const Data* data, DexCry* out)
{
    if (head->n < 0x80 || memcmp(head->p, "I_SF", 4)) return 0;
    const uint32_t rate = be32(head->p + 8), channels = be32(head->p + 0x14), block = be32(head->p + 0x18);
    uint32_t count = be32(head->p + 0x0c);
    if (!rate || rate > 48000 || !channels || channels > 2 || !block || !count) return 0;
    if (count > 48000 * 10) count = 48000 * 10;
    const uint32_t bytes = (count + 13) / 14 * 8;
    int16_t* ch = malloc((size_t)count * sizeof *ch);
    uint8_t* own = malloc(bytes);
    out->pcm = calloc(count, sizeof *out->pcm);
    for (uint32_t c = 0; ch && own && out->pcm && c < channels; c++) {
        memset(own, 0, bytes);
        for (uint32_t done = 0, index = c; done < bytes; index += channels) {
            const size_t from = (size_t)index * block;
            if (from >= data->n) break;
            uint32_t take = block < bytes - done ? block : bytes - done;
            if (take > data->n - from) take = (uint32_t)(data->n - from);
            memcpy(own + done, data->p + from, take);
            done += take;
        }
        const uint8_t* h = head->p + 0x40 + c * 0x40;
        int coef[16];
        for (int i = 0; i < 16; i++) coef[i] = (int16_t)be16(h + i * 2);
        adpcm(own, bytes, (int)count, coef, (int16_t)be16(h + 0x24), (int16_t)be16(h + 0x26), ch);
        for (uint32_t i = 0; i < count; i++) out->pcm[i] = channels == 1 ? ch[i] : (int16_t)((out->pcm[i] * (int)c + ch[i]) >> (c ? 1 : 0));
    }
    const int ok = ch && own && out->pcm;
    free(ch); free(own);
    if (!ok) { free(out->pcm); out->pcm = NULL; return 0; }
    out->frames = (int)count; out->rate = (int)rate;
    return 1;
}

static int xd(Disc* d, const Data* rel, int national, DexCry* out)
{
    const uint32_t nspecies = be32_at(rel->p, rel->n, 0xa63ac), nsounds = be32_at(rel->p, rel->n, 0xa63cc), nfiles = be32_at(rel->p, rel->n, 0xa63d0);
    if (!nspecies || nspecies > 1024 || !nsounds || nsounds > 8192 || !nfiles || nfiles > 8192) return 0;
    const int sound = voice_of(rel, 0x280f8, 0x124, nspecies, 0x0c, national);
    const size_t row = 0x45ff0 + (size_t)(sound < 0 ? 0 : sound) * 12;
    if (sound < 0 || (uint32_t)sound >= nsounds || row + 12 > rel->n || !(rel->p[row + 2] & 0x40)) return 0;
    const uint32_t file = be16(rel->p + row + 6);
    const size_t at = 0x4a694 + (size_t)file * 12;
    if (file >= nfiles || at + 12 > rel->n) return 0;
    const uint32_t archive = be32(rel->p + at), head_id = be32(rel->p + at + 4), data_id = be32(rel->p + at + 8);
    for (int i = 0; i < d->n; i++) {
        const DFile* f = &d->files[i];
        uint8_t h[16];
        if (strncmp(f->name, "stm_se_nakigoe", 14) || f->size < 0x60 || !disc_read(d, h, f->offset, 16) || memcmp(h, "FSYS", 4) || be32(h + 8) != archive) continue;
        Fsys a;
        if (!fsys_open(d, &a, f->name)) { fsys_close(&a); return 0; }
        const FEntry *he = NULL, *de = NULL;
        for (int k = 0; k < a.n; k++) {
            if (head_id ? a.e[k].id == head_id : a.e[k].type == 0x14) he = &a.e[k];
            if (data_id ? a.e[k].id == data_id : a.e[k].type == 0x15) de = &a.e[k];
        }
        Data head = entry(d, &a, he), data = entry(d, &a, de);
        fsys_close(&a);
        const int ok = head.p && data.p && stream(&head, &data, out);
        free(head.p); free(data.p);
        return ok;
    }
    return 0;
}

int dexcry_disc(const char* iso, int national, DexCry* out, char* why, size_t ws)
{
    memset(out, 0, sizeof *out);
    Disc d;
    if (!disc_open(&d, iso, why, ws)) { disc_close(&d); return 0; }
    Fsys common;
    int ok = 0;
    if (fsys_open(&d, &common, "common.fsys")) {
        Data whole = entry(&d, &common, fsys_named(&common, "common_rel")), rel = {0, 0};
        if (whole.p) {   /* (its data section: pokedex.js relData) */
            const uint32_t at = be32_at(whole.p, whole.n, be32_at(whole.p, whole.n, 0x10) + 4 * 8) & ~1u;
            if (at < whole.n) rel = (Data){ whole.p + at, whole.n - at };
        }
        if (rel.p) ok = !strncmp(d.id, "GXX", 3) ? xd(&d, &rel, national, out) : colosseum(&d, &common, &rel, national, out);
        free(whole.p);
    }
    fsys_close(&common);
    disc_close(&d);
    if (!ok) snprintf(why, ws, "the disc has no cry for it");
    return ok;
}

/* jukebox-effects.js locate, for rows of the general group (Colosseum 6, XD 2: common.fsys snd_se_*): the disc and its
 * tables read once for all of them */
int dexcry_effects(const char* iso, const int* sounds, int n, DexCry* out, char* why, size_t ws)
{
    memset(out, 0, sizeof *out * (size_t)(n > 0 ? n : 0));
    Disc d;
    if (!disc_open(&d, iso, why, ws)) { disc_close(&d); return 0; }
    Fsys common;
    int got = 0;
    if (fsys_open(&d, &common, "common.fsys")) {
        const int is_xd = !strncmp(d.id, "GXX", 3), group = is_xd ? 2 : 6;
        Data whole = entry(&d, &common, fsys_named(&common, "common_rel")), rel = {0, 0};
        if (whole.p) {   /* (its data section: pokedex.js relData) */
            const uint32_t at = be32_at(whole.p, whole.n, be32_at(whole.p, whole.n, 0x10) + 4 * 8) & ~1u;
            if (at < whole.n) rel = (Data){ whole.p + at, whole.n - at };
        }
        Data project = entry(&d, &common, fsys_named(&common, "snd_se_proj")), pool = entry(&d, &common, fsys_named(&common, "snd_se_pool")),
             sdir = entry(&d, &common, fsys_named(&common, "snd_se_sdir"));
        for (int i = 0; i < n && rel.p && project.p && pool.p && sdir.p; i++) {
            const int sound = sounds[i];
            const size_t row = (size_t)(is_xd ? 0x45ff0 : 0x13fe08) + (size_t)(sound > 0 ? sound : 0) * 12;
            if (sound > 0 && sound < 8192 && row + 12 <= rel.n
                && (is_xd ? !(rel.p[row + 2] & 0x40) && rel.p[row] >> 4 == group : (rel.p[row] & 0x80) && rel.p[row + 1] == group)
                && musyx(&d, &project, &pool, &sdir, group, (int)be16(rel.p + row + 4), "sound/snd_se.samp", 1, &out[i])) got++;
            else { free(out[i].pcm); memset(&out[i], 0, sizeof out[i]); }
        }
        free(project.p); free(pool.p); free(sdir.p);
        free(whole.p);
    }
    fsys_close(&common);
    disc_close(&d);
    if (got < n) snprintf(why, ws, "the disc has no such sound");
    return got;
}

int dexcry_effect(const char* iso, int sound, DexCry* out, char* why, size_t ws) { return dexcry_effects(iso, &sound, 1, out, why, ws) == 1; }

/* Kaiser-windowed sinc: RS_ZEROS zero crossings each side, its cutoff (RS_CUT) under the lower rate's Nyquist so the
 * transition band ends there; the kernel tabled at RS_STEPS points per crossing and read between two of them. */
#define RS_ZEROS 24
#define RS_CUT 0.88   /* of the lower Nyquist: the filter has stopped by it */
#define RS_STEPS 256
#define RS_BETA 8.0
#define RS_PI 3.14159265358979323846
static double bessel_i0(double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 30; k++) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
    return sum;
}
int dexcry_resample(DexCry* c, int to)
{
    const float gain = c->gain > 0 && c->gain < 1 ? c->gain : 1;
    if (!c->pcm || c->frames <= 0 || c->rate <= 0 || to <= 0) return 0;
    if (c->rate == to && gain == 1) { c->gain = 1; return 1; }
    const double ratio = (double)c->rate / to;              /* input samples per output sample */
    const double fc = RS_CUT * (ratio > 1 ? 1 / ratio : 1); /* cutoff, in input Nyquists */
    const double reach = RS_ZEROS / fc;                     /* half the kernel's width, in input samples */
    const int n = (int)((long long)c->frames * to / c->rate), tn = RS_ZEROS * RS_STEPS + 2;
    float* table = malloc(sizeof *table * (size_t)tn);
    float* wave = n > 0 ? malloc(sizeof *wave * (size_t)n) : NULL;
    int16_t* out = n > 0 ? malloc(sizeof *out * (size_t)n) : NULL;
    if (!table || !wave || !out) { free(table); free(wave); free(out); return 0; }
    for (int i = 0; i < tn; i++) {   /* the kernel at i / RS_STEPS crossings: sinc times the window, scaled for the cutoff */
        const double x = (double)i / RS_STEPS, r = x / RS_ZEROS;
        const double s = i ? sin(RS_PI * x) / (RS_PI * x) : 1;
        table[i] = r >= 1 ? 0 : (float)(fc * s * bessel_i0(RS_BETA * sqrt(1 - r * r)) / bessel_i0(RS_BETA));
    }
    double peak = 0;
    for (int m = 0; m < n; m++) {
        double sum = 0;
        if (c->rate == to) sum = c->pcm[m];   /* (only the gain to take in) */
        else {
            const double t = m * ratio;
            const int lo = (int)ceil(t - reach), hi = (int)floor(t + reach);
            for (int k = lo < 0 ? 0 : lo; k <= hi && k < c->frames; k++) {
                const double at = fabs(t - k) * fc * RS_STEPS;
                const int j = (int)at;
                if (j + 1 >= tn) continue;
                sum += c->pcm[k] * (table[j] + (table[j + 1] - table[j]) * (float)(at - j));
            }
        }
        wave[m] = (float)(sum * gain);
        if (fabs(wave[m]) > peak) peak = fabs(wave[m]);
    }
    /* A cry already at full scale on the disc (107 of Colosseum's touch it) comes out of the filter a little over it:
     * the whole cry turned down to fit rather than its peaks cut flat. (Bulbasaur's, sample 0x1f1 of group 4, is unlike
     * every other cry: 65 % of its ADPCM frames at the top shift, noise over its envelope. No filter mends that.) */
    const double fit = peak > 32767 ? 32767 / peak : 1;
    for (int m = 0; m < n; m++) out[m] = (int16_t)lrint(wave[m] * fit);
    free(wave);
    free(table);
    free(c->pcm);
    c->pcm = out; c->frames = n; c->rate = to; c->gain = 1;
    return 1;
}
