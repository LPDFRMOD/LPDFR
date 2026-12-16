# LPDFR — Leonida Police Department: First Response

A police mod for **GTA VI story mode**, in the spirit of LSPDFR. Go on duty, take calls from
dispatch, pull cars over, run people and plates, chase suspects who run, arrest them and send them
to jail. Plays with keyboard or controller.

LPDFR is a ViceHook plugin (`LPDFR.asi`) for game build Xbox Series 1.0.2.1 on a PC port
(VODKA / larp). It is a fork of [VCPDFR](#credits) and keeps its GPL-3.0 license.

## Install

1. Install ViceHook into your port's mods folder (VODKA: the folder that holds `ViceHook.dll`).
2. Copy `build\LPDFR.asi` into that same folder.
3. Remove or disable `VCPDFR.asi` if you have it. Both are police mods and would fight over the world.
4. Start the game and load story mode. LPDFR starts on its own and tells you its menu key.

LPDFR keeps its files in `lpdfr\` beside the plugin: `lpdfr.ini` (settings, keys, career),
`callouts.ini` (the calls dispatch can send), and `lpdfr.log`. Career stats from VCPDFR are
carried over the first time.

## Controls

Every binding can be changed in game (**Menu → Controls**: select an action, press the new key or
button) or in `lpdfr.ini`. Controller actions are chords: hold **LT** (aim), then press the button.
While LT is held the d-pad, A and B go to LPDFR, not the game. (RB is the game's cover button.)

| Action | Keyboard | Controller |
| --- | --- | --- |
| Police menu | **M** | **LT + D-pad right** |
| Interact (talk to the person you face or aim at) | **Y** | **LT + D-pad up** |
| Pull over the car in front / open the traffic stop | **B** | **LT + D-pad left** |
| Radio: respond to a call, backup, pursuit units, transport | **T** | **LT + D-pad down** |
| World prompts (locker room, motor pool) | **E** | **LT + A** |
| Menus: move / select / back / change value | Arrows, Enter, Backspace | D-pad or left stick, A, B |

These defaults avoid F5–F10 (VODKA and larp hotkeys) and the keys VODKA maps to the pad.
Prompts along the bottom of the screen always show what to press on the device you used last.

## Commands on a person

Hold **LT** (keyboard: hold the right mouse button) on someone near you. A list on the right shows
what you can tell them right now; **D-pad up/down** (arrow keys) picks a command, **A** (Enter)
does it, **D-pad right** opens everything else for that person. While LT is held the d-pad, A and B
are kept from the game (no phone).

| Situation | Commands |
| --- | --- |
| Someone on the street | Stop, Hands up, Ask for ID, Ask questions |
| Stopped, on foot | Ask for ID, Ask questions, Cuff, Pat down |
| Stopped, in their car | Ask for ID, Ask questions, Order out, Run the plate |
| In custody | Drag / Let go, Ask questions, Uncuff, Put in vehicle (next to a car) or Follow me / Stay here |
| In custody, in a car | Take out |

**Drag** holds them by the arm: they walk at your side at your pace wherever you go. **Follow me**
has them walk behind you (and get into your car when you do); **Stay here** leaves them waiting.
**Put in vehicle** seats them in the back of whatever car is next to them. **Uncuff** takes the cuffs
off but keeps them detained, so you can still cite or release them.

**Questions** follow the situation: a traffic stop (license and registration, is this your car,
where are you coming from, how fast were you going, anything in the car, can I search it...), a
stop on foot (what are you up to, do you live around here, any ID, anything sharp on you...),
someone in custody (do you understand your rights, why did you run, anyone to call...) and the
call that brought you there (what happened here, whose car is this, where's the gun...). Answers
follow the person's record, car, what they did and their mood; someone with something to hide
lies, nervously or flatly.

## Playing

1. **Go on duty anywhere**: open the menu (**M**) and choose **Go on duty here**. You become an
   officer of the department whose station is closest: Vice City PD, Vice Beach PD, Hamlet PD,
   Capri PD, Belville PD, Leonard County Sheriff, Waning Sands PD, Ambrosia PD, Watson Bay PD,
   Kelly County Sheriff, Port Gellhorn PD, Lummox County Sheriff or Mariana County Sheriff, in that
   department's uniform (male, female or random: **Settings → Officer**). You're issued a
   Klose K17 (the game's Glock), a taser, a baton and a flashlight. Get out of your car first. At the Hamlet locker room (press **E**) you can also pick any
   uniform, and the motor pool officer outside gives you a patrol car.
2. **Callouts**: dispatch sends you calls every few minutes. Press **T** to respond. The suspect
   is marked on the map. When you arrive they comply, run or fight, depending on the call.
3. **Traffic stops**: drive behind a car and press **B**. The driver signals and pulls over at the
   side of the road a little way ahead (or stops in place when there's no roadside).
   Walk up and press **Y**: ask for ID, run the registration, ask questions, use the breathalyzer,
   order them out, search the car, then cite, warn, arrest or release. Drivers with a warrant,
   drugs, drink or a stolen car may floor it instead.
4. **Pursuits**: a suspect who runs is marked red. While you can see them the blip follows them;
   when you lose sight it shows where they were last seen. Press **T** for pursuit units: nearby
   police cars join the chase and officers on foot run the suspect down. Cornered drivers bail
   out, give up, or (if armed and hostile) fight. Stay close or aim at a runner to make them give up.
5. **Arrests**: arrest a suspect and they follow you and get in the back of your car. Book them
   at a station, or call a **transport unit** from the radio. It responds Code 3, lights and siren: a
   police cruiser (Stanier, Buffalo or, for sheriff's offices, Granger, in its police livery) pushes
   through traffic to the curb beside you and parks with its hazards on. The officer greets you, opens the
   curbside rear door, walks each suspect over and seats them, then signals and pulls away to jail.
   A patrol car nearby takes the job when there is one; otherwise one comes in on a road out of
   sight. A car stuck in traffic drives harder, then is brought in closer. The
   charges come from what happened: warrants, DUI, contraband, evading, assault on an officer.
   Every department's station (stars on the map) is a booking point. Station positions come from
   the community map at map.gtadb.org, so they are approximate: booking works within 80 m.
   You don't know who someone is until you check their ID (or find their wallet in a pat down, or
   book them): until then they're "Unknown male" / "Unknown female".
   **Dying on duty** puts you back at the nearest station as a new officer of your department, with
   your duty weapons; the scene you left is cleared.
6. **Police computer** (menu): every person and vehicle you ran this session.
7. **More stations**: stand where a duty sergeant should be and choose
   **Settings → Add a police station here**. You can then go on duty and book suspects there.

## Radio

Dispatch talks to you over the radio: calls with the district and a suspect description, ID and
registration checks answered a few seconds after you run them, traffic stops, pursuits, backup and
transport, all addressed to your callsign (shown in the HUD, kept between shifts). Between calls you
hear other traffic in the county. The voice is Windows text-to-speech filtered to sound like a
handheld radio, with key-up chirps and squelch; menus click as you use them.

People talk too: drivers greet you when you walk up, answer your questions out loud, and react
when they're told to get out, searched, cited, warned, arrested, chased or caught, in their own
mood (calm, nervous or hostile). Each person has their own voice (male or female, their own pitch)
and gets quieter with distance. **Settings → People talk** turns it off. **Settings → Radio &
sound** turns the voice, chatter and sounds on or off and sets the volume. If Windows has no
text-to-speech voice installed you still get the radio tones.

## Duty loadout

`duty_loadout` in `lpdfr.ini` sets what you're issued: slots separated by commas, each slot a list of
weapon hashes separated by `/` (the first one the game accepts is given). The default gives the Klose K17 (the game's Glock; the Klose K17 MCD, Service Pistol or Compact
Pistol if this build won't give it, never the plain Pistol), the Coil Shocker taser, a baton and a
flashlight. GTA VI fits weapon attachments as inventory items whose ids aren't known yet, so the flashlight is the handheld one.

## Callouts

`lpdfr\callouts.ini` holds 16 calls: suspicious person, assault, armed suspect, stolen vehicle,
wanted person, shots fired, drunk and disorderly, shoplifter, reckless driver, possible DUI,
hit and run, street fight, domestic disturbance, trespasser, street racing and officer needs
assistance. Change how often each comes up, how suspects react, or add your own:

```ini
[jaywalker]
title=Jaywalker
details=A pedestrian keeps walking into traffic.
kind=single          ; single, assault, group, driver, racers, officer
comply=80            ; reaction weights when you arrive
flee=15
fight=5
armed=0              ; percent chance of a gun
drunk=1              ; over the legal limit
weight=6             ; how often it comes up
code=2               ; 3 = lights and siren
```

Choose **Settings → Reload callouts.ini**, or type `lpdfr reload` in the ViceHook console.

## Console

`lpdfr` starts LPDFR (when **Start with the game** is off), `lpdfr off` stops it and cleans up,
`lpdfr reload` reads the settings and callouts again.

## Build

- **MinGW** (MSYS2 `mingw-w64-x86_64-gcc`): `./build-mingw.sh`
- **Visual Studio 2022** with "Desktop development with C++": `build.bat`

Both write `build\LPDFR.asi`. The ViceHook SDK is in `sdk\vicehook`.

## Status

The traffic-stop pull-over, the pursuit driving and the transport unit use game tasks whose
names were worked out from the game code and haven't been confirmed in game yet. Each one is
guarded: LPDFR checks the native exists, watches whether the ped actually moves, and falls back
to a simpler behaviour (stop in place, wander at speed, a transport unit from the station) when
it doesn't. `lpdfr.log` records which path was taken. Please report what you see.

## Known issues

- **Game voice lines are not used.** GTA VI's ambient speech native (`PLAY_PED_AMBIENT_SPEECH_NATIVE`)
  refused every line LPDFR asked for, and two game crashes happened 11-16 s after such a request
  (an access violation inside the game's script code), consistent with the game keeping a pointer
  to the request. People speak with Windows voices instead.
- **Police liveries** aren't labelled by department in the game data. LPDFR copies the look of real
  local police cars by their driver's uniform, and the livery lab (Settings > World) lets you assign
  each version to a department by hand.

## Credits

- **VCPDFR**: the original police mod this is forked from (duty, uniforms, armory, motor pool,
  callouts, stops, arrests, backup). GPL-3.0.
- **ViceHook** and its SDK; the native database from ScriptHook VI (CC BY 4.0).
- Duty weapon handover follows MenyooVI.
- **VISE** ([letilav0/VISE](https://github.com/letilav0/VISE), MIT, see `licenses/VISE-LICENSE.txt`): native
  hashes and findings (ambient speech, sirens, vehicle presets).

LPDFR adds: the input system with rebinding and controller chords, button prompts, traffic-stop
pull-overs, questioning, breathalyzer, vehicle registration and search, citations with
violations, pursuits with units, data-driven callouts, charges, transport units, extra stations
and the police computer.

Licensed under GPL-3.0-or-later (see `LICENSE`).
