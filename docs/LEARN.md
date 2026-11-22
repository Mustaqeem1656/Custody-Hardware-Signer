# Learning custody: a course for the viva

Plain language, analogies, no code walkthroughs. Work through it one part at
a time. Each part ends with questions to check yourself. Part 10 has 30
likely viva questions with model answers.

**The one-sentence version of the project.** An investor's assets move only
when the investor's own small device, which has its own screen, keypad and
eventually a key-holding chip, approves and signs that exact transaction.
The server checks that signature before doing anything.

**The analogy we will keep using.**
- The **backend** is a bank vault with a ledger book.
- The **dashboard** is the bank's front counter, where requests are written.
- The **device** is your personal wax seal, kept at home, with a peephole
  showing what you are sealing.

The clerk at the vault accepts a request only if it carries your seal, and
only once.

---

## Part 1: The tools

For each tool: what it is, why we used it, the alternatives, and where
industry uses it.

### git
- **What:** a version-control system. It records snapshots ("commits") of
  every file, so you can see what changed, when and why, and go back.
- **Why here:** the safety net. Every phase was committed, so a mistake can
  always be undone. `.gitignore` keeps keys, PIN files, data and models out
  of history.
- **Analogy:** a lab notebook where every page is dated, and pages can never
  be secretly torn out.
- **Alternatives:** Mercurial, SVN (older, central server).
- **Industry:** essentially every software team; Linux was the project git
  was written for.

### GitHub
- **What:** a website that hosts git repositories, with access control,
  code review (pull requests) and automation.
- **Why here:** an off-laptop backup, and the way the Pi downloads the code
  (`git clone`).
- **Alternatives:** GitLab, Bitbucket, a self-hosted Gitea.
- **Industry:** most open-source projects and many companies.

### WSL (Windows Subsystem for Linux)
- **What:** a real Linux kernel running in a light virtual machine inside
  Windows.
- **Why here:** Smart App Control blocks unsigned Windows compilers. Linux
  programs inside WSL are not Windows `.exe` files, so they build and run
  freely. The C++ code is also Linux code, like the Pi.
- **Analogy:** a workshop in the courtyard of a strict office building. It
  shares the same filing cabinet (`/mnt/c`) and phone line (`localhost`).
- **Alternatives:** a full VirtualBox VM, Docker, or Visual Studio's signed
  MSVC compiler.
- **Industry:** Windows developers who deploy to Linux servers.

### g++ (GNU C++ compiler)
- **What:** it turns C++ source text into machine code for one CPU and OS.
- **Why here:** free, standard, and with full C++17 support.
- **Key idea:** the laptop build is x86-64 machine code. The Pi is ARM, so
  the Pi compiles its own copy from the same source.
- **Alternatives:** clang++, MSVC.
- **Industry:** Linux itself, most embedded Linux toolchains.

### CMake
- **What:** a build-system generator. `CMakeLists.txt` describes the
  libraries and programs, and CMake writes the actual build instructions
  (Makefiles) for the machine it runs on.
- **Why here:** three programs plus one C library (micro-ecc). It also
  detects optional parts: build keypad support only if libgpiod exists,
  chip support only if cryptoauthlib exists.
- **Analogy:** the architect's blueprint, which the site manager turns into
  work orders for whatever crew is on site.
- **Alternatives:** Make by hand, Meson, Bazel.
- **Industry:** most C and C++ projects; the Raspberry Pi Pico SDK and
  ESP-IDF.

### npm (Node Package Manager)
- **What:** it downloads JavaScript libraries listed in `package.json` into
  `node_modules/`.
- **Why here:** to get React and Vite. JavaScript isn't compiled ahead of
  time like C++, so npm is a librarian, not a compiler.
- **Alternatives:** yarn, pnpm.

### Vite
- **What:** a development web server and bundler. It translates React's JSX
  into plain JavaScript as the browser asks for each file, and reloads on
  save.
- **Why here:** instant start. Its **proxy** sends `/api/*` to the C++
  backend, so the browser only talks to one origin.
- **Alternatives:** webpack, Parcel, Next.js.

### React
- **What:** a UI library where the screen is a function of data ("state").
  When state changes, React redraws only what changed.
- **Why here:** tables that refresh every 2 seconds, multi-step order
  status, nine tabs.
- **Alternatives:** Vue, Svelte, plain JavaScript.
- **Industry:** Facebook, Instagram, Airbnb, many dashboards.

### cpp-httplib
- **What:** an HTTP server and client in a single C++ header file.
- **Why here:** it turns both the backend and the device agent into web
  servers with no installation step. The backend also uses its client side
  to talk to the LLM.
- **Alternatives:** Boost.Beast, Drogon, Crow, or nginx in front of a C
  program.
- **Industry:** small HTTP servers like this are common in routers, IoT
  devices and test tools.

### micro-ecc
- **What:** a small C library for elliptic-curve cryptography, including
  ECDSA on P-256.
- **Why here:** P-256 is the curve the ATECC608A uses in hardware. It has
  no dependencies and runs on microcontrollers.
- **Alternatives:** OpenSSL, mbedTLS.
- **Industry:** IoT firmware and constrained devices.

### cryptoauthlib
- **What:** Microchip's official library for its secure elements
  (ATECC508A, ATECC608A, ATECC608B).
- **Why here:** `AteccSigner` uses it to ask the chip for its public key and
  to sign a digest inside the chip.
- **Industry:** Microchip's chips are used in IoT device identity, in
  accessory authentication, and in cloud-provisioning kits.

### libgpiod
- **What:** the modern Linux library for GPIO pins. It talks to the kernel's
  `/dev/gpiochip0`.
- **Why here:** the keypad driver drives row pins and reads column pins
  with internal pull-ups.
- **Alternatives:** the older sysfs GPIO interface (deprecated), pigpio,
  RPi.GPIO (Python).
- **Industry:** embedded Linux boards from all vendors.

### i2c-dev
- **What:** the Linux kernel interface `/dev/i2c-1`. A program opens it,
  picks a device address, and reads or writes bytes.
- **Why here:** the OLED driver writes commands and frame buffer bytes
  directly, with no Python. cryptoauthlib uses the same bus for the chip.

### systemd
- **What:** Linux's service manager. It starts programs at boot, restarts
  them if they crash, and sandboxes them.
- **Why here:** the device must come up by itself after a power cut. A
  background service has no terminal, which is why the keypad and OLED
  replace the keyboard and screen.
- **Alternatives:** cron `@reboot`, supervisord, runit.

### ufw (Uncomplicated Firewall)
- **What:** a friendly front end to Linux's packet filter.
- **Why here:** the Pi accepts only SSH and the agent port, and only from
  the local network.
- **Industry:** Ubuntu servers everywhere.

### llama.cpp
- **What:** a C++ program that runs open language models (GGUF files)
  locally, on CPU or GPU, and serves an OpenAI-style HTTP API.
- **Why here:** plain-English receipts without sending financial data to a
  cloud service.
- **Alternatives:** Ollama (built on llama.cpp), vLLM.

### Also used
- **nlohmann/json:** reads and writes JSON in C++.
- **PicoSHA2:** SHA-256 in one header.

**Check yourself**
1. Why can't the laptop's `pi_agent` binary run on the Pi?
2. What does CMake decide that g++ alone does not?
3. Why does the systemd service need the keypad?

---

## Part 2: How programs talk (networking)

**Client and server.** A *server* waits for requests. A *client* sends
them. The browser is a client of the backend, and also of the device agent.
The backend is a client of the LLM server.

**Ports and addresses.**
- **Ports.** An IP address finds a machine, and a port finds a program on
  it: 8080 is the backend, 5173 is Vite, 9090 is the device, 8081 is the
  LLM.
- **localhost.** `localhost` (127.0.0.1) means "this same machine".
- **Network names.** `custody-pi.local` is the Pi's name on your Wi-Fi,
  found by mDNS. When the device moved from the laptop to the Pi, the
  dashboard's device address changed from `localhost:9090` to
  `custody-pi.local:9090`. That is what "running on different machines"
  means in practice.
- **Bind address.** Binding to `0.0.0.0` means "accept connections from any
  network interface". `127.0.0.1` would accept only from the same machine,
  which is why the LLM binds there.

**REST API.** The backend exposes *endpoints*, which are addresses for
capabilities, such as `/api/orders`.
- **GET** reads and changes nothing. It is safe to repeat, like looking at
  a notice board.
- **POST** submits something that changes state, like handing in a form.
- A **request** has a method, a path, headers and a body. Ours are form
  fields (`owner_id=alice&units=10`).
- A **response** has a status code, headers and a body, which is **JSON**:
  a text format of named values both sides can read.

**Status codes we use:**

| Code | Meaning in this project |
|------|-------------------------|
| 200 | OK |
| 400 | Malformed input, or a stale timestamp |
| 401 | Bad signature, or wrong PIN |
| 403 | Not allowed: not registered, revoked, frozen, under quorum, or rejected on the device |
| 404 | No such endpoint or order |
| 408 | Nobody touched the device for 60 s |
| 409 | Conflict: replayed nonce, already registered, insufficient units |
| 423 | Device locked |
| 500 | The server itself failed |
| 503 | The trust file with institutional keys is missing |

**Same-origin policy and CORS.**
- **Origins.** An *origin* is scheme + host + port, for example
  `http://localhost:5173`.
- **The rule.** Browsers let a page read responses only from its own origin,
  unless the other server explicitly allows it. This stops a malicious
  website from reading your bank's API using your logged-in cookies.
- **CORS** (Cross-Origin Resource Sharing) is the permission: the server
  replies with `Access-Control-Allow-Origin: http://localhost:5173`.
- **The backend** doesn't need CORS in development, because the Vite proxy
  makes `/api` same-origin.
- **The device does need CORS.** The browser calls it directly, so the agent
  keeps an allow list of dashboard origins.
- **Not a lock.** CORS is enforced by browsers only. `curl` ignores it.
  That is why the real gate is the keypad approval, not CORS.

**The Vite proxy.** The browser asks Vite for `/api/orders`, and Vite
forwards the request to `localhost:8080` and passes back the answer. Think
of a receptionist who takes your form to the back office: you only ever
deal with the front desk.

**Check yourself**
1. Why does the browser call the device directly, not through the proxy?
2. Why does a reused nonce give 409 and not 400?
3. If the backend moved to another machine, which two settings change?

---

## Part 3: Cryptography, without maths

**Hash (SHA-256).** A fingerprint of any data: 32 bytes, always the same for
the same input. Change one character and the fingerprint is completely
different, and you can't work backwards from it. We use it for the Merkle
tree, the audit chain, PIN storage, and as the thing that gets signed.

**Key pair.**
- A **private key** is a secret number.
- The **public key** is derived from it and can be shared freely.
- Knowing the public key doesn't reveal the private key.
- **Analogy:** the private key is your wax seal, and the public key is a
  photograph of the seal's pattern that anyone can use to check impressions.

**Digital signature (ECDSA on P-256).**
- **Signing:** the device combines the private key with the message's hash
  to produce 64 bytes.
- **Verifying:** anyone with the public key can check that those 64 bytes
  were produced for exactly that message by exactly that key.
- **What it proves:** this key approved these exact bytes. Change one byte
  of the message and the signature no longer verifies.
- **What it doesn't prove:** that the human meant those bytes. That is the
  OLED's job.

**Why only the public key goes to the backend.**
- The backend only needs to check signatures, so it needs the photograph,
  not the seal.
- If the backend is hacked, the attacker learns public keys, which are
  useless for signing.
- The private key lives on the device. Today it's in a file; with the chip,
  it's in silicon that has no "read key" command.

**Nonce and replay.**
- **Replay attack:** an attacker who records a valid signed request ("buy 10
  units") sends it again tomorrow.
- **The defence:** every request carries a *nonce*, a random number used
  once, plus a timestamp.
- **The backend:** it remembers used nonces and refuses repeats. It also
  rejects timestamps more than 5 minutes off, which lets it forget old
  nonces safely.

**Canonical message.**
- **The problem:** the device and the server must hash exactly the same
  bytes.
- **The trap:** if one side wrote `100` and the other `100.0`, or put the
  fields in a different order, an honest signature would fail. Worse,
  ambiguity can be exploited: is `A|buy` an instrument, or an instrument
  followed by a side?
- **The fix:** we fix the format (`v2|order|alice|BOND-A|sell|10|100|nonce|ts`),
  use the raw strings exactly as typed, and forbid the separator inside
  fields. One header file defines it for all C++ programs, and the dashboard
  mirrors it.

**What you see is what you sign (WYSIWYS).**
- **The attack:** malware in the browser can ask the device to sign "sell 10
  at 105" while showing you "sell 10 at 100". The signature would be
  genuine, so the backend would accept it.
- **The only defence:** a display the malware doesn't control, showing the
  real content.
- **Our device:** it draws its screen by parsing the exact message it is
  about to sign. You compare and press D if it's wrong.

**Salted PIN hash.**
- The device stores `SHA-256(salt:PIN)`, not the PIN.
- The *salt* is random, so two devices with PIN 1234 store different
  hashes.
- A short PIN can still be brute-forced if someone steals the file. That is
  why the attempt counter, and eventually the chip, matter.

**Multi-party approval (2 of 3).** Court, regulator and depository each have
their own key. An override needs signatures from any two of them over the
same message. One compromised or rogue authority can do nothing alone.

**Check yourself**
1. A signature verifies. What exactly do you now know, and what don't you
   know?
2. Why would `10` vs `10.0` break an honest signature?
3. Why is the backend being hacked less catastrophic than the device being
   copied?

---

## Part 4: Hardware

**GPIO (General Purpose Input/Output).**
- A GPIO pin is a wire the CPU can set high (3.3 V) or low (0 V), or read.
- **Pull-up resistor:** a weak connection to 3.3 V, so an input reads high
  when nothing is connected and low when a button connects it to ground.

**Matrix keypad scanning.**
- 16 keys on 8 wires: 4 rows and 4 columns. Each key sits where one row
  crosses one column.
- **The scan:** the Pi drives one row low and reads all four columns. A
  column reading low means the key at (that row, that column) is pressed.
  Repeat for each row, about 200 times a second.
- **Analogy:** asking each row of a classroom in turn, "anyone in row 2
  standing up?", and seeing which column they're in.
- **Debounce:** mechanical contacts chatter for a few milliseconds when
  pressed. We accept a key only after it reads the same for 4 scans in a
  row (20 ms), and accept the next press only after release.

**I2C bus and addresses.**
- **Two shared wires:** SDA carries data, SCL carries the clock.
- **Addresses:** every message starts with a 7-bit address, and only the
  device with that address answers.
- **On our bus:** the OLED is 0x3C and the chip is 0x60, so both share pins
  3 and 5.
- **Analogy:** a party line where you say the name of the person you're
  talking to first.
- **Check:** `i2cdetect -y 1` lists every address that answers.

**The OLED.**
- It's 128 × 64 pixels. The controller (SSD1306) holds 8 horizontal
  "pages", each 8 pixels tall and 128 columns wide, so 1024 bytes in total.
- We draw letters into a copy of those bytes in memory, then send them over
  I2C.

**The secure element (ATECC608A).**
- A tiny chip that generates and keeps private keys inside itself. You can
  ask it to sign a hash, but there is no command to read the key out.
- **Locking** its configuration is permanent. That is why the project never
  does it automatically.

**Check yourself**
1. Why are there 8 wires for 16 keys?
2. How can the OLED and the chip share two wires without confusion?
3. What does locking the chip's data zone make impossible?

---

## Part 5: The data structures

| Structure | Problem it solves here | Cost | Picture it as |
|-----------|------------------------|------|---------------|
| **Merkle tree** | Prove one holding is part of the official state without seeing the whole state | Proof size and check: O(log n) hashes | A tournament bracket of fingerprints: to prove one player was in it, show only the opponents along their path |
| **Max-heap (bids) / min-heap (asks)** | Always know the best buyer and the best seller | Best order: O(1); add or remove: O(log n) | A pyramid where the best price always floats to the top |
| **Binary search over intervals** | Find where a coupon period starts in a holding history | O(log k) | Opening a dictionary in the middle and halving, not reading every page |
| **Hash map / hash set** | Owner to key; used nonces; revoked keys | O(1) average | A coat-check: the ticket number takes you straight to the hook |
| **Bloom filter** | Quick "definitely not revoked" check in fixed memory | O(k); 1 KiB forever | A bouncer with a smudged list: "you're definitely not on it", or "maybe, let me check the real book" |
| **Min-heap by expiry** | Forget nonces once replay is impossible anyway | O(log n) per expired nonce | A queue of milk cartons sorted by date: throw away from the front until you reach one still fresh |
| **Hash-chained log** | Make edits or deletions of past actions detectable | Append O(1), verify O(n) | A chain of envelopes, each sealed with a fingerprint of the previous envelope |
| **Lazy deletion** | Cancel an order in the middle of a heap cheaply | O(1) | Crossing a name off a queue; skipping it when it reaches the front |

**Price-time priority.** When an incoming order can match several resting
orders, the best price wins. Among equal prices, the earliest wins. The
trade happens at the resting order's price, which is why a buy at 101.50 met
a sell at 101.00 and traded at the sell's price.

**Coupon by unit-seconds.** A bond pays a coupon pool. Each holder's share is
units × seconds held during the period. This rewards holders who sold
mid-period for the time they held, and prevents buying one second before a
snapshot to collect a full coupon.

**Check yourself**
1. Why does a Bloom filter need to be backed by an exact set?
2. Why is it safe to forget an expired nonce?
3. What would break if the audit log stored entries without the previous
   hash?

---

## Part 6: One signed order across every hop

| # | Where | What happens | What travels | What never travels |
|---|-------|--------------|--------------|--------------------|
| 1 | Browser (React) | alice types sell 10 BOND-A at 101.00. React adds a random nonce and the time, and shows the message hash | | |
| 2 | Laptop to Pi over Wi-Fi | `POST /sign` to custody-pi.local:9090 | order fields, nonce, ts | keys, PIN |
| 3 | Agent | Builds `v2\|order\|alice\|BOND-A\|sell\|10\|101.00\|nonce\|ts`; checks the device belongs to alice | | |
| 4 | OLED (I2C 0x3C) | Shows SELL 10 BOND-A, @ 101.00, owner, hash, parsed from that exact message | pixels on a wire | |
| 5 | Keypad (GPIO) | alice compares and presses A | | |
| 6 | Keypad | alice types the PIN and presses #. PinGuard counts the attempt, checks the salted hash, resets the count | key presses on wires inside the device | the PIN never leaves the Pi |
| 7 | Signer (chip I2C 0x60, or software) | Signs SHA-256 of the message | the 32-byte hash goes in, 64 bytes come out | the private key |
| 8 | Pi to laptop | Returns the signature | signature, public key | |
| 9 | Browser to Vite to backend | `POST /api/orders` | fields + signature | |
| 10 | Backend: validation | Every field present and canonical; units and price are numbers | | |
| 11 | Backend: gate | Registered? Signature valid for alice's key? Timestamp fresh? Nonce unused? Not frozen? Units available? | | |
| 12 | Matching engine | Best bid on top of the max-heap: bob at 101.50. They cross and fill at 101.50 | | |
| 13 | Ledger | 10 units move alice to bob; intervals close and open; the Merkle root changes | | |
| 14 | Persistence | State written to a temp file, `fsync`ed, renamed | | |
| 15 | Back to the screen | 200 with order status, fills and new root. React shows "matched"; the other tabs refresh | JSON | |

---

## Part 7: Reading the browser Network tab

1. In Chrome or Edge on the dashboard, press **F12** and choose the
   **Network** tab. Tick **Preserve log**.
2. Place an order. Two important rows appear:
   - `sign`, to the device;
   - `orders`, to `/api/orders`.
3. Click **sign**:
   - **Headers:** Request URL `http://custody-pi.local:9090/sign`, method
     POST, status 200. In Response Headers, look for
     `Access-Control-Allow-Origin: http://localhost:5173`, which is CORS
     working.
   - **Payload:** the fields you sent, with no PIN and no key.
   - **Response:** `signature`, `message`, `message_hash`, `public_key`.
   - **Timing:** long, because it includes the time you spent at the keypad.
4. Click **orders**:
   - **Headers:** Request URL `http://localhost:5173/api/orders`. The proxy
     is invisible to the browser.
   - **Payload:** the fields plus the signature.
   - **Response:** the order, the fills and the new root, or an `error`
     with its status code.
5. **Try:** reject on the device with D. The `sign` row turns red with 403,
   and there is no `orders` row at all, because nothing was sent to the
   backend.

---

## Part 8: Honest limitations (know these cold)

1. **Software key until the chip.** A file anyone with root or the SD card
   can copy.
2. **PIN counter in files.** Root can reset it until the chip enforces the
   PIN.
3. **Plain HTTP.** Readable on the Wi-Fi network, although it can't be
   altered or replayed.
4. **First registration wins.** No KYC, no chip attestation.
5. **Authority keys in one folder.** Two colluding authorities can act; it
   is recorded, not prevented.
6. **Audit chain not published.** A full rewrite from the start could go
   unnoticed.
7. **One backend process.** Public reads, no cash leg, floating-point
   prices.

---

## Part 9: Design decisions in one line each

- **C++ for the backend and device:** the device side must run on embedded
  Linux with direct hardware access; the backend shares code with it.
- **Separate programs:** the device must stay independent of the laptop, or
  it isn't a second factor.
- **Signature per transaction, not a login:** a session can be hijacked, but
  a signature covers one exact order.
- **Raw strings in the signed message:** no reformatting means no
  disagreement between signer and verifier.
- **Bloom filter:** a fixed-memory fast path on every request.
- **Min-heap for nonces:** bounded memory without weakening replay
  protection.
- **2 of 3 authorities:** enforceable court orders without a single point of
  abuse.
- **Local LLM:** receipt text without sending financial data to the cloud,
  and never allowed to act.

---

## Part 10: 30 likely viva questions with model answers

**1. What problem does your project solve?**
Today an investor authorises transfers by typing a TPIN and an OTP into the
same phone or laptop that malware might control, and approves whatever that
screen shows. My system requires a signature from the investor's own device,
which shows the exact order on its own screen and takes the PIN on its own
keypad. The server verifies that signature before anything moves.

**2. What does a digital signature prove here?**
That the holder of alice's registered private key approved exactly these
bytes: this owner, instrument, side, units, price, nonce and time. It does
not prove intent, which is why the device displays the message before
signing.

**3. Why is the private key never sent to the backend?**
The backend only verifies, which needs only the public key. If the backend
is breached, public keys don't let anyone sign. Keeping the private key on
the device, and eventually in the chip, removes the most valuable secret
from every network path.

**4. What is a canonical message and why do you need one?**
A single fixed byte format for each request type, used identically by the
device, backend and key tool. Signatures cover bytes. If two sides format
the same order differently, honest signatures fail, and ambiguous formats can
be exploited. We fix the field order, keep the raw strings and forbid the
separator.

**5. What is a replay attack and how do you stop it?**
Resending a captured valid request. Every request has a random nonce and a
timestamp. The backend rejects reused nonces (409) and timestamps more than
300 seconds off (400).

**6. Doesn't the nonce set grow forever?**
No. Each used nonce also goes into a min-heap ordered by expiry. On each
request we pop expired nonces off the top and delete them from the set. A
forgotten nonce can't be replayed, because its timestamp is now outside the
window.

**7. Why a Merkle tree for the ledger?**
It gives one 32-byte root summarising every holding, and lets any investor
check their balance is included using only about log₂(n) hashes. If the root
is published, the operator can't quietly change a balance.

**8. What is the time complexity of a Merkle proof?**
O(log n) hashes to send and to verify. For a million records that is about
20 hashes.

**9. Why heaps in the matching engine?**
Matching needs the best bid (highest) and best ask (lowest) instantly. A
heap gives the top in O(1) and insert or remove in O(log n). A sorted list
would cost O(n) per insert.

**10. Explain price-time priority.**
Better price matches first. At equal price, the earlier order matches
first. Trades execute at the resting order's price.

**11. How do you cancel an order in the middle of a heap?**
Lazy deletion. Mark the order cancelled and set its remaining units to zero.
When it later reaches the top of the heap, it is skipped and discarded.
Cancel is O(1), and we avoid an O(n) rebuild.

**12. How is the coupon calculated?**
Each owner's units × seconds held within the period, divided by the total,
times the pool. A binary search finds the first holding interval in the
period. In the test case, alice holds 100 units for 5 s then 50 for 5 s
(750), and bob holds 50 for 5 s (250), so alice gets 750 and bob 250 of a
1000 pool.

**13. What is a Bloom filter and why use one for revocation?**
A fixed-size bit array with k hash functions. "Not in the set" is always
correct, and "maybe" can be wrong, so we confirm maybes against an exact
set. It gives a constant-time, fixed-memory check on every request. With 100
keys we measured 0 false positives in 10,000 queries.

**14. What happens when a device is stolen?**
The issuer signs a revoke request. The backend adds the key to the
revocation set, cancels the owner's open orders, and logs it in the audit
chain. Anything signed by that device afterwards gets 403. The owner then
recovers onto a new device with their backup key.

**15. How does recovery work?**
At enrollment the device creates a backup key pair and exports the private
half once, as a recovery file stored offline. A recovery request (new device
key, new backup key) signed by that backup key replaces the device, revokes
the old device key and the used backup key, and is audited.

**16. How can a court freeze an account if only the owner can sign?**
Through a legal override. Any 2 of 3 authority keys (court, regulator,
depository) must sign the same override message. One authority alone is
rejected, and the attempt is logged.

**17. What is a hash-chained audit log?**
Each entry's hash covers the previous entry's hash plus its own contents.
Editing, deleting or reordering any entry breaks every later hash. It is
verified when the server loads, and recomputed in the browser.

**18. Is the audit log tamper-proof?**
Tamper-evident, not tamper-proof. Someone who rewrites the whole chain from
the start produces a consistent chain. Publishing the head hash to an
outside party periodically fixes that.

**19. Why does the device have a screen?**
What you see is what you sign. Malware in the browser can send a different
order to the device. The device shows the order parsed from the exact bytes
it will sign, so the user can catch it and press D. A signature alone can't
detect that attack.

**20. Why is the PIN typed on the device instead of the website?**
A PIN typed on the laptop can be captured by malware on the laptop. On the
keypad, it goes straight into the Pi's GPIO pins and never touches the
laptop or the network.

**21. How is the PIN stored and protected?**
As a salted SHA-256 hash, compared in constant time. The device allows 3
attempts, and the failure count is written to disk before each comparison,
so cutting power mid-check doesn't give a free try. After 3 failures it is
locked, even across restarts.

**22. What can root on the Pi still do today?**
Read the software key file, and reset the PIN files. This is the main reason
for the ATECC608A: the key can't be read out, and the chip can enforce the
PIN and counter itself.

**23. What changes when the chip arrives?**
Only the Signer implementation. The config is set to `signer = atecc` and
the device registers its new public key once. The backend, the message
format, the dashboard, the keypad and the OLED code stay the same, because
everything talks to the `Signer` interface.

**24. Why not use phone passkeys?**
Passkeys sign a login challenge, not the transaction. They have no dedicated
display of the order details, and no built-in multi-party override or
recovery protocol. A phone is also a general-purpose device with a large
attack surface.

**25. How do the keypad and OLED work electrically?**
- **Keypad:** 4 row pins are outputs and 4 column pins are inputs with
  pull-ups. We pull one row low at a time and read the columns, then
  debounce over 20 ms.
- **OLED and chip:** both sit on the I2C bus (SDA and SCL), at addresses
  0x3C and 0x60. Each answers only its own address.

**26. What is CORS and why does the device need it?**
Browsers block a page from reading another origin's responses unless that
server allows it. The dashboard calls the device directly at another address,
so the device returns `Access-Control-Allow-Origin` for the dashboard's
origin. It isn't security against non-browser programs: the keypad approval
is.

**27. Why are the backend and frontend separate programs?**
- They have different languages, jobs and lifecycles.
- The backend is the authority, and the UI is replaceable (a mobile app or
  another bank's portal could call the same API).
- Separation is also what lets the device be a different machine.

**28. How does persistence avoid corrupting data on a crash?**
The state is written to a temporary file, flushed to disk with `fsync`, then
renamed over the old file. A rename is atomic, so after a crash there is
either the complete old file or the complete new one.

**29. Can the LLM move money?**
No.
- It receives only facts the backend has already computed.
- Its output is shown as text and never parsed.
- No code path turns LLM output into an action. We tested a reply that said
  "transfer 999 units to mallory", and nothing changed.
- If the LLM is down, a template receipt is used.

**30. What are the main limitations and what would you do next?**
- **Limitations:**
  - the software key and PIN counter until the chip;
  - plain HTTP;
  - no KYC or chip attestation at enrollment;
  - institutional keys as files;
  - an unanchored audit chain;
  - a single backend.
- **Next:**
  - provision the chip and move the PIN check into it;
  - add TLS;
  - verify attestation at enrollment;
  - publish roots externally;
  - extend to mutual funds, gold, UPI approval, multi-signatory corporate
    accounts and inheritance.
