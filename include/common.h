// Radio, button, battery, LED and serial helpers used by both roles.
// Included by exactly one .cpp per build.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_sleep.h>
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

static inline bool isCritical(uint16_t mv) {
  return mv >= NO_BATTERY_MV && mv < CRITICAL_BATTERY_MV;
}

// Call from loop(). True once the battery has stayed critically low.
static inline bool batteryCritical() {
  static uint32_t checkedMs = 0;
  static uint8_t low = 0;
  if (millis() - checkedMs >= BATTERY_CHECK_MS) {
    checkedMs = millis();
    if (!isCritical(readBatteryMv())) low = 0;
    else if (low < BATTERY_CRITICAL_COUNT) low++;
  }
  return low >= BATTERY_CRITICAL_COUNT;
}

// ---------- LEDs ----------

struct Color {
  uint8_t r, g, b;
};
constexpr Color LED_OFF = {0, 0, 0};
// Onboard LED before registration (bench test aid)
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

// Writes on a change, and now and then: the LED may have missed a value.
class Led {
 public:
  explicit Led(uint8_t pin) : pin(pin) {}

  void show(Color c) {
    int32_t value = (c.r << 16) | (c.g << 8) | c.b;
    if (value == shown && millis() - writtenMs < 500) return;
    shown = value;
    writtenMs = millis();
    rgbLedWrite(pin, c.r, c.g, c.b);
  }

 private:
  uint8_t pin;
  int32_t shown = 0;
  uint32_t writtenMs = 0;
};

// Call from loop(). A registered player's onboard LED shows the same as the
// NeoPixel. Before that it shows idle, or blue for a moment after ledFlash().
static void ledsShow(PixelColor color, bool registered, Color idle) {
  static Led pixel(PIN_NEO_DATA);
  static Led onboard(PIN_STATUS_LED);
  if (flashing && millis() - flashStartMs >= 150) flashing = false;

  Color c = {color == PixelColor::Red ? PIXEL_BRIGHTNESS : (uint8_t)0,
             color == PixelColor::Green ? PIXEL_BRIGHTNESS : (uint8_t)0, 0};
  pixel.show(c);
  if (registered) onboard.show(c);
  else onboard.show(!USE_STATUS_LED ? LED_OFF : flashing ? LED_BLUE : idle);
}

// ---------- power ----------

static const uint8_t LED_PINS[] = {PIN_NEO_DATA, PIN_NEO_POWER, PIN_STATUS_LED};

// Call first in setup(): releases what deepSleep() held and powers the NeoPixel.
static void powerBegin() {
  gpio_deep_sleep_hold_dis();
  for (uint8_t pin : LED_PINS) gpio_hold_dis((gpio_num_t)pin);
  rtc_gpio_deinit((gpio_num_t)PIN_BUTTON);
  rtc_gpio_deinit((gpio_num_t)PIN_BOOT_BUTTON);
  pinMode(PIN_NEO_POWER, OUTPUT);
  digitalWrite(PIN_NEO_POWER, HIGH);
}

// Why the chip started, to tell a wake-up from a crash.
static void printStartReason() {
  uint64_t pins = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
  Serial.printf("last start: reset reason %d, woken by pins 0x%llx\n", (int)esp_reset_reason(), pins);
}

// Switches all LEDs off and sleeps until the own button is pressed. Does not return.
static void deepSleep() {
  Serial.println("deep sleep, press the button to wake");
  rgbLedWrite(PIN_NEO_DATA, 0, 0, 0);
  rgbLedWrite(PIN_STATUS_LED, 0, 0, 0);
  delay(2);  // let the LEDs latch
  // Low and held: no NeoPixel power, and no noise that could light an LED.
  for (uint8_t pin : LED_PINS) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
    gpio_hold_en((gpio_num_t)pin);
  }
  gpio_deep_sleep_hold_en();

  uint64_t wakePins = 1ULL << PIN_BUTTON;
  if (USE_BOOT_BUTTON) wakePins |= 1ULL << PIN_BOOT_BUTTON;

  // A button that is still held would wake the chip at once.
  uint32_t releasedMs = millis();
  while (millis() - releasedMs < RELEASE_DEBOUNCE_MS) {
    if (digitalRead(PIN_BUTTON) == LOW || (USE_BOOT_BUTTON && digitalRead(PIN_BOOT_BUTTON) == LOW)) releasedMs = millis();
    delay(1);
  }

  // Keep the internal pull-up working during sleep (FSD 4.2).
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  rtc_gpio_pullup_en((gpio_num_t)PIN_BUTTON);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BUTTON);
  if (USE_BOOT_BUTTON) {  // without it the pin may float low and wake the chip at once
    rtc_gpio_pullup_en((gpio_num_t)PIN_BOOT_BUTTON);
    rtc_gpio_pulldown_dis((gpio_num_t)PIN_BOOT_BUTTON);
  }
  esp_sleep_enable_ext1_wakeup_io(wakePins, ESP_EXT1_WAKEUP_ANY_LOW);
  Serial.flush();
  esp_deep_sleep_start();
}

// Call in setup(): a buzzer woken with an empty battery goes straight back to sleep.
static inline void sleepIfBatteryCritical() {
  if (!isCritical(readBatteryMv())) return;
  Serial.printf("battery empty, %u mV\n", readBatteryMv());
  deepSleep();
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
