#include "openosc/application/controller.hpp"
#include "openosc/i18n/text.hpp"
#if OPENOSC_BOARD == 703
#include "openosc/data/decimal.hpp"
#include "openosc/platform/input.hpp"
#include "openosc/platform/clocks.hpp"
#include <cstdio>

namespace openosc {
namespace {
using Wizard = calibration::InterleaveMatchWizard;
using Step = Wizard::Step;
using Issue = Wizard::Issue;

uint32_t coreHz() {
    const auto mode = ClockControl::activeMode();
    return mode < RunModeCount ? RunModes[mode].coreHz : 0;
}
const char *error(Issue issue) {
    switch (issue) {
    case Issue::NoFrame: return tr(TextId::MsgNoFreshCaptureRetry);
    case Issue::WrongFrequency: return tr(TextId::MsgCheckGeneratorFrequency);
    case Issue::Level: return tr(TextId::MsgCheckSineLevelAndFrequency);
    case Issue::Impure: return tr(TextId::MsgNeedACleanSineCheckSignal);
    case Issue::Fit: return tr(TextId::MsgFitExceedsCalibrationLimits);
    case Issue::Validation: return tr(TextId::MsgProfileFailedTheToneChecks);
    default: return nullptr;
    }
}
const char *readiness(DataStatus status) {
    if (status == DataStatus::Uncalibrated) return tr(TextId::MsgCalibrateInterleaveOffsetFirst);
    if (status == DataStatus::InvalidArgument) return tr(TextId::MsgUseCh1InterleaveAutoAnd1025);
    if (status == DataStatus::Overload) return tr(TextId::MsgReduceSineLevelOrChangeCh1Scale);
    return tr(TextId::MsgEnableRunAndStopGenOtherOperations);
}
class MatchRows final : public ui::PropertyList {
public:
    enum Row : unsigned { CaptureRate, Progress, Reference, Primary, Cancel, Count };
    explicit MatchRows(const Wizard &wizard) : wizard_(wizard) {}
    const char *title() const override { return tr(TextId::SettingsInterleaveGainAndTiming); }
    const char *notice() const override {
        if (const auto *reason = error(wizard_.issue())) return reason;
        if (wizard_.step() == Step::Reference) return tr(TextId::MsgApplyTheRequestedSineToCh1);
        if (wizard_.step() == Step::Review) return tr(TextId::MsgRestartAfterSavingToApply);
        return nullptr;
    }
    unsigned count() const override { return Count; }
    ui::PropertyKind kind(unsigned row) const override {
        return row == Cancel || (row == Primary && (wizard_.step() == Step::Reference || wizard_.step() == Step::Review))
            ? ui::PropertyKind::Action : ui::PropertyKind::Info;
    }
    void name(unsigned row, char *out, size_t capacity) const override {
        const char *name = "";
        switch (row) {
        case CaptureRate:
            name = tr(wizard_.issue() == Issue::Impure ? TextId::MatchSineErrorLimit : TextId::MsgCaptureRate);
            break;
        case Progress: name = tr(wizard_.step() == Step::Review ? TextId::MatchCheckTones : TextId::SettingsProgress); break;
        case Reference: name = tr(wizard_.step() == Step::Review ? TextId::MatchMedianImprovement : TextId::MatchReferenceFrequency); break;
        case Primary:
            switch (wizard_.step()) {
            case Step::Reference: name = tr(TextId::MsgMeasureTone); break;
            case Step::Measuring: name = tr(TextId::Measuring); break;
            case Step::Review: name = tr(TextId::MsgSaveProfile); break;
            case Step::Failed: name = tr(TextId::MsgCalibrationFailed); break;
            }
            break;
        case Cancel: name = tr(TextId::Cancel); break;
        }
        std::snprintf(out, capacity, "%s", name);
    }
    void value(unsigned row, char *out, size_t capacity) const override {
        if (capacity) out[0] = 0;
        if (row == CaptureRate) {
            if (wizard_.issue() == Issue::Impure) {
                const auto &ratio = wizard_.purityRatios();
                char a[12], b[12];
                // ADC A is the odd lane, ADC B is the even lane.
                Decimal::fixed(ratio[1], 2, a, sizeof a);
                Decimal::fixed(ratio[0], 2, b, sizeof b);
                std::snprintf(out, capacity, "A %s×  B %s×", a, b);
            } else
                std::snprintf(out, capacity, "%u MS/s", unsigned(wizard_.rate().value() / 1e6));
        } else if (row == Progress) {
            if (wizard_.step() == Step::Review) i18n::format<TextId::MatchPassed>(out, capacity, i18n::Integer(long(Wizard::Verification)));
            else if (wizard_.frequencyMHz()) {
                const bool fit = wizard_.index() < Wizard::Training;
                const i18n::Integer step{long(fit ? wizard_.index() + 1 : wizard_.index() - Wizard::Training + 1)},
                                    steps(long(fit ? Wizard::Training : Wizard::Verification));
                if (fit) i18n::format<TextId::MatchFitStep>(out, capacity, step, steps);
                else i18n::format<TextId::MatchCheckStep>(out, capacity, step, steps);
            }
        } else if (row == Reference) {
            if (wizard_.step() == Step::Review) {
                char db[16];
                Decimal::fixed(wizard_.improvementDb(), 1, db, sizeof db);
                std::snprintf(out, capacity, "%s dB", db);
            } else if (wizard_.frequencyMHz())
                std::snprintf(out, capacity, "%u MHz", wizard_.frequencyMHz());
        }
    }
private:
    const Wizard &wizard_;
};
} // namespace

void ApplicationController::openInterleaveMatch(uint32_t now) {
    if (autoBusy() || state_.mode != MeasurementMode::Oscilloscope) {
        view_.notify(Tooltip::Unavailable, tr(TextId::MsgSelectScopeBeforeCalibration), now); return;
    }
    const auto ready = data_.interleaveMatchReady();
    if (ready != DataStatus::Ok) {
        view_.notify(ready == DataStatus::Uncalibrated || ready == DataStatus::IoError ? Tooltip::Critical : Tooltip::Unavailable,
                     ready == DataStatus::Uncalibrated && data_.scopeNominal() ? tr(TextId::MsgFactoryCalibrationRequired) : readiness(ready), now);
        return;
    }
    data_.interleaveMatchCalibrating(true);
    interleaveMatch_.begin(coreHz(), data_.scopeMetadata());
    state_.settingsOpen = false;
    openPanel(Panel::InterleaveMatch, MatchRows(interleaveMatch_), MatchRows::Primary);
}
void ApplicationController::showInterleaveMatch() {
    using Rows = MatchRows;
    const auto step = interleaveMatch_.step();
    navigator_.reset(step == Step::Measuring || step == Step::Failed ? Rows::Cancel : Rows::Primary);
    view_.properties(Rows(interleaveMatch_), navigator_);
}
void ApplicationController::finishInterleaveMatch(uint32_t now, Tooltip kind, const char *notice, bool returnToSettings) {
    data_.interleaveMatchCalibrating(false);
    panel_ = Panel::None;
    if (returnToSettings) {
        state_.settingsOpen = true;
        navigator_.reset(settingsMenu_.selected());
        showSettings();
    }
    if (notice) view_.notify(kind, notice, now);
}
void ApplicationController::interleaveMatchKeys(uint32_t keys, uint32_t now) {
    MatchRows rows(interleaveMatch_);
    using Outcome = ui::PropertyNavigator::Outcome;
    const auto action = (keys & Keypad::Mode) ? Outcome::Back : navigator_.keys(keys, rows);
    if (action == Outcome::Back || (action == Outcome::Activate && navigator_.row() == MatchRows::Cancel)) {
        finishInterleaveMatch(now, Tooltip::Done, tr(TextId::MsgInterleaveCalibrationCancelled)); return;
    }
    if (action == Outcome::Activate && navigator_.row() == MatchRows::Primary) {
        if (interleaveMatch_.step() == Step::Reference) {
            interleaveMatch_.startTone(now, data_.nowUs());
            showInterleaveMatch();
            return;
        }
        if (interleaveMatch_.step() == Step::Review) {
            const auto status = data_.saveInterleaveMatch(interleaveMatch_.clockHz(), interleaveMatch_.rate(),
                                                          interleaveMatch_.channel(), interleaveMatch_.filter());
            if (status == DataStatus::Ok) finishInterleaveMatch(now, Tooltip::Done, tr(TextId::MsgProfileSavedRestartToApply));
            else view_.notify(status == DataStatus::NoSpace ? Tooltip::Unavailable : Tooltip::Critical,
                              status == DataStatus::NoSpace ? tr(TextId::MsgAllFourProfileSlotsAreUsed) :
                              status == DataStatus::InvalidPacket ? tr(TextId::MsgProfileFileInvalid) :
                              tr(TextId::MsgCannotSaveProfileRetry), now);
            return;
        }
    }
    if (keys) view_.properties(rows, navigator_);
}
void ApplicationController::serviceInterleaveMatchUi(uint32_t now) {
    if (panel_ != Panel::InterleaveMatch) return;
    if (shutdown_ != Shutdown::None || recoveryPending_) { finishInterleaveMatch(now, Tooltip::Done, nullptr, false); return; }
    if (data_.interleaveMatchReady() != DataStatus::Ok ||
        !interleaveMatch_.sameSetup(coreHz(), data_.scopeMetadata())) {
        finishInterleaveMatch(now, Tooltip::Advisory, tr(TextId::MsgCaptureSettingsChangedStartAgain)); return;
    }
    if (interleaveMatch_.step() != Step::Measuring || !interleaveMatch_.settled(now)) return;
    if (interleaveMatch_.expired(now)) interleaveMatch_.noFrame();
    else {
        scope::FrameLease lease;
        if (data_.acquireScope(lease)) interleaveMatch_.take(lease.view());
    }
    if (interleaveMatch_.step() != Step::Measuring) showInterleaveMatch();
}
} // namespace openosc
#endif
