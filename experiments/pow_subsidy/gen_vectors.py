#!/usr/bin/env python3
"""Emit cross-implementation vectors: the Python issuer's own verdicts,
which the C verifier must reproduce byte for byte."""
import hashlib
import sys

CASES = [
    (32 * '00', 'esp32-a', None, 8),
    (32 * '00', 'esp32-a', 118, 8),
    (32 * '00', 'esp32-a', 119, 8),
    (32 * 'ab', 'esp32-b', None, 12),
    (32 * '5f', 'esp32-b', 0, 1),
    (32 * 'ff', 'esp32-c', None, 4),
]


def digest(ch, cid, nonce):
    pre = bytes.fromhex(ch) + cid.encode()
    return hashlib.sha256(pre + nonce.to_bytes(8, 'big')).digest()


def passes(ch, cid, nonce, bits):
    return int.from_bytes(digest(ch, cid, nonce), 'big') >> (256 - bits) == 0


def find(ch, cid, bits):
    for nonce in range(1 << 20):
        if passes(ch, cid, nonce, bits):
            return nonce
    raise SystemExit('no nonce under 2**20 for %s/%d bits' % (cid, bits))


out = []
for ch, cid, nonce, bits in CASES:
    if nonce is None:
        nonce = find(ch, cid, bits)
    out.append('%s %s %d %d %d' % (ch, cid, nonce, bits, 1 if passes(ch, cid, nonce, bits) else 0))

sys.stdout.write('\n'.join(out) + '\n')
