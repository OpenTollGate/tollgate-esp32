# PoW subsidy prototype (default off)

A small, tested **local** opt-in subsidy: a device asks for a challenge, does
SHA-256 work on it, and the issuer records a short-lived voucher worth
`value_seconds` of access. Default posture is **refuse**: constructing an
issuer without `enabled=True` raises, so an unconfigured build cannot issue
anything.

**This is not Cashu and it is not wired to access control.** A voucher is a
row in a local SQLite table. Nothing here mints, serialises or redeems ecash,
and `Issuer.redeem()` only marks a local row spent — it does not grant network
access, extend a session, or talk to a mint. Wiring it into the captive portal
is unimplemented work, listed under *Gaps* below.

## Why this shape

Difficulty friction, not Sybil resistance. A cheap challenge with a hard cap
lets a hobbyist ESP32 earn a little subsidised time without a wallet, an
account, or a mainnet payment. Caps and expiry are the safety limits; the PoW
only makes bulk claiming cost more than it returns.

## Layout

| Path | What |
|---|---|
| `subsidy.py` | issuer: challenge, verify, local voucher, caps |
| `test_subsidy.py` | 11 tests, `unittest` |
| `gen_vectors.py` | emits `vectors.txt` from the Python issuer's own verdicts |
| `c/subs_pow.c` | device-side verifier, mbedtls (the ESP-IDF crypto) |
| `c/test_subs_pow.c` | refusal cases |
| `c/test_vectors.c` | replays `vectors.txt` through C |
| `c/Makefile` | `make test` |

## Protocol

```
issue(client_id) -> (challenge_id, challenge_hex, expires_at, bits)
work            : sha256(challenge_bytes || client_id_bytes || nonce_be64)
                  must have `bits` leading zero bits
verify(id, client_id, nonce) -> voucher{client_id, value_seconds}
```

The client id is inside the hash, so a challenge is useless to anyone it was
not issued to. The challenge row is spent with a compare-and-set `UPDATE ...
WHERE used_at IS NULL`, so two handles (or two threads) cannot both win.

## Run

```sh
cd experiments/pow_subsidy
python3 -m unittest -v          # 11 tests
python3 gen_vectors.py > vectors.txt
make -C c test                  # C verifier vs those vectors
```

The Python defaults are `difficulty_bits=20` (tuned for real hardware); the
tests pass `difficulty_bits=8` so they run in milliseconds.

## Limits, stated plainly

- **Local ledger only.** No mint, no ecash, no token format. A voucher is not
  money and cannot be spent anywhere.
- **Not integrated.** `tollgate_api.c` / `mcp_handler.c` do not call this. No
  endpoint issues a challenge and no portal grants access on a voucher.
- **`client_id` is asserted, not authenticated.** A device that lies about its
  id just gets a different bucket; the per-client cap is per claimed id, so the
  *global* cap is the real bound. Authenticating identity is out of scope.
- **No mainnet spend, and nothing to spend.** This design never pays a fee.
- **Cross-compiled, not run on device.** `c/subs_pow.c` compiles clean for
  `xtensa-esp32-elf-gcc 14.2.0` (`-Wall -Wextra -Werror -Os`), but only against
  a stub of the mbedtls header: ESP-IDF is not installed on this host, so there
  was no real `md.h` to include and no board to flash. The host tests exercise
  the logic; the target check covers compilation only.
- **Clock is injected, not trusted.** Expiry and windowing use caller-supplied
  time; on a device with a bad clock, treat caps as advisory.
- **Not reusing `sw_miner.c`.** That loop hashes a Bitcoin header against a
  stratum target and cannot produce a challenge proof: it has no client
  binding, no challenge nonce and a different target comparison. Reusing it
  would have meant bolting a second hash preimage onto it.
