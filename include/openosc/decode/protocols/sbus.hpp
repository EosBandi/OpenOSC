#pragma once
#include "openosc/decode/protocols/uart.hpp"

namespace openosc::decoding::protocols {
struct SbusOptions {
    uint32_t baud = 100000; // Futaba S.BUS is fixed at 100 kBd.
    bool inverted = true;   // The line idles low: standard S.BUS is an inverted UART.
    bool valid() const { return baud != 0; }
};
// Futaba S.BUS on one line (plan §8.1, modelled on the Modbus decoder): 100 kBd, 8E2, LSB first, and
// inverted (the line idles low), so by default the capture is inverted before the UART layer decodes it.
// A frame is 25 bytes, length-delimited by the 0x0F start byte: a 0x0F in the data is not a new frame.
//   layout  0x0F, 22 channel bytes (16 channels of 11 bits, LSB first, packed), a flags byte, 0x00 end
//   flags   bit 0 digital channel 17, bit 1 channel 18, bit 2 frame lost, bit 3 failsafe
// One SbusFrame event from the start byte to the end byte:
//   field  bits 0-3 the flags byte's low nibble (ch17, ch18, frame lost, failsafe)
//   payload 16 channels, 0..2047 each, as little-endian 16-bit elements
// Flags: ParityError, Framing (a stop bit at space, or the end byte not 0x00/0x04), Note (failsafe), Cut
// (the frame runs past the record), FsLow. Bytes before the first start byte, or a frame whose end byte is
// wrong, resynchronise through one Cut SbusFragment.
class SbusDecoder final : public ProtocolDecoder {
public:
    static constexpr uint8_t Header = 0x0F;
    static constexpr unsigned FrameBytes = 25, Channels = 16, ChannelBits = 11;
    // The 25 bytes of a frame are sent back to back; a gap of this many bit times between characters means
    // the frame did not continue, so the partial candidate is abandoned and the stream resynchronises. Any
    // value well under the multi-millisecond inter-frame idle works; 24 bits tolerates per-byte jitter.
    static constexpr uint32_t IdleGapBits = 24;
    static constexpr uint8_t Ch17 = 0x01, Ch18 = 0x02, FrameLost = 0x04, Failsafe = 0x08;
    bool configure(const SbusOptions &options, const Rational &samplesPerSecond);
    void start(ResultSet &result, int initialLevel) override;
    void feed(const Transition *transitions, unsigned count, ResultSet &result) override;
    void finish(uint32_t samples, ResultSet &result) override;
    uint32_t dropped() const { return writer_.dropped(); }
    // Unpack the 22 channel bytes into 16 channels of 11 bits, LSB first.
    static void unpack(const uint8_t *channelBytes, uint16_t *channels);
    // Event field readers.
    static unsigned flags(const DecodeEvent &e) { return e.field & 0x0Fu; }
    static bool ch17(const DecodeEvent &e) { return e.field & Ch17; }
    static bool ch18(const DecodeEvent &e) { return e.field & Ch18; }
    static bool frameLost(const DecodeEvent &e) { return e.field & FrameLost; }
    static bool failsafe(const DecodeEvent &e) { return e.field & Failsafe; }
private:
    enum class State : uint8_t { Hunt, Collect };
    void edge(uint32_t index, int level, ResultSet &result);
    void character(ResultSet &result);
    void onByte(uint8_t value, uint32_t first, uint32_t last, uint16_t err, ResultSet &result);
    void closeFrame(uint32_t last, ResultSet &result);
    void emitCutFrame(uint32_t last, ResultSet &result); // A partial frame, with only the captured channels.
    void flushFragment(ResultSet &result);
    uint16_t base() const { return clock_.low() ? uint16_t(FsLow) : uint16_t(0); }
    BitClock clock_;
    CharacterFormat format_;
    CharacterReceiver rx_;
    EventWriter writer_;
    uint8_t raw_[FrameBytes]{};
    uint32_t frameFirst_ = 0, fragmentFirst_ = 0, fragmentLast_ = 0, lastByteEnd_ = 0, prevByteEnd_ = 0;
    uint16_t frameFlags_ = 0;
    uint8_t count_ = 0;
    State state_ = State::Hunt;
    int8_t level_ = -1;
    bool configured_ = false, inverted_ = true, fragment_ = false;
};
} // namespace openosc::decoding::protocols
