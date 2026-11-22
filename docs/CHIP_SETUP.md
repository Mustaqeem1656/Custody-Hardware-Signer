# ATECC608A setup

The software is ready for the chip. `AteccSigner` sits behind the same
`Signer` interface as the software key. It is selected with `signer = atecc`
or `signer = auto` in `/etc/custody/agent.conf`, and it falls back to the
software signer, with a loud log message, if no usable chip is found.

> **IRREVERSIBLE STEPS ARE MARKED IN RED BOXES BELOW.** Locking a zone can
> never be undone: a mistake in the configuration makes the chip permanently
> unusable for this purpose. None of the project code performs any locking.
> Nothing in this document is run automatically.

## 1. Wiring (shares the bus with the OLED)

| Chip pin | Pi pin | Note |
|----------|--------|------|
| VCC | 17 (3.3 V) | never 5 V |
| GND | 9 | |
| SDA | 3 (GPIO 2) | same wire as the OLED's SDA |
| SCL | 5 (GPIO 3) | same wire as the OLED's SCL |

I2C is a shared bus: the Pi sends an address at the start of every message,
and only the device with that address answers. The OLED is 0x3C and the chip
is 0x60, so they never clash. See `docs/HARDWARE.md` for the header diagram.

## 2. Check that the chip answers

On the Pi, over SSH:

**Both addresses should appear: 3c (OLED) and 60 (chip):**
```
i2cdetect -y 1
```
The ATECC608A sleeps between commands and sometimes does not show in
`i2cdetect` until it is woken. If `60` is missing, still try step 3.

**Install cryptoauthlib and rebuild the agent with chip support:**
```
cd ~/custody
bash pi-agent/deploy/setup_pi.sh --with-chip
```

**Read the chip's revision, serial number and lock state (read-only):**
```
/opt/custody/pi_agent --chip-info
```
A new chip prints `config zone: unlocked` and `data zone: unlocked`.

## 3. Configuration to use

In `/etc/custody/agent.conf`:
```
signer = auto          # use the chip when it is provisioned, else the software key
i2c_bus = /dev/i2c-1
atecc_address = 0x60
atecc_slot = 0
```

Until the chip is provisioned (steps 4 to 6), `signer = auto` keeps using the
software key and logs why the chip was skipped, for example "chip found but
not provisioned: config UNLOCKED".

## 4. Write the configuration zone (reversible until step 5)

The configuration zone (128 bytes) decides what each of the 16 key slots may
do. For this project only slot 0 matters. It must be an **ECC P-256 private
key, generated internally, never readable, and usable for signing**.
cryptoauthlib's test configuration for the 608 uses `SlotConfig = 0x8720`
and `KeyConfig = 0x3300` for slot 0. Check those values against the ATECC608A
datasheet (sections "SlotConfig" and "KeyConfig") before writing.

Writing the configuration (`atcab_write_config_zone`) can be repeated as
often as needed until the zone is locked.

<table><tr><td>

**IRREVERSIBLE: step 5, lock the configuration zone**

`atcab_lock_config_zone()` freezes the slot rules forever. After this, the
configuration can never be changed. Only do this after reading the
configuration back (`atcab_read_config_zone`) and checking every byte
against the datasheet.

</td></tr></table>

## 5. Generate the key inside the chip

After the config zone is locked:
```
/opt/custody/pi_agent --chip-genkey
```
This calls `atcab_genkey(slot 0)`. The chip creates the private key
internally and returns only the public key. The command does not lock
anything.

<table><tr><td>

**IRREVERSIBLE: step 6, lock the data zone**

`atcab_lock_data_zone()` makes slot contents permanent according to the
slot rules. After this, slot 0's private key can never be read or replaced
by writing. The agent requires both zones locked before it uses the chip, so
that the key's protections are actually in force.

</td></tr></table>

The project deliberately has **no command that locks**. When you are ready,
say "yes, lock it" and a separate provisioning tool can be written that:
1. prints the full configuration to be written;
2. asks for confirmation;
3. writes it, then reads it back and compares;
4. asks again before each lock.

## 6. Switch over

```
sudo systemctl restart custody-agent
journalctl -u custody-agent -n 20
```
Look for `Signer: ATECC608A chip in use.` The device now has a **new**
public key, generated inside the chip. Register it for the owner through the
recovery flow (Devices tab), or through a fresh registration on a test
backend. The old software key file in `/var/lib/custody/device_key.priv`
should then be deleted:
```
sudo shred -u /var/lib/custody/device_key.priv
```

## What changes and what does not

| Changes | Does not change |
|---------|-----------------|
| Key generated and kept inside the chip | Backend verification (same P-256, same message bytes) |
| `signer = atecc` or `auto` | Dashboard, browser-to-device protocol |
| A new public key, registered once | Keypad, OLED, PIN flow |
| | `shared/canonical_message.h` |

## Still enforced in software after the chip

- **The PIN check and attempt counter** live in files under
  `/var/lib/custody`, so root on the Pi could reset them. The next step would
  make slot 0 require authorisation (the chip's `CheckMac` against a
  PIN-derived secret) and use the chip's monotonic counter for attempts.
  Then even root cannot bypass the PIN.
- **Attestation:** the backend does not yet verify that a public key really
  came from a genuine ATECC608A. Microchip's TrustFLEX parts ship with a
  certificate chain for that.
