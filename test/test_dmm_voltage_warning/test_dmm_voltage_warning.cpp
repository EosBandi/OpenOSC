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
    const size_t length = std::strlen(unit);
    result.primary.quantity = !length ? Quantity::Unknown : unit[length - 1] == 'V' ? Quantity::Voltage : Quantity::Current;
    std::strncpy(result.unit, unit, sizeof result.unit - 1);
    return result;
}
}

void test_defaults() {
    const VoltageWarning warning;
    TEST_ASSERT_TRUE(warning.enabled);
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
    // mV: a value never reaches the threshold (the 250 mV range at most); OL there is the V jack over
    // that range, any voltage: it warns as OL in V does.
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 0.2, "mV"), true));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 0, "mV", DataStatus::Overload), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 0, "mV", DataStatus::Overload), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 0, "A", DataStatus::Overload), false)); // The A jack.
}

void test_the_meters_own_rel_warns() {
    // The DMM's own REL (peerRelative): the packet holds only the difference, the voltage on the probes
    // is unknown. V DC and V AC warn, including blank readings, while mV keeps its normal behavior.
    const VoltageWarning warning;
    auto relative = reading(Kind::Ac, 0.3, "V");
    relative.peerRelative = true;
    TEST_ASSERT_TRUE(warning.warns(relative, false));
    auto millivolts = reading(Kind::Dc, 0.001, "mV");
    millivolts.peerRelative = true;
    TEST_ASSERT_FALSE(warning.warns(millivolts, false));
    auto blank = reading(Kind::Dc, 0, "V", DataStatus::NoReading);
    blank.peerRelative = true;
    TEST_ASSERT_TRUE(warning.warns(blank, false));
}

void test_state_holds_only_within_one_function() {
    const VoltageWarning settings;
    VoltageWarningState state;
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Dc, 58.0, "V")));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 61.0, "V")));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 58.0, "V"))); // Above 57 V: still on.
    // V AC at 29 V: above AC's release (28.5 V) but under its threshold; the DC warning does not carry over.
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Ac, 29.0, "V")));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 30.0, "V")));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 29.0, "V")));
}

void test_hysteresis_uses_the_current_threshold() {
    VoltageWarning settings;
    VoltageWarningState state;
    const auto reading59V = reading(Kind::Dc, 59.0, "V");
    settings.dcVolts = 59;
    TEST_ASSERT_TRUE(state.update(settings, reading59V));
    settings.acVolts = 35;
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 58.5, "V")));
    settings.dcVolts = 60;
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 0, "V", DataStatus::NoReading)));
    TEST_ASSERT_FALSE(state.update(settings, reading59V));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 60.0, "V")));
    const auto reading58V = reading(Kind::Dc, 58.0, "V");
    TEST_ASSERT_TRUE(state.update(settings, reading58V));
    settings.dcVolts = 59;
    TEST_ASSERT_TRUE(state.update(settings, reading58V));
    settings.dcVolts = 60;
    TEST_ASSERT_FALSE(state.update(settings, reading58V));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 60.0, "V")));
    settings.enabled = false;
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Dc, 60.0, "V")));
    settings.enabled = true;
    TEST_ASSERT_FALSE(state.update(settings, reading59V));
}

void test_overload_warns_no_value_keeps_the_last_answer() {
    const VoltageWarning warning;
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 0, "V", DataStatus::Overload), false));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 0, "V", DataStatus::Overload), false));
    // A blank or dashes (a range change): the voltage is unknown for a moment; a warning stays on.
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Ac, 0, "V", DataStatus::NoReading), true));
    TEST_ASSERT_TRUE(warning.warns(reading(Kind::Dc, 0, "mV", DataStatus::Unsupported), true));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 0, "V", DataStatus::NoReading), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 230.0, "V", DataStatus::NoData), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Ac, 230.0, "V", DataStatus::Unsupported), false));
    TEST_ASSERT_FALSE(warning.warns(reading(Kind::Dc, 0, "A", DataStatus::NoReading), true)); // The A jack.
    TEST_ASSERT_FALSE(warning.warns(Result{}, true));
}

void test_the_meters_own_hold_warns() {
    // The DMM's own HOLD (packetHold): the packet repeats the frozen digits, the voltage on the probes
    // is unknown. In V and mV it warns, as OL does; never in a current function.
    const VoltageWarning warning;
    for (const char *unit : {"V", "mV"})
        for (Kind kind : {Kind::Dc, Kind::Ac}) {
            auto held = reading(kind, 0.005, unit);
            held.packetHold = true;
            TEST_ASSERT_TRUE(warning.warns(held, false));
        }
    auto blank = reading(Kind::Dc, 0, "V", DataStatus::NoReading);
    blank.packetHold = true;
    TEST_ASSERT_TRUE(warning.warns(blank, false));
    auto amps = reading(Kind::Dc, 0.5, "A");
    amps.packetHold = true;
    TEST_ASSERT_FALSE(warning.warns(amps, false));
    VoltageWarning disabled;
    disabled.enabled = false;
    TEST_ASSERT_FALSE(disabled.warns(blank, true));
}

void test_state_holds_over_a_range_change() {
    const VoltageWarning settings;
    VoltageWarningState state;
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 230.0, "V")));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 0, "V", DataStatus::NoReading)));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 0, "V", DataStatus::Unsupported)));
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Ac, 229.0, "V")));
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Ac, 1.0, "V")));
    // A blank of another function (a new F1-F4 selection) does not carry the warning over.
    TEST_ASSERT_TRUE(state.update(settings, reading(Kind::Dc, 100.0, "V")));
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Ac, 0, "V", DataStatus::NoReading)));
    TEST_ASSERT_FALSE(state.update(settings, reading(Kind::Dc, 0, "", DataStatus::NoReading)));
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
    RUN_TEST(test_the_meters_own_rel_warns);
    RUN_TEST(test_state_holds_only_within_one_function);
    RUN_TEST(test_hysteresis_uses_the_current_threshold);
    RUN_TEST(test_overload_warns_no_value_keeps_the_last_answer);
    RUN_TEST(test_the_meters_own_hold_warns);
    RUN_TEST(test_state_holds_over_a_range_change);
    RUN_TEST(test_disabled_never_warns);
    RUN_TEST(test_own_thresholds_and_limits);
    return UNITY_END();
}
