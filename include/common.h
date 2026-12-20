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

constexpr size_t maxOf(size_t a, size_t b) { return a > b ? a : b; }
constexpr size_t RX_MAX_LEN = maxOf(sizeof(MsgStatus), maxOf(sizeof(MsgBuzz), sizeof(MsgLight)));  // longest message

struct RxPacket {
  uint8_t mac[6];
  int64_t rxUs;
  int8_t rssi;
  uint8_t len;
  uint8_t data[RX_MAX_LEN];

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

// Sets the NeoPixel(s) on a pin. A single pixel takes the colour. On a ring, pixel
// number `lit` (0-based) takes it and the others are dark; lit < 0 lights all of them.
static void pixelsWrite(uint8_t pin, Color c, int lit = -1) {
#if NEO_PIXELS > 1
  rmt_data_t data[24 * NEO_PIXELS];
  if (!rmtInit(pin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000)) return;
  int i = 0;
  for (int p = 0; p < NEO_PIXELS; p++) {
    bool on = lit < 0 || p == lit;
    uint8_t grb[3] = {on ? c.g : (uint8_t)0, on ? c.r : (uint8_t)0, on ? c.b : (uint8_t)0};
    for (uint8_t byte : grb) {
      for (int bit = 7; bit >= 0; bit--, i++) {
        bool one = byte & (1 << bit);
        data[i].level0 = 1;
        data[i].duration0 = one ? 8 : 4;  // 0.8 / 0.4 us
        data[i].level1 = 0;
        data[i].duration1 = one ? 4 : 8;  // 0.4 / 0.8 us
      }
    }
  }
  rmtWrite(pin, data, 24 * NEO_PIXELS, RMT_WAIT_FOR_EVER);
#else
  rgbLedWrite(pin, c.r, c.g, c.b);
#endif
}

// Writes on a change, and now and then: the LED may have missed a value.
class Led {
 public:
  explicit Led(uint8_t pin, bool ring = false) : pin(pin), ring(ring) {}

  // lit: see pixelsWrite(); only used for the ring
  void show(Color c, int lit = -1) {
    int32_t value = ((c.r << 16) | (c.g << 8) | c.b) ^ ((lit + 1) << 24);
    if (value == shown && millis() - writtenMs < 500) return;
    shown = value;
    writtenMs = millis();
    if (ring) pixelsWrite(pin, c, lit);
    else rgbLedWrite(pin, c.r, c.g, c.b);
  }

 private:
  uint8_t pin;
  bool ring;
  int32_t shown = 0;
  uint32_t writtenMs = 0;
};

// Call from loop(). A registered player's onboard LED shows the same as the
// NeoPixel. Before that it shows idle, or blue for a moment after ledFlash().
// lit: see pixelsWrite(); a ring without it is lit all over, dimmed.
static void ledsShow(PixelColor color, int lit, bool registered, Color idle) {
  static Led pixel(PIN_NEO_DATA, NEO_PIXELS > 1);
  static Led onboard(PIN_STATUS_LED);
  if (flashing && millis() - flashStartMs >= 150) flashing = false;

  Color c = {color == PixelColor::Red ? PIXEL_BRIGHTNESS : (uint8_t)0,
             color == PixelColor::Green ? PIXEL_BRIGHTNESS : (uint8_t)0, 0};
  if (NEO_PIXELS > 1 && lit >= 0) {
    pixel.show(c, lit);
  } else if (NEO_PIXELS > 1) {
    pixel.show({(uint8_t)(c.r * RING_FILL_BRIGHTNESS / PIXEL_BRIGHTNESS), (uint8_t)(c.g * RING_FILL_BRIGHTNESS / PIXEL_BRIGHTNESS), 0});
  } else {
    pixel.show(c);
  }
  if (registered) onboard.show(c);
  else onboard.show(!USE_STATUS_LED ? LED_OFF : flashing ? LED_BLUE : idle);
}

// ---------- timed lights ----------

// Runs the light the hub asked for. The hub sends a command only when something changes;
// timing (how long, blinking, the circle of a ring) and switching off on a press are done here.
// The same code runs on the hub for its own LED.
class LightEngine {
 public:
  bool registered = false;  // kept while the hub is lost, like the player slot

  // nowUs: when the command arrived
  void apply(const LightCmd &c, int64_t nowUs) {
    cmd = c;
    registered = c.registered;
    onUs = nowUs;
    active = c.color != PixelColor::Off;
    if (active) {
      litId = c.id;
      litUs = nowUs;
      lit = true;
    }
  }

  void clear() {
    active = false;
    lit = false;
  }

  // A button press: which light was showing and for how long. Switches the light off if it asks for it.
  void press(int64_t pressUs, uint16_t &id, uint32_t &sinceUs) {
    id = lit ? litId : 0;
    sinceUs = !lit ? NO_LIGHT : pressUs > litUs ? (uint32_t)(pressUs - litUs) : 0;
    if (active && cmd.offOnPress) active = false;
  }

  bool showing() {
    update(esp_timer_get_time());
    return active;
  }

  // What the LEDs show now: the colour, and for a ring running round the pixel that is lit (-1 = all).
  void frame(PixelColor &color, int &pixel) {
    int64_t nowUs = esp_timer_get_time();
    update(nowUs);
    color = PixelColor::Off;
    pixel = -1;
    if (!active) return;
    uint32_t elapsedMs = (nowUs - onUs) / 1000;
    color = cmd.color;
    if (cmd.pattern == LightPattern::Blink && (elapsedMs / BLINK_HALF_MS) % 2) color = PixelColor::Off;
    if (cmd.pattern == LightPattern::Run && NEO_PIXELS > 1 && cmd.durationMs) {
      uint32_t step = elapsedMs * NEO_PIXELS / cmd.durationMs;
      pixel = step < NEO_PIXELS ? step : NEO_PIXELS - 1;
    }
  }

 private:
  LightCmd cmd;
  bool active = false;
  int64_t onUs = 0;
  bool lit = false;  // a light has been shown: litId, litUs
  uint16_t litId = 0;
  int64_t litUs = 0;

  void update(int64_t nowUs) {
    if (active && cmd.durationMs && nowUs - onUs >= (int64_t)cmd.durationMs * 1000) active = false;
  }
};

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
  pixelsWrite(PIN_NEO_DATA, LED_OFF);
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
