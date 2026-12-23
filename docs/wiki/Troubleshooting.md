# Troubleshooting

## Reporting a bug
Open an [issue](https://github.com/LPDFRMOD/LPDFR/issues) and attach:
- `mods\lpdfr\lpdfr.log` (what LPDFR did);
- for a crash, `mods\ViceHook-crash.txt` and `mods\ViceHook.log`;
- what you were doing when it happened.

Remove your `elevenlabs_key` line from anything you share.

## Known issues
- **Only Vice City PD** can be chosen for a shift. Other departments are still in progress.
- **People speak with Windows (or ElevenLabs) voices**, not the game's own voice lines: the game refused
  every line LPDFR asked it for.
- **Running in uniform** can look a little different from your own character: the uniform is a separate
  character model.
- **A short hitch the moment you call a unit** (about 0.2 s) is the game making the car and its crew.
- **Crashes during fistfights** have been seen with BrutalFistfightsVI and GoreVI installed. The cause isn't
  confirmed.
- Some behaviours use game functions still being confirmed (the pull-over, pursuit driving, the transport
  unit). Each falls back to something simpler when the game doesn't respond, and the log says which ran.

## Common problems
**LPDFR doesn't start.** Check that `LPDFR.asi` is next to `ViceHook.dll`, and that `auto_start` isn't `0`
(otherwise type `lpdfr` in the ViceHook console).

**The game stutters.** `lpdfr.log` has a `perf:` line every 30 seconds with LPDFR's cost per frame, and a
`slow frame:` line for any frame over 120 ms with what LPDFR was doing just before. ViceHook's own log says
when any plugin takes more than 5 ms a frame. Other mods can be the cause too.

**Backup cars look wrong (no light bar, wrong paint).** Go on duty and walk around the VCPD station lot so
LPDFR can copy a real car. The log should say `fleet: learned a real Police Montagne ...` and, when a unit is
built, `fleet: parts done ... light bar 1`. See [Department vehicles](Department-Vehicles.md).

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
