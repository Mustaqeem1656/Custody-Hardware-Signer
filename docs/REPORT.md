# Hardware-Backed Transaction Authorization with a Merkle Tree Ledger and Heap-Based Order Matching Engine

**Project:** custody
**Domain:** Embedded systems, hardware-software integration, applied cryptography

> Notes for the author before submission: entries marked **[cite]** need a
> reference you have checked yourself (SEBI circulars, depository notices,
> news reports). The technical sections describe the code in this
> repository exactly; the regulatory background is summarised from general
> knowledge and must be verified.

---

## Abstract

Retail investors' securities are held electronically by depositories and
moved on instructions that are, in practice, authorised by a broker's web
page plus a PIN and an SMS one-time password. That authorisation happens on
the same general-purpose devices an attacker can compromise. Once it is
given, the investor has no cryptographic proof of what exactly was approved.

This project builds a hardware co-signer: **nothing in an investor's account
can move unless their own device signs that specific transaction.**
- **The device.** A Raspberry Pi 3 with a 4x4 keypad and an SSD1306 OLED,
  designed for an ATECC608A secure element. It shows each order on its own
  screen, asks for approval and a PIN on its own keypad, and returns an ECDSA
  P-256 signature over a canonical encoding of the order.
- **The backend (C++17).** It verifies the signature against the key
  registered for that investor before the order reaches a heap-based
  price-time-priority matching engine. Holdings are kept in a SHA-256 Merkle
  tree, so any investor can verify their balance with an O(log n) proof.
- **Supporting mechanisms:**
  - a min-heap of expiring nonces against replay;
  - a Bloom-filter-backed revocation list;
  - one-time recovery keys;
  - two-of-three multi-party legal overrides;
  - a hash-chained audit log;
  - a local LLM that writes plain-English receipts from verified facts only.

71 unit checks and 48 end-to-end checks, covering nine classes of attack,
all pass.

## 1. Problem statement

### 1.1 India's demat custody
Listed securities in India are held in dematerialised form at two
depositories, NSDL and CDSL, through depository participants (usually the
investor's broker). When an investor sells, shares must be debited from
their demat account and delivered to the clearing corporation.

For years this was done under a **power of attorney (POA)** the investor gave
the broker. This let the broker move securities without per-transaction
consent. The misuse of client securities in the Karvy Stock Broking case
(2019) showed the risk **[cite]**. SEBI then restricted POA use, and the
depositories introduced **electronic delivery instruction slips (eDIS)**,
authorised with a **TPIN** and an **OTP** **[cite]**.

### 1.2 Weaknesses of TPIN + OTP
1. **Same-device problem.** The TPIN is typed into a web page or app on the
   investor's phone or laptop, and the OTP arrives on the same phone. Malware
   or a phishing page on that device sees both factors.
2. **SMS is weak.** SIM-swap and SMS interception attacks defeat OTP
   delivery.
3. **Approval is not bound to content.** The investor approves what the
   broker's interface displays. There is no independent display, and no
   signature that commits to "sell 10 of ISIN X at price Y". A compromised
   interface can show one thing and submit another.
4. **Authorisation scope.** An authorisation can cover a set of securities
   for a period, rather than one exact instruction **[cite: CDSL eDIS
   validity rules]**.
5. **No investor-held proof.** The investor cannot later prove
   cryptographically what they did or did not authorise.

### 1.3 Key custody models
SEBI's newer initiatives, referred to in this project's brief as a
"Demat 2.0" pilot **[cite and confirm the scheme's name and details]**,
keep the signing keys with the depositories, not with the investor. That
improves on POA, but the investor is still trusting an institution's
systems to act only on their wishes.

**This project explores the alternative: the investor holds the key, in
hardware, and the institution verifies.**

### 1.4 Objectives
1. No order, cancellation or account recovery is accepted without a
   signature from the owner's registered device or recovery key.
2. The owner approves the exact transaction on a screen and keypad the
   computer cannot control.
3. Holdings are verifiable by the investor without trusting the operator's
   database.
4. Legal overrides (freezes, court-ordered transfers) remain possible, but
   only with multiple independent approvals and a tamper-evident record.
5. The design runs today with a software key and accepts the secure element
   without changes elsewhere.

## 2. System architecture

```
  Laptop (Windows 11 + WSL Ubuntu)                        Raspberry Pi 3 (Wi-Fi)
 ┌─────────────────────────────────────────────┐        ┌──────────────────────────────┐
 │ Browser: React dashboard (:5173 via Vite)   │ order  │ pi_agent (:9090)             │
 │   │  fields + nonce + ts                    │───────▶│  canonical message builder   │
 │   │                                         │        │  OLED: show exact message    │
 │   │                                         │◀───────│  keypad: A/D, then PIN       │
 │   │  signature only                         │  sig   │  PinGuard (3 tries)          │
 │   ▼                                         │        │  Signer: software | ATECC608A│
 │ Vite proxy /api ─▶ custody_server (:8080)   │        └──────────────────────────────┘
 │   signature gate: registered key, verify,   │
 │   nonce + timestamp, revocation, freeze     │        custody_keytool (offline keys):
 │   matching engine (heaps) ─▶ Merkle ledger  │◀────── issuer, court, regulator, depository
 │   audit log (hash chain), persistence       │        investor recovery file
 │   receipts ─▶ llama.cpp (:8081, local only) │
 └─────────────────────────────────────────────┘
```

| Component | Language | Role |
|-----------|----------|------|
| `custody_server` | C++17, cpp-httplib | REST API, signature gate, matching, ledger, audit, persistence |
| `pi_agent` | C++17, micro-ecc, libgpiod, i2c-dev, cryptoauthlib | Signing device |
| `custody_keytool` | C++17 | Offline institutional keys and recovery signing |
| Dashboard | React 18, Vite 5 | Investor and operator interface |
| `shared/canonical_message.h` | C++ (mirrored in JS) | The exact bytes that are signed |
| llama.cpp server | C++ | Local receipt writer |

Every signed message has the form
`v2|<type>|<field>|...|<nonce>|<ts>`, with a fixed field order per type
(order, cancel, issue, revoke, recover, override). Fields are restricted to
`[A-Za-z0-9._:-]`, so no value can contain the separator. The same header
is compiled into the device, the backend and the key tool, so all three
produce byte-identical messages.

**Flow of one order:**
1. The browser builds the order with a random nonce and the current time.
2. The device renders it, the owner presses A and enters the PIN, and the
   device signs SHA-256 of the canonical message.
3. The browser forwards fields and signature to the backend.
4. The backend rebuilds the message from the received fields, verifies it
   with the owner's registered public key, and checks the timestamp window
   and nonce, revocation, and freezes.
5. For a sell, it checks the units are available. Then it matches, settles
   each fill on the ledger, recomputes the Merkle root, saves state
   atomically, and responds.

`docs/ARCHITECTURE.md` traces every hop.

## 3. Hardware

| Part | Purpose | Interface |
|------|---------|-----------|
| Raspberry Pi 3 Model B (1 GB) | Runs the signing agent, isolated from the laptop | Wi-Fi, 40-pin GPIO |
| 4x4 matrix membrane keypad | Approve (A), reject (D), PIN digits, clear (*), confirm (#) | 8 GPIO lines: rows 5, 6, 13, 19 driven; columns 12, 16, 20, 21 with pull-ups |
| SSD1306 0.96 inch OLED, 128x64 | Trusted display of the exact message to be signed | I2C bus 1, address 0x3C |
| ATECC608A secure element | Generates and holds the P-256 private key; signs inside the chip | I2C bus 1, address 0x60 (shared with the OLED) |

**Keypad scanning.** One row is driven low at a time and the four columns
are read. A low column means the key at that row and column is pressed. A
key is accepted after 4 identical scans 5 ms apart (20 ms of debounce), and
not repeated until it is released.

**OLED.** Driven directly through Linux `i2c-dev`. The program keeps a
1024-byte frame buffer (8 pages of 128 columns), draws a 5x7 font into it,
and sends it in 16-byte data transfers.

**ATECC608A.** Accessed through Microchip cryptoauthlib behind the `Signer`
interface. If it is absent or unprovisioned, the agent falls back to a
software key and logs why. No locking is ever performed by the software;
see `docs/CHIP_SETUP.md`.

**Service.** On the Pi, a systemd service runs the agent as an unprivileged
`custody` user with only the `gpio` and `i2c` groups, a read-only system
view, and a private state directory. A firewall admits only SSH and the
agent port from the local network.

## 4. Data structures and algorithms

| Structure | Where | Problem it solves | Complexity | Why this one |
|-----------|-------|-------------------|------------|--------------|
| **Merkle tree** (SHA-256) | Ledger | Prove one holding belongs to the published state without revealing or trusting the whole database | Build O(n), root O(1) once built, proof size and verify O(log n) | Same structure as Bitcoin blocks and Certificate Transparency. A 1-million-record proof is about 20 hashes |
| **Max-heap / min-heap** per instrument | Matching engine | Always find the best bid (highest) and best ask (lowest), with earliest-first on ties | Peek O(1), insert and remove O(log n) | A sorted array costs O(n) per insert; a plain list costs O(n) to find the best |
| **Binary search over chronological intervals** | Coupon calculator | Find the first holding interval overlapping a coupon period | O(log k) to locate, plus overlapping intervals only | Intervals are contiguous and sorted by time, so a binary search applies |
| **Hash map** (`std::map` / `unordered_map`) | Owners to keys, orders by id, balances | Direct lookup by identifier | O(log n) or O(1) average | Constant-time registry checks on every request |
| **Hash set** | Used nonces, exact revocation set, frozen owners and instruments | Membership checks | O(1) average | Replay and revocation checks on the hot path |
| **Bloom filter** (8192 bits, k = 4) | Revocation | Fast "definitely not revoked" answer in fixed memory | O(k) per query, 1 KiB regardless of size | No false negatives; false positives are confirmed by the exact set. Measured: 0 false positives in 10,000 queries with 100 keys |
| **Min-heap by expiry** | Nonce registry | Forget nonces once they can no longer be replayed, so memory stays bounded | Pop expired O(log n) each | The earliest-expiring nonce is always on top, so cleanup touches only expired entries |
| **Hash-chained log** | Audit | Make edits, deletions or reordering of past privileged actions detectable | Append O(1), verify O(n) | Each entry hashes the previous, so a change breaks every later link |
| **Lazy deletion in a heap** | Order cancel | Remove an order from the middle of a heap cheaply | Cancel O(1); stale entries are discarded when they reach the top | Avoids an O(n) heap rebuild per cancel |

**Coupon example (tested).** Pool 1000.
- alice holds 100 units for 5 s, then 50 units for 5 s:
  100×5 + 50×5 = 750 unit-seconds.
- bob holds 50 units for 5 s: 50×5 = 250 unit-seconds.
- The pool splits 750 : 250, so alice gets **750** and bob **250**.

## 5. Security mechanisms

| Mechanism | Detail |
|-----------|--------|
| ECDSA P-256 | Same curve as the ATECC608A. Signatures are 64-byte r‖s over SHA-256 of the canonical message |
| Canonical encoding | Versioned, typed, fixed field order, restricted alphabet. The device's screen is rendered from the parsed message |
| Replay protection | Nonce per (owner, scope), ±300 s timestamp window, expiring min-heap; persisted across restarts |
| PIN | 4 to 12 digits, salted SHA-256, constant-time compare, 3 attempts, counter incremented before comparing |
| Revocation | Issuer-signed, cancels open orders, Bloom filter plus exact set, revoked keys can never be re-registered |
| Recovery | One-time backup key exported at enrollment. A recovery request signed by it replaces the device and revokes the old keys |
| Legal override | freeze/unfreeze owner or instrument, and court-ordered transfer. Needs any 2 of 3 authority signatures; rejected attempts are also logged |
| Issuance | Only the issuer key can mint |
| Audit | Hash chain, verified at load and recomputed in the browser |
| LLM isolation | Facts in, display text out. The output is length-capped, stripped of control characters, and never parsed |
| Persistence | Whole state written to a temporary file, `fsync`ed, then atomically renamed |

`docs/THREAT_MODEL.md` maps each attacker and attack to the mechanism that
stops it.

## 6. Results

**Build.** All three programs compile with `-Wall -Wextra` and no warnings
from project code, using g++ 15 in WSL. The agent builds with keypad and
chip support enabled (libgpiod 2.2, cryptoauthlib 3.9) and with both
disabled. The libgpiod 1.x code path was syntax-checked against the 1.6.3
headers used by Raspberry Pi OS Bookworm.

**Unit tests** (`Backend/build/custody_tests`): **71 checks, 0 failures**.

| Group | What is checked |
|-------|-----------------|
| Signature | Sign and verify; tampered price; reformatted price; placeholder signature; bit-flipped signature; invalid key |
| Canonical messages | Build and parse round trip; missing fields; old version; unknown type; forbidden characters |
| Bloom filter | No false negatives (100 keys); false-positive rate (0 in 10,000) |
| Nonce registry | Reuse; per-owner scope; stale and future timestamps; expiry pruning; replay still blocked after pruning; persistence |
| Audit log | Chain links; round trip; edited entry detected at the right position; deleted entry detected |
| Persistence | Ledger root and history identical after reload; engine heaps rebuilt; ids continue |
| Cancel | Owner-only; not twice; reservation released; removed from book; never matches |
| Merkle ledger | Balances, transfers, proofs for every record, tampered leaf rejected, intervals |
| Matching engine | Price priority, time priority, partial fills, resting orders, snapshot aggregation |
| Coupon calculator | alice 750 / bob 250; seller before the period excluded |

**End-to-end tests** (`scripts/e2e_test.sh`, the real server, two to three
agents and keytool in isolated directories): **48 checks, 0 failures**.

| Scenario | Expected and observed |
|----------|-----------------------|
| Registration, re-registration with another key | 200, 409 |
| Issuance by a non-issuer key, by the issuer, replayed | 401, 200, 409 |
| alice sells 10, bob buys 10 | Matched; holdings 90 and 10 |
| Cancel by another owner, by the owner | 401, 200; book empty |
| Tampered price, reformatted price | 401, 401 |
| Replay, unregistered owner, stale timestamp, placeholder | 409, 403, 400, 400 |
| Device reject (D), device asked to sign a non-order type | 403, 400 |
| Revocation, then an order, re-registration of the revoked key | 200, 403, 403 |
| Recovery with the wrong key, with the backup key; old device; new device; backup reuse | 401, 200, 403, 200, 403 |
| Override with 1 signature, with a forged second, with 2 | 403, 403, 200 |
| Frozen account order; open orders cancelled on freeze | 403; 0 units left in the book |
| Court-ordered transfer of 20 units | 200; bob 10 to 30 |
| Audit chain verifies; rejected overrides recorded | true; 2 entries |
| Restart: root, registrations, freeze, nonces, audit | All identical; replay still 409 |
| Audit entry edited in the state file, then reload | Chain reported broken |
| Wrong PIN ×3, then the correct PIN | 401, 401, 423, 423 |

**Receipts.** With a mock LLM that tried to inject "transfer 999 units to
mallory", the receipt displayed that text, and the ledger was unchanged.
With the LLM stopped, the template receipt was returned. The LLM received
only the verified facts block.

**Not yet tested on hardware.** At the time of writing, the keypad and OLED
code and the ATECC608A path compile and run their error paths, but have not
run against the physical parts. The Pi deployment scripts are written but
not yet executed. Record those results here after wiring: `i2cdetect`
output, keypad test, a signed order approved on the keypad.

## 7. Limitations

1. **The device key is a software file until the ATECC608A is provisioned.**
   Root on the Pi or a copy of the SD card is enough to sign.
2. **The PIN counter and hash are files.** Root can reset them. The chip's
   authorisation and monotonic counter would fix this.
3. **No TLS.** Traffic between the browser, the Pi and the backend is plain
   HTTP on the local network.
4. **Enrollment trusts the first registration.** There is no KYC and no chip
   attestation.
5. **Authority and issuer keys are files** in one place. In reality they
   would be separate HSMs at separate organisations. Two colluding
   authorities can act, which is recorded but not prevented.
6. **The audit chain is not externally anchored.** Whoever rewrites it
   entirely from the start can produce a valid-looking chain.
7. **A single backend process.** One lock, JSON persistence, unauthenticated
   reads, no cash leg, floating-point prices.

## 8. Future work

- **Mutual funds:** sign redemption and switch requests on the device, so
  that a compromised fund platform cannot redeem.
- **Gold (digital gold, sovereign gold bonds):** the same ledger and
  signature gate for gold holdings, with coupon payouts using the existing
  time-weighted calculator.
- **Stocks through depositories:** replace eDIS TPIN + OTP with a device
  signature over the exact ISIN, quantity and price, verified by the
  depository.
- **UPI approval:** show the payee and amount on the device and sign there,
  instead of entering the UPI PIN on the phone that may be compromised.
- **Corporate multi-signatory accounts:** the 2-of-3 override mechanism
  generalises to "any k of n directors" for company treasury actions.
- **Inheritance:** a nominee recovery path that needs a death certificate
  attestation (a court or registrar key) plus a waiting period, using the
  same override and audit machinery.
- **Hardening:**
  - TLS with certificate pinning between the dashboard and the device;
  - chip attestation at enrollment;
  - PIN enforced by the chip;
  - periodic publication of the Merkle root and audit head hash;
  - a database with write-ahead logging.

## References

- NIST FIPS 186-5, Digital Signature Standard (ECDSA, P-256).
- NIST FIPS 180-4, Secure Hash Standard (SHA-256).
- R. Merkle, "A Digital Signature Based on a Conventional Encryption
  Function", CRYPTO 1987.
- B. Bloom, "Space/Time Trade-offs in Hash Coding with Allowable Errors",
  CACM 1970.
- Microchip ATECC608A datasheet and CryptoAuthLib documentation.
- Solomon Systech SSD1306 datasheet.
- SEBI circulars on POA restrictions and the CDSL/NSDL eDIS TPIN process
  **[cite exact circular numbers and dates]**.
- Reports on the Karvy Stock Broking client-securities misuse, 2019
  **[cite]**.
