#include "qs_decode.h"

#include <stdlib.h>
#include <string.h>

#include "quirc.h"

struct QsDecoder {
    struct quirc* q;
    int w, h;
    uint8_t* tmp; /* sharpening scratch, w*h */
    uint8_t* tmp2;
    unsigned retry; /* which sharpening the next empty frame gets */
};

QsDecoder* qs_decoder_new(void) {
    QsDecoder* d = calloc(1, sizeof(*d));
    if(!d) return NULL;
    d->q = quirc_new();
    if(!d->q) {
        free(d);
        return NULL;
    }
    return d;
}

void qs_decoder_free(QsDecoder* d) {
    if(!d) return;
    if(d->q) quirc_destroy(d->q);
    free(d->tmp);
    free(d->tmp2);
    free(d);
}

static void qs_bounds(const struct quirc_code* c, QsDecoded* o) {
    o->x0 = o->x1 = c->corners[0].x;
    o->y0 = o->y1 = c->corners[0].y;
    for(int i = 1; i < 4; i++) {
        if(c->corners[i].x < o->x0) o->x0 = c->corners[i].x;
        if(c->corners[i].x > o->x1) o->x1 = c->corners[i].x;
        if(c->corners[i].y < o->y0) o->y0 = c->corners[i].y;
        if(c->corners[i].y > o->y1) o->y1 = c->corners[i].y;
    }
}

static bool qs_overlap(const QsDecoded* a, const QsDecoded* b) {
    return a->x0 <= b->x1 && b->x0 <= a->x1 && a->y0 <= b->y1 && b->y0 <= a->y1;
}

/* Separable box blur of radius r, src -> dst, via tmp. */
static void qs_box(const uint8_t* src, int stride, uint8_t* tmp, uint8_t* dst, int w, int h, int r) {
    for(int y = 0; y < h; y++) {
        const uint8_t* row = src + (size_t)y * (size_t)stride;
        int sum = 0, cnt = 0;
        for(int x = 0; x <= r && x < w; x++) {
            sum += row[x];
            cnt++;
        }
        for(int x = 0; x < w; x++) {
            tmp[(size_t)y * w + x] = (uint8_t)(sum / cnt);
            int add = x + r + 1, sub = x - r;
            if(add < w) {
                sum += row[add];
                cnt++;
            }
            if(sub >= 0) {
                sum -= row[sub];
                cnt--;
            }
        }
    }
    for(int x = 0; x < w; x++) {
        int sum = 0, cnt = 0;
        for(int y = 0; y <= r && y < h; y++) {
            sum += tmp[(size_t)y * w + x];
            cnt++;
        }
        for(int y = 0; y < h; y++) {
            dst[(size_t)y * w + x] = (uint8_t)(sum / cnt);
            int add = y + r + 1, sub = y - r;
            if(add < h) {
                sum += tmp[(size_t)add * w + x];
                cnt++;
            }
            if(sub >= 0) {
                sum -= tmp[(size_t)sub * w + x];
                cnt--;
            }
        }
    }
}

static int qs_run(QsDecoder* d, const uint8_t* gray, int w, int h, int stride, QsScan* out);

int qs_decoder_scan(QsDecoder* d, const uint8_t* gray, int w, int h, int stride, QsScan* out) {
    if(!out) return -1;
    memset(out, 0, sizeof(*out));
    if(!d || !gray || w <= 0 || h <= 0 || stride < w) return -1;

    if(d->w != w || d->h != h) {
        if(quirc_resize(d->q, w, h) < 0) return -1;
        free(d->tmp);
        free(d->tmp2);
        d->tmp = malloc((size_t)w * (size_t)h);
        d->tmp2 = malloc((size_t)w * (size_t)h);
        if(!d->tmp || !d->tmp2) {
            free(d->tmp);
            free(d->tmp2);
            d->tmp = d->tmp2 = NULL;
            d->w = d->h = 0;
            return -1;
        }
        d->w = w;
        d->h = h;
    }

    int n = qs_run(d, gray, w, h, stride, out);
    if(n != 0) return n;

    /* Nothing read. A fixed-focus lens held close blurs the modules into
     * each other, and an unsharp mask pulls them apart again. No single
     * setting is best: a strong wide one (2x the difference from a radius-2
     * box) suits heavy blur on big modules, a gentle narrow one (1.5x from
     * radius 1) suits small modules, where the wide one smears neighbours
     * together. A retry costs a whole second pass, and while someone aims,
     * nearly every frame is empty -- so empty frames take turns rather than
     * paying for both. The camera runs at 10 fps; both have been tried
     * within 0.2 s. */
    uint8_t seen = out->seen;
    const bool wide = (d->retry++ & 1u) == 0;
    const int radius = wide ? 2 : 1;
    qs_box(gray, stride, d->tmp2, d->tmp, w, h, radius);
    for(int y = 0; y < h; y++) {
        const uint8_t* row = gray + (size_t)y * (size_t)stride;
        uint8_t* o = d->tmp + (size_t)y * w;
        for(int x = 0; x < w; x++) {
            const int diff = row[x] - o[x];
            int v = row[x] + (wide ? 2 * diff : (3 * diff) / 2);
            o[x] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
    n = qs_run(d, d->tmp, w, h, w, out);
    if(out->seen < seen) out->seen = seen;
    return n;
}

static int qs_run(QsDecoder* d, const uint8_t* gray, int w, int h, int stride, QsScan* out) {
    memset(out, 0, sizeof(*out));

    int bw = 0, bh = 0;
    uint8_t* buf = quirc_begin(d->q, &bw, &bh);
    if(!buf || bw != w || bh != h) return -1;
    for(int y = 0; y < h; y++) memcpy(buf + (size_t)y * (size_t)w, gray + (size_t)y * (size_t)stride, (size_t)w);
    quirc_end(d->q);

    int n = quirc_count(d->q);
    if(n < 0) n = 0;

    /* quirc_code and quirc_data are large (a few KB each); keep them off the
     * small stacks LVGL timers run on. */
    struct quirc_code* code = malloc(sizeof(*code));
    struct quirc_data* data = malloc(sizeof(*data));
    if(!code || !data) {
        free(code);
        free(data);
        return 0;
    }

    /* quirc_count() is candidate groupings of finder patterns, not codes:
     * two codes side by side also pair a finder of one with finders of the
     * other, and that phantom "third code" would be counted. Undecoded
     * candidates count only where they do not overlap a decoded code or one
     * already counted, so "more than one code in view" means what it says. */
    QsDecoded ghost[8];
    int ghosts = 0;

    for(int i = 0; i < n && out->count < QS_SCAN_MAX; i++) {
        quirc_extract(d->q, i, code);
        quirc_decode_error_t err = quirc_decode(code, data);
        if(err == QUIRC_ERROR_DATA_ECC) {
            /* Mirrored: a code seen through glass or printed reversed. */
            quirc_flip(code);
            err = quirc_decode(code, data);
        }
        if(err != QUIRC_SUCCESS) {
            if(ghosts < (int)(sizeof(ghost) / sizeof(ghost[0]))) qs_bounds(code, &ghost[ghosts++]);
            continue;
        }

        /* Two finder groups can resolve to the same code; keep one. */
        bool dup = false;
        for(uint8_t k = 0; k < out->count; k++) {
            if(out->code[k].len == (uint16_t)data->payload_len &&
               memcmp(out->code[k].data, data->payload, (size_t)data->payload_len) == 0)
                dup = true;
        }
        if(dup) continue;

        QsDecoded* o = &out->code[out->count++];
        size_t len = (size_t)data->payload_len;
        if(len > sizeof(o->data)) {
            len = sizeof(o->data);
            o->truncated = true;
        }
        memcpy(o->data, data->payload, len);
        o->len = (uint16_t)len;
        o->version = data->version;
        qs_bounds(code, o);
    }
    free(code);
    free(data);

    int seen = out->count;
    for(int g = 0; g < ghosts; g++) {
        bool alone = true;
        for(uint8_t k = 0; k < out->count && alone; k++) alone = !qs_overlap(&ghost[g], &out->code[k]);
        for(int e = 0; e < g && alone; e++) alone = !(ghost[e].len == 1 && qs_overlap(&ghost[g], &ghost[e]));
        if(alone) {
            ghost[g].len = 1; /* marks it counted */
            seen++;
        } else {
            ghost[g].len = 0;
        }
    }
    out->seen = (uint8_t)(seen > 255 ? 255 : seen);
    return out->count;
}
