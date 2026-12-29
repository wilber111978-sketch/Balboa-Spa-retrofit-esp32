# V0.9 — changes from V0.8

V0.9 is the first release that edits the reviewed V0.6.2 controller (`SpaController.h`). V0.7 and V0.8 deliberately wrapped it unchanged. Every change below is additive or narrowly scoped, and the physical heater outputs remain locked (`HEATER_OUTPUTS_COMMISSIONED = false`) exactly as before.

Sources for the changes: the design review, the 60-scenario plant simulation, and the owner's decisions on 13 Nov 2026.

## Already in V0.8, so not redone

| Item | V0.8 implementation |
|---|---|
| Both sensors treated symmetrically | water = average of A/B; difference is `fabs(A−B)`; rise-rate check on **either** sensor plus rate difference. A swapped sensor pair is therefore already handled. |
| Over-temperature | 42 °C trip (either sensor, raw or filtered), latched |
| SSR-stuck detection | contactor on, SSR off, fast rise → `HEATER_SSR_SUSPECT` |
| Thermostat hysteresis | ready 1 °C / standby 3 °C, so no rapid switching |
| Temperature sampling | 30 min interval, 2 min run (heat-available modes only; V0.9 extends this) |
| Jets timeout | HIGH auto-off at 20 min, then 60 min after-use circulation |
| Filtration | daily 4 h LOW target, preferred 11–13 / 15–16, catch-up |
| Remote safety | high-level commands only, HTTP Basic auth, 250 ms rate limit, confirm on service / fault reset |
| Topside | GC9A01 + 4 buttons, debounce, stuck-button detection, shared safe command path |

## Added or changed in V0.9

| # | Behaviour | Detail | Key constants |
|---|---|---|---|
| 1 | **Onboard ADC option (default)** | No ADS1115 needed yet. Sensors on GPIO8/9 (ADC1), 32-sample averaged calibrated millivolts; open circuit ≥ 3.00 V. Build with `SPA_TEMP_ADC_ADS1115=1` once the module is fitted. | `SPA_TEMP_ADC_ADS1115`, `ONBOARD_ADC_SAMPLES` |
| 2 | Optional ratiometric 3.3 V reference | Rail measured on GPIO3 (onboard) or A2 (ADS1115); plausibility 3.15–3.45 V, otherwise 3.300 V | `RAIL_REF_FITTED=false` |
| 3 | Optional 24 V monitor (ADS1115 A3) | below 20 V → heater inhibited; re-armed after 5 s above 21 V | `SUPPLY_MON_FITTED=false` |
| 4 | **UV/ozone on either pump speed** | on 1 s after LOW **or** HIGH starts; off when stopped, during changeover, in faults | `UV_SETTLE_MS=1000` |
| 5 | **Manual LOW timeout** | 20 min, then normal schedule control resumes | `MANUAL_LOW_TIMEOUT_MS` |
| 6 | **Economy floor** | solar mode, outside the window: heats only below 34 °C, back to 35 °C (or the setpoint if lower). Also applies when time is unknown. | `ECONOMY_FLOOR_C=35` |
| 7 | **Water temperature = circulating reading** | a reading counts only after 60 s of circulation at either speed; UIs show the last such reading, its age once ≥ 5 min, and `--.-` before the first one | `WATER_SETTLE_MS` |
| 8 | **Polls in every mode** | 30 min after the last circulating reading (heat OFF included); ends as soon as a settled reading has been averaged | `SAMPLE_INTERVAL_MS` |
| 9 | **Priming** | after a genuine power-on: 4 min pump LOW, heater locked; jets usable; Temp ± ends it early; skipped after watchdog / OTA / software restarts | `PRIMING_MS` |
| 10 | **Freeze protection** | either sensor < 5 °C → LOW until every valid sensor ≥ 8 °C. Runs through non-flow faults. Both sensors invalid for 10 min → 15 min LOW per hour. | `FREEZE_*` |
| 11 | **2 s input lockout** | jets and light, separately; rejected presses are not queued; OFF and light-off are never blocked | `INPUT_LOCKOUT_MS=2000` |
| 12 | **Light** | 40 min auto-off; colour programs by power-interruption steps; switch-on from a known state (waits out the reset time); restores the last colour; `lightprog N`, API `program`, topside long-press Light (when on) = next colour | `LIGHT_*` |
| 13 | **No-flow retry** | first and second trip in 24 h: pump off, retry after 15 min with a 30 s HIGH purge (not counted as jets / after-use); third trip latches | `FLOW_*` |
| 14 | **Hot water from ambient/sun** | if the SSR has been off ≥ 10 min (or never on since boot): `waterHot` warning, heater inhibited, clears below 41 °C. Heater-caused over-temp still latches at 42 °C. | `AMBIENT_HOT_SSR_OFF_MS`, `WATER_HOT_CLEAR_C` |
| 15 | **Sensor agreement at rest** | after 2 min circulation with the SSR off ≥ 2 min: difference ≥ 0.5 °C for 60 s → heating inhibited; clears below 0.4 °C | `CAL_*` |
| 16 | **Sensor cap** | no new heat if either sensor ≥ 40 °C; heater off if either ≥ 41 °C | `HEATER_SENSOR_CAP_C` |
| 17 | **SSR proof window** | contactor closes 30 s before the SSR; an A/B difference rise ≥ 0.3 °C in that window → `HEATER_SSR_SUSPECT` (covers the with-flow case the V0.8 rate check could miss) | `SSR_PROOF_MS` |

Interfaces:
- **API `/api/state`:**
  - `temperature.water_c` is now the circulating reading.
  - Added `water_valid`, `water_age_s` and `probe_average_c`.
  - Added `light.program`, `program_count` and `auto_off_s`.
  - Added a `v09` block: priming, freeze, water_hot, sensor_mismatch, economy_floor, no_flow_retry and temp_adc.
- **API `/api/light`:** accepts `{"on":true,"program":N}`. Input lockout returns 409.
- **Topside:** shows the reading age, a priming countdown and "Checking temperature…"; Temp ± during priming ends it; long-press Light while on steps the colour.
- **Web app:** shows the reading age, the priming countdown and a hot-water note.

## Hardware decisions recorded (docs only)

- LOW contactor spare poles 1 and 2 in the CH1 coil feed and the CH3 SSR supply: heater only while LOW is in, never with HIGH.
- Manual-reset high-limit, 44 °C, with a status input proposed on GPIO16.
- Thermal fuse ~70–75 °C on the heater body.
- Light on 12 V AC through CH6.

See `HARDWARE_INTERFACE.md` and `MASTER_GPIO_MAP.md`.

## Tests

| Suite | Result |
|---|---|
| Original core + extended scenarios (`tests/run_all.py`) | 141 / 141 |
| New V0.9 scenarios (`tests/run_v09.py`, Demo + Main onboard-ADC) | 39 / 39 |
| Live API (`live-tests/run_live.py`, both builds, + 3 V0.9 cases) | 42 / 42 |
| Regression under live wrapper and topside wrapper | 141 / 141 each |
| Topside (`topside-tests/run.py`, both builds, + 4 V0.9 cases) | 50 / 50 |
| Web app unit tests (`npm test`) | 40 / 40 |

The runners now build the Main ADS1115 mock path with `-DSPA_TEMP_ADC_ADS1115=1`.

These existing tests were changed on purpose, because V0.9 changes the behaviour they check:

| Test | Old expectation | V0.9 expectation |
|---|---|---|
| `rapid-rise` | first trip latches | first trip retries (retry pending, not latched) |
| `raw-overtemp` (Main) | 43 °C with heater never on latches | ambient → `waterHot` warning; with heater on → still latches |
| `network-slow-body` (Main) | pump request OFF | priming ended first; still checks no command executes |
| topside `jets-heating` | LOW then HIGH instantly | 2 s between presses (lockout) |
| topside setup | — | resets `primingActive` like other controller state |

`verify_invariants.py` was rewritten for V0.9. It still pins the relay GPIOs, the scheduling constants and the heater locks. It also requires all 57 reviewed baseline scenarios to be present and passing, and requires the V0.9 scenarios to pass. `FROZEN_V09.json` / `verify_frozen.py` now pin the V0.9 sources; `FROZEN_V062.json` is kept for history.

## Revision 2 — firmware-in-the-loop simulation round

V0.9 was then tested the same way the earlier design was. The **real** `SpaController.h` (Main build, onboard-ADC path) was compiled against a physical spa model (`firmware/sim/`). The model covers:
- an 800 L tub, a 2 kW heater, and the M7 sensors following the Balboa table
- 2-speed pump flow and the contactors with the NC interlock
- the LOW spare-pole heater locks, the 44 °C high-limit feeding both 24 V heater branches, and the thermal fuse
- the 2-wire light and the 24 V supply
- power cuts as real reboots, with flash memory kept

The safety rules are checked every 100 ms. The harness uses `SPA_SIM_COMMISSIONED`, which refuses to compile for the ESP32, and follows the firmware's logical heater commands. The physical CH1/CH3 lock in shipping code is unchanged.

**Result:** 103 / 103 scenarios pass, including 60 randomised fuzz runs (random commands, button mashing, sensor glitches, flow dips and 24 V sags over 6 h each). Across every single-fault scenario, the simulation never saw:
- LOW and HIGH together
- the heater without LOW, or with HIGH
- the heater during priming
- UV running without the pump (except during 24 V sags, see below)

### Firmware fixes from this round

| Finding (simulation) | Fix |
|---|---|
| Thermostat stopped ~0.35 °C below setpoint (37.68 for 38): while heating, the average includes the heater outlet | While the SSR heats, water temperature = the **cooler** probe (the inlet, whichever way round the sensors are wired) |
| Frozen readings, open element, failed SSR/contactor/spare pole were **silent** (frozen readings heated the tub to 43 °C until the high-limit) | **No heat response**: SSR on 2 min with LOW flowing and outlet/inlet difference < 0.25 °C → `HEATER_CONTACTOR_FAULT` lockout (caught at 390 s; frozen case held at 30.2 °C) |
| A 1 s sensor dropout stopped the spa until a manual reset | Transient sensor faults **auto-clear** after 60 s healthy; 3 in 24 h latch |
| ADC noise false-tripped the V0.8 "rise with SSR off" check → SSR lockout | The rise must persist 3 s (a stuck SSR gives a sustained rise; noise does not). V0.9 SSR proof window also uses persistence. |

A 2 s persistence on the no-flow rate check was tried and **rejected**: flow loss shows as a brief rate split between the probes, and persistence let it go undetected (35–53 s dry). The no-flow check is unchanged.

### Known limits (documented, not firmware bugs)

- **Onboard ADC noise:** clean at 3 mV residual noise after averaging. At 6 mV, false no-flow trips lock out. Bench acceptance: log both sensors at a steady temperature for 10 min; the reading spread must stay within ±0.1 °C. Otherwise improve filtering or fit the ADS1115.
- **24 V sag in the onboard build:** UV/ozone stays on for the length of the sag while the pump contactors drop out. In the ADS1115 build, the A3 supply monitor sees the sag.
- **Light:** if the real reset time is longer than `LIGHT_RESET_OFF_MS`, or the light remembers its colour, the firmware's idea of the colour drifts. Measure on the bench.
- **Manual heat mode is not resumed after a restart** (V0.6.2 policy). Solar mode is resumed.
- **Hot weather:** water that reaches ~44 °C from sun/ambient trips the hardware high-limit (manual reset). The firmware warns from 42 °C and does not latch on its own.
- **Main has no heater-qualification procedure yet** (V0.8 "NOT implemented"). The simulator grants it from the high-limit input, as the demo does. It must be implemented before commissioning.
- **Not detectable without feedback contacts:** a welded safety contactor, a welded LOW contactor (jets HIGH silently unavailable).

### Updated test totals

| Suite | Result |
|---|---|
| Core + V0.9 scenarios | 183 / 183 (141 original + 42 V0.9) |
| Firmware-in-the-loop simulation (`firmware/sim/run_sim.py`) | 103 / 103 |
| Live API / regressions (both wrappers) / topside / web app | 42 / 141 / 50 / 40 — all pass |

## V0.9.2 (Nov 2026)

- **Wi-Fi firmware update.** With `SPA_OTA_PASSWORD` defined (sketchbook file `SpaOtaCredentials.h`, never committed), Service Mode → Settings → Firmware update opens a 10-minute ArduinoOTA window (host `fisher-spa`). Requires Arduino ESP32 core 3.3.12+ with app rollback, and the 16M (3MB APP/9.9MB FATFS) partition scheme (two 3 MB app slots). A new image must come up in Service Mode with healthy probes, watchdog and Wi-Fi within 60 s, or it rolls back.
- **Heater restart hold.** After every restart (power loss, 45 °C cut-off trip, OTA), heating stays held until acknowledged in the dashboard (`POST /api/heater-restart-ack`). The 45 °C manual-reset cut-off interrupts all 24 V including the ESP32, so a trip cannot be distinguished from a power cut.
- **Live M7 heater path, still locked.** `M7Qualification.h` and `M7HeaterCycle.h` implement 3-minute circulation, a 30 s contactor-only SSR proof, a timed pulse and a 90 s heater-off observation. CH1/CH3 can only be driven when the sketch defines `SPA_M7_COMMISSIONING_LIMITS` and `SPA_M7_INDEPENDENT_CUTOFF_VERIFIED 1` (compile error otherwise); normal thermostat heating needs `SPA_M7_NORMAL_HEATING_VERIFIED 1` as well. The shipped sketches define none of these, so both heater outputs stay physically off.
- **First supervised heater profile** `SPA_M7_FIRST_PROFILE` (in `M7Qualification.h`) for the 1500 W element: 18 s pulse (Balboa M-7 manual: 6.5–18 s by rating), 90 s observation, A/B baseline ≤ 1.0 °C after ≥ 2 min, rise 0.15–1.5 °C, A/B ≤ 1.2 °C during the cycle, recovery ≤ 0.3 °C held 20 s, 40 °C maximum. Enable it only in the local sketch, with `SPA_M7_INDEPENDENT_CUTOFF_VERIFIED 1`; it runs one qualification and does not continue heating unless `SPA_M7_NORMAL_HEATING_VERIFIED 1` is added after a good logged pass. Rise limits are to be confirmed from the first logged pulse.
- Simulator: `run_sim.py` also builds the live M7 path with this profile (scenarios L01–L07: good flow passes with an 18 s pulse; no flow, weak flow, shorted SSR and open element fault; jets HIGH never heats; with normal heating enabled it heats 34→38 °C).
- `SPA_RAIL_REF_FITTED` can now be set from the sketch (for the ADS1115 rail reference on A2).
- Dashboard: numbered light programs, 10-minute A/B probe log download, restart-hold acknowledgement, firmware-update window.
- Heater element corrected to 1500 W.
- Tests: host stub gains `ESP_RST_UNKNOWN`; `verify_invariants.py` checks the new heater gate; the plant simulator acknowledges the restart hold after each boot and new scenario P05 proves heating stays off until acknowledged.

## Google Home (optional, Matter) — Nov 2026

Off unless the sketch defines `SPA_MATTER 1` (Main build, ESP32 core 3.1+ Matter library). Exposes three Matter endpoints only:

| Google Home | Matter type | Controller action |
|---|---|---|
| Spa temperature | Temperature Sensor (read-only) | water temperature, every 10 s while valid |
| Spa light | On/Off Light | `light on` / `light off` |
| Spa wake up | On/Off Plug | `ready` (1 °C band for 2 h, within the heat mode) / leave Ready |

No setpoint, jets, heater, Service Mode, fault reset, restart-hold or firmware control. Matter callbacks only queue the request; the loop task applies it through `executeCommand()` with the dashboard's Service/fault/settings lockout and mirrors the real state back (a refused request snaps back; the Ready timeout shows as off). Host tests: `live-tests/matter.cpp` with a stand-in for the Matter library (9 cases, part of `run_live.py`).

Setup: add `#define SPA_MATTER 1` to `SpaMain_Live.ino`, keep the 16M (3MB APP/9.9MB FATFS) scheme and check Verify reports the sketch fits the 3 MB app slot (it is not yet known whether the full firmware plus Matter fits). Needs a Google hub on the home Wi-Fi (Nest Mini/Audio/Hub, Google TV Streamer), 2.4 GHz Wi-Fi with IPv6, and a Google Home Developer Console test device with VID 0xFFF1 / PID 0x8000. The pairing code is printed on Serial and recorded once in the dashboard event history (`MATTER_PAIRING`).

## Topside update (Nov 2026)

- Screen blackout: display panel and backlight turn off after `SPA_TOPSIDE_SCREEN_TIMEOUT_MS` (default 1 hour) without a button press. The waking press only wakes the screen. Fault and Service wake it and keep it lit.
- `SPA_TOPSIDE_ROTATION` selects the display rotation (set to 3 for the fitted panel).
- `SPA_TOPSIDE_BACKLIGHT_VERIFIED` set to 1 after inspecting the fitted module (onboard Q2 enable transistor).
- Hardware decisions recorded in `TOPSIDE_V08_HARDWARE.md` (12-pin topside cable), `M7_SENSOR_INTERFACE.md` (sensor front end) and `HARDWARE_INTERFACE.md` §4.4–4.5 (tube-mounted high-limit and thermal fuse).
- Enclosure print files in `stl/`.
- Blackout logic host-tested only; not compiled for ESP32 or run on hardware.

## Not verified here

- **ESP32 compile.** The toolchain download servers were not reachable from the build environment. Run `firmware/build.sh` and `firmware/build-live.sh` locally before flashing.
- **Hardware.** Relay polarity and boot behaviour, onboard-ADC accuracy against a thermometer, light step and reset timing, high-limit and thermal-fuse behaviour, and contactor heater locks. Follow the commissioning order in `HARDWARE_INTERFACE.md` §10.

## Planned for later versions

- Wi-Fi provisioning, setup screen and web token (`PROVISIONING_AND_UPDATES.md`)
- OTA updates via the app
- DS3231 RTC
- Matter
- Install self-test with light colour decode (`COMMISSIONING_SELF_TEST.md`)
- Local-only reset of latched faults via a topside button combination
- Light program names and persistence of the last colour across power loss

## V0.9.3 — live commissioning, 26–28 Nov 2026

Changes made from the first supervised heater runs, the first Wi-Fi updates and the first Google Home pairing.

| Area | Change | Why |
|---|---|---|
| Heater test (M7 qualification) | Pulse 18 s → **45 s**; baseline = mean of the last 10 s of circulation; recovery creep 0.10 → 0.15 °C | Spa is ~400 L with a 1.5 kW element and high LOW-speed flow. With an averaged baseline an 18 s pulse rose only 0.09–0.19 °C. The 45 s pulse gave 0.27 °C live. |
| No-heat-response check (fault 14) | Was: \|A−B\| ≥ 0.25 °C after 2 min. Now: 15 s-smoothed signed A−B must shift ≥ 0.08 °C from the pre-heat reference within 3 min (skipped if re-energised within 3 min). Backup: the cooler probe must rise ≥ 0.15 °C per 45 min of heater-on time. | A working heater only moves A−B by 0.10–0.20 °C here; the old check faulted on every normal heating run. Replay of the live run: shift seen 30 s after SSR on. 1 h of live heating with no fault (20.8 → 23.9 °C). |
| Wi-Fi update | Hold released when the 10 min window ends (and cleared by the loop if a window overruns); 409 now names the failing check and logs `OTA_REFUSED`; ArduinoOTA keeps off mDNS in Matter builds | Window expiry left uploads and Service exit blocked; a closing window crashed the Matter build. Upload with `espota.exe -i <spa IP> -p 3232 -P 52000 -a <password> -f <bin>` and a Windows firewall rule for TCP 52000. |
| Google Home (Matter) | Station IPv6 enabled; BLE commissioning off (pair on the network); names set; fresh probe read after `Matter.begin()` | "Can't reach device" on first pairing; Espressif warns BLE commissioning conflicts with sketch-held Wi-Fi credentials. |
| Dashboard | Plain names for faults 14 (Heater not heating) and 15 (Unexpected heat with heater off) | Showed as generic controller fault. |
| Late probe readings | A reading older than 2 s turns the heater off at once (pump keeps running) but is no longer a fault; only a loss over **10 s** latches SENSOR_STALE. After the heater test has passed, a late/invalid reading pauses the SSR and heating resumes when readings return; during the test it restarts the test (2 retries per heating call, then fault). History now records which check tripped (M7 phase + reason, inhibit cause, or rate values) and RAPID_TEMP_RISE has its own label. | A 3 s loop stall latched the spa off (sim L10/L11 fail on the old code). Owner: one missed report is not worth a shutdown. The heater is still never on with a reading older than 2 s; the 5 s task watchdog covers longer stalls. |
| Topside | Recovery controls: **Up+Down 3 s** acknowledge restart; **Light+Down 5 s, then Light** reset fault; **Jets+Light 5 s, then Jets** exit Service Mode; **Jets 5 s** emergency stop. Countdown/confirm prompts; any other key cancels; confirmation expires after 10 s. | Recovery was web-only. Same controller checks as the dashboard. |

Known follow-ups: Settings/Diagnostics still show static "Matter not integrated" and do not reflect pairing; set a fixed DHCP address for the controller.

## V0.9.4 — light colours (28 Nov 2026)

The 7 light programmes were identified at the tub (programme 1 first after a 10 s reset):
1 Red, 2 Green, 3 Blue, 4 Yellow, 5 Purple, 6 Aqua, 7 White. They are recorded once in
`LIGHT_COLOURS` (`SpaController.h`) and used everywhere:

- **Dashboard:** the "Light programs" card is now "Light colour", with a swatch and name per
  programme and the current colour in the heading. `/api/state` adds `light.programs[]`
  (`name`, `colour`). The Matter status shown in the header, Diagnostics and Settings is now real
  (`network.matter_enabled`, `network.matter_paired`) instead of a fixed "Not integrated".
- **Topside:** a long Light press shows "Light: Green" etc. Version 0.9.4-topside / gc9a01-ui-6.
- **Google Home (SPA_MATTER 1):** the light is now a Matter **Color Light**. A requested colour
  selects the nearest programme by hue (saturation below 64 → White) and the colour wheel snaps
  to the real colour. On + colour in one request starts directly on that colour; a colour while
  on waits out the 2 s input lockout instead of being refused; a colour while off is remembered
  for the next switch-on. Brightness is not adjustable (ignored). Service Mode, faults and
  settings lockout refuse colour changes as before.
- **Re-pair required:** the light endpoint changed device type, so remove the spa in Google Home,
  restart the spa, and pair again (code 3497 011 2332).

Tests: 8 new Matter cases (colour map, on+colour, while on, in lockout, snap, dashboard echo,
while off, Service lockout) and the topside colour-name check. Baseline 183, simulator 115,
live 60, topside suite, regressions, invariants and web tests all pass.

**Restart button (V0.9.4b):** Settings has a *Restart controller* card (live controller only,
advertised by `capabilities.restart`). `POST /api/restart {"confirm":true}` replies first, records
RESTART_REQUESTED in History, then reboots 1.5 s later. A software reset keeps Service Mode, skips
priming and re-arms the heater restart hold, so heating still needs acknowledging afterwards.
Needed after Google Home pairing changes (the spa only opens its pairing window at boot).

**Heating aim and Manual mode (V0.9.4c):** `/api/state` adds `heater.aim` (`economy`,
`economy_no_clock`, `window`, `manual`, `off`), `heater.aim_c` and `heater.aim_until`, so the
dashboard says what the heater is aiming for now, e.g. "Economy: holding 35.0°C until 11:00, then
38.0°C". This mirrors the thermostat: Solar Priority holds the 35 °C economy floor outside the window.
`POST /api/mode` now accepts `MANUAL` (firmware `heatmode manual`, target held all day; every heater
safety check still applies). Capabilities list `MANUAL`, and the dashboard shows the third button only
when the controller advertises it. The state value for heatMode 2 is now `MANUAL` (was `MANUAL_LEGACY`).

**Event date and time (V0.9.4d):** events still record uptime, but once the controller clock is
set by NTP (Sydney time zone) `/api/faults` gives every event from this boot an ISO UTC `timestamp`,
worked back from its uptime, so events logged before the sync get real times too. Before the first
sync `timestamp` stays null and the dashboard shows "1h 2m after start-up · clock not set yet" (never a
made-up date). `/api/state` adds `controller.clock`, shown as *Clock* in Diagnostics. The boot time is fixed at the first valid clock reading (`liveBootEpochMs`), so logged times never move between refreshes. Events are
still kept in RAM (last 8) and are cleared by a restart.

**Solar only mode and Wake (V0.9.4e):** heatMode 3 / `SOLAR_ONLY` heats and filters only inside the
solar window. Outside it there is no economy floor and no temperature-poll pump runs, so the pump and
heater stay off overnight. Freeze protection (pump LOW below 5 °C) and the short heater run-on still
apply. A new `wake` command (dashboard *Wake up* button, `POST /api/wake {"on":true}`, Google Home
*Wake* switch) means Ready plus heat to the setpoint now, in either solar mode. It stays active while
heating up, then for READY_TIMEOUT_MS (2 h) after the last interaction. The legacy `ready` command is
unchanged. `heater.aim` adds `sleep` and `wake`; `heater.wake` reports the flag.
Week simulations (Y01–Y05), Solar only vs Solar Priority: mild week, 0 vs 0 kWh overnight grid
heating, pump overnight 4 min vs 4.6 h, heater 3.8 h vs 5.6 h. Winter week, 0 vs 4.9 kWh overnight
grid heating, heater 10.9 h vs 13.6 h; both reached target 7/7 days.
**Downgrade note:** firmware before V0.9.4 rejects a saved mode 3. Switch to Solar Priority before
flashing older firmware.

**Solar window top-up (V0.9.4f):** inside the solar window, both solar modes use the 1 °C Ready band
instead of the 3 °C standby band (`solarWindowTopUp()`), so the tub reaches the setpoint on mild days
instead of idling at 35–37 °C. Outside the window nothing changes. Mild-week sims: days at target
4/7 → 7/7 (Solar Priority) and 5/7 → 7/7 (Solar only); heater time +0.7 h/week, all of it in the window.

**Topside Light button (V0.9.4g):** found on the first fitted panel: taps only toggled the lamp, and
quick presses hit the 2 s input lockout. It now works like the OEM panel. Tap when off: on. Tap when on:
next colour, named on screen at once. Hold (800 ms) when on: off. Hold when off: information screen.
Colour taps are queued (`topsideLightPending`) and applied once the lamp has finished stepping and the
2 s lockout has passed, so rapid taps are never refused. Service, faults and settings lockout drop a
queued colour.

**Wake with a blocked heater (V0.9.4h):** found in use on 3 Dec 2026. A Google Home wake left the
pump running all day with the water at 29 °C, because a wake was extended while the thermostat wanted
heat, even when the heater itself was blocked (most likely by the heater restart hold). A wake now only
extends while the heater SSR has actually run in the last 15 min (`WAKE_HEATER_GRACE_MS`). Otherwise it
ends 2 h after the last interaction like a normal Ready. Sim Y06 covers it.

**Auto-resume after a power cut (V0.9.4i):** like the OEM controller (boot, test, heat). Setting
*Power cut recovery → Auto-resume heating after a power cut* (NVS key `autores`, default on;
`POST /api/auto-resume {"enabled":bool}`). At least 60 s after boot and after priming, the restart hold
is cleared automatically only if all of these hold:
- the reset was power-on or a deliberate software restart/OTA;
- no fault, and Service Mode off (an upload leaves Service Mode on, so the decision waits until it is exited; fixed 3 Dec after the first real upload held);
- both probes read normally and agree within 1.5 °C;
- the heater tube read below 40 °C at power-up (a recent 45 °C cut-out trip leaves it hot);
- fewer than 2 automatic resumes without 24 h of clean running (NVS `arstreak`);
- the existing manual-ack safety checks pass.
The normal M7 heater qualification still runs before any heating. Any failed check leaves the hold for a
manual acknowledgement and records HEATER_AUTO_RESUME_HELD with the reason. `heater.auto_resume_note`
reports the last decision. Tests: live `auto-resume` (resume, hot tube, watchdog, streak, priming,
24 h reset, switch off) and a web card test.

**No-flow check ignores probe noise (V0.9.4j):** found in use on 4 Dec 2026, 21:27: a RAPID_TEMP_RISE
("dr") trip at target with full flow and both probes at 37.8-37.9 °C. The no-flow check compared rates
between single 500 ms samples, so one noisy reading (about 0.6 °C raw, 0.12 °C after the filter)
looked like 0.25 °C/s and tripped it. Each probe now keeps a 2 s sliding window (32 slots, stored at
most every 100 ms) and the check uses the slope across it, with its own limits:
`FLOW_WINDOW_DIFFERENCE_C_SEC` 0.15 °C/s between probes, `FLOW_WINDOW_SINGLE_RISE_C_SEC` 0.25 °C/s on
either. A one-sample flicker moves a 2 s slope by only about a fifth as much; a dry heater body still
climbs 0.2-0.3 °C/s. The fault detail now reads "Rate check (2 s): A x B y C/s". The SSR-suspect
check is unchanged (it already needs 3 s of persistence). Simulation: F02 (flow lost) trips 3 s after
flow stops (was 4 s), F01/F03/F04 trip as before with less dry running, and new Y07 (five 0.6-0.8 °C
probe flickers while heating) passes; the old code fails Y07.

**Heater test "did not settle" (V0.9.4k):** found in use on 5 Dec 2026, 10:05: the first heater test of
the day locked out with "M7 heater test: did not settle after pulse" (dr). A supervised rerun at 10:44
passed (pulse rise 0.27 C, probes back within ~10 s) but probe wobble alone used 0.11 C of the 0.15 C
"no further climb in the last 20 s" allowance. Replaying that real trace with extra wobble: the old
check failed 8 % of tests at +0.03 C and 33 % at +0.04 C. Changes:
- the settle check uses ~5 s smoothed readings (the 10 s averaged baseline already did); same trace:
  0 % at +0.03 C, 1-2 % at +0.04-0.05 C. Lingering heat (+0.35 C) and real creep (0.006 C/s) still fail;
- "did not settle" gets one fresh test per heating call (heater already off; the retest starts with
  3 min of circulation; event log "retesting once"). A second failure still locks out (sim L12, L13);
- History and the fault card now show the recorded reason (it was captured but hidden): API field
  `detail`, live test `fault-detail`.

**Heater test "no heat response" (V0.9.4l):** found in use on 14 Dec 2026: the morning heater test
tripped "no heat response" at 10:05 and again at 10:56; a third try passed and heated normally
(running gap across the heater ~0.19 C, as at commissioning). Recorded data: a healthy 45 s pulse
averaged +0.06 to +0.18 C on the outlet probe, while settled no-heat wobble averages up to +0.08 C,
so a single-peak 0.15 C limit could not always tell heat from wobble. Changes:
- pulse 45 s -> 75 s (the outlet keeps warming through the pulse); no-flow is still cut by the cycle
  within ~5 s (sim L02/L03 unchanged: 5.1 s / 11.1 s heater on);
- the test also passes on an AVERAGE rise >= 0.10 C (pulse start +10 s to pulse end +8 s);
  replayed real pulses: 5 Dec +0.20 C, 14 Dec (45 s) +0.09 C;
- "no heat response" gets the same single retest as "did not settle" (sim L14); a dead element
  still locks out after the retest (L06);
- the fault reason shows the measured average rise, the event log shows peak and average on a
  retest, and the fault card lists causes that match the actual reason (web test).
The external ADC (already supported, disabled until fitted) remains the real cure for probe wobble;
fit it only if these trips continue.

**Probe disagreement ignores still water (V0.9.4m):** found in use on 25 Dec 2026, 07:50 (17 C and
raining): "Heater sensors disagree" (Sn) tripped with probes at 22.2 / 25.9 C and blocked the day's
heating until reset. With the pump off each probe only sees the still water in its own pipe, and on
a cold morning they drift apart. The 2.5 C / 10 s disagreement fault now only counts after 2 min of
continuous circulation (`TEMP_DIFF_CIRCULATION_MS`); a gross split of 8 C or more (failed or
detached probe) still trips at any time (`TEMP_DIFF_GROSS_C`). The heater cannot run without flow,
and the 1.5 C heater inhibit is unchanged. Sim Y08 (3.7 C still-water split, then heating) passes
and fails on the old code; Y09 (split persists with flow) still faults ~2 min after the pump starts;
baseline `disagreement` updated; freeze one-probe test (26 C split) still faults at once.

**A/B difference check needs five readings (V0.9.4n):** found in use on 26 Dec 2026, 11:41 (cold,
wet day): "M7 while heating: A/B difference too large" locked out with A 25.0 / B 26.2 C. The check
tripped on the first reading over 1.2 C. It now needs the split continuously for 2.5 s (five 500 ms
readings in a row; `m7::excessDifferenceHoldMs`), so an air bubble or bad read cannot lock the spa
out. Sim L15 (1 s probe glitch while heating) passes and fails on the old code; L16 (sustained
~1.35 C split) still trips ~6 s after it starts; no-flow cut times unchanged (L02 5.1 s, L03 11.1 s).
Note: on both 25 and 26 Dec probe A (heater outlet) read LOW on a cold day, which heating cannot
cause - check probe A's clamp, contact and insulation when the panel is next off.

**Purge vs jets timeout, and falling probes in the no-flow check (V0.9.4o):** found in use on 27 Dec
2026 (cool morning):
- the no-flow check tripped on "Rate check (2 s): A -0.11 B 0.13 C/s". A falling probe is never
  evidence of heat, so each probe's 2 s rate now counts as 0 when falling before the difference is
  taken (moving water of mixed temperature no longer reads as 0.24 C/s). Sim Y10 passes and fails on
  the old code; real no-flow unchanged (F02 trips 3 s after flow stops, F04 at 275 s);
- during the 30 s HIGH purge before the retry, the 20 min jets auto-timeout saw HIGH with a stale
  start time and requested OFF; the purge requested HIGH again in the same pass, every 250 ms. The
  relays stayed on (both requests land before the relays update), but the log filled with ~360
  lines and pushed out the earlier history. The jets timeout now ignores a purge. Baseline
  `flow-retry-late` (purge >20 min after start-up) passes and fails on the old code.

**Planned restarts don't use the auto-resume allowance (V0.9.4p):** found in use on 27 Dec 2026: after
three firmware uploads in two days the heater stayed in restart hold ("2 automatic resumes already
without a clean day"), and the streak could not clear because it needs 24 h of uptime. A firmware
upload (ArduinoOTA onEnd) or the dashboard Restart button now marks the next boot as planned (NVS
"arplan", read once). A planned restart still sets the hold and runs every check (fault, Service
Mode, hot tube, probe split, safety checks) but neither needs nor uses one of the two automatic
resumes; the note reads "Resumed after a planned restart". Acknowledging the hold by hand resets
the allowance. Live test `auto-resume` extended. Also restored `internal_code` in fault JSON, which
a V0.9.4k comment had swallowed (nothing read it).

**Home says when the spa won't heat (V0.9.4q):** found in use on 27 Dec 2026: the heater sat in
restart hold for hours with nothing on the Home page (no fault, so no banner; the restart card is on
another page). New banners, shown on every page including Home, when heating is blocked without an
active fault: "heater on hold after a restart" (with the reason from auto-resume and an Acknowledge
button), "no-flow check tripped" (retries by itself) and "temperature probes disagree". Hidden when
offline, in Service Mode (own banner) or with an active fault (own banner). Web test added.

**Diagnostics for "heat with SSR off" and heating calls (V0.9.4r, logging only):** found in use on
27 Dec 2026, 15:01: fault 15 "M7: heat with SSR off" with A 27.6 / B 27.1 C. SSR LED off and no
heater current afterwards. Not explained: every heating call restarts with 3 min of circulation, so
it was not residual heat; in 407 recorded 30 s windows (pump LOW, heater off) the A/B gap never grew
more than 0.15 C, yet the proof needs 0.3 C. Also noted: a real heater start grows the gap only
0.0-0.2 C in 30 s, so the 0.3 C single-reading proof may not catch a stuck SSR on this hardware -
to be re-set from logged data. This version changes no behaviour; it records:
- the fault reason "M7: heat with SSR off (gap x->y C)", and an event-log line with which proof
  (end of circulation / contactor settle), the gap at start and at trip, A and B, and seconds
  since the SSR was last on;
- "HEAT CALL ON/OFF" lines with the reason (target reached, schedule, restart hold, fault, pump,
  A/B split, ...) and water, target, A and B.
Sim L04 checks the reason and both log lines.

**"Heat with SSR off" proof uses sets of readings (V0.9.4s):** follows the 27 Dec 15:01 lockout. The
M7 proof (contactor closed, SSR off; end of circulation and contactor settle after the pass) compared
one reading of the A/B gap with one starting reading and tripped on a 0.3 C rise. It now reads the
gap every 2 s, averages the first 5 readings (10 s) as the baseline, and trips only when 5 readings in
a row (10 s) are >= 0.15 C above it, within a 60 s window (`M7_SSR_PROOF_MS`, `M7_SSR_PROOF_RISE_C`;
the Main-build SSR proof keeps its own 30 s / 0.3 C with persistence). Limits from the recordings:
averaged wobble with the heater off <= 0.11 C; a heater actually on raises the gap 0.15-0.25 C within
a minute, which the old 0.3 C single-reading test might never have caught. Heating now starts 30 s
later after the test. Sim: L19 (1 s probe glitch during both proofs) passes and fails on the old code;
L04 (shorted SSR) still caught at 377 s, heater on 18.9 s, heater body 34.5 C; C01 unchanged.

**Clock read no longer fails at random (V0.9.4t):** found in use on 27 Dec 2026 with the new logging:
"HEAT CALL OFF: other interlock" then "HEAT CALL ON" 250 ms later, every 2-10 min. Each blip
restarted the ~6 min heater test, so the spa rarely got to heat. Cause: `getLocalTime(&t, 0)` on
ESP32 returns false whenever millis() ticks over inside the call (its wait loop runs zero times), so
the solar schedule briefly saw "no clock" - and by the time the log asked why, the clock read fine.
`spaClock()` and `liveClockValid()` now read the RTC directly (`spaLocalTime()`: time() + localtime_r,
valid once SNTP has set it). The invariants check now fails any `getLocalTime(..., 0)` in the
libraries. This likely also explains the heating restart before the 27 Dec 15:01 proof trip.

**Topside: larger text with rotating lines (V0.9.4u, gc9a01-ui-7):** requested on 27 Dec 2026 - all
text except the temperature used the 8 px font (~1 mm on the 1.28" panel). New layout: short heading
at 2x (16 px), temperature at 5x (40 px), two fixed lines at 2x (target / heating status, or fault
ID / HEAT INHIBITED), and two rotating lines at 2x that page every 3 s (`PageMs`) through pump and
Wi-Fi, mode, priming, reading age, restart hold, fault description and reset hints, with page dots.
A recovery prompt or button feedback replaces the rotating lines while showing; "NO WI-FI" replaces
the heading when offline so it is never hidden. Text is clipped to the circle per row. Topside tests
updated (`viewHas`); host renders in topside-logs/screens (9 screens incl. second pages).

**Probe reads: median of 3 and trimmed ADC average (V0.9.4v):** 27 Dec 2026 18:43, first heater
test after uploading V0.9.4u: dr (RAPID_TEMP_RISE) tripped 50 s into the pulse, "A 0.17 B -0.03 C/s".
The CSV shows probe A read one low value then, 3 s later, one high value; both probes throw such
single-read spikes (1-2.5 C raw, ~25 in 10 min, heater on or off) from the onboard ADC. Fixes:
(1) each probe's raw temperature passes a median of the last 3 reads before the EMA, so a single bad
read is discarded (a real change is followed one read, 0.5 s, later); (2) the 32 onboard ADC samples
per read are sorted and the middle half averaged. The dr check itself is unchanged and still trips
at once: a 3 s hold was tried and made sim F02/F04 (real flow loss) miss the trip. Sim Y11 replays
the 27 Dec dip-then-spike (fails on V0.9.4u, passes now); baseline main-ema feeds the step twice.

**Wake heats to the setpoint; 0.5 C band while in use; IDLE not LOCKED (V0.9.4w):** 29 Dec 2026 the
spa was woken at 37.7 C with a 38.5 C setpoint and stood by, because Ready restarted heat only at
1 C below the setpoint. Now: a wake heats whenever the water is below the setpoint (0.1 C allowance
for probe wobble) until the setpoint is first reached; while in use (Ready) the restart band is
0.5 C (was 1.0); the solar-window top-up keeps 1.0 C and standby 3.0 C (`heatBandC()`). The API adds
heater.call, heater.band_c, heater.wake_topup and m7.phase. Home: the Heater tile reads LOCKED only
for Service Mode, a fault or the restart hold, otherwise ON / TESTING / IDLE; the M7 tile reads
IDLE / TESTING / OK / FAULT; "Standing by" says the restart temperature. Topside shows "Heater
check" while the test runs. Sim L20 (fails on V0.9.4v), web test added.

Router note from commissioning: the RT-AC88U's 2.4 GHz *Group Key Rotation Interval* (3600 s)
silently stopped multicast/mDNS reaching clients, which blocked Matter discovery. Set it to 0.
