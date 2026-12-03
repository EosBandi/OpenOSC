#pragma once
#include "openosc/board/current.hpp"
#include <cstdint>

namespace openosc {
// Settings > Display > Scope shortcuts on the waveform screen.
struct ScopeKeys {
    // Quick: a tap starts Auto Setup (or cancels it), a 2 s hold enters Zoom & Pan. Classic: a tap
    // resets the pan (or cancels Auto Setup), a 2 s hold starts Auto Setup.
    enum class Auto : uint8_t { Quick, Classic, Count };
    // F2 hold: Home view (both zero lines centred, pan and zoom reset) or only the zoom and pan.
    enum class Reset : uint8_t { Home, ZoomPan, Count };
    // F4 hold: the editor it opens for review. Interleave only where the board has that control.
    enum class Shortcut : uint8_t { Cursors, Measurements, Acquisition, RecordMemory, Interleave, Count };
    Auto automatic = Auto::Quick;
    Reset reset = Reset::Home;
    Shortcut shortcut = Shortcut::Cursors;
    bool keepZoom = false; // Keep the horizontal zoom through Auto Setup and HOLD timebase changes.
    bool invertScale = false; // Up and Right select smaller divisions on the Scale card (#317).
    // Auto Setup's vertical offset (#348). Auto: it centres each waveform. Keep 0 V: each enabled channel
    // keeps its zero line where it was and Auto Setup only scales V/div around it.
    bool keepOffset = false;
    static constexpr bool available(Shortcut s) {
        return s < Shortcut::Count && (s != Shortcut::Interleave || board::Current::Features.interleaveControl());
    }
    // The destination in force: a saved one this board does not offer is Cursor settings.
    Shortcut destination() const { return available(shortcut) ? shortcut : Shortcut::Cursors; }
    bool valid() const { return automatic < Auto::Count && reset < Reset::Count && available(shortcut); }
    bool operator==(const ScopeKeys &o) const {
        return automatic == o.automatic && reset == o.reset && shortcut == o.shortcut && keepZoom == o.keepZoom &&
               invertScale == o.invertScale && keepOffset == o.keepOffset;
    }
};
} // namespace openosc
