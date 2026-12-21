// Buzzer Plus, the action game (FSD_BuzzerPlus.md). Game logic only, no radio, no web.
// Buzzers are numbered by slot: 0 = the hub, 1..8 = the hub's node table.
// All calls come from loop().
#pragma once
#include <Arduino.h>

#include "config.h"
#include "protocol.h"

enum class ActionPhase : uint8_t { Idle, Countdown, Gap, Lighting, Lit, Break, Paused, Over };

constexpr uint8_t ACTION_SLOTS = 9;

struct ActionSettings {
  bool workout;         // false: challenge with lives
  uint8_t minutes;      // workout length
  uint8_t difficulty;   // 0 easy, 1 normal, 2 hard
  uint8_t doubleLevel;  // first level with two lights
  uint16_t mask;        // bit per slot: takes part
};

// Kept apart from the course, so that a second player can be added (FSD 10.1).
struct ActionResult {
  uint32_t score, hits, misses, wrong;
  uint32_t reactions, reactionSumMs, bestMs;
  uint32_t slotReactions[ACTION_SLOTS], slotSumMs[ACTION_SLOTS];
  uint8_t lives;
};

class ActionGame {
 public:
  ActionPhase phase = ActionPhase::Idle;
  ActionSettings settings = {};
  ActionResult result = {};
  uint8_t level = 1;
  uint8_t countdown = 0;
  uint16_t missing = 0;  // Paused: slots that are offline
  uint16_t lightId = 0;  // counts timed lights (1..0x7FFF); the command's seq, a node's ACK and Buzz name it

  bool changed = false;
  const char *event = "";
  uint32_t seq = 0;  // counts events, so a page plays each sound once

  bool running() const { return phase != ActionPhase::Idle && phase != ActionPhase::Over; }

  bool start(const ActionSettings &s, uint16_t online) {
    if (running()) return false;
    uint16_t mask = s.mask & online;
    int n = __builtin_popcount(mask);
    if (n < ACTION_MIN_BUZZERS || n > ACTION_MAX_BUZZERS) return false;
    settings = s;
    settings.mask = mask;
    settings.minutes = constrain(s.minutes, 1, 30);
    settings.difficulty = constrain(s.difficulty, 0, 2);
    settings.doubleLevel = constrain(s.doubleLevel, 1, 20);
    result = {};
    result.lives = ACTION_LIVES;
    level = 1;
    stepInLevel = 0;
    lights = open = prevLights = missed = 0;
    missing = 0;
    countdown = 3;
    phase = ActionPhase::Countdown;
    phaseUs = now();
    startUs = endUs = 0;
    notify("tick");
    return true;
  }

  // Ends a run at once, lights off.
  void stop() {
    if (running()) finish(false);
  }

  // Back to the setup, for example before the hub sleeps.
  void reset() {
    phase = ActionPhase::Idle;
    lights = open = missed = 0;
  }

  void update(uint16_t online) {
    if (!running()) return;
    int64_t t = now();
    int64_t age = t - phaseUs;

    if (phase != ActionPhase::Countdown && phase != ActionPhase::Paused && (settings.mask & ~online)) {
      pause(settings.mask & ~online);
      return;
    }

    switch (phase) {
      case ActionPhase::Countdown:
        if (age < (int64_t)COUNTDOWN_STEP_MS * 1000) return;
        phaseUs = t;
        if (countdown == 0) {
          startUs = t;
          gap();
        } else {
          notify(--countdown ? "tick" : "go");
        }
        break;
      case ActionPhase::Gap:
        if (age < phaseLenUs) return;
        if (timeUp()) finish(true);
        else nextStep();
        break;
      case ActionPhase::Lighting:
        if (age >= (int64_t)ACTION_ACK_TIMEOUT_MS * 1000) pause(lights & ~confirmed);
        break;
      case ActionPhase::Lit:
        if (deadlineUs && t >= deadlineUs && !expired) {  // lights off, late radio packets still count
          expired = true;
          changed = true;
        }
        if (t >= deadlineUs + (int64_t)ACTION_HIT_GRACE_MS * 1000) finishStep();
        break;
      case ActionPhase::Break:
        if (!announced && age >= 500 * 1000) {
          announced = true;
          notify("level");
        }
        if (age < (int64_t)ACTION_BREAK_MS * 1000) return;
        if (timeUp()) finish(true);
        else gap();
        break;
      case ActionPhase::Paused:
        missing = settings.mask & ~online;
        if (!missing && age >= 1000 * 1000) {
          if (startUs) startUs += age;  // a pause does not use up workout time
          gap();                        // the step is repeated
          notify("");
        }
        break;
      default: break;
    }
  }

  // The LED of a slot is known to be on.
  void confirm(uint8_t slot, uint16_t id, int64_t litAtUs) {
    if (id != lightId || !needsAck(slot)) return;
    confirmed |= slotBit(slot);
    litUs[slot] = litAtUs;
    checkAllLit();
  }

  bool needsAck(uint8_t slot) const { return phase == ActionPhase::Lighting && (open & ~confirmed & slotBit(slot)); }

  // A press. The buzzer says which light it showed (litId) and how long after it came on the press was,
  // measured on the buzzer itself: the radio delay does not matter. pressUs is on the hub's clock.
  void press(uint8_t slot, int64_t pressUs, uint16_t litId, uint32_t sinceLightUs) {
    if (!running() || phase == ActionPhase::Countdown || phase == ActionPhase::Paused) return;
    bool stepRunning = phase == ActionPhase::Lighting || phase == ActionPhase::Lit;
    if (!stepRunning || !(open & slotBit(slot)) || litId != lightId) {  // dark, or an old light
      if (stepRunning && (lights & slotBit(slot)) && !(open & slotBit(slot))) return;  // hit twice
      result.wrong++;
      changed = true;
      return;
    }
    if (sinceLightUs > lightMs() * 1000) return;  // too late: counted as a miss
    open &= ~slotBit(slot);
    if (!(confirmed & slotBit(slot))) litUs[slot] = pressUs - sinceLightUs;  // the ACK has not arrived yet
    confirmed |= slotBit(slot);
    uint32_t ms = sinceLightUs / 1000;
    result.reactions++;
    result.reactionSumMs += ms;
    if (!result.bestMs || ms < result.bestMs) result.bestMs = ms;
    result.slotReactions[slot]++;
    result.slotSumMs[slot] += ms;
    notify("hit");
    if (!open) finishStep();
    else checkAllLit();
  }

  PixelColor color(uint8_t slot) const {
    if (!(settings.mask & slotBit(slot))) return PixelColor::Off;
    int64_t age = now() - phaseUs;
    if (phase == ActionPhase::Countdown) return age / 200000 % 2 ? PixelColor::Off : PixelColor::Green;
    if (phase == ActionPhase::Over) {
      return flashEnd && now() - endUs < (int64_t)ACTION_END_RED_MS * 1000 ? PixelColor::Red : PixelColor::Off;
    }
    if (phase == ActionPhase::Idle) return PixelColor::Off;
    if ((phase == ActionPhase::Lighting || (phase == ActionPhase::Lit && !expired)) && (open & slotBit(slot))) {
      return PixelColor::Green;
    }
    if ((missed & slotBit(slot)) && now() - missUs < (int64_t)ACTION_MISS_RED_MS * 1000) return PixelColor::Red;
    return PixelColor::Off;
  }

  // What a buzzer is to show, as one command. The buzzer does the timing: a light of a step ends
  // after its time or when the button is pressed, a countdown blinks to its end.
  LightCmd light(uint8_t slot) const {
    LightCmd c;
    if (!takesPart(slot)) return c;
    c.registered = true;
    if (phase == ActionPhase::Countdown) {
      c.color = PixelColor::Green;
      c.pattern = LightPattern::Blink;
      c.durationMs = 4 * COUNTDOWN_STEP_MS;  // 3, 2, 1, go
      return c;
    }
    PixelColor now = color(slot);
    if (now == PixelColor::Green) {
      c.color = now;
      c.pattern = LightPattern::Run;
      c.durationMs = lightMs();
      c.offOnPress = true;
      c.id = lightId;
    } else if (now == PixelColor::Red) {
      c.color = now;
      c.durationMs = phase == ActionPhase::Over ? ACTION_END_RED_MS : ACTION_MISS_RED_MS;
    }
    return c;
  }

  bool takesPart(uint8_t slot) const { return phase != ActionPhase::Idle && (settings.mask & slotBit(slot)); }

  uint32_t durationS() const {
    if (!startUs) return 0;
    return ((phase == ActionPhase::Over ? endUs : now()) - startUs) / 1000000;
  }

  uint32_t leftS() const {
    uint32_t total = settings.minutes * 60;
    uint32_t used = durationS();
    return used < total ? total - used : 0;
  }

  const char *phaseName() const {
    static const char *const NAMES[] = {"IDLE", "COUNTDOWN", "GAP", "LIGHTING", "LIT", "BREAK", "PAUSED", "OVER"};
    return NAMES[(int)phase];
  }

 private:
  uint16_t lights = 0;      // targets of this step
  uint16_t open = 0;        // of these, not hit yet
  uint16_t confirmed = 0;   // of these, LED known to be on
  uint16_t prevLights = 0;
  uint16_t missed = 0;
  uint8_t stepInLevel = 0;
  bool expired = false;
  bool announced = false;
  bool flashEnd = false;
  int64_t litUs[ACTION_SLOTS] = {};
  int64_t deadlineUs = 0, phaseUs = 0, phaseLenUs = 0;
  int64_t startUs = 0, endUs = 0, missUs = 0;

  static int64_t now() { return esp_timer_get_time(); }
  static uint16_t slotBit(uint8_t slot) { return 1 << slot; }

  bool timeUp() const { return settings.workout && durationS() >= settings.minutes * 60u; }

  // How long the lights of a step stay on (FSD_BuzzerPlus.md chapter 4; the values are in config.h).
  uint32_t lightMs() const {
    bool two = level >= settings.doubleLevel;
    float ms = two ? ACTION_LIGHT_DOUBLE_MS : ACTION_LIGHT_SINGLE_MS;
    for (uint8_t i = two ? settings.doubleLevel : 1; i < level; i++) ms *= ACTION_LEVEL_FACTOR;
    ms *= ACTION_DIFFICULTY_FACTOR[settings.difficulty];
    uint32_t floorMs = two ? ACTION_LIGHT_DOUBLE_MIN_MS : ACTION_LIGHT_SINGLE_MIN_MS;
    return ms < floorMs ? floorMs : (uint32_t)ms;
  }

  // The order of the lights comes from here only: a fixed course would replace it.
  // Never the same buzzer (or pair) as in the step before.
  uint16_t pickLights(int wanted) const {
    uint16_t options[36];
    int n = 0;
    for (uint8_t a = 0; a < ACTION_SLOTS; a++) {
      if (!(settings.mask & slotBit(a))) continue;
      if (wanted == 1) {
        if (!(prevLights & slotBit(a))) options[n++] = slotBit(a);
        continue;
      }
      for (uint8_t b = a + 1; b < ACTION_SLOTS; b++) {
        if ((settings.mask & slotBit(b)) && (slotBit(a) | slotBit(b)) != prevLights) options[n++] = slotBit(a) | slotBit(b);
      }
    }
    if (n == 0) return prevLights ^ settings.mask;  // cannot happen with 3 or more buzzers
    return options[esp_random() % n];
  }

  void gap() {
    phase = ActionPhase::Gap;
    phaseUs = now();
    phaseLenUs = (int64_t)(ACTION_GAP_MIN_MS + esp_random() % (ACTION_GAP_MAX_MS - ACTION_GAP_MIN_MS + 1)) * 1000;
    changed = true;
  }

  void nextStep() {
    phase = ActionPhase::Lighting;
    phaseUs = now();
    deadlineUs = 0;
    expired = false;
    confirmed = missed = 0;
    if (++lightId == 0 || lightId >= 0x8000) lightId = 1;
    lights = open = pickLights(level >= settings.doubleLevel ? 2 : 1);
    changed = true;
  }

  // The light time starts when every remaining light is on.
  void checkAllLit() {
    if (phase != ActionPhase::Lighting || (open & ~confirmed)) return;
    int64_t last = 0;
    for (uint8_t i = 0; i < ACTION_SLOTS; i++) {
      if ((lights & slotBit(i)) && (confirmed & slotBit(i)) && litUs[i] > last) last = litUs[i];
    }
    deadlineUs = last + (int64_t)lightMs() * 1000;
    phase = ActionPhase::Lit;
    phaseUs = now();
    notify(__builtin_popcount(lights) > 1 ? "lit2" : "lit");
  }

  void finishStep() {
    bool allHit = !open;
    if (allHit) {
      result.hits += __builtin_popcount(lights);
      result.score += __builtin_popcount(lights);  // two lights: 2 points, only if both
    } else {
      result.hits += __builtin_popcount(lights & ~open);
      result.misses += __builtin_popcount(open);
      missed = open;
      missUs = now();
      if (!settings.workout && result.lives) result.lives--;
    }
    prevLights = lights;
    lights = open = 0;
    if (!settings.workout && !result.lives) {
      finish(true);
      return;
    }
    if (++stepInLevel >= ACTION_STEPS_PER_LEVEL) {
      stepInLevel = 0;
      level++;
      phase = ActionPhase::Break;
      phaseUs = now();
      announced = false;
      changed = true;
    } else {
      gap();
    }
    if (!allHit) notify("");  // a miss makes no sound
  }

  void pause(uint16_t who) {
    phase = ActionPhase::Paused;
    phaseUs = now();
    lights = open = missed = 0;
    missing = who;
    notify("");
  }

  void finish(bool flash) {
    endUs = now();
    if (!startUs) startUs = endUs;
    phase = ActionPhase::Over;
    flashEnd = flash;
    lights = open = missed = 0;
    notify("over");
  }

  void notify(const char *ev) {
    event = ev;
    seq++;
    changed = true;
  }
};
