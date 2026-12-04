// The FFT view's labels and its level cursor tags (include/openosc/ui/scope/spectrum_labels.hpp).
#include "openosc/ui/scope/spectrum_labels.hpp"
#include <cstdio>
#include <initializer_list>
#include <unity.h>

using namespace openosc::plot;

void setUp() {}
void tearDown() {}

namespace {
constexpr int TagWidth = 11; // "a" or "b": textWidth 7 plus the tag box's 4 (Painter::tag).
// Box widths (textWidth + 2) spanning the real texts in the 12 px UI font: the captions (window
// Rect to Blackman, N2048), the frequency ends (0 Hz to a 5-digit MHz span) and linear scale ends.
constexpr int Captions[] = {137, 142, 166, 168}, Lows[] = {24, 48, 55, 58}, Highs[] = {45, 52, 59}, Linear[] = {30, 46, 59};

bool meetsAny(const SpectrumLabels &l, const LabelBox &tag) {
    for (const auto *box : {&l.caption, &l.low, &l.high, &l.top, &l.bottom, &l.thd})
        if (tag.overlaps(*box)) return true;
    return false;
}
// Every level cursor row on a plot, its tag asked for as Painter::cursors() does.
void sweep(const SpectrumLabels &l, int width, int height) {
    const int w = width - 1, h = height - 1;
    for (int a = 0; a <= h; ++a) {
        const int y = a + 1 < h - 14 ? a + 1 : h - 14;
        const auto p = l.level(w - 14, y, TagWidth);
        char where[64];
        std::snprintf(where, sizeof where, "plot %dx%d, row %s, cursor %d", width, height, l.row ? "one" : "two", a);
        TEST_ASSERT_FALSE_MESSAGE(meetsAny(l, {p.x, p.y, TagWidth}), where);
        TEST_ASSERT_TRUE_MESSAGE(p.x >= 0 && p.x <= w - 14, where);
        // Never above the row asked for (under its line), inside the plot.
        TEST_ASSERT_TRUE_MESSAGE(p.y >= l.noteRows && p.y + LabelBox::Height <= height, where);
        if (l.thd.empty()) TEST_ASSERT_TRUE_MESSAGE(p.y >= y, where);
        if (y >= l.noteRows && !meetsAny(l, {w - 14, y, TagWidth})) TEST_ASSERT_EQUAL_INT_MESSAGE(y, p.y, where);
    }
}
} // namespace

void test_boxes_overlap_only_when_they_share_pixels() {
    const LabelBox a{10, 10, 20};
    TEST_ASSERT_TRUE(a.overlaps({29, 23, 5}));
    TEST_ASSERT_FALSE(a.overlaps({30, 10, 5}));  // Starts right of it.
    TEST_ASSERT_FALSE(a.overlaps({10, 24, 20})); // Starts below its 14 rows.
    TEST_ASSERT_FALSE(a.overlaps({10, 10, 0}));  // An empty box meets nothing.
    TEST_ASSERT_FALSE(LabelBox{}.overlaps(a));
}

void test_one_top_line_on_the_stock_plot() {
    const auto l = SpectrumLabels::of(300, 156, 168, 58, 58, true, 0);
    TEST_ASSERT_TRUE(l.row);
    TEST_ASSERT_EQUAL_INT((300 - 168) / 2, l.caption.x);
    TEST_ASSERT_EQUAL_INT(2, l.caption.y);
    TEST_ASSERT_EQUAL_INT(4, l.low.x);
    TEST_ASSERT_EQUAL_INT(300 - 58 - 2, l.high.x);
    TEST_ASSERT_EQUAL_INT(2, l.high.y);
    TEST_ASSERT_EQUAL_INT(300 - 12, l.top.x);
    TEST_ASSERT_EQUAL_INT(17, l.top.y);
    TEST_ASSERT_EQUAL_INT(300 - 24, l.bottom.x);
    TEST_ASSERT_EQUAL_INT(156 - 28, l.bottom.y);
}

void test_caption_moves_clear_of_a_wide_end() {
    // Centred it would start at 81; the span's end needs 8 pixels before it.
    const auto l = SpectrumLabels::of(300, 156, 138, 24, 90, true, 0);
    TEST_ASSERT_TRUE(l.row);
    TEST_ASSERT_EQUAL_INT(300 - 90 - 8 - 138, l.caption.x);
}

void test_two_lines_when_the_top_line_is_full() {
    const auto l = SpectrumLabels::of(240, 156, 166, 55, 58, true, 0);
    TEST_ASSERT_FALSE(l.row);
    TEST_ASSERT_EQUAL_INT(4, l.caption.x);
    TEST_ASSERT_EQUAL_INT(17, l.low.y);
    TEST_ASSERT_EQUAL_INT(17, l.high.y);
    TEST_ASSERT_EQUAL_INT(32, l.top.y);
}

void test_linear_scale_has_no_bottom_end() {
    const auto l = SpectrumLabels::of(300, 156, 142, 24, 52, false, 46);
    TEST_ASSERT_EQUAL_INT(300 - 46 - 2, l.top.x);
    TEST_ASSERT_EQUAL_INT(46, l.top.width);
    TEST_ASSERT_TRUE(l.bottom.empty());
}

void test_scale_ends_clear_each_other_on_short_plots() {
    const auto l = SpectrumLabels::of(151, 60, 133, 24, 48, true, 0);
    TEST_ASSERT_FALSE(l.row);
    TEST_ASSERT_FALSE(l.top.overlaps(l.bottom));
    TEST_ASSERT_TRUE(l.bottom.y + LabelBox::Height <= 60);
    for (int height : {60, 76})
        for (bool dbfs : {true, false})
            sweep(SpectrumLabels::of(151, height, 133, 24, 48, dbfs, 46), 151, height);
}

void test_headings_and_level_cursors_clear_the_visible_note() {
    constexpr int noteRows = 14;
    const auto normal = SpectrumLabels::of(300, 156, 142, 24, 52, true, 0);
    const auto withNote = SpectrumLabels::of(300, 156, 142, 24, 52, true, 0, noteRows);
    TEST_ASSERT_EQUAL_INT(normal.caption.y + noteRows, withNote.caption.y);
    TEST_ASSERT_EQUAL_INT(normal.low.y + noteRows, withNote.low.y);
    TEST_ASSERT_EQUAL_INT(normal.high.y + noteRows, withNote.high.y);
    TEST_ASSERT_EQUAL_INT(normal.top.y + noteRows, withNote.top.y);
    TEST_ASSERT_EQUAL_INT(normal.bottom.y, withNote.bottom.y);
    for (bool dbfs : {true, false}) {
        const auto split = SpectrumLabels::of(181, 91, 133, 24, 48, dbfs, 46, noteRows);
        TEST_ASSERT_FALSE(split.row);
        TEST_ASSERT_TRUE(split.caption.y >= noteRows);
        TEST_ASSERT_TRUE(split.level(166, 1, TagWidth).y >= noteRows);
        sweep(split, 181, 91);
    }
}

void test_a_clear_tag_stays_beside_its_line() {
    const auto l = SpectrumLabels::of(300, 156, 142, 24, 52, true, 0);
    const auto p = l.level(285, 70, TagWidth);
    TEST_ASSERT_EQUAL_INT(285, p.x);
    TEST_ASSERT_EQUAL_INT(70, p.y);
}

void test_a_tag_on_a_scale_end_moves_left_of_it() {
    const auto l = SpectrumLabels::of(300, 156, 142, 24, 52, true, 0);
    TEST_ASSERT_EQUAL_INT(300 - 12 - TagWidth - 1, l.level(285, 20, TagWidth).x);  // On "0".
    TEST_ASSERT_EQUAL_INT(300 - 24 - TagWidth - 1, l.level(285, 125, TagWidth).x); // On "-80".
}

void test_a_tag_in_the_top_line_goes_under_it() {
    // A cursor near 0 dBFS: under the top line (the span's end), left of "0".
    const auto l = SpectrumLabels::of(300, 156, 168, 58, 58, true, 0);
    const auto p = l.level(285, 1, TagWidth);
    TEST_ASSERT_EQUAL_INT(16, p.y);
    TEST_ASSERT_EQUAL_INT(300 - 12 - TagWidth - 1, p.x);
}

void test_level_tags_clear_every_label() {
    // The stock 300-column plot (156 rows, 92 in the decoder's split view) and narrower custom ones.
    for (int width : {300, 240, 200})
        for (int height : {156, 92})
            for (int caption : Captions)
                for (int low : Lows)
                    for (int high : Highs) {
                        sweep(SpectrumLabels::of(width, height, caption, low, high, true, 0), width, height);
                        for (int linear : Linear)
                            sweep(SpectrumLabels::of(width, height, caption, low, high, false, linear), width, height);
                    }
}

void test_two_tags_never_meet() {
    // Every pair of level cursor rows, with one top line (span end 58) and two (59): the tags keep
    // clear of the labels and of each other, inside the plot.
    for (int height : {156, 92})
        for (int high : {58, 59})
            for (bool dbfs : {true, false}) {
                const int width = 300, w = width - 1, h = height - 1;
                const auto l = SpectrumLabels::of(width, height, 168, 58, high, dbfs, 59);
                TEST_ASSERT_EQUAL(high == 58, l.row);
                for (int a = 0; a <= h; ++a)
                    for (int b = 0; b <= h; ++b) {
                        const int ya = a + 1 < h - 14 ? a + 1 : h - 14, yb = b + 1 < h - 14 ? b + 1 : h - 14;
                        const auto p = l.levels(w - 14, ya, yb, TagWidth);
                        const LabelBox ta{p.a.x, p.a.y, TagWidth}, tb{p.b.x, p.b.y, TagWidth};
                        char where[64];
                        std::snprintf(where, sizeof where, "plot 300x%d, span end %d, a %d, b %d", height, high, a, b);
                        TEST_ASSERT_FALSE_MESSAGE(ta.overlaps(tb), where);
                        TEST_ASSERT_FALSE_MESSAGE(meetsAny(l, ta), where);
                        TEST_ASSERT_FALSE_MESSAGE(meetsAny(l, tb), where);
                        TEST_ASSERT_TRUE_MESSAGE(tb.x >= 0 && tb.y + LabelBox::Height <= height, where);
                    }
            }
}

void test_a_tag_clear_of_a_two_line_top_stays() {
    // Two top lines leave the right edge of the first line free: a tag there keeps its row.
    const auto l = SpectrumLabels::of(300, 156, 168, 58, 59, true, 0);
    TEST_ASSERT_FALSE(l.row);
    TEST_ASSERT_EQUAL_INT(1, l.level(285, 1, TagWidth).y);
}

void test_tags_near_the_top_sit_side_by_side() {
    // Lines at 0 and -3 dBFS: both under the top line, b left of a.
    const auto l = SpectrumLabels::of(300, 156, 168, 58, 58, true, 0);
    const auto p = l.levels(285, 1, 6, TagWidth);
    TEST_ASSERT_EQUAL_INT(16, p.a.y);
    TEST_ASSERT_EQUAL_INT(16, p.b.y);
    TEST_ASSERT_EQUAL_INT(p.a.x - TagWidth - 1, p.b.x);
}

void test_thd_keeps_clear_of_the_scale_and_tags() {
    for (int width : {151, 181, 240, 300})
        for (int note : {0, 14})
            for (int tw : {45, 94, 111})
                for (bool dbfs : {true, false}) {
                    const auto l = SpectrumLabels::of(width, 92, 133, 24, 48, dbfs, 59, note, tw);
                    TEST_ASSERT_FALSE(l.thd.empty());
                    for (const auto *label : {&l.caption, &l.low, &l.high, &l.top, &l.bottom})
                        TEST_ASSERT_FALSE(l.thd.overlaps(*label));
                    for (int x = 2; x + 12 <= width; ++x) {
                        const int y = l.frequencyY(x, note + 32, 12);
                        TEST_ASSERT_FALSE(meetsAny(l, {x, y, 12}));
                        TEST_ASSERT_TRUE(y >= note && y + LabelBox::Height <= 92);
                    }
                    sweep(l, width, 92);
                    for (int a = 0; a <= 77; ++a)
                        for (int b = 0; b <= 77; ++b) {
                            const auto tags = l.levels(width - 15, a, b, TagWidth);
                            const LabelBox ta{tags.a.x, tags.a.y, TagWidth}, tb{tags.b.x, tags.b.y, TagWidth};
                            TEST_ASSERT_FALSE(meetsAny(l, ta));
                            TEST_ASSERT_FALSE(meetsAny(l, tb));
                            TEST_ASSERT_FALSE(ta.overlaps(tb));
                        }
                }
}

void test_overlay_thd_leaves_the_average_mark_clear() {
    const auto l = SpectrumLabels::of(181, 92, 133, 24, 48, false, 59, 14, 98, false);
    TEST_ASSERT_FALSE(l.thd.overlaps({8, 78, 30})); // AVG in Painter::traces().
    TEST_ASSERT_FALSE(l.thd.overlaps(l.top));
    for (int x = 2; x + 12 <= 181; ++x)
        TEST_ASSERT_FALSE(meetsAny(l, {x, l.frequencyY(x, 12, 12), 12}));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_boxes_overlap_only_when_they_share_pixels);
    RUN_TEST(test_one_top_line_on_the_stock_plot);
    RUN_TEST(test_caption_moves_clear_of_a_wide_end);
    RUN_TEST(test_two_lines_when_the_top_line_is_full);
    RUN_TEST(test_linear_scale_has_no_bottom_end);
    RUN_TEST(test_scale_ends_clear_each_other_on_short_plots);
    RUN_TEST(test_headings_and_level_cursors_clear_the_visible_note);
    RUN_TEST(test_a_clear_tag_stays_beside_its_line);
    RUN_TEST(test_a_tag_on_a_scale_end_moves_left_of_it);
    RUN_TEST(test_a_tag_in_the_top_line_goes_under_it);
    RUN_TEST(test_level_tags_clear_every_label);
    RUN_TEST(test_two_tags_never_meet);
    RUN_TEST(test_tags_near_the_top_sit_side_by_side);
    RUN_TEST(test_a_tag_clear_of_a_two_line_top_stays);
    RUN_TEST(test_thd_keeps_clear_of_the_scale_and_tags);
    RUN_TEST(test_overlay_thd_leaves_the_average_mark_clear);
    return UNITY_END();
}
