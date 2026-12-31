#pragma once

#include "game.h"
#include "ui.h"
#include "careerrules.h"
#include "chargelist.h"
#include "sobrietyrules.h"

namespace persona
{
struct Record
{
  std::string first, last;
  int age = 0, day = 1, month = 1, year = 1990;
  std::string license;
  std::string warrant;
  std::vector<std::string> pockets;
  bool contraband = false;
  bool armed = false;
  float bac = 0.f;       // blood alcohol
  int priorArrests = 0;
  int attitude = 0;      // 0 calm, 1 nervous, 2 hostile
  int trait = 0;         // how they talk: a Trait
  int nerve = 50;        // 0..99: low folds or bolts under pressure, high holds their ground
};
enum Trait
{
  kPlain,
  kPolite,    // "officer", "sir", thanks a lot
  kTalkative, // says more than you asked
  kCurt,      // as few words as possible
  kSarcastic,
  kJittery,   // stammers, starts over
  kTraitCount
};
Record of(const Ped& p);
// "Unknown male" / "Unknown female" until you know who they are, then their name.
std::string name(const Ped& p);
// Their name whether you know it or not (records, dispatch replies, booking).
std::string realName(const Ped& p);
bool identified(const Ped& p);
void identify(const Ped& p);
std::string randomWarrant();

// Callouts set up who a person is: a wanted person, a drunk, an armed suspect.
struct Override
{
  std::string warrant;
  bool noWarrant = false; // clears a warrant they'd otherwise have (plugins)
  float bac = -1.f;
  int armed = -1;
  int attitude = -1;
  std::string first, last; // their name (plugins); empty: their own
  std::string license;     // "Valid", "Suspended", "Expired", "None"; empty: their own
  // Someone on file coming back (criminals.cpp): -1 keeps their own.
  int age = -1, day = -1, month = -1, priors = -1, trait = -1, nerve = -1;
  int contraband = -1; // 1: holding something (a corner deal)
};
void setOverride(const Ped& p, const Override& o);

struct VehicleRecord
{
  std::string owner;
  bool ownerIsDriver = false;
  std::string registration, insurance;
  bool stolen = false;
  std::string ownerWanted; // what the owner is wanted for, when the state's files tie the warrant to the car ("" nothing)
  std::vector<std::string> trunk;
  bool contraband = false;
};
VehicleRecord vehicle(const Vehicle& v, const Ped& driver);
// Its plate was run or read with this driver at the wheel (or nobody): what came back stays so, whoever drives it later.
void vehicleRead(const Vehicle& v, const Ped& driver);
struct VehicleOverride
{
  bool stolen = false, contraband = false;
};
void setVehicleOverride(const Vehicle& v, const VehicleOverride& o);

// What happened while you dealt with someone: becomes their charges.
struct Conduct
{
  bool fled = false, fledVehicle = false, fought = false, attacked = false, dui = false;
  bool contrabandFound = false, weaponFound = false, stolenVehicle = false, licenseIssue = false;
  std::vector<std::string> extra;
  std::vector<std::string> added; // by you, from the menu (chargelist.h)
  // What there is to back a charge up, besides what's above (looked at in career mode).
  std::vector<std::string> found; // what you found on them or in their car
  std::string call;               // what the call they were part of was about, as a charge
  bool driver = false, hurtSomeone = false, killedSomeone = false, hurtOfficer = false;
  // The field sobriety test, and what came of it. (On file as a DUI when they were driving and failed it, unless the
  // breathalyzer said otherwise.)
  sobrietyrules::Result fieldTest = sobrietyrules::Result::None;
  bool failedDriving = false, breathUnder = false;
  bool filmed = false; // a body camera was recording when they were arrested (yours, or the officer's who did it)
  bool drunkDriving() const { return dui || (failedDriving && !breathUnder); }
};
Conduct& conduct(const Ped& p);
// What happened put on file, without what you added (empty: nothing).
std::vector<std::string> filed(const Ped& p);
// In career mode, what backs up each of charges(p), in that order. Empty with it off: a judge takes your word.
std::vector<chargelist::Proof> proof(const Ped& p);
// What there is against them (chargelist::Fact), going by these charges on file and what you found and saw.
unsigned against(const Ped& p, const std::vector<std::string>& onFile);
// What they'd be booked for: what happened, then what you added ("No charges on file..." when there's nothing).
std::vector<std::string> charges(const Ped& p);
bool charged(const Ped& p); // there's something on file
void forget(const Ped& p);
void clearAll();


}

namespace questions
{
struct Question
{
  std::string text, answer;
  std::vector<std::string> alts; // the other stories they could have told (a liar may switch to one)
  int topic = -1;                // a question about the call (see callouts::questioned), -1 not
  int fact = -1;                 // part of the call's story (see cases::heard), -1 not
  bool asked = false;            // you've had their answer to this one already (the menu shows it greyed)
};
// What you can ask this person now: a traffic stop (car given), a stop on foot, someone in custody, plus
// questions about the call they're part of. Answers follow their record, car, conduct and mood.
std::vector<Question> forPed(const Ped& p, bool stopped, bool custody, const Vehicle& car);
// The answer as they say it this time: in their own way of talking (polite, curt, sarcastic, jittery,
// chatty), slurred when drunk, impatient or "like I said" when asked again, and a nervous liar may change
// their story (*changed is set then).
std::string deliver(const Ped& p, const Question& q, bool* changed);
}

// The investigation behind a call (cases.cpp): what really happened, who tells the truth, what there is to find.
namespace cases
{
enum class Deal
{
  None,
  LetGo,
  Cited,
  Arrested,
  Gone, // got away
  Dead
};
// A call is accepted: its story is picked (KIND's own when CALL has none). setCast: its people have been made.
void open(const std::string& call, const std::string& kind, const std::string& title);
bool wantsWitness();
void setCast(const std::vector<Ped>& suspects, const Ped& victim, const Ped& witness, bool moving, Vector3 scene);
void enRoute(double sinceAccepted); // dispatch has more for you on the way
void arrived();
void tick(double now);
bool active();
bool part(const Ped& p); // anyone in it: suspects, victim, witness
Ped witness();
bool spokenTo(const Ped& p);
std::vector<questions::Question> questionsFor(const Ped& p);
// They answered (Question::fact): what you note, and what it changes.
std::vector<std::string> heard(const Ped& p, int fact);
bool canLook(const Ped& p);
void look(const Ped& p);
void searchScene();
void callBack();
void openNotes();
void addRows(ui::Items& items);
// What they'd be charged with for their part in it ("" nothing).
std::string charge(const Ped& p);
// You have enough on them: 0 no, 1 for a ticket, 2 for an arrest, and why.
int grounds(const Ped& p, std::string* why);
void dealt(const Ped& p, Deal d);
void left(const Ped& p); // they've gone: nobody to talk to any more
// The suspects are dealt with, but there's someone to question or a scene to look over, and you haven't left (caserules.h).
bool unfinished(double now);
bool wayBack(Vector3* at); // there's more to do at the scene: where that is
std::string nextStep();    // the first thing still open, in a few words for the status bar ("look over the scene"), or ""
bool worked(); // you've taken a statement
void debrief();
void clear();
}

namespace duty
{
void load();
void save();
bool on();
void set(bool on);
void tick(double now);
void shutdown();
// Pick a uniform (at a locker room).
void clockIn();
// Go on duty where you stand, in the uniform of the department with jurisdiction here.
// stayHere: dress and start where you stand instead of being taken to the station first.
void clockInHere(const std::string& chosenModel = "", bool stayHere = false);
// The go-on-duty page: uniform and car for this jurisdiction, then start.
void openClockIn();
void clockOut();
// ---- For the start-of-shift screen (shiftscreen.cpp) ----
std::vector<std::string> agencyNames();          // every agency, in full
std::string codeOf(const std::string& dept);     // its officers' model code
std::string keyFor(const std::string& dept);     // its key for its cars, and in lpdfr.ini
std::string startAgency();                       // who you last worked for, else your own department (career mode); else whoever polices here
void chooseAgency(const std::string& dept);      // the one you're about to work for ("": none)
std::string startStation(bool* own);             // where its shifts start, and whether that's its own
int undercoverPick();                            // the undercover car you drive (-1 none, or it's locked)
int undercoverPaint();
void pickUndercover(int i, int paint);
bool travel();                                   // to that station (waits)
// On duty where you stand, in what you wear, at the wheel of CAR: it comes along when it's far away. None, or no room for it
// there: one like it (MODEL) is parked near you.
void startShift(const std::string& dept, const Vehicle& car, uint64_t model);
// The department whose jurisdiction you are in (nearest station), and the one you are on duty for.
std::string jurisdiction();
std::string department();
// "Capri PD" for "Capri Police Department" (menus and the HUD).
std::string shortName(const std::string& name);
int gender(); // 0 male, 1 female, 2 random
// A patrol officer of the department you work for (or whose jurisdiction you're in).
std::string officerModel();
// The game's police officer models; a department's uniforms (label, model); the models to use for a
// street officer of a department, best first (falls back to Vice Beach patrol).
const std::vector<std::string>& policeModels();
std::vector<std::pair<std::string, std::string>> uniformsOf(const std::string& code);
std::vector<std::string> streetOfficers(const std::string& code, bool female);
// The model code ("ha", "vb", "lc"...) of the department you work for, and of the area you are in.
std::string departmentCode();
std::string jurisdictionCode();
// The department as a key for its cars ("Vice_Beach_PD"): the one you work for / whose area you're in.
std::string departmentKey();
std::string jurisdictionKey();
// Every department: (name for menus, key for its cars).
std::vector<std::pair<std::string, std::string>> departmentList();
void setGender(int g);
bool atStation();
// Close enough to the nearest station to book suspects (booking_range in lpdfr.ini, default 80 m).
bool canBook();
// Where you book suspects at the nearest station that takes them (FALSE: none).
bool bookingPoint(Vector3* at, std::string* name);
std::string stationName();
std::string stationDistance();
std::string shiftTime();
void addStationHere();
// A new patrol car at the curb beside you (the department's car as now chosen).
void newPatrolCar();
// The same when you've lost yours: parked as soon as there's room for it, and you're told when.
void askNewCar();
// The patrol car parked for you this shift (none: an empty handle).
Vehicle patrolCar();
// Which undercover car you drive instead of a marked one, and its colour; one still locked in career mode is grey. On
// duty the one you pick is parked beside you.
void openUndercover();
// The undercover car picked ("Stanier, black"), "Off" with none (or one that's locked).
std::string undercoverChoice();
// You're in an undercover car with its lights off: nobody on the street can tell you're the police.
bool lowProfile();
// After the respawn: weapons again, the scene you left is cleared, dispatch says so.
void onRespawned();
// The game changed the character you play in the middle of a shift (not LPDFR): the scene is cleared, duty gear again.
void onCharacterSwitched();
int stationCount();
void blipTest();

struct Stats
{
  int arrests = 0, citations = 0, callouts = 0, shifts = 0, stops = 0, pursuits = 0, warnings = 0;
};
Stats& career();
Stats& shift();
void countArrest();
void countCitation();
void countCallout();
void countStop();
void countPursuit();
void countWarning();

extern bool autoCallouts;
extern bool givePatrolCar; // a patrol car of your own when the shift starts
extern int calloutMinutes;
extern bool showPrompts;
extern bool neverWantedOnDuty;
extern bool autoStart;
}

namespace contacts
{
enum class Role
{
  Stopped,
  Custody,
  Suspect
};
bool known(const Ped& p);
bool inCustody(const Ped& p);
bool isSuspect(const Ped& p);
bool isStopped(const Ped& p);
bool gaveUp(const Ped& p); // stopped on foot, their hands up and nothing in them, or on their knees
// Someone giving up with a gun, a knife or anything else in hand drops it (and says so). TRUE when they had something.
bool disarm(const Ped& p);
// The car you have pulled over (or are pulling over) and who is at the wheel.
bool trafficStop(Vehicle* car, Ped* driver, bool* pulling);
void addSuspect(const Ped& p);
void dropSuspect(const Ped& p);
// The car they came in, while they're standing beside it: theirs to run, search and tow, and to go back to.
void setCar(const Ped& p, const Vehicle& v);
// No longer stopped or held: forgotten by contacts without a word (a callout twist takes over).
void letGo(const Ped& p);
// Stops a person on foot or pulls over a driver. A driver with something to hide may run instead.
// parked: they've already stopped (gave up in a chase): no pull-over, no "show you on a traffic stop".
void stop(const Ped& p, bool mayFlee = true, bool parked = false);
void release(const Ped& p, bool cited);
// byOfficer: a backup officer made the arrest (no arrest move for you, the officer has done it).
// bringing: that officer walks them back to you from where they caught them.
void arrest(const Ped& p, bool byOfficer = false, bool bringing = false, const char* who = "A backup officer");
// Hands someone over without booking them at the station (transport unit took them).
void handOver(const Ped& p);
// Leave this person's current task alone for a while (hands up after a surrender).
void hold(const Ped& p, double seconds);
int custodyCount();
// Those who gave up on foot, aren't cuffed yet and are more than FROM m away from you.
std::vector<Ped> gaveUpAway(float from);
// A suspect who gave up in a car after a chase: a high-risk stop (not a traffic stop).
bool highRisk(const Ped& p);
// ---- Code 5 stops (codefive.cpp asks, and has an officer give the orders) ----
// The nearest car you've stopped with its driver still at the wheel, and what has been heard about them by now: what came
// back for the plate, and for their name.
struct CarStop
{
  Ped driver;
  Vehicle car;
  bool parked = false, plate = false, name = false;
  bool fled = false, said = false, off = false; // gave up after a chase; you called a Code 5, or called it off
};
bool carStop(CarStop* out);
void codeFive(const Ped& driver, bool on);
bool shutOff(const Ped& driver); // engine off, an officer said. FALSE: they won't (they may be about to drive off)
enum class Answer
{
  No,    // not somebody to tell that
  Comes, // out with their hands up, and backwards to the officer
  Stalls,
  Plans // they've made up their mind to do something else (runrules.h)
};
Answer calledOut(const Ped& p, const Vehicle& car, const Ped& by); // out of that car, an officer told them
enum class At
{
  Gone, // let go, running, dead
  InCar,
  Out,    // out of it, not (yet) doing as they're told
  Coming, // hands up, on the way to the officer
  Here,   // there, hands up
  Yours,  // you've taken over
  Custody
};
At calledTo(const Ped& p);
void nameRun(const Ped& p); // an officer had their name run: it's on file
bool nameKnown(const Ped& p);
void standEasy(const Ped& p); // hands down: an ordinary stop from here
// Somebody you've stopped is about to run or swing, and it shows (to your partner).
bool aboutToRun(const Ped& p);
// TRUE once the plate of the car this person was stopped in has been run.
bool plateRun(const Ped& p);
// The person you stopped in this car (none: an empty handle).
Ped ownerOf(const Vehicle& v);
// People you stopped (on foot or in a car) and haven't released, close by; *traffic: one of them is a traffic stop.
int stoppedCount(bool* traffic = nullptr);
std::vector<Ped> custody();
// Everyone you've stopped or arrested.
std::vector<Ped> withYou();
// The plate a car has, and running it, or someone whose name you know, on the MDT: no radio, straight on file.
std::string plateOf(const Vehicle& v);
void runPlateOnScreen(const Vehicle& v);
void runOnScreen(const Ped& p);
// Those in custody who are not in your vehicle.
std::vector<Ped> custodyOnFoot();
// Those sitting in your vehicle.
std::vector<Ped> custodyInCar();
// Those nobody has in hand: waiting on foot (you neither hold them by the arm nor told them to follow), or sitting in the
// car you got out of.
std::vector<Ped> leftBehind();
void waitHere(const Ped& p); // a prisoner stands and waits, without a word
void bookAll();
Ped interactionTarget();
// On foot beside the car of someone you stopped or arrested (and out of it): that person (car set), else none.
Ped vehicleToSearch(Vehicle* car);
// Searches that car (its trunk and inside), whether its driver is stopped, cuffed or in your car.
void searchVehicleHere();
// The driver of a car you pulled over, if one is close.
Ped stoppedDriverNear(float radius);
Vehicle carOfStop(const Ped& p); // the car this person was pulled over in
Vehicle lastVehicle();
void openFor(const Ped& p);
// Up to three commands for this person right now (hold LT on them): Stop / Hands up / ID, Cuff / Pat down,
// Drag / Uncuff / Put in vehicle...
struct ContextAction
{
  std::string label;
  std::function<void()> run;
};
std::vector<ContextAction> contextActions(const Ped& p);
// Someone running from you, with your weapon on them: the Context button orders them to give up (they have no panel).
void offerSurrender(const Ped& p);
// What an officer would do next with this person, from what you know so far (up to three, best first),
// each with why: "Arrest: active warrant", "Run the plate", "Breathalyzer (smells of alcohol)"...
struct Suggestion
{
  ContextAction action;
  std::string why;
};
std::vector<Suggestion> suggestions(const Ped& p);
// "Stopped", "In custody (dragging)"...
std::string status(const Ped& p);
// Voice commands: who you're talking to (the person you face, or the driver you stopped, within 12 m), the
// questions you can ask them, asking one, and running a command of their page by its label (the first of
// `labels` that the page has now). FALSE when it can't be done now.
Ped voiceTarget();
std::vector<std::string> voiceQuestions(const Ped& p);
bool voiceAsk(const Ped& p, const std::string& text);
bool voiceAction(const Ped& p, const std::vector<std::string>& labels);
double lastTalk(); // when you last asked or told somebody something, or they answered (core::now(); -1e9 never)
// The driver you've stopped who hears you over your police car's loudspeaker (you're in it or beside it, they're within
// 80 m, still at the wheel); none: an empty handle. moving: on the way to where you sent them.
Ped loudspeakerTarget(bool* moving = nullptr);
// Tell them to go somewhere safer (a side street or a lot a little way on), or just a bit further up the road.
void moveAlong(const Ped& p, bool safer);
void stopThere(const Ped& p); // on the way: that'll do, stop
// Copy my car: the driver does what your patrol car does, until you tell them it's enough (copyCar again, stopThere).
void copyCar(const Ped& p);
bool copying(Ped* who = nullptr);
void tick(double now);
void clearAll();
}

namespace callouts
{
bool marked(const Ped& p); // a suspect of your call with a marker on the map
void load();
// 10-6 (busy: dispatch holds your calls) and 10-8 (back in service).
void setBusy(bool busy);
bool busy();
// 10-99 (shots fired): set by the scene, cleared only by you going 10-8 from the radio page.
void set1099();
bool in1099();
void clear1099();
// Free for something new: 10-8 and nothing on your hands for a minute (calls and crimes on patrol wait for it).
bool available();
void tick(double now);
bool pending();
bool active();
void request();
// Dispatch sends you this call (its callouts.ini id), when you are free and it can be set up here.
void requestCall(const std::string& id);
void accept();
void decline();
void finish(const char* how);
void released(const Ped& p);
void clear();
std::vector<Ped> hostiles();
// You asked a suspect of the call something about the call (topic: 0 what happened, 1 what they carry, 2 who else
// is involved, 3 whether they'll cooperate): what they do next may change. A follow-up line to show, or "".
std::string questioned(const Ped& p, int topic);
// The people of the call you're on (suspects, the victim or the officer who called it), for their name plates:
// a tag (SUSPECT, VICTIM...), what to do (talk to them...) and a colour.
struct Person
{
  Ped ped;
  std::string tag, sub;
  uint32_t accent;
};
std::vector<Person> people();
int suspectsLeft(); // suspects of the call you're on who aren't dealt with yet
// You order a fighting suspect to give up at gunpoint. TRUE when they do.
bool demandSurrender(const Ped& p);
void addRows(ui::Items& items);
std::string hudLine(uint32_t* color);
bool wrappingUp(); // the suspects are dealt with, the case is still open
double offeredFor(); // how long the call that's waiting has been up (0: none is)
// You said "code four": the call you're on ends when nobody on it is left to deal with. TRUE when it did.
bool codeFour();
// The call for the status bar: 0 none, 1 waiting for you, 2 en route, 3 on scene; its title, how far, where, Code 3.
int status(std::string* title, float* distance, std::string* where, bool* code3);
int definitionCount();
// The call this person is a suspect in ("assault", "dui", ... the callouts.ini section), or "".
std::string reasonFor(const Ped& p);
// The charge for what a call was about ("Burglary"), "" for calls that aren't a crime.
std::string chargeFor(const std::string& id);
// The named place of the call ("the scene" on a street), whether it's an officer who's in trouble, and whether its
// drivers have pulled over and got out before you get there.
std::string placeName();
bool officerCall();
bool parkedScene();

// ---- For other mods and plugins (api.cpp) ----
// Calls in the callouts.ini format: how many were added.
int registerIni(const std::string& ini, const std::string& source);
// A plugin's own call: api.cpp runs its callbacks, `script` is its index there.
bool addScripted(const std::string& id, const std::string& title, const std::string& details,
                 const std::string& onScene, int code, int weight, int script, const std::string& source);
void removeById(const std::string& id);
// Offers that call now: nullptr when offered, else why not.
const char* offerById(const std::string& id);
// Someone made for the call in progress is one of its suspects.
bool addSuspect(const Ped& p);
struct Info
{
  std::string id, title, details;
  int state = 0; // 1 offered, 2 en route, 3 on scene
  int code = 2;
  Vector3 scene{};
  float heading = 0.f;
  int suspects = 0, left = 0;
};
bool info(Info* out);
// How far away calls happen: 0 near, 1 medium (default), 2 far.
extern int distance;
}

namespace pursuit
{
// Starts (or joins) a pursuit of this person, in a vehicle or on foot.
void start(const Ped& suspect, const char* reason, bool autoUnits = true); // autoUnits FALSE: you call for more
bool active();
bool involves(const Ped& p);
// Someone this pursuit lost: callouts end with "escaped".
bool lost(const Ped& p);
void requestUnits();
// You order a runner to give up at gunpoint. TRUE when they do.
bool demandSurrender(const Ped& p);
// Brought down (a K9 caught them): they give up now.
bool forceSurrender(const Ped& p);
// A dog has them on the ground (dogs.cpp): they give up there. FALSE: they weren't running from you any more.
bool broughtDown(const Ped& by, const Ped& p);
// OFFICER (you, too) brings a runner down, who gives up there and is cuffed on the ground (arrestscene.cpp). FALSE: not
// from here. Ends in contacts::arrest, which is for the caller to see to.
bool tackle(const Ped& officer, const Ped& p);
int unitCount();
std::vector<Ped> runnersOnFoot();
// Every suspect still running, in a car or on foot.
std::vector<Ped> runnersAll();
// Those on foot that you or one of your units can see: they get a marker over their head, as a call's suspects do.
std::vector<Ped> seenOnFoot();
std::vector<Ped> fighters();
void tick(double now);
void end(const char* how);
void clear();
void addRows(ui::Items& items);
// For the status bar: "Foot chase" / "Vehicle pursuit · 85 km/h" / "Air search", and how it's going
// ("Suspect in sight, 39 m ahead · 2 units with you"). FALSE when there's no chase.
bool status(std::string* title, std::string* detail);
std::string hudLine(uint32_t* color);
// The air unit's search for this runner: TRUE while it's looking and hasn't spotted them, with where they were
// last seen and how long it's been looking there.
bool airSearchFor(const Ped& runner, Vector3* lastSeen, double* searchingFor);
// TRUE while the air unit is looking for whoever drives this car and nobody knows where they are.
bool hidden(const Vehicle& v);
// The air unit called out where a suspect is: marked on your map, with a route there when you're not close.
void airCalledOut(Vector3 at);
// The map's waypoint is the chase's now: it leads to a suspect only one of your units sees. ROUTES counts those set, so
// whoever had one of their own on the map can tell it's gone.
bool routed();
int routes();
}

// Something to do or answer right now on the Context button ("Close the road"), asked every frame it stands: a hint at
// the bottom, or the first row of the LT command panel while that is up (A is the panel's then, and never reached it).
namespace prompt
{
bool offer(const std::string& text, const std::function<void()>& act); // TRUE when it was just done
std::vector<contacts::ContextAction> take();                           // this frame's, for the panel
}

// Fire calls and the fire department (fire.cpp).
namespace fire
{
void tick(double now);
void clear();
// A fire call's fire (callouts.cpp): lit at AT (CAR: the car that is burning, if one).
void ignite(Vector3 at, const Vehicle& car);
void extinguish();
bool burning();
bool doused();         // the crew put the call's fire out
bool sent();           // a truck is on its way, at work or leaving
void ready(bool yes);  // the crew wait at the scene until then
void request();        // you call them over the radio
void addRows(ui::Items& items);
std::string hudLine();
}

// The coroner's van collects someone EMS couldn't revive (coroner.cpp).
namespace coroner
{
bool enabled(); // lpdfr.ini coroner
void request(const Ped& body);
void tick(double now);
void clear();
void reload();
std::string hudLine();
}

namespace transport
{
void request();
void call(); // the same, asked for over the radio first
bool busy();
void book(const Ped& p, const char* how); // booked without riding in its car
bool escort(const Vehicle& ambulance, const std::vector<Ped>& patients); // follow this ambulance to hospital
// TRUE for someone the transport unit has taken over (contacts leaves them alone).
bool carrying(const Ped& p);
bool loading(const Ped& p); // ...and is walking to its car this moment, or getting in
bool allTaken();            // every one of your prisoners is in, or waits for, a transport car
// The unit that stays with this prisoner takes them to jail, now that you've gone.
void takeIn(const Ped& prisoner);
void tick(double now);
void clear();
std::string hudLine();
}

// A tow truck for a vehicle: the one you look at, or a stopped driver's.
// Voice commands: hold push-to-talk (K / R3) and speak to dispatch or the person in front of you (voice.cpp).
// Emergency lights on AI-driven cars (elights.cpp, from ViceNativeELS): the AI's locked light flags are
// unlocked so the light bar shows.
namespace elights
{
// Keep this car's lights on (Code 3 units) or stop.
void keep(const Vehicle& v, bool on);
void tick(double now);
void clear();
// Lights the car if it's dark. TRUE when its light bar is lit.
bool ensureLit(const Vehicle& v);
bool lit(const Vehicle& v);
// 1: the car has a light bar (a light pattern in its light set), 0: it hasn't, -1: can't tell (another build).
int lightBar(const Vehicle& v);
// The car's own lights: its light switch (automatic, off, on, parking) and the flags behind the low beams, the high
// beams, day, off and parking, each with its lock, as text. Returns the switch and those flags as one number (it
// changes when any of them does), -1 when they can't be read here.
int headlights(const Vehicle& v, std::string* text = nullptr);
// Switches the car's lights on (low beams) or off through the game's own switch, taking a lock off the flags first.
// FALSE: not possible here.
bool setHeadlights(const Vehicle& v, bool on, int* unlocked = nullptr);
// When the low beams aren't among the car's light flags, the lights of every part on the car are registered again
// by the game's own routine. 1: the low beams are among the flags (now), 0: they aren't, -1: can't tell here.
int registerLights(const Vehicle& v, std::string* text = nullptr);
// A car LPDFR built: looked at a few times while its parts settle, its lights registered when they're missing.
void watch(const Vehicle& v);
} // namespace elights

// Vehicle parts through the game's own code (vparts.cpp, from Kerosene): the full part list and the game's add
// with no kit check, so a rebuilt police car gets every part the real one had, its siren and lights included.
namespace vparts
{
// The parts on a car now (empty: can't be read here).
std::vector<uint32_t> list(const Vehicle& v);
// Keeps the definitions of a real car's parts for this session.
void learnFrom(const Vehicle& v);
void learnAround();
// Adds every wanted part the car hasn't got (and the four police siren parts when siren): how many are on now,
// -1 when the car can't be read.
// At most maxAdds a call (a few a frame). Returns how many were missing (0: none), -1 when the car can't be read; left
// gets the missing ones' hashes.
int complete(const Vehicle& v, const std::vector<uint32_t>& wanted, bool siren, int maxAdds = 6, std::string* left = nullptr,
             std::vector<uint32_t>* tried = nullptr, int* addedOut = nullptr);
void tick();
// The catalog index is built (or can't be): parts can be looked up.
bool ready();
// One part on with the game's own add (as a preset puts its parts on: no freeze waiting for the part's model, as the
// fit native has). FALSE: not possible here (use the fit native).
bool add(const Vehicle& v, uint32_t hash);
// The part in a slot through the game's own reader (the slot native says paint slots are empty even when painted).
// FALSE: can't be read here.
bool slotItem(const Vehicle& v, uint32_t slot, uint32_t* out);
// Closed slots (vparts.cpp has how they work): a car keeps a bit per slot, and the game never fits a part in a slot
// whose bit is set. Parts open slots as they are fitted; a change of spec (a preset on a car made plain) closes them
// all again while the parts that opened them stay on, so what the preset adds for those slots (the paint) is dropped.
// A part that is only a set of other parts: the game puts those on, never the set itself.
bool isSet(uint32_t part);
// The slots these parts open between them (and none of them closes), by the game's own rules.
std::vector<uint32_t> opened(const std::vector<uint32_t>& parts);
// For each slot, 1: closed on this car, 0: open, -1: can't be read here.
std::vector<int> slotsClosed(const Vehicle& v, const std::vector<uint32_t>& slots);
// Opens every slot these parts open that is closed on the car, with the game's own opener. How many it opened (which
// gets them), -1 when the car's slots can't be read here.
int openSlots(const Vehicle& v, const std::vector<uint32_t>& parts, std::string* which = nullptr);
// The same for these very slots.
int openThese(const Vehicle& v, const std::vector<uint32_t>& slots, std::string* which = nullptr);
} // namespace vparts

// Traffic radar while you drive on duty (radar.cpp): front and rear antennas, patrol speed, lock, speed alert.
namespace radar
{
void tick(double now);
void toggle();
// Locks the front target (or lets go of the lock).
void lock();
bool on();
// The car the radar is locked on (an empty handle when none).
Vehicle locked();
// It has a marker over a car now, or had one over this car a moment ago.
bool marking(const Vehicle& v);
// Another size was chosen in the menu (wraith::size): kept, and both panels show for a moment.
void sizeChanged();
void clear();
void reload();
} // namespace radar

// The automatic plate reader, on with the radar (platereader.cpp).
struct Sized; // panelsize.h
namespace platereader
{
extern bool enabled; // lpdfr.ini plate_reader
extern bool tags;    // lpdfr.ini plate_reader_tags: the plate over the car it has just read
void saveSettings();
void start(); // the radar comes on, and goes off
void stop();
bool on();
void scan(const Vehicle& mine, const std::vector<Vehicle>& around, double now); // the cars the radar has around you
void draw(const Sized& z, float x, float bottom, float w, bool sizing);
void tick(double now); // the cars it had a hit on, marked until they're dealt with or gone
bool marked(const Vehicle& v); // (its own marker is over it)
// For the radar's marker over a car: its plate and what came back for it ("" when it hasn't been read, or that's not shown).
std::string plateOf(const Vehicle& v);
// What it read off this car this shift. FALSE: it hasn't.
bool known(const Vehicle& v, std::string* value = nullptr, std::string* about = nullptr, bool* flagged = nullptr);
// The latest plates with something wrong that `wanted` picks (the MDT). Returns how many.
int rows(ui::Items& items, const std::function<bool(const std::string&)>& wanted);
void clear();
void reload();
} // namespace platereader

namespace voice
{
void tick(double now);
// wait: outside the loader lock, before a reload (lets the recogniser thread finish).
void shutdown(bool wait);
void reload();
// Microphones for speech ("Windows default" first), the one in use, and a new choice (saved, takes effect at once).
std::vector<std::string> micNames();
int micIndex();
void setMic(int index);
// Free speech: anything you say is matched to the nearest command (Windows dictation), not only the listed wordings.
bool freeSpeech();
void setFreeSpeech(bool on);
// TRUE while you hold push to talk (and while your last words are still being heard): the radio stays quiet.
bool transmitting();
// You hold push to talk and it's dispatch you're talking to, not someone in front of you.
bool onRadio();
// Something you could say at this moment, for the push-to-talk box: Try "license and registration"
std::string example();
} // namespace voice

// The scene around you on duty: calm bystanders, the shots-fired 10-99 call, traffic control (scene.cpp).
namespace scene
{
void tick(double now);
void clear();
void reload();
// Stop (or let go) all traffic within `radius` m of where you stand.
void stopTraffic(bool on, float radius = 40.f);
// "Shots fired, 10-99": dispatch is told and two Code 3 units are sent. After shots you're asked ("10-99?"), unless
// lpdfr.ini shots_fired_backup = 2 (sent at once); it's also a voice command and a radio row.
void shotsFired();
bool offering();                 // the "10-99?" prompt is up
bool gunfight();                 // someone else has been firing in the last minute and a half
bool shootingLately(const Ped& p); // fired in the last few seconds
bool trafficStopped();
float trafficRadius();
// People attacking you or your backup (in combat with you or them, or who just hurt you): backup fights them.
std::vector<Ped> attackers();
// People going for you, your partner or an officer with their fists (or anything but a gun), whether you've stopped them
// or not. Backup and your partner tase or grab them.
std::vector<Ped> brawlers();
bool brawling(const Ped& p);
void calmed(const Ped& p); // grabbed: no longer one
// You're in a fist fight, hands empty: LPDFR keeps off the buttons and shows no commands.
bool fistfight();
} // namespace scene

// Light bar stages on the siren button: lights only, then siren, then off (lightbar.cpp, from Lightbar).
namespace lightbar
{
// LPDFR stops: the siren of the car you drive is the game's again.
void clear();
void tick(double now);
// TRUE when the stages are on: the car's siren mute is this module's to set.
bool active();
void reload();
// The emergency vehicle you're driving (or left with its lights on), and its stage: 0 off, 1 lights, 2 lights and siren.
Vehicle car();
int stage();
// For plugins (sdk/lpdfr: getLightBar, setLightBar, takeSiren). The emergency vehicle you drive and its stage, -1 for
// none; set puts it on a stage (FALSE: you drive none); offByPlugin: a plugin switched the lights off last.
int driven(Vehicle* car);
bool set(int stage);
bool offByPlugin();
void takeSiren(bool taken);
bool policeCar(const Vehicle& v); // one with a light bar and a loudspeaker
} // namespace lightbar

// The light wash (wash.cpp, adapted from VIbrant by Proper, GPL-3.0): red and blue light thrown onto the street around
// police cars with their lights on, and the factory flash pattern for each stage of yours.
namespace wash
{
extern bool enabled, nearby;
void tick(double now);
void reload();
void saveSettings();
} // namespace wash

// Police holster animations for your sidearm while on duty (holster.cpp).
namespace holster
{
void tick(double now);
void clear();
void reload();
bool busy(); // your gun is being drawn or put away right now
// The hands free for an animation: whatever P holds is put away, your gun into its holster, where it's seen.
void emptyHands(const Ped& p);
} // namespace holster

// Your left hand goes to your shoulder microphone while you talk on the radio (shouldermic.cpp).
namespace shouldermic
{
void tick(double now);
void clear();
void reload();
// Asked each frame before you start talking: TRUE once the hand is there (or can't go there; 0.7 s at the latest).
bool ready(double now);
void gesture(double seconds); // up there this long, for something you say without a voice
} // namespace shouldermic

namespace tow
{
void request(const Vehicle& v);
void call(const Vehicle& v); // the same, asked for over the radio first
void requestLooking();
// "Call a tow truck": a page of the vehicles around you to pick from (numbered on screen while it's open).
void openPicker();
bool busy();
// The truck can still be sent back (nothing is on it yet), and doing so.
bool canCancel();
void cancel();
void tick(double now);
// The vehicle a tow truck is coming for (or taking), if any.
Vehicle target();
void clear();
std::string hudLine();
}

namespace records
{
void addPerson(const Ped& p);
void addVehicle(const Vehicle& v, const Ped& driver);
// The record exactly as dispatch read it out. Kept per car (two cars can carry the same plate), else per PLATE.
void addVehicleRecord(const persona::VehicleRecord& r, const Vehicle& v = Vehicle{}, const std::string& plate = std::string());
void open();
// What's typed is in the name, letter for letter or word by word (nothing typed: always).
bool matches(const std::string& name, const std::string& typed);
// The people or the cars run this shift that match, under a heading. Returns how many.
int rows(ui::Items& items, const std::string& heading, const std::string& typed, bool people);
// What came back for someone or a car. FALSE: not run yet.
bool person(const Ped& p, std::string* value, std::string* detail, bool* flagged);
bool car(const Vehicle& v, std::string* value, std::string* detail, bool* flagged);
}

namespace uniform
{
void bind(volatile uint64_t* slots);
bool wearing();
bool put(int index);
// Changes into this ped model (out of a vehicle only). FALSE (logged) when the model can't be used.
bool wear(const char* model, bool quiet);
// You become this officer, who's standing there already, and take over where they stand. FALSE: the game wouldn't.
bool become(const Ped& officer, const char* model);
// After the officer died on duty: you take over a new officer of the same model here.
bool respawnAt(Vector3 at, float heading);
void takeOff();
void tick(double now);
ui::Page picker(std::function<void()> done);
}

namespace motorpool
{
void load();
void tick(double now);
void shutdown();
void useCurrentVehicle();
void forgetModels();
int modelCount();
// The patrol car models you put on file (newest last).
std::vector<uint64_t> patrolModels();
}

namespace armory
{
// Gives the duty loadout through the game's inventory; returns how many weapons were given.
// force: give again even if the game says they're carried (after a respawn the inventory still lists
// weapons the new officer doesn't have).
int equip(const Ped& p, bool force = false);
// The ammo of everything they carry, full again: how many weapons take ammo, and how many weren't full (filled).
int refill(const Ped& p, int* filled);
// A taser for someone (a backup officer): the weapon hash given, 0 when none could be. Waits (script thread).
uint32_t giveTaser(const Ped& p);
}

// Weapon parts (weaponparts.cpp, from Kerosene): the duty K17's weapon light, fitted as the game fits parts.
namespace weaponparts
{
// Fits the Tactical frame and the Brighthour Compact light on the K17 the ped carries. TRUE when both are on.
// Waits (script thread). lpdfr.ini duty_weapon_light = 0 turns it off.
bool dutyLight(const Ped& p);
// Turns the light on the K17 in your hands on while you aim and off when you stop (only if it put it on).
// lpdfr.ini aim_light = 0 turns it off.
void aimTick(double now);
void clear();
}

namespace backup
{
// An officer of a unit that is with you: that one unit can be sent back.
bool canDismiss(const Ped& p);
// What this officer's unit is doing, for the LT panel: "With your prisoner", "Covering your stop", "Clearing soon"...
std::string doing(const Ped& officer);
void dismissUnit(const Ped& p);
// A medic for this person in particular (dead, hurt or not). A prisoner then goes to hospital with a police escort.
void medic(const Ped& p);
bool medicHas(const Ped& p);     // your prisoner, on the way to hospital with the ambulance
bool medicsWith(const Ped& p);   // anyone: a medic is seeing to them, or has them aboard
bool medicWaiting(const Ped& p); // asked for, not seen to yet
// An officer went down: the medics see to them before anybody else. KEEP: the body is let go here, not by you.
void officerDown(const Ped& p, bool keep = false);
bool medicsFor(const Ped& p); // medics are out who may still bring this officer back
bool pronounced(const Ped& p);   // the medics couldn't bring them back: it's the coroner's now
std::vector<Ped> medicPrisoners(); // your prisoners still waiting for, or with, the medics
bool hospitalRun();                // a prisoner is in an ambulance
enum class Type
{
  Patrol2, // a patrol car, Code 2 (urgent, no siren)
  Patrol3, // a patrol car, Code 3 (lights and siren)
  Swat,    // a SWAT van with four tactical officers
  Air,     // a police helicopter
  Ems,     // an ambulance with two EMTs
  Count
};
const char* typeName(Type t);
void request(Type t);
void request(); // Code 3 patrol
// Patrol units that join a pursuit (chase the suspect, not you). Returns how many were sent.
int requestPursuit(int cars);
// An air unit to search for a suspect out of sight: TRUE when one is already up or one was sent.
bool requestAirSearch();
// Where your air unit is (FALSE when none is up and working).
bool airPosition(Vector3* out);
bool airUnit(Vehicle* heli); // the helicopter itself (FALSE: none is with you)
bool trouble();              // somebody runs, shoots or fights
// Four fingers up (codefour.cpp): the air unit goes home and the police units still on the way turn round. How many did.
int codeFour();
// TRUE when your air unit sees this person: within RANGE m of the helicopter and nothing in between.
bool airSees(const Ped& p, float range);
// TRUE when one of your police units on the ground sees this person: close by, or further off with nothing in between.
bool unitSees(const Ped& p);
// How far the nearest of your police units (its car or one of its officers) is from AT; 1e9 when there's none.
float nearestUnit(Vector3 at);
void dismiss(bool keepEms = false); // keepEms: medics stay until they're done
int count();
// Police units you may still call (0: the limit is reached), and the medic units out.
int freeUnits();
bool policeOut(); // a police unit is with you, on its way or being sent
int emsCount();
// Officers of your units on the ground (for catching runners).
std::vector<Ped> officers();
// A police unit on scene takes your prisoners instead of a transport car: its car, an officer to drive and escort,
// and the rest of its crew. The unit leaves backup duty (the transport looks after them from now on).
// with: only the unit that stays with this prisoner.
bool lendForTransport(Vehicle* car, Ped* driver, std::vector<Ped>* partners, const Ped& with = Ped{});
// This car is one of the game's own that joined as backup (also once it was lent for transport): it and its officers are
// only ever let go, never taken out of the world.
bool localUnit(const Vehicle& car);
// The game's own cars with a police officer at the wheel within WITHIN m of you: further than nearbyVehicles reaches
// (about 60 m). For when a unit is called, not for every tick. Whether they are free to come is not looked at.
std::vector<Vehicle> policeCars(float within);
// A backup officer who caught a runner cuffs them (the game's arrest move): they're then in your custody.
void takeIntoCustody(const Ped& officer, const Ped& suspect);
// Someone gave up with nobody at them: the nearest officer within RANGE m goes and cuffs them, and brings them to you.
// FALSE when none can.
// RATHERNOT: only if nobody else can.
bool cuffFor(const Ped& suspect, float range, const Ped& ratherNot = Ped{});
bool seeingTo(const Ped& p);  // an officer is on the way to them, cuffing them or walking them back to you
bool escorting(const Ped& p); // the last of those
// A prisoner you walk away from: one of your units stays with them (backup_guard = 1).
bool canWatch(const Ped& p); // a unit is there that could
bool watching(const Ped& p); // one does
// Your car standing by the road with you near it: units pull up in a line behind it (none: an empty handle).
Vehicle parkedCar();
// How far behind it (middle to middle) the first place in that line is for CAR.
float firstPlace(const Vehicle& car);
// A point on that car's road, well behind it and out of your sight, for a unit to come in from.
bool spotOnItsRoad(Vector3* at, float* heading);
void tick(double now);
void clear();
}

namespace partner
{
// Your partner for the shift (partner.cpp): rides with you, covers stops, fights, chases runners.
extern bool enabled; // one joins you at the start of every shift
void load();
void saveSettings();
bool present();
Ped ped();
void bring();
void sendHome();
void tick(double now);
void clear();
} // namespace partner

namespace k9
{
// The K9 unit (k9.cpp): a handler and a dog that sniffs stopped cars and runs down suspects on foot.
void request();
void sniff();
void track();
void dismiss();
bool onScene();
bool busy();
Vehicle carHere(); // the car of someone you stopped, close by: the one a dog would sniff
void addRows(ui::Items& items);
void tick(double now);
void clear();
} // namespace k9

namespace k9partner
{
// Your own police dog (k9partner.cpp): it comes along every shift, rides in the back of your car, walks at your side,
// sniffs cars and people and brings runners down. Unlocked in career mode.
extern bool enabled; // it joins you at the start of every shift
void load();
void saveSettings();
bool present();
Ped ped();
std::string name();
void bring();
void sendHome();
// What you tell it (the menu, the prompt and the voice commands).
void sendAfter(); // the runner, or whoever is fighting you
void sniff();     // the car you stopped, or the person
void stay();
void heel();
void pet();
void addRows(ui::Items& items);
void settingsRows(ui::Items& items);
void tick(double now);
void clear();
} // namespace k9partner

namespace tactics
{
// Pursuit tactics (tactics.cpp): spike strips, PIT authorisation, roadblocks, radio updates on the suspect.
void addRows(ui::Items& items);
void tick(double now);
void clear();
} // namespace tactics

namespace ambient
{
// Crimes on patrol (ambient.cpp): things that happen near you between calls.
extern bool enabled;
extern int minutes;
void tick(double now);
void clear();
void saveSettings();
// Someone tells you about one: it starts now, and `line` is what they say. FALSE: nothing can happen here.
bool report(std::string* line);
// A priority patrol area: the next one comes within `seconds`.
void hurry(double seconds);
// A crime on patrol going on now ("A fight nearby: break it up"): FALSE when none.
bool status(std::string* what);
} // namespace ambient

namespace court
{
// A case for someone booked (their charges and prior arrests): heard a few minutes later (court.cpp).
// proof: what backs each charge up, for a judge who looks (career mode); empty, they all stand. filmed: a body camera has
// the arrest. folder: their evidence folder, handed in with them (evidence.h; 0 none).
void file(const std::string& name, const std::vector<std::string>& charges, int priors,
          std::vector<chargelist::Proof> proof = {}, bool filmed = false, int folder = 0);
void tick(double now);
int convictions();
// "Court cases": every case this game, pending and decided.
void open();
} // namespace court

namespace update
{
// Asks GitHub once per game start whether a newer LPDFR is out (update.cpp); tells the player if so.
void tick(double now);
// The newer release's tag ("v0.5.0"), or "" when up to date or not known (yet).
std::string latest();
// Opens the releases page in the browser.
void openDownload();
void shutdown(bool wait);
} // namespace update

namespace playing
{
// Counts this game among the people playing LPDFR right now (playing.cpp). Nothing else about you is sent.
void tick();
// How many are playing, you included; 0: not known (yet), or player_count=0.
int count();
void shutdown();
} // namespace playing

namespace discord
{
// Discord Rich Presence (discord.cpp): what you are doing on shift, for your friends list.
void tick(double now);
void shutdown(bool wait);
} // namespace discord

namespace court
{
// The most serious of these charges: 1 a minor offence, 10 the worst.
int severity(const std::vector<std::string>& charges);
} // namespace court

// Persistent criminals and BOLOs (criminals.cpp).
namespace criminals
{
void fled(const Ped& p);    // they ran: who they are is noted now
void escaped(const Ped& p); // and got away: wanted until brought in
void booked(const Ped& p, const std::vector<std::string>& charges);
void letGo(const Ped& p, bool cited);
void died(const Ped& p);
void tick(double now);
void clear();
void open(); // the BOLO and criminal files page
int rows(ui::Items& items, const std::string& heading, const std::string& typed); // the files matching a name
int wanted(); // BOLOs out
} // namespace criminals

// Other units' incidents on the radio, some of which you can join (dispatch.cpp).
namespace dispatch
{
void tick(double now);
void clear();
void addRows(ui::Items& items);
bool enabled();              // lpdfr.ini dispatch_incidents
bool engaged();              // you're at another unit's scene or in their pursuit
std::vector<Ped> officers(); // the officer you're helping
std::vector<Ped> hostiles(); // the ones attacking them
} // namespace dispatch

// Rank, certifications, commendations, hearings and transfers (career.cpp).
namespace career
{
void tick(double now);
void open();
bool enabled(); // career mode, chosen when going on duty
void modeRow(ui::Items& items, std::function<void()> changed); // the on/off row
void shiftStarted();
void shiftEnded();
std::string shiftLine(); // for the end of watch summary
void boloArrest(const std::string& name);
void assisted(const std::string& unit);
void booked(const std::vector<std::string>& charges, const std::string& who = "");
// A judge found charges with nothing behind them: `serious` ones are always reported, others now and then.
void bogusCharges(const std::string& what, bool serious);
bool has(careerrules::Cert c);
// Equipment and units your record opens (all of them with career mode off).
bool unlocked(careerrules::Kit k);
std::string unlockText(careerrules::Kit k); // "unlocks at 10 stops, you have 9."
void lockedRows(ui::Items& items, std::initializer_list<careerrules::Kit> kits); // a grey row for each still locked
bool refused(careerrules::Kit k); // locked: TRUE, and you're told so
// The rank a marked car of an agency (its key) takes, by the car's name; and whether you hold that rank (always with career
// mode or its unlocks off).
int carRank(const std::string& key, const std::string& name);
bool holdsRank(int need);
bool mayDrive(uint64_t model); // ...for a police car of the department you're working for
void recovered();                 // a stolen car you found went back to its owner
int pursuitUnits();
float surrenderBonus();
int swatAccuracy();
bool investigator();
std::string rankName();
std::string progress(careerrules::Kit k); // "4 of 10 arrests"
// Your rank, what's left to the next one and how far you are there (0..1). FALSE with career mode off.
bool standing(std::string* rank, std::string* next, float* part);
std::string homeDepartment(); // "" before the first shift
int suspendedSeconds();       // 0: not suspended
} // namespace career

// The neighbourhood remembers: residents, hotspots, crime scenes (town.cpp).
namespace town
{
void tick(double now);
void clear();
void open();                                 // the priority patrol areas page
void released(const Ped& p, bool cited);     // let go after a stop
void helped(const Ped& p);                   // you took their report
void incident(Vector3 at, float amount);     // trouble here
bool hot(Vector3 at);                        // a priority patrol area
} // namespace town

// The street reacting to you: traffic, presence, rolling backup, flag-downs, accidents (street.cpp).
namespace street
{
void tick(double now);
void clear();
} // namespace street
