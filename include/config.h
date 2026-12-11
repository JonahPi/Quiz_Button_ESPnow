// Settings shared by hub and nodes. Reflash ALL buzzers after changing them.
#pragma once
#include <Arduino.h>

constexpr uint16_t FW_VERSION = 1;

// Radio
constexpr uint8_t WIFI_CHANNEL = 6;

// Pins: GPIO numbers of the ESP32-S3 SuperMini (net names of the schematic in brackets)
constexpr uint8_t PIN_BUTTON = 2;   // [D1] button to GND, internal pull-up
constexpr uint8_t PIN_BATTERY = 1;  // [D0] 2x 200k divider from BAT+
constexpr uint8_t PIN_BOOT_BUTTON = 0;  // on the SuperMini
constexpr uint8_t PIN_STATUS_LED = 48;  // RGB LED on the SuperMini

// Bench test aids (FSD 12.1)
constexpr bool USE_BOOT_BUTTON = true;  // BOOT works like the buzzer button
constexpr bool USE_STATUS_LED = true;   // switch off for battery use
constexpr uint32_t TEST_PRESS_INTERVAL_MS = 100;
constexpr uint16_t TEST_DEFAULT_PRESSES = 200;

// Battery
constexpr uint8_t BATTERY_DIVIDER = 2;

// Button
constexpr uint32_t RELEASE_DEBOUNCE_MS = 30;

// Link
constexpr uint32_t HELLO_INTERVAL_MS = 1000;
constexpr uint32_t HEARTBEAT_INTERVAL_MS = 2000;
constexpr uint8_t HEARTBEAT_MAX_MISSED = 3;
constexpr uint32_t NODE_OFFLINE_MS = 6000;
constexpr uint32_t BUZZ_RETRY_MS = 10;
constexpr uint8_t BUZZ_MAX_RETRIES = 20;
