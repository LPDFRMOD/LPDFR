# On-screen UI

LPDFR draws its own interface over the game with ViceHook's overlay. It was remade in 0.3.0 to look
cleaner and to show you what matters at a glance.

<p align="center"><img src="../menu.svg" alt="The police menu: main page, radio, settings and shift report" width="100%"></p>

## The status bar

<img src="../ui/hud.svg" alt="The status bar through a call, with radio traffic" width="100%">

A strip along the top of the screen while you're on duty:
- your badge, department and callsign;
- a status pill: **ON PATROL** (green), **DISPATCH** (amber, pulsing: a call is waiting), **EN ROUTE** (blue),
  **ON SCENE** (red), **PURSUIT** (flashing red and blue) or **10-6** (grey), with a flash when it changes;
- the call or the chase, the district and the distance (and the button to respond to a waiting call);
- chips for people in custody and units with you, and your shift clock;
- a light bar along its bottom on Code 3 calls and in pursuits;
- a hint sliding out underneath when there's something to do (book your suspects, a transport on its way).

## Radio transmissions
Dispatch talks on a handheld-radio card at the top left: CH 1 · DISPATCH, signal bars, a red TX light and a
waveform while the message comes in, typed out in green. Up to three stack, newest on top, and fade away.

## Talking to people

<img src="../ui/traffic-stop.svg" alt="Name plates, push to talk, subtitles and prompts on a traffic stop" width="100%">

What people say shows as a subtitle above the prompt bar: your question in small type, their name in the colour
of their mood (green calm, amber nervous, red hostile, blue for officers) and what they say, typed out. Notes such
as "(They confess.)" follow underneath.

## Notifications
Other messages slide in as small cards on the right.

## The Leonida driver license

<img src="../ui/papers.svg" alt="The Leonida licence and plate" width="100%">

When someone shows you their ID, their license slides in: LEONIDA over a sunset and a palm, DRIVER LICENSE (or
IDENTIFICATION CARD if they have no license), portrait and ghost photo, the number, name, a Vice City address,
date of birth, issue and expiry dates, sex, height, eyes, class, organ donor and a signature, with a hologram
sheen. Whether it's valid is for dispatch to tell you.

## The Leonida license plate
Running a plate shows it, with the characters that are on the car: LEONIDA across the top, the characters in green split by an orange sun, the county
and THE VICE STATE along the bottom, and the registration sticker in the corner (red and out of date when the
registration has lapsed). Dispatch's answer comes over the radio.

On an explicit **Run the plate** check, LPDFR uses the car's fitted plate style to select locally installed artwork.
The number still comes from the same plate lookup as dispatch. Unknown styles and missing images use the built-in
plate display. The radar and automatic reader keep their existing display.

To use your own artwork, put it under `mods/lpdfr/cards/`. The person card takes `license.png` or `idcard.png` and
optional portraits named `man.png`, `woman.png`, `man_cut.png` and `woman_cut.png`, plus an optional `donor.png`.
The plate backgrounds go in `cards/plates/` under the style names in `src/platestyles.inc`. A numbered style uses
`plate-<number>.png`. A local `cards/plates.txt` can map a part ID to a different filename stem, one hex ID and
stem per line. The plate glyph atlas, `cards/glyphs.png`, uses 80 × 152 cells for `A–Z`, `0–9` and `-`, with
rows for black, green, white, red, blue and yellow. Restart the game after adding or changing artwork.

## Name plates
A card over the head of the person you deal with:
- **a coloured edge and tag:** SUSPECT (amber), HOSTILE or FLEEING (red), VICTIM (green), OFFICER (blue),
  CUSTODY (grey);
- **their name** (once you know it) and a line under it: their status ("Pulled over", "In custody,
  following") and the button to talk to them;
- **a pointer** down at them. The person you're facing gets an outline.

Plates get smaller and fainter with distance, so the closest people stand out.

## Finding the people on your call
On a call, everyone involved gets a plate, even while you're driving. Anyone off screen or more than 120 m
away shows as a **marker at the edge of the screen** in their direction, with their tag and distance
("> VICTIM 45 m"). Turn towards the arrow to find them.

## Button prompts
Prompts are drawn as the real buttons of what you're using:
- **Xbox controller:** coloured A B X Y, bumpers, triggers, sticks, the D-pad with the pressed direction lit,
  View and Menu;
- **PlayStation controller:** cross, circle, square and triangle in their colours, L1/R1 and L2/R2;
- **keyboard and mouse:** key caps with the key's name (arrows as arrows) and a mouse with the button lit.

Combos show as a row ("LT + D-pad →"). The prompts follow the device you touched last: press any key or
move the mouse and they show keys; press any pad button or move a stick and they show the pad.
`prompts = keyboard` or `pad` in [`lpdfr.ini`](Settings.md) fixes one; `show_prompts = 0` hides them.

They appear in the prompt bar at the bottom of the screen, the menu footer and on name plates.

## The command panel
Hold **LT** (right mouse) near someone: a panel on the right with their name, status and what you can do,
the likeliest first. See [Controls](Controls.md#the-command-panel).

## The police menu

<img src="../menu.svg" alt="The police menu" width="100%">

Tabs for duty, the radio, the police computer, settings and controls. Rows show their value on the right
(change it with ← →), and a description of the selected row shows underneath.

## The MDT

<img src="../ui/mdt.png" alt="The MDT's Plates tab: the cars around you, one of them run" width="100%">

The laptop in your patrol car works. Park, press **I** (on a pad **LT + B**, or pick **MDT** in the police menu) and the
camera goes from your eyes to its screen. Its tabs:

- **Dispatch**: your status, the call waiting for you and the one you're on, other units' calls.
- **People**: search a name among everyone you've run, stopped or arrested, the BOLOs and the criminal files. Pick someone
  you've stopped to run their name without the radio, or to get to their commands.
- **Plates**: the cars around you with their plates. Pick one, or type a plate, to see its owner, registration, insurance
  and whether it's stolen.
- **BOLOs**, **Units** (backup, K9, medics, a transport), **Custody**, **Court** and **My shift**.

| | Keyboard and mouse | Controller |
| --- | :---: | :---: |
| Move, select, back | arrow keys, Enter, Esc, or click | D-pad or left stick, A, B |
| Next tab | **Tab**, ← → | D-pad ← → |
| Pointer | mouse | right stick, A clicks |
| Search | ↑ to the box (or click it), then type | ↑ to the box, A: letters come up on the screen |
| Close | **I**, or Esc on the first page | **LT + B**, or B on the first page |

**Everything else is still yours** while it's up: the gas, lights and siren, push to talk, the radar and LPDFR's other keys.
The keyboard types only while the highlight is on a search box. Radio messages show under the screen.

**Reach for your gun** (aim, fire or open the weapon wheel) and the MDT is out of your way at once. Let go without firing and
it comes back on the page you were on; fire and it stays closed.

It closes when you drive off. In a car without a laptop it comes up as a panel instead (`mdt_camera = 0` in `lpdfr.ini`
makes it one in every car, `mdt_key` and `mdt_pad` change the key and the button).

## Toasts and notifications
Short messages under the HUD for things you need to read (a person's answer, ID results, what you said
with voice commands), and the game's notification feed for dispatch.
