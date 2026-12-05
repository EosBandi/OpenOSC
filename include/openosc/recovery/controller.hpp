#pragma once
#include "openosc/recovery/screens.hpp"
#include "openosc/recovery/backup.hpp"
#include "openosc/recovery/action.hpp"
#include "openosc/storage/fat/formatter.hpp"
#include "openosc/recovery/fat_check.hpp"
#include "openosc/platform/recovery_request.hpp"
#include "openosc/storage/nor_flash.hpp"
#include "openosc/update/update_operation.hpp"
#include "openosc/usb/usb_device.hpp"
#include <cstdio>

namespace openosc {
class RecoveryController {
public:
    // What Recovery's long operations may take in one pass (an update, a backup, a FAT check of the
    // whole NOR); their progress reports keep the watchdog fed only within it (WatchdogPolicy).
    static constexpr uint32_t LongOperationMs = 300000;
    RecoveryController(Display& screen, NorFlash& nor, Filesystem& fs,
                       UsbMassStorage& usb, UpdateOperation& update, FatCheckOperation& fatCheck, BlockDevice& disk)
        : screen_(screen), views_(screen), nor_(nor), fs_(fs), usb_(usb),
          update_(update), fatCheck_(fatCheck), disk_(disk), formatter_(disk,fs), backup_(screen, fs) {}
    [[noreturn]] void run(bool faulted);
    // The application asked to install /openosc/UPDATE/<name> and start it: run() does that, with no key
    // pressed, instead of showing the menu; a failure stays on the message screen.
    void installOnStart(const char *name) { std::snprintf(installName_, sizeof installName_, "%s", name); }
private:
    enum class State { Main, Disconnect, Files, Calibration, Confirm, Message, FatReport, Formatting, DeleteUpdate };
    using Action = RecoveryAction;
    void onKey(uint32_t key);
    void begin(Action action);
    void perform();
    bool installImage();
    void deleteUpdate();
    void offerLaunch(FRESULT deleteResult = FR_OK);
    void filesKey(uint32_t key);
    void confirmKey(uint32_t key);
    void disconnectKey(uint32_t key);
    void checkFat();
    void repairFat();
    void fatReportKey(uint32_t key);
    void formatStorage();
    void serviceFormat();
    void drawConfirm();
    void showMain();
    void prepareUpdateFolder(); // The FAT report must describe the current, locally owned volume.
    void installRequested();
    void message(const char* title, const char* detail);
    bool releaseHost();
    bool openVolume(const char* branch); // RecoveryVolume::open; false: its message is shown.
    Display& screen_;
    RecoveryScreens views_;
    NorFlash& nor_;
    Filesystem& fs_;
    UsbMassStorage& usb_;
    UpdateOperation& update_;
    FatCheckOperation& fatCheck_;
    BlockDevice& disk_;
    fat::Formatter formatter_;
    FactoryBackup backup_;
    ImageCatalog catalog_;
    bool norReady_ = false, storageReady_ = false;
    bool updateFolderError_ = false;
    State state_ = State::Main;
    Action action_ = Action::Update;
    unsigned selected_ = 0, file_ = 0, channel_ = 0;
    bool yes_ = false, hex_ = true, overwrite_ = false;
    bool updated_ = false; // The start offer follows the update just installed.
    FRESULT deleteResult_ = FR_OK;
    bool mirrorRestore_ = false; // The FAT confirmation is the mirror restore's (Checker::restoreMirror).
    char detail_[64]{};       // A composed message line (views_.message keeps no copy).
    char imagePath_[FF_MAX_LFN + 10]{};
    char installName_[RecoveryRequest::NameBytes]{}; // installOnStart's file, until installRequested() takes it.
};
}
