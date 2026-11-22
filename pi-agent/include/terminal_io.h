#pragma once
// TerminalPinInput + ConsoleDisplay: the development stand-ins for the keypad
// and OLED. Same interfaces, so the signing flow is identical.
#include "pin_input.h"
#include "status_display.h"

class TerminalPinInput : public PinInput {
public:
    Approval awaitApproval(int timeoutSec) override;
    PinRead readPin(int timeoutSec, const std::function<void(size_t)>& onLength) override;
    std::string name() const override { return "terminal"; }
};

class ConsoleDisplay : public StatusDisplay {
public:
    void show(const Screen& s) override;
    std::string name() const override { return "console"; }
};

// Reads one line from stdin with a timeout. Returns 1 = line read,
// 0 = timeout, -1 = end of input. Echo can be disabled for PINs.
int readLineTimeout(std::string& out, int timeoutSec, bool echo);
