#pragma once
#include "openosc/decode/protocols/uart.hpp"

namespace openosc::decoding::protocols {
struct CrsfOptions {
    uint32_t baud = 420000; // TBS Crossfire and ExpressLRS run the FC link at 420 kBd.
    bool inverted = false;  // A normal (idle high) UART line.
    bool valid() const { return baud != 0; }
};
// TBS Crossfire / ExpressLRS (CRSF) on one UART line, 420 kBd 8N1, not inverted (plan §8.1, modelled on
// the Modbus decoder). A frame is length-delimited by its second byte, so a sync-like byte in the payload
// is data, not a new frame.
//   layout  address (sync), length, type, payload[length-2], CRC
//   length  the count of bytes after it (type + payload + CRC), 2..62
//   CRC     CRC-8/DVB-S2 (polynomial 0xD5, from 0) over the type and payload bytes
// One CrsfFrame event from the address byte to the CRC byte:
//   field  bits 0-7 the frame type, bits 8-15 the address
//   payload the payload bytes (type 0x16 is 16 channels of 11 bits, unpacked for display)
// Flags: CheckFailed (the CRC), Framing (a UART stop bit at space inside the frame), Cut (the frame runs
// past the record; its CRC is then NotChecked), FsLow. Bytes before the first address, or a frame whose
// length is out of range, resynchronise through one Cut CrsfFragment.
class CrsfDecoder final : public ProtocolDecoder {
public:
    static constexpr uint8_t AddrBroadcast = 0x00;
    static constexpr uint8_t AddrFc = 0xC8, AddrTx = 0xEE, AddrHandset = 0xEA, AddrRx = 0xEC, AddrVideo = 0xC0;
    static constexpr uint8_t TypeRcChannels = 0x16;
    static constexpr unsigned MaxFrame = 64, MinLength = 2, MaxLength = 62;
    // 0x00 is the CRSF broadcast address; a false sync on a stray 0x00 is still caught by the length range
    // and the CRC, so recognising it costs little and lets broadcast frames decode.
    static bool isAddress(uint8_t b) {
        return b == AddrBroadcast || b == AddrFc || b == AddrTx || b == AddrHandset || b == AddrRx || b == AddrVideo;
    }
    bool configure(const CrsfOptions &options, const Rational &samplesPerSecond);
    void start(ResultSet &result, int initialLevel) override;
    void feed(const Transition *transitions, unsigned count, ResultSet &result) override;
    void finish(uint32_t samples, ResultSet &result) override;
    uint32_t dropped() const { return writer_.dropped(); }
    // One byte of CRSF's CRC-8/DVB-S2 (polynomial 0xD5), the register from 0.
    static uint8_t crc8(uint8_t crc, uint8_t byte);
    static unsigned type(const DecodeEvent &e) { return e.field & 0xFFu; }
    static unsigned address(const DecodeEvent &e) { return (e.field >> 8) & 0xFFu; }
    // The frame type's name from the common table, or nullptr (an unknown type).
    static const char *typeName(unsigned type);
    static const char *addressName(unsigned address);
private:
    enum class State : uint8_t { Hunt, Length, Collect };
    void edge(uint32_t index, int level, ResultSet &result);
    void character(ResultSet &result);
    void onByte(uint8_t value, uint32_t first, uint32_t last, uint16_t err, ResultSet &result);
    void closeFrame(uint32_t last, uint16_t flags, ResultSet &result);
    void flushFragment(ResultSet &result);
    uint16_t base() const { return clock_.low() ? uint16_t(FsLow) : uint16_t(0); }
    BitClock clock_;
    CharacterFormat format_;
    CharacterReceiver rx_;
    EventWriter writer_;
    uint32_t frameFirst_ = 0, fragmentFirst_ = 0, fragmentLast_ = 0, lastByteEnd_ = 0;
    uint16_t frameFlags_ = 0;
    uint8_t addr_ = 0, len_ = 0, type_ = 0, collected_ = 0, crc_ = 0, crcReceived_ = 0;
    State state_ = State::Hunt;
    int8_t level_ = -1;
    bool configured_ = false, inverted_ = false, fragment_ = false;
};
} // namespace openosc::decoding::protocols
