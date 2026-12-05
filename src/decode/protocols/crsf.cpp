#include "openosc/decode/protocols/crsf.hpp"

namespace openosc::decoding::protocols {
namespace {
struct Type { uint8_t type; const char *name; };
// The common CRSF frame types (TBS Crossfire / ExpressLRS). Enough for field use; an unknown type still
// decodes (address, payload, CRC) and shows the number.
constexpr Type Types[] = {
    {0x02, "GPS"}, {0x07, "VARIO"}, {0x08, "BATTERY"}, {0x09, "BARO_ALT"}, {0x0B, "HEARTBEAT"},
    {0x14, "LINK_STATS"}, {0x16, "RC_CHANNELS"}, {0x17, "SUBSET_RC"}, {0x1C, "LINK_RX"}, {0x1D, "LINK_TX"},
    {0x21, "ATTITUDE"}, {0x22, "FLIGHT_MODE"}, {0x28, "DEVICE_PING"}, {0x29, "DEVICE_INFO"},
    {0x2B, "PARAM_ENTRY"}, {0x2C, "PARAM_READ"}, {0x2D, "PARAM_WRITE"}, {0x32, "COMMAND"},
    {0x3A, "RADIO_ID"}, {0x7A, "MSP_REQ"}, {0x7B, "MSP_RESP"}, {0x7C, "MSP_WRITE"}, {0x80, "ARDUPILOT"},
};
} // namespace

uint8_t CrsfDecoder::crc8(uint8_t crc, uint8_t byte) {
    crc = uint8_t(crc ^ byte);
    for (unsigned i = 0; i < 8; ++i) crc = uint8_t(crc & 0x80u ? (crc << 1) ^ 0xD5u : crc << 1);
    return crc;
}
const char *CrsfDecoder::typeName(unsigned type) {
    for (const auto &t : Types) if (t.type == type) return t.name;
    return nullptr;
}
const char *CrsfDecoder::addressName(unsigned address) {
    switch (address) {
    case AddrBroadcast: return "broadcast";
    case AddrFc: return "FC"; case AddrTx: return "TX"; case AddrHandset: return "handset";
    case AddrRx: return "RX"; case AddrVideo: return "video"; default: return nullptr;
    }
}
bool CrsfDecoder::configure(const CrsfOptions &options, const Rational &fs) {
    inverted_ = options.inverted;
    format_ = CharacterFormat{}; // 8N1, LSB first: the defaults.
    configured_ = options.valid() && BitClock::of(fs, options.baud, clock_);
    return configured_;
}
void CrsfDecoder::start(ResultSet &result, int initialLevel) {
    writer_.reset(); rx_.cancel();
    frameFirst_ = fragmentFirst_ = fragmentLast_ = lastByteEnd_ = 0;
    frameFlags_ = 0;
    addr_ = len_ = type_ = collected_ = crc_ = crcReceived_ = 0;
    state_ = State::Hunt;
    level_ = int8_t(initialLevel < 0 ? -1 : (initialLevel ? 1 : 0) ^ int(inverted_));
    fragment_ = level_ == 0;
    result.initialLevel = int8_t(initialLevel);
}
void CrsfDecoder::feed(const Transition *transitions, unsigned count, ResultSet &result) {
    if (!configured_) return;
    for (unsigned i = 0; i < count; ++i) edge(transitions[i].index, (transitions[i].level ? 1 : 0) ^ int(inverted_), result);
}
void CrsfDecoder::edge(uint32_t index, int level, ResultSet &result) {
    if (level_ < 0) { level_ = int8_t(level ^ 1); fragment_ = level_ == 0; }
    if (level == level_) return;
    if (rx_.active() && rx_.advance(index, level_)) character(result);
    else if (level == 0 && rx_.inLaterStop()) { rx_.cutStop(index); character(result); }
    level_ = int8_t(level);
    if (level) return;
    if (rx_.active()) return;
    rx_.begin(format_, clock_, index);
}
void CrsfDecoder::character(ResultSet &result) {
    if (rx_.falseStart()) return;
    const uint8_t value = uint8_t(rx_.value());
    lastByteEnd_ = rx_.end();
    uint16_t err = 0;
    if (!rx_.stopOk()) err |= Framing;
    onByte(value, rx_.start(), rx_.end(), err, result);
}
void CrsfDecoder::onByte(uint8_t value, uint32_t first, uint32_t last, uint16_t err, ResultSet &result) {
    switch (state_) {
    case State::Hunt:
        if (isAddress(value)) { frameFirst_ = first; addr_ = value; frameFlags_ = uint16_t(err | base()); state_ = State::Length; }
        else { if (!fragment_) { fragment_ = true; fragmentFirst_ = first; } fragmentLast_ = last; }
        return;
    case State::Length:
        if (value < MinLength || value > MaxLength) { // Not a frame after all: the address byte is a fragment.
            if (!fragment_) { fragment_ = true; fragmentFirst_ = frameFirst_; }
            // End the fragment at this byte's start: if it is itself a sync byte the re-test below begins a
            // new frame here, so the fragment must not cover it; if it is not, the Hunt re-test extends the
            // fragment to this byte's end. Either way the byte is never assigned to both a fragment and a frame.
            fragmentLast_ = first;
            state_ = State::Hunt;
            onByte(value, first, last, err, result); // Re-test this byte as a possible address in the same step.
            return;
        }
        // A real frame starts here, so emit any bytes seen before this address now, in order, rather than
        // holding the fragment until the record ends (which would place it after every decoded frame).
        flushFragment(result);
        len_ = value; collected_ = 0; crc_ = 0; type_ = 0;
        frameFlags_ |= err;
        {
            DecodeEvent h;
            h.kind = CrsfFrame; h.first = h.last = frameFirst_;
            h.format = makeFormat(DecodeEvent::Bytes, 8);
            h.flags = base();
            h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
            writer_.begin(result, h);
        }
        state_ = State::Collect;
        return;
    case State::Collect:
        frameFlags_ |= err;
        if (collected_ == 0) { type_ = value; crc_ = crc8(0, value); }
        else if (collected_ + 1u < len_) { crc_ = crc8(crc_, value); writer_.push(result, value, first, last); }
        else { // The CRC byte: the last of the len bytes.
            crcReceived_ = value;
            closeFrame(last, uint16_t(crcReceived_ != crc_ ? CheckFailed : 0), result);
            return;
        }
        ++collected_;
        return;
    }
}
void CrsfDecoder::closeFrame(uint32_t last, uint16_t flags, ResultSet &result) {
    auto &e = writer_.edit(result);
    e.field = uint32_t(type_) | (uint32_t(addr_) << 8);
    writer_.end(result, last, uint16_t(flags | frameFlags_));
    state_ = State::Hunt;
}
void CrsfDecoder::flushFragment(ResultSet &result) {
    if (fragment_ && fragmentFirst_ <= fragmentLast_ && fragmentLast_) {
        DecodeEvent h;
        h.kind = CrsfFragment; h.first = fragmentFirst_;
        h.flags = uint16_t(DecodeEvent::Cut | base());
        h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
        writer_.begin(result, h);
        writer_.end(result, fragmentLast_);
    }
    fragment_ = false;
}
void CrsfDecoder::finish(uint32_t samples, ResultSet &result) {
    if (!configured_) return;
    if (rx_.active() && rx_.advance(samples, level_)) character(result);
    if (rx_.inLaterStop()) { rx_.endOfRecord(samples); character(result); }
    rx_.cancel();
    if (state_ == State::Collect) {
        const uint32_t last = lastByteEnd_ > frameFirst_ ? lastByteEnd_ : samples;
        closeFrame(last, uint16_t(DecodeEvent::Cut | NotChecked), result);
    } else {
        if (state_ == State::Length) { if (!fragment_) { fragment_ = true; fragmentFirst_ = frameFirst_; } fragmentLast_ = lastByteEnd_; }
        fragmentLast_ = fragmentLast_ ? fragmentLast_ : samples;
        flushFragment(result);
    }
    clampToRecord(result, samples);
}
} // namespace openosc::decoding::protocols
