// servo_test: interactive tool to move one servo by pulse width (Stage 2 calibration).
//
// Usage on the Pi:   servo_test pan     (GPIO12, PWM channel 0)
//                    servo_test tilt    (GPIO13, PWM channel 1)
// Then type a pulse width in microseconds (e.g. 1400) and press Enter; "q" quits.
// It starts at 1500 us (the servo's centre) and refuses anything outside 500..2500 us.
// Calibration is done in microseconds, not angles (D-027).

#include "pwm_channel.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string>

namespace {

constexpr int kCentreUs = 1500;
constexpr int kMinUs = 500;   // widest pulse range any SG90 accepts;
constexpr int kMaxUs = 2500;  // the real limits are found with this tool

// Ctrl+C would normally kill the program at once, and then the PwmChannel
// destructor would never run (the PWM would stay enabled). With this empty handler
// (installed without SA_RESTART) Ctrl+C only interrupts the blocking read of
// std::cin, the loop ends normally, and the destructor disables the channel.
void onSignal(int) {}

void installSignalHandlers()
{
    struct sigaction action {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;  // no SA_RESTART: the interrupted read returns with an error
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}

// Turns "1400" into 1400. Returns false for anything that isn't a whole number.
bool parsePulse(const std::string& text, int& pulse_us)
{
    try {
        std::size_t used = 0;
        pulse_us = std::stoi(text, &used);
        return used == text.size();  // reject "1400abc"
    } catch (const std::exception&) {
        return false;  // not a number at all, or too large for an int
    }
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 2 || (std::string(argv[1]) != "pan" && std::string(argv[1]) != "tilt")) {
        std::cerr << "usage: " << argv[0] << " pan|tilt\n";
        return 2;
    }
    const std::string axis = argv[1];
    const int channel = (axis == "pan") ? 0 : 1;

    installSignalHandlers();

    try {
        PwmChannel pwm(channel);  // setup: find chip, export, period, enable (D-029)

        int pulse_us = kCentreUs;
        if (!pwm.setPulseUs(pulse_us)) {
            std::cerr << "failed to write the first pulse\n";
            return 1;
        }
        std::cout << axis << " (PWM channel " << channel << "): " << pulse_us << " us\n"
                  << "Type a pulse in us (" << kMinUs << ".." << kMaxUs << "), or q to quit.\n";

        std::string line;
        while (true) {
            std::cout << "> " << std::flush;
            if (!std::getline(std::cin, line)) {
                break;  // Ctrl+C, Ctrl+D or SIGTERM
            }
            if (line == "q") {
                break;
            }
            int requested = 0;
            if (!parsePulse(line, requested)) {
                std::cout << "not a number: '" << line << "'\n";
                continue;
            }
            if (requested < kMinUs || requested > kMaxUs) {
                std::cout << "refused: " << requested << " us is outside " << kMinUs << ".."
                          << kMaxUs << "\n";
                continue;
            }
            if (!pwm.setPulseUs(requested)) {
                std::cout << "write failed\n";
                continue;
            }
            pulse_us = requested;
            std::cout << axis << ": " << pulse_us << " us\n";
        }

        std::cout << "\nlast pulse: " << pulse_us << " us. Disabling PWM.\n";
    } catch (const std::exception& e) {  // setup failed, e.g. no PWM chip or export error
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;  // the PwmChannel destructor has already run here (end of the try block)
}
