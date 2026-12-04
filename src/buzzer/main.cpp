// Node firmware, milestone M1: find the hub, send heartbeats, report presses.
#include "common.h"

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static Button button;

static bool connected = false;
static uint8_t hubMac[6];
static uint16_t statusSeq = 0;
static uint8_t unanswered = 0;  // heartbeats without ACK
static uint32_t lastStatusMs = 0;

static bool buzzPending = false;
static uint16_t buzzSeq;
static int64_t buzzPressUs;
static uint32_t buzzSentMs;
static uint8_t buzzRetries;

static void sendStatus(MsgType type, const uint8_t *mac) {
  MsgStatus msg = {makeHeader(type, ++statusSeq), FW_VERSION, readBatteryMv()};
  radioSend(mac, msg);
  lastStatusMs = millis();
}

static void sendBuzz() {
  MsgBuzz msg = {makeHeader(MsgType::Buzz, buzzSeq), (uint32_t)(esp_timer_get_time() - buzzPressUs)};
  radioSend(hubMac, msg);
  buzzSentMs = millis();
}

static void disconnect() {
  Serial.println("hub lost, searching");
  esp_now_del_peer(hubMac);
  connected = false;
  buzzPending = false;
}

static void handlePacket(const RxPacket &p) {
  MsgHeader h = p.header();

  if (!connected) {
    if (h.type != MsgType::HelloAck || !addPeer(p.mac)) return;
    memcpy(hubMac, p.mac, 6);
    connected = true;
    unanswered = 0;
    Serial.printf("connected to hub %s\n", macToString(hubMac).c_str());
    sendStatus(MsgType::Heartbeat, hubMac);
    return;
  }

  if (memcmp(p.mac, hubMac, 6) != 0) return;

  if (h.type == MsgType::HeartbeatAck) {
    unanswered = 0;
  } else if (h.type == MsgType::BuzzAck && buzzPending && h.seq == buzzSeq) {
    buzzPending = false;
    unanswered = 0;
    Serial.printf("buzz %u confirmed after %lld us, %u retries\n", buzzSeq,
                  p.rxUs - buzzPressUs, buzzRetries);
  }
}

void setup() {
  serialBegin();
  button.begin();
  radioBegin();
  addPeer(BROADCAST);
  buzzSeq = (uint16_t)esp_random();  // so the first buzz after a restart is not seen as a duplicate
  Serial.printf("node %s, fw %u, channel %u, searching for hub\n", ownMac().c_str(), FW_VERSION, WIFI_CHANNEL);
}

void loop() {
  int64_t pressUs;
  if (button.pressed(pressUs)) {
    if (connected) {
      buzzPending = true;
      buzzSeq++;
      buzzPressUs = pressUs;
      buzzRetries = 0;
      sendBuzz();
    } else {
      Serial.println("press ignored, no hub");
    }
  }

  RxPacket p;
  while (radioReceive(p)) handlePacket(p);

  if (buzzPending && millis() - buzzSentMs >= BUZZ_RETRY_MS) {
    if (buzzRetries < BUZZ_MAX_RETRIES) {
      buzzRetries++;
      sendBuzz();
    } else {
      buzzPending = false;
      Serial.printf("buzz %u lost\n", buzzSeq);
    }
  }

  if (!connected) {
    if (millis() - lastStatusMs >= HELLO_INTERVAL_MS) sendStatus(MsgType::Hello, BROADCAST);
  } else if (millis() - lastStatusMs >= HEARTBEAT_INTERVAL_MS) {
    if (unanswered >= HEARTBEAT_MAX_MISSED) {
      disconnect();
    } else {
      unanswered++;
      sendStatus(MsgType::Heartbeat, hubMac);
    }
  }

  delay(1);
}
