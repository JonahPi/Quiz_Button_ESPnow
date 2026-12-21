# QuizEspNow – Functional Specification (FSD)

Status 2026-12-21: **protocol 5 (node-timed lights), the 16 pixel NeoPixel ring, the low battery warning and low-battery deep sleep are done and tested with 1 hub + 3 nodes (quiz, reaction game and Buzzer Plus work). `/board` is still open. New to the project? Read section 12 (architecture, build flow, pitfalls, state of the project).** Earlier status: **M1 done (results in 14.1). Game logic, arbitration, access point and `/master` implemented; full game with 1 hub + 1 node tested over serial (2026-12-17), web page on a phone not yet. Deep sleep on command tested with 1 hub + 1 node on USB (2026-12-18): all LEDs dark, wake by button; idle sleep implemented (30 min), worked on both nodes (2026-12-18, 14.2); low-battery sleep and `/board` open**
Date: 2026-12-21

---

## 1. Goal and scope

A wireless quiz buzzer game:

- **2–5 players**, each with an own wireless, battery-powered buzzer.
- One buzzer is also the **hub**: it runs the game and serves the user interface.
- The buzzers talk to the hub over **ESP-NOW**.
- The quizmaster controls the game from a **web page** served by the hub.
- Besides the quiz, the same buzzers play the **reaction game** (10.1) and the single-player action game **Buzzer Plus** (10.2, specified in [FSD_BuzzerPlus.md](FSD_BuzzerPlus.md)).
- A **second screen** (most likely a laptop) shows the scoreboard and plays the sounds.

### Version scope

| | Version 1 | Later version |
|---|---|---|
| Players | 2–5, press to register | |
| Quizmaster and scoreboard web pages, sounds | ✅ | |
| Light or sound on the buzzer | none | one NeoPixel (WS2812) per buzzer |
| Player names | editable, default is the player number | |
| Buzzer power saving | deep sleep (no power switch) | light sleep between presses |

Not planned: internet access, home Wi-Fi (STA) mode, RemoteXY, installable PWA, question database.

## 2. Decisions

| # | Topic | Decision |
|---|---|---|
| 1 | HMI | Web page on the hub (WebSocket) |
| 2 | Hub hardware | One of the buzzers is the hub. **All buzzers, hub included, are ESP32-S3 SuperMini boards** |
| 3 | Buzzer feedback | None in v1. Single NeoPixel in a later version |
| 4 | Extra screen | Required, most likely a laptop |
| 5 | Pairing | "Press to register", 2–5 players |
| 6 | Wi-Fi mode | The hub's own access point |
| 7 | Power switching | No on/off switch. Deep sleep on command from the web page, or after an idle time (default 30 min, configurable in the code) |

## 3. System architecture

```
 [Buzzer node]  [Buzzer node]  ...  1 to 4 × ESP32-S3 SuperMini, battery
        \            /
         \-- ESP-NOW
               |
         [Hub buzzer]               own button + game logic + Wi-Fi AP + web server
               |
          Wi-Fi AP (WebSocket)
          /                \
 [Quizmaster phone]    [Laptop scoreboard + sound]
```

Typical set for 3 players: 1 hub buzzer + 2 buzzer nodes. For 5 players: 1 + 4.

### Core principle
**The hub is the only arbiter.** It decides who pressed first, never a web page or a buzzer node.
Buzzer nodes only report presses. The web pages only send commands and display the state the hub pushes.

## 4. Hardware

### 4.1 All buzzers (hub and nodes)
- ESP32-S3 SuperMini (ESP32-S3FH4R2: 4 MB flash, 2 MB PSRAM), onboard antenna, native USB.
- Push button between `D1` and GND: on the PCB a 12×12 mm tactile switch (SW1, TS-1103S).
- The button uses the chip's **internal pull-up**, also in deep sleep (see 4.2); no external resistor. `D1` (GPIO2) can wake the chip.
- 3.7 V single-cell LiPo with protection circuit, no on/off switch.
- Battery voltage divider (2× 200 kΩ) from BAT+ to `D0`; there is no charger status GPIO.
- NeoPixel data on `D10`, NeoPixel power switch on `D3` (see 4.2). The PCB carries this circuit; the firmware uses it from v2.

**Antenna modification (2026-12-21).** The onboard antenna of the SuperMini is weak (links of -85 to -98 dBm were seen at normal distance). A **3 cm piece of insulated wire** was added to the antenna of the ESP, which **improves the signal strength significantly**. Do this on every buzzer, the hub included, and **do not forget it when building or replacing a board**: a new board without the wire will be the weak link of the set. Keep the wire clear of metal, battery and other wires, and in the same position on every board. Details still to be written down here: where exactly the wire is attached, how it is routed, and the measured gain (compare the `s` command and the burst test `t` before and after, 12.1).

Also on the SuperMini itself, used for bench tests without the PCB (see 12.1):
- BOOT button on GPIO0.
- RGB LED on GPIO48.

### 4.2 Wiring

**Pinout**

`D0`, `D1`, `D3` and `D10` are the net names of the PCB schematic, not pin labels on the SuperMini.

| Net | GPIO | Function | Version |
|---|---|---|---|
| `D0` | GPIO1 | battery voltage (analog input) | v1 |
| `D1` | GPIO2 | button, wakes from deep sleep | v1 |
| `D3` | GPIO4 | NeoPixel power switch (high = on) | v2 |
| `D10` | GPIO13 | NeoPixel data | v2 |

`GND` is the board's pin of that name. `BAT+` and `BAT−` are the battery pads of the board. `GND` and `BAT−` are connected.

The PCB schematic is [`pcb/QuizBuzzSchematic.pdf`](pcb/QuizBuzzSchematic.pdf) (EasyEDA, with parts list). Part designators below are the ones used there.

The drawings are generated by `docs/schematics.py` (Python with Schemdraw): edit the script and re-run it, do not edit the SVG files. All ground symbols are the same `GND`, which is also `BAT−`. The drawings show the circuit without the PCB headers.

**Battery, button and voltage divider (v1)**

| Part | Terminal | Connect to |
|---|---|---|
| LiPo | + (red) | `BAT+` pad |
| LiPo | − (black) | `BAT−` pad |
| SW1, button (normally open) | pin 1 | `D1` |
| SW1 | pin 3 | `GND` |
| SW1 | pins 2 and 4 | not connected |
| R3, 200 kΩ (divider, top) | between | `BAT+` and `D0` |
| R6, 200 kΩ (divider, bottom) | between | `D0` and `GND` |
| C2, 100 nF (steadier reading) | between | `D0` and `GND` |

![Wiring v1: battery, voltage divider and button](docs/wiring_v1.svg)

`D0` sees half the battery voltage (2.1 V at 4.2 V). `3V3` is not used in v1.

**Internal pull-up in deep sleep**

The pull-up normally switches off with the RTC peripherals in deep sleep. Before sleeping, the firmware therefore:
1. keeps that power domain on: `esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON)`;
2. enables the pull-up and disables the pull-down: `rtc_gpio_pullup_en()`, `rtc_gpio_pulldown_dis()`;
3. arms the wake-up: ext1, wake on low.

After waking it calls `rtc_gpio_deinit()` before using the pin normally.

- The cost is some extra deep-sleep current, which Espressif does not quantify.
- Espressif suggests external resistors for low-level wake in some cases. Verify in M2: no false wake-ups with the final button wiring, and measure the sleep current.
- Fallback if that fails: 100 kΩ from `D1` to `3V3`.

**PCB headers** (2.54 mm)

| Header | Function |
|---|---|
| H3 (BatSrc) | battery input: pin 1 = −, pin 2 = + |
| H4 (BatSwitch) | jumper in series with the battery +; remove to disconnect the battery or measure current |
| H3 (BatEsp) | connection to the board's battery pads: pin 1 = `BAT−`, pin 2 = `BAT+` |
| H6 (NeoPwrBridge) | jumper that bypasses Q1 and powers the NeoPixel permanently |
| UART | pin 1 = `TX`, pin 2 = `RX` |
| PwrOut (3-pin) | pin 1 = `5V`, pin 2 = `GND`, pin 3 = `3V3` |

- H4 must be fitted for the buzzer to run on battery, and to charge it.
- Leave H6 open when Q1 is fitted, otherwise the pixel stays powered in deep sleep.
- Nothing protects against reversed battery polarity: check it before connecting to H3 (BatSrc).

**NeoPixel (used from v2)**

The pixel is powered from the battery through a switch, so it draws nothing in deep sleep. The `5V` pin is not powered on battery operation, so do not use it.

| Part | Terminal | Connect to |
|---|---|---|
| Q1, P-channel MOSFET (e.g. AO3401) | source | `BAT+` |
| Q1 | drain | NeoPixel `VDD` |
| Q1 | gate | drain of Q2 |
| R1, 100 kΩ | between | `BAT+` and gate of Q1 |
| Q2, N-channel MOSFET (e.g. 2N7000 or 2N7002) | gate | `D3` |
| Q2 | source | `GND` |
| R2, 100 kΩ | between | `D3` and `GND` |
| R5, 220 Ω | between | `D10` and NeoPixel `DIN` |
| C1, 100 µF | between | NeoPixel `VDD` and `GND` |
| NeoPixel | `GND` | `GND` |
| NeoPixel | `DOUT` | not connected |

![Wiring v2: NeoPixel with power switch](docs/wiring_neopixel.svg)

- Before sleeping, the firmware sets `D10` and `D3` low, so the unpowered pixel is not fed through its data line.
- The pixel runs from 3.0–4.2 V with a 3.3 V data signal. Test the chosen pixel type down to the low battery limit.
- MOSFET pin order depends on the package: check the data sheet.

### 4.3 Roles
- **Hub (1×):** can also run from USB (power bank or charger).
- **Node (1–4×):** all nodes run the same firmware. No player number is configured; the hub identifies nodes by MAC address.
- The role is chosen when flashing (see section 12).

### 4.4 Screens
- Quizmaster: any phone with a current browser.
- Scoreboard: laptop with speakers, browser in full screen. Set it not to sleep.

## 5. Power and battery

| Device | Estimated current | Estimated runtime, 1000 mAh |
|---|---|---|
| Node (radio on) | ~50–100 mA | ~10–20 h |
| Hub (access point + web server) | ~100–150 mA | ~6–9 h |

These are estimates; measure on the first build (milestone M5).

- Before soldering a battery, check in the data of the actual SuperMini board: pad polarity, charge current and what the charge LED shows. SuperMini boards come from several makers and may differ.
- Use a single-cell 3.7 V lithium battery, preferably with a protection circuit.
- Low battery warning on the quizmaster page below **3.5 V** (`LOW_BATTERY_MV`): a line at the top names every buzzer concerned. Deep sleep below **3.3 V** (`CRITICAL_BATTERY_MV`, see 5.1).
- Voltages are only measured with `BATTERY_MONITOR` set in `config.h`. Flash a board without the voltage divider with it set to `false`: its `D0` floats and could send it to sleep.
- Divider check on the first fully equipped node (2026-12-20): node 3.855 V, multimeter 3.83 V.
- While awake, the radio stays on. Light sleep between presses is a possible later addition.

### 5.1 Deep sleep

There is no on/off switch: "off" means deep sleep.

**Going to sleep**

| Trigger | Behaviour |
|---|---|
| **Sleep all** on `/master`, offered once a game has finished (`GAME_OVER`), with confirmation | hub sends `SLEEP` to all nodes, waits for their `SLEEP_ACK` (max. 1 s), informs the web pages, then sleeps itself |
| Idle time elapsed (default 30 min) | same sequence, started by the hub. Idle = no press on **any** buzzer and no quizmaster command |
| Node without hub | a node that has had no hub contact and no press of its own for the idle time sleeps on its own |
| Battery below 3.3 V for 10 s, or at start-up | the device sleeps to protect the cell. A node reports the voltage to the hub first; the hub puts all buzzers to sleep, as there is no game without it. Readings below 2.5 V are ignored |

- The idle time is set in the code: `SLEEP_IDLE_MINUTES` in `include/config.h` (default 30). Hub and nodes use the same value, so reflash all of them after a change.
- The timer is system-wide, so a running game never loses a single quiet player.
- A node that misses `SLEEP` goes to sleep through the "node without hub" rule.

Before sleeping, all LEDs (NeoPixel and onboard RGB LED) are switched off, and their pins are held low during sleep.

**Waking up**
- Only by pressing the device's **own** button. The web page cannot wake anything, and one buzzer cannot wake another.
- To start: press the hub button, then each player's button; once awake, press again to register.
- The wake-up press never counts as registration or buzz; the button must be released first.
- Before sleeping, the device waits for the button to be released.
- After waking, the hub starts in `REGISTRATION`; the previous game and scores are discarded.

**Current in deep sleep**
- The chip and the battery divider (about 10 µA) need only tens of µA, but the SuperMini's regulator, LEDs and charger may draw considerably more. Measure in M5.
- A button pressed in a bag or box wakes the device for up to the idle time.
- **v2:** a WS2812 draws current even when dark (typically around 1 mA). Its supply must be switched off in deep sleep, for example with a MOSFET.
- Keep the USB port (charging, flashing) and ideally the reset button reachable in the enclosure, as there is no switch to force a restart.

## 6. Radio and network

- The hub opens a WPA2 access point: SSID `QuizHub`, password set in a config header, address `192.168.4.1`.
- **Fixed Wi-Fi channel** (default 6, config constant). Access point and ESP-NOW share it, and all nodes use it.
- Wi-Fi power save is disabled on all devices.
- The buzzers carry the **3 cm wire antenna modification** (4.1). Reception depends on it more than on transmit power; raise the power only after checking the antenna.
- Transmit power is limited to 8.5 dBm (`WIFI_TX_POWER`; 13 dBm was tried on 2026-12-20: nodes lost the connection even nearby): at full power the SuperMini boards with button and NeoPixel wired could not reach each other (2026-12-17). Check the range with this setting.
- "No internet" warning when a phone or laptop joins: choose "stay connected".

## 7. ESP-NOW protocol (`protocol.h`, shared)

Every packet starts with a header: magic number, protocol version, message type, sequence number.
Packets with an unknown magic number or version are ignored.

| Message | Direction | Content | Notes |
|---|---|---|---|
| `HELLO` | node → broadcast | fw version, battery mV | every 1 s until the hub answers |
| `HELLO_ACK` | hub → node | – | node stores the hub MAC and switches to unicast |
| `HEARTBEAT` | node → hub | fw version, battery mV | every 2 s |
| `HEARTBEAT_ACK` | hub → node | – | after 3 missing ACKs the node returns to `HELLO` |
| `BUZZ` | node → hub | press age in µs; id of the light the node showed last and the time from that light coming on to the press, measured on the node (Buzzer Plus) | retried every 10 ms (max. 20×) until `BUZZ_ACK`; same sequence number |
| `BUZZ_ACK` | hub → node | sequence number | confirms delivery, not that the player won |
| `SLEEP` | hub → node | – | retried until `SLEEP_ACK` or 1 s |
| `SLEEP_ACK` | node → hub | – | node then enters deep sleep |
| `LIGHT` | hub → node | what the buzzer shows: colour (off, red, green), pattern (solid, blink, run), duration in ms (0 = until the next command), node is a registered player, switch off on press | sent **once per change**; repeated every 20 ms (after 25 repeats every 200 ms) until `LIGHT_ACK`; the sequence number is the id of the command |
| `LIGHT_ACK` | node → hub | sequence number | confirms that the command is shown. A repeat of a command that is already shown is only acknowledged |

**The node runs its lights itself.** The hub sends a command only when something changes, never as a stream. The node ends a timed light after its duration, blinks, runs the circle of a ring, and (for a Buzzer Plus light) switches off at once when its own button is pressed, without waiting for the hub. A one pixel buzzer and a 16 pixel ring get the same command and differ only in how they draw it. Without a hub the node shows blinking red. A node that appears again (`HELLO`) is told its light again.

- The hub marks a node **offline** after 6 s without a packet.
- Duplicate `BUZZ` packets (same MAC and sequence number) are ignored.
- A node sends one `BUZZ` per press (debounced, edge-triggered). The button must be released before it counts again.
- ESP-NOW receive callbacks only put packets into a queue; the game logic runs in the main loop.
- Serial output must never stall the main loop: the USB TX timeout is 5 ms. Do **not** set it to 0 (core 3.3.7 then blocks for good once the buffer is full and the PC stops reading).

## 8. Fairness ("who pressed first")

The hub's own button has no radio delay, while a node's press arrives a few ms later, or more after a retry. Plain arrival order would favour the hub player. Therefore:

1. Each press gets a press time on the hub's clock:
   - hub button: time of the button edge;
   - node: receive time − press age (from `BUZZ`) − typical air time (constant, measured with the burst test of 12.1).
2. The first `BUZZ` or hub press opens an **arbitration window** (default 30 ms).
3. When it closes, the earliest press time wins.

No clock synchronisation is needed. The target is a fairness error below 5 ms.

## 9. Registration (press to register)

1. After power-on, or after **New players** on the quizmaster page, the hub is in `REGISTRATION` with an empty player list.
2. Each player presses their button once. The press order gives the player number and colour:

   | 1 | 2 | 3 | 4 | 5 |
   |---|---|---|---|---|
   | red | blue | green | yellow | purple |

3. The scoreboard shows each player as they join and plays a short sound. This is the only confirmation in v1.
4. The hub buzzer registers the same way. If it is not pressed, it only acts as hub.
5. Further presses from a registered buzzer are ignored. A sixth buzzer is rejected.
6. The quizmaster presses **Start game**; this is enabled from 2 players. Entering names is optional and does not block it.
7. Registration and names are kept in RAM: they survive **New game** but not a hub restart.
8. A node that loses connection or restarts keeps its player slot and score, recognised by its MAC address. No new players can join a running game.

To tell the physical buzzers apart without feedback, label or colour them, or let players register in colour order.

### 9.0 NeoPixel

| Situation | NeoPixel |
|---|---|
| Node without hub | blinks red |
| **Start game** and **New game** | 1 s red, 1 s green, then off. Presses count from the green light on |
| Fastest press | green until the verdict |
| Slower press in the same round | red until the verdict |
| Otherwise | off |

The hub decides the colour of every buzzer, including its own.

**NeoPixel ring (16 pixels)**

A buzzer can have a ring of 16 WS2812 pixels on the same pin `D10` instead of the single pixel. It must be built with `-Pixels 16` (12.2); a buzzer without the ring must not be, as it would then show only one pixel of the animation.

- A solid colour (red or green) lights all 16 pixels, at the lower brightness `RING_FILL_BRIGHTNESS` (60), which keeps the current down.
- **Buzzer Plus:** a green timed light (pattern *run*, duration = the time the player has to hit) is shown as **one green pixel that runs once round the ring**. The circle starts when the `LIGHT` command arrives and ends when the duration is over; it stops when the button is pressed, and the ring goes dark. A single pixel is simply green for that time.
- Pixel 0 is where the circle starts, and it runs in the order of the ring's data line. The direction depends on how the ring is wired.
- Every buzzer of a two-light step runs its own circle from the arrival of its own command; the starts differ only by the radio delay of a few ms.
- The onboard LED is not affected: it still shows the solid colour.

Brightness is 200 of 255 (`PIXEL_BRIGHTNESS`). Once a buzzer is registered as a player, its onboard RGB LED always shows the same as the NeoPixel.

### 9.1 Player names
- As soon as a player registers, `/master` shows a name field for them.
- The default name is the player number (`1` to `5`). An empty entry restores it.
- Maximum 12 characters, including umlauts and other non-ASCII letters. The hub trims spaces and shortens longer names.
- Names can be corrected at any time, also during a game; scores are not affected.
- Further players can register while a name is being typed; incoming updates must not overwrite or close the field being edited.
- **New game** keeps the names. **New players** and a hub restart or deep sleep reset them.
- Pages display names as plain text, never as HTML.

## 10. Game logic

### States

| State | Meaning | Leaves on |
|---|---|---|
| `REGISTRATION` | collecting players | Start game → `ARMED` |
| `ARMED` | waiting for a buzz | first press → `ARBITRATING` |
| `ARBITRATING` | 30 ms window | window closed → `BUZZED` |
| `BUZZED` | one player may answer, all presses ignored | Correct, Wrong or Cancel |
| `GAME_OVER` | winner shown | New game → `ARMED` |

**Sleep all** is valid in `GAME_OVER`, the idle timeout in every state (see 5.1).

**New players** returns to `REGISTRATION` from any state. **New game** resets all scores and goes to `ARMED` with the same players, from any state except `REGISTRATION`.

### Rules (quiz)
- Target score ("number of questions"): 1–20, default 5. Changeable only in `REGISTRATION` and `GAME_OVER`.
- **Correct**: score +1. If the score reaches the target → `GAME_OVER`, otherwise `ARMED`.
- **Wrong**: score −1 (may become negative) → `ARMED`. All players, including the same one, can buzz again.
- **Cancel**: no score change → `ARMED`. For accidental presses.
- Progress bar = score × 100 / target score, clamped to 0..100.
- A button already held down when the hub arms does not count.
- Non-blocking state machine: no `delay()` or blocking `while` loops.

### 10.1 Reaction game

Alternative to the quiz, selected on `/master` in `REGISTRATION` or `GAME_OVER`. Same players, target score, progress and winner as the quiz. The hub scores on its own, there is no verdict by the quizmaster.

| State | Meaning | Leaves on |
|---|---|---|
| `COUNTDOWN` | 3, 2, 1, go (0.8 s each) | after "go" → `WAITING` |
| `WAITING` | empty screen, random 1–5 s | → `DOT` |
| `DOT` | large dot, green or red (30 % red) | red: after 1.5 s → `WAITING`. Green: first press, or 3 s without → `RESULT` |
| `RESULT` | who scored and the scores, 3 s | → `COUNTDOWN` |

- The reaction time of the winning press (dot sent by the hub to button press) is shown with the result of the round. The winner screen shows the winner's average over their green-dot hits of that game. It includes the delay until the screen shows the dot.
- First press on a green dot: score +1. Target reached → `GAME_OVER`. Arbitration as in section 8.
- A press on a red dot, or before a dot (countdown included): score −1, and that player is out until the next round. If all players are out, the round ends.
- A press less than 100 ms after the green dot appeared counts as too early.
- **Stop** ends the game and returns to `REGISTRATION` with the same players. **Start game** resets the scores.
- The dot is shown full screen on every open `/master` page, so the players need to see one of these screens.
- NeoPixel: penalised red until the next round, winner of the round green.
- Timing constants are in `include/config.h`.
- Sounds: countdown beeps, a short low buzz for a penalty, the buzz sound for a hit on a green dot, and after the winning hit also the fanfare.

### 10.2 Buzzer Plus (action game)

A single-player fitness game on 3 to 8 buzzers: a buzzer lights up green, the player hits it before the light goes out, and the light times get shorter level by level. It is selected on `/master` like the other games.

**The game itself (rules, levels, light times, lives, workout mode, feedback, result) is specified in [FSD_BuzzerPlus.md](FSD_BuzzerPlus.md), which is authoritative for the game.** This document covers what the game needs from the system: the `LIGHT` message and node-side timing (7, 12.3), the ring animation (9.0) and the web commands (11.3).

| Where | What |
|---|---|
| Game logic | `src/hub/action.h` (class `ActionGame`: steps, levels, lives, result; no radio, no web) |
| Timings | `include/config.h`, constants `ACTION_*`. The light time of a step follows chapter 4 of FSD_BuzzerPlus.md |
| Page | `data/action.js`, part of `/master` |
| Hub glue | `hub/main.cpp`: `action.light(slot)` gives every buzzer its light, `action.press()` takes the presses |

**Light time (chapter 4 of FSD_BuzzerPlus.md, `lightMs()` in `action.h`).** A level is `ACTION_STEPS_PER_LEVEL` (10) steps, with a break of `ACTION_BREAK_MS` (3 s) between levels.

| Constant | Value | Meaning |
|---|---|---|
| `ACTION_LIGHT_SINGLE_MS` | 1500 | light time of level 1 (one light) |
| `ACTION_LIGHT_DOUBLE_MS` | 1750 | light time of the first double-light level (default level 6, set on the phone) |
| `ACTION_LEVEL_FACTOR` | 0.9 | each further level is 10 % shorter |
| `ACTION_LIGHT_SINGLE_MIN_MS` | 400 | single-light levels never go below this |
| `ACTION_LIGHT_DOUBLE_MIN_MS` | 750 | double-light levels never go below this |
| `ACTION_DIFFICULTY_FACTOR` | 1.4 / 1.0 / 0.7 | easy / normal / hard scale all light times |

With the defaults (normal, double lights from level 6) the light times are 1.5, 1.35, 1.2, 1.1, 1.0 s for levels 1 to 5 (exactly 1500, 1350, 1215, 1093, 984 ms), then 1.75, 1.6, 1.42, 1.28 s for levels 6 to 9. The pause before each step is `ACTION_GAP_MIN_MS` to `ACTION_GAP_MAX_MS` (0.5 to 1.5 s).

The press is timed on the node (12.3), so a hit counts when the time from light-on to press is within the light time; the radio delay does not matter. `ACTION_HIT_GRACE_MS` (150 ms) is only the wait for a packet of a press that was in time.

## 11. Web interface

### 11.1 Pages

| URL | Used on | Content |
|---|---|---|
| `/` | any | links to the two pages |
| `/master` | phone | controls and device status |
| `/board` | laptop | scoreboard and sounds |

**`/master`**
- Buttons: Start game, Correct, Wrong, Cancel, New game, New players and Sleep all (both with confirmation).
- Target score setting.
- A name field per registered player (see 9.1).
- Who buzzed, all scores, game state.
- Per player and per known device: online/offline, battery voltage, low battery warning.
- Buttons that are not valid in the current state are disabled.

**`/board`**
- Large display, one column per player: name, colour, score, progress bar. Name changes appear immediately.
- Clear highlight of the player who buzzed; winner screen.
- Registration screen showing the players who joined.
- A "buzzers are asleep" notice after the hub has gone to sleep.
- An **Enable sound** button, tapped once, because browsers block audio before a user action.

Several browsers may be connected at the same time; all show the same state.

### 11.2 Sounds
Synthesized with the Web Audio API (no audio files) in `data/sounds.js`: buzz (first press, one deep note), correct (victory jingle), wrong (loser jingle), winner (fanfare).
Played by `/master` for now, after the first tap on the page (switchable). `/board` will use the same file and add player registered.

### 11.3 WebSocket (`/ws`, JSON)

Hub → browsers, on every change and on connect (always the full state):

```json
{"type":"state","state":"BUZZED","target":5,"buzzed":2,"event":"buzz",
 "players":[{"id":1,"name":"Anna","score":2,"online":true,"batteryMv":3920},
            {"id":2,"name":"2","score":0,"online":true,"batteryMv":3850}],
 "devices":2,"seq":41}
```

`event` is one of `joined`, `buzz`, `correct`, `wrong`, `winner`, `sleep` or empty. The board plays a sound only for a new `seq`, so reconnecting does not replay sounds.

Browser → hub:

```json
{"cmd":"start"}  {"cmd":"correct"}  {"cmd":"wrong"}  {"cmd":"cancel"}
{"cmd":"newGame"}  {"cmd":"newPlayers"}  {"cmd":"setTarget","value":7}  {"cmd":"sleep"}
{"cmd":"setName","id":1,"name":"Anna"}
{"cmd":"setMode","value":"reaction"}  {"cmd":"setMode","value":"quiz"}  {"cmd":"stop"}
{"cmd":"setMode","value":"action"}
{"cmd":"actionStart","workout":false,"minutes":2,"difficulty":1,"doubleLevel":6,"mask":14}  {"cmd":"actionStop"}
```

For Buzzer Plus, `mode` in the state is `"action"` and an `action` object carries phase, level, score, lives, time left and the result (see `actionJson()` in `hub/main.cpp` and `data/action.js`; the game is described in [FSD_BuzzerPlus.md](FSD_BuzzerPlus.md)). `mask` is a bit per buzzer slot that takes part (bit 0 = hub, bit n = node n); `difficulty` is 0 easy, 1 normal, 2 hard.

- The hub ignores commands that are invalid in the current state (protects against double taps).
- Pages reconnect automatically, for example after the phone's screen was locked.
- No login in v1: anyone with the Wi-Fi password can open `/master`, so do not give it to players.

## 12. Software structure

- Arduino framework (arduino-esp32 3.x), two roles (`hub`, `node`) from one shared source tree.
- Build and flash with Arduino CLI (core `esp32:esp32` 3.3.7): `.\tools\build.ps1 hub COM11`, `.\tools\build.ps1 node COMx` (details in 12.4).
- Sections: 12.1 bench tests, 12.2 commissioning a new board, 12.3 architecture, 12.4 build and flash flow, 12.5 rules and pitfalls, 12.6 state of the project and how to continue.
- `platformio.ini` describes the same two builds, but is **untested**: the ESP32 platform needs several GB, more than was free on the development PC.
- Hub libraries: ESPAsyncWebServer and AsyncTCP (ESP32Async versions), ArduinoJson, LittleFS for the web files.

```
Quiz_Button_ESPnow/
  FSD.md                this document: the specification and the source of truth
  FSD_BuzzerPlus.md     specification of the Buzzer Plus action game
  docs/                 schematics.py and the generated wiring SVGs
  pcb/                  PCB: schematic (PDF), Gerber files, 3D model (STEP)
  platformio.ini        environments hub, node (untested)
  tools/build.ps1       build and flash with Arduino CLI (12.4)
  tools/hosttest/       test of the light and game logic on a PC (`sh tools/hosttest/run.sh`, needs a C++ compiler)
  tools/neopixel_test/  stand-alone sketch: checks the button and NeoPixel wiring of a bare board
  include/protocol.h    shared message definitions and the protocol version
  include/config.h      channel, SSID, password, pins, timing constants
  include/common.h      shared helpers: radio, button, battery, LEDs, LightEngine, deep sleep, serial
  src/hub/main.cpp      hub: glue between radio, game logic, lights and web
  src/hub/game.h        quiz and reaction game logic (no radio, no web)
  src/hub/action.h      Buzzer Plus logic (no radio, no web)
  src/hub/web.h         access point, web server, WebSocket
  src/buzzer/main.cpp   node: button, link to the hub, heartbeat, light
  data/                 web files, flashed to the hub's flash with the hub firmware:
                        index.html, master.html (quizmaster), action.js (Buzzer Plus part of /master),
                        sounds.js, style.css. board.html (scoreboard) does not exist yet
```

### 12.1 Bench tests without the PCB

A bare SuperMini on USB is enough to check the communication. First set: **1 hub + 2 nodes**.

- A hub press can also be made by touching GPIO2 (`D1`) to GND.
- Opening or closing a serial port can restart the board.
- If a board does not show up on USB, hold BOOT while plugging it in. After flashing it may stay in the bootloader: press reset or plug it in again.

- The BOOT button works like the buzzer button (`USE_BOOT_BUTTON` in `config.h`).
- Until the buzzer is registered, the onboard RGB LED shows the link (`USE_STATUS_LED`): node blinks red while searching, shines green when connected, flashes blue when the hub confirms a press. The hub shines white, and flashes blue on a press. This is a test aid, to be switched off for battery use. After registration it follows the NeoPixel (9.0).
- Without the divider, the reported battery voltage is meaningless.
- Serial commands (115200 baud, one per line):

| Command | On | Effect |
|---|---|---|
| `b` | node, hub | one simulated press |
| `t` or `t 500` | node | burst test: 200 (or 500) presses, then a summary with lost presses, retries and round-trip time |
| `x` | node | stop the burst test |
| `s` | node, hub | status: link, signal strength; on the hub also the presses and duplicates per node |
| `r` | hub | reset the counters |
| `{"cmd":...}` | hub | same command as a web page sends (11.3) |
| `l` or `l 1500` | node | green timed light for 3 s (or the given time in ms), without a hub: shows the circle of a ring |

### 12.2 Commissioning a new ESP from scratch

For a factory-new ESP32-S3 SuperMini, as a new buzzer or a replacement. All commands are run in PowerShell, in the repository folder.

#### Once per PC

1. Install [Arduino CLI](https://arduino.github.io/arduino-cli/) (used so far: 1.4.1) and check that `arduino-cli version` works in a new terminal.
2. Install the ESP32 core (used so far: 3.3.7). It includes `esptool` and `mklittlefs`, and is a large download.

   ```powershell
   $esp32 = 'https://espressif.github.io/arduino-esp32/package_esp32_index.json'
   arduino-cli core update-index --additional-urls $esp32
   arduino-cli core install esp32:esp32@3.3.7 --additional-urls $esp32
   ```

3. Install the libraries (needed for the hub only):

   ```powershell
   arduino-cli lib update-index
   arduino-cli lib install "ESP Async WebServer" "Async TCP" "ArduinoJson"
   ```

4. If PowerShell refuses to run `build.ps1`, allow scripts for the current window: `Set-ExecutionPolicy -Scope Process Bypass`.

#### For each new board

0. Fit the **3 cm wire antenna** (4.1) before building the board into a buzzer, so it can be checked together with the first connection test.

1. Decide the role: **hub** (exactly one per set) or **node**. The role is only set by what is flashed.
2. Check `include/config.h`. All buzzers of a set must be built with the same settings. If you change one, reflash **all** of them.
3. Connect the board by a USB **data** cable and find its port: `arduino-cli board list`. If several boards are connected, run it before and after plugging in the new one.
4. If no port appears, hold BOOT while plugging in.
5. Build and flash, with the port found in step 3:

   ```powershell
   .\tools\build.ps1 node COM12    # a node
   .\tools\build.ps1 hub  COM11    # the hub: firmware, then the web files
   ```

   - For the hub, both uploads must succeed. Without the web files the pages do not work, and the hub reports `LittleFS mount failed` on the serial port.
   - Without a port, the script only compiles.
   - A buzzer with a 16 pixel NeoPixel ring (9.0) is built with `-Pixels 16`, **every time** it is flashed: `.\tools\build.ps1 node COM12 -Pixels 16`.
6. Press reset or plug the board in again, as it may still be in the bootloader.
7. Open the serial monitor and send `s`:

   ```powershell
   arduino-cli monitor -p COM12 -c baudrate=115200
   ```

   The port number can differ from the one used for flashing. The answer contains the board's MAC address; note it and label the board with role and MAC. Close the monitor (Ctrl+C) before flashing again.

#### Check

No pairing or configuration is needed: a node finds the hub by itself, and the hub identifies it by its MAC address.

- **New hub:** join the Wi-Fi `QuizHub` with a phone (password: `AP_PASSWORD` in `config.h`) and open `http://192.168.4.1/master`. Switch off the old hub first, as only one hub may be powered.
- **New node:** with the hub on, the onboard LED turns from blinking red to green (only with `USE_STATUS_LED`), and `s` shows the hub's MAC address and the signal strength.
- **Button:** press BOOT (with `USE_BOOT_BUTTON`) or connect `D1` (GPIO2) to GND. In `REGISTRATION`, the player must appear on `/master`.
- A replacement node does not take over the slot of the old one: press **New players** and register again.

#### Before building it into the PCB

- Flash and check the bare board on USB first.
- Check battery polarity and charge behaviour (section 5) before connecting a battery.
- With the voltage divider fitted, `BATTERY_MONITOR` can be set to `true`; for battery use, `USE_STATUS_LED` should be `false`. Both are in `config.h` and apply to all buzzers built from it.

### 12.3 Software architecture

**Idea in one paragraph.** The hub is the only arbiter (section 3). Every buzzer, hub included, runs one cooperative `loop()`: it reads the button, drains a queue of received radio packets, runs its logic and writes its LEDs. Nothing blocks. The hub also owns the game state and pushes it as JSON to the web pages; the pages only send commands. The hub tells a node what to show with **one command per change** (colour, pattern, duration); the node runs it itself and reports presses with timing measured on the node.

```
 browsers (/master, later /board)
     |  WebSocket /ws  (JSON: state out, commands in)
 +---+--------------------------------------------+        +--------------------------------+
 | HUB   src/hub/main.cpp                         |        | NODE   src/buzzer/main.cpp    |
 |  web.h        AP + web server task -> webQueue |        |  Button -> BUZZ (retry to ACK) |
 |  game.h       quiz, reaction game logic        | ESP-NOW|  HELLO / HEARTBEAT every 1-2 s |
 |  action.h     Buzzer Plus logic                |<------>|  LIGHT in  -> LightEngine      |
 |  nodes[]      table of known buzzers (by MAC)  |        |  LightEngine -> NeoPixel, LED  |
 |  LightEngine  runs the hub's own LED           |        |  SLEEP, battery, idle timer    |
 +---------------------+--------------------------+        +----------------+---------------+
                       +--------- include/: protocol.h, config.h, common.h -----+
```

**Files and what they may depend on**

| File | Responsibility | Depends on |
|---|---|---|
| `include/protocol.h` | message structs, message types, `PROTO_VERSION`, `isValidPacket()`, `LightCmd` | nothing (plain C++) |
| `include/config.h` | every tunable constant, pins, `NEO_PIXELS` | `Arduino.h`, `WiFi.h` |
| `include/common.h` | radio helpers and the receive queue, `Button`, battery, `Led`/`ledsShow()`, `LightEngine`, `deepSleep()`, serial commands | ESP32 SDK. Included by **exactly one** `.cpp` per build |
| `src/hub/game.h` | quiz and reaction game: registration, arbitration, scores, names, which colour each buzzer shows | `config.h`, `protocol.h` only: no radio, no web, so it can be tested on a PC |
| `src/hub/action.h` | Buzzer Plus: steps, levels, lives, results, which light each buzzer gets | same as `game.h` |
| `src/hub/web.h` | access point, HTTP server, WebSocket, command queue | ESPAsyncWebServer, ArduinoJson, LittleFS |
| `src/hub/main.cpp` | glue: node table, packet handling, sending lights, sleep, building the state JSON, executing commands | all of the above |
| `src/buzzer/main.cpp` | node: link to the hub, presses, heartbeat, runs lights, sleep | `common.h` |
| `data/*` | the web pages. `master.html` is the quizmaster page and holds the WebSocket client, `action.js` the Buzzer Plus part, `sounds.js` the Web Audio sounds | served from LittleFS |

**Runtime model (both roles)**
- Everything that changes game state runs in `loop()`. There is one loop, no locks.
- The ESP-NOW receive callback runs in the Wi-Fi task: it validates the packet and copies it into `rxQueue` (16 entries) with the receive time. `loop()` drains it with `radioReceive()`.
- The web server runs in its own task: `onWsEvent()` copies a command (max. 200 bytes of JSON) into `webQueue` (8 entries). `loop()` executes it in `gameCommand()`.
- `loop()` ends with `delay(1)`. No logic may wait: a state machine records when something started (`esp_timer_get_time()`, microseconds) and checks it on every pass.
- The hub measures all times on its own clock. A node never sends absolute times, only **ages** (press age) and **durations** (light on to press). There is no clock synchronisation.
- The web pages get the **full state** on every change (`stateJson()`), and a new browser gets it on connect.

**Identities**
- A buzzer is identified by its **MAC address**. The hub keeps a table `nodes[]` (8 entries). The **slot** of a node is its index + 1; slot 0 is the hub itself. The slot is used by Buzzer Plus.
- A **player** (quiz and reaction game) is a registered buzzer: player id 1 to 5 in the order of registration, with a name, score and colour. Players are kept in RAM (`Game.players[]`) and survive **New game**, not a restart.

**Data flows**
1. *A press in the quiz.* Node: `Button.pressed()` → `press()` → `startBuzz()` sends `BUZZ` with the press age, repeats every 10 ms until `BUZZ_ACK`. Hub: `handlePacket()` replies `BUZZ_ACK`, ignores duplicates, computes the press time on its own clock (receive time − press age − `AIR_TIME_US`) and calls `game.press()`. `game.update()` closes the 30 ms arbitration window; the state change sets `game.changed`; the end of `loop()` sends `stateJson()` to all browsers.
2. *A quizmaster command.* Browser → WebSocket → `webQueue` → `gameCommand()` → a method of `Game` or `ActionGame` (invalid commands are ignored there) → `changed` → state JSON out.
3. *A light.* Every pass, `sendLights()` asks `game.pixel()` or `action.light(slot)` what each buzzer should show. Only when that **changes** does it send a `LIGHT` command (colour, pattern, duration, flags), repeated until `LIGHT_ACK`. The node's `LightEngine` runs it: it ends a timed light after the duration, blinks, runs the circle of a ring, and for a Buzzer Plus light switches off at once on a press. The next `BUZZ` names the light (`litId`) and the time from light-on to press, measured on the node. The hub's own LED runs through the same `LightEngine` in `updateHubLight()`.
4. *Sleep.* Hub or node decides (command, idle timer, empty battery); the hub sends `SLEEP` to all nodes, waits for `SLEEP_ACK` (max. 1 s), tells the pages (event `sleep`), then everybody calls `deepSleep()`. Only the own button wakes a buzzer (5.1).

**Light patterns (`LightCmd`)**: *solid* (colour until the next command or the duration), *blink* (on/off every `BLINK_HALF_MS`), *run* (a ring runs one pixel once round in the duration; a single pixel is solid). A single pixel and a 16 pixel ring receive the same command; the build flag `NEO_PIXELS` only changes how `common.h` draws it (9.0).

**Protocol history:** v3 `STATE` message (colour only, repeated every 200 ms); v5 `LIGHT` message as above (v4 was an intermediate step that was never released). Hub and nodes must run the **same** version.

### 12.4 Build and flash flow

Everything is done from the repository folder in **Windows PowerShell**. The tools are `arduino-cli` and the helper script `tools/build.ps1`.

**One-time setup** (see 12.2 for the commands): Arduino CLI (used: 1.4.1), core `esp32:esp32` 3.3.7, libraries `ESP Async WebServer` (3.12.1), `Async TCP` (3.6.1) and `ArduinoJson` (7.4.3, the hub needs them), `Set-ExecutionPolicy -Scope Process Bypass` if scripts are blocked. The core brings `esptool` and `mklittlefs` along.

**Commands**

| Command | Effect |
|---|---|
| `.\tools\build.ps1 hub` | compile the hub firmware only (a quick check that the code builds) |
| `.\tools\build.ps1 node` | compile the node firmware only |
| `.\tools\build.ps1 hub COM12` | compile, flash the hub **and the web files** from `data/` |
| `.\tools\build.ps1 node COM19` | compile and flash a node with a single NeoPixel |
| `.\tools\build.ps1 node COM19 -Pixels 16` | the same for a buzzer with a 16 pixel ring (sets `NEO_PIXELS=16`) |

**What `build.ps1` does**
1. Arduino CLI wants a sketch folder, so it assembles one in `%TEMP%\quizbuzz\<role>`: it copies `include\*.h` and the role's folder (`src\hub` or `src\buzzer`) and adds an empty `<role>.ino`. The real code is in `main.cpp` (`setup()` and `loop()`).
2. It compiles with `--fqbn esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=default` (ESP32-S3, native USB serial, 4 MB flash). `-Pixels n` (n > 1) adds `--build-property compiler.cpp.extra_flags=-DNEO_PIXELS=n`.
3. With a port, it uploads the firmware (esptool, 921600 baud, then a hard reset).
4. Hub only: it builds a LittleFS image of `data/` with `mklittlefs` (size `0x160000`) and writes it with `esptool` to offset `0x290000`, the `spiffs` partition of the `default` partition scheme. A change in a web file is therefore deployed by flashing the hub again; there is no separate command.

**Flash order and rules**
- **Hub and all nodes must come from the same commit and protocol version** (`PROTO_VERSION`). After any change to `protocol.h`, or to a value in `config.h` that both sides use, **reflash every buzzer**. A mismatch looks like "node keeps searching for the hub, hub sees no node".
- Flash one board at a time. Before flashing, find the port with `arduino-cli board list` and **check the MAC** (below), so the right firmware goes on the right board. The ring buzzer must always be built with `-Pixels 16`; every other buzzer without.
- Flash from a **committed** tree and note the commit, so the set can be rebuilt (see 12.6).

**Find a board and its MAC** (the MAC is printed on flashing, and by `read-mac`):

```powershell
$esptool = (Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools\esptool_py\*\esptool.exe" | Select-Object -Last 1).FullName
arduino-cli board list                              # ports of the connected boards
& $esptool --chip esp32s3 --port COM19 read-mac     # MAC of the board on that port
```

**After flashing: check that it runs**
- The board may stay silent after the upload. Restart it with `& $esptool --chip esp32s3 --port COM19 --after watchdog-reset read-mac`, wait about 5 s, then open the serial port (115200 baud) and type `s`. `arduino-cli monitor -p COM19 -c baudrate=115200` works too.
- Expected: node `node <MAC>, hub <MAC>, <n> dBm, light off` and `battery <n> mV`; hub `hub <MAC>, channel 6, up <n> s`, then one line per node that is online. A node needs a few seconds (up to about 25 s after a restart) to find the hub.
- **Opening a serial port restarts the board**, and the hub restarts too when you open its port. Wait again before judging the connection.
- A board in deep sleep has no USB port at all. Press its button, or hold BOOT while plugging it in.

### 12.5 Rules and pitfalls (read before changing code)

**Protocol and radio**
- A new or changed message: edit `protocol.h`, add it to `msgLength()`, **bump `PROTO_VERSION`**, and make sure it fits the receive buffer: `RX_MAX_LEN` in `common.h` is the longest of `MsgStatus`, `MsgBuzz` and `MsgLight`. **Add a new longer message to that `maxOf()`.** Otherwise `onReceive()` silently drops every packet of that type (this broke Buzzer Plus once: nodes never received the light commands, so nothing was ever acknowledged). Then reflash all buzzers.
- Do not raise `WIFI_TX_POWER` without a burst test (`t` on a node) on **all** boards: 13 dBm made nodes lose the connection even when close (2026-12-20); full power did the same on 2026-12-17. 8.5 dBm is the tested value.
- Weak links exist: -85 to -98 dBm was seen at normal distance, before the 3 cm wire antenna was added (4.1). A board without that wire is the first suspect for a weak link. Check every new buzzer position with the burst test and keep metal and wires away from the antenna end (see the antenna notes in 6 and 12.6).
- ESP-NOW callbacks only enqueue. Never put game logic or `Serial` output in them.

**Code**
- Never block `loop()`: no long `delay()`, no waiting `while`. Serial output must not stall: TX timeout is 5 ms, never 0 (7).
- Keep `game.h` and `action.h` free of radio, web and hardware calls: that keeps them testable on a PC (`tools/hosttest`). Timers use `esp_timer_get_time()`, which the host test stubs.
- The hub measures times, nodes send ages and durations (section 8). Do not send absolute timestamps.
- A page-visible change goes through `stateJson()` in `hub/main.cpp`, and the matching rendering in `data/master.html` or `data/action.js`. Add the field on both sides, and keep commands under 200 bytes (`WEB_CMD_MAX`). Names are shown as text, never as HTML.
- A new setting that both hub and nodes use belongs in `config.h`: then every buzzer must be reflashed.
- `BATTERY_MONITOR = true` is the shipped setting. Flash a board **without** the voltage divider with it set to `false`, otherwise its floating `D0` may read a plausible voltage. Readings below `NO_BATTERY_MV` (2.5 V) are ignored; the node sleeps below `CRITICAL_BATTERY_MV` (3.3 V, 10 readings in a row).
- Per-board hardware differences are build flags, not runtime settings: today only `NEO_PIXELS`. `USE_BOOT_BUTTON` and `USE_STATUS_LED` are bench-test aids; switch them off for battery use.
- The LED helper `Led` rewrites the same value every 500 ms on purpose: a pixel can miss a write.

**Working on the PC**
- Several tools may edit the working tree at once (people and Claude sessions). Run `git status` and `git diff` before flashing or committing, and flash only from a committed tree.
- Windows: Git warns that LF will be replaced by CRLF. That is harmless.
- `.pio/` and `tools/hosttest/out/` are build output, not source.

### 12.6 State of the project and how to continue

**Branches and commits**
- `game-web-app` is the main line of development (`main` is the old M1 state). Experiments go on their own branch (for example `wip-2026-12-20`, the ring work, now merged).
- Commit and push only when asked. Commit messages describe what changed and what was tested.

**Test set (2026-12-21)**

| MAC | Role | Build | Notes |
|---|---|---|---|
| `1C:29:04:C7:9B:64` | hub | `build.ps1 hub` | divider fitted; port often COM12 |
| `1C:29:04:C6:CC:B4` | node | `-Pixels 16` | fully equipped: divider, NeoPixel switch, **16 pixel ring**; weakest link (about -98 dBm) |
| `1C:29:04:C8:2F:F0` | node | single pixel | its battery was down to about 3.6 V |
| `1C:29:04:C7:A2:18` | node | single pixel | its battery is suspected to be broken (check at the cell with USB unplugged) |
| `1C:29:04:C6:D5:A0` | node | – | bare board without divider; still has old firmware; build it with `BATTERY_MONITOR = false` |

COM numbers change when a board is replugged: identify boards by MAC (12.4).

**Done and tested on hardware:** discovery, heartbeat, `BUZZ` with ACK, quiz, reaction game, Buzzer Plus, registration and names, deep sleep (command, idle, empty battery), battery warning on `/master`, voltage divider (3.855 V against 3.83 V), the 16 pixel ring with one running pixel, `LIGHT` / `LIGHT_ACK` protocol 5.

**Open**
- `/board`: scoreboard and sounds on a laptop (milestone M4); the file `data/board.html` does not exist yet.
- M5: measure battery runtime and deep sleep current; test the enclosures and real distances.
- The host test (`tools/hosttest`) needs a C++ compiler on the PC.
- `platformio.ini` is untested (needs several GB of platform files).
- Hub idle sleep, and pressing buttons keeps all buzzers awake: not yet confirmed (14.2).
- Antenna: the 3 cm wire antenna (4.1) improves reception significantly. Still to do: write down which boards have it (add a column to the test set table), document the exact position of the wire, and measure the signal strength of the whole set with it. If it is not enough, a board with an antenna connector is the next option.
- The PCB has two headers named `H3` (14.1).

**After any change, check this before calling it done** (hub + at least 3 nodes, one of them the ring buzzer):
1. Every buzzer connects (the `s` command on a node, or the node list on `/master`).
2. Quiz: register, play to the winner. Reaction game: a few rounds. Buzzer Plus: a run with 3 or more buzzers, the circle runs on the ring and goes dark on a press.
3. **Sleep all** puts every buzzer to sleep; each wakes by its button and connects again.
4. Battery warning: a buzzer below 3.5 V appears at the top of `/master` (a bench supply on the battery input can fake this).
5. `.\tools\build.ps1 hub` and `.\tools\build.ps1 node -Pixels 16` still compile.

## 13. Acceptance criteria (v1)

1. With 2, 3 and 5 players, registration and a full game up to the winner work.
2. A press is shown and heard on the laptop within 200 ms.
3. Two presses about 10 ms apart are decided correctly, including hub against node (tested by triggering two inputs from one signal source).
4. In 200 presses at normal playing distance (up to 10 m), none is lost.
5. A node switched off and on again during a game returns within 10 s with its score.
6. Reloading or reconnecting a page shows the correct current state.
7. Hub and nodes run at least 6 h on one charge.
8. **Sleep all** puts every online device into deep sleep within 3 s.
9. After the idle time without a press or command, all devices sleep; a game with presses keeps them awake.
10. A sleeping device wakes by its button and is connected within 5 s (node with the hub already awake). The wake-up press does not count.
11. Names entered on `/master`, including umlauts, appear on `/board` within 1 s and survive **New game** and page reloads.

## 14. Milestones

| | Content |
|---|---|
| M1 | `protocol.h`; node ↔ hub discovery, heartbeat, `BUZZ` with ACK (serial output); communication checks with 3 bare boards (12.1) |
| M2 | Registration, state machine, arbitration, deep sleep and wake-up with internal pull-up; measure air time |
| M3 | Access point, WebSocket, `/master` including player names |
| M4 | `/board` with sounds |
| M5 | Batteries, enclosures, acceptance tests, current measurement (awake and deep sleep) |
| v2 | NeoPixel feedback via `LIGHT` (joined, armed, first, locked, low battery); switched NeoPixel supply; light sleep |

Access point, web server and ESP-NOW run together on one radio. Check in M3 that web traffic does not delay or lose presses.

### 14.1 M1 results (2026-12-11)

Test set, three bare SuperMini boards on channel 6:

| Role | MAC |
|---|---|
| Hub | `1C:29:04:C8:2F:F0` |
| Node 1 | `1C:29:04:C7:9B:64` |
| Node 2 | `1C:29:04:C7:A3:3C` |

| Check | Result |
|---|---|
| Discovery and heartbeat, both nodes at once | OK |
| Burst test, node 1 next to the hub, 200 presses | 0 lost, 17 needed a retry, round trip min 3.3 / avg 4.9 / max 59 ms |
| Burst test, node 2, 200 presses | 0 lost, 16 needed a retry, round trip min 3.1 / avg 4.6 / max 27 ms |
| Burst test, node 2, 100 presses, hub serial port not read (after the 5 ms fix) | 0 lost, 8 needed a retry, max 13 ms |
| Node 1 on its own power, away from the PC | connected; hub reads -70 to -86 dBm |
| Hub button (GPIO2 to GND), 5 touches | 5 presses, no bounce |

**Open**
- About 8 % of presses need a retry, even at close range. The cause and the direction (node → hub or ACK back) are unknown. Investigate **before the arbitration of M2**: a press delayed on its way to the hub would break the 5 ms fairness target (section 8). Ideas: time both directions, compare channels 1, 6 and 11.
- Typical air time for section 8 is not measured yet (round trips above include main-loop delays).
- Not tested: two nodes bursting at the same time, 200 presses at 10 m.
- Node 1 still runs the build without the 5 ms serial fix: reflash it.
- Onboard LED colours (12.1) not confirmed by eye.

**When the PCBs arrive**
- Check the battery pad polarity and charge behaviour of the SuperMini (section 5) before connecting a battery.
- Check the button on `D1`, the battery voltage reading on `D0`, and later wake-up from deep sleep.
- The schematic names two headers `H3` (BatSrc and BatEsp): renumber one in the next revision.

### 14.2 Open items (2026-12-18)

- [x] New firmware (with the 30 min idle timer) uploaded to all three buzzers: hub `1C:29:04:C7:9B:64`, nodes `1C:29:04:C8:2F:F0` and `1C:29:04:C7:A2:18`; both nodes connected to the hub.
- [x] 30 min idle timer worked on both nodes (2026-12-18).
- [ ] Confirm that the hub goes to sleep by the idle timer too, and that presses keep all buzzers awake.

The roles of the two boards are swapped compared with the M1 test set (14.1).

## 15. Confirmed details

1. **5 players** means one hub buzzer plus up to **4** nodes.
2. All buzzers use the ESP32-S3 SuperMini.
3. The hub buzzer is **battery powered** (USB also possible).
4. **Sounds** play on the quizmaster page until `/board` exists; then on the laptop (decide whether the phone stays on).
5. **Cancel** button in the game controls.
6. Build tool is **Arduino CLI** for now (see section 12); PlatformIO once there is disk space.
7. The idle time is **system-wide** (any buzzer or quizmaster command resets it), not per buzzer; default 30 min, configurable in the code.
8. Devices also sleep on **critically low battery** (below 3.3 V).

## 16. Future idea: wall charging station

Not planned in detail and not implemented.

A base that charges up to **8 buzzers wirelessly** and stores them on the wall.

- 8 Qi charging places in **2 rows of 4**, on a metal base plate.
- The buzzers get **magnets** that hold them on their charging place.
- The base mounts on a wall and needs only **one power cord**.
- 8 matches the largest set of [Buzzer Plus](FSD_BuzzerPlus.md).

To clarify before designing it:

| Topic | Why it matters |
|---|---|
| Metal plate and Qi | Metal between or close behind the coils heats up and disturbs charging. The plate probably needs a cut-out or a ferrite shield at every coil |
| Magnets and Qi | Magnets over a coil heat up too. Place them around the coil (ring arrangement), and check that they hold a buzzer on a vertical wall |
| Receiver in the buzzer | Each buzzer needs a Qi receiver coil and module feeding the board's charging input, and room for it in the enclosure |
| Power supply | 8 places at about 5 W need a supply of 40 W or more, with margin for losses |
| Heat and safety | Charging lithium cells unattended: protected cells, temperature test with all 8 places in use, fused supply |
| Behaviour on the base | Buzzers should be asleep while charging. Check that mounting them does not press the button |
