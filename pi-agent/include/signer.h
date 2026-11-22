#pragma once
// THE SEAM. Everything else in the agent talks to this interface only.
//
// Today:  SoftwareSigner  - key in a file on disk (dev only, insecure).
// Later:  AteccSigner     - key generated inside the ATECC608A, never leaves it;
//                           sign() sends the 32-byte digest over I2C and the
//                           chip returns r||s.
// Swapping one for the other changes one line in main.cpp and nothing else:
// the HTTP server, PinGuard, the message format and the backend stay the same.
#include <string>

class Signer {
public:
    virtual ~Signer() = default;

    // Uncompressed P-256 public key without the 0x04 prefix: X||Y, 64 bytes,
    // returned as 128 hex characters.
    virtual std::string publicKeyHex() const = 0;

    // ECDSA P-256 over SHA-256(message). Returns r||s, 64 bytes, as 128 hex
    // characters. Throws std::runtime_error on failure.
    virtual std::string sign(const std::string& message) = 0;

    // Short description shown by GET /pubkey, e.g. "software" or "atecc608a".
    virtual std::string kind() const = 0;
};
