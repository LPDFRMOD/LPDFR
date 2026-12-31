# Troubleshooting

## Reporting a bug
Open an [issue](https://github.com/LPDFRMOD/LPDFR/issues) and attach:
- `mods\lpdfr\lpdfr.log` (what LPDFR did);
- for a crash, `mods\ViceHook-crash.txt` and `mods\ViceHook.log`;
- what you were doing when it happened.

Remove your `elevenlabs_key` line from anything you share.

## Known issues
- **People speak with Windows (or ElevenLabs) voices**, not the game's own voice lines: the game refused
  every line LPDFR asked it for.
- **Running in uniform** can look a little different from your own character: the uniform is a separate
  character model.
- **A short hitch the moment you call a unit** (about 0.2 s) is the game making the car and its crew.
- **Crashes during fistfights** have been seen with BrutalFistfightsVI and GoreVI installed. The cause isn't
  confirmed.

## Common problems
**Anything odd at all? Look at your ViceHook first.** LPDFR needs the [newest one](https://github.com/0x000NULL/vicehook/releases/latest),
0.36.0 or newer; the first line of `mods\ViceHook.log` says which you have. [How to update it](Installing.md#install). With an
older one a notice says **Your ViceHook is too old** when LPDFR starts.

**LPDFR doesn't start.** Check that `LPDFR.asi` is next to `ViceHook.dll`, and that `auto_start` isn't `0`
(otherwise type `lpdfr` in the ViceHook console). ViceHook 0.32 and newer leave a mod out of the next start when the game
crashed in it: type `mods on LPDFR.asi` in the console to turn it back on, and send us the log of the crash. If no mod
starts at all, look in VODKA's launcher: it has a switch that turns every mod off.

**Buttons in the menu also do things in the game (circle punches, D-pad up takes out the phone).** This happened in
0.9.8 and older on PlayStation controllers the launcher reads directly: ViceHook can't keep those presses from the game.
Newer versions switch the game's own actions off while a menu is up. On an older one, have the launcher read the
controller through SDL. In VODKA: install **SDL3** under **System → Runtimes**, set **Settings → Controls → PlayStation
controller input** to **SDL**, and restart the game. If a button still does both, send `lpdfr.log`: its `pad:` lines say
which action it was.

**The game stutters.** `lpdfr.log` has a `perf:` line every 30 seconds with LPDFR's cost per frame, and a
`slow frame:` line for any frame over 120 ms with what LPDFR was doing just before. ViceHook's own log says
when any plugin takes more than 5 ms a frame. Other mods can be the cause too.

**Police cars look wrong (no light bar, wrong paint).** Set `whole_car_presets = 1` in `lpdfr.ini` and reload LPDFR: the
cars are then dressed the way 0.9.9 did it. Send `lpdfr.log` too: the lines `fleet: ... part by part` say which parts
didn't go on. See [Department vehicles](Department-Vehicles.md).

**Backup stops and goes on its way to you.** Run **Drive test** (Settings > About and testing, on foot beside a road): three patrol cars are
driven past you, each dressed another way, and LPDFR counts how often each one loses its speed. The answer is on screen
and in `lpdfr.log` (`drive test:`).

**Voice commands don't hear me.** See [Voice commands](Voice-Commands.md#if-it-doesnt-hear-you).

**I can't shoot or punch people on duty.** Fixed in 0.3.0. If it happens again, send the
`relationship:` and `uniform:` lines from the log.

**Two police mods.** Remove `VCPDFR.asi`. With Lightbar or CopHolster, set `lightbar = 0` or
`duty_holster = 0`.

## The log, briefly
Each start of LPDFR begins with a line with the date and version. A log past 5 MB is kept as `lpdfr.log.old` and a
new one begun.

| Lines | Tell you |
| --- | --- |
| `backup:` | Units being made, driving in, getting stuck, arriving, fighting. |
| `fleet:` / `parts:` | Police cars being learned and built. |
| `callout` | Calls offered, accepted, how they went. |
| `voice:` | What the recognizer heard. |
| `perf:` / `slow frame:` | Performance. |
