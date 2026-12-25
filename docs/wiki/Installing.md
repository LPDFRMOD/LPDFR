# Installing

## What you need
- GTA VI **Xbox Series build 1.0.2.1**, running on PC through a port such as **VODKA** or **larp**.
- **[ViceHook](https://github.com/0x000NULL/vicehook/releases)** 0.15 or newer. It isn't in LPDFR's zip.
- Windows 10 or 11. Voice commands use Windows' own English (US) speech recognition, which Windows includes.

## Install
1. Download `LPDFR-<version>.zip` from the [latest release](https://github.com/LPDFRMOD/LPDFR/releases/latest)
   and unpack it anywhere.
2. If the port's mods folder has no `ViceHook.dll`, download ViceHook and put it there. If you already have one, keep
   it: other mods may need that copy. Update it only if it's older than 0.15.
3. Copy `LPDFR.asi` from the zip into the mods folder.
4. If you have **VCPDFR**, remove `VCPDFR.asi`: two police mods fight over the same world. LPDFR carries
   your VCPDFR career stats over the first time it runs.
5. Start the game and load story mode. LPDFR starts by itself and shows how to open its menu.

## Where LPDFR keeps its files
Everything is in `mods\lpdfr\`:

| File or folder | What it holds |
| --- | --- |
| `lpdfr.ini` | Settings, key bindings, the police cars it copied, career stats. See [Settings](Settings.md). |
| `callouts.ini` | The calls dispatch can send (written on first run; edit freely). |
| `callouts\` | Extra callout packs (`*.ini`). |
| `plugins\` | LPDFR plugins (`*.dll`). Settings > Plugins shows which ones loaded and turns each one on or off. To remove one, delete its file. |
| `voices\` | Saved ElevenLabs lines, if you use ElevenLabs. |
| `lpdfr.log` | What LPDFR did this session. Send it with bug reports. |

## Updating
Replace `LPDFR.asi` with the new one. Your `lpdfr.ini` is kept. ViceHook can reload plugins while the game
runs, and LPDFR picks up where it was.

## Removing
Delete `LPDFR.asi`. Delete `mods\lpdfr\` too if you don't want to keep your settings and stats.

## Works with
LPDFR is tested alongside **Kerosene**, **GoreVI** and **BrutalFistfightsVI**. If you also run
**Lightbar** (VISE) or **CopHolster**, turn off LPDFR's own version (`lightbar = 0`, `duty_holster = 0`)
so the two don't both react to the same button.
