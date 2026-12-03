// Measurement > Voltage warning (ui::MeterVoltageWarningProperties, GitHub #327): its rows, the
// thresholds' limits and the colour choice (Default or a named colour, never custom RGB).
#include "openosc/ui/editors/meter_voltage_warning_properties.hpp"
#include "openosc/i18n/text.hpp"
#include <string>
#include <unity.h>

using namespace openosc;
using ui::MeterVoltageWarningProperties;
using Row = MeterVoltageWarningProperties::Row;

void setUp() { i18n::select(0); }
void tearDown() {}

namespace {
std::string text(const MeterVoltageWarningProperties &list, unsigned row) {
    char output[48];
    list.value(row, output, sizeof output);
    return output;
}
}

void test_rows() {
    const MeterVoltageWarningProperties list;
    TEST_ASSERT_EQUAL_UINT(4, list.count());
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Toggle), int(list.kind(Row::Enabled)));
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Number), int(list.kind(Row::Dc)));
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Number), int(list.kind(Row::Ac)));
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Choice), int(list.kind(Row::Color)));
    TEST_ASSERT_EQUAL(int(TextId::Enabled), int(list.nameId(Row::Enabled)));
    TEST_ASSERT_EQUAL(int(TextId::VoltageWarningDc), int(list.nameId(Row::Dc)));
    TEST_ASSERT_EQUAL(int(TextId::VoltageWarningAc), int(list.nameId(Row::Ac)));
    TEST_ASSERT_EQUAL(int(TextId::VoltageWarningColor), int(list.nameId(Row::Color)));
}

void test_defaults_shown() {
    const MeterVoltageWarningProperties list;
    TEST_ASSERT_EQUAL_STRING("On", text(list, Row::Enabled).c_str());
    TEST_ASSERT_EQUAL_STRING("60 V", text(list, Row::Dc).c_str());
    TEST_ASSERT_EQUAL_STRING("30 V", text(list, Row::Ac).c_str());
    // The sign only by default: the reading keeps its own colour (GitHub #327: colour alone is no warning).
    TEST_ASSERT_EQUAL_STRING("Default", text(list, Row::Color).c_str());
    uint32_t rgb = 0;
    TEST_ASSERT_FALSE(list.valueSwatch(Row::Color, rgb)); // The reading's own colour, unknown here.
    const MeterVoltageWarningProperties red({}, ColorCatalog::Red);
    TEST_ASSERT_EQUAL_STRING("Red", text(red, Row::Color).c_str());
    TEST_ASSERT_TRUE(red.valueSwatch(Row::Color, rgb));
    TEST_ASSERT_EQUAL_HEX32(ColorCatalog::swatch(ColorCatalog::Red).rgb, rgb);
}

void test_thresholds_clamped_to_the_limits() {
    MeterVoltageWarningProperties list;
    list.setNumber(Row::Dc, 120);
    list.adjust(Row::Ac, 3);
    TEST_ASSERT_EQUAL_UINT8(120, list.settings().dcVolts);
    TEST_ASSERT_EQUAL_UINT8(33, list.settings().acVolts);
    TEST_ASSERT_EQUAL_INT32(120, list.number(Row::Dc));
    list.setNumber(Row::Dc, 5);
    TEST_ASSERT_EQUAL_UINT8(dmm::VoltageWarning::MinVolts, list.settings().dcVolts);
    list.setNumber(Row::Ac, 1000);
    TEST_ASSERT_EQUAL_UINT8(dmm::VoltageWarning::MaxVolts, list.settings().acVolts);
    list.adjust(Row::Ac, list.coarseStep(Row::Ac)); // No wrap past the top.
    TEST_ASSERT_EQUAL_UINT8(dmm::VoltageWarning::MaxVolts, list.settings().acVolts);
    TEST_ASSERT_TRUE(list.settings().valid());
    TEST_ASSERT_EQUAL_INT(10, list.coarseStep(Row::Dc));
}

void test_enabled_toggle() {
    MeterVoltageWarningProperties list;
    TEST_ASSERT_EQUAL_UINT(1, list.option(Row::Enabled));
    TEST_ASSERT_TRUE(list.choose(Row::Enabled, 0));
    TEST_ASSERT_FALSE(list.settings().enabled);
    TEST_ASSERT_EQUAL_STRING("Off", text(list, Row::Enabled).c_str());
}

void test_color_is_default_or_named() {
    MeterVoltageWarningProperties list;
    // Default, then the 16 named colours: no Custom RGB, the setting holds a catalog index.
    TEST_ASSERT_EQUAL_UINT(1 + ColorCatalog::Swatches, list.options(Row::Color));
    TEST_ASSERT_EQUAL_UINT(0, list.option(Row::Color));
    char name[32];
    list.optionName(Row::Color, 0, name, sizeof name);
    TEST_ASSERT_EQUAL_STRING("Default", name);
    TEST_ASSERT_TRUE(list.choose(Row::Color, 1 + ColorCatalog::Red));
    TEST_ASSERT_EQUAL_UINT8(ColorCatalog::Red, list.color());
    TEST_ASSERT_EQUAL_UINT(1 + ColorCatalog::Red, list.option(Row::Color));
    TEST_ASSERT_TRUE(list.choose(Row::Color, 0));
    TEST_ASSERT_EQUAL_UINT8(ColorValue::Inherit, list.color());
    uint32_t rgb = 0;
    TEST_ASSERT_TRUE(list.choose(Row::Color, 1 + ColorCatalog::Amber));
    TEST_ASSERT_EQUAL_UINT8(ColorCatalog::Amber, list.color());
    TEST_ASSERT_TRUE(list.optionSwatch(Row::Color, 1 + ColorCatalog::Blue, rgb));
    TEST_ASSERT_EQUAL_HEX32(ColorCatalog::swatch(ColorCatalog::Blue).rgb, rgb);
    TEST_ASSERT_FALSE(list.choose(Row::Color, 1 + ColorCatalog::Swatches)); // Custom RGB: not offered.
    TEST_ASSERT_EQUAL_UINT8(ColorCatalog::Amber, list.color());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_rows);
    RUN_TEST(test_defaults_shown);
    RUN_TEST(test_thresholds_clamped_to_the_limits);
    RUN_TEST(test_enabled_toggle);
    RUN_TEST(test_color_is_default_or_named);
    return UNITY_END();
}
