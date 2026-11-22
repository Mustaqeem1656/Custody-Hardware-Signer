#pragma once
// Plain-English receipts written by a hosted LLM through an OpenAI-compatible
// chat completions API (default: Groq, Llama model).
//
// Safety design:
//   - The LLM only receives a fixed whitelist of facts the backend has ALREADY
//     computed and verified: instrument, side, units, price, matched units,
//     time and signature status. No owner, order id or key material is sent.
//   - Its output is display text only: length-capped, stripped of control
//     characters and never parsed for commands.
//   - The API key lives only in Backend/.env (or the environment). No endpoint
//     returns it, so the frontend never sees it.
//   - If there is no key, the API fails, or it takes longer than 5 seconds,
//     a deterministic template receipt is returned instead.
#include <string>

struct ReceiptFacts {
    long long orderId;
    std::string owner, instrument, side, status, reason;
    long long units, filled;
    double price;
    double avgFillPrice;  // 0 when nothing filled
    long long time;
    std::string signatureStatus;  // e.g. "verified against device key 2fd856f7..."
};

struct Receipt {
    std::string text;
    std::string source;  // "llm" or "template"
    std::string model;   // model name reported by the API, if any
    std::string note;    // why the template was used, if it was
};

struct LlmConfig {
    std::string baseUrl = "https://api.groq.com/openai/v1";
    std::string model = "llama-3.1-8b-instant";
    std::string apiKey;  // empty disables the LLM
    // Reads LLM_BASE_URL, LLM_MODEL, LLM_API_KEY from envFile (KEY=VALUE lines),
    // then lets real environment variables override them.
    static LlmConfig load(const std::string& envFile);
};

class ReceiptWriter {
public:
    explicit ReceiptWriter(LlmConfig cfg) : cfg_(std::move(cfg)) {}
    Receipt write(const ReceiptFacts& f) const;
    static std::string templateReceipt(const ReceiptFacts& f);
    // Exactly what is sent to the LLM, nothing more.
    static std::string factsBlock(const ReceiptFacts& f);
    bool configured() const { return !cfg_.apiKey.empty(); }
    const std::string& baseUrl() const { return cfg_.baseUrl; }
    const std::string& model() const { return cfg_.model; }
    static constexpr int kTimeoutSeconds = 5;

private:
    LlmConfig cfg_;
};
