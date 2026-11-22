#pragma once
// 0.96 inch 128x64 SSD1306 OLED over I2C using Linux i2c-dev directly.
//
// Wiring: VCC -> pin 1 (3.3V), GND -> pin 6, SDA -> pin 3 (GPIO 2), SCL -> pin 5 (GPIO 3).
// Bus /dev/i2c-1, address 0x3C. The ATECC608A (0x60) shares the same two wires:
// I2C is a shared bus where every device answers only to its own address.
//
// Text uses a 5x7 font in 6x8 cells: 21 columns x 8 rows. The title row is
// drawn inverted (light background) so it stands out.
#include "status_display.h"

#include <cstdint>
#include <string>

class Ssd1306Display : public StatusDisplay {
public:
    Ssd1306Display(const std::string& bus, int address);
    ~Ssd1306Display() override;
    void show(const Screen& s) override;
    std::string name() const override { return "oled"; }
    void testPattern();  // border, all characters, inverted row

private:
    void command(std::initializer_list<uint8_t> bytes);
    void flush();
    void drawText(int row, const std::string& text, bool inverted);
    void clear() { for (auto& b : fb_) b = 0; }

    int fd_ = -1;
    uint8_t fb_[128 * 8] = {};  // 8 pages of 128 columns; bit n of a byte = row (page*8 + n)
};
