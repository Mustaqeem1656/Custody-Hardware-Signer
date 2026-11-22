# Hardware: wiring the keypad, OLED and (later) the ATECC608A

**Do not wire anything with the Pi powered on.** Shut down first
(`sudo poweroff`), unplug the power, wire, check twice, then power up.
All three parts run at **3.3 V**. Never connect any of their pins to 5 V
(pins 2 and 4).

## Parts

| Part | Interface | Pi resources |
|------|-----------|--------------|
| 4x4 membrane keypad (8-pin ribbon) | GPIO (matrix scan) | GPIO 5, 6, 13, 19 (rows), 12, 16, 20, 21 (columns) |
| 0.96 inch SSD1306 OLED, 128x64, I2C (4 pins: VCC GND SCL SDA) | I2C bus 1, address 0x3C | pins 1, 3, 5, 6 |
| ATECC608A breakout (later) | I2C bus 1, address 0x60 | shares pins 3 and 5 with the OLED |

## Wiring table

| Wire from | To Pi physical pin | Pi signal |
|-----------|--------------------|-----------|
| OLED VCC | 1 | 3.3 V |
| OLED GND | 6 | Ground |
| OLED SDA | 3 | GPIO 2 (I2C1 SDA) |
| OLED SCL | 5 | GPIO 3 (I2C1 SCL) |
| Keypad R1 (row 1: 1 2 3 A) | 29 | GPIO 5 |
| Keypad R2 (row 2: 4 5 6 B) | 31 | GPIO 6 |
| Keypad R3 (row 3: 7 8 9 C) | 33 | GPIO 13 |
| Keypad R4 (row 4: * 0 # D) | 35 | GPIO 19 |
| Keypad C1 (column 1: 1 4 7 *) | 32 | GPIO 12 |
| Keypad C2 (column 2: 2 5 8 0) | 36 | GPIO 16 |
| Keypad C3 (column 3: 3 6 9 #) | 38 | GPIO 20 |
| Keypad C4 (column 4: A B C D) | 40 | GPIO 21 |
| Chip VCC (later) | 17 | 3.3 V (second 3.3 V pin) |
| Chip GND (later) | 9 | Ground |
| Chip SDA (later) | 3 | same wire as OLED SDA |
| Chip SCL (later) | 5 | same wire as OLED SCL |

Most 4x4 membrane keypads have the 8 ribbon pins ordered R1 R2 R3 R4 C1 C2 C3
C4 from left to right with the keys facing you, but some are reversed. The
keypad test below tells you immediately if rows and columns are swapped. If
they are, swap the numbers in `keypad_rows` and `keypad_cols` in the config
instead of re-wiring.

No resistors are needed:
- **Keypad:** the column pins use the Pi's internal pull-up resistors. A
  pressed key connects a column to the one row being driven low.
- **I2C:** the Pi already has 1.8 kOhm pull-ups on SDA and SCL, and most OLED
  modules add their own.

## Pi header (pins used are marked)

```
                    Pi 3 Model B, 40-pin header, USB ports pointing down
                    pin 1 is the corner nearest the SD card slot

                     3V3   (1) (2)   5V          <- OLED VCC on pin 1
       OLED SDA    GPIO2   (3) (4)   5V
       OLED SCL    GPIO3   (5) (6)   GND         <- OLED GND
                   GPIO4   (7) (8)   GPIO14
       chip GND      GND   (9) (10)  GPIO15
                  GPIO17  (11) (12)  GPIO18
                  GPIO27  (13) (14)  GND
                  GPIO22  (15) (16)  GPIO23
       chip VCC      3V3  (17) (18)  GPIO24
                  GPIO10  (19) (20)  GND
                   GPIO9  (21) (22)  GPIO25
                  GPIO11  (23) (24)  GPIO8
                     GND  (25) (26)  GPIO7
                   GPIO0  (27) (28)  GPIO1
       keypad R1   GPIO5  (29) (30)  GND
       keypad R2   GPIO6  (31) (32)  GPIO12      keypad C1
       keypad R3  GPIO13  (33) (34)  GND
       keypad R4  GPIO19  (35) (36)  GPIO16      keypad C2
                  GPIO26  (37) (38)  GPIO20      keypad C3
                     GND  (39) (40)  GPIO21      keypad C4

       SDA (pin 3) and SCL (pin 5) are a shared bus: OLED (0x3C) and chip (0x60)
       both connect to the same two wires. Each answers only to its own address.
```

## Checks after wiring (Pi over SSH)

**1. I2C is enabled and the OLED answers at 0x3C:**
```
ls /dev/i2c-1
i2cdetect -y 1
```
You should see `3c` in the grid. After the chip is added you should also see
`60`. An empty grid means a wiring fault on SDA or SCL. If `/dev/i2c-1` is
missing, run `sudo raspi-config nonint do_i2c 0` and reboot.

**2. The OLED test screen:**
```
/opt/custody/pi_agent --test-oled
```
The screen should show an inverted title bar, all printable characters and a
bottom border. Press Enter in the terminal to finish.

**3. The keypad test:**
```
/opt/custody/pi_agent --test-keypad
```
Press every key. Each press should print exactly one line, such as
`key: 5`. Holding a key should not repeat it. Press D three times to quit.
- Wrong keys (for example 4 prints as 2): rows and columns are swapped. Swap
  the two lists in `/etc/custody/agent.conf`.
- One row or column never works: check that wire.

**4. The full device in the foreground, before enabling the service:**
```
sudo -u custody /opt/custody/pi_agent --config /etc/custody/agent.conf
```

## What each part protects

- **Keypad:** the PIN is typed on the device, so it never passes through the
  laptop's keyboard, browser or network, where malware could record it.
- **OLED:** the device shows the order rendered from the exact bytes it is
  about to sign. A compromised browser can send a different price, but the
  device screen shows the real one. This is "what you see is what you sign".
- **ATECC608A:** the private key is generated inside the chip and can never
  be read out, so stealing the SD card no longer steals the key.
