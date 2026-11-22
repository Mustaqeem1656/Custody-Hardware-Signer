#include "audit_log.h"
#include "picosha2.h"

const std::string AuditLog::GENESIS(64, '0');

std::string AuditLog::entryHash(const std::string& prev, long long seq, long long ts,
                                const std::string& type, const std::string& details) {
    return picosha2::hash256_hex_string(prev + "|" + std::to_string(seq) + "|" + std::to_string(ts) +
                                        "|" + type + "|" + details);
}

const AuditEntry& AuditLog::append(const std::string& type, const nlohmann::json& details, long long ts) {
    AuditEntry e;
    e.seq = static_cast<long long>(entries_.size()) + 1;
    e.ts = ts;
    e.type = type;
    e.details = details.dump();
    e.prevHash = headHash();
    e.hash = entryHash(e.prevHash, e.seq, e.ts, e.type, e.details);
    entries_.push_back(e);
    return entries_.back();
}

AuditVerify AuditLog::verify() const {
    std::string prev = GENESIS;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.seq != static_cast<long long>(i) + 1)
            return {false, e.seq, "sequence number out of order"};
        if (e.prevHash != prev) return {false, e.seq, "prev_hash does not match the previous entry"};
        if (entryHash(e.prevHash, e.seq, e.ts, e.type, e.details) != e.hash)
            return {false, e.seq, "entry contents do not match its hash"};
        prev = e.hash;
    }
    return {true, -1, ""};
}

nlohmann::json AuditLog::toJson() const {
    nlohmann::json a = nlohmann::json::array();
    for (const auto& e : entries_)
        a.push_back({{"seq", e.seq}, {"ts", e.ts}, {"type", e.type}, {"details", e.details},
                     {"prev_hash", e.prevHash}, {"hash", e.hash}});
    return a;
}

void AuditLog::fromJson(const nlohmann::json& a) {
    entries_.clear();
    for (const auto& j : a)
        entries_.push_back({j.at("seq"), j.at("ts"), j.at("type"), j.at("details"), j.at("prev_hash"),
                            j.at("hash")});
}
