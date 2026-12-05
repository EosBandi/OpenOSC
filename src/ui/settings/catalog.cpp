#include "openosc/ui/settings/menu.hpp"
#include "openosc/board/current.hpp"

namespace openosc::ui {
namespace {
using Page = SettingsPage;
using Action = SettingsAction;
constexpr SettingsEntry root[] = {
    {TextId::SettingsDisplay, Action::None, Page::Display},
    {TextId::SettingsFilesAndUsb, Action::None, Page::Files},
    {TextId::SettingsDevice, Action::None, Page::Device},
#if defined(__arm__)
    {TextId::SettingsWirelessModule, Action::Companion},
#endif
    // Each language names this row in itself and in English ("Язык / Language"): found whatever is in force.
    {TextId::SettingsLanguage, Action::Language},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry display[] = {
    {TextId::SettingsBrightness, Action::Brightness},
    {TextId::SettingsTopBarCounter, Action::ShowFps},
    {TextId::SettingsBattery, Action::BatteryDisplay},
    {TextId::SettingsClockIndicator, Action::ClockIndicator}, // The Scope top bar's L/M/H run profile glyph (GitHub #47).
    {TextId::SettingsPanDirection, Action::PanDirection},
    {TextId::SettingsLeftKeyInMenus, Action::MenuLeftKey},
    {TextId::SettingsSwapCh1Ch2, Action::SwapChannels}, // The Scope view's channel labels, colours and slots (plot::ChannelView).
    {TextId::SettingsAdjustmentPopups, Action::AdjustmentPopups}, // Scope and DMM pop-ups (GitHub #395, #418).
    {TextId::SettingsScopeShortcuts, Action::None, Page::ScopeKeys},
    {TextId::SettingsGeneratorLayout, Action::GeneratorLayout},
    {TextId::SettingsTooltips, Action::None, Page::Tooltips},
    {TextId::SettingsMenuContrast, Action::MenuContrast}, // Menus black with white text (GitHub #44), next to the theme.
    {TextId::SettingsAppearance, Action::None, Page::Appearance},
    {TextId::SettingsReadingDigitsSize, Action::MeterReadingSize},
    {TextId::SettingsDmmRememberFunction, Action::MeterRememberFunction},
    {TextId::Back, Action::Back},
};
// AUTO and the F2/F4 holds on the Scope waveform screen (ScopeKeys, issue #96).
constexpr SettingsEntry scopeKeys[] = {
    {TextId::SettingsAutoKey, Action::AutoKey},
    {TextId::SettingsAutoOffset, Action::AutoOffset},
    {TextId::SettingsF2Hold, Action::ResetHold},
    {TextId::SettingsF4Hold, Action::ShortcutHold},
    {TextId::SettingsKeepScopeZoom, Action::KeepScopeZoom},
    {TextId::SettingsInvertScaleKeys, Action::InvertScaleKeys},
    {TextId::Back, Action::Back},
};
// The transient notices each kind of Tooltip shows (GitHub #108); critical ones always show.
constexpr SettingsEntry tooltips[] = {
    {TextId::SettingsUsageTips, Action::TooltipUsage},
    {TextId::SettingsActionUnavailable, Action::TooltipUnavailable},
    {TextId::SettingsProgress, Action::TooltipProgress},
    {TextId::SettingsCompletions, Action::TooltipDone},
    {TextId::SettingsAdvisoryWarnings, Action::TooltipAdvisory},
    {TextId::SettingsCriticalAlerts, Action::TooltipCritical},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry appearance[] = {
    {TextId::SettingsReloadThemeJson, Action::ReloadTheme},
    {TextId::SettingsUseBuiltInTheme, Action::BuiltinTheme},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry files[] = {
    {TextId::SettingsReloadSettingsJson, Action::ReloadPreferences},
    {TextId::SettingsRecoveryUsbFiles, Action::Recovery},
    {TextId::SettingsUsbController, Action::UsbController},
    {TextId::SettingsUsbRemote, Action::UsbRemote},
    {TextId::SettingsScreenshots, Action::Images},
    {TextId::SettingsClearScreenshots, Action::ClearImages},
    {TextId::SettingsWaveforms, Action::Captures},         // The Analyze exports in /openosc/CAPTURES (GitHub #186).
    {TextId::SettingsClearWaveforms, Action::ClearCaptures},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry device[] = {
    {TextId::SettingsAbout, Action::About, Page::About},
    {TextId::SettingsStorage, Action::Storage, Page::Storage},
    {TextId::SettingsPerformance, Action::None, Page::Performance},
    {TextId::SettingsPower, Action::None, Page::Power},
    {TextId::SettingsRestoreSettings, Action::RestoreSettings},
    {TextId::SettingsScopeCalibration, Action::None,Page::Calibration},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry performance[] = {
    {TextId::SettingsRunMode, Action::RunProfile},
    {TextId::SettingsRecordMemory, Action::BufferSize}, // Total points of the enabled channels.
    {TextId::SettingsRestartDevice, Action::Restart},
    {TextId::Back, Action::Back},
};
// The interleave choice sits next to the run mode it uses.
constexpr SettingsEntry selectablePerformance[] = {
    {TextId::SettingsRunMode, Action::RunProfile},
    {TextId::SettingsInterleaveCh1, Action::Interleave},
    {TextId::SettingsRecordMemory, Action::BufferSize},
    {TextId::SettingsRestartDevice, Action::Restart},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry power[] = {
    {TextId::SettingsBacklightTimeout, Action::BacklightTimeout},
    {TextId::SettingsIdleBacklight, Action::BacklightIdleLevel},
    {TextId::SettingsAutoPowerOff, Action::PowerOffTimeout},
    {TextId::SettingsWakeOnMeasurement, Action::MeasurementWake}, // GitHub #169: DMM changes, Scope triggers.
    {TextId::SettingsPowerOffHold, Action::HoldTime},
    {TextId::SettingsGeneratorAtStartup, Action::GeneratorStartup},
    {TextId::SettingsGeneratorReference, Action::GeneratorReference}, // GitHub #362: the automatic 1 kHz square.
    {TextId::SettingsBatteryGain, Action::BatteryGain},     // The battery display trim (GitHub #107).
    {TextId::SettingsBatteryOffset, Action::BatteryOffset},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry calibration[] = {
    {TextId::SettingsHardwareZeroPwm, Action::CalibrateHardwareZero},
    {TextId::SettingsSoftwareZero, Action::CalibrateZero},
    {TextId::SettingsGain, Action::None,Page::Gain},
    {TextId::SettingsInterleaveOffset, Action::CalibrateInterleave}, // The ZT703S's, per clock (the ZT706S page has its own).
    {TextId::SettingsInterleaveGainAndTiming, Action::CalibrateInterleaveMatch},
    {TextId::SettingsReloadCalibrationJson, Action::ReloadZero},
    {TextId::SettingsUseFactoryZero, Action::FactoryZero},
    {TextId::Back, Action::Back},
};
// The ZT706S's (interleaved CH1): the same page with its service offset, set by hand or measured.
constexpr SettingsEntry interleaveCalibration[] = {
    {TextId::SettingsHardwareZeroPwm, Action::CalibrateHardwareZero},
    {TextId::SettingsSoftwareZero, Action::CalibrateZero},
    {TextId::SettingsGain, Action::None,Page::Gain},
    {TextId::SettingsInterleaveOffset, Action::None,Page::Interleave},
    {TextId::SettingsReloadCalibrationJson, Action::ReloadZero},
    {TextId::SettingsUseFactoryZero, Action::FactoryZero},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry gain[] = {
    {TextId::SettingsChannel, Action::GainChannel},
    {TextId::SettingsVDiv, Action::GainRange},
    {TextId::SettingsReferenceAtTip, Action::GainReference},
    {TextId::SettingsReferenceStep, Action::GainReferenceStep},
    {TextId::SettingsProbe, Action::GainProbe},
    {TextId::SettingsExpectedSpan, Action::GainSpan},
    {TextId::SettingsGainInForce, Action::GainInForce},
    {TextId::SettingsStartMeasurement, Action::CalibrateGain},
    {TextId::SettingsFactoryGain, Action::GainFactory},       // GitHub #80: each channel's scale from the factory record.
    {TextId::SettingsMatchToOtherChannel, Action::MatchGain}, // The Channel above to the other one, on one source.
    {TextId::SettingsUseFactoryGain, Action::FactoryGain},
    {TextId::Back, Action::Back},
};
constexpr SettingsEntry interleave[] = {
    {TextId::SettingsOffset, Action::InterleaveOffset},
    {TextId::SettingsInForce, Action::InterleaveInForce},
    {TextId::SettingsSaved, Action::InterleaveSaved},
    {TextId::SettingsStartMeasurement, Action::MeasureInterleave}, // GitHub #405: the offset measured on grounded CH1 and saved.
    {TextId::SettingsSave, Action::SaveInterleave},
    {TextId::Cancel, Action::CancelInterleave},
    {TextId::SettingsResetToFactory, Action::ResetInterleave},
    {TextId::Back, Action::Back},
};
template <size_t N>
constexpr SettingsPageDefinition page(TextId title, Page parent, const SettingsEntry (&entries)[N]) {
    static_assert(N <= UINT8_MAX + 1U); // SettingsMenu stores one row index per page.
    return {title, parent, entries, N};
}
constexpr SettingsPageDefinition pages[] = {
    page(TextId::PageSettings, Page::Root, root),
    page(TextId::PageDisplay, Page::Root, display),
    page(TextId::PageAppearance, Page::Display, appearance),
    page(TextId::PageFilesAndUsb, Page::Root, files),
    page(TextId::PageDevice, Page::Root, device),
    {TextId::PageAbout, Page::Device, nullptr, 0},
    {TextId::PageStorage, Page::Device, nullptr, 0},
    board::Current::Features.interleaveControl()
        ? page(TextId::PagePerformance, Page::Device, selectablePerformance)
        : page(TextId::PagePerformance, Page::Device, performance),
    page(TextId::PagePower, Page::Device, power),
    board::Current::Features.adcInterleave
        ? page(TextId::PageScopeCalibration, Page::Device,interleaveCalibration)
        : page(TextId::PageScopeCalibration, Page::Device,calibration),
    page(TextId::PageGain, Page::Calibration,gain),
    page(TextId::PageInterleaveOffset, Page::Calibration,interleave),
    page(TextId::PageScopeShortcuts, Page::Display, scopeKeys),
    page(TextId::PageTooltips, Page::Display, tooltips),
};
static_assert(sizeof pages / sizeof *pages == unsigned(Page::Count));
}
const SettingsPageDefinition &SettingsMenu::definition(SettingsPage page) {
    return pages[unsigned(page)];
}
} // namespace openosc::ui
