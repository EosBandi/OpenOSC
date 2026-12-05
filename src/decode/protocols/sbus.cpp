#include "openosc/decode/protocols/sbus.hpp"

namespace openosc::decoding::protocols {
void SbusDecoder::unpack(const uint8_t *d, uint16_t *channels) {
    unsigned bit = 0;
    for (unsigned c = 0; c < Channels; ++c) {
        uint16_t value = 0;
        for (unsigned k = 0; k < ChannelBits; ++k, ++bit)
            value = uint16_t(value | (uint16_t((d[bit / 8] >> (bit % 8)) & 1u) << k));
        channels[c] = value;
    }
}
bool SbusDecoder::configure(const SbusOptions &options, const Rational &fs) {
    inverted_ = options.inverted;
    format_ = CharacterFormat{};
    format_.parity = Parity::Even; format_.stopHalfBits = 4; // 8E2, LSB first.
    configured_ = options.valid() && BitClock::of(fs, options.baud, clock_);
    return configured_;
}
void SbusDecoder::start(ResultSet &result, int initialLevel) {
    writer_.reset(); rx_.cancel();
    frameFirst_ = fragmentFirst_ = fragmentLast_ = lastByteEnd_ = prevByteEnd_ = 0;
    frameFlags_ = 0; count_ = 0;
    state_ = State::Hunt;
    level_ = int8_t(initialLevel < 0 ? -1 : (initialLevel ? 1 : 0) ^ int(inverted_));
    fragment_ = level_ == 0; // At space when the record begins: inside something.
    result.initialLevel = int8_t(initialLevel);
}
void SbusDecoder::feed(const Transition *transitions, unsigned count, ResultSet &result) {
    if (!configured_) return;
    for (unsigned i = 0; i < count; ++i) edge(transitions[i].index, (transitions[i].level ? 1 : 0) ^ int(inverted_), result);
}
void SbusDecoder::edge(uint32_t index, int level, ResultSet &result) {
    if (level_ < 0) { level_ = int8_t(level ^ 1); fragment_ = level_ == 0; }
    if (level == level_) return;
    if (rx_.active() && rx_.advance(index, level_)) character(result);
    else if (level == 0 && rx_.inLaterStop()) { rx_.cutStop(index); character(result); }
    level_ = int8_t(level);
    if (level) return;
    if (rx_.active()) return;
    rx_.begin(format_, clock_, index);
}
void SbusDecoder::character(ResultSet &result) {
    if (rx_.falseStart()) return;
    const uint8_t value = uint8_t(rx_.value());
    prevByteEnd_ = lastByteEnd_; // End of the preceding character, for the inter-byte gap test in onByte.
    lastByteEnd_ = rx_.end();
    uint16_t err = 0;
    if (!rx_.parityOk()) err |= ParityError;
    if (!rx_.stopOk()) err |= Framing;
    onByte(value, rx_.start(), rx_.end(), err, result);
}
void SbusDecoder::onByte(uint8_t value, uint32_t first, uint32_t last, uint16_t err, ResultSet &result) {
    // A gap of several bit times before this character means the frame cannot continue (S.BUS sends its 25
    // bytes contiguously). Abandon the partial candidate, emitting the channels captured so far marked Cut,
    // then fall through to Hunt so a 0x0F after the gap starts a fresh frame instead of extending the old.
    if (state_ == State::Collect && first > prevByteEnd_ && clock_.bits(first - prevByteEnd_) >= IdleGapBits)
        emitCutFrame(prevByteEnd_, result); // Sets state_ back to Hunt.
    if (state_ == State::Hunt) {
        if (value == Header) {
            flushFragment(result);
            frameFirst_ = first; frameFlags_ = uint16_t(err | base()); count_ = 0; raw_[count_++] = value;
            state_ = State::Collect;
        } else {
            if (!fragment_) { fragment_ = true; fragmentFirst_ = first; }
            fragmentLast_ = last;
        }
        return;
    }
    frameFlags_ |= err;
    if (count_ < FrameBytes) raw_[count_++] = value;
    if (count_ == FrameBytes) closeFrame(last, result);
}
void SbusDecoder::closeFrame(uint32_t last, ResultSet &result) {
    // The end byte is 0x00 on most links; Futaba S.BUS2 uses 0x04/0x14/0x24/0x34 (low nibble 4).
    const uint8_t end = raw_[FrameBytes - 1], endNibble = uint8_t(end & 0x0Fu);
    if (endNibble != 0x00 && endNibble != 0x04) frameFlags_ |= Framing;
    const uint8_t fl = raw_[FrameBytes - 2];
    uint16_t channels[Channels];
    unpack(raw_ + 1, channels);
    DecodeEvent h;
    h.kind = SbusFrame; h.first = h.last = frameFirst_;
    h.format = makeFormat(DecodeEvent::Words16, ChannelBits);
    h.flags = base();
    h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
    writer_.begin(result, h);
    for (unsigned c = 0; c < Channels; ++c) writer_.push(result, channels[c], frameFirst_, last);
    writer_.edit(result).field = uint8_t(fl & 0x0Fu);
    uint16_t flags = frameFlags_;
    if (fl & Failsafe) flags |= Note;
    writer_.end(result, last, flags);
    state_ = State::Hunt;
}
void SbusDecoder::emitCutFrame(uint32_t last, ResultSet &result) {
    // Emit only the channels whose 11 bits were all received. raw_ is not cleared between frames, so
    // unpacking a not-received channel would show the previous frame's value; channelBytes caps the decode
    // to the data actually captured (raw_[0] is the start byte, so count_-1 channel bytes, at most 22).
    const unsigned channelBytes = count_ > 1 ? (count_ - 1u < 22u ? count_ - 1u : 22u) : 0u;
    unsigned captured = 0;
    while (captured < Channels && (captured + 1) * ChannelBits <= channelBytes * 8u) ++captured;
    const uint8_t fl = count_ > FrameBytes - 2 ? raw_[FrameBytes - 2] : 0;
    uint16_t channels[Channels]{};
    unpack(raw_ + 1, channels);
    DecodeEvent h;
    h.kind = SbusFrame; h.first = h.last = frameFirst_;
    h.format = makeFormat(DecodeEvent::Words16, ChannelBits);
    h.flags = base();
    h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
    writer_.begin(result, h);
    for (unsigned c = 0; c < captured; ++c) writer_.push(result, channels[c], frameFirst_, last);
    writer_.edit(result).field = uint8_t(fl & 0x0Fu);
    writer_.end(result, last > frameFirst_ ? last : frameFirst_ + 1, uint16_t(frameFlags_ | DecodeEvent::Cut));
    state_ = State::Hunt;
}
void SbusDecoder::flushFragment(ResultSet &result) {
    if (fragment_ && fragmentFirst_ <= fragmentLast_ && fragmentLast_) {
        DecodeEvent h;
        h.kind = SbusFragment; h.first = fragmentFirst_;
        h.flags = uint16_t(DecodeEvent::Cut | base());
        h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
        writer_.begin(result, h);
        writer_.end(result, fragmentLast_);
    }
    fragment_ = false;
}
void SbusDecoder::finish(uint32_t samples, ResultSet &result) {
    if (!configured_) return;
    if (rx_.active() && rx_.advance(samples, level_)) character(result);
    if (rx_.inLaterStop()) { rx_.endOfRecord(samples); character(result); }
    rx_.cancel();
    if (state_ == State::Collect) {
        // The frame runs past the record: emit what was captured, marked Cut.
        emitCutFrame(lastByteEnd_ > frameFirst_ ? lastByteEnd_ : samples, result);
    } else {
        fragmentLast_ = fragmentLast_ ? fragmentLast_ : samples;
        flushFragment(result);
    }
    clampToRecord(result, samples);
}
} // namespace openosc::decoding::protocols
