// Settings shared by hub and nodes. Reflash ALL buzzers after changing them.
#pragma once
#include <Arduino.h>
#include <WiFi.h>

constexpr uint16_t FW_VERSION = 1;

// Radio
constexpr uint8_t WIFI_CHANNEL = 6;
// Many SuperMini boards cannot transmit properly at full power (antenna design).
constexpr wifi_power_t WIFI_TX_POWER = WIFI_POWER_8_5dBm;

// Pins: GPIO numbers of the ESP32-S3 SuperMini (net names of the schematic in brackets)
constexpr uint8_t PIN_BUTTON = 2;   // [D1] button to GND, internal pull-up
constexpr uint8_t PIN_BATTERY = 1;  // [D0] 2x 200k divider from BAT+
constexpr uint8_t PIN_NEO_POWER = 4;  // [D3] high = NeoPixel powered
constexpr uint8_t PIN_NEO_DATA = 13;  // [D10] NeoPixel data
constexpr uint8_t PIN_BOOT_BUTTON = 0;  // on the SuperMini
constexpr uint8_t PIN_STATUS_LED = 48;  // RGB LED on the SuperMini

// Access point (FSD 6). The password needs at least 8 characters.
constexpr const char *AP_SSID = "QuizHub";
constexpr const char *AP_PASSWORD = "quizbuzzer";

// Game (FSD 8-10)
constexpr uint8_t MIN_PLAYERS = 2;
constexpr uint8_t MAX_PLAYERS = 5;
constexpr uint8_t TARGET_DEFAULT = 5;
constexpr uint8_t TARGET_MIN = 1;
constexpr uint8_t TARGET_MAX = 20;
constexpr uint8_t NAME_MAX_CHARS = 12;
constexpr uint8_t NAME_MAX_BYTES = NAME_MAX_CHARS * 4;  // UTF-8
constexpr uint32_t ARBITRATION_MS = 30;
constexpr uint32_t AIR_TIME_US = 2000;  // node -> hub, estimate: not measured yet

// Reaction game (FSD 10.1)
constexpr uint32_t COUNTDOWN_STEP_MS = 800;   // each of 3, 2, 1, go
constexpr uint32_t DOT_WAIT_MIN_MS = 1000;    // random pause before a dot
constexpr uint32_t DOT_WAIT_MAX_MS = 5000;
constexpr uint8_t RED_DOT_PERCENT = 30;
constexpr uint32_t RED_DOT_MS = 1500;         // how long a dot stays
constexpr uint32_t GREEN_DOT_MS = 3000;
constexpr uint32_t REACTION_MIN_MS = 100;     // faster than this is a guess: too early
constexpr uint32_t ROUND_RESULT_MS = 3000;    // result shown before the next countdown

// Buzzer Plus, the action game (FSD_BuzzerPlus.md)
constexpr uint8_t ACTION_MIN_BUZZERS = 3;
constexpr uint8_t ACTION_MAX_BUZZERS = 8;
constexpr uint8_t ACTION_LIVES = 3;
constexpr uint8_t ACTION_STEPS_PER_LEVEL = 10;
// Light time per step (FSD_BuzzerPlus.md chapter 4). Level 1 starts at the single value; the first
// double level starts again at the double value; every further level is shorter by ACTION_LEVEL_FACTOR.
constexpr uint32_t ACTION_LIGHT_SINGLE_MS = 1500;
constexpr uint32_t ACTION_LIGHT_DOUBLE_MS = 1750;
constexpr float ACTION_LEVEL_FACTOR = 0.9f;
constexpr uint32_t ACTION_LIGHT_SINGLE_MIN_MS = 400;   // single-light levels never go below
constexpr uint32_t ACTION_LIGHT_DOUBLE_MIN_MS = 750;   // double-light levels never go below
constexpr float ACTION_DIFFICULTY_FACTOR[3] = {1.4f, 1.0f, 0.7f};  // easy, normal, hard
constexpr uint32_t ACTION_GAP_MIN_MS = 500;    // random pause before a light
constexpr uint32_t ACTION_GAP_MAX_MS = 1500;
constexpr uint32_t ACTION_BREAK_MS = 3000;     // between levels
constexpr uint32_t ACTION_ACK_TIMEOUT_MS = 1000;
constexpr uint32_t ACTION_HIT_GRACE_MS = 150;  // wait for a press that was in time
constexpr uint32_t ACTION_MISS_RED_MS = 500;
constexpr uint32_t ACTION_END_RED_MS = 2000;

// NeoPixel
constexpr uint32_t START_RED_MS = 1000;    // game start: red, presses do not count yet
constexpr uint32_t START_GREEN_MS = 1000;  // then green, then off
constexpr uint32_t BLINK_HALF_MS = 200;      // a blinking light is on and off for this long
// A light command is repeated until the node acknowledges it: quickly at first, then slowly.
constexpr uint32_t LIGHT_RESEND_MS = 20;
constexpr uint8_t LIGHT_FAST_RESENDS = 25;
constexpr uint32_t LIGHT_SLOW_RESEND_MS = 200;
constexpr uint8_t PIXEL_BRIGHTNESS = 200;  // 0..255, NeoPixel and, for players, onboard LED

// Number of NeoPixels on this buzzer: 1, or 16 for a ring. Set when building, not here:
//   .\tools\build.ps1 node COM12 -Pixels 16
#ifndef NEO_PIXELS
#define NEO_PIXELS 1
#endif
constexpr uint8_t RING_FILL_BRIGHTNESS = 60;  // ring lit all over (a single colour): easier on the battery

// Deep sleep (FSD 5.1)
// Hub: no press and no quizmaster command. Node: no hub and no own press.
constexpr uint32_t SLEEP_IDLE_MINUTES = 30;
constexpr uint32_t SLEEP_IDLE_MS = SLEEP_IDLE_MINUTES * 60 * 1000;
constexpr uint32_t SLEEP_RETRY_MS = 50;
constexpr uint32_t SLEEP_ACK_TIMEOUT_MS = 1000;
constexpr uint32_t SLEEP_NOTICE_MS = 300;  // time for the web pages to get the notice

// Bench test aids (FSD 12.1)
constexpr bool USE_BOOT_BUTTON = true;  // BOOT works like the buzzer button
constexpr bool USE_STATUS_LED = true;   // link colours until registered; switch off for battery use
constexpr uint32_t TEST_PRESS_INTERVAL_MS = 100;
constexpr uint16_t TEST_DEFAULT_PRESSES = 200;

// Battery
constexpr bool BATTERY_MONITOR = true;   // set true once the voltage divider is fitted
constexpr uint8_t BATTERY_DIVIDER = 2;
constexpr uint16_t LOW_BATTERY_MV = 3500;       // warning on /master
constexpr uint16_t CRITICAL_BATTERY_MV = 3300;  // below: deep sleep to protect the cell
constexpr uint16_t NO_BATTERY_MV = 2500;        // below: no cell or no divider, ignored
constexpr uint32_t BATTERY_CHECK_MS = 1000;
constexpr uint8_t BATTERY_CRITICAL_COUNT = 10;  // readings in a row: the voltage dips under load

// Button
constexpr uint32_t RELEASE_DEBOUNCE_MS = 30;

// Link
constexpr uint32_t HELLO_INTERVAL_MS = 1000;
constexpr uint32_t HEARTBEAT_INTERVAL_MS = 2000;
constexpr uint8_t HEARTBEAT_MAX_MISSED = 3;
constexpr uint32_t NODE_OFFLINE_MS = 6000;
constexpr uint32_t BUZZ_RETRY_MS = 10;
constexpr uint8_t BUZZ_MAX_RETRIES = 20;
