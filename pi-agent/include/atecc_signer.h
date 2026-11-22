#pragma once
// AteccSigner: the real thing. The private key is generated INSIDE the
// ATECC608A and there is no command that reads it out. sign() sends only the
// 32-byte SHA-256 digest over I2C; the chip returns r||s.
//
// Uses Microchip cryptoauthlib over Linux i2c-dev (/dev/i2c-<bus>, address
// 0x60). It shares the bus with the OLED at 0x3C.
//
// This file NEVER locks anything. Locking the config and data zones is
// irreversible and is documented in docs/CHIP_SETUP.md for the owner to do.
#include "signer.h"

#include <array>
#include <cstdint>
#include <string>

struct ChipInfo {
    bool present = false;
    std::string revision, serial;
    bool configLocked = false, dataLocked = false;
    std::string error;
};

class AteccSigner : public Signer {
public:
    // Throws std::runtime_error (with a clear reason) if the chip is missing,
    // not provisioned, or the slot has no key. The caller then falls back.
    AteccSigner(int bus, int address7bit, int slot);
    ~AteccSigner() override;

    std::string publicKeyHex() const override;
    std::string sign(const std::string& message) override;
    std::string kind() const override { return "atecc608a (key inside the chip, slot " + std::to_string(slot_) + ")"; }

    static bool compiledIn();
    static ChipInfo probe(int bus, int address7bit);
    // Generates a new key in `slot` (needs config zone locked). Does NOT lock anything.
    static std::string generateKey(int bus, int address7bit, int slot);

private:
    int slot_;
    std::array<uint8_t, 64> pub_{};
};
