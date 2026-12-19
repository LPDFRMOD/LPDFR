<p align="center">
  <img src="docs/banner.svg" alt="LPDFR: Leonida Police Department First Response" width="100%">
</p>

<p align="center">
  <a href="https://github.com/LPDFRMOD/LPDFR/releases/latest"><b>Download</b></a> ·
  <a href="#install">Install</a> ·
  <a href="#why-lpdfr">Why LPDFR</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#a-shift">Playing</a> ·
  <a href="#planned-updates">Roadmap</a>
</p>

<p align="center">
  <img src="https://visitor-badge.laobi.icu/badge?page_id=LPDFRMOD.LPDFR&left_text=visitors" alt="Visitors">
</p>

**LPDFR** is a police mod for **GTA VI story mode**, in the spirit of LSPDFR. Go on duty with the
Vice City Police Department and take calls from dispatch. Pull cars over and run people and plates.
Chase suspects who run, cuff them and hand them to a transport unit. Call in backup, SWAT, air
support or EMS when it goes wrong. It plays fully with a controller or with keyboard and mouse.

> [!NOTE]
> LPDFR is a ViceHook plugin (`LPDFR.asi`) for game build **Xbox Series 1.0.2.1** on a PC port
> (VODKA / larp). It is an **early test build**: see [Known issues](#known-issues).

---

## Install

1. Install **ViceHook** into your port's mods folder (VODKA: the folder that holds `ViceHook.dll`).
2. Download `LPDFR.asi` from the [latest release](https://github.com/LPDFRMOD/LPDFR/releases/latest)
   and put it in that same folder.
3. Remove or disable `VCPDFR.asi` if you have it: both are police mods and would fight over the world.
4. Start the game and load story mode. LPDFR starts on its own and shows its menu key.

LPDFR keeps its files in `mods\lpdfr\`:

| File | What it holds |
| --- | --- |
| `lpdfr.ini` | Settings, key bindings, saved police cars, career stats |
| `callouts.ini` | The calls dispatch can send (made on first run; edit freely) |
| `lpdfr.log` | What happened, for bug reports |

Career stats from VCPDFR are carried over the first time.

---

## Why LPDFR

LPDFR started as a fork of [VCPDFR](#credits) and keeps its foundations: duty, uniforms, the armory,
callouts, stops, arrests and backup. On top of that it rebuilds the parts you touch most. This
comparison is with VCPDFR as published.

| | VCPDFR | LPDFR |
| --- | --- | --- |
| **Starting up** | Type `vcpdfr` in the console after every launch and reload | Starts with the game (optional) |
| **Going on duty** | Hamlet PD locker room only | From the menu anywhere: pick a VCPD uniform, you're taken to the VCPD station |
| **Controller** | RB + D-pad (RB is also the game's cover button) | LT chords that don't fight the game, plus a hold-LT command panel |
| **Key bindings** | Fixed | Every action can be rebound, in game, on both pad and keyboard |
| **Callouts** | 5 kinds, near you | 35 calls with twists mid-call, callout packs and an API for other mods, set at a distance with a waypoint |
| **Traffic stops** | Car stops where it is | Driver signals and pulls over somewhere safe, then drives off when released |
| **Checks** | ID | ID, plate and registration, breathalyzer, car search, situational questions |
| **Who someone is** | Name shown at once | Unknown until you check their ID |
| **Tickets** | Citation | Citation with the actual violations |
| **Pursuits** | Aim to make them give up | Foot and vehicle pursuits with a live blip and units joining the chase |
| **Custody** | Suspect follows you | Cuff, drag by the arm, follow, stay, put in or take out of any car |
| **Transport** | Book at the station | Transport unit drives in Code 3, loads the suspect and leaves |
| **Backup** | Nearby officers join you | Requested units: patrol (Code 2 or Code 3), SWAT, air and EMS, with lights and siren |
| **EMS** | None | Treats the wounded and can revive the dead |
| **Towing** | None | A tow truck hooks up the vehicle you point out and takes it away |
| **Radio** | None | Dispatcher voice over a radio filter, radio chatter, people who talk back |
| **Dying on duty** | Not handled | Back at the station, re-issued your weapons |
| **Police cars** | Generic | Copies the real VCPD cars you drive (paint, decals, lights) |

---

## Controls

<p align="center">
  <img src="docs/controls.svg" alt="Hold LT and press a D-pad direction or A; on keyboard M, Y, B, T and E" width="90%">
</p>

| Action | Keyboard | Controller |
| --- | --- | --- |
| Police menu | **M** | **LT + D-pad right** |
| Interact: talk to the person you face or aim at | **Y** | **LT + D-pad up** |
| Pull over the car in front, or open the traffic stop | **B** | **LT + D-pad left** |
| Radio: respond, backup, pursuit units, transport | **T** | **LT + D-pad down** |
| Prompts in the world (locker room, motor pool) | **E** | **LT + A** |
| Push to talk: speak to dispatch or the person in front of you | hold **K** | hold **R3** (right stick click) |
| Menus: move / select / back / change value | Arrows, Enter, Backspace | D-pad or left stick, A, B |

Rebind anything in **Menu → Controls**: select an action, then press the new key or button. You can
also edit the bindings in `lpdfr.ini`. The defaults avoid F5 to F10 (VODKA and larp hotkeys) and keys
VODKA maps to the pad. The prompts along the bottom of the screen always show the buttons for the
device you used last.

### Voice commands

Hold **K** (controller: click and hold the right stick, **R3**) and speak; let go when you're done. It uses Windows' own speech
recognition, offline, with your default microphone, and only listens while you hold the button.

It understands well over a thousand ways of saying things, and each can start with "dispatch", "control",
"sir", "ma'am", "hey"... and end with "please", "over", "right now", "for me"... Some examples:

- **Radio:** "I need backup" (Code 3), "send a unit code two", "get me SWAT", "get a bird up", "roll an
  ambulance", "I have one in custody" (transport), "send a wrecker", "shots fired" / "officer needs
  assistance" / "I'm taking fire", "show me ten six" / "ten eight", "code four" / "I've got it from here",
  "cancel backup" / "disregard", "show me en route" / "I'll take it", "decline the call", "on scene",
  "I'm in pursuit" / "suspect is fleeing", "give me a traffic break" / "open the road", "show me on a
  traffic stop" (pulls over the car in front), "run a plate", "run a name" / "check for warrants", "ten four".
- **The person in front of you** (or the driver you stopped): "license and registration", "step out of the
  car", "keys on the dash", "hands where I can see them", "get on the ground", "drop the weapon", "turn
  around", "hands on the hood", "you're under arrest", "blow into this", "sit on the curb", "follow me",
  "watch your head", "I'm writing you a ticket", "I'll let you off with a warning", "drive safe", and every
  question on their **Ask questions** page, as written or in your own words ("do you know why I pulled you
  over", "where you headed", "any weapons in the car", "you been drinking", "mind if I search the car").

What you said shows on screen. Settings in `lpdfr.ini`: `voice = 0` turns it off, `voice_key` and
`voice_pad` (RS, LS, LB, RB, VIEW, ...) change the button, `voice_min_confidence` (0 to 1) sets how sure it
must be. It needs Windows speech recognition for English (US), which Windows includes.

**Settings → Voice commands** picks the microphone (any Windows recording device, saved as `voice_mic`).
With **Free speech** on (`voice_free_speech`), anything you say is also written down and matched to the
nearest command, so other wordings work too. Anything that isn't a command counts as roleplay: the person
you're talking to answers in kind (by what you said and their mood), or dispatch acknowledges on the radio.

### Commands on a person

Hold **LT** (keyboard: hold the right mouse button) near someone. A panel lists what you can do
right now, with the commands that fit the situation at the top. **D-pad up/down** (arrow keys) picks
a command, **A** (Enter) does it, and **D-pad right** opens everything else for that person. A marker
shows who you're talking to.

| Situation | Commands |
| --- | --- |
| Someone on the street | Stop, Hands up, Ask for ID, Ask questions |
| Aiming at someone | Drop it! Hands up! |
| Stopped, on foot | Ask for ID, Ask questions, Cuff, Pat down |
| Stopped, in their car | Ask for ID, Ask questions, Order out, Run the plate |
| In custody | Drag / Let go, Follow me / Stay here, Put in vehicle, Ask questions, Uncuff |
| In custody, in a car | Take out |

- **Drag**: you hold them by the arm and they walk at your side.
- **Follow me**: they walk behind you and get in your car when you do. **Stay here**: they wait.
- **Uncuff**: takes the cuffs off but keeps them detained, so you can still cite or release them.

**Questions follow the situation**, with different sets for:
- a traffic stop: license and registration, whose car it is, where they're coming from, can I search it;
- a stop on foot;
- someone in custody;
- the call that brought you there.

Answers depend on the person's record, car, mood and what they did. Someone with something to hide
lies, nervously or flatly.

**Everyone is a little different.** Each person has their own way of talking:
- polite, chatty, curt, sarcastic or jittery;
- drunk people slur their words.

Ask something twice and they say "like I said...", or snap at you if they're hostile. A nervous liar
may tell a different story the second time, and LPDFR points that out.

Their behaviour varies too:
- **Pulling over:** some drivers forget to signal, some ease over slowly, some stop dead.
- **Getting out:** hostile drivers can refuse the first order to get out.
- **Running:** someone who went along with the stop may bolt once you walk back to your car.

---

## A shift

<p align="center">
  <img src="docs/shift.svg" alt="On duty, callouts, stops, pursuits, arrests, transport, report" width="100%">
</p>

1. **Go on duty.** Open the menu and choose **Go on duty (Vice City PD)**.
   - Pick a uniform: officer, motorcycle, tactical or air unit, male or female.
   - **Start shift** takes you to the VCPD station in uniform, with a Klose K17 (the game's Glock), a
     taser, a baton and a flashlight. The K17 comes with its weapon light fitted (Tactical frame and
     Brighthour Compact light).
   - **Your patrol car:** on your first shift, take a patrol car from the station lot. LPDFR copies that
     real VCPD car's exact look (livery, paint, light bar). From then on a car built like it is parked for you
     when your shift starts, and VCPD backup and transport use it too. Each different lot car you drive is
     added (up to 6 looks). **Park a patrol car for me** on the go-on-duty page (`patrol_car = 0`) turns
     the parked car off.
   - While on duty, people see you as police and don't pick fights, and your wanted level stays at zero.
   - Drawing and holstering your pistol uses the police right-hip holster animations, not the civilian
     waistband draw. You can keep walking or running while you draw (`duty_holster = 0` turns it off).
   - **Lights and siren in stages.** In any emergency vehicle you drive, the game's siren button goes:
     1st tap lights only, 2nd tap lights and siren, 3rd tap off. From lights only, tap twice quickly
     to switch the lights off without the siren, or press **O** on the keyboard to switch everything off.
     Pushing the left stick up no longer blips the siren. Settings in `lpdfr.ini`: `lightbar = 0` turns the
     stages off, `lightbar_stick_blip = 1` brings the blip back, `lightbar_police_only = 1` limits it to
     police vehicles, `lightbar_quick_off` (seconds, `0` = no double tap) and `lightbar_off_key` (a letter,
     digit or F1-F12, `none` for no key).
2. **Callouts.** Dispatch sends calls every few minutes, a drive away from you (**Settings → Callout
   distance**). Respond with **T**. A waypoint takes you there, and the people involved appear as you
   arrive. No calls come while someone is in your custody, or while you're **10-6** (radio page; **10-8** puts you back in service). They comply, run or fight, depending on the call, and calls can turn mid-way: a suspect
   pulls a gun as you get close, an accomplice shows up, a calm subject bolts once stopped.
3. **Traffic stops.** Drive behind a car and press **B**. The driver signals and pulls over somewhere
   safe. Walk up and press **Y**. From there you can:
   - check their ID, run the plate, ask questions, use the breathalyzer, order them out or search the car;
   - then cite, warn, arrest or release them.

   Drivers with a warrant, drugs, drink or a stolen car may floor it instead.
4. **Pursuits.** A suspect who runs is marked red: the blip follows them while you can see them and
   shows their last known position when you can't. Two Code 3 units join automatically (`pursuit_auto_backup = 0` turns that off), and **T** calls more. If they get out of sight, an air unit searches for up to 90 seconds and sets your waypoint when it spots them (`pursuit_air_search = 0` turns that off). Runners keep
   running until caught, and cornered drivers bail out, give up or fight.
   - **Shots fired:** when you fire a gun (not the taser), dispatch hears "shots fired, 10-99" and two
     Code 3 units are sent at once (`shots_fired_backup = 0` turns that off). Being shot at does the same,
     and backup on scene fights anyone attacking you or them. In a foot chase, backup officers run the suspect
     down and cuff them, and the suspect is then in your custody.
   - **Calm streets:** on duty, passers-by don't panic at sirens, drawn guns or crashes
     (`calm_bystanders = 0` turns that off). Most people you stop comply; few run or fight.
   - **Traffic control** (radio page): stop all traffic within 25-150 m of you, shown in red on the
     map, until you open the road again or leave.
   - **Unit colours on the map:** patrol blue, SWAT purple, air yellow, EMS green, transport white,
     tow truck orange. Units that get stuck are moved to a road out of your sight, never dropped on scene.
5. **Arrests and transport.** Cuff the suspect, then either book them at a station or call a
   **transport unit**. The transport unit:
   - drives in Code 3 and parks at the curb beside you;
   - opens the rear door, walks each suspect over and seats them;
   - signals and pulls away to jail.

   Charges come from what happened: warrants, DUI, contraband, evading, assaulting an officer.
6. **Backup.** On the radio (**T**), ask for:
   - a **patrol unit**, Code 2 or Code 3 (lights and siren);
   - **SWAT** (a van of four);
   - **air support**;
   - **EMS**, which treats the wounded and can revive someone who died recently.

   Units arrive with lights and siren. A unit stuck in traffic is brought in close rather than cancelled.

   **Tow truck:** look at an empty vehicle on foot and choose **Call a tow truck** on the radio page.
   You can also choose **Tow the vehicle** on a stopped driver's menu once they're out of the car. The
   driver hooks it up and tows it away. The tow truck is the game's Yankee in its tow-truck version. In
   `lpdfr.ini`, `tow_gap`, `tow_lift` and `tow_pitch` set how the towed car hangs behind the truck.
7. **Police computer and shift report.** Every person and vehicle you ran, plus your stats for this
   shift and your whole career.

**Dying on duty** puts you back at the VCPD station as a new officer, with your duty weapons.

---

## Radio and voices

Dispatch talks to you over the radio, addressed to your callsign:
- calls, with the district and a suspect description;
- ID and plate results, a few seconds after you run them;
- traffic stops, pursuits, backup and transport.

Between calls you hear other traffic in the county. The voice is Windows text-to-speech filtered to
sound like a handheld radio, with key-up chirps and squelch.

People talk too. Drivers greet you, answer your questions out loud and react when they're searched,
cited, arrested, chased or caught. Each person has their own voice, in their own mood (calm, nervous
or hostile). **Settings → People talk** and **Settings → Radio & sound** control all of it.

### ElevenLabs voices (optional)

With an [ElevenLabs](https://elevenlabs.io) API key, the dispatcher and every person speak with
ElevenLabs voices instead of the Windows ones:
1. Close the game.
2. Add this line to `lpdfr.ini`, using your own key: `elevenlabs_key=YOUR_KEY`

**How it works:**
- **Voices:** LPDFR reads the voices in your ElevenLabs account and gives each person a male or female
  voice by their model. It's the same voice every time you meet them.
- **Dispatcher:** reads through the radio filter.
- **Credits:** each new line costs ElevenLabs credits. Lines are saved in `lpdfr\voices`, so a line
  said again is free.
- **Fallback:** if ElevenLabs can't answer (no internet, a wrong key, out of credits), the Windows
  voices take over.

**Optional settings in `lpdfr.ini`:**
- `elevenlabs_model` (default `eleven_flash_v2_5`, the fastest);
- `elevenlabs_dispatcher_voice`: a voice ID for dispatch;
- `elevenlabs_male_voices` and `elevenlabs_female_voices`: comma-separated voice IDs to use instead
  of your whole account;
- `elevenlabs=0`: turns it off without removing the key.

The words people say are sent to ElevenLabs to be spoken. Keep your key out of anything you share.

---

## Department vehicles

The game doesn't label police cars by department, so LPDFR copies real ones. Take a police car from the
VCPD station lot: LPDFR saves its exact look, every part slot (paint, both livery layers, light bar, sirens
and trim). Your patrol car, backup and transport are then built like one of the saved cars, up to 6.

**Settings → World → Department vehicles** lists the saved cars: show each one in front of you, delete
one, save the car you're sitting in (anywhere), or swap your patrol car.

---

## Customising

<details>
<summary><b>Callouts</b> (<code>callouts.ini</code>)</summary>

35 calls ship with LPDFR, from suspicious persons and DUIs to burglaries, carjackings, bar fights,
people in crisis, getaway cars and street takeovers. Each call has:
- text that varies each time it comes up;
- a number of suspects;
- reaction odds;
- **twists**: things that happen during the call, like an accomplice showing up or a suspect
  pulling a gun.

You can change any call, turn it off, or add your own in `callouts.ini`. You can also drop callout
packs into `lpdfr\callouts\`:

```ini
[jaywalker]
title=Jaywalker|Pedestrian in traffic
details=A pedestrian keeps walking into traffic in {district}.
kind=single          ; single, assault, group, driver, racers, officer
suspects=1-2
comply=80            ; reaction weights when you arrive
flee=15
fight=5
weight=6             ; how often it comes up
event=near:10 20% -> flee
event=stopped -> say:I had the light!|Cars should stop for me!
```

Other mods can register, offer and follow calls through ViceHook's event bus. The full format, the
twists and the API are in **[docs/CALLOUTS.md](docs/CALLOUTS.md)**, with an example pack and a Lua mod
that makes up calls as you play.

Then choose **Settings → Reload callouts.ini**, or type `lpdfr reload` in the ViceHook console.
</details>

<details>
<summary><b>Duty loadout</b> (<code>duty_loadout</code> in <code>lpdfr.ini</code>)</summary>

The setting is a list of slots separated by commas. Each slot is a list of weapon hashes separated by
`/`, and the first one the game accepts is given. The default gives:
- the Klose K17 (falling back to the K17 MCD, Service Pistol or Compact Pistol);
- the Coil Shocker taser;
- a baton;
- a flashlight.

The K17 then gets its weapon light: the Tactical frame and the Brighthour Compact light, fitted through
the game's own inventory the way Kerosene does it (`duty_weapon_light = 0` turns that off). The handheld
flashlight comes too. The K17's light switches on by itself while you aim and off again when you
lower the gun (`aim_light = 0` turns that off; a light you switched on yourself is left alone).
</details>

<details>
<summary><b>Console</b></summary>

- `lpdfr` starts LPDFR (when **Start with the game** is off).
- `lpdfr off` stops it and cleans up.
- `lpdfr reload` reads the settings and callouts again.
</details>

---

## Planned updates

- [ ] **More departments**: Vice Beach PD, the county sheriffs and the other towns, each with its own
      officers, cars and station start (Vice City PD comes first).
- [ ] **Built-in department cars**: ship the right VCPD cars, so none have to be copied first.
- [ ] **Game voices**: have people speak GTA VI's own voice lines instead of Windows voices.
- [x] **More callouts**, with twists mid-call, callout packs and an API for other mods.
- [ ] **Follow-up calls**: one call leading to the next.
- [ ] **Station duty**: patrol cars waiting in the station lot, and booking inside the station.
- [ ] **Stability**: chase down the remaining crash reports.

Ideas and bug reports are welcome in [Issues](https://github.com/LPDFRMOD/LPDFR/issues).

---

## Known issues

- **Only Vice City PD** can be chosen for a shift. Other departments are a work in progress.
- **People speak with Windows voices.** GTA VI's ambient speech function refused every line LPDFR
  asked for, so it isn't used.
- **Police car looks** aren't labelled by department in the game data. LPDFR copies real ones: see [Department vehicles](#department-vehicles).
- **Crashes during fistfights** have been seen with the BrutalFistfightsVI and GoreVI mods installed.
  The cause isn't confirmed. Please report a crash with `lpdfr.log` and VODKA's log.
- Some behaviours use game functions worked out from the game code that are still being confirmed in
  game: the traffic-stop pull-over, pursuit driving and the transport unit. Each one falls back to a
  simpler behaviour when the game doesn't respond, and `lpdfr.log` records which one ran.

---

## Build

| Toolchain | Command |
| --- | --- |
| MinGW (MSYS2 `mingw-w64-x86_64-gcc`) | `./build-mingw.sh` |
| Visual Studio 2022 with "Desktop development with C++" | `build.bat` |

Both write `build\LPDFR.asi`. The ViceHook SDK is in `sdk\vicehook`.

---

## Credits

- **VCPDFR**: the original police mod LPDFR is forked from (duty, uniforms, armory, motor pool,
  callouts, stops, arrests, backup). GPL-3.0.
- **ViceHook** and its SDK. Its native database comes from ScriptHook VI (CC BY 4.0).
- **MenyooVI**: the way duty weapons are handed over.
- **VISE** ([letilav0/VISE](https://github.com/letilav0/VISE), MIT, see `licenses/VISE-LICENSE.txt`):
  native hashes and research on sirens, vehicle presets, speech and peds.
- **Kerosene** ([ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene), MIT, see
  `licenses/Kerosene-LICENSE.txt`): research into vehicle part slots and paints, and the weapon-part fitting
  that puts the light on the duty K17 (`src/weaponparts.cpp`), and the game's own add-part routine and the four
  police siren parts that give rebuilt police cars their lights and siren (`src/vparts.cpp`, from its vehmods and
  Police Siren code).
- **ViceNativeELS** by paulohenriquekavasouza ([paulohenriquekavasouza/vicenativeels](https://github.com/paulohenriquekavasouza/vicenativeels),
  MIT, see `licenses/ViceNativeELS-LICENSE.txt`): reading a car's light set and unlocking the light flags the AI
  locks, so backup cars' light bars show (`src/elights.cpp`).
- **TenEight** by uknowgreyson23 ([uknowgreyson23/teneight](https://github.com/uknowgreyson23/teneight), GPL-3.0):
  the idea of drawing emergency lights into the world each frame with `DRAW_LIGHT_WITH_RANGE` (Code 3 units;
  `drawn_unit_lights = 0` turns it off).
- **Lightbar** by keiranross ([keiranross/lightbar](https://github.com/keiranross/lightbar), GPL-3.0): the
  light bar stages, ported from its Luau script to C++ (`src/lightbar.cpp`). If you also run
  `lightbar.luau` under VISE, set `lightbar = 0` so only one of them handles the siren button.
- **CopHolster** by DutchxArms ([dutchxarms/GTA6-Copholster](https://github.com/dutchxarms/GTA6-Copholster)):
  the idea for the duty holster, and which of the game's animations it uses. LPDFR's version is its own code.
  If you also run CopHolster, set `duty_holster = 0` so the two don't both react to the same button.
- Station positions: the community map at [map.gtadb.org](https://map.gtadb.org) (CC BY 4.0).

Licensed under **GPL-3.0-or-later** (see `LICENSE`).
