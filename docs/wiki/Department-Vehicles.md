# Department vehicles

GTA VI doesn't label police cars by department, and a police car isn't a model of its own: it's a normal
model (the Montagne, for VCPD) with police parts on it (paint, livery, light bar, sirens, push bar, trim).
## Every agency's cars, built as the game builds them
LPDFR knows every agency's police cars from the game's own vehicle data (`src/agencies.inc`, from Save Garage's
police tables, see [Credits](Credits.md)). Each department's livery is a part of its own on each police model
(named from the text on its stickers: "VICE CITY POLICE", "SHERIFF LUMMOX COUNTY", "LEONIDA HIGHWAY PATROL"...),
with a light set of its own (the Highway Patrol's is blue). A car is built from the game's own police
configuration for that agency and model when there is one, else from one of the model's police configurations
with the agency's livery and light set in place of its own.

The parts go on the plain car, out of your sight, in about two seconds. (Up to 0.9.9 they were handed to the game as one
ready-made look. A car that wears one loses all its speed about twice a second, so backup stopped and set off again all
the way to you. `whole_car_presets = 1` in `lpdfr.ini` brings that back.)

| Agency | Cars |
| --- | --- |
| Vice City PD | Stanier, Buffalo, Lowline, Montagne |
| Vice Beach PD | Buffalo, Bison 1800, Gauntlet |
| Vice-Dale PD | Buffalo, Bison 1800, Granger, Landstalker, Montagne |
| Hamlet PD | Stanier, Granger |
| Capri PD | Buffalo, Gauntlet, Landstalker |
| Belville PD | Buffalo, Gauntlet, Landstalker |
| Waning Sands PD | Buffalo |
| Ambrosia PD | Bison 1800, Lowline |
| Watson Bay PD | Bison 900 (their livery on it, with the roof light bar and police modules) |
| Key Lento PD | Lowline, Montagne |
| Port Gellhorn PD | Stanier, Bison 1800 |
| Leonard Co. Sheriff | Stanier, Bison 1800, Lowline, Montagne |
| Lummox Co. Sheriff | Stanier, Bison 1800, Granger |
| Mariana Co. Sheriff | Bison 1800, Granger, Lowline |
| Kelly Co. Sheriff | Bison 1800, Montagne |
| Leonida Highway Patrol | Buffalo, Montagne (blue lights, black body: the tan is in the livery) |

The Highway Patrol's cars are black under their livery (the tan is the livery's): the livery data has no paint, so
LPDFR paints them with the model's own black (found by the colour the game gives each paint part). Riot vans (Capri,
Leonard, Vice-Dale) carry the SWAT team. So from your first shift with any agency your patrol
car, backup, the K9 unit, roadblocks and transport are that agency's cars. **Show their car** on the Department
vehicles page parks each of them in front of you in turn. A car you save yourself (below) is used instead.

## Your own copies of real cars
There's nothing to learn or collect: every agency's cars are known. But if you find a real police car you like better, get into it
and pick **Save the car I'm in** (Your car and gear > Department vehicles). Your department's units then come in cars like it.
- It saves the car's **every part**: the known part slots (paint, both livery layers, trim...) and the full
  list of parts the game has on it (the light bar, sirens and everything else outside those slots).
- Up to 6 different cars are kept per department. Older copies saved without the full part list are dropped
  once a full one exists.

`lpdfr.log` says `fleet: learned a real Police Montagne for Vice_City_PD` when it does.

## How a car is rebuilt
This is how a car is built from a saved copy:
1. the car is made on the model's own kit (no police preset: on the police kit the white paint is refused);
2. the saved parts go on one change at a time (fitting them all in one go froze the game);
3. the police parts the normal fit refuses go on with the game's own add-part routine (the way a preset puts
   its parts on), and the four parts every police car shares that make the siren and its lights;
4. one car at a time (building two at once crashed the game).

Backup is built about 110 m away, out of sight. Your patrol car is built where it's parked, hidden until
it's whole.

## The Department vehicles page
**Your car and gear > Department vehicles** lists the saved cars. You can:
- show each one in front of you;
- delete one;
- save the car you're sitting in (anywhere);
- swap your patrol car for a new one.

## Your patrol car
- The **Car** row on the start of shift screen is the one you start with. *None* leaves you to take one from the lot
  (`patrol_car = 0`). On the page in the menu (`start_screen = 0`) the row is **Park a patrol car for me**.
- **Motor pool:** an officer at the Hamlet station gives you a police car parked on the lot, of a model you put on file, or has
  one of your department's built. To put one on file, sit in it and pick **Use this vehicle as patrol car** (on the Department vehicles page).
  **Forget patrol cars** clears the list.
- The light bar in stages: in any emergency vehicle, the siren button goes lights only, then lights and
  siren, then off. A quick double tap from lights only switches them off; **O** switches everything off.
  (`lightbar`, `lightbar_quick_off`, `lightbar_off_key`, `lightbar_stick_blip`, `lightbar_police_only`.)
- Your lights stay on when you get out.
- Lost it or wrecked it? **New patrol car** under Your car and gear parks another one near you.

## Customize your car
On the start of shift screen, under **Car**, open **Customize**. Each row is a piece of the car you're looking at: left and
right change it, it goes on or comes off right there, and the camera goes round to it. While you're on a row with lights,
they run without a sound, so you see what you've put on.

- **Roof light bar** (three styles, one also tinted), and two **extra roof lights** that go with it.
- **Ram bar:** the police one, and the other ones the game has for that model.
- **Visor lights:** the ones behind the windscreen, with the ones in the rear window.
- **Grille, front bumper, rear bumper, side and body lights**, on the models that have them.
- **Spotlight**, **plate reader cameras** and **aerials.** The plate reader works the same without its cameras.
- **Undo** puts everything back to how the car comes. Pick it again before you leave the page and your parts are back on.

What a model can have is what the game itself puts on it as a police car, so the rows differ from car to car. The Riot, the
Blast and the Bison 900 come as they are. An unmarked Buffalo with a ram bar: pick the undercover Buffalo, then its ram bar.

Your picks are kept for each agency's car and for each unmarked one, in `lpdfr.ini` (`car_parts_...`), and your car has them
each shift, also when it's brought to you later. Backup keeps the agency's own cars.

## Undercover cars
Eight unmarked cars, whatever agency you work for: the Stanier, Lowline, Montagne, Buffalo, Landstalker, Granger,
Bison 1800 and Gauntlet. No livery, numbers, roof bar, push bar, searchlight or police aerials. The lights are behind
the windscreen and the rear window, and on most of them in the grille and bumpers too; the siren and the
[MDT](On-Screen-UI.md#the-mdt) work as in a marked car.

- **Police menu > Undercover cars** (on duty) parks the one you pick beside you. On the start of shift screen they're in the
  **Car** row, after the marked ones. **A marked car** goes back to your department's own. Your pick is remembered.
- **Color:** black, graphite, grey, silver, white, slate blue, navy or dark red, the paints the game gives its own
  unmarked police cars. Pick the colour, then the car.
- In career mode [each one opens with your rank](Career-and-BOLOs.md#career), as the marked cars do. With career mode off, or
  `career_unlocks=0`, they're all there from the start.
- [Customize](#customize-your-car) puts other parts on it. With a roof light bar it isn't unmarked any more.
- **With your lights off nobody can tell you're the police.** Speeders don't slow down when they see you, a corner deal
  goes on until you're right beside it, and nobody waves you down. Lights on, and you're a police car like any other.
- Backup and the other units still come in marked cars.

The cars are the game's own unmarked police cars (`src/undercover_cars.inc`, from its vehicle data): every patrol model
has a record for one, with a light set that drives all of a police car's lights but the roof bar's.

## Technical notes
- Part slots and items are the game's mod items (`_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE`,
  `_ADD_MOD_ITEM_TO_VEHICLE` with four cells, `_REMOVE_MOD_ITEM_FROM_VEHICLE`).
- The full part list and the add routine (`0x03D1E560`, no kit check) are read and called through the game's
  own code, as Kerosene does (`src/vparts.cpp`). Build 1.0.2.1 only, with the routine's code bytes checked.
- The item catalog is indexed a slice a frame while you're on duty, so lookups never freeze the game.
- AI-locked light flags are unlocked as ViceNativeELS does (`src/elights.cpp`).
