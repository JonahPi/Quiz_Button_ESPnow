// Game logic (FSD sections 8-10): registration, arbitration, scores. No radio, no web.
// All calls come from loop().
#pragma once
#include <Arduino.h>

#include "config.h"
#include "protocol.h"

// Quiz: Armed, Arbitrating, Buzzed. Reaction game: Countdown, Waiting, Dot, Result.
enum class GameState : uint8_t { Registration, Armed, Arbitrating, Buzzed, GameOver, Countdown, Waiting, Dot, Result };

struct Player {
  bool isHub;
  uint8_t mac[6];  // node MAC, unused for the hub
  int score;
  uint32_t hits;   // reaction game: green dots won
  uint32_t hitMs;  // and their reaction times added up
  char name[NAME_MAX_BYTES + 1];  // empty = show the player number
};

class Game {
 public:
  GameState state = GameState::Registration;
  Player players[MAX_PLAYERS] = {};
  uint8_t count = 0;
  uint8_t target = TARGET_DEFAULT;
  uint8_t buzzed = 0;  // player id (1..count) who buzzed or won, 0 = none

  bool reaction = false;  // game mode: reaction game instead of quiz
  uint8_t countdown = 0;  // Countdown: 3, 2, 1, then 0 = "go"
  bool dotRed = false;    // Dot: colour of the dot
  uint32_t reactionMs = 0;  // green dot to the winning press, 0 = none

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
    if (!id) return;  // no late joiners
    if (state == GameState::Countdown || state == GameState::Waiting || state == GameState::Dot) {
      reactionPress(id, pressUs);
      return;
    }
    if (pressUs < armedUs) return;  // no presses from before arming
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

  // Closes the arbitration window and runs the timing of the reaction game.
  void update() {
    int64_t now = esp_timer_get_time();
    if (state == GameState::Arbitrating) {
      if (now - windowStartUs < (int64_t)ARBITRATION_MS * 1000) return;
      state = GameState::Buzzed;
      notify("buzz");
    } else if (state == GameState::Countdown) {
      if (now - phaseUs < (int64_t)COUNTDOWN_STEP_MS * 1000) return;
      phaseUs = now;
      if (countdown == 0) {
        startWaiting();
        notify("");
      } else {
        notify(--countdown ? "tick" : "go");
      }
    } else if (state == GameState::Waiting) {
      if (now - phaseUs < phaseLenUs) return;
      state = GameState::Dot;
      phaseUs = now;
      dotRed = esp_random() % 100 < RED_DOT_PERCENT;
      phaseLenUs = (int64_t)(dotRed ? RED_DOT_MS : GREEN_DOT_MS) * 1000;
      notify("");  // no sound: the dot has to be seen
    } else if (state == GameState::Dot) {
      if (buzzed) {  // green dot, someone was in time
        if (now - windowStartUs >= (int64_t)ARBITRATION_MS * 1000) award();
      } else if (now - phaseUs >= phaseLenUs) {
        if (dotRed) startWaiting();
        else endRound();  // nobody reacted
        notify("");
      }
    } else if (state == GameState::Result) {
      if (now - phaseUs >= (int64_t)ROUND_RESULT_MS * 1000) startRound();
    }
  }

  // Average reaction time of a player's winning presses, 0 = none.
  uint32_t averageMs(int id) const {
    if (id < 1 || id > count || !players[id - 1].hits) return 0;
    return players[id - 1].hitMs / players[id - 1].hits;
  }

  // Penalised in this round of the reaction game.
  bool isOut(int id) const { return outMask & (1 << id); }

  // NeoPixel of a buzzer, mac == nullptr for the hub.
  PixelColor pixel(const uint8_t *mac) const {
    int id = find(mac);
    if (!id) return PixelColor::Off;
    if (reaction && state != GameState::Registration) {  // winner of the round green, penalised red
      if ((state == GameState::Result || state == GameState::GameOver) && id == buzzed) return PixelColor::Green;
      return isOut(id) ? PixelColor::Red : PixelColor::Off;
    }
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
    if (state != GameState::Registration || count < MIN_PLAYERS) return;
    for (uint8_t i = 0; i < count; i++) players[i].score = 0;  // a stopped game leaves scores
    begin();
  }

  // Ends a running reaction game, the players stay registered.
  void stop() {
    if (!reaction || state == GameState::Registration) return;
    state = GameState::Registration;
    buzzed = 0;
    outMask = 0;
    notify("");
  }

  // Changeable when no game is running.
  void setMode(bool toReaction) {
    if (state != GameState::Registration && state != GameState::GameOver) return;
    if (toReaction == reaction) return;
    reaction = toReaction;
    buzzed = 0;
    reactionMs = 0;
    outMask = 0;
    changed = true;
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
    begin();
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
    static const char *const NAMES[] = {"REGISTRATION", "ARMED",   "ARBITRATING", "BUZZED", "GAME_OVER",
                                        "COUNTDOWN",    "WAITING", "DOT",         "RESULT"};
    return NAMES[(int)state];
  }

 private:
  int64_t armedUs = 0;
  int64_t windowStartUs = 0;
  int64_t bestUs = 0;
  uint8_t pressedMask = 0;  // bit per player id: pressed in this round
  bool intro = false;       // show the start signal
  uint8_t outMask = 0;      // reaction game, bit per player id: penalised in this round
  int64_t roundUs = 0;      // start of the countdown
  int64_t phaseUs = 0;      // start of the countdown step, pause, dot or result
  int64_t phaseLenUs = 0;

  void begin() {
    for (uint8_t i = 0; i < count; i++) players[i].hits = players[i].hitMs = 0;
    if (reaction) startRound();
    else arm("", true);
  }

  void startRound() {
    state = GameState::Countdown;
    countdown = 3;
    buzzed = 0;
    reactionMs = 0;
    outMask = 0;
    roundUs = phaseUs = esp_timer_get_time();
    notify("tick");
  }

  // Pause of random length before the next dot.
  void startWaiting() {
    state = GameState::Waiting;
    phaseUs = esp_timer_get_time();
    phaseLenUs = (int64_t)(DOT_WAIT_MIN_MS + esp_random() % (DOT_WAIT_MAX_MS - DOT_WAIT_MIN_MS + 1)) * 1000;
  }

  void endRound() {
    state = GameState::Result;
    phaseUs = esp_timer_get_time();
  }

  // Only a press on a visible green dot scores. Every other press costs a point
  // and takes the player out until the next round.
  void reactionPress(int id, int64_t pressUs) {
    if (isOut(id) || pressUs < roundUs) return;
    bool inTime = state == GameState::Dot && !dotRed && pressUs >= phaseUs + (int64_t)REACTION_MIN_MS * 1000;
    if (inTime) {
      if (!buzzed) windowStartUs = esp_timer_get_time();
      if (!buzzed || pressUs < bestUs) {
        bestUs = pressUs;
        buzzed = id;
      }
      return;
    }
    players[id - 1].score--;
    outMask |= 1 << id;
    bool allOut = true;
    for (uint8_t i = 1; i <= count; i++) allOut = allOut && isOut(i);
    if (allOut && !buzzed) endRound();
    notify("penalty");
  }

  void award() {
    reactionMs = (bestUs - phaseUs) / 1000;  // phaseUs: the dot appeared
    players[buzzed - 1].hits++;
    players[buzzed - 1].hitMs += reactionMs;
    if (++players[buzzed - 1].score >= target) {
      state = GameState::GameOver;
      notify("winner");
    } else {
      endRound();
      notify("buzz");  // the green dot was hit
    }
  }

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
