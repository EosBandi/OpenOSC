#include "openosc/decode/protocols/dshot.hpp"

namespace openosc::decoding::protocols {
namespace {
// GCR nibble -> 5-bit quintet (bidirectional DShot reply), from the Betaflight / BLHeli_32 table.
constexpr uint8_t kEncode[16] = {0x19, 0x1B, 0x12, 0x13, 0x1D, 0x15, 0x16, 0x17,
                                 0x1A, 0x09, 0x0A, 0x0B, 0x1E, 0x0D, 0x0E, 0x0F};
uint8_t gcr12(uint16_t v12) { return uint8_t((v12 ^ (v12 >> 4) ^ (v12 >> 8)) & 0x0Fu); }
// The 20-bit GCR of a 12-bit reply value (its inverted CRC appended, then each nibble encoded).
uint32_t gcrOf(unsigned v12) {
    const uint16_t d16 = uint16_t((v12 << 4) | ((~gcr12(uint16_t(v12))) & 0x0Fu));
    uint32_t g = 0;
    for (int n = 3; n >= 0; --n) g = (g << 5) | kEncode[(d16 >> (n * 4)) & 0xF];
    return g;
}
} // namespace
uint8_t DshotDecoder::encodeNibble(uint8_t nibble) { return kEncode[nibble & 0xF]; }
uint8_t DshotDecoder::decodeQuintet(uint8_t quintet) {
    for (uint8_t n = 0; n < 16; ++n)
        if (kEncode[n] == (quintet & 0x1F)) return n;
    return 0xFF;
}
bool DshotDecoder::configure(const DshotOptions &options, const Rational &fs) {
    bidirectional_ = options.bidirectional;
    configured_ = fs.valid();
    return configured_;
}
void DshotDecoder::start(ResultSet &result, int initialLevel) {
    writer_.reset();
    riseIndex_ = frameFirst_ = lastFall_ = frameT_ = tPeriod_ = cmdEnd_ = cmdPeriod_ = 0;
    bits_ = 0; replyCount_ = 0; replyOverflow_ = false;
    state_ = State::Hunt;
    frameTKnown_ = false;
    const int eff = initialLevel < 0 ? -1 : (initialLevel ? 1 : 0) ^ (bidirectional_ ? 1 : 0);
    level_ = int8_t(eff);
    result.initialLevel = int8_t(initialLevel);
}
void DshotDecoder::feed(const Transition *transitions, unsigned count, ResultSet &result) {
    if (!configured_) return;
    for (unsigned i = 0; i < count; ++i) {
        const int eff = (transitions[i].level ? 1 : 0) ^ (bidirectional_ ? 1 : 0);
        edge(transitions[i].index, eff, result);
    }
}
void DshotDecoder::edge(uint32_t index, int level, ResultSet &result) {
    if (level_ < 0) level_ = int8_t(level ^ 1);
    if (level == level_) return;
    level_ = int8_t(level);
    switch (state_) {
    case State::Hunt:
    case State::Frame:
        command(index, level, result);
        return;
    case State::ReplyWait:
        if (level) { // The first edge of the ESC reply (rising from the idle-low effective stream).
            if (index - cmdEnd_ > cmdPeriod_ * 40u) { // Too late to be a reply: treat as the next command.
                state_ = State::Hunt;
                command(index, level, result);
            } else {
                replyCount_ = 0; replyOverflow_ = false; replyEdges_[replyCount_++] = index;
                state_ = State::ReplyCollect;
            }
        }
        return;
    case State::ReplyCollect:
        if (index - replyEdges_[replyCount_ - 1] > cmdPeriod_ * 3u) { // The reply ended; this begins a command.
            decodeReply(result);
            state_ = State::Hunt;
            command(index, level, result);
        } else if (replyCount_ < MaxReplyEdges) {
            replyEdges_[replyCount_++] = index;
        } else {
            replyOverflow_ = true;
        }
        return;
    }
}
void DshotDecoder::command(uint32_t index, int level, ResultSet &result) {
    if (level) { // Rising edge: a command bit (or frame) begins.
        if (state_ == State::Frame) {
            const uint32_t lowGap = index - lastFall_;
            if (frameTKnown_ && lowGap > (frameT_ * 3u) / 4u) {
                emitFragment(lastFall_, result);
                state_ = State::Hunt;
            } else if (bits_ == 1 && !frameTKnown_) {
                frameT_ = index - frameFirst_;
                tPeriod_ = frameT_;
                frameTKnown_ = true;
            }
        }
        if (state_ == State::Hunt) {
            state_ = State::Frame;
            frameFirst_ = index;
            bits_ = 0;
            frameTKnown_ = false;
        }
        riseIndex_ = index;
        return;
    }
    lastFall_ = index;
    if (state_ != State::Frame) return;
    if (bits_ < BitsPerFrame) highTimes_[bits_] = index - riseIndex_;
    ++bits_;
    if (bits_ == BitsPerFrame) {
        emitFrame(result);
        if (bidirectional_) {
            state_ = State::ReplyWait;
            cmdEnd_ = lastFall_;
            cmdPeriod_ = frameT_ ? frameT_ : tPeriod_;
            replyCount_ = 0; replyOverflow_ = false;
        } else {
            state_ = State::Hunt;
        }
    }
}
void DshotDecoder::emitFrame(ResultSet &result) {
    const uint32_t t = frameT_ ? frameT_ : tPeriod_;
    const uint32_t threshold = (t * 9u) / 16u;
    uint16_t frame = 0;
    for (unsigned i = 0; i < BitsPerFrame; ++i)
        frame = uint16_t(frame << 1 | (highTimes_[i] >= threshold ? 1u : 0u));
    const unsigned throttle = (frame >> 5) & 0x7FFu;
    const unsigned telem = (frame >> 4) & 1u;
    const unsigned crcRecv = frame & 0x0Fu;
    const unsigned core = crcCore(frame);
    const unsigned crcCalc = bidirectional_ ? (~core) & 0x0Fu : core;
    DecodeEvent h;
    h.kind = DshotFrame;
    h.first = frameFirst_;
    h.last = lastFall_;
    h.field = uint32_t(throttle) | uint32_t(telem) << 11 | uint32_t(crcRecv) << 12 | uint32_t(crcCalc) << 16;
    h.aux = (t & 0xFFFFFFu) | uint32_t(writer_.nextGroup()) << GroupShift;
    h.format = DecodeEvent::None;
    uint16_t flags = 0;
    if (crcRecv != crcCalc) flags |= CheckFailed;
    if (t < MinBitPoints) flags |= FsLow;
    h.flags = flags;
    writer_.block(result, h, nullptr, 0, nullptr, 0);
    bits_ = 0;
}
void DshotDecoder::emitFragment(uint32_t last, ResultSet &result) {
    if (!bits_ || last <= frameFirst_) { bits_ = 0; return; }
    DecodeEvent h;
    h.kind = DshotFragment;
    h.first = frameFirst_;
    h.last = last;
    h.flags = uint16_t(DecodeEvent::Cut);
    h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
    writer_.block(result, h, nullptr, 0, nullptr, 0);
    bits_ = 0;
}
unsigned DshotDecoder::replyLevelAt(uint32_t t) const { // Idle-low effective stream; each edge flips it.
    unsigned n = 0;
    for (unsigned i = 0; i < replyCount_; ++i) n += replyEdges_[i] <= t;
    return n & 1u;
}
bool DshotDecoder::verifyReply(unsigned v12, uint32_t origin, uint32_t period) const {
    const uint32_t gcr = gcrOf(v12);
    uint8_t s[21];
    s[0] = 0; // Seed; the reply idles low on the effective stream.
    for (int i = 0; i < 20; ++i) s[i + 1] = uint8_t(s[i] ^ ((gcr >> (19 - i)) & 1u));
    unsigned expected = 0, matched = 0;
    const int64_t lo = int64_t(origin) - period, hi = int64_t(origin) + int64_t(period) * 21;
    for (int k = 1; k < 21; ++k) {
        if (s[k] == s[k - 1]) continue;
        ++expected;
        const int64_t at = int64_t(origin) + int64_t(period) * k;
        for (unsigned i = 0; i < replyCount_; ++i) {
            const int64_t e = int64_t(replyEdges_[i]);
            if (e <= lo || e >= hi) continue;
            const int64_t d = e > at ? e - at : at - e;
            if (d * 100 <= int64_t(period) * 45) { ++matched; break; }
        }
    }
    unsigned observed = 0;
    for (unsigned i = 0; i < replyCount_; ++i)
        if (int64_t(replyEdges_[i]) > lo && int64_t(replyEdges_[i]) < hi) ++observed;
    return expected == matched && observed == expected;
}
bool DshotDecoder::tryReply(uint32_t period, unsigned lead, unsigned &v12Out, uint32_t &periodOut) {
    if (period < 2) return false;
    const int64_t origin = int64_t(replyEdges_[0]) - int64_t(period) * (lead + 1);
    uint32_t v = 0;
    for (int k = 0; k < 21; ++k) {
        const int64_t t = origin + int64_t(period) * k + period / 2;
        v = (v << 1) | (t < 0 ? 0u : replyLevelAt(uint32_t(t)));
    }
    const uint32_t gcr = (v ^ (v >> 1)) & 0xFFFFFu;
    uint16_t d16 = 0;
    for (int q = 3; q >= 0; --q) {
        const uint8_t n = decodeQuintet(uint8_t((gcr >> (q * 5)) & 0x1F));
        if (n == 0xFF) return false;
        d16 = uint16_t(d16 << 4 | n);
    }
    uint16_t csum = uint16_t(d16 ^ (d16 >> 8));
    csum = uint16_t(csum ^ (csum >> 4));
    if ((csum & 0x0Fu) != 0x0Fu) return false;
    const unsigned v12 = d16 >> 4;
    if (origin < 0 || !verifyReply(v12, uint32_t(origin), period)) return false;
    v12Out = v12;
    periodOut = v12 == 0x0FFFu ? 0u : (uint32_t(v12 & 0x1FFu) << (v12 >> 9)); // 0x0FFF: motor stopped.
    return true;
}
void DshotDecoder::decodeReply(ResultSet &result) {
    const uint32_t first = replyCount_ ? replyEdges_[0] : cmdEnd_;
    const uint32_t last = replyCount_ ? replyEdges_[replyCount_ - 1] : cmdEnd_;
    if (replyCount_ >= 4 && !replyOverflow_) {
        uint32_t cands[6];
        unsigned nc = 0;
        uint32_t minGap = 0xFFFFFFFFu;
        for (unsigned i = 1; i < replyCount_; ++i) {
            const uint32_t g = replyEdges_[i] - replyEdges_[i - 1];
            if (g < minGap) minGap = g;
        }
        const uint32_t span = replyEdges_[replyCount_ - 1] - replyEdges_[0];
        cands[nc++] = minGap;
        for (unsigned div = 17; div <= 19; ++div) cands[nc++] = (span + div / 2) / div;
        if (cmdPeriod_) cands[nc++] = (cmdPeriod_ * 4u + 2u) / 5u;
        for (unsigned ci = 0; ci < nc; ++ci)
            for (unsigned lead = 0; lead < 2; ++lead) {
                unsigned v12; uint32_t periodUs;
                if (tryReply(cands[ci], lead, v12, periodUs)) {
                    emitTelemetry(first, last, v12, periodUs, v12 == 0x0FFFu ? uint16_t(Note) : uint16_t(0), result);
                    return;
                }
            }
    }
    emitTelemetry(first, last, 0, 0, CheckFailed, result); // The reply could not be decoded.
}
void DshotDecoder::emitTelemetry(uint32_t first, uint32_t last, unsigned v12, uint32_t periodUs, uint16_t flags, ResultSet &result) {
    DecodeEvent h;
    h.kind = DshotTelemetry;
    h.first = first;
    h.last = last;
    h.field = v12 & 0x0FFFu;
    h.aux = (periodUs & 0xFFFFFFu) | uint32_t(writer_.nextGroup()) << GroupShift;
    h.format = DecodeEvent::None;
    h.flags = flags;
    writer_.block(result, h, nullptr, 0, nullptr, 0);
}
void DshotDecoder::finish(uint32_t samples, ResultSet &result) {
    if (!configured_ || level_ < 0) return;
    if (state_ == State::Frame && bits_) emitFragment(level_ ? samples : lastFall_, result);
    else if (state_ == State::ReplyCollect) decodeReply(result);
    clampToRecord(result, samples);
}
} // namespace openosc::decoding::protocols
