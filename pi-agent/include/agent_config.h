#pragma once
// Agent configuration: a key = value file (see pi-agent/deploy/agent.conf.example),
// overridden by command-line flags.
#include <array>
#include <string>
#include <vector>

struct AgentConfig {
    int port = 9090;
    std::string bind = "0.0.0.0";
    std::string dataDir = "./device-data";
    std::string label = "device";
    std::string owner;  // if set, refuse to sign for any other owner_id
    std::vector<std::string> allowOrigins = {"http://localhost:5173", "http://127.0.0.1:5173"};
    std::string pinInput = "terminal";  // terminal | keypad
    std::string display = "console";    // console | oled
    std::string signer = "software";    // software | atecc | auto
    std::string gpioChip = "/dev/gpiochip0";
    std::array<unsigned, 4> keypadRows = {5, 6, 13, 19};
    std::array<unsigned, 4> keypadCols = {12, 16, 20, 21};
    std::string i2cBus = "/dev/i2c-1";
    int oledAddress = 0x3C;
    int ateccAddress = 0x60;
    int ateccSlot = 0;
    int timeoutSec = 60;

    // Throws std::runtime_error with the offending line on bad input.
    void loadFile(const std::string& path);
    void set(const std::string& key, const std::string& value);
    int i2cBusNumber() const;  // "/dev/i2c-1" -> 1
};
