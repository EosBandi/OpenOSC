#pragma once
#include "openosc/data/status.hpp"
#include "openosc/measurement/dmm/function.hpp"
#include <cstdint>

namespace openosc {
// The DMM function pop-up (GitHub #395): after a local F1-F4 press the controller accepted, the function
// the DMM then reports, shown once. Nothing is shown for a refused press (never armed), a report that is
// the function the press started from, a packet from before the press, a command that failed or was
// superseded (any other accepted DMM command, a chip restart or reselect: cancel()), or a DMM screen the
// user left meanwhile (cancel()). A group key only confirms that its pair left the UART, and the DMM may
// keep reporting the old function for a while: the pop-up waits for a settled report of another function
// until DeadlineMs and then gives up silently. Presses in quick succession keep the first press's origin,
// so a burst that ends where it started shows nothing.
class MeterFunctionPopup {
public:
    // A reported function as the DMM screen tells it apart: AC V.F.C. (ZT706S F1) is V AC marked VFC.
    struct Mode {
        dmm::Function function = dmm::Function::Unknown;
        bool vfc = false;
        bool operator==(const Mode &o) const { return function == o.function && vfc == o.vfc; }
        bool operator!=(const Mode &o) const { return !(*this == o); }
    };
    static constexpr uint32_t DeadlineMs = dmm::FunctionSelector::DeadlineMs;
    // An accepted local press: `origin` is the function reported before it, `sequence` the latest packet's.
    void arm(Mode origin, uint32_t sequence, uint32_t now) {
        if (!armed_) origin_ = origin;
        sequence_ = sequence;
        deadline_ = now + DeadlineMs;
        armed_ = true;
    }
    void cancel() { armed_ = false; }
    bool armed() const { return armed_; }
    // Each service pass while armed: `selection` the last function command's status, `pending` whether
    // that command still awaits a packet after it (DataAccess::dmmFunctionPending), `reported` and
    // `sequence` the latest packet. True once, when that report is the one to show (then disarmed).
    bool confirm(DataStatus selection, bool pending, Mode reported, uint32_t sequence, uint32_t now) {
        if (!armed_) return false;
        if (int32_t(now - deadline_) >= 0 || (selection != DataStatus::Busy && selection != DataStatus::Ok)) {
            armed_ = false; // Unconfirmed, failed or cancelled: its own notice (if any) says so.
            return false;
        }
        if (selection != DataStatus::Ok || pending || sequence == sequence_ ||
            reported.function == dmm::Function::Unknown || reported == origin_) return false;
        armed_ = false;
        return true;
    }

private:
    Mode origin_;
    uint32_t sequence_ = 0, deadline_ = 0;
    bool armed_ = false;
};
} // namespace openosc
