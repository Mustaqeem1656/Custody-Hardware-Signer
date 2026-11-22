#include "keypad.h"

#include <chrono>
#include <stdexcept>
#include <thread>

static const char KEYMAP[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'},
};

#if defined(HAVE_GPIOD)
#include <gpiod.h>

#if defined(CUSTODY_GPIOD_V2)
// ---------------- libgpiod 2.x ----------------
struct Keypad::Impl {
    gpiod_chip* chip = nullptr;
    gpiod_line_request* req = nullptr;
};

Keypad::Keypad(const std::string& chipPath, std::array<unsigned, 4> rows, std::array<unsigned, 4> cols)
    : rows_(rows), cols_(cols), impl_(new Impl) {
    impl_->chip = gpiod_chip_open(chipPath.c_str());
    if (!impl_->chip) { delete impl_; impl_ = nullptr; throw std::runtime_error("cannot open " + chipPath + " (is the user in the gpio group?)"); }
    gpiod_line_settings* out = gpiod_line_settings_new();
    gpiod_line_settings_set_direction(out, GPIOD_LINE_DIRECTION_OUTPUT);
    gpiod_line_settings_set_output_value(out, GPIOD_LINE_VALUE_ACTIVE);
    gpiod_line_settings* in = gpiod_line_settings_new();
    gpiod_line_settings_set_direction(in, GPIOD_LINE_DIRECTION_INPUT);
    gpiod_line_settings_set_bias(in, GPIOD_LINE_BIAS_PULL_UP);
    gpiod_line_config* lc = gpiod_line_config_new();
    gpiod_line_config_add_line_settings(lc, rows_.data(), 4, out);
    gpiod_line_config_add_line_settings(lc, cols_.data(), 4, in);
    gpiod_request_config* rc = gpiod_request_config_new();
    gpiod_request_config_set_consumer(rc, "custody-keypad");
    impl_->req = gpiod_chip_request_lines(impl_->chip, rc, lc);
    gpiod_request_config_free(rc);
    gpiod_line_config_free(lc);
    gpiod_line_settings_free(in);
    gpiod_line_settings_free(out);
    if (!impl_->req) {
        gpiod_chip_close(impl_->chip);
        delete impl_;
        impl_ = nullptr;
        throw std::runtime_error("cannot request keypad GPIO lines (already in use, or wrong chip?)");
    }
}

Keypad::~Keypad() {
    if (!impl_) return;
    if (impl_->req) gpiod_line_request_release(impl_->req);
    if (impl_->chip) gpiod_chip_close(impl_->chip);
    delete impl_;
}

void Keypad::setRow(int r, bool high) {
    gpiod_line_request_set_value(impl_->req, rows_[r], high ? GPIOD_LINE_VALUE_ACTIVE : GPIOD_LINE_VALUE_INACTIVE);
}
bool Keypad::colLow(int c) { return gpiod_line_request_get_value(impl_->req, cols_[c]) == GPIOD_LINE_VALUE_INACTIVE; }

#else
// ---------------- libgpiod 1.x ----------------
struct Keypad::Impl {
    gpiod_chip* chip = nullptr;
    gpiod_line* rows[4] = {};
    gpiod_line* cols[4] = {};
};

Keypad::Keypad(const std::string& chipPath, std::array<unsigned, 4> rows, std::array<unsigned, 4> cols)
    : rows_(rows), cols_(cols), impl_(new Impl) {
    impl_->chip = gpiod_chip_open(chipPath.c_str());
    if (!impl_->chip) { delete impl_; impl_ = nullptr; throw std::runtime_error("cannot open " + chipPath + " (is the user in the gpio group?)"); }
    for (int i = 0; i < 4; ++i) {
        impl_->rows[i] = gpiod_chip_get_line(impl_->chip, rows_[i]);
        impl_->cols[i] = gpiod_chip_get_line(impl_->chip, cols_[i]);
        bool ok = impl_->rows[i] && impl_->cols[i] &&
                  gpiod_line_request_output(impl_->rows[i], "custody-keypad", 1) == 0 &&
                  gpiod_line_request_input_flags(impl_->cols[i], "custody-keypad", GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP) == 0;
        if (!ok) {
            for (int j = 0; j <= i; ++j) {
                if (impl_->rows[j] && gpiod_line_is_requested(impl_->rows[j])) gpiod_line_release(impl_->rows[j]);
                if (impl_->cols[j] && gpiod_line_is_requested(impl_->cols[j])) gpiod_line_release(impl_->cols[j]);
            }
            gpiod_chip_close(impl_->chip);
            delete impl_;
            impl_ = nullptr;
            throw std::runtime_error("cannot request keypad GPIO lines (already in use, or wrong chip?)");
        }
    }
}

Keypad::~Keypad() {
    if (!impl_) return;
    for (int i = 0; i < 4; ++i) {
        if (impl_->rows[i]) gpiod_line_release(impl_->rows[i]);
        if (impl_->cols[i]) gpiod_line_release(impl_->cols[i]);
    }
    if (impl_->chip) gpiod_chip_close(impl_->chip);
    delete impl_;
}

void Keypad::setRow(int r, bool high) { gpiod_line_set_value(impl_->rows[r], high ? 1 : 0); }
bool Keypad::colLow(int c) { return gpiod_line_get_value(impl_->cols[c]) == 0; }
#endif

bool Keypad::available() { return true; }

char Keypad::scanOnce() {
    char found = '\0';
    for (int r = 0; r < 4 && !found; ++r) {
        setRow(r, false);
        std::this_thread::sleep_for(std::chrono::microseconds(50));  // let the line settle
        for (int c = 0; c < 4; ++c)
            if (colLow(c)) { found = KEYMAP[r][c]; break; }
        setRow(r, true);
    }
    return found;
}

char Keypad::waitKey(int timeoutMs) {
    using clock = std::chrono::steady_clock;
    auto deadline = clock::now() + std::chrono::milliseconds(timeoutMs);
    char candidate = '\0';
    int stable = 0;
    // 1) wait for all keys to be released (no repeats from a held key)
    int released = 0;
    while (released < DEBOUNCE_SCANS && clock::now() < deadline) {
        released = scanOnce() == '\0' ? released + 1 : 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(SCAN_INTERVAL_MS));
    }
    // 2) wait for a key that stays the same for DEBOUNCE_SCANS scans
    while (clock::now() < deadline) {
        char k = scanOnce();
        if (k != '\0' && k == candidate) {
            if (++stable >= DEBOUNCE_SCANS) return k;
        } else {
            candidate = k;
            stable = k ? 1 : 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(SCAN_INTERVAL_MS));
    }
    return '\0';
}

#else  // built without libgpiod
struct Keypad::Impl {};
Keypad::Keypad(const std::string&, std::array<unsigned, 4> rows, std::array<unsigned, 4> cols) : rows_(rows), cols_(cols) {
    throw std::runtime_error("this pi_agent was built without libgpiod; install libgpiod-dev and rebuild to use the keypad");
}
Keypad::~Keypad() {}
char Keypad::waitKey(int) { return '\0'; }
char Keypad::scanOnce() { return '\0'; }
void Keypad::setRow(int, bool) {}
bool Keypad::colLow(int) { return false; }
bool Keypad::available() { return false; }
#endif
