#pragma once
// ============================================================================
//  DEV ONLY. INSECURE. DO NOT USE WITH REAL ASSETS.
//
//  SoftwareSigner keeps the private key as plain hex in <data-dir>/device_key.priv.
//  Anyone who can read that file (any root user, any malware running as you,
//  anyone who copies the SD card or the WSL disk image) can steal the key and
//  sign orders as this investor without the PIN.
//
//  That is exactly the problem the ATECC608A solves: its key is generated
//  inside the chip and there is no command that reads it out.
// ============================================================================
#include "signer.h"
#include <array>
#include <cstdint>
#include <string>

class SoftwareSigner : public Signer {
public:
    // Loads the key from dataDir, or generates and saves a new one on first run.
    explicit SoftwareSigner(const std::string& dataDir);

    std::string publicKeyHex() const override;
    std::string sign(const std::string& message) override;
    std::string kind() const override { return "software (dev only, key stored in a file)"; }

    bool createdNewKey() const { return created_; }

private:
    std::array<uint8_t, 32> priv_{};
    std::array<uint8_t, 64> pub_{};
    bool created_ = false;
};
