#pragma once
// ECDSA P-256 (secp256r1) verification, matching what the ATECC608A produces.
#include <string>

namespace sig {

// 128 hex chars (X||Y, no 0x04 prefix) that decode to a point on the curve.
bool validPublicKeyHex(const std::string& publicKeyHex);

// True only if signatureHex (r||s, 128 hex chars) is a valid ECDSA signature
// over SHA-256(message) by the private key matching publicKeyHex.
bool verifySignature(const std::string& publicKeyHex, const std::string& message,
                     const std::string& signatureHex);

}  // namespace sig
