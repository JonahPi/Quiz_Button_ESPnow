// Access point, web server and WebSocket (FSD sections 6 and 11).
// The server runs in its own task: commands go through a queue to loop().
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <WiFi.h>

#include "config.h"

constexpr size_t WEB_CMD_MAX = 200;  // longest command message in bytes

struct WebCommand {
  char json[WEB_CMD_MAX + 1];
};

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");
static QueueHandle_t webQueue;
static volatile bool webClientJoined = false;

static void onWsEvent(AsyncWebSocket *, AsyncWebSocketClient *, AwsEventType type, void *arg, uint8_t *data,
                      size_t len) {
  if (type == WS_EVT_CONNECT) {
    webClientJoined = true;
    return;
  }
  if (type != WS_EVT_DATA) return;
  const AwsFrameInfo *info = static_cast<AwsFrameInfo *>(arg);
  // Commands are short: only complete single-frame text messages are accepted.
  if (!info->final || info->index != 0 || info->len != len || info->opcode != WS_TEXT || len > WEB_CMD_MAX) return;
  WebCommand cmd;
  memcpy(cmd.json, data, len);
  cmd.json[len] = 0;
  xQueueSend(webQueue, &cmd, 0);
}

// Call after radioBegin(WIFI_AP_STA).
static void webBegin() {
  webQueue = xQueueCreate(8, sizeof(WebCommand));
  if (!WiFi.softAP(AP_SSID, AP_PASSWORD, WIFI_CHANNEL)) Serial.println("access point failed");
  Serial.printf("access point %s, http://%s/\n", AP_SSID, WiFi.softAPIP().toString().c_str());

  if (!LittleFS.begin()) Serial.println("LittleFS mount failed: flash the web files (tools/build.ps1 hub COMx)");
  ws.onEvent(onWsEvent);
  server.addHandler(&ws);
  server.on("/master", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(LittleFS, "/master.html", "text/html"); });
  server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html").setCacheControl("no-cache");
  server.begin();
}

static bool webReceive(WebCommand &cmd) {
  return xQueueReceive(webQueue, &cmd, 0) == pdTRUE;
}
