#pragma once
// AuditLog: append-only, hash-chained record of security-relevant actions.
//
//   hash_i = SHA-256( prev_hash | seq | ts | type | details )
//
// Each entry commits to the one before it, so editing, deleting or reordering
// any past entry changes every hash after it and verify() pinpoints the first
// broken entry. Append O(1); verify O(n).
#include "json.hpp"
#include <string>
#include <vector>

struct AuditEntry {
    long long seq;
    long long ts;
    std::string type;
    std::string details;  // compact JSON text, hashed exactly as stored
    std::string prevHash;
    std::string hash;
};

struct AuditVerify {
    bool ok;
    long long firstBad;  // -1 when ok
    std::string reason;
};

class AuditLog {
public:
    static const std::string GENESIS;  // prev_hash of the first entry

    const AuditEntry& append(const std::string& type, const nlohmann::json& details, long long ts);
    AuditVerify verify() const;
    const std::vector<AuditEntry>& entries() const { return entries_; }
    std::string headHash() const { return entries_.empty() ? GENESIS : entries_.back().hash; }

    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& a);

    // Exposed for tests (tamper simulation).
    std::vector<AuditEntry>& mutableEntries() { return entries_; }

    static std::string entryHash(const std::string& prev, long long seq, long long ts,
                                 const std::string& type, const std::string& details);

private:
    std::vector<AuditEntry> entries_;
};
