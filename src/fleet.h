#pragma once

#include "carbuild.h"
#include "safespot.h"

// Units that come to you: police cars, a SWAT van, an ambulance and a helicopter, made out of sight on a
// road near you, with their crews. Shared by backup and transport.

#include "game.h"

namespace fleet
{
// A vehicle model with its police (or service) presets: light bar, sirens, livery. From Kerosene's
// vehicles.txt.
struct Model
{
  uint64_t key;
  std::vector<uint32_t> presets;
  const char* name;
};
std::vector<Model> cruisers(bool sheriffFirst);
Model riotVan();
// The Yankee (model "towtruck"): one truck built from parts, a box truck, a flatbed or a tow truck by its
// preset. Its 13 presets; the livery lab's "Tow truck" saves the right one.
Model towTruck();
Model ambulance();
Model helicopter();

// Where a unit is made: a road point `near`..`far` metres from `around`, at least `minAway` from it and from you,
// out of sight when it can be, not on another car, facing `around` (so it drives in). Best first: unseen, then
// unseen down to two thirds of minAway; a spot in sight only when there's no unseen one. FALSE when no road could
// be found.
bool awaySpot(Vector3 around, float nearD, float farD, float minAway, Vector3* out, float* heading);
// TRUE when the game's own police builds of this agency's cars are known (agencies.inc): its patrol car can be made
// from the first shift, with its livery, lights and siren.
bool agencyKnown(const std::string& dept);
// The models an agency drives (its own builds first), for the patrol car choice.
std::vector<Model> agencyModels(const std::string& key);
// A road point roughly `distance` from `around`, preferring the side behind you.
bool roadNear(Vector3 around, float distance, Vector3* out, float* heading);
// The road node nearest `probe` (with its heading). FALSE when the game has none loaded there.
bool roadAt(Vector3 probe, Vector3* out, float* heading);
// A spot for a person on foot near `around` (pavement, the game gives the height).
bool footSpot(Vector3 around, Vector3* out);
// A place on foot 15-30 m behind you that you can't see: someone put there walks up. FALSE: every place tried is in view.
bool hiddenSpot(Vector3* out);
// A unit that couldn't get through is moved closer: to a road 40-80 m from `around` out of your sight (then
// 80-140 m, still unseen), facing it so it drives the rest; the curb beside you (else 30 m behind you) only when no
// road is out of sight. Does nothing while the car is still being built.
void bringClose(const Vehicle& v, Vector3 around);
// TRUE when the road at `node` looks like a highway: nowhere for a person to stand within 25 m (no pavement).
bool onHighway(Vector3 node);
// What the game knows about the road node nearest to AT (car parks and alleys too): where, which way, its limit, how busy.
bool roadNode(Vector3 at, safespot::Node* out);
// The right-hand curb of the road beside `around`.
bool curbNear(Vector3 around, Vector3* out);

// The first model that can be made here, with one of its presets (the same one for the same key, so a
// department's cars match). Invalid when none could be made.
// uniform: the agency's officer code ("vb", "lc"...): its learned look is fitted.
// how: only the drive test asks for one way of dressing it; the others leave it to lpdfr.ini's whole_car_presets.
enum class Dress
{
  AsSet,
  Parts,  // its agency's parts one by one, on the model's own spec
  Preset, // all of them as one preset: the game then takes the car's speed off it twice a second
  Slots,  // the older way: the model's own police preset, then slot by slot
  None    // as the game made it
};
Vehicle spawnVehicle(const std::vector<Model>& models, Vector3 at, float heading, const std::string& presetKey,
                     const std::string& uniform = "", Dress how = Dress::AsSet);
// ---- Undercover cars ----
// The game's own unmarked police cars (undercover_cars.inc): no livery, numbers, roof bar or push bar; the lights are
// behind the glass and in the grille, the laptop and the siren inside. One for each careerrules::undercover(i).
const char* undercoverName(int i);
uint64_t undercoverModel(int i);
std::vector<std::string> undercoverPaints(); // the paints the game gives them, by name
// Made here, still taking its parts (buildHidden it). Invalid when it couldn't be.
Vehicle spawnUndercover(int i, int paint, Vector3 at, float heading);
bool undercover(const Vehicle& v); // one of those

// ---- Your own picks ----
// The pieces you want on this car (carbuild.h): built with them when it hasn't begun yet, else changed where it stands, a
// second or so. DEPT: whose light set a roof bar flashes with. FALSE: nothing on this model can be changed.
bool customize(const Vehicle& v, const carbuild::Setup& s, const std::string& dept);
bool customizing(const Vehicle& v);          // still going on
uint32_t customRefused(const Vehicle& v);    // the kinds the game wouldn't change, a bit each
const std::vector<uint32_t>& customBase(const Vehicle& v); // the list it was made from, before your picks ({}: not known yet)
bool roofBar(const Vehicle& v);              // it has a roof light bar by your picks

// What LPDFR would build this car from: UNDER an undercover car (-1: none), else the agency's MODEL. {}: from a car you
// saved, or not known: customBase has it once the car stands there.
std::vector<uint32_t> buildList(int under, const std::string& dept, uint64_t model);

// One part by itself: what's in a slot (0: nothing, or it can't be told), and a part put on, by the mod shop's way or (HARD)
// with the game's own add. It's on a few frames later.
uint32_t partOn(const Vehicle& v, uint32_t slot);
bool fitPart(const Vehicle& v, uint32_t part, bool hard);

// The first ped model that can be made here.
Ped spawnPed(const std::vector<std::string>& models, Vector3 at, float heading);
// A point put on the ground just under it (unchanged when the ground there isn't known).
Vector3 onGround(Vector3 at);
// The ground below FROM, however far. FALSE: the game doesn't know it (the place isn't loaded).
bool groundBelow(Vector3 from, float* z);

// Every tick: rebuilt cars are checked for a few seconds and parts the game changed are fitted again.
void upkeep(double now);
// No key needed: unlocks the car and clears its immobilizer now and again 1 s and 4 s later (no hotwire, no key clone).
void keyless(const Vehicle& v);
// Any car LPDFR builds (patrol car, units): hidden, without collision and frozen where it was made until its parts
// are all on (20 s at most), so nobody sees it half built and it doesn't drive off unfinished. Whoever is seated in
// it is hidden with it. Call right after spawnVehicle; give the crew their drive once held() is FALSE.
void holdUntilBuilt(const Vehicle& v);
// The same, under the name the patrol car uses.
void buildHidden(const Vehicle& v);
// TRUE while holdUntilBuilt still holds the car (hidden and frozen).
bool held(const Vehicle& v);
// TRUE while the car is still taking its parts (don't move it then).
bool building(const Vehicle& v);
// TRUE for a vehicle LPDFR made (your patrol car, units): police cars the game doesn't flag as police (a copy of a
// real VCPD car is built on the model's own kit, so the game reports it as a plain SUV).
bool madeHere(const Vehicle& v);
// After a repair: the parts the car had before it (vparts::list then) that are off or swapped now go back on. How many
// weren't on (0: all there), -1 when its parts can't be read. byAdd: with the game's own add instead of the fit native.
int partsBack(const Vehicle& v, const std::vector<uint32_t>& had, bool byAdd, std::string* text);
// A car whose speed is watched every frame while somebody drives it, and given back when the game takes it off the car
// from one frame to the next (rolling.h). Every car spawnVehicle makes is one; others are added with this.
void keepRolling(const Vehicle& v);
// The drive test: from now on this car's speed isn't given back, only how often it was gone is counted.
void countOnly(const Vehicle& v);
int timesGone(const Vehicle& v);

// A unit's drive to a point. Each new drive task makes the driver work the route out again: it brakes, then sets off
// with the wheels spinning. So the task is given only when it's needed: the first time, when the point has moved, the
// way of driving changes or it should go slower, and when the car has stood still for a while.
struct Drive
{
  Vector3 to{};
  float cruise = 0.f;
  int style = 0;
  double at = -1e9, movingAt = 0;
  void reset() { at = -1e9; }
  // Every tick or so; TRUE when the task was given.
  bool steer(const Ped& driver, const Vehicle& v, Vector3 goal, float speed, int how, float stopRange, double now);
};

// A unit that should be driving at WANT m/s, called as it drives: its speed and what its driver does (throttle, brake,
// handbrake) are kept for a few seconds and written to the log when it stops dead or doesn't get going.
void watchDrive(const Vehicle& v, const Ped& driver, const char* who, float want, double now);

// Straight at a point, no route planned: the driver steers at it and holds the speed (m/s).
bool driveStraight(const Ped& driver, const Vehicle& car, Vector3 at, float speed);

// Lights on with the siren quiet (a unit on scene).
void lightsOnly(const Vehicle& v);

// ---- The builder: a second script fiber for work that waits ----
// Making a car or a person waits a few frames for the game (so does handing over a weapon). While LPDFR's main
// script waits, none of it runs: the HUD and the menu, drawn anew every frame, blink off and the game seems to hang.
// Such work is handed to the builder instead, a script fiber of its own (ViceHook 0.11.0+): the main script goes on
// ticking and drawing while the builder waits. Both fibers run on the game's script thread, one after the other, so
// a job never runs at the same moment as the main script; but the main script does run between a job's waits, so a
// job keeps what it is making to itself until it is whole.
// The fiber's function (registered beside the main script in main.cpp).
void builderMain();
// TRUE once that fiber runs: work given to inBackground runs beside the main script (and may wait).
bool builderRunning();
// Runs JOB on the builder, after the jobs given before it. With no builder fiber here, at once (and waits as before).
void inBackground(std::function<void()> job);

// ---- Department cars ----
// Each department (by its model code: "ha", "vb", "lc"...) drives its own car. LPDFR learns the model from
// the police cars it sees in that department's area; you can pick the model and livery in Settings.
void load(const core::Ini& ini);
void save(core::Ini& ini);
// lpdfr.ini's switches (whole_car_presets, backup_builder, units_keep_rolling, drawn_unit_lights, copy_my_car) are read
// again when next needed.
void reload();
// LPDFR is put away ("lpdfr off", a reload), after everything else: upkeep isn't called any more, and after a reload the
// builder never goes on with the job it was in. So a car still hidden while its parts go on (it would stay there unseen for
// good) and whatever that job had made so far are taken away, crews included. The preview too.
void clear();
// Every few seconds on duty: notes what the local police drive.
void learnTick(double now, const std::string& code);
// The department's car first (your choice, then the model seen in its area), then the defaults.
std::vector<Model> forDepartment(const std::string& code, const std::string& uniform, bool sheriff);
// The choice for a department: index into choices() (0 = automatic) and the livery (preset) number.
std::vector<Model> choices();
int& chosenModel(const std::string& code);
int& chosenLivery(const std::string& code);
std::string learnedName(const std::string& uniform);
// Parks a preview of the department's car in front of you (the last preview is removed).
void preview(const std::string& code, const std::string& uniform, bool sheriff);
// The preview is given up: out of your view it's taken away; in your view (or with you in it) it stays, the world's
// from now on, and is taken away once you can't see it. Also done by upkeep when you walk off or go off duty.
void clearPreview();
// The preset of the department's last car has no working lights (a slicktop): never pick it again.
bool markNoLights(const std::string& code);
// Forget the department's learned look (learned again from the next police car that drives by).
void forgetLook(const std::string& code);

// ---- Livery lab: whole cars. A car that looks right (a random roll shown in front of you, or a real
// police car nearby) is saved for a department with every part slot (paint, livery layers, lights);
// that department's cars are rebuilt exactly as one of its saved cars.
void labRandom(int model);
bool labSave(const std::string& dept);
bool labCopyNearest(const std::string& dept);
int savedCount(const std::string& dept);
// A real police car of the game's (not one LPDFR made) saved whole for a department, as the lab's "copy"
// does: the game's own cars carry the right livery and paint. FALSE when it isn't a known police model, it
// was made by LPDFR, the same look is already saved, or the department has kMaxLearned saved cars.
constexpr int kMaxLearned = 6;
// replaceSaved: the department's cars saved before (lab rolls) are dropped first: a real car is the
// authority on how the department's cars look.
// TRUE when a car learned for this department has the real car's full part list (light bar and sirens).
bool hasFullLook(const std::string& dept);
bool learnRealCar(const Vehicle& v, const std::string& dept, bool replaceSaved = false);
std::string savedName(const std::string& dept, int i);
void labShowSaved(const std::string& dept, int i);
void labDeleteSaved(const std::string& dept, int i);
// Paints the shown car offers ("Paint N" numbers); repaint it; overwrite saved car i with it.
std::vector<int> paintNumbers();
void labPaint(int number);
bool labUpdateSaved(const std::string& dept, int i);
}
