#pragma once
#include "openosc/i18n/text.hpp"
#include <cstddef>
#include <cstdint>

namespace openosc::ui {
enum class SettingsPage : uint8_t { Root, Display, Appearance, Files, Device, About, Storage, Performance, Power, Calibration, Gain, Interleave, ScopeKeys, Tooltips, Count };
enum class SettingsAction : uint8_t {
    None, Close, Back, Brightness, ReloadPreferences, ReloadTheme, BuiltinTheme, About, Storage, Recovery, UsbRemote,
    RunProfile, Restart, BacklightTimeout, BacklightIdleLevel, PowerOffTimeout, RestoreSettings, Images, ClearImages,
    CalibrateZero,ReloadZero,FactoryZero,ShowFps,BatteryDisplay,BufferSize,CalibrateHardwareZero,
    GainChannel,GainRange,GainReference,GainReferenceStep,GainProbe,GainSpan,GainInForce,CalibrateGain,FactoryGain,
    InterleaveOffset,InterleaveInForce,InterleaveSaved,SaveInterleave,CancelInterleave,ResetInterleave,
    GeneratorStartup, GeneratorLayout, PanDirection, HoldTime, UsbController, Interleave, CalibrateInterleave, CalibrateInterleaveMatch, ClockIndicator,
    GainFactory, MatchGain, AutoKey, ResetHold, ShortcutHold, BatteryGain, BatteryOffset, SwapChannels,
    // Settings > Display > Tooltips (GitHub #108): a row each, in Tooltip order, then the critical ones (always on).
    TooltipUsage, TooltipUnavailable, TooltipProgress, TooltipDone, TooltipAdvisory, TooltipCritical,
    MenuLeftKey,
    MenuContrast, // Settings > Display > Menu contrast (GitHub #44): Theme or High contrast.
    MeasurementWake, // Settings > Power > Wake on measurement (GitHub #169): Off, DMM, Scope or Both.
    Captures, ClearCaptures, // Settings > Files & USB > Waveforms and Clear waveforms (GitHub #186).
    Companion,
    MeterReadingSize,
    MeterRememberFunction, KeepScopeZoom, InvertScaleKeys,
    AutoOffset, // Settings > Display > Scope shortcuts > AUTO vertical offset (GitHub #348): Auto or Keep 0 V.
    GeneratorReference, // Settings > Device > Power > 1 kHz reference (GitHub #362): the automatic probe-compensation square.
    Language, // Settings > Language: the user interface's language (i18n), in each language's own name.
    AdjustmentPopups, // Settings > Display > Adjustment pop-ups (GitHub #395, #418): Off, DMM, Scope or Both.
    MeasureInterleave // Scope calibration > Interleave offset > Start measurement (ZT706S, GitHub #405).
};
struct SettingsEntry {
    TextId name;
    SettingsAction action = SettingsAction::None;
    SettingsPage child = SettingsPage::Count;
};
struct SettingsPageDefinition {
    TextId title;
    SettingsPage parent;
    const SettingsEntry *entries;
    unsigned count;
};
// The Settings pages and where the user is in them; SettingsProperties shows a page's rows.
class SettingsMenu {
public:
    void open();
    // Opened straight on `page` at the row of `action` (a Scope shortcut); Back climbs its parents.
    void open(SettingsPage page, SettingsAction action);
    void select(unsigned row) { if (row < count()) selected_[unsigned(page_)] = uint8_t(row); }
    bool back(); // False at the root: return to the instrument.
    // Opens the row's page (if it has one) and returns its action (None for a plain page).
    SettingsAction enter(unsigned row);
    const char *title() const { return tr(definition().title); }
    TextId titleId() const { return definition().title; }
    // The page's place: "Settings / Device / Power", each part the name of the row that leads to it
    // (`depth` parts at most, the nearest ones; the root is Settings). The number of parts written.
    unsigned path(char *output, size_t capacity, unsigned depth = 8) const;
    unsigned count() const { return definition().count; }
    const SettingsEntry &entry(unsigned row) const;
    const SettingsEntry &current() const { return entry(selected()); }
    unsigned selected() const { return selected_[unsigned(page_)]; }
    SettingsPage page() const { return page_; }
    bool information() const { return page_ == SettingsPage::About || page_ == SettingsPage::Storage; }

private:
    static const SettingsPageDefinition &definition(SettingsPage page);
    const SettingsPageDefinition &definition() const { return definition(page_); }
    SettingsPage page_ = SettingsPage::Root;
    uint8_t selected_[unsigned(SettingsPage::Count)]{};
};
} // namespace openosc::ui
