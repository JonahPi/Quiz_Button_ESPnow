// Node firmware, milestone M1: find the hub, send heartbeats, report presses.
// Serial commands (FSD 12.1): b = simulated press, t [n] = burst test, x = stop, s = status.
#include "common.h"

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static Button button;

static bool connected = false;
static uint8_t hubMac[6];
static uint16_t statusSeq = 0;
static uint8_t unanswered = 0;  // heartbeats without ACK
static uint32_t lastStatusMs = 0;
static uint32_t activityMs = 0;  // last hub packet or own press

static bool buzzPending = false;
static uint16_t buzzSeq;
static int64_t buzzPressUs;
static uint32_t buzzSentMs;
static uint8_t buzzRetries;
static int8_t hubRssi;
static LightEngine light;          // the light the hub asked for; runs on its own
static bool haveLight = false;     // lastLightSeq is valid
static uint16_t lastLightSeq;      // a repeat of this command is acknowledged but not shown again
static uint16_t buzzLitId;         // the light the press happened in, see MsgBuzz
static uint32_t buzzSinceLightUs;

// Burst test
struct TestStats {
  uint32_t sent, confirmed, lost, retried, retries;
  uint32_t rttMinUs, rttMaxUs;
  uint64_t rttSumUs;
};
static bool testRunning = false;
static uint32_t testRemaining;
static uint32_t testNextMs;
static TestStats stats;

static void sendStatus(MsgType type, const uint8_t *mac) {
  MsgStatus msg = {makeHeader(type, ++statusSeq), FW_VERSION, readBatteryMv()};
  radioSend(mac, msg);
  lastStatusMs = millis();
}

static void sendBuzz() {
  MsgBuzz msg = {makeHeader(MsgType::Buzz, buzzSeq), (uint32_t)(esp_timer_get_time() - buzzPressUs), buzzLitId,
                 buzzSinceLightUs};
  radioSend(hubMac, msg);
  buzzSentMs = millis();
}

static void startBuzz(int64_t pressUs) {
  buzzPending = true;
  buzzSeq++;
  buzzPressUs = pressUs;
  light.press(pressUs, buzzLitId, buzzSinceLightUs);  // may switch the light off at once
  buzzRetries = 0;
  sendBuzz();
}

static void finishBuzz(bool confirmed, uint32_t rttUs) {
  buzzPending = false;
  if (!testRunning) {
    if (confirmed) Serial.printf("buzz %u confirmed after %lu us, %u retries\n", buzzSeq, (unsigned long)rttUs, buzzRetries);
    else Serial.printf("buzz %u lost\n", buzzSeq);
    return;
  }
  stats.retries += buzzRetries;
  if (buzzRetries) stats.retried++;
  if (!confirmed) {
    stats.lost++;
    Serial.printf("test: press %lu lost\n", (unsigned long)stats.sent);
    return;
  }
  stats.confirmed++;
  stats.rttSumUs += rttUs;
  if (rttUs < stats.rttMinUs) stats.rttMinUs = rttUs;
  if (rttUs > stats.rttMaxUs) stats.rttMaxUs = rttUs;
}

static void endTest() {
  testRunning = false;
  Serial.printf("test done: sent %lu, confirmed %lu, lost %lu\n", (unsigned long)stats.sent,
                (unsigned long)stats.confirmed, (unsigned long)stats.lost);
  Serial.printf("  presses needing a retry %lu, retries total %lu\n", (unsigned long)stats.retried,
                (unsigned long)stats.retries);
  if (stats.confirmed) {
    Serial.printf("  round trip us: min %lu, avg %lu, max %lu\n", (unsigned long)stats.rttMinUs,
                  (unsigned long)(stats.rttSumUs / stats.confirmed), (unsigned long)stats.rttMaxUs);
  }
}

static void runTest() {
  if (!testRunning || buzzPending) return;
  if (testRemaining == 0) {
    endTest();
    return;
  }
  if (!connected || (int32_t)(millis() - testNextMs) < 0) return;
  testRemaining--;
  stats.sent++;
  testNextMs = millis() + TEST_PRESS_INTERVAL_MS + esp_random() % 20;  // jitter: two nodes drift apart
  startBuzz(esp_timer_get_time());
}

static void disconnect() {
  Serial.println("hub lost, searching");
  if (buzzPending) finishBuzz(false, 0);
  esp_now_del_peer(hubMac);
  connected = false;
  haveLight = false;
  light.clear();
}

static void press(int64_t pressUs) {
  activityMs = millis();
  if (testRunning) return;
  if (connected) startBuzz(pressUs);
  else Serial.println("press ignored, no hub");
}

static void handleCommand(char cmd, long arg) {
  if (cmd == 'b') {
    press(esp_timer_get_time());
  } else if (cmd == 't') {
    if (!connected) {
      Serial.println("no hub, test not started");
      return;
    }
    stats = {};
    stats.rttMinUs = UINT32_MAX;
    testRemaining = arg > 0 ? arg : TEST_DEFAULT_PRESSES;
    testNextMs = millis();
    buzzPending = false;
    testRunning = true;
    Serial.printf("test: %lu presses\n", (unsigned long)testRemaining);
  } else if (cmd == 'x') {
    if (testRunning) {
      if (buzzPending) finishBuzz(false, 0);
      endTest();
    }
  } else if (cmd == 'l') {
    LightCmd demo;
    demo.color = PixelColor::Green;
    demo.pattern = LightPattern::Run;
    demo.registered = light.registered;
    demo.durationMs = arg > 0 && arg < 60000 ? arg : 3000;
    light.apply(demo, esp_timer_get_time());
    Serial.printf("green timed light, %u ms\n", demo.durationMs);
  } else if (cmd == 's') {
    printStartReason();
    if (connected) Serial.printf("node %s, hub %s, %d dBm, light %s\n", ownMac().c_str(), macToString(hubMac).c_str(), hubRssi, light.showing() ? "on" : "off");
    else Serial.printf("node %s, searching for hub\n", ownMac().c_str());
    Serial.printf("battery %u mV\n", readBatteryMv());
  } else {
    Serial.println("commands: b = press, t [n] = burst test, x = stop, s = status, l [ms] = timed light");
  }
}

static void handlePacket(const RxPacket &p) {
  MsgHeader h = p.header();

  if (!connected) {
    if (h.type != MsgType::HelloAck || !addPeer(p.mac)) return;
    memcpy(hubMac, p.mac, 6);
    connected = true;
    activityMs = millis();
    hubRssi = p.rssi;
    unanswered = 0;
    Serial.printf("connected to hub %s\n", macToString(hubMac).c_str());
    sendStatus(MsgType::Heartbeat, hubMac);
    return;
  }

  if (memcmp(p.mac, hubMac, 6) != 0) return;
  hubRssi = p.rssi;
  activityMs = millis();

  if (h.type == MsgType::Light) {
    if (!haveLight || h.seq != lastLightSeq) {  // a repeat only needs its ACK again
      MsgLight msg;
      memcpy(&msg, p.data, sizeof(msg));
      light.apply(fromMsg(msg), p.rxUs);
      lastLightSeq = h.seq;
      haveLight = true;
    }
    radioSend(hubMac, makeHeader(MsgType::LightAck, h.seq));  // the LED follows in this loop
  } else if (h.type == MsgType::Sleep) {
    radioSend(hubMac, makeHeader(MsgType::SleepAck, h.seq));
    delay(50);  // let the ACK go out
    deepSleep();
  } else if (h.type == MsgType::HeartbeatAck) {
    unanswered = 0;
  } else if (h.type == MsgType::BuzzAck && buzzPending && h.seq == buzzSeq) {
    unanswered = 0;
    ledFlash();
    finishBuzz(true, p.rxUs - buzzPressUs);
  }
}

void setup() {
  serialBegin();
  powerBegin();
  button.begin();
  sleepIfBatteryCritical();
  radioBegin();
  addPeer(BROADCAST);
  buzzSeq = (uint16_t)esp_random();  // so the first buzz after a restart is not seen as a duplicate
  Serial.printf("node %s, fw %u, channel %u, searching for hub\n", ownMac().c_str(), FW_VERSION, WIFI_CHANNEL);
}

void loop() {
  int64_t pressUs;
  if (button.pressed(pressUs)) press(pressUs);

  char cmd;
  long arg;
  if (readCommand(cmd, arg)) handleCommand(cmd, arg);

  RxPacket p;
  while (radioReceive(p)) handlePacket(p);

  if (buzzPending && millis() - buzzSentMs >= BUZZ_RETRY_MS) {
    if (buzzRetries < BUZZ_MAX_RETRIES) {
      buzzRetries++;
      sendBuzz();
    } else {
      finishBuzz(false, 0);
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

  runTest();

  if (batteryCritical()) {
    Serial.println("battery empty");
    if (connected) sendStatus(MsgType::Heartbeat, hubMac);  // so /master shows why it left
    delay(50);
    deepSleep();
  }

  // Only without a hub: with one, the hub decides for everybody.
  if (!connected && millis() - activityMs >= SLEEP_IDLE_MS) deepSleep();

  // NeoPixel: what the hub asked for. Blinking red while there is no hub and nothing else to show.
  PixelColor color;
  int pixel;
  light.frame(color, pixel);
  Color idle = LED_GREEN;
  if (!connected && !light.showing()) {
    bool on = millis() % 1000 < 500;
    color = on ? PixelColor::Red : PixelColor::Off;
    idle = on ? LED_RED : LED_OFF;
  }
  ledsShow(color, pixel, light.registered, idle);
  delay(1);
}
