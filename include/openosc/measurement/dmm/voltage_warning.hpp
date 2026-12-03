#pragma once
#include "openosc/measurement/dmm/function.hpp"
#include <cmath>
#include <cstdint>

namespace openosc::dmm {
// A dangerous voltage on the probes (GitHub #327): the DMM shows a high-voltage sign by its function
// sign (and its reading in the warning colour, MeterPreferences::voltageWarningColor). V DC and V AC
// only (the mV functions never reach a threshold). The defaults are the usual meters' warning levels,
// under IEC 61010-1's hazardous live limits (33 V RMS, 70 V DC). Whole volts in a byte each: three
// bytes, so Preferences keeps its size. One validation for the editor, the settings file and SCPI.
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
    // The reading as measured (REL apart: the probes carry the voltage, not its difference) warns.
    // OL in a voltage function warns too: the voltage is above the range, its value unknown.
    // wasOn: the last answer for the reading shown before.
    bool warns(const Result &result, bool wasOn) const {
        const auto function = Functions::identify(result);
        if (!enabled || (function != Function::VoltageDc && function != Function::VoltageAc)) return false;
        if (result.primary.status == DataStatus::Overload) return true;
        if (!result.primary.valid()) return false;
        const double threshold = function == Function::VoltageDc ? dcVolts : acVolts;
        return std::fabs(result.primary.si) >= (wasOn ? threshold * Release : threshold);
    }
};
} // namespace openosc::dmm
