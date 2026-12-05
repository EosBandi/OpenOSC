// Every Settings page in every language, drawn by the real views (ui::SettingsView, MenuRow,
// PropertyRows) with the firmware's fonts, page by page of rows, and the Language list open:
// - no setting, value or title is cut (TextDiagnostics: no critical overflow, no clipped label);
// - every visible label stays inside the 320x240 screen and its parent;
// - names that end in an ellipsis are listed (allowed for names, never for values).
// With OPENOSC_SCREENSHOTS=<directory>, every page is also written there as settings-<code>-<n>.bmp.
#include "openosc/i18n/text.hpp"
#include "openosc/platform/input.hpp"
#include "openosc/settings/preferences_json.hpp"
#include "openosc/ui/components/menu_palette.hpp"
#include "openosc/ui/components/text_fit.hpp"
#include "openosc/ui/editors/property_navigator.hpp"
#include "openosc/ui/settings/menu.hpp"
#include "openosc/ui/settings/properties.hpp"
#include "openosc/ui/settings/view.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unity.h>

using namespace openosc;

namespace {
lv_display_t *display;
uint16_t pixels[320 * 240];
lv_obj_t *menu;
unsigned shots = 0, clipped = 0, ellipses = 0;
std::string failures;

void flush(lv_display_t *d, const lv_area_t *area, uint8_t *data) {
    const auto *source = reinterpret_cast<const uint16_t *>(data);
    for (int y = area->y1; y <= area->y2; ++y)
        for (int x = area->x1; x <= area->x2; ++x) pixels[y * 320 + x] = *source++;
    lv_display_flush_ready(d);
}
void bmp(const std::string &path) { // 24-bit BMP, bottom-up rows.
    auto *file = std::fopen(path.c_str(), "wb");
    if (!file) return;
    const uint32_t row = 320 * 3, size = 54 + row * 240;
    const uint8_t header[54] = {'B', 'M', uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16), 0, 0, 0, 0, 0, 54, 0, 0, 0,
                                40, 0, 0, 0, 0x40, 1, 0, 0, 240, 0, 0, 0, 1, 0, 24, 0};
    std::fwrite(header, 1, sizeof header, file);
    for (int y = 239; y >= 0; --y)
        for (int x = 0; x < 320; ++x) {
            const uint16_t p = pixels[y * 320 + x];
            const uint8_t bgr[3] = {uint8_t((p & 0x1F) << 3), uint8_t(((p >> 5) & 0x3F) << 2), uint8_t((p >> 11) << 3)};
            std::fwrite(bgr, 1, 3, file);
        }
    std::fclose(file);
}
bool visible(lv_obj_t *o) {
    for (; o; o = lv_obj_get_parent(o)) if (lv_obj_is_hidden(o)) return false;
    return true;
}
void labels(lv_obj_t *object, const char *where) {
    if (!visible(object)) return;
    if (lv_obj_check_type(object, &lv_label_class)) {
        const char *text = lv_label_get_text(object);
        lv_area_t area, parent;
        lv_obj_get_coords(object, &area);
        lv_obj_get_coords(lv_obj_get_parent(object), &parent);
        const auto *font = lv_obj_get_style_text_font(object, LV_PART_MAIN);
        const bool wraps = lv_label_get_long_mode(object) == LV_LABEL_LONG_MODE_WRAP;
        const int w = lv_obj_get_content_width(object), h = lv_obj_get_content_height(object);
        const auto size = ui::TextFit::measure(text, font, wraps ? w : LV_COORD_MAX);
        const bool dots = lv_label_get_long_mode(object) == LV_LABEL_LONG_MODE_DOTS;
        if (text && *text && lv_obj_get_style_width(object, LV_PART_MAIN) != LV_SIZE_CONTENT && (size.x > w || (wraps && size.y > h))) {
            if (dots) ++ellipses;
            else { ++clipped; failures += std::string(where) + ": clipped \"" + text + "\"\n"; }
        }
        if (area.x1 < 0 || area.y1 < 0 || area.x2 >= 320 || area.y2 >= 240 ||
            (!lv_obj_is_overflow_visible(lv_obj_get_parent(object)) &&
             (area.x1 < parent.x1 || area.y1 < parent.y1 || area.x2 > parent.x2 || area.y2 > parent.y2))) {
            ++clipped;
            failures += std::string(where) + ": outside \"" + (text ? text : "") + "\"\n";
        }
    }
    for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) labels(lv_obj_get_child(object, int32_t(i)), where);
}
void shot(const char *where) {
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
    labels(lv_screen_active(), where);
    ++shots;
    if (const char *directory = std::getenv("OPENOSC_SCREENSHOTS"))
        bmp(std::string(directory) + "/settings-" + i18n::code(i18n::language()) + "-" + std::to_string(shots) + ".bmp");
}
void page(ui::SettingsMenu &settings, const Preferences &prefs, const ui::MenuPalette &palette) {
    char where[96];
    for (unsigned row = 0; row < settings.count() || (!settings.count() && row == 0); row += 4) {
        lv_obj_clean(menu);
        ui::PropertyNavigator navigator;
        navigator.reset(row);
        const ui::SettingsProperties rows(settings, prefs, prefs.scope.runMode);
        if (settings.information()) ui::SettingsView(menu, palette).information(settings, {0x852018, 16u << 20, 12000u << 10, true});
        else ui::SettingsView(menu, palette).menu(settings, rows, navigator, tr(TextId::MsgSavedAtPowerOff));
        std::snprintf(where, sizeof where, "%s %s row %u", i18n::code(i18n::language()), settings.title(), row);
        shot(where);
        if (settings.information()) break;
    }
}
void walk(ui::SettingsMenu &settings, const Preferences &prefs, const ui::MenuPalette &palette, unsigned depth) {
    page(settings, prefs, palette);
    if (depth > 4) return;
    for (unsigned row = 0; row < settings.count(); ++row) {
        if (settings.entry(row).child == ui::SettingsPage::Count) continue;
        settings.enter(row);
        walk(settings, prefs, palette, depth + 1);
        settings.back();
    }
}
} // namespace

void setUp() {}
void tearDown() { i18n::select(i18n::English); }

void test_short_settings_path_uses_ascii_ellipsis() {
    ui::SettingsMenu settings;
    settings.open(ui::SettingsPage::ScopeKeys, ui::SettingsAction::AutoKey);
    char path[96];
    TEST_ASSERT_EQUAL_UINT(1, settings.path(path, sizeof path, 1));
    TEST_ASSERT_EQUAL_INT(0, std::strncmp(path, "... / ", 6));
}

void test_every_settings_page_in_every_language() {
    ui::MenuPalette palette;
    palette.surface = 0x0f172a; palette.frame = 0x334155; palette.text = 0xe2e8f0; palette.secondary = 0x94a3b8;
    palette.selection = 0x1e293b; palette.accent = 0x38bdf8; palette.track = 0x334155; palette.knob = 0xe2e8f0; palette.knobOn = 0x0f172a;
    ui::TextDiagnostics::clear();
    for (unsigned l = 0; l < i18n::languageCount(); ++l) {
        TEST_ASSERT_TRUE(i18n::select(uint8_t(l)));
        Preferences prefs;
        prefs.language = uint8_t(l);
        ui::SettingsMenu settings;
        settings.open();
        walk(settings, prefs, palette, 0);
        for (unsigned option = 1; option < 4; ++option) { // Adjustment pop-ups' other values: DMM, Scope, Both (GitHub #418).
            Preferences chosen = prefs;
            settings.open(ui::SettingsPage::Display, ui::SettingsAction::AdjustmentPopups);
            ui::SettingsProperties choices(settings, chosen, chosen.scope.runMode);
            TEST_ASSERT_TRUE(choices.choose(settings.selected(), option));
            page(settings, choices.preferences(), palette);
        }
        settings.open(); // The Language list open, in each language's own name.
        unsigned row = 0;
        while (settings.entry(row).action != ui::SettingsAction::Language) ++row;
        ui::PropertyNavigator navigator;
        navigator.reset(row);
        ui::SettingsProperties rows(settings, prefs, prefs.scope.runMode);
        TEST_ASSERT_EQUAL(int(ui::PropertyNavigator::Outcome::None), int(navigator.keys(Keypad::Menu, rows)));
        TEST_ASSERT_EQUAL(int(ui::PropertyNavigator::Mode::Choice), int(navigator.mode()));
        char name[48];
        for (unsigned i = 0; i < i18n::languageCount(); ++i) {
            rows.optionName(row, i, name, sizeof name);
            TEST_ASSERT_EQUAL_STRING(i18n::nativeName(uint8_t(i)), name);
        }
    }
    unsigned critical = 0;
    for (unsigned i = 0; i < ui::TextDiagnostics::count(); ++i) {
        const auto &r = ui::TextDiagnostics::at(i);
        if (r.outcome == ui::TextChoice::Outcome::Overflow) {
            ++critical;
            failures += std::string(i18n::code(r.language)) + " " + r.component + ": does not fit \"" + r.text + "\"\n";
        }
        if (r.outcome == ui::TextChoice::Outcome::Ellipsis)
            std::printf("ellipsis (allowed for a name): %s %s \"%s\"\n", i18n::code(r.language), r.component, r.text);
    }
    std::printf("%u Settings pages drawn in %u languages, %u labels ended in an ellipsis\n", shots, i18n::languageCount(), ellipses);
    TEST_ASSERT_GREATER_THAN_UINT(20 * i18n::languageCount(), shots);
    if (critical || clipped) TEST_FAIL_MESSAGE(failures.c_str());
}

void test_dmm_function_memory_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::Display, Action::MeterRememberFunction);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::MeterRememberFunction), int(settings.entry(row).action));

    Preferences initial, decoded;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Toggle), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(0, rows.option(row));
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned option : {1u, 0u}) {
        TEST_ASSERT_TRUE(rows.choose(row, option));
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_EQUAL(option != 0, std::strstr(json, "\"remember_function\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(option != 0, decoded.meterRememberFunction);
    }
}

// GitHub #395, #418: Settings > Display > Adjustment pop-ups, right after Swap CH1/CH2: Off, DMM, Scope or
// Both, Off by default. Off leaves both keys out (older builds never see them); Both writes the Scope's key
// as older builds did, which they read as both screens; a file without the DMM's key keeps that meaning.
// A non-boolean value refuses the file; a missing one keeps Off and every other key of the file.
void test_adjustment_popups_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::Display, Action::AdjustmentPopups);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::AdjustmentPopups), int(settings.entry(row).action));
    TEST_ASSERT_EQUAL(int(Action::SwapChannels), int(settings.entry(row - 1).action));
    TEST_ASSERT_EQUAL(int(TextId::SettingsAdjustmentPopups), int(settings.entry(row).name));

    Preferences initial, decoded;
    TEST_ASSERT_FALSE(initial.scopeAdjustmentPopups);
    TEST_ASSERT_FALSE(initial.meterAdjustmentPopups);
    initial.swapChannels = 1;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Choice), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(4, rows.options(row));
    TEST_ASSERT_EQUAL_UINT(0, rows.option(row));
    const char *names[] = {"Off", "DMM", "Scope", "Both"};
    char name[24];
    for (unsigned option = 0; option < 4; ++option) {
        rows.optionName(row, option, name, sizeof name);
        TEST_ASSERT_EQUAL_STRING(names[option], name);
    }
    struct Case { unsigned option; bool scope, meter, scopeKey, meterKey; };
    static char json[PreferencesJson::MaxBytes + 1];
    for (const Case c : {Case{1, false, true, false, true}, Case{2, true, false, true, true}, Case{3, true, true, true, true},
                         Case{0, false, false, false, false}}) {
        TEST_ASSERT_TRUE(rows.choose(row, c.option));
        TEST_ASSERT_EQUAL_UINT(c.option, rows.option(row));
        TEST_ASSERT_EQUAL(c.scope, rows.preferences().scopeAdjustmentPopups);
        TEST_ASSERT_EQUAL(c.meter, rows.preferences().meterAdjustmentPopups);
        rows.value(row, name, sizeof name);
        TEST_ASSERT_EQUAL_STRING(names[c.option], name);
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_EQUAL(c.scopeKey, std::strstr(json, "\"scope_adjustment_popups\"") != nullptr);
        TEST_ASSERT_EQUAL(c.meterKey, std::strstr(json, "\"dmm_adjustment_popups\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(c.scope, decoded.scopeAdjustmentPopups);
        TEST_ASSERT_EQUAL(c.meter, decoded.meterAdjustmentPopups);
        TEST_ASSERT_EQUAL_UINT(1, decoded.swapChannels); // The neighbouring setting stays as it was.
    }
    const char on[] = R"({"schema":1,"display":{"brightness":41,"scope_adjustment_popups":true}})"; // Older On: both.
    TEST_ASSERT_TRUE(PreferencesJson::parse(on, sizeof on - 1, decoded));
    TEST_ASSERT_TRUE(decoded.scopeAdjustmentPopups);
    TEST_ASSERT_TRUE(decoded.meterAdjustmentPopups);
    TEST_ASSERT_EQUAL_UINT(41, decoded.brightness);
    const char off[] = R"({"schema":1,"display":{"brightness":41,"scope_adjustment_popups":false}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(off, sizeof off - 1, decoded));
    TEST_ASSERT_FALSE(decoded.scopeAdjustmentPopups);
    TEST_ASSERT_FALSE(decoded.meterAdjustmentPopups);
    const char older[] = R"({"schema":1,"display":{"brightness":41}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(older, sizeof older - 1, decoded));
    TEST_ASSERT_FALSE(decoded.scopeAdjustmentPopups);
    TEST_ASSERT_FALSE(decoded.meterAdjustmentPopups);
    const char meter[] = R"({"schema":1,"display":{"brightness":41,"dmm_adjustment_popups":true}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(meter, sizeof meter - 1, decoded));
    TEST_ASSERT_FALSE(decoded.scopeAdjustmentPopups);
    TEST_ASSERT_TRUE(decoded.meterAdjustmentPopups);
    const char numeric[] = R"({"schema":1,"display":{"brightness":41,"scope_adjustment_popups":1}})";
    TEST_ASSERT_FALSE(PreferencesJson::parse(numeric, sizeof numeric - 1, decoded));
    const char meterNumeric[] = R"({"schema":1,"display":{"brightness":41,"dmm_adjustment_popups":1}})";
    TEST_ASSERT_FALSE(PreferencesJson::parse(meterNumeric, sizeof meterNumeric - 1, decoded));
}

void test_scope_keep_zoom_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::ScopeKeys, Action::KeepScopeZoom);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::KeepScopeZoom), int(settings.entry(row).action));

    Preferences initial, decoded;
    initial.scope.keys.automatic = ScopeKeys::Auto::Classic;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Toggle), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(0, rows.option(row));
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned option : {1u, 0u}) {
        TEST_ASSERT_TRUE(rows.choose(row, option));
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_EQUAL(option != 0, std::strstr(json, "\"keep_zoom\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(option != 0, decoded.scope.keys.keepZoom);
        TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Classic), int(decoded.scope.keys.automatic));
    }
}

// Issue #317: Settings > Display > Scope shortcuts > Invert scale keys, after Keep zoom and before Back.
// Off by default and absent from the file while off (older builds never see the key); a malformed or
// missing value keeps Off and every other key of the file.
void test_scope_invert_scale_keys_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::ScopeKeys, Action::InvertScaleKeys);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::InvertScaleKeys), int(settings.entry(row).action));
    TEST_ASSERT_TRUE(row > 0);
    TEST_ASSERT_EQUAL(int(Action::KeepScopeZoom), int(settings.entry(row - 1).action));
    TEST_ASSERT_EQUAL(int(Action::Back), int(settings.entry(row + 1).action));

    Preferences initial, decoded;
    TEST_ASSERT_FALSE(initial.scope.keys.invertScale);
    initial.scope.keys.automatic = ScopeKeys::Auto::Classic;
    initial.scope.keys.keepZoom = true;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Toggle), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(2, rows.options(row));
    TEST_ASSERT_EQUAL_UINT(0, rows.option(row));
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned option : {1u, 0u}) {
        TEST_ASSERT_TRUE(rows.choose(row, option));
        TEST_ASSERT_EQUAL(option != 0, rows.preferences().scope.keys.invertScale);
        TEST_ASSERT_EQUAL_UINT(option, rows.option(row));
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_EQUAL(option != 0, std::strstr(json, "\"invert_scale\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(option != 0, decoded.scope.keys.invertScale);
        TEST_ASSERT_TRUE(decoded.scope.keys.keepZoom); // The neighbouring keys stay as they were.
        TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Classic), int(decoded.scope.keys.automatic));
        TEST_ASSERT_TRUE(decoded.scope.keys == rows.preferences().scope.keys);
    }
    // ScopeKeys::operator== sees the new field (the settings flow compares before saving).
    ScopeKeys a, b;
    b.invertScale = true;
    TEST_ASSERT_FALSE(a == b);

    // A file from before #317 (no key) and malformed values: Off, and the rest of the file loads.
    const char *values[] = {nullptr, "\"yes\"", "1", "null", "{}", "[true]"};
    for (const char *value : values) {
        const int bytes = value
            ? std::snprintf(json, sizeof json,
                  "{\"schema\":1,\"display\":{\"brightness\":41},\"scope\":{\"keys\":{\"auto\":\"classic\","
                  "\"f2_hold\":\"reset_zoom_pan\",\"keep_zoom\":true,\"invert_scale\":%s}}}", value)
            : std::snprintf(json, sizeof json,
                  "{\"schema\":1,\"display\":{\"brightness\":41},\"scope\":{\"keys\":{\"auto\":\"classic\","
                  "\"f2_hold\":\"reset_zoom_pan\",\"keep_zoom\":true}}}");
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, size_t(bytes), decoded));
        TEST_ASSERT_FALSE(decoded.scope.keys.invertScale);
        TEST_ASSERT_TRUE(decoded.scope.keys.keepZoom);
        TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Classic), int(decoded.scope.keys.automatic));
        TEST_ASSERT_EQUAL(int(ScopeKeys::Reset::ZoomPan), int(decoded.scope.keys.reset));
        TEST_ASSERT_EQUAL_UINT(41, decoded.brightness);
    }
    const char on[] = R"({"schema":1,"scope":{"keys":{"invert_scale":true}}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(on, sizeof on - 1, decoded));
    TEST_ASSERT_TRUE(decoded.scope.keys.invertScale);
    TEST_ASSERT_FALSE(decoded.scope.keys.keepZoom);
}

// Issue #348: Settings > Display > Scope shortcuts > AUTO vertical offset, right after AUTO key. Auto
// (centre each waveform) by default and absent from the file; Keep 0 V is saved as keep_offset true. A
// malformed or missing value keeps Auto and every other key of the file.
void test_scope_auto_offset_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::ScopeKeys, Action::AutoOffset);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::AutoOffset), int(settings.entry(row).action));
    TEST_ASSERT_EQUAL(int(TextId::SettingsAutoOffset), int(settings.entry(row).name));
    TEST_ASSERT_TRUE(row > 0);
    TEST_ASSERT_EQUAL(int(Action::AutoKey), int(settings.entry(row - 1).action));
    TEST_ASSERT_EQUAL(int(Action::ResetHold), int(settings.entry(row + 1).action));

    Preferences initial, decoded;
    TEST_ASSERT_FALSE(initial.scope.keys.keepOffset);
    initial.scope.keys.automatic = ScopeKeys::Auto::Classic;
    initial.scope.keys.invertScale = true;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Choice), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(2, rows.options(row));
    TEST_ASSERT_EQUAL_UINT(0, rows.option(row));
    char name[32];
    rows.optionName(row, 0, name, sizeof name);
    TEST_ASSERT_EQUAL_STRING("Auto", name);
    rows.optionName(row, 1, name, sizeof name);
    TEST_ASSERT_EQUAL_STRING("Keep 0 V", name);
    TEST_ASSERT_FALSE(rows.choose(row, 2));
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned option : {1u, 0u}) {
        TEST_ASSERT_TRUE(rows.choose(row, option));
        TEST_ASSERT_EQUAL(option != 0, rows.preferences().scope.keys.keepOffset);
        TEST_ASSERT_EQUAL_UINT(option, rows.option(row));
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_EQUAL(option != 0, std::strstr(json, "\"keep_offset\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(option != 0, decoded.scope.keys.keepOffset);
        TEST_ASSERT_TRUE(decoded.scope.keys.invertScale); // The neighbouring keys stay as they were.
        TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Classic), int(decoded.scope.keys.automatic));
        TEST_ASSERT_TRUE(decoded.scope.keys == rows.preferences().scope.keys);
    }
    // ScopeKeys::operator== sees the new field (the settings flow compares before saving).
    ScopeKeys a, b;
    b.keepOffset = true;
    TEST_ASSERT_FALSE(a == b);

    // A file from before #348 (no key) and malformed values: Auto, and the rest of the file loads.
    const char *values[] = {nullptr, "false", "\"keep\"", "1", "null", "{}", "[true]"};
    for (const char *value : values) {
        const int bytes = value
            ? std::snprintf(json, sizeof json,
                  "{\"schema\":1,\"display\":{\"brightness\":41},\"scope\":{\"keys\":{\"auto\":\"classic\","
                  "\"keep_zoom\":true,\"keep_offset\":%s}}}", value)
            : std::snprintf(json, sizeof json,
                  "{\"schema\":1,\"display\":{\"brightness\":41},\"scope\":{\"keys\":{\"auto\":\"classic\",\"keep_zoom\":true}}}");
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, size_t(bytes), decoded));
        TEST_ASSERT_FALSE(decoded.scope.keys.keepOffset);
        TEST_ASSERT_TRUE(decoded.scope.keys.keepZoom);
        TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Classic), int(decoded.scope.keys.automatic));
        TEST_ASSERT_EQUAL_UINT(41, decoded.brightness);
    }
    const char on[] = R"({"schema":1,"scope":{"keys":{"keep_offset":true}}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(on, sizeof on - 1, decoded));
    TEST_ASSERT_TRUE(decoded.scope.keys.keepOffset);
    TEST_ASSERT_FALSE(decoded.scope.keys.keepZoom);
    TEST_ASSERT_EQUAL(int(ScopeKeys::Auto::Quick), int(decoded.scope.keys.automatic));
}

// Issue #362: Settings > Device > Power > 1 kHz reference, after Generator at startup. On by default; the
// toggle changes only the automatic reference square, never the manual generator settings, and is saved.
void test_power_generator_reference_setting_round_trip() {
    using Page = ui::SettingsPage;
    using Action = ui::SettingsAction;
    ui::SettingsMenu settings;
    settings.open(Page::Power, Action::GeneratorReference);
    const auto row = settings.selected();
    TEST_ASSERT_EQUAL(int(Action::GeneratorReference), int(settings.entry(row).action));
    TEST_ASSERT_TRUE(row > 0);
    TEST_ASSERT_EQUAL(int(Action::GeneratorStartup), int(settings.entry(row - 1).action));
    TEST_ASSERT_EQUAL(int(TextId::SettingsGeneratorReference), int(settings.entry(row).name));

    Preferences initial, decoded;
    TEST_ASSERT_TRUE(initial.generatorReference != 0);
    initial.generatorStartup = 1;
    initial.generatorLastOutput = 1;
    ui::SettingsProperties rows(settings, initial, initial.scope.runMode);
    TEST_ASSERT_EQUAL(int(ui::PropertyKind::Toggle), int(rows.kind(row)));
    TEST_ASSERT_EQUAL_UINT(2, rows.options(row));
    TEST_ASSERT_EQUAL_UINT(1, rows.option(row));
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned option : {0u, 1u}) {
        TEST_ASSERT_TRUE(rows.choose(row, option));
        TEST_ASSERT_EQUAL(option != 0, rows.preferences().generatorReference != 0);
        TEST_ASSERT_EQUAL_UINT(option, rows.option(row));
        TEST_ASSERT_EQUAL_UINT(1, rows.preferences().generatorStartup); // The manual generator's settings stay.
        TEST_ASSERT_EQUAL_UINT(1, rows.preferences().generatorLastOutput);
        const size_t bytes = PreferencesJson::encode(rows.preferences(), json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL(option != 0, decoded.generatorReference != 0);
        TEST_ASSERT_EQUAL_UINT(1, decoded.generatorStartup);
    }
    TEST_ASSERT_FALSE(rows.choose(row, 2));
}

void test_thermocouple_settings_keep_the_selected_curve() {
    using dmm::ThermocoupleType;
    Preferences settings, decoded;
    settings.meter.temperature = {-450, true, dmm::JunctionSource::Manual};
    static char json[PreferencesJson::MaxBytes + 1];
    for (unsigned type = 0; type < unsigned(ThermocoupleType::Count); ++type) {
        settings.meter.temperature.type = ThermocoupleType(type);
        const size_t bytes = PreferencesJson::encode(settings, json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        const char *temperature = std::strstr(json, "\"temperature\":");
        TEST_ASSERT_NOT_NULL(temperature);
        TEST_ASSERT_EQUAL(type != unsigned(ThermocoupleType::K), std::strstr(temperature, "\"type\"") != nullptr);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_TRUE(decoded.meter.temperature == settings.meter.temperature);
    }
    const char upper[] = R"({"schema":1,"multimeter":{"temperature":{"junction_deci_c":250,"type":"B"}}})";
    TEST_ASSERT_TRUE(PreferencesJson::parse(upper, sizeof upper - 1, decoded));
    TEST_ASSERT_TRUE(decoded.meter.temperature.configured());
    TEST_ASSERT_EQUAL_UINT8(unsigned(ThermocoupleType::B), unsigned(decoded.meter.temperature.type));
    for (const char *type : {"\"unknown\"", "\"b\\u0000x\"", "null", "3"}) {
        const int bytes = std::snprintf(json, sizeof json,
            "{\"schema\":1,\"display\":{\"brightness\":41},\"multimeter\":{\"temperature\":"
            "{\"junction_deci_c\":250,\"fahrenheit\":true,\"source\":\"live\",\"type\":%s}}}", type);
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_EQUAL_UINT(41, decoded.brightness);
        TEST_ASSERT_TRUE(decoded.meter.temperature.fahrenheit);
        TEST_ASSERT_FALSE(decoded.meter.temperature.configured());
    }
}

void test_voltage_warning_settings_round_trip() {
    static char json[PreferencesJson::MaxBytes + 1];
    Preferences settings, decoded;
    // The defaults (GitHub #327: on, 60 V DC, 30 V AC, the sign only: the reading keeps its colour) are
    // not written: older builds never see the key.
    constexpr uint8_t Own = ColorValue::Inherit;
    TEST_ASSERT_TRUE(settings.meter.voltageWarning == dmm::VoltageWarning{});
    TEST_ASSERT_EQUAL_UINT8(Own, settings.meter.voltageWarningColor);
    size_t bytes = PreferencesJson::encode(settings, json, sizeof json);
    TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
    TEST_ASSERT_NULL(std::strstr(json, "\"voltage_warning\""));
    const struct { bool enabled; uint8_t dc, ac, color; } cases[] = {
        {false, 120, 50, ColorCatalog::Amber},
        {true, dmm::VoltageWarning::MinVolts, dmm::VoltageWarning::MaxVolts, Own},
        {true, 60, 30, ColorCatalog::Red}, // Only the colour differs: still written.
    };
    for (const auto &c : cases) {
        settings.meter.voltageWarning = {c.enabled, c.dc, c.ac};
        settings.meter.voltageWarningColor = c.color;
        TEST_ASSERT_TRUE(settings.valid());
        bytes = PreferencesJson::encode(settings, json, sizeof json);
        TEST_ASSERT_GREATER_THAN_UINT(0, bytes);
        TEST_ASSERT_NOT_NULL(std::strstr(json, "\"voltage_warning\""));
        TEST_ASSERT_TRUE(PreferencesJson::parse(json, bytes, decoded));
        TEST_ASSERT_TRUE(decoded.meter.voltageWarning == settings.meter.voltageWarning);
        TEST_ASSERT_EQUAL_UINT8(c.color, decoded.meter.voltageWarningColor);
    }
    // A file from before #327 and malformed values: each element keeps its default alone, and the rest
    // of the file loads (an out-of-range threshold, a custom RGB the setting cannot hold, a wrong type).
    const struct { const char *value; bool enabled; uint8_t dc, ac, color; } files[] = {
        {nullptr, true, 60, 30, Own},
        {"[false,100,40,\"blue\"]", false, 100, 40, ColorCatalog::Blue},
        {"[false,9,251,\"#112233\"]", false, 60, 30, Own},
        {"[1,\"70\",33,\"red\"]", true, 60, 33, ColorCatalog::Red},
        {"[true,60,30,\"default\"]", true, 60, 30, Own},
        {"[true,60,30,\"pink\"]", true, 60, 30, Own}, // An unknown name keeps the default.
        {"[false]", false, 60, 30, Own},
        {"{\"enabled\":false}", true, 60, 30, Own},
        {"true", true, 60, 30, Own},
        {"null", true, 60, 30, Own},
    };
    for (const auto &f : files) {
        const int length = f.value
            ? std::snprintf(json, sizeof json, "{\"schema\":1,\"display\":{\"brightness\":41},\"multimeter\":{\"bar_scale_unit\":false,"
                                               "\"voltage_warning\":%s}}", f.value)
            : std::snprintf(json, sizeof json, "{\"schema\":1,\"display\":{\"brightness\":41},\"multimeter\":{\"bar_scale_unit\":false}}");
        TEST_ASSERT_TRUE_MESSAGE(PreferencesJson::parse(json, size_t(length), decoded), f.value ? f.value : "absent");
        TEST_ASSERT_EQUAL_UINT(41, decoded.brightness);
        TEST_ASSERT_FALSE(decoded.meter.barUnit);
        TEST_ASSERT_EQUAL_MESSAGE(f.enabled, decoded.meter.voltageWarning.enabled, f.value ? f.value : "absent");
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(f.dc, decoded.meter.voltageWarning.dcVolts, f.value ? f.value : "absent");
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(f.ac, decoded.meter.voltageWarning.acVolts, f.value ? f.value : "absent");
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(f.color, decoded.meter.voltageWarningColor, f.value ? f.value : "absent");
    }
}

int main() {
    lv_init();
    display = lv_display_create(320, 240);
    static uint16_t buffer[320 * 40];
    lv_display_set_buffers(display, buffer, nullptr, sizeof buffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x0b1120), 0);
    menu = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(menu);
    lv_obj_set_pos(menu, 8, 22);
    lv_obj_set_size(menu, 304, 182);
    lv_obj_set_style_bg_color(menu, lv_color_hex(0x0f172a), 0);
    lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(menu, 1, 0);
    lv_obj_set_style_border_color(menu, lv_color_hex(0x334155), 0);
    lv_obj_set_scrollable(menu, false);
    UNITY_BEGIN();
    RUN_TEST(test_short_settings_path_uses_ascii_ellipsis);
    RUN_TEST(test_every_settings_page_in_every_language);
    RUN_TEST(test_dmm_function_memory_setting_round_trip);
    RUN_TEST(test_adjustment_popups_setting_round_trip);
    RUN_TEST(test_scope_keep_zoom_setting_round_trip);
    RUN_TEST(test_scope_invert_scale_keys_setting_round_trip);
    RUN_TEST(test_scope_auto_offset_setting_round_trip);
    RUN_TEST(test_power_generator_reference_setting_round_trip);
    RUN_TEST(test_thermocouple_settings_keep_the_selected_curve);
    RUN_TEST(test_voltage_warning_settings_round_trip);
    return UNITY_END();
}
