# VCPDFR

A police mod for **GTA VI story mode**. Go on duty, respond to callouts from dispatch, stop and
question people, run their names for warrants, make arrests and call nearby officers for backup.

VCPDFR is a ViceHook plugin (`VCPDFR.asi`). It is made for game build Xbox Series 1.0.2.1.

## Features

- **Duty**: clock in at the locker room of the Hamlet Police Department (marked on the map, press
  **E** there). Go off duty anywhere. While on duty your wanted level stays at zero.
- **Callouts**: dispatch sends you calls near you: suspicious person, assault in progress, armed
  suspect, stolen vehicle and wanted person. Suspects may comply, flee or fight. Aim at a fleeing
  or fighting suspect to make them give up.
- **Stopping people**: stop a pedestrian, or pull over the car in front of you. Ask for ID (name,
  date of birth, license status, warrants), pat them down, order them out of the vehicle or to
  raise their hands.
- **Arrests**: arrested suspects follow you and get into the back of your vehicle on their own.
  Book them to send them to the station, or release them. Issue citations instead of arrests.
- **Backup**: officers near you join you, follow you, ride with you and fight hostile suspects.
- **Shift report**: arrests, citations, calls and stops for this shift and your whole career.

## Install

1. Install ViceHook into your port's `mods` folder (for example `larp\mods`).
2. Copy `VCPDFR.asi` into that same `mods` folder.
3. Start the game and load story mode. VCPDFR loads idle and changes nothing in the world.
4. Open the ViceHook console (` key) and type `vcpdfr` to start it. A notification shows the menu
   key. `vcpdfr off` stops it again. After a plugin reload (Insert) it is idle again.

VCPDFR creates `mods\vcpdfr\` for its settings (`vcpdfr.ini`) and log (`vcpdfr.log`).

## Controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Open / close the police menu | **F5** | **RB + D-pad right** |
| Move | Arrow keys or Num 8 / Num 2 | D-pad up / down |
| Change a value | Arrow left / right | D-pad left / right |
| Select | Enter or Num 5 | A |
| Back | Backspace or Num 0 | B |

The menu key can be changed with `menu_key` in `mods\vcpdfr\vcpdfr.ini` (a Windows virtual-key
code, for example `116` for F5).

## Playing

1. Go to the locker room of the Hamlet Police Department (the police blip on the map) and press
   **E** to go on duty.
2. Wait for dispatch, or choose **Request a callout**. When a call comes in, open the menu and
   choose **Respond**. The suspect is marked on the map.
3. To talk to someone, face them (or aim at them, or drive behind their car) and choose
   **Interact** in the menu.
4. Arrest a suspect, then **Book suspect** to finish the arrest.

## Build

Run `build.bat` (Visual Studio 2022 or its Build Tools with "Desktop development with C++").
The output is `build\VCPDFR.asi`. The ViceHook SDK is included in `sdk\vicehook`.

## License

Copyright (c) 2026 TheLinuxChoice. GNU General Public License v3.0, see `LICENSE`. The ViceHook SDK in `sdk\vicehook` keeps its own license (MIT, with the native
database under CC BY 4.0, see `sdk\vicehook\NOTICE.md`).
