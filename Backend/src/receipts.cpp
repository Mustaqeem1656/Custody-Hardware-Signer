#include "receipts.h"
#include "httplib.h"
#include "json.hpp"

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>

static std::string money(double v) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(2) << v;
    return o.str();
}

static std::string utcTime(long long t) {
    std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    gmtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm);
    return buf;
}

std::string ReceiptWriter::factsBlock(const ReceiptFacts& f) {
    // Whitelist: these seven facts are the only data that leave the backend.
    std::ostringstream o;
    o << "instrument: " << f.instrument << "\n"
      << "side: " << f.side << "\n"
      << "units: " << f.units << "\n"
      << "price: " << money(f.price) << "\n"
      << "matched_units: " << f.filled << "\n"
      << "time: " << utcTime(f.time) << "\n"
      << "signature: " << f.signatureStatus << "\n";
    return o.str();
}

std::string ReceiptWriter::templateReceipt(const ReceiptFacts& f) {
    std::ostringstream o;
    std::string verb = f.side == "buy" ? "buy" : "sell";
    o << "Order " << f.orderId << " from " << f.owner << " to " << verb << " " << f.units << " units of "
      << f.instrument << " at a limit of " << money(f.price) << " was placed at " << utcTime(f.time) << ". ";
    if (f.status == "rejected") {
        o << "It was rejected: " << f.reason << ".";
    } else if (f.filled > 0) {
        o << f.filled << " of " << f.units << " units matched at an average price of " << money(f.avgFillPrice)
          << ", and the order is now " << f.status << ". ";
    } else {
        o << "No units have matched yet; the order is " << f.status << ". ";
    }
    if (f.status != "rejected") o << "The order was authorised by a signature " << f.signatureStatus << ".";
    return o.str();
}

// ---------------- configuration from Backend/.env ----------------

static std::string trim(std::string v) {
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
    size_t i = 0;
    while (i < v.size() && std::isspace(static_cast<unsigned char>(v[i]))) ++i;
    v = v.substr(i);
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
        v = v.substr(1, v.size() - 2);
    return v;
}

LlmConfig LlmConfig::load(const std::string& envFile) {
    LlmConfig c;
    std::map<std::string, std::string> kv;
    std::ifstream in(envFile);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        auto eq = t.find('=');
        if (eq == std::string::npos) continue;
        kv[trim(t.substr(0, eq))] = trim(t.substr(eq + 1));
    }
    for (const char* k : {"LLM_BASE_URL", "LLM_MODEL", "LLM_API_KEY"})
        if (const char* e = std::getenv(k)) kv[k] = e;
    if (!kv["LLM_BASE_URL"].empty()) c.baseUrl = kv["LLM_BASE_URL"];
    if (!kv["LLM_MODEL"].empty()) c.model = kv["LLM_MODEL"];
    c.apiKey = kv["LLM_API_KEY"];
    if (c.apiKey.find("paste") != std::string::npos) c.apiKey.clear();  // untouched placeholder
    while (!c.baseUrl.empty() && c.baseUrl.back() == '/') c.baseUrl.pop_back();
    return c;
}

// ---------------- LLM call ----------------

// Display-only sanitising: printable characters, single spaces, at most 700 chars.
static std::string sanitize(const std::string& in) {
    std::string out;
    bool space = false;
    for (unsigned char c : in) {
        if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
            space = !out.empty();
            continue;
        }
        if (c < 0x20 || c == 0x7f) continue;
        if (space) out += ' ';
        space = false;
        out += static_cast<char>(c);
        if (out.size() >= 700) break;
    }
    return out;
}

// Splits "https://host[:port]/path" into "https://host[:port]" and "/path".
static void splitUrl(const std::string& url, std::string& origin, std::string& path) {
    auto scheme = url.find("://");
    auto slash = url.find('/', scheme == std::string::npos ? 0 : scheme + 3);
    origin = slash == std::string::npos ? url : url.substr(0, slash);
    path = slash == std::string::npos ? "" : url.substr(slash);
}

Receipt ReceiptWriter::write(const ReceiptFacts& f) const {
    Receipt fallback{templateReceipt(f), "template", "", ""};
    if (cfg_.apiKey.empty()) {
        fallback.note = "no API key set in Backend/.env";
        return fallback;
    }
    std::string origin, path;
    splitUrl(cfg_.baseUrl, origin, path);
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
    if (origin.rfind("https://", 0) == 0) {
        fallback.note = "backend built without HTTPS support (install libssl-dev and rebuild)";
        return fallback;
    }
#endif
    nlohmann::json req = {
        {"model", cfg_.model},
        {"messages",
         {{{"role", "system"},
           {"content",
            "You write short receipts for a securities custody system. Write 2 or 3 plain English sentences "
            "describing the order using ONLY the facts given. Do not invent numbers, names or dates. Do not "
            "give advice. Do not use bullet points, headings or markdown."}},
          {{"role", "user"}, {"content", "Facts:\n" + factsBlock(f)}}}},
        {"temperature", 0.2},
        {"max_tokens", 160},
        {"stream", false}};

    httplib::Client cli(origin);
    // Connect (2 s) + read (3 s) keeps the whole call within the 5 second budget.
    cli.set_connection_timeout(2, 0);
    cli.set_read_timeout(3, 0);
    cli.set_write_timeout(2, 0);
    httplib::Headers headers = {{"Authorization", "Bearer " + cfg_.apiKey}};

    auto started = std::chrono::steady_clock::now();
    auto res = cli.Post(path + "/chat/completions", headers, req.dump(), "application/json");
    if (std::chrono::steady_clock::now() - started > std::chrono::seconds(kTimeoutSeconds)) {
        fallback.note = "LLM API took longer than 5 seconds";
        return fallback;
    }
    if (!res) {
        fallback.note = "LLM API not reachable or timed out";
        return fallback;
    }
    if (res->status != 200) {
        fallback.note = "LLM API returned HTTP " + std::to_string(res->status);
        return fallback;
    }
    try {
        auto j = nlohmann::json::parse(res->body);
        std::string text = sanitize(j.at("choices").at(0).at("message").at("content").get<std::string>());
        if (text.size() < 20) {
            fallback.note = "LLM reply too short";
            return fallback;
        }
        return {text, "llm", j.value("model", cfg_.model), ""};
    } catch (const std::exception&) {
        fallback.note = "LLM reply was not in the expected format";
        return fallback;
    }
}
