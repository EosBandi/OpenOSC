#pragma once
#include "openosc/decode/protocols/uart.hpp"

namespace openosc::decoding::protocols {
struct MavlinkOptions {
    uint32_t baud = 57600; // SiK telemetry radios; autopilots are often 57600 or 115200.
    bool inverted = false; // The line idles low.
    bool valid() const { return baud != 0; }
};
// MAVLink v1 (STX 0xFE) and v2 (STX 0xFD) on one UART line, 8N1, LSB first, MARK = 1 (plan §8.1, modelled
// on the Modbus decoder). The version is taken from each frame's start byte; the length byte delimits the
// frame, so a 0xFE/0xFD inside the payload is data, never a new frame.
//   v1 layout  STX, LEN, SEQ, SYSID, COMPID, MSGID(1), payload[LEN], CRC low, CRC high
//   v2 layout  STX, LEN, INCOMPAT, COMPAT, SEQ, SYSID, COMPID, MSGID(3), payload[LEN], CRC low, CRC high,
//              and a 13-byte signature when INCOMPAT bit 0 (0x01) is set
//   CRC        MAVLink's CRC-16/X.25 (crc_accumulate) over every byte from LEN to the end of the payload,
//              from FFFFh, then one more accumulate of the message's CRC_EXTRA seed. The seed is known only
//              for the messages in the common-dialect table below; other IDs decode but are NotChecked.
// One MavlinkFrame event from the STX to the last CRC (or signature) byte:
//   field  bits 0-23 the message ID, bit 24 v2, bit 25 signed, bit 26 the CRC was checked, bit 27 an
//          unsupported incompatibility flag is set (the decode may be wrong)
//   aux    bits 0-7 SYSID, bits 8-15 COMPID, bits 16-23 SEQ, bits 24-31 the segment group
//   payload the message payload bytes (0..255), one element each
// Flags: CheckFailed (the CRC), Framing (a UART stop bit at space inside the frame), NotChecked (no
// CRC_EXTRA for this ID, or the record cut the frame before its CRC), Note (an unsupported incompat flag),
// Cut (the frame runs past the record), FsLow.
// Bytes before the first STX, or between frames, are one Cut MavlinkFragment.
class MavlinkDecoder final : public ProtocolDecoder {
public:
    static constexpr uint8_t StxV1 = 0xFE, StxV2 = 0xFD;
    static constexpr unsigned MaxPayload = 255, SignatureBytes = 13;
    static constexpr uint8_t IncompatSigned = 0x01;
    // Field bits above the 24-bit message ID. IncompatUnknown: a v2 frame carries an incompatibility flag
    // other than signed, so a receiver must drop it (MAVLink spec); the analyser still decodes it as a
    // standard v2 frame but the layout may be wrong, so the frame is flagged.
    static constexpr uint32_t V2 = 1u << 24, Signed = 1u << 25, CrcChecked = 1u << 26, IncompatUnknown = 1u << 27;
    // False (nothing decoded) for invalid options or a bit outside 2..2^24 points.
    bool configure(const MavlinkOptions &options, const Rational &samplesPerSecond);
    void start(ResultSet &result, int initialLevel) override;
    void feed(const Transition *transitions, unsigned count, ResultSet &result) override;
    void finish(uint32_t samples, ResultSet &result) override;
    uint32_t dropped() const { return writer_.dropped(); }
    // One byte of MAVLink's CRC-16/X.25, the register from FFFFh (crc_accumulate).
    static uint16_t crcAccumulate(uint16_t crc, uint8_t byte);
    // Event field / aux readers.
    static uint32_t messageId(const DecodeEvent &e) { return e.field & 0xFFFFFFu; }
    static bool v2(const DecodeEvent &e) { return e.field & V2; }
    static bool isSigned(const DecodeEvent &e) { return e.field & Signed; }
    static bool crcChecked(const DecodeEvent &e) { return e.field & CrcChecked; }
    static bool incompatUnknown(const DecodeEvent &e) { return e.field & IncompatUnknown; }
    static unsigned sysId(const DecodeEvent &e) { return e.aux & 0xFFu; }
    static unsigned compId(const DecodeEvent &e) { return (e.aux >> 8) & 0xFFu; }
    static unsigned sequence(const DecodeEvent &e) { return (e.aux >> 16) & 0xFFu; }
    // The message's name from the common dialect, or nullptr (an unknown ID).
    static const char *messageName(uint32_t id);
    // The message's CRC_EXTRA seed; false when the ID is not in the table.
    static bool crcExtra(uint32_t id, uint8_t &out);
private:
    enum class State : uint8_t { Hunt, Header, Payload, Crc, Signature };
    void edge(uint32_t index, int level, ResultSet &result);
    void character(ResultSet &result);
    void onByte(uint8_t value, uint32_t first, uint32_t last, ResultSet &result);
    void beginFrame(bool v2, uint32_t first, ResultSet &result);
    void closeFrame(uint32_t last, uint16_t flags, ResultSet &result);
    void flushFragment(ResultSet &result);
    uint16_t base() const { return clock_.low() ? uint16_t(FsLow) : uint16_t(0); }
    BitClock clock_;
    CharacterFormat format_;
    CharacterReceiver rx_;
    EventWriter writer_;
    uint32_t frameFirst_ = 0, fragmentFirst_ = 0, fragmentLast_ = 0, lastByteEnd_ = 0;
    uint32_t messageId_ = 0;
    uint16_t crc_ = 0xFFFF, crcReceived_ = 0, crcCalc_ = 0;
    uint8_t len_ = 0, payloadSeen_ = 0, headerSeen_ = 0, headerNeed_ = 0, crcSeen_ = 0, signatureSeen_ = 0;
    uint8_t sysId_ = 0, compId_ = 0, seq_ = 0, incompat_ = 0;
    State state_ = State::Hunt;
    int8_t level_ = -1;
    bool configured_ = false, inverted_ = false, v2_ = false, signed_ = false, crcKnown_ = false, fragment_ = false;
};
} // namespace openosc::decoding::protocols
