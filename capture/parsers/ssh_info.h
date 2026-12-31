/* Copyright 2023 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define MAX_SSH_BUFFER (8192 + 4) // max record payload + 4-byte length field
#define MAX_SSH_PACKET (256 * 1024)  // the most OpenSSH allows, a bigger length isn't a packet
#define MAX_LENS 200

#define SSH_KEX_UNKNOWN 0 // not negotiated yet, or gss-* and rsa* where 31 isn't the reply
#define SSH_KEX_GEX     1 // diffie-hellman-group-exchange-*, 31 is the group and 33 the reply
#define SSH_KEX_OTHER   2 // dh, ecdh, curve25519, sntrup, mlkem, 31 is the reply

#define SSH_AUTH_CLIENT  0x01 // the client has sent encrypted data
#define SSH_AUTH_BANNER  0x02 // a login banner was skipped
#define SSH_AUTH_FAILURE 0x04 // a login attempt failed
#define SSH_AUTH_DONE    0x08 // the login succeeded, or can't be told
#define SSH_AUTH_SERVER  0x10 // authServer is from a key exchange reply

#define SSH_VERSION_MAX 256 // RFC 4253 allows 255

typedef struct {
    char      *lists[5];     // kex, host key, cipher, mac, compression (client to server)
    int32_t    len[2];
    uint32_t   skip[2];      // bytes left of a packet too big for buf
    uint16_t   packets[2];
    uint16_t   counts[2][2];
    uint16_t   lens[2][MAX_LENS]; // Keep up to MAX_LENS packet lengths
    uint16_t   acceptLen;    // size of the server's SSH_MSG_SERVICE_ACCEPT
    uint16_t   failureLen;   // size of the server's first SSH_MSG_USERAUTH_FAILURE
    int16_t    lineLen[2];   // -1 once past the version line
    uint8_t    packets200[2];
    uint8_t    done;         // bit per direction that can't be decoded anymore
    uint8_t    newKeys;      // bit per direction that has sent SSH_MSG_NEWKEYS
    uint8_t    versionSeen;  // bit per direction that has sent its version line
    uint8_t    kexinitSeen;  // bit per direction that has sent its KEXINIT, only the first is used
    uint8_t    kex;          // negotiated kex, SSH_KEX_*
    uint8_t    doneRS;
    uint8_t    authState;    // SSH_AUTH_*, what the sizes of the encrypted segments say about the login
    uint8_t    authServer;   // side that sent the key exchange reply, on a reverse connection it is not the TCP server
    int8_t     listsWhich;   // side whose KEXINIT name-lists are held in lists, -1 none
    char       line[2][SSH_VERSION_MAX]; // version line until all of it has been seen
    char       buf[2][MAX_SSH_BUFFER];
} SSHInfo_t;
