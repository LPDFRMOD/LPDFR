// Callouts: dispatch sends you calls near you. Every call is a definition: who is involved (one or more people,
// an attacker and a victim, a group, a driver, two racers, someone fighting an officer), how they behave when you
// arrive (comply / flee / fight weights), what they carry (a gun, a warrant, drink, a stolen car), and twists
// that change the call while you're on it (event= lines: on arrival, after a while, when you get close, once
// they're stopped). Definitions come from, in order (a later one with the same [id] replaces an earlier one):
// LPDFR's built-in calls, mods\lpdfr\callouts.ini, every .ini in mods\lpdfr\callouts\ (callout packs), and
// other mods through ViceHook's event bus (docs/CALLOUTS.md).
#include "affairs.h"
#include "police.h"
#include "radio.h"
#include "fleet.h"
#include "places.inc"
#include "api.h"
#include "booking.h"
#include "carlook.h"
#include "evidence.h"
#include "input.h"
#include "lookwords.h"
#include "mdt.h"
#include "meeting.h"
#include "pedlook.h"
#include "plates.h"
#include "searcharea.h"
#include "waitrules.h"

#include <cctype>
#include <cstring>
#include <deque>
#include <random>

namespace callouts
{
extern int distance;
namespace
{
enum class Kind
{
  Single,  // one person on foot
  Assault, // an attacker and a victim
  Group,   // two or three people fighting each other
  Driver,  // a driver
  Racers,  // two drivers
  Officer, // someone attacking a police officer
  Script,  // a plugin's own call (api.cpp runs its callbacks): it makes the scene and its suspects
  Fire     // something on fire: close the road, move people back, call the fire department
};

// A twist: when TRIGGER happens (once per call), with CHANCE percent, do ACTION.
enum class Trigger
{
  Arrive,  // you arrive on scene
  After,   // ARG seconds after you arrived
  Near,    // you come within ARG metres of a suspect
  Stopped  // a suspect is stopped (they complied, or you stopped them)
};
enum class Action
{
  Flee,       // the suspect runs (a pursuit)
  Fight,      // the suspect attacks you
  Surrender,  // hands up
  Comply,     // stops and waits for you
  Arm,        // the suspect has a gun after all
  Accomplice, // another suspect turns up; TEXT: what they do (fight, flee or comply)
  VictimFlee, // the victim runs away
  Say,        // the suspect says TEXT
  Notify,     // a message on screen: TEXT
  Radio,      // dispatch says TEXT
  Backup,     // a Code 3 unit is sent to you
  End         // the call ends; TEXT: the outcome
};
struct Event
{
  Trigger trigger = Trigger::Arrive;
  float arg = 0.f;
  int chance = 100;
  Action action = Action::Notify;
  std::string text;
  bool all = false; // the action is for every suspect, not just the first
};

struct Def
{
  std::string id, title, details, onScene; // title, details and on_scene may hold variants: a | b | c
  Kind kind = Kind::Single;
  int comply = 50, flee = 30, fight = 20;
  int armed = 0; // percent
  bool warrant = false, drunk = false, stolen = false;
  int weight = 10, code = 2;
  bool enabled = true;
  int minSuspects = 0, maxSuspects = 0; // single and group calls: how many (0: the kind's own number)
  std::vector<Event> events;
  bool eventsSet = false; // any event= line (event=none clears): without one, a replacement keeps the old twists
  bool gone = false;  // removed: dropped once no call is on
  std::string source; // where it came from (built-in, callouts.ini, a pack, a mod)
  int script = -1;    // Kind::Script: the plugin call's index in api.cpp
  // Title and details are still LPDFR's own (callouts.ini starts as a copy of them): at a named place they're swapped
  // for text that fits the place. Someone's own text is left as they wrote it.
  bool stockText = false;
  std::string caseId; // case=: whose story it has ("" its own id's, "none" no investigation)
  std::vector<PlaceKind> places; // place=: the kinds of named place it happens at (none with placesSet: on a street)
  bool placesSet = false;
};

const char* const kDefaults = R"(# LPDFR callouts. Each [section] is one call dispatch can send you.
# Edit while the game is closed. Add your own sections to make new calls.
#
#   title     what dispatch calls it
#   details   what the caller reported (shown when you respond)
#   on_scene  shown when you arrive (optional)
#   kind      single   one person on foot
#             assault  an attacker and a victim (the attacker is the suspect)
#             group    two or three people fighting each other (all suspects)
#             driver   a driver in a car
#             racers   two drivers racing each other
#             officer  someone attacking a police officer
#             fire     something alight: close the road, move people back, call the fire department
#   comply / flee / fight   how likely each reaction is when you arrive (relative weights)
#                           a driver who complies pulls over; one who fights gets out and attacks
#   armed     percent chance the suspect has a gun
#   warrant   1 = the suspect has an outstanding warrant
#   drunk     1 = the suspect is over the legal limit
#   stolen    1 = the car is reported stolen (driver kinds)
#   weight    how often this call comes up compared to the others
#   code      2 = respond normally, 3 = lights and siren
#   enabled   0 turns the call off
#   suspects  how many people (single and group calls), like 2 or 1-3
#   title / details / on_scene can hold variants: Burglary|Break-in  (one is picked each time), and
#             {district} {direction} {distance} {desc} {callsign} {place} are filled in
#   place     where it happens (people on foot): store, gas, bar, food, bank, park, venue, home, gym or
#             street, one or several like store,gas (left out: LPDFR's own choice for that call)
#   event     a twist, as many lines as you like:  event=<when> [chance%] -> <what>[:<text>]
#             when:  arrive | after:<seconds> | near:<metres> | stopped
#             what:  flee | fight | surrender | comply | arm   (add :all for every suspect)
#                    accomplice:<fight|flee|comply> | victim_flee | say:<line> | notify:<text>
#                    radio:<text> | backup | end:<outcome>
#             A section that replaces one of LPDFR's calls keeps its twists unless it has event= lines
#             of its own (event=none removes them).

[suspicious]
title=Suspicious person
details=A caller reports a person acting suspiciously.
on_scene=Talk to the subject: check their ID and decide what to do.
kind=single
comply=55
flee=25
fight=20
armed=5
weight=12
event=near:10 12% -> arm
event=near:8 12% -> fight
event=stopped 10% -> flee

[assault]
title=Assault in progress
details=Two people are fighting. One of them is attacking the other.
kind=assault
comply=10
flee=45
fight=45
weight=10
code=3
event=arrive 35% -> victim_flee
event=after:25 20% -> accomplice:fight

[armed]
title=Armed suspect
details=A caller reports a person with a gun. Approach with caution.
kind=single
comply=10
flee=15
fight=75
armed=100
weight=6
code=3
event=near:25 35% -> surrender
event=arrive 50% -> say:Stay back! I swear I'll do it!

[stolen]
title=Stolen vehicle
details=A vehicle reported stolen was seen nearby. Stop the driver.
kind=driver
comply=25
flee=75
fight=0
stolen=1
weight=9
code=3
event=stopped 20% -> flee

[warrant]
title=Wanted person
details=A person with an outstanding warrant was seen nearby.
on_scene=Confirm their identity and take them into custody.
kind=single
comply=40
flee=45
fight=15
warrant=1
weight=9
event=stopped 25% -> flee
event=near:6 10% -> fight

[shots]
title=Shots fired
details=Several callers report gunshots. A person with a gun was seen leaving.
kind=single
comply=5
flee=35
fight=60
armed=100
weight=5
code=3
event=after:20 30% -> accomplice:fight
event=arrive -> radio:All units, shots fired in {district}. Use caution.

[drunk]
title=Drunk and disorderly
details=An intoxicated person is shouting at passersby.
on_scene=Check how drunk they are: a field sobriety test and a breathalyzer are in the Talk menu.
kind=single
comply=60
flee=15
fight=25
drunk=1
weight=10
event=after:40 20% -> fight
event=arrive 40% -> say:Heeey, officer! Come have a drink!

[shoplifter]
title=Shoplifter
details=Store security reports a shoplifter who just ran out of a shop.
kind=single
comply=15
flee=80
fight=5
weight=9
event=near:12 20% -> surrender

[reckless]
title=Reckless driver
details=Callers report a car weaving through traffic at high speed.
kind=driver
comply=55
flee=45
fight=0
weight=9

[dui]
title=Possible DUI
details=A caller is following a car that keeps drifting across lanes.
on_scene=Pull the car over and test the driver.
kind=driver
comply=75
flee=25
fight=0
drunk=1
weight=9
event=stopped 15% -> flee

[hitrun]
title=Hit and run
details=A car struck another vehicle and drove off.
kind=driver
comply=30
flee=70
fight=0
weight=7
code=3

[fight]
title=Street fight
details=A group of people are fighting in the street.
kind=group
comply=30
flee=40
fight=30
weight=7
code=3
event=near:15 30% -> flee:all

[domestic]
title=Domestic disturbance
details=Neighbors report a couple screaming at each other. It may be getting physical.
kind=assault
comply=50
flee=20
fight=30
weight=8
event=arrive 30% -> victim_flee
event=near:8 25% -> fight
event=arrive 30% -> say:This is a private matter!

[trespass]
title=Trespasser
details=A property owner reports someone on their land who refuses to leave.
kind=single
comply=75
flee=20
fight=5
weight=8
event=stopped 10% -> flee
event=arrive 40% -> say:I have every right to be here!

[racing]
title=Street racing
details=Two cars are racing through the streets.
kind=racers
comply=20
flee=80
fight=0
weight=5
code=3

[officer]
title=Officer needs assistance
details=An officer is being attacked. All available units respond.
kind=officer
comply=5
flee=25
fight=70
armed=40
weight=4
code=3
event=arrive -> backup
event=after:15 30% -> accomplice:fight
)";

// LPDFR's newer calls, always loaded (a section with the same [id] in callouts.ini or a pack replaces one; enabled=0
// turns one off). Same format as callouts.ini.
const char* const kExtra = R"(
[burglary]
title=Burglary in progress|Break-in in progress|Residential burglary
details=A homeowner hears someone breaking in downstairs.|Neighbors see people climbing through a window in {district}.|An alarm company reports a forced entry, someone is still inside.
kind=single
suspects=1-2
comply=20
flee=60
fight=20
armed=15
weight=8
code=3
event=near:20 30% -> flee:all
event=after:20 25% -> accomplice:flee
event=arrive 30% -> radio:{callsign}, caller says the suspects are still on the property.

[robbery]
title=Armed robbery|Robbery in progress|Store robbery
details=A clerk reports a robbery at gunpoint. The suspect is still nearby.|A person with a gun just robbed a convenience store in {district}.
kind=single
comply=10
flee=50
fight=40
armed=80
weight=6
code=3
event=near:25 30% -> fight
event=near:12 25% -> surrender
event=arrive -> radio:All units, armed robbery suspect in {district}, approach with caution.

[carjacking]
title=Carjacking|Vehicle hijacking
details=A driver was pulled out of their car at a light. The suspect took off in it.|A caller reports a carjacking in {district}, the suspect may be armed.
kind=driver
comply=10
flee=80
fight=10
armed=40
stolen=1
weight=6
code=3
event=stopped 30% -> fight

[vandalism]
title=Vandalism|Graffiti in progress|Criminal mischief
details=Someone is spray painting a wall in {district}.|A caller reports kids smashing car windows.|A person is kicking in shop windows.
kind=single
suspects=1-3
comply=45
flee=50
fight=5
weight=8
event=near:20 40% -> flee:all
event=stopped 20% -> say:It's art, man! It's not a crime!

[noise]
title=Noise complaint|Loud party|Disturbance
details=Neighbors complain about loud music and shouting.|A caller reports a party that's out of control in {district}.
kind=single
comply=80
flee=5
fight=15
drunk=1
weight=8
event=arrive 50% -> say:What? I can't hear you over the music!
event=stopped 15% -> fight

[panhandler]
title=Aggressive panhandler|Person harassing customers
details=A person is following shoppers and demanding money.|Store staff report a person blocking the entrance and yelling at customers.
kind=single
comply=60
flee=15
fight=25
weight=7
event=near:8 20% -> fight
event=arrive 40% -> say:I just need a couple bucks, that's all!

[crisis]
title=Person in crisis|Welfare check|Distressed person
details=A caller reports a person shouting and talking to themselves in the street.|Family members ask for a welfare check, the person isn't answering.|A person is standing in traffic yelling at cars.
on_scene=Approach calmly. Talk to them before anything else.
kind=single
comply=55
flee=30
fight=15
weight=7
event=arrive 60% -> say:Stay back! Everybody's watching me!|Please, just leave me alone!
event=after:30 40% -> surrender
event=near:4 10% -> fight

[roadrage]
title=Road rage|Drivers fighting in traffic
details=Two drivers are tailgating and cutting each other off.|Two cars are chasing each other through {district} after a fender bender.
kind=racers
comply=30
flee=40
fight=30
weight=6
code=3
event=stopped 10% -> fight

[wrongway]
title=Wrong-way driver|Vehicle driving against traffic
details=Several callers report a car driving the wrong way.|A car is driving into oncoming traffic in {district}.
kind=driver
comply=60
flee=40
fight=0
drunk=1
weight=5
code=3

[asleep]
title=Driver asleep at the wheel|Unresponsive driver
details=A car is stopped in a lane with the driver slumped over.|Callers report a driver passed out at a green light.
on_scene=Wake the driver, then check if they're fit to drive.
kind=driver
comply=90
flee=10
fight=0
drunk=1
weight=6
event=stopped 20% -> flee
event=stopped 30% -> say:Huh? What? Where am I?

[drugdeal]
title=Drug deal in progress|Narcotics activity
details=A caller sees two people trading packages on a corner in {district}.|Residents report drug dealing outside an apartment block.
kind=single
suspects=2
comply=20
flee=60
fight=20
armed=25
weight=7
event=near:25 50% -> flee
event=after:15 25% -> accomplice:fight

[barfight]
title=Bar fight|Fight outside a bar
details=Bouncers report a brawl spilling into the street.|Several drunk patrons are fighting outside a bar in {district}.
kind=group
suspects=2-4
comply=30
flee=30
fight=40
drunk=1
weight=6
code=3
event=near:10 30% -> fight:all

[driveoff]
title=Gas drive-off|Fuel theft
details=A driver filled up and drove off without paying.|A gas station reports a car that left without paying.
kind=driver
comply=40
flee=60
fight=0
weight=6

[felon]
title=Fleeing felon|Escaped prisoner spotted
details=A person who walked away from a work program was seen in {district}.|A wanted felon was recognized by a store clerk.
kind=single
comply=15
flee=70
fight=15
armed=30
warrant=1
weight=5
code=3
event=near:20 40% -> flee
event=arrive -> radio:All units, the subject is a known flight risk.

[brandishing]
title=Person waving a gun|Brandishing a weapon
details=Someone is waving a pistol at passing cars.|Callers report someone threatening people with a gun in {district}.
kind=single
comply=15
flee=25
fight=60
armed=100
weight=4
code=3
event=near:25 45% -> surrender
event=arrive -> say:Back off! Everybody back off!

[getaway]
title=Robbery getaway car|Bank robbery suspects fleeing
details=A bank was robbed, the suspects drove off in a car. They're armed.|Robbery suspects are fleeing in a car through {district}.
kind=driver
comply=5
flee=85
fight=10
armed=70
stolen=1
weight=4
code=3
event=arrive -> radio:All units, robbery suspects are armed and dangerous.
event=stopped 40% -> fight

[harassment]
title=Harassment|Person being followed
details=A caller reports someone following them and shouting at them.|A caller says someone keeps grabbing people's arms in {district}.
kind=assault
comply=55
flee=30
fight=15
weight=6
event=arrive 40% -> victim_flee
event=stopped 20% -> say:I didn't touch anybody!

[hitrunped]
title=Hit and run, pedestrian struck|Pedestrian hit by a car
details=A car hit a pedestrian and didn't stop.|Witnesses say a driver ran over someone in {district} and kept going.
kind=driver
comply=20
flee=80
fight=0
weight=4
code=3
event=arrive -> radio:EMS has been dispatched to the victim. Find that car.

[streettakeover]
title=Street takeover|Cars doing donuts in an intersection
details=Cars are blocking an intersection and doing donuts in {district}.|A crowd is watching cars spin out in a parking lot.
kind=racers
comply=10
flee=85
fight=5
weight=4
code=3

[pursesnatch]
title=Purse snatching|Bag snatched
details=Someone grabbed a bag and ran off.|A caller reports a purse snatcher in {district}.
kind=single
comply=15
flee=75
fight=10
weight=6
code=3
event=near:15 25% -> surrender
event=stopped 15% -> flee

[mugging]
title=Mugging in progress|Street robbery
details=A caller sees someone being robbed.|A person is being shaken down for their wallet in {district}.
kind=assault
comply=10
flee=60
fight=30
weight=5
armed=30
code=3
event=arrive 50% -> victim_flee
event=near:12 20% -> surrender

[carbreakin]
title=Vehicle break-in|Car prowler
details=Someone is trying car door handles.|A caller watched a person smash a car window in {district}.
kind=single
comply=25
flee=65
fight=10
weight=7
suspects=1-2
code=2
event=near:20 30% -> flee:all
event=stopped 20% -> say:It's my cousin's car!

[atm]
title=ATM tampering|Skimmer being fitted
details=Someone is prying at a cash machine.|A bank camera shows two people fitting something to the ATM.
kind=single
comply=25
flee=60
fight=15
weight=4
suspects=1-2
armed=15
code=2
event=arrive 30% -> say:It ate my card, officer!

[prowler]
title=Prowler|Someone looking in windows
details=A resident sees a person creeping around the house.|Neighbors report someone looking into windows in {district}.
kind=single
comply=35
flee=50
fight=15
weight=6
armed=10
event=near:12 25% -> flee
event=stopped 15% -> flee

[squatters]
title=Squatters|People in a closed building
details=The owner says people have broken in and are living there.|A caller reports people inside a building that should be empty.
kind=single
comply=55
flee=25
fight=20
weight=5
suspects=2-3
event=arrive 40% -> say:We got nowhere else to go!
event=stopped 15% -> fight

[metaltheft]
title=Metal theft|Copper thieves
details=Someone is stripping cable and pipe.|A caller hears cutting and banging behind a building in {district}.
kind=single
comply=20
flee=65
fight=15
weight=4
suspects=1-2
armed=10
code=2
event=near:20 40% -> flee:all

[fireworks]
title=Illegal fireworks|People setting off fireworks
details=Someone is firing rockets between the houses.|Callers report loud bangs and rockets in {district}.
kind=single
comply=60
flee=35
fight=5
weight=5
suspects=1-3
event=near:18 30% -> flee:all
event=arrive 30% -> say:It's just a few rockets, relax!

[dumping]
title=Illegal dumping
details=Someone is unloading trash where they shouldn't.|A caller reports a person dumping bags and tires in {district}.
kind=single
comply=70
flee=25
fight=5
weight=4
event=stopped 20% -> say:Everybody dumps here!

[kidnap]
title=Attempted abduction|Person being dragged away
details=A caller sees someone being dragged along the street.|A person is screaming for help while someone pulls at them in {district}.
kind=assault
comply=10
flee=55
fight=35
weight=3
armed=35
code=3
event=arrive 60% -> victim_flee
event=arrive -> radio:All units, possible abduction in {district}.
event=near:15 25% -> surrender

[clerk]
title=Customer attacking staff|Clerk being assaulted
details=A customer is attacking someone behind the counter.|Staff are being threatened after refusing a sale.
kind=assault
comply=20
flee=35
fight=45
weight=5
code=3
event=arrive 40% -> victim_flee
event=arrive 30% -> say:They started it! Ask anyone!

[gang]
title=Armed group|Gang gathering
details=A caller sees several people passing a gun around.|Residents report a group looking for trouble in {district}.
kind=group
comply=25
flee=45
fight=30
weight=3
suspects=3-4
armed=60
code=3
event=near:20 30% -> flee:all
event=arrive -> radio:All units, armed group reported in {district}.

[parking]
title=Parking dispute|Neighbors arguing
details=Two people are about to come to blows over a parking space.|A caller reports neighbors shoving each other in {district}.
kind=group
comply=65
flee=10
fight=25
weight=6
suspects=2
event=arrive 50% -> say:That is MY spot! It's always been my spot!

[crowd]
title=Unruly crowd
details=A group is blocking the way and shoving people.|A caller says a crowd is getting out of control in {district}.
kind=group
comply=50
flee=30
fight=20
weight=4
suspects=3-4
drunk=1
code=3
event=near:12 20% -> flee:all

[suspended]
title=Suspended driver|Driver with a warrant
details=A plate camera flagged a driver with a suspended license.|A caller recognized a wanted person at the wheel in {district}.
kind=driver
comply=60
flee=35
fight=5
weight=6
warrant=1
event=stopped 20% -> say:I was only going to work!
event=stopped 10% -> flee

[phonedriver]
title=Distracted driver
details=Callers report a driver filming while driving.|A car keeps mounting the curb, the driver is on their phone.
kind=driver
comply=85
flee=15
fight=0
weight=5
event=stopped 40% -> say:I was just checking the map!

[driveby]
title=Drive-by shooting suspects
details=Shots were fired from a passing car.|Witnesses give the car that shot up a shop front in {district}.
kind=driver
comply=5
flee=60
fight=35
weight=2
armed=100
code=3
event=arrive -> radio:All units, drive-by suspects are armed. Do not approach alone.
event=arrive -> backup

[vanjack]
title=Delivery vehicle stolen
details=A courier says someone drove off with their vehicle.|A delivery driver watched their vehicle leave without them.
kind=driver
comply=20
flee=75
fight=5
weight=4
stolen=1
code=3
event=stopped 25% -> flee
event=stopped 20% -> say:I thought it was abandoned!

[armedrage]
title=Road rage with a gun
details=A driver flashed a pistol at another car.|Two cars are fighting it out, someone has a gun.
kind=racers
comply=20
flee=45
fight=35
weight=2
armed=60
code=3
event=arrive -> radio:All units, one of the drivers may be armed.

[wanderer]
title=Lost person|Confused person
details=Someone is wandering about and does not seem to know where they are.|A family reports a relative who walked off in {district}.
kind=single
comply=90
flee=10
fight=0
weight=5
event=arrive 60% -> say:Have you seen my street? It was right here...

[binfire]
title=Trash can fire|Dumpster fire
details=A trash can is in flames and people are standing around it.|A caller reports flames coming out of a trash can in {district}.
on_scene=Close the road, move people back and get the fire department in.
kind=fire
comply=30
flee=60
fight=10
weight=3
code=3

[rubbishfire]
title=Trash fire
details=A pile of trash has caught fire by the road.|Callers report burning trash in {district}.
on_scene=Close the road, move people back and get the fire department in.
kind=fire
comply=30
flee=60
fight=10
weight=3
code=3

[debrisfire]
title=Fire by the roadside|Debris on fire
details=Something is burning at the edge of the road, traffic is still driving past.|A caller reports a fire by the road in {district}.
on_scene=Close the road, move people back and get the fire department in.
kind=fire
comply=30
flee=60
fight=10
weight=3
code=3

[carfire]
title=Vehicle fire|Car on fire
details=A parked car is on fire.|Several callers report a car in flames in {district}.
on_scene=Close the road, move people back and get the fire department in.
kind=fire
comply=30
flee=60
fight=10
weight=4
code=3
)";

// A deque, and calls are only marked when they're removed (dropped between calls, in the tick): plugins may add and
// remove calls from their callbacks while a definition is in use, and neither moves it.
std::deque<Def> g_defs;
std::vector<Def> g_apiDefs; // calls other mods registered (kept when the files are loaded again)
struct Inbox
{
  std::string name, json;
};
std::vector<Inbox> g_inbox; // API requests, handled on LPDFR's own tick
bool g_busy = false;        // 10-6: you told dispatch you're busy, no calls until 10-8
bool g_1099 = false;        // 10-99: shots fired; stays until you go 10-8 yourself
double g_clearAt = 0;       // the last moment anything was going on (a call, a chase, a stop, a prisoner...)
bool g_owe108 = false;      // something happened since the last 10-8: dispatch says it when you're clear


// Why dispatch won't send you a call now (nullptr: it will). PAUSE: a while to get your breath back counts as well (not
// when it's you who asks for one).
const char* holdReason(bool pause = true)
{
  if (g_busy)
    return "you're 10-6";
  if (g_1099)
    return "you're 10-99";
  if (contacts::custodyCount() > 0)
    return "you have someone in custody";
  // A traffic stop or someone detained: dispatch waits until you've let them go (or arrested them and booked
  // them), then a minute more.
  bool traffic = false;
  if (contacts::stoppedCount(&traffic) > 0)
    return traffic ? "you're on a traffic stop" : "you have someone detained";
  std::string crime;
  if (ambient::status(&crime))
    return "you're dealing with something on patrol";
  if (pursuit::active())
    return "you're in a pursuit";
  if (dispatch::engaged())
    return "you're helping another unit";
  if (scene::fistfight() || (pause && scene::gunfight()))
    return "you're in a fight";
  // (Somebody still on their way to you, whom you may not have seen: no reason to turn down a call you ask for.)
  if (pause ? meeting::on() : !meeting::people().empty())
    return "you're talking to somebody";
  // A minute to clear the last scene before anything new (back 10-8).
  if (pause && core::now() - g_clearAt < 60.0)
    return "you're clearing the last scene";
  return nullptr;
}

enum class Act
{
  Waiting,
  Comply,
  Flee,
  Fight
};

struct Suspect
{
  Ped ped;
  Vehicle car; // the car made for them (driving calls): released with the call
  int blip = 0;
  Act act = Act::Waiting;
  bool resolved = false;
  const char* outcome = nullptr;
  double farSince = 0, nextAim = 0;
  bool yields = false; // still driving, and will pull over for your lights or your signal
  double nextWait = 0; // told to go on waiting for you
  double behindSince = 0;
};

enum class State
{
  None,
  Pending,
  EnRoute,
  OnScene
};

struct Call
{
  State state = State::None;
  int def = 0;
  std::vector<Suspect> suspects;
  Ped victim;    // assault victim or attacked officer
  Ped witness;   // someone who saw it (cases.cpp)
  bool parked = false; // two drivers who have pulled over and got out before you get there
  double offeredAt = 0, acceptedAt = 0;
  waitrules::Answer answer; // how long it has waited for yours
  // A call away from you: the people are made at the scene when you get close.
  bool atScene = false, spawned = false;
  Vector3 scene{};
  float sceneHeading = 0.f;
  int sceneBlip = 0;
  bool routedBack = false; // the way back to the scene was put on the map
  std::vector<uint64_t> pedModels, carModels; // what people and cars look like around here
  // Their models are asked for on the way there, so making them doesn't hold up LPDFR's script (and the HUD it draws).
  bool castChosen = false, castLoaded = false;
  double nextPrefetch = 0, castWaitSince = 0;
  std::string officerModel; // "officer needs assistance": who the officer will be
  std::string title, details, onScene;        // this call's text (a variant, placeholders filled)
  std::string report, look;                   // the details without the description; who (or what car) to look for, in short
  std::vector<char> fired;                    // the definition's events that already happened
  std::vector<char> globalFired;              // the twists every call can have
  bool profiled = false;                      // the suspects' backgrounds rolled
  std::vector<std::pair<Ped, int>> asked;     // questions about the call already reacted to (person, topic)
  double onSceneAt = 0;
  std::string place; // the named place it happens at ("the 247 Gas in Belville"), "" on a street
  PlaceKind placeKind = PlaceKind::Store; // what kind of place that is (when there is one)
  bool attackNoticed = false;             // "The suspect is attacking!" was shown (once a call, not per suspect)
  bool victimMade = false;                // the attacked officer was made for the call (not one of the game's own)
  // Fire calls: the people standing about, someone hurt, maybe the one who started it, the burning car and your cones.
  struct Onlooker
  {
    Ped ped;
    bool back = false; // told to move back
  };
  std::vector<Onlooker> onlookers;
  Ped injured, arsonist;
  bool injuredSeen = false, roadShut = false, saidOut = false;
  Vehicle fireCar;
  std::vector<Entity> cones;
  // Someone wanted, on foot or in a car: a circle on the map to look for them in, by their description.
  searcharea::Area area;
  int areaBlip = 0;
  bool found = false, described = false;
  double nextLook = 0, spawnedAt = 0;
};
// Officers made for "officer needs assistance" calls that ended: they walk off and are taken away once out of sight
// (not left wandering the streets with the call's guns).
struct Leaving
{
  Ped ped;
  double since = 0;
};
std::vector<Leaving> g_leaving;
Call g;

// Anything on your hands right now: a call (waiting or active), a chase, someone stopped or in custody, a crime on
// patrol, a transport, another unit you're helping, a 10-99.
bool engaged()
{
  std::string crime;
  return g.state != State::None || pursuit::active() || contacts::stoppedCount() > 0 || contacts::custodyCount() > 0 ||
         ambient::status(&crime) || transport::busy() || dispatch::engaged() || g_1099;
}
double g_nextOffer = 0;
// The call you picked from the list, when there was no place for it: dispatch goes on looking for a while.
struct Wanted
{
  std::string id;
  double since = 0, next = 0;
};
Wanted g_want;
void giveStory(bool moving);
bool parkBoth();
bool spawnActors(); // the people of a call away from you, made when you get close
bool spawnFire();
void fireJob(double now);
void endFireScene();
std::string fireObjective();
void closeRoad();
void openRoad();
void prefetch(double now);
bool castReady(double now, float away);
void startScene();
bool g_waypoint = false; // LPDFR set the map waypoint for this call
bool g_ending = false;   // a plugin call's onEnded is running: ending the call from there does nothing more
std::string g_endHow;    // how the call ended, for a plugin call's onEnded ("Cancelled" when it was just dropped)
Vector3 g_waypointAt{};
double g_nextWaypoint = 0;

void dropWaypoint()
{
  if (g_waypoint)
    game::clearWaypoint();
  g_waypoint = false;
}
bool g_wasOnDuty = false;

const Def& def()
{
  return g_defs[size_t(g.def)];
}

bool scripted()
{
  return g.state != State::None && def().kind == Kind::Script;
}

bool drivers(Kind k)
{
  return k == Kind::Driver || k == Kind::Racers;
}

// FALSE: no such kind.
bool kindOf(const std::string& s, Kind* out)
{
  static const std::pair<const char*, Kind> k[] = {{"single", Kind::Single}, {"assault", Kind::Assault},
                                                   {"group", Kind::Group},   {"driver", Kind::Driver},
                                                   {"racers", Kind::Racers}, {"officer", Kind::Officer},
                                                   {"fire", Kind::Fire}};
  for (const auto& e : k)
    if (s == e.first)
      return *out = e.second, true;
  return false;
}

bool placeOf(const std::string& s, PlaceKind* out)
{
  static const std::pair<const char*, PlaceKind> k[] = {
      {"store", PlaceKind::Store}, {"gas", PlaceKind::Gas},   {"bar", PlaceKind::Bar},
      {"food", PlaceKind::Food},   {"bank", PlaceKind::Bank}, {"park", PlaceKind::Park},
      {"venue", PlaceKind::Venue}, {"home", PlaceKind::Home}, {"gym", PlaceKind::Gym}};
  for (const auto& e : k)
    if (s == e.first)
      return *out = e.second, true;
  return false;
}

std::string lower(std::string s)
{
  for (char& c : s)
    c = char(tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string trim(const std::string& s)
{
  const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// "near:15 40% -> fight:all", "after:30 -> accomplice:flee", "arrive 25% -> say:Get away from me!"
bool parseEvent(const std::string& line, Event* e)
{
  const size_t arrow = line.find("->");
  if (arrow == std::string::npos)
    return false;
  const std::string left = lower(trim(line.substr(0, arrow))), right = trim(line.substr(arrow + 2));
  // Left: the trigger (with its number) and an optional chance.
  std::string trig = left, pct;
  const size_t sp = left.find(' ');
  if (sp != std::string::npos)
    trig = left.substr(0, sp), pct = trim(left.substr(sp + 1));
  const size_t colon = trig.find(':');
  const std::string tname = trig.substr(0, colon);
  e->arg = colon == std::string::npos ? 0.f : float(atof(trig.c_str() + colon + 1));
  if (tname == "arrive")
    e->trigger = Trigger::Arrive;
  else if (tname == "after")
    e->trigger = Trigger::After;
  else if (tname == "near")
    e->trigger = Trigger::Near;
  else if (tname == "stopped")
    e->trigger = Trigger::Stopped;
  else
    return false;
  if (e->trigger == Trigger::Near && e->arg <= 0.f)
    e->arg = 15.f;
  e->chance = pct.empty() ? 100 : std::max(0, std::min(100, atoi(pct.c_str())));
  // Right: the action and its text.
  const size_t c2 = right.find(':');
  const std::string aname = lower(trim(right.substr(0, c2)));
  e->text = c2 == std::string::npos ? std::string() : trim(right.substr(c2 + 1));
  static const std::pair<const char*, Action> kActions[] = {
      {"flee", Action::Flee},          {"fight", Action::Fight},           {"surrender", Action::Surrender},
      {"comply", Action::Comply},      {"arm", Action::Arm},               {"accomplice", Action::Accomplice},
      {"victim_flee", Action::VictimFlee}, {"say", Action::Say},           {"notify", Action::Notify},
      {"radio", Action::Radio},        {"backup", Action::Backup},         {"end", Action::End}};
  bool found = false;
  for (const auto& a : kActions)
    if (aname == a.first)
      e->action = a.second, found = true;
  if (!found)
    return false;
  const Action a = e->action;
  if ((a == Action::Flee || a == Action::Fight || a == Action::Surrender || a == Action::Comply || a == Action::Arm) &&
      lower(e->text) == "all")
    e->all = true, e->text.clear();
  return true;
}

// SOURCE (a file or a mod) is for the log: whatever isn't understood is reported with its line.
std::vector<Def> parse(const std::string& text, const std::string& source)
{
  std::vector<Def> out;
  Def* cur = nullptr;
  int lineNo = 0;
  auto wrong = [&](const char* what, const std::string& line) {
    core::log("callouts: %s line %d%s%s%s: %s: %s", source.c_str(), lineNo, cur ? " [" : "", cur ? cur->id.c_str() : "",
              cur ? "]" : "", what, line.substr(0, 120).c_str());
  };
  if (text.size() >= 2 && ((text[0] == '\xFF' && text[1] == '\xFE') || (text[0] == '\xFE' && text[1] == '\xFF')))
  {
    core::log("callouts: %s is saved as UTF-16 and can't be read: save it as UTF-8", source.c_str());
    return out;
  }
  // Some editors put a mark in front of UTF-8 text: with it the first [section] wasn't seen as one.
  size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  while (at <= text.size())
  {
    ++lineNo;
    size_t end = text.find('\n', at);
    if (end == std::string::npos)
      end = text.size();
    std::string line = text.substr(at, end - at);
    at = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    const size_t first = line.find_first_not_of(" \t");
    if (first == std::string::npos)
      continue;
    line = line.substr(first);
    if (line[0] == '#' || line[0] == ';')
      continue;
    if (line[0] == '[')
    {
      const size_t close = line.find(']');
      out.push_back(Def{});
      cur = &out.back();
      cur->id = line.substr(1, close == std::string::npos ? std::string::npos : close - 1);
      cur->title = cur->id;
      if (close == std::string::npos)
        wrong("a section without its ]", line);
      continue;
    }
    const size_t eq = line.find('=');
    if (!cur || eq == std::string::npos)
    {
      wrong(cur ? "not a key=value line" : "a line before the first [section]", line);
      continue;
    }
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    while (!k.empty() && (k.back() == ' ' || k.back() == '\t'))
      k.pop_back();
    const size_t vs = v.find_first_not_of(" \t");
    v = vs == std::string::npos ? std::string() : v.substr(vs);
    for (char& c : k)
      c = char(tolower(static_cast<unsigned char>(c)));
    const int n = atoi(v.c_str());
    if (k == "title")
      cur->title = v;
    else if (k == "details")
      cur->details = v;
    else if (k == "on_scene")
      cur->onScene = v;
    else if (k == "kind")
    {
      std::string lv = v;
      for (char& c : lv)
        c = char(tolower(static_cast<unsigned char>(c)));
      if (!kindOf(lv, &cur->kind))
        wrong("no such kind (single is used)", v);
    }
    else if (k == "place")
    {
      cur->placesSet = true;
      const std::string list = lower(v);
      for (size_t p = 0; p <= list.size();)
      {
        const size_t comma = std::min(list.find(',', p), list.size());
        const std::string name = trim(list.substr(p, comma - p));
        PlaceKind pk;
        if (placeOf(name, &pk))
          cur->places.push_back(pk);
        else if (!name.empty() && name != "street")
          wrong("no such place", name);
        p = comma + 1;
      }
    }
    else if (k == "case")
      cur->caseId = lower(v);
    else if (k == "comply")
      cur->comply = std::max(0, n);
    else if (k == "flee")
      cur->flee = std::max(0, n);
    else if (k == "fight")
      cur->fight = std::max(0, n);
    else if (k == "armed")
      cur->armed = std::max(0, std::min(100, n));
    else if (k == "warrant")
      cur->warrant = n != 0;
    else if (k == "drunk")
      cur->drunk = n != 0;
    else if (k == "stolen")
      cur->stolen = n != 0;
    else if (k == "weight")
      cur->weight = std::max(0, n);
    else if (k == "code")
      cur->code = n == 3 ? 3 : 2;
    else if (k == "enabled")
      cur->enabled = n != 0;
    else if (k == "suspects")
    {
      const size_t dash = v.find('-');
      cur->minSuspects = std::max(1, std::min(4, n));
      cur->maxSuspects = dash == std::string::npos ? cur->minSuspects
                                                   : std::max(cur->minSuspects, std::min(4, atoi(v.c_str() + dash + 1)));
    }
    else if (k == "event")
    {
      cur->eventsSet = true;
      if (lower(trim(v)) == "none")
        continue;
      Event e;
      if (parseEvent(v, &e))
        cur->events.push_back(e);
      else
        wrong("event not understood", v);
    }
    else
      wrong("no such key", k);
  }
  return out;
}

bool usable(const Def& d)
{
  return !d.gone && d.enabled && d.weight >= 0 && d.comply + d.flee + d.fight > 0; // weight 0: only offered on request
}

const char* compass(Vector3 from, Vector3 to)
{
  static const char* const k[] = {"north", "north-east", "east", "south-east",
                                  "south", "south-west", "west", "north-west"};
  float deg = std::atan2(to.x - from.x, to.y - from.y) * 57.29578f;
  if (deg < 0)
    deg += 360.f;
  return k[int((deg + 22.5f) / 45.f) % 8];
}

bool candidate(const Ped& p)
{
  return game::isPed(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p) &&
         !game::storyPed(p) &&
         !contacts::known(p) && !pursuit::involves(p) && !pursuit::lost(p) && !game::claimed(p);
}

// They haven't been found yet: nothing shows exactly where they are.
bool searching()
{
  return g.area.on && !g.found;
}

Vector3 focus()
{
  if (g.state != State::None && def().kind == Kind::Fire)
    return g.scene; // the fire, not whoever is by it
  if (searching())
    return game::vec(g.area.x, g.area.y, g.area.z);
  for (const Suspect& s : g.suspects)
    if (!s.resolved && game::exists(s.ped))
      return game::pos(s.ped);
  if (g.atScene && (!g.spawned || def().kind == Kind::Script))
    return g.scene;
  Vector3 back;
  if (cases::wayBack(&back)) // everyone's dealt with, and there's more to do there
    return back;
  return game::pos(game::me());
}

float focusDistance()
{
  return game::dist(focus(), game::pos(game::me()));
}

void scheduleNext(double now)
{
  const double base = double(std::max(1, duty::calloutMinutes)) * 60.0;
  g_nextOffer = now + base * double(core::randFloat(0.7f, 1.3f));
}

void emit(const char* name, const std::string& json);
std::string jsonText(const std::string& s);

// Somebody else has them and lets them go: a body that waits for the coroner or lies on the gurney, whoever the medics
// take along in the ambulance, and a prisoner in the transport car or with an officer of the station (they're booked as
// the car pulls away, and no longer in your custody from then on).
bool handedOver(const Ped& p)
{
  return (coroner::enabled() && backup::pronounced(p)) || (game::claimed(p) && backup::medicsWith(p)) || transport::carrying(p) ||
         booking::has(p);
}

void releaseAll()
{
  if (g_ending)
    return;
  // However it ends (over, declined, timed out, dropped by your death or the end of the shift), other mods hear it.
  if (g.state != State::None)
  {
    const std::string how = g_endHow.empty() ? "Cancelled" : g_endHow;
    emit("lpdfr.callout.ended", core::fmt("{\"id\":%s,\"title\":%s,\"outcome\":%s}", jsonText(def().id).c_str(),
                                          jsonText(g.title).c_str(), jsonText(how).c_str()));
    if (scripted())
    {
      const int script = def().script;
      g_ending = true;
      api::calloutEnded(script, how.c_str()); // before the call is cleared: getCallout still sees it
      g_ending = false;
    }
  }
  if (g.castChosen) // asked for on the way: no longer needed
  {
    for (uint64_t m : g.pedModels)
      game::releaseModel(m);
    for (uint64_t m : g.carModels)
      game::releaseModel(m);
    if (!g.officerModel.empty())
      game::releaseModel(game::modelKey(g.officerModel.c_str()));
  }
  if (g.state != State::None && def().kind == Kind::Fire)
    endFireScene();
  g_endHow.clear();
  dropWaypoint();
  game::blipRemove(g.sceneBlip);
  game::blipRemove(g.areaBlip);
  if (game::exists(g.witness) && !contacts::known(g.witness) && !handedOver(g.witness))
  {
    game::ignoreWorld(g.witness, false);
    if (!backup::medicsWith(g.witness)) // (else they walked off in the middle of being treated)
    {
      game::clearTasks(g.witness, false);
      game::wander(g.witness);
    }
    game::release(g.witness);
  }
  cases::clear();
  for (Suspect& s : g.suspects)
  {
    game::blipRemove(s.blip);
    const bool owned = game::exists(s.ped) && (contacts::inCustody(s.ped) || contacts::isStopped(s.ped) ||
                                               pursuit::involves(s.ped));
    if (game::exists(s.ped) && !owned && handedOver(s.ped))
      contacts::dropSuspect(s.ped);
    else if (game::exists(s.ped) && !owned)
    {
      contacts::dropSuspect(s.ped);
      game::ignoreWorld(s.ped, false);
      // Back to being anyone: out of any fight, driving normally or walking on (not left swinging or speeding). With a
      // medic at work on them they stay where they are: the medic lets them go.
      const bool patient = backup::medicsWith(s.ped);
      if (!patient)
        game::clearTasks(s.ped, false);
      if (patient)
        core::log("callout suspect %s: left with the medic", game::ref(s.ped).c_str());
      else if (game::inVehicle(s.ped))
        game::driveWander(s.ped, game::vehicleOf(s.ped), 14.f, game::drive::kNormal);
      else if (g.parked && game::exists(s.car) && game::enterVehicle(s.ped, s.car, -1, 1.f))
      {
        // Back to the car they got out of, and away.
        const Ped who = s.ped;
        const Vehicle theirs = s.car;
        game::indicators(theirs, false, false);
        for (double t : {5.0, 10.0, 15.0})
          radio::later(t, [who, theirs] {
            if (game::exists(who) && game::exists(theirs) && !contacts::known(who) && !pursuit::involves(who) &&
                game::inVehicle(who) && game::vehicleOf(who) == theirs && game::speed(theirs) < 1.f)
              game::resumeDriving(who, theirs);
          });
      }
      else
        game::wander(s.ped);
      game::release(s.ped);
    }
    // Their car too, unless a stop or a chase still has it (or the driver is still in it, owned).
    if (game::exists(s.car) && !owned && !contacts::ownerOf(s.car).valid())
      game::release(s.car);
  }
  if (g.victimMade && game::exists(g.victim) && !game::dead(g.victim))
  {
    // The officer made for the call walks off (still claimed, so nobody else takes them over) and is taken away
    // once out of sight: left to the game, they'd roam the streets with the call's loadout.
    game::ignoreWorld(g.victim, false);
    game::clearTasks(g.victim, false);
    game::wander(g.victim);
    g_leaving.push_back({g.victim, core::now()});
    g = Call{};
    return;
  }
  if (g.victim.valid() && g.state != State::None && def().kind == Kind::Officer)
    game::unclaim(g.victim); // even if the game deleted them (the claim list would keep a stale handle)
  // Not a victim you stopped or have in cuffs: they're yours until you let them go.
  if (game::exists(g.victim) && !contacts::known(g.victim) && !handedOver(g.victim))
  {
    game::ignoreWorld(g.victim, false);
    if (!game::dead(g.victim) && !game::inVehicle(g.victim) && !game::ragdoll(g.victim) && !backup::medicsWith(g.victim))
      game::wander(g.victim); // (no longer waiting for you)
    game::release(g.victim);
  }
  g = Call{};
}

std::vector<Ped> footPool(float minD, float maxD)
{
  std::vector<Ped> pool;
  for (const Ped& p : game::nearbyPeds(maxD, 64))
    if (candidate(p) && !game::inVehicle(p) && game::distTo(p) >= minD)
      pool.push_back(p);
  std::reverse(pool.begin(), pool.end()); // farthest first
  return pool;
}

std::vector<Ped> driverPool(float minD, float maxD)
{
  std::vector<Ped> pool;
  for (const Vehicle& v : game::nearbyVehicles(maxD, 48))
  {
    const Ped d = game::driverOf(v);
    if (candidate(d) && game::distTo(v) >= minD)
      pool.push_back(d);
  }
  return pool;
}

// Who they are for this call: a warrant, drink, a temper, a stolen car.
void prepare(Call& c, const Def& d)
{
  for (const Suspect& s : c.suspects)
  {
    game::keep(s.ped);
    persona::Override o;
    if (d.warrant && persona::of(s.ped).warrant.empty())
      o.warrant = persona::randomWarrant();
    if (d.drunk)
      o.bac = core::randFloat(0.09f, 0.22f);
    if (d.id == "suspended")
      o.license = "Suspended"; // (what the plate camera flagged them for)
    if (d.kind == Kind::Group || d.kind == Kind::Assault || d.kind == Kind::Officer)
      o.attitude = 2;
    persona::setOverride(s.ped, o);
    if (d.stolen && game::inVehicle(s.ped))
      persona::setVehicleOverride(game::vehicleOf(s.ped), {true, false});
  }
  if (game::exists(c.victim))
  {
    game::keep(c.victim);
    if (d.kind == Kind::Officer)
      game::claim(c.victim);
  }
}

// A call with the people already around you (the fallback when no scene away from you can be found).
bool buildNear(int index)
{
  const Def& d = g_defs[size_t(index)];
  Call c;
  c.def = index;
  switch (d.kind)
  {
  case Kind::Script:
  case Kind::Fire:
    return false; // made at a scene, never from people around you
  case Kind::Single:
  {
    std::vector<Ped> pool = footPool(40.f, 180.f);
    if (pool.empty())
      return false;
    if (d.warrant)
    {
      // Someone with a real warrant if there is one; otherwise someone gets one.
      for (const Ped& p : pool)
        if (!persona::of(p).warrant.empty())
        {
          c.suspects.push_back({p});
          break;
        }
    }
    if (c.suspects.empty())
      c.suspects.push_back({pool[size_t(core::randInt(0, int(std::min<size_t>(pool.size(), 6)) - 1))]});
    // More than one: people standing near the first.
    const int want = d.minSuspects ? core::randInt(d.minSuspects, d.maxSuspects) : 1;
    for (const Ped& p : pool)
      if (int(c.suspects.size()) < want && p != c.suspects[0].ped &&
          game::dist(game::pos(p), game::pos(c.suspects[0].ped)) < 15.f)
        c.suspects.push_back({p});
    break;
  }
  case Kind::Assault:
  case Kind::Group:
  {
    const std::vector<Ped> pool = footPool(40.f, 180.f);
    for (size_t i = 0; i < pool.size() && c.suspects.empty(); ++i)
    {
      std::vector<Ped> nearby;
      for (size_t j = 0; j < pool.size(); ++j)
        if (i != j && game::dist(game::pos(pool[i]), game::pos(pool[j])) < 15.f)
          nearby.push_back(pool[j]);
      if (nearby.empty())
        continue;
      c.suspects.push_back({pool[i]});
      if (d.kind == Kind::Assault)
        c.victim = nearby[0];
      else
        for (size_t k = 0; k < nearby.size() && k < 2; ++k)
          c.suspects.push_back({nearby[k]});
    }
    break;
  }
  case Kind::Driver:
  {
    const std::vector<Ped> pool = driverPool(50.f, 220.f);
    if (!pool.empty())
      c.suspects.push_back({pool[size_t(core::randInt(0, int(std::min<size_t>(pool.size(), 4)) - 1))]});
    break;
  }
  case Kind::Racers:
  {
    const std::vector<Ped> pool = driverPool(50.f, 250.f);
    for (size_t i = 0; i < pool.size() && c.suspects.empty(); ++i)
      for (size_t j = i + 1; j < pool.size(); ++j)
        if (game::dist(game::pos(pool[i]), game::pos(pool[j])) < 60.f)
        {
          c.suspects.push_back({pool[i]});
          c.suspects.push_back({pool[j]});
          break;
        }
    break;
  }
  case Kind::Officer:
  {
    std::vector<Ped> cops;
    for (const Ped& p : game::nearbyPeds(220.f, 64))
      if (game::isCop(p) && !game::dead(p) && !game::isPlayer(p) && !game::inVehicle(p) && game::distTo(p) > 40.f &&
          !game::claimed(p))
        cops.push_back(p);
    const std::vector<Ped> pool = footPool(30.f, 240.f);
    for (const Ped& cop : cops)
    {
      for (const Ped& p : pool)
        if (game::dist(game::pos(p), game::pos(cop)) < 30.f)
        {
          c.suspects.push_back({p});
          c.victim = cop;
          break;
        }
      if (!c.suspects.empty())
        break;
    }
    break;
  }
  }
  if (c.suspects.empty())
    return false;
  prepare(c, d);
  c.state = State::Pending;
  c.offeredAt = core::now();
  g = c;
  return true;
}

// The distance band for calls (Settings: near / medium / far).
void distanceBand(float* lo, float* hi)
{
  switch (distance)
  {
  case 0: *lo = 300.f, *hi = 550.f; break;
  case 2: *lo = 1000.f, *hi = 1800.f; break;
  default: *lo = 550.f, *hi = 1100.f; break;
  }
}

// Where each kind of call happens (by its id): a shoplifter at a store or a gas station, a drunk at a bar, a domestic
// at a home... A call not listed (or with a driver) happens on a street. callouts.ini's place=store,gas sets it too.
const std::vector<PlaceKind>& placesFor(const Def& d)
{
  using K = PlaceKind;
  static const std::vector<K> none;
  if (drivers(d.kind))
    return none;
  if (d.placesSet)
    return d.places;
  struct Row
  {
    const char* id;
    std::vector<K> kinds;
  };
  static const std::vector<Row> rows = {
      {"shoplifter", {K::Store, K::Gas, K::Store}}, {"panhandler", {K::Store, K::Gas, K::Food}},
      {"drunk", {K::Bar, K::Bar, K::Food}},           {"fight", {K::Bar, K::Venue, K::Park}},
      {"assault", {K::Bar, K::Food, K::Park, K::Store}}, {"armed", {K::Store, K::Gas, K::Park}},
      {"brandishing", {K::Store, K::Gas, K::Bar}},    {"suspicious", {K::Store, K::Bank, K::Park, K::Gas}},
      {"burglary", {K::Store, K::Bank, K::Home}},     {"vandalism", {K::Park, K::Store, K::Gym}},
      {"drugdeal", {K::Park, K::Venue, K::Gas}},      {"noise", {K::Bar, K::Venue, K::Home}},
      {"domestic", {K::Home}},                        {"trespass", {K::Venue, K::Park, K::Store}},
      {"shots", {K::Park, K::Venue, K::Bar}},         {"warrant", {K::Food, K::Store, K::Gas, K::Bar}},
      {"officer", {K::Gas, K::Store, K::Park}},        {"robbery", {K::Store, K::Gas, K::Store}},
      {"barfight", {K::Bar}},                         {"harassment", {K::Store, K::Food, K::Park, K::Bar}},
      {"felon", {K::Store, K::Gas, K::Food}},         {"crisis", {K::Park, K::Store, K::Gas}},
      {"pursesnatch", {K::Store, K::Food, K::Bank}},
      {"carbreakin", {K::Gas, K::Gym, K::Venue}},
      {"atm", {K::Bank, K::Store, K::Gas}},
      {"prowler", {K::Home}},
      {"squatters", {K::Home, K::Venue}},
      {"metaltheft", {K::Venue, K::Gym, K::Store}},
      {"fireworks", {K::Park, K::Home, K::Venue}},
      {"clerk", {K::Store, K::Gas, K::Food}},
      {"gang", {K::Park, K::Venue, K::Gas}},
      {"parking", {K::Store, K::Food, K::Gym}},
      {"crowd", {K::Bar, K::Venue, K::Park}},
      {"wanderer", {K::Park, K::Store, K::Food}},
  };
  for (const Row& r : rows)
    if (d.id == r.id)
      return r.kinds;
  return none;
}

// What the caller reports at a named place: LPDFR's own text was written for a street (a homeowner hearing someone
// downstairs, neighbours complaining), which reads wrong at a store, a bank or a bar. {place} is the place's name.
// FALSE: no text for that call there (the definition's own is used).
bool placeText(const std::string& id, PlaceKind k, std::string* title, std::string* details)
{
  using K = PlaceKind;
  struct Row
  {
    const char* id;
    int kind; // a PlaceKind, or -1 for any place
    const char* title; // nullptr: the definition's own
    const char* details;
  };
  static const Row rows[] = {
      {"burglary", int(K::Home), nullptr,
       "The resident at {place} hears someone breaking in downstairs.|Neighbors at {place} see people climbing "
       "through a window.|An alarm company reports a forced entry at {place}, someone is still inside."},
      {"burglary", int(K::Store), "Burglary in progress|Break-in in progress|Commercial burglary",
       "The alarm at {place} went off after closing, someone is still inside.|The owner of {place} sees people "
       "breaking in on the shop's camera."},
      {"burglary", int(K::Bank), "Burglary in progress|Break-in in progress|Bank alarm",
       "The alarm at {place} went off after hours, someone is still inside.|Security at {place} reports a forced "
       "back door."},
      {"noise", int(K::Bar), "Disturbance|Drunk patron causing a disturbance",
       "Staff at {place} report a drunk customer shouting at people outside.|Callers complain about someone yelling "
       "in the street outside {place}."},
      {"noise", int(K::Venue), nullptr,
       "Callers complain about loud music and shouting outside {place}.|A caller reports a crowd getting out of hand "
       "outside {place}."},
      {"noise", int(K::Home), nullptr,
       "Neighbors at {place} complain about loud music and shouting.|A caller reports a party at {place} that's out "
       "of control."},
      {"trespass", int(K::Store), nullptr,
       "Staff at {place} report someone who was told to leave and won't go.|The manager of {place} reports a person "
       "who keeps coming back after being banned."},
      {"trespass", int(K::Venue), nullptr,
       "Security at {place} report someone who got in where they shouldn't and refuses to leave."},
      {"trespass", int(K::Park), nullptr,
       "Staff at {place} report someone in a closed-off area who refuses to leave.|A caller reports someone camping "
       "at {place} who won't move on."},
      {"vandalism", int(K::Park), nullptr,
       "Someone is spray painting the walls at {place}.|A caller reports kids smashing things up at {place}."},
      {"vandalism", -1, nullptr,
       "Someone is spray painting the front of {place}.|Staff at {place} report a person kicking in the windows."},
      {"drugdeal", int(K::Park), nullptr,
       "A caller sees two people trading packages at {place}.|Residents report drug dealing at {place}."},
      {"drugdeal", int(K::Venue), nullptr, "Security at {place} report two people dealing drugs outside."},
      {"drugdeal", int(K::Gas), nullptr, "The clerk at {place} reports two people trading packages by the pumps."},
      {"panhandler", int(K::Gas), nullptr,
       "The clerk at {place} reports a person following customers at the pumps and demanding money."},
      {"panhandler", int(K::Food), nullptr,
       "Staff at {place} report a person going from table to table demanding money."},
      {"panhandler", -1, nullptr,
       "A person is following shoppers outside {place} and demanding money.|Staff at {place} report a person blocking "
       "the entrance and yelling at customers."},
      {"shoplifter", -1, nullptr,
       "Security at {place} reports a shoplifter who just ran out.|Staff at {place} saw someone leave with goods they "
       "didn't pay for."},
      {"drunk", int(K::Food), nullptr, "Staff at {place} report a drunk customer shouting at diners."},
      {"drunk", -1, nullptr,
       "Staff at {place} report a drunk customer shouting at people.|An intoxicated person is shouting at "
       "passersby outside {place}."},
      {"fight", int(K::Park), nullptr, "A group of people are fighting at {place}."},
      {"fight", -1, nullptr,
       "Staff at {place} report a group of people fighting outside.|Security at {place} report a brawl spilling "
       "into the street."},
      {"assault", -1, nullptr, "Two people are fighting at {place}. One of them is attacking the other."},
      {"armed", -1, nullptr, "A caller reports a person with a gun at {place}. Approach with caution."},
      {"brandishing", -1, nullptr,
       "Someone is waving a pistol outside {place}.|Callers report someone threatening people with a gun at {place}."},
      {"suspicious", int(K::Bank), nullptr,
       "Staff at {place} report a person watching the entrance and taking photos."},
      {"suspicious", -1, nullptr, "A caller reports a person acting suspiciously at {place}."},
      {"domestic", int(K::Home), nullptr,
       "Neighbors at {place} report a couple screaming at each other. It may be getting physical."},
      {"shots", -1, nullptr, "Several callers report gunshots at {place}. A person with a gun was seen leaving."},
      {"warrant", -1, nullptr,
       "A person with an outstanding warrant was seen at {place}.|Staff at {place} recognized a wanted person."},
      {"officer", -1, nullptr, "An officer is being attacked at {place}. All available units respond."},
      {"robbery", -1, nullptr,
       "The clerk at {place} reports a robbery at gunpoint. The suspect is still nearby.|A person with a gun just "
       "robbed {place}."},
      {"barfight", -1, nullptr,
       "Bouncers at {place} report a brawl spilling into the street.|Several drunk patrons are fighting outside "
       "{place}."},
      {"harassment", -1, nullptr,
       "A caller at {place} reports someone following them and shouting at them.|A caller says someone keeps grabbing "
       "people's arms outside {place}."},
      {"felon", -1, nullptr,
       "A person who walked away from a work program was seen at {place}.|A wanted felon was recognized at {place}."},
      {"crisis", -1, nullptr,
       "A caller reports a person shouting and talking to themselves outside {place}.|Staff at {place} ask for someone "
       "to check on a distressed person outside."},
  };
  for (const Row& r : rows)
    if (id == r.id && (r.kind < 0 || r.kind == int(k)))
    {
      if (r.title)
        *title = r.title;
      *details = r.details;
      return true;
    }
  return false;
}

// A named place of one of those kinds in the call's distance band (the nearer ones a little likelier), with a spot
// on the pavement in front of it. FALSE when there's none.
bool placeScene(const Def& d, Call& c, float lo, float hi)
{
  const std::vector<PlaceKind>& kinds = placesFor(d);
  if (kinds.empty())
    return false;
  const Vector3 here = game::pos(game::me());
  std::vector<const Place*> pool;
  for (int pass = 0; pass < 2 && pool.empty(); ++pass)
    for (const Place& p : kPlaces)
    {
      if (std::find(kinds.begin(), kinds.end(), p.kind) == kinds.end())
        continue;
      const float dd = game::dist2d(here, game::vec(p.x, p.y, 0.f));
      if (dd >= lo * (pass ? 0.6f : 1.f) && dd <= hi * (pass ? 1.6f : 1.f))
        pool.push_back(&p);
    }
  if (pool.empty())
    return false;
  std::shuffle(pool.begin(), pool.end(), std::mt19937(unsigned(core::now() * 1000.0)));
  for (size_t i = 0; i < pool.size() && i < 12; ++i)
  {
    const Place& p = *pool[i];
    Vector3 spot;
    if (!fleet::footSpot(game::vec(p.x, p.y, p.z), &spot) || game::dist(spot, game::vec(p.x, p.y, p.z)) > 40.f)
      continue;
    c.scene = spot;
    c.sceneHeading = core::randFloat(0.f, 360.f);
    c.place = p.name;
    c.placeKind = p.kind;
    core::log("callout: at %s (%.0f m away)", p.name, game::dist2d(here, spot));
    return true;
  }
  return false;
}

// The people and cars around you now (their models): looked at once for all the calls tried in the same moment.
struct Around
{
  double at = -100;
  std::vector<uint64_t> peds, cars;
};
const Around& modelsAround()
{
  static Around a;
  if (core::now() - a.at < 2.0)
    return a;
  a = Around{};
  a.at = core::now();
  auto add = [](std::vector<uint64_t>& to, uint64_t m) {
    if (m && std::find(to.begin(), to.end(), m) == to.end())
      to.push_back(m);
  };
  for (const Ped& p : game::nearbyPeds(120.f, 48))
    if (game::isHuman(p) && !game::isCop(p) && !game::isPlayer(p) && !game::dead(p) && !game::storyPed(p) &&
        !game::storyModel(game::model(p)))
      add(a.peds, game::model(p));
  for (const Vehicle& v : game::nearbyVehicles(160.f, 32))
  {
    const Ped dr = game::driverOf(v);
    if (game::exists(dr) && !game::isCop(dr))
      add(a.cars, game::model(v));
  }
  // No traffic right here: parked cars will do (not police cars), so driving calls aren't skipped for it.
  if (a.cars.empty())
    for (const Vehicle& v : game::nearbyVehicles(200.f, 32))
      if (!game::exists(game::driverOf(v)) && v != game::vehicleOf(game::me()) && elights::lightBar(v) != 1)
        add(a.cars, game::model(v));
  return a;
}

std::string g_noSpot;        // why the last call tried couldn't be set up (for the log)
bool g_searched = false;     // ... and whether places or people were searched for it (that's the slow part)
double g_noStreetAt = -100;  // no street spot was found then: the other calls of the same moment don't look again

// A call away from you: a scene at a fitting place (or on a road) some distance off, with the kind of people and cars
// seen here.
bool buildScene(int index)
{
  Call c;
  c.def = index;
  const Vector3 here = game::pos(game::me());
  float lo = 0, hi = 0;
  distanceBand(&lo, &hi);
  const Def sd = g_defs[size_t(index)]; // a copy: a plugin's callback below may register calls (the list moves)
  bool found = false;
  // Nobody (or no car) around to make the people from: known before anything is searched for.
  if (sd.kind != Kind::Script)
  {
    const Around& a = modelsAround();
    c.pedModels = a.peds, c.carModels = a.cars;
    if (a.peds.empty() || (drivers(sd.kind) && a.cars.empty()))
    {
      g_noSpot = a.peds.empty() ? "nobody around to go by" : "no cars around to go by";
      return false;
    }
    g_searched = true;
  }
  if (sd.kind == Kind::Script)
  {
    // A plugin's call: may it be offered now, and does it pick its own spot?
    if (!api::calloutCan(sd.script))
    {
      if (g_noSpot.empty())
        g_noSpot = "its plugin doesn't want it now";
      return false;
    }
    Vector3 at{};
    float h = 0.f;
    if (api::calloutPick(sd.script, &at, &h))
      c.scene = at, c.sceneHeading = h, found = true;
  }
  else
    found = placeScene(sd, c, lo, hi);
  int highways = 0;
  const bool lookOnStreets = !found && core::now() - g_noStreetAt > 2.0;
  for (int tries = 0; tries < 32 && !found && lookOnStreets; ++tries)
  {
    const float a = core::randFloat(0.f, 6.2832f), d = core::randFloat(lo, hi);
    const Vector3 probe = game::vec(here.x + std::cos(a) * d, here.y + std::sin(a) * d, here.z);
    Vector3 node;
    float h = 0.f;
    if (fleet::roadAt(probe, &node, &h) && game::dist2d(node, here) > lo * 0.9f && game::dist2d(node, probe) < 300.f)
    {
      // Not on a highway: calls happen on streets, where people walk.
      if (fleet::onHighway(node))
      {
        ++highways;
        continue;
      }
      c.scene = node;
      c.sceneHeading = h;
      found = true;
    }
  }
  if (!found)
  {
    if (lookOnStreets)
    {
      g_noStreetAt = core::now();
      g_noSpot = highways ? "only highways at that distance" : "no street at that distance";
    }
    return false;
  }
  c.atScene = true;
  c.state = State::Pending;
  c.offeredAt = core::now();
  g = c;
  return true;
}

bool build(int index)
{
  // Calls are given away from you; one made of people already around you only on the Near setting (and only
  // when no spot in the band could be found).
  if (buildScene(index))
    return true;
  if (distance != 0 || g_defs[size_t(index)].kind == Kind::Script)
    return false;
  g_searched = true;
  return buildNear(index);
}

Ped spawnKey(uint64_t key, Vector3 at, float heading)
{
  Ped p;
  if (!game::loadModel(key, 4000))
    return p;
  game::createPed(key, at, heading, &p);
  game::releaseModel(key);
  return p;
}

uint64_t anyOf(const std::vector<uint64_t>& v)
{
  return v.empty() ? 0 : v[size_t(core::randInt(0, int(v.size()) - 1))];
}

// One of "a | b | c".
std::string variant(const std::string& text)
{
  std::vector<std::string> parts;
  size_t at = 0;
  for (;;)
  {
    const size_t bar = text.find('|', at);
    parts.push_back(trim(text.substr(at, bar == std::string::npos ? std::string::npos : bar - at)));
    if (bar == std::string::npos)
      break;
    at = bar + 1;
  }
  return parts[size_t(core::randInt(0, int(parts.size()) - 1))];
}

// {district}, {direction}, {distance}, {desc} (the suspect, when dispatch has a description) and {callsign}.
std::string fill(std::string text)
{
  const Vector3 at = focus();
  std::string desc = "no description yet";
  if (!g.suspects.empty() && game::exists(g.suspects[0].ped))
    desc = lookwords::withArticle(pedlook::brief(g.suspects[0].ped));
  const std::pair<const char*, std::string> keys[] = {
      {"{district}", radio::district(at)},
      {"{direction}", compass(game::pos(game::me()), at)},
      {"{distance}", core::distance(focusDistance())},
      {"{desc}", desc},
      {"{callsign}", radio::callsignSpoken()},
      {"{place}", g.place.empty() ? std::string("the scene") : g.place}};
  for (const auto& k : keys)
    for (size_t p = text.find(k.first); p != std::string::npos; p = text.find(k.first, p + k.second.size()))
      text.replace(p, strlen(k.first), k.second);
  return text;
}

// Offers call INDEX (FALSE when it can't be set up here). Announced on screen, on the radio and on the bus.
// The calls offered lately (ids, newest last): held back so the same few don't come round again and again. Kept
// in lpdfr.ini (recent_calls) so a game restart doesn't forget them: most sessions only see a few calls, and
// without it the first call of every session was the heaviest one (suspicious person, assault).
std::vector<std::string> g_recentCalls;
bool g_recentLoaded = false;

void loadRecent()
{
  if (g_recentLoaded)
    return;
  g_recentLoaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  const std::string list = ini.get("recent_calls");
  size_t at = 0;
  while (at < list.size())
  {
    size_t comma = list.find(',', at);
    if (comma == std::string::npos)
      comma = list.size();
    const std::string id = trim(list.substr(at, comma - at));
    if (!id.empty())
      g_recentCalls.push_back(id);
    at = comma + 1;
  }
}

void saveRecent()
{
  std::string list;
  for (const std::string& id : g_recentCalls)
    list += (list.empty() ? "" : ",") + id;
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("recent_calls", list);
  ini.save(core::iniPath());
}

// The car a wanted driver is in, as the caller gives it: the owner of a stolen one knows the plate, a witness its start.
std::string carWanted(const Ped& p, bool spoken)
{
  const Vehicle v = game::inVehicle(p) ? game::vehicleOf(p) : Vehicle{};
  if (!game::exists(v))
    return {};
  const std::string look = lookwords::carWords(carlook::describe(v)), plate = plates::of(v), part = lookwords::partPlate(plate);
  if (look.empty() || part.empty())
    return look;
  if (def().id == "getaway" || def().id == "driveoff")
    return core::fmt("%s, plate starting with %s", look.c_str(), spoken ? radio::phonetic(part).c_str() : part.c_str());
  return core::fmt("%s, plate %s", look.c_str(), spoken ? radio::phonetic(plate).c_str() : plate.c_str());
}

// What to look for, off the person (and the car) themselves.
std::string lookFor(const Ped& p, bool spoken)
{
  const std::string who = spoken ? pedlook::brief(p) : pedlook::full(p), car = carWanted(p, spoken);
  return car.empty() ? who : core::fmt("%s. Driver: %s", car.c_str(), who.c_str());
}

// The same in a few words, for the status bar: the car when they're in one.
std::string lookShort(const Ped& p)
{
  const std::string car = carWanted(p, false);
  return car.empty() ? pedlook::brief(p) : car;
}

// Calls about someone wanted, or a car that is: you get a circle to search.
bool toSearch(const Def& d)
{
  return pedlook::searchAreas() && (d.kind == Kind::Single || d.kind == Kind::Driver) && (d.warrant || d.stolen);
}

void showArea()
{
  game::blipRemove(g.areaBlip);
  g.areaBlip = game::blipArea(game::vec(g.area.x, g.area.y, g.area.z), g.area.radius);
  if (!g.areaBlip)
    g.area.on = false; // no circles here: marked as on any other call
  core::log("callout: search area %.0f m wide round %.0f %.0f, report %d%s", g.area.radius * 2.f, g.area.x, g.area.y,
            g.area.reports, g.area.on ? "" : ": no circle can be made, they are marked instead");
}

void reportAt(Vector3 at)
{
  searcharea::report(g.area, at.x, at.y, at.z, drivers(def().kind), core::now(), core::randFloat(0.f, 1.f),
                     core::randFloat(0.f, 1.f));
}

// You've got eyes on them, or a caller stays with them: from here on they're marked like any suspect.
void foundThem(const Ped& p, bool byYou)
{
  g.found = true;
  game::blipRemove(g.areaBlip);
  if (byYou)
    ui::toast("Matches the description", {lookFor(p, false) + "."}, 8.0);
  else
    core::notify("Dispatch: a caller is staying with the suspect. They're on your map now.");
  core::log("callout: %s found %s after %d report(s), %.0f m from you", game::ref(p).c_str(), byYou ? "by you" : "by a caller",
            g.area.reports, game::distTo(p));
}

// While you look for them: the description as soon as they can be described, new sightings, and whether you've found them.
void searchTick(double now)
{
  if (!searching() || !active() || now < g.nextLook)
    return;
  g.nextLook = now + 0.4;
  const Suspect* s = nullptr;
  for (const Suspect& x : g.suspects)
    if (!s && !x.resolved && game::exists(x.ped))
      s = &x;
  if (!s)
  {
    if (!g.suspects.empty()) // dealt with, or gone, before you found them
      g.found = true, game::blipRemove(g.areaBlip);
    return;
  }
  const Ped p = s->ped;
  const bool car = game::inVehicle(p);
  // Made a moment ago (a call away from you): the caller can say what they look like now.
  if (!g.described && (pedlook::ready(p) || now - g.spawnedAt > 4.0))
  {
    g.described = true;
    const std::string words = lookFor(p, false);
    g.details += core::fmt(" Look for: %s.", words.c_str());
    g.look = lookShort(p); // (it stays on the status bar)
    radio::say(core::fmt("%s, the caller describes %s.", radio::callsignSpoken().c_str(),
                         lookwords::withArticle(lookFor(p, true)).c_str()));
  }
  if (contacts::isStopped(p) || contacts::inCustody(p) || pursuit::involves(p) || game::dead(p) || s->act == Act::Fight ||
      s->act == Act::Flee || (game::distTo(p) < searcharea::foundAt(car) && game::clearLos(game::me(), p)))
    return foundThem(p, true);
  const Vector3 at = game::pos(p);
  if (!searcharea::due(g.area, at.x, at.y, now))
    return;
  if (g.area.reports >= searcharea::kReports)
    return foundThem(p, false);
  const searcharea::Area before = g.area;
  reportAt(at);
  showArea();
  const std::string where = radio::district(at);
  if (searcharea::moved(before, at.x, at.y))
    radio::say(core::fmt(car ? "Update: the vehicle was last seen heading %s in %s." : "Update: the suspect was last seen heading %s in %s.",
                         compass(game::vec(before.seenX, before.seenY, at.z), at), where.c_str()));
  else
    radio::say(core::fmt("Update: the suspect is still in the same area in %s.", where.c_str()));
}

bool offerIndex(int index)
{
  if (index < 0 || index >= int(g_defs.size()) || !build(index))
    return false;
  const Def& d = g_defs[size_t(index)];
  std::string title = d.title, details = d.details;
  if (!g.place.empty() && d.stockText)
    placeText(d.id, g.placeKind, &title, &details);
  g.title = fill(variant(title));
  g.report = g.details = fill(variant(details));
  g.onScene = d.onScene.empty() ? std::string() : variant(d.onScene);
  if (toSearch(d))
    reportAt(focus()); // (where they are, or the scene they'll be made at)
  const bool seen = !g.suspects.empty() && (drivers(d.kind) || d.kind == Kind::Single || d.kind == Kind::Assault);
  if (seen)
  {
    g.details += core::fmt(" Look for: %s.", lookFor(g.suspects[0].ped, false).c_str());
    g.look = lookShort(g.suspects[0].ped);
  }
  g.described = seen;
  g.fired.assign(d.events.size(), 0);
  const Vector3 at = focus();
  const std::string where = radio::district(at);
  core::notify("Dispatch: %s %s, %s %s of you%s. %s to respond.", g.title.c_str(),
               (g.place.empty() ? "in " + where : "at " + g.place + " in " + where).c_str(),
               core::distance(focusDistance()).c_str(), compass(game::pos(game::me()), at), d.code == 3 ? ", Code 3" : "",
               input::prompt(input::Action::Radio).c_str());
  radio::sfx(radio::Sfx::Alert);
  const std::string atText = g.place.empty() ? "in " + where : "at " + g.place + ", " + where;
  // "report of an armed robbery", not "a Armed robbery".
  std::string what = g.title;
  if (!what.empty() && !(what.size() > 1 && std::isupper(static_cast<unsigned char>(what[1]))))
    what[0] = char(std::tolower(static_cast<unsigned char>(what[0])));
  const bool vowel = !what.empty() && std::strchr("aeiouAEIOU", what[0]) != nullptr;
  std::string spoken = core::fmt("%s, %s, report of %s %s %s.", radio::callsignSpoken().c_str(),
                                 d.code == 3 ? "code three" : "code two", vowel ? "an" : "a", what.c_str(),
                                 atText.c_str());
  if (!g.suspects.empty())
  {
    const Ped s0 = g.suspects[0].ped;
    if (drivers(d.kind))
    {
      const std::string car = carWanted(s0, true);
      if (!car.empty())
        spoken += " Vehicle is " + lookwords::withArticle(car) + ".";
      spoken += " Driver is " + lookwords::withArticle(pedlook::brief(s0)) + ".";
    }
    else if (d.kind != Kind::Group)
      spoken += " Suspect described as " + lookwords::withArticle(pedlook::brief(s0)) + ".";
  }
  if (d.armed >= 50)
    spoken += " Suspect may be armed.";
  radio::say(spoken);
  loadRecent(); // (the first of the session may be one you or a plugin picked: the ones before it stay on the list)
  g_recentCalls.erase(std::remove(g_recentCalls.begin(), g_recentCalls.end(), d.id), g_recentCalls.end());
  g_recentCalls.push_back(d.id);
  while (g_recentCalls.size() > 20)
    g_recentCalls.erase(g_recentCalls.begin());
  saveRecent();
  core::log("callout offered: %s (%s, from %s), %s %.0f m away", g.title.c_str(), d.id.c_str(), d.source.c_str(),
            g.atScene ? "scene" : "suspect nearby", focusDistance());
  emit("lpdfr.callout.offered", core::fmt("{\"id\":%s,\"title\":%s,\"district\":%s,\"distance\":%.0f,\"code\":%d}",
                                          jsonText(d.id).c_str(), jsonText(g.title).c_str(), jsonText(where).c_str(),
                                          focusDistance(), d.code));
  if (d.kind == Kind::Script)
    api::calloutEvent(d.script, api::CalloutStep::Offered);
  return true;
}

// No call could be set up where you are.
void noCallHere()
{
  // Tried again every 20 s: logged every ten minutes, or after two when the reason is a new one.
  static std::string s_told;
  static double s_toldAt = -1e9;
  if (core::now() - s_toldAt > (g_noSpot != s_told ? 120.0 : 600.0))
  {
    s_told = g_noSpot, s_toldAt = core::now();
    core::log("callout: no call can be set up here (%s); dispatch keeps trying", g_noSpot.c_str());
  }
}

// SPREAD: stops once it has taken a few milliseconds (*more is TRUE then: there are calls left to try).
bool offer(bool spread = false, bool* more = nullptr)
{
  const double began = core::now();
  if (g_defs.empty())
    return false;
  loadRecent();
  // A weighted shuffle where each call's chance of coming first is in proportion to its weight (key = u^(1/w)).
  // The calls offered lately go to the back of the line: the last third of all calls (up to 12) can't come
  // first at all, older ones count less the more recent they are, and a call not seen lately counts extra.
  // Weights are softened (square root) so a weight 12 call isn't three times a weight 4 one.
  int usable = 0;
  for (const Def& d : g_defs)
    usable += d.weight > 0 && !d.gone;
  const long blocked = std::min<long>(12, usable / 3);
  std::vector<std::pair<float, int>> order;
  for (int i = 0; i < int(g_defs.size()); ++i)
  {
    const Def& d = g_defs[size_t(i)];
    if (d.weight <= 0 || d.gone)
      continue;
    float w = std::sqrt(float(d.weight));
    float tier = 1.f; // 0: held back (tried only after every other call failed to set up)
    const auto it = std::find(g_recentCalls.rbegin(), g_recentCalls.rend(), d.id);
    if (it != g_recentCalls.rend())
    {
      const long back = long(it - g_recentCalls.rbegin()); // 0: the last one
      if (back < blocked)
        tier = 0.f;
      else
        w *= 0.3f + 0.7f * float(back) / 20.f;
    }
    else
      w *= 1.5f;
    const float u = std::max(1e-6f, core::randFloat(0.f, 1.f));
    order.push_back({tier + std::pow(u, 1.f / w) * 0.999f, i});
  }
  std::sort(order.begin(), order.end(), [](const std::pair<float, int>& a, const std::pair<float, int>& b) {
    return a.first > b.first;
  });
  // A handful of searches at a time (each asks the game for dozens of spots): the rest get their turn next time.
  int searches = 0;
  g_noSpot.clear();
  for (const auto& o : order)
  {
    g_searched = false;
    if (offerIndex(o.second))
      return true;
    if (g_searched && ++searches >= 10)
      break;
    if (spread && searches && core::now() - began > 0.004)
    {
      *more = true;
      return false;
    }
  }
  noCallHere();
  return false;
}

Act roll(const Def& d)
{
  // They've pulled over and got out to have it out with each other: mostly they'll talk to you.
  if (g.parked)
    return core::chance(0.84f) ? Act::Comply : core::chance(0.5f) ? Act::Flee : Act::Fight;
  const int total = d.comply + d.flee + d.fight;
  const int r = core::randInt(0, std::max(1, total) - 1);
  if (r < d.comply)
    return Act::Comply;
  if (r < d.comply + d.flee)
    return Act::Flee;
  return Act::Fight;
}

void act(Suspect& s, Act a)
{
  s.act = a;
  const Ped self = game::me();
  switch (a)
  {
  case Act::Comply:
    // They wait for you (facing you, or pulled up in their car): you stop them yourself when you get there (no
    // "you stopped X" or 10-11 from 50 m away, and their "stopped" twists fire when you do).
    // A driver keeps driving, calmly, until your lights are behind them or you signal them (they used to brake to a
    // stop in the lane the moment you came near).
    if (game::inVehicle(s.ped))
    {
      const Vehicle car = game::vehicleOf(s.ped);
      if (def().id == "asleep")
        game::haltVehicle(car, s.ped);
      else
      {
        game::driveWander(s.ped, car, 12.f, game::drive::kNormal);
        s.yields = true;
      }
    }
    else
    {
      game::clearTasks(s.ped, false);
      game::ignoreWorld(s.ped, true); // (nothing in the street sends them off before you've talked to them)
      game::turnToFace(s.ped, self);
      game::standStill(s.ped, 30000);
      s.nextWait = core::now() + 20.0;
    }
    break;
  case Act::Flee:
    pursuit::start(s.ped, g.title.c_str());
    break;
  case Act::Fight:
    game::ignoreWorld(s.ped, true);
    if (game::inVehicle(s.ped))
      game::leaveVehicle(s.ped);
    game::fight(s.ped, self);
    persona::conduct(s.ped).fought = true;
    if (!g.attackNoticed)
      core::notify(g.suspects.size() > 1 ? "The suspects are attacking!" : "The suspect is attacking!");
    g.attackNoticed = true;
    radio::react(s.ped, radio::Line::Fighting);
    break;
  case Act::Waiting:
    break;
  }
}

void surrender(Suspect& s)
{
  game::clearTasks(s.ped, !game::inVehicle(s.ped) && !game::ragdoll(s.ped)); // (someone tased stays down until they get up)
  contacts::stop(s.ped, false, true); // gave up: a high-risk contact
  const bool dropped = contacts::disarm(s.ped); // (and says so)
  game::handsUp(s.ped, game::me(), -1); // (contacts sees to it that they stay up)
  contacts::hold(s.ped, 1.0);
  s.act = Act::Comply;
  core::notify("The suspect gives up.");
  if (!dropped)
    radio::react(s.ped, radio::Line::Surrender);
}

void resolve(Suspect& s, const char* outcome)
{
  if (s.resolved)
    return;
  s.resolved = true;
  s.outcome = outcome;
  if (strcmp(outcome, "Suspect neutralized") == 0)
    cases::dealt(s.ped, cases::Deal::Dead);
  else if (strcmp(outcome, "Suspect escaped") == 0 || strcmp(outcome, "Suspect left the area") == 0)
    cases::dealt(s.ped, cases::Deal::Gone);
  game::blipRemove(s.blip);
  core::log("callout suspect %s: %s", game::ref(s.ped).c_str(), outcome);
  emit("lpdfr.callout.suspect", core::fmt("{\"id\":%s,\"outcome\":%s}", jsonText(def().id).c_str(),
                                          jsonText(outcome).c_str()));
}

// Everyone's dealt with, and there's more to do where it happened: marked while you're away from it, with a route once.
void showWayBack()
{
  Vector3 at;
  const bool back = cases::wayBack(&at);
  const float d = back ? game::dist2d(at, game::pos(game::me())) : 0.f;
  if (back && d > 45.f && !g.sceneBlip)
  {
    g.sceneBlip = game::blipAdd(at, "blip_style_friendly", "blip_npc_target");
    game::blipColour(g.sceneBlip, {"color_green"});
    if (d > 120.f && !g.routedBack && !game::exists(game::myVehicle()))
    {
      g.routedBack = g_waypoint = true;
      g_waypointAt = at;
      game::setWaypoint(at);
    }
    core::log("callout: the scene is %.0f m off: marked", d);
  }
  else if (!back || d < 18.f)
  {
    game::blipRemove(g.sceneBlip);
    if (g.routedBack)
      dropWaypoint();
  }
}

void complete()
{
  const char* how = "Code 4";
  for (const Suspect& s : g.suspects)
    if (s.outcome)
      how = s.outcome;
  finish(how);
}

// ---- Twists ----

// The suspect an action is for: the first one still in play.
int targetIndex()
{
  for (size_t i = 0; i < g.suspects.size(); ++i)
  {
    const Suspect& s = g.suspects[i];
    if (!s.resolved && game::exists(s.ped) && !game::dead(s.ped) && !contacts::inCustody(s.ped))
      return int(i);
  }
  return -1;
}

// Someone you had stopped is let go by contacts (quietly), so the twist can take over.
void takeBack(Suspect& s)
{
  if (contacts::isStopped(s.ped))
  {
    contacts::letGo(s.ped);
    if (game::inVehicle(s.ped))
      game::unhalt(s.ped, game::vehicleOf(s.ped));
  }
}

void doTo(Suspect& s, Action a)
{
  if (s.resolved || !game::exists(s.ped) || game::dead(s.ped) || contacts::inCustody(s.ped))
    return;
  const bool chased = pursuit::involves(s.ped);
  switch (a)
  {
  case Action::Flee:
    if (!chased)
    {
      takeBack(s);
      act(s, Act::Flee);
    }
    break;
  case Action::Fight:
    if (!chased)
    {
      takeBack(s);
      act(s, Act::Fight);
    }
    break;
  case Action::Surrender:
    // Someone you already stopped has nothing to give up (and contacts has them); someone waiting for you just
    // puts their hands up, without "gives up" over a person who never resisted.
    if (chased || contacts::isStopped(s.ped))
      break;
    if (s.act == Act::Comply)
    {
      contacts::disarm(s.ped);
      game::handsUp(s.ped, game::me(), 20000);
    }
    else
      surrender(s);
    break;
  case Action::Comply:
    if (!chased && !contacts::isStopped(s.ped))
      act(s, Act::Comply);
    break;
  case Action::Arm:
  {
    game::armBasic(s.ped);
    persona::Override o;
    o.armed = 1;
    persona::setOverride(s.ped, o);
    break;
  }
  default:
    break;
  }
}

// You'd see it happen: on screen and within 120 m (game::inSight, for a spot rather than an entity).
bool seen(Vector3 at)
{
  float x = 0, y = 0;
  return game::dist(at, game::pos(game::me())) < 120.f && game::screenPos(at, &x, &y) && x > -0.05f && x < 1.05f &&
         y > -0.05f && y < 1.05f;
}

// Another suspect turns up near the first and does WHAT (fight, flee or comply). Someone already around (a bystander
// within 35 m of the suspect) if there is one; otherwise someone made 40-60 m off, out of your sight, who runs in.
// Nobody appears out of thin air next to the suspect.
void accomplice(const std::string& what)
{
  const int t = targetIndex();
  const Vector3 around = t >= 0 ? game::pos(g.suspects[size_t(t)].ped) : focus();
  Ped p;
  float best = 35.f;
  for (const Ped& c : game::nearbyPeds(game::dist(around, game::pos(game::me())) + 40.f, 64))
  {
    const float d = game::dist(game::pos(c), around);
    bool involved = c == g.victim;
    for (const Suspect& s : g.suspects)
      involved = involved || c == s.ped;
    if (d < best && d > 3.f && !involved && candidate(c) && !game::inVehicle(c) && game::distTo(c) > 6.f)
      best = d, p = c;
  }
  const bool made = !p.valid();
  if (made)
  {
    // Only someone whose model is loaded now (no waiting for one in the middle of the scene): the call's own people,
    // else whoever is around.
    std::vector<uint64_t> ready;
    for (uint64_t m : g.pedModels)
      if (game::loadModel(m, 0))
        ready.push_back(m);
    if (ready.empty())
      for (uint64_t m : modelsAround().peds)
        if (game::loadModel(m, 0))
          ready.push_back(m);
    for (int tries = 0; tries < 10 && !p.valid() && !ready.empty(); ++tries)
    {
      const float a = core::randFloat(0.f, 6.283f), r = core::randFloat(40.f, 60.f);
      const Vector3 probe = game::vec(around.x + std::cos(a) * r, around.y + std::sin(a) * r, around.z);
      Vector3 spot;
      if (!fleet::footSpot(probe, &spot) || seen(spot) || game::dist(spot, game::pos(game::me())) < 30.f)
        continue;
      p = spawnKey(anyOf(ready), spot, core::randFloat(0.f, 360.f));
    }
  }
  if (!game::exists(p))
    return;
  Suspect ns;
  ns.ped = p;
  game::keep(p);
  if (!made)
    game::clearTasks(p, false); // a passer-by: out of whatever they were doing
  persona::Override o;
  o.attitude = 2;
  persona::setOverride(p, o);
  ns.blip = game::blipAdd(game::pos(p), "blip_style_heat_vehicle", "blip_npc_target");
  contacts::addSuspect(p);
  g.suspects.push_back(ns);
  core::notify("A second suspect has shown up!");
  const std::string w = lower(what);
  Suspect& s = g.suspects.back();
  if (w == "comply" && made)
  {
    // Running in to see what's going on: they wait for you once there.
    s.act = Act::Comply;
    if (!game::runTo(p, around))
      act(s, Act::Comply);
  }
  else
    act(s, w == "flee" ? Act::Flee : w == "comply" ? Act::Comply : Act::Fight); // a fighter runs in to fight
}

void apply(const Event& e);

void runEvent(const Def& d, size_t i)
{
  core::log("callout %s: twist %d fires", d.id.c_str(), int(i));
  emit("lpdfr.callout.twist", core::fmt("{\"id\":%s,\"event\":%d}", jsonText(d.id).c_str(), int(i)));
  apply(d.events[i]);
}

void apply(const Event& e)
{
  const int t = targetIndex();
  switch (e.action)
  {
  case Action::Flee:
  case Action::Fight:
  case Action::Surrender:
  case Action::Comply:
  case Action::Arm:
    if (e.all)
    {
      for (size_t k = 0; k < g.suspects.size(); ++k)
        doTo(g.suspects[k], e.action);
    }
    else if (t >= 0)
      doTo(g.suspects[size_t(t)], e.action);
    break;
  case Action::Accomplice:
    accomplice(e.text);
    break;
  case Action::VictimFlee:
    if (game::exists(g.victim) && !game::dead(g.victim) && !game::isCop(g.victim))
    {
      cases::left(g.victim);
      game::ignoreWorld(g.victim, true);
      game::fleeFrom(g.victim, t >= 0 ? game::pos(g.suspects[size_t(t)].ped) : game::pos(game::me()));
    }
    break;
  case Action::Say:
    if (t >= 0 && !e.text.empty())
      radio::pedSay(g.suspects[size_t(t)].ped, fill(variant(e.text)), true);
    break;
  case Action::Notify:
    if (!e.text.empty())
      core::notify("%s", fill(variant(e.text)).c_str());
    break;
  case Action::Radio:
    if (!e.text.empty())
      radio::say(fill(variant(e.text)));
    break;
  case Action::Backup:
    backup::request(backup::Type::Patrol3);
    break;
  case Action::End:
  {
    static std::string s_how;
    s_how = e.text.empty() ? "Code 4" : e.text;
    finish(s_how.c_str());
    break;
  }
  }
}

// Twists any call can have, on top of its own (each once per call, with its chance; halved for a call that has
// twists of its own). Every call can go differently.
const std::vector<Event>& globalTwists()
{
  static const std::vector<Event> k = [] {
    std::vector<Event> v;
    auto add = [&](Trigger t, float arg, int chance, Action a, const char* text) {
      Event e;
      e.trigger = t, e.arg = arg, e.chance = chance, e.action = a, e.text = text;
      v.push_back(e);
    };
    add(Trigger::Arrive, 0.f, 10, Action::Arm, "");          // secretly armed
    add(Trigger::Near, 14.f, 8, Action::Flee, "");           // bolts as you walk up
    add(Trigger::Near, 5.f, 5, Action::Fight, "");           // swings when you get close
    add(Trigger::Stopped, 0.f, 6, Action::Accomplice, "flee"); // a friend turns up and runs for it
    add(Trigger::After, 50.f, 6, Action::Flee, "");          // runs while you're busy with it
    add(Trigger::Near, 12.f, 10, Action::Surrender, "");     // gives up as you walk up
    return v;
  }();
  return k;
}

// The suspects' backgrounds, rolled once: a warrant, a drink too many. Before the call's story, which has the last word
// (someone it says is sober used to blow over the limit).
void profileSuspects()
{
  if (g.profiled)
    return;
  g.profiled = true;
  for (const Suspect& s : g.suspects)
  {
    if (!game::exists(s.ped))
      continue;
    persona::Override o;
    bool any = false;
    if (core::chance(0.15f))
    {
      static const char* const kWarrants[] = {"Failure to appear", "Probation violation", "Burglary", "Aggravated assault",
                                              "Grand theft auto", "Possession with intent"};
      o.warrant = kWarrants[core::randInt(0, 5)];
      any = true;
    }
    if (core::chance(0.10f))
    {
      o.bac = 0.08f + float(core::randInt(0, 10)) * 0.01f;
      any = true;
    }
    if (any)
    {
      persona::setOverride(s.ped, o);
      core::log("callout: %s rolled%s%s", game::ref(s.ped).c_str(), o.warrant.empty() ? "" : " a warrant",
                o.bac > 0.f ? " drunk" : "");
    }
  }
}

// The definition's twists whose moment has come (each once per call, with its chance).
void fireEvents(double now)
{
  if (g.state != State::OnScene)
    return;
  profileSuspects();
  {
    const std::vector<Event>& gt = globalTwists();
    if (g.globalFired.size() != gt.size())
      g.globalFired.assign(gt.size(), 0);
    const bool ownTwists = !def().events.empty();
    for (size_t i = 0; i < gt.size() && g.state == State::OnScene; ++i)
    {
      if (g.globalFired[i])
        continue;
      const Event& e = gt[i];
      bool due = false;
      switch (e.trigger)
      {
      case Trigger::Arrive:
        due = true;
        break;
      case Trigger::After:
        due = now - g.onSceneAt >= double(e.arg);
        break;
      case Trigger::Near:
        for (const Suspect& s : g.suspects)
          due = due || (!s.resolved && game::exists(s.ped) && game::distTo(s.ped) <= e.arg);
        break;
      case Trigger::Stopped:
        for (const Suspect& s : g.suspects)
          due = due || (!s.resolved && game::exists(s.ped) && contacts::isStopped(s.ped));
        break;
      }
      if (!due)
        continue;
      g.globalFired[i] = 1;
      if (core::randInt(1, 100) <= (ownTwists ? e.chance / 2 : e.chance))
      {
        core::log("callout: a twist any call can have fires (%d)", int(i));
        apply(e);
      }
    }
  }
  const Def& d = def();
  if (g.fired.size() != d.events.size())
    g.fired.assign(d.events.size(), 0);
  for (size_t i = 0; i < d.events.size() && g.state == State::OnScene; ++i)
  {
    if (g.fired[i])
      continue;
    const Event& e = d.events[i];
    bool due = false;
    switch (e.trigger)
    {
    case Trigger::Arrive:
      due = true;
      break;
    case Trigger::After:
      due = now - g.onSceneAt >= double(e.arg);
      break;
    case Trigger::Near:
      for (const Suspect& s : g.suspects)
        due = due || (!s.resolved && game::exists(s.ped) && game::distTo(s.ped) <= e.arg);
      break;
    case Trigger::Stopped:
      for (const Suspect& s : g.suspects)
        due = due || (!s.resolved && game::exists(s.ped) && contacts::isStopped(s.ped));
      break;
    }
    if (!due)
      continue;
    g.fired[i] = 1;
    if (core::randInt(1, 100) <= e.chance)
      runEvent(d, i);
  }
}
}

// ---- The API: other mods (Lua or plugins) over ViceHook's event bus. docs/CALLOUTS.md ----
namespace
{
bool readText(const std::wstring& path, std::string* out)
{
  FILE* fp = _wfopen(path.c_str(), L"rb");
  if (!fp)
    return false;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
    out->append(buf, n);
  fclose(fp);
  return true;
}

std::string jsonText(const std::string& s)
{
  std::string out = "\"";
  for (unsigned char c : s)
  {
    if (c == '"' || c == '\\')
      out += '\\', out += char(c);
    else if (c == '\n')
      out += "\\n";
    else if (c < 0x20)
      out += ' ';
    else
      out += char(c);
  }
  return out + "\"";
}

// A field of a flat JSON object: a string (unescaped) or a number, as text. Empty when it isn't there.
std::string jsonField(const std::string& json, const char* key)
{
  const std::string k = std::string("\"") + key + "\"";
  size_t at = json.find(k);
  if (at == std::string::npos)
    return std::string();
  at = json.find(':', at + k.size());
  if (at == std::string::npos)
    return std::string();
  at = json.find_first_not_of(" \t\r\n", at + 1);
  if (at == std::string::npos)
    return std::string();
  if (json[at] != '"')
  {
    const size_t end = json.find_first_of(",}", at);
    return trim(json.substr(at, end == std::string::npos ? std::string::npos : end - at));
  }
  std::string out;
  for (size_t i = at + 1; i < json.size(); ++i)
  {
    const char c = json[i];
    if (c == '"')
      break;
    if (c != '\\' || i + 1 >= json.size())
    {
      out += c;
      continue;
    }
    const char e = json[++i];
    if (e == 'n')
      out += '\n';
    else if (e == 't')
      out += '\t';
    else if (e == 'r')
      out += '\r';
    else if (e == 'u' && i + 4 < json.size())
    {
      const unsigned cp = unsigned(strtoul(json.substr(i + 1, 4).c_str(), nullptr, 16));
      i += 4;
      if (cp < 0x80)
        out += char(cp);
      else if (cp < 0x800)
        out += char(0xC0 | (cp >> 6)), out += char(0x80 | (cp & 0x3F));
      else
        out += char(0xE0 | (cp >> 12)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
    }
    else
      out += e;
  }
  return out;
}

void emit(const char* name, const std::string& json)
{
  api::emit(name, json);
}

void onApiEvent(const char* name, const char* json, void*)
{
  if (g_inbox.size() < 64)
    g_inbox.push_back({name ? name : "", json ? json : ""});
}

void subscribeApi()
{
  static bool done = false;
  if (done)
    return;
  done = true;
  using Fn = int (*)(HMODULE, const char*, void (*)(const char*, const char*, void*), void*);
  const Fn sub = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleA("ViceHook.dll"), "eventSubscribe"));
  if (!sub)
  {
    core::log("callout API: this ViceHook has no event bus (0.12.0 or newer needed)");
    return;
  }
  for (const char* n : {"lpdfr.callouts.register", "lpdfr.callouts.remove", "lpdfr.callouts.offer",
                        "lpdfr.callouts.end", "lpdfr.callouts.list"})
    sub(g_module, n, onApiEvent, nullptr);
  core::log("callout API: listening on the event bus");
}

int indexOf(const std::string& id)
{
  for (size_t i = 0; i < g_defs.size(); ++i)
    if (g_defs[i].id == id && !g_defs[i].gone)
      return int(i);
  return -1;
}

void handleApi(const Inbox& m)
{
  // The text may be a JSON object ({"ini": "..."}) or, for register, the ini text itself.
  const bool object = !m.json.empty() && m.json[0] == '{';
  if (m.name == "lpdfr.callouts.register")
  {
    std::string source = object ? jsonField(m.json, "source") : std::string();
    registerIni(object ? jsonField(m.json, "ini") : m.json, source.empty() ? "a mod" : source);
  }
  else if (m.name == "lpdfr.callouts.remove")
    removeById(object ? jsonField(m.json, "id") : m.json);
  else if (m.name == "lpdfr.callouts.offer")
    offerById(object ? jsonField(m.json, "id") : m.json);
  else if (m.name == "lpdfr.callouts.end")
  {
    static std::string s_how;
    s_how = object ? jsonField(m.json, "outcome") : m.json;
    if (s_how.empty())
      s_how = "Code 4";
    finish(s_how.c_str());
  }
  else if (m.name == "lpdfr.callouts.list")
  {
    std::string ids;
    for (const Def& d : g_defs)
      if (!d.gone)
        ids += (ids.empty() ? "" : ",") + jsonText(d.id);
    emit("lpdfr.callouts", "{\"ids\":[" + ids + "]}");
  }
}
}

// Calls from other mods and plugins: kept in g_apiDefs (so a reload of the files keeps them) and put in g_defs.
void addApiDef(const Def& d)
{
  auto same = std::find_if(g_apiDefs.begin(), g_apiDefs.end(), [&d](const Def& o) { return o.id == d.id; });
  if (same != g_apiDefs.end())
    *same = d;
  else
    g_apiDefs.push_back(d);
  const int at = indexOf(d.id);
  if (at >= 0 && g.state != State::None && g.def == at)
  {
    // The call in progress keeps its old definition until it ends; the new one goes in after it.
    g_defs[size_t(at)].gone = true;
    g_defs.push_back(d);
    return;
  }
  if (at >= 0)
    g_defs[size_t(at)] = d;
  else
    g_defs.push_back(d);
}

int registerIni(const std::string& ini, const std::string& source)
{
  int added = 0;
  for (Def d : parse(ini, source))
  {
    d.source = source;
    if (!usable(d))
    {
      core::log("callouts: %s [%s] left out: %s", source.c_str(), d.id.c_str(),
                d.enabled ? "comply, flee and fight are all 0" : "enabled=0");
      continue;
    }
    addApiDef(d);
    ++added;
  }
  core::log("callout API: %s registered %d call(s)", source.c_str(), added);
  emit("lpdfr.callouts.registered", core::fmt("{\"source\":%s,\"count\":%d}", jsonText(source).c_str(), added));
  return added;
}

bool addScripted(const std::string& id, const std::string& title, const std::string& details,
                 const std::string& onScene, int code, int weight, int script, const std::string& source)
{
  if (id.empty() || title.empty())
    return false;
  Def d;
  d.id = id, d.title = title, d.details = details, d.onScene = onScene;
  d.kind = Kind::Script, d.script = script, d.source = source;
  d.code = code == 3 ? 3 : 2;
  d.weight = std::max(0, weight);
  d.comply = 1, d.flee = 0, d.fight = 0;
  d.eventsSet = true; // no twists: the plugin decides what happens
  addApiDef(d);
  core::log("callout API: %s registered the call %s", source.c_str(), id.c_str());
  return true;
}

void removeById(const std::string& id)
{
  g_apiDefs.erase(std::remove_if(g_apiDefs.begin(), g_apiDefs.end(), [&id](const Def& d) { return d.id == id; }),
                  g_apiDefs.end());
  for (Def& d : g_defs)
    if (d.id == id)
      d.gone = true;
}

const char* offerById(const std::string& id)
{
  // The last definition with that id (a replacement added while the old one was in progress comes after it).
  int at = -1;
  for (int i = 0; i < int(g_defs.size()); ++i)
    if (g_defs[size_t(i)].id == id && !g_defs[size_t(i)].gone)
      at = i;
  g_noSpot.clear();
  const char* why = !duty::on() ? "off duty" : g.state != State::None ? "busy with a call" : at < 0 ? "unknown id" : holdReason();
  if (!why && !offerIndex(at))
  {
    why = "no place for it here";
    core::log("callout: %s can't be set up here (%s)", id.c_str(), g_noSpot.c_str());
  }
  if (why)
    emit("lpdfr.callout.refused", core::fmt("{\"id\":%s,\"why\":%s}", jsonText(id).c_str(), jsonText(why).c_str()));
  return why;
}

bool addSuspect(const Ped& p)
{
  if (g.state == State::None || !game::exists(p))
    return false;
  for (const Suspect& s : g.suspects)
    if (s.ped == p)
      return true;
  Suspect s;
  s.ped = p;
  s.act = Act::Comply; // what they do is up to whoever made them
  game::keep(p);
  g.suspects.push_back(s);
  game::blipRemove(g.sceneBlip); // the suspects have blips of their own now
  return true;
}

bool info(Info* out)
{
  if (g.state == State::None)
    return false;
  const Def& d = def();
  out->id = d.id;
  out->title = g.title;
  out->details = g.details;
  out->state = g.state == State::Pending ? 1 : g.state == State::EnRoute ? 2 : 3;
  out->code = d.code;
  out->scene = g.atScene ? g.scene : focus();
  out->heading = g.sceneHeading;
  out->suspects = int(g.suspects.size());
  out->left = 0;
  for (const Suspect& s : g.suspects)
    out->left += s.resolved ? 0 : 1;
  return true;
}

void load()
{
  // A reload can drop or reorder calls: end the current one first (its index would be stale).
  if (g.state != State::None)
  {
    core::notify("Dispatch: the current call was closed to reload the callouts.");
    releaseAll();
    scheduleNext(core::now());
  }
  // Every source in order; a later [id] replaces an earlier one (so a pack can change or turn off a call).
  std::vector<Def> all;
  auto merge = [&all](std::vector<Def> defs, const std::string& source) {
    // callouts.ini is a copy of LPDFR's own calls, made the first time it ran: these two were worded differently then. They
    // are still LPDFR's own, not something you wrote (which would keep the text that fits a named place away).
    for (Def& d : defs)
    {
      d.source = source;
      if (d.details == "An intoxicated person is shouting at passers-by.")
        d.details = "An intoxicated person is shouting at passersby.";
      else if (d.details == "Neighbours report a couple screaming at each other. It may be getting physical.")
        d.details = "Neighbors report a couple screaming at each other. It may be getting physical.";
      auto same = std::find_if(all.begin(), all.end(), [&d](const Def& o) { return o.id == d.id; });
      d.stockText = source == "built-in" ||
                    (same != all.end() && same->stockText && same->title == d.title && same->details == d.details);
      if (same != all.end())
      {
        if (!d.eventsSet)
          d.events = same->events;
        *same = d;
      }
      else
        all.push_back(d);
    }
  };
  merge(parse(kDefaults, "built-in"), "built-in");
  merge(parse(kExtra, "built-in"), "built-in");
  const std::wstring path = core::dataDir() + L"callouts.ini";
  std::string text;
  if (readText(path, &text))
    merge(parse(text, "callouts.ini"), "callouts.ini");
  else if (FILE* out = _wfopen(path.c_str(), L"wb"))
  {
    fwrite(kDefaults, 1, strlen(kDefaults), out);
    fclose(out);
  }
  // Callout packs: every .ini in callouts\ (alphabetical, so a pack can be named to load after another).
  const std::wstring dir = core::dataDir() + L"callouts";
  CreateDirectoryW(dir.c_str(), nullptr);
  std::vector<std::wstring> packs;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*.ini").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE)
  {
    do
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        packs.push_back(fd.cFileName);
    while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  std::sort(packs.begin(), packs.end());
  for (const std::wstring& f : packs)
  {
    std::string pack;
    if (!readText(dir + L"\\" + f, &pack))
      continue;
    const std::string name = core::toUtf8(f);
    const std::vector<Def> defs = parse(pack, "pack " + name);
    core::log("callout pack %s: %d call(s)", name.c_str(), int(defs.size()));
    merge(defs, "pack " + name);
  }
  for (const Def& d : g_apiDefs)
    merge({d}, d.source);
  for (const Def& d : all)
    if (d.enabled && !usable(d))
      core::log("callouts: %s [%s] left out: comply, flee and fight are all 0", d.source.c_str(), d.id.c_str());
  all.erase(std::remove_if(all.begin(), all.end(), [](const Def& d) { return !usable(d); }), all.end());
  g_defs.assign(all.begin(), all.end());
  subscribeApi();
  core::log("%d callouts loaded", int(g_defs.size()));
}

int distance = 1;

std::string questioned(const Ped& p, int topic)
{
  if (g.state != State::OnScene || topic < 0)
    return std::string();
  Suspect* s = nullptr;
  for (Suspect& c : g.suspects)
    if (c.ped == p && !c.resolved)
      s = &c;
  if (!s || contacts::inCustody(p) || pursuit::involves(p))
    return std::string();
  // Each kind of question moves them once.
  const std::pair<Ped, int> key{p, topic};
  if (std::find(g.asked.begin(), g.asked.end(), key) != g.asked.end())
    return std::string();
  g.asked.push_back(key);

  const persona::Record r = persona::of(p);
  const bool hostile = r.attitude == 2, nervous = r.attitude == 1, calm = r.attitude == 0;
  const bool hiding = r.contraband || r.armed || !r.warrant.empty();
  const bool bold = r.nerve >= 60;
  const bool story = cases::part(p); // whether they did it, and own up to it, is the call's story
  const int roll = core::randInt(1, 100);
  persona::Conduct& c = persona::conduct(p);
  auto say = [&](const std::string& line) {
    radio::pedSay(p, line, true);
    return "\"" + line + "\"";
  };
  auto runs = [&]() {
    core::log("callout: %s runs after a question (topic %d)", game::ref(p).c_str(), topic);
    doTo(*s, Action::Flee);
    return std::string("They bolt!");
  };
  auto swings = [&]() {
    core::log("callout: %s fights after a question (topic %d)", game::ref(p).c_str(), topic);
    doTo(*s, Action::Fight);
    return std::string("They come at you!");
  };
  switch (topic)
  {
  case 0: // what happened
    if (hostile && hiding && roll <= (bold ? 18 : 10))
      return swings();
    if ((nervous || hostile) && hiding && roll <= 25)
      return runs();
    if (!story && (calm || nervous) && roll <= (hiding ? 30 : 15))
    {
      // Charged with what the call was about; a call that isn't a crime (a welfare check) has nothing to charge.
      const std::string charge = chargeFor(def().id);
      if (!charge.empty() && std::find(c.extra.begin(), c.extra.end(), charge) == c.extra.end())
        c.extra.push_back(charge);
      const std::string said = say(core::chance(0.5f) ? "Okay, okay. Yes. It was me. I'm sorry." : "Fine. I did it. Happy now?");
      evidence::confessed(p, said, charge);
      return said + "  (They confess.)";
    }
    break;
  case 1: // what they carry
    if (r.armed)
    {
      if (hostile && roll <= (bold ? 30 : 15))
        return swings();
      if (roll <= 20)
        return runs();
      if (roll <= 60)
      {
        c.extra.push_back("Admitted carrying a weapon");
        return say("There's... there's a weapon on me. I'm not going to do anything with it.") +
               "  (They admit to a weapon: careful.)";
      }
    }
    else if (r.contraband)
    {
      if (roll <= 12)
        return runs();
      if (roll <= 45)
      {
        c.extra.push_back("Admitted possession");
        return say("Alright, I've got a little something in my pocket. It's just for me.") + "  (They admit it.)";
      }
    }
    break;
  case 2: // anyone else
    if ((hiding || hostile) && roll <= 25)
    {
      const std::string line = say(core::chance(0.5f) ? "My buddy's around here somewhere. Ask him."
                                                       : "I wasn't alone, alright? He's still close.");
      accomplice(core::chance(0.6f) ? "flee" : "comply");
      return line + "  (Someone else is involved.)";
    }
    break;
  case 3: // will you cooperate
    if (hostile && roll <= (bold ? 35 : 20))
      return core::chance(0.5f) ? swings() : runs();
    if ((hostile || nervous) && roll <= 70)
    {
      persona::Override o;
      o.attitude = 0;
      persona::setOverride(p, o);
      return say("Okay. Okay, I'll cooperate. Just tell me what you need.") + "  (They calm down.)";
    }
    break;
  case 4: // what you found, put to them
    if (hostile && roll <= (bold ? 18 : 8))
      return swings();
    if (hiding && roll <= 12)
      return runs();
    break;
  default:
    break;
  }
  return std::string();
}

std::string reasonFor(const Ped& p)
{
  if (g.state == State::None)
    return std::string();
  for (const Suspect& s : g.suspects)
    if (s.ped == p)
      return def().id;
  return std::string();
}

// The charge for what the call was about, for a suspect of it who's arrested ("" for calls that aren't a crime).
std::string chargeFor(const std::string& id)
{
  static const std::pair<const char*, const char*> k[] = {
      {"shoplifter", "Retail theft"},          {"burglary", "Burglary"},
      {"assault", "Assault and battery"},      {"fight", "Affray (fighting in public)"},
      {"armed", "Unlawful carrying of a firearm"}, {"brandishing", "Brandishing a firearm"},
      {"shots", "Discharging a firearm in public"}, {"drunk", "Drunk and disorderly"},
      {"domestic", "Domestic battery"},        {"trespass", "Trespassing"},
      {"vandalism", "Criminal mischief"},      {"drugdeal", "Sale of a controlled substance"},
      {"stolen", "Grand theft auto"},          {"carjacking", "Carjacking"},
      {"reckless", "Reckless driving"},        {"racing", "Street racing"},
      {"hitrun", "Leaving the scene of a crash"}, {"hitrunped", "Hit and run causing injury"},
      {"panhandler", "Aggressive panhandling"}, {"officer", "Battery on a law enforcement officer"},
      {"wrongway", "Reckless driving (wrong way)"}, {"robbery", "Armed robbery"},
      {"getaway", "Armed robbery"},            {"barfight", "Affray (fighting in public)"},
      {"driveoff", "Fuel theft"},              {"harassment", "Harassment"},
      {"roadrage", "Reckless driving (road rage)"}, {"streettakeover", "Reckless driving (street takeover)"},
      {"binfire", "Arson"}, {"rubbishfire", "Arson"}, {"debrisfire", "Arson"}, {"carfire", "Arson"},
      {"pursesnatch", "Theft from a person"},
      {"mugging", "Robbery"},
      {"carbreakin", "Vehicle burglary"},
      {"atm", "Attempted theft"},
      {"prowler", "Prowling"},
      {"squatters", "Trespassing"},
      {"metaltheft", "Theft of metal"},
      {"fireworks", "Unlawful use of fireworks"},
      {"dumping", "Illegal dumping"},
      {"kidnap", "Attempted kidnapping"},
      {"clerk", "Assault and battery"},
      {"gang", "Unlawful carrying of a firearm"},
      {"parking", "Affray (fighting in public)"},
      {"crowd", "Disorderly conduct"},
      {"suspended", "Driving with a suspended license"},
      {"phonedriver", "Careless driving"},
      {"driveby", "Discharging a firearm from a vehicle"},
      {"vanjack", "Grand theft auto"},
      {"armedrage", "Brandishing a firearm"},
  };
  for (const auto& e : k)
    if (id == e.first)
      return e.second;
  return std::string();
}

std::string placeName()
{
  return g.place.empty() ? "the scene" : g.place;
}

bool officerCall()
{
  return g.state != State::None && def().kind == Kind::Officer;
}

bool parkedScene()
{
  return g.parked;
}

namespace
{
// The call you picked had no place here: tried again every few seconds. You drive on, and people and cars come by.
void keepLooking(double now)
{
  if (now < g_want.next)
    return;
  g_want.next = now + waitrules::kTryAgain;
  const std::string id = g_want.id;
  const int at = indexOf(id);
  if (at < 0 || pursuit::active())
  {
    g_want = Wanted{};
    return;
  }
  g_noSpot.clear();
  if (!holdReason(false) && offerIndex(at)) // (you've got something else on your hands: not now)
  {
    core::log("callout: a place for %s after %.0f s", id.c_str(), now - g_want.since);
    g_want = Wanted{};
    return;
  }
  if (now - g_want.since < waitrules::kLooking)
    return;
  const char* why = holdReason(false);
  core::log("callout: no place for %s in %.0f s (%s)", id.c_str(), now - g_want.since, why ? why : g_noSpot.c_str());
  if (why)
    core::notify("Dispatch: no calls while %s.", why);
  else
    core::notify("Dispatch: no place for that call around here. Try again, or somewhere busier.");
  g_want = Wanted{};
}
} // namespace

int definitionCount()
{
  return int(g_defs.size());
}

void tick(double now)
{
  const bool onDuty = duty::on();
  if (onDuty && !g_wasOnDuty)
    g_nextOffer = now + waitrules::kFirstCall;
  if (!onDuty)
  {
    g_1099 = false, g_owe108 = false, g_busy = false; // the next shift starts 10-8
    g_want = Wanted{};
  }
  g_wasOnDuty = onDuty;
  // Back 10-8: anything going on keeps the clock at now; a minute after the last of it, dispatch shows you 10-8
  // (calls and crimes on patrol wait until then). A 10-99 is yours to clear.
  if (onDuty)
  {
    if (engaged())
    {
      g_clearAt = now;
      if (g.state == State::EnRoute || g.state == State::OnScene || pursuit::active() || contacts::stoppedCount() > 0 ||
          contacts::custodyCount() > 0)
        g_owe108 = true;
    }
    else if (g_owe108 && !g_busy && now - g_clearAt >= 60.0)
    {
      g_owe108 = false;
      radio::say(core::fmt("%s, show you ten eight.", radio::callsignSpoken().c_str()));
    }
  }
  // The time between calls was changed in Settings: the wait that's running is made to fit.
  static int s_minutes = duty::calloutMinutes;
  if (duty::calloutMinutes != s_minutes)
  {
    g_nextOffer = now + waitrules::refit(g_nextOffer - now, s_minutes, duty::calloutMinutes);
    s_minutes = duty::calloutMinutes;
  }
  while (!g_inbox.empty())
  {
    const Inbox m = g_inbox.front();
    g_inbox.erase(g_inbox.begin());
    handleApi(m);
  }
  if (g.state == State::None) // nothing uses them now
    g_defs.erase(std::remove_if(g_defs.begin(), g_defs.end(), [](const Def& d) { return d.gone; }), g_defs.end());
  for (size_t i = 0; i < g_leaving.size();)
  {
    Leaving& l = g_leaving[i];
    if (game::exists(l.ped) && game::inSight(l.ped) && now - l.since < 240.0)
    {
      ++i;
      continue;
    }
    // Out of sight: taken away. Still in view after four minutes (you stayed with them): left to the game rather
    // than vanishing in front of you.
    game::unclaim(l.ped);
    if (game::exists(l.ped) && (game::inSight(l.ped) || !game::removePed(l.ped)))
      game::release(l.ped);
    g_leaving.erase(g_leaving.begin() + long(i));
  }
  if (!onDuty)
    return;

  if (g.state == State::None)
  {
    if (!g_want.id.empty())
      return keepLooking(now);
    // No new calls while you are busy with a pursuit.
    // Held (10-6, or someone in custody): the next call comes a minute after the hold ends at the earliest.
    if (holdReason() && g_nextOffer < now + 60.0)
      g_nextOffer = now + 60.0;
    if (duty::autoCallouts && now >= g_nextOffer && !pursuit::active() && !holdReason())
    {
      // Once offered, the next one is timed when this one ends (however it ends).
      // Looking for a spot is heavy: a little at a time over the next moments, then a rest of 20 s.
      static int s_parts = 0;
      bool more = false;
      if (offer(true, &more) || !more)
        s_parts = 0;
      else if (++s_parts >= 8)
      {
        noCallHere();
        s_parts = 0, more = false;
      }
      if (g.state == State::None)
        g_nextOffer = now + (more ? 0.2 : 20.0);
    }
    return;
  }

  g_want = Wanted{};
  if (g.state == State::Pending)
  {
    bool gone = false;
    for (const Suspect& s : g.suspects)
      gone = gone || !game::exists(s.ped) || game::dead(s.ped);
    // (A fight on your hands, a menu open or a plugin's picture: you can't answer.)
    const bool late = g.answer.over(now, scene::fistfight() || scene::gunfight() || ui::isOpen() || input::screenTaken());
    if (gone || late)
    {
      core::log("callout: %s, %.0f s after it was offered (%.0f s of them yours)", gone ? "the people are gone" : "not answered",
                now - g.offeredAt, g.answer.waited);
      core::notify(gone ? "Dispatch: the call was cancelled." : "Dispatch: another unit took the call.");
      releaseAll();
      scheduleNext(now);
    }
    return;
  }

  const Ped self = game::me();
  const Vector3 here = game::pos(self);
  if (g.state == State::EnRoute)
    cases::enRoute(now - g.acceptedAt);
  cases::tick(now);
  if (g.atScene && !g.spawned)
  {
    // Accepted long ago and never gone to: another unit takes it (or no new call would ever come).
    if (g.state == State::EnRoute && g.acceptedAt > 0 && now - g.acceptedAt > 600.0)
    {
      finish("Handled by another unit");
      return;
    }
    // On the way: the people appear when you're close enough for the game to have the area loaded. Their models are
    // asked for before that.
    const float away = game::dist2d(g.scene, here);
    if (away < 400.f && def().kind != Kind::Script)
      prefetch(now);
    if (away < 170.f && castReady(now, away) && !spawnActors() && g.state != State::None)
    {
      core::notify("Dispatch: the caller hung up. Nothing found at the location.");
      finish("Nothing found");
    }
    return;
  }
  if (scripted())
  {
    api::calloutTick(def().script);
    if (g.state == State::None)
      return; // the plugin ended it
  }
  for (Suspect& s : g.suspects)
  {
    if (s.resolved && s.outcome && strcmp(s.outcome, "Suspect neutralized") == 0 && game::exists(s.ped) && !game::dead(s.ped))
    {
      // A medic brought them back, and they're yours to take in: they wait for you like any other.
      core::log("callout suspect %s: brought back, still to be dealt with", game::ref(s.ped).c_str());
      s.resolved = false;
      s.outcome = nullptr;
      s.act = Act::Comply;
      s.nextWait = now + 25.0; // (the medic has them put their hands up)
      cases::dealt(s.ped, cases::Deal::None);
      game::keep(s.ped); // (contacts let the body go)
      if (!contacts::known(s.ped))
        contacts::addSuspect(s.ped);
    }
    if (s.resolved)
      continue;
    if (pursuit::lost(s.ped))
    {
      resolve(s, "Suspect escaped");
      continue;
    }
    if (!game::exists(s.ped))
    {
      resolve(s, "Suspect left the area");
      continue;
    }
    if (game::dead(s.ped))
    {
      game::noteCasualty(s.ped);
      resolve(s, "Suspect neutralized");
      continue;
    }
    if (contacts::inCustody(s.ped))
    {
      resolve(s, "Suspect arrested");
      continue;
    }
    if (pursuit::involves(s.ped))
    {
      game::blipRemove(s.blip); // the pursuit has its own blip
      continue;
    }
    // Stopped (by you, at gunpoint, after a chase): no longer fighting or running, whoever stopped them.
    if ((s.act == Act::Fight || s.act == Act::Flee) && contacts::isStopped(s.ped))
      s.act = Act::Comply;
    // Waiting for you: they go on waiting until you've got to them (they used to walk off after half a minute).
    if (s.act == Act::Comply && g.state == State::OnScene && now >= s.nextWait && !contacts::isStopped(s.ped) &&
        !game::inVehicle(s.ped) && !game::ragdoll(s.ped))
    {
      s.nextWait = now + 20.0;
      game::standStill(s.ped, 30000);
    }
    if (!s.blip && !searching())
      s.blip = game::blipAdd(game::pos(s.ped), "blip_style_heat_vehicle",
                             game::inVehicle(s.ped) ? "blip_car" : "blip_npc_target"); // back after a chase ended
    const Vector3 at = game::pos(s.ped);
    const float d = game::dist(at, here);
    game::blipMove(s.blip, at);

    // (Someone told to wait stays put while you're after another: they aren't getting away.)
    const float gone = s.act == Act::Comply && !game::inVehicle(s.ped) ? 700.f : 320.f;
    if (g.state == State::OnScene && d > gone && !contacts::isStopped(s.ped))
    {
      if (s.farSince == 0)
        s.farSince = now;
      else if (now - s.farSince > 15.0)
      {
        resolve(s, "Suspect escaped");
        core::notify("Dispatch: we lost the suspect.");
        continue;
      }
    }
    else
      s.farSince = 0;

    // Still driving, and willing to stop: they pull over once your lights have been behind them a moment, or when the
    // other driver of the call has been stopped.
    if (s.yields && (contacts::isStopped(s.ped) || !game::inVehicle(s.ped)))
      s.yields = false;
    if (s.yields && g.state == State::OnScene)
    {
      const Vehicle mine = game::myVehicle();
      bool behind = false, other = false;
      if (game::exists(mine) && lightbar::car() == mine && lightbar::stage() > 0 && d < 35.f)
      {
        const Vector3 fwd = game::offset(mine, 0.f, 1.f, 0.f);
        behind = (at.x - here.x) * (fwd.x - here.x) + (at.y - here.y) * (fwd.y - here.y) > 0.4f * d;
      }
      for (const Suspect& o : g.suspects)
        other = other || (&o != &s && contacts::isStopped(o.ped) && game::dist(game::pos(o.ped), at) < 120.f);
      if (!behind && !other)
        s.behindSince = 0;
      else if (s.behindSince == 0)
        s.behindSince = now;
      else if (now - s.behindSince > (other ? 2.5 : 1.5))
      {
        s.yields = false;
        core::log("callout suspect %s: pulls over (%s)", game::ref(s.ped).c_str(), other ? "the other one has" : "your lights");
        contacts::stop(s.ped, false);
      }
    }

    // Down on the ground (tased) with you or an officer near: they give up, as in a chase. The nearest officer cuffs
    // them, else you do.
    if (s.act == Act::Fight && game::ragdoll(s.ped))
    {
      Ped nearest;
      float nd = 25.f;
      for (const Ped& o : backup::officers())
        if (!game::inVehicle(o) && game::dist(game::pos(o), at) < nd)
          nd = game::dist(game::pos(o), at), nearest = o;
      if (nearest.valid() || d < 25.f)
      {
        core::log("callout suspect %s: down (tased): gives up", game::ref(s.ped).c_str());
        surrender(s);
        if (nearest.valid())
          backup::takeIntoCustody(nearest, s.ped);
        continue;
      }
    }
    if (s.act == Act::Fight && now >= s.nextAim)
    {
      s.nextAim = now + 1.5;
      const bool aimed = game::aimedAt() == s.ped && d < 18.f;
      if (aimed && core::chance(0.25f))
        surrender(s);
    }
  }

  searchTick(now);

  // Over before you got there (every suspect dead, gone or caught): you were never on scene.
  // (Not with someone or something there that can still tell you what it was about.)
  const bool dealtWith = !g.suspects.empty() &&
                         std::all_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.resolved; });
  if (g.state == State::EnRoute && def().kind != Kind::Script && def().kind != Kind::Fire && dealtWith)
  {
    if (!cases::unfinished(now))
      return complete();
    showWayBack();
  }
  // Accepted long ago, the people are there, and you went somewhere else: another unit takes it.
  if (g.state == State::EnRoute && !dealtWith && g.acceptedAt > 0 && now - g.acceptedAt > 600.0 && focusDistance() > 320.f &&
      std::none_of(g.suspects.begin(), g.suspects.end(),
                   [](const Suspect& s) { return pursuit::involves(s.ped) || contacts::isStopped(s.ped); }))
  {
    finish("Handled by another unit");
    return;
  }

  // The waypoint follows a scene that moves (a driver on the road).
  if (g.state == State::EnRoute && g_waypoint && now >= g_nextWaypoint && !pursuit::routed())
  {
    g_nextWaypoint = now + 10.0;
    const Vector3 at = focus();
    static int s_routes = 0;
    const bool replaced = s_routes != pursuit::routes(); // (a chase on the way there took its place)
    s_routes = pursuit::routes();
    if (replaced || game::dist2d(at, g_waypointAt) > 60.f)
    {
      g_waypointAt = at;
      game::setWaypoint(at);
    }
  }
  const float sceneRange = drivers(def().kind) && !g.parked ? 60.f : 35.f;
  // (The suspects caught on the way there: only the scene itself is left to arrive at.)
  Vector3 toScene;
  if (g.state == State::EnRoute && !searching() && focusDistance() < sceneRange && (!dealtWith || cases::wayBack(&toScene)))
  {
    g.state = State::OnScene;
    g.onSceneAt = now;
    dropWaypoint();
    core::log("callout on scene: %s", g.title.c_str());
    radio::call("I'm on scene.");
    radio::say(core::fmt("Copy %s, on scene at %s.", radio::callsignSpoken().c_str(), radio::district(focus()).c_str()));
    {
      const Vector3 at = focus();
      emit("lpdfr.callout.on_scene", core::fmt("{\"id\":%s,\"title\":%s,\"x\":%.1f,\"y\":%.1f,\"z\":%.1f,\"suspects\":%d}",
                                               jsonText(def().id).c_str(), jsonText(g.title).c_str(), at.x, at.y, at.z,
                                               int(g.suspects.size())));
    }
    if (!g.onScene.empty() && !dealtWith)
      core::notify("%s", g.onScene.c_str());
    if (def().kind == Kind::Script)
    {
      api::calloutEvent(def().script, api::CalloutStep::OnScene);
      if (g.state == State::None)
        return;
    }
    else
      // The fight stops when you arrive: everyone reacts to you instead.
      for (Suspect& s : g.suspects)
        if (!s.resolved && !pursuit::involves(s.ped) && !contacts::isStopped(s.ped))
          act(s, roll(def()));
    cases::arrived();
    if (g.onScene.empty() &&
        std::any_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.yields; }))
      core::notify("They're still driving. Get behind them with your lights on, or signal them to pull over.");
    if (game::exists(g.victim) && !game::isCop(g.victim))
    {
      game::ignoreWorld(g.victim, cases::active()); // (they wait for you to talk to them)
      game::clearTasks(g.victim, false);
    }
  }

  if (def().kind == Kind::Script)
  {
    // A plugin's call ends when it says so, or (autoEnd) once every suspect it added is dealt with.
    bool all = !g.suspects.empty();
    for (const Suspect& s : g.suspects)
      all = all && s.resolved;
    if (all && api::calloutAutoEnd(def().script))
      complete();
    return;
  }
  if (def().kind == Kind::Fire)
  {
    fireJob(now); // ends when the fire is out and the road open, not when the suspects are dealt with
    return;
  }
  fireEvents(now);
  if (g.state == State::None)
    return; // a twist ended the call
  bool all = true;
  for (const Suspect& s : g.suspects)
    all = all && s.resolved;
  if (!all)
    return;
  if (cases::unfinished(now))
    showWayBack();
  else
    complete();
}

bool marked(const Ped& p)
{
  for (const Suspect& s : g.suspects)
    if (s.ped == p && !s.resolved && s.blip)
      return true;
  return false;
}

bool pending()
{
  return g.state == State::Pending;
}

double offeredFor()
{
  return g.state == State::Pending ? std::max(0.001, core::now() - g.offeredAt) : 0.0;
}

bool active()
{
  return g.state == State::EnRoute || g.state == State::OnScene;
}

// Every suspect is dealt with and the call is still open: there's a case to finish (cases::unfinished).
bool wrappingUp()
{
  return active() && def().kind != Kind::Script && def().kind != Kind::Fire && !g.suspects.empty() &&
         std::all_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.resolved; });
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g.state != State::None)
    return core::notify("You already have a call.");
  if (const char* why = holdReason(false))
    return core::notify("Dispatch: no calls while %s.", why);
  g_want = Wanted{};
  if (!offer())
    core::notify("Dispatch: nothing to report close to you. Try a busier area.");
}

namespace
{
// The drivers do what the call says: asleep at the wheel stopped in the lane, the wrong way or weaving through
// traffic, a drunk drifting along slowly, a getaway at full speed, racers one right behind the other.
void driveScene(const Def& d)
{
  constexpr uint64_t kFollow = 0xF9D91C4903ABA560ull; // TASK_VEHICLE_FOLLOW (driver, car, target, speed, style, gap, ?)
  constexpr uint64_t kAbility = 0xFBD03A3C4E6A0057ull; // SET_DRIVER_ABILITY
  const bool flees = d.flee > d.comply;
  for (size_t i = 0; i < g.suspects.size(); ++i)
  {
    const Ped p = g.suspects[i].ped;
    if (!game::inVehicle(p))
      continue;
    const Vehicle car = game::vehicleOf(p);
    if (d.id == "asleep")
    {
      game::haltVehicle(car, p); // stopped in the lane, as the callers said
      continue;
    }
    if (d.kind == Kind::Racers || flees)
      game::ignoreWorld(p, true);
    if (d.kind == Kind::Racers)
    {
      // The first sets off, the others stay on its tail (two separate wanders went separate ways). Without the
      // follow task they all rush off the same way they face.
      const Ped lead = g.suspects[0].ped;
      if (i > 0 && game::inVehicle(lead) && game::has(kFollow))
        TASK::TASK_VEHICLE_FOLLOW(p, car, game::vehicleOf(lead), 32.f, Hash(game::drive::kRushed), 8, FALSE);
      else
        game::driveWander(p, car, 30.f, game::drive::kRushed);
    }
    else if (flees)
      game::driveWander(p, car, 30.f, game::drive::kRushed);
    else if (d.id == "wrongway" || d.id == "reckless")
      game::driveWander(p, car, 24.f, game::drive::kReckless); // oncoming lanes, never stopping for anyone
    else if (d.drunk)
    {
      // Drifting across lanes at a crawl: a poor driver who doesn't keep to the rules of the road.
      if (game::has(kAbility))
        PED::SET_DRIVER_ABILITY(p, 0.05f);
      game::driveWander(p, car, 11.f, game::drive::kReckless);
    }
    else
      game::driveWander(p, car, 14.f, game::drive::kNormal);
  }
}

// The suspects get their blips and weapons, and whatever was going on starts (a fight, a getaway).
void startScene()
{
  const Def& d = def();
  for (size_t i = 0; i < g.suspects.size(); ++i)
  {
    Suspect& s = g.suspects[i];
    if (!searching())
      s.blip = game::blipAdd(game::pos(s.ped), "blip_style_heat_vehicle",
                             game::inVehicle(s.ped) ? "blip_car" : "blip_npc_target");
    contacts::addSuspect(s.ped);
    if (g.parked && game::exists(s.car))
      contacts::setCar(s.ped, s.car);
    if (d.armed > 0 && core::randInt(0, 99) < d.armed)
    {
      game::armBasic(s.ped);
      persona::Override o;
      o.armed = 1;
      persona::setOverride(s.ped, o);
    }
  }
  if (d.kind == Kind::Assault && game::exists(g.victim))
  {
    game::ignoreWorld(g.suspects[0].ped, true);
    game::fight(g.suspects[0].ped, g.victim);
    persona::conduct(g.suspects[0].ped).attacked = true;
  }
  else if (d.kind == Kind::Group && g.suspects.size() > 1)
    for (size_t i = 0; i < g.suspects.size(); ++i)
    {
      game::ignoreWorld(g.suspects[i].ped, true);
      game::fight(g.suspects[i].ped, g.suspects[(i + 1) % g.suspects.size()].ped);
      persona::conduct(g.suspects[i].ped).attacked = true;
    }
  else if (d.kind == Kind::Officer && game::exists(g.victim))
  {
    game::ignoreWorld(g.suspects[0].ped, true);
    game::fight(g.suspects[0].ped, g.victim);
    persona::conduct(g.suspects[0].ped).fought = true;
  }
  else if (drivers(d.kind))
    driveScene(d);
}

// Who the people (and cars) of the call will be is chosen on the way there, and their models asked for every half
// second until they're loaded.
void prefetch(double now)
{
  if (now < g.nextPrefetch)
    return;
  g.nextPrefetch = now + 0.5;
  if (!g.castChosen)
  {
    g.castChosen = true;
    std::mt19937 rng(unsigned(core::randInt(0, 1 << 30)));
    std::shuffle(g.pedModels.begin(), g.pedModels.end(), rng);
    std::shuffle(g.carModels.begin(), g.carModels.end(), rng);
    if (g.pedModels.size() > 4)
      g.pedModels.resize(4);
    if (!drivers(def().kind) && def().kind != Kind::Fire)
      g.carModels.clear();
    else if (g.carModels.size() > 2)
      g.carModels.resize(2);
    if (def().kind == Kind::Officer)
      g.officerModel = duty::officerModel();
  }
  g.castLoaded = true;
  for (uint64_t m : g.pedModels)
    g.castLoaded = game::loadModel(m, 0) && g.castLoaded; // 0: asks for it and looks, no wait
  for (uint64_t m : g.carModels)
    g.castLoaded = game::loadModel(m, 0) && g.castLoaded;
  if (!g.officerModel.empty())
    g.castLoaded = game::loadModel(game::modelKey(g.officerModel.c_str()), 0) && g.castLoaded;
}

// The people can be made now: every model is loaded, or it has taken long enough (then those that are loaded will do,
// or the people around you, whose models are).
bool castReady(double now, float away)
{
  if (def().kind == Kind::Script || g.castLoaded)
    return true;
  if (g.castWaitSince == 0)
    g.castWaitSince = now;
  if (now - g.castWaitSince < 5.0 && away > 110.f)
    return false;
  auto keepLoaded = [](std::vector<uint64_t>& v, const std::vector<uint64_t>& instead) {
    auto missing = [](uint64_t m) {
      if (game::loadModel(m, 0))
        return false;
      game::releaseModel(m); // no longer asked for
      return true;
    };
    v.erase(std::remove_if(v.begin(), v.end(), missing), v.end());
    if (!v.empty())
      return;
    v = instead;
    v.erase(std::remove_if(v.begin(), v.end(), missing), v.end());
  };
  keepLoaded(g.pedModels, modelsAround().peds);
  if (drivers(def().kind) || def().kind == Kind::Fire)
    keepLoaded(g.carModels, modelsAround().cars);
  core::log("callout: some models still weren't loaded %.0f m from the scene: going with %d kind(s) of people, %d of cars",
            away, int(g.pedModels.size()), int(g.carModels.size()));
  return true;
}

// The call's story gets its people.
void giveStory(bool moving)
{
  std::vector<Ped> cast;
  for (const Suspect& s : g.suspects)
    cast.push_back(s.ped);
  Vector3 at = game::pos(cast.front());
  if (g.atScene && !g.parked)
    at = g.scene;
  cases::setCast(cast, g.victim, g.witness, moving, at);
}

// The two drivers have pulled in at the roadside, one behind the other, and stand between the cars having it out.
// Done as they're made, out of your sight. FALSE: no room (they're left driving).
bool parkBoth()
{
  const Vehicle cars[2] = {g.suspects[0].car, g.suspects[1].car};
  Vector3 spot;
  if (!game::exists(cars[0]) || !game::exists(cars[1]) || !game::roadsideSpot(cars[0], &spot))
    return false;
  // Along the road there, the way they were going.
  float h = g.sceneHeading, rh = 0.f;
  Vector3 node;
  if (fleet::roadAt(spot, &node, &rh) && game::dist2d(node, spot) < 20.f)
  {
    const float off = std::fabs(std::remainder(rh - h, 360.f));
    h = off <= 90.f ? rh : rh + 180.f;
  }
  const float a = h * 0.0174533f, gap = game::halfLength(cars[0], 2.4f) + game::halfLength(cars[1], 2.4f) + 2.2f;
  const Vector3 second = game::vec(spot.x + std::sin(a) * gap, spot.y - std::cos(a) * gap, spot.z);
  for (const Vehicle& v : game::nearbyVehicles(game::dist(spot, game::pos(game::me())) + 30.f, 64))
    if (v != cars[0] && v != cars[1] &&
        (game::dist2d(game::pos(v), spot) < 5.f || game::dist2d(game::pos(v), second) < 5.f))
    {
      core::log("callout: a car stands where the drivers would pull over: they keep driving");
      return false;
    }
  if (seen(spot) || seen(second))
    return false;
  for (int i = 0; i < 2; ++i)
  {
    const Vector3 to = i ? second : spot;
    game::teleport(cars[i], game::vec(to.x, to.y, to.z + 0.5f));
    game::setHeading(cars[i], h);
    game::haltVehicle(cars[i], Ped{});
    game::indicators(cars[i], true, true); // hazards
  }
  for (int i = 0; i < 2; ++i)
  {
    // On the kerb side, by the gap between the two cars.
    game::teleport(g.suspects[size_t(i)].ped,
                   game::offset(cars[0], 1.9f, -game::halfLength(cars[0], 2.4f) - (i ? 1.7f : 0.3f), 0.2f));
  }
  for (int i = 0; i < 2; ++i)
  {
    const Ped p = g.suspects[size_t(i)].ped;
    game::ignoreWorld(p, true);
    game::turnToFace(p, g.suspects[size_t(1 - i)].ped);
    game::standStill(p, -1);
  }
  g.scene = game::pos(g.suspects[0].ped);
  core::log("callout: both drivers have pulled over and got out, %.0f m from you", game::distTo(g.suspects[0].ped));
  return true;
}

// You're close to the scene: the people of the call are made there.
// A fire call's scene: the fire at the kerb (or a car at it), people stood watching, perhaps someone hurt.
bool spawnFire()
{
  const Def& d = def();
  Vector3 at = g.scene, kerb{};
  if (fleet::curbNear(g.scene, &kerb))
    at = kerb;
  if (d.id == "carfire")
  {
    const uint64_t cm = anyOf(g.carModels);
    if (cm && game::loadModel(cm, 4000))
    {
      game::createVehicle(cm, at, g.sceneHeading, &g.fireCar);
      game::releaseModel(cm);
      if (game::exists(g.fireCar))
      {
        game::keep(g.fireCar);
        at = game::pos(g.fireCar);
      }
    }
  }
  g.scene = at;
  fire::ignite(at, g.fireCar); // before anyone is stood near it: it is never lit on people
  auto standNear = [&](float lo, float hi) {
    const float a = core::randFloat(0.f, 6.2832f), r = core::randFloat(lo, hi);
    Vector3 spot, want = game::vec(at.x + std::cos(a) * r, at.y + std::sin(a) * r, at.z);
    if (!fleet::footSpot(want, &spot) || game::dist2d(spot, at) < 5.5f)
      spot = want;
    const Ped p = spawnKey(anyOf(g.pedModels), spot, core::randFloat(0.f, 360.f));
    if (game::exists(p))
    {
      game::keep(p);
      game::turnToFace(p, game::me());
      game::ignoreWorld(p, true); // they stand and watch, they don't bolt from the flames by themselves
      game::standStill(p, -1);
    }
    return p;
  };
  for (int i = core::randInt(2, 4); i > 0; --i)
    if (const Ped p = standNear(6.5f, 10.f); game::exists(p))
      g.onlookers.push_back({p});
  if (core::chance(d.id == "carfire" ? 0.7f : 0.3f))
    if (g.injured = standNear(9.f, 13.f); game::exists(g.injured))
    {
      const int max = ENTITY::GET_ENTITY_MAX_HEALTH(g.injured, FALSE);
      ENTITY::SET_ENTITY_HEALTH(g.injured, std::max(1, max * 45 / 100), Entity{}, FALSE, FALSE);
    }
  if (core::chance(0.4f))
    g.arsonist = standNear(20.f, 28.f);
  g.spawned = true;
  game::blipRemove(g.sceneBlip);
  core::log("callout scene (fire %s): %d onlooker(s)%s%s", d.id.c_str(), int(g.onlookers.size()),
            game::exists(g.injured) ? ", someone hurt" : "", game::exists(g.arsonist) ? ", the one who started it" : "");
  return true;
}

int stillThere()
{
  int n = 0;
  for (const Call::Onlooker& o : g.onlookers)
    n += !o.back && game::exists(o.ped) && !game::dead(o.ped) ? 1 : 0;
  return n;
}

// Someone hurt whom no medic has been asked for yet.
bool needsMedic()
{
  if (game::exists(g.injured) && !g.injuredSeen)
  {
    const int max = ENTITY::GET_ENTITY_MAX_HEALTH(g.injured, FALSE);
    g.injuredSeen = backup::medicWaiting(g.injured) || backup::medicHas(g.injured) || backup::emsCount() > 0 ||
                    (!game::dead(g.injured) && max > 0 && ENTITY::GET_ENTITY_HEALTH(g.injured) * 100 / max >= 75);
  }
  return game::exists(g.injured) && !g.injuredSeen;
}

// What there is left to do at the fire, for the status bar ("": wait for the crew, whose own line is there then).
std::string fireObjective()
{
  if (fire::burning())
  {
    if (!scene::trafficStopped())
      return "Close the road";
    if (stillThere() > 0)
      return core::fmt("Move people back (%d left)", stillThere());
    if (!fire::sent())
      return "Call the fire department";
  }
  if (needsMedic())
    return "Get a medic to the injured person";
  if (!fire::burning() && g.roadShut && scene::trafficStopped())
    return "Reopen the road";
  if (std::any_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return !s.resolved; }))
    return "Deal with the suspect";
  return std::string();
}

int g_closure = 0; // bumped when the road opens: barriers still being made then are taken away

void setCones(bool on)
{
  if (!on)
  {
    ++g_closure;
    for (Entity& c : g.cones)
      game::removeObject(c);
    g.cones.clear();
    return;
  }
  if (!g.cones.empty())
    return;
  // Across the road either side of the fire: a barricade with cones beside it. (The game takes a few frames to make
  // each one, so on the builder fiber.)
  const Vector3 mid = g.scene;
  const float heading = g.sceneHeading;
  const int gen = ++g_closure;
  fleet::inBackground([mid, heading, gen] {
    const float a = heading * 0.0174533f;
    struct Piece
    {
      const char *name, *other;
      float side, out;
    };
    static const Piece kPieces[] = {
        {"prop_am_trafficbarricade_01a", "prop_am_barrier_plastic_01a", 0.f, 0.f},
        {"prop_am_roadcone_01a", "prop_am_roadcone_02a", -1.7f, 0.f},
        {"prop_am_roadcone_01a", "prop_am_roadcone_02a", 1.7f, 0.f},
        {"prop_am_roadcone_01a", "prop_am_roadcone_02a", -3.0f, 1.5f},
        {"prop_am_roadcone_01a", "prop_am_roadcone_02a", 3.0f, 1.5f},
    };
    int made = 0;
    for (float end : {-16.f, 16.f})
      for (const Piece& p : kPieces)
      {
        uint64_t key = game::modelKey(p.name);
        if (!game::loadModel(key, 1500))
        {
          game::releaseModel(key);
          key = game::modelKey(p.other);
          if (!game::loadModel(key, 1500))
          {
            game::releaseModel(key);
            continue;
          }
        }
        const float along = end + (end < 0 ? -p.out : p.out);
        const Vector3 at = fleet::onGround(game::vec(mid.x - std::sin(a) * along + std::cos(a) * p.side,
                                                     mid.y + std::cos(a) * along + std::sin(a) * p.side, mid.z));
        Entity o;
        const bool ok = game::createObject(key, at, &o);
        game::releaseModel(key);
        if (gen != g_closure)
        {
          if (ok)
            game::removeObject(o);
          return;
        }
        if (!ok)
          continue;
        game::setHeading(o, heading);
        game::keep(o);
        g.cones.push_back(o);
        ++made;
      }
    core::log("fire: road closed with %d barrier(s) and cone(s)", made);
  });
}

void closeRoad()
{
  scene::stopTraffic(true, 45.f);
  g.roadShut = true;
  setCones(true);
}

void openRoad()
{
  scene::stopTraffic(false);
  setCones(false);
  radio::call("traffic's moving again.");
}

void moveBack(Call::Onlooker& o)
{
  o.back = true;
  const Vector3 here = game::pos(o.ped);
  float dx = here.x - g.scene.x, dy = here.y - g.scene.y;
  const float len = std::max(0.1f, std::sqrt(dx * dx + dy * dy));
  const Vector3 to = game::vec(g.scene.x + dx / len * 24.f, g.scene.y + dy / len * 24.f, here.z);
  game::ignoreWorld(o.ped, false);
  game::clearTasks(o.ped, false);
  if (!game::moveTo(o.ped, to, 1.f))
    game::wander(o.ped);
  static const char* const kSay[] = {"Alright, alright, I'm going.", "Sorry officer, just looking.",
                                     "Is it going to blow up?", "Okay, I'm moving!"};
  core::notify("Onlooker: \"%s\"", kSay[core::randInt(0, 3)]);
  // One of them saw who did it.
  if (game::exists(g.arsonist) && !game::dead(g.arsonist) &&
      std::none_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.ped == g.arsonist; }) &&
      (stillThere() == 0 || core::chance(0.5f)))
  {
    core::notify("Onlooker: \"That one over there started it! I saw them!\"");
    radio::call("I've got a witness, the suspect's still here.");
    g.suspects.push_back({g.arsonist});
    game::ignoreWorld(g.arsonist, false);
    if (contacts::known(g.arsonist))
      g.suspects.back().act = Act::Comply; // you already have them
    else
    {
      contacts::addSuspect(g.arsonist);
      act(g.suspects.back(), roll(def()));
    }
  }
}

// The job at a fire, each tick (the arsonist, if any, is an ordinary suspect of the call).
void fireJob(double now)
{
  (void)now;
  const Ped self = game::me();
  fire::ready(scene::trafficStopped() && stillThere() == 0);
  if (g.state != State::OnScene)
  {
    if (g.spawned && !fire::burning() && !fire::doused())
      finish("Burned out");
    return;
  }
  if (game::dist2d(game::pos(self), g.scene) > 900.f)
  {
    finish("Handled by another unit");
    return;
  }
  if (!fire::burning())
  {
    if (!fire::doused())
    {
      finish("Burned out");
      return;
    }
    if (!g.saidOut)
    {
      g.saidOut = true;
      core::notify("The fire is out. See to anything left, then reopen the road.");
    }
  }
  const bool open = !g.roadShut || !scene::trafficStopped();
  const bool caught = std::all_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.resolved; });
  if (fire::doused() && open && caught && !needsMedic())
  {
    finish("Fire out");
    return;
  }
  if (ui::isOpen() || game::inVehicle(self) || scene::offering())
    return;
  // One thing at a time on the Context button (a 10-99 before any of it).
  for (Call::Onlooker& o : g.onlookers)
    if (!o.back && game::exists(o.ped) && !game::dead(o.ped) && game::distTo(o.ped) < 4.f)
    {
      prompt::offer("Tell them to move back", [p = o.ped] {
        for (Call::Onlooker& one : g.onlookers)
          if (one.ped == p && !one.back)
            moveBack(one);
      });
      return;
    }
  const float d = game::dist2d(game::pos(self), g.scene);
  if (fire::burning() && !scene::trafficStopped() && d < 40.f)
    prompt::offer("Close the road", closeRoad);
  else if (fire::burning() && !fire::sent() && d < 60.f)
    prompt::offer("Call the fire department", fire::request);
  else if (!fire::burning() && g.roadShut && scene::trafficStopped() && !needsMedic() && d < 60.f)
    prompt::offer("Reopen the road", openRoad);
}

// The call is over, however it ended: the fire, the road and the people go back to normal.
void endFireScene()
{
  fire::extinguish();
  if (g.roadShut && scene::trafficStopped())
    scene::stopTraffic(false);
  setCones(false);
  std::vector<Ped> people;
  for (const Call::Onlooker& o : g.onlookers)
    people.push_back(o.ped);
  people.push_back(g.injured);
  if (std::none_of(g.suspects.begin(), g.suspects.end(), [](const Suspect& s) { return s.ped == g.arsonist; }))
    people.push_back(g.arsonist);
  for (const Ped& p : people)
  {
    if (!game::exists(p) || contacts::known(p) || handedOver(p))
      continue;
    if (backup::medicHas(p) || backup::medicWaiting(p) || backup::medicsWith(p) ||
        (p == g.injured && !game::dead(p) && backup::emsCount() > 0 &&
         ENTITY::GET_ENTITY_HEALTH(p) * 100 < ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE) * 75))
    {
      // A medic is with them, or the ambulance is on its way for them: they wait for it (the medics pass by anyone who's
      // walking off). No longer kept for the call: should no medic get to them, nobody else would let them go.
      if (!game::dead(p) && !game::ragdoll(p))
        game::standStill(p, 120000);
      game::release(p);
      continue;
    }
    game::ignoreWorld(p, false);
    if (!game::dead(p))
      game::wander(p);
    game::release(p);
  }
  if (game::exists(g.fireCar))
  {
    if (game::inSight(g.fireCar) || game::myVehicle() == g.fireCar)
      game::release(g.fireCar);
    else
      game::removeVehicle(g.fireCar);
  }
}

bool spawnActors()
{
  const Def& d = def();
  if (d.kind == Kind::Script)
  {
    g.spawned = true;
    game::blipRemove(g.sceneBlip);
    g.sceneBlip = game::blipAdd(g.scene, "blip_style_heat_vehicle", "blip_npc_target"); // till it has suspects
    const bool made = api::calloutApproach(d.script);
    if (g.state == State::None)
      return true; // the plugin ended the call itself
    core::log("callout scene (plugin %s): %s, %d suspect(s)", d.id.c_str(), made ? "made" : "not made",
              int(g.suspects.size()));
    return made;
  }
  if (d.kind == Kind::Fire)
    return spawnFire();
  const Vector3 node = g.scene;
  const float h = g.sceneHeading;
  auto onFoot = [&](float dx, float dy) {
    Vector3 spot;
    if (!fleet::footSpot(game::vec(node.x + dx, node.y + dy, node.z), &spot))
      spot = game::vec(node.x + dx, node.y + dy, node.z);
    return spawnKey(anyOf(g.pedModels), spot, core::randFloat(0.f, 360.f));
  };
  auto driver = [&](float along) {
    const float a = h * 0.0174533f;
    // Along the road (heading 0 north, anticlockwise): forward is (-sin, cos).
    const Vector3 at = game::vec(node.x - std::sin(a) * along, node.y + std::cos(a) * along, node.z + 0.5f);
    Vehicle car;
    const uint64_t cm = anyOf(g.carModels);
    if (!cm || !game::loadModel(cm, 4000))
      return Suspect{};
    game::createVehicle(cm, at, h, &car);
    game::releaseModel(cm);
    if (!game::exists(car))
      return Suspect{};
    Ped p = spawnKey(anyOf(g.pedModels), game::offset(car, -2.f, 0.f, 0.f), h);
    if (!game::exists(p))
    {
      game::removeVehicle(car);
      return Suspect{};
    }
    if (!g.parked) // (parkBoth stands them beside it)
      game::seatIn(p, car, -1);
    game::keep(car);
    Suspect made;
    made.ped = p, made.car = car;
    return made; // how they drive is the call's (startScene)
  };
  switch (d.kind)
  {
  case Kind::Single:
  {
    const int n = d.minSuspects ? core::randInt(d.minSuspects, d.maxSuspects) : 1;
    for (int i = 0; i < n; ++i)
      g.suspects.push_back({onFoot(float(i) * 1.6f, float(i % 2) * 1.1f)});
    break;
  }
  case Kind::Assault:
    g.suspects.push_back({onFoot(0.f, 0.f)});
    g.victim = onFoot(1.5f, 1.0f);
    break;
  case Kind::Group:
  {
    const int n = d.minSuspects ? std::max(2, core::randInt(d.minSuspects, d.maxSuspects)) : core::randInt(2, 3);
    for (int i = 0; i < n; ++i)
      g.suspects.push_back({onFoot(float(i) * 1.4f, float(i % 2) * 1.2f)});
    break;
  }
  case Kind::Driver:
    g.suspects.push_back(driver(0.f));
    break;
  case Kind::Racers:
    g.suspects.push_back(driver(12.f)); // the one in front leads, the other follows
    g.suspects.push_back(driver(0.f));
    break;
  case Kind::Script:
  case Kind::Fire:
    break; // made above
  case Kind::Officer:
  {
    g.suspects.push_back({onFoot(0.f, 0.f)});
    Vector3 spot = node;
    fleet::footSpot(game::vec(node.x + 2.f, node.y, node.z), &spot);
    g.victim = fleet::spawnPed({g.officerModel.empty() ? duty::officerModel() : g.officerModel, "s_m_x_vb_policeambient_00"},
                                spot, 0.f);
    if (game::exists(g.victim))
    {
      // Armed to defend themselves, but a poor shot: with a full loadout and the game's aim they killed the
      // suspect before you got there.
      game::armBasic(g.victim);
      game::setAccuracy(g.victim, 8);
      g.victimMade = true;
    }
    break;
  }
  }
  g.suspects.erase(std::remove_if(g.suspects.begin(), g.suspects.end(),
                                  [](const Suspect& s) { return !game::exists(s.ped); }),
                   g.suspects.end());
  if (g.parked && !(g.suspects.size() == 2 && parkBoth()))
  {
    g.parked = false;
    for (const Suspect& s : g.suspects)
      game::seatIn(s.ped, s.car, -1);
  }
  for (Suspect& s : g.suspects)
    if (game::inVehicle(s.ped))
      s.car = game::vehicleOf(s.ped); // made (and kept) for them: let go when the call ends
  // People on foot doing something until you arrive (made with no task, they stood frozen): a few together face
  // each other and talk, an armed one stands their ground, anyone else walks about.
  if (d.kind == Kind::Single)
    for (size_t i = 0; i < g.suspects.size(); ++i)
    {
      const Ped p = g.suspects[i].ped;
      if (g.suspects.size() > 1)
      {
        game::turnToFace(p, g.suspects[(i + 1) % g.suspects.size()].ped);
        game::standStill(p, 60000);
      }
      else if (d.armed >= 50)
        game::standStill(p, 60000);
      else
        game::wander(p);
    }
  if (d.kind == Kind::Assault && game::exists(g.victim) && !g.suspects.empty())
    game::turnToFace(g.victim, g.suspects[0].ped);
  g.spawned = true;
  g.spawnedAt = core::now();
  game::blipRemove(g.sceneBlip);
  if (g.suspects.empty())
    return false;
  // Someone who saw it, a little way off (well away from a gun), watching.
  const bool moving = drivers(d.kind) && !g.parked;
  if (!moving && cases::wantsWitness())
  {
    const Vector3 at = game::pos(g.suspects[0].ped);
    const float a = core::randFloat(0.f, 6.283f), r = d.armed >= 50 ? 24.f : 9.f;
    Vector3 spot;
    if (fleet::footSpot(game::vec(at.x + std::cos(a) * r, at.y + std::sin(a) * r, at.z), &spot) &&
        game::dist(spot, at) > 5.f && game::dist(spot, at) < 45.f && std::fabs(spot.z - at.z) < 4.f)
      g.witness = spawnKey(anyOf(g.pedModels), spot, core::randFloat(0.f, 360.f));
    if (game::exists(g.witness))
    {
      game::keep(g.witness);
      game::ignoreWorld(g.witness, true);
      game::turnToFace(g.witness, g.suspects[0].ped);
      game::standStill(g.witness, 60000);
    }
    else
      g.witness = Ped{};
  }
  prepare(g, d);
  profileSuspects();
  giveStory(moving);
  startScene();
  core::log("callout scene: %d people made at the scene", int(g.suspects.size()));
  return true;
}
}

void accept()
{
  if (g.state != State::Pending)
    return;
  g.state = State::EnRoute;
  g.acceptedAt = core::now();
  const Def& d = def();
  if (d.kind != Kind::Script && d.kind != Kind::Fire)
  {
    static const char* const kKinds[] = {"*single", "*assault", "*group", "*driver", "*racers", "officer"};
    const std::string id = d.caseId.empty() ? d.id : d.caseId;
    // Two drivers who got into it: mostly they've pulled over by the time you get there.
    g.parked = g.atScene && d.kind == Kind::Racers && id == "roadrage" && core::chance(0.75f);
    // (The stories of a break-in are about somebody's home: at a store or a bank it has one any call can have.)
    const bool business = id == "burglary" && !g.place.empty() && g.placeKind != PlaceKind::Home;
    cases::open(business ? "businessburglary" : id, kKinds[int(d.kind)], g.title);
    if (!g.atScene)
    {
      profileSuspects();
      giveStory(drivers(d.kind));
    }
  }
  if (searching())
    showArea();
  if (g.atScene && !searching())
    g.sceneBlip = game::blipAdd(g.scene, "blip_style_heat_vehicle", "blip_npc_target");
  else if (!g.atScene)
    startScene();
  if (!g.report.empty()) // (what and where is on the status bar, the code on the radio)
    core::notify("%s", g.report.c_str());
  g_waypointAt = focus();
  game::setWaypoint(g_waypointAt);
  g_waypoint = true;
  g_nextWaypoint = core::now() + 10.0;
  radio::call(d.code == 3 ? "show me en route, code three." : "show me en route.");
  radio::say(core::fmt("Copy %s, show you en route%s.", radio::callsignSpoken().c_str(), d.code == 3 ? ", code three" : ""));
  emit("lpdfr.callout.accepted", core::fmt("{\"id\":%s,\"title\":%s}", jsonText(d.id).c_str(), jsonText(g.title).c_str()));
  if (d.kind == Kind::Script)
    api::calloutEvent(d.script, api::CalloutStep::Accepted);
  ui::close();
}

void decline()
{
  if (g.state != State::Pending)
    return;
  radio::say("Copy, call reassigned.", true);
  releaseAll();
  scheduleNext(core::now());
}

void finish(const char* how)
{
  if (g.state == State::None || g_ending)
    return;
  // Everyone dealt with, or statements taken, when you call it: that's a call you handled.
  if (strcmp(how, "Code 4") == 0 && (g.state == State::OnScene || wrappingUp()))
  {
    for (const Suspect& s : g.suspects)
      if (s.outcome)
        how = s.outcome;
    if (strcmp(how, "Code 4") == 0 && cases::worked())
      how = "Report taken";
  }
  // A call nobody dealt with (another unit took it, nothing was found, its plugin was turned off) isn't one you handled:
  // no code four, not counted.
  const bool unhandled = strcmp(how, "Handled by another unit") == 0 || strcmp(how, "Nothing found") == 0 ||
                         strcmp(how, "Burned out") == 0 || strcmp(how, "Cancelled") == 0;
  const bool counted = (g.state == State::EnRoute || g.state == State::OnScene) && !unhandled;
  g_endHow = how;
  // One ending: the radio says that it's over, the debrief's card how it went. A notice only for what neither says.
  const bool card = counted && (g.state == State::OnScene || cases::worked()) && cases::active();
  const bool known = strcmp(how, "Code 4") == 0 || strcmp(how, "Fire out") == 0 || strcmp(how, "Nothing found") == 0;
  core::log("callout over (%s): %s%s", g.title.c_str(), how, card ? ", with a debrief" : "");
  if (!card && !known)
    core::notify("Callout over (%s): %s.", g.title.c_str(), how);
  if (counted)
  {
    radio::call("code four, I'm clear.");
    radio::say(core::fmt("Copy %s, code four, back in service.", radio::callsignSpoken().c_str()));
  }
  else if (unhandled)
    radio::say(core::fmt("%s, disregard, that call is closed.", radio::callsignSpoken().c_str()));
  if (counted && strcmp(how, "Code 4") != 0)
    duty::countCallout();
  if (card)
    cases::debrief();
  releaseAll();
  scheduleNext(core::now());
}

void released(const Ped& p)
{
  for (Suspect& s : g.suspects)
    if (s.ped == p && !s.resolved && (g.state == State::EnRoute || g.state == State::OnScene))
      resolve(s, "Subject released");
}

// You died, or the shift is over: the call is dropped, and without a word you're neither 10-6 nor 10-99 any more (you
// come back in service; both held every call for the rest of the shift). The next call is timed from now.
void clear()
{
  releaseAll();
  g_want = Wanted{};
  g_busy = g_1099 = g_owe108 = false;
  scheduleNext(core::now());
}

bool demandSurrender(const Ped& p)
{
  for (Suspect& s : g.suspects)
    if (s.ped == p && !s.resolved && s.act == Act::Fight)
    {
      const persona::Record r = persona::of(p);
      float pct = 0.6f - (r.armed ? 0.2f : 0.f) - (r.attitude == 2 ? 0.1f : 0.f);
      if (!core::chance(std::max(0.1f, pct)))
        return false;
      surrender(s);
      return true;
    }
  return false;
}

std::vector<Person> people()
{
  std::vector<Person> out;
  if (!(g.state == State::OnScene || (g.state == State::EnRoute && g.spawned)))
    return out;
  const bool officerCall = def().kind == Kind::Officer;
  for (const Suspect& s : g.suspects)
  {
    if (s.resolved || searching() || !game::exists(s.ped) || game::dead(s.ped) || contacts::inCustody(s.ped))
      continue;
    Person p{s.ped, "SUSPECT", contacts::known(s.ped) ? contacts::status(s.ped) : "Talk to them", ui::kAmber};
    if (s.act == Act::Fight)
      p.tag = "HOSTILE", p.sub = "Fighting", p.accent = ui::kRed;
    else if (pursuit::involves(s.ped))
      p.tag = "FLEEING", p.sub = "Stop them", p.accent = ui::kRed;
    out.push_back(p);
  }
  if (game::exists(g.victim) && !game::dead(g.victim) && !contacts::inCustody(g.victim))
    out.push_back({g.victim, officerCall ? "OFFICER" : "VICTIM",
                   contacts::known(g.victim)      ? contacts::status(g.victim)
                   : officerCall                  ? "Needs help"
                   : cases::spokenTo(g.victim)    ? "Statement taken"
                                                  : "Talk to them",
                   officerCall ? ui::kBlue : ui::kGreen});
  for (const Call::Onlooker& o : g.onlookers)
    if (!o.back && game::exists(o.ped) && !game::dead(o.ped))
      out.push_back({o.ped, "ONLOOKER", "Move them back", ui::kGreen});
  if (game::exists(g.injured) && !g.injuredSeen)
    out.push_back({g.injured, "INJURED", "Call a medic", ui::kRed});
  if (game::exists(g.witness) && !game::dead(g.witness) && !contacts::inCustody(g.witness))
    out.push_back({g.witness, "WITNESS",
                   contacts::known(g.witness)     ? contacts::status(g.witness)
                   : cases::spokenTo(g.witness)   ? "Statement taken"
                                                  : "Talk to them",
                   ui::kGreen});
  return out;
}

int suspectsLeft()
{
  int n = 0;
  if (active())
    for (const Suspect& s : g.suspects)
      n += !s.resolved && game::exists(s.ped) && !game::dead(s.ped) && !contacts::inCustody(s.ped) ? 1 : 0;
  return n;
}

bool codeFour()
{
  // A plugin's call without a suspect of its own ends when the plugin says so, a fire when it's out and nobody lies hurt.
  if (!(g.state == State::OnScene || wrappingUp()) || suspectsLeft() > 0 || (scripted() && g.suspects.empty()) ||
      (def().kind == Kind::Fire && (fire::burning() || needsMedic())))
    return false;
  core::log("callout: you called code four");
  finish("Code 4");
  return true;
}

std::vector<Ped> hostiles()
{
  std::vector<Ped> out;
  if (!active())
    return out;
  for (const Suspect& s : g.suspects)
    if (!s.resolved && s.act == Act::Fight && game::exists(s.ped) && !game::dead(s.ped) &&
        !contacts::inCustody(s.ped) && !contacts::isStopped(s.ped))
      out.push_back(s.ped);
  return out;
}

void setBusy(bool busy)
{
  if (g_busy == busy)
    return;
  g_busy = busy;
  if (busy)
  {
    core::notify("10-6: you're busy. Dispatch holds your calls until you go 10-8.");
    radio::call("show me ten six.");
    radio::say(core::fmt("Copy %s, ten six.", radio::callsignSpoken().c_str()));
  }
  else
  {
    radio::call("show me ten eight.");
    radio::say(core::fmt("Copy %s, ten eight, back in service.", radio::callsignSpoken().c_str()), true);
    scheduleNext(core::now());
  }
}

bool busy()
{
  return g_busy;
}

void set1099()
{
  if (g_1099)
    return;
  g_1099 = true;
  g_owe108 = true;
  core::log("status: 10-99");
}

bool in1099()
{
  return g_1099;
}

// Free for something new: 10-8, nothing on your hands for a minute (calls and crimes on patrol both wait for this).
bool available()
{
  return duty::on() && !g_busy && !g_1099 && !engaged() && !affairs::hearing() && !affairs::relieved() && core::now() - g_clearAt >= 60.0;
}

// Back 10-8 after a 10-99 (yours to say: the shooting may not be over when the shooter is down).
void clear1099()
{
  if (!g_1099)
    return;
  g_1099 = false;
  g_clearAt = core::now() - 60.0; // you said you're clear: no minute's wait on top
  g_owe108 = false;
  radio::call("ten eight, scene is code four.");
  radio::say(core::fmt("Copy %s, ten eight, back in service.", radio::callsignSpoken().c_str()), true);
}

void requestCall(const std::string& id);

void callRows(ui::Items& items);

double g_rowsAt = -100; // the call ended on the MDT, which stays open: other rows under your thumb

void addRows(ui::Items& items)
{
  // 10-99 or 10-6: back in service is what you'd come for. Otherwise the calls are first and 10-6 is the last row: a
  // press too many never puts you on it.
  if (!g_1099 && !g_busy)
  {
    callRows(items);
    items.push_back(ui::section("Status"));
    items.push_back(ui::action("10-6: busy, hold my calls", "Dispatch sends you no callouts until you go 10-8.", [] {
      if (core::now() - g_rowsAt > 1.0) // (else it's a second press on "Code 4")
        setBusy(true);
    }));
    return;
  }
  items.push_back(ui::section("Status"));
  if (g_1099)
    items.push_back(ui::colored(ui::action("10-8: back in service", "You're 10-99. Once the scene is safe, tell dispatch "
                                                                   "you're back in service.",
                                           [] { clear1099(); }),
                                ui::kGreen));
  else
    items.push_back(ui::colored(ui::action("10-8: back in service", "You're 10-6. Tell dispatch you're available for calls again.",
                                           [] { setBusy(false); }),
                                ui::kGreen));
  items.back().now = g_1099 ? ui::worth::kSafeAgain : ui::worth::kFreeAgain;
  callRows(items);
}

// The call waiting for you, the one you're on, or how to get one.
void callRows(ui::Items& items)
{
  if (g.state == State::Pending)
  {
    items.push_back(ui::section("Dispatch"));
    items.push_back(ui::colored(ui::action(core::fmt("Respond: %s", g.title.c_str()), g.details, [] {
                                  accept();
                                }),
                                ui::kAmber));
    items.back().now = ui::worth::kAnswer;
    items.push_back(ui::action("Decline the call", "Let another unit take it.", [] {
      radio::call("I can't take that one, send another unit.");
      decline();
    }));
    items.back().now = ui::worth::kDecline;
    return;
  }
  if (active())
  {
    items.push_back(ui::section("Current call"));
    items.push_back(ui::info(
        g.title,
        [] {
          return core::fmt("%s  %s",
                           wrappingUp()                 ? "case still open"
                           : g.state == State::OnScene ? "on scene"
                                                       : "en route",
                           core::distance(focusDistance()).c_str());
        },
        g.details));
    cases::addRows(items);
    if (g.state == State::OnScene && def().kind == Kind::Fire)
    {
      if (scene::trafficStopped())
        items.push_back(ui::action("Reopen the road", "Let the traffic through again.", [] {
          if (!mdt::up())
            ui::close();
          openRoad();
        }));
      else
      {
        items.push_back(ui::action("Close the road here", "Hold the traffic around where you stand.", [] {
          if (!mdt::up())
            ui::close();
          closeRoad();
        }));
        items.back().now = ui::worth::kLook;
      }
    }
    items.push_back(ui::action("Code 4: end the call", "End this callout now.", [] {
      if (!mdt::up())
        ui::close(); // (the rows change under your thumb)
      else
        g_rowsAt = core::now();
      finish("Code 4");
    }));
    items.back().now = ui::worth::kEndCall;
    return;
  }
  // (As many rows as for a call that waits: after "Decline" you're on the list of calls.)
  items.push_back(ui::section("Dispatch"));
  items.push_back(ui::action("Request a callout", "Ask dispatch for a call close to you.", [] {
    radio::call("I'm available. Got anything for me?", [] { request(); });
  }));
  items.back().now = ui::worth::kRequest;
  items.push_back(ui::link("Choose a callout...", "Pick the call you want and dispatch sends it to you.", [] {
    ui::push({"Choose a callout", [](ui::Items& list) {
                // Every call that can be given (callouts.ini, packs and the built-in ones), A to Z.
                std::vector<std::pair<std::string, int>> calls;
                for (int i = 0; i < int(g_defs.size()); ++i)
                  if (usable(g_defs[size_t(i)]))
                  {
                    const std::string& t = g_defs[size_t(i)].title;
                    calls.push_back({trim(t.substr(0, t.find('|'))), i});
                  }
                std::sort(calls.begin(), calls.end());
                list.push_back(ui::section(core::fmt("%d calls", int(calls.size()))));
                for (const auto& c : calls)
                {
                  const Def& d = g_defs[size_t(c.second)];
                  const std::string details = trim(d.details.substr(0, d.details.find('|')));
                  const std::string id = d.id;
                  list.push_back(ui::action(c.first + (d.code == 3 ? "  (Code 3)" : ""),
                                            details.empty() ? "Dispatch sends you this call." : details, [id] {
                                              requestCall(id);
                                            }));
                }
              }});
  }));
}

void requestCall(const std::string& id)
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g.state != State::None)
    return core::notify("You already have a call. End it first (Code 4).");
  const int at = indexOf(id);
  if (at < 0)
    return core::notify("That call is no longer in the list.");
  g_noSpot.clear();
  g_want = Wanted{};
  if (!offerIndex(at))
  {
    core::log("callout: %s can't be set up here (%s)", id.c_str(), g_noSpot.c_str());
    if (holdReason(false))
      return core::notify("Dispatch: no place for that call around here. Try again, or somewhere busier.");
    g_want.id = id;
    g_want.since = core::now();
    g_want.next = g_want.since + waitrules::kTryAgain;
    core::notify("Dispatch is looking for one near you.");
  }
  ui::close();
}

int status(std::string* title, float* distance, std::string* where, bool* code3)
{
  if (g.state == State::None || !(g.state == State::Pending || active()))
    return 0;
  *title = g.title;
  *distance = focusDistance();
  *where = radio::district(focus());
  *code3 = def().code == 3;
  return g.state == State::Pending ? 1 : g.state == State::OnScene ? 3 : 2;
}

// What to do now, for the line under the status bar: the next job at a fire, or who you're looking for. "" when there's
// nothing to say that the bar itself doesn't (it has the title, the code and how far).
std::string hudLine(uint32_t* color)
{
  *color = ui::kAmber;
  if (g.state == State::OnScene && def().kind == Kind::Fire)
    return fireObjective();
  if (active() && searching() && !g.look.empty())
    return core::fmt("Look for: %s", g.look.c_str());
  return std::string();
}
}
