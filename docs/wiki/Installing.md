# Installing

> [!IMPORTANT]
> **Get the newest [ViceHook](https://github.com/0x000NULL/vicehook/releases/latest) first, also when you're updating LPDFR.** You need
> **0.36.0 or newer**, and it isn't in LPDFR's zip.

## What you need
- GTA VI **Xbox Series build 1.0.2.1**, running on PC through a port such as **VODKA** or **larp**.
- **[ViceHook](https://github.com/0x000NULL/vicehook/releases)**, the newest one: **0.36.0 or newer**. With an older
  one the menu and hints blink while a unit's car is being made (before 0.34), and the plate reader can't read the plates that
  are on the cars (before 0.21). It isn't in LPDFR's zip.
- Windows 10 or 11. Voice commands use Windows' own English speech recognition ([if it doesn't hear you](Voice-Commands.md#if-it-doesnt-hear-you)).

## Install
1. Close the game. Download `ViceHook-<version>-windows-x64.zip` from the
   [newest ViceHook release](https://github.com/0x000NULL/vicehook/releases/latest), and copy `bin\ViceHook.dll` from it into the
   port's mods folder, over the old one. The first line of `mods\ViceHook.log` says which version you have. That folder is wherever
   your `ViceHook.dll` is now. The first time, it's:
   - **VODKA:** the folder `mods` next to `vodka.exe`. Make it if it isn't there.
   - **larp:** `%LOCALAPPDATA%\larp\mods` (paste that into Explorer's address bar), or `mods` next to `larp.exe` if you have one.
2. Download `LPDFR-<version>.zip` from the [releases page](https://github.com/LPDFRMOD/LPDFR/releases)
   and unpack it anywhere.
3. Copy `LPDFR.asi` from the zip into the mods folder, and the zip's `cards` folder into `mods\lpdfr\` (make that folder if it isn't there yet).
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
| `plugins\` | LPDFR plugins (`*.dll`). **Plugins** in the police menu shows which ones loaded and turns each one on or off. To remove one, delete its file. |
| `cards\` | The pictures of the driver license and the license plates. See [On-screen UI](On-Screen-UI.md#the-pictures-and-your-own). |
| `lang\` | Translations (`*.tsv`). See [Translating](Translating.md). |
| `voices\` | Saved ElevenLabs lines, if you use ElevenLabs. |
| `career.ini` | Career mode: your rank, certifications, what you've unlocked, discipline. |
| `criminals.txt`, `town.txt` | People you've dealt with, and what the neighborhood remembers. |
| `lpdfr.log` | What LPDFR did. Send it with bug reports. Past 5 MB it goes on in a new one, and the old one is `lpdfr.log.old`. |

## Updating
Update ViceHook first (step 1 above), then replace `LPDFR.asi` and `lpdfr\cards\` with the new ones. Your `lpdfr.ini` is kept. ViceHook can reload plugins while the game
runs, and LPDFR picks up where it was.

## Removing
Delete `LPDFR.asi`. Delete `mods\lpdfr\` too if you don't want to keep your settings and stats.

## Works with
LPDFR is tested alongside **Kerosene**, **GoreVI** and **BrutalFistfightsVI**. If you also run
**Lightbar** (VISE) or **CopHolster**, turn off LPDFR's own version (`lightbar = 0`, `duty_holster = 0`)
so the two don't both react to the same button.
