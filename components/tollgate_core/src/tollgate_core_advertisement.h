#ifndef TOLLGATE_CORE_ADVERTISEMENT_H
#define TOLLGATE_CORE_ADVERTISEMENT_H

#include <stddef.h>
#include <stdint.h>

/*
 * The kind:10021 `price_per_step` tag, built in one place.
 *
 * This tag is the only artifact a TollGate and a client ever agree on, and it
 * was previously constructed inline in main/tollgate_api.c (api_get_discovery)
 * with cJSON calls, which made it impossible to test on the host: the ESP32
 * side of every interop test had to be a transcription of what that code was
 * believed to emit.
 *
 * The tag is positional and both the ESP32 and the Go gateway read the unit at
 * index 3:
 *
 *   ["price_per_step", "cashu", "<price>", "<unit>", "<mint>", "1"]
 *
 * A change to that layout breaks interop silently — the advertisement stays
 * valid JSON and stays individually priceable — so the layout lives here where
 * a unit test can pin it, and the golden fixtures in the Go module record the
 * same shape from the other side.
 */

/* Number of fields in a complete price tag. */
#define TOLLGATE_PRICE_TAG_FIELDS 6

/* Index of each field, named so no caller indexes the tag by hand. */
#define TOLLGATE_PRICE_TAG_UNIT_INDEX 3

/*
 * Build one price_per_step tag into out as a JSON array.
 *
 * unit is written verbatim. Cashu units are lowercase on the wire and a client
 * compares this string against the unit inside a token, so a caller that passes
 * a differently-cased spelling produces a tag that looks right to a human and
 * never matches a real token. The caller owns normalising it.
 *
 * Returns the number of bytes written, excluding the terminator, or a negative
 * value if the buffer is too small. A too-small buffer is an error rather than
 * a truncated tag: a truncated tag is still valid JSON and would advertise a
 * price the operator never set.
 */
int tollgate_core_advertisement_price_tag(
    char *out,
    size_t out_len,
    uint64_t price_per_step,
    const char *unit,
    const char *mint_url,
    uint64_t min_steps);

/*
 * Build a complete kind:10021 advertisement body.
 *
 * Emits the metric tag, the step_size tag, one price tag per mint, and the tips
 * tag, in that order. When mint_count is zero a single price tag is emitted
 * against fallback_mint_url, matching what the firmware did when no mint was
 * reachable: a router with no reachable mint must still answer discovery with a
 * price, or a client cannot even learn what the gate costs.
 *
 * mints[] may contain NULL entries only if mint_count is zero.
 *
 * Returns the number of bytes written excluding the terminator, or a negative
 * value if the buffer is too small.
 */
int tollgate_core_advertisement_discovery(
    char *out,
    size_t out_len,
    const char *pubkey_hex,
    const char *metric,
    uint64_t step_size,
    uint64_t price_per_step,
    const char *unit,
    const char *const *mints,
    size_t mint_count,
    const char *fallback_mint_url);

#endif /* TOLLGATE_CORE_ADVERTISEMENT_H */
