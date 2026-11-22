#pragma once
// PinInput: where the owner's decisions come from.
//   TerminalPinInput - keyboard in the agent's terminal (development)
//   KeypadPinInput   - 4x4 matrix keypad on the Pi's GPIO (device)
// The signing flow only talks to this interface, so it works the same with
// or without the hardware.
#include <functional>
#include <string>

enum class Approval { Approve, Reject, Timeout };

struct PinRead {
    enum class Kind { Entered, Cancelled, Timeout } kind;
    std::string pin;
};

class PinInput {
public:
    virtual ~PinInput() = default;
    // Waits for approve (A) or reject (D) after the order has been displayed.
    virtual Approval awaitApproval(int timeoutSec) = 0;
    // Reads a PIN. onLength(n) is called as digits are typed so the display
    // can show one '*' per digit.
    virtual PinRead readPin(int timeoutSec, const std::function<void(size_t)>& onLength) = 0;
    virtual std::string name() const = 0;
};
