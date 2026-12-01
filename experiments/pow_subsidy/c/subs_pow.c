#include "subs_pow.h"

#include <string.h>

#include <mbedtls/md.h>

#define MAX_CLIENT_LEN 64

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Strict decode: exactly SUBS_CHALLENGE_HEX_LEN chars, no stops, no NUL tricks. */
static bool decode_challenge(const char *hex, uint8_t out[32])
{
    if (hex == NULL) return false;
    for (size_t i = 0; i < SUBS_CHALLENGE_HEX_LEN / 2; i++) {
        int hi = hex_val(hex[2 * i]);
        int lo = hex_val(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return hex[SUBS_CHALLENGE_HEX_LEN] == '\0';
}

bool subs_pow_check(const char *challenge_hex,
                    const char *client_id,
                    uint64_t nonce,
                    unsigned bits)
{
    uint8_t challenge[32];
    uint8_t buf[32 + MAX_CLIENT_LEN + 8];
    uint8_t digest[32];
    size_t id_len;

    if (bits < 1 || bits > 255) return false;
    if (client_id == NULL) return false;
    id_len = strlen(client_id);
    if (id_len == 0 || id_len > MAX_CLIENT_LEN) return false;
    if (!decode_challenge(challenge_hex, challenge)) return false;

    memcpy(buf, challenge, 32);
    memcpy(buf + 32, client_id, id_len);
    for (int i = 0; i < 8; i++) {
        buf[32 + id_len + i] = (uint8_t)(nonce >> (56 - 8 * i));
    }

    if (mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                   buf, 32 + id_len + 8, digest) != 0) {
        return false;
    }

    /* Count whole leading zero bits, then require the rest of the first
       partial byte to be zero too. */
    unsigned full_bytes = bits / 8;
    unsigned rest_bits = bits % 8;
    for (unsigned i = 0; i < full_bytes; i++) {
        if (digest[i] != 0) return false;
    }
    if (rest_bits != 0) {
        uint8_t mask = (uint8_t)(0xFF << (8 - rest_bits));
        if ((digest[full_bytes] & mask) != 0) return false;
    }
    return true;
}
