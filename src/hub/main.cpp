// Hub firmware: answer nodes, track presence, run the game and serve the web pages.
// Serial commands (FSD 12.1): b = simulated press, s = status, r = reset counters,
// {"cmd":...} = the same command a web page sends.
#include "common.h"
#include "game.h"
#include "web.h"

constexpr int MAX_NODES = 8;

struct Node {
  bool used;
  bool online;
  uint8_t mac[6];
  uint32_t lastSeenMs;
  uint16_t batteryMv;
  uint16_t lastBuzzSeq;
  bool hasBuzzed;  // lastBuzzSeq is valid
  int8_t rssi;
  uint32_t presses;
  uint32_t duplicates;  // retries of a press that had already arrived
  PixelColor pixel;     // last colour sent
  uint32_t pixelSentMs;
  bool sleepAcked;
};

static Node nodes[MAX_NODES];
static Button button;
static Game game;
static bool sleeping = false;  // telling the nodes to sleep
static uint32_t sleepStartMs;
static uint32_t activityMs = 0;  // last press or quizmaster command

static Node *findOrAddNode(const uint8_t *mac) {
  Node *slot = nullptr;
  for (Node &n : nodes) {
    if (n.used && memcmp(n.mac, mac, 6) == 0) return &n;
    if (!n.used && !slot) slot = &n;
  }
  if (!slot) {  // table full: reuse an offline entry
    for (Node &n : nodes) {
      if (!n.online) {
        esp_now_del_peer(n.mac);
        slot = &n;
        break;
      }
    }
  }
  if (!slot || !addPeer(mac)) return nullptr;
  *slot = {};
  slot->used = true;
  memcpy(slot->mac, mac, 6);
  return slot;
}

static void reply(const Node &n, MsgType type, uint16_t seq) {
  radioSend(n.mac, makeHeader(type, seq));
}

static void handlePacket(const RxPacket &p) {
  MsgHeader h = p.header();
  if (h.type != MsgType::Hello && h.type != MsgType::Heartbeat && h.type != MsgType::Buzz &&
      h.type != MsgType::SleepAck) return;

  Node *n = findOrAddNode(p.mac);
  if (!n) return;

  n->lastSeenMs = millis();
  n->rssi = p.rssi;
  if (!n->online) {
    n->online = true;
    game.changed = true;
    Serial.printf("node %s online, %d dBm\n", macToString(n->mac).c_str(), n->rssi);
  }

  if (h.type == MsgType::SleepAck) {
    n->sleepAcked = true;
    return;
  }

  if (h.type == MsgType::Buzz) {
    reply(*n, MsgType::BuzzAck, h.seq);  // always, the previous ACK may be lost
    if (n->hasBuzzed && n->lastBuzzSeq == h.seq) {
      n->duplicates++;
      return;
    }
    n->presses++;
    activityMs = millis();
    ledFlash();
    n->hasBuzzed = true;
    n->lastBuzzSeq = h.seq;
    MsgBuzz msg;
    memcpy(&msg, p.data, sizeof(msg));
    if (!sleeping) game.press(n->mac, p.rxUs - msg.pressAgeUs - AIR_TIME_US);
    Serial.printf("BUZZ %s seq %u, press age %lu us, press time %lld us, %d dBm\n", macToString(n->mac).c_str(),
                  h.seq, (unsigned long)msg.pressAgeUs, p.rxUs - msg.pressAgeUs, p.rssi);
    return;
  }

  MsgStatus msg;
  memcpy(&msg, p.data, sizeof(msg));
  n->batteryMv = msg.batteryMv;
  if (h.type == MsgType::Hello) {
    reply(*n, MsgType::HelloAck, h.seq);
  } else {
    reply(*n, MsgType::HeartbeatAck, h.seq);
  }
}

// Sends each node its NeoPixel colour on every change, and repeats it.
static void sendPixels() {
  static uint16_t seq = 0;
  for (Node &n : nodes) {
    if (!n.used || !n.online) continue;
    PixelColor color = game.pixel(n.mac);
    if (color == n.pixel && millis() - n.pixelSentMs < STATE_INTERVAL_MS) continue;
    n.pixel = color;
    n.pixelSentMs = millis();
    radioSend(n.mac, MsgState{makeHeader(MsgType::State, ++seq), color, game.isPlayer(n.mac)});
  }
}

static void startSleep() {
  sleeping = true;
  sleepStartMs = millis();
  for (Node &n : nodes) n.sleepAcked = false;
}

// Sends SLEEP until every online node has answered or the time is up, then sleeps.
static void runSleep() {
  static uint32_t sentMs = 0;
  static uint16_t seq = 0;
  bool waiting = false;
  bool resend = millis() - sentMs >= SLEEP_RETRY_MS;
  for (const Node &n : nodes) {
    if (!n.used || !n.online || n.sleepAcked) continue;
    waiting = true;
    if (resend) reply(n, MsgType::Sleep, ++seq);
  }
  if (resend) sentMs = millis();
  uint32_t elapsed = millis() - sleepStartMs;
  if (elapsed >= SLEEP_NOTICE_MS && (!waiting || elapsed >= SLEEP_ACK_TIMEOUT_MS)) deepSleep();
}

static void hubPress(int64_t pressUs) {
  activityMs = millis();
  ledFlash();
  if (!sleeping) game.press(nullptr, pressUs);
  Serial.printf("BUZZ hub button, press time %lld us\n", pressUs);
}

static Node *findNode(const uint8_t *mac) {
  for (Node &n : nodes) {
    if (n.used && memcmp(n.mac, mac, 6) == 0) return &n;
  }
  return nullptr;
}

// The full state, as sent to the web pages (FSD 11.3).
static String stateJson() {
  JsonDocument doc;
  doc["type"] = "state";
  doc["state"] = game.stateName();
  doc["target"] = game.target;
  doc["buzzed"] = game.state == GameState::Arbitrating ? 0 : game.buzzed;  // not decided yet
  doc["event"] = game.event;
  doc["mode"] = game.reaction ? "reaction" : "quiz";
  doc["countdown"] = game.countdown;
  doc["reactionMs"] = game.reactionMs;
  doc["averageMs"] = game.averageMs(game.buzzed);  // for the winner screen
  doc["dot"] = game.state != GameState::Dot ? "" : game.dotRed ? "red" : "green";
  doc["seq"] = game.seq;
  doc["lowBatteryMv"] = LOW_BATTERY_MV;

  JsonArray players = doc["players"].to<JsonArray>();
  for (uint8_t i = 0; i < game.count; i++) {
    const Player &p = game.players[i];
    const Node *n = p.isHub ? nullptr : findNode(p.mac);
    JsonObject o = players.add<JsonObject>();
    o["id"] = i + 1;
    o["name"] = p.name[0] ? String(p.name) : String(i + 1);
    o["score"] = p.score;
    o["out"] = game.isOut(i + 1);
    o["hub"] = p.isHub;
    o["online"] = p.isHub || (n && n->online);
    o["batteryMv"] = p.isHub ? readBatteryMv() : n ? n->batteryMv : 0;
  }

  // Every known node, registered or not.
  JsonArray devices = doc["devices"].to<JsonArray>();
  for (const Node &n : nodes) {
    if (!n.used) continue;
    JsonObject o = devices.add<JsonObject>();
    o["mac"] = macToString(n.mac);
    o["online"] = n.online;
    o["batteryMv"] = n.batteryMv;
  }

  String out;
  serializeJson(doc, out);
  return out;
}

static void gameCommand(const char *json) {
  if (sleeping) return;
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  const char *cmd = doc["cmd"] | "";
  activityMs = millis();
  if (!strcmp(cmd, "start")) game.start();
  else if (!strcmp(cmd, "correct")) game.correct();
  else if (!strcmp(cmd, "wrong")) game.wrong();
  else if (!strcmp(cmd, "cancel")) game.cancel();
  else if (!strcmp(cmd, "newGame")) game.newGame();
  else if (!strcmp(cmd, "newPlayers")) game.newPlayers();
  else if (!strcmp(cmd, "stop")) game.stop();
  else if (!strcmp(cmd, "setMode")) game.setMode(!strcmp(doc["value"] | "", "reaction"));
  else if (!strcmp(cmd, "setTarget")) game.setTarget(doc["value"] | (int)game.target);
  else if (!strcmp(cmd, "setName")) game.setName(doc["id"] | 0, doc["name"].as<const char *>());
  else if (!strcmp(cmd, "sleep") && game.sleep()) startSleep();
}

static void printStatus() {
  printStartReason();
  Serial.printf("hub %s, channel %u, up %lu s\n", ownMac().c_str(), WIFI_CHANNEL, millis() / 1000);
  for (const Node &n : nodes) {
    if (!n.used) continue;
    Serial.printf("  node %s %s, %d dBm, %u mV, presses %lu, duplicates %lu\n", macToString(n.mac).c_str(),
                  n.online ? "online" : "OFFLINE", n.rssi, n.batteryMv, (unsigned long)n.presses,
                  (unsigned long)n.duplicates);
  }
  Serial.println(stateJson());
}

static void handleCommand(char cmd, const char *line) {
  if (cmd == '{') {
    gameCommand(line);
  } else if (cmd == 'b') {
    hubPress(esp_timer_get_time());
  } else if (cmd == 's') {
    printStatus();
  } else if (cmd == 'r') {
    for (Node &n : nodes) n.presses = n.duplicates = 0;
    Serial.println("counters reset");
  } else {
    Serial.println("commands: b = press, s = status, r = reset counters, {\"cmd\":...}");
  }
}

void setup() {
  serialBegin();
  powerBegin();
  button.begin();
  radioBegin(WIFI_AP_STA);
  webBegin();
  Serial.printf("hub %s, fw %u, channel %u\n", ownMac().c_str(), FW_VERSION, WIFI_CHANNEL);
}

void loop() {
  int64_t pressUs;
  if (button.pressed(pressUs)) hubPress(pressUs);

  char cmd;
  long arg;
  const char *line;
  if (readCommand(cmd, arg, &line)) handleCommand(cmd, line);

  RxPacket p;
  while (radioReceive(p)) handlePacket(p);

  for (Node &n : nodes) {
    if (n.used && n.online && millis() - n.lastSeenMs > NODE_OFFLINE_MS) {
      n.online = false;
      game.changed = true;
      Serial.printf("node %s offline\n", macToString(n.mac).c_str());
    }
  }

  WebCommand web;
  while (webReceive(web)) gameCommand(web.json);

  if (!sleeping) game.update();

  if (!sleeping && millis() - activityMs >= SLEEP_IDLE_MS) {
    Serial.println("idle, going to sleep");
    game.idleSleep();
    startSleep();
  }

  if (webClientJoined) {
    webClientJoined = false;
    game.changed = true;
  }
  if (game.changed) {
    game.changed = false;
    String json = stateJson();
    ws.textAll(json);
    Serial.println(json);
  }
  ws.cleanupClients();

  if (sleeping) {
    runSleep();
  } else {
    sendPixels();
    ledsShow(game.pixel(nullptr), game.isPlayer(nullptr), LED_WHITE);
  }
  delay(1);
}
