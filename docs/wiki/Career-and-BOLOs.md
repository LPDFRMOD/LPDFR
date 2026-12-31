# Criminals, BOLOs, other units and your career

## Persistent criminals and BOLOs
Everyone you arrest, cite or lose is kept on file (`mods\lpdfr\criminals.txt`), with their history.

- A suspect who **gets away** (lost, or you call the pursuit off) is **wanted**, and stays wanted until
  someone brings them in (the BOLO lapses after 14 days).
- An **arrested** suspect is locked up for a real-time sentence, from about 20 minutes to many hours,
  depending on the charges.
- Once out, or while still wanted, they can **turn up again** on foot near you, looking the same. Wanted
  ones are called in as a possible sighting. Get close and you recognise each other; a wanted one may run.
- **Looking for someone.** BOLOs on suspects who got away, and calls about a wanted person or a stolen car, come with a
  description: age, hair, clothes and their colors, or the car and its plate. The map shows a **circle to search**, not the
  person. New sightings move it and make it smaller. Get close enough to see them and they're marked. If a call's search
  drags on, a caller stays with the suspect and dispatch marks them for you. `search_areas = 0` in `lpdfr.ini` turns the
  circles off. (Clothes need ViceHook 0.28.1 or newer.)
- **People and cases > BOLOs and criminal files** lists who is wanted and what everyone has done. The MDT's **BOLOs** tab does too.

## Other units
Other officers work their own calls at places around the map, and you hear them on the radio. Some
turn into a call for help or a pursuit.

- **Respond** in the police menu (it's under Calls and dispatch too) sets your route. You can also just drive there.
- **Help call:** get close and the officer and suspects are there. Walk up: each suspect gives up, runs
  or turns on you.
- **Pursuit:** get close and a driver near you becomes their suspect, and the chase is yours.

## Career
**Police menu > Career.**

Career mode is **your choice each time you go on duty** (the *Career mode* row on the *Start of shift* screen, also
shown in the station locker room; your last choice is remembered). With it off there are no ranks, certification
perks, hearings, suspensions or transfers, all equipment and units are open, and nothing you do that shift counts toward
your career. Criminals, BOLOs and other units work either way.

- **Equipment and units you unlock.** They open with your record and stay yours. A hearing can
  withhold some of them for a few shifts:

  | What | Opens at |
  | --- | --- |
  | Spike strips | 3 pursuits |
  | PIT maneuver | 6 pursuits |
  | Plate reader | 10 stops |
  | Roadblocks | 10 pursuits |
  | K9 unit | 10 arrests |
  | K9 partner | 15 arrests |
  | Air support | 15 pursuits |
  | SWAT | 20 calls |

- **Cars go by your rank,** marked and [unmarked](Department-Vehicles.md#undercover-cars). Lose the rank and you lose the car:

  | Rank | Marked cars | Undercover cars |
  | --- | --- | --- |
  | Probationary Officer | Stanier | |
  | Officer | Montagne, Lowline | Stanier |
  | Senior Officer | Granger, Bison, Landstalker | Lowline, Montagne |
  | Corporal | Buffalo | Buffalo, Landstalker |
  | Sergeant | Gauntlet, Blast | Granger, Bison 1800 |
  | Lieutenant | Riot | Gauntlet |

  You only get your own department's marked cars. Where none of them is a Stanier, the lowest one on its list is open from
  the first day (the Landstalker in Capri, the Montagne in the Highway Patrol). **Career and shift > Career** in the police menu lists your
  department's cars and the rank each takes. The motor pool officer goes by your rank too; a police car you find on the
  street or on a lot you can always get into.

  Until then they're grey in the menus, with how far you are; the Career page lists them all. Patrol backup, medics, the fire
  department, transport, tow trucks, your partner, the MDT and the radar are always there, and dispatch still sends the
  helicopter by itself to look for a suspect who got out of sight. A career from before this keeps what its record has earned.
- **Ranks**, from Probationary Officer to Captain, earned by XP and shifts worked. A career from
  before this feature counts.
- **The XP bar:** earn some, and a bar comes up at the top of the screen. It has your rank and your XP, and what's left to
  the next rank. What you've just earned floats up into it, with what it was for, and the bar fills by that much. Enough XP but
  not enough shifts yet, or a promotion the board holds back? Then it says that instead.
  - In a chase or a fight, and while a menu or the MDT is open, it waits: what you earned until then comes as one.
  - The 1 XP for a traffic stop waits until the stop is over, unless something else is earned on it.
  - After a hearing it goes down by what the board took.
  - `xp_bar = 0`, or *Settings > Screen > XP bar*, turns it off.
- **Certifications**, each with an effect. Once you have what one needs, pick **Take the course** on the Career page:

  | Certification | Needs | Effect |
  | --- | --- | --- |
  | Pursuit driving | Officer, 8 pursuits | Three units join your pursuits instead of two. |
  | Crisis negotiation | Senior Officer, 20 arrests | Suspects give up more often when you order them to. |
  | Tactical operations | Corporal, 30 calls | Your SWAT officers shoot more accurately. |
  | Investigations | Senior Officer, 15 arrests, 10 calls | A judge is half as likely to throw out what you charge people with. |

- **Commendations** for what you do on the street.
- **Discipline:** somebody has to report you, and you can see them do it. [More below](#discipline).
- **Charges need evidence.** The menu tells you how each one stands before you book them, and what would help.
  [More below](#evidence).
- **Your department** is the one of your first career shift. You can work a shift for any other agency: the start screen then
  opens on that one next time.
- **Transfers:** ask for another department (from the rank of Officer, and two shifts after your last move). If approved, the go-on-duty page
  starts you there.

### Evidence
Everybody you deal with has a folder, and a judge goes by what's in it. Most of it comes in by itself: a warrant, a stolen car
report, a breath or field test, what you find on them or in their car, what you saw them do, your body camera, what
people tell you, and what they admit.

**How strong a charge is:**

| | In court |
|---|---|
| Thin (only your word, or little more) | Mostly thrown out |
| Fair | Thrown out now and then |
| Strong | Rarely thrown out |
| Airtight | Nearly always stands |
| Nothing behind it (red) | Always thrown out. A serious charge like that, murder or robbery, is reported to Internal Affairs; a lesser one now and then |

Someone with a warrant, a driver over the limit, or somebody who attacked you is a strong case as it is. On a call, ask the people there
and look around: every further thing helps, and several different ones help more than many of the same.

**On the ground.** A gun somebody dropped, their casings, blood, and what they threw away while running stay where it happened, and so
does what belongs to a call. The status bar says when something lies near you. Take out your flashlight (**Flashlight** is
then on top in the police menu; or say "get my flashlight out") and shine it over the ground: what the light finds gets a marker. The light on your gun
works too. Walk up and press **E** (**LT + A** on a controller) to bag it. You see a gun or a knife without a light when you're next to it.

**Whose is it?** What you saw somebody drop goes into their case. The rest waits under **Nobody's yet** until the lab has a match, or
until you put it into a case yourself.

**Where to look:** *People and cases > Evidence* in the police menu, or the **Evidence** tab of the MDT. Everybody has a page with
their charges, a bar for how strong each one is, what would still help, and everything you have. When something comes in, a small card
shows it and how the case stands now.

**DNA.** With somebody in custody, pick **Take a DNA sample** in their menu, with your hands free. The lab compares it with the blood and
the weapons you've bagged, and fired rounds with the guns you have. Dispatch tells you what came of it a minute or two later,
also after they're booked. It counts as long as the judge hasn't decided.

After the hearing you're told what settled it, or why it was thrown out. A conviction on evidence you went and got (found, asked for, or matched by the lab) is worth 5 XP.
`evidence = 0` in lpdfr.ini turns all of this off.

### Discipline
Hurt a bystander, or kill someone who was no threat, and the people who can see it are real witnesses.

**What they did to you counts.** Nobody reports you for force against somebody who

- has a gun, or is fighting you or another officer;
- **used a car as a weapon**: ran you or an officer down, drove straight at you without braking, or kept ramming your car.
  That's the driver, for a minute or so and also after they get out, and for a few seconds whoever was in there with them;
- just hurt you some other way.

Now and then somebody who saw it comes up to tell you so. It ends when they give up: hands up and nothing in them, and
hurting them is held against you again. The same goes for a fist fight you started. A car that runs into yours isn't your
doing, and neither is a death somebody else caused.

Everybody else who sees it:

- Some take their **phone out and film you**. They keep you in the picture, walk after you and stop when you're gone or
  they've had enough. A plate over their head shows how long the video is. Then they stand still and send it.
- Some **call it in**, the phone at their ear. Somebody you hurt may do that too, once they're back on their feet.
- What's on the video is what you did in that time: your gun out, the ambulance there, you driving off.
- Nobody there: nobody reports it. A death is still looked into, and now and then traced to you.

Until it's sent you can talk to them, with the same panel as for anybody else:

| You say | What it does |
| --- | --- |
| *Tell them what happened* | They may let it go, more often when an ambulance is on its way. If not, it still counts for you. |
| *Give your badge number* | Counts for you at the hearing. |
| *Ask them to step back* | They film you from further off. |
| *Take the phone* | The video is gone. They report that you took it, and that is worse than most things on it. |

Aim at a witness and it's on the video, as a complaint of its own. That goes for the people who follow you around with a
phone, too. You're also reported for booking someone with nothing to charge them with, and for charges a judge finds
nothing behind.

**The hearing.** Every complaint goes on your file: the MDT's **Discipline** tab, or *Police menu > Career > Discipline*.
Three points and Internal Affairs opens a case, a few minutes later dispatch calls you. **You attend on the MDT**: park a
police car, open the laptop and pick *Attend the hearing*. The board reads each allegation and shows you the evidence,
and you answer:

| Your answer | |
| --- | --- |
| *Own up to it* | Always held against you, but for less than anything else. |
| *Say it was justified* | They look at whether you'd just been hurt, at what your body camera shows, and at what you did afterwards: an ambulance and a word with the witness help, leaving or aiming at them doesn't. |
| *Deny it* | Can work when it's one person's word against yours. Against a video, or your own body camera, it makes it worse. |
| *No comment* | They go by the evidence. |

The board waits ten minutes. Time on a call, a stop or a chase doesn't count, and what's left is kept for your next
shift. Don't turn up, or leave before it's over, and they decide without you, harder.

**Your body camera.** With the [LPDFR Body Camera](https://github.com/LPDFRMOD/LPDFR-Body-Camera) plugin (**from its version 1.0.1 on**), what it records is
evidence. It keeps the 30 seconds before it starts, and it starts by itself when you or an officer beside you fires a gun or a
taser. *Your body camera* under a complaint shows what's on it, moment by moment, with pictures from your screen.

- **It shows them coming at you**, with a car, a gun or their fists: the complaint is closed before it gets to a hearing, as
  long as you stayed. If you killed them, you also need to have warned them or called an ambulance.
- **It shows a gunfight, or your lights on the way to a call:** that speaks for you when you say it was justified.
- **It shows their hands up, or nothing they did:** that's proof against you, and denying it is a lie on the record.
- **It wasn't recording:** the board notes that, and goes by the witnesses.

The officers with you wear one too. When yours missed it, theirs counts if they stood within 30 meters and could see it (there are
no pictures with it: those are from your screen). What's
on camera is evidence in court, too.

**What it costs you:**

| | |
| --- | --- |
| Written reprimand | 50 XP, and no promotion for 2 shifts. It comes off your file after 5 clean shifts. |
| Suspension | **Your shift ends there and then.** No new one in career mode for 10 minutes (longer each time), 200 XP, and 3 shifts on probation. |
| Demotion | You lose a rank, every special unit and the undercover cars for 5 shifts, and you're on a final warning. You're suspended too: 200 XP, and no new shift in career mode for 15 minutes (longer each time). |
| Dismissal | Only on a final warning. Your career starts over: rank, record and everything you unlocked. Another department takes you on after 15 minutes. The old file is kept beside the new one in `mods\lpdfr`. |

On **probation** there's no promotion and no transfer, any complaint goes straight to the board, and what the misconduct was
about is withheld: SWAT, the K9 and your K9 partner for force; PIT, spikes and the undercover cars for driving; the plate
reader for paperwork; and the certificates that go with them. A shift counts after ten minutes on duty.

With career mode off none of this happens. While you're suspended you can still play: turn the *Career mode* row off, on the
*Start of shift* screen or at the top of the **Career** page, and go on duty.

Settings for all of this are in [Settings](Settings.md).
