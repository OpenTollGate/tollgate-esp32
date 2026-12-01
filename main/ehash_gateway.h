/**
 * @file ehash_gateway.h
 * @brief Turn a stratum job into an ehash TEMPLATE packet, and a NONCE back.
 *
 * components/ehash_relay/ defines the wire format but nothing in main/ uses it,
 * which means the firmware can talk ehash only if someone packs the bytes. This
 * is that someone.
 *
 * Deliberately free of ESP-IDF headers: the whole point is that the byte layout
 * can be tested on a laptop, so a change here fails a fast test instead of a
 * flash-and-pray session.
 */
#ifndef EHASH_GATEWAY_H
#define EHASH_GATEWAY_H

#include <stddef.h>
#include <stdint.h>

/* The constants below (EHASH_HEADER_SIZE, EHASH_CRC_SIZE, EHASH_ERR_*) come from
 * the relay component. Including it here means a caller cannot use this module
 * without the wire definitions it is built on - which is exactly the bug that
 * compiling tollgate_api.c against the real toolchain caught, after the unit
 * tests had passed because they included it explicitly. */
#include "ehash_relay.h"

/** A block header without its nonce: 4+32+32+4+4 = 76 bytes. */
#define EHASH_GATEWAY_HEADER_LEN 76

/** The nonce payload a miner sends back: job id, extranonce2, ntime, nonce. */
#define EHASH_GATEWAY_NONCE_LEN 16

/**
 * @brief The fields this module needs, named as stratum names them.
 *
 * Callers adapt a stratum_job_t into this; keeping it separate means the module
 * does not drag in the proxy's includes and stays host-testable.
 */
typedef struct {
    uint32_t job_id;
    uint8_t  prevhash[32];   /**< As received from the pool.               */
    uint8_t  merkle_root[32];/**< Already swapped to header order by caller. */
    uint32_t ntime;
    uint32_t nbits;
    uint32_t version;
} ehash_gateway_job_t;

/**
 * @brief Serialise the 76-byte header a miner hashes.
 *
 * Bitcoin header fields are little-endian on the wire, so every integer is
 * written least-significant byte first. Getting this backwards produces a
 * header that hashes to garbage and a miner that reports zero shares.
 *
 * @return 0 on success, negative on a NULL argument.
 */
int ehash_gateway_build_header(const ehash_gateway_job_t *job,
                               uint8_t out_header[EHASH_GATEWAY_HEADER_LEN]);

/**
 * @brief Pack a job as an outgoing ehash TEMPLATE packet.
 *
 * @param job         Fields to send.
 * @param gateway_id  32-bit id this node stamps on packets it originates.
 * @param out_buf     Destination.
 * @param out_size    Capacity of @p out_buf.
 * @param out_len     Receives the packed length on success.
 *
 * @return 0 on success, negative on a NULL argument or a short buffer.
 */
int ehash_gateway_encode_template(const ehash_gateway_job_t *job,
                                  uint32_t gateway_id, uint8_t *out_buf,
                                  size_t out_size, size_t *out_len);

/**
 * @brief Read a NONCE payload a miner sent, validating its length.
 *
 * A share with a short payload is not a share: accepting one would credit work
 * that was never done, so a wrong length is an error rather than a truncation.
 *
 * @param payload     NONCE payload bytes (not the whole packet).
 * @param payload_len Number of bytes available.
 * @param out_job_id  Receives the job id.
 * @param out_nonce   Receives the 4-byte nonce.
 *
 * @return 0 on success, negative if the payload is NULL, short, or a NULL out.
 */
int ehash_gateway_decode_nonce(const uint8_t *payload, size_t payload_len,
                               uint32_t *out_job_id, uint8_t out_nonce[4]);

/**
 * @brief Decode the relay packet a miner sent, then its NONCE payload.
 *
 * Combines the packet layer with the payload layer so a caller cannot use one
 * without the other. A packet that fails its CRC never reaches the payload
 * decoder, which is what stops a corrupted share from being credited.
 *
 * @return 0 on success, negative code otherwise (EHASH_ERR_* or from this module).
 */
int ehash_gateway_accept_nonce(const uint8_t *packet, size_t packet_len,
                               uint32_t *out_job_id, uint8_t out_nonce[4]);

/**
 * @brief Pack a Cashu token into a PAYMENT packet.
 *
 * EHASH_MSG_PAYMENT is defined in the relay header but nothing ever built one, so
 * the third message type was documented and unimplemented. This is the encoder.
 *
 * The header's comment calls a token "~50-80 B". That is wrong for a real one: the
 * firmware's own buffers are 2048 (mcp_handler.c) and 4096 (tollgate_api.c) bytes,
 * because a v3 token carries a proof per denomination and base64s the lot. The relay
 * caps payloads at EHASH_MAX_PAYLOAD (65535), so the real limit is the caller's
 * buffer, not the packet format - which is why this reports the exact size needed
 * on a short buffer instead of truncating one.
 *
 * @param token         NUL-terminated token string (not including the NUL).
 * @param gateway_id    Originator id stamped on the packet.
 * @param out_buf       Destination.
 * @param out_size      Capacity of @p out_buf.
 * @param out_len       Receives the packed length on success.
 *
 * @return 0 on success, EHASH_ERR_INVALID_ARG on NULL, EHASH_ERR_INVALID_PACKET on
 *         an empty token, or the relay's buffer error if @p out_buf is too small.
 */
int ehash_gateway_encode_payment(const char *token, uint32_t gateway_id,
                                 uint8_t *out_buf, size_t out_size,
                                 size_t *out_len);

/**
 * @brief Read the token out of a PAYMENT packet.
 *
 * A PAYMENT is the only message type that carries a token, so a packet of any
 * other type is refused rather than reinterpreted: a TEMPLATE read as a token
 * would hand a caller a string that is not money.
 *
 * @param packet      Wire bytes.
 * @param packet_len  Number of bytes available.
 * @param out_token   Destination, NUL-terminated on success.
 * @param out_size    Capacity of @p out_token, including the NUL.
 * @param out_len     Receives the token length (excluding the NUL) on success.
 *
 * @return 0 on success, or a negative code (CRC mismatch, wrong type, short buffer).
 */
int ehash_gateway_decode_payment(const uint8_t *packet, size_t packet_len,
                                 char *out_token, size_t out_size,
                                 size_t *out_len);

#endif /* EHASH_GATEWAY_H */
