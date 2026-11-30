#include "tollgate_core_advertisement.h"

#include <stdio.h>
#include <string.h>

/*
 * JSON string escaping for the fields that reach a wire-visible document.
 *
 * A mint URL or unit containing a quote or backslash would otherwise emit
 * malformed JSON, and the failure lands at a client's parse — nowhere near the
 * config that caused it. Both are operator-supplied, so they are escaped
 * rather than trusted.
 *
 * Returns the bytes written excluding the terminator, or -1 on overflow.
 */
static int emit_json_string(char *out, size_t out_len, size_t *pos, const char *s)
{
    if (s == NULL) {
        s = "";
    }

    if (*pos + 1 >= out_len) {
        return -1;
    }
    out[(*pos)++] = '"';

    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        /* Escapes are at most two bytes; the closing quote needs one more. */
        if (*pos + 4 >= out_len) {
            return -1;
        }
        switch (*p) {
        case '"':  out[(*pos)++] = '\\'; out[(*pos)++] = '"';  break;
        case '\\': out[(*pos)++] = '\\'; out[(*pos)++] = '\\'; break;
        case '\n': out[(*pos)++] = '\\'; out[(*pos)++] = 'n';  break;
        case '\r': out[(*pos)++] = '\\'; out[(*pos)++] = 'r';  break;
        case '\t': out[(*pos)++] = '\\'; out[(*pos)++] = 't';  break;
        default:
            if (*p < 0x20) {
                /* Other control characters must not appear raw in JSON. */
                int n = snprintf(out + *pos, out_len - *pos, "\\u%04x", *p);
                if (n < 0 || (size_t)n >= out_len - *pos) {
                    return -1;
                }
                *pos += (size_t)n;
            } else {
                out[(*pos)++] = (char)*p;
            }
            break;
        }
    }

    if (*pos + 1 >= out_len) {
        return -1;
    }
    out[(*pos)++] = '"';
    return 0;
}

static int emit_raw(char *out, size_t out_len, size_t *pos, const char *s)
{
    size_t n = strlen(s);
    if (*pos + n >= out_len) {
        return -1;
    }
    memcpy(out + *pos, s, n);
    *pos += n;
    return 0;
}

static int emit_u64(char *out, size_t out_len, size_t *pos, uint64_t v);

/* Every field of a price tag is a JSON string on the wire, including the numeric
 * ones. The Go gateway emits ["price_per_step","cashu","21",...] and the firmware
 * this replaced called cJSON_CreateString on the formatted price. Emitting 21 as
 * a JSON number instead of "21" is a silent interop break: the document still
 * parses, the value still looks right, and any client comparing fields as strings
 * stops matching. */
static int emit_u64_as_string(char *out, size_t out_len, size_t *pos, uint64_t v)
{
    if (*pos + 1 >= out_len) {
        return -1;
    }
    out[(*pos)++] = '"';
    if (emit_u64(out, out_len, pos, v) != 0) {
        return -1;
    }
    if (*pos + 1 >= out_len) {
        return -1;
    }
    out[(*pos)++] = '"';
    return 0;
}

static int emit_u64(char *out, size_t out_len, size_t *pos, uint64_t v)
{
    char buf[24];
    int n = snprintf(buf, sizeof(buf), "%llu", (unsigned long long)v);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return -1;
    }
    return emit_raw(out, out_len, pos, buf);
}

int tollgate_core_advertisement_price_tag(
    char *out,
    size_t out_len,
    uint64_t price_per_step,
    const char *unit,
    const char *mint_url,
    uint64_t min_steps)
{
    if (out == NULL || out_len == 0) {
        return -1;
    }
    if (unit == NULL) {
        /* A tag with no unit is not a price a client can match against a token.
         * Refusing is the only honest answer; emitting "" would advertise an
         * unpayable gate. */
        return -1;
    }

    size_t pos = 0;
    if (emit_raw(out, out_len, &pos, "[\"price_per_step\",\"cashu\",") != 0) {
        return -1;
    }
    if (emit_u64_as_string(out, out_len, &pos, price_per_step) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, ",") != 0) {
        return -1;
    }
    if (emit_json_string(out, out_len, &pos, unit) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, ",") != 0) {
        return -1;
    }
    if (emit_json_string(out, out_len, &pos, mint_url) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, ",") != 0) {
        return -1;
    }
    if (emit_u64_as_string(out, out_len, &pos, min_steps) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, "]") != 0) {
        return -1;
    }

    out[pos] = '\0';
    return (int)pos;
}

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
    const char *fallback_mint_url)
{
    if (out == NULL || out_len == 0 || unit == NULL) {
        return -1;
    }

    size_t pos = 0;
    if (emit_raw(out, out_len, &pos, "{\"kind\":10021,\"pubkey\":") != 0) {
        return -1;
    }
    if (emit_json_string(out, out_len, &pos, pubkey_hex) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, ",\"tags\":[[\"metric\",") != 0) {
        return -1;
    }
    if (emit_json_string(out, out_len, &pos, metric) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, "],[\"step_size\",\"") != 0) {
        return -1;
    }
    if (emit_u64(out, out_len, &pos, step_size) != 0) {
        return -1;
    }
    if (emit_raw(out, out_len, &pos, "\"]") != 0) {
        return -1;
    }

    if (mint_count == 0) {
        if (emit_raw(out, out_len, &pos, ",") != 0) {
            return -1;
        }
        if (tollgate_core_advertisement_price_tag(out + pos, out_len - pos,
                                                  price_per_step, unit,
                                                  fallback_mint_url, 1) < 0) {
            return -1;
        }
        pos = strlen(out);
    } else {
        for (size_t i = 0; i < mint_count; i++) {
            if (emit_raw(out, out_len, &pos, ",") != 0) {
                return -1;
            }
            if (tollgate_core_advertisement_price_tag(out + pos, out_len - pos,
                                                      price_per_step, unit,
                                                      mints[i], 1) < 0) {
                return -1;
            }
            pos = strlen(out);
        }
    }

    if (emit_raw(out, out_len, &pos, ",[\"tips\",\"1\",\"2\",\"5\"]]}") != 0) {
        return -1;
    }

    out[pos] = '\0';
    return (int)pos;
}
