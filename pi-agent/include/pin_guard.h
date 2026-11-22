#pragma once
// PinGuard: the device's local PIN check.
//
//  - Only a salted SHA-256 hash of the PIN is stored (<data-dir>/pin.hash).
//  - The failure count lives on disk (<data-dir>/pin.failures) so a restart
//    does not reset it.
//  - The counter is incremented BEFORE the PIN is compared and reset only on
//    success, so killing the process mid-check cannot give a free attempt.
//  - 3 wrong attempts lock the device permanently.
//
// LIMITATION: in software, root (or anyone who can edit the data directory)
// can delete these files and reset everything. On the ATECC608A the PIN
// check and counter move into the chip's own protected slots and monotonic
// counter, which software cannot rewrite.
#include <string>

class PinGuard {
public:
    static constexpr int MAX_ATTEMPTS = 3;
    enum class Result { Ok, Wrong, Locked };

    explicit PinGuard(const std::string& dataDir);

    bool isSetUp() const;
    // PIN must be 4 to 12 digits. Returns false (with reason) if rejected.
    bool setup(const std::string& pin, std::string& reason);
    Result check(const std::string& pin);
    bool isLocked() const;
    int attemptsLeft() const;

    static bool wellFormed(const std::string& pin);

private:
    int readFailures() const;  // missing counter file with a PIN set = tampering = locked
    void writeFailures(int n) const;

    std::string hashPath_, failPath_;
};
