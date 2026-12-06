#pragma once
#include "openosc/decode/protocols/types.hpp"

namespace openosc::decoding::protocols {
struct DshotOptions {
    bool bidirectional = false; // Bidirectional DShot: the line idles high (inverted), the ESC replies with eRPM.
    bool valid() const { return true; }
};
// DShot (digital ESC command) on one signal line, from the lengths of its high and low times. DShot is
// sent at a fixed bit rate (DShot150/300/600/1200), but the rate is auto-detected here so no setting is
// needed in the field: within a frame every bit begins with an edge, so the first edge-to-edge span is
// exactly one bit period T whatever the two bits' values. T is measured at each frame's second edge.
//   bit     each bit is T long. A 1 is active for 0.75 T, a 0 for 0.375 T; a bit is a 1 when its active
//           time is 0.5625 T or more (the midpoint of the two codes).
//   frame   16 bits, MSB first: 11-bit throttle, 1 telemetry-request bit, a 4-bit CRC (the xor of the
//           three nibbles of the 12-bit value throttle<<1|telemetry).
// Normal DShot idles low; a complete command frame is 16 contiguous bits (DshotFrame).
//
// Bidirectional DShot (option, selected by the inverted/idle-high toggle): the whole line idles high and
// is active low (open drain), so it is decoded inverted. The command CRC is complemented. After each
// command the ESC releases the line and, about 30 us later, replies with a 21-bit GCR-encoded eRPM frame
// (DshotTelemetry), nominally at 5/4 of the command bit rate though some ESCs reply slower, so the reply
// cell is auto-detected from its own edges and not assumed from the command. The reply is decoded by sampling 21 bit cells, undoing
// the transition coding (gcr = v ^ (v>>1)), mapping four 5-bit quintets back to nibbles, and checking the
// (inverted) CRC; the decode is confirmed by re-encoding and matching the observed edges. The 12-bit
// value is a 3-bit shift and a 9-bit base: period_us = base << shift; eRPM = 60e6 / period_us. 0x0FFF
// means the motor is stopped. Extended DShot Telemetry (EDT) frames share the same GCR/CRC envelope and
// are told apart by their value shape (DshotDecoder::extended): the top nibble is the type (temperature,
// voltage, current, debug, stress, status) and the low byte the value; they carry no eRPM period.
// Bidirectional mode expects the ESC's telemetry to be active; use normal mode for plain DShot.
//
// Events. DshotFrame: field bits 0-10 throttle (0 disarm, 1..47 command, 48..2047 throttle), bit 11
// telemetry request, bits 12-15 the CRC received, bits 16-19 the CRC computed; aux bits 0-23 the bit
// period T in points, bits 24-31 the group. DshotTelemetry: field bits 0-11 the 12-bit value (an eRPM
// period, or an EDT frame -- see extended()); aux bits 0-23 period_us (0 for EDT), bits 24-31 the group.
// Flags: CheckFailed (CRC mismatch, or an undecodable reply), FsLow
// (too few points a bit), Note (motor stopped). A run of fewer than 16 command bits ended by an idle gap
// or the record's end is one Cut DshotFragment.
class DshotDecoder final : public ProtocolDecoder {
public:
    static constexpr unsigned BitsPerFrame = 16, TelemetryBits = 20, MaxReplyEdges = 32;
    static constexpr unsigned MinReplyEdges = 4; // Fewer than this cannot be a GCR reply: a lead-in or glitch.
    static constexpr uint32_t MinBitPoints = 8; // Below it the 0 and 1 codes cannot be told apart: FsLow.
    bool configure(const DshotOptions &options, const Rational &samplesPerSecond);
    void start(ResultSet &result, int initialLevel) override;
    void feed(const Transition *transitions, unsigned count, ResultSet &result) override;
    void finish(uint32_t samples, ResultSet &result) override;
    uint32_t dropped() const { return writer_.dropped(); }
    // The 4-bit DShot CRC core of a 16-bit frame (the xor of the three nibbles of the 12-bit value); the
    // bidirectional command and reply complement it.
    static uint8_t crcCore(uint16_t frame16) {
        const uint16_t v = uint16_t(frame16 >> 4);
        return uint8_t((v ^ (v >> 4) ^ (v >> 8)) & 0x0Fu);
    }
    // GCR nibble <-> 5-bit quintet (bidirectional reply). encode: nibble -> quintet. decodeQuintet:
    // quintet -> nibble, or 0xFF when the quintet is not a valid code.
    static uint8_t encodeNibble(uint8_t nibble);
    static uint8_t decodeQuintet(uint8_t quintet);
    // DshotFrame readers.
    static unsigned throttle(const DecodeEvent &e) { return e.field & 0x7FFu; }
    static bool telemetry(const DecodeEvent &e) { return (e.field >> 11) & 1u; }
    static unsigned crcReceived(const DecodeEvent &e) { return (e.field >> 12) & 0x0Fu; }
    static unsigned crcComputed(const DecodeEvent &e) { return (e.field >> 16) & 0x0Fu; }
    static uint32_t period(const DecodeEvent &e) { return e.aux & 0xFFFFFFu; }
    // DshotTelemetry readers.
    static unsigned value12(const DecodeEvent &e) { return e.field & 0x0FFFu; }
    static uint32_t periodMicros(const DecodeEvent &e) { return e.aux & 0xFFFFFFu; }
    static bool stopped(const DecodeEvent &e) { return (e.flags & Note) != 0; }
    // Extended DShot Telemetry (EDT) readers. A reply value is an EDT frame, not an eRPM period, when its
    // bit 8 is clear and its exponent field (bits 11-9) is non-zero -- a shape a normalized eRPM value
    // (always shifted so bit 8 is set, unless the exponent is zero) never takes. The top nibble is the type
    // (EdtType), the low byte the value; voltage is in 0.25 V steps, temperature in C, current in A.
    enum EdtType : uint8_t {
        EdtTemperature = 0x2, EdtVoltage = 0x4, EdtCurrent = 0x6,
        EdtDebug1 = 0x8, EdtDebug2 = 0xA, EdtStress = 0xC, EdtStatus = 0xE };
    static bool extended(const DecodeEvent &e) {
        const unsigned v = e.field & 0x0FFFu;
        return (v & 0x100u) == 0u && (v & 0xE00u) != 0u;
    }
    static unsigned edtType(const DecodeEvent &e) { return (e.field >> 8) & 0x0Fu; }
    static unsigned edtValue(const DecodeEvent &e) { return e.field & 0xFFu; }
private:
    enum class State : uint8_t { Hunt, Frame, ReplyWait, ReplyCollect };
    void edge(uint32_t index, int level, ResultSet &result);
    void command(uint32_t index, int level, ResultSet &result); // The command-frame state machine (idle low).
    void emitFrame(ResultSet &result);
    void emitFragment(uint32_t last, ResultSet &result);
    void emitTelemetry(uint32_t first, uint32_t last, unsigned v12, uint32_t periodUs, uint16_t flags, ResultSet &result);
    void decodeReply(ResultSet &result);           // Decode the collected GCR reply, or flag it bad.
    // One attempt at a candidate bit period, held in Q16 samples (16 fractional bits) so a reply at a
    // fractional sample rate (DShot600 at 8 or 10 MS/s) is sampled at the right place in every cell rather
    // than drifting as the rounding error accumulates across 21 cells.
    // residualOut receives the total edge misfit (sum of |observed - expected|, Q16 samples): decodeReply
    // keeps the passing candidate with the smallest misfit, not merely the first that passes CRC.
    bool tryReply(uint64_t periodQ16, unsigned &v12Out, uint32_t &periodOut, uint64_t &residualOut);
    unsigned replyLevelAt(uint32_t t) const;        // The effective level (idle 0) at time t from the reply edges.
    bool verifyReply(unsigned v12, int64_t origin, uint64_t periodQ16, uint64_t *residualOut = nullptr) const;
    EventWriter writer_;
    uint32_t riseIndex_ = 0, frameFirst_ = 0, lastFall_ = 0, frameT_ = 0, tPeriod_ = 0;
    uint32_t highTimes_[BitsPerFrame]{};
    uint32_t replyEdges_[MaxReplyEdges]{};          // Transition indices of the ESC reply burst (effective stream).
    uint32_t cmdEnd_ = 0, cmdPeriod_ = 0;           // The last command's end and bit period, for the reply.
    unsigned replyCount_ = 0;
    uint8_t bits_ = 0;
    State state_ = State::Hunt;
    int8_t level_ = -1;
    bool configured_ = false, bidirectional_ = false, frameTKnown_ = false, replyOverflow_ = false;
};
} // namespace openosc::decoding::protocols
