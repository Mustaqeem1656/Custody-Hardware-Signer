#pragma once
// Bloom filter: a fixed-size bit array answering "might this key be in the set?"
//   - "no"    is always correct (no false negatives)
//   - "maybe" can be wrong (false positive), so callers confirm with an exact set.
// Insert and query are O(k) for k hash functions, independent of how many keys
// were added, and memory is fixed (here 8192 bits = 1 KiB).
#include "picosha2.h"
#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

class BloomFilter {
public:
    static constexpr size_t BITS = 8192;
    static constexpr int HASHES = 4;

    void add(const std::string& key) {
        for (size_t i : positions(key)) bits_.set(i);
        ++count_;
    }
    bool mightContain(const std::string& key) const {
        for (size_t i : positions(key))
            if (!bits_.test(i)) return false;
        return true;
    }
    void clear() { bits_.reset(); count_ = 0; }
    size_t count() const { return count_; }
    size_t bitsSet() const { return bits_.count(); }

private:
    // k positions derived from one SHA-256 digest: 4 bytes per hash function.
    std::vector<size_t> positions(const std::string& key) const {
        std::vector<uint8_t> d(picosha2::k_digest_size);
        picosha2::hash256(key.begin(), key.end(), d.begin(), d.end());
        std::vector<size_t> out;
        for (int h = 0; h < HASHES; ++h) {
            uint32_t v = (uint32_t(d[h * 4]) << 24) | (uint32_t(d[h * 4 + 1]) << 16) |
                         (uint32_t(d[h * 4 + 2]) << 8) | uint32_t(d[h * 4 + 3]);
            out.push_back(v % BITS);
        }
        return out;
    }
    std::bitset<BITS> bits_;
    size_t count_ = 0;
};
