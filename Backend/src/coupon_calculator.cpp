#include "coupon_calculator.h"
#include <algorithm>

long long CouponCalculator::unitSecondsIn(const std::vector<HoldingInterval>& iv,
                                          long long ps, long long pe, long long now) {
    auto endOf = [&](const HoldingInterval& h) { return h.end == -1 ? now : h.end; };
    // Intervals are contiguous in time and non-overlapping, so their end
    // times are sorted. Find the first interval ending after the period start.
    auto it = std::partition_point(iv.begin(), iv.end(),
                                   [&](const HoldingInterval& h) { return endOf(h) <= ps; });
    long long total = 0;
    for (; it != iv.end() && it->start < pe; ++it) {
        long long s = std::max(it->start, ps);
        long long e = std::min(endOf(*it), pe);
        if (e > s) total += (e - s) * it->units;
    }
    return total;
}

CouponResult CouponCalculator::calculate(const MerkleLedger& ledger, const std::string& instrument,
                                         long long ps, long long pe, double pool, long long now) {
    CouponResult r;
    for (const auto& owner : ledger.everHolders(instrument)) {
        long long us = unitSecondsIn(ledger.historyOf(owner, instrument), ps, pe, now);
        if (us > 0) {
            r.lines.push_back({owner, us, 0});
            r.totalUnitSeconds += us;
        }
    }
    for (auto& l : r.lines)
        l.payout = pool * static_cast<double>(l.unitSeconds) / static_cast<double>(r.totalUnitSeconds);
    std::sort(r.lines.begin(), r.lines.end(),
              [](const CouponLine& a, const CouponLine& b) { return a.payout > b.payout; });
    return r;
}
