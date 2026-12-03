#pragma once
#include "openosc/measurement/dmm/function.hpp"
#include <cmath>
#include <cstdint>

namespace openosc::dmm {
// A dangerous voltage on the probes (GitHub #327): the DMM shows a high-voltage sign by its function
// sign (and its reading in the warning colour, MeterPreferences::voltageWarningColor). The thresholds are
// V DC's and V AC's (mV readings never reach one). The defaults are the usual meters' warning levels,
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
    // The reading as measured (the local REL apart: the probes carry the voltage, not its difference)
    // warns. Where the voltage on the V jack is unknown it warns too: OL in V and mV (above the range,
    // any value), and the DMM's own REL in V (peerRelative: the packet holds only the difference).
    // wasOn: the last answer in this function (VoltageWarningState).
    bool warns(const Result &result, bool wasOn) const {
        const auto function = Functions::identify(result);
        if (!enabled || Functions::quantity(function) != Quantity::Voltage) return false;
        if (result.primary.status == DataStatus::Overload) return true;
        if ((function != Function::VoltageDc && function != Function::VoltageAc) || !result.primary.valid()) return false;
        if (result.peerRelative) return true;
        const double threshold = function == Function::VoltageDc ? dcVolts : acVolts;
        return std::fabs(result.primary.si) >= (wasOn ? threshold * Release : threshold);
    }
};
// The warning over successive readings: a warning on holds down to the release share only within the
// function it was decided in (V DC's 58 V never keeps V AC's warning on).
struct VoltageWarningState {
    bool on = false;
    Function function = Function::Unknown;
    bool update(const VoltageWarning *settings, const Result &result) {
        const auto measured = Functions::identify(result);
        on = settings && settings->warns(result, on && function == measured);
        function = measured;
        return on;
    }
    void reset() { *this = {}; }
};
} // namespace openosc::dmm
