// Hub firmware, milestone M1: answer nodes, track presence, log presses.
// Serial commands (FSD 12.1): b = simulated press, s = status, r = reset counters.
// Game logic and arbitration follow in M2, the access point in M3.
#include "common.h"

constexpr int MAX_NODES = 8;

struct Node {
  bool used;
  bool online;
  uint8_t mac[6];
  uint32_t lastSeenMs;
  uint16_t batteryMv;
  uint16_t lastBuzzSeq;
  bool hasBuzzed;  // lastBuzzSeq is valid
  int8_t rssi;
  uint32_t presses;
  uint32_t duplicates;  // retries of a press that had already arrived
};

static Node nodes[MAX_NODES];
static Button button;

static Node *findOrAddNode(const uint8_t *mac) {
  Node *slot = nullptr;
  for (Node &n : nodes) {
    if (n.used && memcmp(n.mac, mac, 6) == 0) return &n;
    if (!n.used && !slot) slot = &n;
  }
  if (!slot) {  // table full: reuse an offline entry
    for (Node &n : nodes) {
      if (!n.online) {
        esp_now_del_peer(n.mac);
        slot = &n;
        break;
      }
    }
  }
  if (!slot || !addPeer(mac)) return nullptr;
  *slot = {};
  slot->used = true;
  memcpy(slot->mac, mac, 6);
  return slot;
}

static void reply(const Node &n, MsgType type, uint16_t seq) {
  radioSend(n.mac, makeHeader(type, seq));
}

static void handlePacket(const RxPacket &p) {
  MsgHeader h = p.header();
  if (h.type != MsgType::Hello && h.type != MsgType::Heartbeat && h.type != MsgType::Buzz) return;

  Node *n = findOrAddNode(p.mac);
  if (!n) return;

  n->lastSeenMs = millis();
  n->rssi = p.rssi;
  if (!n->online) {
    n->online = true;
    Serial.printf("node %s online, %d dBm\n", macToString(n->mac).c_str(), n->rssi);
  }

  if (h.type == MsgType::Buzz) {
    reply(*n, MsgType::BuzzAck, h.seq);  // always, the previous ACK may be lost
    if (n->hasBuzzed && n->lastBuzzSeq == h.seq) {
      n->duplicates++;
      return;
    }
    n->presses++;
    ledFlash();
    n->hasBuzzed = true;
    n->lastBuzzSeq = h.seq;
    MsgBuzz msg;
    memcpy(&msg, p.data, sizeof(msg));
    Serial.printf("BUZZ %s seq %u, press age %lu us, press time %lld us, %d dBm\n", macToString(n->mac).c_str(),
                  h.seq, (unsigned long)msg.pressAgeUs, p.rxUs - msg.pressAgeUs, p.rssi);
    return;
  }

  MsgStatus msg;
  memcpy(&msg, p.data, sizeof(msg));
  n->batteryMv = msg.batteryMv;
  if (h.type == MsgType::Hello) {
    reply(*n, MsgType::HelloAck, h.seq);
  } else {
    reply(*n, MsgType::HeartbeatAck, h.seq);
  }
}

static void hubPress(int64_t pressUs) {
  ledFlash();
  Serial.printf("BUZZ hub button, press time %lld us\n", pressUs);
}

static void printStatus() {
  Serial.printf("hub %s, channel %u, up %lu s\n", ownMac().c_str(), WIFI_CHANNEL, millis() / 1000);
  for (const Node &n : nodes) {
    if (!n.used) continue;
    Serial.printf("  node %s %s, %d dBm, %u mV, presses %lu, duplicates %lu\n", macToString(n.mac).c_str(),
                  n.online ? "online" : "OFFLINE", n.rssi, n.batteryMv, (unsigned long)n.presses,
                  (unsigned long)n.duplicates);
  }
}

static void handleCommand(char cmd) {
  if (cmd == 'b') {
    hubPress(esp_timer_get_time());
  } else if (cmd == 's') {
    printStatus();
  } else if (cmd == 'r') {
    for (Node &n : nodes) n.presses = n.duplicates = 0;
    Serial.println("counters reset");
  } else {
    Serial.println("commands: b = press, s = status, r = reset counters");
  }
}

void setup() {
  serialBegin();
  button.begin();
  radioBegin();
  Serial.printf("hub %s, fw %u, channel %u\n", ownMac().c_str(), FW_VERSION, WIFI_CHANNEL);
}

void loop() {
  int64_t pressUs;
  if (button.pressed(pressUs)) hubPress(pressUs);

  char cmd;
  long arg;
  if (readCommand(cmd, arg)) handleCommand(cmd);

  RxPacket p;
  while (radioReceive(p)) handlePacket(p);

  for (Node &n : nodes) {
    if (n.used && n.online && millis() - n.lastSeenMs > NODE_OFFLINE_MS) {
      n.online = false;
      Serial.printf("node %s offline\n", macToString(n.mac).c_str());
    }
  }

  ledUpdate(LED_WHITE);
  delay(1);
}
