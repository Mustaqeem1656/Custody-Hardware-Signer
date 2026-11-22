#include "pin_guard.h"
#include "hex.h"
#include "picosha2.h"

#include <cctype>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

static std::string randomSaltHex() {
    uint8_t salt[16];
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0 || read(fd, salt, sizeof(salt)) != static_cast<ssize_t>(sizeof(salt))) {
        if (fd >= 0) close(fd);
        throw std::runtime_error("cannot read /dev/urandom for PIN salt");
    }
    close(fd);
    return hexutil::encode(salt, sizeof(salt));
}

static std::string hashPin(const std::string& saltHex, const std::string& pin) {
    return picosha2::hash256_hex_string(saltHex + ":" + pin);
}

// Compares without exiting early, so timing does not reveal how many characters matched.
static bool constantTimeEqual(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

PinGuard::PinGuard(const std::string& dataDir)
    : hashPath_(dataDir + "/pin.hash"), failPath_(dataDir + "/pin.failures") {}

bool PinGuard::wellFormed(const std::string& pin) {
    if (pin.size() < 4 || pin.size() > 12) return false;
    for (unsigned char c : pin)
        if (!std::isdigit(c)) return false;
    return true;
}

bool PinGuard::isSetUp() const { return std::ifstream(hashPath_).good(); }

bool PinGuard::setup(const std::string& pin, std::string& reason) {
    if (!wellFormed(pin)) {
        reason = "PIN must be 4 to 12 digits";
        return false;
    }
    const std::string salt = randomSaltHex();
    {
        std::ofstream out(hashPath_, std::ios::trunc);
        if (!out) throw std::runtime_error("cannot write " + hashPath_);
        out << salt << " " << hashPin(salt, pin) << "\n";
    }
    chmod(hashPath_.c_str(), 0600);
    writeFailures(0);
    return true;
}

int PinGuard::readFailures() const {
    std::ifstream in(failPath_);
    int n;
    if (!(in >> n)) return MAX_ATTEMPTS;  // missing or unreadable counter: fail closed
    return n;
}

void PinGuard::writeFailures(int n) const {
    std::ofstream out(failPath_, std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + failPath_);
    out << n << "\n";
    out.flush();
}

bool PinGuard::isLocked() const { return readFailures() >= MAX_ATTEMPTS; }

int PinGuard::attemptsLeft() const {
    int left = MAX_ATTEMPTS - readFailures();
    return left < 0 ? 0 : left;
}

PinGuard::Result PinGuard::check(const std::string& pin) {
    int failures = readFailures();
    if (failures >= MAX_ATTEMPTS) return Result::Locked;

    // Count the attempt first; undo only if it turns out to be correct.
    writeFailures(failures + 1);

    std::ifstream in(hashPath_);
    std::string salt, stored;
    if (!(in >> salt >> stored)) return Result::Locked;  // hash file damaged: fail closed

    if (constantTimeEqual(hashPin(salt, pin), stored)) {
        writeFailures(0);
        return Result::Ok;
    }
    return failures + 1 >= MAX_ATTEMPTS ? Result::Locked : Result::Wrong;
}
