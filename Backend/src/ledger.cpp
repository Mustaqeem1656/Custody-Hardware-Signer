#include "ledger.h"
#include "picosha2.h"

const std::string MerkleLedger::ISSUER = "ISSUER";

static std::string sha(const std::string& s) { return picosha2::hash256_hex_string(s); }

void MerkleLedger::setBalance(const std::string& owner, const std::string& instrument,
                              long long units, long long t) {
    const std::string k = key(owner, instrument);
    auto& iv = intervals_[k];
    if (!iv.empty() && iv.back().end == -1) {
        if (iv.back().start == t) {
            iv.pop_back();  // zero-length interval: replace instead of closing
        } else {
            iv.back().end = t;
        }
    }
    if (units > 0) {
        iv.push_back({t, -1, units});
        records_[k] = units;
    } else {
        records_.erase(k);
    }
    if (iv.empty()) intervals_.erase(k);
}

void MerkleLedger::issue(const std::string& owner, const std::string& instrument,
                         long long units, long long t) {
    issued_[instrument] += units;
    setBalance(owner, instrument, balance(owner, instrument) + units, t);
}

bool MerkleLedger::transfer(const std::string& from, const std::string& to,
                            const std::string& instrument, long long units, long long t) {
    if (units <= 0 || balance(from, instrument) < units) return false;
    if (from == to) return true;
    setBalance(from, instrument, balance(from, instrument) - units, t);
    setBalance(to, instrument, balance(to, instrument) + units, t);
    return true;
}

long long MerkleLedger::balance(const std::string& owner, const std::string& instrument) const {
    auto it = records_.find(key(owner, instrument));
    return it == records_.end() ? 0 : it->second;
}

long long MerkleLedger::totalIssued(const std::string& instrument) const {
    auto it = issued_.find(instrument);
    return it == issued_.end() ? 0 : it->second;
}

std::map<std::string, long long> MerkleLedger::holdingsOf(const std::string& owner) const {
    std::map<std::string, long long> out;
    const std::string prefix = owner + "|";
    for (auto it = records_.lower_bound(prefix);
         it != records_.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
        out[it->first.substr(prefix.size())] = it->second;
    return out;
}

// Level 0 = leaf hashes in key order; each level up hashes pairs.
// An odd node at the end of a level is paired with itself.
std::vector<std::vector<std::string>> MerkleLedger::buildLevels() const {
    std::vector<std::vector<std::string>> levels;
    std::vector<std::string> leaves;
    for (auto& [k, u] : records_) leaves.push_back(sha(leafString(k, u)));
    if (leaves.empty()) return levels;
    levels.push_back(leaves);
    while (levels.back().size() > 1) {
        const auto& cur = levels.back();
        std::vector<std::string> next;
        for (size_t i = 0; i < cur.size(); i += 2) {
            const std::string& l = cur[i];
            const std::string& r = (i + 1 < cur.size()) ? cur[i + 1] : cur[i];
            next.push_back(sha(l + r));
        }
        levels.push_back(next);
    }
    return levels;
}

std::string MerkleLedger::rootHash() const {
    auto levels = buildLevels();
    if (levels.empty()) return sha("");
    return levels.back()[0];
}

InclusionProof MerkleLedger::proofFor(const std::string& owner, const std::string& instrument) const {
    InclusionProof p;
    const std::string k = key(owner, instrument);
    auto it = records_.find(k);
    p.root = rootHash();
    p.leafCount = records_.size();
    if (it == records_.end()) return p;
    p.found = true;
    p.leaf = leafString(k, it->second);
    p.leafHash = sha(p.leaf);
    p.leafIndex = std::distance(records_.begin(), it);
    auto levels = buildLevels();
    size_t idx = p.leafIndex;
    for (size_t lv = 0; lv + 1 < levels.size(); ++lv) {
        const auto& cur = levels[lv];
        if (idx % 2 == 0) {
            size_t sib = (idx + 1 < cur.size()) ? idx + 1 : idx;
            p.path.push_back({cur[sib], false});
        } else {
            p.path.push_back({cur[idx - 1], true});
        }
        idx /= 2;
    }
    return p;
}

bool MerkleLedger::verifyProof(const InclusionProof& p) {
    if (!p.found) return false;
    std::string h = sha(p.leaf);
    for (auto& s : p.path) h = s.siblingOnLeft ? sha(s.hash + h) : sha(h + s.hash);
    return h == p.root;
}

const std::vector<HoldingInterval>& MerkleLedger::historyOf(const std::string& owner,
                                                            const std::string& instrument) const {
    static const std::vector<HoldingInterval> empty;
    auto it = intervals_.find(key(owner, instrument));
    return it == intervals_.end() ? empty : it->second;
}

bool MerkleLedger::everHeld(const std::string& owner, const std::string& instrument) const {
    return !historyOf(owner, instrument).empty();
}

nlohmann::json MerkleLedger::toJson() const {
    nlohmann::json iv = nlohmann::json::object();
    for (auto& [k, list] : intervals_) {
        nlohmann::json a = nlohmann::json::array();
        for (auto& h : list) a.push_back({h.start, h.end, h.units});
        iv[k] = a;
    }
    return {{"records", records_}, {"intervals", iv}, {"issued", issued_}};
}

void MerkleLedger::fromJson(const nlohmann::json& j) {
    records_ = j.at("records").get<std::map<std::string, long long>>();
    issued_ = j.at("issued").get<std::map<std::string, long long>>();
    intervals_.clear();
    for (auto& [k, a] : j.at("intervals").items())
        for (auto& t : a) intervals_[k].push_back({t.at(0), t.at(1), t.at(2)});
}

std::vector<std::string> MerkleLedger::everHolders(const std::string& instrument) const {
    std::vector<std::string> out;
    const std::string suffix = "|" + instrument;
    for (auto& [k, iv] : intervals_) {
        if (iv.empty() || k.size() <= suffix.size()) continue;
        if (k.compare(k.size() - suffix.size(), suffix.size(), suffix) == 0) {
            std::string owner = k.substr(0, k.size() - suffix.size());
            if (owner.find('|') == std::string::npos) out.push_back(owner);
        }
    }
    return out;
}
