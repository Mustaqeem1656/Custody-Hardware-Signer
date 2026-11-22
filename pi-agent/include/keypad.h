#pragma once
// 4x4 matrix membrane keypad on Raspberry Pi GPIO via libgpiod.
//
// Layout            Wiring (BCM GPIO numbers)
//   1 2 3 A         rows    R1..R4 = GPIO 5, 6, 13, 19   (driven as outputs)
//   4 5 6 B         columns C1..C4 = GPIO 12, 16, 20, 21 (inputs, internal pull-up)
//   7 8 9 C
//   * 0 # D
//
// Scanning: all rows idle high. One row at a time is driven low; any column
// that then reads low has its key at (row, column) pressed. A key counts only
// after it reads the same for DEBOUNCE_SCANS consecutive scans (about 20 ms),
// and the next key is accepted only after release, so contact bounce and a
// held key do not produce repeats.
#include <array>
#include <string>

class Keypad {
public:
    static constexpr int DEBOUNCE_SCANS = 4;
    static constexpr int SCAN_INTERVAL_MS = 5;

    Keypad(const std::string& chipPath, std::array<unsigned, 4> rows, std::array<unsigned, 4> cols);
    ~Keypad();
    Keypad(const Keypad&) = delete;
    Keypad& operator=(const Keypad&) = delete;

    // Blocks until a debounced key press (returns the key) or timeout (returns '\0').
    char waitKey(int timeoutMs);

    static bool available();  // compiled with libgpiod?

private:
    char scanOnce();  // raw: currently pressed key or '\0'
    void setRow(int r, bool high);
    bool colLow(int c);

    std::array<unsigned, 4> rows_, cols_;
    struct Impl;
    Impl* impl_ = nullptr;
};
