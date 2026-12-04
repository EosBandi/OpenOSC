#include "openosc/ui/editors/gain_progress.hpp"
#include "openosc/i18n/text.hpp"
#include "openosc/i18n/utf8.hpp"
#include "openosc/ui/scope/format.hpp"
#include "openosc/acquisition/ranges.hpp"
#include "openosc/data/decimal.hpp"
#include <cmath>
#include <cstdio>

namespace openosc::ui {
namespace {
using Step = calibration::GainCalibration::Step;
void codes(double value, char *output, size_t capacity) {
    char number[16];
    Decimal::fixed(value, 2, number, sizeof number);
    i18n::format<TextId::AdcCodes>(output, capacity, number);
}
// The reference as entered (whole millivolts, CalibrationDraft).
int32_t millivolts(double volts) { return int32_t(std::lround(volts * 1000)); }
void factor(double value, char *output, size_t capacity) {
    char number[16];
    Decimal::fixed(value, 4, number, sizeof number);
    std::snprintf(output, capacity, "x%s", number);
}
}
GainProgress::GainProgress(const calibration::GainCalibration &gain) : gain_(gain) {
    char volts[20];
    plot::Format::exactMillivolts(millivolts(gain.referenceVolts()), volts, sizeof volts);
    if (gain.step() == Step::AwaitReference)
        i18n::format<TextId::GainApplyToTip>(notice_, sizeof notice_, volts, i18n::Integer(long(gain.channel() + 1)));
    else utf8::copy(notice_, sizeof notice_, gain.requirement());
}
unsigned GainProgress::count() const {
    return gain_.step() == Step::Ground || gain_.step() == Step::Reference ? 4 : 5;
}
GainProgress::Action GainProgress::action(unsigned row) const {
    if (count() == 5 && row == 3) return gain_.step() == Step::Review ? Action::Save : Action::Proceed;
    return row == count() - 1 ? Action::Cancel : Action::None;
}
unsigned GainProgress::defaultRow() const { return 3; }
void GainProgress::name(unsigned row, char *output, size_t capacity) const {
    using T = TextId;
    static constexpr T Measuring[] = {T::GainCell, T::GainStep, T::GainReferenceVoltage, T::Cancel};
    static constexpr T Retry[] = {T::GainCell, T::GainInput, T::GainReferenceVoltage, T::GainRetryGroundRow, T::Cancel};
    static constexpr T Waiting[] = {T::GainCell, T::GainGround, T::GainReferenceVoltage, T::GainReferenceApplied, T::Cancel};
    static constexpr T Review[] = {T::GainMeasuredSpan, T::GainReferenceVoltage, T::GainCorrection, T::SettingsSave, T::Cancel};
    const auto *names = Measuring;
    switch (gain_.step()) {
    case Step::RetryGround: names = Retry; break;
    case Step::AwaitReference: names = Waiting; break;
    case Step::Review: names = Review; break;
    case Step::Ground: case Step::Reference: break;
    }
    i18n::copy(output, capacity, row < count() ? names[row] : T::Count);
}
void GainProgress::value(unsigned row, char *output, size_t capacity) const {
    if (capacity) *output = 0;
    if (action(row) != Action::None) return;
    char text[24];
    const auto step = gain_.step();
    if (step == Step::Review) {
        if (row == 0) codes(gain_.span(), output, capacity);
        else if (row == 1) plot::Format::exactMillivolts(millivolts(gain_.referenceVolts()), output, capacity);
        else {
            char was[16];
            factor(gain_.proposed(), text, sizeof text); factor(gain_.inForce(), was, sizeof was);
            i18n::format<TextId::GainNow>(output, capacity, text, was);
        }
        return;
    }
    if (row == 0) {
        plot::Format::quantity(scope::VoltageRanges::millivolts(gain_.range()) / 1000.0, "V/div", text, sizeof text);
        std::snprintf(output, capacity, "CH%u %s", gain_.channel() + 1, text);
    } else if (row == 1) {
        if (step == Step::AwaitReference) codes(gain_.groundCode(), output, capacity);
        else if (step == Step::RetryGround) {
            const auto failure = gain_.failure();
            i18n::copy(output, capacity, failure == calibration::GainCalibration::Failure::Saturated ? TextId::GainAtLimit :
                       failure == calibration::GainCalibration::Failure::Unstable ? TextId::GainUnstable : TextId::GainOutsideZero);
        } else i18n::format<TextId::GainPhasePercent>(output, capacity, tr(step == Step::Ground ? TextId::GainGround : TextId::GainReferenceVoltage),
                                                      i18n::Integer(long(gain_.percent())));
    } else if (row == 2) plot::Format::exactMillivolts(millivolts(gain_.referenceVolts()), output, capacity);
}
} // namespace openosc::ui
