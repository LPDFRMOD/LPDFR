# Installing

## What you need
- GTA VI **Xbox Series build 1.0.2.1**, running on PC through a port such as **VODKA** or **larp**.
- **ViceHook** 0.15 or newer. The release zip includes ViceHook, and its installer puts it in when it's missing.
- Windows 10 or 11. Voice commands use Windows' own English (US) speech recognition, which Windows includes.

## Install
1. Download `LPDFR-<version>.zip` from the [latest release](https://github.com/LPDFRMOD/LPDFR/releases/latest)
   and unpack it anywhere.
2. Run `install.bat` and pick the port's mods folder. If you unpack the zip inside the mods folder, it finds the
   folder by itself. It copies `LPDFR.asi` there and deals with ViceHook:
   - **No `ViceHook.dll` there:** it installs the official ViceHook in the zip, with its licence files.
   - **An older official ViceHook:** it updates it. The old one is kept in `ViceHook-backup\`.
   - **The same or a newer official ViceHook:** kept.
   - **A ViceHook that isn't an official release**, such as another mod's own build: kept, and the installer says
     so. Other mods may need that copy. If LPDFR doesn't start with it, copy `ViceHook\ViceHook.dll` from the zip
     over it.

   To install by hand instead, copy `mods\LPDFR.asi` into the mods folder, and `ViceHook\ViceHook.dll` if you have
   no ViceHook.
3. If you have **VCPDFR**, remove `VCPDFR.asi`: two police mods fight over the same world. LPDFR carries
   your VCPDFR career stats over the first time it runs.
4. Start the game and load story mode. LPDFR starts by itself and shows how to open its menu.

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
