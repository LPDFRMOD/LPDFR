# On-screen UI

LPDFR draws its own interface over the game with ViceHook's overlay. It was remade in 0.3.0 to look
cleaner and to show you what matters at a glance.

<p align="center"><img src="../menu.svg" alt="The police menu: main page, radio, settings and shift report" width="100%"></p>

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
Tabs for duty, the radio, the police computer, settings and controls. Rows show their value on the right
(change it with ← →), and a description of the selected row shows underneath.

## Toasts and notifications
Short messages under the HUD for things you need to read (a person's answer, ID results, what you said
with voice commands), and the game's notification feed for dispatch.
