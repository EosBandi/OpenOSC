#include "openosc/application/controller.hpp"
#include "openosc/i18n/text.hpp"

namespace openosc {
void ApplicationController::startAuto(uint32_t now) {
    if (data_.scopeRecording()) {
        if (uiReady_) view_.notify(Tooltip::Unavailable, tr(TextId::MsgFinishWaveformSaveFirst), now);
        return;
    }
    autoWasHeld_ = data_.scopeHeld();
    // The frame on show stays where it is (no copy) for HOLD to return to; trials use their own area.
    if (!data_.retainScope()) {
        if (uiReady_) view_.notify(Tooltip::Unavailable, tr(TextId::MsgCannotRetainHoldFrameReleaseUsbWaveform),now);
        return;
    }
    autoCancelled_=false; autoStep_ = 0;
    data_.scopeTrials(true);
    data_.holdScope(false);
    const bool square = view_.waveform().options().usesSquareGrid();
    autoSetup_.begin(data_.scopeRequest(), selectedChannel_, now, plot::PlotFrame::verticalDivisions(square),
                     prefs_.scope.keys.keepOffset);
    if (!data_.configureScope(autoSetup_.request())) autoSetup_.fail();
    if (uiReady_) view_.notify(Tooltip::Progress, tr(TextId::MsgAutoSetup), now);
}
bool ApplicationController::restoreAuto() {
    if (autoWasHeld_) {
        if (!data_.restoreHeldScope(autoSetup_.original())) return false;
        // This release was only for the Auto trials. The same HOLD view stays open.
        if (heldViewActive_) heldViewRelease_ = data_.scopeHoldReleases();
        return true;
    }
    data_.releaseRetained(); // Running again: the record on show from before is not needed.
    return data_.configureScope(autoSetup_.original());
}
bool ApplicationController::cancelAuto(uint32_t now,bool hold) {
    if (!autoBusy()) return true;
    if (hold) autoWasHeld_=true;
    autoCancelled_=true; autoSetup_.fail();
    if (!restoreAuto()) {
        if (uiReady_) view_.notify(Tooltip::Critical, tr(TextId::MsgReleaseUsbWaveformToRestore),now);
        return false; // Keep the original request/record until its reader releases.
    }
    data_.releaseRetained(); autoSetup_.reset(); dataRefresh_ = true;
    if (uiReady_) view_.notify(Tooltip::Done, tr(TextId::MsgAutoCancelled), now);
    finishAutoStep(now); // A Scale arrow that cancelled it: its step, now that the restore succeeded.
    return true;
}
void ApplicationController::serviceAuto(uint32_t now) {
    using State = scope::AutoSetup::State;
    if (autoSetup_.state() == State::Idle) return;
    autoSetup_.tick(now);
    if (autoSetup_.active()) {
        scope::FrameLease frame;
        if (data_.acquireScope(frame)) {
            const auto counters=data_.scopeCounters();
            const bool change = autoSetup_.observe(frame.view(),now,&counters);
            frame.release();
            if (change && !data_.configureScope(autoSetup_.request())) autoSetup_.fail();
        }
    }
    if (autoSetup_.active()) return;
    auto result = autoSetup_.state();
    if (result == State::Complete) {
        data_.scopeTrials(false); // The found settings capture records again.
        if (!applyFound(autoSetup_.request(), now)) { data_.scopeTrials(true); autoSetup_.fail(); result = State::ApplyError; }
        else homeZoom(now, prefs_.scope.keys.keepZoom); // Successful Auto Setup centres the view.
    }
    if (result != State::Complete) {
        if (!restoreAuto()) return;
    }
    const char *message = autoCancelled_ ? tr(TextId::MsgAutoCancelled) : result == State::Complete ? tr(TextId::MsgAutoSetupComplete) : result == State::NoSignal ? tr(TextId::MsgAutoNoSignal) :
        result == State::Clipped ? tr(TextId::MsgAutoSignalOutsideRange) : result == State::Timeout ? tr(TextId::MsgAutoNoStableCaptureTimeout) :
        result == State::Uncalibrated ? tr(TextId::MsgAutoNeedsFactoryCalibration) : tr(TextId::MsgAutoCannotApplyAcquisition);
    // Done or cancelled; a signal Auto could not set up for; no calibration, or a setup not applied.
    const Tooltip kind = autoCancelled_ || result == State::Complete ? Tooltip::Done
        : result == State::NoSignal || result == State::Clipped || result == State::Timeout ? Tooltip::Advisory : Tooltip::Critical;
    if (uiReady_) view_.notify(kind, message, now);
    data_.releaseRetained(); autoSetup_.reset(); dataRefresh_ = true;
    finishAutoStep(now); // A Scale arrow that cancelled it: its step, now that the restore succeeded.
}
} // namespace openosc
