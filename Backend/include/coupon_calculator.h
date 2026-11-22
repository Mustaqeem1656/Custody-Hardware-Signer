#pragma once
// CouponCalculator: splits a payout pool pro rata by units x seconds held
// inside [periodStart, periodEnd), including owners who sold mid-period.
#include "ledger.h"
#include <string>
#include <vector>

struct CouponLine {
    std::string owner;
    long long unitSeconds;
    double payout;
};

struct CouponResult {
    long long totalUnitSeconds = 0;
    std::vector<CouponLine> lines;
};

class CouponCalculator {
public:
    // `now` closes any still-open interval.
    static CouponResult calculate(const MerkleLedger& ledger, const std::string& instrument,
                                  long long periodStart, long long periodEnd,
                                  double pool, long long now);
    // Units x seconds one owner held within the period. Intervals must be
    // chronological; binary search finds the first one that overlaps.
    static long long unitSecondsIn(const std::vector<HoldingInterval>& iv,
                                   long long periodStart, long long periodEnd, long long now);
};
