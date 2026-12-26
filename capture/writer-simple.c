/******************************************************************************/
/* writer-simple.c  -- Simple Writer
 *
 * This writer just creates a file per packet thread and queues buffers
 * to be written to disk in a single output thread.
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define _FILE_OFFSET_BITS 64
#include "arkime.h"
#include "arkimeconfig.h"
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <zlib.h>
#ifdef HAVE_ZSTD
#include <zstd.h>
#endif
#include <math.h>
#include "openssl/rand.h"
#include "openssl/evp.h"

#ifndef O_NOATIME
#define O_NOATIME 0
#endif

typedef enum {
    ARKIME_COMPRESSION_NONE,
    ARKIME_COMPRESSION_GZIP,
    ARKIME_COMPRESSION_ZSTD
} ArkimeCompressionMode;

extern ArkimeConfig_t        config;
LOCAL  gboolean              localPcapIndex;
LOCAL  ArkimeCompressionMode compressionMode = ARKIME_COMPRESSION_NONE;
LOCAL  gboolean              simpleShortHeader;
LOCAL  int                   simpleGzipLevel;
LOCAL  int                   simpleZstdLevel;
LOCAL  int                   simpleFreeOutputBuffers;

// mmap output buffer size: pcapWriteSize plus room for one worst-case record
// written past the flush threshold: a max packet body (ARKIME_PACKET_MAX_LEN)
// plus its record header. pcapng EPB framing (28 byte header + up to 3 pad + 4
// trailing length) is the largest, so reserve 64 bytes of headroom.
#define ARKIME_SIMPLE_BUFSIZE (config.pcapWriteSize + ARKIME_PACKET_MAX_LEN + 64)

// Information about the current file being written to, all items that are constant per file should be here
typedef struct arkimesimplefile {
    struct arkimesimplefile *sfile_next, *sfile_prev;
    EVP_CIPHER_CTX      *cipher_ctx;
    uint64_t             pos;
    uint64_t             blockStart;
    uint64_t             packetBytesWritten;
    struct timeval       lastPacketTime;
    uint32_t             packets;
    uint32_t             posInBlock;
    uint32_t             id;
    uint32_t             sessionsStarted;
    uint32_t             sessionsPresent;
    int                  fd;
    char                *name;
    uint8_t              dek[256];
    z_stream             z_strm;
    uint8_t              thread;
    uint8_t              pcapng;
    uint8_t              kind;
    uint32_t             firstPacket;
#ifdef HAVE_ZSTD
    ZSTD_CStream        *zstd_strm;
    ZSTD_outBuffer       zstd_out;
    ZSTD_inBuffer        zstd_in;
    uint64_t             zstd_completedBlockStart;
#endif
} ArkimeSimpleFile_t;

// Information about the current buffer being written to, there can be multiple buffers per file
// NOTE this points to the file structure, kind of backwards
typedef struct arkimesimple {
    struct arkimesimple *simple_next, *simple_prev;
    uint8_t             *buf;     // mmap buffer, ARKIME_SIMPLE_BUFSIZE bytes
    ArkimeSimpleFile_t  *file;
    uint32_t             bufpos;  // Where in buf we are writing to
    uint8_t              closing; // This is the last block, close file when done
} ArkimeSimple_t;

typedef struct {
    struct arkimesimple *simple_next, *simple_prev;
    int                  simple_count;
    ARKIME_LOCK_EXTERN(lock);
} ArkimeSimpleHead_t;

LOCAL  ArkimeSimpleHead_t simpleQ;
LOCAL  ARKIME_LOCK_DEFINE(simpleQ);
LOCAL  ARKIME_COND_DEFINE(simpleQ);

typedef struct {
    struct arkimesimplefile *sfile_next, *sfile_prev;
    int                      sfile_count;
} ArkimeSimpleFileHead_t;

// Every pcap file currently open, so the empty ones can be removed if a write fails
LOCAL  ArkimeSimpleFileHead_t openFiles;
LOCAL  ARKIME_LOCK_DEFINE(openFiles);

enum ArkimeSimpleMode { ARKIME_SIMPLE_NORMAL, ARKIME_SIMPLE_XOR2048, ARKIME_SIMPLE_AES256CTR};

#define INDEX_FILES_CACHE_SIZE (ARKIME_MAX_PACKET_THREADS-1)

// Per write thread we keep a separate open output file for each output "kind":
// one classic pcap file per supported DLT index (a classic pcap header carries a
// single global link type, so different DLTs can't share a file) plus one shared
// pcapng file (whose Interface Description Blocks carry every DLT). This keeps a
// mixed --copy of classic + pcapng inputs (or inputs with differing DLTs) from
// being interleaved into one file under the wrong link type.
#define ARKIME_SIMPLE_PCAPNG_KIND ARKIME_DLT_MAX
#define ARKIME_SIMPLE_NUM_KINDS   (ARKIME_DLT_MAX + 1)

typedef struct {
    ArkimeSimple_t *currentInfo[ARKIME_SIMPLE_NUM_KINDS];
    struct timeval  lastSave;
    struct timeval  fileAge[ARKIME_SIMPLE_NUM_KINDS];

    struct {
        int64_t  fileNum;
        FILE    *fp;
    } indexFiles[INDEX_FILES_CACHE_SIZE];
} ARKIME_CACHE_ALIGN SimpleThreadData_t;

LOCAL SimpleThreadData_t simpleThreadData[ARKIME_MAX_PACKET_THREADS];

LOCAL ArkimeSimpleHead_t     freeList;
ARKIME_LOCK_DEFINE(freeList);
LOCAL uint32_t               pageSize;
LOCAL enum ArkimeSimpleMode  simpleMode;
LOCAL int                    simpleMaxQ;
LOCAL const EVP_CIPHER      *cipher;
LOCAL int                    openOptions;

/*
 * Compression design inspired by Philip Gladstone and others.
 * A compressed file is made up of compressed blocks.
 * You can only start reading a compressed file at the beginning of a block.
 * Blocks are variable sized, with the max UNCOMPRESSED data per block
 * controlled by simpleCompressionBlockSize.
 * uncompressedBits is calculated so it can hold simpleCompressionBlockSize.
 * The file pos for each packet is made of two parts
 *   X the location in the file of the start of the compressed block, which
 *   is shifted uncompressedBits
 *   Y the location inside the uncompressed block of the packet start
 * A larger simpleCompressionBlockSize leads to better compression but slower read time.
 */
LOCAL int      uncompressedBits;    // Number of bits used in filepos to store location in block
LOCAL uint32_t simpleCompressionBlockSize; // Max data that we try and compress, can be represented by uncompressedBits

/******************************************************************************/
LOCAL uint32_t writer_simple_queue_length()
{
    return DLL_COUNT(simple_, &simpleQ);
}
/******************************************************************************/
/*
 * Get a new buffer structure, and copy the old file pointer if needed
 */
LOCAL ArkimeSimple_t *writer_simple_alloc(ArkimeSimple_t *previous)
{
    ArkimeSimple_t *info;

    ARKIME_LOCK(freeList);
    DLL_POP_HEAD(simple_, &freeList, info);
    ARKIME_UNLOCK(freeList);

    if (!info) {
        // Freelist empty, allocate new
        info = ARKIME_TYPE_ALLOC0(ArkimeSimple_t);
        info->buf = mmap(0, ARKIME_SIMPLE_BUFSIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
        if (unlikely(info->buf == MAP_FAILED)) {
            LOGEXIT("ERROR - MMap failure in writer_simple_alloc, %d: %s", errno, strerror(errno));
        }
    } else {
        info->bufpos = 0;
        info->closing = 0;
    }

    if (previous) {
        info->file = previous->file;
    }
    return info;
}
/******************************************************************************/
LOCAL void writer_simple_free(ArkimeSimple_t *info)
{
    if (info->closing) {
        switch (simpleMode) {
        case ARKIME_SIMPLE_NORMAL:
            break;
        case ARKIME_SIMPLE_XOR2048:
            break;
        case ARKIME_SIMPLE_AES256CTR:
            EVP_CIPHER_CTX_free(info->file->cipher_ctx);
            break;
        }
        switch (compressionMode) {
        case ARKIME_COMPRESSION_GZIP:
            deflateEnd(&info->file->z_strm);
            break;
#ifdef HAVE_ZSTD
        case ARKIME_COMPRESSION_ZSTD:
            ZSTD_freeCStream(info->file->zstd_strm);
            break;
#endif
        default:
            break;
        }
        ARKIME_LOCK(openFiles);
        DLL_REMOVE(sfile_, &openFiles, info->file);
        ARKIME_UNLOCK(openFiles);
        g_free(info->file->name);
        ARKIME_TYPE_FREE(ArkimeSimpleFile_t, info->file);
    }
    info->file = 0;


    ARKIME_LOCK(freeList);
    if (DLL_COUNT(simple_, &freeList) < simpleFreeOutputBuffers) {
        DLL_PUSH_TAIL(simple_, &freeList, info);
        ARKIME_UNLOCK(freeList);
    } else {
        ARKIME_UNLOCK(freeList);
        munmap(info->buf, ARKIME_SIMPLE_BUFSIZE);
        ARKIME_TYPE_FREE(ArkimeSimple_t, info);
    }
}

/******************************************************************************/
LOCAL ArkimeSimple_t *writer_simple_process_buf(int thread, int kind, int closing)
{
    ArkimeSimple_t *info = simpleThreadData[thread].currentInfo[kind];

    info->closing = closing;
    if (!closing) {
        // Round down to nearest pagesize
        int writeSize = (info->bufpos / pageSize) * pageSize;

        // Create next buffer
        ArkimeSimple_t *ninfo = simpleThreadData[thread].currentInfo[kind] = writer_simple_alloc(info);

        // Copy what we aren't going to write to next buffer
        memcpy(ninfo->buf, info->buf + writeSize, info->bufpos - writeSize);
        ninfo->bufpos = info->bufpos - writeSize;

        switch (compressionMode) {
        case ARKIME_COMPRESSION_GZIP:
            // Start the gzip buffer after what we copied from previous buffer.
            ninfo->file->z_strm.next_out = (Bytef *) ninfo->buf + ninfo->bufpos;
            ninfo->file->z_strm.avail_out = ARKIME_SIMPLE_BUFSIZE - ninfo->bufpos;
            break;
#ifdef HAVE_ZSTD
        case ARKIME_COMPRESSION_ZSTD:
            info->file->zstd_completedBlockStart += writeSize;
            ninfo->file->zstd_out.dst = ninfo->buf;
            ninfo->file->zstd_out.pos = ninfo->bufpos;
            break;
#endif
        default:
            break;
        }

        // Set what we are going to write
        info->bufpos = writeSize;

        switch (compressionMode) {
        case ARKIME_COMPRESSION_GZIP:
            info->file->pos += info->bufpos;
            break;
#ifdef HAVE_ZSTD
        case ARKIME_COMPRESSION_ZSTD:
            info->file->pos += info->bufpos;
            break;
#endif
        default:
            break;
        }

    } else {
        switch (compressionMode) {
        case ARKIME_COMPRESSION_GZIP:
            // Not finished until Z_STREAM_END, queue each buffer that fills up
            while (deflate(&info->file->z_strm, Z_FINISH) != Z_STREAM_END && info->file->z_strm.avail_out == 0) {
                info->bufpos = (uint8_t *)info->file->z_strm.next_out - info->buf;
                info = writer_simple_process_buf(thread, kind, 0);
            }
            info->closing = 1;
            info->bufpos = (uint8_t *)info->file->z_strm.next_out - info->buf;
            info->file->pos += info->bufpos;
            break;
#ifdef HAVE_ZSTD
        case ARKIME_COMPRESSION_ZSTD: {
            // Not finished until 0 is returned, queue each buffer that fills up
            size_t left;
            while ((left = ZSTD_endStream(info->file->zstd_strm, &info->file->zstd_out)) != 0 && !ZSTD_isError(left)) {
                if (info->file->zstd_out.pos == info->file->zstd_out.size) {
                    info->bufpos = info->file->zstd_out.pos;
                    info = writer_simple_process_buf(thread, kind, 0);
                }
            }
            info->closing = 1;
            info->bufpos = (uint8_t *)info->file->zstd_out.dst + info->file->zstd_out.pos - info->buf;
            info->file->pos += info->bufpos;
            break;
        }
#endif
        default:
            break;
        }
        simpleThreadData[thread].currentInfo[kind] = NULL; // This will cause a new file to be allocated on next packet
    }

    // Send to write q to actually write to disk
    gettimeofday(&simpleThreadData[thread].lastSave, NULL);
    ARKIME_LOCK(simpleQ);
    DLL_PUSH_TAIL(simple_, &simpleQ, info);
    if (DLL_COUNT(simple_, &simpleQ) > 100) {
        LOG_RATE(60, "WARNING - Disk Q of %d is too large, check the Arkime FAQ about (https://arkime.com/faq#why-am-i-dropping-packets) testing disk speed", DLL_COUNT(simple_, &simpleQ));
    }
    ARKIME_COND_SIGNAL(simpleQ);
    ARKIME_UNLOCK(simpleQ);

    return simpleThreadData[thread].currentInfo[kind];
}
/******************************************************************************/
LOCAL void writer_simple_encrypt_key(const char *kekId, const uint8_t *dek, int deklen,
                                     char *outkeyhex, char *outsalthex, char *outivhex, char *outtaghex)
{
    uint8_t ciphertext[1024];
    int     len, ciphertext_len;

    if (!kekId)
        CONFIGEXIT("simpleKEKId must be set");

    char *kekstr = arkime_config_section_str(NULL, "keks", kekId, NULL);
    if (!kekstr)
        CONFIGEXIT("No kek with id '%s' found in keks config section", kekId);

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();

    uint8_t salt[16];
    uint8_t iv[12];
    uint8_t tag[16];
    uint8_t kek[32];

    // Generate random salt and IV
    RAND_bytes(salt, sizeof(salt));
    RAND_bytes(iv, sizeof(iv));

    // Derive key using PBKDF2 with SHA-256, 350000 iterations
    PKCS5_PBKDF2_HMAC(kekstr, strlen(kekstr), salt, sizeof(salt), 350000, EVP_sha256(), sizeof(kek), kek);

    // Encrypt using AES-256-GCM
    EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL);
    EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, sizeof(iv), NULL);
    EVP_EncryptInit_ex(ctx, NULL, NULL, kek, iv);

    if (!EVP_EncryptUpdate(ctx, ciphertext, &len, dek, deklen))
        LOGEXIT("ERROR - Encrypting key failed");
    ciphertext_len = len;

    EVP_EncryptFinal_ex(ctx, ciphertext + len, &len);
    ciphertext_len += len;

    // Get the GCM tag
    EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, sizeof(tag), tag);

    arkime_sprint_hex_string(outsalthex, salt, sizeof(salt));
    arkime_sprint_hex_string(outivhex, iv, sizeof(iv));
    arkime_sprint_hex_string(outtaghex, tag, sizeof(tag));

    g_free(kekstr);
    EVP_CIPHER_CTX_free(ctx);

    arkime_sprint_hex_string(outkeyhex, ciphertext, ciphertext_len);
}
/******************************************************************************/
LOCAL char *writer_simple_get_kekId()
{
    char *kek = arkime_config_str(NULL, "simpleKEKId", NULL);

    if (!kek) {
        return NULL;
    }

    if (!kek[0]) {
        g_free(kek);
        return NULL;
    }

    if (strchr(kek, '%') == 0) {
        return kek;
    }

    struct timeval now;
    gettimeofday(&now, NULL);
    struct tm tmp;
    gmtime_r(&now.tv_sec, &tmp);

    char okek[2000];
    int i, j;

    okek[0] = 0;
    for (i = j = 0; kek[i] && j + 2 < 1999; i++) {
        if (kek[i] != '%') {
            okek[j] = kek[i];
            j++;
            continue;
        }
        i++;
        if (kek[i] == 0) {
            // Trailing unescaped '%' at end of string - stop, nothing more to parse
            break;
        }
        switch (kek[i]) {
        case 'y':
            okek[j] = '0' + (tmp.tm_year % 100) / 10;
            okek[j + 1] = '0' + tmp.tm_year % 10;
            j += 2;
            break;
        case 'm':
            okek[j] = '0' + (tmp.tm_mon + 1) / 10;
            okek[j + 1] = '0' + (tmp.tm_mon + 1) % 10;
            j += 2;
            break;
        case 'd':
            okek[j] = '0' + tmp.tm_mday / 10;
            okek[j + 1] = '0' + tmp.tm_mday % 10;
            j += 2;
            break;
        case 'H':
            okek[j] = '0' + tmp.tm_hour / 10;
            okek[j + 1] = '0' + tmp.tm_hour % 10;
            j += 2;
            break;
        case 'N': {
            int namelen = strlen(config.nodeName);
            int bufboundary = j + namelen;

            if (bufboundary >= (int) sizeof(okek)) {
                LOGEXIT("ERROR - node name '%s' is too long", config.nodeName);
            }
            memcpy(okek + j, config.nodeName, namelen);
            j = bufboundary;
            break;
        }
        }
    }
    g_free(kek);
    return g_strndup(okek, j);
}
/******************************************************************************/
LOCAL void writer_simple_write_output(int thread, int kind, const uint8_t *data, int len)
{
    ArkimeSimple_t *info = simpleThreadData[thread].currentInfo[kind];

    switch (compressionMode) {
    case ARKIME_COMPRESSION_NONE:
        memcpy(info->buf + info->bufpos, data, len);
        info->bufpos += len;
        info->file->pos += len;
        break;

    case ARKIME_COMPRESSION_GZIP:
        info->file->z_strm.next_in = (Bytef *)data;
        info->file->z_strm.avail_in = len;

        while (info->file->z_strm.avail_in != 0) {
            // The current zlib buffer is full
            if (info->file->z_strm.avail_out == 0) {
                info->bufpos = info->file->z_strm.next_out - info->buf;
                info = writer_simple_process_buf(info->file->thread, kind, 0);
            }
            deflate(&info->file->z_strm, Z_NO_FLUSH);
        }
        info->file->posInBlock += len;
        info->bufpos = (uint8_t *)info->file->z_strm.next_out - info->buf;
        break;
#ifdef HAVE_ZSTD
    case ARKIME_COMPRESSION_ZSTD:
        info->file->zstd_in.src = (Bytef *)data;
        info->file->zstd_in.size = len;
        info->file->zstd_in.pos = 0;

        while (ZSTD_compressStream2(info->file->zstd_strm, &info->file->zstd_out, &info->file->zstd_in, ZSTD_e_continue) != 0) {
            // The current zstd buffer is full
            if (info->file->zstd_out.pos == info->file->zstd_out.size) {
                info->bufpos = info->file->zstd_out.pos;
                info = writer_simple_process_buf(info->file->thread, kind, 0);
            }
        }
        info->file->posInBlock += len;
        info->bufpos = info->file->zstd_out.pos;
        break;
#endif
    default:
        break;
    }

    info->file->packetBytesWritten += len;
}
/******************************************************************************/
LOCAL void writer_simple_gzip_make_new_block(int thread, int kind)
{
    ArkimeSimple_t *info = simpleThreadData[thread].currentInfo[kind];

    // The flush isn't complete until deflate returns with room left in the buffer
    while (deflate(&info->file->z_strm, Z_FULL_FLUSH), info->file->z_strm.avail_out == 0) {
        info->bufpos = (uint8_t *)info->file->z_strm.next_out - info->buf;
        info = writer_simple_process_buf(thread, kind, 0);
    }
    info->bufpos = (uint8_t *)info->file->z_strm.next_out - info->buf;
    info->file->blockStart = info->file->z_strm.total_out;
    info->file->posInBlock = 0;
}
/******************************************************************************/
LOCAL void writer_simple_zstd_make_new_block(int thread, int kind)
{
    ArkimeSimple_t *info = simpleThreadData[thread].currentInfo[kind];
#ifdef HAVE_ZSTD
    while (ZSTD_compressStream2(info->file->zstd_strm, &info->file->zstd_out, &info->file->zstd_in, ZSTD_e_end) != 0) {
        // The current zstd buffer is full
        if (info->file->zstd_out.pos == info->file->zstd_out.size) {
            info->bufpos = info->file->zstd_out.pos;
            info = writer_simple_process_buf(info->file->thread, kind, 0);
        }
    }
    info->bufpos = info->file->zstd_out.pos;
    info->file->blockStart = info->file->zstd_completedBlockStart + info->file->zstd_out.pos;
    info->file->posInBlock = 0;
#endif
}
/******************************************************************************/
LOCAL void writer_simple_write(const ArkimeSession_t *const session, ArkimePacket_t *const packet)
{
    if (DLL_COUNT(simple_, &simpleQ) > simpleMaxQ) {
        static uint32_t notSaved;
        notSaved++;
        LOG_RATE(60, "WARNING - Disk Q of %d is too large and exceeds simpleMaxQ setting so not saving %u packets. Check the Arkime FAQ about (https://arkime.com/faq#why-am-i-dropping-packets) testing disk speed", DLL_COUNT(simple_, &simpleQ), notSaved);
        return;
    }

    int thread = session->thread;

    // Pick which parallel output file this packet belongs to: pcapng sources all
    // share the single pcapng file (its IDBs carry every DLT); classic sources
    // get one file per supported DLT so each classic pcap stays single-link-type.
    int dltIndex = arkime_packet_dlt_index(packet);
    if (dltIndex < 0)
        dltIndex = 0;
    const int kind = fileInfo[packet->readerPos].isPcapNG ? ARKIME_SIMPLE_PCAPNG_KIND : dltIndex;

    // Need to open a new file
    if (!simpleThreadData[thread].currentInfo[kind]) {
        char  dekhex[1024];
        char *name = 0;
        char *kekId;
        char *packetPosEncoding = ARKIME_VAR_ARG_STR_SKIP;
        char *uncompressedBitsArg = ARKIME_VAR_ARG_INT_SKIP;
        char *compressionArg = ARKIME_VAR_ARG_STR_SKIP;
        char  indexFilename[1024];

        indexFilename[0] = 0;
        if (localPcapIndex) {
            packetPosEncoding = "localIndex";
            snprintf(indexFilename, sizeof(indexFilename), "%s/%s-#NUM#.index", config.pcapDir[0], config.nodeName);
        } else if (config.gapPacketPos) {
            packetPosEncoding = "gap0";
        }

        ArkimeSimple_t *info;
        info = simpleThreadData[thread].currentInfo[kind] = writer_simple_alloc(NULL);
        info->file = ARKIME_TYPE_ALLOC0(ArkimeSimpleFile_t);
        info->file->thread = thread;
        info->file->kind = kind;

        // For a pcapng source we copy out as pcapng: a Section Header Block (28
        // bytes) followed by one Interface Description Block (20 bytes) per
        // supported DLT. Record each interface's IDB offset so the viewer can
        // map an EPB's interface_id to a link type without rescanning.
        char interfaceOffsets[ARKIME_DLT_MAX * 22 + 4];
        char *interfaceOffsetsArg = ARKIME_VAR_ARG_STR_SKIP;
        if (fileInfo[packet->readerPos].isPcapNG) {
            const int dltCount = arkime_packet_dlt_index_count();
            ArkimeInterfaceInfo_t outIfaces[ARKIME_DLT_MAX];
            for (int d = 0; d < dltCount; d++)
                outIfaces[d].blockOffset = 28 + d * 20;
            arkime_packet_interface_offsets_json(interfaceOffsets, sizeof(interfaceOffsets), outIfaces, dltCount);
            interfaceOffsetsArg = interfaceOffsets;
        }

        switch (compressionMode) {
        case ARKIME_COMPRESSION_GZIP:
            uncompressedBitsArg = (gpointer)(long)uncompressedBits;
            compressionArg = "gzip";

            info->file->z_strm.next_out = (Bytef *) info->buf;
            info->file->z_strm.avail_out = ARKIME_SIMPLE_BUFSIZE;
            deflateInit2(&info->file->z_strm, simpleGzipLevel, Z_DEFLATED, 16 + 15, 9, Z_DEFAULT_STRATEGY);
            break;
#ifdef HAVE_ZSTD
        case ARKIME_COMPRESSION_ZSTD:
            info->file->zstd_strm = ZSTD_createCStream();
            ZSTD_CCtx_setParameter(info->file->zstd_strm, ZSTD_c_compressionLevel, simpleZstdLevel);
            uncompressedBitsArg = (gpointer)(long)uncompressedBits;
            compressionArg = "zstd";

            info->file->zstd_out.dst = info->buf;
            info->file->zstd_out.size = ARKIME_SIMPLE_BUFSIZE;
            info->file->zstd_out.pos = 0;
            info->file->zstd_completedBlockStart = 0;
            break;
#endif
        default:
            break;
        }

        switch (simpleMode) {
        case ARKIME_SIMPLE_NORMAL:
            if (kind == ARKIME_SIMPLE_PCAPNG_KIND) {
                if (compressionMode == ARKIME_COMPRESSION_GZIP)
                    name = ".pcapng.gz";
                else if (compressionMode == ARKIME_COMPRESSION_ZSTD)
                    name = ".pcapng.zst";
                else
                    name = ".pcapng";
            } else if (simpleShortHeader)
                name = ".arkime";
            else if (compressionMode == ARKIME_COMPRESSION_GZIP)
                name = ".pcap.gz";
            else if (compressionMode == ARKIME_COMPRESSION_ZSTD)
                name = ".pcap.zst";
            else
                name = ".pcap";
            name = arkime_db_create_file_full(&packet->ts, name, 0, 0, &info->file->id,
                                              "packetPosEncoding", packetPosEncoding,
                                              "#uncompressedBits", uncompressedBitsArg,
                                              "compression", compressionArg,
                                              "indexFilename", indexFilename[0] ? indexFilename : ARKIME_VAR_ARG_STR_SKIP,
                                              "interfaceOffsets", interfaceOffsetsArg,
                                              (char *)NULL);
            break;
        case ARKIME_SIMPLE_XOR2048: {
            name = ".arkime";
            kekId = writer_simple_get_kekId();
            RAND_bytes(info->file->dek, 256);
            char deksalthex[33] = "";
            char dekivhex[25] = "";
            char dektaghex[33] = "";
            writer_simple_encrypt_key(kekId, info->file->dek, 256, dekhex, deksalthex, dekivhex, dektaghex);
            name = arkime_db_create_file_full(&packet->ts, name, 0, 0, &info->file->id,
                                              "encoding", "xor-2048",
                                              "dek", dekhex,
                                              "kekId", kekId,
                                              "dekEncoding", "aes-256-gcm",
                                              "dekSalt", deksalthex[0] ? deksalthex : ARKIME_VAR_ARG_STR_SKIP,
                                              "dekIv", dekivhex[0] ? dekivhex : ARKIME_VAR_ARG_STR_SKIP,
                                              "dekTag", dektaghex[0] ? dektaghex : ARKIME_VAR_ARG_STR_SKIP,
                                              "packetPosEncoding", packetPosEncoding,
                                              "#uncompressedBits", uncompressedBitsArg,
                                              "compression", compressionArg,
                                              "indexFilename", indexFilename[0] ? indexFilename : ARKIME_VAR_ARG_STR_SKIP,
                                              "interfaceOffsets", interfaceOffsetsArg,
                                              (char *)NULL);
            g_free(kekId);
            break;
        }
        case ARKIME_SIMPLE_AES256CTR: {
            info->file->cipher_ctx = EVP_CIPHER_CTX_new();
            name = ".arkime";
            uint8_t dek[32];
            uint8_t iv[16];
            char    ivhex[33];
            char    deksalthex[33] = "";
            char    dekivhex[25] = "";
            char    dektaghex[33] = "";
            RAND_bytes(iv, 12);
            RAND_bytes(dek, 32);
            memset(iv + 12, 0, 4);
            kekId = writer_simple_get_kekId();
            writer_simple_encrypt_key(kekId, dek, 32, dekhex, deksalthex, dekivhex, dektaghex);
            arkime_sprint_hex_string(ivhex, iv, 12);
            EVP_EncryptInit(info->file->cipher_ctx, cipher, dek, iv);
            name = arkime_db_create_file_full(&packet->ts, name, 0, 0, &info->file->id,
                                              "encoding", "aes-256-ctr",
                                              "iv", ivhex,
                                              "dek", dekhex,
                                              "kekId", kekId,
                                              "dekEncoding", "aes-256-gcm",
                                              "dekSalt", deksalthex[0] ? deksalthex : ARKIME_VAR_ARG_STR_SKIP,
                                              "dekIv", dekivhex[0] ? dekivhex : ARKIME_VAR_ARG_STR_SKIP,
                                              "dekTag", dektaghex[0] ? dektaghex : ARKIME_VAR_ARG_STR_SKIP,
                                              "packetPosEncoding", packetPosEncoding,
                                              "#uncompressedBits", uncompressedBitsArg,
                                              "compression", compressionArg,
                                              "indexFilename", indexFilename[0] ? indexFilename : ARKIME_VAR_ARG_STR_SKIP,
                                              "interfaceOffsets", interfaceOffsetsArg,
                                              (char *)NULL);
            g_free(kekId);
            break;
        }
        default:
            CONFIGEXIT("Unknown simpleMode %d", simpleMode);
        }

        /* If offline pcap honor umask, otherwise disable other RW */
        unlink(name);
        if (config.pcapReadOffline) {
            simpleThreadData[thread].currentInfo[kind]->file->fd = open(name, openOptions, S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH);
        } else {
            simpleThreadData[thread].currentInfo[kind]->file->fd = open(name, openOptions, S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
        }
        if (simpleThreadData[thread].currentInfo[kind]->file->fd < 0) {
            LOGEXIT("ERROR - pcap open failed - Couldn't open file: '%s' with %s (%d) -- You may need to check directory permissions or set pcapWriteMethod=simple-nodirect in config.ini file.  See https://arkime.com/settings#pcapwritemethod", name, strerror(errno), errno);
        }
        info->file->name = name; // Freed with the file
        ARKIME_LOCK(openFiles);
        DLL_PUSH_TAIL(sfile_, &openFiles, info->file);
        ARKIME_UNLOCK(openFiles);

        const ArkimeInterfaceInfo_t *iface = &fileInfo[packet->readerPos].interfaces[packet->interfaceIndex];
        ArkimePcapFileHdr_t   pcapHeader;
        pcapHeader.magic = 0xa1b2c3d4;
        pcapHeader.version_major = 2;
        pcapHeader.version_minor = 4;
        pcapHeader.thiszone = 0;
        pcapHeader.sigfigs = 0;
        pcapHeader.snaplen = iface->snaplen;
        pcapHeader.dlt = iface->dlt;

        ArkimeSimpleFile_t *sfile = simpleThreadData[thread].currentInfo[kind]->file;
        sfile->pcapng = fileInfo[packet->readerPos].isPcapNG;

        if (sfile->pcapng) {
            // Section Header Block
            uint8_t shb[28];
            memset(shb, 0, sizeof(shb));
            *(uint32_t *)(shb +  0) = 0x0A0D0D0A;
            *(uint32_t *)(shb +  4) = 28;
            *(uint32_t *)(shb +  8) = 0x1A2B3C4D;
            *(uint16_t *)(shb + 12) = 1;          // major
            *(uint16_t *)(shb + 14) = 0;          // minor
            *(int64_t *)(shb + 16) = -1;          // section length unknown
            *(uint32_t *)(shb + 24) = 28;
            writer_simple_write_output(thread, kind, shb, 28);

            // One Interface Description Block per supported DLT so a packet's
            // interface_id in each EPB is just its supported-DLT index.
            const int dltCount = arkime_packet_dlt_index_count();
            for (int d = 0; d < dltCount; d++) {
                uint8_t idb[20];
                *(uint32_t *)(idb +  0) = 0x00000001;
                *(uint32_t *)(idb +  4) = 20;
                *(uint16_t *)(idb +  8) = arkime_packet_dlt_to_linktype(arkime_packet_index_to_dlt(d));
                *(uint16_t *)(idb + 10) = 0;      // reserved
                *(uint32_t *)(idb + 12) = iface->snaplen;
                *(uint32_t *)(idb + 16) = 20;
                writer_simple_write_output(thread, kind, idb, 20);
            }
        } else if (simpleShortHeader) {
            sfile->firstPacket = packet->ts.tv_sec - 60; // Allow slightly out of sync clocks
            pcapHeader.magic = 0xa1b2c3d5;
            pcapHeader.thiszone = sfile->firstPacket;
            writer_simple_write_output(thread, kind, (uint8_t *)&pcapHeader, 20);
            uint32_t linktype = arkime_packet_dlt_to_linktype(iface->dlt);
            writer_simple_write_output(thread, kind, (uint8_t *)&linktype, 4);
        } else {
            writer_simple_write_output(thread, kind, (uint8_t *)&pcapHeader, 20);
            uint32_t linktype = arkime_packet_dlt_to_linktype(iface->dlt);
            writer_simple_write_output(thread, kind, (uint8_t *)&linktype, 4);
        }
        if (config.debug)
            LOG("opened %d %s %d", thread, name, info->file->fd);

        // Make a new block for start of packets
        if (compressionMode == ARKIME_COMPRESSION_GZIP)
            writer_simple_gzip_make_new_block(thread, kind);
        else if (compressionMode == ARKIME_COMPRESSION_ZSTD)
            writer_simple_zstd_make_new_block(thread, kind);
        gettimeofday(&simpleThreadData[thread].fileAge[kind], NULL);
    }

    packet->writerFileNum = simpleThreadData[thread].currentInfo[kind]->file->id;
    if (session->lastFileNum == 0) {
        simpleThreadData[thread].currentInfo[kind]->file->sessionsStarted++;
        simpleThreadData[thread].currentInfo[kind]->file->sessionsPresent++;
    } else if (session->lastFileNum != packet->writerFileNum) {
        simpleThreadData[thread].currentInfo[kind]->file->sessionsPresent++;
    }

    if (compressionMode == ARKIME_COMPRESSION_GZIP) {
        if (simpleThreadData[thread].currentInfo[kind]->file->posInBlock >= simpleCompressionBlockSize) {
            writer_simple_gzip_make_new_block(thread, kind);
        }

        packet->writerFilePos = (simpleThreadData[thread].currentInfo[kind]->file->blockStart << uncompressedBits) + simpleThreadData[thread].currentInfo[kind]->file->posInBlock;
    } else if (compressionMode == ARKIME_COMPRESSION_ZSTD) {
        if (simpleThreadData[thread].currentInfo[kind]->file->posInBlock >= simpleCompressionBlockSize) {
            writer_simple_zstd_make_new_block(thread, kind);
        }

        packet->writerFilePos = (simpleThreadData[thread].currentInfo[kind]->file->blockStart << uncompressedBits) + simpleThreadData[thread].currentInfo[kind]->file->posInBlock;
    } else {
        packet->writerFilePos = simpleThreadData[thread].currentInfo[kind]->file->pos;
    }

    simpleThreadData[thread].currentInfo[kind]->file->lastPacketTime = packet->ts;
    simpleThreadData[thread].currentInfo[kind]->file->packets++;
    if (simpleThreadData[thread].currentInfo[kind]->file->pcapng) {
        const uint32_t caplen = packet->pktlen;
        const uint32_t pad = (4 - (caplen & 3)) & 3;
        const uint32_t total = 32 + caplen + pad;
        const uint64_t ts = (uint64_t)packet->ts.tv_sec * 1000000 + packet->ts.tv_usec;

        uint8_t hdr[28];
        *(uint32_t *)(hdr +  0) = 0x00000006;        // Enhanced Packet Block
        *(uint32_t *)(hdr +  4) = total;
        *(uint32_t *)(hdr +  8) = dltIndex;          // interface_id
        *(uint32_t *)(hdr + 12) = ts >> 32;          // timestamp high
        *(uint32_t *)(hdr + 16) = ts & 0xffffffff;   // timestamp low
        *(uint32_t *)(hdr + 20) = caplen;
        *(uint32_t *)(hdr + 24) = caplen;            // original length
        writer_simple_write_output(thread, kind, hdr, 28);
        writer_simple_write_output(thread, kind, packet->pkt, caplen);
        if (pad) {
            uint8_t zero[4] = {0};
            writer_simple_write_output(thread, kind, zero, pad);
        }
        writer_simple_write_output(thread, kind, (uint8_t *)&total, 4);
    } else if (simpleShortHeader) {
        ArkimeSimpleFile_t *sfile = simpleThreadData[thread].currentInfo[kind]->file;
        char header[6];
        // LLLL LLLL LLLL LLLL
        memcpy(header, &packet->pktlen, 2);

        // SSSS SSSS SSSS MMMM MMMM MMMM MMMM MMMM
        uint32_t t;
        if (sfile->firstPacket > packet->ts.tv_sec) {
            // A fragment is saved when its datagram completes, which can be in a file that was
            // started after the fragment was seen, that isn't time moving backwards
            if (!packet->isfrag)
                LOG("WARNING - timing moving backwards, simpleShortHeader should be disabled");
            // Time stamp is too early, just pretend it's at firstPacket time
            t = packet->ts.tv_usec;
        } else {
            t = ((packet->ts.tv_sec - sfile->firstPacket) << 20) | packet->ts.tv_usec;
        }

        memcpy(header + 2, &t, 4);

        writer_simple_write_output(thread, kind, (uint8_t *)&header, 6);
        writer_simple_write_output(thread, kind, packet->pkt, packet->pktlen);
    } else {
        struct arkime_pcap_sf_pkthdr hdr;

        hdr.ts.tv_sec  = packet->ts.tv_sec;
        hdr.ts.tv_usec = packet->ts.tv_usec;
        hdr.caplen     = packet->pktlen;
        hdr.pktlen     = packet->pktlen;
        writer_simple_write_output(thread, kind, (uint8_t *)&hdr, 16);
        writer_simple_write_output(thread, kind, packet->pkt, packet->pktlen);
    }

    if (simpleThreadData[thread].currentInfo[kind]->bufpos > config.pcapWriteSize) {
        writer_simple_process_buf(thread, kind, 0);
    } else if (simpleThreadData[thread].currentInfo[kind]->file->packetBytesWritten >= config.maxFileSizeB) {
        writer_simple_process_buf(thread, kind, 1);
    }
}
/******************************************************************************/
/* A write failed, usually a full disk, and capture is about to exit. Remove
 * every pcap file that never had anything written to it, each packet thread
 * can have one.
 */
LOCAL void writer_simple_unlink_empty()
{
    ArkimeSimpleFile_t *file;

    ARKIME_LOCK(openFiles);
    DLL_FOREACH(sfile_, &openFiles, file) {
        struct stat sb;
        if (fstat(file->fd, &sb) == 0 && sb.st_size == 0)
            unlink(file->name);
    }
    ARKIME_UNLOCK(openFiles);
}
/******************************************************************************/
LOCAL void *writer_simple_thread(void *UNUSED(arg))
{
    ArkimeSimple_t *info;

    if (config.debug)
        LOG("THREAD %p", (gpointer)pthread_self());

    while (1) {
        ARKIME_LOCK(simpleQ);
        while (DLL_COUNT(simple_, &simpleQ) == 0) {
            ARKIME_COND_WAIT(simpleQ);
        }
        // Stays on the queue until finished, so writer_simple_queue_length counts the buffer being written
        info = DLL_PEEK_HEAD(simple_, &simpleQ);
        ARKIME_UNLOCK(simpleQ);

        uint32_t pos = 0;
        uint32_t total = info->bufpos;
        if (info->closing) {
            // Round up to next page size
            if (total % pageSize != 0)
                total = ((total / pageSize) + 1) * pageSize;
        }

        switch (simpleMode) {
        case ARKIME_SIMPLE_NORMAL:
            break;
        case ARKIME_SIMPLE_XOR2048: {
            for (uint32_t i = 0; i < total; i++)
                info->buf[i] ^= info->file->dek[i % 256];
            break;
        }
        case ARKIME_SIMPLE_AES256CTR: {
            int outl;
            if (!EVP_EncryptUpdate(info->file->cipher_ctx, (uint8_t *)info->buf, &outl, (uint8_t *)info->buf, total))
                LOGEXIT("ERROR - Encrypting data failed");
            if ((int)total != outl)
                LOGEXIT("ERROR - Encryption in (%u) and out (%d) didn't match", total, outl);
            break;
        }
        }

        while (pos < total) {
            int len = write(info->file->fd, info->buf + pos, total - pos);
            if (len >= 0) {
                pos += len;
            } else {
                const int err = errno;
                writer_simple_unlink_empty();
                LOGEXIT("ERROR - writing '%s' %d %s", info->file->name, len, strerror(err));
            }
        }
        if (info->closing) {
            if (ftruncate(info->file->fd, info->file->pos) < 0 && config.debug)
                LOG("Truncate failed");
            close(info->file->fd);
            arkime_db_update_file(info->file->id, info->file->pos, info->file->packetBytesWritten, info->file->packets, &info->file->lastPacketTime, info->file->sessionsStarted, info->file->sessionsPresent);
        }

        ARKIME_LOCK(simpleQ);
        DLL_REMOVE(simple_, &simpleQ, info);
        ARKIME_UNLOCK(simpleQ);

        writer_simple_free(info);
    }
    return NULL;
}
/******************************************************************************/
LOCAL void writer_simple_exit()
{
    for (int thread = 0; thread < config.packetThreads; thread++) {
        for (int kind = 0; kind < ARKIME_SIMPLE_NUM_KINDS; kind++) {
            if (simpleThreadData[thread].currentInfo[kind]) {
                writer_simple_process_buf(thread, kind, 1);
            }
        }
    }

    // Pause the main thread until our thread finishes
    while (writer_simple_queue_length() > 0) {
        usleep(10000);
    }

    for (int thread = 0; thread < config.packetThreads; thread++) {
        for (int p = 0; p < INDEX_FILES_CACHE_SIZE; p++) {
            if (simpleThreadData[thread].indexFiles[p].fp) {
                fclose(simpleThreadData[thread].indexFiles[p].fp);
                simpleThreadData[thread].indexFiles[p].fp = 0;
            }
        }
    }
}
/******************************************************************************/
// Called inside each packet thread
LOCAL void writer_simple_check(ArkimeSession_t *UNUSED(session), gpointer uw1, gpointer UNUSED(uw2))
{
    struct timeval now;
    gettimeofday(&now, NULL);

    const int thread = GPOINTER_TO_INT(uw1);

    gboolean hasData = FALSE;
    for (int kind = 0; kind < ARKIME_SIMPLE_NUM_KINDS; kind++) {
        ArkimeSimple_t *ci = simpleThreadData[thread].currentInfo[kind];

        // No data or not enough bytes for this kind
        if (!ci || ci->bufpos < (uint32_t)pageSize)
            continue;
        hasData = TRUE;

        if (config.maxFileTimeM > 0 && now.tv_sec - simpleThreadData[thread].fileAge[kind].tv_sec >= config.maxFileTimeM * 60) {
            writer_simple_process_buf(thread, kind, 1);
            continue;
        }

        // Last add must be 10 seconds ago and have more than pageSize bytes
        if (now.tv_sec - simpleThreadData[thread].lastSave.tv_sec < 10)
            continue;

        // Don't force writes for gzip for now
        if (compressionMode != ARKIME_COMPRESSION_GZIP) {
            writer_simple_process_buf(thread, kind, 0);
        }
    }

    // Nothing buffered anywhere, reset the time so we don't busy-check
    if (!hasData) {
        simpleThreadData[thread].lastSave = now;
    }
}
/******************************************************************************/
/* Called in the main thread.  Check all the timestamps, and if out of date
 * schedule something in each writer thread to do the partial write since there
 * are no locks around buffering.
 */
LOCAL gboolean writer_simple_check_gfunc(gpointer UNUSED(user_data))
{
    struct timeval now;
    gettimeofday(&now, NULL);

    for (int thread = 0; thread < config.packetThreads; thread++) {
        if (now.tv_sec - simpleThreadData[thread].lastSave.tv_sec >= 10) {
            arkime_session_add_cmd_thread(thread, GINT_TO_POINTER(thread), NULL, writer_simple_check);
        }
    }

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL FILE *writer_simple_get_index(int thread, int64_t fileNum)
{
    const int p = fileNum % INDEX_FILES_CACHE_SIZE;

    if (simpleThreadData[thread].indexFiles[p].fp) {
        // This is the fileNum we are looking for
        if (simpleThreadData[thread].indexFiles[p].fileNum == fileNum) {
            return simpleThreadData[thread].indexFiles[p].fp;
        }

        // This isn't it, close the old one
        fclose(simpleThreadData[thread].indexFiles[p].fp);
    }

    char     filename[1024];
    snprintf(filename, sizeof(filename), "%s/%s-%" PRId64 ".index", config.pcapDir[0], config.nodeName, fileNum);

    if ((simpleThreadData[thread].indexFiles[p].fp = fopen(filename, "a")) == NULL) {
        LOGEXIT("ERROR - Couldn't open file %s", filename);
    }
    simpleThreadData[thread].indexFiles[p].fileNum = fileNum;

    if (!config.pcapReadOffline) {
        fchmod(fileno(simpleThreadData[thread].indexFiles[p].fp), S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
    }

    return simpleThreadData[thread].indexFiles[p].fp;
}
/******************************************************************************/
LOCAL void writer_simple_index(ArkimeSession_t *session)
{
    uint8_t  buf[0xffff * 5];
    BSB      bsb;
    int      files = 0;
    int64_t  filePos[1024];

    filePos[0] = 0;

    BSB_INIT(bsb, buf, sizeof(buf));

    FILE *fp = 0;
    uint64_t last = 0;
    uint64_t lastgap = 0;
    for (guint i = 0; i < session->filePosArray->len; i++) {
        int64_t packetPos = (int64_t)g_array_index(session->filePosArray, int64_t, i);
        if (packetPos < 0) {
            if (files >= 340) {
                LOG("WARNING - session has too many file rotations (%d), truncating index", files);
                break;
            }
            if (fp) {
                filePos[(files - 1) * 3 + 2] = BSB_LENGTH(bsb);
                fwrite(buf, BSB_LENGTH(bsb), 1, fp);
                last = 0;
                lastgap = 0;
            }
            fp = writer_simple_get_index(session->thread, -packetPos);

            filePos[files * 3] = packetPos;      // Which file
            filePos[files * 3 + 1] = ftell(fp);  // Where in index file
            files++;

            BSB_INIT(bsb, buf, sizeof(buf));
        } else {
            uint64_t val = packetPos - last;
            if (val == lastgap) {
                val = 0;
            } else {
                lastgap = val;
            }
            last = packetPos;

            if (val <= 0x7f) {
                BSB_EXPORT_u08(bsb, 0x80 | val);
                continue;
            }
            BSB_EXPORT_u08(bsb, (val & 0x7f));

            if (val <= 0x3fff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 7) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 7) & 0x7f));

            if (val <= 0x1fffff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 14) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 14) & 0x7f));

            if (val <= 0x0fffffff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 21) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 21) & 0x7f));

            if (val <= 0x07ffffffff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 28) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 28) & 0x7f));

            if (val <= 0x03ffffffffff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 35) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 35) & 0x7f));

            if (val <= 0x01ffffffffffff) {
                BSB_EXPORT_u08(bsb, 0x80 | ((val >> 42) & 0x7f));
                continue;
            }
            BSB_EXPORT_u08(bsb, ((val >> 42) & 0x7f));

            // support up to 0xffffffffffffffUL (2^56 - 1)
            BSB_EXPORT_u08(bsb, 0x80 | ((val >> 49) & 0x7f));
        }
    }

    if (fp) {
        filePos[(files - 1) * 3 + 2] = BSB_LENGTH(bsb);
        fwrite(buf, BSB_LENGTH(bsb), 1, fp);
    }

    g_array_set_size(session->filePosArray, 0);
    g_array_append_vals(session->filePosArray, filePos, files * 3);
}
/******************************************************************************/
void writer_simple_init(const char *name)
{
    arkime_writer_queue_length = writer_simple_queue_length;
    arkime_writer_exit         = writer_simple_exit;
    arkime_writer_write        = writer_simple_write;

    arkime_config_check("simple", "simpleKEKId", "simpleMaxQ", "simpleEncoding", "simpleDEKEncoding", "simpleCompression", "simpleGzipLevel", "simpleZstdLevel", "simpleCompressionBlockSize", "simpleShortHeader", "simpleFreeOutputBuffers", NULL);

    simpleMaxQ = arkime_config_int(NULL, "simpleMaxQ", 2000, 50, 0xffff);
    char *mode = arkime_config_str(NULL, "simpleEncoding", NULL);
    char *compression = arkime_config_str(NULL, "simpleCompression", "zstd");

    if (!compression || compression[0] == 0 || strcmp(compression, "none") == 0) {
        compressionMode = ARKIME_COMPRESSION_NONE;
    } else if (strcmp(compression, "gzip") == 0) {
        compressionMode = ARKIME_COMPRESSION_GZIP;
    } else if (strcmp(compression, "zstd") == 0) {
#ifdef HAVE_ZSTD
        compressionMode = ARKIME_COMPRESSION_ZSTD;
#else
        CONFIGEXIT("Arkime capture was not compiled with zstd support");
#endif
    } else {
        CONFIGEXIT("Unknown simpleCompression value %s", compression);
    }
    g_free(compression);

    if (compressionMode != ARKIME_COMPRESSION_NONE) {
        simpleGzipLevel = arkime_config_int(NULL, "simpleGzipLevel", 3, 1, 9);
#ifdef HAVE_ZSTD
        simpleZstdLevel = arkime_config_int(NULL, "simpleZstdLevel", 0, 0, ZSTD_maxCLevel());
#endif
        simpleCompressionBlockSize = arkime_config_int(NULL, "simpleCompressionBlockSize", 64000, 8191, 0xfffff);
        uncompressedBits = ceil(log2(simpleCompressionBlockSize));

        // simpleCompressionBlockSize can't be a power of 2
        if ((uint32_t)pow(2, uncompressedBits) == simpleCompressionBlockSize)
            simpleCompressionBlockSize--;

        if (simpleCompressionBlockSize > config.pcapWriteSize) {
            config.pcapWriteSize = simpleCompressionBlockSize + 1;
            LOG("INFO: Resetting pcapWriteSize to %u, so it is larger than simpleCompressionBlockSize", config.pcapWriteSize);
        }

        if (config.debug)
            LOG("Will compress - blocksize: %u bits: %d", simpleCompressionBlockSize, uncompressedBits);
    }

    if (mode == NULL || !mode[0]) {
    } else if (strcmp(mode, "aes-256-ctr") == 0) {
        simpleMode = ARKIME_SIMPLE_AES256CTR;
        cipher = EVP_aes_256_ctr();
        if (config.maxFileSizeB > 64 * 1024LL * 1024LL * 1024LL) {
            LOG("INFO: Resetting maxFileSizeG since %lf is greater than the max 64G in aes-256-ctr mode", config.maxFileSizeG);
            config.maxFileSizeG = 64.0;
            config.maxFileSizeB = 64LL * 1024LL * 1024LL * 1024LL;
        }
    } else if (strcmp(mode, "xor-2048") == 0) {
        LOG("WARNING - simpleEncoding of xor-2048 is NOT actually secure");
        simpleMode = ARKIME_SIMPLE_XOR2048;
    } else {
        CONFIGEXIT("Unknown simpleEncoding '%s'", mode);
    }

    if (mode) {
        g_free(mode);
    }

    // The DEK is always aes-256-gcm now. aes-256-gcm is still accepted since the
    // old warning told people to set it; anything else would change behavior.
    char *dekMode = arkime_config_str(NULL, "simpleDEKEncoding", NULL);
    if (dekMode && strcmp(dekMode, "aes-256-gcm") != 0)
        CONFIGEXIT("simpleDEKEncoding has been removed, the DEK is always encrypted with aes-256-gcm now.");
    g_free(dekMode);

    // Since we are doing direct IO must be a multiple of pagesize;
    pageSize = getpagesize();
    if (config.pcapWriteSize % pageSize != 0) {
        config.pcapWriteSize = ((config.pcapWriteSize + pageSize - 1) / pageSize) * pageSize;
        LOG("INFO: Resetting pcapWriteSize to %u since it must be a multiple of %u", config.pcapWriteSize, pageSize);
    }

    openOptions = O_NOATIME | O_WRONLY | O_CREAT | O_TRUNC;
#ifdef O_EXCL
    openOptions |= O_EXCL;
#endif
    if (strcmp(name, "simple") == 0) {
#ifdef O_DIRECT
        openOptions |= O_DIRECT;
#else
        LOG("No O_DIRECT defined, skipping");
#endif
    } else {
        LOG("Not using O_DIRECT by config");
    }

    config.gapPacketPos = arkime_config_boolean(NULL, "gapPacketPos", TRUE);

    simpleShortHeader = arkime_config_boolean(NULL, "simpleShortHeader", FALSE);
    if (simpleShortHeader && (config.maxFileTimeM == 0 || config.maxFileTimeM > 60)) {
        config.maxFileTimeM = 60;
        LOG("INFO: Resetting maxFileTimeM to 60 since using simpleShortHeader");
    }

    localPcapIndex = arkime_config_boolean(NULL, "localPcapIndex", FALSE);
    if (localPcapIndex) {
        if (config.pcapDir[1]) {
            LOG("WARNING - Will always use first pcap directory for local index");
        }

        if (compressionMode == ARKIME_COMPRESSION_GZIP || compressionMode == ARKIME_COMPRESSION_ZSTD) {
            config.maxFileSizeB = MIN(config.maxFileSizeB, 0xffffffffffffffUL >> (uncompressedBits + 1));
        }

        config.gapPacketPos = FALSE;
        arkime_writer_index = writer_simple_index;
    }

    simpleFreeOutputBuffers  = arkime_config_int(NULL, "simpleFreeOutputBuffers", 16, 0, 0xffff);

    DLL_INIT(simple_, &simpleQ);
    DLL_INIT(simple_, &freeList);
    DLL_INIT(sfile_, &openFiles);

    struct timeval now;
    gettimeofday(&now, NULL);

    for (int thread = 0; thread < config.packetThreads; thread++) {
        simpleThreadData[thread].lastSave = now;
        for (int kind = 0; kind < ARKIME_SIMPLE_NUM_KINDS; kind++) {
            simpleThreadData[thread].fileAge[kind] = now;
        }
    }

    g_thread_unref(g_thread_new("arkime-simple", &writer_simple_thread, NULL));

    g_timeout_add_seconds(1, writer_simple_check_gfunc, 0);
}
