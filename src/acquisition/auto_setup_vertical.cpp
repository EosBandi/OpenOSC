#include "openosc/acquisition/auto_setup.hpp"
#include <algorithm>
#include <cmath>

namespace openosc::scope {
namespace {
// The analog offset (CalibrationData::transfer): position 0..160 puts 0 V on that screen line, 20
// lines a division about the centre at the displayed V/div, so it can centre a level that lies up
// to 4 divisions from 0 V. The ADC's window stays about the screen centre.
constexpr int CentrePosition = 80, LinesPerDivision = 20, OffsetDivisions = 4;
// Ignore small position changes caused by noisy extrema.
constexpr int PositionTolerance = 4;
constexpr int ClippingCode = 125;

unsigned fixedOffsetRange(const ChannelMetadata &channel, unsigned range, unsigned minimumRange, int position,
                          uint8_t verticalDivisions, double low, double high) {
    const double offset = double(position - CentrePosition) / LinesPerDivision;
    const double halfHeight = verticalDivisions / 2.0;
    const double bottom = offset - halfHeight, top = offset + halfHeight;
    const double millivoltsPerCode = channel.voltsPerCode * 1000;
    const double divisionsPerCode = millivoltsPerCode / VoltageRanges::millivolts(range);
    constexpr int TargetCode = 120;
    const auto insideAdc = [&](double division, int codeLimit, double uncertainty) {
        const double millivolts = divisionsPerCode * division;
        return low - uncertainty >= (-codeLimit - channel.zeroCode) * millivolts &&
               high + uncertainty <= (codeLimit - channel.zeroCode) * millivolts;
    };
    if (bottom >= 0 || top <= 0) {
        // When zero is at or beyond the plot edge, try each ADC-safe range against the
        // actual visible interval. A finer scale may bring more of the trace into view.
        unsigned next = range;
        double best = 0;
        const double lowBound = low - millivoltsPerCode, highBound = high + millivoltsPerCode;
        const auto visibleSpan = [&](double division) {
            return std::min(highBound, top * division) - std::max(lowBound, bottom * division);
        };
        for (unsigned candidate = minimumRange; candidate < VoltageRanges::Count; ++candidate) {
            const double division = VoltageRanges::millivolts(candidate);
            if (candidate != range && !insideAdc(division, TargetCode, millivoltsPerCode)) continue;
            const double visible = visibleSpan(division);
            // Only go coarser when the extra visible span exceeds the resolution of both ranges.
            const double resolution = std::max(millivoltsPerCode, divisionsPerCode * division);
            if (visible > (best > 0 ? best + resolution : 0)) { best = visible; next = candidate; }
        }
        if (best > 0) {
            // Each range quantizes both endpoints. Keep the finer range when a coarser
            // one would gain only the combined uncertainty in those measurements.
            const double uncertainty = 2 * (millivoltsPerCode + divisionsPerCode * VoltageRanges::millivolts(next));
            if (next > range && visibleSpan(VoltageRanges::millivolts(range)) + uncertainty >= best) return range;
            return next;
        }
    }
    // Allow a small excursion across an edge so a slight crossing of zero still uses the plot.
    const double above = std::max(.25, top), below = std::max(.25, -bottom);
    const auto fits = [&](unsigned candidate, double fraction, int codeLimit, double uncertainty) {
        const double division = VoltageRanges::millivolts(candidate);
        return high + uncertainty <= above * fraction * division && low - uncertainty >= -below * fraction * division &&
               insideAdc(division, codeLimit, uncertainty);
    };
    unsigned next = minimumRange;
    // Leave room for quantization and ADC gain differences when trying a finer range.
    while (next + 1 < VoltageRanges::Count && !fits(next, .75, TargetCode, millivoltsPerCode)) ++next;
    if (next > range && fits(range, .875, ClippingCode, 0)) return range;
    return next;
}
} // namespace

bool AutoSetup::vertical(const FrameView &frame,SignalSummary (&summaries)[2],uint8_t &usable) {
    bool change=false;
    uint8_t clipped=0;
    const double height = verticalDivisions_ / 8.0;
    const double targetLimit = 3 * height, settleLimit = 3.5 * height;
    const auto rangeFor = [targetLimit](double peakMillivolts) {
        unsigned next = 0;
        while (next + 1 < VoltageRanges::Count && VoltageRanges::millivolts(next) < peakMillivolts / targetLimit) ++next;
        return next;
    };
    for (unsigned c=0;c<2;++c) {
        if (!trial_.frontend.enabled[c]) continue;
        const auto &channel=frame.metadata().channels[c];
        auto &range=trial_.frontend.range[c];
        auto &position=trial_.frontend.position[c];
        const auto s=summaries[c]=Analyzer::summarize(frame,Channel(c),false); // Extrema: the edges come later, on the band.
        if (!s.valid) continue;
        // A shorter trial follows the trigger source's period. A slower signal
        // on the other channel may show just one plateau, so keep its survey range.
        const bool adjust = c == channel_ || trial_.timebaseNs >= SurveyTimebaseNs;
        if (s.minimum<=-ClippingCode || s.maximum>=ClippingCode) {
            if (adjust && range+1<VoltageRanges::Count) {
                ++range;
                // A different range may have a different calibrated ADC zero. With a fixed
                // position, don't retry a finer range whose capture already clipped.
                if (keepOffset_) minimumRange_[c] = range;
                change=true;
            } else clipped|=1U<<c;
            continue;
        }
        const double peak=std::max(std::abs(s.minimum-channel.zeroCode),std::abs(s.maximum-channel.zeroCode));
        if (s.maximum-s.minimum<4 && peak<4) {
            // Below 4 codes the signal is under 4 codes' worth: go straight to the range that would
            // show that much within the display's target height, not one step.
            if (adjust && range > minimumRange_[c]) {
                range = std::clamp(rangeFor(4*channel.voltsPerCode*1000), unsigned(minimumRange_[c]), range-1);
                change = true;
            }
            continue;
        }
        usable|=1U<<c;
        if (!adjust) continue;
        // Volts at the input, whatever position the record was taken at: AC and DC coupling of
        // the same peak-to-peak signal measure the same span. A jump uses the upper bound at this
        // record's resolution. Near a boundary, confirm the finer range with another capture.
        const double millivoltsPerCode=channel.voltsPerCode*1000;
        const double low=(s.minimum-channel.zeroCode)*millivoltsPerCode, high=(s.maximum-channel.zeroCode)*millivoltsPerCode;
        if (keepOffset_) {
            const unsigned next = fixedOffsetRange(channel, range, minimumRange_[c], position, verticalDivisions_, low, high);
            if (next != range) { range = next; change = true; }
            continue;
        }
        const double span=high-low, middle=(high+low)/2;
        const double zeroExtent=peak*millivoltsPerCode, centredExtent=span/2;
        // The offset can bring a signal into view even when its midpoint cannot reach the centre.
        // Include the residual offset at the end of the adjustment in the required headroom.
        // With residual offset, approach a finer range with more margin so quantization does not
        // undo the next trial. When the offset fits completely, rangeOf handles the span.
        unsigned reach=0;
        while (reach+1<VoltageRanges::Count) {
            const double division=VoltageRanges::millivolts(reach);
            const double residual=std::max(0.0, std::abs(middle)-OffsetDivisions*division);
            const double limit=reach<range ? targetLimit : settleLimit;
            if (residual==0 || centredExtent+residual<=limit*division) break;
            ++reach;
        }
        const auto rangeOf=[&](double extent, unsigned least) {
            const unsigned bound=std::max(rangeFor(extent+millivoltsPerCode),least);
            return bound==range ? std::max(rangeFor(std::max(extent-millivoltsPerCode,0.0)),least) : bound;
        };
        const unsigned centredRange=rangeOf(centredExtent,reach), zeroRange=rangeOf(zeroExtent,0);
        // Centre where that gives a finer range than about 0 V, but not a flat level (its span under
        // half a division there). Once centred, a quarter division and an equal range keep it, so
        // the choice does not alternate.
        const bool wasCentred=position!=CentrePosition;
        const bool level=span<(wasCentred ? .25 : .5)*VoltageRanges::millivolts(centredRange);
        const bool centre=!level && (wasCentred ? centredRange<=zeroRange : centredRange<zeroRange);
        const double extent=centre ? centredExtent : zeroExtent;
        // Hysteresis avoids alternating ranges because of one noisy ADC code: a finer range than the
        // target is kept while the extent stays within 3.5 of its 3 target divisions.
        const unsigned target=centre ? centredRange : zeroRange;
        const bool keep=target>range && (!centre || range>=reach) && extent<=settleLimit*VoltageRanges::millivolts(range);
        const unsigned next=keep ? unsigned(range) : target;
        const int line=centre ? std::clamp<int>(int(std::lround(CentrePosition+LinesPerDivision*middle/VoltageRanges::millivolts(next))),0,160)
                              : CentrePosition;
        if (next!=range || std::abs(line-position)>(centre ? PositionTolerance : 0)) { range=next; position=line; change=true; }
    }
    if (!change && clipped && !usable) state_=State::Clipped;
    return change;
}
} // namespace openosc::scope
