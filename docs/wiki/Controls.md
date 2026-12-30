# Controls

LPDFR works fully with a controller or with keyboard and mouse. On a controller, LPDFR's actions are
**LT + D-pad**. On duty, the D-pad, A and B are kept from the game while you hold LT; off duty only the
menu's own button is.

## The main actions

| Action | Keyboard | Controller |
| --- | :---: | :---: |
| Police menu | **M** | **LT + D-pad →** |
| Interact: talk to the person you face or aim at | **Y** | **LT + D-pad ↑** |
| Pull over the car in front of you, or open the traffic stop (from your car: the loudspeaker) | **B** | **LT + D-pad ←** |
| Radio: answer a call, backup, pursuit units, transport | **T** | **LT + D-pad ↓** |
| Prompts in the world (locker room, motor pool) | **E** | **LT + A** |
| Push to talk: speak to dispatch or the person in front of you | hold **K** | hold **R3** |
| Lights and siren off at once (in an emergency vehicle) | **O** | |
| [MDT](On-Screen-UI.md#the-mdt), the laptop in your patrol car (parked, on duty) | **I** | **LT + B** |
| Traffic radar and plate reader on / off (driving, on duty) | **J** | radio page, or say "radar on" |
| Lock / unlock the radar's front target | **L** | radio page, or say "lock it" |

## Menus
| | Keyboard | Controller |
| --- | :---: | :---: |
| Move | ↑ ↓ (or Numpad 8 / 2) | D-pad or left stick |
| Select | Enter | A |
| Back | Backspace or Esc | B |
| Change a value | ← → | D-pad ← → |

## The command panel
Hold **LT** (keyboard: hold the **right mouse button**) near someone. A panel on the right lists what you
can do with them right now, the likeliest first:
- **D-pad ↑ / ↓** (arrow keys) picks a command;
- **A** (Enter) does it;
- **D-pad →** opens everything else for that person.

| Situation | Commands |
| --- | --- |
| Someone on the street | Stop, Hands up, Ask for ID, Ask questions |
| Aiming at someone | Drop it! Hands up! |
| Stopped, on foot | Ask for ID, Ask questions, Cuff, Pat down |
| Stopped, in their car | Ask for ID, Ask questions, Order out, Run the plate |
| In custody | Take by the arm / Let go, Follow me / Stay here, Put in vehicle, Ask questions, Uncuff |
| In custody, in a car | Take out |

### Third eye (optional keyboard and mouse)

In **Settings**, turn on **Third eye (keyboard and mouse)**. While on duty and on foot, hold **Left Alt**
and point at a person or the driver of an occupied vehicle. Pause over the target to settle the list, or
right-click to pin it so you can let go of Alt. Left-click a command, scroll for more rows, or choose
**More...** to open the existing interaction menu. Press **Esc** or right-click a pinned list to dismiss it.
Using the controller closes the mouse overlay and returns to the usual controller controls.

Third eye is off by default. The LT command panel, D-pad navigation, controller prompts and bindings
work as before. The existing right-mouse/arrow-key shortcut also remains available. The mouse list
uses the same target commands and foot-chase restrictions as the command panel. World prompts still
use their existing controls. Third eye requires a ViceHook build with the `raycast` and `keyIsDown` APIs.

## Chasing someone on foot
Within about 3 m of a runner the prompt **Tackle them** comes up: the Context button (LT + A on a controller) brings them
down, and you cuff them right there. With your weapon on them the same button orders them to give up.

The command panel stays shut while you chase someone on foot, so the button can't pick anything else by accident. For
everything else about the runner, press Interact (LT + D-pad ↑).

## Button prompts
Prompts on screen show the buttons of the device you're using: the controller's own buttons (Xbox or
PlayStation) when you use a pad, key caps and the mouse when you use keyboard and mouse. They switch as soon
as you touch the other device. See [On-screen UI](On-Screen-UI.md).

## Rebinding
**Menu → Controls**: pick an action, then press the new key or button (Esc cancels). The keys the menus use
(arrows, Enter, Backspace, Numpad 0, 2, 4, 5, 6 and 8) and 1 to 5 can't be taken, and you're told when a key or
button already does something else in LPDFR. The controller's modifier (LT by default) is `pad_modifier` in
`lpdfr.ini`, where the bindings are saved too (see [Settings](Settings.md)).
The defaults stay clear of F5 to F10 (VODKA and larp hotkeys) and of keys VODKA turns into pad buttons.
