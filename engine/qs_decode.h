/* Finding QR codes in a camera frame.
 *
 * A thin wrapper over quirc. It takes an 8-bit greyscale image -- the Y plane
 * of the camera's YUV420 output needs no conversion -- and returns every code
 * it could read plus how many it saw, because "saw two, read one" is itself
 * worth telling the user: a sticker half over the original reads exactly so.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "qs_code.h"

#ifdef __cplusplus
extern "C" {
#endif

#define QS_SCAN_MAX 4

typedef struct {
    uint8_t data[QS_RAW_MAX];
    uint16_t len;
    bool truncated;
    int version; /* QR version 1..40, a rough size */
    /* Where it was, in image pixels, so the preview can frame it. */
    int x0, y0, x1, y1;
} QsDecoded;

typedef struct {
    QsDecoded code[QS_SCAN_MAX];
    uint8_t count; /* decoded */
    uint8_t seen; /* distinct codes in the frame, decoded or not (overlapping candidates count once) */
} QsScan;

typedef struct QsDecoder QsDecoder;

QsDecoder* qs_decoder_new(void);
void qs_decoder_free(QsDecoder* d);

/** Scan one greyscale frame. `stride` is bytes per row (>= w). Returns the
 *  number decoded, or -1 if the decoder could not be sized for the frame.
 *  A frame that reads nothing gets one sharpened retry, and successive empty
 *  frames alternate between two sharpenings: a still picture that failed
 *  once may read on a second call. */
int qs_decoder_scan(QsDecoder* d, const uint8_t* gray, int w, int h, int stride, QsScan* out);

#ifdef __cplusplus
}
#endif
