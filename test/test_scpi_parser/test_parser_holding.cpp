// SCPI parser backpressure (src/scpi/parser.cpp): what holding() reports while commands wait for dispatch.
#include "openosc/scpi/parser.hpp"
#include <cstring>
#include <unity.h>

using openosc::scpi::Command;
using openosc::scpi::Parser;

namespace {
size_t feed(Parser &parser, const char *text) {
    size_t taken = 0;
    while (text[taken] && parser.feed(uint8_t(text[taken]))) ++taken;
    return taken;
}
} // namespace

void setUp() {}
void tearDown() {}

void test_a_fifth_command_behind_four_queued_is_held() {
    Parser parser;
    const char *queued = "TIM:SCAL?\nTRIG:POS?\nTRIG:STAT?\nTIM:SCAL?\n";
    TEST_ASSERT_EQUAL_size_t(std::strlen(queued), feed(parser, queued));
    TEST_ASSERT_TRUE(parser.holding());
    // The fifth line enters the parser up to its terminator, which waits for a free slot.
    TEST_ASSERT_EQUAL_size_t(9, feed(parser, "TRIG:POS?\n"));
    TEST_ASSERT_TRUE(parser.holding());
    Command command;
    TEST_ASSERT_TRUE(parser.take(command));
    TEST_ASSERT_FALSE(parser.holding());
    TEST_ASSERT_EQUAL_size_t(1, feed(parser, "\n"));
    TEST_ASSERT_TRUE(parser.holding());
}

void test_a_block_length_waits_for_the_commands_before_it() {
    Parser parser;
    feed(parser, "OUTP OFF\n");
    TEST_ASSERT_FALSE(parser.holding());
    // The last length digit decides the block's stage, so it waits until OUTP OFF is taken.
    TEST_ASSERT_EQUAL_size_t(std::strlen("SOUR:ARB:DATA #1"), feed(parser, "SOUR:ARB:DATA #13abc\n"));
    TEST_ASSERT_TRUE(parser.holding());
    Command command;
    TEST_ASSERT_TRUE(parser.take(command));
    TEST_ASSERT_FALSE(parser.holding());
}

void test_a_line_in_progress_is_not_held() {
    Parser parser;
    feed(parser, "TIM:SCA");
    TEST_ASSERT_FALSE(parser.holding());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_fifth_command_behind_four_queued_is_held);
    RUN_TEST(test_a_block_length_waits_for_the_commands_before_it);
    RUN_TEST(test_a_line_in_progress_is_not_held);
    return UNITY_END();
}
