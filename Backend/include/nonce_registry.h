#pragma once
// NonceRegistry: replay protection that does not grow forever.
//
// Every signed request carries (nonce, ts). A request is accepted only if
//   1. |now - ts| <= WINDOW seconds  (fresh), and
//   2. "<scope>|<nonce>" has not been used yet.
// Used keys go into a hash set (O(1) lookup) AND a min-heap ordered by expiry
// (ts + WINDOW). Each call pops expired entries off the heap top and erases
// them from the set: O(log n) each. Forgetting an expired nonce is safe,
// because a replay of it would now fail check 1.
#include "json.hpp"
#include <functional>
#include <queue>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

class NonceRegistry {
public:
    static constexpr long long WINDOW = 300;  // seconds either side of server time

    enum class Result { Ok, Stale, Future, Reused };

    // Checks freshness and uniqueness. Does NOT record; call consume() after
    // the signature has been verified so attackers cannot burn nonces.
    Result check(const std::string& key, long long ts, long long now) {
        prune(now);
        if (ts < now - WINDOW) return Result::Stale;
        if (ts > now + WINDOW) return Result::Future;
        if (used_.count(key)) return Result::Reused;
        return Result::Ok;
    }
    void consume(const std::string& key, long long ts) {
        if (used_.insert(key).second) expiry_.push({ts + WINDOW, key});
    }
    void prune(long long now) {
        while (!expiry_.empty() && expiry_.top().first < now) {
            used_.erase(expiry_.top().second);
            expiry_.pop();
        }
    }
    size_t size() const { return used_.size(); }

    nlohmann::json toJson() const {
        nlohmann::json a = nlohmann::json::array();
        auto copy = expiry_;
        while (!copy.empty()) {
            a.push_back({{"key", copy.top().second}, {"expires", copy.top().first}});
            copy.pop();
        }
        return a;
    }
    void fromJson(const nlohmann::json& a) {
        used_.clear();
        expiry_ = Heap();
        for (const auto& e : a) {
            std::string k = e.at("key");
            long long exp = e.at("expires");
            if (used_.insert(k).second) expiry_.push({exp, k});
        }
    }

private:
    using Entry = std::pair<long long, std::string>;
    using Heap = std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>>;  // min-heap
    std::unordered_set<std::string> used_;
    Heap expiry_;
};
