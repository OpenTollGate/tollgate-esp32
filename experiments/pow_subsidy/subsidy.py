"""Opt-in proof-of-work subsidy prototype.

Issues a challenge, verifies a SHA-256 proof of work bound to one client,
and records a *local* voucher worth `value_seconds` of time.

This is NOT Cashu. A voucher is a row in a local SQLite table; nothing here
mints, serialises, or redeems ecash, and nothing here is wired to the
TollGate access-control path. `redeem()` only marks the local row spent.
"""

import hashlib
import os
import secrets
import sqlite3
import time
from dataclasses import dataclass

SCHEMA = """
CREATE TABLE IF NOT EXISTS challenges (
    id TEXT PRIMARY KEY,
    client_id TEXT NOT NULL,
    challenge TEXT NOT NULL,
    issued_at REAL NOT NULL,
    used_at REAL
);
CREATE TABLE IF NOT EXISTS vouchers (
    id TEXT PRIMARY KEY,
    client_id TEXT NOT NULL,
    value_seconds INTEGER NOT NULL,
    issued_at REAL NOT NULL,
    redeemed_at REAL
);
CREATE INDEX IF NOT EXISTS vouchers_client ON vouchers (client_id, issued_at);
"""


class SubsidyError(Exception):
    pass


class Replay(SubsidyError):
    pass


class BindingMismatch(SubsidyError):
    pass


class Expired(SubsidyError):
    pass


class InvalidProof(SubsidyError):
    pass


class Capped(SubsidyError):
    pass


@dataclass(frozen=True)
class Challenge:
    id: str
    challenge_hex: str
    expires_at: float
    difficulty_bits: int


@dataclass(frozen=True)
class Voucher:
    id: str
    client_id: str
    value_seconds: int


class Issuer:
    """Default-off. Every refusal is an exception, never a silent no-op."""

    def __init__(
        self,
        path,
        *,
        enabled=False,
        difficulty_bits=20,
        ttl_seconds=300,
        window_seconds=86400,
        per_client_cap=3,
        global_cap=4,
        value_seconds=60,
        clock=time.time,
    ):
        if not enabled:
            raise PermissionError('PoW subsidy is disabled (opt-in only)')
        if difficulty_bits < 1:
            raise ValueError('difficulty_bits must be >= 1')
        self.path = str(path)
        self.difficulty_bits = difficulty_bits
        self.ttl_seconds = ttl_seconds
        self.window_seconds = window_seconds
        self.per_client_cap = per_client_cap
        self.global_cap = global_cap
        self.value_seconds = value_seconds
        self._clock = clock
        self._db = sqlite3.connect(self.path)
        self._db.executescript(SCHEMA)
        try:
            os.chmod(self.path, 0o600)
        except OSError:
            pass

    def close(self):
        self._db.close()

    # -- issuance -----------------------------------------------------
    def issue_challenge(self, client_id):
        client_id = _require_client(client_id)
        now = self._clock()
        self._enforce_caps(client_id, now)
        challenge_id = secrets.token_hex(16)
        nonce = secrets.token_bytes(32).hex()
        with self._db:
            self._db.execute(
                'INSERT INTO challenges (id, client_id, challenge, issued_at) '
                'VALUES (?, ?, ?, ?)',
                (challenge_id, client_id, nonce, now),
            )
        return Challenge(
            id=challenge_id,
            challenge_hex=nonce,
            expires_at=now + self.ttl_seconds,
            difficulty_bits=self.difficulty_bits,
        )

    def _enforce_caps(self, client_id, now):
        start = now - self.window_seconds
        mine = self._db.execute(
            'SELECT COUNT(*) FROM vouchers WHERE client_id = ? AND issued_at > ?',
            (client_id, start),
        ).fetchone()[0]
        if mine >= self.per_client_cap:
            raise Capped('per-client cap reached for this window')
        total = self._db.execute(
            'SELECT COUNT(*) FROM vouchers WHERE issued_at > ?', (start,)
        ).fetchone()[0]
        if total >= self.global_cap:
            raise Capped('global cap reached for this window')

    # -- verification -------------------------------------------------
    def verify(self, challenge_id, client_id, nonce):
        client_id = _require_client(client_id)
        if not isinstance(nonce, int) or not 0 <= nonce < 1 << 64:
            raise InvalidProof('nonce must be an unsigned 64-bit integer')
        row = self._db.execute(
            'SELECT client_id, challenge, issued_at, used_at FROM challenges '
            'WHERE id = ?',
            (challenge_id,),
        ).fetchone()
        if row is None:
            raise InvalidProof('unknown challenge')
        owner, challenge_hex, issued_at, used_at = row
        if used_at is not None:
            raise Replay('challenge already spent')
        if owner != client_id:
            raise BindingMismatch('challenge issued to a different client')
        if self._clock() > issued_at + self.ttl_seconds:
            raise Expired('challenge lifetime elapsed')
        if not _proves_work(challenge_hex, client_id, nonce, self.difficulty_bits):
            raise InvalidProof('insufficient proof of work')

        voucher_id = secrets.token_hex(16)
        with self._db:
            # Compare-and-set: two concurrent verifies cannot both win.
            updated = self._db.execute(
                'UPDATE challenges SET used_at = ? WHERE id = ? AND used_at IS NULL',
                (self._clock(), challenge_id),
            ).rowcount
            if updated != 1:
                raise Replay('challenge already spent')
            self._db.execute(
                'INSERT INTO vouchers (id, client_id, value_seconds, issued_at) '
                'VALUES (?, ?, ?, ?)',
                (voucher_id, client_id, self.value_seconds, self._clock()),
            )
        return Voucher(id=voucher_id, client_id=client_id, value_seconds=self.value_seconds)

    # -- redemption (LOCAL bookkeeping only) --------------------------
    def redeem(self, voucher_id, client_id):
        client_id = _require_client(client_id)
        row = self._db.execute(
            'SELECT client_id, value_seconds, redeemed_at FROM vouchers WHERE id = ?',
            (voucher_id,),
        ).fetchone()
        if row is None:
            raise InvalidProof('unknown voucher')
        owner, value_seconds, redeemed_at = row
        if owner != client_id:
            raise BindingMismatch('voucher belongs to a different client')
        if redeemed_at is not None:
            raise Replay('voucher already redeemed')
        with self._db:
            updated = self._db.execute(
                'UPDATE vouchers SET redeemed_at = ? WHERE id = ? AND redeemed_at IS NULL',
                (self._clock(), voucher_id),
            ).rowcount
            if updated != 1:
                raise Replay('voucher already redeemed')
        return value_seconds


def _require_client(client_id):
    if not isinstance(client_id, str) or not client_id.strip():
        raise ValueError('client_id must be a non-empty string')
    if len(client_id) > 64:
        raise ValueError('client_id too long')
    return client_id


def _proves_work(challenge_hex, client_id, nonce, bits):
    prefix = bytes.fromhex(challenge_hex) + client_id.encode()
    digest = hashlib.sha256(prefix + nonce.to_bytes(8, 'big')).digest()
    return int.from_bytes(digest, 'big') >> (256 - bits) == 0
