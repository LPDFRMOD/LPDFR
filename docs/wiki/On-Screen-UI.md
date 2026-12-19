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
Running a plate shows it: LEONIDA across the top, the characters in green split by an orange sun, the county
and THE VICE STATE along the bottom, and the registration sticker in the corner (red and out of date when the
registration has lapsed). Dispatch's answer comes over the radio.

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

## Toasts and notifications
Short messages under the HUD for things you need to read (a person's answer, ID results, what you said
with voice commands), and the game's notification feed for dispatch.
