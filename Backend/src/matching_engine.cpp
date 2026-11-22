#include "matching_engine.h"
#include <algorithm>

Order MatchingEngine::recordRejected(Order o, const std::string& reason, long long now) {
    o.id = nextId_++;
    o.seq = nextSeq_++;
    o.createdAt = now;
    o.remaining = o.units;
    o.status = "rejected";
    o.reason = reason;
    orders_[o.id] = o;
    return o;
}

SubmitResult MatchingEngine::submit(Order o, long long now) {
    SubmitResult res;
    if (o.signature.empty()) {
        res.order = recordRejected(o, "missing signature", now);
        return res;
    }
    o.id = nextId_++;
    o.seq = nextSeq_++;
    o.createdAt = now;
    o.remaining = o.units;
    o.status = "pending";
    orders_[o.id] = o;
    Order& in = orders_[o.id];
    Book& book = books_[in.instrument];

    auto matchAgainst = [&](auto& heap, bool crosses(double, double)) {
        while (in.remaining > 0 && !heap.empty()) {
            Entry top = heap.top();
            Order& rest = orders_[top.id];
            if (rest.remaining == 0) { heap.pop(); continue; }  // stale entry
            if (!crosses(in.price, rest.price)) break;
            long long qty = std::min(in.remaining, rest.remaining);
            in.remaining -= qty;
            rest.remaining -= qty;
            rest.status = rest.remaining == 0 ? "matched" : "partial";
            bool inIsBuy = in.side == Side::Buy;
            res.fills.push_back({inIsBuy ? in.id : rest.id, inIsBuy ? rest.id : in.id,
                                 inIsBuy ? in.owner : rest.owner,
                                 inIsBuy ? rest.owner : in.owner,
                                 in.instrument, qty, rest.price, now});
            if (rest.remaining == 0) heap.pop();
        }
    };

    if (in.side == Side::Buy) {
        matchAgainst(book.asks, [](double buy, double ask) { return buy >= ask; });
        if (in.remaining > 0) book.bids.push({in.price, in.seq, in.id});
    } else {
        matchAgainst(book.bids, [](double sell, double bid) { return bid >= sell; });
        if (in.remaining > 0) book.asks.push({in.price, in.seq, in.id});
    }
    if (in.remaining == 0) in.status = "matched";
    else if (in.remaining < in.units) in.status = "partial";
    res.order = in;
    return res;
}

static bool isOpen(const Order& o) {
    return (o.status == "pending" || o.status == "partial") && o.remaining > 0;
}

MatchingEngine::CancelResult MatchingEngine::cancel(long long id, const std::string& owner,
                                                    const std::string& reason) {
    auto it = orders_.find(id);
    if (it == orders_.end()) return CancelResult::NotFound;
    Order& o = it->second;
    if (o.owner != owner) return CancelResult::NotOwner;
    if (!isOpen(o)) return CancelResult::NotOpen;
    o.remaining = 0;  // heap entry becomes stale and is skipped
    o.status = "cancelled";
    o.reason = reason;
    return CancelResult::Ok;
}

std::vector<long long> MatchingEngine::cancelAllFor(const std::string& owner, const std::string& reason) {
    std::vector<long long> ids;
    for (auto& [id, o] : orders_)
        if (o.owner == owner && isOpen(o)) {
            o.remaining = 0;
            o.status = "cancelled";
            o.reason = reason;
            ids.push_back(id);
        }
    return ids;
}

const Order* MatchingEngine::find(long long id) const {
    auto it = orders_.find(id);
    return it == orders_.end() ? nullptr : &it->second;
}

nlohmann::json MatchingEngine::toJson() const {
    nlohmann::json a = nlohmann::json::array();
    for (auto& [id, o] : orders_)
        a.push_back({{"id", o.id}, {"owner", o.owner}, {"instrument", o.instrument},
                     {"side", o.side == Side::Buy ? "buy" : "sell"}, {"units", o.units},
                     {"remaining", o.remaining}, {"price", o.price}, {"seq", o.seq},
                     {"created_at", o.createdAt}, {"signature", o.signature}, {"status", o.status},
                     {"reason", o.reason}});
    return {{"orders", a}, {"next_id", nextId_}, {"next_seq", nextSeq_}};
}

void MatchingEngine::fromJson(const nlohmann::json& j) {
    orders_.clear();
    books_.clear();
    for (auto& x : j.at("orders")) {
        Order o;
        o.id = x.at("id");
        o.owner = x.at("owner");
        o.instrument = x.at("instrument");
        o.side = x.at("side") == "buy" ? Side::Buy : Side::Sell;
        o.units = x.at("units");
        o.remaining = x.at("remaining");
        o.price = x.at("price");
        o.seq = x.at("seq");
        o.createdAt = x.at("created_at");
        o.signature = x.at("signature");
        o.status = x.at("status");
        o.reason = x.at("reason");
        orders_[o.id] = o;
        if (isOpen(o)) {
            Book& b = books_[o.instrument];
            if (o.side == Side::Buy) b.bids.push({o.price, o.seq, o.id});
            else b.asks.push({o.price, o.seq, o.id});
        }
    }
    nextId_ = j.at("next_id");
    nextSeq_ = j.at("next_seq");
}

long long MatchingEngine::reservedForSell(const std::string& owner,
                                          const std::string& instrument) const {
    long long r = 0;
    for (auto& [id, o] : orders_)
        if (o.side == Side::Sell && o.owner == owner && o.instrument == instrument &&
            o.status != "rejected")
            r += o.remaining;
    return r;
}

BookSnapshot MatchingEngine::snapshot(const std::string& instrument) const {
    BookSnapshot s;
    auto it = books_.find(instrument);
    if (it == books_.end()) return s;
    auto collect = [&](auto heap, std::vector<BookLevel>& out) {  // copy, then drain
        while (!heap.empty()) {
            Entry e = heap.top();
            heap.pop();
            const Order& o = orders_.at(e.id);
            if (o.remaining == 0) continue;
            if (!out.empty() && out.back().price == e.price) {
                out.back().units += o.remaining;
                out.back().orders++;
            } else {
                out.push_back({e.price, o.remaining, 1});
            }
        }
    };
    collect(it->second.bids, s.bids);
    collect(it->second.asks, s.asks);
    return s;
}

std::vector<Order> MatchingEngine::ordersOf(const std::string& owner) const {
    std::vector<Order> out;
    for (auto& [id, o] : orders_)
        if (o.owner == owner) out.push_back(o);
    std::reverse(out.begin(), out.end());  // newest first
    return out;
}
