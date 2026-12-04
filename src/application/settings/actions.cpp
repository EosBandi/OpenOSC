#include "openosc/application/controller.hpp"
#include "openosc/i18n/utf8.hpp"
#include "openosc/i18n/text.hpp"
#include <cstdio>

namespace openosc {
// Keep the message buffers off the stack while settings and theme files are loaded.
[[gnu::noinline]] void ApplicationController::reloadPreferencesNotice(const PreferencesResult &applied, bool discarded, uint32_t now) {
    char result[112]; applied.text(result, sizeof result);
    char text[160];
    if (discarded) i18n::format<TextId::UnsavedDiscarded>(text, sizeof text, result);
    else utf8::copy(text, sizeof text, result);
    view_.notify(!applied.ok() ? Tooltip::Critical : discarded ? Tooltip::Advisory : Tooltip::Done, text, now);
}

void ApplicationController::settingsAction(ui::SettingsAction action, uint32_t now) {
    switch (action) {
#if defined(__arm__)
    case ui::SettingsAction::Companion: openCompanion(); break;
#endif
    case ui::SettingsAction::CalibrateHardwareZero:
        if (!data_.scopeEnabled()) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgSelectScopeFirst),now); break; }
        confirmOperation(ui::Confirmation(tr(TextId::MsgGroundBothScopeInputs),tr(TextId::MsgStopGenSetOffsetPwm),tr(TextId::MsgAnyDcOnAnInputIsTaken)),&ApplicationController::beginHardwareZero);
        break;
    case ui::SettingsAction::CalibrateZero:
        if (!data_.scopeEnabled()) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgSelectScopeFirst),now); break; }
        confirmOperation(ui::Confirmation(tr(TextId::MsgDisconnectScopeInputs),tr(TextId::MsgStopGenCalibrate),tr(TextId::MsgChecksCh1Ch2AcrossAllRanges)),&ApplicationController::beginSoftwareZero);
        break;
    case ui::SettingsAction::ReloadZero:
    {
        const bool loaded = data_.reloadCalibration(); // Repaired or unread: the calibration in force changed.
        const bool repaired = data_.zeroFile().repaired() || data_.pwmFile().repaired() || data_.gainFile().repaired() || data_.interleaveFile().repaired();
        const char *notice = !loaded ? tr(TextId::MsgCannotLoadCalibrationJson) :
                             repaired ? tr(TextId::MsgCalibrationJsonRepaired) : tr(TextId::MsgCalibrationLoadedForNewCaptures);
        view_.notify(loaded && !repaired ? Tooltip::Done : Tooltip::Critical, notice, now);
        break;
    }
    case ui::SettingsAction::CalibrateGain: confirmGain(now); break;
    case ui::SettingsAction::MatchGain: openGainMatch(now); break;
    case ui::SettingsAction::FactoryGain:
        confirmOperation(ui::Confirmation(tr(TextId::MsgUseFactoryGain),tr(TextId::MsgDisableUserGain),tr(TextId::MsgSavedGainValuesAreKept)),&ApplicationController::disableGain);
        break;
    case ui::SettingsAction::SaveInterleave:
    case ui::SettingsAction::CancelInterleave: case ui::SettingsAction::ResetInterleave:
        interleaveAction(action,now);
        break;
    case ui::SettingsAction::FactoryZero:
        confirmOperation(ui::Confirmation(tr(TextId::MsgUseFactoryZero),tr(TextId::MsgDisableHardwareSoftware),tr(TextId::MsgSavedZeroValuesAreKept)),&ApplicationController::disableZero);
        break;
    case ui::SettingsAction::ReloadPreferences: {
        const bool discarded = saves_.settingsPending() || saves_.themePending();
        if (!preferences_.load()) {
            view_.notify(Tooltip::Critical, preferences_.error(), now);
            break;
        }
        saves_.dropTheme();
        prefs_ = preferences_.values();
        saves_.dropSettings();
        applyPreferences();
        const auto applied = applyDataPreferences();
        if (prefs_.useBuiltinTheme()) themes_.loadBuiltin();
        else themes_.reload();
        buildView();
        reloadPreferencesNotice(applied, discarded, now);
        break;
    }
    case ui::SettingsAction::ReloadTheme:
        if (themes_.reload()) {
            const bool discarded = saves_.themePending();
            saves_.dropTheme();
            prefs_.theme = Preferences::ThemeMode::Custom;
            changed(now);
            buildView();
            const char *notice = ThemeNotice::text(themes_);
            view_.notify(notice ? Tooltip::Critical : discarded ? Tooltip::Advisory : Tooltip::Done, // A notice: a repaired theme.
                         notice ? notice : discarded ? tr(TextId::MsgThemeLoadedPlotChangesDiscarded) : tr(TextId::MsgThemeLoaded), now);
        } else view_.notify(Tooltip::Critical, themes_.error(), now);
        break;
    case ui::SettingsAction::BuiltinTheme:
        useBuiltinTheme(now);
        break;
    case ui::SettingsAction::Storage:
        fs_.refreshFree();
        settingsInfo_ = {nor_.geometry().jedecId, nor_.geometry().capacity, fs_.freeBytes(),
                         fs_.mounted(), unsigned(fs_.result()), unsigned(fs_.layoutResult()),
                         fs_.result() == FR_NOT_READY ? nor_.error() : nullptr};
        break;
    case ui::SettingsAction::Recovery: recoveryFromSettings(now); break;
    case ui::SettingsAction::Restart: confirmShutdown(ShutdownAction::Restart); break;
    case ui::SettingsAction::RestoreSettings:
        confirmOperation(ui::Confirmation(tr(TextId::MsgRestoreSettings),tr(TextId::MsgRestoreAndRestart)),&ApplicationController::restoreSettings);
        break;
    case ui::SettingsAction::Images: openImages(now); break;
    case ui::SettingsAction::ClearImages:
        if (shots_.busy()) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgFinishScreenshotFirst),now); break; }
        confirmOperation(ui::Confirmation(tr(TextId::MsgClearScreenshots),tr(TextId::MsgDeleteAllScreenshots)),&ApplicationController::clearImages);
        break;
    case ui::SettingsAction::Captures: openCaptures(now); break;
    case ui::SettingsAction::ClearCaptures:
        if (data_.scopeRecording()) { view_.notify(Tooltip::Unavailable, tr(TextId::MsgFinishWaveformSaveFirst),now); break; }
        confirmOperation(ui::Confirmation(tr(TextId::MsgClearWaveforms),tr(TextId::MsgDeleteAllWaveforms),tr(TextId::MsgOtherFilesInCapturesAreKept)),&ApplicationController::clearCaptures);
        break;
    case ui::SettingsAction::UsbRemote:
        if (!prefs_.usbController) view_.notify(Tooltip::Unavailable, tr(TextId::MsgEnableUsbControllerFirst), now); // No link to be remote over.
        else if (usbAutoOff()) view_.notify(Tooltip::Unavailable, tr(TextId::MsgUsbAutoNoComputerFound), now); // No attempt from here.
        else if (!setRemote(true)) view_.notify(Tooltip::Unavailable, tr(TextId::MsgFinishActiveOperationsFirst),now);
        else view_.notify(Tooltip::Critical, tr(TextId::MsgUsbRemoteHoldMenuToExit),now);
        break;
    case ui::SettingsAction::CalibrateInterleave: case ui::SettingsAction::MeasureInterleave: interleaveOffsetAction(now); break;
#if OPENOSC_BOARD == 703
    case ui::SettingsAction::CalibrateInterleaveMatch: openInterleaveMatch(now); break;
#endif
    case ui::SettingsAction::Close: closeSettings(); break;
    default: break;
    }
}
} // namespace openosc
