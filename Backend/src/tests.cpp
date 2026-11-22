// Unit tests for the ledger, matching engine and coupon calculator.
#include "coupon_calculator.h"
#include "ledger.h"
#include "matching_engine.h"
#include "audit_log.h"
#include "bloom_filter.h"
#include "canonical_message.h"
#include "nonce_registry.h"
#include "hex.h"
#include "picosha2.h"
#include "signature.h"
#include "uECC.h"
#include <cmath>
#include <iostream>

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) std::cout << "  PASS  " #cond "\n";                            \
        else { std::cout << "  FAIL  " #cond "  (line " << __LINE__ << ")\n"; ++failures; } \
    } while (0)

static void testLedger() {
    std::cout << "[MerkleLedger]\n";
    MerkleLedger l;
    std::string empty = l.rootHash();
    l.issue("alice", "BOND-A", 100, 0);
    l.issue("bob", "BOND-A", 20, 0);
    l.issue("carol", "BOND-B", 7, 0);
    CHECK(l.balance("alice", "BOND-A") == 100);
    CHECK(l.rootHash() != empty);
    std::string r1 = l.rootHash();
    CHECK(l.transfer("alice", "bob", "BOND-A", 30, 10));
    CHECK(l.rootHash() != r1);
    CHECK(!l.transfer("alice", "bob", "BOND-A", 1000, 11));
    CHECK(l.balance("alice", "BOND-A") == 70 && l.balance("bob", "BOND-A") == 50);
    for (auto [o, i] : {std::pair{"alice", "BOND-A"}, {"bob", "BOND-A"}, {"carol", "BOND-B"}}) {
        auto p = l.proofFor(o, i);
        CHECK(p.found && MerkleLedger::verifyProof(p));
    }
    auto p = l.proofFor("alice", "BOND-A");
    p.leaf = "alice|BOND-A|999999";  // tampered record must fail
    CHECK(!MerkleLedger::verifyProof(p));
    CHECK(!l.proofFor("mallory", "BOND-A").found);
    auto& h = l.historyOf("alice", "BOND-A");
    CHECK(h.size() == 2 && h[0].end == 10 && h[1].end == -1 && h[1].units == 70);
    CHECK(l.everHeld("bob", "BOND-A") && !l.everHeld("bob", "BOND-B"));
}

static void testEngine() {
    std::cout << "[MatchingEngine]\n";
    MatchingEngine e;
    auto mk = [](std::string who, Side s, long long u, double p, std::string sig = "sig") {
        Order o; o.owner = who; o.instrument = "BOND-A"; o.side = s; o.units = u;
        o.price = p; o.signature = sig; return o;
    };
    CHECK(e.submit(mk("x", Side::Buy, 10, 100, ""), 0).order.status == "rejected");
    e.submit(mk("s1", Side::Sell, 10, 101), 1);
    e.submit(mk("s2", Side::Sell, 10, 100), 2);   // better price
    e.submit(mk("s3", Side::Sell, 10, 100), 3);   // same price, later
    auto r = e.submit(mk("b1", Side::Buy, 15, 101), 4);
    CHECK(r.fills.size() == 2);
    CHECK(r.fills[0].seller == "s2" && r.fills[0].units == 10 && r.fills[0].price == 100);
    CHECK(r.fills[1].seller == "s3" && r.fills[1].units == 5);
    CHECK(r.order.status == "matched");
    CHECK(e.reservedForSell("s3", "BOND-A") == 5);
    auto snap = e.snapshot("BOND-A");
    CHECK(snap.asks.size() == 2 && snap.asks[0].price == 100 && snap.asks[0].units == 5);
    auto r2 = e.submit(mk("b2", Side::Buy, 50, 99), 5);  // does not cross
    CHECK(r2.fills.empty() && r2.order.status == "pending");
    auto r3 = e.submit(mk("s4", Side::Sell, 60, 99), 6);
    CHECK(r3.fills.size() == 1 && r3.fills[0].units == 50 && r3.order.status == "partial");
}

static void testCoupon() {
    std::cout << "[CouponCalculator]\n";
    MerkleLedger l;
    l.issue("alice", "BOND-A", 100, 0);          // alice 100 units from t=0
    l.transfer("alice", "bob", "BOND-A", 50, 5);  // at t=5 alice sells 50 to bob
    auto r = CouponCalculator::calculate(l, "BOND-A", 0, 10, 1000.0, 10);
    double alice = 0, bob = 0;
    for (auto& line : r.lines) {
        if (line.owner == "alice") alice = line.payout;
        if (line.owner == "bob") bob = line.payout;
    }
    std::cout << "  alice=" << alice << " bob=" << bob << "\n";
    CHECK(std::fabs(alice - 750) < 1e-9);
    CHECK(std::fabs(bob - 250) < 1e-9);
    // Owner who sold everything before the period gets nothing.
    l.transfer("alice", "carol", "BOND-A", 50, 12);
    auto r2 = CouponCalculator::calculate(l, "BOND-A", 20, 30, 100.0, 30);
    bool aliceIn = false;
    for (auto& line : r2.lines) aliceIn |= line.owner == "alice";
    CHECK(!aliceIn && r2.lines.size() == 2);
}

static void testSignature() {
    std::cout << "[Signature]\n";
    uint8_t pub[64], priv[32], sigBytes[64];
    CHECK(uECC_make_key(pub, priv, uECC_secp256r1()));
    std::string pubHex = hexutil::encode(pub, 64);
    std::string msg = canonical::orderMessage("alice", "BOND-A", "sell", "10", "100", "n-1", "1700000000");
    CHECK(msg == "v2|order|alice|BOND-A|sell|10|100|n-1|1700000000");
    std::vector<uint8_t> d(32);
    picosha2::hash256(msg.begin(), msg.end(), d.begin(), d.end());
    CHECK(uECC_sign(priv, d.data(), 32, sigBytes, uECC_secp256r1()));
    std::string s = hexutil::encode(sigBytes, 64);
    CHECK(sig::validPublicKeyHex(pubHex));
    CHECK(sig::verifySignature(pubHex, msg, s));
    CHECK(!sig::verifySignature(pubHex, canonical::orderMessage("alice", "BOND-A", "sell", "10", "1", "n-1", "1700000000"), s));
    CHECK(!sig::verifySignature(pubHex, canonical::orderMessage("alice", "BOND-A", "sell", "10", "100.0", "n-1", "1700000000"), s));
    CHECK(!sig::verifySignature(pubHex, msg, "unsigned-dev-mode"));
    std::string flipped = s;
    flipped[10] = flipped[10] == '0' ? '1' : '0';
    CHECK(!sig::verifySignature(pubHex, msg, flipped));
    CHECK(!sig::validPublicKeyHex(std::string(128, '0')));
    CHECK(!canonical::validField("A|buy") && !canonical::validField("") && canonical::validField("BOND-A"));
    CHECK(!canonical::validField("a b") && !canonical::validField("x'y"));
}

static void testCanonical() {
    std::cout << "[Canonical messages]\n";
    std::string err;
    std::string m = canonical::build("cancel", {{"owner_id", "bob"}, {"order_id", "7"}, {"nonce", "n1"}, {"ts", "5"}}, err);
    CHECK(m == "v2|cancel|bob|7|n1|5");
    std::string type;
    std::map<std::string, std::string> f;
    CHECK(canonical::parse(m, type, f) && type == "cancel" && f["order_id"] == "7");
    CHECK(!canonical::parse("v2|cancel|bob|7|n1", type, f));        // missing field
    CHECK(!canonical::parse("v1|order|a|b|buy|1|1|n", type, f));    // old version
    CHECK(canonical::build("issue", {{"owner_id", "a"}}, err).empty() && !err.empty());
    CHECK(canonical::build("nope", {}, err).empty());
}

static void testBloom() {
    std::cout << "[BloomFilter]\n";
    BloomFilter b;
    for (int i = 0; i < 100; ++i) b.add("key-" + std::to_string(i));
    bool allIn = true;
    for (int i = 0; i < 100; ++i) allIn &= b.mightContain("key-" + std::to_string(i));
    CHECK(allIn);  // no false negatives
    int fp = 0;
    for (int i = 0; i < 10000; ++i) fp += b.mightContain("other-" + std::to_string(i));
    std::cout << "  false positives: " << fp << " / 10000\n";
    CHECK(fp < 100);  // theory for n=100, m=8192, k=4: about 0.0008%
}

static void testNonces() {
    std::cout << "[NonceRegistry]\n";
    NonceRegistry n;
    long long now = 1000000;
    CHECK(n.check("a|1", now, now) == NonceRegistry::Result::Ok);
    n.consume("a|1", now);
    CHECK(n.check("a|1", now, now) == NonceRegistry::Result::Reused);
    CHECK(n.check("b|1", now, now) == NonceRegistry::Result::Ok);  // scoped per owner
    CHECK(n.check("a|2", now - 301, now) == NonceRegistry::Result::Stale);
    CHECK(n.check("a|2", now + 301, now) == NonceRegistry::Result::Future);
    for (int i = 0; i < 50; ++i) n.consume("a|x" + std::to_string(i), now);
    CHECK(n.size() == 51);
    n.prune(now + 2 * NonceRegistry::WINDOW);  // all expired
    CHECK(n.size() == 0);
    CHECK(n.check("a|1", now, now + 2 * NonceRegistry::WINDOW) == NonceRegistry::Result::Stale);  // replay still fails
    NonceRegistry n2;
    n.consume("z|1", now);
    n2.fromJson(n.toJson());
    CHECK(n2.check("z|1", now, now) == NonceRegistry::Result::Reused);
}

static void testAudit() {
    std::cout << "[AuditLog]\n";
    AuditLog log;
    log.append("register", {{"owner_id", "alice"}}, 1);
    log.append("override", {{"action", "freeze_owner"}, {"subject", "bob"}}, 2);
    log.append("issue", {{"units", 100}}, 3);
    CHECK(log.verify().ok);
    CHECK(log.entries()[1].prevHash == log.entries()[0].hash);
    AuditLog copy;
    copy.fromJson(log.toJson());
    CHECK(copy.verify().ok && copy.headHash() == log.headHash());
    copy.mutableEntries()[1].details = "{\"action\":\"freeze_owner\",\"subject\":\"carol\"}";  // tamper
    auto v = copy.verify();
    CHECK(!v.ok && v.firstBad == 2);
    AuditLog del;
    del.fromJson(log.toJson());
    del.mutableEntries().erase(del.mutableEntries().begin());  // delete first entry
    CHECK(!del.verify().ok);
}

static void testPersistence() {
    std::cout << "[Persistence round trip]\n";
    MerkleLedger l;
    l.issue("alice", "BOND-A", 100, 0);
    l.transfer("alice", "bob", "BOND-A", 40, 5);
    MerkleLedger l2;
    l2.fromJson(nlohmann::json::parse(l.toJson().dump()));
    CHECK(l2.rootHash() == l.rootHash());
    CHECK(l2.historyOf("alice", "BOND-A").size() == 2);
    MatchingEngine e;
    Order o; o.owner = "alice"; o.instrument = "BOND-A"; o.side = Side::Sell; o.units = 10; o.price = 100; o.signature = "s";
    e.submit(o, 1);
    MatchingEngine e2;
    e2.fromJson(nlohmann::json::parse(e.toJson().dump()));
    CHECK(e2.snapshot("BOND-A").asks.size() == 1);
    Order b = o; b.owner = "bob"; b.side = Side::Buy; b.units = 4;
    auto r = e2.submit(b, 2);
    CHECK(r.fills.size() == 1 && r.fills[0].units == 4 && r.order.id == 2);  // ids continue after reload
}

static void testCancel() {
    std::cout << "[Cancel]\n";
    MatchingEngine e;
    Order o; o.owner = "alice"; o.instrument = "BOND-A"; o.side = Side::Sell; o.units = 10; o.price = 100; o.signature = "s";
    long long id = e.submit(o, 1).order.id;
    CHECK(e.reservedForSell("alice", "BOND-A") == 10);
    CHECK(e.cancel(id, "bob", "x") == MatchingEngine::CancelResult::NotOwner);
    CHECK(e.cancel(id, "alice", "x") == MatchingEngine::CancelResult::Ok);
    CHECK(e.cancel(id, "alice", "x") == MatchingEngine::CancelResult::NotOpen);
    CHECK(e.reservedForSell("alice", "BOND-A") == 0);
    CHECK(e.snapshot("BOND-A").asks.empty());
    Order b = o; b.owner = "bob"; b.side = Side::Buy;
    CHECK(e.submit(b, 2).fills.empty());  // cancelled order never matches
}

int main() {
    testSignature();
    testCanonical();
    testBloom();
    testNonces();
    testAudit();
    testPersistence();
    testCancel();
    testLedger();
    testEngine();
    testCoupon();
    std::cout << (failures == 0 ? "ALL TESTS PASSED\n" : "SOME TESTS FAILED\n");
    return failures == 0 ? 0 : 1;
}
