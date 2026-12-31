# On-screen UI

LPDFR draws its own interface over the game with ViceHook's overlay. It was remade in 0.3.0 to look
cleaner and to show you what matters at a glance.

<p align="center"><img src="../menu.svg" alt="The police menu: the first page, backup and units, your car and gear, and settings" width="100%"></p>

## Two looks
*Settings > Screen > Screen look* has two:
- **Standard**, the one on this page: the status bar, the radio card, the panels.
- **Bare**: only words on the picture, so you see more of the street. What you're doing is down the left side, between the
  game's own bars and the map, with the call, the radio and what comes in under it. The menu is a plain list on the left, and the buttons are at the bottom right. The laptop
  and the start of shift screen get the same plain look.

The driver license, the license plate, the radar and the plate reader are the same in both. In the file it's `screen_look`.

Pause the game, or go to another program, and everything LPDFR draws is gone until you're back (`hide_when_paused = 0` leaves it
where it is).

## The status bar

<img src="../ui/hud.svg" alt="The status bar through a call, with radio traffic" width="100%">

A strip along the top of the screen while you're on duty:
- your badge, department and callsign;
- a status pill: **ON PATROL** (green), **DISPATCH** (amber, pulsing: a call is waiting), **EN ROUTE** (blue),
  **ON SCENE** (red), **PURSUIT** (flashing red and blue), **10-11** (amber: a traffic stop, or someone detained),
  **10-15** (purple: prisoners in custody), **10-99** (red: shots fired, until you're 10-8) or **10-6** (grey), with a flash when
  it changes;
- the call or the chase, the district and the distance (and the button to respond to a waiting call);
- chips for people in custody and units with you, and your shift clock;
- a light bar along its bottom on Code 3 calls and in pursuits;
- a hint sliding out underneath: what to do now (on a call, or with someone in custody), or who's on their way to you and how
  far off they are.

## The XP bar
In career mode, when you've earned XP: your rank, a bar that fills up by what came in, and what's left to the next rank. It
sits under the status bar, in the Bare look it's a thin line at the top of the screen, and it's gone again after a few seconds
([what it shows and when](Career-and-BOLOs.md)).

## Radio transmissions
Dispatch talks on a handheld-radio card at the top left: CH 1 · DISPATCH, signal bars, a red TX light and a
waveform while the message comes in, typed out in green. Up to three stack, newest on top, and fade away.

## Talking to people

<img src="../ui/traffic-stop.svg" alt="Name plates, push to talk, subtitles and prompts on a traffic stop" width="100%">

What people say shows as a subtitle above the prompt bar: your question in small type, their name in the colour
of their mood (green calm, amber nervous, red hostile, blue for officers) and what they say, typed out. Notes such
as "(They confess.)" follow underneath.

## Notifications
Other messages slide in as small cards on the right, and stay long enough to be read. The same message twice lights up the
card that's there. What dispatch says over the radio isn't repeated as a card.

## The Leonida driver license

<p align="center"><img src="../ui/papers.png" alt="A Leonida driver license and a Leonida plate" width="80%"></p>

When someone shows you their ID, their license slides in: a driver license, or an identification card if they have
none, with a portrait and a ghost photo, the number, name, a Vice City address, date of birth, issue and expiry dates,
sex, height, eyes, class, organ donor, UNDER 21 and a signature. Whether it's valid is for dispatch to tell you.

## The Leonida license plate
<p align="center"><img src="../../cards/plates/LeonidaOranges.png" alt="The usual Leonida plate" width="32%"> <img src="../../cards/plates/LeonidaFlamingo.png" alt="The flamingo plate" width="32%"> <img src="../../cards/plates/LeonidaBass.png" alt="The bass plate" width="32%"></p>

Running a plate shows the kind of plate that's on the car, with the characters that are on it, and the registration
sticker in the corner (red and out of date when the registration has lapsed). There are 41: Leonida's own, the special
ones, those of other states, and the yellow ones of the police and the sheriffs. A car with one LPDFR has no picture of
gets the usual orange plate. Dispatch's answer comes over the radio.

### The pictures, and your own
The pictures come with LPDFR, in the `cards` folder of its zip: it goes in `mods\lpdfr\`. Without them, LPDFR draws a plainer
license and plate itself. They're LPDFR's own drawings (`tools/gen_cards.py` makes them), not the game's, so a detail can
differ from what's on the bumper.

To use your own, replace a file in `mods\lpdfr\cards\` and restart the game:

| File | What it is |
| --- | --- |
| `license.png`, `idcard.png` | The two cards, without the person's details (1012 × 638). |
| `man.png`, `woman.png`, `man_cut.png`, `woman_cut.png`, `donor.png` | The portraits, the same with nothing behind them for the ghost photo, and the donor mark. |
| `plates\<name>.png` | The plates, without the characters (768 × 384). The names are in `src/platestyles.inc`; a style with only a number is `plate-<number>.png`. |
| `glyphs.png` | The characters: cells of 80 × 152 for `A` to `Z`, `0` to `9` and `-`, with rows in black, green, white, red, blue and yellow. |
| `plates.txt` | Yours to make: gives a style another picture. One on each line: the number of the part (8 hex digits, it's in `lpdfr.log`), then the name of the picture without `.png`. |

## Name plates
A card over the head of the person you deal with:
- **a coloured edge and tag:** SUSPECT (amber), HOSTILE or FLEEING (red), VICTIM (green), OFFICER (blue),
  CUSTODY (grey);
- **their name** (once you know it) and a line under it: their status ("Pulled over", "In custody,
  following") and the button to talk to them;
- **a pointer** down at them. The person you're facing gets an outline.

Plates get smaller and fainter with distance, so the closest people stand out. A suspect running on foot has one too, while you
or one of your units can see them.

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

**What matters right now is on top**, up to four rows: the call you can take or end, the pursuit's tactics, who's in front of you,
a transport for your prisoner, booking everybody at the station. With nothing going on it's **Request a callout**, and the MDT in
your parked car. Under the line are the pages, always the same ones in the same order:

| Page | What's in it |
| --- | --- |
| **Backup and units** | Everybody you can send for: patrol units, EMS, a transport, the tow truck, Air One, K9 and SWAT. The pursuit's rows in a chase, the units with you, traffic control, your partner and your dog, and 10-99. The radio button (**T** / **LT + D-pad ↓**) opens this page at once. |
| **Calls and dispatch** | The call you're on with its case notes, a new call or one you pick, 10-6 and 10-8, other units who want a hand, priority patrol areas. |
| **People and cases** | Who's in front of you, your prisoners, evidence, court cases, the people and plates you ran, BOLOs and criminal files. |
| **Your car and gear** | The MDT, the traffic radar and the plate reader, repairs, ammo and health, undercover cars and your department's cars. |
| **Career and shift** | The shift report, your career, and Discipline in career mode. |
| **Plugins** | What your plugins add, and turning each one on or off. |
| **Settings** | Calls and patrol, you and your partners, sound and voice, the screen, controls, lights and traffic, language, about and testing. |

**Go off duty** is the last row, and it asks first.

- **From one page straight to the next:** tap **LB** or **RB** on a controller, **Page Up** or **Page Down** (or **Tab**) on a keyboard. It
  works on the first page and in the settings too. Holding them, or using them with another button, turns no page.
- **Hold up or down** and the list goes by faster and faster. It stops at the end; press once more to go round.
- The menu remembers the row you were on: in your car, career, plugins and settings for the whole shift, elsewhere while it's open.
  The first page always opens at the top.
- Rows show their value on the right (change it with ← →), and a line about the selected row shows underneath. A gray row says
  why you can't use it now.
- Calling somebody closes the menu. When a newer LPDFR is out, **Settings** says **Update available**.

## The MDT

<img src="../ui/mdt.png" alt="The MDT's Plates tab: the cars around you, one of them run" width="100%">

The laptop in your patrol car works. Park, press **I** (on a pad **LT + B**, or pick **MDT** in the police menu) and the
camera goes from your eyes to its screen. Its tabs:

- **Dispatch**: your status, the call waiting for you and the one you're on, other units' calls.
- **People**: search a name among everyone you've run, stopped or arrested, the BOLOs and the criminal files. Pick someone
  you've stopped to run their name without the radio, or to get to their commands.
- **Plates**: the cars around you with their plates. Pick one, or type a plate, to see its owner, registration, insurance
  and whether it's stolen.
- **BOLOs**, **Units** (backup, K9, medics, a transport), **Custody**, **Evidence** ([career mode](Career-and-BOLOs.md#evidence)), **Court**, **Discipline** ([hearings](Career-and-BOLOs.md#discipline)) and
  **My shift**.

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
