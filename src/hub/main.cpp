// Hub firmware: answer nodes, track presence, run the game and serve the web pages.
// Serial commands (FSD 12.1): b = simulated press, s = status, r = reset counters,
// {"cmd":...} = the same command a web page sends.
#include "action.h"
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
  LightCmd light;       // last light command sent
  bool lightValid;      // light was sent at least once since the node (re)appeared
  bool lightAcked;
  uint16_t lightSeq;
  uint8_t lightResends;
  uint32_t lightSentMs;
  bool sleepAcked;
};

static Node nodes[MAX_NODES];
static Button button;
static Game game;
static ActionGame action;
static bool actionMode = false;  // Buzzer Plus instead of quiz or reaction game
static bool sleeping = false;  // telling the nodes to sleep
static uint32_t sleepStartMs;
static uint32_t activityMs = 0;  // last press or quizmaster command
static bool hubBatteryEmpty = false;  // the reason for going to sleep
static LightEngine hubLight;          // the hub's own LED, run like a node's
static LightCmd hubLightCmd;          // what it was last told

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
      h.type != MsgType::SleepAck && h.type != MsgType::LightAck) return;

  Node *n = findOrAddNode(p.mac);
  if (!n) return;

  n->lastSeenMs = millis();
  n->rssi = p.rssi;
  if (!n->online) {
    n->online = true;
    game.changed = true;
    Serial.printf("node %s online, %d dBm\n", macToString(n->mac).c_str(), n->rssi);
  }

  if (h.type == MsgType::LightAck) {
    if (h.seq == n->lightSeq && !n->lightAcked) {
      n->lightAcked = true;
      if (actionMode) action.confirm(n - nodes + 1, h.seq, p.rxUs - AIR_TIME_US);
    }
    return;
  }

  if (h.type == MsgType::SleepAck) {
    n->sleepAcked = true;
    return;
  }

  if (h.type == MsgType::Hello) n->lightValid = false;  // a (re)started node knows nothing: tell it again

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
    if (!sleeping) {
      int64_t pressUs = p.rxUs - msg.pressAgeUs - AIR_TIME_US;
      if (actionMode) action.press(n - nodes + 1, pressUs, msg.litId, msg.sinceLightUs);
      else game.press(n->mac, pressUs);
    }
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

// What a buzzer shows in the quiz and the reaction game: a colour until the next change.
// mac == nullptr for the hub.
static LightCmd quizLight(const uint8_t *mac) {
  LightCmd c;
  c.color = game.pixel(mac);
  c.registered = game.isPlayer(mac);
  return c;
}

static LightCmd wantedLight(uint8_t slot, const uint8_t *mac) {
  return actionMode ? action.light(slot) : quizLight(mac);
}

// A node gets a command only when what it should show changes. The node times it itself.
// The command is repeated until the node acknowledges it, so a lost packet costs milliseconds.
static void sendLights() {
  static uint16_t counter = 0x8000 | (esp_random() & 0x7FFF);  // seq of commands without an id
  for (Node &n : nodes) {
    if (!n.used || !n.online) continue;
    LightCmd want = wantedLight(&n - nodes + 1, n.mac);
    if (!n.lightValid || want != n.light) {
      n.light = want;
      n.lightValid = true;
      n.lightAcked = false;
      n.lightResends = 0;
      n.lightSeq = want.id ? want.id : (counter = 0x8000 | ((counter + 1) & 0x7FFF));
    } else if (n.lightAcked) {
      continue;
    } else if (millis() - n.lightSentMs < (n.lightResends < LIGHT_FAST_RESENDS ? LIGHT_RESEND_MS : LIGHT_SLOW_RESEND_MS)) {
      continue;
    } else if (n.lightResends < 255) {
      n.lightResends++;
    }
    n.lightSentMs = millis();
    radioSend(n.mac, toMsg(want, n.lightSeq));
  }
}

// The hub's own LED takes the same commands as a node.
static void updateHubLight() {
  LightCmd want = wantedLight(0, nullptr);
  if (want == hubLightCmd) return;
  hubLightCmd = want;
  int64_t now = esp_timer_get_time();
  hubLight.apply(want, now);
  if (actionMode && want.id) action.confirm(0, want.id, now);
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
  uint16_t litId;
  uint32_t sinceLightUs;
  hubLight.press(pressUs, litId, sinceLightUs);  // may switch the light off at once
  if (!sleeping) {
    if (actionMode) action.press(0, pressUs, litId, sinceLightUs);
    else game.press(nullptr, pressUs);
  }
  Serial.printf("BUZZ hub button, press time %lld us\n", pressUs);
}

static Node *findNode(const uint8_t *mac) {
  for (Node &n : nodes) {
    if (n.used && memcmp(n.mac, mac, 6) == 0) return &n;
  }
  return nullptr;
}

// Buzzers that can take part in Buzzer Plus right now.
static uint16_t onlineSlots() {
  uint16_t mask = 1;  // the hub
  for (const Node &n : nodes) {
    if (n.used && n.online) mask |= 1 << (&n - nodes + 1);
  }
  return mask;
}

static void actionJson(JsonObject a) {
  const ActionResult &r = action.result;
  a["phase"] = action.phaseName();
  a["countdown"] = action.countdown;
  a["workout"] = action.settings.workout;
  a["difficulty"] = action.settings.difficulty;
  a["doubleLevel"] = action.settings.doubleLevel;
  a["level"] = action.level;
  a["score"] = r.score;
  a["lives"] = r.lives;
  a["leftS"] = action.leftS();
  a["durationS"] = action.durationS();
  a["hits"] = r.hits;
  a["misses"] = r.misses;
  a["wrong"] = r.wrong;
  a["avgMs"] = r.reactions ? r.reactionSumMs / r.reactions : 0;
  a["bestMs"] = r.bestMs;
  JsonArray lit = a["lit"].to<JsonArray>();
  JsonArray missing = a["missing"].to<JsonArray>();
  JsonArray buzzers = a["buzzers"].to<JsonArray>();
  for (uint8_t slot = 0; slot < ACTION_SLOTS; slot++) {
    if (action.phase == ActionPhase::Lit && action.color(slot) == PixelColor::Green) lit.add(slot);
    if (action.missing & (1 << slot)) missing.add(slot);
    if (!r.slotReactions[slot]) continue;
    JsonObject b = buzzers.add<JsonObject>();
    b["id"] = slot;
    b["hits"] = r.slotReactions[slot];
    b["avgMs"] = r.slotSumMs[slot] / r.slotReactions[slot];
  }
}

// The full state, as sent to the web pages (FSD 11.3).
static String stateJson() {
  JsonDocument doc;
  doc["type"] = "state";
  doc["state"] = game.stateName();
  doc["target"] = game.target;
  doc["buzzed"] = game.state == GameState::Arbitrating ? 0 : game.buzzed;  // not decided yet
  doc["event"] = actionMode ? action.event : game.event;
  doc["mode"] = actionMode ? "action" : game.reaction ? "reaction" : "quiz";
  if (actionMode) actionJson(doc["action"].to<JsonObject>());
  doc["countdown"] = game.countdown;
  doc["reactionMs"] = game.reactionMs;
  doc["averageMs"] = game.averageMs(game.buzzed);  // for the winner screen
  doc["dot"] = game.state != GameState::Dot ? "" : game.dotRed ? "red" : "green";
  doc["seq"] = game.seq + action.seq;
  doc["lowBatteryMv"] = LOW_BATTERY_MV;
  doc["criticalBatteryMv"] = CRITICAL_BATTERY_MV;
  doc["hubBatteryMv"] = readBatteryMv();
  doc["hubBatteryEmpty"] = hubBatteryEmpty;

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
    o["id"] = &n - nodes + 1;
    o["mac"] = macToString(n.mac);
    o["online"] = n.online;
    o["batteryMv"] = n.batteryMv;
    for (uint8_t i = 0; i < game.count; i++) {
      if (!game.players[i].isHub && memcmp(game.players[i].mac, n.mac, 6) == 0) o["player"] = i + 1;
    }
  }

  String out;
  serializeJson(doc, out);
  return out;
}

// Sleep that the hub starts on its own, in any state.
static void sleepNow() {
  action.reset();
  actionMode = false;
  game.idleSleep();  // tells the pages
  startSleep();
}

// Pushes the state when a buzzer drops below the warning level or recovers,
// as nothing else may happen for a long time.
static void watchBatteries() {
  static uint32_t checkedMs = 0;
  static uint16_t shown = 0;  // bit per slot, 0 = hub
  if (millis() - checkedMs < BATTERY_CHECK_MS) return;
  checkedMs = millis();
  uint16_t own = readBatteryMv();
  uint16_t low = own >= NO_BATTERY_MV && own < LOW_BATTERY_MV ? 1 : 0;
  for (const Node &n : nodes) {
    if (n.used && n.batteryMv >= NO_BATTERY_MV && n.batteryMv < LOW_BATTERY_MV) low |= 1 << (&n - nodes + 1);
  }
  if (low != shown) game.changed = true;
  shown = low;
}

// Changeable when no game is running.
static void setMode(const char *mode) {
  bool quizIdle = game.state == GameState::Registration || game.state == GameState::GameOver;
  if (!quizIdle || action.running()) return;
  actionMode = !strcmp(mode, "action");
  action.reset();
  if (!actionMode) game.setMode(!strcmp(mode, "reaction"));
  game.changed = true;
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
  else if (!strcmp(cmd, "setMode")) setMode(doc["value"] | "");
  else if (!strcmp(cmd, "actionStop")) action.stop();
  else if (!strcmp(cmd, "actionStart") && actionMode) {
    ActionSettings s = {doc["workout"] | false, (uint8_t)(doc["minutes"] | 2), (uint8_t)(doc["difficulty"] | 1),
                        (uint8_t)(doc["doubleLevel"] | 6), (uint16_t)(doc["mask"] | 0)};
    action.start(s, onlineSlots());
  }
  else if (!strcmp(cmd, "setTarget")) game.setTarget(doc["value"] | (int)game.target);
  else if (!strcmp(cmd, "setName")) game.setName(doc["id"] | 0, doc["name"].as<const char *>());
  else if (!strcmp(cmd, "sleep")) {
    if (actionMode && action.phase == ActionPhase::Over) {
      action.reset();
      actionMode = false;
      game.idleSleep();  // tells the pages
      startSleep();
    } else if (!actionMode && game.sleep()) {
      startSleep();
    }
  }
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
  sleepIfBatteryCritical();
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

  if (!sleeping) {
    game.update();
    action.update(onlineSlots());
  }

  if (!sleeping && millis() - activityMs >= SLEEP_IDLE_MS) {
    Serial.println("idle, going to sleep");
    sleepNow();
  }
  if (!sleeping && batteryCritical()) {
    Serial.println("battery empty, going to sleep");
    hubBatteryEmpty = true;
    sleepNow();
  }
  watchBatteries();

  if (webClientJoined) {
    webClientJoined = false;
    game.changed = true;
  }
  if (game.changed || action.changed) {
    game.changed = action.changed = false;
    String json = stateJson();
    ws.textAll(json);
    Serial.println(json);
  }
  ws.cleanupClients();

  if (sleeping) {
    runSleep();
  } else {
    sendLights();
    updateHubLight();
    PixelColor color;
    int pixel;
    hubLight.frame(color, pixel);
    ledsShow(color, pixel, hubLight.registered, LED_WHITE);
  }
  delay(1);
}
