// custody_server: HTTP API over the ledger, matching engine, coupon calculator,
// signature gates, revocation, recovery, multi-party overrides and audit log.
//
// Usage: custody_server [--port 8080] [--data-dir ./data] [--env-file .env] [--no-llm]
// Receipt LLM settings (LLM_BASE_URL, LLM_MODEL, LLM_API_KEY) are read from Backend/.env.
#include "audit_log.h"
#include "bloom_filter.h"
#include "canonical_message.h"
#include "coupon_calculator.h"
#include "httplib.h"
#include "json.hpp"
#include "ledger.h"
#include "matching_engine.h"
#include "nonce_registry.h"
#include "receipts.h"
#include "signature.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using json = nlohmann::json;

// ======================= state =======================
struct OwnerRecord {
    std::string deviceKey;   // current device public key
    std::string backupKey;   // recovery key public key ("" if none)
    std::string status;      // active | revoked
    long long registeredAt = 0;
    std::vector<std::string> previousKeys;  // revoked device keys, to report "revoked" instead of "bad signature"
};

bool isRevoked(const std::string& key);  // defined below, next to the revocation state

// After a signature fails against the current key: was it made by one of this
// owner's revoked devices? Lets the API say exactly why it refused.
static bool signedByRevokedDevice(const OwnerRecord& r, const std::string& msg, const std::string& sigHex) {
    for (auto& k : r.previousKeys)
        if (isRevoked(k) && sig::verifySignature(k, msg, sigHex)) return true;
    return false;
}

struct Trust {
    std::string issuer;                              // mints units, revokes devices
    std::map<std::string, std::string> authorities;  // court, regulator, depository
    bool loaded = false;
    std::string error;
};

static MerkleLedger g_ledger;
static MatchingEngine g_engine;
static NonceRegistry g_nonces;
static AuditLog g_audit;
static std::map<std::string, OwnerRecord> g_owners;
static BloomFilter g_revokedBloom;          // fast "might be revoked?"
static std::set<std::string> g_revokedKeys; // exact answer, rules out false positives
static std::set<std::string> g_frozenOwners, g_frozenInstruments;
static std::vector<Fill> g_fills;
static std::map<long long, json> g_receipts;
static Trust g_trust;
static std::mutex g_mu;
static std::string g_dataDir = "data";
static std::string g_envFile = ".env";  // relative to where the server is started (Backend/)
static bool g_noLlm = false;

static const std::vector<std::string> AUTHORITY_NAMES = {"court", "regulator", "depository"};
static const int OVERRIDE_QUORUM = 2;

static long long nowSec() { return static_cast<long long>(std::time(nullptr)); }

bool isRevoked(const std::string& key) {
    if (!g_revokedBloom.mightContain(key)) return false;  // definitely not revoked: O(k)
    return g_revokedKeys.count(key) > 0;                  // "maybe": confirm exactly
}
static void revokeKey(const std::string& key) {
    if (key.empty() || g_revokedKeys.count(key)) return;
    g_revokedKeys.insert(key);
    g_revokedBloom.add(key);
}

// ======================= persistence =======================
static json stateJson() {
    json owners = json::object();
    for (auto& [o, r] : g_owners)
        owners[o] = {{"device_key", r.deviceKey}, {"backup_key", r.backupKey}, {"status", r.status},
                     {"registered_at", r.registeredAt}, {"previous_keys", r.previousKeys}};
    json fills = json::array();
    for (auto& f : g_fills)
        fills.push_back({{"buy", f.buyOrderId}, {"sell", f.sellOrderId}, {"buyer", f.buyer}, {"seller", f.seller},
                         {"instrument", f.instrument}, {"units", f.units}, {"price", f.price}, {"at", f.at}});
    json receipts = json::object();
    for (auto& [id, r] : g_receipts) receipts[std::to_string(id)] = r;
    return {{"version", 1},
            {"saved_at", nowSec()},
            {"ledger", g_ledger.toJson()},
            {"engine", g_engine.toJson()},
            {"owners", owners},
            {"revoked_keys", g_revokedKeys},
            {"frozen_owners", g_frozenOwners},
            {"frozen_instruments", g_frozenInstruments},
            {"nonces", g_nonces.toJson()},
            {"fills", fills},
            {"receipts", receipts},
            {"audit", g_audit.toJson()}};
}

// Atomic write: a crash leaves either the old file or the new one, never half a file.
static void writeFileAtomic(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) throw std::runtime_error("cannot open " + tmp);
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n <= 0) { ::close(fd); throw std::runtime_error("write failed: " + tmp); }
        off += static_cast<size_t>(n);
    }
    ::fsync(fd);
    ::close(fd);
    if (std::rename(tmp.c_str(), path.c_str()) != 0) throw std::runtime_error("rename failed: " + path);
}

static void saveState() { writeFileAtomic(g_dataDir + "/state.json", stateJson().dump()); }

static void loadState() {
    std::ifstream in(g_dataDir + "/state.json");
    if (!in) {
        std::cout << "No saved state in " << g_dataDir << ", starting empty." << std::endl;
        return;
    }
    json j = json::parse(in);
    g_ledger.fromJson(j.at("ledger"));
    g_engine.fromJson(j.at("engine"));
    for (auto& [o, r] : j.at("owners").items())
        g_owners[o] = {r.at("device_key"), r.at("backup_key"), r.at("status"), r.at("registered_at"),
                       r.value("previous_keys", std::vector<std::string>{})};
    for (auto& k : j.at("revoked_keys")) revokeKey(k);
    g_frozenOwners = j.at("frozen_owners").get<std::set<std::string>>();
    g_frozenInstruments = j.at("frozen_instruments").get<std::set<std::string>>();
    g_nonces.fromJson(j.at("nonces"));
    for (auto& f : j.at("fills"))
        g_fills.push_back({f.at("buy"), f.at("sell"), f.at("buyer"), f.at("seller"), f.at("instrument"),
                           f.at("units"), f.at("price"), f.at("at")});
    for (auto& [id, r] : j.at("receipts").items()) g_receipts[std::stoll(id)] = r;
    g_audit.fromJson(j.at("audit"));
    auto v = g_audit.verify();
    std::cout << "Loaded state: " << g_ledger.leafCount() << " ledger records, " << g_owners.size()
              << " registered owners, " << g_audit.entries().size() << " audit entries (chain "
              << (v.ok ? "verifies" : "BROKEN at entry " + std::to_string(v.firstBad)) << ")." << std::endl;
}

static void loadTrust() {
    std::ifstream in(g_dataDir + "/trust.json");
    if (!in) {
        g_trust.error = "no trust.json in " + g_dataDir + "; run: custody_keytool init-trust ~/custody-keys " + g_dataDir;
        std::cout << "WARNING: " << g_trust.error << std::endl;
        return;
    }
    try {
        json j = json::parse(in);
        g_trust.issuer = j.at("issuer");
        for (auto& n : AUTHORITY_NAMES) g_trust.authorities[n] = j.at("authorities").at(n);
        if (!sig::validPublicKeyHex(g_trust.issuer)) throw std::runtime_error("issuer key invalid");
        for (auto& [n, k] : g_trust.authorities)
            if (!sig::validPublicKeyHex(k)) throw std::runtime_error(n + " key invalid");
        g_trust.loaded = true;
        std::cout << "Trust loaded: issuer + " << g_trust.authorities.size() << " authorities." << std::endl;
    } catch (const std::exception& e) {
        g_trust.error = std::string("trust.json invalid: ") + e.what();
        std::cout << "WARNING: " << g_trust.error << std::endl;
    }
}

// ======================= HTTP helpers =======================
static void sendJson(httplib::Response& res, int status, const json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}
static void sendError(httplib::Response& res, int status, const std::string& field, const std::string& msg,
                      json extra = json::object()) {
    extra["error"] = msg;
    if (!field.empty()) extra["field"] = field;
    sendJson(res, status, extra);
}

struct BadInput {
    std::string field, msg;
};
// A request that is well-formed but refused (signature, nonce, freeze, ...).
struct Refused {
    int status;
    std::string field, msg;
};

static std::string param(const httplib::Request& req, const std::string& name) {
    if (!req.has_param(name)) throw BadInput{name, name + " is required"};
    std::string v = req.get_param_value(name);
    size_t a = v.find_first_not_of(" \t"), b = v.find_last_not_of(" \t");
    v = (a == std::string::npos) ? "" : v.substr(a, b - a + 1);
    if (v.empty()) throw BadInput{name, name + " must not be empty"};
    return v;
}

static std::string identifier(const httplib::Request& req, const std::string& name) {
    std::string v = param(req, name);
    if (v.size() > 64) throw BadInput{name, name + " must be at most 64 characters"};
    for (unsigned char c : v)
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.')
            throw BadInput{name, name + " may only contain letters, digits, '-', '_' and '.'"};
    return v;
}

static long long toInteger(const std::string& name, const std::string& v, long long min, long long max) {
    long long out;
    size_t used = 0;
    try {
        out = std::stoll(v, &used);
    } catch (const std::out_of_range&) {
        throw BadInput{name, name + " is out of range"};
    } catch (const std::exception&) {
        throw BadInput{name, name + " must be a whole number, got '" + v + "'"};
    }
    if (used != v.size()) throw BadInput{name, name + " must be a whole number, got '" + v + "'"};
    if (out < min) throw BadInput{name, name + " must be at least " + std::to_string(min)};
    if (out > max) throw BadInput{name, name + " must be at most " + std::to_string(max)};
    return out;
}
static long long integer(const httplib::Request& req, const std::string& name, long long min, long long max) {
    return toInteger(name, param(req, name), min, max);
}

static double toPositiveDecimal(const std::string& name, const std::string& v, double max) {
    double out;
    size_t used = 0;
    try {
        out = std::stod(v, &used);
    } catch (const std::exception&) {
        throw BadInput{name, name + " must be a number, got '" + v + "'"};
    }
    if (used != v.size() || !std::isfinite(out)) throw BadInput{name, name + " must be a number, got '" + v + "'"};
    if (out <= 0) throw BadInput{name, name + " must be greater than 0"};
    if (out > max) throw BadInput{name, name + " must be at most " + std::to_string(static_cast<long long>(max))};
    return out;
}
static double positiveDecimal(const httplib::Request& req, const std::string& name, double max) {
    return toPositiveDecimal(name, param(req, name), max);
}

static const long long MAX_UNITS = 1000000000000LL;

// Collects the raw (untrimmed) values of every field a message type signs.
// They must already be in canonical form: the bytes signed are the bytes received.
static std::map<std::string, std::string> signedFields(const httplib::Request& req, const std::string& type) {
    std::map<std::string, std::string> v;
    for (const auto& name : canonical::findSpec(type)->fields) {
        if (!req.has_param(name) || req.get_param_value(name).empty())
            throw BadInput{name, name + " is required"};
        std::string raw = req.get_param_value(name);
        if (!canonical::validField(raw))
            throw BadInput{name, name + " must be 1 to 160 characters from letters, digits and . _ : -"};
        v[name] = raw;
    }
    return v;
}

static std::string sigParam(const httplib::Request& req, const std::string& name) {
    std::string s = param(req, name);
    if (s.size() != 128) throw BadInput{name, name + " must be 128 hex characters (r||s)"};
    return s;
}

// Freshness + uniqueness of (scope, nonce, ts). Throws Refused. Does not consume.
static long long checkFresh(const std::string& scope, const std::map<std::string, std::string>& f, long long now) {
    long long ts = toInteger("ts", f.at("ts"), 0, 32503680000LL);
    switch (g_nonces.check(scope + "|" + f.at("nonce"), ts, now)) {
        case NonceRegistry::Result::Stale:
            throw Refused{400, "ts", "request timestamp is more than " + std::to_string(NonceRegistry::WINDOW) +
                                         " s old (check the device clock)"};
        case NonceRegistry::Result::Future:
            throw Refused{400, "ts", "request timestamp is more than " + std::to_string(NonceRegistry::WINDOW) +
                                         " s in the future (check the device clock)"};
        case NonceRegistry::Result::Reused:
            throw Refused{409, "nonce", "nonce already used: this signed request was already submitted (replay)"};
        case NonceRegistry::Result::Ok:
            break;
    }
    return ts;
}

template <typename F>
static httplib::Server::Handler guarded(F f) {
    return [f](const httplib::Request& req, httplib::Response& res) {
        try {
            f(req, res);
        } catch (const BadInput& e) {
            sendError(res, 400, e.field, e.msg);
        } catch (const Refused& e) {
            sendError(res, e.status, e.field, e.msg);
        }
    };
}

static std::string shortKey(const std::string& k) { return k.size() > 16 ? k.substr(0, 16) : k; }

// ======================= JSON views =======================
static json orderJ(const Order& o) {
    return {{"id", o.id},          {"owner_id", o.owner},
            {"instrument", o.instrument}, {"side", o.side == Side::Buy ? "buy" : "sell"},
            {"units", o.units},    {"remaining", o.remaining},
            {"filled", o.units - o.remaining},
            {"price", o.price},    {"status", o.status},
            {"reason", o.reason},  {"created_at", o.createdAt}};
}

static long long filledUnits(long long orderId) {
    long long n = 0;
    for (auto& f : g_fills)
        if (f.buyOrderId == orderId || f.sellOrderId == orderId) n += f.units;
    return n;
}

static json orderView(const Order& o) {
    json j = orderJ(o);
    j["filled"] = filledUnits(o.id);  // correct for cancelled orders too
    return j;
}

static json fillJ(const Fill& f) {
    return {{"buy_order_id", f.buyOrderId}, {"sell_order_id", f.sellOrderId}, {"buyer", f.buyer},
            {"seller", f.seller}, {"instrument", f.instrument}, {"units", f.units}, {"price", f.price},
            {"at", f.at}};
}

static json proofJ(const InclusionProof& p) {
    json path = json::array();
    for (auto& s : p.path) path.push_back({{"hash", s.hash}, {"position", s.siblingOnLeft ? "left" : "right"}});
    return {{"found", p.found},         {"leaf", p.leaf},         {"leaf_hash", p.leafHash},
            {"leaf_index", p.leafIndex}, {"leaf_count", p.leafCount}, {"root", p.root},
            {"verified", MerkleLedger::verifyProof(p)}, {"path", path}};
}

static json ownerStatusJ(const std::string& owner) {
    auto it = g_owners.find(owner);
    json j = {{"owner_id", owner}, {"frozen", g_frozenOwners.count(owner) > 0}};
    if (it == g_owners.end()) {
        j["registered"] = false;
        j["status"] = "none";
        j["public_key"] = nullptr;
        j["backup_registered"] = false;
    } else {
        j["registered"] = it->second.status == "active";
        j["status"] = it->second.status;
        j["public_key"] = it->second.deviceKey;
        j["backup_registered"] = !it->second.backupKey.empty();
        j["registered_at"] = it->second.registeredAt;
    }
    return j;
}

// ======================= main =======================
int main(int argc, char** argv) {
    int port = 8080;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) { std::cerr << a << " needs a value\n"; std::exit(2); }
            return argv[++i];
        };
        if (a == "--port") port = std::atoi(next().c_str());
        else if (a == "--data-dir") g_dataDir = next();
        else if (a == "--env-file") g_envFile = next();
        else if (a == "--no-llm") g_noLlm = true;
        else { std::cerr << "unknown argument " << a << "\nusage: custody_server [--port N] [--data-dir DIR] [--env-file FILE] [--no-llm]\n"; return 2; }
    }
    if (port < 1 || port > 65535) { std::cerr << "--port must be 1 to 65535\n"; return 2; }
    ::mkdir(g_dataDir.c_str(), 0755);
    try {
        loadState();
    } catch (const std::exception& e) {
        std::cerr << "FATAL: could not load " << g_dataDir << "/state.json: " << e.what()
                  << "\nMove the file away to start fresh." << std::endl;
        return 1;
    }
    loadTrust();
    LlmConfig llmCfg = LlmConfig::load(g_envFile);
    if (g_noLlm) llmCfg.apiKey.clear();
    ReceiptWriter receipts(llmCfg);

    httplib::Server svr;
    svr.set_default_headers({{"Access-Control-Allow-Origin", "*"},
                             {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"},
                             {"Access-Control-Allow-Headers", "Content-Type"}});
    svr.Options(R"(/api/.*)", [](const httplib::Request&, httplib::Response& res) { res.status = 204; });
    svr.set_error_handler([](const httplib::Request& req, httplib::Response& res) {
        if (res.body.empty()) {
            if (res.status == 404) sendError(res, 404, "", "no route for " + req.method + " " + req.path);
            else sendError(res, res.status, "", "request failed");
        }
    });
    svr.set_exception_handler([](const httplib::Request&, httplib::Response& res, std::exception_ptr ep) {
        std::string what = "unknown error";
        try { std::rethrow_exception(ep); } catch (const std::exception& e) { what = e.what(); } catch (...) {}
        sendError(res, 500, "", "internal error: " + what);
    });
    svr.set_logger([](const httplib::Request& req, const httplib::Response& res) {
        std::cout << req.method << " " << req.path << " -> " << res.status << std::endl;
    });

    // ---------------- status ----------------
    svr.Get("/api/status", [](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lk(g_mu);
        json auth = json::object();
        for (auto& [n, k] : g_trust.authorities) auth[n] = shortKey(k);
        sendJson(res, 200, {{"server_time", nowSec()},
                            {"trust_loaded", g_trust.loaded},
                            {"trust_error", g_trust.error},
                            {"issuer_key", shortKey(g_trust.issuer)},
                            {"authorities", auth},
                            {"override_quorum", OVERRIDE_QUORUM},
                            {"frozen_owners", g_frozenOwners},
                            {"frozen_instruments", g_frozenInstruments},
                            {"nonces_tracked", g_nonces.size()},
                            {"nonce_window_s", NonceRegistry::WINDOW},
                            {"revoked_keys", g_revokedKeys.size()},
                            {"bloom_bits_set", g_revokedBloom.bitsSet()},
                            {"bloom_bits", BloomFilter::BITS}});
    });

    // ---------------- device registry ----------------
    // DEV ENROLLMENT: whoever registers an owner_id first claims it. Real
    // enrollment must verify identity (KYC, in-branch or video check, and the
    // chip's attestation certificate) before binding a key to an account.
    // Replacing a device goes through /api/recover (backup key) or an admin revoke.
    svr.Post("/api/register", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        std::string key = param(req, "public_key");
        std::string backup = req.has_param("backup_public_key") ? req.get_param_value("backup_public_key") : "";
        if (owner == MerkleLedger::ISSUER) throw BadInput{"owner_id", "ISSUER cannot register a device"};
        auto lower = [](std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
        key = lower(key);
        backup = lower(backup);
        if (!sig::validPublicKeyHex(key)) throw BadInput{"public_key", "public_key must be 128 hex characters forming a valid P-256 point"};
        if (!backup.empty() && !sig::validPublicKeyHex(backup))
            throw BadInput{"backup_public_key", "backup_public_key must be 128 hex characters forming a valid P-256 point"};
        if (backup == key) throw BadInput{"backup_public_key", "backup key must differ from the device key"};
        std::lock_guard<std::mutex> lk(g_mu);
        if (isRevoked(key)) throw Refused{403, "public_key", "this device key has been revoked and cannot be registered"};
        if (!backup.empty() && isRevoked(backup)) throw Refused{403, "backup_public_key", "this backup key has been revoked"};
        auto it = g_owners.find(owner);
        if (it != g_owners.end()) {
            if (it->second.status == "revoked")
                throw Refused{409, "owner_id", owner + "'s device was revoked; register a new device through recovery"};
            throw Refused{409, "owner_id", it->second.deviceKey == key
                                               ? owner + " is already registered with this device"
                                               : owner + " already has a different device registered; replacement needs the recovery flow"};
        }
        long long now = nowSec();
        g_owners[owner] = {key, backup, "active", now, {}};
        g_audit.append("register", {{"owner_id", owner}, {"device_key", shortKey(key)}, {"backup_key", backup.empty() ? "none" : shortKey(backup)}}, now);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"owner_id", owner}, {"public_key", key}, {"backup_registered", !backup.empty()}});
    }));

    svr.Get("/api/register", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        std::lock_guard<std::mutex> lk(g_mu);
        sendJson(res, 200, ownerStatusJ(owner));
    }));

    svr.Get("/api/devices", [](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lk(g_mu);
        json a = json::array();
        for (auto& [o, r] : g_owners) a.push_back(ownerStatusJ(o));
        sendJson(res, 200, {{"devices", a}, {"revoked_keys", g_revokedKeys.size()}});
    });

    // ---------------- issuance (issuer-signed) ----------------
    svr.Post("/api/issue", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "issue");
        std::string sigHex = sigParam(req, "signature");
        if (!canonical::validField(f["owner_id"]) || f["owner_id"].size() > 64) throw BadInput{"owner_id", "invalid owner_id"};
        if (f["owner_id"] == MerkleLedger::ISSUER) throw BadInput{"owner_id", "cannot issue to ISSUER itself"};
        long long units = toInteger("units", f["units"], 1, MAX_UNITS);
        std::string err;
        std::string msg = canonical::build("issue", f, err);
        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        if (!g_trust.loaded) throw Refused{503, "", "issuer key not configured: " + g_trust.error};
        if (!sig::verifySignature(g_trust.issuer, msg, sigHex))
            throw Refused{401, "signature", "signature is not from the issuer key"};
        long long ts = checkFresh("issuer", f, now);
        if (g_frozenInstruments.count(f["instrument"])) throw Refused{403, "instrument", f["instrument"] + " is frozen by a legal override"};
        g_nonces.consume("issuer|" + f["nonce"], ts);
        g_ledger.issue(f["owner_id"], f["instrument"], units, now);
        const auto& e = g_audit.append("issue", {{"owner_id", f["owner_id"]}, {"instrument", f["instrument"]}, {"units", units}}, now);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"from", "ISSUER"}, {"owner_id", f["owner_id"]}, {"instrument", f["instrument"]},
                            {"units", units}, {"balance", g_ledger.balance(f["owner_id"], f["instrument"])},
                            {"total_issued", g_ledger.totalIssued(f["instrument"])}, {"root", g_ledger.rootHash()},
                            {"audit_seq", e.seq}});
    }));

    // ---------------- orders (device-signed) ----------------
    svr.Post("/api/orders", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "order");
        Order o;
        o.owner = identifier(req, "owner_id");
        o.instrument = identifier(req, "instrument");
        if (f["side"] != "buy" && f["side"] != "sell") throw BadInput{"side", "side must be 'buy' or 'sell'"};
        o.side = f["side"] == "buy" ? Side::Buy : Side::Sell;
        o.units = toInteger("units", f["units"], 1, MAX_UNITS);
        o.price = toPositiveDecimal("price", f["price"], 1e9);
        o.signature = sigParam(req, "signature");
        if (o.owner == MerkleLedger::ISSUER) throw BadInput{"owner_id", "ISSUER cannot trade"};
        std::string err;
        const std::string message = canonical::build("order", f, err);

        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        auto reject = [&](int status, const std::string& reason, const std::string& field) {
            Order r = g_engine.recordRejected(o, reason, now);
            saveState();
            sendError(res, status, field, "order rejected: " + reason, {{"order", orderView(r)}});
        };
        auto rec = g_owners.find(o.owner);
        if (rec == g_owners.end()) return reject(403, "no signing device registered for " + o.owner, "owner_id");
        if (rec->second.status != "active" || isRevoked(rec->second.deviceKey))
            return reject(403, o.owner + "'s device has been revoked", "owner_id");
        if (!sig::verifySignature(rec->second.deviceKey, message, o.signature)) {
            if (signedByRevokedDevice(rec->second, message, o.signature))
                return reject(403, "signed by " + o.owner + "'s revoked device; only the current device can sign", "signature");
            return reject(401, "signature does not match this order and " + o.owner + "'s registered device", "signature");
        }
        long long ts;
        try {
            ts = checkFresh(o.owner, f, now);
        } catch (const Refused& r) {
            return reject(r.status, r.msg, r.field);
        }
        g_nonces.consume(o.owner + "|" + f["nonce"], ts);  // consumed from here on, even if rejected below
        if (g_frozenOwners.count(o.owner)) return reject(403, o.owner + "'s account is frozen by a legal override", "owner_id");
        if (g_frozenInstruments.count(o.instrument)) return reject(403, o.instrument + " is frozen by a legal override", "instrument");
        if (o.side == Side::Sell) {
            long long held = g_ledger.balance(o.owner, o.instrument);
            long long reserved = g_engine.reservedForSell(o.owner, o.instrument);
            if (o.units > held - reserved)
                return reject(409, "insufficient units: holds " + std::to_string(held) + ", " + std::to_string(reserved) +
                                       " already in open sell orders, " + std::to_string(held - reserved) + " available",
                              "units");
        }
        SubmitResult sr = g_engine.submit(o, now);
        for (const Fill& fl : sr.fills) {
            if (!g_ledger.transfer(fl.seller, fl.buyer, fl.instrument, fl.units, now))
                throw std::runtime_error("ledger refused settlement of order " + std::to_string(fl.sellOrderId));
            g_fills.push_back(fl);
        }
        saveState();
        json fills = json::array();
        for (auto& fl : sr.fills) fills.push_back(fillJ(fl));
        sendJson(res, 200, {{"order", orderView(sr.order)}, {"fills", fills}, {"root", g_ledger.rootHash()}});
    }));

    svr.Post("/api/orders/cancel", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "cancel");
        std::string owner = identifier(req, "owner_id");
        long long id = toInteger("order_id", f["order_id"], 1, 1LL << 50);
        std::string sigHex = sigParam(req, "signature");
        std::string err;
        const std::string message = canonical::build("cancel", f, err);
        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        auto rec = g_owners.find(owner);
        if (rec == g_owners.end()) throw Refused{403, "owner_id", "no signing device registered for " + owner};
        if (rec->second.status != "active" || isRevoked(rec->second.deviceKey))
            throw Refused{403, "owner_id", owner + "'s device has been revoked"};
        if (!sig::verifySignature(rec->second.deviceKey, message, sigHex))
            throw Refused{401, "signature", "signature does not match this cancel request and " + owner + "'s device"};
        long long ts = checkFresh(owner, f, now);
        switch (g_engine.cancel(id, owner, "cancelled by owner")) {
            case MatchingEngine::CancelResult::NotFound: throw Refused{404, "order_id", "no order #" + f["order_id"]};
            case MatchingEngine::CancelResult::NotOwner: throw Refused{403, "order_id", "order #" + f["order_id"] + " belongs to another owner"};
            case MatchingEngine::CancelResult::NotOpen: throw Refused{409, "order_id", "order #" + f["order_id"] + " is not open (already matched, rejected or cancelled)"};
            case MatchingEngine::CancelResult::Ok: break;
        }
        g_nonces.consume(owner + "|" + f["nonce"], ts);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"order", orderView(*g_engine.find(id))}});
    }));

    svr.Get("/api/orders", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        std::lock_guard<std::mutex> lk(g_mu);
        json a = json::array();
        for (auto& o : g_engine.ordersOf(owner)) a.push_back(orderView(o));
        sendJson(res, 200, {{"owner_id", owner}, {"orders", a}});
    }));

    // ---------------- revocation (issuer-signed) ----------------
    svr.Post("/api/admin/revoke", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "revoke");
        std::string owner = identifier(req, "owner_id");
        std::string sigHex = sigParam(req, "signature");
        std::string err;
        const std::string message = canonical::build("revoke", f, err);
        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        if (!g_trust.loaded) throw Refused{503, "", "issuer key not configured: " + g_trust.error};
        if (!sig::verifySignature(g_trust.issuer, message, sigHex))
            throw Refused{401, "signature", "signature is not from the issuer key"};
        long long ts = checkFresh("issuer", f, now);
        auto rec = g_owners.find(owner);
        if (rec == g_owners.end()) throw Refused{404, "owner_id", "no device registered for " + owner};
        if (rec->second.deviceKey != f["public_key"])
            throw Refused{409, "public_key", "public_key is not " + owner + "'s current device key"};
        if (rec->second.status == "revoked") throw Refused{409, "public_key", "device already revoked"};
        g_nonces.consume("issuer|" + f["nonce"], ts);
        revokeKey(rec->second.deviceKey);
        rec->second.previousKeys.push_back(rec->second.deviceKey);
        rec->second.status = "revoked";
        auto cancelled = g_engine.cancelAllFor(owner, "cancelled: device revoked");
        const auto& e = g_audit.append("revoke", {{"owner_id", owner}, {"device_key", shortKey(f["public_key"])}, {"orders_cancelled", cancelled}}, now);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"owner_id", owner}, {"status", "revoked"}, {"orders_cancelled", cancelled}, {"audit_seq", e.seq}});
    }));

    // ---------------- recovery (backup-key-signed) ----------------
    svr.Post("/api/recover", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "recover");
        std::string owner = identifier(req, "owner_id");
        std::string sigHex = sigParam(req, "signature");
        const std::string newKey = f["new_public_key"];
        const std::string newBackup = f["new_backup_key"] == "-" ? "" : f["new_backup_key"];
        if (!sig::validPublicKeyHex(newKey)) throw BadInput{"new_public_key", "new_public_key is not a valid P-256 public key"};
        if (!newBackup.empty() && !sig::validPublicKeyHex(newBackup))
            throw BadInput{"new_backup_key", "new_backup_key must be a valid P-256 public key or '-'"};
        if (newBackup == newKey) throw BadInput{"new_backup_key", "backup key must differ from the device key"};
        std::string err;
        const std::string message = canonical::build("recover", f, err);
        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        auto rec = g_owners.find(owner);
        if (rec == g_owners.end()) throw Refused{404, "owner_id", "no account registered for " + owner};
        if (rec->second.backupKey.empty()) throw Refused{403, "owner_id", owner + " has no backup key registered, so recovery needs an override"};
        if (!sig::verifySignature(rec->second.backupKey, message, sigHex))
            throw Refused{401, "signature", "signature is not from " + owner + "'s backup key"};
        long long ts = checkFresh(owner + "|recover", f, now);
        if (isRevoked(newKey) || newKey == rec->second.deviceKey)
            throw Refused{409, "new_public_key", "the new device key must be a fresh key, not a current or revoked one"};
        g_nonces.consume(owner + "|recover|" + f["nonce"], ts);
        std::string oldKey = rec->second.deviceKey, oldBackup = rec->second.backupKey;
        revokeKey(oldKey);
        revokeKey(oldBackup);  // a backup key works once
        auto cancelled = g_engine.cancelAllFor(owner, "cancelled: device replaced by recovery");
        auto history = rec->second.previousKeys;
        history.push_back(oldKey);
        rec->second = {newKey, newBackup, "active", now, history};
        const auto& e = g_audit.append("recover", {{"owner_id", owner}, {"old_device_key", shortKey(oldKey)}, {"new_device_key", shortKey(newKey)},
                                                   {"new_backup_key", newBackup.empty() ? "none" : shortKey(newBackup)}, {"orders_cancelled", cancelled}}, now);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"owner_id", owner}, {"status", "active"}, {"revoked_old_key", shortKey(oldKey)}, {"audit_seq", e.seq}});
    }));

    // ---------------- legal override (2 of 3 authorities) ----------------
    svr.Post("/api/override", guarded([](const httplib::Request& req, httplib::Response& res) {
        auto f = signedFields(req, "override");
        const std::string action = f["action"];
        static const std::set<std::string> actions = {"freeze_owner", "unfreeze_owner", "freeze_instrument", "unfreeze_instrument", "court_transfer"};
        if (!actions.count(action)) throw BadInput{"action", "action must be one of freeze_owner, unfreeze_owner, freeze_instrument, unfreeze_instrument, court_transfer"};
        long long units = 0;
        if (action == "court_transfer") {
            if (f["instrument"] == "-" || f["to_owner"] == "-" || f["units"] == "-")
                throw BadInput{"to_owner", "court_transfer needs subject (from owner), instrument, units and to_owner"};
            units = toInteger("units", f["units"], 1, MAX_UNITS);
            if (f["to_owner"] == f["subject"]) throw BadInput{"to_owner", "to_owner must differ from subject"};
        } else if (f["instrument"] != "-" || f["units"] != "-" || f["to_owner"] != "-") {
            throw BadInput{"instrument", action + " uses only subject; set instrument, units and to_owner to '-'"};
        }
        std::map<std::string, std::string> sigs;
        for (auto& n : AUTHORITY_NAMES)
            if (req.has_param("sig_" + n) && !req.get_param_value("sig_" + n).empty()) sigs[n] = sigParam(req, "sig_" + n);
        std::string err;
        const std::string message = canonical::build("override", f, err);

        std::lock_guard<std::mutex> lk(g_mu);
        long long now = nowSec();
        if (!g_trust.loaded) throw Refused{503, "", "authority keys not configured: " + g_trust.error};
        std::vector<std::string> valid, invalid;
        for (auto& [n, s] : sigs) (sig::verifySignature(g_trust.authorities.at(n), message, s) ? valid : invalid).push_back(n);
        json base = {{"action", action}, {"subject", f["subject"]}, {"instrument", f["instrument"]}, {"units", f["units"]},
                     {"to_owner", f["to_owner"]}, {"case_ref", f["case_ref"]}, {"valid_signatures", valid}, {"invalid_signatures", invalid}};
        if (static_cast<int>(valid.size()) < OVERRIDE_QUORUM) {
            base["result"] = "rejected";
            base["reason"] = "only " + std::to_string(valid.size()) + " of " + std::to_string(AUTHORITY_NAMES.size()) + " valid authority signatures";
            const auto& e = g_audit.append("override_rejected", base, now);
            saveState();
            throw Refused{403, "signatures", "override rejected: " + base["reason"].get<std::string>() + ", " +
                                                 std::to_string(OVERRIDE_QUORUM) + " required (audit entry " + std::to_string(e.seq) + ")"};
        }
        long long ts = checkFresh("override", f, now);
        const std::string subject = f["subject"];
        json effect;
        if (action == "freeze_owner") {
            g_frozenOwners.insert(subject);
            effect["orders_cancelled"] = g_engine.cancelAllFor(subject, "cancelled: account frozen by legal override " + f["case_ref"]);
        } else if (action == "unfreeze_owner") {
            if (!g_frozenOwners.erase(subject)) throw Refused{409, "subject", subject + " is not frozen"};
        } else if (action == "freeze_instrument") {
            g_frozenInstruments.insert(subject);
        } else if (action == "unfreeze_instrument") {
            if (!g_frozenInstruments.erase(subject)) throw Refused{409, "subject", subject + " is not frozen"};
        } else {  // court_transfer
            long long held = g_ledger.balance(subject, f["instrument"]);
            long long reserved = g_engine.reservedForSell(subject, f["instrument"]);
            if (units > held - reserved)
                throw Refused{409, "units", subject + " has only " + std::to_string(held - reserved) + " " + f["instrument"] +
                                                " available (" + std::to_string(reserved) + " in open sell orders; freeze the account first to cancel them)"};
            g_ledger.transfer(subject, f["to_owner"], f["instrument"], units, now);
            effect["root"] = g_ledger.rootHash();
        }
        g_nonces.consume("override|" + f["nonce"], ts);
        base["result"] = "applied";
        base["effect"] = effect;
        const auto& e = g_audit.append("override", base, now);
        saveState();
        sendJson(res, 200, {{"ok", true}, {"action", action}, {"subject", subject}, {"signed_by", valid}, {"effect", effect},
                            {"audit_seq", e.seq}, {"audit_hash", e.hash}});
    }));

    // ---------------- audit log ----------------
    svr.Get("/api/audit", [](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lk(g_mu);
        auto v = g_audit.verify();
        json entries = json::array();
        for (auto& e : g_audit.entries()) {
            json d = json::parse(e.details, nullptr, false);
            entries.push_back({{"seq", e.seq}, {"ts", e.ts}, {"type", e.type}, {"details", d.is_discarded() ? json(e.details) : d},
                               {"details_raw", e.details},
                               {"prev_hash", e.prevHash}, {"hash", e.hash}});
        }
        sendJson(res, 200, {{"entries", entries}, {"verified", v.ok}, {"first_bad", v.firstBad}, {"reason", v.reason},
                            {"head_hash", g_audit.headHash()}, {"count", g_audit.entries().size()}});
    });

    // ---------------- holdings / ledger / book / coupons ----------------
    svr.Get("/api/holdings", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        std::lock_guard<std::mutex> lk(g_mu);
        json a = json::array();
        for (auto& [inst, units] : g_ledger.holdingsOf(owner)) {
            long long reserved = g_engine.reservedForSell(owner, inst);
            json h = json::array();
            for (auto& iv : g_ledger.historyOf(owner, inst)) h.push_back({{"start", iv.start}, {"end", iv.end}, {"units", iv.units}});
            a.push_back({{"instrument", inst}, {"units", units}, {"reserved", reserved}, {"available", units - reserved},
                         {"frozen", g_frozenInstruments.count(inst) > 0}, {"history", h}});
        }
        sendJson(res, 200, {{"owner_id", owner}, {"holdings", a}, {"frozen", g_frozenOwners.count(owner) > 0}, {"root", g_ledger.rootHash()}});
    }));

    svr.Get("/api/ledger/root", [](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lk(g_mu);
        sendJson(res, 200, {{"root", g_ledger.rootHash()}, {"leaf_count", g_ledger.leafCount()}, {"at", nowSec()}});
    });

    svr.Get("/api/ledger/proof", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        std::lock_guard<std::mutex> lk(g_mu);
        std::vector<std::string> insts;
        if (req.has_param("instrument")) insts.push_back(identifier(req, "instrument"));
        else for (auto& [inst, u] : g_ledger.holdingsOf(owner)) insts.push_back(inst);
        json a = json::array();
        for (auto& i : insts) a.push_back({{"instrument", i}, {"proof", proofJ(g_ledger.proofFor(owner, i))}});
        sendJson(res, 200, {{"owner_id", owner}, {"proofs", a}});
    }));

    svr.Post("/api/coupon/calculate", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string inst = identifier(req, "instrument");
        long long ps = integer(req, "period_start", 0, 32503680000LL);
        long long pe = integer(req, "period_end", 0, 32503680000LL);
        double pool = positiveDecimal(req, "pool", 1e15);
        if (pe <= ps) throw BadInput{"period_end", "period_end must be after period_start"};
        std::lock_guard<std::mutex> lk(g_mu);
        auto r = CouponCalculator::calculate(g_ledger, inst, ps, pe, pool, nowSec());
        json a = json::array();
        for (auto& l : r.lines)
            a.push_back({{"owner_id", l.owner}, {"unit_seconds", l.unitSeconds},
                         {"share", double(l.unitSeconds) / r.totalUnitSeconds}, {"payout", l.payout}});
        sendJson(res, 200, {{"instrument", inst}, {"period_start", ps}, {"period_end", pe}, {"pool", pool},
                            {"total_unit_seconds", r.totalUnitSeconds}, {"payouts", a}});
    }));

    svr.Get("/api/orderbook", guarded([](const httplib::Request& req, httplib::Response& res) {
        std::string inst = identifier(req, "instrument");
        std::lock_guard<std::mutex> lk(g_mu);
        auto snap = g_engine.snapshot(inst);
        auto levels = [](const std::vector<BookLevel>& v) {
            json a = json::array();
            for (auto& l : v) a.push_back({{"price", l.price}, {"units", l.units}, {"orders", l.orders}});
            return a;
        };
        sendJson(res, 200, {{"instrument", inst}, {"bids", levels(snap.bids)}, {"asks", levels(snap.asks)},
                            {"frozen", g_frozenInstruments.count(inst) > 0}});
    }));

    // ---------------- receipts (hosted LLM, display only) ----------------
    svr.Get("/api/receipts", guarded([&receipts](const httplib::Request& req, httplib::Response& res) {
        std::string owner = identifier(req, "owner_id");
        json a = json::array();
        {
            std::lock_guard<std::mutex> lk(g_mu);
            for (auto& o : g_engine.ordersOf(owner)) {
                json j = orderView(o);
                auto it = g_receipts.find(o.id);
                j["receipt"] = it == g_receipts.end() ? json(nullptr) : it->second;
                a.push_back(j);
            }
        }
        sendJson(res, 200, {{"owner_id", owner}, {"orders", a}, {"llm_configured", receipts.configured()}});
    }));

    // Read by the browser: never include the API key here.
    svr.Get("/api/receipts/llm", [&receipts](const httplib::Request&, httplib::Response& res) {
        sendJson(res, 200, {{"provider", receipts.baseUrl()}, {"model", receipts.model()},
                            {"configured", receipts.configured()}});
    });

    svr.Post("/api/receipts/generate", guarded([&receipts](const httplib::Request& req, httplib::Response& res) {
        long long id = integer(req, "order_id", 1, 1LL << 50);
        ReceiptFacts facts;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            const Order* o = g_engine.find(id);
            if (!o) throw Refused{404, "order_id", "no order #" + std::to_string(id)};
            long long filled = 0;
            double value = 0;
            for (auto& f : g_fills)
                if (f.buyOrderId == id || f.sellOrderId == id) { filled += f.units; value += f.units * f.price; }
            auto rec = g_owners.find(o->owner);
            std::string sigStatus = o->status == "rejected"
                ? "not accepted"
                : "verified against device key " + (rec == g_owners.end() ? std::string("unknown") : shortKey(rec->second.deviceKey));
            facts = {o->id, o->owner, o->instrument, o->side == Side::Buy ? "buy" : "sell", o->status, o->reason,
                     o->units, filled, o->price, filled ? value / filled : 0, o->createdAt, sigStatus};
        }
        // The LLM call happens OUTSIDE the lock: it can take seconds and must never block trading.
        Receipt r = receipts.write(facts);
        json j = {{"order_id", id}, {"text", r.text}, {"source", r.source}, {"model", r.model}, {"note", r.note},
                  {"facts", ReceiptWriter::factsBlock(facts)}, {"generated_at", nowSec()}};
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_receipts[id] = j;
            saveState();
        }
        sendJson(res, 200, j);
    }));

    std::cout << "custody_server listening on http://0.0.0.0:" << port << " (data: " << g_dataDir
              << ", receipts: " << (receipts.configured() ? receipts.model() + " via " + receipts.baseUrl() : "template only, no API key") << ")" << std::endl;
    if (!svr.listen("0.0.0.0", port)) {
        std::cerr << "could not bind port " << port << " (is another server already running?)" << std::endl;
        return 1;
    }
}
