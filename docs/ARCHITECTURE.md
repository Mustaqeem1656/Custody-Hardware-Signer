# custody: Architecture

A hardware co-signer for financial assets. **Nothing in an investor's
account can move unless their own device signs that exact transaction.**

Related documents:
- `docs/THREAT_MODEL.md`: attackers and defences
- `docs/HARDWARE.md`: wiring
- `docs/CHIP_SETUP.md`: ATECC608A
- `docs/DEMO.md`: demo script
- `docs/REPORT.md`: project report
- `docs/LEARN.md`: course for the viva

---

## 1. The whole system

```
┌──────────────────────────── Laptop: Windows 11 ─────────────────────────────┐
│                                                                             │
│  Browser  http://localhost:5173                                             │
│  ┌──────────────────────────────────────────┐                               │
│  │ React dashboard                          │   (A) /api/*  same origin     │
│  │ Holdings Orders Book Ledger Coupons      │──────────────┐                │
│  │ Devices Overrides Audit Receipts         │              │                │
│  └───────────────┬──────────────────────────┘              ▼                │
│                  │ (B) direct, cross-origin     Vite dev server :5173       │
│                  │     http://<device>/sign     (Node.js) proxy /api ──┐    │
│                  │                                                     │    │
│  ┌───────────────┼──────────── WSL 2: Ubuntu ──────────────────────────┼──┐ │
│  │               │                                                     ▼  │ │
│  │               │        custody_server :8080 (C++17, cpp-httplib)       │ │
│  │               │         ├ input validation        ├ MatchingEngine     │ │
│  │               │         ├ signature gate          │   (heaps)          │ │
│  │               │         │  registry, verify,      ├ MerkleLedger       │ │
│  │               │         │  nonces, revocation,    ├ CouponCalculator   │ │
│  │               │         │  freezes                ├ AuditLog (chain)   │ │
│  │               │         ├ data/state.json (atomic) └ ReceiptWriter ──┐ │ │
│  │               │         └ data/trust.json (public keys only)         │ │ │
│  │               │                                                      ▼ │ │
│  │               │        HTTPS ─▶ hosted LLM API, Groq (receipts) ◀────┘ │ │
│  │               │        custody_keytool + ~/custody-keys (offline keys) │ │
│  │               │        pi_agent :9091 (simulated second device)        │ │
│  │               │                                                        │ │
│  └───────────────┼────────────────────────────────────────────────────────┘ │
└──────────────────┼──────────────────────────────────────────────────────────┘
                   │ Wi-Fi, local network (ufw: only SSH and :9090 from the LAN)
┌──────────────────▼──────────── Raspberry Pi 3: the investor's device ───────┐
│  systemd: custody-agent.service (user custody, groups gpio + i2c only)      │
│  pi_agent :9090                                                             │
│   ├ /pubkey, /sign (CORS allow list = dashboard origin)                     │
│   ├ canonical message builder (shared/canonical_message.h)                  │
│   ├ StatusDisplay ── Ssd1306Display ── I2C bus 1, 0x3C ── OLED 128x64       │
│   ├ PinInput ─────── KeypadPinInput ── GPIO 5,6,13,19 / 12,16,20,21 ─ keypad│
│   ├ PinGuard: salted PIN hash, 3 tries, counter on disk                     │
│   └ Signer (THE SEAM)                                                       │
│        ├ AteccSigner ── I2C bus 1, 0x60 ── ATECC608A (key never leaves)     │
│        └ SoftwareSigner ── /var/lib/custody/device_key.priv (dev fallback)  │
└─────────────────────────────────────────────────────────────────────────────┘
```

**Arrows that never exist:**
- The private key never leaves the Signer (on the chip, physically cannot).
- The PIN never leaves the keypad's wires.
- Institutional private keys never leave `~/custody-keys` and keytool.

## 2. Components

### 2.1 Backend: `custody_server` (`Backend/`)
- **MerkleLedger** (`ledger.cpp`): balances per `owner|instrument`, a
  SHA-256 Merkle root over every record, O(log n) inclusion proofs, and
  holding intervals per owner. A synthetic `ISSUER` mints units.
- **MatchingEngine** (`matching_engine.cpp`): per instrument, a max-heap of
  bids and a min-heap of asks, with price-time priority and partial fills.
  Cancels use lazy deletion.
- **CouponCalculator** (`coupon_calculator.cpp`): pro-rata payout by
  units × seconds, using binary search over chronological intervals.
- **Signature gate** (`main.cpp` + `signature.cpp`): rebuilds the canonical
  message from the received fields and verifies ECDSA P-256 with micro-ecc
  against the right key. Which key depends on the request type:

  | Request | Verified against |
  |---------|------------------|
  | order, cancel | owner's device key |
  | issue, revoke | issuer key |
  | recover | owner's backup key |
  | override | any 2 of court, regulator, depository |

- **NonceRegistry** (`nonce_registry.h`): a hash set plus a min-heap by
  expiry, with a ±300 s timestamp window.
- **Revocation:** a `BloomFilter` (`bloom_filter.h`, 8192 bits, k = 4),
  backed by an exact set.
- **AuditLog** (`audit_log.cpp`): hash-chained entries for register, issue,
  revoke, recover, override and rejected override.
- **ReceiptWriter** (`receipts.cpp`): sends seven whitelisted facts (instrument,
  side, units, price, matched units, time, signature status) to a hosted
  OpenAI-compatible LLM API (default Groq, Llama). Config and API key come
  from `Backend/.env`, which the browser never sees. No key, an API error or
  more than 5 seconds means the template receipt is used.
- **Persistence:** the whole state goes to `data/state.json` (written to a
  temporary file, `fsync`ed, then renamed), and is reloaded and the audit
  chain verified on start.

### 2.2 Signing device: `pi_agent` (`pi-agent/`)
- **Signer interface** (`signer.h`): `publicKeyHex()` and `sign(message)`.
  Implementations are `AteccSigner` (chip) and `SoftwareSigner` (file, dev
  only). Chosen by `signer = software | atecc | auto`.
- **PinInput interface:** `TerminalPinInput` or `KeypadPinInput` (4x4 matrix
  via libgpiod, 20 ms debounce). Keys: A approve, D reject, digits for the
  PIN, * clear, # confirm.
- **StatusDisplay interface:** `ConsoleDisplay` or `Ssd1306Display` (i2c-dev,
  5x7 font, 21 × 8 characters).
- **Review screen** (`device_ui.h`): generated by parsing the exact canonical
  message to be signed. It shows side, units, instrument, price, owner and
  an 8-hex hash.
- **PinGuard:** salted SHA-256 PIN hash, 3 attempts. The counter is
  incremented before comparing; a missing counter file means locked.
- **Modes:** normal server, `--make-recovery FILE`, `--test-keypad`,
  `--test-oled`, `--chip-info`, `--chip-genkey`. It never locks the chip.
- **Config:** `/etc/custody/agent.conf` (see `deploy/agent.conf.example`),
  with flags overriding it.

### 2.3 Key tool: `custody_keytool` (`Backend/tools/keytool.cpp`)
`init-trust` creates the issuer, court, regulator and depository keys in
`~/custody-keys` (mode 0600) and writes only their public keys to
`data/trust.json`. Its other commands are `build` (canonical message),
`sign`, `verify` and `pubkey`. It also signs with a recovery file.

### 2.4 Dashboard (`Frontend/`)
- **Holdings:** positions, intervals, and issuer-signed minting.
- **Orders:** sign on the device, then submit; Cancel button; the
  compromised-browser demo switch; the expected hash.
- **Order book:** bids and asks.
- **Ledger:** Merkle root and proofs, recomputed in the browser.
- **Coupons:** the payout calculator.
- **Devices:** registry, issuer-signed revoke, recovery onto a new device.
- **Overrides:** 2-of-3 authority signature collection.
- **Audit:** the log, verified by the server and recomputed in the browser.
- **Receipts:** LLM or template receipts per order.
- **Device bar:** editable host:port per owner (saved in browser storage), with quick picks for the Pi and localhost:9090.
- **Tab layout (2026-12-14):** the panels above are grouped into 4 sidebar tabs: Device (Devices), Trade (Orders left, Order book right), Portfolio (Holdings, Coupons, Receipts), Ledger (Merkle root and proof, Audit, Overrides). Opens on Trade.

`SignedRequest.jsx` shows the exact message, a countdown for the timestamp
window, and the keytool command to run. The browser never holds
institutional keys.

### 2.5 Shared format (`shared/canonical_message.h`, mirrored in `Frontend/src/api.js`)
```
v2|order|owner_id|instrument|side|units|price|nonce|ts
v2|cancel|owner_id|order_id|nonce|ts
v2|issue|owner_id|instrument|units|nonce|ts
v2|revoke|owner_id|public_key|nonce|ts
v2|recover|owner_id|new_public_key|new_backup_key|nonce|ts
v2|override|action|subject|instrument|units|to_owner|case_ref|nonce|ts
```
Fields are raw strings from `[A-Za-z0-9._:-]`, so a field can never contain
`|`.

## 3. API

| Method | Path | Signed by | Purpose |
|--------|------|-----------|---------|
| POST | `/api/register` | (dev enrollment) | owner, device key and optional backup key |
| GET | `/api/register?owner_id=` | | Device status: active, revoked or none; frozen |
| GET | `/api/devices` | | All registrations |
| POST | `/api/issue` | issuer | Mint units |
| POST | `/api/orders` | device | Verify, match, settle |
| POST | `/api/orders/cancel` | device | Cancel an open order |
| GET | `/api/orders?owner_id=` | | History |
| POST | `/api/admin/revoke` | issuer | Revoke a device and cancel its orders |
| POST | `/api/recover` | backup key | Replace the device and revoke the old keys |
| POST | `/api/override` | 2 of 3 authorities | Freeze, unfreeze or court transfer |
| GET | `/api/audit` | | Log and chain verification |
| GET | `/api/status` | | Trust, freezes, nonce and Bloom statistics |
| GET | `/api/holdings`, `/api/orderbook`, `/api/ledger/root`, `/api/ledger/proof` | | Reads |
| POST | `/api/coupon/calculate` | | Payouts |
| GET / POST | `/api/receipts`, `/api/receipts/generate`, `/api/receipts/llm` | | Receipts |

**Status codes:**

| Code | Meaning |
|------|---------|
| 400 | Malformed input, or a stale or future timestamp |
| 401 | Bad signature or wrong PIN |
| 403 | Not registered, revoked, frozen, under quorum, or rejected on the device |
| 404 | Unknown route or resource |
| 408 | Device timeout |
| 409 | Replay, conflict, or insufficient units |
| 423 | Device locked |
| 500 | Server fault |
| 503 | Trust not configured |

Device endpoints: `GET /pubkey` and `POST /sign` (types order and cancel
only).

## 4. How to start everything

**Once:**
- **Ubuntu:** build and create the institutional keys:
  ```
  cd "/mnt/c/Users/Mustaqeem/Hardware Signing Device"
  cmake -S Backend -B Backend/build && cmake --build Backend/build -j4
  cmake -S pi-agent -B pi-agent/build && cmake --build pi-agent/build -j4
  ./Backend/build/custody_keytool init-trust ~/custody-keys Backend/data
  ```
- **PowerShell:** install the dashboard's dependencies:
  ```
  cd "C:\Users\Mustaqeem\Hardware Signing Device\Frontend"
  npm install
  ```

**Every session:**

| Terminal | Command |
|----------|---------|
| Ubuntu 1: backend | `cd ".../Backend" && ./build/custody_server --data-dir data` |
| PowerShell: dashboard | `cd ...\Frontend` then `npm run dev`, open http://localhost:5173 |
| Pi: device | runs at boot (`sudo systemctl status custody-agent`) |
| Ubuntu 3: laptop device (optional) | `./pi-agent/build/pi_agent --port 9091 --data-dir ~/custody-devices/bob --label bob --owner bob` |

**Tests:** `./Backend/build/custody_tests` (71 checks) and
`bash scripts/e2e_test.sh` (48 checks).

**Deploying to the Pi** (see `docs/HARDWARE.md` before wiring):
1. `git clone <repo> ~/custody`, or copy a `git archive` tarball.
2. `bash pi-agent/deploy/setup_pi.sh --service`.
3. `sudo bash pi-agent/deploy/harden.sh`.

## 5. One signed order, end to end

alice (device: the Pi) sells 10 BOND-A at 101.00. bob has a resting buy at
101.50.

1. **Browser (React, `OrdersTab.jsx`).** alice clicks **Sign and place
   order**. React builds the fields `owner_id=alice`, `instrument=BOND-A`,
   `side=sell`, `units=10`, `price=101.00`, plus
   `nonce=<crypto.randomUUID()>` and `ts=<now>`. It computes the message
   hash and shows it with "Waiting for device".
2. **Browser to Pi over Wi-Fi.** `POST http://custody-pi.local:9090/sign`
   carries the form fields plus `type=order`. This is cross-origin, so the
   agent's CORS allow list must contain `http://localhost:5173`. **Travels:**
   the order fields only.
3. **Agent.** `canonical::build` produces
   `v2|order|alice|BOND-A|sell|10|101.00|<nonce>|<ts>`. The owner lock
   checks the device belongs to alice. A mutex allows one signing at a time.
4. **OLED.** `ui::review(message)` parses that exact string and draws
   `REVIEW ORDER`, `SELL 10 BOND-A`, `@ 101.00`, `Owner: alice`,
   `Hash: 1a2b3c4d`, and `A=APPROVE D=REJECT` into the frame buffer. The
   frame is sent over I2C to address 0x3C.
5. **Keypad: approval.** The agent scans the rows. alice presses **A** and
   it is debounced. If she presses D, or nothing happens for 60 s, the agent
   answers 403 or 408 and nothing is signed.
6. **Keypad: PIN.** The OLED shows `ENTER PIN` with one * per digit. alice
   types the digits and presses **#**. PinGuard first writes `failures+1` to
   disk, compares the salted hash in constant time, then resets the counter
   to 0. **The PIN never leaves the Pi.**
7. **Signer.** SHA-256 of the message goes into `atcab_sign` on the chip, or
   micro-ecc in software mode. The result is a 64-byte r‖s signature. **The
   private key never leaves the Signer.** The OLED shows `SIGNED`.
8. **Pi to browser.** `{signature, message, message_hash, public_key}` comes
   back. **Travels:** public data only.
9. **Browser to Vite to backend.** `POST /api/orders` carries the same
   fields plus `signature`. Vite's proxy forwards it to `localhost:8080`, and
   WSL forwards that into Ubuntu.
10. **cpp-httplib route.** A worker thread decodes the form.
    - `signedFields` checks every field is present and in canonical form.
    - The server parses `units` (whole number at least 1) and `price` (a
      finite number above 0). Bad input returns 400 here.
11. **Signature gate,** under the global mutex:
    1. Is alice registered and active? If not, 403.
    2. `uECC_verify(alice's key, SHA-256(rebuilt message), signature)`. If
       it fails, 401, or 403 if one of alice's revoked devices signed it.
    3. Is `ts` within ±300 s? If not, 400.
    4. Is `alice|nonce` unused? If not, 409. Otherwise it is consumed.
    5. Is alice frozen, or is BOND-A frozen? If so, 403.
    6. For a sell: are 10 units available (held minus open sells)? If not,
       409.
12. **MatchingEngine.** The top of BOND-A's bid max-heap is bob's 101.50.
    101.50 ≥ 101.00, so they cross and fill at the resting price, 101.50.
    Partial remainders rest in the ask min-heap.
13. **MerkleLedger.** `transfer(alice → bob, 10)` closes and opens holding
    intervals, updates the two records, and the root is recomputed.
14. **Persistence.** `state.json.tmp` is written, `fsync`ed, then renamed to
    `state.json`.
15. **Response.** `{order: {status: "matched"}, fills: [...], root}` with
    HTTP 200.
16. **UI.** React shows "Signed and accepted. Order #N matched". The other
    tabs pick up the new holdings, book and root within about 2 s. The
    Receipts tab can ask the hosted LLM for a 2 to 3 sentence receipt.

## 6. Limitations (summary)

The full list is in `docs/THREAT_MODEL.md`.
- The software key and software PIN counter stay until the chip is
  provisioned.
- Plain HTTP on Wi-Fi.
- Dev enrollment, with no KYC and no attestation.
- Institutional keys are files in one folder.
- The audit chain and Merkle root are not published externally.
- One backend process, unauthenticated reads, and no cash leg.
