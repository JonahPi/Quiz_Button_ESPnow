// Radio, button, battery, LED and serial helpers used by both roles.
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
  int8_t rssi;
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
  p.rssi = info->rx_ctrl->rssi;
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

static void radioBegin(wifi_mode_t mode = WIFI_STA) {
  rxQueue = xQueueCreate(16, sizeof(RxPacket));
  WiFi.mode(mode);
  while (!WiFi.STA.started()) delay(10);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_TX_POWER);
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
    if (USE_BOOT_BUTTON) pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  }

  bool pressed(int64_t &pressUs) {
    bool down = digitalRead(PIN_BUTTON) == LOW || (USE_BOOT_BUTTON && digitalRead(PIN_BOOT_BUTTON) == LOW);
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
  if (!BATTERY_MONITOR) return 0;  // 0 = unknown
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BATTERY);
  return sum / 8 * BATTERY_DIVIDER;
}

// ---------- status LED (bench test aid) ----------

struct Color {
  uint8_t r, g, b;
};
constexpr Color LED_OFF = {0, 0, 0};
constexpr Color LED_RED = {20, 0, 0};
constexpr Color LED_GREEN = {0, 12, 0};
constexpr Color LED_WHITE = {6, 6, 6};
constexpr Color LED_BLUE = {0, 0, 60};

static uint32_t flashStartMs;
static bool flashing = false;

static void ledFlash() {
  flashing = true;
  flashStartMs = millis();
}

// Call from loop(): shows the base colour, or blue for a moment after ledFlash().
static void ledUpdate(Color base) {
  if (!USE_STATUS_LED) return;
  if (flashing && millis() - flashStartMs >= 150) flashing = false;
  Color c = flashing ? LED_BLUE : base;
  static int32_t shown = -1;
  int32_t value = (c.r << 16) | (c.g << 8) | c.b;
  if (value == shown) return;
  shown = value;
  rgbLedWrite(PIN_STATUS_LED, c.r, c.g, c.b);
}

// ---------- NeoPixel ----------

static void pixelBegin() {
  pinMode(PIN_NEO_POWER, OUTPUT);
  digitalWrite(PIN_NEO_POWER, HIGH);
}

// Call from loop(). Rewrites now and then, the pixel may have missed a value.
static void pixelShow(PixelColor color) {
  static PixelColor shown = PixelColor::Off;
  static uint32_t writtenMs = 0;
  if (color == shown && millis() - writtenMs < 500) return;
  shown = color;
  writtenMs = millis();
  rgbLedWrite(PIN_NEO_DATA, color == PixelColor::Red ? PIXEL_BRIGHTNESS : 0,
              color == PixelColor::Green ? PIXEL_BRIGHTNESS : 0, 0);
}

// ---------- serial ----------

// Collects one line without blocking. Returns true for "<letter> [number]";
// line points to the whole text.
static bool readCommand(char &cmd, long &arg, const char **text = nullptr) {
  static char line[160];
  static uint8_t len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (len < sizeof(line) - 1) line[len++] = c;
      continue;
    }
    if (len == 0) continue;
    line[len] = 0;
    len = 0;
    cmd = line[0];
    arg = atol(line + 1);
    if (text) *text = line;
    return true;
  }
  return false;
}

static void serialBegin() {
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  // Wait at most 5 ms when the PC stops reading, then drop output.
  // Not 0: in core 3.3.7 that underflows and blocks loop() once the buffer is full.
  Serial.setTxTimeoutMs(5);
  delay(1000);               // give the USB serial port time to appear
}
