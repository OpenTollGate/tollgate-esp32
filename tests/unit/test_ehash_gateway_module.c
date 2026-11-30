/**
 * @file test_ehash_gateway_module.c
 * @brief main/ehash_gateway.c against known-answer vectors.
 *
 * The byte order of a Bitcoin header is the thing most likely to be wrong here,
 * and it is invisible at runtime: a miner with a mis-ordered header hashes happily
 * forever and never reports a share. So the vector below asserts exact bytes.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ehash_gateway.h"
#include "ehash_relay.h"

#define ASSERT(cond, msg)                                                      \
    do {                                                                        \
        if (!(cond)) {                                                          \
            printf("  FAIL: %s\n", (msg));                                      \
            return 1;                                                           \
        }                                                                       \
        printf("  PASS: %s\n", (msg));                                          \
    } while (0)

static ehash_gateway_job_t sample_job(void) {
    ehash_gateway_job_t j;
    memset(&j, 0, sizeof(j));
    j.job_id = 0x11223344;
    /* Fill prevhash and merkle with distinguishable patterns so a swap between
     * them is visible rather than silently equal. */
    for (int i = 0; i < 32; i++) j.prevhash[i] = (uint8_t)(0xA0 + i);
    for (int i = 0; i < 32; i++) j.merkle_root[i] = (uint8_t)(0x10 + i);
    j.ntime = 0x645F2A01;
    j.nbits = 0x17080001;
    j.version = 0x20000000;
    return j;
}

/* The header must be version | prevhash | merkle | ntime | nbits, little-endian. */
static int test_header_byte_order(void) {
    ehash_gateway_job_t j = sample_job();
    uint8_t h[EHASH_GATEWAY_HEADER_LEN];
    ASSERT(ehash_gateway_build_header(&j, h) == 0, "build_header succeeds");

    /* version 0x20000000 little-endian is 00 00 00 20. If this comes out as
     * 20 00 00 00, the miner hashes a different block than the pool. */
    ASSERT(h[0] == 0x00 && h[1] == 0x00 && h[2] == 0x00 && h[3] == 0x20,
           "version is little-endian");

    ASSERT(h[4] == 0xA0, "prevhash starts immediately after version");
    ASSERT(h[35] == (uint8_t)(0xA0 + 31), "all 32 prevhash bytes land");

    ASSERT(h[36] == 0x10, "merkle_root starts at offset 36");
    ASSERT(h[67] == (uint8_t)(0x10 + 31), "all 32 merkle bytes land");

    /* ntime 0x645F2A01 -> 01 2A 5F 64 */
    ASSERT(h[68] == 0x01 && h[69] == 0x2A && h[70] == 0x5F && h[71] == 0x64,
           "ntime is little-endian at offset 68");

    /* nbits 0x17080001 -> 01 00 08 17 */
    ASSERT(h[72] == 0x01 && h[73] == 0x00 && h[74] == 0x08 && h[75] == 0x17,
           "nbits is little-endian at offset 72");
    return 0;
}

/* A NULL job must be refused rather than dereferenced. */
static int test_null_arguments_refused(void) {
    uint8_t h[EHASH_GATEWAY_HEADER_LEN];
    ASSERT(ehash_gateway_build_header(NULL, h) < 0, "NULL job is refused");

    ehash_gateway_job_t j = sample_job();
    uint8_t buf[256];
    size_t len = 0;
    ASSERT(ehash_gateway_encode_template(NULL, 1, buf, sizeof(buf), &len) < 0,
           "encode refuses a NULL job");
    ASSERT(ehash_gateway_encode_template(&j, 1, NULL, sizeof(buf), &len) < 0,
           "encode refuses a NULL buffer");
    ASSERT(ehash_gateway_encode_template(&j, 1, buf, sizeof(buf), NULL) < 0,
           "encode refuses a NULL length out");
    return 0;
}

/* The packed TEMPLATE carries the same 76 bytes, so encode and build agree. */
static int test_template_round_trip(void) {
    ehash_gateway_job_t j = sample_job();
    const uint32_t gw = 0xDEADBEEF;
    uint8_t buf[256];
    size_t len = 0;

    ASSERT(ehash_gateway_encode_template(&j, gw, buf, sizeof(buf), &len) == 0,
           "encode_template succeeds");
    ASSERT(len == EHASH_HEADER_SIZE + EHASH_GATEWAY_HEADER_LEN + EHASH_CRC_SIZE,
           "packed length is 9 + 76 + 2");

    uint8_t expect[EHASH_GATEWAY_HEADER_LEN];
    ASSERT(ehash_gateway_build_header(&j, expect) == 0, "build the reference");

    ehash_packet_t pkt;
    ASSERT(ehash_packet_unpack(buf, len, &pkt) == EHASH_OK, "unpack what we packed");
    ASSERT(pkt.msg_type == EHASH_MSG_TEMPLATE, "it is a TEMPLATE");
    ASSERT(pkt.sender_id == gw, "the gateway id is stamped");
    ASSERT(pkt.payload_len == EHASH_GATEWAY_HEADER_LEN, "payload is 76 bytes");
    ASSERT(memcmp(pkt.payload, expect, EHASH_GATEWAY_HEADER_LEN) == 0,
           "the payload equals the built header, byte for byte");
    return 0;
}

/* A buffer one byte short must fail, not truncate a header. */
static int test_short_buffer(void) {
    ehash_gateway_job_t j = sample_job();
    uint8_t tiny[EHASH_HEADER_SIZE + EHASH_GATEWAY_HEADER_LEN + EHASH_CRC_SIZE - 1];
    size_t len = 0;
    ASSERT(ehash_gateway_encode_template(&j, 1, tiny, sizeof(tiny), &len) < 0,
           "a buffer one byte short is refused");
    return 0;
}

/* Decoding a nonce: job id from the first four bytes, nonce from the last four. */
static int test_decode_nonce(void) {
    uint8_t payload[EHASH_GATEWAY_NONCE_LEN] = {
        0x44, 0x33, 0x22, 0x11, /* job id 0x11223344 little-endian */
        0xAA, 0xBB, 0xCC, 0xDD, /* extranonce2 */
        0x01, 0x2A, 0x5F, 0x64, /* ntime */
        0xDE, 0xAD, 0xBE, 0xEF, /* nonce */
    };
    uint32_t job_id = 0;
    uint8_t nonce[4];
    ASSERT(ehash_gateway_decode_nonce(payload, sizeof(payload), &job_id, nonce) == 0,
           "decode succeeds on 16 bytes");
    ASSERT(job_id == 0x11223344, "job id is read little-endian");
    ASSERT(nonce[0] == 0xDE && nonce[1] == 0xAD && nonce[2] == 0xBE &&
               nonce[3] == 0xEF,
           "the nonce is the last four bytes");
    return 0;
}

/* A short payload is refused: crediting it would pay for work not done. */
static int test_short_nonce_refused(void) {
    uint8_t payload[EHASH_GATEWAY_NONCE_LEN] = {0};
    uint32_t job_id;
    uint8_t nonce[4];
    ASSERT(ehash_gateway_decode_nonce(payload, EHASH_GATEWAY_NONCE_LEN - 1, &job_id,
                                      nonce) < 0,
           "15 bytes is refused");
    /* And too many bytes is a disagreement about the format, not a bonus. */
    uint8_t longer[EHASH_GATEWAY_NONCE_LEN + 1] = {0};
    ASSERT(ehash_gateway_decode_nonce(longer, sizeof(longer), &job_id, nonce) < 0,
           "17 bytes is refused too");
    return 0;
}

/* The combined path: a real packet in, a nonce out. */
static int test_accept_nonce_end_to_end(void) {
    uint8_t payload[EHASH_GATEWAY_NONCE_LEN] = {
        0x44, 0x33, 0x22, 0x11, 0xAA, 0xBB, 0xCC, 0xDD,
        0x01, 0x2A, 0x5F, 0x64, 0xDE, 0xAD, 0xBE, 0xEF,
    };
    uint8_t wire[64];
    int n = ehash_packet_pack(EHASH_MSG_NONCE, 1, 4, 0x12345678, payload,
                              sizeof(payload), wire, sizeof(wire));
    ASSERT(n > 0, "a miner packs a NONCE");

    uint32_t job_id = 0;
    uint8_t nonce[4];
    ASSERT(ehash_gateway_accept_nonce(wire, (size_t)n, &job_id, nonce) == 0,
           "the gateway accepts it");
    ASSERT(job_id == 0x11223344, "and reads the right job id");
    ASSERT(memcmp(nonce, "\xDE\xAD\xBE\xEF", 4) == 0, "and the right nonce");
    return 0;
}

/* A TEMPLATE is not a share; arriving at the gateway it must not be credited. */
static int test_template_is_not_a_share(void) {
    ehash_gateway_job_t j = sample_job();
    uint8_t buf[256];
    size_t len = 0;
    ASSERT(ehash_gateway_encode_template(&j, 1, buf, sizeof(buf), &len) == 0, "encode");

    uint32_t job_id;
    uint8_t nonce[4];
    ASSERT(ehash_gateway_accept_nonce(buf, len, &job_id, nonce) < 0,
           "a TEMPLATE is refused as a share");
    return 0;
}

/* A corrupted NONCE must be refused before its payload is read. */
static int test_corrupt_share_refused(void) {
    uint8_t payload[EHASH_GATEWAY_NONCE_LEN] = {0};
    uint8_t wire[64];
    int n = ehash_packet_pack(EHASH_MSG_NONCE, 0, 4, 0x1, payload, sizeof(payload),
                              wire, sizeof(wire));
    ASSERT(n > 0, "pack");
    wire[EHASH_HEADER_SIZE + 13] ^= 0x01; /* flip a byte of the nonce itself */

    uint32_t job_id;
    uint8_t nonce[4];
    ASSERT(ehash_gateway_accept_nonce(wire, (size_t)n, &job_id, nonce) ==
               EHASH_ERR_CRC_MISMATCH,
           "the corrupted share is refused at the CRC");
    return 0;
}

int main(void) {
    int failures = 0;
    printf("--- main/ehash_gateway.c ---\n");
    failures += test_header_byte_order();
    failures += test_null_arguments_refused();
    failures += test_template_round_trip();
    failures += test_short_buffer();
    failures += test_decode_nonce();
    failures += test_short_nonce_refused();
    failures += test_accept_nonce_end_to_end();
    failures += test_template_is_not_a_share();
    failures += test_corrupt_share_refused();
    printf("\n--- Results: %s (%d failing group(s)) ---\n",
           failures == 0 ? "all passed" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
