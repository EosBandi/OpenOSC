#include "openosc/decode/result.hpp"
#include "openosc/decode/protocols/types.hpp"
#include <algorithm>
#include <cstring>

namespace openosc::decoding {
void ResultSet::reset(const RecordKey &key, uint32_t settingsHash, Protocol protocol) {
    key_ = key; settingsHash_ = settingsHash; protocol_ = protocol;
    count_ = used_ = 0; lost_ = 0;
    uartTimingBegin_ = Pool; uartFramePoints_ = 0;
    processed = samples = glitches = skipped = cycles = dropped = overflows = clipped = 0; flagsSeen = 0;
    status = DecodeStatus::Decoding; initialLevel = -1; channel = 0;
    samplesPerSecond = {}; triggerIndex = 0; triggered = false; window = 1;
    lines = 0; difference = hysteresisAuto = levelsKnown = measuring = false;
    thresholdMv[0] = thresholdMv[1] = 0; hysteresisMv[0] = hysteresisMv[1] = 0;
}
bool ResultSet::append(const DecodeEvent &event) {
    if (count_ >= Events) { ++lost_; return false; }
    events_[count_++] = event;
    return true;
}
uint16_t ResultSet::reserve(unsigned bytes) {
    if (bytes > Pool - used_ || count_ >= Events) return 0xFFFF;
    const uint16_t offset = uint16_t(used_);
    used_ += bytes;
    return offset;
}
uint16_t ResultSet::extend(unsigned bytes, unsigned width) {
    if (!count_) return 0xFFFF;
    const auto &e = events_[count_ - 1];
    if (e.payload == 0xFFFF || unsigned(e.payload) + unsigned(e.count) * width != used_ || bytes > Pool - used_) return 0xFFFF;
    const uint16_t offset = uint16_t(used_);
    used_ += bytes;
    return offset;
}
void ResultSet::uartCharacterStart(uint32_t first) {
    auto *event = lastEvent();
    constexpr unsigned Bytes = sizeof(uint32_t);
    if (!event || event->kind != protocols::UartData || event->count < 2 ||
        event->uartStarts + 2u != event->count || uartTimingBegin_ < used_ + Bytes) return;
    uartTimingBegin_ -= Bytes;
    // The first START is already event->first. Store later ones relative to it so the
    // record's origin can be applied to the event without rewriting each character.
    if (!event->uartStarts) event->field = uartTimingBegin_;
    ++event->uartStarts;
    const uint32_t delta = first - event->first;
    std::memcpy(pool_ + uartTimingBegin_, &delta, Bytes);
}
bool ResultSet::uartCharacter(const DecodeEvent &event, unsigned index, uint32_t &first, uint32_t &last) const {
    if (event.kind != protocols::UartData || index >= event.count) return false;
    if (event.count == 1) {
        first = event.first; last = event.last;
        return last > first;
    }
    constexpr unsigned Bytes = sizeof(uint32_t);
    const unsigned reach = unsigned(event.count - 2) * Bytes;
    // A dense record can grow its payload over the most recent timing entries. A group
    // with incomplete timing still has all of its values available to the table and strip.
    if (!uartFramePoints_ || event.uartStarts != event.count - 1 ||
        event.field > Pool - Bytes || event.field < used_ + reach) return false;
    const auto start = [&](unsigned character) {
        if (!character) return event.first;
        uint32_t delta;
        std::memcpy(&delta, pool_ + event.field - (character - 1) * Bytes, Bytes);
        return event.first + delta;
    };
    first = start(index);
    const uint32_t limit = index + 1 < event.count ? start(index + 1) : event.last;
    if (limit <= first) return false;
    last = first + std::min(uartFramePoints_, limit - first);
    return true;
}
bool ResultSets::acquire(ResultLease &out) {
    if (!hasPublished_ || held()) return false;
    leased_ = uint8_t(published_);
    out = {leased_, ++ticket_};
    return true;
}
void ResultSets::release(const ResultLease &lease) {
    if (lease.valid() && lease.slot == leased_ && lease.ticket == ticket_) leased_ = 0xFF;
}
const ResultSet *ResultSets::leased(const ResultLease &lease) const {
    return lease.valid() && lease.slot == leased_ && lease.ticket == ticket_ ? &sets_[leased_] : nullptr;
}
} // namespace openosc::decoding
