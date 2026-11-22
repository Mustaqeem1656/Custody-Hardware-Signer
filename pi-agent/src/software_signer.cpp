// DEV ONLY. See the warning in software_signer.h: the private key sits in a file.
#include "software_signer.h"
#include "hex.h"
#include "picosha2.h"
#include "uECC.h"

#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <vector>

SoftwareSigner::SoftwareSigner(const std::string& dataDir) {
    const std::string path = dataDir + "/device_key.priv";
    const uECC_Curve curve = uECC_secp256r1();

    std::ifstream in(path);
    if (in) {
        std::string hex;
        in >> hex;
        std::vector<uint8_t> bytes;
        if (!hexutil::decode(hex, bytes) || bytes.size() != 32)
            throw std::runtime_error("corrupt key file: " + path);
        std::copy(bytes.begin(), bytes.end(), priv_.begin());
        if (!uECC_compute_public_key(priv_.data(), pub_.data(), curve))
            throw std::runtime_error("key file does not contain a valid P-256 private key");
        return;
    }

    // First run: generate a key pair. micro-ecc draws randomness from /dev/urandom.
    if (!uECC_make_key(pub_.data(), priv_.data(), curve))
        throw std::runtime_error("key generation failed (no random source?)");
    {
        std::ofstream out(path, std::ios::trunc);
        if (!out) throw std::runtime_error("cannot write key file: " + path);
        out << hexutil::encode(priv_.data(), priv_.size()) << "\n";
    }
    chmod(path.c_str(), 0600);  // owner-only. Does not stop root. Still insecure.
    created_ = true;
}

std::string SoftwareSigner::publicKeyHex() const {
    return hexutil::encode(pub_.data(), pub_.size());
}

std::string SoftwareSigner::sign(const std::string& message) {
    std::vector<uint8_t> digest(picosha2::k_digest_size);
    picosha2::hash256(message.begin(), message.end(), digest.begin(), digest.end());
    uint8_t sig[64];
    if (!uECC_sign(priv_.data(), digest.data(), static_cast<unsigned>(digest.size()), sig,
                   uECC_secp256r1()))
        throw std::runtime_error("signing failed");
    return hexutil::encode(sig, sizeof(sig));
}
