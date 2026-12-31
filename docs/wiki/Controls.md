# Controls

LPDFR works fully with a controller or with keyboard and mouse. On a controller, LPDFR's actions are
**LT + D-pad**. On duty, holding LT keeps the D-pad from the game, **A** while the command panel is up,
and **B** where LT + B opens the MDT. Off duty only the menu's own button is kept.

## The main actions

| Action | Keyboard | Controller |
| --- | :---: | :---: |
| Police menu | **M** | **LT + D-pad →** |
| Interact: talk to the person you face or aim at | **Y** | **LT + D-pad ↑** |
| Pull over the car in front of you, or open the traffic stop (from your car: the loudspeaker) | **B** | **LT + D-pad ←** |
| Radio: answer a call, or open Backup and units (pursuit options, backup, transport) | **T** | **LT + D-pad ↓** |
| Prompts in the world (locker room, motor pool) | **E** | **LT + A** |
| Push to talk: speak to dispatch or the person in front of you | hold **K** | hold **R3** |
| Lights and siren off at once (in an emergency vehicle) | **O** | |
| [MDT](On-Screen-UI.md#the-mdt), the laptop in your patrol car (parked, on duty) | **I** | **LT + B** |
| Traffic radar and plate reader on / off (driving, on duty) | **J** | Your car and gear, or say "radar on" |
| Lock / unlock the radar's front target | **L** | Your car and gear, or say "lock it" |

A call that comes in just as you press the radio button isn't answered by accident: in its first second the button opens
**Backup and units**.

## Menus
| | Keyboard | Controller |
| --- | :---: | :---: |
| Move | ↑ ↓ (or Numpad 8 / 2) | D-pad or left stick |
| Select | Enter | A |
| Back | Backspace or Esc | B |
| Change a value | ← → | D-pad ← → |
| The page before or after (police menu) | Page Up / Page Down, or Tab | tap LB / RB |

Hold a direction and the list goes by faster and faster. While the police menu is open, LB and RB don't reach the game (no weapon
wheel, no handbrake). That needs ViceHook 0.31 or newer; without it they stay the game's and turn no page.

## The command panel
Hold **LT** (keyboard: hold the **right mouse button**) near someone. A panel on the right lists what you
can do with them right now, the likeliest first:
- **D-pad ↑ / ↓** (arrow keys) picks a command;
- **A** (Enter) does it;
- **D-pad →** opens everything else for that person.

| Situation | Commands |
| --- | --- |
| Someone on the street | Stop and Hands up (in a car: Pull over), Ask for ID, Ask questions |
| Aiming at someone, or they have a weapon in their hand | Drop it! Hands up! (until they've given up) |
| Stopped, on foot | Ask for ID, Ask questions, Cuff, Pat down, Field sobriety test (a driver), Issue a citation, Let go with a warning (a driver) or Release |
| Stopped, hands up | The same, with Walk back to me, Stay there (while they walk) and Hands down first |
| Code 5 stop, on foot | Walk back to me, Stay there, Get on your knees, Ask for ID, Ask questions, Cuff, Pat down |
| Stopped, in their car | Ask for ID, Ask questions, Move to a safer place, Copy my car, Order out, Run the plate, Make it a Code 5 stop, Issue a citation, Let go with a warning |
| In custody | What comes next (below), then Take by the arm / Let go of the arm, Ask questions, Charges, Put in vehicle (next to a police car) or Follow me / Stay here. Uncuff is always last |
| In custody, in a car | Take out |
| Somebody of the call you're on | Look them over |
| Anyone | Call medic |
| One of your backup officers | Take my prisoners in (with someone in custody), Release this unit, Release all units |

**What makes sense next is on top:**
- **Grounds for an arrest**, such as *Arrest: active warrant*. While they're still in their car it's **Order out** instead.
- **In custody**, the steps in the order you'd do them: Pat down, Ask for ID, Charges (when there's nothing on file), Put in
  vehicle, Request a transport unit, Tow the vehicle. What you've done drops off the list. At a station **Book suspect**
  comes first, after Charges when there's nothing on file.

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
**Settings > Controls** in the police menu: pick an action, then press the new key or button (Esc cancels). Under **Also** are the keys that are changed
in `lpdfr.ini` instead (push to talk, the MDT, the radar, lights and siren off), each with its setting. The keys the menus use
(arrows, Enter, Backspace, Numpad 0, 2, 4, 5, 6 and 8) and 1 to 5 can't be taken, and you're told when a key or
button already does something else in LPDFR. The controller's modifier (LT by default) is `pad_modifier` in
`lpdfr.ini`, where the bindings are saved too (see [Settings](Settings.md)).
The defaults stay clear of F5 to F10 (VODKA and larp hotkeys) and of keys VODKA turns into pad buttons.
