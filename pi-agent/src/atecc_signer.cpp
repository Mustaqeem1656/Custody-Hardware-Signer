#include "atecc_signer.h"
#include "hex.h"
#include "picosha2.h"

#include <mutex>
#include <stdexcept>
#include <vector>

#if defined(HAVE_CRYPTOAUTHLIB)
#include <cryptoauthlib.h>

// cryptoauthlib keeps one global device context; serialise every call.
static std::mutex g_chipMu;

static ATCAIfaceCfg makeCfg(int bus, int address7bit) {
    ATCAIfaceCfg cfg = cfg_ateccx08a_i2c_default;
    cfg.devtype = ATECC608;
    ATCA_IFACECFG_I2C_ADDRESS(&cfg) = static_cast<uint8_t>(address7bit << 1);  // library wants the 8-bit form
    cfg.atcai2c.bus = static_cast<uint8_t>(bus);
    cfg.atcai2c.baud = 400000;
    cfg.wake_delay = 1500;
    cfg.rx_retries = 20;
    return cfg;
}

static std::string statusText(ATCA_STATUS s) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(s) & 0xFFu);
    return buf;
}

bool AteccSigner::compiledIn() { return true; }

ChipInfo AteccSigner::probe(int bus, int address7bit) {
    std::lock_guard<std::mutex> lk(g_chipMu);
    ChipInfo info;
    ATCAIfaceCfg cfg = makeCfg(bus, address7bit);
    ATCA_STATUS s = atcab_init(&cfg);
    if (s != ATCA_SUCCESS) {
        char addr[8];
        std::snprintf(addr, sizeof(addr), "0x%02X", static_cast<unsigned>(address7bit));
        info.error = "atcab_init failed (" + statusText(s) + "): no chip at " + addr + " on bus " + std::to_string(bus);
        atcab_release();
        return info;
    }
    uint8_t rev[4] = {}, sn[9] = {};
    if ((s = atcab_info(rev)) != ATCA_SUCCESS) {
        info.error = "chip did not answer atcab_info (" + statusText(s) + ")";
        atcab_release();
        return info;
    }
    info.present = true;
    info.revision = hexutil::encode(rev, 4);
    if (atcab_read_serial_number(sn) == ATCA_SUCCESS) info.serial = hexutil::encode(sn, 9);
    atcab_is_config_locked(&info.configLocked);
    atcab_is_data_locked(&info.dataLocked);
    atcab_release();
    return info;
}

std::string AteccSigner::generateKey(int bus, int address7bit, int slot) {
    ChipInfo info = probe(bus, address7bit);
    if (!info.present) throw std::runtime_error(info.error);
    if (!info.configLocked)
        throw std::runtime_error("config zone is not locked, so the chip cannot generate keys yet. "
                                 "See docs/CHIP_SETUP.md (locking is IRREVERSIBLE and is your decision).");
    std::lock_guard<std::mutex> lk(g_chipMu);
    ATCAIfaceCfg cfg = makeCfg(bus, address7bit);
    if (atcab_init(&cfg) != ATCA_SUCCESS) throw std::runtime_error("atcab_init failed");
    uint8_t pub[64];
    ATCA_STATUS s = atcab_genkey(static_cast<uint16_t>(slot), pub);
    atcab_release();
    if (s != ATCA_SUCCESS) throw std::runtime_error("atcab_genkey failed (" + statusText(s) + "); is slot " + std::to_string(slot) + " configured as a private key slot?");
    return hexutil::encode(pub, 64);
}

AteccSigner::AteccSigner(int bus, int address7bit, int slot) : slot_(slot) {
    ChipInfo info = probe(bus, address7bit);
    if (!info.present) throw std::runtime_error(info.error);
    if (!info.configLocked || !info.dataLocked)
        throw std::runtime_error("chip found (serial " + info.serial + ") but not provisioned: config " +
                                 (info.configLocked ? "locked" : "UNLOCKED") + ", data " + (info.dataLocked ? "locked" : "UNLOCKED") +
                                 ". See docs/CHIP_SETUP.md.");
    std::lock_guard<std::mutex> lk(g_chipMu);
    ATCAIfaceCfg cfg = makeCfg(bus, address7bit);
    if (atcab_init(&cfg) != ATCA_SUCCESS) throw std::runtime_error("atcab_init failed");
    ATCA_STATUS s = atcab_get_pubkey(static_cast<uint16_t>(slot_), pub_.data());
    if (s != ATCA_SUCCESS) {
        atcab_release();
        throw std::runtime_error("no public key in slot " + std::to_string(slot_) + " (" + statusText(s) + "); run pi_agent --chip-genkey");
    }
    // Keep the session open for signing.
}

AteccSigner::~AteccSigner() {
    std::lock_guard<std::mutex> lk(g_chipMu);
    atcab_release();
}

std::string AteccSigner::publicKeyHex() const { return hexutil::encode(pub_.data(), pub_.size()); }

std::string AteccSigner::sign(const std::string& message) {
    std::vector<uint8_t> digest(32);
    picosha2::hash256(message.begin(), message.end(), digest.begin(), digest.end());
    uint8_t sig[64];
    std::lock_guard<std::mutex> lk(g_chipMu);
    ATCA_STATUS s = atcab_sign(static_cast<uint16_t>(slot_), digest.data(), sig);
    if (s != ATCA_SUCCESS) throw std::runtime_error("chip signing failed (" + statusText(s) + ")");
    return hexutil::encode(sig, 64);
}

#else  // built without cryptoauthlib

bool AteccSigner::compiledIn() { return false; }
ChipInfo AteccSigner::probe(int, int) {
    ChipInfo i;
    i.error = "pi_agent was built without cryptoauthlib (see docs/CHIP_SETUP.md to install it)";
    return i;
}
std::string AteccSigner::generateKey(int, int, int) { throw std::runtime_error(probe(0, 0).error); }
AteccSigner::AteccSigner(int, int, int slot) : slot_(slot) { throw std::runtime_error(probe(0, 0).error); }
AteccSigner::~AteccSigner() {}
std::string AteccSigner::publicKeyHex() const { return ""; }
std::string AteccSigner::sign(const std::string&) { throw std::runtime_error("no chip support"); }

#endif
