// Host test of LightEngine and ActionGame. Run: sh tools/hosttest/run.sh
#include <Arduino.h>
#include "config.h"
#include "protocol.h"
#include "light_engine.h"  // LightEngine, cut out of common.h by run.sh
#include "hub/action.h"

int64_t fakeUs = 1000000;
static void advance(int ms) { fakeUs += (int64_t)ms * 1000; }
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static int engineTests() {
  LightEngine e;
  PixelColor c; int px;
  e.frame(c, px);
  CHECK(c == PixelColor::Off);

  LightCmd run; run.color = PixelColor::Green; run.pattern = LightPattern::Run; run.durationMs = 1600; run.offOnPress = true; run.id = 7; run.registered = true;
  e.apply(run, fakeUs);
  CHECK(e.registered);
  e.frame(c, px); CHECK(c == PixelColor::Green && px == 0);
  advance(800); e.frame(c, px); CHECK(c == PixelColor::Green && px == 8);
  advance(790); e.frame(c, px); CHECK(c == PixelColor::Green && px == 15);
  advance(20); e.frame(c, px); CHECK(c == PixelColor::Off);  // ended by itself, no message needed

  e.apply(run, fakeUs);
  advance(300);
  uint16_t id; uint32_t since;
  e.press(fakeUs, id, since);
  CHECK(id == 7 && since == 300000);
  e.frame(c, px); CHECK(c == PixelColor::Off);               // off at once on the press
  advance(50);
  e.press(fakeUs, id, since);
  CHECK(id == 7 && since == 350000);                          // a second press still names the light

  LightCmd blink; blink.color = PixelColor::Green; blink.pattern = LightPattern::Blink; blink.durationMs = 3200;
  e.apply(blink, fakeUs);
  e.frame(c, px); CHECK(c == PixelColor::Green);
  advance(250); e.frame(c, px); CHECK(c == PixelColor::Off);
  advance(200); e.frame(c, px); CHECK(c == PixelColor::Green);
  advance(3000); e.frame(c, px); CHECK(c == PixelColor::Off);
  CHECK(!e.showing());

  LightCmd off;
  e.apply(run, fakeUs); e.apply(off, fakeUs);
  e.press(fakeUs, id, since); CHECK(id == 7);                 // the last light stays known
  e.clear();
  e.press(fakeUs, id, since); CHECK(id == 0 && since == NO_LIGHT);

  CHECK(fromMsg(toMsg(run, 7)) == run);
  CHECK(fromMsg(toMsg(off, 0x8123)).id == 0);
  return 0;
}

struct FakeNode { LightEngine e; LightCmd last; int64_t seen; };

static int gameTests() {
  ActionGame g;
  CHECK(g.start({false, 2, 1, 6, 0x00E}, 0x1FF));  // slots 1..3, challenge
  FakeNode node[ACTION_SLOTS] = {};
  int64_t t0 = fakeUs;
  unsigned commands = 0;
  while (fakeUs - t0 < 120000000 && g.running()) {
    advance(5);
    g.update(0x1FF);
    for (uint8_t slot = 1; slot <= 3; slot++) {
      LightCmd want = g.light(slot);
      if (want != node[slot].last) {
        node[slot].last = want;
        commands++;
        node[slot].e.apply(want, fakeUs + 1500);          // radio: 1.5 ms later
        if (want.id) g.confirm(slot, want.id, fakeUs + 1500);
      }
    }
    for (uint8_t slot = 1; slot <= 3; slot++) {
      PixelColor c; int px;
      node[slot].e.frame(c, px);
      if (c != PixelColor::Green || g.phase != ActionPhase::Lit) { node[slot].seen = 0; continue; }
      if (!node[slot].seen) node[slot].seen = fakeUs;
      if (fakeUs - node[slot].seen >= 400000) {            // the player reacts after 400 ms
        uint16_t id; uint32_t since;
        node[slot].e.press(fakeUs, id, since);             // the node measures it itself
        g.press(slot, fakeUs - 2000, id, since);
        node[slot].seen = 0;
      }
    }
  }
  unsigned avg = g.result.reactions ? g.result.reactionSumMs / g.result.reactions : 0;
  printf("score %u hits %u misses %u wrong %u avg %u ms, level %u, %s, %u light commands for %u hits\n", g.result.score,
         g.result.hits, g.result.misses, g.result.wrong, avg, g.level, g.phaseName(), commands, g.result.hits);
  CHECK(g.result.hits > 20 && g.result.misses == 0 && g.result.wrong == 0);
  CHECK(avg >= 395 && avg <= 410);

  ActionGame m;
  CHECK(m.start({false, 2, 1, 6, 0x00E}, 0x1FF));
  while (m.phase != ActionPhase::Lighting) { advance(5); m.update(0x1FF); }
  uint16_t id = m.lightId;
  uint8_t target = 0;
  for (uint8_t i = 1; i <= 3; i++) if (m.light(i).id) target = i;
  CHECK(target);
  CHECK(m.light(target).offOnPress && m.light(target).pattern == LightPattern::Run);
  m.confirm(target, id, fakeUs);
  advance(20);
  m.press(target, fakeUs, id, m.light(target).durationMs * 1000 + 50000);  // after the node's own end: late
  CHECK(m.result.wrong == 0);
  uint8_t dark = target == 1 ? 2 : 1;
  m.press(dark, fakeUs, id, 100000);                                        // a buzzer that is not lit
  CHECK(m.result.wrong == 1);
  m.press(target, fakeUs, (uint16_t)(id - 1), 100000);                      // an old light
  CHECK(m.result.wrong == 2);
  while (m.phase == ActionPhase::Lit || m.phase == ActionPhase::Lighting) { advance(5); m.update(0x1FF); }
  CHECK(m.result.misses == 1 && m.result.lives == ACTION_LIVES - 1);
  CHECK(m.light(target).color == PixelColor::Red && m.light(target).durationMs == ACTION_MISS_RED_MS);
  return 0;
}

int main() {
  if (engineTests() || gameTests()) return 1;
  puts("all host tests passed");
  return 0;
}
