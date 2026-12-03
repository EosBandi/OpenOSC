#pragma once
#include "openosc/settings/instrument_preferences.hpp"
#include "openosc/ui/editors/property_list.hpp"

namespace openosc::ui {
// Measurement > Voltage warning (GitHub #327, dmm::VoltageWarning): the high-voltage sign on or off, the
// DC and AC thresholds in whole volts within VoltageWarning's limits (the one check of the settings file
// and SCPI too), and the reading's colour while it warns: Default (its own colour) or one of the named
// colours (MeterPreferences::voltageWarningColor; no custom RGB). The controller takes each committed
// field at once (saved; the DMM screen follows).
class MeterVoltageWarningProperties final : public PropertyList {
public:
    enum Row { Enabled, Dc, Ac, Color, Count };
    explicit MeterVoltageWarningProperties(const dmm::VoltageWarning &settings = {},
                                           uint8_t color = MeterPreferences::DefaultWarningColor)
        : settings_(settings), color_(color) {}
    const dmm::VoltageWarning &settings() const { return settings_; }
    uint8_t color() const { return color_; } // A ColorCatalog index, or ColorValue::Inherit.
    const char *title() const override { return tr(TextId::VoltageWarningTitle); }
    const char *notice() const override { return tr(TextId::VoltageWarningNotice); }
    unsigned count() const override { return Count; }
    PropertyKind kind(unsigned row) const override;
    TextId nameId(unsigned row) const override;
    void value(unsigned row, char *output, size_t capacity) const override;
    unsigned options(unsigned row) const override;
    unsigned option(unsigned row) const override;
    void optionName(unsigned row, unsigned index, char *output, size_t capacity) const override;
    bool choose(unsigned row, unsigned index) override;
    bool optionSwatch(unsigned row, unsigned index, uint32_t &rgb) const override;
    bool valueSwatch(unsigned row, uint32_t &rgb) const override;
    // Volts: Left/Right 1 V, Up/Down 10 V, clamped to VoltageWarning's limits, never wrapped.
    void adjust(unsigned row, int steps) override { setNumber(row, number(row) + steps); }
    int coarseStep(unsigned) const override { return 10; }
    int32_t number(unsigned row) const override;
    void setNumber(unsigned row, int32_t value) override;

private:
    dmm::VoltageWarning settings_;
    uint8_t color_;
};
} // namespace openosc::ui
