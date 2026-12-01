/**
 * @file ehash_gateway.c
 * @brief The caller that components/ehash_relay/ never had.
 */
#include "ehash_gateway.h"

#include <string.h>

#include "ehash_relay.h"

/* Bitcoin wire integers are little-endian; the relay's own header is big-endian.
 * Writing the header in the wrong order is the classic way to get a miner that
 * runs happily and never reports a share, so the order lives in one place. */
static void put_le32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFF);
    dst[1] = (uint8_t)((v >> 8) & 0xFF);
    dst[2] = (uint8_t)((v >> 16) & 0xFF);
    dst[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint32_t get_le32(const uint8_t *src) {
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) | ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

int ehash_gateway_build_header(const ehash_gateway_job_t *job,
                               uint8_t out_header[EHASH_GATEWAY_HEADER_LEN]) {
    if (job == NULL || out_header == NULL) {
        return EHASH_ERR_INVALID_ARG;
    }
    /* version | prevhash | merkle_root | ntime | nbits - the order every miner
     * hashes, with the nonce appended per attempt and not part of this buffer. */
    put_le32(out_header + 0, job->version);
    memcpy(out_header + 4, job->prevhash, 32);
    memcpy(out_header + 36, job->merkle_root, 32);
    put_le32(out_header + 68, job->ntime);
    put_le32(out_header + 72, job->nbits);
    return 0;
}

int ehash_gateway_encode_template(const ehash_gateway_job_t *job,
                                  uint32_t gateway_id, uint8_t *out_buf,
                                  size_t out_size, size_t *out_len) {
    if (job == NULL || out_buf == NULL || out_len == NULL) {
        return EHASH_ERR_INVALID_ARG;
    }

    uint8_t header[EHASH_GATEWAY_HEADER_LEN];
    int rc = ehash_gateway_build_header(job, header);
    if (rc != 0) {
        return rc;
    }

    int packed = ehash_packet_pack(EHASH_MSG_TEMPLATE, /*hop=*/0,
                                   EHASH_DEFAULT_MAX_HOPS, gateway_id, header,
                                   (uint16_t)sizeof(header), out_buf, out_size);
    if (packed < 0) {
        return packed;
    }
    *out_len = (size_t)packed;
    return 0;
}

int ehash_gateway_decode_nonce(const uint8_t *payload, size_t payload_len,
                               uint32_t *out_job_id, uint8_t out_nonce[4]) {
    if (payload == NULL || out_job_id == NULL || out_nonce == NULL) {
        return EHASH_ERR_INVALID_ARG;
    }
    /* Exactly 16, not "at least": a longer payload means the peer and we disagree
     * about the format, and guessing which bytes are the nonce would credit work
     * against the wrong job. */
    if (payload_len != EHASH_GATEWAY_NONCE_LEN) {
        return EHASH_ERR_INVALID_PACKET;
    }
    *out_job_id = get_le32(payload);
    memcpy(out_nonce, payload + 12, 4);
    return 0;
}

int ehash_gateway_accept_nonce(const uint8_t *packet, size_t packet_len,
                               uint32_t *out_job_id, uint8_t out_nonce[4]) {
    if (packet == NULL || out_job_id == NULL || out_nonce == NULL) {
        return EHASH_ERR_INVALID_ARG;
    }

    ehash_packet_t pkt;
    /* unpack validates the CRC, so a corrupted share cannot reach the ledger. */
    int rc = ehash_packet_unpack(packet, packet_len, &pkt);
    if (rc != EHASH_OK) {
        return rc;
    }
    if (pkt.msg_type != EHASH_MSG_NONCE) {
        /* Only a NONCE is a share. A forwarded TEMPLATE arriving at the gateway
         * is not work and must not be credited. */
        return EHASH_ERR_INVALID_PACKET;
    }
    return ehash_gateway_decode_nonce(pkt.payload, pkt.payload_len, out_job_id,
                                      out_nonce);
}

int ehash_gateway_encode_payment(const char *token, uint32_t gateway_id,
                                 uint8_t *out_buf, size_t out_size,
                                 size_t *out_len) {
    if (token == NULL || out_buf == NULL || out_len == NULL) {
        return EHASH_ERR_INVALID_ARG;
    }
    const size_t token_len = strlen(token);
    /* An empty PAYMENT would be a packet a peer cannot distinguish from a
     * malformed one, and there is no such thing as paying zero tokens. */
    if (token_len == 0) {
        return EHASH_ERR_INVALID_PACKET;
    }
    /* Checked before packing: pack() would only see a buffer one byte short of
     * header+payload+crc, which is indistinguishable from an unrelated sizing
     * mistake. The caller needs to know the payload itself was too big. */
    if (token_len > EHASH_MAX_PAYLOAD) {
        return EHASH_ERR_PAYLOAD_TOO_LARGE;
    }

    int packed = ehash_packet_pack(EHASH_MSG_PAYMENT, /*hop=*/0,
                                   EHASH_DEFAULT_MAX_HOPS, gateway_id,
                                   (const uint8_t *)token, (uint16_t)token_len,
                                   out_buf, out_size);
    if (packed < 0) {
        return packed;
    }
    *out_len = (size_t)packed;
    return 0;
}

int ehash_gateway_decode_payment(const uint8_t *packet, size_t packet_len,
                                 char *out_token, size_t out_size,
                                 size_t *out_len) {
    if (packet == NULL || out_token == NULL || out_len == NULL || out_size == 0) {
        return EHASH_ERR_INVALID_ARG;
    }

    ehash_packet_t pkt;
    int rc = ehash_packet_unpack(packet, packet_len, &pkt);
    if (rc != EHASH_OK) {
        return rc;
    }
    if (pkt.msg_type != EHASH_MSG_PAYMENT) {
        /* A TEMPLATE read as a token would hand back a string that is not money. */
        return EHASH_ERR_INVALID_PACKET;
    }
    /* +1 for the terminator: a caller that sized the buffer to the payload alone
     * would otherwise get a silently unterminated string. */
    if ((size_t)pkt.payload_len + 1 > out_size) {
        return EHASH_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(out_token, pkt.payload, pkt.payload_len);
    out_token[pkt.payload_len] = '\0';
    *out_len = pkt.payload_len;
    return 0;
}
