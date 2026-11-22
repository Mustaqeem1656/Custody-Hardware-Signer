#include "terminal_io.h"

#include <chrono>
#include <iostream>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

// Own line buffer on raw read(): std::getline's buffering would hide data from poll().
static std::string g_pending;

int readLineTimeout(std::string& out, int timeoutSec, bool echo) {
    termios old{};
    bool tty = isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &old) == 0;
    if (tty && !echo) {
        termios t = old;
        t.c_lflag &= ~ECHO;
        tcsetattr(STDIN_FILENO, TCSANOW, &t);
    }
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
    int rc = 0;
    while (true) {
        auto nl = g_pending.find('\n');
        if (nl != std::string::npos) {
            out = g_pending.substr(0, nl);
            g_pending.erase(0, nl + 1);
            if (!out.empty() && out.back() == '\r') out.pop_back();
            rc = 1;
            break;
        }
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { rc = 0; break; }
        pollfd p{STDIN_FILENO, POLLIN, 0};
        int pr = poll(&p, 1, static_cast<int>(left));
        if (pr == 0) { rc = 0; break; }
        if (pr < 0) continue;
        char buf[256];
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n <= 0) { rc = -1; break; }
        g_pending.append(buf, static_cast<size_t>(n));
    }
    if (tty && !echo) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
        std::cout << "\n";
    }
    return rc;
}

Approval TerminalPinInput::awaitApproval(int timeoutSec) {
    while (true) {
        std::cout << " Type a to approve or d to reject (" << timeoutSec << " s): " << std::flush;
        std::string line;
        int rc = readLineTimeout(line, timeoutSec, true);
        if (rc <= 0) {
            std::cout << "\n";
            return Approval::Timeout;
        }
        if (line == "a" || line == "A") return Approval::Approve;
        if (line == "d" || line == "D") return Approval::Reject;
        std::cout << " Please type a or d.\n";
    }
}

PinRead TerminalPinInput::readPin(int timeoutSec, const std::function<void(size_t)>& onLength) {
    std::cout << " PIN (hidden, Enter to confirm, empty to cancel): " << std::flush;
    std::string line;
    int rc = readLineTimeout(line, timeoutSec, false);
    if (rc <= 0) return {PinRead::Kind::Timeout, ""};
    if (line.empty()) return {PinRead::Kind::Cancelled, ""};
    onLength(line.size());
    return {PinRead::Kind::Entered, line};
}

void ConsoleDisplay::show(const Screen& s) {
    const std::string bar(StatusDisplay::COLS + 2, '-');
    std::cout << " +" << bar << "+\n | " << s.title << std::string(s.title.size() < COLS ? COLS - s.title.size() : 0, ' ')
              << " |\n +" << bar << "+\n";
    for (auto& l : s.lines)
        std::cout << " | " << l.substr(0, COLS) << std::string(l.size() < COLS ? COLS - l.size() : 0, ' ') << " |\n";
    std::cout << " +" << bar << "+\n" << std::flush;
}
