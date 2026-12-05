// MAVLink decoder (src/decode/protocols/mavlink.cpp) on a synthetic UART line, MARK = 1: 1.152 MS/s at
// 57600 Bd, 20 points a bit, 8N1 (200 points a character). Frames are built with the decoder's own CRC
// engine (crcAccumulate) and CRC_EXTRA table, so a clean frame must verify and a corrupted one must not.
#include "openosc/decode/protocols/mavlink.hpp"
#include "openosc/decode/table_text.hpp"
#include <unity.h>
#include <cstring>
#include <string>
#include <vector>

using namespace openosc;
using namespace openosc::decoding;
using namespace openosc::decoding::protocols;

namespace {
constexpr uint32_t Bit = 20, Char = 10 * Bit; // 8N1: start + 8 data + stop.
ResultSet result;
using Bytes = std::vector<uint8_t>;

// A MAVLink v1 frame with its CRC, built from the decoder's own CRC (self-consistent: a clean frame
// verifies, matching what the firmware will see on a real link).
Bytes v1Frame(uint8_t seq, uint8_t sysid, uint8_t compid, uint8_t msgid, const Bytes &payload) {
    Bytes f = {MavlinkDecoder::StxV1, uint8_t(payload.size()), seq, sysid, compid, msgid};
    f.insert(f.end(), payload.begin(), payload.end());
    uint16_t crc = 0xFFFF;
    for (size_t i = 1; i < f.size(); ++i) crc = MavlinkDecoder::crcAccumulate(crc, f[i]);
    uint8_t extra;
    if (MavlinkDecoder::crcExtra(msgid, extra)) crc = MavlinkDecoder::crcAccumulate(crc, extra);
    f.push_back(uint8_t(crc));
    f.push_back(uint8_t(crc >> 8));
    return f;
}
Bytes v2Frame(uint8_t incompat, uint8_t seq, uint8_t sysid, uint8_t compid, uint32_t msgid, const Bytes &payload) {
    Bytes f = {MavlinkDecoder::StxV2, uint8_t(payload.size()), incompat, 0, seq, sysid, compid,
               uint8_t(msgid), uint8_t(msgid >> 8), uint8_t(msgid >> 16)};
    f.insert(f.end(), payload.begin(), payload.end());
    uint16_t crc = 0xFFFF;
    for (size_t i = 1; i < f.size(); ++i) crc = MavlinkDecoder::crcAccumulate(crc, f[i]);
    uint8_t extra;
    if (MavlinkDecoder::crcExtra(msgid, extra)) crc = MavlinkDecoder::crcAccumulate(crc, extra);
    f.push_back(uint8_t(crc));
    f.push_back(uint8_t(crc >> 8));
    if (incompat & MavlinkDecoder::IncompatSigned) f.insert(f.end(), MavlinkDecoder::SignatureBytes, 0xAB);
    return f;
}

struct Line {
    std::vector<uint8_t> levels;
    void hold(int level, uint32_t points) { levels.insert(levels.end(), points, uint8_t(level)); }
    void idle(uint32_t characters = 2) { hold(1, characters * Char); }
    void character(uint8_t value) { // 8N1, LSB first.
        hold(0, Bit);
        for (unsigned i = 0; i < 8; ++i) hold((value >> i) & 1, Bit);
        hold(1, Bit);
    }
    void bytes(const Bytes &b) { for (uint8_t v : b) character(v); }
    uint32_t points() const { return uint32_t(levels.size()); }
    std::vector<Transition> transitions(bool inverted) const {
        std::vector<Transition> out;
        for (uint32_t i = 1; i < levels.size(); ++i)
            if (levels[i] != levels[i - 1]) out.push_back({i, uint8_t(levels[i] ^ uint8_t(inverted)), 0});
        return out;
    }
};

void decode(const Line &line, const MavlinkOptions &o = MavlinkOptions{}, const Rational &fs = Rational{1152000, 1}) {
    MavlinkDecoder decoder;
    TEST_ASSERT_TRUE(decoder.configure(o, fs));
    result.reset(RecordKey{}, 0, Protocol::Mavlink);
    result.samplesPerSecond = fs;
    decoder.start(result, line.levels.front() ^ int(o.inverted));
    const auto t = line.transitions(o.inverted);
    decoder.feed(t.data(), unsigned(t.size()), result);
    decoder.finish(line.points(), result);
}

const DecodeEvent *firstOf(uint8_t kind) {
    for (unsigned i = 0; i < result.count(); ++i)
        if (result.event(i).kind == kind) return &result.event(i);
    return nullptr;
}
} // namespace

void setUp() { result.reset(RecordKey{}, 0, Protocol::Mavlink); }
void tearDown() {}

// The famous HEARTBEAT seed is pinned: a wrong table value would make every HEARTBEAT read "CRC bad".
void test_heartbeat_crc_extra() {
    uint8_t extra = 0;
    TEST_ASSERT_TRUE(MavlinkDecoder::crcExtra(0, extra));
    TEST_ASSERT_EQUAL_UINT8(50, extra);
    TEST_ASSERT_EQUAL_STRING("HEARTBEAT", MavlinkDecoder::messageName(0));
}

void test_v1_heartbeat() {
    Line line;
    line.idle();
    line.bytes(v1Frame(7, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9})); // HEARTBEAT, 9 payload bytes.
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT32(0, MavlinkDecoder::messageId(*e));
    TEST_ASSERT_FALSE(MavlinkDecoder::v2(*e));
    TEST_ASSERT_EQUAL_UINT(1, MavlinkDecoder::sysId(*e));
    TEST_ASSERT_EQUAL_UINT(1, MavlinkDecoder::compId(*e));
    TEST_ASSERT_EQUAL_UINT(7, MavlinkDecoder::sequence(*e));
    TEST_ASSERT_EQUAL_UINT(9, e->count);
    TEST_ASSERT_TRUE(MavlinkDecoder::crcChecked(*e));
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
    TEST_ASSERT_EQUAL_STRING("ok", TableText::code(*e));
}

void test_v2_frame() {
    Line line;
    line.idle();
    line.bytes(v2Frame(0, 42, 2, 200, 33, {0, 1, 2, 3, 4, 5, 6, 7})); // GLOBAL_POSITION_INT.
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_TRUE(MavlinkDecoder::v2(*e));
    TEST_ASSERT_EQUAL_UINT32(33, MavlinkDecoder::messageId(*e));
    TEST_ASSERT_EQUAL_UINT(2, MavlinkDecoder::sysId(*e));
    TEST_ASSERT_EQUAL_UINT(200, MavlinkDecoder::compId(*e));
    TEST_ASSERT_EQUAL_UINT(42, MavlinkDecoder::sequence(*e));
    TEST_ASSERT_FALSE(MavlinkDecoder::isSigned(*e));
    TEST_ASSERT_TRUE(MavlinkDecoder::crcChecked(*e));
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
}

void test_bad_crc() {
    Line line;
    line.idle();
    Bytes f = v1Frame(1, 1, 1, 0, {9, 8, 7, 6, 5, 4, 3, 2, 1});
    f.back() ^= 0xFF; // Corrupt the high CRC byte.
    line.bytes(f);
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_TRUE(MavlinkDecoder::crcChecked(*e));
    TEST_ASSERT_TRUE(e->flags & CheckFailed);
    TEST_ASSERT_EQUAL_STRING("CRC", TableText::code(*e));
}

void test_unknown_message_not_checked() {
    Line line;
    line.idle();
    line.bytes(v1Frame(1, 1, 1, 199, {1, 2, 3})); // 199: not in the table.
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT32(199, MavlinkDecoder::messageId(*e));
    TEST_ASSERT_FALSE(MavlinkDecoder::crcChecked(*e));
    TEST_ASSERT_TRUE(e->flags & NotChecked);
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
    TEST_ASSERT_EQUAL_STRING("N/C", TableText::code(*e));
}

// A 0xFE inside the payload is data, not a new frame: the length delimits the frame.
void test_stx_in_payload() {
    Line line;
    line.idle();
    line.bytes(v1Frame(1, 1, 1, 0, {0xFE, 0xFD, 0xFE, 0x00, 0xFE, 0x11, 0x22, 0x33, 0x44}));
    line.idle();
    decode(line);
    unsigned frames = 0;
    for (unsigned i = 0; i < result.count(); ++i) frames += result.event(i).kind == MavlinkFrame;
    TEST_ASSERT_EQUAL_UINT(1, frames);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_EQUAL_UINT(9, e->count);
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
}

void test_leading_fragment() {
    Line line;
    line.idle();
    line.character(0x12); // Not a start byte.
    line.character(0x34);
    line.bytes(v1Frame(3, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9}));
    line.idle();
    decode(line);
    const DecodeEvent *frag = firstOf(MavlinkFragment);
    TEST_ASSERT_NOT_NULL(frag);
    TEST_ASSERT_TRUE(frag->flags & DecodeEvent::Cut);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT32(0, MavlinkDecoder::messageId(*e));
}

// A signed v2 frame (INCOMPAT 0x01) has a 13-byte signature after the CRC; the next frame must still
// decode, proving the signature's length was consumed.
void test_v2_signed_then_frame() {
    Line line;
    line.idle();
    line.bytes(v2Frame(MavlinkDecoder::IncompatSigned, 1, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9}));
    line.bytes(v2Frame(0, 2, 1, 1, 30, {0, 0, 0, 0})); // ATTITUDE.
    line.idle();
    decode(line);
    unsigned frames = 0;
    const DecodeEvent *second = nullptr;
    for (unsigned i = 0; i < result.count(); ++i)
        if (result.event(i).kind == MavlinkFrame) { if (frames == 0) TEST_ASSERT_TRUE(MavlinkDecoder::isSigned(result.event(i))); else second = &result.event(i); ++frames; }
    TEST_ASSERT_EQUAL_UINT(2, frames);
    TEST_ASSERT_NOT_NULL(second);
    TEST_ASSERT_EQUAL_UINT32(30, MavlinkDecoder::messageId(*second));
    TEST_ASSERT_FALSE(second->flags & CheckFailed);
}

// A signed v2 frame whose CRC is bad and whose signature the record cuts: the CRC was fully received and
// checked before the signature, so the bad-CRC verdict must survive (not be overwritten by "not checked").
void test_v2_bad_crc_signature_cut() {
    Line line;
    line.idle();
    Bytes f = v2Frame(MavlinkDecoder::IncompatSigned, 1, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9});
    const size_t crcLow = f.size() - MavlinkDecoder::SignatureBytes - 2;
    f[crcLow] ^= 0xFF;          // Corrupt the CRC.
    f.resize(f.size() - 8);     // Drop 8 of the 13 signature bytes: the record ends mid-signature.
    line.bytes(f);              // No trailing idle: the frame runs past the record.
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_TRUE(MavlinkDecoder::crcChecked(*e));
    TEST_ASSERT_TRUE(e->flags & CheckFailed);   // The real verdict, not dropped to NotChecked.
    TEST_ASSERT_FALSE(e->flags & NotChecked);
    TEST_ASSERT_TRUE(e->flags & DecodeEvent::Cut);
    TEST_ASSERT_EQUAL_STRING("CRC", TableText::code(*e)); // CheckFailed outranks Cut: a bad CRC must show.
}

// A v2 frame with an incompatibility flag other than signed is flagged: a receiver must drop it, and the
// layout after the payload may differ, so the decode is marked rather than trusted.
void test_v2_incompat_unknown() {
    Line line;
    line.idle();
    line.bytes(v2Frame(0x02, 1, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9})); // Bit 1: an unsupported incompat flag.
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_TRUE(MavlinkDecoder::incompatUnknown(*e));
    TEST_ASSERT_TRUE(e->flags & Note);
    TEST_ASSERT_FALSE(e->flags & CheckFailed); // The CRC still covers the incompat byte, so it matches.
    TEST_ASSERT_EQUAL_STRING("INC", TableText::code(*e));
}

void test_inverted_line() {
    Line line;
    line.idle();
    line.bytes(v1Frame(1, 1, 1, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9}));
    line.idle();
    MavlinkOptions o;
    o.inverted = true;
    decode(line, o);
    const DecodeEvent *e = firstOf(MavlinkFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT32(0, MavlinkDecoder::messageId(*e));
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_heartbeat_crc_extra);
    RUN_TEST(test_v1_heartbeat);
    RUN_TEST(test_v2_frame);
    RUN_TEST(test_bad_crc);
    RUN_TEST(test_unknown_message_not_checked);
    RUN_TEST(test_stx_in_payload);
    RUN_TEST(test_leading_fragment);
    RUN_TEST(test_v2_signed_then_frame);
    RUN_TEST(test_v2_bad_crc_signature_cut);
    RUN_TEST(test_v2_incompat_unknown);
    RUN_TEST(test_inverted_line);
    return UNITY_END();
}
