#pragma once
#include <cstdint>
#include "openosc/platform/input.hpp"

namespace openosc {
// Slows the arrow auto-repeat on the scope Scale card (V/div, time/div) to about two steps per second.
// A fresh press always passes and restarts the delay of its own arrow. A repeat passes once at least
// PeriodMs have passed since that arrow's last step; the first repeat seen for an arrow (no step since
// construction or reset, e.g. the card switched with the arrow held) passes at once. A late call gives
// one step, never a burst. Times are compared as unsigned differences, so the millisecond wrap is safe.
class ScopeScaleRepeat {
public:
    static constexpr uint32_t PeriodMs = 500;
    static constexpr uint32_t Arrows = Keypad::Up | Keypad::Down | Keypad::Left | Keypad::Right;

    // Keypad masks: the arrows of `pressed` plus the arrows of `repeated` due now. Other keys are ignored.
    uint32_t filter(uint32_t pressed, uint32_t repeated, uint32_t now) {
        uint32_t result = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const uint32_t bit = uint32_t(Keypad::Up) << i;
            const uint8_t flag = uint8_t(1U << i);
            const bool step = (pressed & bit) ||
                ((repeated & bit) && (!(stepped_ & flag) || now - lastStep_[i] >= PeriodMs));
            if (!step) continue;
            result |= bit;
            lastStep_[i] = now;
            stepped_ |= flag;
        }
        return result;
    }
    // Forget all arrows: the next repeat of each passes at once.
    void reset() { stepped_ = 0; }

private:
    static_assert(Keypad::Down == Keypad::Up << 1 && Keypad::Left == Keypad::Up << 2 && Keypad::Right == Keypad::Up << 3,
                  "the arrows are four consecutive Keypad bits");
    uint32_t lastStep_[4] = {};
    uint8_t stepped_ = 0;
};
}
