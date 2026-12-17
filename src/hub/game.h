// Game logic (FSD sections 8-10): registration, arbitration, scores. No radio, no web.
// All calls come from loop().
#pragma once
#include <Arduino.h>

#include "config.h"
#include "protocol.h"

enum class GameState : uint8_t { Registration, Armed, Arbitrating, Buzzed, GameOver };

struct Player {
  bool isHub;
  uint8_t mac[6];  // node MAC, unused for the hub
  int score;
  char name[NAME_MAX_BYTES + 1];  // empty = show the player number
};

class Game {
 public:
  GameState state = GameState::Registration;
  Player players[MAX_PLAYERS] = {};
  uint8_t count = 0;
  uint8_t target = TARGET_DEFAULT;
  uint8_t buzzed = 0;  // player id (1..count) who buzzed or won, 0 = none

  // Set on every change; the caller sends the state and clears it.
  bool changed = true;
  const char *event = "";
  uint32_t seq = 0;  // counts events, so a page plays each sound once

  // mac == nullptr means the hub's own button. pressUs is on the hub's clock.
  void press(const uint8_t *mac, int64_t pressUs) {
    int id = find(mac);
    if (state == GameState::Registration) {
      if (id || count >= MAX_PLAYERS) return;
      Player &p = players[count++];
      p = {};
      p.isHub = mac == nullptr;
      if (mac) memcpy(p.mac, mac, 6);
      notify("joined");
      return;
    }
    if (!id || pressUs < armedUs) return;  // no late joiners, no presses from before arming
    if (state == GameState::Armed || state == GameState::Arbitrating || state == GameState::Buzzed) {
      pressedMask |= 1 << id;
    }
    if (state == GameState::Armed) {
      state = GameState::Arbitrating;
      windowStartUs = esp_timer_get_time();
      bestUs = pressUs;
      buzzed = id;
      changed = true;
    } else if (state == GameState::Arbitrating && pressUs < bestUs) {
      bestUs = pressUs;
      buzzed = id;
    }
  }

  // Closes the arbitration window.
  void update() {
    if (state != GameState::Arbitrating) return;
    if (esp_timer_get_time() - windowStartUs < (int64_t)ARBITRATION_MS * 1000) return;
    state = GameState::Buzzed;
    notify("buzz");
  }

  // NeoPixel of a buzzer, mac == nullptr for the hub.
  PixelColor pixel(const uint8_t *mac) const {
    int id = find(mac);
    if (!id) return PixelColor::Off;
    if (state == GameState::Buzzed) {  // until the verdict
      if (id == buzzed) return PixelColor::Green;
      return pressedMask & (1 << id) ? PixelColor::Red : PixelColor::Off;
    }
    if (state == GameState::Armed && intro) {
      int64_t now = esp_timer_get_time();
      if (now < armedUs) return PixelColor::Red;
      if (now < armedUs + (int64_t)START_GREEN_MS * 1000) return PixelColor::Green;
    }
    return PixelColor::Off;
  }

  bool isPlayer(const uint8_t *mac) const { return find(mac) != 0; }

  // Commands that are invalid in the current state are ignored.
  void start() {
    if (state == GameState::Registration && count >= MIN_PLAYERS) arm("", true);
  }

  void correct() {
    if (state != GameState::Buzzed) return;
    if (++players[buzzed - 1].score >= target) {
      state = GameState::GameOver;  // buzzed stays: the winner
      notify("winner");
    } else {
      arm("correct");
    }
  }

  void wrong() {
    if (state != GameState::Buzzed) return;
    players[buzzed - 1].score--;
    arm("wrong");
  }

  void cancel() {
    if (state == GameState::Buzzed) arm("");
  }

  void newGame() {
    if (state == GameState::Registration) return;
    for (uint8_t i = 0; i < count; i++) players[i].score = 0;
    arm("", true);
  }

  void newPlayers() {
    count = 0;
    buzzed = 0;
    state = GameState::Registration;
    notify("");
  }

  // Deep sleep is offered once a game has finished.
  bool sleep() {
    if (state != GameState::GameOver) return false;
    notify("sleep");
    return true;
  }

  // Idle timeout: valid in every state.
  void idleSleep() { notify("sleep"); }

  void setTarget(int value) {
    if (state != GameState::Registration && state != GameState::GameOver) return;
    target = constrain(value, TARGET_MIN, TARGET_MAX);
    changed = true;
  }

  // Trims spaces and keeps at most NAME_MAX_CHARS characters (UTF-8).
  void setName(int id, const char *name) {
    if (id < 1 || id > count || !name) return;
    String s = name;
    s.trim();
    size_t len = 0;
    int chars = 0;
    while (len < s.length()) {
      size_t next = len + 1;
      while (next < s.length() && (s[next] & 0xC0) == 0x80) next++;  // continuation bytes
      if (chars == NAME_MAX_CHARS || next > NAME_MAX_BYTES) break;
      len = next;
      chars++;
    }
    memcpy(players[id - 1].name, s.c_str(), len);
    players[id - 1].name[len] = 0;
    changed = true;
  }

  const char *stateName() const {
    static const char *const NAMES[] = {"REGISTRATION", "ARMED", "ARBITRATING", "BUZZED", "GAME_OVER"};
    return NAMES[(int)state];
  }

 private:
  int64_t armedUs = 0;
  int64_t windowStartUs = 0;
  int64_t bestUs = 0;
  uint8_t pressedMask = 0;  // bit per player id: pressed in this round
  bool intro = false;       // show the start signal

  // Player id of a buzzer, 0 if not registered.
  int find(const uint8_t *mac) const {
    for (uint8_t i = 0; i < count; i++) {
      const Player &p = players[i];
      if (mac ? (!p.isHub && memcmp(p.mac, mac, 6) == 0) : p.isHub) return i + 1;
    }
    return 0;
  }

  // gameStart: red first, presses count only from the green light on.
  void arm(const char *ev, bool gameStart = false) {
    state = GameState::Armed;
    buzzed = 0;
    pressedMask = 0;
    intro = gameStart;
    armedUs = esp_timer_get_time() + (gameStart ? (int64_t)START_RED_MS * 1000 : 0);
    notify(ev);
  }

  void notify(const char *ev) {
    event = ev;
    seq++;
    changed = true;
  }
};
