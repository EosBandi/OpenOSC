#include "openosc/application/controller.hpp"
#include "openosc/application/menu_rows.hpp"
#include "openosc/i18n/text.hpp"

namespace openosc {
void ApplicationController::scopeEditorKeys(uint32_t keys, uint32_t now) {
    ui::ScopeEditor &editor = panel_ == Panel::Channel ? static_cast<ui::ScopeEditor &>(channelEditor_) : acquisitionEditor_;
    if (fieldKeys(keys, editor, now) == FieldKey::Committed) commitScopeEditor(editor, now);
}
// A Channel/Acquisition editor's fields to the instrument (the panel's keys, CHAN<n>:CONT, ACQ:CONT):
// the edited request (a channel that is not the last one on, X-Y's two channels, a Single that resumes:
// applyEdited) and the view's inversion, brightness and density. Nothing restarts when only the edited
// channel (a selection) changed. False: refused (said), nothing changed.
bool ApplicationController::applyScopeEditor(const ui::ScopeEditor &editor, uint32_t now, const MenuRequest *remote) {
    const auto &before = view_.waveform().options();
    bool changedPlot = false;
    for (unsigned c = 0; c < 2; ++c) {
        const auto &a = before.channels[c], &b = editor.plot().channels[c];
        changedPlot |= a.invert != b.invert || a.brightness != b.brightness || a.grade != b.grade ||
                       a.gradeColor != b.gradeColor || a.densityDuration != b.densityDuration;
    }
    const bool changedRequest = !editor.request().same(data_.scopeRequest());
    if (remote && changedRequest && (!data_.scopeHeld() || data_.scopeSingleDone())) remote->releaseCapture();
    if (changedRequest && !applyEdited(editor.request(), now)) {
        view_.notify(Tooltip::Unavailable, tr(TextId::MsgFinishDataTransferFirst), now);
        return false;
    }
    if (changedPlot) { view_.waveform().configure(editor.plot()); queuePlotSave(now); }
    dataRefresh_ = true;
    return true;
}
// A committed Channel/Acquisition field (applyScopeEditor). Refused, the editor shows the request in
// force again and the scale/position selection stays.
void ApplicationController::commitScopeEditor(ui::ScopeEditor &editor, uint32_t now) {
    const auto previousCoupling = data_.scopeRequest().frontend.coupling[editor.channel()];
    if (!applyScopeEditor(editor, now)) {
        editor.begin(data_.scopeRequest(), view_.waveform().options(), editor.channel());
        view_.properties(editor, navigator_);
        return;
    }
    // The channel the panel edits is the scale/position channel too, as DISPLAY's Channel row: a
    // selection of the UI, no capture change. A channel switched off hands it to the one left on;
    // the FFT and cursor channels follow what is shown (data_display.cpp), the trigger source the editor.
    selectedChannel_ = data_.scopeRequest().frontend.enabled[editor.channel()] ? editor.channel() : editor.channel() ^ 1;
    editor.begin(data_.scopeRequest(), view_.waveform().options(), editor.channel()); // What was taken.
    view_.properties(editor, navigator_);
    if (prefs_.scopeAdjustmentPopups && panel_ == Panel::Channel && navigator_.row() == ui::ChannelEditor::Coupling &&
        editor.request().frontend.coupling[editor.channel()] != previousCoupling) scopeCouplingAdjustment(editor.channel(), now);
}
} // namespace openosc
