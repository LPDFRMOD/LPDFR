# Backup and units

Call for help from **Backup and units** in the police menu (**T** / **LT + D-pad ↓** opens it at once), or say it: "I need backup", "send EMS",
"get me SWAT" (see [Voice commands](Voice-Commands.md)).

| Unit | What comes | Map colour |
| --- | --- | --- |
| Patrol, Code 2 | A patrol car with two officers, urgent but no siren | Blue |
| Patrol, Code 3 | The same, lights and siren | Blue |
| SWAT | A van with four tactical officers | Purple |
| Air One | A police helicopter that follows the suspect | Yellow |
| EMS | An ambulance with two medics | Green |
| Transport | A patrol car that takes your prisoners to jail | White |
| Tow truck | Takes away the vehicle you point at | Orange |

Up to four police units (patrol and SWAT), a helicopter and two ambulances at a time.

## How they get to you
**A police car that's near already comes first.** Call for a patrol unit and dispatch looks for one of the game's own police
cars on patrol near you. If it can be there about as fast, it attaches to you: you're told how far away it is, and its
agency if it isn't yours. It works like any other unit and goes back to patrol afterwards. In a pursuit, cars near the
suspect join first. If none is close, or it gets stuck, a unit is sent. `backup_local_units = 0` in `lpdfr.ini` turns this off.

Every other unit is made out of sight and drives in; how depends on what you're doing.

- **On a traffic stop** the cover unit comes up your road from behind and **parks right behind your patrol car**,
  in your lane and facing your way, a car's length back, lights on. One officer covers the passenger side of the
  stopped car, the other stands by the right-hand side of your car. A second unit parks behind the first.
  Units drive the same road you drove to get there, slow for bends, wait behind or pull round what stands in the
  way, and ease in to their place; where the road comes round a corner they line up round the corner. The K9 car and
  a transport car come in the same way. Once the driver is out, one officer stands beside them with a clear view of their
  hands and the other watches whoever is still in the car.
- **On a [Code 5 stop](Playing-a-Shift.md#code-5-stops)** (stolen, wanted, or they ran from you) units come with lights and
  siren, take cover behind the police cars with their guns on the car, and order everyone out.
- **At a call** units line up behind your car the same way when it's parked along a road; otherwise they stop at
  the roadside a few car lengths short of you. Code 3 units overtake and don't wait at lights, but brake for what
  they can't get round; Code 2 units drive with the traffic.
- **In a pursuit** units go after the suspect, not you. They join from ahead: on the suspect's road in front of
  them, already moving, so the suspect passes them and they fall in behind, staying close
  behind. One that falls behind is brought up again on the road the suspect just drove, only where you can't see it.
  With two suspects, a unit chasing a car stays with that car when the other one bails out.

**Traffic is cleared for them** (Settings > Lights, traffic and stations > Clear traffic for units, `backup_clear_traffic`): the game's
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
- In a foot chase they keep after the suspect. When they catch up they tackle them, or the suspect gives up, and the
  officer cuffs them there, on the ground or on their feet. The suspect is then in your custody.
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
  - **you**: stand still by the medic and you're patched up. Sitting in your car, you're told to step out for it.

  Before they leave, a medic walks over, and with more than one patient tells you what they did. Medics finish with their
  patient before they go, also when you release them. They walk everywhere: one is only placed beside a patient when they can't get
  there and you can't see it.

**Officers first.** An officer who's down (your partner, a unit that came, one escorting your prisoner) is seen to before
anybody else, also before the one you asked for. A medic who's still on the way to someone else turns round for them; one
who's already treating somebody finishes. Two ambulances share the people out between them, and an officer's body stays where
it is until a medic has been. When an officer of a unit goes down near you and no ambulance is out, their crew call one.

**A second ambulance.** One ambulance sees to two people at a time. Ask again while one is on its way and dispatch says how far
off it is; ask once more and a second one comes. With more than two people hurt it's sent at once.

## A medic for one person
Look at someone, hold LT (or the right mouse button) and pick **Call medic** (also in the full menu, and on a
body). They are seen to first, after any officer who's down. Someone who has just died may be brought back: the sooner the medic gets there the
better, and after about five minutes nobody is. Someone pronounced dead is left for the coroner. While a medic unit is on its way or on scene,
calling a medic for another person adds them to the same unit.

For a prisoner the command reads **Call medic (hospital)**. After treatment they ride to hospital in the
ambulance, a police car follows with lights and siren, and they are booked there and counted as your arrest.
If you also ask for a transport unit while they are waiting for the medic, that car follows the ambulance.
Otherwise a unit already with you goes, or one is sent.

## Sending them back
Look at one of your backup officers and hold LT (or the right mouse button). The panel says what they're doing, and
**Release this unit** sends that unit back to patrol. **Release all units** sends every unit but the medics.

**Release units** under Backup and units sends the medics off too. With a patient they finish first; pick it again and they go at
once. A unit you've released leaves your map right away, except one that's watching your prisoner.

## Their cars
Units come in your department's own cars, built as the game builds them: the right paint, livery, light bar
and sirens (see [Department vehicles](Department-Vehicles.md)). Code 3 units run their lights and siren.
If a car has no lights of its own, LPDFR flashes red and blue light on it instead (`drawn_unit_lights`).

## Transport
Call it when you have someone in custody: **Request a transport unit** in the police menu, or hold LT on one of your backup
officers and pick **Take my prisoners in**. **If a backup unit is already on scene**, it takes the job: the
officers walk your prisoners to their car, seat them and drive them to jail, with no extra car needed. When their car
stands further off, the driver goes and gets it while the other officer stays with your prisoners.
Otherwise a transport car comes: it drives in Code 3, parks at the curb beside you, opens the rear
doors, and once everyone is in it signals and pulls away to jail.

A unit has **two officers**. With two prisoners each officer takes one by the arm, and they walk them to the car side by
side, one to each back door (`escort_by_arm`). A car holds two: with **three or more prisoners** another unit comes for
the rest by itself, and they wait where they are until it's there.
Prisoners sitting in your car are fine too: stay parked, and the officers get them out of it. Drive off and you keep them.

**The arrest counts as their car pulls away.** Until the first prisoner is in it, **Cancel transport** (Backup and units, or the
prisoner's menu) sends the unit back and your prisoners stay with you.

## Tow truck
On foot, choose **Call a tow truck** under Backup and units and pick the vehicle: the cars around you are listed by color and
model, with whose they are (the one you're looking at and the cars of people you stopped first), and numbered on screen so you
can tell which is which. Or use **Tow the vehicle** on a stopped driver's menu once they're out. **Cancel the tow truck** sends
it back, until the car starts up the ramps. Police cars can't be
towed, nor your own car or a unit's. The truck drives in with the traffic, steering round what stands in its lane; traffic in its way is cleared where you aren't looking, and a truck that gets stuck tries another way round, backs up, and only then is moved nearer out of your view. The truck is a flatbed (the Yankee with its car carrier body): it pulls up
past the car and the driver hooks it up. The car is pulled to the truck's tail on its own wheels (rolled back first when it
stands beside the truck), two ramps slide out, and it goes up them onto the deck. It waits while you stand in its way. Then the
ramps go back in and the truck takes it away. Anything longer than 7.5 m (a bus, a big truck) is too long for the flatbed. The
`tow_...` settings in [Settings](Settings.md) adjust the loading, or bring the wrecker back (`tow_body = hook`).

## Partner
Turn on **Partner** in Settings > You and your partners and an officer of your department joins you at the start of every shift (or
choose **Partner** under Backup and units > Partner and K9 partner for this shift). They ride in the passenger seat, stay at your shoulder
on foot, cover the passenger side of a car you pulled over, take on anyone fighting or shooting, and run down
suspects on foot and cuff them. **Send your partner home** is there too.

They also keep you informed, once per person or event:
- on a traffic stop they **run the plate** for you, then tell you what they notice: a bulge that could be a gun,
  the smell of alcohol, something under a seat, nerves or attitude, and a warrant once the ID comes back;
- on a call: what and where it is, and when you're there;
- in trouble: they **call EMS** when you're badly hurt and **call for backup** when you're outgunned and alone;
- with a prisoner aboard: which station is closest for booking and how far;
- a crime you both saw, a driver bailing out, and a word now and then on a quiet shift.

## K9 unit
**K9 unit** under Backup and units: a handler drives in with a Belgian Malinois in the back; both get out and stay with you. Then on the same page:
- **K9: sniff the car**: the dog works round the car of someone you stopped. A positive alert means drugs or
  contraband: probable cause to search it;
- **K9: send the dog after the suspect**: in a foot chase the dog runs them down and holds them;
- **Release the K9 unit** when you're done.

## Your own K9 partner
A police dog of your own, with you the whole shift. In career mode it opens at 15 arrests; with career mode off you have
it from the start. Turn on **K9 partner** in Settings > You and your partners and it joins you every shift, or ask for it under
Backup and units > Partner and K9 partner for this one. **Its name** and **Its breed** (Belgian Malinois or German shepherd)
are on the same settings page.

- **On foot** it walks at your side and sits down when you stand still.
- **In the car** it rides in the back, and makes room for a prisoner. It jumps in and out by the door. On a traffic stop it
  waits in the car until you let it out.
- **Sniff**: beside a car you stopped, or a person, choose it under the dog's name in the police menu. It goes round the car
  with its nose down. When it sits down it has smelled something: probable cause for a search.
- **Send it after someone**: with a runner on foot in reach a button prompt comes up (it's in the police menu too). It
  brings them to the ground and stands over them, barking, until you cuff them. It does the same, on your word, to someone
  fighting or shooting, and by itself to someone swinging at you.
- **Stay**, **come here** and **pet** are there as well. Nothing can hurt it, and if you get far ahead it catches up.
- By [voice](Voice-Commands.md): "Rex, get them", "sniff the car", "stay", "heel".

## Traffic control
**Stop all traffic** under Backup and units: everything within 25, 50, 100 or 150 m of you. The area shows in red on the map,
and traffic waits until you open the road again or go 100 m past the edge of the area.

## On scene and leaving
- Officers get out one after another, the first checks in with you, and some walk out to keep watch or hold back onlookers.
- **Walk away from a prisoner and one unit stays with them**: an officer goes over and watches them until you're back,
  also when the other units leave. Leave the area altogether and that unit takes them to jail for you (`backup_guard`).
- Once a fight or chase has been over for a while and the job goes on (a prisoner, a scene), extra units clear. One unit
  stays for every two people there: those in custody and the suspects you still have to deal with.
- When the job is done, units clear one at a time with their own radio call. Units still on the way turn back.
- **Release units** also sends them off one at a time, a few seconds apart; in the middle of a fight or chase they go at once.
- Trouble starting again keeps anyone who hasn't left yet with you.
- `backup_dynamic = 0` in the settings file turns this off.

## Automatic backup
- **Shots fired:** you are asked "10-99?"; answer and two Code 3 units are sent (`shots_fired_backup = 0`: never asked; `2`: sent at once, without asking).
- **Shooting on a scene:** officers there engage, units about to drive off turn back, and a shooter who runs is chased.
- **Pursuits:** two Code 3 units join every pursuit (`pursuit_auto_backup`), and Air One searches when
  you lose sight of the suspect (`pursuit_air_search`).
- **Air One's searchlight:** the helicopter lights up the suspect, on foot or in a car, and stays on them once they're caught.
  While nobody knows where they are, the light sweeps the ground where they were last seen. Best seen at night
  (`air_one_light`).
- **Four fingers up:** when it's over and Air One is still up there, your officer looks up and raises four fingers: code 4.
  The crew blink their light, answer on the radio and fly home, and units still on the way turn round. There's nothing to
  press: it happens the first time you stand still with empty hands, once everyone is caught and cuffed, and Air One waits
  up to a minute for it. Walk, aim or do anything else and your officer drops it at once. Saying "code four" or releasing
  your units does it too (`air_one_code4`).
- **A unit has eyes on them:** when you've dropped back and one of your units (or Air One) still sees the suspect, a red
  marker follows them on your map with a route to it, and the status bar says who has them. It goes once you see them
  yourself. When nobody does, it stays where they were last seen (`pursuit_route`).
