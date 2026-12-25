# Playing a shift

## 1. Going on duty
Open the menu (**M** / **LT + D-pad →**) and choose **Go on duty...**.
- **Agency:** any of Leonida's 16: the Vice City, Vice Beach, Vice-Dale, Hamlet, Capri, Belville, Waning Sands,
  Ambrosia, Watson Bay, Key Lento and Port Gellhorn police, the Leonard, Lummox, Mariana and Kelly County sheriffs,
  and the Leonida Highway Patrol. It starts on the one whose area you're in.
- **Uniform:** that agency's officer, motorcycle, tactical or air unit, male or female. Highway Patrol troopers
  wear the state trooper uniform with the campaign hat.
- **Patrol car:** any of the agency's cars (a different one each shift), or the one you pick.
- **Start shift** takes you to their station (the Highway Patrol's is its headquarters in the north, Vice-Dale's
  and Key Lento's are at their own buildings),
  dressed and armed: a Klose K17 (the game's Glock) with its weapon light fitted, a taser, a baton and a
  flashlight. The K17's light comes on by itself while you aim.
- **Your patrol car** is parked for you from the first shift (**Park a patrol car for me**): one of the agency's
  own cars, built as the game builds them, with their livery, light bar, light pattern and siren. Backup, the
  K9 unit, roadblocks and transport come in that agency's cars too. **Settings > Department vehicles > Show their
  car** parks each of their cars in front of you in turn. See [Department vehicles](Department-Vehicles.md).
- On duty, other police leave you alone and your wanted level stays at zero.
- Drawing and holstering your sidearm uses the police right-hip holster animations.

## 2. Calls
Dispatch sends a call every few minutes, some distance away from you (**Settings → Callout distance**:
near 300-550 m, medium 550-1100 m, far 1000-1800 m). Press **T** (**LT + D-pad ↓**) to respond.
- A waypoint takes you there. The people involved appear as you arrive, with
  [name plates](On-Screen-UI.md) so you know who's the suspect, the victim or the officer who called it.
  Someone off screen shows as a marker at the screen edge with their distance.
- People comply, run or fight depending on the call, and **every call can go differently**: on top of each call's
  own twists, any call may have a suspect who's secretly armed, bolts as you walk up, swings when you get close,
  gives up at once, or has a friend who turns up; suspects may have a warrant or have been drinking.
- **Questions about the call matter.** Ask what happened, what they're carrying, who else is involved, or whether
  they'll cooperate, and the answer can change the call: they may confess, admit to a weapon or drugs, give up an
  accomplice, calm down, or run or fight. It depends on their mood, their nerve and what they're hiding.
- Nothing new comes until you're **back 10-8**: no call and no crime on patrol while you're on a call, in a
  chase, on a traffic stop (**10-11**), have someone detained or in custody (**10-15**) or are **10-6**, and for a
  minute after the last of it ends (dispatch then says "show you ten eight").
- **Calling a 10-99** after shots (you're asked, or use the radio page) puts you **10-99** (red on the status bar): backup comes Code 3 and nothing new comes until you
  pick **10-8: back in service** on the radio page. **10-8** puts you back in
  service. Both are on the radio page.
- Want a particular call? **Choose a callout...** in the police menu lists every call A to Z; pick one and
  dispatch sends it to you. **Request a callout** gets you a random one now.
- 59 calls ship with LPDFR, and dispatch won't give you the same few over and over. Add your own: [Customising](Customising.md).

### Investigating a call
Behind every call is something that really happened, and it's a different story from one time to the next. The people
there may be lying about it, and sometimes nobody did anything wrong.
- **Ask everyone:** the suspects, the victim and the **witness** (each has a name plate). Their questions are about
  this call. Dispatch may have more for you on the way there.
- **Look them over** (hold LT on them, or their page): their hands, their clothes, their car.
- **Look over the scene** and **Call the caller back** are on the radio page while you're on the call.
- **Put it to them.** Once something points at somebody who has told you their side, a new question at the top of
  their list confronts them with it. With enough against them they admit it; if they don't budge, find more.
- **Case notes** (radio page) keep what you've been told, what you've found and what's left to do.
- Then decide: an arrest, a ticket (what you found out is the first violation on the list) or let them go. When the
  suspects are dealt with, the call stays open while someone there still has something to tell you, until you go
  **Code 4** or leave.
- **Case closed** tells you what really happened, how much of it you found out, and whether you got it right.

**Drivers** keep driving when you arrive. Get behind them with your lights on, or signal them, and they pull over; when
two are in it, the other one stops too. In a road rage they have mostly pulled over already and are out of their cars,
having it out (dispatch tells you).

`investigations = 0` in `lpdfr.ini` turns this off.

**Calls happen where they would.** A shoplifter at a store or gas station, a drunk at a bar, a fight at a bar or a
venue, a domestic at a residence, a break-in at a store or bank, a drug deal in a park... out of the game's own
958 named places (dispatch names it: "report of a shoplifter at 247 Gas - Belville, Belville"). Driving calls
happen on the road.

## Crimes on patrol
Between calls (when you have no call, stop or prisoner), now and then something happens near you that nobody
called in, made from the people and cars already around: a **speeder**, a **drunk driver** running a light, a
**street fight**, a **bag snatch** or a **carjacking**. A notice and a red blip show it; pull them over, break
it up or chase them as you would anyone. Settings: **Crimes on patrol** and how often.

## 3. Traffic stops
Drive behind a car and press **B** (**LT + D-pad ←**). The driver signals and pulls over somewhere safe.
Walk up and talk to them (**Y** / **LT + D-pad ↑**, or hold LT for the command panel). You can:
- check their ID (you don't know who they are until you do), run the plate, ask questions, use the
  breathalyzer, order them out, pat them down or search the car (people carry everything from sunscreen and
  hotel keycards to fake IDs, card skimmers and ghost guns; trunks hold surfboards or pill presses);
- then write a ticket with the actual violations, give a warning, arrest them or let them go.

**A safer place to stop.** They stopped on a highway, in a tunnel or at a junction? From your police car (or beside it)
open the traffic stop (**B** / **LT + D-pad ←**) and pick **Move to a safer place**: you say it over the car's
**loudspeaker**, and they drive on to a side street or a lot near by, else further along the road. Their car is on your map
while it moves; follow them and pull in behind. **Pull a little further ahead** moves them just a bit, and **Stop right
there** stops them on the way. On foot within 20 m it's in the **LT** panel too, and you simply say it. One who was thinking of running may take the chance.

<img src="../ui/radar.svg" alt="The traffic radar" width="100%">

**Traffic radar.** While you drive on duty, turn on the radar (**J**, the radio page, or say "radar on"). A
panel shows the front antenna (the nearest car ahead in the beam, and the fastest one), your patrol speed and
the rear antenna. A marker over the car it's reading shows its speed. Lock the front target (**L** or "lock
it") to freeze its speed, then pull it over. A **speed limit sign** beside the panel shows the limit of your
road, read from the road itself. A car going more than 5 mph over the limit of its road is **speeding**: its
window flashes red with how far over it is, the radar beeps, and a blinking red **SPEEDING** marker sits
over the car ("72 mph in a 45"). `radar_units = kmh` switches to km/h (and a round limit sign).

**Plate reader (ALPR).** It comes on with the radar, in a panel on top of it. Cameras on the front and back of your car
read the plates around you, moving or parked, and check each one. Leonida's plates are on the back of the car only: one
coming towards you is read once it has passed, and one right behind you isn't.
- **Stolen car** or **wanted owner**: a tone, a red marker over the car and on your map, and dispatch confirms it. Pull it
  over. One that's parked with nobody in it can go on a tow truck, and gets back to its owner. Another hit within two
  minutes is only marked, without the tone.
- **Registration or insurance** out of order: amber in the panel, without a sound.
- In a chase, on a stop or at a scene it doesn't interrupt you. Hits are on the police computer, and the MDT's **Plates**
  page lists the latest ones.
- A car it has read has had its plate run: pull it over and you know already.

In [career mode](Career-and-BOLOs.md#career) you unlock it with 10 stops.

Drivers with a warrant, drugs, drink or a stolen car may floor it. Some forget to signal or stop dead,
hostile ones may refuse to get out, and someone who went along with it may bolt when you walk back to your car.

**Questions** fit the situation (a traffic stop, a stop on foot, someone in custody, the call that brought
you there). Answers depend on the person's record, car, mood and what they did: someone with something to
hide lies, and a nervous liar may tell a different story the second time.

## 4. Pursuits
A suspect who runs is marked red. The blip follows them while you can see them and shows their last known
position when you can't.
- Two Code 3 units join automatically, and the radio calls more.
- Lose sight of them and an air unit searches for up to 90 seconds and sets your waypoint when it spots them.
- On foot, backup officers run the suspect down and cuff them. The suspect is then in **your** custody.
- Cornered drivers bail out, give up or fight.
- Aim at a runner and order them to give up: some will.
- **Tactics** (police menu, Pursuit section): **Spike strip ahead** (a unit lays one across the road ahead of the
  suspect, drawn in yellow; a car crossing it loses its tyres), **Lay a spike strip here** (on foot, at the road),
  **Request PIT authorization** (once given, nudge a rear corner of their car to spin it out; denied over
  140 km/h) and **Roadblock ahead** (two units across the road). Air One or dispatch calls out the suspect's
  direction and speed every half minute (every 15 seconds or so with an air unit up). Each time Air One does, the
  spot is **marked on your map**, with a route to it when you're more than 200 m away.
- A **K9 unit** on scene can be sent after a runner on foot: the dog brings them down and holds them.

## 5. When it turns violent
- **Shots fired:** fire your gun (not the taser) or get shot at and a **"10-99?"** prompt comes up for 12
  seconds. Press the Context button (**E** / **LT + A**) and two units come Code 3; ignore it and you handle it
  yourself. The radio page has a **10-99** row too. Officers already with you fight whoever shoots, and if the
  shooter runs, a pursuit starts and they go after them.
- **Fires** are ordinary callouts (bin, rubbish, roadside and vehicle fires), Code 3: dispatch sends them and
  they are in **Choose a callout...**. On scene, one job at a time on the Context button (**E** / **LT + A**):
  **close the road**, walk up to each onlooker to **move them back**, **call the fire department** (the crew wait
  until the road is closed and people are back, two and a half minutes at most), get a medic to anyone hurt, and **reopen the road** once it is out.
  With the LT list open, what there is to do is its first row.
  An onlooker may point out who started it. The status bar shows what is left. You can also request the fire
  department from the radio page for a crash that is burning.
  A call's fire never goes out by itself, and left alone it spreads, sometimes to a parked car (never yours or a unit's), so the crew take
  longer. Walking right away from it (900 m) hands the call to another unit.
  The crew wear firefighter turnout gear, and closing the road puts barricades and cones either side.
- Backup fights anyone attacking you or them, advances on shooters and runs in on ones it can't see.
- On duty, passers-by don't panic at sirens, drawn guns or crashes.

## 6. Arrests, transport and booking
Cuff the suspect, then:
- **drag** them by the arm, have them **follow** you or **stay** put, and **put them in** any car;
- with someone in custody sitting in your car, the waypoint goes to the nearest station for booking: booked there,
  they get out and walk in;
- or call a **transport unit** from the radio: it drives in Code 3, parks beside you, seats your prisoners
  and drives off to jail (they can be standing with you or sitting in your car).

Charges come from what happened: warrants, DUI, contraband, evading, assaulting an officer. **Add your own** under
**Charges** in the suspect's menu, before or after you arrest them: violence, theft, weapons, drugs, driving and public
order, up to 8. Select one again to take it off. Every charge counts in court, so a serious one means a longer sentence.
With career mode off, the court takes your word for them. With it on, a judge wants evidence: see
[Career](Career-and-BOLOs.md#career).

**Court.** A few minutes after booking (or a transport taking them), the case is heard: charges dropped, a plea
deal, a fine, probation, jail or prison, depending on the charges and their prior arrests. You get a notice, and
every case of the game is under **Court cases** on the radio page. Convictions are in the shift report.

## 7. Help on the radio
**T** (**LT + D-pad ↓**) for patrol units (Code 2 or 3), SWAT, air support, EMS, transport, a tow truck, and
**traffic control** (stop all traffic around you). Everything about them: [Backup and units](Backup-and-Units.md).

## 8. The end of a shift
- The **police computer** lists everyone and every vehicle you ran.
- The **shift report** shows this shift's stats and your career.
- **Dying on duty** puts you back at the station as a new officer, with your duty weapons.
- **Go off duty** from the menu (it asks first) to get back into your own clothes.
