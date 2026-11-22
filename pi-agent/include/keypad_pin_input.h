#pragma once
// KeypadPinInput: approvals and PIN entry on the 4x4 keypad.
//   A = approve the displayed order      D = reject / cancel
//   0-9 = PIN digits   * = clear   # = confirm PIN
// The PIN never touches the laptop: it goes from the keypad straight to the
// Pi's GPIO pins and is checked on the device.
#include "keypad.h"
#include "pin_input.h"

#include <memory>

class KeypadPinInput : public PinInput {
public:
    explicit KeypadPinInput(std::unique_ptr<Keypad> keypad) : kp_(std::move(keypad)) {}
    Approval awaitApproval(int timeoutSec) override;
    PinRead readPin(int timeoutSec, const std::function<void(size_t)>& onLength) override;
    std::string name() const override { return "keypad"; }

private:
    std::unique_ptr<Keypad> kp_;
};
