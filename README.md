# custody

A hardware co-signer for securities: nothing in an investor's account moves unless their own device shows the exact transaction, takes their PIN, and signs it.

## The problem

In India, investors authorise the sale of shares from their demat account through eDIS, using a **TPIN** and an **OTP**. That design has gaps:

- **Same device.** The TPIN is typed on the phone or laptop that also receives the OTP. Malware or a phishing page on that device sees both.
- **SMS is weak.** SIM swaps and SMS interception defeat OTP delivery.
- **Approval is not bound to content.** The investor approves whatever the broker's screen shows. Nothing commits cryptographically to "sell 10 of X at price Y", so a compromised interface can show one order and submit another.
- **Broad scope.** One authorisation can cover several securities for a period, not one exact instruction.
- **No proof.** The investor cannot later prove what they did or did not authorise.

## The idea

Give every investor a small dedicated signing device (a Raspberry Pi with a keypad, an OLED screen and an ATECC608A secure element). The device builds the exact message, shows it on its own screen, asks for a PIN on its own keypad, and signs it with a private key that never leaves the chip. The backend accepts a request only if the signature matches the registered device key. A compromised laptop or browser can ask for a signature, but it cannot change what the investor sees and approves.

## Architecture

```
 Laptop (Windows 11)                                  Raspberry Pi 3 (investor's device)
 ┌───────────────────────────────────────┐            ┌──────────────────────────────┐
 │ Browser: React dashboard :5173        │  1. sign   │ pi_agent :9090               │
 │   builds order fields ────────────────┼──────────▶ │   canonical message          │
 │                       ◀───────────────┼────────────│   OLED shows the order       │
 │   receives signature   4. signature   │            │   keypad: A approve + PIN    │
 │        │                              │            │   ATECC608A signs (key stays │
 │        │ 5. order + signature         │            │   inside the chip)           │
 │        ▼                              │            └──────────────────────────────┘
 │ WSL Ubuntu: custody_server :8080      │
 │   signature gate (key, nonce, time,   │
 │   revocation, freezes)                │
 │   matching engine ─▶ Merkle ledger    │
 │   coupons, audit log, receipts ───────┼──▶ hosted LLM API (display text only)
 │   data/state.json, trust.json         │
 └───────────────────────────────────────┘
```

The full diagram and an end-to-end trace of one order are in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Features

| Feature | What it does |
|---------|--------------|
| Device signing | The Pi rebuilds the canonical message, shows side, units, instrument, price, owner and a short hash on the OLED, then requires A to approve and a PIN. ECDSA P-256 signature from the ATECC608A (software key as a development fallback). |
| PIN guard | Salted SHA-256 PIN hash, 3 attempts, failure counter written to disk before each comparison. |
| Signature gate | Each request type is checked against the right key: device key for orders and cancels, issuer key for issuance and revocation, backup key for recovery, 2 of 3 authorities for overrides. Nonces and a ±300 s time window stop replays. |
| Merkle tree ledger | Balances per owner and instrument, with a SHA-256 Merkle root. Any investor can verify their holding with an O(log n) inclusion proof, recomputed in the browser. |
| Heap-based matching engine | Per instrument, a max-heap of bids and a min-heap of asks. Price-time priority, partial fills, cancel by lazy deletion. |
| Coupon calculator | Pro-rata bond coupon payouts by units held times seconds held, using holding intervals. |
| Revocation | The issuer can revoke a lost or stolen device. Its open orders are cancelled and its signatures are refused. Bloom filter in front of an exact set. |
| Recovery | A one-time backup key, exported at enrollment, can move an account onto a new device and revoke the old keys. |
| Legal override | Freeze, unfreeze or court-ordered transfer, only with signatures from 2 of 3 authorities (court, regulator, depository). |
| Audit log | Hash-chained log of every privileged action. Verified by the server on start and recomputed in the browser. |
| AI receipts | Plain-English receipts from a hosted OpenAI-compatible LLM (default Groq, Llama). It receives seven verified facts only, and its output is display text that cannot trigger any action. If there is no key, an error, or no reply within 5 seconds, a template receipt is used. |

## Hardware

| Part | Purpose | Interface |
|------|---------|-----------|
| Raspberry Pi 3 Model B | Runs the signing agent, separate from the laptop | Wi-Fi, 40-pin GPIO |
| 4x4 matrix membrane keypad | A approve, D reject, digits for PIN, * clear, # confirm | GPIO 5, 6, 13, 19 (rows), 12, 16, 20, 21 (columns) |
| SSD1306 0.96 inch OLED, 128x64 | Trusted display of the exact message being signed | I2C bus 1, address 0x3C |
| ATECC608A secure element | Generates and holds the private key, signs inside the chip | I2C bus 1, address 0x60 |
| microSD card, jumper wires, power supply | Standard Pi setup | |

Wiring tables and checks: [docs/HARDWARE.md](docs/HARDWARE.md). Chip provisioning: [docs/CHIP_SETUP.md](docs/CHIP_SETUP.md).

## Tech stack

| Layer | Technology |
|-------|------------|
| Backend | C++17, CMake, cpp-httplib, nlohmann/json, picosha2, micro-ecc (ECDSA P-256), OpenSSL (HTTPS to the LLM API) |
| Device agent | C++17, libgpiod (keypad), Linux i2c-dev (OLED), CryptoAuthLib (ATECC608A), systemd |
| Dashboard | React 18, Vite 5 |
| Environments | Windows 11 + WSL 2 Ubuntu (backend), PowerShell (dashboard), Raspberry Pi OS Bookworm (device) |
| Receipts | Any OpenAI-compatible chat completions API, default Groq |

## Repository layout

| Folder | Contents |
|--------|----------|
| [Backend/](Backend/) | `custody_server`, `custody_tests`, `custody_keytool` |
| [pi-agent/](pi-agent/) | Signing device agent, Pi deployment scripts in `deploy/` |
| [Frontend/](Frontend/) | React dashboard |
| [shared/](shared/) | The canonical signed-message format used by every program |
| [scripts/](scripts/) | End-to-end test and demo helper |
| [docs/](docs/) | Documentation |

## Setup and running

### 1. Build the backend and a laptop device agent (Ubuntu WSL)

```
sudo apt install -y build-essential cmake pkg-config libssl-dev
cd "/mnt/c/Users/<you>/Hardware Signing Device"
cmake -S Backend -B Backend/build && cmake --build Backend/build -j4
cmake -S pi-agent -B pi-agent/build && cmake --build pi-agent/build -j4
```

### 2. Create the institutional keys (Ubuntu WSL, once)

```
./Backend/build/custody_keytool init-trust ~/custody-keys Backend/data
```

This creates issuer, court, regulator and depository keys in `~/custody-keys` and writes only their public keys to `Backend/data/trust.json`.

### 3. Optional: receipt LLM key

Copy `Backend/.env.example` to `Backend/.env` and set `LLM_API_KEY`. Without it, receipts use the template.

### 4. Run the backend (Ubuntu WSL)

```
cd Backend
./build/custody_server --data-dir data
```

### 5. Run the dashboard (PowerShell)

```
cd Frontend
npm install
npm run dev
```

Open http://localhost:5173.

### 6. Run device agents

Simulated device on the laptop (Ubuntu WSL), for example for bob:

```
./pi-agent/build/pi_agent --port 9091 --data-dir ~/custody-devices/bob --label bob --owner bob
```

Real device on the Pi (Pi over SSH), after wiring:

```
git clone <repo-url> ~/custody
cd ~/custody
bash pi-agent/deploy/setup_pi.sh --service
sudo bash pi-agent/deploy/harden.sh
```

The agent then starts at boot as `custody-agent.service`.

### 7. Register and trade

In the dashboard, choose an owner, set the device address (`custody-pi.local:9090` or `localhost:9091`), and click **Register device**. Issue units with the issuer key:

```
bash scripts/demo.sh issue alice BOND-A 100
```

Then place an order from the Orders tab and approve it on the device. A full demo script is in [docs/DEMO.md](docs/DEMO.md).

### Tests (Ubuntu WSL)

```
./Backend/build/custody_tests
bash scripts/e2e_test.sh
```

## Data structures

| Structure | Used for | Time complexity |
|-----------|----------|-----------------|
| Merkle tree (SHA-256) | Ledger root and inclusion proofs | Build O(n), proof and verify O(log n) |
| Max-heap and min-heap per instrument | Best bid and best ask in the matching engine | Peek O(1), insert and remove O(log n) |
| Lazy deletion in heaps | Cancelling an order | Cancel O(1), stale entries dropped when they reach the top |
| Binary search over sorted intervals | Finding holding periods for a coupon | O(log k) to locate, then only overlapping intervals |
| Hash map | Owners to keys, orders by id, balances | O(1) average (O(log n) for ordered maps) |
| Hash set | Used nonces, exact revocation set, frozen owners and instruments | O(1) average |
| Bloom filter (8192 bits, k = 4) | Fast "not revoked" check | O(k) per query, fixed 1 KiB memory |
| Min-heap by expiry | Forgetting old nonces | O(log n) per expired nonce |
| Hash-chained log | Tamper-evident audit trail | Append O(1), verify O(n) |

## Limitations

This is a prototype, not production software.

- The software key and software PIN counter are used until the ATECC608A is provisioned and locked.
- Traffic between the browser, the Pi and the backend is plain HTTP on the local network.
- Enrollment trusts the first registration for an owner. There is no KYC and no chip attestation.
- Institutional keys are files in one folder on one laptop, not in an HSM.
- The Merkle root and audit chain are not published to an outside party, so the operator could present different views to different users.
- One backend process, unauthenticated read endpoints, and no cash settlement leg.
- AI receipts send order facts (no names or ids) to a third-party API.

The full list, with the attacks considered, is in [docs/THREAT_MODEL.md](docs/THREAT_MODEL.md).

## Documentation

| Document | Contents |
|----------|----------|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Components, API, message format, one order end to end |
| [docs/THREAT_MODEL.md](docs/THREAT_MODEL.md) | Attackers, defences and limitations |
| [docs/HARDWARE.md](docs/HARDWARE.md) | Parts and wiring |
| [docs/CHIP_SETUP.md](docs/CHIP_SETUP.md) | ATECC608A setup |
| [docs/DEMO.md](docs/DEMO.md) | Demo script: attacks that fail |
| [docs/REPORT.md](docs/REPORT.md) | Project report |
| [docs/LEARN.md](docs/LEARN.md) | Concept course |
| [docs/BUILD_LOG.md](docs/BUILD_LOG.md) | Change log |

## Never commit

Private keys (`~/custody-keys`), recovery files, device data directories, PIN hashes, `Backend/data/`, `Backend/.env`, and model files. `.gitignore` covers the defaults.
