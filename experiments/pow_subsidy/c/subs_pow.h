#ifndef SUBS_POW_H
#define SUBS_POW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Length of a hex challenge in bytes (32-byte secret -> 64 chars). */
#define SUBS_CHALLENGE_HEX_LEN 64

/*
 * True when SHA256(challenge || client_id || nonce_be64) has `bits` leading
 * zero bits. `bits` must be 1..255; anything else returns false rather than
 * guessing.
 */
bool subs_pow_check(const char *challenge_hex,
                    const char *client_id,
                    uint64_t nonce,
                    unsigned bits);

#ifdef __cplusplus
}
#endif

#endif /* SUBS_POW_H */
