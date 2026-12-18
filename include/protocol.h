// ESP-NOW messages between hub and nodes (FSD section 7).
#pragma once
#include <stdint.h>
#include <string.h>

constexpr uint32_t PROTO_MAGIC = 0x5A495551;  // "QUIZ"
constexpr uint8_t PROTO_VERSION = 3;

enum class MsgType : uint8_t {
  Hello = 1,
  HelloAck,
  Heartbeat,
  HeartbeatAck,
  Buzz,
  BuzzAck,
  Sleep,     // hub -> node: enter deep sleep
  SleepAck,
  State,     // hub -> node: NeoPixel colour
  LightAck   // node -> hub: the colour of a timed light is shown
};

enum class PixelColor : uint8_t { Off, Red, Green };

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

struct __attribute__((packed)) MsgBuzz {
  MsgHeader header;
  uint32_t pressAgeUs;  // time since the press, updated on every retry
};

struct __attribute__((packed)) MsgState {
  MsgHeader header;
  PixelColor color;
  uint8_t registered;  // the node is a player: onboard LED = NeoPixel
  uint8_t ackWanted;   // answer with LightAck, same seq
};

inline MsgHeader makeHeader(MsgType type, uint16_t seq) {
  return {PROTO_MAGIC, PROTO_VERSION, type, seq};
}

// Expected packet length per type, 0 = not handled
inline size_t msgLength(MsgType type) {
  switch (type) {
    case MsgType::Hello:
    case MsgType::Heartbeat: return sizeof(MsgStatus);
    case MsgType::Buzz: return sizeof(MsgBuzz);
    case MsgType::State: return sizeof(MsgState);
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
