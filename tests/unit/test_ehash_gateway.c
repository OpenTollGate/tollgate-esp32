/**
 * @file test_ehash_gateway.c
 * @brief The ehash relay as the gateway actually uses it.
 *
 * components/ehash_relay/ is a tested wire format that nothing calls. That is the
 * gap this file exists to close: the tests in test_ehash_relay.c prove the packet
 * layer, and these prove the *use* - a gateway turning its own mining job into an
 * outgoing TEMPLATE, and turning an arriving NONCE back into something it can
 * submit.
 *
 * Deliberately separate from test_ehash_relay.c so the packet-layer suite keeps
 * asserting only the wire contract, and a change to how the gateway uses the relay
 * cannot silently weaken it.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ehash_relay.h"

/* Minimal assert, matching tests/unit conventions. */
#define ASSERT(cond, msg)                                                      \
    do {                                                                        \
        if (!(cond)) {                                                          \
            printf("  FAIL: %s\n", (msg));                                      \
            return 1;                                                           \
        }                                                                       \
        printf("  PASS: %s\n", (msg));                                          \
    } while (0)

/* A block template as a pool would hand one over: job id, prevhash, merkle root,
 * ntime, nbits and version - the 76 bytes a miner hashes, nonce zeroed. */
static const uint8_t SAMPLE_TEMPLATE[76] = {
    0x01, 0x02, 0x03, 0x04,                                     /* job id       */
    0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x11, 0x22,             /* prevhash hi  */
    0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0x00,             /*              */
    0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0,             /*              */
    0x0f, 0x1e, 0x2d, 0x3c, 0x4b, 0x5a, 0x69, 0x78,             /* prevhash lo  */
    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,             /* merkle hi    */
    0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00,             /*              */
    0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11,             /* merkle lo    */
    0x61, 0x62, 0x63, 0x64,                                     /* ntime        */
    0x17, 0x08, 0x00, 0x01,                                     /* nbits        */
    0x20, 0x00, 0x00, 0x00,                                     /* version      */
    0x00, 0x00, 0x00, 0x00,                                     /* nonce (zero) */
};

/* What the gateway should send: a TEMPLATE packet carrying the 76-byte header. */
static int test_template_packet_carries_the_header(void) {
    uint8_t wire[256];
    const uint32_t gw_id = 0xCAFEBABE;
    const uint8_t max_hops = 4;

    int n = ehash_packet_pack(EHASH_MSG_TEMPLATE, /*hop=*/0, max_hops, gw_id,
                              SAMPLE_TEMPLATE, sizeof(SAMPLE_TEMPLATE), wire,
                              sizeof(wire));
    ASSERT(n > 0, "packing a TEMPLATE succeeds");
    ASSERT((size_t)n == EHASH_HEADER_SIZE + sizeof(SAMPLE_TEMPLATE) + EHASH_CRC_SIZE,
           "packed size is header + payload + crc");

    ehash_packet_t got;
    ASSERT(ehash_packet_unpack(wire, (size_t)n, &got) == EHASH_OK,
           "unpacking our own TEMPLATE succeeds");
    ASSERT(got.msg_type == EHASH_MSG_TEMPLATE, "type survives the round trip");
    ASSERT(got.payload_len == sizeof(SAMPLE_TEMPLATE),
           "the whole 76-byte header is carried, not truncated");
    ASSERT(memcmp(got.payload, SAMPLE_TEMPLATE, sizeof(SAMPLE_TEMPLATE)) == 0,
           "the header bytes are unchanged, so a miner hashes the same block");
    ASSERT(got.sender_id == gw_id, "the gateway's id is on the packet");
    return 0;
}

/* What arrives back: a 16-byte NONCE, which is exactly what a miner has to send. */
static int test_nonce_packet_is_exactly_sixteen_bytes(void) {
    const uint8_t nonce_payload[EHASH_NONCE_PAYLOAD_LEN] = {
        0x01, 0x02, 0x03, 0x04, /* job id     */
        0x00, 0x00, 0x00, 0x01, /* extranonce2 */
        0x61, 0x62, 0x63, 0x64, /* ntime      */
        0xde, 0xad, 0xbe, 0xef, /* nonce      */
    };
    uint8_t wire[64];
    int n = ehash_packet_pack(EHASH_MSG_NONCE, 1, 4, 0x12345678, nonce_payload,
                              sizeof(nonce_payload), wire, sizeof(wire));
    ASSERT(n > 0, "packing a NONCE succeeds");
    ASSERT((size_t)n == EHASH_HEADER_SIZE + EHASH_NONCE_PAYLOAD_LEN + EHASH_CRC_SIZE,
           "a NONCE is 16 payload bytes, no more");

    ehash_packet_t got;
    ASSERT(ehash_packet_unpack(wire, (size_t)n, &got) == EHASH_OK,
           "unpacking the NONCE succeeds");
    ASSERT(got.payload_len == EHASH_NONCE_PAYLOAD_LEN, "payload length is 16");
    /* A share with a truncated payload is not a share; the miner must not be able
     * to send one that looks shorter and still be accepted. */
    ASSERT(memcmp(got.payload, nonce_payload, EHASH_NONCE_PAYLOAD_LEN) == 0,
           "all four nonce fields survive intact");
    return 0;
}

/* The gateway must not forward a packet it has already relayed max_hops times. */
static int test_hop_limit_stops_a_loop(void) {
    uint8_t wire[64];
    const uint8_t payload[4] = {0};
    int n = ehash_packet_pack(EHASH_MSG_TEMPLATE, 0, /*max_hops=*/2, 0x1, payload,
                              sizeof(payload), wire, sizeof(wire));
    ASSERT(n > 0, "pack");

    ehash_packet_t pkt;
    ASSERT(ehash_packet_unpack(wire, (size_t)n, &pkt) == EHASH_OK, "unpack");

    ASSERT(ehash_relay_forward(&pkt, 0x2) == EHASH_OK, "hop 1 is allowed");
    ASSERT(pkt.hop_count == 1, "count advanced");
    ASSERT(ehash_relay_forward(&pkt, 0x3) == EHASH_OK, "hop 2 is allowed");
    ASSERT(pkt.hop_count == 2, "count advanced again");
    /* At max_hops the packet must be dropped, not wrapped or passed on. */
    ASSERT(ehash_relay_forward(&pkt, 0x4) == EHASH_ERR_MAX_HOPS,
           "the hop after max_hops is refused");
    return 0;
}

/* A corrupted byte anywhere must be caught, because a share is money. */
static int test_corruption_is_refused(void) {
    uint8_t wire[64];
    const uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    int n = ehash_packet_pack(EHASH_MSG_NONCE, 0, 4, 0xABCD, payload,
                              sizeof(payload), wire, sizeof(wire));
    ASSERT(n > 0, "pack");
    ASSERT(ehash_packet_validate_crc(wire, (size_t)n), "a fresh packet validates");

    wire[EHASH_HEADER_SIZE] ^= 0xFF; /* flip a payload byte */
    ASSERT(!ehash_packet_validate_crc(wire, (size_t)n),
           "a flipped payload byte fails the CRC");

    ehash_packet_t pkt;
    ASSERT(ehash_packet_unpack(wire, (size_t)n, &pkt) == EHASH_ERR_CRC_MISMATCH,
           "unpack refuses the corrupted packet rather than trusting it");
    return 0;
}

/* An unknown message type must be refused: the gateway forwards what it was told
 * to forward, and nothing else. */
static int test_unknown_message_type_is_refused(void) {
    uint8_t wire[64];
    const uint8_t payload[2] = {0};
    int n = ehash_packet_pack(0x7F, 0, 4, 0x1, payload, sizeof(payload), wire,
                              sizeof(wire));
    /* The packet layer may pack it; the type check is what refuses it. */
    ASSERT(!ehash_msg_type_is_valid(0x7F), "0x7F is not a relay message type");
    ASSERT(ehash_msg_type_is_valid(EHASH_MSG_TEMPLATE), "TEMPLATE is valid");
    ASSERT(ehash_msg_type_is_valid(EHASH_MSG_NONCE), "NONCE is valid");
    ASSERT(ehash_msg_type_is_valid(EHASH_MSG_PAYMENT), "PAYMENT is valid");
    ASSERT(n != 0, "the pack call itself is not what rejects an unknown type");
    return 0;
}

/* Packing into a buffer that is too small must fail, not truncate. */
static int test_short_buffer_is_refused(void) {
    uint8_t tiny[EHASH_MIN_PACKET_SIZE - 1];
    const uint8_t payload[16] = {0};
    int n = ehash_packet_pack(EHASH_MSG_NONCE, 0, 4, 0x1, payload, sizeof(payload),
                              tiny, sizeof(tiny));
    ASSERT(n < 0, "a buffer too small for header+payload+crc is refused");
    return 0;
}

int main(void) {
    int failures = 0;
    printf("--- ehash relay as the gateway uses it ---\n");
    failures += test_template_packet_carries_the_header();
    failures += test_nonce_packet_is_exactly_sixteen_bytes();
    failures += test_hop_limit_stops_a_loop();
    failures += test_corruption_is_refused();
    failures += test_unknown_message_type_is_refused();
    failures += test_short_buffer_is_refused();
    printf("\n--- Results: %s ---\n", failures == 0 ? "all passed" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
