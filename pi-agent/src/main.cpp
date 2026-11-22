// pi_agent: the investor's signing device.
//
//   GET  /pubkey  -> device public key (+ backup key if one was created)
//   POST /sign    -> show the order on the device, owner approves with A (or
//                    rejects with D), enters the PIN, and only then is it signed
//
// The private key never leaves the Signer. Only signatures and public keys are
// ever sent over HTTP. The PIN never leaves the device's own input.
//
// Modes:
//   pi_agent [--config FILE] [--port N] [--data-dir DIR] [--pin-input terminal|keypad]
//            [--display console|oled] [--signer software|atecc|auto] [--allow-origin LIST]
//   pi_agent --make-recovery FILE   create the backup (recovery) key, write it to FILE once
//   pi_agent --test-keypad          print each key pressed
//   pi_agent --test-oled            draw a test screen
//   pi_agent --chip-info            probe the ATECC608A
//   pi_agent --chip-genkey          generate the device key inside the chip (no locking)
#include "agent_config.h"
#include "atecc_signer.h"
#include "canonical_message.h"
#include "device_ui.h"
#include "hex.h"
#include "httplib.h"
#include "keypad_pin_input.h"
#include "pin_guard.h"
#include "software_signer.h"
#include "ssd1306_display.h"
#include "terminal_io.h"
#include "uECC.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using std::cout;

static std::string q(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) o += c;
    }
    return o + "\"";
}
static void sendJson(httplib::Response& res, int status, const std::string& body) {
    res.status = status;
    res.set_content(body, "application/json");
}
static void sendError(httplib::Response& res, int status, const std::string& msg) {
    sendJson(res, status, "{\"error\":" + q(msg) + "}");
}

static bool mkdirs(const std::string& path) {
    std::string cur;
    std::stringstream ss(path);
    std::string part;
    if (!path.empty() && path[0] == '/') cur = "/";
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        cur += part + "/";
        if (mkdir(cur.c_str(), 0700) != 0 && errno != EEXIST) return false;
    }
    return true;
}

static std::unique_ptr<PinInput> makeInput(const AgentConfig& c) {
    if (c.pinInput == "keypad") return std::make_unique<KeypadPinInput>(std::make_unique<Keypad>(c.gpioChip, c.keypadRows, c.keypadCols));
    return std::make_unique<TerminalPinInput>();
}
static std::unique_ptr<StatusDisplay> makeDisplay(const AgentConfig& c) {
    if (c.display == "oled") return std::make_unique<Ssd1306Display>(c.i2cBus, c.oledAddress);
    return std::make_unique<ConsoleDisplay>();
}

// ---- THE SEAM: which Signer implementation holds the key. ----
static std::unique_ptr<Signer> makeSigner(const AgentConfig& c) {
    if (c.signer == "atecc" || c.signer == "auto") {
        try {
            auto s = std::make_unique<AteccSigner>(c.i2cBusNumber(), c.ateccAddress, c.ateccSlot);
            cout << "Signer: ATECC608A chip in use." << std::endl;
            return s;
        } catch (const std::exception& e) {
            cout << "Signer: chip not usable (" << e.what() << ")\n"
                 << "        FALLING BACK to SoftwareSigner (dev only, key in a file)." << std::endl;
        }
    }
    auto sw = std::make_unique<SoftwareSigner>(c.dataDir);
    if (sw->createdNewKey()) cout << "Generated a new software device key in " << c.dataDir << std::endl;
    return sw;
}

static std::string readBackupPub(const std::string& dataDir) {
    std::ifstream in(dataDir + "/backup.pub");
    std::string k;
    in >> k;
    return k;
}

// Creates the backup key used only for recovery. The private half is written
// once to `outFile` for the owner to store OFFLINE (print it, USB stick in a
// safe); the agent keeps only the public half.
static int makeRecovery(const AgentConfig& c, const std::string& outFile) {
    if (!readBackupPub(c.dataDir).empty()) {
        std::cerr << "This device already has a backup key (" << c.dataDir << "/backup.pub). Refusing to make another.\n";
        return 1;
    }
    uint8_t pub[64], priv[32];
    if (!uECC_make_key(pub, priv, uECC_secp256r1())) { std::cerr << "key generation failed\n"; return 1; }
    std::string privHex = hexutil::encode(priv, 32), pubHex = hexutil::encode(pub, 64);
    int fd = ::open(outFile.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) { std::cerr << "cannot create " << outFile << ": " << std::strerror(errno) << " (it must not exist yet)\n"; return 1; }
    std::string grouped;
    for (size_t i = 0; i < privHex.size(); i += 4) grouped += privHex.substr(i, 4) + (i + 4 < privHex.size() ? "-" : "");
    std::ostringstream o;
    o << "# custody RECOVERY KEY for device '" << c.label << "'\n"
      << "# Anyone holding this file can replace this owner's signing device.\n"
      << "# Store it OFFLINE (printed, or on a USB stick in a safe). Never commit it, never email it.\n"
      << "RECOVERY-KEY " << privHex << "\n"
      << "# Same key, grouped for writing down: " << grouped << "\n"
      << "# Backup public key (registered with the backend): " << pubHex << "\n";
    std::string text = o.str();
    if (::write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size())) { std::cerr << "write failed\n"; return 1; }
    ::close(fd);
    std::ofstream(c.dataDir + "/backup.pub") << pubHex << "\n";
    std::memset(priv, 0, sizeof(priv));
    cout << "Recovery key written to " << outFile << " (mode 0600).\n"
         << "Recovery code (write it down, store offline):\n  " << grouped << "\n"
         << "The device kept only the public half. Register the device now so the backend learns the backup key.\n";
    return 0;
}

static int testKeypad(const AgentConfig& c) {
    Keypad kp(c.gpioChip, c.keypadRows, c.keypadCols);
    cout << "Keypad test: press keys (rows GPIO " << c.keypadRows[0] << "," << c.keypadRows[1] << "," << c.keypadRows[2] << ","
         << c.keypadRows[3] << "; cols " << c.keypadCols[0] << "," << c.keypadCols[1] << "," << c.keypadCols[2] << ","
         << c.keypadCols[3] << "). Press D three times in a row to quit." << std::endl;
    int dCount = 0;
    while (true) {
        char k = kp.waitKey(60000);
        if (!k) { cout << "(no key for 60 s)" << std::endl; continue; }
        cout << "key: " << k << std::endl;
        dCount = k == 'D' ? dCount + 1 : 0;
        if (dCount == 3) return 0;
    }
}

int main(int argc, char** argv) {
    AgentConfig cfg;
    std::string mode, recoveryOut;
    // Pass 1: config file, so flags can override it.
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--config") {
            try { cfg.loadFile(argv[i + 1]); } catch (const std::exception& e) { std::cerr << e.what() << "\n"; return 2; }
        }
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) { std::cerr << a << " needs a value\n"; std::exit(2); }
            return argv[++i];
        };
        try {
            if (a == "--config") next();
            else if (a == "--port") cfg.set("port", next());
            else if (a == "--bind") cfg.set("bind", next());
            else if (a == "--data-dir") cfg.set("data_dir", next());
            else if (a == "--label") cfg.set("label", next());
            else if (a == "--owner") cfg.set("owner", next());
            else if (a == "--allow-origin") cfg.set("allow_origin", next());
            else if (a == "--pin-input") cfg.set("pin_input", next());
            else if (a == "--display") cfg.set("display", next());
            else if (a == "--signer") cfg.set("signer", next());
            else if (a == "--timeout") cfg.set("timeout", next());
            else if (a == "--make-recovery") { mode = "recovery"; recoveryOut = next(); }
            else if (a == "--test-keypad" || a == "--test-oled" || a == "--chip-info" || a == "--chip-genkey") mode = a.substr(2);
            else if (a == "--help" || a == "-h") {
                cout << "see the comment at the top of pi-agent/src/main.cpp, or docs/ARCHITECTURE.md\n";
                return 0;
            } else { std::cerr << "unknown argument: " << a << "\n"; return 2; }
        } catch (const std::exception& e) {
            std::cerr << a << ": " << e.what() << "\n";
            return 2;
        }
    }

    try {
        if (mode == "test-keypad") return testKeypad(cfg);
        if (mode == "test-oled") {
            Ssd1306Display d(cfg.i2cBus, cfg.oledAddress);
            d.testPattern();
            cout << "OLED test screen drawn. Check the display, then press Enter." << std::endl;
            std::string l;
            readLineTimeout(l, 120, true);
            d.show(ui::result("TEST DONE"));
            return 0;
        }
        if (mode == "chip-info") {
            ChipInfo i = AteccSigner::probe(cfg.i2cBusNumber(), cfg.ateccAddress);
            if (!i.present) { cout << "No chip: " << i.error << "\n"; return 1; }
            cout << "ATECC608 found. revision " << i.revision << ", serial " << i.serial << "\n"
                 << "config zone: " << (i.configLocked ? "LOCKED" : "unlocked") << "\n"
                 << "data zone:   " << (i.dataLocked ? "LOCKED" : "unlocked") << "\n";
            return 0;
        }
        if (mode == "chip-genkey") {
            cout << "Generating a key inside the chip, slot " << cfg.ateccSlot << " (nothing is locked by this command)...\n";
            cout << "public key: " << AteccSigner::generateKey(cfg.i2cBusNumber(), cfg.ateccAddress, cfg.ateccSlot) << "\n";
            return 0;
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }

    if (!mkdirs(cfg.dataDir)) {
        std::cerr << "cannot create data directory " << cfg.dataDir << ": " << std::strerror(errno) << "\n";
        return 1;
    }
    if (mode == "recovery") return makeRecovery(cfg, recoveryOut);

    std::unique_ptr<PinInput> input;
    std::unique_ptr<StatusDisplay> display;
    std::unique_ptr<Signer> signer;
    try {
        input = makeInput(cfg);
        display = makeDisplay(cfg);
        signer = makeSigner(cfg);
    } catch (const std::exception& e) {
        std::cerr << "startup error: " << e.what() << "\n";
        return 1;
    }

    PinGuard pin(cfg.dataDir);
    if (!pin.isSetUp()) {
        cout << "First run: choose a device PIN (4 to 12 digits)." << std::endl;
        while (true) {
            auto ask = [&](const std::string& title) {
                display->show({title, {"4 to 12 digits", "# to confirm"}});
                return input->readPin(600, [&](size_t n) { if (cfg.display == "oled") display->show(ui::pinEntry(n, "# TO CONFIRM")); });
            };
            PinRead a = ask("SET NEW PIN"), b = ask("REPEAT PIN");
            if (a.kind != PinRead::Kind::Entered || b.kind != PinRead::Kind::Entered) {
                std::cerr << "PIN setup not completed\n";
                display->show(ui::result("SETUP STOPPED"));
                return 1;
            }
            std::string reason;
            if (a.pin != b.pin) { display->show(ui::result("PINS DIFFER", "Try again")); cout << "PINs did not match.\n"; continue; }
            if (pin.setup(a.pin, reason)) break;
            display->show(ui::result("INVALID PIN", reason));
            cout << reason << ".\n";
        }
        cout << "PIN set." << std::endl;
    }

    const std::string pubShort = signer->publicKeyHex().substr(0, 8);
    auto idle = [&]() {
        display->show({"CUSTODY READY", {cfg.label, "Key " + pubShort, pin.isLocked() ? "DEVICE LOCKED" : "Waiting for order"}});
    };
    cout << "\n=== custody signing device [" << cfg.label << "] ===\n"
         << "signer      : " << signer->kind() << "\n"
         << "public key  : " << signer->publicKeyHex() << "\n"
         << "backup key  : " << (readBackupPub(cfg.dataDir).empty() ? "none (run --make-recovery to create one)" : readBackupPub(cfg.dataDir)) << "\n"
         << "pin input   : " << input->name() << "    display: " << display->name() << "\n"
         << "data dir    : " << cfg.dataDir << "\n"
         << "PIN status  : " << (pin.isLocked() ? "LOCKED" : std::to_string(pin.attemptsLeft()) + " attempts left") << "\n"
         << "listening   : http://" << cfg.bind << ":" << cfg.port << "\n"
         << "CORS origins: ";
    for (auto& o : cfg.allowOrigins) cout << o << " ";
    cout << "\n" << std::endl;
    idle();

    std::mutex signingMu;  // one signing at a time: one screen, one keypad
    std::atomic<long> session{0};
    auto idleLater = [&](long mySession) {
        std::thread([&, mySession]() {
            std::this_thread::sleep_for(std::chrono::seconds(6));
            std::unique_lock<std::mutex> lk(signingMu, std::try_to_lock);
            if (lk.owns_lock() && session.load() == mySession) idle();
        }).detach();
    };

    httplib::Server svr;
    // CORS: reflect the Origin only if it is on the allow list (dashboard origin).
    svr.set_post_routing_handler([&](const httplib::Request& req, httplib::Response& res) {
        std::string origin = req.get_header_value("Origin");
        for (auto& o : cfg.allowOrigins)
            if (o == "*" || o == origin) {
                res.set_header("Access-Control-Allow-Origin", o == "*" ? "*" : origin);
                res.set_header("Vary", "Origin");
                break;
            }
        res.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        res.set_header("Access-Control-Allow-Headers", "Content-Type");
        res.set_header("Access-Control-Allow-Private-Network", "true");
    });
    svr.Options(R"(/.*)", [](const httplib::Request&, httplib::Response& res) { res.status = 204; });
    svr.set_error_handler([](const httplib::Request& req, httplib::Response& res) {
        if (res.body.empty()) sendError(res, res.status, "no route for " + req.method + " " + req.path);
    });

    svr.Get("/pubkey", [&](const httplib::Request&, httplib::Response& res) {
        std::string backup = readBackupPub(cfg.dataDir);
        sendJson(res, 200, "{\"public_key\":" + q(signer->publicKeyHex()) + ",\"backup_public_key\":" +
                               (backup.empty() ? std::string("null") : q(backup)) + ",\"curve\":\"secp256r1\",\"signer\":" +
                               q(signer->kind()) + ",\"label\":" + q(cfg.label) + ",\"owner\":" + q(cfg.owner) +
                               ",\"pin_input\":" + q(input->name()) + ",\"display\":" + q(display->name()) +
                               ",\"locked\":" + (pin.isLocked() ? "true" : "false") + "}");
    });

    svr.Post("/sign", [&](const httplib::Request& req, httplib::Response& res) {
        std::string type = req.has_param("type") ? req.get_param_value("type") : "order";
        if (type != "order" && type != "cancel") return sendError(res, 400, "this device only signs order and cancel requests");
        std::map<std::string, std::string> fields;
        for (const auto& name : canonical::findSpec(type)->fields)
            if (req.has_param(name)) fields[name] = req.get_param_value(name);
        std::string err;
        const std::string msg = canonical::build(type, fields, err);
        if (msg.empty()) return sendError(res, 400, err);
        if (type == "order" && fields["side"] != "buy" && fields["side"] != "sell") return sendError(res, 400, "side must be 'buy' or 'sell'");
        if (!cfg.owner.empty() && fields["owner_id"] != cfg.owner)
            return sendError(res, 403, "this device belongs to " + cfg.owner + " and will not sign for " + fields["owner_id"]);

        std::unique_lock<std::mutex> lk(signingMu, std::try_to_lock);
        if (!lk.owns_lock()) return sendError(res, 409, "device busy: another request is waiting for approval");
        long mySession = ++session;
        auto finish = [&](int status, const std::string& title, const std::string& line, const std::string& error) {
            display->show(ui::result(title, line));
            cout << " -> " << title << (line.empty() ? "" : ": " + line) << "\n" << std::flush;
            idleLater(mySession);
            sendError(res, status, error);
        };
        if (pin.isLocked()) return finish(423, "LOCKED", "3 wrong PINs", "device locked after 3 wrong PIN attempts");

        cout << "------------------------------------------------------------\n SIGNING REQUEST\n message: " << msg << "\n" << std::flush;
        display->show(ui::review(msg));  // rendered from the exact bytes to be signed

        switch (input->awaitApproval(cfg.timeoutSec)) {
            case Approval::Reject: return finish(403, "REJECTED", "Not signed", "rejected on device");
            case Approval::Timeout: return finish(408, "TIMED OUT", "No input for " + std::to_string(cfg.timeoutSec) + " s", "no response on device within " + std::to_string(cfg.timeoutSec) + " s; rejected");
            case Approval::Approve: break;
        }
        display->show(ui::pinEntry(0));
        PinRead p = input->readPin(cfg.timeoutSec, [&](size_t n) { display->show(ui::pinEntry(n)); });
        if (p.kind == PinRead::Kind::Cancelled) return finish(403, "REJECTED", "PIN entry cancelled", "rejected on device");
        if (p.kind == PinRead::Kind::Timeout) return finish(408, "TIMED OUT", "No PIN entered", "no PIN entered within " + std::to_string(cfg.timeoutSec) + " s; rejected");

        switch (pin.check(p.pin)) {
            case PinGuard::Result::Locked:
                return finish(423, "LOCKED", "3 wrong PINs", "wrong PIN: device is now locked after 3 wrong attempts");
            case PinGuard::Result::Wrong: {
                int left = pin.attemptsLeft();
                std::string n = std::to_string(left) + (left == 1 ? " attempt" : " attempts");
                return finish(401, "WRONG PIN - " + std::to_string(left) + " LEFT", "Not signed", "wrong PIN: " + n + " left before the device locks");
            }
            case PinGuard::Result::Ok: break;
        }
        std::string sigHex;
        try {
            sigHex = signer->sign(msg);
        } catch (const std::exception& e) {
            return finish(500, "ERROR", "Signing failed", std::string("signing failed: ") + e.what());
        }
        display->show(ui::result("SIGNED", "Hash " + ui::shortHash(msg)));
        cout << " -> SIGNED " << sigHex << "\n" << std::flush;
        idleLater(mySession);
        sendJson(res, 200, "{\"signature\":" + q(sigHex) + ",\"message\":" + q(msg) + ",\"message_hash\":" + q(ui::shortHash(msg)) +
                               ",\"public_key\":" + q(signer->publicKeyHex()) + "}");
    });

    if (!svr.listen(cfg.bind, cfg.port)) {
        std::cerr << "could not bind " << cfg.bind << ":" << cfg.port << " (already in use?)\n";
        return 1;
    }
}
