// Settings shared by hub and nodes. Reflash ALL buzzers after changing them.
#pragma once
#include <Arduino.h>

constexpr uint16_t FW_VERSION = 1;

// Radio
constexpr uint8_t WIFI_CHANNEL = 6;

// Pins (use the Dx names only: the GPIO numbers differ between C6 and S3)
constexpr uint8_t PIN_BUTTON = D1;   // button to GND, 100k pull-up to 3V3
constexpr uint8_t PIN_BATTERY = D0;  // 2x 200k divider from BAT+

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
