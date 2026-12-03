// The DMM's dangerous voltage warning (include/openosc/measurement/dmm/voltage_warning.hpp, GitHub #327).
#include "openosc/measurement/dmm/voltage_warning.hpp"
#include <cstring>
#include <unity.h>

using namespace openosc;
using namespace openosc::dmm;

void setUp() {}
void tearDown() {}

namespace {
Result reading(Kind kind, double si, const char *unit, DataStatus status = DataStatus::Ok) {
    Result result;
    result.kind = kind;
    result.primary.si = si;
    result.primary.status = status;
    // As Decoder::classify: the quantity comes from the unit, also for OL and blanks.
    result.primary.quantity = unit[std::strlen(unit) - 1] == 'V' ? Quantity::Voltage : Quantity::Current;
    std::strncpy(result.unit, unit, sizeof result.unit - 1);
    return result;
}
}

void test_defaults() {
    const VoltageWarning warning;
    TEST_ASSERT_TRUE(warning.enabled);
    TEST_ASSERT_TRUE(warning.colorReading);
    TEST_ASSERT_EQUAL_UINT(60, warning.dcVolts);
    TEST_ASSERT_EQUAL_UINT(30, warning.acVolts);
    TEST_ASSERT_TRUE(warning.valid());
}

void test_dc_threshold_either_polarity() {
    const VoltageWarning warning;
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 59.99, "V"), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 60.0, "V"), false)); // The threshold itself warns.
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, -60.0, "V"), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 45.0, "V"), false)); // Above AC's 30: DC has its own.
}

void test_ac_threshold() {
    const VoltageWarning warning;
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 29.99, "V"), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 30.0, "V"), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 230.0, "V"), false));
}

void test_hysteresis_keeps_a_warning_down_to_the_release_share() {
    const VoltageWarning warning;
    // 60 V DC: on from 60, off below 57 (95 %).
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 58.0, "V"), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 58.0, "V"), true));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 57.0, "V"), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 56.99, "V"), true));
    // 30 V AC: off below 28.5.
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 28.6, "V"), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 28.4, "V"), true));
}

void test_only_voltage_functions() {
    const VoltageWarning warning;
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 100.0, "A"), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 100.0, "A"), true));
    // mV: a value never reaches the threshold, and its OL is above some hundred millivolts only.
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 0, "mV", DataStatus::Overload), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 0, "mV", DataStatus::Overload), true));
}

void test_overload_warns_no_value_does_not() {
    const VoltageWarning warning;
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 0, "V", DataStatus::Overload), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 0, "V", DataStatus::Overload), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 0, "V", DataStatus::NoReading), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 230.0, "V", DataStatus::NoData), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 230.0, "V", DataStatus::Unsupported), true));
    TEST_ASSERT_FALSE(warning.warns(Result{}, true));
}

void test_disabled_never_warns() {
    VoltageWarning warning;
    warning.enabled = false;
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 230.0, "V"), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 0, "V", DataStatus::Overload), true));
}

void test_own_thresholds_and_limits() {
    VoltageWarning warning;
    warning.dcVolts = 120;
    warning.acVolts = 50;
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 100.0, "V"), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 120.0, "V"), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 40.0, "V"), false));
    TEST_ASSERT_TRUE(warning.valid());
    warning.dcVolts = VoltageWarning::MinVolts - 1;
    TEST_ASSERT_FALSE(warning.valid());
    warning.dcVolts = VoltageWarning::MaxVolts;
    TEST_ASSERT_TRUE(warning.valid());
    warning.acVolts = VoltageWarning::MaxVolts + 1;
    TEST_ASSERT_FALSE(warning.valid());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_defaults);
    RUN_TEST(test_dc_threshold_either_polarity);
    RUN_TEST(test_ac_threshold);
    RUN_TEST(test_hysteresis_keeps_a_warning_down_to_the_release_share);
    RUN_TEST(test_only_voltage_functions);
    RUN_TEST(test_overload_warns_no_value_does_not);
    RUN_TEST(test_disabled_never_warns);
    RUN_TEST(test_own_thresholds_and_limits);
    return UNITY_END();
}
