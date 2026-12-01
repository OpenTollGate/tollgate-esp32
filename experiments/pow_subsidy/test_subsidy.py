import hashlib
import tempfile
import time
import unittest
from pathlib import Path

import subsidy


def mine(challenge_hex, client_id, bits):
    prefix = bytes.fromhex(challenge_hex) + client_id.encode()
    for nonce in range(1 << 24):
        digest = hashlib.sha256(prefix + nonce.to_bytes(8, 'big')).digest()
        if int.from_bytes(digest, 'big') >> (256 - bits) == 0:
            return nonce
    raise AssertionError('no nonce found')


class Clock:
    def __init__(self):
        self.now = 1_000_000.0

    def __call__(self):
        return self.now


class Base(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.clock = Clock()
        self.issuer = subsidy.Issuer(
            Path(self.dir.name) / 'ledger.sqlite',
            enabled=True,
            difficulty_bits=8,
            clock=self.clock,
        )


class IssueAndVerify(Base):
    def test_valid_proof_yields_bound_voucher(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
        voucher = self.issuer.verify(challenge.id, 'esp32-a', nonce)
        self.assertEqual(voucher.client_id, 'esp32-a')
        self.assertEqual(voucher.value_seconds, 60)

    def test_challenge_is_single_use(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
        self.issuer.verify(challenge.id, 'esp32-a', nonce)
        with self.assertRaises(subsidy.Replay):
            self.issuer.verify(challenge.id, 'esp32-a', nonce)

    def test_wrong_client_cannot_spend_challenge(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
        with self.assertRaises(subsidy.BindingMismatch):
            self.issuer.verify(challenge.id, 'esp32-b', nonce)

    def test_expired_challenge_rejected(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
        self.clock.now += 301
        with self.assertRaises(subsidy.Expired):
            self.issuer.verify(challenge.id, 'esp32-a', nonce)

    def test_bad_nonce_rejected(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        with self.assertRaises(subsidy.InvalidProof):
            self.issuer.verify(challenge.id, 'esp32-a', 0)

    def test_voucher_redeems_once(self):
        challenge = self.issuer.issue_challenge('esp32-a')
        nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
        voucher = self.issuer.verify(challenge.id, 'esp32-a', nonce)
        self.assertEqual(self.issuer.redeem(voucher.id, 'esp32-a'), 60)
        with self.assertRaises(subsidy.Replay):
            self.issuer.redeem(voucher.id, 'esp32-a')


class IssuanceCaps(Base):
    def test_per_client_cap(self):
        for _ in range(3):
            challenge = self.issuer.issue_challenge('esp32-a')
            self.issuer.verify(
                challenge.id, 'esp32-a', mine(challenge.challenge_hex, 'esp32-a', 8)
            )
        with self.assertRaises(subsidy.Capped):
            self.issuer.issue_challenge('esp32-a')

    def test_global_cap_holds_across_clients(self):
        for client in ('a', 'b', 'c', 'd'):
            challenge = self.issuer.issue_challenge(client)
            self.issuer.verify(
                challenge.id, client, mine(challenge.challenge_hex, client, 8)
            )
        with self.assertRaises(subsidy.Capped):
            self.issuer.issue_challenge('e')

    def test_caps_reset_next_window(self):
        for _ in range(3):
            challenge = self.issuer.issue_challenge('esp32-a')
            self.issuer.verify(
                challenge.id, 'esp32-a', mine(challenge.challenge_hex, 'esp32-a', 8)
            )
        self.clock.now += 86401
        self.assertIsNotNone(self.issuer.issue_challenge('esp32-a'))


class Durability(unittest.TestCase):
    def test_caps_and_spend_survive_reopen(self):
        import tempfile
        from pathlib import Path

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'ledger.sqlite'
            clock = Clock()
            first = subsidy.Issuer(path, enabled=True, difficulty_bits=8, clock=clock)
            challenge = first.issue_challenge('esp32-a')
            nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
            voucher = first.verify(challenge.id, 'esp32-a', nonce)
            self.assertEqual(first.redeem(voucher.id, 'esp32-a'), 60)
            first.close()

            second = subsidy.Issuer(path, enabled=True, difficulty_bits=8, clock=clock)
            with self.assertRaises(subsidy.Replay):
                second.redeem(voucher.id, 'esp32-a')
            with self.assertRaises(subsidy.Replay):
                second.verify(challenge.id, 'esp32-a', nonce)
            second.close()

    def test_two_handles_cannot_both_spend_one_challenge(self):
        import tempfile
        from pathlib import Path

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'ledger.sqlite'
            clock = Clock()
            a = subsidy.Issuer(path, enabled=True, difficulty_bits=8, clock=clock)
            b = subsidy.Issuer(path, enabled=True, difficulty_bits=8, clock=clock)
            challenge = a.issue_challenge('esp32-a')
            nonce = mine(challenge.challenge_hex, 'esp32-a', 8)
            a.verify(challenge.id, 'esp32-a', nonce)
            with self.assertRaises(subsidy.Replay):
                b.verify(challenge.id, 'esp32-a', nonce)
            a.close()
            b.close()


if __name__ == '__main__':
    unittest.main()
