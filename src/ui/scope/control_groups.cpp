#include "openosc/ui/scope/controls.hpp"
#include "openosc/i18n/text.hpp"

namespace openosc::plot {
namespace {
constexpr unsigned rows[][14] = {
    {Controls::View, Controls::Channel, Controls::Zoom, Controls::Pan, Controls::CenterTrigger, Controls::Visible,
     Controls::Invert, Controls::Gain, Controls::Position, Controls::GridStyle, Controls::GridBrightness, Controls::SquareGrid, Controls::MathTrace, Controls::MathCoupling},
    {Controls::SampleReduction, Controls::TraceInterpolation, Controls::TraceStyle, Controls::Average,
     Controls::PeakHold, Controls::Glow},
    {Controls::Channel, Controls::TimeCursors, Controls::VoltageCursors, Controls::CursorAX,
     Controls::CursorBX, Controls::CursorAY, Controls::CursorBY},
    {Controls::Persistence, Controls::Reference, Controls::Clear},
    {Controls::FftSource, Controls::FftWindow, Controls::FftScale, Controls::FftDc, Controls::FftFullRate,
     Controls::FftAverages, Controls::FftThd},
    {Controls::CounterSource, Controls::CounterAverage, Controls::CounterDecimals, Controls::CounterPpm, Controls::CounterEstimate,
     Controls::CounterTimed}
};
constexpr unsigned counts[] = {14, 6, 7, 3, 7, 6};
constexpr TextId names[] = {TextId::ControlsView, TextId::ControlsRendering, TextId::AnalyzeCursors, TextId::ControlsHistory,
                            TextId::ControlsFft, TextId::ControlsCounter};
}
TextId Controls::groupId(unsigned g) { return g < unsigned(Group::Count) ? names[g] : TextId::Count; }
const char *Controls::groupName(unsigned g) { return tr(groupId(g)); }
const char *Controls::section() const { return groupName(unsigned(group)); }
unsigned Controls::count() const { return counts[unsigned(group)]; }
unsigned Controls::row(unsigned index) const { return index < count() ? rows[unsigned(group)][index] : unsigned(Section); }
unsigned Controls::index(unsigned selected) const {
    for (unsigned i=0; i<count(); ++i) if (row(i)==selected) return i;
    return 0;
}
void Controls::open(unsigned selected) {
    if (selected==Section) return;
    listing = false;
    for (unsigned g=0; g<unsigned(Group::Count); ++g)
        for (unsigned i=0; i<counts[g]; ++i) if (rows[g][i]==selected) { group=Group(g); return; }
}
} // namespace openosc::plot
