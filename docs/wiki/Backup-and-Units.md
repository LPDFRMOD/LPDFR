# Backup and units

Call for help from the radio page (**T** / **LT + D-pad ↓**), or say it: "I need backup", "send EMS",
"get me SWAT" (see [Voice commands](Voice-Commands.md)).

| Unit | What comes | Map colour |
| --- | --- | --- |
| Patrol, Code 2 | A patrol car with two officers, urgent but no siren | Blue |
| Patrol, Code 3 | The same, lights and siren | Blue |
| SWAT | A van with four tactical officers | Purple |
| Air support | A police helicopter that follows the suspect | Yellow |
| EMS | An ambulance with two medics | Green |
| Transport | A patrol car that takes your prisoners to jail | White |
| Tow truck | Takes away the vehicle you point at | Orange |

Up to six units at a time.

## How they get to you
Units are made out of sight and drive in; how depends on what you're doing.

- **On a traffic stop** the cover unit comes up your road from behind and **parks right behind your patrol car**,
  in your lane and facing your way, a car's length back, lights on. One officer covers the passenger side of the
  stopped car, the other stands by the right-hand side of your car. A second unit parks behind the first.
  Units drive the same road you drove to get there, slow for bends, wait behind or pull round what stands in the
  way, and ease in to their place; where the road comes round a corner they line up round the corner. The K9 car and
  a transport car come in the same way.
- **At a call** units line up behind your car the same way when it's parked along a road; otherwise they stop at
  the roadside a few car lengths short of you. Code 3 units overtake and don't wait at lights, but brake for what
  they can't get round; Code 2 units drive with the traffic.
- **In a pursuit** units go after the suspect, not you. They join from ahead: on the suspect's road in front of
  them, already moving, so the suspect passes them and they fall in behind, staying close
  behind. One that falls behind is brought up again on the road the suspect just drove, only where you can't see it.
  With two suspects, a unit chasing a car stays with that car when the other one bails out.

**Traffic is cleared for them** (Settings > World > Clear traffic for units, `backup_clear_traffic`): the game's
own cars between a unit and where it's going, on the road where it arrives and queueing behind your car are taken
off the road where you aren't looking. Never the car you stopped, anyone involved in a stop, a chase or a call,
parked or empty cars, police, or anything a mission owns.

A unit that still can't get through is helped, out of your view:
- one that isn't getting closer is moved to a road nearer you (onto your own road behind your car when it's to
  pull up there), and drives in from there;
- one that's close but stuck stops, and the crew come the rest of the way on foot.

**Off the road** (you in the woods, a car in a field; `units_off_road` in `lpdfr.ini`): backup, EMS, the K9,
transport, the coroner and the tow truck come by road to where there is a way in, then drive in to you between the
trees, and leave the same way. One that drives past you stops and comes from where it is. Where no car gets through
they stop on the road, and the crew walk (the coroner's attendants bring the gurney along).

Units are never dropped right on top of you. `lpdfr.log` says how each unit came: `backup: ... sets off`,
`in line behind your car`, `parked behind your car`, `on scene ... s after setting off`.

## What they do on scene
- **Patrol and SWAT** fight anyone attacking you or them: they advance on shooters from cover, and if they
  can't see the shooter for a few seconds they run in towards them.
- Someone going for you or an officer with their **fists** (or a bat, a bottle), stopped by you or not: they run in and
  use the taser or pull them off, then cuff them. No guns for a fist fight.
- In a **foot chase** they run the suspect down. Each officer carries a **taser**: close behind a runner (about
  14 m, in clear sight) they tase them, and a suspect who's down gives up and is cuffed.
- In a foot chase they keep after the suspect. When they catch up, the suspect mostly gives up, and the
  officer cuffs them with the game's arrest move. The suspect is then in your custody.
- Someone who gives up or is caught **away from you** is marked on your map. The nearest officer cuffs them and walks them
  back to you, and that unit doesn't clear before they're with you. Runners tire after a while, so they get caught.
- When you drive off, they get back in their car and follow you (unless they're busy with a suspect).
- With nothing to chase or fight, they **work the scene**: one photographs a body or takes notes by it, one keeps an eye
  on your prisoners, and the others write in their notebooks, check a clipboard or tablet, take photos, make a
  call, look the area over or stand guard, changing every half minute or so. Walk off and they follow.
  Only animations that read as police work are used; if one looks wrong, its hash is in `lpdfr.log`
  (`backup: officer on scene plays scenario ...`) and `backup_idle_skip=HASH,HASH` in `lpdfr.ini` turns it off.
- **EMS** drives to whoever is down near you (to you, when it's you who is hurt), Code 3, and stops short of
  them; at a traffic stop it pulls up in line behind your car. The medics get out, one with a first-aid bag,
  and jog over. A patient who is down has a medic kneel over them, the second medic on the other side:
  - **no pulse**: CPR. Someone who died recently can be brought back (good odds in the first minute, none after
    about five). Brought back, they're helped up; if not, they're pronounced and the **coroner** is
    called for you: a van with two attendants drives in, loads the body on a gurney and takes it away;
  - **hurt**: treated. The badly hurt walk to the ambulance with a medic and are driven to hospital, lights and
    siren; the others are let go;
  - **your prisoner** (when you didn't call the medic for them in particular) is treated and stays your prisoner;
    a suspect who was brought back is yours to take in;
  - **you**: stand still by the medic and you're patched up.

  Before they leave, a medic walks over and tells you what they did. Medics stay until they're done, even
  when your backup is released. They walk everywhere: one is only placed beside a patient when they can't get
  there and you can't see it.

## A medic for one person
Look at someone, hold LT (or the right mouse button) and pick **Call medic** (also in the full menu, and on a
body). They are seen to first. Someone who has just died may be brought back: the sooner the medic gets there the
better, and after about five minutes nobody is. Someone pronounced dead is left for the coroner. While a medic unit is on its way or on scene,
calling a medic for another person adds them to the same unit.

For a prisoner the command reads **Call medic (hospital)**. After treatment they ride to hospital in the
ambulance, a police car follows with lights and siren, and they are booked there and counted as your arrest.
If you also ask for a transport unit while they are waiting for the medic, that car follows the ambulance.
Otherwise a unit already with you goes, or one is sent.

## Sending them back
Look at one of your backup officers and hold LT (or the right mouse button): **Dismiss this unit** sends that
unit back to patrol, **Dismiss all backup** sends every police unit. Medics stay until they are done.

## Their cars
Units come in your department's real cars, copied from the station lot: the right paint, livery, light bar
and sirens (see [Department vehicles](Department-Vehicles.md)). Code 3 units run their lights and siren.
If a car has no lights of its own, LPDFR flashes red and blue light on it instead (`drawn_unit_lights`).

## Transport
Call it when you have someone in custody. **If a backup unit is already on scene**, it takes the job: the
officers walk your prisoners to their car, seat them and drive them to jail, with no extra car needed.
Otherwise a transport car comes: it drives in Code 3, parks at the curb beside you, opens the rear
door, walks each suspect over and seats them, then signals and pulls away to jail.
Prisoners sitting in your car are fine too: stay parked, and the officer gets them out of it. Drive off and you keep them.

## Tow truck
On foot, choose **Call a tow truck...** on the radio page and pick the vehicle: the cars around you are listed
(the one you're looking at and the cars of people you stopped first) and numbered on screen so you can tell
which is which. Or use **Tow the vehicle** on a stopped driver's menu once they're out. Police cars can't be
towed, nor your own car or a unit's. The truck drives in with the traffic, steering round what stands in its lane; traffic in its way is cleared where you aren't looking, and a truck that gets stuck tries another way round, backs up, and only then is moved nearer out of your view. The truck is a flatbed (the Yankee with its car carrier body): it pulls up
past the car, the driver hooks it up, the car is drawn up onto the deck and the truck takes it away. The
`tow_...` settings in [Settings](Settings.md) adjust the loading, or bring the wrecker back (`tow_body = hook`).

## Partner
Turn on **Partner** in Settings and an officer of your department joins you at the start of every shift (or
choose **Partner** on the radio page for this shift). They ride in the passenger seat, stay at your shoulder
on foot, cover the passenger side of a car you pulled over, take on anyone fighting or shooting, and run down
suspects on foot (caught, they give up). **Send your partner home** on the radio page.

They also keep you informed, once per person or event:
- on a traffic stop they **run the plate** for you, then tell you what they notice: a bulge that could be a gun,
  the smell of alcohol, something under a seat, nerves or attitude, and a warrant once the ID comes back;
- on a call: what and where it is, and when you're there;
- in trouble: they **call EMS** when you're badly hurt and **call for backup** when you're outgunned and alone;
- with a prisoner aboard: which station is closest for booking and how far;
- a crime you both saw, a driver bailing out, and a word now and then on a quiet shift.

## K9 unit
**K9 unit** on the radio page: a handler drives in with a Belgian Malinois in the back; both get out and stay with you. In the police menu:
- **K9: sniff the car**: the dog works round the car of someone you stopped. A positive alert means drugs or
  contraband: probable cause to search it;
- **K9: send the dog after the suspect**: in a foot chase the dog runs them down and holds them;
- **Release the K9 unit** when you're done.

## Traffic control
On the radio page: stop all traffic within 25, 50, 100 or 150 m of you. The area shows in red on the map,
and traffic waits until you open the road again or go 100 m past the edge of the area.

## On scene and leaving
- Officers get out one after another, the first checks in with you, and some walk out to keep watch or hold back onlookers.
- Once a fight or chase has been over for a while and the job goes on (a prisoner, a scene), extra units clear and one stays
  (two with three or more prisoners).
- When the job is done, units clear one at a time with their own radio call. Units still on the way turn back.
- **Release** also sends them off one at a time, a few seconds apart; in the middle of a fight or chase they go at once.
- Trouble starting again keeps anyone who hasn't left yet with you.
- `backup_dynamic = 0` in the settings file turns this off.

## Automatic backup
- **Shots fired:** you are asked "10-99?"; answer and two Code 3 units are sent (`shots_fired_backup = 0`: never asked; `2`: sent at once, without asking).
- **Shooting on a scene:** officers there engage, units about to drive off turn back, and a shooter who runs is chased.
- **Pursuits:** two Code 3 units join every pursuit (`pursuit_auto_backup`), and an air unit searches when
  you lose sight of the suspect (`pursuit_air_search`).
