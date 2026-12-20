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

`tools/package.sh` makes the release zip, `build/LPDFR-<version>.zip`. It holds the installer, `LPDFR.asi`, the
pinned official ViceHook (downloaded once and checked against the release's SHA-256), the SDK and the licences.

## Source layout
| File | What it does |
| --- | --- |
| `main.cpp` | Startup, the main tick, the police menu, perf logging. |
| `duty.cpp` | Going on and off duty, stations, the patrol car, learning real police cars, relationships. |
| `uniform.cpp` | Uniforms (the character swap). |
| `armory.cpp`, `weaponparts.cpp`, `holster.cpp` | Duty weapons, the K17's weapon light, holster animations. |
| `contacts.cpp`, `persona.cpp`, `questions.cpp`, `records.cpp` | Stops, people, questions, records, arrests and booking. |
| `callouts.cpp` | Calls and the callouts API. |
| `api.cpp` | The plugin API (`sdk/lpdfr/lpdfr.h`, [SDK](../SDK.md)): the function table, events, plugins' menu rows and callouts. |
| `pursuit.cpp` | Pursuits. |
| `backup.cpp`, `transport.cpp`, `tow.cpp` | Units. |
| `fleet.cpp`, `vparts.cpp`, `elights.cpp`, `lightbar.cpp` | Police vehicles: models, looks, parts, lights. |
| `scene.cpp` | Calm streets, shots fired, attackers, traffic control. |
| `voice.cpp` | Voice commands (SAPI). |
| `radio.cpp`, `eleven.cpp`, `lines.cpp` | The radio, voices, what people say. |
| `ui.cpp`, `input.cpp` | The overlay UI, button icons, input and bindings. |
| `game.cpp` | Wrappers around the game's natives. |

## Notes for contributors
- Code that calls the game's internal functions by address (`weaponparts.cpp`, `vparts.cpp`, `elights.cpp`)
  checks the game build and the functions' code bytes first, and reads memory only after checking it's
  readable: MinGW has no `__try`.
- Natives come from ScriptHook VI's database and VISE's research. Many are unnamed; comments say where each
  hash comes from.
- Keep per-frame work small: `perf:` lines show each part's cost.
