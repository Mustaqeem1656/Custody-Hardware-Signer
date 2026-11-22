#pragma once
// MatchingEngine: per-instrument limit order books with price-time priority.
// Buys sit in a max-heap (highest price first), sells in a min-heap
// (lowest price first). Ties break on arrival sequence (earlier first).
#include "json.hpp"
#include <map>
#include <queue>
#include <string>
#include <vector>

enum class Side { Buy, Sell };

struct Order {
    long long id = 0;
    std::string owner;
    std::string instrument;
    Side side = Side::Buy;
    long long units = 0;
    long long remaining = 0;
    double price = 0;
    long long seq = 0;
    long long createdAt = 0;
    std::string signature;
    std::string status;   // pending | partial | matched | rejected | cancelled
    std::string reason;   // set when rejected or cancelled
};

struct Fill {
    long long buyOrderId, sellOrderId;
    std::string buyer, seller, instrument;
    long long units;
    double price;
    long long at;
};

struct SubmitResult {
    Order order;
    std::vector<Fill> fills;
};

struct BookLevel { double price; long long units; int orders; };
struct BookSnapshot { std::vector<BookLevel> bids, asks; };

class MatchingEngine {
public:
    // Matches the order against the opposite book. Unfilled remainder rests.
    // An empty signature is rejected and never enters the book.
    SubmitResult submit(Order o, long long now);
    // Records an order rejected before reaching the book (e.g. not enough units).
    Order recordRejected(Order o, const std::string& reason, long long now);

    enum class CancelResult { Ok, NotFound, NotOwner, NotOpen };
    // Cancels the unfilled remainder of an open order. Lazy deletion: the heap
    // entry stays but is skipped (remaining == 0) and discarded when it
    // reaches the top, which keeps cancel O(1) instead of O(n) heap rebuild.
    CancelResult cancel(long long id, const std::string& owner, const std::string& reason);
    // Cancels every open order of an owner (used when an account is frozen).
    std::vector<long long> cancelAllFor(const std::string& owner, const std::string& reason);
    const Order* find(long long id) const;

    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& j);  // rebuilds the heaps from open orders

    // Units of this instrument the owner already has in resting sell orders.
    long long reservedForSell(const std::string& owner, const std::string& instrument) const;
    BookSnapshot snapshot(const std::string& instrument) const;
    std::vector<Order> ordersOf(const std::string& owner) const;

private:
    struct Entry { double price; long long seq; long long id; };
    struct BuyCmp {   // max-heap on price, then earliest seq
        bool operator()(const Entry& a, const Entry& b) const {
            if (a.price != b.price) return a.price < b.price;
            return a.seq > b.seq;
        }
    };
    struct SellCmp {  // min-heap on price, then earliest seq
        bool operator()(const Entry& a, const Entry& b) const {
            if (a.price != b.price) return a.price > b.price;
            return a.seq > b.seq;
        }
    };
    struct Book {
        std::priority_queue<Entry, std::vector<Entry>, BuyCmp> bids;
        std::priority_queue<Entry, std::vector<Entry>, SellCmp> asks;
    };

    std::map<std::string, Book> books_;
    std::map<long long, Order> orders_;
    long long nextId_ = 1;
    long long nextSeq_ = 1;
};
