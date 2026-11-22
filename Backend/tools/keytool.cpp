// custody_keytool: offline key and signing tool for institutional keys
// (issuer, court, regulator, depository) and for recovery files.
//
// In production each of these keys would live in its own HSM or hardware
// device, held by a different organisation. Here they are files in a
// directory OUTSIDE the repository (default ~/custody-keys), mode 0600.
//
//   custody_keytool init-trust <keydir> <datadir>   create issuer + 3 authority keys, write <datadir>/trust.json
//   custody_keytool keygen <file.priv>              new P-256 key, prints public key
//   custody_keytool pubkey <keyfile>                public key of a key or recovery file
//   custody_keytool build <type> k=v ...            canonical message (nonce and ts filled in if omitted)
//   custody_keytool sign <keyfile> <message>        signature (r||s hex) over SHA-256(message)
//   custody_keytool verify <pubhex> <message> <sig>
#include "canonical_message.h"
#include "hex.h"
#include "json.hpp"
#include "picosha2.h"
#include "signature.h"
#include "uECC.h"

#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

static int fail(const std::string& m) {
    std::cerr << "error: " << m << "\n";
    return 1;
}

static std::string randomHex(size_t bytes) {
    std::vector<uint8_t> b(bytes);
    int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0 || ::read(fd, b.data(), bytes) != static_cast<ssize_t>(bytes)) throw std::runtime_error("no /dev/urandom");
    ::close(fd);
    return hexutil::encode(b.data(), b.size());
}

// Finds the first 64-hex-character token in a key or recovery file.
static bool loadPrivate(const std::string& path, std::vector<uint8_t>& priv) {
    std::ifstream in(path);
    if (!in) return false;
    std::string tok;
    while (in >> tok)
        if (tok.size() == 64 && hexutil::decode(tok, priv) && priv.size() == 32) return true;
    return false;
}

static std::string pubOf(const std::vector<uint8_t>& priv) {
    uint8_t pub[64];
    if (!uECC_compute_public_key(priv.data(), pub, uECC_secp256r1())) throw std::runtime_error("invalid private key");
    return hexutil::encode(pub, 64);
}

static std::string keygen(const std::string& path) {
    if (std::ifstream(path).good()) throw std::runtime_error(path + " already exists; refusing to overwrite a key");
    uint8_t pub[64], priv[32];
    if (!uECC_make_key(pub, priv, uECC_secp256r1())) throw std::runtime_error("key generation failed");
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) throw std::runtime_error("cannot create " + path);
    std::string line = hexutil::encode(priv, 32) + "\n";
    if (::write(fd, line.data(), line.size()) != static_cast<ssize_t>(line.size())) throw std::runtime_error("write failed");
    ::close(fd);
    return hexutil::encode(pub, 64);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: custody_keytool init-trust|keygen|pubkey|build|sign|verify ...\n";
        return 2;
    }
    std::string cmd = argv[1];
    try {
        if (cmd == "keygen" && argc == 3) {
            std::cout << keygen(argv[2]) << "\n";
        } else if (cmd == "pubkey" && argc == 3) {
            std::vector<uint8_t> priv;
            if (!loadPrivate(argv[2], priv)) return fail("no private key found in " + std::string(argv[2]));
            std::cout << pubOf(priv) << "\n";
        } else if (cmd == "init-trust" && argc == 4) {
            std::string keydir = argv[2], datadir = argv[3];
            ::mkdir(keydir.c_str(), 0700);
            ::chmod(keydir.c_str(), 0700);
            ::mkdir(datadir.c_str(), 0755);
            nlohmann::json trust = {{"authorities", nlohmann::json::object()}};
            for (std::string name : {"issuer", "court", "regulator", "depository"}) {
                std::string path = keydir + "/" + name + ".priv";
                std::vector<uint8_t> priv;
                std::string pub;
                if (loadPrivate(path, priv)) {
                    pub = pubOf(priv);
                    std::cout << "kept     " << path << "\n";
                } else {
                    pub = keygen(path);
                    std::cout << "created  " << path << "\n";
                }
                if (name == "issuer") trust["issuer"] = pub;
                else trust["authorities"][name] = pub;
            }
            std::ofstream(datadir + "/trust.json") << trust.dump(2) << "\n";
            std::cout << "wrote    " << datadir << "/trust.json (public keys only)\n"
                      << "Private keys stay in " << keydir << ". Never copy them into the repository.\n";
        } else if (cmd == "build" && argc >= 3) {
            std::map<std::string, std::string> v;
            for (int i = 3; i < argc; ++i) {
                std::string kv = argv[i];
                auto eq = kv.find('=');
                if (eq == std::string::npos) return fail("expected key=value, got " + kv);
                v[kv.substr(0, eq)] = kv.substr(eq + 1);
            }
            if (!v.count("nonce")) v["nonce"] = randomHex(16);
            if (!v.count("ts")) v["ts"] = std::to_string(std::time(nullptr));
            std::string err, msg = canonical::build(argv[2], v, err);
            if (msg.empty()) return fail(err);
            std::cout << msg << "\n";
        } else if (cmd == "sign" && argc == 4) {
            std::vector<uint8_t> priv;
            if (!loadPrivate(argv[2], priv)) return fail("no private key found in " + std::string(argv[2]));
            std::string msg = argv[3], type;
            std::map<std::string, std::string> fields;
            if (!canonical::parse(msg, type, fields)) return fail("not a valid canonical v2 message: " + msg);
            std::vector<uint8_t> d(32);
            picosha2::hash256(msg.begin(), msg.end(), d.begin(), d.end());
            uint8_t s[64];
            if (!uECC_sign(priv.data(), d.data(), 32, s, uECC_secp256r1())) return fail("signing failed");
            std::cout << hexutil::encode(s, 64) << "\n";
        } else if (cmd == "verify" && argc == 5) {
            bool ok = sig::verifySignature(argv[2], argv[3], argv[4]);
            std::cout << (ok ? "VALID" : "INVALID") << "\n";
            return ok ? 0 : 1;
        } else {
            std::cerr << "unknown command or wrong number of arguments\n";
            return 2;
        }
    } catch (const std::exception& e) {
        return fail(e.what());
    }
    return 0;
}
