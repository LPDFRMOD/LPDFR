# Customising

## Callouts (`callouts.ini`)
59 calls ship with LPDFR, from suspicious persons and DUIs to burglaries, carjackings, bar fights, people in
crisis, getaway cars and street takeovers. Each call has text that varies, a number of suspects, how likely
they are to comply, run or fight, and **twists** (an accomplice shows up, a suspect pulls a gun).

Change any call, turn it off, or add your own in `callouts.ini`, or drop callout packs into `lpdfr\callouts\`:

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

Then **Settings > Calls and patrol > Reload callouts.ini**, or `lpdfr reload` in the ViceHook console. Other mods can register,
offer and follow calls through ViceHook's event bus. The full format, every twist and the API:
**[Callouts format and API](../CALLOUTS.md)**, with an example pack and a Lua mod in `docs/examples`.

## Duty loadout (`duty_loadout`)
A list of slots separated by commas. Each slot is a list of weapon hashes separated by `/`: the first one the
game accepts is given. The default gives the Klose K17 (falling back to the K17 MCD, Service Pistol or
Compact Pistol), the Coil Shocker taser, a baton and a flashlight.

The K17 then gets its **weapon light** (Tactical frame and Brighthour Compact light), fitted through the
game's own inventory as Kerosene does it (`duty_weapon_light = 0` turns that off). The light switches on by
itself while you aim and off when you lower the gun (`aim_light = 0` turns that off; a light you switched on
yourself is left alone).

## Uniforms
Pick one when you go on duty: officer, motorcycle, tactical or air unit, male or female, or your own
clothes. Your own character waits hidden and comes back when you go off duty.

## The console (ViceHook)
- `lpdfr`: starts LPDFR (when **Start with the game** is off);
- `lpdfr off`: stops it and cleans up;
- `lpdfr reload`: reads the settings and callouts again (some are only read when
  LPDFR starts: [which ones](Settings.md)).
