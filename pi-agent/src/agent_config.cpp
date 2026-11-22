#include "agent_config.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static int toInt(const std::string& key, const std::string& v, int min, int max) {
    try {
        size_t used = 0;
        int n = std::stoi(v, &used, 0);  // base 0: accepts 0x3c
        if (used != v.size() || n < min || n > max) throw std::out_of_range("");
        return n;
    } catch (...) {
        throw std::runtime_error(key + " must be a number from " + std::to_string(min) + " to " + std::to_string(max) + ", got '" + v + "'");
    }
}

static std::array<unsigned, 4> toPins(const std::string& key, const std::string& v) {
    std::array<unsigned, 4> out{};
    std::stringstream ss(v);
    std::string part;
    int i = 0;
    while (std::getline(ss, part, ',')) {
        if (i >= 4) throw std::runtime_error(key + " needs exactly 4 GPIO numbers");
        out[i++] = static_cast<unsigned>(toInt(key, trim(part), 0, 53));
    }
    if (i != 4) throw std::runtime_error(key + " needs exactly 4 GPIO numbers, e.g. 5,6,13,19");
    return out;
}

static void oneOf(const std::string& key, const std::string& v, std::initializer_list<const char*> allowed) {
    for (auto a : allowed)
        if (v == a) return;
    std::string list;
    for (auto a : allowed) list += std::string(list.empty() ? "" : ", ") + a;
    throw std::runtime_error(key + " must be one of: " + list + " (got '" + v + "')");
}

void AgentConfig::set(const std::string& key, const std::string& value) {
    const std::string v = trim(value);
    if (key == "port") port = toInt(key, v, 1, 65535);
    else if (key == "bind") bind = v;
    else if (key == "data_dir") dataDir = v;
    else if (key == "label") label = v;
    else if (key == "owner") owner = v;
    else if (key == "allow_origin") {
        allowOrigins.clear();
        std::stringstream ss(v);
        std::string o;
        while (std::getline(ss, o, ',')) if (!trim(o).empty()) allowOrigins.push_back(trim(o));
    } else if (key == "pin_input") { oneOf(key, v, {"terminal", "keypad"}); pinInput = v; }
    else if (key == "display") { oneOf(key, v, {"console", "oled"}); display = v; }
    else if (key == "signer") { oneOf(key, v, {"software", "atecc", "auto"}); signer = v; }
    else if (key == "gpio_chip") gpioChip = v;
    else if (key == "keypad_rows") keypadRows = toPins(key, v);
    else if (key == "keypad_cols") keypadCols = toPins(key, v);
    else if (key == "i2c_bus") i2cBus = v;
    else if (key == "oled_address") oledAddress = toInt(key, v, 0x03, 0x77);
    else if (key == "atecc_address") ateccAddress = toInt(key, v, 0x03, 0x77);
    else if (key == "atecc_slot") ateccSlot = toInt(key, v, 0, 15);
    else if (key == "timeout") timeoutSec = toInt(key, v, 5, 600);
    else throw std::runtime_error("unknown setting '" + key + "'");
}

void AgentConfig::loadFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot read config file " + path);
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        ++n;
        line = trim(line.substr(0, line.find('#')));
        if (line.empty()) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error(path + ":" + std::to_string(n) + ": expected key = value");
        try {
            set(trim(line.substr(0, eq)), line.substr(eq + 1));
        } catch (const std::exception& e) {
            throw std::runtime_error(path + ":" + std::to_string(n) + ": " + e.what());
        }
    }
}

int AgentConfig::i2cBusNumber() const {
    auto dash = i2cBus.rfind('-');
    if (dash == std::string::npos) return 1;
    try { return std::stoi(i2cBus.substr(dash + 1)); } catch (...) { return 1; }
}
