// ESP-NOW messages between hub and nodes (FSD section 7).
#pragma once
#include <stdint.h>
#include <string.h>

constexpr uint32_t PROTO_MAGIC = 0x5A495551;  // "QUIZ"
constexpr uint8_t PROTO_VERSION = 5;

enum class MsgType : uint8_t {
  Hello = 1,
  HelloAck,
  Heartbeat,
  HeartbeatAck,
  Buzz,
  BuzzAck,
  Sleep,     // hub -> node: enter deep sleep
  SleepAck,
  Light,     // hub -> node: show a light, the node times it itself
  LightAck   // node -> hub: the light command has arrived and is shown
};

enum class PixelColor : uint8_t { Off, Red, Green };

// How a light looks. The node draws it; a single pixel and a 16 pixel ring get the same command.
//   Solid: the colour (a ring lights all over)    Blink: on and off every BLINK_HALF_MS
//   Run:   a ring runs one pixel once round in durationMs; a single pixel is solid
enum class LightPattern : uint8_t { Solid, Blink, Run };

// What the hub wants a buzzer to show. The node ends it itself after durationMs.
struct LightCmd {
  PixelColor color = PixelColor::Off;
  LightPattern pattern = LightPattern::Solid;
  bool registered = false;  // the buzzer is a player: onboard LED = NeoPixel
  bool offOnPress = false;  // the node switches the light off at once when its button is pressed
  uint16_t durationMs = 0;  // 0 = until the next command
  uint16_t id = 0;          // timed light of a game step, 0 = none; a Buzz names it

  bool operator==(const LightCmd &o) const {
    return color == o.color && pattern == o.pattern && registered == o.registered && offOnPress == o.offOnPress &&
           durationMs == o.durationMs && id == o.id;
  }
  bool operator!=(const LightCmd &o) const { return !(*this == o); }
};

struct __attribute__((packed)) MsgHeader {
  uint32_t magic;
  uint8_t version;
  MsgType type;
  uint16_t seq;  // an ACK echoes the seq of the message it answers
};

// Hello, Heartbeat
struct __attribute__((packed)) MsgStatus {
  MsgHeader header;
  uint16_t fwVersion;
  uint16_t batteryMv;
};

constexpr uint32_t NO_LIGHT = UINT32_MAX;

struct __attribute__((packed)) MsgBuzz {
  MsgHeader header;
  uint32_t pressAgeUs;     // time since the press, updated on every retry
  uint16_t litId;          // id of the light the node showed last (LightCmd::id), 0 = none
  uint32_t sinceLightUs;   // from that light coming on to the press, measured on the node; NO_LIGHT = none
};

// seq is the id of the command. An ACK (LightAck) echoes it, a repeat is not shown again.
struct __attribute__((packed)) MsgLight {
  MsgHeader header;
  PixelColor color;
  LightPattern pattern;
  uint8_t flags;  // bit 0 registered, bit 1 offOnPress
  uint16_t durationMs;
};

inline MsgHeader makeHeader(MsgType type, uint16_t seq);

inline MsgLight toMsg(const LightCmd &c, uint16_t seq) {
  return {makeHeader(MsgType::Light, seq), c.color, c.pattern, (uint8_t)((c.registered ? 1 : 0) | (c.offOnPress ? 2 : 0)),
          c.durationMs};
}

// A timed light of a game step uses its seq as id; any other command has id 0.
inline LightCmd fromMsg(const MsgLight &m) {
  LightCmd c;
  c.color = m.color;
  c.pattern = m.pattern;
  c.registered = m.flags & 1;
  c.offOnPress = m.flags & 2;
  c.durationMs = m.durationMs;
  c.id = m.header.seq < 0x8000 ? m.header.seq : 0;
  return c;
}

inline MsgHeader makeHeader(MsgType type, uint16_t seq) {
  return {PROTO_MAGIC, PROTO_VERSION, type, seq};
}

// Expected packet length per type, 0 = not handled
inline size_t msgLength(MsgType type) {
  switch (type) {
    case MsgType::Hello:
    case MsgType::Heartbeat: return sizeof(MsgStatus);
    case MsgType::Buzz: return sizeof(MsgBuzz);
    case MsgType::Light: return sizeof(MsgLight);
    case MsgType::LightAck:
    case MsgType::HelloAck:
    case MsgType::HeartbeatAck:
    case MsgType::BuzzAck:
    case MsgType::Sleep:
    case MsgType::SleepAck: return sizeof(MsgHeader);
    default: return 0;
  }
}

inline bool isValidPacket(const uint8_t *data, int len) {
  if (len < (int)sizeof(MsgHeader)) return false;
  MsgHeader h;
  memcpy(&h, data, sizeof(h));
  return h.magic == PROTO_MAGIC && h.version == PROTO_VERSION && msgLength(h.type) == (size_t)len;
}
