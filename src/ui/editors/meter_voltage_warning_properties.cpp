#include "openosc/ui/editors/meter_voltage_warning_properties.hpp"
#include "openosc/ui/editors/color_rows.hpp"
#include "openosc/i18n/utf8.hpp"
#include <cstdio>

namespace openosc::ui {
namespace {
using Warning = dmm::VoltageWarning;
// The colour choice is ColorRows' Source without its last option (Custom RGB): Default, the named colours.
constexpr unsigned ColorOptions = ColorRows::CustomOption;
}
PropertyKind MeterVoltageWarningProperties::kind(unsigned row) const {
    switch (row) {
    case Dc: case Ac: return PropertyKind::Number;
    case Color: return PropertyKind::Choice;
    default: return PropertyKind::Toggle;
    }
}
TextId MeterVoltageWarningProperties::nameId(unsigned row) const {
    static constexpr TextId names[] = {TextId::Enabled, TextId::VoltageWarningDc, TextId::VoltageWarningAc, TextId::VoltageWarningColor};
    return row < Count ? names[row] : TextId::Count;
}
void MeterVoltageWarningProperties::value(unsigned row, char *output, size_t capacity) const {
    if (row == Dc || row == Ac) std::snprintf(output, capacity, "%u V", unsigned(number(row)));
    else PropertyList::value(row, output, capacity);
}
unsigned MeterVoltageWarningProperties::options(unsigned row) const {
    return row == Color ? ColorOptions : PropertyList::options(row);
}
unsigned MeterVoltageWarningProperties::option(unsigned row) const {
    if (row == Enabled) return settings_.enabled;
    return row == Color ? ColorRows::option(ColorValue::named(color_)) : 0;
}
void MeterVoltageWarningProperties::optionName(unsigned row, unsigned index, char *output, size_t capacity) const {
    if (row == Color) utf8::copy(output, capacity, index < ColorOptions ? ColorRows::optionName(index) : "");
    else PropertyList::optionName(row, index, output, capacity);
}
bool MeterVoltageWarningProperties::choose(unsigned row, unsigned index) {
    if (index >= options(row)) return false;
    if (row == Enabled) settings_.enabled = index != 0;
    else if (row == Color) color_ = index ? uint8_t(index - 1) : ColorValue::Inherit;
    else return false;
    return true;
}
bool MeterVoltageWarningProperties::optionSwatch(unsigned row, unsigned index, uint32_t &rgb) const {
    return row == Color && index < ColorOptions && ColorRows::optionSwatch(index, ColorValue::named(color_), ColorRows::Unknown, rgb);
}
bool MeterVoltageWarningProperties::valueSwatch(unsigned row, uint32_t &rgb) const {
    return row == Color && ColorRows::valueSwatch(ColorValue::named(color_), ColorRows::Unknown, rgb);
}
int32_t MeterVoltageWarningProperties::number(unsigned row) const {
    return row == Dc ? settings_.dcVolts : row == Ac ? settings_.acVolts : 0;
}
void MeterVoltageWarningProperties::setNumber(unsigned row, int32_t value) {
    const auto volts = uint8_t(value < Warning::MinVolts ? Warning::MinVolts : value > Warning::MaxVolts ? Warning::MaxVolts : value);
    if (row == Dc) settings_.dcVolts = volts;
    else if (row == Ac) settings_.acVolts = volts;
}
} // namespace openosc::ui
