/* http_info.h  -- HTTP structures shared by parsers/http.c and parsers/http2.c
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

// What the done events say about a body, "" or NULL when not known. For a compressed body that
// was decompressed it is about what it decompressed to.
typedef struct {
    char        md5[33];
    char        sha256[65];
    const char *magic;
    const char *filename;   // The first one, a multipart body can have more
} HTTPBody_t;
