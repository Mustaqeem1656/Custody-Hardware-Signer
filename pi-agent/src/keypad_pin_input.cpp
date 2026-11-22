#include "keypad_pin_input.h"

#include <chrono>

using clock_t_ = std::chrono::steady_clock;

static int msLeft(clock_t_::time_point deadline) {
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clock_t_::now()).count();
    return ms > 0 ? static_cast<int>(ms) : 0;
}

Approval KeypadPinInput::awaitApproval(int timeoutSec) {
    auto deadline = clock_t_::now() + std::chrono::seconds(timeoutSec);
    while (int left = msLeft(deadline)) {
        char k = kp_->waitKey(left);
        if (k == 'A') return Approval::Approve;
        if (k == 'D') return Approval::Reject;
        // any other key is ignored while reviewing
    }
    return Approval::Timeout;
}

PinRead KeypadPinInput::readPin(int timeoutSec, const std::function<void(size_t)>& onLength) {
    // The 60 s timeout restarts on every key press, so slow typing is fine
    // but walking away from the device rejects.
    std::string pin;
    onLength(0);
    while (true) {
        char k = kp_->waitKey(timeoutSec * 1000);
        if (k == '\0') return {PinRead::Kind::Timeout, ""};
        if (k >= '0' && k <= '9') {
            if (pin.size() < 12) pin += k;
        } else if (k == '*') {
            pin.clear();
        } else if (k == '#') {
            if (!pin.empty()) return {PinRead::Kind::Entered, pin};
        } else if (k == 'D') {
            return {PinRead::Kind::Cancelled, ""};
        }
        onLength(pin.size());
    }
}
