#pragma once
#include "openosc/measurement/dmm/function.hpp"
#include <cmath>
#include <cstdint>

namespace openosc::dmm {
// The DMM warning (GitHub #327) has separate thresholds for V DC and V AC. The editor,
// settings file and SCPI use the same limits in whole volts.
struct VoltageWarning {
    static constexpr uint8_t MinVolts = 10, MaxVolts = 250;
    // A warning on stays on down to this share of its threshold, so it does not flicker at the limit.
    static constexpr double Release = 0.95;
    bool enabled = true;
    uint8_t dcVolts = 60, acVolts = 30;
    bool valid() const {
        return dcVolts >= MinVolts && dcVolts <= MaxVolts && acVolts >= MinVolts && acVolts <= MaxVolts;
    }
    bool operator==(const VoltageWarning &b) const {
        return enabled == b.enabled && dcVolts == b.dcVolts && acVolts == b.acVolts;
    }
    bool operator!=(const VoltageWarning &b) const { return !(*this == b); }
    uint8_t threshold(Function function) const {
        if (function == Function::VoltageDc) return dcVolts;
        if (function == Function::VoltageAc) return acVolts;
        return 0;
    }
    // The reading as measured (the local REL apart: the probes carry the voltage, not its difference)
    // warns. Where the voltage on the V jack is unknown it warns too: OL in V and mV (above the range,
    // any value), the DMM's own HOLD in V and mV (packetHold: the packet repeats the frozen digits),
    // and the DMM's own REL in V (peerRelative: the packet holds only the difference). A reading
    // without a value (a blank or dashes, as in a range change) keeps the last answer.
    // wasOn: the last answer in this function (VoltageWarningState).
    bool warns(const Result &result, bool wasOn) const {
        const auto function = Functions::identify(result);
        if (!enabled || Functions::quantity(function) != Quantity::Voltage) return false;
        const auto volts = threshold(function);
        if (result.primary.status == DataStatus::Overload || result.packetHold || (volts && result.peerRelative)) return true;
        if (!result.primary.valid()) return wasOn;
        return volts && std::fabs(result.primary.si) >= (wasOn ? volts * Release : volts);
    }
};
// In one function, keep hysteresis when the threshold stays the same or is lowered. After a raise,
// use the new threshold at the next numeric reading. A missing value keeps the warning meanwhile.
class VoltageWarningState {
public:
    bool update(const VoltageWarning &settings, const Result &result) {
        const auto measured = Functions::identify(result);
        const auto threshold = settings.threshold(measured);
        const bool sameFunction = function_ == measured;
        const bool keep = on_ && sameFunction && (threshold <= threshold_ || !result.primary.valid());
        if (!sameFunction || result.primary.valid()) threshold_ = threshold;
        on_ = settings.warns(result, keep);
        function_ = measured;
        return on_;
    }

private:
    bool on_ = false;
    Function function_ = Function::Unknown;
    uint8_t threshold_ = 0;
};
} // namespace openosc::dmm
