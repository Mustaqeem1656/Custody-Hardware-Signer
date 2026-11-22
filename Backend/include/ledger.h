#pragma once
// MerkleLedger: who owns how many units of which instrument, with a SHA-256
// Merkle root over all ownership records and per-owner holding intervals.
#include "json.hpp"
#include <map>
#include <string>
#include <vector>

struct HoldingInterval {
    long long start;   // epoch seconds
    long long end;     // epoch seconds, or -1 if still open
    long long units;
};

struct ProofStep {
    std::string hash;  // sibling hash (hex)
    bool siblingOnLeft;
};

struct InclusionProof {
    bool found = false;
    std::string leaf;            // "owner|instrument|units"
    std::string leafHash;
    std::vector<ProofStep> path; // bottom to top
    std::string root;
    size_t leafIndex = 0;
    size_t leafCount = 0;
};

class MerkleLedger {
public:
    static const std::string ISSUER;

    // ISSUER mints new units directly to an owner.
    void issue(const std::string& owner, const std::string& instrument,
               long long units, long long t);
    // Moves units between owners. Returns false if `from` lacks the units.
    bool transfer(const std::string& from, const std::string& to,
                  const std::string& instrument, long long units, long long t);

    long long balance(const std::string& owner, const std::string& instrument) const;
    long long totalIssued(const std::string& instrument) const;
    // instrument -> units for one owner
    std::map<std::string, long long> holdingsOf(const std::string& owner) const;

    std::string rootHash() const;
    size_t leafCount() const { return records_.size(); }
    InclusionProof proofFor(const std::string& owner, const std::string& instrument) const;
    static bool verifyProof(const InclusionProof& p);

    const std::vector<HoldingInterval>& historyOf(const std::string& owner,
                                                  const std::string& instrument) const;
    bool everHeld(const std::string& owner, const std::string& instrument) const;
    // Every owner that ever held the instrument (for coupon calculation).
    std::vector<std::string> everHolders(const std::string& instrument) const;

    static std::string key(const std::string& owner, const std::string& instrument) {
        return owner + "|" + instrument;
    }
    static std::string leafString(const std::string& key, long long units) {
        return key + "|" + std::to_string(units);
    }

    // Persistence: full state round-trips through JSON.
    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& j);

private:
    void setBalance(const std::string& owner, const std::string& instrument,
                    long long units, long long t);
    std::vector<std::vector<std::string>> buildLevels() const;

    std::map<std::string, long long> records_;  // key -> units (only > 0)
    std::map<std::string, std::vector<HoldingInterval>> intervals_;
    std::map<std::string, long long> issued_;
};
