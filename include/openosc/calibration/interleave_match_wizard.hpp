#pragma once
#include "openosc/acquisition/frame.hpp"
#include <array>

namespace openosc::calibration {
class InterleaveMatchWizard {
public:
    enum class Step : uint8_t { Reference, Measuring, Review, Failed };
    enum class Issue : uint8_t { None, NoFrame, WrongFrequency, Level, Impure, Fit, Validation };
    // Reference tones 2, 12 and 24 MHz. The last one also checks the fitted filter automatically.
    static constexpr unsigned Count = 3;
    static constexpr uint32_t Points = 4096, SettleMs = 100, TimeoutMs = 3000;
    // Fresh frames one Measure tone may refuse as impure before it reports Issue::Impure.
    static constexpr unsigned PurityFrames = 5;

    void begin(uint32_t clockHz, const scope::FrameMetadata &metadata);
    bool sameSetup(const scope::FrameMetadata &metadata) const;
    // Driver: after Measure tone, once settled(), pass the newest scope frame to take() while fresh()
    // and call noFrame() once expired(). The frames come from the running acquisition; the wizard
    // never restarts it. An impure frame keeps the tone measuring until PurityFrames frames were
    // refused or the time runs out; any other refusal ends the attempt at once.
    void startTone(uint32_t now, uint64_t instrumentTimeUs);
    // The time ran out: Issue::Impure if a frame was refused as impure, otherwise Issue::NoFrame.
    void noFrame();
    // Ignores a frame that is not fresh(), invalid or from another setup.
    void take(const scope::FrameView &frame);
    bool settled(uint32_t now) const { return uint32_t(now - at_) >= SettleMs; }
    bool expired(uint32_t now) const { return uint32_t(now - at_) >= TimeoutMs; }
    // Captured after the settling time and before the timeout, and not the frame analysed last.
    // A frame captured after the timeout is left unanalysed.
    bool fresh(const scope::FrameMetadata &metadata) const;
    Step step() const { return step_; }
    Issue issue() const { return issue_; }
    unsigned index() const { return index_; }
    // The next reference tone, or 0 once all Count tones are measured.
    unsigned frequencyMHz() const;
    // RMS residual over its limit for the even (ADC B) and odd (ADC A) points of the last frame this
    // Measure tone refused as impure; above 1 for a refused lane. Zero until a frame is refused.
    const std::array<float, 2> &purityRatios() const { return purity_; }
    uint32_t clockHz() const { return clockHz_; }
    const Rational &rate() const { return rate_; }
    const scope::ChannelMetadata &channel() const { return channel_; }
    const scope::InterleaveMatch &filter() const { return filter_; }

private:
    bool fit();
    bool fitsTones() const;
    void refuseImpure(float even, float odd);
    // A tone's ADC A/B phasor ratio and the smallest interleave image its fit can resolve.
    struct Ratio { float omega, real, imag, floor; };
    Ratio tones_[Count]{};
    scope::InterleaveMatch filter_;
    scope::ChannelMetadata channel_;
    Rational rate_;
    std::array<float, 2> purity_{};
    uint64_t afterUs_ = 0, deadlineUs_ = 0, lastUs_ = 0;
    uint32_t clockHz_ = 0, at_ = 0, lastSequence_ = 0;
    unsigned index_ = 0, impure_ = 0;
    bool analysed_ = false;
    Step step_ = Step::Reference;
    Issue issue_ = Issue::None;
    void retry(Issue issue) { step_ = Step::Reference; issue_ = issue; }
    void fail(Issue issue) { step_ = Step::Failed; issue_ = issue; }
};
} // namespace openosc::calibration
