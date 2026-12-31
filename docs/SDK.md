# The LPDFR SDK

Plugins can add their own callouts and police menu rows. They can read what the player is doing, act on people and
vehicles, start pursuits and call backup. They hear about every stop, arrest, booking, pursuit and court verdict.

There are two ways in. Both work at once, and a plugin can use both:

| | For | How |
|---|---|---|
| **The C API** | C and C++ plugins: DLLs in `mods\lpdfr\plugins\` (or ViceHook `.asi` plugins) | `sdk/lpdfr/lpdfr.h` (C) and `sdk/lpdfr/lpdfr.hpp` (C++). LPDFR hands each plugin a table of functions. Nothing to link. |
| **The event bus** | Lua and JS mods, and plugins too | ViceHook's event bus. LPDFR sends `lpdfr.*` events, and takes requests the same way. |

Callouts written as text (the `callouts.ini` format) are described in [CALLOUTS.md](CALLOUTS.md). Both ways can
register those as well.

Examples, ready to build or copy:
- [sdk/lpdfr/examples/bodycam](../sdk/lpdfr/examples/bodycam): **Bodycam**, a complete plugin. It puts an
  Axon-style body camera stamp on screen: REC, date and time, serial and unit. It records on calls, stops, pursuits
  and custody, and buffers on patrol. It has switches in the police menu, settings saved in the plugins folder, and a
  script of its own that draws every frame. (A small sample. The full
  [LPDFR Body Camera](https://github.com/LPDFRMOD/LPDFR-Body-Camera) is a plugin of its own.)
- [sdk/lpdfr/examples/cpp-plugin](../sdk/lpdfr/examples/cpp-plugin): a C++ plugin for `mods\lpdfr\plugins\`,
  with its own callout, a menu row and an event handler. Run `build.sh` with MinGW.
- [sdk/lpdfr/examples/lua-plugin](../sdk/lpdfr/examples/lua-plugin): a Lua mod that uses only events.

## Getting started (C++)

An LPDFR plugin is a DLL in **`mods\lpdfr\plugins\`**. LPDFR loads every one once it's ready. **Plugins** in
the police menu lists them, shows whether each one loaded, and turns each one **on or off** at once, with no reload. The
choice is kept in `lpdfr.ini`. A plugin that's turned off is taken away with everything it added and made, the same
as on a reload.

1. Start from the example, [sdk/lpdfr/examples/cpp-plugin](../sdk/lpdfr/examples/cpp-plugin), which builds with
   MinGW (`build.sh`). For Visual Studio, make a DLL project with ViceHook's SDK (`sdk/vicehook/inc`, link
   `ViceHook.lib`).
2. `#include "lpdfr.hpp"` (it includes `lpdfr.h`).
3. Export `LpdfrPluginLoad` and register what you add there:

```cpp
LPDFR_PLUGIN_EXPORT int LpdfrPluginLoad(const LpdfrApi* api, HMODULE self)
{
  lpdfr::registerCallout<MyCallout>(self, "mymod_robbery", "Store robbery", "Alarm at a store in {district}.");
  lpdfr::addMenuItem(self, "My plugin: hello", "Says hello.", [] { lpdfr::notify("Hello!"); });
  lpdfr::subscribe(self, "lpdfr.ped.arrested", [](const std::string& json) {
    lpdfr::notify(lpdfr::field(json, "name") + " is under arrest.");
  });
  return 1; // 0: you can't run (the Plugins page says it turned itself off)
}

LPDFR_PLUGIN_EXPORT void LpdfrPluginAbout(LpdfrPluginInfo* out) // optional: what the Plugins page shows
{
  out->name = "My plugin";
  out->version = "1.0";
  out->author = "Me";
  out->description = "Store robberies.";
}

LPDFR_PLUGIN_EXPORT void LpdfrPluginUnload() {} // optional: undo what LPDFR can't (see Reloads)
```

4. Put your `.dll` in `mods\lpdfr\plugins\`, and reload (Insert) or restart the game.

To run code of your own every frame, call ViceHook's `scriptRegister(self, main)` in `LpdfrPluginLoad`. ViceHook
runs that script. If it faults, ViceHook stops the script, not the game. Callouts, menu rows and events need no
script of your own.

**ViceHook plugins can use the SDK too.** An `.asi` in the mods folder loads before or after LPDFR, in any order. It
gets the table with `lpdfrApi()` when LPDFR emits `lpdfr.ready`, and registers again on every one, since a reload
loads a new LPDFR. Use this for a mod that also works without LPDFR. Use the plugins folder for a plugin made only
for LPDFR.

Look the table up again after a reload; don't keep the pointer. `lpdfrApi()` (and every `lpdfr::` helper) does so each
time. The old LPDFR can stay in memory for some seconds after a reload: it then answers with the new one's table, or
`NULL` until that is there.

## Rules

- **Threads.** Call LPDFR from:
  - your `LpdfrPluginLoad`;
  - your script;
  - a keyboard handler;
  - an event handler;
  - one of LPDFR's callbacks.

  ViceHook runs all of these on the game's script thread. Never call LPDFR from a thread of your own.
- **Nothing waits**, except `spawnPed` and `spawnVehicle` (a few frames). Calls that change the world are queued and run on LPDFR's script the same frame: stop, arrest,
  pursuit, backup, offer a callout, notify, radio. Called from `LpdfrPluginLoad` or one of LPDFR's callbacks, they
  run at once. The events tell you how it went.
- **LPDFR's callbacks may wait.** They run on LPDFR's script, so you may make peds and vehicles there with ViceHook's
  `spawnPed` / `spawnVehicle`, which wait a few frames. Keep it short: LPDFR does nothing else meanwhile. These
  callbacks aren't guarded the way ViceHook guards scripts, so a crash in one takes the game down. Test them.
- **Reloads and turning off.** Insert reloads LPDFR and its plugins, and the player can turn a plugin off under
  Plugins in the police menu. Either way LPDFR cleans up after you:
  - your callout in progress ends, and your `onEnded` runs;
  - LPDFR calls your `LpdfrPluginUnload`;
  - your scripts end;
  - your `subscribe`d events, menu rows and callouts go, those from `registerCalloutsIni` too;
  - **the people and vehicles you made with `spawnPed` / `spawnVehicle`, or `track`ed, are removed.**

  The new LPDFR then loads your DLL again from a fresh copy: plugins are loaded from copies in
  `%TEMP%\LPDFR\plugins`, so you can replace the file while the game runs. Undo anything else you set up in
  `LpdfrPluginUnload`, such as keyboard handlers, threads of your own, or events you subscribed to with ViceHook's
  `eventSubscribe` directly.
- **Versions.** `LPDFR_API_VERSION` is 1 and stays 1: new functions are only ever added to the end of the table. Before
  you call one that was added later, check that the player's LPDFR has it: `LPDFR_HAS(api, takeScreen)`. Structs you
  pass in start with `size`: set it to `sizeof(the struct)`.

## The C API

`lpdfrApi()` returns the table, or `NULL` while LPDFR isn't loaded. In C++, every `lpdfr::` helper does nothing, or
returns 0 or `""`, in that case.

Entities are `LpdfrEntity`: 16 bytes, the same layout as ViceHook's `Entity` / `Ped` / `Vehicle`. In C++, the
helpers take ViceHook's types directly.

Functions that return text write it into `buf` and always end it with a NUL. They return the full length; in C++,
they return a `std::string`.

### LPDFR and the player

| Function | C++ | |
|---|---|---|
| `modVersion()` | `lpdfr::modVersion()` | `"0.9.12"` |
| `isOnDuty()` | `lpdfr::onDuty()` | |
| `getStatus()` | `lpdfr::status()` | an `LpdfrStatus`, below |
| `isAvailable()` | `lpdfr::available()` | 10-8 with nothing to deal with for a minute: what dispatch waits for before a call or a crime on patrol |
| `getCallsign(buf, cap)` | `lpdfr::callsign()` | `"1-Robert-27"` |
| `getDepartment(buf, cap)` | `lpdfr::department()` | `"Lummox County Sheriff's Office"` |
| `getDepartmentKey(buf, cap)` | `lpdfr::departmentKey()` | `"Lummox_Co__Sheriff"`, stable, for code |
| `getDistrict(at, buf, cap)` | `lpdfr::district(x, y, z)` | `"Little Havana"` |
| `getPatrolCar()` | `lpdfr::patrolCar<Vehicle>()` | `{0,0}` when there's none |
| `getPartner()` | `lpdfr::partner<Ped>()` | `{0,0}` when there's none |

`LpdfrStatus` matches the status bar:

| Value | Name | Status bar |
|---|---|---|
| 0 | `OFF_DUTY` | |
| 1 | `PATROL` | 10-8, available |
| 2 | `BUSY` | 10-6 |
| 3 | `DISPATCHED` | a call is being offered |
| 4 | `EN_ROUTE` | |
| 5 | `ON_SCENE` | |
| 6 | `TRAFFIC_STOP` | 10-11 |
| 7 | `FELONY_STOP` | 10-11, high risk |
| 8 | `DETAINED` | someone detained on foot |
| 9 | `CUSTODY` | 10-15 |
| 10 | `PURSUIT` | |
| 11 | `EMERGENCY` | 10-99, until the player goes 10-8 |

### On screen and on the radio

| Function | |
|---|---|
| `notify(text)` | a notice on the right |
| `showReport(tag, title, body, accent)` | a report card, like a K9 alert or a court result. `body` has lines separated by `\n`; `accent` is `0xRRGGBBAA`, or 0 to pick one. C++: `lpdfr::report(tag, title, {lines}, accent)` |
| `radio(text)` | dispatch says it: spoken if voices are on, and captioned |
| `log(plugin, text)` | a line in `lpdfr.log` with your plugin's file name |

### People and vehicles

| Function | |
|---|---|
| `isStopped(ped)`, `isInCustody(ped)`, `isSuspect(ped)` | |
| `stopPed(ped)` | detain someone on foot, or pull a driver over |
| `arrestPed(ped)` | cuffed, in the player's custody. The player has to be on foot at arm's length and the person out of their vehicle; if not, the player is told so and nobody is arrested |
| `releasePed(ped, cited)` | let someone stopped or in custody go, with or without a citation |
| `markSuspect(ped, 1/0)` | backup and the partner treat them as a threat, or no longer |
| `setPersonRecord(ped, &record)` | what running their ID shows: name, warrant, blood alcohol, armed, attitude, licence. Fields left unset keep LPDFR's own |
| `addCharge(ped, "Resisting arrest")` | added to what they're booked for |
| `getPersonName(ped, buf, cap)` | their full name, known to the player or not |
| `setVehicleRecord(vehicle, stolen, contraband)` | what running the plate and searching the car find. `0` leaves what LPDFR makes of the car itself |

`LpdfrPersonRecord` fields, with the value that means "unset":

| Field | Unset | |
|---|---|---|
| `firstName`, `lastName` | `NULL` | |
| `warrant` | `NULL` | `""` clears it; any other text is the warrant |
| `bloodAlcohol` | `< 0` | 0.08 and over is over the limit |
| `armed` | `-1` | 1 means they carry a gun, which a pat-down finds |
| `attitude` | `-1` | 0 calm, 1 nervous, 2 hostile |
| `licence` | `-1` | 0 valid, 1 suspended, 2 expired, 3 none |

### Pursuits and backup

| Function | |
|---|---|
| `startPursuit(ped, reason)` | a pursuit of that person; call it again to add another |
| `isPursuitActive()`, `isInPursuit(ped)` | |
| `endPursuit(outcome)` | |
| `requestBackup(type)` | `LPDFR_BACKUP_PATROL_CODE2`, `_CODE3`, `_SWAT`, `_AIR`, `_EMS`, `_TRANSPORT`, `_K9`, `_TOW` (tows the vehicle the player is looking at). With an ambulance already on its way, `_EMS` only tells the player how far off it is; a second one comes when you ask again within about 30 seconds, or when more than two people need a medic |
| `getBackupCount()` | police units with the player; EMS isn't counted |

### Callouts

| Function | |
|---|---|
| `registerCalloutsIni(ini, source)` | calls written in the [callouts.ini format](CALLOUTS.md); returns how many were added. They go with your plugin when it's unloaded or turned off |
| `registerCallout(plugin, &callout)` | a callout your code runs (below); 1 when added. The same id again replaces it |
| `removeCallout(id)` | |
| `offerCallout(id, why, cap)` | dispatch offers it now. From your own script it's queued: it returns 1, and the `lpdfr.callout.offered` or `lpdfr.callout.refused` event says how it went. From one of LPDFR's callbacks it runs at once: 0 and a reason when it can't (off duty, busy with a call, the player is busy, unknown id) |
| `endCallout(outcome)` | ends the call in progress, whichever it is. From one of LPDFR's callbacks it ends at once: your `onEnded` runs before `endCallout` returns. In C++ the callout object stays valid until the method that called it returns |
| `getCallout(&info)` | the call in progress; 0 when there's none |
| `addCalloutSuspect(ped)` | that person is one of the call's suspects: blipped, and the call knows when they're arrested, escape or die. Works for LPDFR's own calls too |

### A callout of your own

LPDFR deals with:
- dispatch: your call is offered with the others, by weight;
- the radio, the status bar, the waypoint and the blip;
- telling you when the player is close and when they've arrived;
- closing the call.

You make the scene and decide what happens.

```cpp
class StoreRobbery : public lpdfr::Callout
{
  Ped robber{};

public:
  bool onApproach(const LpdfrCalloutInfo& call) override // ~170 m away, the area is loaded
  {
    Vector3 at{call.scene.x, call.scene.y, call.scene.z};
    if (!spawnPed(lpdfr::localPedModel(), at, 0.f, &robber))
      return false; // the call ends as "Nothing found"
    lpdfr::addCalloutSuspect(robber);
    return true;
  }
  void onScene(const LpdfrCalloutInfo&) override { lpdfr::startPursuit(robber, "Armed robbery"); }
  void onEnded(const LpdfrCalloutInfo&, const std::string& outcome) override { /* delete what you made */ }
};

lpdfr::CalloutOptions o;
o.code = 3;
o.weight = 6;   // LPDFR's own calls are 2 to 12; 0 means only when you offer it
o.autoEnd = true; // ends by itself once every suspect is dealt with
lpdfr::registerCallout<StoreRobbery>(g_module, "mymod_robbery", "Store robbery|Robbery in progress",
                                     "An alarm went off at a store in {district}.", o);
```

The callbacks run in this order. All are optional, and in C they are fields of `LpdfrCallout`:

| Callback | When | |
|---|---|---|
| `canOffer` | before it's offered | 0: not now, and dispatch tries another call |
| `pickScene(&at, &heading)` | before it's offered | return 1 with a spot to choose it yourself; 0 lets LPDFR pick a street the player's callout distance away |
| `onOffered` | dispatch offers it | |
| `onAccepted` | the player responds | |
| `onApproach` | the player is about 170 m away and the area is loaded | make the scene and add the suspects. Return 0 if you couldn't |
| `onScene` | the player arrived | within 35 m of the first suspect, or of the scene if there's none |
| `onTick` | every frame from `onApproach` to the end | |
| `onEnded(outcome)` | the call is over | also when it's declined, times out or the player goes off duty. Delete or release what you made; LPDFR lets go of the suspects you added |

With `autoEnd`, the call ends once every suspect you added is arrested, escaped, dead or released. Without it, or with
no suspects, call `endCallout(outcome)` yourself. Title and details can hold variants (`A|B|C`) and placeholders:
`{district}`, `{place}`, `{direction}`, `{distance}`, `{callsign}`.

### The police menu

```cpp
lpdfr::MenuOptions m;
m.visible = [] { return lpdfr::onDuty(); };         // optional
m.value = [] { return std::string("ON"); };         // optional: shown on the right
int id = lpdfr::addMenuItem(g_module, "My plugin: do it", "What it does.", [] { /* ... */ }, m);
lpdfr::removeMenuItem(id);
```

Plugin rows appear on the **Plugins** page of the police menu, both on duty and off, in the order they were added. In C, use `LpdfrMenuItem`. The
callbacks run on LPDFR's script.

### The light bar and the siren

For plugins that work the siren. These were added after 0.9.6: check `LPDFR_HAS(api, getLightBar)` first. The C++
helpers do nothing, or say there is none, in an older LPDFR.

| Function | C++ | |
|---|---|---|
| `getLightBar(&car)` | `lpdfr::lightBar(&car)` | the stage of the emergency vehicle the player drives: `0` off, `1` lights only, `2` lights and siren. `-1` when they drive none, or with `lightbar=0` |
| `setLightBar(stage)` | `lpdfr::setLightBar(stage)` | puts it on a stage at once. The siren button goes on from there. Lights a plugin switched off stay off when the player gets out |
| `takeSiren(plugin, 1)` | `lpdfr::takeSiren(self)` | your plugin sounds the siren: the game's own stays silent at every stage. `0` gives it back, as does unloading your plugin |
| `getPromptKey()` | `lpdfr::promptKey()` | the key that answers the Action prompt on screen (`E`), `0` with none |
| `shareKey(plugin, vk)` | `lpdfr::shareKey(self, vk)` | a key the player holds for your plugin (a horn). An LPDFR action on the same key is then done by a tap shorter than `LPDFR_SHARED_TAP` (0.25 s), as the key is let go. `0` ends it |
| `isMenuOpen()`, `closeMenu()` | `lpdfr::menuOpen()`, `lpdfr::closeMenu()` | the police menu: close it from your row before you open a menu of your own |
| `isTyping()` | `lpdfr::typing()` | a name or a plate is being typed on the MDT: ignore your own keys until it's `0` (since 0.9.8) |
| `takeScreen(plugin, 1)` | `lpdfr::takeScreen(self)` | the screen and the buttons are your plugin's, for a page or a close-up of its own: LPDFR draws nothing and does nothing with a key or a pad button until you give it back with `0`. Its notices wait; an open police menu or MDT is closed and doesn't come back by itself. Unloading your plugin gives it back too (added after 0.9.11) |
| `getOfficers(out, cap)` | `lpdfr::officers<Ped>()` | the officers with the player: their partner first, then everybody a backup unit brought. Returns how many there are, also when `cap` is less (added after 0.9.11; the C++ helper gives only the partner in an older LPDFR) |
| `bodyCamera(plugin, &camera)` | `lpdfr::bodyCamera(self, on, recording, buffered, officers)` | your plugin is the player's body camera, and this is how it is now: [below](#a-body-camera) (added after 0.9.11) |

Go by `getLightBar` every frame: the siren button and the off key change the stage too. A second tap counts once it
can't be a quick double tap any more (`lightbar_quick_off`).

### A body camera

In career mode a complaint about the player is weighed on what people saw. With a body camera, it's weighed on what
happened: LPDFR keeps the last minutes of who came at the player, who gave up, warnings, shots and medics, and puts
what was on the camera with the complaint. It can clear the player, and it can prove the complaint.

Call `bodyCamera` when something changes and about once a second:

```cpp
lpdfr::bodyCamera(g_module, on, recording, 30.f, 1);
```

- `on`: it's worn and switched on. With it off, LPDFR acts as if there were no camera. On but not `recording` when
  something happened is noted as well: *your body camera wasn't recording*.
- `buffered`: the seconds before a recording starts that are kept with it (30 on most real ones).
- `officers`: `0` the others wear none, `1` they wear one, `2` and theirs are recording. When the player's camera missed
  it, an officer's who stood near enough to see it counts.

`bodyCamera(plugin, NULL)` takes it off. So does unloading your plugin.

### Helpers

| Function | |
|---|---|
| `modelKey("a_m_y_beach_01")` | a model's 64-bit key, for ViceHook's `spawnPed` / `spawnVehicle` |
| `localPedModel()` | the model of someone around the player (0 when nobody's near), so the people you make look local |
| `spawnPed(plugin, model, at, heading)`, `spawnVehicle(...)` | makes a person or vehicle that LPDFR removes when your plugin is reloaded or turned off. The heading is in degrees. These wait a few frames, so call them from your script or LPDFR's callbacks. C++: `lpdfr::spawnPed<Ped>(self, model, x, y, z, heading)` |
| `track(plugin, entity)`, `untrack(entity)` | something you made another way is cleaned up with the rest, or no longer is |
| `localVehicleModel()` | a car model from the traffic around the player |
| `subscribe(plugin, event, handler, ctx)` | LPDFR's events (below), at the start of the next frame. A `*` at the end takes every event that begins that way: `"lpdfr.ped.*"`, or `"lpdfr.*"` for all of them (requests from other mods included). LPDFR drops them when it unloads your plugin. C++: `lpdfr::subscribe(self, event, [](const std::string& json) {...})`, and `lpdfr::field(json, "name")` reads a field |
| `unsubscribe(id)` | |

## Events

LPDFR sends these on ViceHook's event bus.
- Plugins: `subscribe` (above).
- Lua: `vh.on("lpdfr.ped.arrested", function(name, v) ... end)`.

Entities are text, `"AAAAAAAAAAAAAAAA:BBBBBBBBBBBBB"`: send them back as they are. `lpdfrEntityParse` (C) turns one
into an `LpdfrEntity`.

| Event | JSON |
|---|---|
| `lpdfr.ready` | `{"version", "api"}`: LPDFR has loaded, so register now |
| `lpdfr.duty.on` | `{"department", "department_key", "callsign"}` |
| `lpdfr.duty.off` | `{}` |
| `lpdfr.status` | `{"status", "name", "on_duty", "available", "callsign", "department", "department_key", "district", "backup", "custody"}`, whenever the status changes, and in answer to `lpdfr.status.get` |
| `lpdfr.ped.stopped` | `{"ped", "name", "traffic"}` |
| `lpdfr.ped.released` | `{"ped", "name", "cited"}` |
| `lpdfr.ped.arrested` | `{"ped", "name", "by_officer"}` |
| `lpdfr.ped.booked` | `{"name", "charges": [...], "how"}`, where `how` is `"station"`, `"transport"` (sent as the car pulls away) or `"hospital"` |
| `lpdfr.pursuit.started` | `{"ped", "reason", "in_vehicle"}` |
| `lpdfr.pursuit.ended` | `{"outcome"}` (`"Cancelled"` when you die or go off duty during it) |
| `lpdfr.backup.requested` | `{"type"}`: `code2`, `code3`, `swat`, `air` or `ems` |
| `lpdfr.shots_fired` | `{"district"}`: the player is 10-99 |
| `lpdfr.patrol_crime` | `{"kind", "suspect"}`: a crime on patrol started (speeder, drunk driver, fight, bag snatch, carjacking) |
| `lpdfr.court.verdict` | `{"name", "outcome", "detail"}` |
| `lpdfr.callout.offered` | `{"id", "title", "district", "distance", "code"}` |
| `lpdfr.callout.refused` | `{"id", "why"}` |
| `lpdfr.callout.accepted` | `{"id", "title"}` |
| `lpdfr.callout.on_scene` | `{"id", "title", "x", "y", "z", "suspects"}` |
| `lpdfr.callout.twist` | `{"id", "event"}` |
| `lpdfr.callout.suspect` | `{"id", "outcome"}` |
| `lpdfr.callout.ended` | `{"id", "title", "outcome"}` |
| `lpdfr.callouts.registered` | `{"source", "count"}` |
| `lpdfr.callouts` | `{"ids": [...]}`, in answer to `lpdfr.callouts.list` |

## Requests over the bus

These are for Lua and JS mods, since they can't call the C API. Plugins can send them too. Each request does what the
C function of the same name does.

| Event | JSON |
|---|---|
| `lpdfr.status.get` | `{}`: LPDFR answers with `lpdfr.status` |
| `lpdfr.notify` | `{"text"}` |
| `lpdfr.radio` | `{"text"}` |
| `lpdfr.report` | `{"tag", "title", "body", "accent"}` |
| `lpdfr.backup.request` | `{"type"}`: `code2`, `code3`, `swat`, `air`, `ems`, `transport`, `k9` or `tow` |
| `lpdfr.ped.stop` / `lpdfr.ped.arrest` | `{"ped"}` |
| `lpdfr.ped.release` | `{"ped", "cited"}` |
| `lpdfr.ped.suspect` | `{"ped", "suspect"}` |
| `lpdfr.ped.charge` | `{"ped", "charge"}` |
| `lpdfr.pursuit.start` | `{"ped", "reason"}` |
| `lpdfr.pursuit.end` | `{"outcome"}` |
| `lpdfr.callout.add_suspect` | `{"ped"}` |
| `lpdfr.callouts.register` / `.remove` / `.offer` / `.end` / `.list` | see [CALLOUTS.md](CALLOUTS.md) |

Callouts run by code (`registerCallout`) are for C and C++ plugins only. Lua mods can register calls in the
callouts.ini format, offer them, and add suspects to the call in progress.

## Licence

LPDFR is GPL-3.0. The interface headers `lpdfr.h` and `lpdfr.hpp` may also be used under the MIT licence, so a plugin
of any licence can include them.
