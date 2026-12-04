// Radio, button and battery helpers used by both roles.
// Included by exactly one .cpp per build.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include "config.h"
#include "protocol.h"

// ---------- radio ----------

struct RxPacket {
  uint8_t mac[6];
  int64_t rxUs;
  uint8_t len;
  uint8_t data[sizeof(MsgStatus)];  // largest message

  MsgHeader header() const {
    MsgHeader h;
    memcpy(&h, data, sizeof(h));
    return h;
  }
};

static QueueHandle_t rxQueue;

// Runs in the Wi-Fi task: only copy into the queue.
static void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (!isValidPacket(data, len) || len > (int)sizeof(RxPacket::data)) return;
  RxPacket p;
  memcpy(p.mac, info->src_addr, 6);
  p.rxUs = esp_timer_get_time();
  p.len = len;
  memcpy(p.data, data, len);
  xQueueSend(rxQueue, &p, 0);
}

static bool addPeer(const uint8_t *mac) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = WIFI_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  return esp_now_add_peer(&peer) == ESP_OK;
}

static void radioBegin() {
  rxQueue = xQueueCreate(16, sizeof(RxPacket));
  WiFi.mode(WIFI_STA);
  while (!WiFi.STA.started()) delay(10);
  WiFi.setSleep(false);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed, restarting");
    delay(1000);
    ESP.restart();
  }
  esp_now_register_recv_cb(onReceive);
}

static bool radioReceive(RxPacket &p) {
  return xQueueReceive(rxQueue, &p, 0) == pdTRUE;
}

template <typename T>
static void radioSend(const uint8_t *mac, const T &msg) {
  esp_err_t err = esp_now_send(mac, reinterpret_cast<const uint8_t *>(&msg), sizeof(T));
  if (err != ESP_OK) Serial.printf("send failed: %s\n", esp_err_to_name(err));
}

static String macToString(const uint8_t *mac) {
  char s[18];
  snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return s;
}

static String ownMac() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  return macToString(mac);
}

// ---------- button ----------

// Reports a press on the first edge (no added delay). The button must then be
// released for RELEASE_DEBOUNCE_MS before it counts again. A button held down
// at start-up does not count.
class Button {
 public:
  void begin() {
    pinMode(PIN_BUTTON, INPUT_PULLUP);
  }

  bool pressed(int64_t &pressUs) {
    bool down = digitalRead(PIN_BUTTON) == LOW;
    if (down) {
      releasedSinceMs = 0;
      if (!ready) return false;
      ready = false;
      pressUs = esp_timer_get_time();
      return true;
    }
    if (!ready) {
      if (releasedSinceMs == 0) releasedSinceMs = millis();
      else if (millis() - releasedSinceMs >= RELEASE_DEBOUNCE_MS) ready = true;
    }
    return false;
  }

 private:
  bool ready = false;
  uint32_t releasedSinceMs = 0;
};

// ---------- battery ----------

static inline uint16_t readBatteryMv() {
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BATTERY);
  return sum / 8 * BATTERY_DIVIDER;
}

// ---------- serial ----------

static void serialBegin() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never block when no PC is connected
  delay(1000);               // give the USB serial port time to appear
}
