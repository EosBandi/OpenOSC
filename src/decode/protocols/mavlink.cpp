#include "openosc/decode/protocols/mavlink.hpp"

namespace openosc::decoding::protocols {
namespace {
// The common MAVLink messages (mavlink/message_definitions/v1.0/common.xml, dialect v1.0): the ID, its
// CRC_EXTRA seed and its name. Enough for field use on ArduPilot and PX4 links; an ID not here still
// decodes (its structure, SYSID/COMPID/SEQ and payload), only its CRC is not checked and its name is the
// number. Regenerate from the dialect to add more (the seed is per message, not per protocol version).
struct Message { uint32_t id; uint8_t crcExtra; const char *name; };
constexpr Message Messages[] = {
    {0, 50, "HEARTBEAT"}, {1, 124, "SYS_STATUS"}, {2, 137, "SYSTEM_TIME"}, {4, 237, "PING"},
    {11, 89, "SET_MODE"}, {20, 214, "PARAM_REQUEST_READ"}, {21, 159, "PARAM_REQUEST_LIST"},
    {22, 220, "PARAM_VALUE"}, {23, 168, "PARAM_SET"}, {24, 24, "GPS_RAW_INT"}, {25, 23, "GPS_STATUS"},
    {26, 170, "SCALED_IMU"}, {27, 144, "RAW_IMU"}, {28, 67, "RAW_PRESSURE"}, {29, 115, "SCALED_PRESSURE"},
    {30, 39, "ATTITUDE"}, {31, 246, "ATTITUDE_QUATERNION"}, {32, 185, "LOCAL_POSITION_NED"},
    {33, 104, "GLOBAL_POSITION_INT"}, {34, 237, "RC_CHANNELS_SCALED"}, {35, 244, "RC_CHANNELS_RAW"},
    {36, 222, "SERVO_OUTPUT_RAW"}, {39, 254, "MISSION_ITEM"}, {40, 230, "MISSION_REQUEST"},
    {42, 28, "MISSION_CURRENT"}, {43, 132, "MISSION_REQUEST_LIST"}, {44, 221, "MISSION_COUNT"},
    {47, 153, "MISSION_ACK"}, {51, 196, "MISSION_REQUEST_INT"}, {62, 183, "NAV_CONTROLLER_OUTPUT"},
    {65, 118, "RC_CHANNELS"}, {66, 148, "REQUEST_DATA_STREAM"}, {70, 124, "RC_CHANNELS_OVERRIDE"},
    {74, 20, "VFR_HUD"}, {75, 158, "COMMAND_INT"}, {76, 152, "COMMAND_LONG"}, {77, 143, "COMMAND_ACK"},
    {83, 22, "ATTITUDE_TARGET"}, {85, 140, "POSITION_TARGET_LOCAL_NED"}, {87, 150, "POSITION_TARGET_GLOBAL_INT"},
    {105, 93, "HIGHRES_IMU"}, {109, 185, "RADIO_STATUS"}, {111, 34, "TIMESYNC"}, {125, 203, "POWER_STATUS"},
    {132, 85, "DISTANCE_SENSOR"}, {141, 47, "ALTITUDE"}, {147, 154, "BATTERY_STATUS"},
    {148, 178, "AUTOPILOT_VERSION"}, {230, 163, "ESTIMATOR_STATUS"}, {241, 90, "VIBRATION"},
    {242, 104, "HOME_POSITION"}, {245, 130, "EXTENDED_SYS_STATE"}, {253, 83, "STATUSTEXT"},
};
const Message *find(uint32_t id) {
    for (const auto &m : Messages) if (m.id == id) return &m;
    return nullptr;
}
} // namespace

uint16_t MavlinkDecoder::crcAccumulate(uint16_t crc, uint8_t byte) {
    uint8_t tmp = uint8_t(byte ^ uint8_t(crc & 0xFFu));
    tmp = uint8_t(tmp ^ uint8_t(tmp << 4));
    return uint16_t((crc >> 8) ^ (uint16_t(tmp) << 8) ^ (uint16_t(tmp) << 3) ^ (tmp >> 4));
}
const char *MavlinkDecoder::messageName(uint32_t id) {
    const Message *m = find(id);
    return m ? m->name : nullptr;
}
bool MavlinkDecoder::crcExtra(uint32_t id, uint8_t &out) {
    const Message *m = find(id);
    if (!m) return false;
    out = m->crcExtra;
    return true;
}
bool MavlinkDecoder::configure(const MavlinkOptions &options, const Rational &fs) {
    inverted_ = options.inverted;
    format_ = CharacterFormat{}; // 8N1, LSB first: the defaults.
    configured_ = options.valid() && BitClock::of(fs, options.baud, clock_);
    return configured_;
}
void MavlinkDecoder::start(ResultSet &result, int initialLevel) {
    writer_.reset(); rx_.cancel();
    frameFirst_ = fragmentFirst_ = fragmentLast_ = lastByteEnd_ = 0;
    messageId_ = 0; crc_ = 0xFFFF; crcReceived_ = crcCalc_ = 0;
    len_ = payloadSeen_ = headerSeen_ = headerNeed_ = crcSeen_ = signatureSeen_ = 0;
    sysId_ = compId_ = seq_ = incompat_ = 0;
    state_ = State::Hunt;
    v2_ = signed_ = crcKnown_ = false;
    level_ = int8_t(initialLevel < 0 ? -1 : (initialLevel ? 1 : 0) ^ int(inverted_));
    fragment_ = level_ == 0; // At space when the record begins: inside something.
    result.initialLevel = int8_t(initialLevel);
}
void MavlinkDecoder::feed(const Transition *transitions, unsigned count, ResultSet &result) {
    if (!configured_) return;
    for (unsigned i = 0; i < count; ++i) edge(transitions[i].index, (transitions[i].level ? 1 : 0) ^ int(inverted_), result);
}
void MavlinkDecoder::edge(uint32_t index, int level, ResultSet &result) {
    if (level_ < 0) { level_ = int8_t(level ^ 1); fragment_ = level_ == 0; }
    if (level == level_) return;
    if (rx_.active() && rx_.advance(index, level_)) character(result);
    else if (level == 0 && rx_.inLaterStop()) { rx_.cutStop(index); character(result); } // START in the stop bit.
    level_ = int8_t(level);
    if (level) return;        // A rising edge to mark: nothing to start.
    if (rx_.active()) return; // An edge inside a character.
    rx_.begin(format_, clock_, index);
}
void MavlinkDecoder::character(ResultSet &result) {
    if (rx_.falseStart()) return; // A glitch shorter than half a bit: no byte.
    const uint8_t value = uint8_t(rx_.value());
    lastByteEnd_ = rx_.end();
    if (state_ != State::Hunt && !rx_.stopOk()) writer_.edit(result).flags |= Framing;
    onByte(value, rx_.start(), rx_.end(), result);
}
void MavlinkDecoder::onByte(uint8_t value, uint32_t first, uint32_t last, ResultSet &result) {
    switch (state_) {
    case State::Hunt:
        if (value == StxV1 || value == StxV2) { flushFragment(result); beginFrame(value == StxV2, first, result); }
        else { if (!fragment_) { fragment_ = true; fragmentFirst_ = first; } fragmentLast_ = last; }
        return;
    case State::Header:
        crc_ = crcAccumulate(crc_, value);
        if (v2_) {
            switch (headerSeen_) {
            case 0: len_ = value; break;
            case 1: incompat_ = value; break;
            case 3: seq_ = value; break;
            case 4: sysId_ = value; break;
            case 5: compId_ = value; break;
            case 6: messageId_ = value; break;
            case 7: messageId_ |= uint32_t(value) << 8; break;
            case 8: messageId_ |= uint32_t(value) << 16; break;
            default: break; // byte 2 is COMPAT: in the CRC, nothing kept.
            }
        } else {
            switch (headerSeen_) {
            case 0: len_ = value; break;
            case 1: seq_ = value; break;
            case 2: sysId_ = value; break;
            case 3: compId_ = value; break;
            case 4: messageId_ = value; break;
            default: break;
            }
        }
        if (++headerSeen_ == headerNeed_) state_ = len_ ? State::Payload : State::Crc;
        return;
    case State::Payload:
        crc_ = crcAccumulate(crc_, value);
        writer_.push(result, value, first, last);
        if (++payloadSeen_ == len_) state_ = State::Crc;
        return;
    case State::Crc:
        if (crcSeen_ == 0) { crcReceived_ = value; ++crcSeen_; return; }
        crcReceived_ = uint16_t(crcReceived_ | (uint16_t(value) << 8));
        ++crcSeen_;
        {
            uint8_t extra;
            crcKnown_ = crcExtra(messageId_, extra);
            if (crcKnown_) crcCalc_ = crcAccumulate(crc_, extra);
        }
        if (v2_ && (incompat_ & IncompatSigned)) { signed_ = true; signatureSeen_ = 0; state_ = State::Signature; return; }
        closeFrame(last, uint16_t(crcKnown_ ? (crcReceived_ != crcCalc_ ? CheckFailed : 0) : NotChecked), result);
        return;
    case State::Signature:
        if (++signatureSeen_ == SignatureBytes) closeFrame(last, uint16_t(crcKnown_ ? (crcReceived_ != crcCalc_ ? CheckFailed : 0) : NotChecked), result);
        return;
    }
}
void MavlinkDecoder::beginFrame(bool v2, uint32_t first, ResultSet &result) {
    frameFirst_ = first;
    v2_ = v2; signed_ = crcKnown_ = false;
    headerSeen_ = payloadSeen_ = crcSeen_ = signatureSeen_ = 0;
    headerNeed_ = v2 ? 9 : 5;
    len_ = 0; messageId_ = 0; sysId_ = compId_ = seq_ = incompat_ = 0;
    crc_ = 0xFFFF; crcReceived_ = crcCalc_ = 0;
    state_ = State::Header;
    DecodeEvent h;
    h.kind = MavlinkFrame; h.first = h.last = first;
    h.format = makeFormat(DecodeEvent::Bytes, 8);
    h.flags = base();
    h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
    writer_.begin(result, h);
}
void MavlinkDecoder::closeFrame(uint32_t last, uint16_t flags, ResultSet &result) {
    // A v2 incompat byte with any bit other than signed means the frame uses a feature this decoder does
    // not model; the layout after the payload may differ, so flag it (Note) rather than trust the decode.
    const bool incompatUnknown = v2_ && (incompat_ & uint8_t(~IncompatSigned));
    auto &e = writer_.edit(result);
    e.field = (messageId_ & 0xFFFFFFu) | (v2_ ? V2 : 0u) | (signed_ ? Signed : 0u) | (crcKnown_ ? CrcChecked : 0u) |
              (incompatUnknown ? IncompatUnknown : 0u);
    e.aux = (e.aux & (0xFFu << GroupShift)) | sysId_ | (uint32_t(compId_) << 8) | (uint32_t(seq_) << 16);
    writer_.end(result, last, uint16_t(flags | (incompatUnknown ? Note : 0u)));
    state_ = State::Hunt;
}
void MavlinkDecoder::flushFragment(ResultSet &result) {
    if (fragment_ && fragmentFirst_ <= fragmentLast_ && fragmentLast_) {
        DecodeEvent h;
        h.kind = MavlinkFragment; h.first = fragmentFirst_;
        h.flags = uint16_t(DecodeEvent::Cut | base());
        h.aux = uint32_t(writer_.nextGroup()) << GroupShift;
        writer_.begin(result, h);
        writer_.end(result, fragmentLast_);
    }
    fragment_ = false;
}
void MavlinkDecoder::finish(uint32_t samples, ResultSet &result) {
    if (!configured_) return;
    if (rx_.active() && rx_.advance(samples, level_)) character(result);
    if (rx_.inLaterStop()) { rx_.endOfRecord(samples); character(result); }
    rx_.cancel();
    if (state_ != State::Hunt) {
        // The frame runs past the record: close what was received, marked Cut. If the record cut the
        // signature the CRC was already received and checked, so keep that verdict (crcKnown_ is true only
        // then); otherwise the CRC was not reached and crcKnown_ is false, so this reports NotChecked. This
        // mirrors the normal close so the CrcChecked field bit and the status flag never disagree.
        const uint32_t last = lastByteEnd_ > frameFirst_ ? lastByteEnd_ : samples;
        const uint16_t crcFlags = crcKnown_ ? uint16_t(crcReceived_ != crcCalc_ ? CheckFailed : 0) : uint16_t(NotChecked);
        closeFrame(last, uint16_t(DecodeEvent::Cut | crcFlags), result);
    } else {
        fragmentLast_ = fragmentLast_ ? fragmentLast_ : samples;
        flushFragment(result);
    }
    clampToRecord(result, samples);
}
} // namespace openosc::decoding::protocols
