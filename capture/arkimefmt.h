/******************************************************************************/
/* arkimefmt.h  -- Fast hex and decimal formatting
 *
 * For code that runs for every session or packet, where snprintf is too slow.
 * Include after arkime.h.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _ARKIMEFMT_HEADER
#define _ARKIMEFMT_HEADER

// Two lower case hex digits for every byte value. Use these instead of a %02x or %04x, which are a lot slower.
extern uint8_t arkime_char_to_hexstr[256][3];

static inline void arkime_bsb_export_hex8(BSB *bsb, uint8_t val)
{
    BSB_EXPORT_ptr(*bsb, arkime_char_to_hexstr[val], 2);
}

static inline void arkime_bsb_export_hex16(BSB *bsb, uint16_t val)
{
    arkime_bsb_export_hex8(bsb, val >> 8);
    arkime_bsb_export_hex8(bsb, val & 0xff);
}

// Decimal, use these instead of a %u or %d, which are a lot slower
static inline void arkime_bsb_export_uint(BSB *bsb, uint64_t val)
{
    static const char pairs[] =
        "0001020304050607080910111213141516171819202122232425262728293031323334353637383940414243444546474849"
        "5051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";

    int len = 1;
    for (uint64_t v = val; v >= 10; len++) {
        if (v < 100) { len += 1; break; }
        if (v < 1000) { len += 2; break; }
        if (v < 10000) { len += 3; break; }
        v /= 10000;
        len += 3;
    }

    if (BSB_REMAINING(*bsb) < len) {
        BSB_SET_ERROR(*bsb);
        return;
    }

    uint8_t *p = BSB_WORK_PTR(*bsb) + len;
    while (val >= 100) {
        p -= 2;
        memcpy(p, pairs + (val % 100) * 2, 2);
        val /= 100;
    }
    if (val >= 10)
        memcpy(p - 2, pairs + val * 2, 2);
    else
        p[-1] = '0' + val;
    BSB_EXPORT_skip(*bsb, len);
}

static inline void arkime_bsb_export_int(BSB *bsb, int64_t val)
{
    if (val < 0) {
        BSB_EXPORT_u08(*bsb, '-');
        arkime_bsb_export_uint(bsb, -(uint64_t)val);
    } else {
        arkime_bsb_export_uint(bsb, val);
    }
}

// aa:bb:cc, buf must hold length * 3 bytes and length can't be 0
static inline char *arkime_sprint_hex_colon_string(char *buf, const uint8_t *data, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++) {
        memcpy(buf + i * 3, arkime_char_to_hexstr[data[i]], 2);
        buf[i * 3 + 2] = ':';
    }
    buf[length * 3 - 1] = 0;
    return buf;
}

// AABBCC, buf must hold length * 2 + 1 bytes
static inline char *arkime_sprint_hex_upper_string(char *buf, const uint8_t *data, unsigned int length)
{
    arkime_sprint_hex_string(buf, data, length);
    for (unsigned int i = 0; i < length * 2; i++) {
        buf[i] = g_ascii_toupper(buf[i]);
    }
    return buf;
}

#endif
