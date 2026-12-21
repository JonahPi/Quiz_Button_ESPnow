# Buzzer Plus – Functional Specification (game design)

Status: **game design agreed; first version implemented (challenge, workout, result), play test open**. Best scores and section 10 not yet
Date: 2026-12-18

A single-player fitness game for the QuizBuzz buzzers. This document covers the **game**. Hardware, radio and power are described in [FSD.md](FSD.md).

---

## 1. Idea

The buzzers are placed in different spots within about **3 m** of each other: on the floor, a wall, a table. One buzzer lights up, the player runs or reaches to it and hits it before the light goes out. The lights stay on for less and less time. Later, two light up at once and both must be hit.

It takes its idea from reaction light training (such as the Fitlight system) and arcade mole-hitting games.

## 2. Players and buzzers

- **One player** per run. Several people take turns and compare results.
- **3 to 8 buzzers** as targets (today: 3). The quiz uses at most 5; this game must not be built around that limit. Fewer than 3 are not offered: with 2 there is nothing to guess.
- The hub is a target like the others, but can be left out in the setup, for example to keep it in the middle of the room for good radio reach.
- The phone is only needed to set up, start and read the result. During play the player relies on lights and sounds.

## 3. A run

1. Place the buzzers, within about 3 m.
2. On the phone: choose **Buzzer Plus**, mode, difficulty, double-light level and buzzers, then **Start**.
3. Countdown 3-2-1-go (sound, all target LEDs blink).
4. Targets light up one step at a time until the run ends.
5. Result screen.

**Stop** on the phone ends a run at any time.

### 3.1 One step

1. Random pause, 0.5 to 1.5 s, all dark.
2. A random target lights **green**. It is never the same as in the step before.
3. **Hit** in time: the light goes out at once, +1 point, hit sound.
4. **Miss**: the time runs out, the light goes out, one life lost. No sound.

Pressing a dark buzzer scores nothing and has no penalty. It is counted as a wrong hit in the result.

### 3.2 Double step

- Two targets light up at the same moment. Both must be hit before the light time ends, in any order.
- Each light goes out when it is hit.
- **Both** hit in time: **2 points**. Only one hit: **no points**.
- If one or both are left when the time ends, **one** life is lost.
- The player can use two hands or a hand and a foot, or hit one after the other.

## 4. Levels

A level is **10 steps**. A short sound and a 3 s break separate the levels.

The level at which **double lights** start can be set on the phone before a run (default 6). The table shows the default. With another setting, the levels below it use one light at 1.5 s, shortened by 10 % per level, and the first double level starts again at 1.75 s.

| Level | Lights | Light time (Normal) |
|---|---|---|
| 1 | 1 | 1.5 s |
| 2 | 1 | 1.35 s |
| 3 | 1 | 1.2 s |
| 4 | 1 | 1.1 s |
| 5 | 1 | 1.0 s |
| 6 | **2** | 1.75 s |
| 7 | **2** | 1.6 s |
| 8+ | 2 | 10 % shorter per level, not below 0.75 s |

Single-light levels never go below 0.4 s.

**Difficulty** scales all light times, because the right values depend on how far apart the buzzers are: Easy ×1.4, Normal ×1.0, Hard ×0.7.

## 5. End of a run

| Mode | Ends when | Goal | Use |
|---|---|---|---|
| **Challenge** (default) | 3 lives are used up | highest score | game |
| **Workout** | the set time is over (1, 2 or 5 min) | most points | training |

In Workout there are no lives. Misses are only counted, and levels advance as above.

## 6. Feedback

**Buzzer LEDs**

| Situation | LED |
|---|---|
| Hit me | green. On a buzzer with a **16 pixel ring**, one green pixel runs once round the ring, in exactly the time the player has to hit. The ring is all dark again when the light is hit or the time is up |
| Countdown | blinking green |
| Missed | short red on the missed buzzer |
| Run over | all red for 2 s |

**Sounds** (from the phone or a connected speaker): countdown, **light on**, hit, level up, game over, new best score. The deep buzz is the hit sound. A **missed light makes no sound**.

The light-on sound is short and clearly different from the hit sound, so the player notices a light behind them. A double step has its own two-tone sound. It plays when the LED has come on; the phone or speaker may add a small delay.

## 7. Result

- Score (points), level reached, misses, wrong hits, duration.
- Average and best reaction time (light on to press).
- Average reaction time per buzzer, to show the slow directions.
- Best scores per difficulty, mode and double-light level, with the player's name: top 5, kept on the hub across restarts.

## 8. Rules for fair timing

- The light time starts when the buzzer's LED actually comes on, not when the hub decides to light it. The buzzer measures it itself: its `BUZZ` message carries the time from light on to press, so the radio delay does not matter.
- A hit counts if the **press** happened in time (within the light time on the buzzer), even if the radio message arrives a little later.
- The buzzer switches its light off by itself after the light time and when its button is pressed.
- If a target goes offline during a run, the run pauses and the phone names the buzzer. The step is repeated without penalty.

## 9. What this needs (not part of the planning)

| Topic | Consequence |
|---|---|
| Light command | The hub sends one confirmed `LIGHT` command per change (colour, pattern, duration, switch off on press); the buzzer does the timing (FSD 7). **All buzzers need protocol version 5**, so reflash hub and every buzzer |
| Range | Buzzers are up to about 3 m apart, so little risk is expected. Still test with the real placement: links of −70 to −86 dBm have been seen with the reduced transmit power |
| Visibility | One NeoPixel may be weak in daylight or seen from the side. A diffuser dome is advisable, or a 16 pixel ring (see FSD 9.0) |
| Best scores | Stored in the hub's settings memory, which survives flashing the web files |
| Idle sleep | Presses reset the 30 min timer, so no change |

## 10. Foreseen and later

### 10.1 Foreseen: designed for now, implemented later

The first version must be built so that these can be added without reworking it.

| Feature | Description | What the first version must allow for |
|---|---|---|
| **Two players** | side by side or against each other, each with their **own light colour**; a buzzer counts for the player whose colour it shows | the light command carries a colour (not just on/off); score, lives and results are kept per player |
| **Fixed course** | a defined order of lights and pauses, the same every time, so that results can be compared | the order of the steps comes from a replaceable source (random or a stored list); results record which one was used |

### 10.2 Later ideas

- **Colour decision:** red means "do not hit".
- **Sequence memory:** repeat a shown order.
- Interval training (for example 30 s work, 15 s rest).

## 11. First playable version

Challenge and Workout modes, levels 1–7+, three difficulties, result with reaction times. Best scores and the features of section 10 follow.

**Accepted when**
1. A run with 3 buzzers works from start to result.
2. In 100 steps no hit made in time is counted as a miss.
3. A lit target is visible and a hit registers from every spot in the test room.
4. Stop ends a run and switches all lights off within 1 s.

## 12. Decisions (2026-12-18)

| # | Question | Decision |
|---|---|---|
| 1 | End of a run | both modes, Challenge as default |
| 2 | Lives in Challenge | 3 |
| 3 | When do double lights start | level 6, can be set |
| 4 | Only one of two lights hit | no points |
| 5 | Pressing a dark buzzer | no penalty, no points |
| 6 | Name of the game | Buzzer Plus |

**Placement:** within about 3 m. The difficulty light times (section 4) start from this and are tuned in play tests.
