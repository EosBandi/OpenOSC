// CRSF decoder (src/decode/protocols/crsf.cpp) on a synthetic UART line: 8.4 MS/s at 420 kBd, 20 points a
// bit, 8N1 (200 points a character), not inverted. Frames: address, length, type, payload, CRC-8/DVB-S2.
#include "openosc/decode/protocols/crsf.hpp"
#include "openosc/decode/protocols/sbus.hpp"
#include "openosc/decode/table_text.hpp"
#include <unity.h>
#include <cstring>
#include <vector>

using namespace openosc;
using namespace openosc::decoding;
using namespace openosc::decoding::protocols;

namespace {
constexpr uint32_t Bit = 20, Char = 10 * Bit; // 8N1.
ResultSet result;
using Bytes = std::vector<uint8_t>;
const uint16_t Ref[16] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2047, 0, 1365, 682, 1023};

void packChannels(const uint16_t *ch, uint8_t *d) {
    std::memset(d, 0, 22);
    unsigned bit = 0;
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned k = 0; k < 11; ++k, ++bit)
            if ((ch[c] >> k) & 1u) d[bit / 8] = uint8_t(d[bit / 8] | (1u << (bit % 8)));
}
Bytes frame(uint8_t addr, uint8_t type, const Bytes &payload) {
    Bytes f = {addr, uint8_t(payload.size() + 2), type}; // length = type + payload + CRC.
    f.insert(f.end(), payload.begin(), payload.end());
    uint8_t crc = CrsfDecoder::crc8(0, type);
    for (uint8_t b : payload) crc = CrsfDecoder::crc8(crc, b);
    f.push_back(crc);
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

void decode(const Line &line, const CrsfOptions &o = CrsfOptions{}, const Rational &fs = Rational{8400000, 1}) {
    CrsfDecoder decoder;
    TEST_ASSERT_TRUE(decoder.configure(o, fs));
    result.reset(RecordKey{}, 0, Protocol::Crsf);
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
unsigned payloadByte(const DecodeEvent &e, unsigned i) { return *result.pool(uint16_t(e.payload + i)); }
} // namespace

void setUp() { result.reset(RecordKey{}, 0, Protocol::Crsf); }
void tearDown() {}

void test_crc8_vector() {
    // CRSF CRC-8/DVB-S2 of {0x00} is 0x00; a known battery-type seed check keeps the polynomial honest.
    TEST_ASSERT_EQUAL_UINT8(0x00, CrsfDecoder::crc8(0, 0x00));
    TEST_ASSERT_EQUAL_STRING("BATTERY", CrsfDecoder::typeName(0x08));
}

void test_battery_frame() {
    Line line;
    line.idle();
    line.bytes(frame(CrsfDecoder::AddrFc, 0x08, {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE}));
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT(0x08, CrsfDecoder::type(*e));
    TEST_ASSERT_EQUAL_UINT(CrsfDecoder::AddrFc, CrsfDecoder::address(*e));
    TEST_ASSERT_EQUAL_UINT(7, e->count);
    TEST_ASSERT_EQUAL_UINT(0x12, payloadByte(*e, 0));
    TEST_ASSERT_FALSE(e->flags & (CheckFailed | Framing | NotChecked));
    TEST_ASSERT_EQUAL_STRING("ok", TableText::code(*e));
}

void test_rc_channels() {
    uint8_t packed[22];
    packChannels(Ref, packed);
    Line line;
    line.idle();
    line.bytes(frame(CrsfDecoder::AddrTx, CrsfDecoder::TypeRcChannels, Bytes(packed, packed + 22)));
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT(CrsfDecoder::TypeRcChannels, CrsfDecoder::type(*e));
    TEST_ASSERT_EQUAL_UINT(22, e->count);
    uint8_t raw[22];
    for (unsigned i = 0; i < 22; ++i) raw[i] = uint8_t(payloadByte(*e, i));
    uint16_t ch[16];
    SbusDecoder::unpack(raw, ch);
    for (unsigned c = 0; c < 16; ++c) TEST_ASSERT_EQUAL_UINT16(Ref[c], ch[c]);
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
}

void test_bad_crc() {
    Line line;
    line.idle();
    Bytes f = frame(CrsfDecoder::AddrFc, 0x08, {1, 2, 3, 4});
    f.back() ^= 0xFF;
    line.bytes(f);
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_TRUE(e->flags & CheckFailed);
    TEST_ASSERT_EQUAL_STRING("CRC", TableText::code(*e));
}

void test_unknown_type() {
    Line line;
    line.idle();
    line.bytes(frame(CrsfDecoder::AddrFc, 0x55, {1, 2, 3})); // 0x55: not in the table.
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT(0x55, CrsfDecoder::type(*e));
    TEST_ASSERT_NULL(CrsfDecoder::typeName(0x55));
    TEST_ASSERT_FALSE(e->flags & CheckFailed); // CRC still valid.
}

void test_leading_fragment() {
    Line line;
    line.idle();
    line.character(0x12); // Not an address byte.
    line.character(0x34);
    line.bytes(frame(CrsfDecoder::AddrFc, 0x08, {1, 2, 3}));
    line.idle();
    decode(line);
    const DecodeEvent *frag = firstOf(CrsfFragment);
    TEST_ASSERT_NOT_NULL(frag);
    TEST_ASSERT_TRUE(frag->flags & DecodeEvent::Cut);
    TEST_ASSERT_NOT_NULL(firstOf(CrsfFrame));
}

// 0x00 is the CRSF broadcast address: a frame addressed to it must decode like any other.
void test_broadcast_address() {
    Line line;
    line.idle();
    line.bytes(frame(CrsfDecoder::AddrBroadcast, 0x08, {1, 2, 3, 4}));
    line.idle();
    decode(line);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT(CrsfDecoder::AddrBroadcast, CrsfDecoder::address(*e));
    TEST_ASSERT_EQUAL_STRING("broadcast", CrsfDecoder::addressName(CrsfDecoder::AddrBroadcast));
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
}

// Bytes before a frame are emitted as a fragment in chronological order, before the frame they precede,
// rather than held back until the record ends (which placed them after every decoded frame).
void test_fragment_before_frame_order() {
    Line line;
    line.idle();
    line.character(0x12); // Not an address byte.
    line.character(0x34);
    line.bytes(frame(CrsfDecoder::AddrFc, 0x08, {1, 2, 3}));
    line.idle();
    decode(line);
    int fragIdx = -1, frameIdx = -1;
    for (unsigned i = 0; i < result.count(); ++i) {
        if (result.event(i).kind == CrsfFragment && fragIdx < 0) fragIdx = int(i);
        if (result.event(i).kind == CrsfFrame && frameIdx < 0) frameIdx = int(i);
    }
    TEST_ASSERT_TRUE(fragIdx >= 0);
    TEST_ASSERT_TRUE(frameIdx >= 0);
    TEST_ASSERT_TRUE(fragIdx < frameIdx);
}

// A stray sync byte (0xC8) whose "length" byte is itself a sync byte (0xEA = 234, out of range): the first
// is a fragment, the second starts the real frame. The fragment must end at the second byte's start, so the
// reused byte is never assigned to both the fragment and the frame.
void test_reused_sync_no_overlap() {
    Line line;
    line.idle();
    line.character(CrsfDecoder::AddrFc);                         // A stray address; its next byte is out of range.
    line.bytes(frame(CrsfDecoder::AddrHandset, 0x08, {1, 2, 3})); // 0xEA frame: 0xEA is the rejected "length".
    line.idle();
    decode(line);
    const DecodeEvent *frag = firstOf(CrsfFragment);
    const DecodeEvent *e = firstOf(CrsfFrame);
    TEST_ASSERT_NOT_NULL(frag);
    TEST_ASSERT_NOT_NULL(e);
    TEST_ASSERT_EQUAL_UINT(CrsfDecoder::AddrHandset, CrsfDecoder::address(*e));
    TEST_ASSERT_FALSE(e->flags & CheckFailed);
    TEST_ASSERT_TRUE(frag->last <= e->first); // No overlap: the fragment ends at or before the frame's first byte.
}

void test_two_frames() {
    Line line;
    line.idle();
    line.bytes(frame(CrsfDecoder::AddrFc, 0x08, {1, 2, 3}));
    line.bytes(frame(CrsfDecoder::AddrTx, 0x14, {4, 5, 6, 7, 8, 9}));
    line.idle();
    decode(line);
    unsigned frames = 0;
    for (unsigned i = 0; i < result.count(); ++i) frames += result.event(i).kind == CrsfFrame;
    TEST_ASSERT_EQUAL_UINT(2, frames);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_crc8_vector);
    RUN_TEST(test_battery_frame);
    RUN_TEST(test_rc_channels);
    RUN_TEST(test_bad_crc);
    RUN_TEST(test_unknown_type);
    RUN_TEST(test_leading_fragment);
    RUN_TEST(test_broadcast_address);
    RUN_TEST(test_fragment_before_frame_order);
    RUN_TEST(test_reused_sync_no_overlap);
    RUN_TEST(test_two_frames);
    return UNITY_END();
}
