#pragma once
// Canonical signed messages, shared by pi-agent, Backend and keytool so every
// side builds byte-identical bytes:
//
//   v2|<type>|<field1>|<field2>|...|<nonce>|<ts>
//
// Field order is fixed per type (see SPECS). Values are used exactly as
// received (no number reformatting: "10" and "10.0" are different messages).
// Allowed characters are letters, digits and . _ : - so that no field can
// contain the '|' separator (which would make two different requests produce
// the same message) or anything a shell or display could misread.
//
//   type      signed by           fields
//   order     owner's device      owner_id instrument side units price nonce ts
//   cancel    owner's device      owner_id order_id nonce ts
//   issue     issuer key          owner_id instrument units nonce ts
//   revoke    issuer key          owner_id public_key nonce ts
//   recover   owner's backup key  owner_id new_public_key new_backup_key nonce ts
//   override  2 of 3 authorities  action subject instrument units to_owner case_ref nonce ts
//
// Unused override fields are the single character "-".
#include <map>
#include <string>
#include <vector>

namespace canonical {

inline const char* VERSION = "v2";

struct Spec {
    std::string type;
    std::vector<std::string> fields;
};

inline const std::vector<Spec>& specs() {
    static const std::vector<Spec> s = {
        {"order", {"owner_id", "instrument", "side", "units", "price", "nonce", "ts"}},
        {"cancel", {"owner_id", "order_id", "nonce", "ts"}},
        {"issue", {"owner_id", "instrument", "units", "nonce", "ts"}},
        {"revoke", {"owner_id", "public_key", "nonce", "ts"}},
        {"recover", {"owner_id", "new_public_key", "new_backup_key", "nonce", "ts"}},
        {"override", {"action", "subject", "instrument", "units", "to_owner", "case_ref", "nonce", "ts"}},
    };
    return s;
}

inline const Spec* findSpec(const std::string& type) {
    for (const auto& s : specs())
        if (s.type == type) return &s;
    return nullptr;
}

// 1 to 160 characters from [A-Za-z0-9._:-]. 160 fits a 128-hex public key.
inline bool validField(const std::string& f) {
    if (f.empty() || f.size() > 160) return false;
    for (unsigned char c : f) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '.' || c == '_' || c == ':' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Builds the message. On failure returns "" and sets err (names the bad field).
inline std::string build(const std::string& type, const std::map<std::string, std::string>& values,
                         std::string& err) {
    const Spec* spec = findSpec(type);
    if (!spec) {
        err = "unknown message type '" + type + "'";
        return "";
    }
    std::string msg = std::string(VERSION) + "|" + type;
    for (const auto& name : spec->fields) {
        auto it = values.find(name);
        if (it == values.end()) {
            err = name + " is required";
            return "";
        }
        if (!validField(it->second)) {
            err = name + " must be 1 to 160 characters from letters, digits and . _ : -";
            return "";
        }
        msg += "|" + it->second;
    }
    return msg;
}

// Splits a message back into its type and named fields. Used by the device to
// render its review screen FROM THE EXACT BYTES IT WILL SIGN.
inline bool parse(const std::string& msg, std::string& type, std::map<std::string, std::string>& out) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        size_t bar = msg.find('|', start);
        parts.push_back(msg.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
        if (bar == std::string::npos) break;
        start = bar + 1;
    }
    if (parts.size() < 2 || parts[0] != VERSION) return false;
    const Spec* spec = findSpec(parts[1]);
    if (!spec || parts.size() != spec->fields.size() + 2) return false;
    type = parts[1];
    out.clear();
    for (size_t i = 0; i < spec->fields.size(); ++i) {
        if (!validField(parts[i + 2])) return false;
        out[spec->fields[i]] = parts[i + 2];
    }
    return true;
}

// Convenience for the most common message.
inline std::string orderMessage(const std::string& ownerId, const std::string& instrument,
                                const std::string& side, const std::string& units,
                                const std::string& price, const std::string& nonce,
                                const std::string& ts) {
    std::string err;
    return build("order", {{"owner_id", ownerId}, {"instrument", instrument}, {"side", side},
                           {"units", units}, {"price", price}, {"nonce", nonce}, {"ts", ts}},
                 err);
}

}  // namespace canonical
