# Department vehicles

GTA VI doesn't label police cars by department, and a police car isn't a model of its own: it's a normal
model (the Montagne, for VCPD) with police parts on it (paint, livery, light bar, sirens, push bar, trim).
So LPDFR **copies the real cars**.

## How LPDFR learns your department's cars
- On duty near your station, LPDFR reads a real police car parked on the lot as you walk by. You can also
  just get into one.
- It saves the car's **every part**: the known part slots (paint, both livery layers, trim...) and the full
  list of parts the game has on it (the light bar, sirens and everything else outside those slots).
- Up to 6 different cars are kept per department. Older copies saved without the full part list are dropped
  once a full one exists.

`lpdfr.log` says `fleet: learned a real Police Montagne for Vice_City_PD` when it does.

## How a car is rebuilt
Your patrol car, backup, transport and the motor pool's cars are built from a saved copy:
1. the car is made on the model's own kit (no police preset: on the police kit the white paint is refused);
2. the saved parts go on one change at a time (fitting them all in one go froze the game);
3. the police parts the normal fit refuses go on with the game's own add-part routine (the way a preset puts
   its parts on), and the four parts every police car shares that make the siren and its lights;
4. one car at a time (building two at once crashed the game).

Backup is built about 110 m away, out of sight. Your patrol car is built where it's parked, hidden until
it's whole.

## The Department vehicles page
**Settings → World → Department vehicles** lists the saved cars. You can:
- show each one in front of you;
- delete one;
- save the car you're sitting in (anywhere);
- swap your patrol car for a new one.

## Your patrol car
- **Park a patrol car for me** (on the go-on-duty page, `patrol_car`): one is parked for you at the start of
  each shift, once LPDFR knows your department's cars.
- **Motor pool:** the desk assigns a real patrol car parked on the lot, or builds one if none is parked.
- The light bar in stages: in any emergency vehicle, the siren button goes lights only, then lights and
  siren, then off. A quick double tap from lights only switches them off; **O** switches everything off.
  (`lightbar`, `lightbar_quick_off`, `lightbar_off_key`, `lightbar_stick_blip`, `lightbar_police_only`.)
- Your lights stay on when you get out.

## Technical notes
- Part slots and items are the game's mod items (`_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE`,
  `_ADD_MOD_ITEM_TO_VEHICLE` with four cells, `_REMOVE_MOD_ITEM_FROM_VEHICLE`).
- The full part list and the add routine (`0x03D1E560`, no kit check) are read and called through the game's
  own code, as Kerosene does (`src/vparts.cpp`). Build 1.0.2.1 only, with the routine's code bytes checked.
- The item catalog is indexed a slice a frame while you're on duty, so lookups never freeze the game.
- AI-locked light flags are unlocked as ViceNativeELS does (`src/elights.cpp`).
