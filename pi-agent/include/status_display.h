#pragma once
// StatusDisplay: what the owner sees on the device.
//   ConsoleDisplay  - prints screens in the agent's terminal (development)
//   Ssd1306Display  - 128x64 OLED over I2C (device)
// A screen is a title plus up to 7 lines of at most 21 characters (the OLED
// fits 21 x 8 characters with a 5x7 font).
#include <string>
#include <vector>

struct Screen {
    std::string title;
    std::vector<std::string> lines;
};

class StatusDisplay {
public:
    virtual ~StatusDisplay() = default;
    virtual void show(const Screen& s) = 0;
    virtual std::string name() const = 0;
    static constexpr size_t COLS = 21;
    static constexpr size_t ROWS = 8;  // title + 7 lines
};
