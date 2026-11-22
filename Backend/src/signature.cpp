#include "signature.h"
#include "hex.h"
#include "picosha2.h"
#include "uECC.h"

#include <vector>

namespace sig {

bool validPublicKeyHex(const std::string& publicKeyHex) {
    std::vector<uint8_t> pub;
    if (!hexutil::decode(publicKeyHex, pub) || pub.size() != 64) return false;
    return uECC_valid_public_key(pub.data(), uECC_secp256r1()) == 1;
}

bool verifySignature(const std::string& publicKeyHex, const std::string& message,
                     const std::string& signatureHex) {
    std::vector<uint8_t> pub, s;
    if (!hexutil::decode(publicKeyHex, pub) || pub.size() != 64) return false;
    if (!hexutil::decode(signatureHex, s) || s.size() != 64) return false;
    std::vector<uint8_t> digest(picosha2::k_digest_size);
    picosha2::hash256(message.begin(), message.end(), digest.begin(), digest.end());
    return uECC_verify(pub.data(), digest.data(), static_cast<unsigned>(digest.size()), s.data(),
                       uECC_secp256r1()) == 1;
}

}  // namespace sig
