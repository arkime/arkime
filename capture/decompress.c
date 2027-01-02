/* decompress.c  -- Streaming decompression for parsers
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "arkimeconfig.h"
#include "zlib.h"
#ifdef HAVE_ZSTD
#include <zstd.h>
#endif

struct arkime_decompress {
    z_stream        z;
#ifdef HAVE_ZSTD
    ZSTD_DStream   *zstd;
#endif
    uint8_t         type;
    uint8_t         started;
    uint8_t         finished;     // At the end of the compressed data
};

enum {
    ARKIME_DECOMPRESS_GZIP,
    ARKIME_DECOMPRESS_DEFLATE,
    ARKIME_DECOMPRESS_ZSTD
};

/******************************************************************************/
// encoding is an HTTP content coding, returns NULL if it isn't one we can decompress
ArkimeDecompress_t *arkime_decompress_new(const char *encoding, int len)
{
    while (len > 0 && isspace((uint8_t) * encoding)) {
        encoding++;
        len--;
    }
    while (len > 0 && isspace((uint8_t)encoding[len - 1]))
        len--;

    int type;
    if ((len == 4 && strncasecmp(encoding, "gzip", 4) == 0) || (len == 6 && strncasecmp(encoding, "x-gzip", 6) == 0))
        type = ARKIME_DECOMPRESS_GZIP;
    else if (len == 7 && strncasecmp(encoding, "deflate", 7) == 0)
        type = ARKIME_DECOMPRESS_DEFLATE;
#ifdef HAVE_ZSTD
    else if (len == 4 && strncasecmp(encoding, "zstd", 4) == 0)
        type = ARKIME_DECOMPRESS_ZSTD;
#endif
    else
        return NULL;

    ArkimeDecompress_t *d = ARKIME_TYPE_ALLOC0(ArkimeDecompress_t);
    d->type = type;
    return d;
}
/******************************************************************************/
LOCAL gboolean arkime_decompress_start(ArkimeDecompress_t *d, const uint8_t *data, int len)
{
#ifdef HAVE_ZSTD
    if (d->type == ARKIME_DECOMPRESS_ZSTD) {
        // RFC 9659 says 8MB is the biggest window for HTTP
        d->zstd = ZSTD_createDStream();
        return d->zstd != NULL && !ZSTD_isError(ZSTD_DCtx_setParameter(d->zstd, ZSTD_d_windowLogMax, 23));
    }
#endif
    int bits = 15 + 16;
    if (d->type == ARKIME_DECOMPRESS_DEFLATE) {
        // Supposed to have the zlib header, but some servers send raw deflate
        const gboolean header = (data[0] & 0x0f) == 8 && (data[0] >> 4) <= 7 && (len < 2 || (data[0] << 8 | data[1]) % 31 == 0);
        bits = header ? 15 : -15;
    }
    return inflateInit2(&d->z, bits) == Z_OK;
}
/******************************************************************************/
// Calls cb with what was decompressed, which returns FALSE to stop. Returns FALSE
// when stopped or it isn't valid, nothing more should be sent then.
gboolean arkime_decompress_data(ArkimeDecompress_t *d, const uint8_t *data, int len, ArkimeDecompress_cb cb, void *uw)
{
    uint8_t out[16384];

    if (len <= 0)
        return TRUE;

    if (!d->started) {
        if (!arkime_decompress_start(d, data, len))
            return FALSE;
        d->started = 1;
    }

#ifdef HAVE_ZSTD
    if (d->type == ARKIME_DECOMPRESS_ZSTD) {
        ZSTD_inBuffer in = {data, len, 0};
        while (1) {
            ZSTD_outBuffer outb = {out, sizeof(out), 0};
            const size_t r = ZSTD_decompressStream(d->zstd, &outb, &in);
            if (ZSTD_isError(r))
                return FALSE;
            d->finished = r == 0;
            if (outb.pos > 0 && !cb(out, outb.pos, uw))
                return FALSE;
            if (in.pos == in.size && (d->finished || outb.pos < outb.size))
                return TRUE;
        }
    }
#endif

    d->z.next_in = (Bytef *)data;
    d->z.avail_in = len;
    while (1) {
        if (d->finished) {
            // gzip can be several one after another, anything else is junk to skip
            if (d->type != ARKIME_DECOMPRESS_GZIP || d->z.avail_in == 0 || d->z.next_in[0] != 0x1f)
                return TRUE;
            if (inflateReset(&d->z) != Z_OK)
                return FALSE;
            d->finished = 0;
        }

        d->z.next_out = out;
        d->z.avail_out = sizeof(out);
        const int r = inflate(&d->z, Z_NO_FLUSH);
        const int n = sizeof(out) - d->z.avail_out;
        if (n > 0 && !cb(out, n, uw))
            return FALSE;
        if (r == Z_STREAM_END) {
            d->finished = 1;
            continue;
        }
        if (r != Z_OK && r != Z_BUF_ERROR)
            return FALSE;
        if (d->z.avail_out > 0)
            return TRUE;
    }
}
/******************************************************************************/
// Was all of the compressed data seen
gboolean arkime_decompress_finished(const ArkimeDecompress_t *d)
{
    return d->finished;
}
/******************************************************************************/
void arkime_decompress_free(ArkimeDecompress_t *d)
{
    if (!d)
        return;

#ifdef HAVE_ZSTD
    if (d->zstd)
        ZSTD_freeDStream(d->zstd);
#endif
    if (d->started && d->type != ARKIME_DECOMPRESS_ZSTD)
        inflateEnd(&d->z);
    ARKIME_TYPE_FREE(ArkimeDecompress_t, d);
}
