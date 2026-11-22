# Demo script: attacks that fail

About 10 minutes. The story: **nothing in an investor's account moves unless
their own device signs it**. Each step is an attack, and you show where it
is stopped. Commands run in **Ubuntu (WSL)** from the project folder unless
marked **PowerShell** or **Pi**.

## Before the audience arrives

**Ubuntu terminal 1: backend.** Use a fresh data folder for a clean demo.
```
cd "/mnt/c/Users/Mustaqeem/Hardware Signing Device/Backend"
mv data data-old-$(date +%s); ./build/custody_keytool init-trust ~/custody-keys data
./build/custody_server --data-dir data
```

**Receipts LLM (optional).** Put your Groq key in `Backend/.env` (copy
`Backend/.env.example`) before starting the backend. Without it, receipts use
the template.

**PowerShell: dashboard.**
```
cd "C:\Users\Mustaqeem\Hardware Signing Device\Frontend"
npm run dev
```

**Devices.** alice is the Pi (keypad + OLED). bob is simulated on the laptop
in Ubuntu terminal 3:
```
cd "/mnt/c/Users/Mustaqeem/Hardware Signing Device/pi-agent"
./build/pi_agent --port 9091 --data-dir ~/custody-devices/bob --label bob --owner bob
```

**Browser at http://localhost:5173:**
1. As **alice**, set the device to `custody-pi.local:9090` and click
   **Register device**.
2. As **bob**, set the device to `localhost:9091` and click **Register
   device**.

**Ubuntu terminal 4, used for the rest of the demo.** `DEVICE` points the
demo script at alice's device:
```
cd "/mnt/c/Users/Mustaqeem/Hardware Signing Device"
export DEVICE=custody-pi.local:9090
bash scripts/demo.sh setup
bash scripts/demo.sh issue bob BOND-A 50
```

If the Pi is not available, run alice's device on the laptop too (port 9090)
and set `DEVICE=localhost:9090`. Every step still works; you use the
keyboard instead of the keypad.

---

## 0. The normal path (1 minute)

**Show:** in the browser as alice, sell 10 BOND-A at 100. The OLED shows
`SELL 10 BOND-A`, `@ 100` and a hash. Press **A**, enter the PIN, press
**#**. Then as bob, buy 10 at 100 and approve in terminal 3. Open the
**Holdings**, **Ledger** (root changed) and **Receipts** tabs.

**Say:** "The browser never sees a key or a PIN. It carries the order to the
device, the device shows it, I approve on the device, and only a signature
comes back. The backend checks that signature against the public key
registered for alice before the order reaches the matching engine."

## 1. Tampered price (backend rejects)

```
bash scripts/demo.sh tamper
```
Approve on the OLED: sell 5 at 100. The script then submits price 1 with
that signature. **Result: 401, signature does not match.**

**Say:** "The signature covers every byte of the order. Changing one digit
of the price makes it a different message, and the signature is worthless
for it. Even reformatting 100 as 100.0 fails."

## 2. Compromised browser (the OLED catches it, you reject with D)

**Show:** on the Orders tab, tick **Demo: simulate a compromised browser**.
Type sell 10 at 100 and click sign. The page says the hash should start with
some value, but the OLED shows `@ 105` and a different hash. Press **D**.
The page shows "Not signed. rejected on device".

**Say:** "This is the attack the backend cannot catch on its own. A
malicious browser extension asks the device to sign what the attacker wants,
correctly, so the signature would be valid. The only defence is a screen the
attacker does not control. The device renders its screen from the exact
bytes it will sign, so what I see is what I sign, and I refuse it."

## 3. Replay (backend rejects)

```
bash scripts/demo.sh replay
```
Approve once on the device. The same request is sent twice. **Result: 200,
then 409, nonce already used.**

**Say:** "Every signed request carries a random nonce and a timestamp. The
backend remembers used nonces for the 5-minute window, using a min-heap
ordered by expiry so the memory doesn't grow forever. After the window, the
timestamp check rejects the request anyway."

## 4. Unregistered device (backend rejects)

```
bash scripts/demo.sh unregistered
```
**Result: 403, no signing device registered for mallory.**

**Say:** "The signature is mathematically valid, but for a key nobody
enrolled. Signatures prove who signed, so who is allowed to sign is decided
at registration."

## 5. Revoked device (backend rejects)

```
bash scripts/demo.sh revoke bob
```
Then try an order as bob in the browser. **Result: 403, device has been
revoked.** Show the **Devices** tab (status revoked) and the **Audit** tab
(the revoke entry).

**Say:** "If a device is stolen, the admin revokes its key with a signed,
audited action. Every request is checked against a Bloom filter first. That
is a fixed 1 KB bit array that answers 'definitely not revoked' in constant
time, and only a 'maybe' goes to the exact set."

## 6. Three wrong PINs lock the device

**Show:** place any order as alice, press **A**, and enter a wrong PIN three
times (one order per attempt). The OLED shows `WRONG PIN - 2 LEFT`, then
`WRONG PIN - 1 LEFT`, then `LOCKED`. Restart the agent
(`sudo systemctl restart custody-agent` on the Pi): it is still locked.

**Say:** "The failure counter is written to disk before the PIN is even
compared, so pulling the power mid-check doesn't give a free try. In
software, root could still reset that file. That is exactly what moves into
the ATECC608A's monotonic counter."

Recover alice afterwards with the **Devices**, then **Recover** flow, or
reset the demo device by deleting its data folder.

## 7. Frozen account (backend rejects)

```
bash scripts/demo.sh freeze bob
```
Then try an order as bob in the browser. **Result: 403, account is frozen by
a legal override.** Unfreeze afterwards:
```
bash scripts/demo.sh unfreeze bob
```

**Say:** "A court can freeze an account, but no single party can. It took
two independent signatures, court and regulator, and the freeze also
cancelled bob's open orders."

## 8. Override with only 1 of 3 signatures (backend rejects)

```
bash scripts/demo.sh freeze-one alice
```
**Result: 403, only 1 of 3 valid authority signatures, 2 required.** Then:
```
bash scripts/demo.sh audit
```
The rejected attempt is in the log, and the chain verifies.

**Say:** "Even a real court key alone cannot move or freeze anything. And
every attempt, successful or not, is written to a hash-chained log. Each
entry includes the hash of the one before, so deleting or editing the
rejected attempt would break every hash after it. The Audit tab recomputes
the chain in the browser."

---

## If something goes wrong on stage

| Symptom | Fix |
|---------|-----|
| "Signing device unreachable" | Agent not running, wrong address, or the page origin is not in `allow_origin` |
| 400 "timestamp more than 300 s old" | Device or laptop clock is wrong: `timedatectl` on the Pi |
| OLED blank | Check `i2cdetect -y 1` shows 3c |
| Registration 409 | The owner is already registered: use a new owner name or a fresh data folder |
| Receipts say "template" | No API key in `Backend/.env`, or the API failed or took over 5 seconds. That's fine: show the template, it's the designed fallback |
