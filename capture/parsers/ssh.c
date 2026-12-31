/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "ssh_info.h"

extern ArkimeConfig_t        config;
LOCAL  int verField;
LOCAL  int keyField;
LOCAL  int hasshField;
LOCAL  int hasshServerField;
LOCAL  int verSrcField;
LOCAL  int verDstField;
LOCAL  int negotiatedFields[5];
LOCAL  int authField;

LOCAL uint32_t ssh_counting200_func;

/******************************************************************************/
LOCAL void ssh_parse_keyinit(ArkimeSession_t *session, const uint8_t *data, int remaining, int isDst)
{
    BSB   bsb;
    char  hbuf[30000];
    BSB   hbsb;

    uint32_t       len = 0;
    const uint8_t *value = 0;

    BSB_INIT(bsb, data, remaining);
    BSB_INIT(hbsb, hbuf, sizeof(hbuf));

    BSB_IMPORT_skip(bsb, 16);

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);
    BSB_EXPORT_ptr(hbsb, value, len);
    BSB_EXPORT_u08(hbsb, ';');


    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_skip(bsb, len);

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (!isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
        BSB_EXPORT_u08(hbsb, ';');
    }

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
        BSB_EXPORT_u08(hbsb, ';');
    }

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (!isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
        BSB_EXPORT_u08(hbsb, ';');
    }

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
        BSB_EXPORT_u08(hbsb, ';');
    }

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (!isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
    }

    BSB_IMPORT_u32(bsb, len);
    BSB_IMPORT_ptr(bsb, value, len);

    if (BSB_IS_ERROR(bsb)) return;
    if (isDst) {
        BSB_EXPORT_ptr(hbsb, value, len);
    }

    if (!BSB_IS_ERROR(bsb) && !BSB_IS_ERROR(hbsb)) {
        gchar *md5 = g_compute_checksum_for_data(G_CHECKSUM_MD5, (guchar *)hbuf, BSB_LENGTH(hbsb));
        if (!arkime_field_string_add(isDst ? hasshServerField : hasshField, session, md5, 32, FALSE)) {
            g_free(md5);
        }

    }
}
/******************************************************************************/
// The ARKIME_KEX_ value of a key exchange method name, 0 for the names that aren't methods.
// A method that isn't one of the classical families is unknown, since it could be post-quantum
LOCAL int ssh_kex_class(const char *name)
{
    static const char *pq[] = {"mlkem", "sntrup", "kyber", "frodo", "ntru", "bike", "hqc", "mceliece"};
    static const char *classical[] = {"25519", "x448", "nistp", "ecdh", "diffie-hellman"};
    // The classical methods (RFC 4253, 4419, 4432, 5656, 8268, 8731), and what a gss- one
    // (RFC 4462, 8732) has after the gss-
    static const char *classicalPrefixes[] = {"diffie-hellman-", "ecdh-sha2-", "ecmqv-sha2", "curve25519-", "curve448-", "rsa1024-", "rsa2048-"};
    static const char *gssPrefixes[] = {"gex", "group", "nistp", "curve25519", "curve448"};

    // ext-info-, kex-strict- and Dropbear's kexguess2 only signal support for something
    if (!*name || strncmp(name, "ext-info-", 9) == 0 || strncmp(name, "kex-strict-", 11) == 0 || strncmp(name, "kexguess2@", 10) == 0)
        return 0;

    // Only the method is looked at, not the @domain or the base64 mechanism a gss- name ends with
    char  method[64];
    g_strlcpy(method, name, sizeof(method));
    char *end = strchr(method, '@');
    if (end)
        end[0] = 0;
    if (strncmp(method, "gss-", 4) == 0) {
        end = strrchr(method, '-');
        end[0] = 0;
    }

    for (int i = 0; i < (int)ARRAY_LEN(pq); i++) {
        if (!strstr(method, pq[i]))
            continue;
        // mlkem768x25519-sha256 and sntrup761x25519-sha512 are hybrids, mlkem768-sha256 is not
        for (int j = 0; j < (int)ARRAY_LEN(classical); j++) {
            if (strstr(method, classical[j]))
                return ARKIME_KEX_HYBRID;
        }
        return ARKIME_KEX_PQC;
    }

    if (strncmp(method, "gss-", 4) == 0) {
        for (int i = 0; i < (int)ARRAY_LEN(gssPrefixes); i++) {
            if (strncmp(method + 4, gssPrefixes[i], strlen(gssPrefixes[i])) == 0)
                return ARKIME_KEX_CLASSICAL;
        }
    } else {
        for (int i = 0; i < (int)ARRAY_LEN(classicalPrefixes); i++) {
            if (strncmp(method, classicalPrefixes[i], strlen(classicalPrefixes[i])) == 0)
                return ARKIME_KEX_CLASSICAL;
        }
    }
    return ARKIME_KEX_UNKNOWN;
}
/******************************************************************************/
// Every ARKIME_KEX_ value in the client's comma separated list of key exchange methods
LOCAL int ssh_kex_offer(const char *client)
{
    char **names = g_strsplit(client, ",", 0);
    int    kexs = 0;

    for (int i = 0; names[i]; i++)
        kexs |= ssh_kex_class(names[i]);
    g_strfreev(names);
    return kexs;
}
/******************************************************************************/
#define SSH_MAX_NAMES 128
// RFC 4253 7.1: the chosen algorithm is the first on the client's list that the server also lists
// Returns the chosen algorithm, which the caller frees, or NULL
LOCAL char *ssh_negotiate_one(ArkimeSession_t *session, int field, const char *client, const char *server)
{
    // Real lists have a few dozen names, past SSH_MAX_NAMES the rest is one name that won't match
    char **cnames = g_strsplit(client, ",", SSH_MAX_NAMES);
    char **snames = g_strsplit(server, ",", SSH_MAX_NAMES);

    for (int c = 0; cnames[c]; c++) {
        if (!*cnames[c] || strncmp(cnames[c], "ext-info-", 9) == 0 || strncmp(cnames[c], "kex-strict-", 11) == 0)
            continue;
        for (int s = 0; snames[s]; s++) {
            if (strcmp(cnames[c], snames[s]) == 0) {
                char *chosen = g_strdup(cnames[c]);
                arkime_field_string_add(field, session, chosen, -1, TRUE);
                g_strfreev(cnames);
                g_strfreev(snames);
                return chosen;
            }
        }
    }
    g_strfreev(cnames);
    g_strfreev(snames);
    return NULL;
}
/******************************************************************************/
LOCAL void ssh_negotiate(ArkimeSession_t *session, SSHInfo_t *ssh, const uint8_t *data, int remaining, int which)
{
    // KEXINIT: cookie[16] then name-lists kex, hostkey, enc c2s, enc s2c, mac c2s, mac s2c, comp c2s, comp s2c
    static const int wanted[5] = {0, 1, 2, 4, 6};
    BSB   bsb;
    char *lists[5] = {NULL, NULL, NULL, NULL, NULL};

    BSB_INIT(bsb, data, remaining);
    BSB_IMPORT_skip(bsb, 16);
    for (int i = 0, w = 0; i < 8 && w < 5; i++) {
        uint32_t       len = 0;
        const uint8_t *value = NULL;
        BSB_IMPORT_u32(bsb, len);
        BSB_IMPORT_ptr(bsb, value, len);
        if (BSB_IS_ERROR(bsb) || len > 4096)
            break;
        if (i == wanted[w])
            lists[w++] = g_strndup((char *)value, len);
    }

    // What the client offers, saved now since the server might never send its KEXINIT
    if (which == 0 && lists[0])
        arkime_session_add_kex_offer(session, ssh_kex_offer(lists[0]));

    if (ssh->listsWhich == -1 || ssh->listsWhich == which) {
        for (int i = 0; i < 5; i++) {
            g_free(ssh->lists[i]);
            ssh->lists[i] = lists[i];
        }
        ssh->listsWhich = which;
        return;
    }

    for (int i = 0; i < 5; i++) {
        const char *client = which == 0 ? lists[i] : ssh->lists[i];
        const char *server = which == 0 ? ssh->lists[i] : lists[i];
        if (client && server) {
            char *chosen = ssh_negotiate_one(session, negotiatedFields[i], client, server);
            if (i == 0 && chosen) {
                arkime_session_add_kex(session, ssh_kex_class(chosen));
                // gss-* and rsa* use 31 for a token or secret, not the reply, so they stay unknown
                if (strncmp(chosen, "diffie-hellman-group-exchange-", 30) == 0)
                    ssh->kex = SSH_KEX_GEX;
                else if (strncmp(chosen, "gss-", 4) != 0 && strncmp(chosen, "rsa", 3) != 0)
                    ssh->kex = SSH_KEX_OTHER;
            }
            // Compression from the start, not only after the login, hides the message sizes
            if (i == 4 && chosen && strcmp(chosen, "zlib") == 0)
                ssh->authState |= SSH_AUTH_DONE;
            g_free(chosen);
        }
        g_free(lists[i]);
        g_free(ssh->lists[i]);
        ssh->lists[i] = NULL;
    }
}
/******************************************************************************/
LOCAL void ssh_send_counting200(ArkimeSession_t *session, SSHInfo_t *ssh)
{
    arkime_parsers_call_named_func(ssh_counting200_func, session, NULL, 0, ssh);
}
/******************************************************************************/
// The messages are encrypted but the sizes of the server's tell a login that worked from one that
// didn't. After the client's service request the server sends
//   SSH_MSG_SERVICE_ACCEPT for ssh-userauth, a 17 byte message
//   SSH_MSG_USERAUTH_FAILURE, all the same size, the first is the answer to the client's "none" probe
//   SSH_MSG_USERAUTH_SUCCESS, a 1 byte message, which every cipher and MAC makes 16 bytes shorter than the first
LOCAL void ssh_auth(ArkimeSession_t *session, SSHInfo_t *ssh, int len, int which)
{
    if (ssh->authState & SSH_AUTH_DONE)
        return;

    if (which != ssh->authServer) {
        ssh->authState |= SSH_AUTH_CLIENT;
        return;
    }

    // An SSH_MSG_EXT_INFO comes before the client's request
    if (!(ssh->authState & SSH_AUTH_CLIENT))
        return;

    if (!ssh->acceptLen) {
        // Padded and with the biggest MAC it is still smaller than this
        if (len > 128)
            ssh->authState |= SSH_AUTH_DONE;
        ssh->acceptLen = len;
        return;
    }

    if (len + 16 == ssh->acceptLen) {
        arkime_field_string_add(authField, session, "success", 7, TRUE);
        ssh->authState |= SSH_AUTH_DONE;
        return;
    }

    if (!ssh->failureLen) {
        if (!(ssh->authState & SSH_AUTH_BANNER) && len - ssh->acceptLen > 256)
            ssh->authState |= SSH_AUTH_BANNER;
        else
            ssh->failureLen = len;
        return;
    }

    if (len == ssh->failureLen && !(ssh->authState & SSH_AUTH_FAILURE)) {
        ssh->authState |= SSH_AUTH_FAILURE;
        arkime_field_string_add(authField, session, "failure", 7, TRUE);
    }
}
/******************************************************************************/
// Decode the whole messages in the buffer, remaining is how much of the segment isn't in the buffer
// yet. Returns FALSE when nothing more from this side can be decoded.
LOCAL gboolean ssh_messages(ArkimeSession_t *session, SSHInfo_t *ssh, int remaining, int which)
{
    while (ssh->len[which] > 6) {
        BSB bsb;
        BSB_INIT(bsb, ssh->buf[which], ssh->len[which]);

        uint32_t sshLen = 0;
        BSB_IMPORT_u32(bsb, sshLen);

        if (sshLen < 2 || sshLen > MAX_SSH_PACKET) {
            ssh->done |= 1 << which;
            return FALSE;
        }

        // Too big to hold, nothing that is decoded is this big so pass over it
        if (sshLen > MAX_SSH_BUFFER - 4) {
            ssh->skip[which] = 4 + sshLen - ssh->len[which];
            ssh->len[which] = 0;
            return TRUE;
        }

        if (sshLen > BSB_REMAINING(bsb))
            return TRUE;

        uint8_t    sshCode = 0;
        BSB_IMPORT_skip(bsb, 1); // padding length
        BSB_IMPORT_u08(bsb, sshCode);

        // With gss-* both sides can send 31
        if (sshCode == 33 && ssh->kex != SSH_KEX_GEX) {
            // Isn't a reply in the other key exchanges
            ssh->authState |= SSH_AUTH_DONE;
        } else if (sshCode == 33 || (sshCode == 31 && ssh->kex != SSH_KEX_UNKNOWN)) {
            // Only the server sends these, except for gss-*, when both do there is no telling who is who
            if (ssh->authState & SSH_AUTH_SERVER && ssh->authServer != which)
                ssh->authState |= SSH_AUTH_DONE;
            ssh->authState |= SSH_AUTH_SERVER;
            ssh->authServer = which;
        }

        if (sshCode == 20) {
            // Each side sends one KEXINIT in the clear, a later one is a rekey that should be
            // encrypted, so only the first is used and repeats can't make us negotiate again
            if ((ssh->kexinitSeen & (1 << which)) == 0) {
                ssh->kexinitSeen |= 1 << which;
                // Only this record's content, not everything buffered
                ssh_parse_keyinit(session, BSB_WORK_PTR(bsb), sshLen - 2, which);
                ssh_negotiate(session, ssh, BSB_WORK_PTR(bsb), sshLen - 2, which);
            }
        } else if (sshCode == 21) {
            // NEWKEYS, everything after it from this side is encrypted
            ssh->newKeys |= 1 << which;
            if (ssh->newKeys == 3)
                arkime_session_add_encrypted(session, "ssh");
            if (ssh->len[which] + remaining > (int)(4 + sshLen))
                ssh_auth(session, ssh, ssh->len[which] + remaining - 4 - sshLen, which);
            ssh->len[which] = 0;
            return FALSE;
        } else if (sshCode == 33 || (sshCode == 31 && ssh->kex == SSH_KEX_OTHER)) {
            // The reply starts with the server host key, it is 33 for group exchange and 31 for the rest
            uint32_t keyLen = 0;
            BSB_IMPORT_u32(bsb, keyLen);

            if (!BSB_IS_ERROR(bsb) && sshLen >= 2 + 4 && keyLen <= sshLen - 2 - 4) {
                char *str = g_base64_encode(BSB_WORK_PTR(bsb), keyLen);
                if (!arkime_field_string_add(keyField, session, str, -1, FALSE)) {
                    g_free(str);
                }
            }
        }
        ssh->len[which] -= 4 + sshLen;
        memmove(ssh->buf[which], ssh->buf[which] + sshLen + 4, ssh->len[which]);
    }
    return TRUE;
}
/******************************************************************************/
LOCAL int ssh_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    SSHInfo_t *ssh = uw;

    ssh->packets[which]++;
    if (ssh->packets200[0] + ssh->packets200[1] < MAX_LENS) {
        ssh->packets200[which]++;
        ssh->lens[which][ssh->packets200[which] - 1] = remaining;
        if (ssh->packets200[0] + ssh->packets200[1] == MAX_LENS) {
            ssh_send_counting200(session, ssh);
            ssh->packets200[0] = ssh->packets200[1] = 0;
        }
    }

    if (ssh->newKeys & (1 << which))
        ssh_auth(session, ssh, remaining, which);

    /* From packets 6-16 count number of packets between 0-49 and 50-99 bytes.
     * If more of the bigger packets in both directions this probably is a reverse shell
     */
    if (!ssh->doneRS && ssh->packets[which] > 5) {
        if (remaining < 50)
            ssh->counts[which][0]++;
        else if (remaining < 100)
            ssh->counts[which][1]++;

        if (ssh->packets[which] > 15) {
            if (ssh->counts[0][1] > ssh->counts[0][0] && ssh->counts[1][1] > ssh->counts[1][0]) {
                arkime_session_add_tag(session, "ssh-reverse-shell");
            }

            ssh->doneRS = 1;
        }
    }

    // Can't decode this side anymore, after NEWKEYS it is encrypted
    if ((ssh->done | ssh->newKeys) & (1 << which))
        return 0;

    // The rest of a packet too big for the buffer, it can look like anything
    if (ssh->skip[which] > 0) {
        const int skip = MIN((uint32_t)remaining, ssh->skip[which]);
        ssh->skip[which] -= skip;
        data += skip;
        remaining -= skip;
        if (remaining <= 0)
            return 0;
    }

    // The start of a line that was held as a version line turned out to be another line
    if (ssh->lineLen[which] > 0 && ssh->lineLen[which] < 3 && remaining > 0 &&
        memcmp(&"SSH"[ssh->lineLen[which]], data, MIN(remaining, 3 - ssh->lineLen[which])) != 0)
        ssh->lineLen[which] = 0;

    // A server can send other lines before its version line (RFC 4253 4.2), skip them. A binary
    // packet starts with the high byte of its length, which is 0.
    if ((ssh->versionSeen & (1 << which)) == 0 && ssh->lineLen[which] == 0 && ssh->len[which] == 0 && remaining > 0 && data[0] != 0 &&
        memcmp("SSH", data, MIN(remaining, 3)) != 0) {
        const char *version = arkime_memstr((const char *)data, remaining, "\nSSH-", 5);
        if (!version)
            return 0;
        remaining -= (const uint8_t *)version + 1 - data;
        data = (const uint8_t *)version + 1;
    }

    // Version handshake, the line can be split across segments so hold it until all of it is here.
    // Only a segment that can be its start is held.
    if (ssh->lineLen[which] > 0 ||
        (ssh->lineLen[which] == 0 && (remaining > 3 || ssh->len[which] == 0) && memcmp("SSH", data, MIN(remaining, 3)) == 0)) {
        const int have = ssh->lineLen[which];
        const int copy = MIN(remaining, SSH_VERSION_MAX - have);
        char     *line = ssh->line[which];
        memcpy(line + have, data, copy);

        const char *nl = memchr(line + have, 0x0a, copy);
        if (!nl) {
            ssh->lineLen[which] = have + copy < SSH_VERSION_MAX ? have + copy : -1;
            return 0;
        } else {
            const int used = nl + 1 - line;
            int len = used - 1;
            if (line[len - 1] == 0x0d)
                len--;

            arkime_field_string_add_lower(verField, session, line, len);
            arkime_field_string_add_lower(which == 0 ? verSrcField : verDstField, session, line, len);

            // Both sides send a version line, without a handshake to say which is the server wait for both
            // A line without the - is one of the other lines, the version line is still to come
            if (len > 4 && line[3] == '-')
                ssh->versionSeen |= 1 << which;
            ssh->lineLen[which] = (ssh->versionSeen & (1 << which)) ? -1 : 0;
            if (ssh->versionSeen == 3 || ((ssh->versionSeen & 0x2) && ARKIME_SESSION_IS_SERVER(session, 1)))
                arkime_session_confirm_protocol(session, "ssh");

            // The KEXINIT can follow the version line in the same segment
            remaining -= used - have;
            data += used - have;
            if (remaining <= 0)
                return 0;
        }
    }

    // Actual messages, a segment can hold more than what fits in the buffer
    while (remaining > 0) {
        if (ssh->skip[which] > 0) {
            const int skip = MIN((uint32_t)remaining, ssh->skip[which]);
            ssh->skip[which] -= skip;
            data += skip;
            remaining -= skip;
            continue;
        }

        const int copy = MIN(remaining, (int)sizeof(ssh->buf[which]) - ssh->len[which]);
        memcpy(ssh->buf[which] + ssh->len[which], data, copy);
        ssh->len[which] += copy;
        data += copy;
        remaining -= copy;

        if (!ssh_messages(session, ssh, remaining, which))
            return 0;
    }
    return 0;
}
/******************************************************************************/
LOCAL void ssh_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    SSHInfo_t *sshInfo = uw;
    for (int i = 0; i < 5; i++) {
        g_free(sshInfo->lists[i]);
    }
    SSHInfo_t            *ssh          = uw;

    ARKIME_TYPE_FREE(SSHInfo_t, ssh);
}
/******************************************************************************/
LOCAL void ssh_save(ArkimeSession_t *session, void *uw, int UNUSED(final))
{
    SSHInfo_t            *ssh          = uw;

    // Call on save in case it wasn't called based on number of packets above
    ssh_send_counting200(session, ssh);
}
/******************************************************************************/
LOCAL void ssh_classify(ArkimeSession_t *session, const uint8_t *UNUSED(data), int UNUSED(len), int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "ssh"))
        return;

    arkime_session_add_protocol(session, "ssh");

    SSHInfo_t            *ssh          = ARKIME_TYPE_ALLOC0(SSHInfo_t);
    ssh->listsWhich = -1;
    ssh->authServer = 1;

    arkime_parsers_register2(session, ssh_parser, ssh, ssh_free, ssh_save);
}
/******************************************************************************/
// A server that sends other lines before its version line, when they are in the same packet
LOCAL void ssh_port_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *uw)
{
    if (arkime_memstr((const char *)data, len, "\nSSH-", 5))
        ssh_classify(session, data, len, which, uw);
}
/******************************************************************************/
void arkime_parser_init()
{
    verField = arkime_field_define("ssh", "lotermfield",
                                   "ssh.ver", "Version", "ssh.version",
                                   "SSH Software Version",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    keyField = arkime_field_define("ssh", "termfield",
                                   "ssh.key", "Key", "ssh.key",
                                   "SSH Key",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    hasshField = arkime_field_define("ssh", "lotermfield",
                                     "ssh.hassh", "HASSH", "ssh.hassh",
                                     "SSH HASSH field",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    hasshServerField = arkime_field_define("ssh", "lotermfield",
                                           "ssh.hasshServer", "HASSH Server", "ssh.hasshServer",
                                           "SSH HASSH Server field",
                                           ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    verSrcField = arkime_field_define("ssh", "lotermfield",
                                      "ssh.ver.src", "Client Version", "ssh.clientVersion",
                                      "SSH client software version",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    verDstField = arkime_field_define("ssh", "lotermfield",
                                      "ssh.ver.dst", "Server Version", "ssh.serverVersion",
                                      "SSH server software version",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    negotiatedFields[0] = arkime_field_define("ssh", "termfield",
                                              "ssh.kex", "KEX Algorithm", "ssh.kex",
                                              "SSH negotiated key exchange algorithm",
                                              ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                              (char *)NULL);

    negotiatedFields[1] = arkime_field_define("ssh", "termfield",
                                              "ssh.hostKeyAlg", "Host Key Algorithm", "ssh.hostKeyAlg",
                                              "SSH negotiated host key algorithm",
                                              ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                              (char *)NULL);

    negotiatedFields[2] = arkime_field_define("ssh", "termfield",
                                              "ssh.cipher", "Cipher", "ssh.cipher",
                                              "SSH negotiated client to server cipher",
                                              ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                              (char *)NULL);

    negotiatedFields[3] = arkime_field_define("ssh", "termfield",
                                              "ssh.mac", "MAC", "ssh.mac",
                                              "SSH negotiated client to server MAC algorithm",
                                              ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                              (char *)NULL);

    negotiatedFields[4] = arkime_field_define("ssh", "termfield",
                                              "ssh.compression", "Compression", "ssh.compression",
                                              "SSH negotiated client to server compression algorithm",
                                              ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                              (char *)NULL);

    authField = arkime_field_define("ssh", "termfield",
                                    "ssh.auth", "Login Result", "ssh.auth",
                                    "SSH login results, success or failure, worked out from the sizes of the encrypted messages",
                                    ARKIME_FIELD_TYPE_STR_HASH,  0,
                                    (char *)NULL);

    arkime_parsers_classifier_register_tcp("ssh", NULL, 0, (uint8_t *)"SSH", 3, ssh_classify);
    arkime_parsers_classifier_register_port("ssh", NULL, 22, ARKIME_PARSERS_PORT_TCP_DST, ssh_port_classify);

    ssh_counting200_func = arkime_parsers_get_named_func("ssh_counting200");
}

