# Building from source

| Toolchain | Command |
| --- | --- |
| MinGW (MSYS2 `mingw-w64-x86_64-gcc`) | `./build-mingw.sh` |
| Visual Studio 2022 with "Desktop development with C++" | `build.bat` |

Both write `build\LPDFR.asi`. The ViceHook SDK is in `sdk\vicehook`.

`src/agency_recipes.inc` comes from the game's own vehicle data: how the game dresses each police model for each
department. A street police car is rolled from the model's base police record and the department's record; the file
holds, for each department and model, the slots of that look (the records it includes and chains followed, a factory
paint resolved to the paint parts a car holds) and a whole part list, which LPDFR hands to the game as one preset.
To make it again from your copy of the game, with [vicerpf](https://github.com/0x000NULL/vicerpf) (MIT):

```
vicerpf convert packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf/<model>/vehicleinfo.zmt -o <xml>/<model>
vicerpf convert packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf/common_vehicle.zmt -o <xml>/common_vehicle
python tools/gen_agency_recipes.py <xml> --check > src/agency_recipes.inc
```

Run these for every police model in `MODELS`. Entries are named `<model>/vehicleinfo` (give vicerpf a name list
with them). `--check` compares each recipe with the game's own police presets for that department, and
`--real <garagepolice.py>` (Save Garage's `engine/garagepolice.py`) with the part lists of cars the game itself put on
the street.

`src/undercover_cars.inc` is made from the same XML: the game's unmarked police cars and their paints. So is
`src/car_parts.inc`, the parts you can put on each car or take off it (it reads the other two, so make it last).

```
python tools/gen_undercover.py <xml> > src/undercover_cars.inc
python tools/gen_car_parts.py <xml> > src/car_parts.inc
```

`src/wraith_art.inc` holds what the Wraith ARS 2X look is drawn from: the pictures and sounds of the original, and the
letters of three open fonts. It needs ffmpeg:

```
git clone https://github.com/WolfKnight98/wk_wars2x
python tools/gen_wraith.py wk_wars2x BarlowCondensed-SemiBold.ttf > src/wraith_art.inc
```

`tools/package.sh` makes the release zip, `build/LPDFR-<version>.zip`. It holds the installer, `LPDFR.asi`, the
pinned official ViceHook (downloaded once and checked against the release's SHA-256), the SDK and the licences. The zips on the
releases page don't have the installer and ViceHook in them.

## Source layout
| File | What it does |
| --- | --- |
| `main.cpp` | Startup, the main tick, the keys, perf logging. |
| `mainmenu.cpp` | The police menu: its first page, the categories, Settings, and the MDT's tabs that share its rows. |
| `navrules.h` | How the menu is moved through: a tap of LB or RB, holding a direction, which rows make the first page. |
| `duty.cpp` | Going on and off duty, stations, the patrol car, learning real police cars, relationships. |
| `uniform.cpp` | Uniforms (the character swap). |
| `shiftscreen.cpp` | The start of shift screen: finds a curb with a clear view, puts the officer and the car there, and starts the shift with them. |
| `parking.cpp`, `roomrules.h` | Finds a curb near you with room for a car: nobody and nothing in the way. |
| `shiftpanel.cpp`, `shiftstage.h` | How that screen looks, and where everything stands and what its cameras see. |
| `repair.cpp` | "You and your car" in the menu: the car repaired behind a dark screen, ammo and health refilled. |
| `armory.cpp`, `weaponparts.cpp`, `holster.cpp`, `holsterrules.h`, `gunparts.h` | Duty weapons, the K17's weapon light, holster animations, and the gun kept in the holster until you draw it; `gunparts.h` has the parts of the game's pistols and where each goes. |
| `contacts.cpp`, `persona.cpp`, `questions.cpp`, `records.cpp` | Stops, people, questions, records, arrests and booking. |
| `callouts.cpp` | Calls and the callouts API. |
| `cases.cpp`, `stories.inc` | Investigations: what really happened on a call, who says what, what there is to find. |
| `api.cpp` | The plugin API (`sdk/lpdfr/lpdfr.h`, [SDK](../SDK.md)): the function table, events, plugins' menu rows and callouts. |
| `pursuit.cpp` | Pursuits. |
| `backup.cpp`, `transport.cpp`, `tow.cpp`, `coroner.cpp` | Units. |
| `crewload.h` | Which officer takes which prisoner to which door, how many cars that takes and when the car is fetched first; nothing of the game in it (used by `transport.cpp`). |
| `onfoot.cpp` | Whoever is sent somewhere on foot stays on foot: stopped when they go for a car to get there. |
| `recruit.h` | Which police car already on patrol joins you, and when one is made instead; nothing of the game in it (used by `backup.cpp`). |
| `triage.h` | Who the medics see to first, and when one is called away to an officer; nothing of the game in it (used by `backup.cpp`). |
| `carranks.h` | The rank each of a department's marked cars takes in career mode; nothing of the game in it (used by `career.cpp`). |
| `outofit.h` | Somebody lying on the ground is no threat until they get up (used by `scene.cpp` and `backup.cpp`). |
| `booking.cpp`, `bookrules.h` | Officers who come out of the station and walk your prisoners in. |
| `runrules.h` | How likely somebody you stopped is to run or fight, and how; nothing of the game in it (used by `contacts.cpp`). |
| `carbuild.h` | Your picks on the Customize page: a car's part list with pieces put on or taken off, and what changes on a finished car (used by `carsetup.cpp`, `fleet.cpp` and `shiftscreen.cpp`). |
| `seatrules.h` | Which police car a prisoner is put in, and which back seat (used by `contacts.cpp`). |
| `pullover.cpp`, `pullride.h`, `pullrules.h` | Where a stopped driver pulls in, the way there, and a look at how the car stands afterwards. |
| `mimic.cpp`, `mimicrules.h` | *Copy my car*: a stopped driver does what your patrol car does. |
| `affairs.cpp`, `iarules.h` | Internal Affairs in career mode: complaints, the hearing on the MDT and what the board takes from you; `iarules.h` has how good evidence is and what each answer costs. |
| `evidence.cpp`, `evidencerules.h` | Evidence in career mode: everybody's folder, the lab, how strong each charge is; `evidencerules.h` has what a thing is worth and how often a judge throws a case out. |
| `evidencescene.cpp`, `scenerules.h`, `pockets.h` | What lies on the ground after a fight, a shooting or a chase, found with your flashlight and bagged; `scenerules.h` has when the light has found it and where things go. |
| `evidencepages.cpp`, `evidencewords.h`, `rowart.h` | The evidence pages in the menu and on the MDT, and the card when something comes in; `rowart.h` draws the small pictures and the bar. |
| `witness.cpp`, `witnessrules.h` | The people who see you hurt someone: who films, who calls it in, and what talking to them does. |
| `footage.cpp`, `footagerules.h` | What a body camera would have on it: who did what in the last minutes, which of it goes with a complaint, and the pictures; `footagerules.h` has what it proves, with nothing of the game in it. |
| `phone.cpp` | A phone in somebody's hand with the game's own clips: filming, looking at it, calling. |
| `meeting.cpp`, `meetrules.h` | People who remember you: how they come over, what they say and what they do. |
| `pedlook.cpp`, `lookwords.h`, `pedlooks.inc` | What someone looks like in words, read off the clothes they wear (the table is written by `tools/gen_pedlooks.py`). |
| `searcharea.h` | The circle on the map to look for someone in; nothing of the game in it. |
| `approach.cpp`, `pathdrive.h` | How units drive in along the road you came by, to their place behind your car. |
| `rolling.h` | When a unit's speed was taken off its car from one frame to the next, and is to be given back (used by `fleet.cpp`). |
| `safespot.h` | Follows the road ahead and finds a better place for a stopped driver: a side street, a lot, else further on; nothing of the game in it. |
| `menurows.h` | How the menu's rows are laid out: long texts go on over the next line, and the page scrolls by the rows' heights (used by `ui.cpp`). |
| `wayin.h` | Finds a drivable way over open ground (round trees, walls, water and steep banks) and drives a unit along it; nothing of the game in it. |
| `offroad.cpp` | Asks the game about the ground for `wayin.h` and steers backup, EMS, the K9, transport, the coroner and the tow truck in to you off the road, and out again. |
| `arrestscene.cpp`, `cuffing.h` | Cuffing, tackling, uncuffing and searching someone with the game's own clips, for you, backup, your partner and the tactical team; `cuffing.h` has where the two are through them, nothing of the game in it. |
| `caserules.h` | When the case of a call is over: what counts as something left to do, and as having left. |
| `escort.cpp`, `holding.h` | Walking a prisoner by the arm with the game's own clips, for you, backup and transport officers; `holding.h` has where the two stand and how they walk there, nothing of the game in it. |
| `k9partner.cpp`, `dogs.cpp`, `dogrules.h` | Your own police dog. `dogs.cpp` has a dog's moves (sitting, sniffing, a leap, in and out of a car), for the K9 unit too; `dogrules.h` its ways round and into a car, nothing of the game in it. |
| `airlight.cpp`, `lamprules.h` | Air One's searchlight: the game's own lamp, fitted to the helicopter and kept on the suspect; `lamprules.h` has what it points at and whether it really does. |
| `codefive.cpp`, `codefiverules.h` | Code 5 stops: officers behind cover with their guns on the car, the orders one after the other; `codefiverules.h` has when it is one, where they stand and what happens to whom. |
| `codefour.cpp`, `fourrules.h` | Four fingers up to Air One: the arm and the thumb from two of the game's clips at once, the crew's answer; `fourrules.h` has when it's offered and the timing. |
| `panelrules.h` | When the LT command panel stays shut (a foot chase), and when a press on it doesn't count; nothing of the game in it. |
| `wakerules.h` | Getting a prisoner who lies on the ground back on their feet: what comes next; nothing of the game in it. |
| `sobriety.cpp`, `sobrietyrules.h` | The field sobriety test and the breathalyzer with the game's own clips; `sobrietyrules.h` has where the two stand, where there's room for it and what a driver gets wrong, nothing of the game in it. |
| `pbt.cpp`, `pbt.h` | The breath tester shown close up while somebody blows into it: its screen and what you hear of it. |
| `threats.cpp`, `threatrules.h` | Who is a danger to you, or just was: guns, fists, and cars used as weapons. It decides what force is held against you in career mode; `threatrules.h` has the rules, nothing of the game in it. |
| `handsup.cpp`, `walkback.h` | Hands up: what's in them is dropped, and walking backwards to you; `walkback.h` has the way there, nothing of the game in it. |
| `towload.h` | How a car gets onto the flatbed: along the ground on its own wheels, up the ramps, onto the deck; nothing of the game in it (used by `tow.cpp`). |
| `gurney.h` | Where things go on the coroner's gurney and round it (the hands that push it, the body, its place beside a body); nothing of the game in it. |
| `anim.cpp` | Plays the game's own animation clips on a person or a thing. |
| `radar.cpp`, `platereader.cpp` | The traffic radar and the plate reader that comes on with it. |
| `wraith.cpp`, `wraithart.h`, `wraithstate.h` | The Wraith ARS 2X look: puts the two panels on the screen and plays their sounds; `wraithart.h` draws them into a picture, `wraithstate.h` is what they show, nothing of the game in either. |
| `panelsize.h` | Draws a panel at another size (the radar and the plate reader). |
| `carlook.cpp`, `carlooks.inc` | A car in words ("White Buffalo"): the game's name for it, and its paint. |
| `plates.cpp`, `platetext.h` | What's on a car's license plate, read off the car through ViceHook. |
| `platerules.h` | Which plates the reader's cameras can see and what its windows show; nothing of the game in it. |
| `fleet.cpp`, `vparts.cpp`, `elights.cpp`, `lightbar.cpp` | Police vehicles: models, looks, parts, lights. |
| `scene.cpp` | Calm streets, shots fired, attackers, traffic control. |
| `voice.cpp` | Voice commands (SAPI). |
| `radio.cpp`, `radiofx.h`, `eleven.cpp`, `lines.cpp` | The radio, voices, what people say. |
| `outside.cpp`, `streetvoice.h`, `dryvoice.h` | People's voices from where they stand: `outside.cpp` knows where that is and plays them in stereo, `streetvoice.h` turns a recording into a voice in the street (tone, direction, distance, ground, walls), `dryvoice.h` first takes out the room it was recorded in; nothing of the game in the two headers. |
| `update.cpp`, `playing.cpp` | The check for a newer version; the count of people playing (its server is `server/count.py`). |
| `cards.cpp`, `platestyles.inc` | The driver license and the license plates from the pictures in `cards/` (drawn by `tools/gen_cards.py`), and which plate style of the game is which picture. |
| `curtain.cpp`, `curtainrules.h` | Nothing over the pause menu: what's drawn is put aside while the game is paused or another program is in front. |
| `bare.cpp`, `barerules.h` | The Bare look: the menu, the commands, name plates and button prompts as words without panels; `barerules.h` is how wide its letters are and how its texts read. |
| `xpbar.cpp`, `xprules.h` | The XP bar in career mode; `xprules.h` has what was earned for what, how the bar fills and rolls over at a promotion, and what waits, nothing of the game in it. |
| `ui.cpp`, `input.cpp` | The overlay UI, button icons, input and bindings. |
| `padhold.h` | The game's own actions on the D-pad, A and B, switched off while LPDFR uses those buttons; nothing of the game in it. |
| `lang.cpp`, `langrules.h`, `lang_texts.inc` | Translations of what's on the screen: the files players write, how a text finds its line, and every text there is (collected by `tools/gen_lang.py`). |
| `game.cpp` | Wrappers around the game's natives. |

## Notes for contributors
- Code that calls the game's internal functions by address (`weaponparts.cpp`, `vparts.cpp`, `elights.cpp`)
  checks the game build and the functions' code bytes first, and reads memory only after checking it's
  readable: MinGW has no `__try`.
- Natives come from ScriptHook VI's database and VISE's research. Many are unnamed; comments say where each
  hash comes from.
- Keep per-frame work small: `perf:` lines show each part's cost.
- Added or changed a text players see? Run `python tools/gen_lang.py`: it collects them for translators. Text you draw
  goes through `lang::tr()` where it's measured and drawn, never where it's made or compared.
- A translation somebody sends in goes in `lang/`; `python tools/check_lang.py` checks it.
