There are **10 parts** in total:

1. The tools *(we're here)*
2. How programs talk (networking)
3. Cryptography, without maths
4. Hardware
5. The data structures
6. One signed order across every hop
7. Reading the browser Network tab
8. Honest limitations
9. Design decisions in one line each
10. 30 likely viva questions with model answers

*Answer to the PIN-file check, since we skipped it:* once the file is committed, it's in the history for good. Adding it to `.gitignore` later doesn't remove it. `.gitignore` only protects files that were never committed.

Here's the rest of Part 1, sorted by which part of the system each tool serves.

---

## Group 2: turning code into programs (g++, CMake)

### g++: the translator
- **What:** it turns C++ text that people can read into machine code, the raw instructions a CPU runs.
- **Key idea:** machine code is specific to one kind of CPU. Your laptop has an x86-64 chip and the Pi has an ARM chip. They speak different languages, so a program built on the laptop **can't run on the Pi**. The Pi compiles its own copy from the same source text.
- **Analogy:** one recipe, written out in English for one kitchen and in Japanese for another. Same dish, different instructions.
- **Industry:** the standard compiler on Linux and in most embedded toolchains. Alternatives are clang++ and MSVC.

### CMake: the blueprint
- **What:** you describe *what* to build (three programs and one crypto library). CMake works out *how* to build it on whichever machine it's running on.
- **Why it's needed:** g++ translates one file at a time. It doesn't know which files make up which program, what order to build them in, or what this machine has. CMake also **detects optional parts**. On the Pi it finds the keypad library and chip library and switches those features on. On the laptop they're missing, so it leaves them out and the build still succeeds.
- **Analogy:** an architect's blueprint, which each site manager turns into work orders for whatever crew and tools that site has.
- **Industry:** most C/C++ projects, and the Raspberry Pi Pico and ESP32 SDKs. Alternatives are hand-written Makefiles, Meson and Bazel.

---

## Group 3: the dashboard, i.e. the front counter (npm, Vite, React)

### npm: the librarian
- **What:** it reads a shopping list (`package.json`) and downloads those JavaScript libraries into a folder (`node_modules`).
- **Why it's needed:** without it you'd have to find and copy React and Vite by hand, at the right versions. It doesn't compile anything. It only fetches.

### Vite: the counter's back-office runner
- **What:** a development web server. It serves the dashboard to the browser and reloads instantly whenever a file is saved.
- **The important bit: the proxy.** The browser loads the dashboard from Vite, but the real data lives in the C++ backend. Vite forwards any request starting with `/api/` to the backend. To the browser, everything looks like it comes from one place. Without the proxy, the browser's security rules (CORS, covered in Part 2) would block calls to a different server.
- **Analogy:** a counter clerk who walks your form to the vault and brings back the answer, so you never deal with the vault directly.

### React: the self-updating display board
- **What:** you describe what the screen should look like for given data, and React redraws only the parts that changed when the data changes.
- **Why it's needed:** the dashboard refreshes tables every 2 seconds, tracks orders through several steps and has nine tabs. Updating all of that by hand would be fragile.
- **Industry:** Facebook, Instagram, Airbnb and many admin dashboards. Alternatives are Vue and Svelte.

---

## Group 4: the communication and security libraries (cpp-httplib, micro-ecc, cryptoauthlib, nlohmann/json, PicoSHA2)

### cpp-httplib: a web server in one file
- **What:** a C++ library that lets a program receive and send web (HTTP) requests.
- **Why it's needed:** it turns both the **backend** and the **device agent** into small web servers, so the dashboard, backend and device can all talk over the same standard method. The backend also uses it as a *client* to send questions to the local AI.
- **Industry:** small built-in web servers like this run inside routers, IoT devices and test tools.

### micro-ecc: the software wax seal
- **What:** a small library that creates digital signatures using a method called ECDSA on the P-256 curve. Part 3 explains signatures without maths.
- **Why it's needed:** it lets the device sign orders **in software** before the hardware chip is fitted. P-256 was picked on purpose because it's **the same method the ATECC608A chip uses**. Moving to the chip later changes *where* the signing happens, but the signatures look the same, so the backend never has to change.
- **Industry:** IoT firmware and small devices. Alternatives are OpenSSL and mbedTLS.

### cryptoauthlib: the hardware wax seal's instruction manual
- **What:** Microchip's official library for talking to its ATECC608A security chip.
- **Why it's needed:** the private key is created inside the chip and **can never be read out**. The program can't sign for itself, so it uses this library to ask the chip: "here's a fingerprint (digest) of the order, please sign it". The chip signs internally and hands back only the signature.
- **Analogy:** micro-ecc is a seal kept in a drawer, and anyone who opens the drawer can copy it. The chip is a seal welded inside a locked box that only stamps what you slide through the slot.
- **Industry:** device identity for IoT, accessory authentication (for example genuine printer cartridges), and cloud device-provisioning kits.

### Small helpers
- **nlohmann/json:** reads and writes JSON, the plain-text format all the messages use.
- **PicoSHA2:** computes SHA-256 fingerprints. A fingerprint is a short value that changes completely if a single character of the order changes.

---

## Group 5: talking to the Pi's physical parts (libgpiod, i2c-dev)

### libgpiod: the keypad's wires
- **What:** the modern Linux way to control GPIO pins, the Pi's general-purpose on/off pins.
- **How the keypad works:** the keys sit on a grid of rows and columns. The program powers one row at a time and checks which column responds. That tells it exactly which key is pressed.
- **Industry:** the standard on embedded Linux boards from every vendor. It replaced an older, now-deprecated method.

### i2c-dev: the shared two-wire bus
- **What:** I2C is a two-wire bus that lets several small chips share the same wires, each with its own address, like flats in one building.
- **Why it matters here:** **both the OLED screen and the ATECC608A chip sit on the same bus**. The screen driver writes pixels to the screen's address, and cryptoauthlib talks to the chip's address.

---

## Group 6: running the device unattended and safely (systemd, ufw)

### systemd: the building caretaker
- **What:** Linux's service manager. It starts programs at boot, restarts them if they crash, and limits what they're allowed to touch (sandboxing).
- **Why it's needed:** after a power cut, the device has to come back by itself with nobody logged in.
- **The key consequence (a likely viva question):** a background service has **no terminal**, so nobody can type a PIN or read a prompt on a keyboard and monitor. **That's why the keypad and OLED exist.** They're the device's own input and output, and they don't depend on a computer being attached.

### ufw: the doorman
- **What:** a simple front end to the Linux firewall.
- **Why it's needed:** the Pi accepts only two kinds of connection, SSH for admin access and the agent's port, and only from the local network. Everything else is refused. The fewer doors open, the fewer ways to attack it.
- **Industry:** standard on Ubuntu servers.

---

## Group 7: plain-English receipts (llama.cpp)

### llama.cpp: a private translator in the back room
- **What:** a program that runs an open AI language model locally, on your own machine, and accepts questions over HTTP.
- **Why it's needed:** it turns order data into a readable receipt ("You are sending 2 BTC to account X"). It runs locally because sending investors' financial data to a cloud AI would be a privacy and compliance problem.
- **Alternatives:** Ollama (which is built on llama.cpp), vLLM.

---

## The whole of Part 1 in one picture

| Job | Tools |
|---|---|
| Keep and share the code | git, GitHub |
| Build environment | WSL |
| Turn code into programs | g++, CMake |
| Front counter (dashboard) | npm, Vite, React |
| Communication and seals | cpp-httplib, micro-ecc, cryptoauthlib, JSON, SHA-256 |
| Device hardware | libgpiod (keypad), i2c-dev (OLED and chip) |
| Running safely, unattended | systemd, ufw |
| Readable receipts | llama.cpp |

---

**Check your understanding (the doc's three questions):**
1. Why can't the `pi_agent` program built on the laptop run on the Pi?
2. What does CMake decide that g++ alone doesn't?
3. Why does the systemd service need the keypad?

Answer whichever you can, and "idk" is fine for any of them. I'll correct your answers, then we'll start Part 2 (networking).

---

Part 1 is done, so here are Parts 2 to 9 in plain language. For Part 10 I'll point you to the file, because the model answers are already written to say out loud in the viva.

---

# Part 2: How programs talk (networking)

**Client and server.** A server waits for requests and a client sends them. Your system has four servers:

| Program | Port | Who calls it |
|---|---|---|
| Backend (the vault) | 8080 | Browser, through Vite |
| Vite (the counter) | 5173 | Browser |
| Device agent (the seal) | 9090 | Browser, directly |
| Local AI | 8081 | Backend only |

**Addresses and ports.** An IP address finds the *building* (the machine) and the port finds the *flat* (the program).
- `localhost` means "this same machine".
- `custody-pi.local` is the Pi's name on your Wi-Fi. When the device moved to the Pi, the dashboard's device address changed from `localhost:9090` to `custody-pi.local:9090`. That one change is what "running on separate machines" means in practice.

**Who's allowed to connect.**
- `0.0.0.0` means "accept connections from any network".
- `127.0.0.1` means "accept only from this machine".
- The AI uses `127.0.0.1`, so nothing outside the machine can reach it.

**REST API.** The backend offers named addresses (endpoints) such as `/api/orders`.
- **GET** = reading a notice board. It changes nothing and is safe to repeat.
- **POST** = handing in a form. It changes state.
- Replies come back as **JSON**, a plain-text list of named values.

**Status codes.** These are the server's short verdicts:

| Code | Meaning |
|---|---|
| 200 | OK |
| 400 | Badly formed request, or a stale timestamp |
| 401 | Bad signature or wrong PIN |
| 403 | Not allowed (revoked, frozen, rejected on the device) |
| 404 | Not found |
| 408 | Nobody touched the device within 60 s |
| 409 | Conflict (a reused nonce, or not enough units) |
| 423 | Device locked |
| 500 | The server itself failed |
| 503 | The authorities' trust file is missing |

**CORS: a browser courtesy, not a lock.**
- The rule: a browser lets a web page read replies only from the same origin it came from. This stops an evil website from quietly reading your bank's data using your login.
- How the backend gets around it: the Vite proxy makes it look like the same origin, so nothing extra is needed.
- How the device gets around it: the browser calls the device *directly*, so the device has to send a permission header naming the dashboard's address.
- The catch: only browsers obey CORS. A command-line tool like `curl` ignores it completely. **So the real security gate is the keypad approval, not CORS.**

---

# Part 3: Cryptography, without maths
This is the most important part for your viva.

**Hash (SHA-256): a fingerprint.**
- Any data goes in and a 32-byte fingerprint comes out.
- The same input always gives the same fingerprint, and changing one character gives a completely different one.
- You can't work backwards from the fingerprint to the data.
- It's used for signing, PIN storage, the Merkle tree and the audit chain.

**Key pair.**
- The **private key** is your wax seal. It's secret.
- The **public key** is a photo of the seal's pattern. Anyone can have it and use it to check impressions, but nobody can make a seal from the photo.

**Digital signature.**
- The device stamps the order's fingerprint with the private key, which produces 64 bytes.
- Anyone with the public key can check it.
- **It proves:** this exact key approved these exact bytes. Change one byte and the check fails.
- **It doesn't prove:** that the *human* meant it. That's the OLED's job.

**Why the backend only gets the public key.** It only needs to *check* seals, not make them. If hackers break into the backend, they get photos of seals, which are useless for forging.

**Replay attacks and nonces.**
- The attack: someone records a genuine signed "buy 10" and sends it again tomorrow.
- The defence: every request carries a **nonce** (a random number used once) and a timestamp.
- The backend refuses any nonce it has seen before (409) and any timestamp more than 5 minutes off (400).

**Canonical message.**
- The problem: the device and the server must fingerprint *exactly* the same bytes. If one writes `10` and the other `10.0`, an honest signature fails.
- The fix: one fixed format, `v2|order|alice|BOND-A|sell|10|100|nonce|ts`. Fields are kept exactly as typed, and the `|` character is banned inside fields so the format can't be ambiguous.

**What you see is what you sign (WYSIWYS).**
- The attack: malware in the browser shows you "sell at 100" but sends the device "sell at 105". The signature would be genuine.
- The defence: a screen the malware can't touch. The device's OLED shows what it's *actually* about to sign. If it's wrong, you press D.

**Salted PIN hash.**
- The device stores a fingerprint of a random value (the salt) plus the PIN, never the PIN itself.
- Because the salt is random, two devices with PIN 1234 store different fingerprints.
- A 4-digit PIN can still be guessed if the file is stolen, which is why the attempt counter, and later the chip, matter.

**2 of 3 authorities.**
- Court, regulator and depository each hold a key.
- Any override (such as freezing an account) needs two of the three to sign.
- One rogue or hacked authority can't act alone.

---

# Part 4: Hardware

**GPIO.**
- A pin the CPU can set to high (3.3 V) or low (0 V), or read.
- A **pull-up resistor** holds an input at "high" until a button connects it to ground.

**Keypad scanning.**
- 16 keys use only 8 wires: 4 rows × 4 columns.
- The Pi drives one row low at a time and checks which column goes low. The row and column together identify the key.
- It scans about 200 times a second.
- Analogy: asking each row of a classroom in turn "anyone standing?" and seeing which column they're in.

**Debounce.** Metal contacts chatter for a few milliseconds when pressed, which could look like several presses. A key only counts once it reads the same for 4 scans in a row (20 ms).

**I2C bus.**
- Two shared wires: SDA carries the data and SCL carries the clock.
- Every message starts with an address, and only the chip with that address answers. The OLED is `0x3C` and the security chip is `0x60`.
- Analogy: a shared phone line where you say the person's name before you speak.

**OLED.** 128 × 64 pixels, which is 1024 bytes. The program draws text into a copy of those bytes in memory, then sends the whole screen over I2C.

**ATECC608A chip.**
- It generates and keeps keys inside itself. It will sign, but it has **no command to read the key out**.
- **Locking** its configuration is **permanent and can't be undone**, which is why the project never locks it automatically.

---

# Part 5: The data structures

| Structure | What it solves | Picture it as |
|---|---|---|
| **Merkle tree** | Prove one holding is in the official state without revealing all of it. About 20 hashes for a million records | A tournament bracket: to prove a player was in it, show only the opponents on their path |
| **Max-heap / min-heap** | Instantly know the best buyer and the best seller | A pyramid where the best price always floats to the top |
| **Binary search** | Find where a coupon period starts in a holding history | Opening a dictionary in the middle and halving |
| **Hash map / set** | Owner → key, used nonces, revoked keys, all found instantly | A coat check: the ticket number takes you straight to the hook |
| **Bloom filter** | A fast "definitely not revoked" check in fixed memory (1 KiB) | A bouncer with a smudged list: "definitely not on it", or "maybe, let me check the real book" |
| **Min-heap by expiry** | Forget old nonces so memory doesn't grow forever | Milk cartons sorted by date: throw away from the front |
| **Hash-chained log** | Make edits to past actions detectable | Envelopes, each sealed with a fingerprint of the one before |
| **Lazy deletion** | Cancel an order in the middle of a heap cheaply | Crossing a name off a queue, then skipping it when it reaches the front |

**Price-time priority.** The best price matches first, and between equal prices the earlier order wins. The trade happens at the *resting* order's price, the one that was already waiting.

**Coupon by unit-seconds.** Each holder's share of the bond payment is units × seconds held during the period. This is fair to someone who sold halfway through, and stops someone buying one second before the snapshot to collect a full payment.

---

# Part 6: One order's full journey
This is the best story to tell in the viva.

1. **Browser:** alice types "sell 10 BOND-A at 101.00". React adds a nonce and the time.
2. **Laptop → Pi over Wi-Fi:** only the order details travel. No keys, no PIN.
3. **Device agent:** builds the canonical message and checks the device belongs to alice.
4. **OLED:** shows the order, read from the *exact* bytes it's about to sign.
5. **Keypad:** alice checks it and presses A to approve.
6. **Keypad:** she types her PIN. The attempt counter is saved *before* checking, then the PIN is checked against the salted hash. **The PIN never leaves the Pi.**
7. **Signer (chip or software):** the fingerprint goes in and a 64-byte signature comes out. **The private key never moves.**
8. **Pi → laptop:** the signature and public key come back.
9. **Browser → Vite → backend:** the order plus the signature is sent.
10. **Backend:** checks the request is well formed.
11. **Backend gate:**
    - Is alice registered?
    - Is the signature valid?
    - Is the timestamp fresh?
    - Has the nonce been used before?
    - Is the account frozen?
    - Does she have enough units?
12. **Matching engine:** bob's bid at 101.50 is the top of the buy heap, so the two orders match.
13. **Ledger:** 10 units move from alice to bob, and the Merkle root changes.
14. **Saving:** state is written to a temporary file, forced to disk, then swapped in. A crash can never leave a half-written file.
15. **Screen:** shows "matched".

---

# Part 7: Watching it live (browser Network tab)
This is your live demo trick.

1. Press **F12**, open **Network** and tick **Preserve log**.
2. Place an order and two rows appear:
   - **`sign`** (the call to the Pi): its headers show the CORS permission, its payload has no PIN or key, and its timing is long because it includes your time at the keypad.
   - **`orders`** (the call to the backend): its address shows `localhost:5173`, because the proxy is invisible to the browser.
3. **Demo of security:** reject on the device with D. The `sign` row shows 403, and **no `orders` row appears at all**, because nothing ever reached the backend.

---

# Part 8: Honest limitations
Examiners respect you for naming these yourself.

1. **The key is a file until the chip arrives.** Anyone with root access or the SD card can copy it.
2. **The PIN counter is also a file.** Root can reset it.
3. **Plain HTTP.** People on the Wi-Fi can read the traffic. They can't alter it or replay it, though, because of the signatures and nonces.
4. **First registration wins.** There's no identity check (KYC) and no proof the chip is genuine (attestation).
5. **Authority keys sit in one folder.** If two authorities collude, it's *recorded*, not *prevented*.
6. **The audit chain isn't published anywhere outside.** Someone who rewrote the whole chain from the start could go unnoticed.
7. **There's only one backend.** Reads are public, there's no cash side of the trade, and prices use floating-point numbers.

---

# Part 9: Design decisions in one line each
- **C++:** the device needs direct hardware access on embedded Linux, and the backend shares code with it.
- **Separate programs:** if the device depended on the laptop, it wouldn't be a real second factor.
- **A signature per transaction, not a login:** a logged-in session can be hijacked, but a signature covers one exact order.
- **Raw strings in the signed message:** no reformatting means the device and server never disagree.
- **Bloom filter:** a fast check on every request that uses fixed memory.
- **Min-heap for nonces:** memory stays bounded without weakening replay protection.
- **2 of 3 authorities:** court orders can be enforced without a single point of abuse.
- **Local AI:** readable receipts with no financial data sent to the cloud, and the AI is never allowed to act.

---

# Part 10: 30 viva questions with model answers
They're in [docs/LEARN.md:497](docs/LEARN.md#L497). Read them yourself, because they're already worded to be said aloud. The five most likely to come up:
- **Q1:** What problem does it solve?
- **Q2:** What does a signature prove?
- **Q19:** Why does the device have a screen?
- **Q22:** What can root on the Pi still do?
- **Q29:** Can the AI move money? (No. Its output is only ever shown as text and never turned into an action.)

---

**Five questions to test yourself across everything:**
1. A signature verifies correctly. What do you now know, and what *don't* you know?
2. Why does a reused nonce give 409 and not 400?
3. How can the OLED and the chip share the same two wires without confusion?
4. Why is a hacked backend less catastrophic than a copied device?
5. In the Network tab demo, why does rejecting on the device mean no `orders` request appears?

Answer whichever you like. Once I've corrected them, we can go back through any part in more depth.
