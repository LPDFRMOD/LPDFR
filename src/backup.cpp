// Backup: units dispatched to you, made out of sight on a road nearby and driven in. Patrol units (Code 2 or
// Code 3), a SWAT team, an air unit and EMS. Ground units follow you, fight hostile suspects, run down
// runners, get back in their car and follow you when you drive off, and chase in pursuits. Released units
// drive away and are taken out of the world once out of sight.
#include "airlight.h"
#include "anim.h"
#include "codefive.h"
#include "codefiverules.h"
#include "codefour.h"
#include "bringin.h"
#include "escort.h"
#include "api.h"
#include "arrestscene.h"
#include "police.h"
#include "radio.h"
#include "fleet.h"
#include "clearway.h"
#include "approach.h"
#include "offroad.h"
#include "onfoot.h"
#include "standdown.h"
#include "crewload.h"
#include "outofit.h"
#include "recruit.h"
#include "seatrules.h"
#include "sobriety.h"
#include "triage.h"
#include "carlook.h"

#include <cctype>

namespace backup
{
namespace
{
constexpr int kMaxUnits = 4; // police units on the ground (patrol, SWAT)
constexpr int kMaxAir = 1;   // the air unit, on top of them (an air search isn't refused because four cars are out)
constexpr int kMaxEms = 2;   // medic units, on top of them
constexpr uint64_t kHeliChase = 0xC72F525F537C4E24ull;
constexpr uint64_t kIsSirenOn = 0x2BD8340A7E0612F6ull;

struct Member
{
  Ped ped;
  Ped target;
  Ped patient;          // EMS: the one this medic is treating
  double blindSince = 0; // police: fighting someone they can't see since (0: they can)
  double pushUntil = 0;   // police: running in on a shooter they can't see, until
  Ped arresting;        // police: a caught runner this officer is cuffing
  int taser = 0;          // police: 0 not given yet, 1 carries one, -1 couldn't be given, 2 being handed over
  uint32_t taserHash = 0;
  bool tasing = false;    // police: firing the taser at a runner
  double busyUntil = 0;   // police: busy with something on scene (notebook, photos, a body...) until
  Ped busyWith;           // the body or prisoner they're seeing to, if any
  bool busyPlaying = false;
  double arrestAt = 0;  // the arrest move started (0: still walking up)
  double arrestSince = 0;
  Ped escorting;        // police: someone they cuffed away from you, on the way back to you with them
  bringin::Walk walk;
  bool noArm = false;   // ...without a hand on their arm: that didn't work here
  int armTries = 0;
  double workUntil = 0; // EMS: treatment done at
  double walkSince = 0; // EMS: walking to the patient since
  bool working = false;
  // EMS: what this medic is doing (a Med), since when, where they kneel, and how they are walking there
  int med = 0;
  double medAt = 0, healAt = 0, stuckAt = 0;
  Vector3 medSpot{}, walkedFrom{};
  bool kneeling = false, assisting = false, wasDown = false, wasDead = false;
  int kneelStep = 0;    // 0 turning to them, 1 going down, 2 down on a knee
  double kneelAt = 0;   // when the next of these is due
  int walkWay = 0, walkedOff = 0, healthBefore = 100, patientSeat = -2;
  float walkPace = 0.f; // the pace the walk was last given at (0: not given yet)
  int seat = -1;
  int slot = 0;
  int exitTries = 0; // police: told to get out of the car before a fight, this often
  double nextTask = 0;
  double outAt = 0;     // police, just arrived: stays in the car until then (0: no wait)
  bool posting = false; // police: walking to a spot to keep watch from
  bool posted = false;  // ...has had a turn at one (the next job is back near you)
  Vector3 post{};
  Ped watching; // the bystander that spot faces
};

enum class Stage
{
  Responding,
  OnScene,
  Leaving
};

struct Unit
{
  Type type = Type::Patrol3;
  Vehicle car;
  std::vector<Member> crew;
  int blip = 0;
  Stage stage = Stage::Responding;
  bool code3 = false, mounted = true, pursuitUnit = false, sirenChecked = false;
  double nextTask = 0, progressAt = 0, nextSiren = 0, leaveAt = 0;
  double dispatchedAt = 0, movedAt = 0; // when it was sent, and last moved closer
  double turnedAt = -1e9;               // last turned back because of shooting
  Vehicle escort;                       // police: following this ambulance to hospital
  bool dismissed = false;               // you sent them away yourself: they don't turn back
  // Built out of sight and held there until it's whole (as your patrol car is): it sets off when the hold ends.
  bool rolling = false;
  double rolledAt = 0;
  double budget = 0;      // seconds the drive should take, from how far out it set off
  float joinSpeed = 0.f;  // a pursuit unit put on the suspect's road ahead of them: the speed it sets off with
  // Put ahead of the suspect: it drives on along the road until they have passed it, and only then chases (told to
  // chase someone coming up behind it, it would turn round into them).
  bool letPass = false;
  double letPassAt = 0;
  // Pulling up behind your car: its place in the line (0 right behind you, -1 not lining up), whether it is in line
  // behind you (the last stretch is then driven straight in), and the car it parked behind.
  int rank = -1;
  int goalKind = -1; // what it is driving to: 0 you, 1 its place behind your car, 2 a suspect on foot, 3 one in a car
  bool lined = false;
  double linedAt = 0, linedTaskAt = 0, alignedAt = -1e9;
  approach::Ride ride;      // its drive along the road you came by
  offroad::Ride off;        // its way to a place off the road
  bool offRoad = false;     // by road to where that way begins
  bool stopLights = false;  // a Code 2 unit with its lights on behind a traffic stop
  Vehicle parkedBehind;
  float cruise = 0.f;     // the speed the drive task was last told to hold
  float best = 1e9f;
  int broughtClose = 0;
  int stalls = 0;          // re-tasks without progress: the driving style is switched each time
  Vector3 roadGoal{};      // the road point beside where it's going (a car can't route to a point off the road)
  Vector3 roadFor{};
  bool hasRoadGoal = false;
  Vector3 taskedTo{};      // where the drive task last sent it, and when
  double taskedAt = -1e9;
  double followAt = 0;     // the same as taskedAt: that task follows someone (you, the ambulance) by itself
  double pacedAt = 0;      // given another speed without a new task, and not driving at it since (0: it does)
  float pacedFrom = 0.f;   // how fast it was then
  float followGave = 0.f;  // the speed the task that follows someone was given with
  double stoodSince = 0;   // standing, and whoever it follows a good way ahead
  Vector3 leaveFrom{};
  // The chase task: who it was given for, and the closest it has got to them since (it's given again only for a
  // new target or when it stops closing in: every new chase task re-plans the route and the car brakes).
  Ped chaseTarget;
  int chaseWay = -1;       // which way of driving it chases with (kWays)
  int chaseSlow = 0;       // seconds in a row it hardly moved while they got away
  float chaseCruise = 0.f;
  double chaseAt = 0, chaseSaidAt = 0;
  bool onTrail = false; // driving the road the suspect drove
  double trailAt = 0, helpAt = 0, pushUntil = 0;
  float pushSpeed = 0.f;
  double slowTick = 0;
  double lagSince = 0, nextPush = 0; // left behind since; its next helping push
  // Air: where it is searching (orbiting the last sighting, wider as time goes on).
  float sweepAngle = 0.f;
  bool inView = false; // it hangs where you see each other (codefour.cpp)
  // EMS: who needs them, and what each medic is doing
  double nextFirst = 0; // EMS: looked at whether an officer needs them more
  std::vector<Ped> patients, treated;
  double nextScan = 0, idleSince = 0;
  // EMS: where the ambulance is going (the patient, not you, when someone is down near you); the medical bag (0 none,
  // 1 stowed in the ambulance, 2 in a medic's hand, 3 set down by the patient); who rides to hospital; what was done
  // (for what the medic tells you before they go); the word with you (0 not yet, 1 walking over, 2 said).
  Vector3 scene{};
  bool hasScene = false, transporting = false, saidPronounced = false, loggedWalk = false, loggedKneel = false;
  Entity bag;
  int bagState = 0;
  double bagAt = 0;
  std::vector<Ped> aboard;
  int revived = 0, pronounced = 0, treatedOnScene = 0, handedBack = 0, treatedYou = 0, unreachable = 0;
  int brief = 0;
  double briefAt = 0, sceneAt = 0;
  bool toldYou = false; // you're hurt and know to come over to them
  double askedOff = 0;  // you let them go while they had somebody to see to: they finish first
  // Getting back in the car to follow you: since when, and when whoever isn't in yet is told again.
  double boardAt = 0, boardRetry = 0;
  bool halted = false;     // held at the roadside by haltVehicle: lifted before it drives again
  bool raised = false;     // a Code 2 unit gone Code 3 for a chase
  bool youDroveOn = false; // on its way to you while you were driving yourself
  double youMovedAt = 0;   // ...and when you last were
  // Standing down on its own turn (backup_dynamic): when it goes (0: staying), why, and whether you released it (it no
  // longer counts as yours) or it is winding down by itself.
  double arrivedAt = 0, clearAt = 0;
  standdown::Why clearWhy = standdown::Why::JobOver;
  bool released = false;
  bool reported = false; // its first officer out has had a word with you
  // Staying with a prisoner you walked away from: who, since when, and since when you're a long way off.
  Ped guarding;
  double guardAt = 0, farSince = 0, nextWord = 0;
  // One of the game's own police cars that joined (backup_local_units): never taken out of the world, only let go.
  bool local = false;
};
std::vector<Unit> g_units;
std::vector<Ped> g_wanted;     // you asked for a medic for them in particular
std::vector<Ped> g_wantedKept; // of these, whom nobody else keeps in the world
std::vector<Ped> g_toHospital; // your prisoners riding to hospital: booked when they get there
Vehicle g_needEscort;          // an ambulance with a prisoner aboard still waiting for its police car
int g_nextSlot = 0;

const char* const kNames[] = {"Patrol unit (Code 2)", "Patrol unit (Code 3)", "SWAT team", "Air One", "EMS"};

bool police(Type t)
{
  return t == Type::Patrol2 || t == Type::Patrol3 || t == Type::Swat;
}

Ped driverOf(const Unit& u)
{
  return u.crew.empty() ? Ped{} : u.crew.front().ped;
}

bool ours(const Ped& p)
{
  for (const Unit& u : g_units)
    for (const Member& m : u.crew)
      if (m.ped == p)
        return true;
  return false;
}

// TRUE when a medic is with this person (or on the way to them).
bool medicOn(const Ped& p)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.stage == Stage::OnScene)
      for (const Member& m : u.crew)
        if (m.patient == p)
          return true;
  return false;
}

Vector3 slotOffset(int slot)
{
  static const float k[6][2] = {{-1.6f, -1.8f}, {1.6f, -1.8f}, {0.f, -3.0f}, {-2.6f, -3.4f}, {2.6f, -3.4f}, {0.f, -4.6f}};
  return game::vec(k[slot % 6][0], k[slot % 6][1], 0.f);
}

Ped nearestRunner(Vector3 from, float within)
{
  Ped best;
  float bestD = within;
  for (const Ped& r : pursuit::runnersAll())
  {
    const float d = game::dist(game::pos(r), from);
    if (d < bestD)
      bestD = d, best = r;
  }
  return best;
}

// Someone is already seeing to this runner on foot: you, close to them on foot, or a unit out of its car near them.
bool covered(const Ped& r, const Unit& self)
{
  const Vector3 at = game::pos(r);
  if (!game::inVehicle(game::me()) && game::distTo(r) < 40.f)
    return true;
  for (const Unit& u : g_units)
    if (&u != &self && police(u.type) && u.stage == Stage::OnScene && !u.mounted)
      for (const Member& m : u.crew)
        if (game::exists(m.ped) && !game::dead(m.ped) && game::dist(game::pos(m.ped), at) < 90.f)
          return true;
  return false;
}

// Who a police unit goes after. The suspect's car it is chasing already, as long as they drive on; one on foot close by
// that nobody is seeing to; else the nearest still driving, and only then whoever is on foot. (It was simply the
// nearest: with two suspects, every unit stopped for the first to bail out and the other drove away from them all.)
Ped runnerFor(const Unit& u, float within)
{
  if (!game::exists(u.car))
    return Ped{};
  const Vector3 from = game::pos(u.car);
  Ped driving, walking, open;
  float dDriving = within, dWalking = within, dOpen = 150.f;
  for (const Ped& r : pursuit::runnersAll())
  {
    const float d = game::dist(game::pos(r), from);
    if (d >= within)
      continue;
    if (game::inVehicle(r))
    {
      if (r == u.chaseTarget)
        return r;
      if (d < dDriving)
        dDriving = d, driving = r;
      continue;
    }
    if (d < dWalking)
      dWalking = d, walking = r;
    if (d < dOpen && !covered(r, u))
      dOpen = d, open = r;
  }
  if (!driving.valid())
    return walking;
  return open.valid() && dOpen < dDriving ? open : driving;
}

// Each kind of unit has its own colour on the map, a little larger than the game's blips: patrol blue, SWAT
// purple, air yellow, EMS green.
void colourBlip(int blip, Type t)
{
  switch (t)
  {
  case Type::Patrol2:
  case Type::Patrol3:
    game::blipColour(blip, {"color_blue", "color_bluelight", "color_white"});
    break;
  case Type::Swat:
    game::blipColour(blip, {"color_purple", "color_purplelight", "color_red"});
    break;
  case Type::Air:
    game::blipColour(blip, {"color_yellow"});
    break;
  case Type::Ems:
    game::blipColour(blip, {"color_green", "color_greenlight", "color_white"});
    break;
  case Type::Count:
    break;
  }
  game::blipScale(blip, 1.3f);
}

// Its mark on the map: for a unit that's coming or with you. One you let go, or that leaves, has none (you couldn't tell
// who was coming from who was going).
void mark(Unit& u)
{
  const Ped first = driverOf(u);
  if (u.blip || (!game::exists(u.car) && !game::exists(first)))
    return;
  u.blip = game::blipAdd(game::exists(u.car) ? game::pos(u.car) : game::pos(first),
                         u.type == Type::Ems ? "blip_style_friendly" : "blip_style_cop_persistent", nullptr);
  colourBlip(u.blip, u.type);
}

bool onScreen(const Entity& e)
{
  float x = 0, y = 0;
  return game::screenPos(game::pos(e), &x, &y) && x > 0.f && x < 1.f && y > 0.f && y < 1.f;
}

// A car in your view: its middle, nose or tail on screen.
bool carOnScreen(const Vehicle& v)
{
  float x = 0, y = 0;
  for (float along : {0.f, 2.4f, -2.4f})
    if (game::screenPos(game::offset(v, 0.f, along, 0.6f), &x, &y))
      return true;
  return false;
}

bool pointOnScreen(Vector3 at)
{
  float x = 0, y = 0;
  return game::screenPos(game::vec(at.x, at.y, at.z + 1.f), &x, &y);
}

// The angle between two headings, 0 to 180 degrees.
float turnBetween(float a, float b)
{
  const float d = std::fabs(std::fmod(a - b, 360.f));
  return d > 180.f ? 360.f - d : d;
}

// Where P is as seen from CAR: metres to its right and ahead of it (behind: negative).
void seenFrom(const Vehicle& car, Vector3 p, float* right, float* ahead)
{
  const Vector3 o = game::pos(car), f = game::offset(car, 0.f, 1.f, 0.f), s = game::offset(car, 1.f, 0.f, 0.f);
  const float dx = p.x - o.x, dy = p.y - o.y;
  *right = dx * (s.x - o.x) + dy * (s.y - o.y);
  *ahead = dx * (f.x - o.x) + dy * (f.y - o.y);
}

// The car you're in, or the last one you were in: yours now, whoever's it was.
bool yours(const Vehicle& v)
{
  return game::exists(v) && (game::myVehicle() == v || contacts::lastVehicle() == v);
}

bool carUsable(const Unit& u)
{
  return game::exists(u.car) && !game::dead(u.car);
}

// In the unit's car, in their own seat (behind the wheel for the driver).
bool aboard(const Unit& u, const Member& m)
{
  return game::exists(u.car) && game::inVehicle(m.ped) && game::vehicleOf(m.ped) == u.car &&
         (m.seat != -1 || game::driverOf(u.car) == m.ped);
}

// Nobody else in this member's seat.
bool seatOpen(const Unit& u, const Member& m)
{
  if (m.seat != -1)
    return game::seatFree(u.car, m.seat);
  const Ped at = game::driverOf(u.car);
  return !game::exists(at) || at == m.ped;
}

// Told to get in their seat (out first when they sit in another one).
void board(const Unit& u, const Member& m, float pace)
{
  if (game::inVehicle(m.ped))
    game::leaveVehicle(m.ped);
  else
    game::enterVehicle(m.ped, u.car, m.seat, pace);
}

// The roadside halt the unit parked with is lifted, or the car stays held when its driver is told to drive.
void liftHalt(Unit& u, const Ped& driver)
{
  if (!u.halted)
    return;
  u.halted = false;
  game::unhalt(driver, u.car);
  if (game::exists(driver))
    game::ignoreWorld(driver, true); // (lifting the halt switches it off)
}

// The unit's people and car are taken out of the world where you can't see them; in your view they are let go
// instead, and go their own way. A car that is yours now is only let go.
void removeUnit(Unit& u)
{
  if (u.type == Type::Air)
    airlight::off();
  game::blipRemove(u.blip);
  const bool carThere = game::exists(u.car), mine = yours(u.car);
  const bool carSeen = carThere && game::distTo(u.car) < 350.f && carOnScreen(u.car);
  auto seen = [&](const Ped& p) {
    if (u.local)
      return true; // the game's own: back on patrol, wherever they are
    if (carThere && game::inVehicle(p) && game::vehicleOf(p) == u.car)
      return carSeen || mine;
    return onScreen(p) && game::distTo(p) < 200.f;
  };
  // EMS: the bag, and whoever rode to hospital with them.
  if (game::exists(u.bag) && onScreen(u.bag) && game::distTo(u.bag) < 80.f)
  {
    game::detach(u.bag);
    game::release(u.bag);
  }
  else if (u.bag.valid())
    game::removeObject(u.bag);
  u.bagState = 0;
  for (Ped& p : u.aboard)
  {
    game::unclaim(p);
    const auto held = std::find(g_toHospital.begin(), g_toHospital.end(), p);
    if (held != g_toHospital.end())
    {
      g_toHospital.erase(held);
      if (game::exists(p) && !game::dead(p) && duty::on() && u.stage == Stage::Leaving)
      {
        const std::string who = persona::name(p);
        transport::book(p, "hospital");
        radio::later(8.0, [who] {
          radio::unit("Backup unit", "Suspect's been seen to at the hospital. We're booking them in.");
          core::notify("%s was treated at hospital and booked. Arrest counted.", who.c_str());
        });
      }
    }
    if (!game::exists(p))
      continue;
    if (carThere && game::inVehicle(p) && game::vehicleOf(p) == u.car && !seen(p))
      game::removePed(p);
    else
      game::release(p);
  }
  u.aboard.clear();
  if (carThere)
  {
    elights::keep(u.car, false);
    if (!mine)
      game::siren(u.car, false);
  }
  int letGo = 0;
  for (Member& m : u.crew)
  {
    game::unclaim(m.ped);
    if (!game::exists(m.ped))
      continue;
    if (game::dead(m.ped))
    {
      game::release(m.ped);
      continue;
    }
    if (!seen(m.ped))
    {
      game::removePed(m.ped);
      continue;
    }
    ++letGo;
    if (carThere && !mine && game::driverOf(u.car) == m.ped)
    {
      liftHalt(u, m.ped);
      if (u.type == Type::Air) // (it was told to drive off down the road like a car)
      {
        if (game::has(kHeliChase))
          TASK::TASK_HELI_CHASE(m.ped, game::me(), game::vec(500.f, 500.f, 150.f));
      }
      else if (!offroad::leaving(u.car))
        game::driveWander(m.ped, u.car, 14.f, game::drive::kNormal); // drives on (the task is kept)
    }
    else if (game::inVehicle(m.ped) && !mine)
    {
      // a passenger: stays in their seat
    }
    else
    {
      if (game::inVehicle(m.ped))
        game::leaveVehicle(m.ped);
      else
      {
        game::clearTasks(m.ped, false);
        game::wander(m.ped);
      }
      game::ignoreWorld(m.ped, false);
    }
    game::release(m.ped);
  }
  if (carThere)
  {
    if (mine || carSeen || u.local)
      game::release(u.car);
    else
      game::removeVehicle(u.car);
  }
  if (u.local)
    core::log("backup: %s, one of the game's own, goes back to patrol (let go, not removed; %d of the crew%s)",
              kNames[int(u.type)], letGo, mine ? "; the car is yours now" : "");
  else if (letGo || mine || carSeen)
    core::log("backup: %s let go in your view (%d of the crew%s)", kNames[int(u.type)], letGo,
              mine ? "; the car is yours now" : "");
  u.crew.clear();
}

// TRUE when a vehicle other than SELF stands within R m of AT, as far as the game's nearby list tells (it reaches
// about 60 m round you), or another unit's car, wherever that is (two units moved in the same moment, 200 m from you, were
// put into each other).
bool occupied(Vector3 at, float r, const Vehicle& self)
{
  for (const Unit& u : g_units)
    if (u.car != self && game::exists(u.car) && game::dist2d(game::pos(u.car), at) < r)
      return true;
  for (const Vehicle& v : game::nearbyVehicles(80.f, 48))
    if (v != self && game::dist2d(game::pos(v), at) < r)
      return true;
  const Vehicle mine = game::myVehicle();
  return game::exists(mine) && mine != self && game::dist2d(game::pos(mine), at) < r;
}

// ---- How units drive ----
// This build's driving flags (game.h has them): 0 stop for cars, 1 stop for people, 2-5 steer round cars, empty
// vehicles, people and objects, 7 stop at lights, 9 use the oncoming lane, 19 shortcuts, 20 change lanes, 30 join the
// road in its direction.
// Code 3 was driven with game::drive::kRushed, which has neither "stop for cars" nor "stop for people": a unit that
// couldn't steer round what was in front of it drove into it. A unit responding Code 3 now brakes for what it can't
// get round and overtakes what it can (the oncoming lane too), and doesn't wait at lights. Code 2 drives as traffic
// does (lights and all) but steers round what stands in its lane.
// lpdfr.ini backup_style_code3 / backup_style_code2 (hex) change them; backup_chase_manners = 0 leaves the chase
// task as the game has it.
int g_style3 = 0x4018023F, g_style2 = 0x001040BF;
bool g_chaseManners = true, g_holdBuilt = false, g_settingsRead = false;
// Units drive in along the road you came by (backup_your_road); a Code 2 unit puts its lights on behind a traffic stop
// (backup_stop_lights).
bool g_yourRoad = true, g_stopLights = true;
// backup_dynamic: officers get out one by one, check in, spread out to keep watch, and units clear one at a time.
bool g_localUnits = true; // backup_local_units: a police car that is near already joins, before one is made
bool g_guard = true;   // backup_guard: one unit stays with a prisoner you walk away from
bool g_dynamic = true;
// Someone to fight or chase at the last tick; there was since the extra units last stood down; and calm since.
bool g_trouble = false, g_hot = false;
double g_coolSince = 0, g_nextCrowdWord = 0;
// The last officer who checked in with you, of any unit: when, and with which words.
double g_checkInAt = 0;
const char* g_checkInLine = "";
bool g_crewCall = false; // an officer went down with no ambulance out: their crew ask for one after this tick
double g_emsTold = 0;    // you asked for an ambulance and were told that one is coming
void readSettings();
// EMS (lpdfr.ini): ems_animations (medics kneel by a patient who is down), ems_bag (a medical bag carried from the
// ambulance and set down by the patient), ems_transport (the seriously hurt walk to the ambulance with a medic and are
// driven to hospital), ems_brief (a medic comes over and tells you what they did before they go), ems_line_up (at a
// traffic stop or with your car parked along the road, the ambulance pulls up in line behind it as backup does),
// units_board_in_view (a crew member who can't get back into their car is put in it even while you're looking,
// after half a minute; 0: only ever out of your sight).
bool g_emsAnim = true, g_emsBag = true, g_emsTransport = true, g_emsBrief = true, g_emsLineUp = true, g_boardInView = true;
float g_bagAt[3] = {0.30f, 0.05f, -0.50f}; // the bag in a medic's hand: right, forward, up of their middle

void readSettings()
{
  if (g_settingsRead)
    return;
  g_settingsRead = true;
  core::Ini ini;
  ini.load(core::iniPath());
  auto hex = [&](const char* key, int def) {
    const std::string text = ini.get(key);
    char* end = nullptr;
    const unsigned long v = std::strtoul(text.c_str(), &end, 16);
    return text.empty() || end == text.c_str() ? def : int(v);
  };
  g_style3 = hex("backup_style_code3", g_style3);
  g_style2 = hex("backup_style_code2", g_style2);
  g_chaseManners = ini.geti("backup_chase_manners", 1) != 0;
  g_holdBuilt = ini.geti("backup_hold_until_built", 0) != 0;
  g_yourRoad = ini.geti("backup_your_road", 1) != 0;
  g_stopLights = ini.geti("backup_stop_lights", 1) != 0;
  g_dynamic = ini.geti("backup_dynamic", 1) != 0;
  g_guard = ini.geti("backup_guard", 1) != 0;
  g_localUnits = ini.geti("backup_local_units", 1) != 0;
  g_emsAnim = ini.geti("ems_animations", 1) != 0;
  g_emsBag = ini.geti("ems_bag", 1) != 0;
  g_emsTransport = ini.geti("ems_transport", 1) != 0;
  g_emsBrief = ini.geti("ems_brief", 1) != 0;
  g_emsLineUp = ini.geti("ems_line_up", 1) != 0;
  g_boardInView = ini.geti("units_board_in_view", 1) != 0;
  g_bagAt[0] = ini.getf("ems_bag_right", g_bagAt[0]);
  g_bagAt[1] = ini.getf("ems_bag_forward", g_bagAt[1]);
  g_bagAt[2] = ini.getf("ems_bag_up", g_bagAt[2]);
  core::log("backup: driving styles %08X (Code 3) and %08X (Code 2); chase manners %s", unsigned(g_style3),
            unsigned(g_style2), g_chaseManners ? "on" : "off");
}

// The way a unit drives to where it's going. Each time it gets stuck the next way is tried (ATTEMPT counts them).
int styleFor(const Unit& u, int attempt)
{
  readSettings();
  if (u.code3)
    return attempt % 3 == 0 ? g_style3 : attempt % 3 == 1 ? game::drive::kRushed : game::drive::kNormal;
  return attempt % 3 == 0 ? g_style2 : attempt % 3 == 1 ? game::drive::kNormal : g_style3;
}

// Sets a car moving the way it faces (after it's put on a road: it would start from a standstill).
void pushAlong(const Vehicle& car, float speed)
{
  constexpr uint64_t kSetVelocity = 0x91692E90E3664484ull; // SET_ENTITY_VELOCITY(entity, vec3) (VISE: called in game)
  if (!game::exists(car) || !game::has(kSetVelocity))
    return;
  const Vector3 o = game::pos(car), f = game::offset(car, 0.f, 1.f, 0.f);
  ENTITY::SET_ENTITY_VELOCITY(car, game::vec((f.x - o.x) * speed, (f.y - o.y) * speed, (f.z - o.z) * speed));
}

using fleet::driveStraight;

// ---- The car units pull up behind ----
// Yours, standing still with you near it: on a traffic stop always (the cover unit's place is right behind your
// car), at any other scene when it's parked along a road (units line up behind it rather than stop in the lane
// beside you). Looked at twice a second.
Vehicle g_anchor;
bool g_anchorStop = false;
double g_anchorAt = 0;

void findAnchor(double now, bool force = false)
{
  if (!force && now < g_anchorAt)
    return;
  g_anchorAt = now + 0.5;
  const Vehicle was = g_anchor;
  g_anchor = Vehicle{};
  g_anchorStop = false;
  const Ped self = game::me();
  const Vehicle mine = contacts::lastVehicle();
  // (Once it is the car they line up behind it may creep on a little: a car still rolling to a stop was it and wasn't
  // it by turns, and the unit was given another drive each time.)
  if (!game::exists(mine) || game::dead(mine) || game::speed(mine) > (mine == was ? 4.f : 1.5f) || game::distTo(mine) > 45.f)
    return;
  if (game::inVehicle(self) && game::vehicleOf(self) != mine)
    return;
  const bool stop = game::exists(contacts::stoppedDriverNear(60.f));
  if (!stop)
  {
    Vector3 node;
    float h = 0.f;
    const Vector3 at = game::pos(mine);
    if (!fleet::roadAt(at, &node, &h) || game::dist2d(node, at) > 10.f)
      return;
    const float turn = turnBetween(h, game::heading(mine));
    if (std::min(turn, 180.f - turn) > 35.f)
      return; // across the road, or in a car park
  }
  g_anchor = mine;
  g_anchorStop = stop;
}

// How far behind the middle of the car it lines up behind this unit's place is: a car's length of room behind your
// car, then one place for each unit already in line.
float slotBack(const Unit& u, const Vehicle& anchor)
{
  const float mine = game::halfLength(anchor, 2.5f), theirs = game::halfLength(u.car, 2.6f);
  return mine + theirs + 3.5f + float(std::max(0, u.rank)) * (2.f * theirs + 3.f);
}

int freeRank(const Unit& self)
{
  for (int r = 0;; ++r)
  {
    bool used = false;
    for (const Unit& o : g_units)
      used = used || (&o != &self && o.rank == r && o.stage != Stage::Leaving);
    if (!used)
      return r;
  }
}

// A road point about BACK m behind CAR on the road it stands on, facing the way it faces: a unit put there drives
// up behind it, in its lane and the right way round. Out of your view, at least FROMME m from you, nothing on it.
bool spotBehind(const Vehicle& car, float back, float fromMe, const Vehicle& self, Vector3* out, float* heading)
{
  const float carH = game::heading(car);
  const Vector3 me = game::pos(game::me());
  // The road you drove there yourself, when it is known that far back: in your lane, and it leads to the place.
  readSettings();
  {
    Vector3 at, node;
    float h = 0.f;
    if (g_yourRoad && approach::behind(car, back, &at, &h) && fleet::roadAt(at, &node, nullptr) &&
        game::dist2d(node, at) < 14.f && game::dist2d(at, me) >= fromMe && !pointOnScreen(at) && !occupied(at, 6.f, self))
    {
      *out = game::vec(at.x, at.y, at.z - 0.5f);
      *heading = h;
      return true;
    }
  }
  for (float side : {0.f, -12.f, 12.f, -26.f, 26.f})
  {
    const Vector3 probe = game::offset(car, side, -back, 0.f);
    Vector3 at;
    float h = 0.f;
    if (!fleet::roadAt(probe, &at, &h) || game::dist2d(at, probe) > 15.f)
      continue;
    // A node's heading is one of its road's two directions: the one the car faces is taken. Another road (one
    // crossing behind the car) isn't.
    if (turnBetween(h, carH) > 90.f)
      h = std::fmod(h + 180.f, 360.f);
    if (turnBetween(h, carH) > 40.f)
      continue;
    float right = 0.f, ahead = 0.f;
    seenFrom(car, at, &right, &ahead);
    if (ahead > -back * 0.5f)
      continue; // the nearest node wasn't behind the car after all
    if (game::dist2d(at, me) < fromMe || pointOnScreen(at) || occupied(at, 6.f, self))
      continue;
    *out = at;
    *heading = h;
    return true;
  }
  return false;
}

// ---- Suspects in cars: how fast and which way they're going (from where they were half a second ago) ----
struct Track
{
  Ped ped;
  Vector3 at{}, vel{};
  double t = 0;
  bool known = false;
  // The road they have driven, a point every 12 m, the newest last: a unit left behind is put back on it.
  struct Crumb
  {
    Vector3 at{};
    float heading = 0.f, speed = 0.f;
  };
  std::vector<Crumb> trail;
};
std::vector<Track> g_tracks;

void trackRunners(double now)
{
  static double s_next = 0;
  if (now < s_next)
    return;
  s_next = now + 0.1;
  const std::vector<Ped> runners = pursuit::runnersAll();
  g_tracks.erase(std::remove_if(g_tracks.begin(), g_tracks.end(),
                                [&](const Track& t) { return std::find(runners.begin(), runners.end(), t.ped) == runners.end(); }),
                 g_tracks.end());
  for (const Ped& r : runners)
  {
    auto it = std::find_if(g_tracks.begin(), g_tracks.end(), [&](const Track& t) { return t.ped == r; });
    if (it == g_tracks.end())
    {
      Track t;
      t.ped = r;
      t.at = game::pos(r);
      t.t = now;
      g_tracks.push_back(t);
      continue;
    }
    const Vector3 at = game::pos(r);
    if (!game::inVehicle(r))
      it->trail.clear();
    else if (it->trail.empty() || game::dist2d(it->trail.back().at, at) >= 12.f)
    {
      if (!it->trail.empty() && game::dist2d(it->trail.back().at, at) > 80.f)
        it->trail.clear(); // moved by the game, not driven
      it->trail.push_back({at, game::heading(game::vehicleOf(r)), game::speed(game::vehicleOf(r))});
      if (it->trail.size() > 90)
        it->trail.erase(it->trail.begin());
    }
    const double dt = now - it->t;
    if (dt < 0.5)
      continue;
    it->vel = game::vec(float((at.x - it->at.x) / dt), float((at.y - it->at.y) / dt), 0.f);
    it->known = dt < 3.0;
    it->at = at;
    it->t = now;
  }
}

bool velocityOf(const Ped& p, Vector3* vel)
{
  for (const Track& t : g_tracks)
    if (t.ped == p && t.known)
    {
      *vel = t.vel;
      return true;
    }
  return false;
}

// A road point LEAD m ahead of a suspect's car on the road they're driving, facing the way they drive: a unit put
// there is passed by them and falls in behind (a unit joining from the next district), instead of trying to catch
// up from far behind. Not close to you, not in your view unless far off, and nothing on it. SPEED: what to set off with.
bool spotAhead(const Ped& runner, float lead, const Vehicle& self, Vector3* out, float* heading, float* speed)
{
  Vector3 vel;
  if (!velocityOf(runner, &vel))
    return false;
  const float s = std::sqrt(vel.x * vel.x + vel.y * vel.y);
  if (s < 8.f)
    return false;
  const Vector3 p = game::pos(runner), me = game::pos(game::me());
  const Vector3 probe = game::vec(p.x + vel.x / s * lead, p.y + vel.y / s * lead, p.z);
  Vector3 at;
  float h = 0.f;
  if (!fleet::roadAt(probe, &at, &h) || game::dist2d(at, probe) > 30.f)
    return false;
  // Game headings: 0 north (+y), 90 west (-x).
  float way = std::atan2(-vel.x, vel.y) * 57.29578f;
  if (way < 0.f)
    way += 360.f;
  if (turnBetween(h, way) > 90.f)
    h = std::fmod(h + 180.f, 360.f);
  if (turnBetween(h, way) > 35.f)
    return false; // a road across theirs
  const float fromMe = game::dist2d(at, me);
  if (fromMe < 120.f || (pointOnScreen(at) && fromMe < 220.f) || game::dist2d(at, p) < lead * 0.6f || occupied(at, 8.f, self))
    return false;
  *out = at;
  *heading = h;
  *speed = std::min(18.f, s * 0.5f);
  return true;
}

// SOUND: the siren sounds (responding Code 3, or after a runner); otherwise lights only.
void sirenUpkeep(Unit& u, double now, bool sound)
{
  if (!u.code3 || now < u.nextSiren || !game::exists(u.car))
    return;
  u.nextSiren = now + 2.0;
  if (!sound)
  {
    fleet::lightsOnly(u.car);
    return;
  }
  // The sound is a separate "muted" flag on the car: when the lights are on but it's silent, unmute again.
  constexpr uint64_t kSirenAudioOn = 0xC32047AEEAF9E21Bull, kMutedSirens = 0xA8F21F3C1960BF50ull;
  bool lit = game::has(kIsSirenOn) && VEHICLE::IS_VEHICLE_SIREN_ON(u.car) != FALSE;
  if (!lit) // AI driving can switch it off: on again (only when it is off)
  {
    game::siren(u.car, true);
    lit = game::has(kIsSirenOn) && VEHICLE::IS_VEHICLE_SIREN_ON(u.car) != FALSE;
  }
  const bool loud = game::has(kSirenAudioOn) && (vh::invoke<uint64_t>(kSirenAudioOn, u.car) & 0xFF);
  if (lit && !loud && game::has(kMutedSirens))
    vh::invoke<void>(kMutedSirens, u.car, FALSE);
  if (!u.sirenChecked && u.rolling && now - u.rolledAt > 3.0)
  {
    u.sirenChecked = true;
    constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull, kVehicleClass = 0xB9A1D69F41F0839Eull; // VISE
    const int law = game::has(kLawVehicle) ? int(vh::invoke<uint64_t>(kLawVehicle, u.car) & 0xFF) : -1;
    const int cls = game::has(kVehicleClass) ? int(vh::invoke<uint64_t>(kVehicleClass, u.car) & 0xFF) : -1;
    core::log("backup: %s 3 s in: lights %d, siren sound %d, law enforcement %d, class %d, light bar %d, lit %d",
              kNames[int(u.type)], lit ? 1 : 0, loud ? 1 : 0, law, cls, elights::lightBar(u.car), elights::lit(u.car) ? 1 : 0);
  }
}

// A unit that can't get through is never dropped on the scene: it's moved to a road `lo`-`hi` m from the
// target, at least `fromMe` m from you and not in front of your camera, and drives in from there. FALSE: none
// found (the unit just keeps driving).
bool relocateOutOfView(const Vehicle& car, Vector3 target, float lo, float hi, float fromMe, bool anyView = false)
{
  if (fleet::building(car))
    return false; // still taking its parts: moved once it's whole
  const Vector3 me = game::pos(game::me()), cam = game::camPos(), fwd = game::camForward();
  for (float dist : {(lo + hi) / 2.f, hi, lo + 10.f, hi - 20.f})
  {
    Vector3 at;
    float h = 0.f;
    if (!fleet::roadNear(target, dist, &at, &h))
      continue;
    const float ds = game::dist2d(at, target), dm = game::dist2d(at, me);
    if (ds < lo || ds > hi + 30.f || dm < fromMe)
      continue;
    const float dx = at.x - cam.x, dy = at.y - cam.y;
    const float len = std::max(1.f, std::sqrt(dx * dx + dy * dy));
    if (!anyView && (dx * fwd.x + dy * fwd.y) / len > 0.5f && dm < 250.f)
      continue; // you'd see it appear
    if (game::dist2d(game::pos(car), target) < ds + 20.f)
      return false; // it's no further back than that already
    if (occupied(at, 6.f, car))
      continue; // never onto another car
    game::teleport(car, game::vec(at.x, at.y, at.z + 0.5f));
    game::setHeading(car, h);
    core::log("backup: a stuck unit was moved to a road %.0f m from where it's going (%.0f m from you)", ds, dm);
    return true;
  }
  return false;
}

// The same for a unit that pulls up behind your car: onto your car's own road BACK m behind it, facing its way.
bool moveBehind(const Unit& u, const Vehicle& anchor, float back)
{
  if (fleet::building(u.car))
    return false;
  Vector3 at;
  float h = 0.f;
  if (!spotBehind(anchor, back, std::min(40.f, back * 0.6f), u.car, &at, &h))
    return false;
  game::teleport(u.car, game::vec(at.x, at.y, at.z + 0.5f));
  game::setHeading(u.car, h);
  pushAlong(u.car, 6.f);
  core::log("backup: %s moved onto your car's road %.0f m behind it, out of sight", kNames[int(u.type)],
            game::dist2d(at, game::pos(anchor)));
  return true;
}

// The chase task's manners: it stays 12 m behind them (25 m left it dropping back at every bend), and it doesn't ram
// or spin the suspect out. The flags are GTA V's numbers for the chase task (8 can't ram, 16 can't spin out); this build's
// own table hasn't been read, so they're a best reading: backup_chase_manners = 0 in lpdfr.ini leaves them out.
void chaseManners(const Ped& driver)
{
  readSettings();
  constexpr uint64_t kIdealDistance = 0x5341B1229C649BD0ull, kChaseFlag = 0xC9F2CE183399A553ull;
  if (game::has(kIdealDistance))
    TASK::SET_TASK_VEHICLE_CHASE_IDEAL_PURSUIT_DISTANCE(driver, 12.f);
  if (g_chaseManners && game::has(kChaseFlag))
    for (int flag : {8, 16})
      TASK::SET_TASK_VEHICLE_CHASE_BEHAVIOR_FLAG(driver, flag, TRUE);
}

// Ways of driving after a car. The game's own chase task left units standing in the road (in every log: 200 m further
// behind 8 s after it was given, from full speed), so it comes last. A way that leaves a unit hardly moving while the
// suspect gets away is changed for the next one, and units start with the way that failed least.
const char* const kWays[] = {"follow mission", "follow task", "drive ahead of them", "chase task"};
constexpr int kWayCount = 4;
int g_wayFailed[kWayCount] = {};

bool chaseBy(int way, Unit& u, const Ped& driver, const Ped& runner, float speed)
{
  switch (way)
  {
  case 0:
    return game::driveFollow(driver, u.car, runner, speed, g_style3, 10.f);
  case 1:
  {
    constexpr uint64_t kFollow = 0xF9D91C4903ABA560ull;
    if (!game::has(kFollow) || !game::inVehicle(runner))
      return false;
    TASK::TASK_VEHICLE_FOLLOW(driver, u.car, game::vehicleOf(runner), speed, Hash(g_style3), 10, FALSE);
    return true;
  }
  case 2:
  {
    // Where they'll be in a few seconds, on the road.
    Vector3 to = game::pos(runner), vel{}, node{};
    if (velocityOf(runner, &vel))
      to = game::vec(to.x + vel.x * 6.f, to.y + vel.y * 6.f, to.z);
    if (fleet::roadAt(to, &node, nullptr) && game::dist2d(node, to) < 60.f)
      to = node;
    return game::driveTo(driver, u.car, to, speed, g_style3, 5.f);
  }
  default:
    if (!game::driveChase(driver, u.car, runner))
      return false;
    chaseManners(driver);
    return true;
  }
}

// The road the suspect drove, driven after them: the driver steers at a point about a second ahead on it, given again
// every 0.3 s (VISE followed a moving target 1.2 m behind that way in game). No route is planned, so nothing makes the
// car brake and set off again. Not faster through a bend than the suspect took it and a bit. What it can't reach by
// its own engine it is helped to (HELP m/s each second). FALSE: too far from that road, or facing the wrong way.
bool driveTrail(Unit& u, const Ped& driver, const Ped& runner, float want, float d, double now)
{
  constexpr uint64_t kForward = 0x60ED09180606D50Bull, kWheels = 0xD69AB11FF2A2EE6Aull;
  constexpr float kHelp = 6.f;
  const auto t = std::find_if(g_tracks.begin(), g_tracks.end(), [&](const Track& k) { return k.ped == runner; });
  if (t == g_tracks.end() || t->trail.size() < 3)
    return false;
  const Vector3 here = game::pos(u.car);
  const float ours = game::speed(u.car), theirs = game::speed(game::vehicleOf(runner));
  size_t at = 0;
  float best = 1e9f;
  for (size_t i = 0; i < t->trail.size(); ++i) // (the newest of two as near: they may have come this way twice)
  {
    const float off = game::dist2d(t->trail[i].at, here);
    if (off <= best && std::fabs(t->trail[i].at.z - here.z) < 6.f)
      best = off, at = i;
  }
  if (best > (u.onTrail ? 35.f : 20.f) || turnBetween(game::heading(u.car), t->trail[at].heading) > (u.onTrail ? 100.f : 60.f))
    return false;
  // The point ahead, and how fast the road there was driven.
  const float lead = std::max(10.f, std::min(38.f, ours * 1.0f)), look = lead + ours * 1.2f;
  Vector3 to = game::pos(runner), from = t->trail[at].at;
  float along = 0.f, limit = 99.f;
  bool found = false;
  for (size_t i = at + 1; i < t->trail.size() && along < look; ++i)
  {
    const float step = game::dist2d(from, t->trail[i].at);
    if (!found && along + step >= lead && step > 0.1f)
    {
      const float f = (lead - along) / step;
      const Vector3 b = t->trail[i].at;
      to = game::vec(from.x + (b.x - from.x) * f, from.y + (b.y - from.y) * f, from.z + (b.z - from.z) * f);
      found = true;
    }
    along += step;
    from = t->trail[i].at;
    limit = std::min(limit, std::max(9.f, t->trail[i].speed * 1.15f + 3.f));
  }
  float speed = std::min(want, limit);
  if (d < 16.f)
    speed = std::min(speed, std::max(0.f, theirs - (d < 10.f ? 2.f : 0.f)));
  // Something in front: your car and the other units are followed, what is slower is steered round.
  const Vector3 f = game::offset(u.car, 0.f, 1.f, 0.f), r = game::offset(u.car, 1.f, 0.f, 0.f);
  bool blocked = false;
  auto ahead = [&](const Vehicle& v, bool follow) {
    if (!game::exists(v) || v == u.car)
      return;
    const Vector3 p = game::pos(v);
    const float x = p.x - here.x, y = p.y - here.y;
    const float front = x * (f.x - here.x) + y * (f.y - here.y), side = x * (r.x - here.x) + y * (r.y - here.y);
    if (front < 2.f || front > 9.f + ours * 0.8f || std::fabs(side) > 2.4f || std::fabs(p.z - here.z) > 3.f)
      return;
    const float s = game::speed(v);
    if (s > ours + 1.f)
      return;
    blocked = true;
    if (follow)
      speed = std::min(speed, front < 11.f ? std::max(0.f, s - 2.f) : s + (front - 11.f) * 0.5f);
    else
    {
      const float go = side > 0.f ? -3.6f : 3.6f;
      to = game::vec(to.x + (r.x - here.x) * go, to.y + (r.y - here.y) * go, to.z);
      speed = std::min(speed, std::max(7.f, std::min(ours, s + front * 0.7f)));
    }
  };
  const Vehicle mine = game::inVehicle(game::me()) ? game::myVehicle() : Vehicle{};
  ahead(mine, true);
  for (const Unit& o : g_units)
    if (&o != &u)
      ahead(o.car, true);
  const Vehicle theirCar = game::vehicleOf(runner);
  if (game::distTo(u.car) < 200.f)
    for (const Vehicle& v : game::nearbyVehicles(200.f, 48))
      if (v != mine && v != theirCar && std::none_of(g_units.begin(), g_units.end(), [&](const Unit& o) { return o.car == v; }))
        ahead(v, false);
  u.chaseCruise = speed;
  if (!u.onTrail || now - u.trailAt >= 0.3)
  {
    u.trailAt = now;
    if (speed < 1.f)
      game::brake(driver, u.car, 600);
    else if (!driveStraight(driver, u.car, to, speed))
      return false;
  }
  // Helped up to that speed, wheels on the road and facing where it goes.
  const double dt = std::min(0.3, now - u.helpAt);
  u.helpAt = now;
  const float tx = to.x - here.x, ty = to.y - here.y, tl = std::max(0.1f, std::sqrt(tx * tx + ty * ty));
  const bool facing = (tx * (f.x - here.x) + ty * (f.y - here.y)) / tl > 0.82f;
  const bool down = !game::has(kWheels) || VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(u.car) != FALSE;
  if (facing && down && !blocked && speed > ours + 1.f && game::has(kForward))
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(
        u.car, now < u.pushUntil ? std::max(ours, std::min(speed, u.pushSpeed)) : ours + std::min(speed - ours, float(kHelp * dt)), FALSE);
  return true;
}

// Another speed for the drive a unit is on. Not by a new task: every new one makes the car brake to nothing and set off
// again (75 km/h, then 9, at 90 m from you). FALSE: it drives much faster than it was told to and isn't slowing down (looked
// at all the way in: one that had only just set off is slow enough at first), so it takes a new task after all. When the game
// has never taken a slower speed that way, every one is a new task, as it was.
bool pace(Unit& u, const Ped& driver, float want, double now)
{
  constexpr uint64_t kCruiseSpeed = 0x82CE26F7A3647B42ull; // (what game::cruiseSpeed calls)
  static int s_took = 0, s_not = 0;
  const float ours = game::speed(u.car);
  if (std::fabs(want - u.cruise) > 0.5f)
  {
    if (want < u.cruise && (!game::has(kCruiseSpeed) || (s_took == 0 && s_not >= 2)))
      return false;
    if (u.pacedAt != 0 && ours < u.pacedFrom - 2.f)
      u.pacedAt = 0; // slowing down as told, and to go slower still: counted from here
    u.cruise = want;
    game::cruiseSpeed(driver, want);
  }
  if (ours < u.cruise + 5.f)
  {
    if (u.pacedAt != 0 && ++s_took <= 5)
      core::log("backup: %s slowed down from %.0f to %.0f km/h in %.1f s without a new drive", kNames[int(u.type)], u.pacedFrom * 3.6f,
                ours * 3.6f, now - u.pacedAt);
    u.pacedAt = 0;
    return true;
  }
  if (u.pacedAt == 0)
    u.pacedAt = now, u.pacedFrom = ours;
  const double since = now - u.pacedAt;
  if (now - u.taskedAt < 3.0 || since < 1.0 || (ours < u.pacedFrom - 2.f && since < 3.0))
    return true;
  core::log("backup: %s told to drive %.0f km/h still does %.0f after %.1f s (it did %.0f): a new drive instead", kNames[int(u.type)],
            u.cruise * 3.6f, ours * 3.6f, since, u.pacedFrom * 3.6f);
  s_not += ours > u.pacedFrom - 2.f ? 1 : 0;
  u.pacedAt = 0;
  return false;
}

// After someone who drives themselves (you, the ambulance): the task is given once and follows them by itself. Sent to where
// they were every few seconds, the car braked and set off again each time.
void followCar(Unit& u, const Ped& driver, const Ped& who, float top, int style, float behind, double now)
{
  const float d = game::dist(game::pos(u.car), game::pos(who)), ours = game::speed(u.car);
  const float theirs = game::inVehicle(who) ? game::speed(game::vehicleOf(who)) : 0.f;
  const float want = d > 90.f ? top : std::min(top, std::max(9.f, theirs + (d > 40.f ? 6.f : 0.f)));
  const bool on = u.followAt > 0 && u.followAt == u.taskedAt;
  // Standing for a while and left behind (not just at a light), or told to go faster and still at the speed it was sent off
  // with: given afresh.
  if (!on || ours > 1.5f || d < behind + 25.f)
    u.stoodSince = 0;
  else if (u.stoodSince == 0)
    u.stoodSince = now;
  if (!on || d < 60.f || u.cruise < u.followGave + 4.f || ours < 1.5f || ours > u.followGave + 2.f)
    u.pacedAt = 0;
  else if (u.pacedAt == 0)
    u.pacedAt = now;
  const bool stands = u.stoodSince > 0 && now - u.stoodSince > 10.0, slow = u.pacedAt > 0 && now - u.pacedAt > 5.0;
  if (!on || stands || slow)
  {
    if (slow)
      core::log("backup: %s told to drive %.0f km/h still does %.0f, %.0f m behind: a new drive instead", kNames[int(u.type)],
                u.cruise * 3.6f, ours * 3.6f, d);
    if (!game::driveFollow(driver, u.car, who, want, style, behind))
      game::driveTo(driver, u.car, game::pos(who), want, style, behind);
    u.stalls += stands ? 1 : 0; // (another way of driving the next time)
    u.followAt = u.taskedAt = now;
    u.cruise = u.followGave = want;
    u.pacedAt = u.stoodSince = 0;
  }
  else if (std::fabs(want - u.cruise) > 1.5f)
  {
    game::cruiseSpeed(driver, want);
    u.cruise = want;
  }
}

// After a runner in a car, several times a second. The task is given once for each target and kept (a new one brakes the car);
// how fast it drives goes with how far behind it is.
void chase(Unit& u, const Ped& driver, const Ped& runner, double now)
{
  readSettings();
  const float d = game::dist(game::pos(u.car), game::pos(runner));
  const float theirs = game::speed(game::vehicleOf(runner)), ours = game::speed(u.car);
  const float want = std::min(55.f, d > 120.f ? std::max(30.f, theirs + 16.f) : d > 50.f ? std::max(22.f, theirs + 9.f)
                                    : d > 20.f ? std::max(12.f, theirs + 3.f) : std::max(6.f, theirs));
  const bool trailed = u.onTrail && u.chaseTarget == runner;
  u.onTrail = driveTrail(u, driver, runner, want, d, now);
  if (u.onTrail != trailed)
    core::log("backup: %s %s, %.0f m behind them", kNames[int(u.type)],
              u.onTrail ? "is on the road the suspect drove and follows it" : "is off the suspect's road: by its own route", d);
  fleet::watchDrive(u.car, driver, kNames[int(u.type)], u.onTrail ? u.chaseCruise : want, now);
  if (now - u.chaseSaidAt > 10.0)
  {
    u.chaseSaidAt = now;
    core::log("backup: %s in the chase by '%s': %.0f m behind, %.0f km/h (asked for %.0f), the suspect %.0f km/h",
              kNames[int(u.type)], u.onTrail ? "their road" : kWays[std::max(0, u.chaseWay)], d, ours * 3.6f,
              (u.onTrail ? u.chaseCruise : want) * 3.6f, theirs * 3.6f);
  }
  if (u.onTrail)
  {
    u.chaseTarget = runner;
    u.chaseSlow = 0;
    return;
  }
  const bool fresh = u.chaseTarget != runner || trailed;
  if (u.chaseWay < 0)
    u.chaseWay = int(std::min_element(g_wayFailed, g_wayFailed + kWayCount) - g_wayFailed);
  // Hardly moving, a good way behind, while they drive on: it doesn't work.
  const bool slow = !fresh && now - u.chaseAt > 4.0 && d > 45.f && theirs > 8.f && ours < std::max(3.f, theirs * 0.35f);
  if (!slow)
    u.chaseSlow = 0;
  else if (now - u.slowTick >= 1.0)
    ++u.chaseSlow, u.slowTick = now;
  const bool failed = u.chaseSlow >= 4;
  if (failed)
  {
    ++g_wayFailed[u.chaseWay];
    const int next = (u.chaseWay + 1) % kWayCount;
    core::log("backup: %s hardly moves by '%s' (%.0f km/h, the suspect %.0f km/h and %.0f m ahead): '%s' next",
              kNames[int(u.type)], kWays[u.chaseWay], ours * 3.6f, theirs * 3.6f, d, kWays[next]);
    u.chaseWay = next;
  }
  const bool again = u.chaseWay == 2 && now - u.chaseAt > 5.0; // (a point: a new one as they drive on)
  if (fresh || failed || again)
  {
    for (int i = 0; i < kWayCount && !chaseBy(u.chaseWay, u, driver, runner, want); ++i)
      u.chaseWay = (u.chaseWay + 1) % kWayCount;
    PED::SET_PED_KEEP_TASK(driver, TRUE);
    if (fresh)
      core::log("backup: %s chasing the suspect's car by '%s', %.0f m behind it", kNames[int(u.type)], kWays[u.chaseWay], d);
    u.chaseTarget = runner;
    u.chaseAt = now;
    u.chaseSlow = 0;
    u.chaseCruise = want;
  }
  else if (u.chaseWay != 3 && std::fabs(want - u.chaseCruise) > 1.5f)
  {
    game::cruiseSpeed(driver, want);
    u.chaseCruise = want;
  }
}

bool repositionForPursuit(const Vehicle& car, Vector3 suspect)
{
  return relocateOutOfView(car, suspect, 150.f, 300.f, 120.f);
}

// A pursuit unit left far behind joins again from ahead: on the suspect's road in front of them, already moving.
bool joinAhead(Unit& u, const Ped& runner)
{
  if (fleet::building(u.car))
    return false;
  Vector3 vel;
  if (!velocityOf(runner, &vel))
    return false;
  const float s = std::sqrt(vel.x * vel.x + vel.y * vel.y);
  for (float lead : {std::max(150.f, std::min(320.f, s * 5.f)), 240.f, 180.f})
  {
    Vector3 at;
    float h = 0.f, speed = 0.f;
    if (!spotAhead(runner, lead, u.car, &at, &h, &speed))
      continue;
    game::teleport(u.car, game::vec(at.x, at.y, at.z + 0.5f));
    game::setHeading(u.car, h);
    pushAlong(u.car, speed);
    u.letPass = true;
    u.letPassAt = 0;
    core::log("backup: %s joins the pursuit again from ahead: on the suspect's road %.0f m in front of them (%.0f m from "
              "you), doing %.0f km/h",
              kNames[int(u.type)], game::dist2d(at, game::pos(runner)), game::dist2d(at, game::pos(game::me())),
              speed * 3.6f);
    return true;
  }
  return false;
}

// A pursuit unit that dropped back is put on the road the suspect has just driven, 50 to 300 m behind them, facing
// their way and at their speed: the nearest such place you can't see (behind you, when you're the one on their tail).
bool rejoinBehind(Unit& u, const Ped& runner)
{
  if (fleet::building(u.car))
    return false;
  const auto t = std::find_if(g_tracks.begin(), g_tracks.end(), [&](const Track& k) { return k.ped == runner; });
  if (t == g_tracks.end() || !t->known || t->trail.size() < 5)
    return false;
  const float s = std::sqrt(t->vel.x * t->vel.x + t->vel.y * t->vel.y);
  const Vector3 now = game::pos(runner), me = game::pos(game::me());
  const float off = game::dist2d(game::pos(u.car), now);
  Vector3 last = now;
  float back = 0.f;
  for (size_t i = t->trail.size(); i-- > 0;)
  {
    const Track::Crumb& c = t->trail[i];
    back += game::dist2d(last, c.at);
    last = c.at;
    if (back < 50.f)
      continue;
    if (back > 300.f || back > off - 40.f)
      return false; // no nearer than it is already
    const float fromMe = game::dist2d(c.at, me);
    if (fromMe < 40.f || (fromMe < 300.f && pointOnScreen(c.at)) || occupied(c.at, 8.f, u.car))
      continue;
    bool taken = false; // (occupied looks round you only)
    for (const Unit& o : g_units)
      taken = taken || (&o != &u && game::exists(o.car) && game::dist2d(game::pos(o.car), c.at) < 12.f);
    if (taken)
      continue;
    game::teleport(u.car, game::vec(c.at.x, c.at.y, c.at.z + 0.2f));
    game::setHeading(u.car, c.heading);
    float speed = std::max(10.f, std::min(38.f, s));
    if (fromMe < 120.f) // coming up behind you: not into the back of you when you have slowed down
      speed = std::min(speed, std::max(10.f, game::speed(game::inVehicle(game::me()) ? Entity(game::myVehicle()) : Entity(game::me())) + 8.f));
    pushAlong(u.car, speed);
    u.pushSpeed = speed; // (kept up for a moment: the car lost it as it landed)
    u.pushUntil = core::now() + 1.0;
    u.letPass = false;
    u.letPassAt = 0;
    core::log("backup: %s catches up out of your sight: from %.0f m behind the suspect to %.0f m (%.0f m from you), doing "
              "%.0f km/h",
              kNames[int(u.type)], off, back, fromMe, speed * 3.6f);
    return true;
  }
  return false;
}

// Every tick of a chase by car. More power the further it has dropped back, and a push along out of your sight; left
// 110 m behind for 3 s (or 220 m at all), it's brought up again out of your sight, once in 8 s at most. TRUE when it
// was moved: where it was a moment ago no longer counts.
bool keepUp(Unit& u, const Ped& runner, double now)
{
  if (u.letPass || !game::exists(u.car) || !game::inVehicle(runner))
  {
    u.lagSince = 0;
    return false;
  }
  const float d = game::dist(game::pos(u.car), game::pos(runner));
  const bool seen = game::distTo(u.car) < 300.f && carOnScreen(u.car);
  const float theirs = game::speed(game::vehicleOf(runner)), ours = game::speed(u.car);
  if (!u.onTrail && !seen && d > 45.f && ours > 8.f && ours < std::min(42.f, theirs + 5.f) && now >= u.nextPush)
  {
    u.nextPush = now + 0.25;
    const Vector3 at = game::pos(u.car), to = game::pos(runner), f = game::offset(u.car, 0.f, 1.f, 0.f);
    if ((f.x - at.x) * (to.x - at.x) + (f.y - at.y) * (to.y - at.y) > 0.7f * d) // (facing them, not on its way round)
      pushAlong(u.car, ours + 1.f);
  }
  if (d < 110.f)
  {
    u.lagSince = 0;
    return false;
  }
  if (u.lagSince == 0)
    u.lagSince = now;
  if (seen || now - u.movedAt < 8.0 || (d < 220.f && now - u.lagSince < 3.0))
    return false;
  const bool moved = rejoinBehind(u, runner) ||
                     (d > 280.f && now - u.movedAt > 15.0 &&
                      (joinAhead(u, runner) || repositionForPursuit(u.car, game::pos(runner))));
  if (!moved)
  {
    u.lagSince = now; // nowhere out of your sight just now: looked for again in 3 s
    if (d >= 220.f)
      u.movedAt = now - 7.0; // (in one)
    return false;
  }
  u.movedAt = u.progressAt = now;
  u.best = 1e9f;
  u.lagSince = 0;
  u.chaseTarget = Ped{}; // the chase task afresh from there
  u.nextTask = now;
  ++u.broughtClose;
  return true;
}

// ---- EMS: the medical bag ----
// A first-aid bag (prop_am_com_bag_firstaid_01a, one of the game's own props: levels/americas/props/interiors/
// am_medical.rpf) is made with the ambulance, out of sight, and stowed in it (fixed to it, inside the body). On
// scene a medic carries it (fixed beside their hand: this build's hand bone isn't known, so it doesn't swing with
// the arm), sets it down by the patient (let go, it drops the last half metre) and picks it up again before they go.
// Made on the builder fiber (the game takes a few frames to make a prop). lpdfr.ini ems_bag = 0: no bag.
void makeBag(Unit& u)
{
  const uint64_t key = game::modelKey("prop_am_com_bag_firstaid_01a");
  const bool loaded = game::loadModel(key, 3000);
  const Vector3 stow = game::vec(0.f, -1.2f, 0.4f);
  Entity bag;
  const bool made = game::createObject(key, game::offset(u.car, stow.x, stow.y, stow.z), &bag);
  game::releaseModel(key);
  if (!made)
  {
    core::log("ems: no medical bag: the game wouldn't make prop_am_com_bag_firstaid_01a (model %s)",
              loaded ? "loaded" : "not loaded in 3 s");
    return;
  }
  game::keep(bag);
  game::attach(bag, u.car, stow, 0.f);
  u.bag = bag;
  u.bagState = 1;
  core::log("ems: medical bag %s made and stowed in the ambulance (fixed to it: %s)", game::ref(bag).c_str(),
            game::attached(bag) ? "yes" : "no");
}

// Who carries the bag: the medic riding beside the driver (the driver when alone).
Member* bagCarrier(Unit& u)
{
  return u.crew.empty() ? nullptr : &u.crew.back();
}

void bagToHand(Unit& u, const char* why)
{
  Member* c = bagCarrier(u);
  if (!c || !game::exists(u.bag) || !game::exists(c->ped))
    return;
  game::detach(u.bag);
  game::attach(u.bag, c->ped, game::vec(g_bagAt[0], g_bagAt[1], g_bagAt[2]), 0.f);
  u.bagState = 2;
  core::log("ems: bag in the medic's hand (%s; fixed to them: %s)", why, game::attached(u.bag) ? "yes" : "no");
}

void bagDown(Unit& u)
{
  if (!game::exists(u.bag))
    return;
  game::detach(u.bag);
  u.bagState = 3;
  core::log("ems: bag set down by the patient");
}

// ---- Making a unit ----
// Where it comes from and what it's made of are worked out at once, on the main script (no waiting). The car and
// its crew are then made on the builder fiber (fleet::inBackground): making them waits a few frames each, and while
// the main script waited the HUD wasn't drawn (it blinked off for a third of a second with every unit).
// The car is built as your patrol car is, by the same function: fleet::spawnVehicle, and fleet::upkeep puts the
// agency's parts on it (never as a ready-made look: a car that wears one loses its speed twice a second).
struct Plan
{
  Type type = Type::Patrol3;
  bool forPursuit = false;
  int gen = 0;
  Vector3 at{};
  float heading = 0.f, joinSpeed = 0.f, away = 0.f;
  const char* from = "";
  std::vector<fleet::Model> models;
  std::vector<std::vector<std::string>> crew;
  std::string presetKey, code;
  double askedAt = 0;
};
// Units ordered and not yet made (they count as units: two calls in a row can't both take the last place). GEN goes
// up whenever every unit is cleared: a unit still being made then is taken apart instead of joining.
// (The medics have their own: police units are called off while an ambulance being made still comes.)
int g_gen = 0, g_genEms = 0, g_ordersPolice = 0, g_ordersEms = 0, g_ordersAir = 0;

int genOf(Type t)
{
  return t == Type::Ems ? g_genEms : g_gen;
}

int& ordersOf(Type t)
{
  return t == Type::Ems ? g_ordersEms : t == Type::Air ? g_ordersAir : g_ordersPolice;
}

void build(const Plan& p)
{
  auto finished = [&] {
    if (p.gen != genOf(p.type))
      return; // cleared meanwhile: the count was set to zero then
    int& orders = ordersOf(p.type);
    orders = std::max(0, orders - 1);
  };
  // One car takes its parts at a time: with a unit's car still being built, this one waits its turn (the builder
  // can wait; the main script goes on).
  if (fleet::builderRunning())
    for (int i = 0; i < 100 && p.gen == genOf(p.type); ++i)
    {
      bool busy = false;
      for (const Unit& o : g_units)
        busy = busy || (game::exists(o.car) && fleet::building(o.car));
      if (!busy)
        break;
      WAIT(50);
    }
  // Another unit still stands where this one is to start (two sent for within seconds get the same place, and the first
  // waits there for the ground to load): it drives off first. If it doesn't, this one starts from another road.
  Vector3 at = p.at;
  float heading = p.heading;
  bool elsewhere = false;
  auto unitAt = [](Vector3 spot) {
    return std::any_of(g_units.begin(), g_units.end(), [&](const Unit& o) {
      return game::exists(o.car) && game::dist(game::pos(o.car), spot) < 9.f;
    });
  };
  if (p.type != Type::Air && unitAt(at))
  {
    if (fleet::builderRunning())
      for (int i = 0; i < 120 && unitAt(at) && p.gen == genOf(p.type); ++i)
        WAIT(50);
    if (unitAt(at))
      for (int i = 0; i < 4 && !elsewhere; ++i)
      {
        Vector3 other; // (out of your sight, as the first was)
        float h = 0.f;
        if (!fleet::awaySpot(game::pos(game::me()), 110.f, 170.f, 70.f, &other, &h) || unitAt(other))
          continue;
        at = other;
        heading = h;
        elsewhere = true;
      }
    core::log("backup: another unit stood where %s was to start: %s", kNames[int(p.type)],
              elsewhere ? "it starts from another road" : unitAt(at) ? "no other place for it" : "it waited for that one to drive off");
  }
  const double t0 = core::now();
  Unit u;
  u.type = p.type;
  u.code3 = p.type != Type::Patrol2;
  u.pursuitUnit = p.forPursuit;
  u.joinSpeed = elsewhere ? 0.f : p.joinSpeed; // (not on the suspect's road any more)
  u.letPass = u.joinSpeed > 0.f;
  u.car = fleet::spawnVehicle(p.models, at, heading, p.presetKey, p.code);
  const double carMs = (core::now() - t0) * 1000.0;
  if (p.gen != genOf(p.type))
  {
    if (game::exists(u.car))
      game::removeVehicle(u.car);
    return;
  }
  if (!game::exists(u.car))
  {
    core::log("backup: no vehicle could be made for %s", kNames[int(p.type)]);
    core::notify("Dispatch: %s can't come after all.", kNames[int(p.type)]);
    finished();
    return;
  }
  game::keep(u.car);
  if (p.type == Type::Air)
    airlight::fit(u.car);
  // lpdfr.ini backup_hold_until_built = 1: hidden and still where it was made until every part is on, as your patrol
  // car is. Off unless asked for: the whole-car preset has nearly every part on in the frame the car is made (128 of
  // 130 in the log, the last two a second or two later), the car is 70 m+ away and out of sight, and a car held in
  // a traffic lane without collision for three seconds can have traffic inside it when it's let go.
  readSettings();
  if (g_holdBuilt && p.type != Type::Air)
    fleet::holdUntilBuilt(u.car);
  static const int seats[] = {-1, 0, 1, 2, 3, 4};
  const int room = game::passengerSeats(u.car); // (-1: the game can't say)
  for (size_t i = 0; i < p.crew.size(); ++i)
  {
    if (room >= 0 && seats[i % 6] >= room)
    {
      // SWAT in a patrol car, the van couldn't be made: nobody on a seat that isn't there.
      core::log("backup: %s's car has %d seat(s) besides the driver's: a crew of %d, not %d", kNames[int(p.type)], room, int(i),
                int(p.crew.size()));
      break;
    }
    Ped ped = fleet::spawnPed(p.crew[i], game::offset(u.car, -3.f, float(i), 0.f), heading);
    if (p.gen != genOf(p.type) || !game::exists(u.car))
    {
      // Cleared (or the car lost) while this one was being made: all of it goes.
      if (game::exists(ped))
        game::removePed(ped);
      removeUnit(u);
      finished();
      return;
    }
    if (!game::exists(ped) && police(p.type) && p.type != Type::Air)
    {
      // Never one officer alone in a car: anyone else of the department instead.
      core::log("backup: officer %d of the crew couldn't be made: another one instead", int(i) + 1);
      ped = fleet::spawnPed(duty::streetOfficers(p.code, false), game::offset(u.car, -3.f, float(i), 0.f), heading);
      if (p.gen != genOf(p.type) || !game::exists(u.car))
      {
        if (game::exists(ped))
          game::removePed(ped);
        removeUnit(u);
        finished();
        return;
      }
    }
    if (!game::exists(ped))
      continue;
    Member m;
    m.ped = ped;
    m.seat = seats[i % 6];
    m.slot = g_nextSlot++;
    game::keep(ped);
    game::claim(ped);
    game::ignoreWorld(ped, true);
    game::seatIn(ped, u.car, m.seat);
    if (police(p.type))
    {
      game::armBasic(ped);
      game::setAccuracy(ped, p.type == Type::Swat ? career::swatAccuracy() : 45);
    }
    u.crew.push_back(m);
  }
  if (u.crew.empty())
  {
    game::removeVehicle(u.car);
    core::log("backup: no crew could be made for %s", kNames[int(p.type)]);
    core::notify("Dispatch: %s can't come after all.", kNames[int(p.type)]);
    finished();
    return;
  }
  if (p.type == Type::Ems && g_emsBag)
  {
    makeBag(u);
    if (p.gen != genOf(p.type) || !game::exists(u.car))
    {
      removeUnit(u); // cleared while the bag was being made
      finished();
      return;
    }
  }
  // The driver couldn't be made: the first of the others takes the wheel (as a passenger they'd never set off).
  if (u.crew.front().seat != -1)
  {
    u.crew.front().seat = -1;
    game::seatIn(u.crew.front().ped, u.car, -1);
  }
  const double now = core::now();
  core::log("backup: made in %.0f ms %s (car %.0f ms, crew of %d), %.1f s after the call", (now - t0) * 1000.0,
            fleet::builderRunning() ? "on the builder fiber" : "on the main script", carMs, int(u.crew.size()),
            now - p.askedAt);
  game::engine(u.car, true);
  if (u.code3)
  {
    game::siren(u.car, true);
    elights::keep(u.car, true);
  }
  mark(u);
  u.progressAt = now;
  u.dispatchedAt = p.askedAt;
  if (p.type == Type::Air)
  {
    u.rolling = true;
    u.rolledAt = now;
    if (game::has(kHeliChase))
      TASK::TASK_HELI_CHASE(driverOf(u), game::me(), game::vec(0.f, 0.f, 45.f));
  }
  core::log("backup: %s dispatched %.0f m away (%s)", kNames[int(p.type)], p.away, p.from);
  g_units.push_back(u);
  finished();
}

bool spawn(Type t, bool forPursuit)
{
  const Vector3 here = game::pos(game::me());
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  Plan p;
  p.type = t;
  p.forPursuit = forPursuit;
  p.gen = genOf(t);
  p.code = code;
  p.presetKey = t == Type::Ems ? "EMS" : duty::departmentKey();
  p.askedAt = core::now();
  switch (t)
  {
  case Type::Patrol2:
  case Type::Patrol3:
    p.models = fleet::forDepartment(duty::departmentKey(), code, sheriff);
    p.crew = {duty::streetOfficers(code, false), duty::streetOfficers(code, core::chance(0.4f))};
    break;
  case Type::Swat:
    p.models = {fleet::riotVan()};
    for (const fleet::Model& m : fleet::forDepartment(duty::departmentKey(), code, sheriff))
      p.models.push_back(m);
    for (int i = 0; i < 4; ++i)
      p.crew.push_back({core::fmt("s_m_x_%s_tactical%s_00", code.c_str(), i % 2 ? "heavy" : "light"),
                        core::fmt("s_m_x_%s_tacticallight_00", code.c_str()), "s_m_x_aa_lightarmoredswat_00",
                        "s_m_x_aa_armoredswat_00"});
    break;
  case Type::Ems:
    // The base ambulance (its own light bar) first; the kit version 2 if it can't be made.
    p.models = {fleet::ambulance(), {game::modelKey("ambulance2"), {0xFA358EC9u}, "Ambulance (version 2)"}};
    p.crew = {{"s_m_x_aa_emt_00"}, {core::chance(0.5f) ? "s_f_x_aa_emt_00" : "s_m_x_aa_emt_00", "s_m_x_aa_emt_00"}};
    break;
  case Type::Air:
    p.models = {fleet::helicopter()};
    p.crew = {{"s_m_x_vc_policehelicopter_00", duty::streetOfficers(code, false).front()}};
    break;
  case Type::Count:
    return false;
  }

  bool placed = false;
  if (t == Type::Air)
  {
    // From behind your camera (it used to appear anywhere in the sky round you, in front of you as often as not).
    const Vector3 fwd = game::camForward();
    const float a = std::atan2(-fwd.y, -fwd.x) + core::randFloat(-0.9f, 0.9f);
    p.at = game::vec(here.x + std::cos(a) * 260.f, here.y + std::sin(a) * 260.f, here.z + 75.f);
    p.heading = std::atan2(-(here.x - p.at.x), here.y - p.at.y) * 57.29578f;
    p.from = "in the air";
    placed = true;
  }
  else if (forPursuit)
  {
    // On the suspect's road ahead of them, facing the way they drive: they pass it and it falls in behind. How far
    // ahead allows for the few seconds the car takes to build.
    const Ped runner = nearestRunner(here, 3000.f);
    Vector3 vel;
    if (runner.valid() && game::inVehicle(runner) && velocityOf(runner, &vel))
    {
      const float s = std::sqrt(vel.x * vel.x + vel.y * vel.y);
      for (float lead : {std::max(170.f, std::min(400.f, s * 7.f)), std::max(220.f, std::min(460.f, s * 9.f)), 150.f})
        if (spotAhead(runner, lead, Vehicle{}, &p.at, &p.heading, &p.joinSpeed))
        {
          p.from = "on the suspect's road, ahead of them";
          placed = true;
          break;
        }
    }
  }
  // Your car stands along a road (a traffic stop, or parked at a scene): the unit comes up that road from behind
  // it, so it arrives in your lane, facing your way, and pulls up behind you. The ambulance too.
  else if ((police(t) || (t == Type::Ems && (readSettings(), g_emsLineUp))) && spotOnItsRoad(&p.at, &p.heading))
  {
    p.from = "on your car's road, behind it";
    placed = true;
  }
  // Close enough to be there in well under a minute, far enough to come in out of sight. (Further out, the road
  // home can loop a long way round: a unit 220 m off can have a 1 km drive.)
  // (Not on top of you: 70 m+ away and out of sight when it can be. Pursuit units come in on the chase's road.)
  if (!placed)
  {
    p.from = forPursuit ? "a road near you" : "a road near you, out of sight when there is one";
    if (!(!forPursuit && fleet::awaySpot(here, 110.f, 170.f, 70.f, &p.at, &p.heading)) &&
        !fleet::roadNear(here, forPursuit ? 200.f : 110.f, &p.at, &p.heading) &&
        !fleet::roadNear(here, 90.f, &p.at, &p.heading))
    {
      core::log("backup: no road found to bring a unit in on");
      return false;
    }
  }
  p.away = game::dist(here, p.at);
  ++ordersOf(t);
  fleet::inBackground([p] { build(p); });
  return true;
}

// ---- The game's own police cars ----
// A police car of the game that is near already joins when you call for a unit: its officers and car are LPDFR's until
// the job is over, then they go back to patrol. Which one, and when one is made instead: recruit.h.
std::vector<Vehicle> g_passed;    // police cars seen lately (the game's list only reaches about 60 m: they drive on)
std::vector<Vehicle> g_lentLocal; // of these, the ones lent for transport
struct Again
{
  Type type;
  bool pursuit;
  int gen;
};
std::vector<Again> g_again; // a unit is made for these: the one that joined can't get through

bool policeAtWheel(const Vehicle& v)
{
  const Ped d = game::driverOf(v);
  return game::exists(d) && !game::isPlayer(d) && !game::dead(d) && game::isCop(d);
}

void notePassing(double now)
{
  static double s_next = 0;
  if (now < s_next)
    return;
  s_next = now + 1.0;
  g_passed.erase(std::remove_if(g_passed.begin(), g_passed.end(), [](const Vehicle& v) { return !game::exists(v); }),
                 g_passed.end());
  if (!g_localUnits || !duty::on())
    return;
  for (const Vehicle& v : game::nearbyVehicles(200.f, 96))
    if (std::find(g_passed.begin(), g_passed.end(), v) == g_passed.end() && policeAtWheel(v))
      g_passed.push_back(v);
  if (g_passed.size() > 32)
    g_passed.erase(g_passed.begin(), g_passed.end() - 32);
}

// Every car with an officer at the wheel within WITHIN m of ROUND that can be found: those seen lately, those near you,
// and from there from driver to driver (each knows the cars round them). ALSO: someone else to start from.
std::vector<Vehicle> policeRound(Vector3 round, float within, const Ped& also, int* looks)
{
  std::vector<Vehicle> cars;
  std::vector<Ped> drivers;
  std::vector<recruit::Dot> at, looked;
  auto dot = [](Vector3 p) { return recruit::Dot{p.x, p.y}; };
  auto add = [&](const Vehicle& v) {
    if (cars.size() >= 400 || !game::exists(v) || std::find(cars.begin(), cars.end(), v) != cars.end())
      return;
    cars.push_back(v);
    const Ped d = game::driverOf(v);
    if (game::exists(d) && !game::dead(d) && !game::isPlayer(d))
      drivers.push_back(d), at.push_back(dot(game::pos(v)));
  };
  for (const Vehicle& v : g_passed)
    add(v);
  for (const Unit& u : g_units)
    add(u.car);
  looked.push_back(dot(game::pos(game::me())));
  for (const Vehicle& v : game::nearbyVehicles(within + 60.f, 160))
    add(v);
  if (game::exists(also))
  {
    looked.push_back(dot(game::pos(also)));
    for (const Vehicle& v : game::vehiclesRound(also))
      add(v);
  }
  *looks = 0;
  for (int i; *looks < 40 && (i = recruit::nextLook(at, looked, dot(round), within, 12.f)) >= 0; ++*looks)
  {
    looked.push_back(at[size_t(i)]);
    for (const Vehicle& v : game::vehiclesRound(drivers[size_t(i)]))
      add(v);
  }
  cars.erase(std::remove_if(cars.begin(), cars.end(),
                            [&](const Vehicle& v) { return !policeAtWheel(v) || game::dist(game::pos(v), round) > within; }),
             cars.end());
  return cars;
}

struct Officer
{
  Ped ped;
  int seat;
};

// Why this police car can't come (nullptr: it can), and who is in it, the driver first.
const char* notFree(const Vehicle& v, std::vector<Officer>* crew)
{
  constexpr uint64_t kMaxPassengers = 0xEA19D1F9563AA0E3ull;
  const Ped d = game::driverOf(v);
  if (yours(v) || v == duty::patrolCar())
    return "yours";
  if (game::claimed(d) || game::claimed(v) || contacts::known(d) || contacts::inCustody(d) || pursuit::involves(d))
    return "busy with something else here";
  // (Whether a script keeps them says nothing: the game's own patrols are all kept by one, LPDFR142 to 144 found every
  // police car on the road "not free" for it.)
  if (game::storyModel(game::model(d)))
    return "part of the story";
  if (game::dead(v) || fleet::held(v) || fleet::building(v))
    return "not fit to drive";
  if (game::sirenOn(v))
    return "on a call of its own";
  if (!carlook::road(v) || (game::has(kMaxPassengers) && VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) < 3))
    return "not a car with room";
  crew->push_back({d, -1});
  for (int seat = 0; seat <= 2; ++seat)
  {
    if (game::seatFree(v, seat))
      continue;
    const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
    if (!game::exists(p))
      continue;
    if (game::isPlayer(p) || game::dead(p) || !game::isCop(p) || game::claimed(p) || contacts::known(p))
      return "someone else is in it";
    crew->push_back({p, seat});
  }
  return nullptr;
}

// "Vice Beach PD", by the uniform; "" when it isn't known.
std::string agencyOf(const Ped& p)
{
  const uint64_t m = game::model(p);
  std::string code;
  if (m == 0xCA1803977EEBCB17ull || m == 0xB647837703BBC0BBull) // (the troopers' models have no name)
    code = "hp";
  else
    for (const std::string& k : duty::policeModels())
      if (k.size() > 8 && k[0] == 's' && game::modelKey(k.c_str()) == m)
      {
        code = k.substr(6, 2);
        break;
      }
  if (code.empty())
    return "";
  for (const std::string& name : duty::agencyNames())
    if (duty::codeOf(name) == code)
      return duty::shortName(name);
  return "";
}

// Which of the game's scripts keeps it, for the log.
std::string keeperOf(const Vehicle& v)
{
  constexpr uint64_t kScript = 0x5B4D4934A2E49B9Eull, kKind = 0x492847A4521D779Dull; // GET_ENTITY_SCRIPT, _POPULATION_TYPE
  return core::fmt("%s by script %08X, kind %08X", game::kept(v) ? "kept" : "not kept",
                   game::has(kScript) ? unsigned(vh::invoke<uint64_t>(kScript, v)) : 0u,
                   game::has(kKind) ? unsigned(vh::invoke<uint64_t>(kKind, v)) : 0u);
}

void startLeaving(Unit& u, double now);

struct Joined
{
  std::string agency; // "" when it's your own, or not known
  float away;         // m from you, or from the suspect
};

// At most WANT of the game's own police cars join: those that would be there about as soon as one made for it.
std::vector<Joined> sendLocals(Type t, bool forPursuit, int want)
{
  std::vector<Joined> out;
  readSettings();
  if (!g_localUnits || want <= 0 || (t != Type::Patrol2 && t != Type::Patrol3))
    return out;
  recruit::Need need;
  need.code3 = t == Type::Patrol3;
  need.people = contacts::custodyCount() + callouts::suspectsLeft();
  Vector3 to = game::pos(game::me());
  const Ped runner = forPursuit ? nearestRunner(to, 3000.f) : Ped{};
  Vector3 vel{};
  float fast = 0.f;
  if (runner.valid())
  {
    to = game::pos(runner);
    if (game::inVehicle(runner) && velocityOf(runner, &vel))
      fast = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    need.chase = fast > 4.f;
    need.suspectSpeed = fast;
  }
  core::log("backup: looking for a police car near by before one is made (%d seen lately)", int(g_passed.size()));
  int looks = 0;
  const std::vector<Vehicle> cars = policeRound(to, recruit::farthest(need), runner, &looks);
  struct Free
  {
    Vehicle car;
    std::vector<Officer> crew;
  };
  std::vector<Free> free_;
  std::vector<recruit::Local> all;
  int said = 0;
  for (const Vehicle& v : cars)
  {
    bool mine = false;
    for (const Unit& u : g_units)
      mine = mine || u.car == v;
    if (mine)
      continue;
    Free f;
    f.car = v;
    const char* const why = notFree(v, &f.crew);
    const Vector3 at = game::pos(v);
    recruit::Local l;
    l.away = game::dist2d(at, to);
    l.height = at.z - to.z;
    if (why)
    {
      if (++said <= 5)
        core::log("backup: police car %s, %.0f m off, can't: %s", game::ref(v).c_str(), l.away, why);
      continue;
    }
    l.officers = int(f.crew.size());
    l.standing = game::speed(v) < 0.5f;
    const Vector3 nose = game::offset(v, 0.f, 1.f, 0.f);
    const float fx = nose.x - at.x, fy = nose.y - at.y, tx = to.x - at.x, ty = to.y - at.y;
    const float cosine = (fx * tx + fy * ty) / std::max(0.01f, std::sqrt((fx * fx + fy * fy) * (tx * tx + ty * ty)));
    l.off = std::acos(std::max(-1.f, std::min(1.f, cosine))) * 57.29578f;
    if (need.chase)
      l.ahead = -(tx * vel.x + ty * vel.y) / fast;
    all.push_back(l);
    free_.push_back(f);
  }
  const std::vector<int> picked = recruit::choose(all, need, want);
  core::log("backup: %d police car(s) found within %.0f m (%d drivers' lists asked for), %d free, %d wanted, %d join%s; one made "
            "for it would take about %.0f s",
            int(cars.size()), recruit::farthest(need), looks, int(all.size()), want, int(picked.size()),
            all.empty() || !picked.empty() ? "" : " (too far to be there sooner)", recruit::madeSeconds(need));
  const double now = core::now();
  const std::string own = duty::shortName(duty::department());
  for (int i : picked)
  {
    const Free& f = free_[size_t(i)];
    const recruit::Local& l = all[size_t(i)];
    Unit u;
    u.type = t;
    u.local = true;
    u.code3 = need.code3;
    u.pursuitUnit = forPursuit;
    u.letPass = need.chase && l.ahead > 30.f; // they come towards it: it falls in once they have passed
    u.car = f.car;
    const std::string whose = keeperOf(u.car);
    game::keep(u.car);
    fleet::keepRolling(u.car);
    for (const Officer& o : f.crew)
    {
      Member m;
      m.ped = o.ped;
      m.seat = o.seat;
      m.slot = g_nextSlot++;
      game::keep(o.ped);
      game::claim(o.ped);
      game::armBasic(o.ped);
      game::setAccuracy(o.ped, 45);
      game::ignoreWorld(o.ped, true);
      u.crew.push_back(m);
    }
    game::unhalt(f.crew.front().ped, u.car); // its patrol is over: engine on, and no other task left
    game::ignoreWorld(f.crew.front().ped, true);
    if (u.code3)
    {
      game::siren(u.car, true);
      elights::keep(u.car, true);
    }
    mark(u);
    u.progressAt = u.dispatchedAt = now;
    std::string agency = agencyOf(f.crew.front().ped);
    core::log("backup: %s joins: one of the game's own (%s, %s, %s), %.0f m from %s, crew of %d, about %.0f s; light bar %d; %s, now %s",
              kNames[int(t)], game::ref(u.car).c_str(), agency.empty() ? "agency not known" : agency.c_str(),
              carlook::describe(u.car).c_str(), l.away, runner.valid() ? "the suspect" : "you", int(u.crew.size()),
              recruit::seconds(l, need), elights::lightBar(u.car), whose.c_str(), keeperOf(u.car).c_str());
    g_passed.erase(std::remove(g_passed.begin(), g_passed.end(), u.car), g_passed.end());
    g_units.push_back(u);
    out.push_back({agency == own ? std::string() : agency, l.away});
  }
  return out;
}

// One of the game's own that can't come after all: it goes back to patrol, and a unit is made for it (after the tick:
// the list of units changes).
void replaceLocal(Unit& u, double now, const char* why)
{
  // Nobody is needed in its place any more: it was about to stand down, or came for a chase that is over. (Another one was
  // announced all the same, and never came.)
  if (u.clearAt != 0 || u.released || (u.pursuitUnit && !pursuit::active()))
  {
    core::log("backup: %s, one of the game's own, can't come (%s), and isn't needed any more", kNames[int(u.type)], why);
    startLeaving(u, now);
    return;
  }
  core::log("backup: %s, one of the game's own, can't come (%s): one is made instead", kNames[int(u.type)], why);
  core::notify("Dispatch: the unit near you can't make it. Another one is on its way.");
  g_again.push_back({u.type, u.pursuitUnit, genOf(u.type)});
  startLeaving(u, now);
}

// ---- EMS: what a medic is doing (the rest of EMS is further down, before the unit's tick) ----
enum Med
{
  kMedIdle,
  kMedWalk,   // on the way to the patient
  kMedAssess, // by them, looking them over (the medic helping stays in this one)
  kMedWork,   // CPR or treatment
  kMedEscort  // walking a patient to the ambulance
};

template <typename T> bool listed(const std::vector<T>& v, const T& x)
{
  return std::find(v.begin(), v.end(), x) != v.end();
}

// Down on a knee beside the patient: the game's own clips, played as the coroner's two do. (The scenario these belong to,
// "kneel, inspect ground", never played on a medic: they stood there.)
// ambient@scenarios@kneel@inspect@ground@male_a@average@...
constexpr uint32_t kKneelIn = 0xB925A009u, kKneelBase = 0x6B4DB6F4u;
constexpr anim::Clip kKneelDown{kKneelIn, 0x5055E0ADu};   // enter_front_rf, 5.0 s: they stand about for the first half
constexpr anim::Clip kKneelStay{kKneelBase, 0x44E21C90u}; // base, goes round
bool g_kneelAsked = false;                                // the clips are in memory (or asked for)

bool kneelReady()
{
  g_kneelAsked = true;
  const bool in = anim::ready(kKneelIn), base = anim::ready(kKneelBase);
  return in && base;
}

// Turned to them first, then down, then there until emsFree.
void emsKneel(Member& m, double now)
{
  if (!m.kneeling || m.kneelStep > 1 || now < m.kneelAt || !kneelReady())
    return;
  anim::How how;
  if (m.kneelStep == 0)
  {
    how.from = 0.52f;
    how.in = 0.4f;
    how.flags = anim::kHoldEnd;
    anim::play(m.ped, kKneelDown, how);
    m.kneelAt = now + 2.3;
  }
  else
  {
    how.in = 0.3f;
    how.flags = anim::kLoop;
    anim::play(m.ped, kKneelStay, how);
  }
  ++m.kneelStep;
}

// The medic is free for the next patient (on their feet again if they knelt).
void emsFree(Member& m)
{
  if (m.kneeling && game::exists(m.ped))
  {
    for (anim::Clip c : {kKneelDown, kKneelStay})
      anim::stop(m.ped, c);
    game::clearTasks(m.ped, false);
  }
  m.kneelStep = 0;
  m.kneeling = m.assisting = m.working = false;
  m.patient = Ped{};
  m.med = kMedIdle;
  m.nextTask = 0;
}

// A prisoner who was on their way to hospital and isn't after all: yours again, where they are.
bool keptPrisoner(const Ped& p)
{
  const auto it = std::find(g_toHospital.begin(), g_toHospital.end(), p);
  if (it == g_toHospital.end())
    return false;
  g_toHospital.erase(it);
  if (game::exists(p) && !game::dead(p))
  {
    game::ignoreWorld(p, false);
    if (game::inVehicle(p))
      game::leaveVehicle(p);
    contacts::hold(p, 1.0);
  }
  return true;
}

// A patient who was to ride along isn't going after all: let go where they stand.
void emsLetGo(Unit& u, Ped p)
{
  u.aboard.erase(std::remove(u.aboard.begin(), u.aboard.end(), p), u.aboard.end());
  game::unclaim(p);
  if (keptPrisoner(p))
    return;
  if (!game::exists(p))
    return;
  if (game::dead(p))
  {
    // Killed on the way to the ambulance: the body is the game's again, not kept for good.
    if (!contacts::known(p))
      game::release(p);
    return;
  }
  if (contacts::known(p))
  {
    contacts::hold(p, 1.0); // you have stopped them meanwhile: yours, and they don't walk off
    return;
  }
  game::ignoreWorld(p, false);
  game::clearTasks(p, false);
  game::wander(p);
  game::release(p);
}

// Nobody is coming for someone you asked a medic for: they don't stand there waiting, and whom only that kept in the world
// is the game's again.
void stopWaiting(const Ped& p)
{
  const auto it = std::find(g_wantedKept.begin(), g_wantedKept.end(), p);
  const bool mine = it != g_wantedKept.end();
  if (mine)
    g_wantedKept.erase(it);
  if (!game::exists(p))
    return;
  if (contacts::known(p))
  {
    if (!game::dead(p))
      contacts::hold(p, 1.0);
    return;
  }
  if (!mine || game::claimed(p))
    return;
  if (!game::dead(p) && !game::inVehicle(p) && !game::ragdoll(p))
  {
    game::clearTasks(p, false);
    game::wander(p);
  }
  game::release(p);
}

void startLeaving(Unit& u, double now)
{
  // A runner an officer was still cuffing: the cuffs go on now (they're yours), not left half done.
  for (Member& m : u.crew)
    if (m.arresting.valid())
    {
      if (game::exists(m.arresting) && !game::dead(m.arresting) && !contacts::inCustody(m.arresting))
        contacts::arrest(m.arresting, true);
      m.arresting = Ped{};
    }
  for (Member& m : u.crew)
  {
    if (m.escorting.valid() && escort::by(m.escorting) == m.ped)
      escort::letGo(m.escorting, "the unit leaves");
    m.escorting = Ped{};
  }
  u.guarding = Ped{};
  if (u.type == Type::Air)
    airlight::off();
  game::blipRemove(u.blip);
  u.stage = Stage::Leaving;
  u.leaveAt = now;
  u.clearAt = 0;
  u.followAt = 0;
  u.rank = -1;
  u.parkedBehind = Vehicle{};
  u.leaveFrom = game::exists(u.car) ? game::pos(u.car) : game::pos(game::me());
  // EMS: a medic still with someone gets up; a patient who hadn't got in yet is let go where they stand.
  if (u.type == Type::Ems)
  {
    for (Member& m : u.crew)
    {
      if (m.med == kMedEscort && m.patient.valid() &&
          !(game::exists(m.patient) && game::inVehicle(m.patient) && game::vehicleOf(m.patient) == u.car))
        emsLetGo(u, m.patient);
      emsFree(m);
    }
    u.transporting = u.transporting && !u.aboard.empty();
    // A prisoner aboard: lights and siren, and a police car goes with them.
    for (const Ped& p : u.aboard)
      if (listed(g_toHospital, p))
      {
        u.transporting = true;
        g_needEscort = u.car;
        break;
      }
  }
  // Lights and siren off on the way back to patrol; an ambulance with a patient aboard keeps them.
  if (game::exists(u.car) && !u.transporting)
  {
    game::siren(u.car, false);
    elights::keep(u.car, false);
  }
  else if (game::exists(u.car))
    game::siren(u.car, true);
  // Without a car (wrecked, or you took it) they leave on foot.
  for (Member& m : u.crew)
    if (!game::exists(m.ped) || game::dead(m.ped))
      continue;
    else if (!carUsable(u))
    {
      if (game::inVehicle(m.ped))
        game::leaveVehicle(m.ped);
      else
        game::wander(m.ped);
    }
    else if (!aboard(u, m))
      board(u, m, u.type == Type::Ems && !u.transporting && game::dist(game::pos(m.ped), game::pos(u.car)) < 25.f ? 1.f : 2.f);
  if (u.type == Type::Air && game::has(kHeliChase) && carUsable(u) && game::exists(driverOf(u)) &&
      !game::dead(driverOf(u)))
    TASK::TASK_HELI_CHASE(driverOf(u), game::me(), game::vec(500.f, 500.f, 150.f));
}

const char* radioName(Type t)
{
  return t == Type::Swat ? "SWAT" : t == Type::Air ? "Air one" : t == Type::Ems ? "Medic unit" : "Backup unit";
}

const char* oneOf(std::initializer_list<const char*> lines)
{
  return *(lines.begin() + core::randInt(0, int(lines.size()) - 1));
}

// Gives police and air units their turns to go. Returns how many were given one.
int standDown(standdown::Why why, int keep, double now)
{
  std::vector<standdown::Unit> in;
  for (size_t i = 0; i < g_units.size(); ++i)
  {
    const Unit& u = g_units[i];
    if (u.type == Type::Ems || u.stage == Stage::Leaving || u.released)
      continue;
    if (why != standdown::Why::Released && u.guarding.valid())
    {
      keep = std::max(0, keep - 1); // with your prisoner: it's the one that stays
      continue;
    }
    // (One you asked for after it calmed down stays.)
    if (why == standdown::Why::Surplus && u.dispatchedAt > g_coolSince)
      continue;
    const bool air = u.type == Type::Air;
    const bool responding = !air && u.stage == Stage::Responding;
    in.push_back({int(i), responding, air, u.type == Type::Swat, responding || air ? u.dispatchedAt : u.arrivedAt});
  }
  const auto turns = standdown::plan(in, why, keep, [](float lo, float hi) { return core::randFloat(lo, hi); });
  for (const standdown::Turn& t : turns)
  {
    Unit& u = g_units[size_t(t.id)];
    const double at = now + t.after;
    // (One that already had an earlier turn keeps it.)
    u.clearAt = u.clearAt > 0 && u.clearAt < at ? u.clearAt : at;
    u.clearWhy = why;
    u.released = why == standdown::Why::Released;
    if (u.released && !u.guarding.valid()) // (with your prisoner: it stays on the map until you have them)
      game::blipRemove(u.blip);
    core::log("backup: %s stands down in %.0f s", kNames[int(u.type)], u.clearAt - now);
  }
  return int(turns.size());
}

// Calls off turns not yet taken: all of them, or only the end-of-job ones. Returns how many units stay after all.
int stayOn(bool onlyJobOver)
{
  int n = 0, with = g_ordersPolice; // police units that count as yours
  for (const Unit& u : g_units)
    with += police(u.type) && u.stage != Stage::Leaving && !u.released ? 1 : 0;
  for (Unit& u : g_units)
  {
    if (u.stage == Stage::Leaving || u.clearAt == 0 ||
        (onlyJobOver && (u.released || u.clearWhy != standdown::Why::JobOver)))
      continue;
    // Released, and others have since taken its place: it goes.
    if (u.released && police(u.type) && with++ >= kMaxUnits)
      continue;
    u.clearAt = 0;
    u.released = false;
    mark(u);
    ++n;
  }
  return n;
}

// Its turn: a word on the radio (and to you, if an officer is near), then off it goes. FALSE while someone of it is
// still cuffing a suspect or bringing you one.
bool clearUnit(Unit& u, double now)
{
  for (const Member& m : u.crew)
    if (m.arresting.valid() || m.escorting.valid())
      return false;
  if (u.guarding.valid())
    return false; // not from someone you left with them
  if (u.type == Type::Air && (codefour::on() || (!u.released && codefour::waits())))
    return false; // it's watching your hand, or waits a moment for you to raise it
  const char* line;
  if (u.type == Type::Air)
    line = oneOf({"Air one, breaking off.", "Air one, nothing more from up here. Returning to base."});
  else if (u.stage == Stage::Responding)
    line = oneOf({"Copy, we'll disregard.", "Ten four, turning around.", "Copy, cancelling our response."});
  else if (u.clearWhy == standdown::Why::Surplus)
    line = oneOf({"Scene's under control, we're clearing.", "We've got a call holding. Clearing from here.",
                  "You've got enough hands here. We're back in service."});
  else
    line = oneOf({"We're clear. Back in service.", "All wrapped up on our end, clearing.",
                  "Heading back out on patrol."});
  radio::unit(radioName(u.type), line);
  if (u.type != Type::Air && u.stage == Stage::OnScene)
    for (const Member& m : u.crew)
      if (game::exists(m.ped) && !game::dead(m.ped) && !game::inVehicle(m.ped) && game::distTo(m.ped) < 20.f)
      {
        game::turnToFace(m.ped, game::me());
        radio::pedSay(m.ped, oneOf({"Stay safe out there.", "All yours. Take care.", "You good? Alright, we're out.",
                                    "Shout if you need us again."}));
        break;
      }
  startLeaving(u, now);
  return true;
}

// One of these, never the one said last.
const char* fresh(std::initializer_list<const char*> lines)
{
  std::vector<const char*> left;
  for (const char* l : lines)
    if (std::string(l) != g_checkInLine)
      left.push_back(l);
  return left[size_t(core::randInt(0, int(left.size()) - 1))];
}

// The first officer out of a unit checks in with you, about what's in front of them. What they do, not questions: you have
// no way to answer one.
const char* checkIn()
{
  if (contacts::custodyCount() > 0)
    return fresh({"We'll keep an eye on your prisoner.", "Nice grab. We've got your back while you book them.",
                  "Good work. We'll stay close while you finish up."});
  if (const Ped driver = contacts::stoppedDriverNear(45.f); game::exists(driver))
    return game::inVehicle(driver) ? fresh({"I'll watch the passenger side. Take your time.", "We've got your cover. Go ahead."})
                                   : fresh({"I've got eyes on them. Go ahead.", "We've got your cover. Go ahead."});
  for (const Ped& p : game::casualties(game::pos(game::me()), 35.f))
    if (game::exists(p) && game::dead(p))
      return fresh({"Jesus. We'll lock this down.", "We'll secure the scene. Do what you need to."});
  return fresh({"We're here. We'll hold the scene.", "We've got your back.", "We're with you. Go ahead.",
                "We'll keep people back for you."});
}

// A spot a few steps out to keep watch from: towards a bystander when there is one, else anywhere round you.
void pickPost(Member& m)
{
  const Vector3 here = game::pos(game::me());
  std::vector<Ped> onlookers;
  for (const Ped& p : game::nearbyPeds(18.f, 24))
    if (game::exists(p) && !game::dead(p) && !game::inVehicle(p) && !game::isCop(p) && !game::claimed(p) &&
        !game::storyPed(p) && !contacts::known(p) && game::distTo(p) > 6.f)
      onlookers.push_back(p);
  m.watching = Ped{};
  float dx, dy, out;
  if (!onlookers.empty())
  {
    m.watching = onlookers[size_t(core::randInt(0, int(onlookers.size()) - 1))];
    const Vector3 at = game::pos(m.watching);
    const float d = std::max(1.f, game::dist2d(here, at));
    dx = (at.x - here.x) / d, dy = (at.y - here.y) / d;
    out = std::min(10.f, d - 2.5f);
  }
  else
  {
    const float a = core::randFloat(0.f, 6.2831853f);
    dx = std::cos(a), dy = std::sin(a);
    out = core::randFloat(6.f, 10.f);
  }
  m.post = game::vec(here.x + dx * out, here.y + dy * out, here.z);
}

// You took the unit's car: it's yours, and nobody of the unit gets in or drives it any more. Police leave on foot;
// medics on scene finish what they are doing first.
void loseCar(Unit& u, double now)
{
  core::log("backup: %s: you took their car, the crew go on without it", kNames[int(u.type)]);
  elights::keep(u.car, false);
  if (u.bagState == 1)
    game::removeObject(u.bag), u.bagState = 0; // stowed inside the body of the ambulance
  for (Member& m : u.crew)
    if (game::exists(m.ped) && !game::dead(m.ped) && game::inVehicle(m.ped))
      game::leaveVehicle(m.ped);
  for (size_t i = 0; i < u.aboard.size();)
  {
    const Ped p = u.aboard[i];
    if (!game::exists(p) || !game::inVehicle(p))
    {
      ++i;
      continue;
    }
    game::unclaim(p);
    game::leaveVehicle(p);
    game::ignoreWorld(p, false);
    if (!keptPrisoner(p))
      game::release(p);
    u.aboard.erase(u.aboard.begin() + long(i));
  }
  u.transporting = false;
  u.halted = false;
  game::release(u.car);
  u.car = Vehicle{};
  if (u.stage != Stage::Leaving && !(u.type == Type::Ems && u.stage == Stage::OnScene))
    startLeaving(u, now);
}

// Done with the taser: their gun in hand again (it stayed the taser, in a gunfight too).
void taserAway(Member& m)
{
  if (!m.tasing)
    return;
  m.tasing = false;
  game::armBasic(m.ped);
}

// Officers who went down, yours and the partner: the medics go to them before anybody else, and the body stays for them.
struct Fallen
{
  Ped ped;
  double since = 0;
  bool kept = false;  // ours to let go
  bool medic = false; // off an ambulance
};
std::vector<Fallen> g_fallen;

bool fallen(const Ped& p)
{
  return std::any_of(g_fallen.begin(), g_fallen.end(), [&](const Fallen& f) { return f.ped == p; });
}

// KEEP: from here on the body is let go in fallenTick, not by the caller.
void noteFallen(const Ped& p, bool keep, bool medic = false)
{
  if (!game::exists(p) || !game::isHuman(p))
    return;
  game::noteCasualty(p); // (from now on it's known how long)
  for (Fallen& f : g_fallen)
    if (f.ped == p)
    {
      f.kept = f.kept || keep;
      return;
    }
  if (keep)
    game::keep(p);
  g_fallen.push_back({p, core::now(), keep, medic});
  core::log("ems: officer %s is down, %.0f m from you: the medics' first", game::ref(p).c_str(), game::distTo(p));
}

std::string patientName(const Ped& p);

// One of a unit went down: who and how far off, and their crew ask for an ambulance when none is out or coming (after the
// tick: the list of units changes). Not for one so far off that the medics, who come to you, wouldn't get to them.
void sayDown(const Unit& u, const Ped& p)
{
  const bool medic = u.type == Type::Ems;
  const float d = game::distTo(p);
  core::notify("%s is down, %s from you.", medic ? "One of the medics" : patientName(p).c_str(), core::distance(d).c_str());
  const bool call = !medic && duty::on() && !game::dead(game::me()) && emsCount() == 0 && d < triage::kOfficers;
  radio::unit("Backup unit", call ? "Officer down! Officer down! Get us a medic!" : "Officer down! Officer down!");
  g_crewCall = g_crewCall || call;
  core::log("backup: %s of %s down, %.0f m from you, %d ambulance(s) out: %s", game::ref(p).c_str(), kNames[int(u.type)], d,
            emsCount(), call ? "their crew ask for one" : "none asked for");
}

// The dead leave the crew; whoever is first after them has the wheel (a survivor kept the passenger seat, and the
// car never moved again).
void dropTheDead(Unit& u)
{
  for (size_t i = 0; i < u.crew.size();)
  {
    Member& m = u.crew[i];
    if (!game::exists(m.ped) || game::dead(m.ped))
    {
      game::unclaim(m.ped);
      if (game::exists(m.ped) && game::isHuman(m.ped))
      {
        noteFallen(m.ped, true, u.type == Type::Ems);
        sayDown(u, m.ped);
      }
      else
      {
        game::noteCasualty(m.ped);
        if (game::exists(m.ped))
          game::release(m.ped);
      }
      u.crew.erase(u.crew.begin() + long(i));
      continue;
    }
    ++i;
  }
  if (!u.crew.empty() && u.crew.front().seat != -1)
  {
    core::log("backup: %s lost its driver: %s drives now", kNames[int(u.type)], game::ref(u.crew.front().ped).c_str());
    u.crew.front().seat = -1;
  }
}

// The officer cuffs a runner they caught: up to them, the arrest (arrestscene.cpp), and then the suspect is in your
// custody (cuffed, ready for your car or the transport unit). TRUE while busy with it.
bool arrestStep(Member& m, double now)
{
  const Ped s = m.arresting;
  if (!s.valid())
    return false;
  if (!game::exists(s) || game::dead(s) || contacts::inCustody(s))
  {
    m.arresting = Ped{};
    return false;
  }
  if (game::inVehicle(m.ped))
  {
    game::leaveVehicle(m.ped);
    return true;
  }
  const float d = game::dist(game::pos(m.ped), game::pos(s));
  if (m.arrestAt == 0 && arrestscene::arresting(m.ped, s))
  {
    m.arrestAt = now; // (brought down by this officer, who goes on with it)
    contacts::hold(s, 35.0);
    core::log("backup: officer %s has brought %s down", game::ref(m.ped).c_str(), game::ref(s).c_str());
  }
  if (m.arrestAt == 0)
  {
    // Couldn't reach them in 20 s: put behind them only from a few steps off or where you can't see it happen;
    // in your view from further away they keep walking (the cuffs go on from where they are after 45 s).
    const bool stuck = d >= 1.8f && now - m.arrestSince > 20.0;
    if (d < 1.8f || (stuck && (d < 5.f || !onScreen(m.ped) || now - m.arrestSince > 45.0)))
    {
      if (d >= 1.8f && (d < 5.f || !onScreen(m.ped)))
        game::teleport(m.ped, game::offset(s, 0.f, -0.9f, 0.f));
      game::clearTasks(m.ped, false);
      contacts::hold(s, 35.0); // (nobody gives them another task meanwhile)
      const bool played = arrestscene::start(m.ped, s, 0.5);
      m.arrestAt = now;
      core::log("backup: officer cuffing %s%s", game::ref(s).c_str(), played ? "" : " at once");
    }
    else if (now >= m.nextTask)
    {
      game::goTo(m.ped, s, 1.0f, d > 8.f ? 3.f : 1.f);
      m.nextTask = now + 2.0;
    }
    return true;
  }
  // Done (or broken off): the cuffs are on and they're yours.
  if (arrestscene::state(s) != arrestscene::State::Busy || now - m.arrestAt > 35.0)
  {
    const float away = game::distTo(s);
    radio::unit("Backup unit", "Suspect in custody."); // (the officer first, then dispatch's answer)
    contacts::arrest(s, true, away > 25.f);
    m.arresting = Ped{};
    m.arrestAt = 0;
    m.target = Ped{};
    m.nextTask = now + 2.0;
    if (away > 25.f && contacts::inCustody(s))
    {
      m.escorting = s;
      m.walk = bringin::Walk{};
      m.noArm = false;
      m.armTries = 0;
      m.nextTask = 0;
      core::log("backup: officer %s walks %s back to you, %.0f m", game::ref(m.ped).c_str(), game::ref(s).c_str(), away);
    }
    return false;
  }
  return true;
}

// A place for someone on foot 60 to 120 m from you that you can't see.
bool spotNearYou(Vector3* out)
{
  const Vector3 me = game::pos(game::me());
  const float from = core::randFloat(0.f, 6.2832f);
  for (int i = 0; i < 8; ++i)
  {
    const float a = from + 0.7854f * float(i);
    Vector3 at;
    if (!fleet::footSpot(game::vec(me.x + std::cos(a) * 85.f, me.y + std::sin(a) * 85.f, me.z), &at))
      continue;
    const float d = game::dist2d(at, me);
    if (d < 60.f || d > 120.f || pointOnScreen(at))
      continue;
    *out = at;
    return true;
  }
  return false;
}

// The officer walks the one they cuffed back to you (who follows you, as everyone in your custody does). TRUE while busy
// with it.
bool escortStep(Member& m, double now)
{
  const Ped s = m.escorting;
  if (!s.valid())
    return false;
  // Gone, or someone else has them: nothing to say.
  if (!game::exists(s) || game::dead(s) || !contacts::inCustody(s) || game::inVehicle(s) || transport::carrying(s) || medicHas(s))
  {
    if (escort::by(s) == m.ped)
      escort::letGo(s, "someone else has them");
    m.escorting = Ped{};
    m.nextTask = 0;
    return false;
  }
  if (game::inVehicle(m.ped))
  {
    if (now >= m.nextTask)
      game::leaveVehicle(m.ped), m.nextTask = now + 2.0;
    return true;
  }
  const bool arm = escort::by(s) == m.ped;
  if (escort::held(s) && !arm) // you took them over
  {
    m.escorting = Ped{};
    m.nextTask = 0;
    return false;
  }
  const float d = game::distTo(s), apart = game::dist(game::pos(m.ped), game::pos(s));
  const bool seen = (onScreen(s) && d < 250.f) || (onScreen(m.ped) && game::distTo(m.ped) < 250.f);
  const bool driving = game::inVehicle(game::me()) && game::speed(game::myVehicle()) > 3.f;
  switch (bringin::step(m.walk, d, seen, driving, now, m.noArm ? bringin::kWithYou : bringin::kAtYourSide))
  {
  case bringin::Do::Handed:
    core::log("backup: %s is back with you after %.0f s", game::ref(s).c_str(), now - m.walk.since);
    radio::pedSay(m.ped, oneOf({"Here's your runner.", "This one's yours. Nearly got away from us.",
                                "Got them. Not going anywhere now."}));
    escort::letGo(s, "handed over");
    if (!m.noArm && g_guard)
      contacts::waitHere(s); // beside you, with the officers there, until you take them along
    m.escorting = Ped{};
    m.nextTask = now + 3.0;
    return false;
  case bringin::Do::GiveUp:
    core::log("backup: %s still %.0f m from you after %.0f s: they go on to you alone", game::ref(s).c_str(), d,
              now - m.walk.since);
    escort::letGo(s, "can't get to you");
    m.escorting = Ped{};
    m.nextTask = 0;
    return false;
  case bringin::Do::Closer:
  {
    Vector3 at;
    if (!spotNearYou(&at))
      break;
    if (arm)
      game::teleport(m.ped, at); // (whoever is on their arm comes with them)
    else
    {
      game::teleport(s, at);
      game::teleport(m.ped, game::offset(s, 0.7f, -1.f, 0.f));
    }
    bringin::moved(m.walk, game::distTo(m.ped), now);
    m.nextTask = 0;
    core::log("backup: %s and the officer brought closer out of your sight, from %.0f to %.0f m", game::ref(s).c_str(), d,
              game::distTo(s));
    break;
  }
  case bringin::Do::Walk: break;
  }
  if (arm)
  {
    if (escort::settled(s) && now >= m.nextTask)
    {
      game::follow(m.ped, game::me(), game::vec(-0.9f, -1.2f, 0.f), d > 30.f ? 2.f : 1.f);
      m.nextTask = now + 3.0;
    }
    return true;
  }
  if (!m.noArm)
  {
    // Up to them and a hand on their arm (again, when it had to let go on the way).
    contacts::hold(s, 2.0);
    if (now < m.nextTask)
      return true;
    m.nextTask = now + 1.0;
    if (apart > 2.3f)
    {
      game::goTo(m.ped, s, 1.2f, apart > 8.f ? 2.f : 1.f);
      m.nextTask = now + 2.0;
    }
    else if (arrestscene::busy(s))
      ; // (getting up off the ground)
    else if (++m.armTries > 6 || !escort::take(m.ped, s))
      m.noArm = true;
    else
      game::clearTasks(m.ped, false);
    return true;
  }
  if (now >= m.nextTask)
  {
    game::follow(m.ped, s, game::vec(0.7f, -1.f, 0.f), apart > 6.f ? 3.f : 2.f);
    m.nextTask = now + 3.0;
  }
  return true;
}

// ---- With your prisoner ----
// You walk away from someone in your custody (not on your arm, not told to come along): one unit stays with them, both
// officers, until you're back for them. Drive a long way off and that unit takes them to jail for you.
constexpr float kLeftBehind = 7.f, kGuardFrom = 60.f, kLongGone = 200.f;

bool canGuard(const Unit& u)
{
  if (!police(u.type) || u.stage != Stage::OnScene || u.mounted || u.crew.empty())
    return false;
  for (const Member& m : u.crew)
    if (m.arresting.valid() || m.escorting.valid())
      return false;
  return true;
}

float nearestOf(const Unit& u, Vector3 at)
{
  float d = 1e9f;
  for (const Member& m : u.crew)
    if (game::exists(m.ped))
      d = std::min(d, game::dist(game::pos(m.ped), at));
  return d;
}

void endGuard(Unit& u, const char* why)
{
  if (!u.guarding.valid())
    return;
  core::log("backup: %s no longer stays with %s after %.0f s: %s", kNames[int(u.type)], game::ref(u.guarding).c_str(),
            core::now() - u.guardAt, why);
  u.guarding = Ped{};
  u.farSince = 0;
  for (Member& m : u.crew)
    m.nextTask = 0;
}

void guardTick(double now)
{
  static double s_next = 0;
  if (now < s_next)
    return;
  s_next = now + 0.5;
  const std::vector<Ped> left = g_guard ? contacts::leftBehind() : std::vector<Ped>{};
  auto is = [&](const Ped& p) { return std::find(left.begin(), left.end(), p) != left.end(); };
  for (Unit& u : g_units)
  {
    if (!u.guarding.valid())
      continue;
    if (!police(u.type) || u.stage != Stage::OnScene || u.mounted || u.crew.empty())
    {
      endGuard(u, "the unit is needed elsewhere");
      continue;
    }
    if (is(u.guarding))
      continue;
    // That one is taken care of: another one here?
    const Vector3 at = game::pos(driverOf(u));
    const auto next = std::find_if(left.begin(), left.end(), [&](const Ped& p) { return game::dist(game::pos(p), at) < 15.f; });
    if (next != left.end())
      u.guarding = *next;
    else
      endGuard(u, "you have them");
  }
  if (codefive::working())
    return; // (everybody's there, and needed: the rest are still being called out)
  const bool driving = game::inVehicle(game::me());
  for (const Ped& p : left)
  {
    const Vector3 at = game::pos(p);
    Unit* with = nullptr;
    for (Unit& u : g_units)
      if (u.guarding.valid() && game::exists(u.guarding) && game::dist(game::pos(u.guarding), at) < 15.f)
        with = &u;
    const float d = game::distTo(p);
    if (!with && d > kLeftBehind)
    {
      float best = kGuardFrom;
      for (Unit& u : g_units)
      {
        const float n = canGuard(u) && !u.guarding.valid() && !u.released ? nearestOf(u, at) + (u.type == Type::Swat ? 30.f : 0.f) : 1e9f;
        if (n < best)
          best = n, with = &u;
      }
      if (!with)
        continue;
      with->guarding = p;
      with->guardAt = now;
      with->farSince = 0;
      with->nextWord = now + core::randFloat(25.f, 45.f);
      for (Member& m : with->crew)
      {
        m.nextTask = 0;
        m.posting = m.posted = m.busyPlaying = false;
        m.busyWith = Ped{};
        m.busyUntil = 0;
      }
      core::log("backup: %s stays with %s (%.0f m from you, %.0f m from them, crew of %d%s)", kNames[int(with->type)], game::ref(p).c_str(), d,
                best, int(with->crew.size()), game::inVehicle(p) ? ", in your car" : "");
      if (d >= 25.f) // (nearer they say so themselves)
        core::notify("Your backup stays with %s.", persona::name(p).c_str());
      else
        radio::pedSay(driverOf(*with), oneOf({"We've got them. Do what you need to.", "Go ahead, we'll stay with your prisoner.",
                                              "Not going anywhere. We're watching them."}));
      continue;
    }
    // You've gone: they take them in for you.
    if (!with || !(with->guarding == p) || game::inVehicle(p))
      continue;
    if (d < kLongGone || !driving)
      with->farSince = 0;
    else if (with->farSince == 0)
      with->farSince = now;
    else if (now - with->farSince > 12.0 && !transport::carrying(p))
    {
      core::log("backup: you're %.0f m from %s: the unit with them takes them in", d, game::ref(p).c_str());
      transport::takeIn(p); // (the unit is the transport's from here: the list has changed)
      return;
    }
  }
}

// One of the two (or four) with your prisoner: to their place, and an eye on them.
bool guardStep(Unit& u, Member& m, double now, bool runners)
{
  const Ped p = u.guarding;
  if (!p.valid() || !game::exists(p))
    return false;
  const size_t i = size_t(&m - u.crew.data());
  if (runners && i > 0)
  {
    // Someone runs, and there's no other unit: one officer stays, the others go after them.
    bool others = false;
    for (const Unit& o : g_units)
      others = others || (&o != &u && canGuard(o) && !o.guarding.valid());
    if (!others)
      return false;
  }
  if (now < m.nextTask)
    return true;
  if (game::inVehicle(m.ped))
  {
    game::leaveVehicle(m.ped);
    m.nextTask = now + 3.0;
    return true;
  }
  const bool seated = game::inVehicle(p);
  Vector3 spot;
  if (seated)
  {
    const Vehicle car = game::vehicleOf(p);
    Vector3 mn = game::vec(-1.f, -2.4f, 0.f), mx = game::vec(1.f, 2.4f, 0.f);
    game::modelBox(car, &mn, &mx);
    const float at[4][2] = {{mx.x + 0.7f, -0.9f}, {0.4f, mn.y - 0.9f}, {mx.x + 0.8f, 1.2f}, {mn.x - 0.8f, -1.f}};
    spot = game::offset(car, at[i % 4][0], at[i % 4][1], 0.f);
  }
  else
  {
    constexpr float at[4][2] = {{0.95f, -0.25f}, {-0.85f, 1.25f}, {1.4f, 1.6f}, {-1.4f, -0.9f}};
    spot = game::offset(p, at[i % 4][0], at[i % 4][1], 0.f);
  }
  const float off = game::dist2d(game::pos(m.ped), spot);
  if (off > 4.f || (off > 0.9f && now - u.guardAt < 20.0))
  {
    game::moveTo(m.ped, spot, off > 9.f ? 2.f : 1.f);
    m.nextTask = now + 2.5;
    return true;
  }
  game::turnToFace(m.ped, p);
  m.nextTask = now + core::randFloat(4.f, 7.f);
  if (i == 0 && now >= u.nextWord && game::distTo(p) < 30.f)
  {
    u.nextWord = now + core::randFloat(50.f, 90.f);
    radio::pedSay(m.ped, oneOf({"Stand still for me.", "Just stay right there.", "Your ride's coming. Relax.", "Don't even think about it."}));
  }
  return true;
}

// An officer about to fight: goes after the shooter (advances from cover to cover, chases on foot, never
// flees), with a gun in hand.
void readyToFight(const Ped& p)
{
  // This build's combat attribute numbers (VISE's eCombatAttributes for 1.0.2.1, not GTA V's: those set "can
  // arrest" and the like): 7 always fight, 16 can charge, 17 chase on foot, 23 fight armed peds unarmed, 43 never
  // flee from combat, 102 use cover.
  constexpr int kAlwaysFight = 7, kCanCharge = 16, kChaseOnFoot = 17, kCanFightArmedWhenUnarmed = 23, kNoFlee = 43,
                kUseCover = 102;
  // (102 use cover left out until it has run safely: config flag 801 crashed the game; ids up to 58 have run fine.)
  (void)kUseCover;
  for (int a : {kAlwaysFight, kCanFightArmedWhenUnarmed, kChaseOnFoot, kCanCharge, kNoFlee})
    PED::SET_PED_COMBAT_ATTRIBUTES(p, a, TRUE);
  PED::SET_PED_COMBAT_ABILITY(p, 2);
  PED::SET_PED_COMBAT_MOVEMENT(p, 2); // will advance
  PED::SET_PED_COMBAT_RANGE(p, 0);    // close
  if (!game::armed(p))
    game::armBasic(p);
}

// With nobody to chase or fight: the officer looks busy working the scene. With a body near, one kneels by it or
// photographs it; with your prisoners near, one stands guard by them; otherwise each picks something an officer
// does on scene (notes, the clipboard or tablet, photos, a phone call, looking the area over, standing guard)
// near you, for half a minute or so, then something else. Walk off and they stop and follow you.
void busyOnScene(Unit& u, Member& m, double now, float d)
{
  (void)u;
  const Ped self = game::me();
  // No "Police Guard" (797321EB, hitches the duty belt over and over) and no "Stand Inspect" (A1784D18, arms up
  // as if on a pull-up bar).
  constexpr uint32_t kNotebook = 0x34609DACu, kClipboard = 0xD5BA327Du, kTablet = 0x671519D0u,
                     kPhone1 = 0x924F0761u, kPhone2 = 0x8EC5546Eu, kPhonePhoto = 0xF7356024u, kCamera = 0x7A36875Au,
                     kArms = 0x03F4C5C7u;
  // Only scenarios whose names say what they are (no unnamed "kneel"/"squat" ones: some are gym moves). Any that
  // still looks silly can be listed in lpdfr.ini backup_idle_skip=HASH,HASH (the log names each one played).
  static std::vector<uint32_t> s_skip;
  static bool s_loaded = false, s_scenarios = false;
  if (!s_loaded)
  {
    s_loaded = true;
    core::Ini ini;
    ini.load(core::iniPath());
    // The game's scenarios are off unless asked for: some of them look like gym moves (pull-ups) on an officer,
    // and which one does it couldn't be pinned down. Without them officers stand by, face what they're watching
    // and look around.
    s_scenarios = ini.geti("backup_idle_scenarios", 0) != 0;
    std::string list = ini.get("backup_idle_skip");
    for (char& ch : list)
      if (ch == ',' || ch == ';')
        ch = ' ';
    for (const char* c = list.c_str(); *c;)
    {
      char* end = nullptr;
      const unsigned long h = std::strtoul(c, &end, 16);
      if (end == c)
        break;
      if (h)
        s_skip.push_back(uint32_t(h));
      c = end;
    }
  }
  auto play = [&](uint32_t h, uint32_t fallback) {
    if (!s_scenarios)
    {
      // Stand and watch: the body or prisoner they're seeing to, else the scene around you.
      const std::vector<Ped> held = contacts::custodyOnFoot();
      const Ped look = m.busyWith.valid() && game::exists(m.busyWith) ? m.busyWith
                       : !held.empty() && core::chance(0.5f)           ? held.front()
                                                                        : self;
      game::turnToFace(m.ped, look);
      return;
    }
    if (std::find(s_skip.begin(), s_skip.end(), h) != s_skip.end())
      h = fallback;
    game::scenario(m.ped, h);
    core::log("backup: officer on scene plays scenario %08X", h);
  };
  // Walked off (or never close): stop what they're doing and come along.
  if (d > 14.f)
  {
    if (m.busyPlaying || m.posting)
    {
      game::clearTasks(m.ped, false);
      m.busyPlaying = false;
      m.posting = false;
    }
    m.busyUntil = 0;
    m.busyWith = Ped{}; // or they'd turn round and "see to" it from where they stand
    game::follow(m.ped, self, slotOffset(m.slot), d > 25.f ? 3.f : 2.f);
    m.nextTask = now + 3.0;
    return;
  }
  // Walking out to keep watch: there yet?
  if (m.posting)
  {
    if (game::dist2d(game::pos(m.ped), m.post) > 1.8f && now < m.busyUntil)
    {
      m.nextTask = now + 1.0;
      return;
    }
    m.posting = false;
    if (game::exists(m.watching))
    {
      game::turnToFace(m.ped, m.watching);
      if (now >= g_nextCrowdWord && game::dist(game::pos(m.ped), game::pos(m.watching)) < 5.f)
      {
        g_nextCrowdWord = now + 30.0;
        radio::pedSay(m.ped, oneOf({"Give us some room, please.", "Keep it moving, folks.",
                                    "Step back for me. Thank you."}));
      }
    }
    m.busyPlaying = true; // holding the spot
    m.busyUntil = now + core::randFloat(12.f, 25.f);
    m.nextTask = now + 3.0;
    return;
  }
  // Going to a body or a prisoner: there yet?
  if (!m.busyPlaying && m.busyWith.valid() && game::exists(m.busyWith))
  {
    if (game::dist(game::pos(m.ped), game::pos(m.busyWith)) > 1.8f && now < m.busyUntil)
    {
      game::follow(m.ped, m.busyWith, game::vec(1.1f, 0.4f, 0.f), 1.f);
      m.nextTask = now + 2.0;
      return;
    }
    game::turnToFace(m.ped, m.busyWith);
    const bool dead = game::dead(m.busyWith);
    play(dead ? (core::chance(0.5f) ? kCamera : (core::chance(0.5f) ? kNotebook : kPhonePhoto)) : kArms, kArms);
    m.busyPlaying = true;
    m.busyUntil = now + core::randFloat(18.f, 30.f);
    m.nextTask = now + 3.0;
    return;
  }
  if (now < m.busyUntil && (m.busyPlaying || m.busyWith.valid()))
  {
    m.nextTask = now + 3.0;
    return;
  }
  // Something new to do.
  if (m.busyPlaying)
    game::clearTasks(m.ped, false);
  m.busyPlaying = false;
  m.busyWith = Ped{};
  const Vector3 here = game::pos(self);
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  const bool male = !game::has(kIsPedMale) || PED::IS_PED_MALE(m.ped) != FALSE;
  // A body near (not one a medic is on): the first officers see to it.
  if (m.slot % 2 == 0)
    for (const Ped& b : game::casualties(here, 35.f))
      // (Near you only: past 14 m from you they are called back, and went to and fro between the two.)
      if (game::exists(b) && game::dead(b) && !medicOn(b) && game::dist(game::pos(b), here) < 12.f)
      {
        m.busyWith = b;
        break;
      }
  // Your prisoners: someone keeps an eye on them.
  if (!m.busyWith.valid() && m.slot % 3 == 1)
  {
    const std::vector<Ped> held = contacts::custodyOnFoot();
    if (!held.empty() && game::distTo(held.front()) < 12.f)
      m.busyWith = held.front();
  }
  if (m.busyWith.valid())
  {
    m.busyUntil = now + 20.0; // time to get there
    m.nextTask = now;
    return;
  }
  // Every other turn: out to keep watch a few steps off.
  if (g_dynamic && !m.posted && core::chance(0.7f))
  {
    pickPost(m);
    if (game::moveTo(m.ped, m.post, 1.f))
    {
      m.posted = m.posting = true;
      m.busyUntil = now + 14.0; // time to get there
      m.nextTask = now + 1.0;
      return;
    }
  }
  // Otherwise: something an officer does on scene, a few steps from you.
  if (d > 7.f)
  {
    game::follow(m.ped, self, slotOffset(m.slot), 1.f);
    m.nextTask = now + 2.0;
    return;
  }
  m.posted = false;
  std::vector<uint32_t> jobs = {kArms, kArms, kNotebook, kNotebook, kPhone1, kPhone2, kPhonePhoto};
  if (male)
    for (uint32_t j : {kClipboard, kTablet, kCamera})
      jobs.push_back(j);
  const uint32_t job = jobs[size_t(core::randInt(0, int(jobs.size()) - 1))];
  play(job, kArms);
  m.busyPlaying = true;
  m.busyUntil = now + core::randFloat(18.f, 35.f);
  m.nextTask = now + 3.0;
}

// ---- EMS ----
// The ambulance drives to the patient (someone down near you; you, when it's you who's hurt), Code 3, with the way
// cleared as for any unit, and stops short of them: at a traffic stop or with your car parked along the road it
// pulls up in line behind your car, as backup does. The medics get out, one with the bag, and jog over. Each takes a
// patient; with one patient, the second medic kneels on the other side and the bag is set down. A patient who is
// down is looked over and worked on by a kneeling medic (the game's "kneel, inspect ground" clips: its data has no CPR
// clip that can be named), then:
//  - no pulse: resuscitation for ten seconds or so; better odds the sooner after death, none after five minutes.
//    Brought back, they're helped up; not, they're pronounced where they lie and the coroner is sent for
//    (coroner.cpp).
//  - alive: treated. The badly hurt walk to the ambulance with a medic, get in the back and are driven to hospital
//    Code 3; the others are let go. Your prisoner is treated and stays yours; a suspect who was brought back is yours
//    to take in.
//  - you: treated where you stand (hold still).
// When nobody is left, the bag is picked up, a medic walks over and tells you what was done, and they board and go.
// Pronounced and left for the coroner: no medic goes to them again.
std::vector<Ped> g_pronounced;

int healthPct(const Ped& p)
{
  const int max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
  return max > 0 ? ENTITY::GET_ENTITY_HEALTH(p) * 100 / max : 100;
}

bool down(const Ped& p)
{
  return game::dead(p) || game::ragdoll(p) || game::knockedOut(p);
}

bool officer(const Ped& p)
{
  return game::isCop(p) || fallen(p) || p == partner::ped();
}

// How a patient is called: officers by their rank and name, whether you know them or not.
std::string patientName(const Ped& p)
{
  for (const Fallen& f : g_fallen)
    if (f.ped == p && f.medic)
      return "one of the medics";
  return !(p == game::me()) && officer(p) ? core::fmt("Officer %s", persona::realName(p).c_str()) : persona::name(p);
}

// A medic of any ambulance has this one (the one helping them doesn't count).
bool medicHasOwn(const Ped& p)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.stage != Stage::Leaving)
      for (const Member& m : u.crew)
        if (m.patient == p && !m.assisting)
          return true;
  return false;
}

triage::Patient patientOf(const Ped& p, Vector3 from)
{
  triage::Patient t;
  t.dist = game::dist(from, game::pos(p));
  t.you = p == game::me();
  t.officer = !t.you && officer(p);
  t.dead = game::dead(p);
  t.down = down(p);
  t.asked = listed(g_wanted, p);
  t.deadFor = t.dead ? game::deadFor(p) : 0.0;
  t.taken = medicHasOwn(p);
  return t;
}

// Everybody waiting for a medic, on whichever ambulance's list they are, as seen from FROM.
void emsWaiting(Vector3 from, std::vector<Ped>* who, std::vector<triage::Patient>* what)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.stage != Stage::Leaving)
      for (const Ped& p : u.patients)
        if (game::exists(p) && !listed(*who, p))
        {
          who->push_back(p);
          what->push_back(patientOf(p, from));
        }
}

// This ambulance looks after them now.
void emsTakeOver(Unit& u, const Ped& p)
{
  for (Unit& o : g_units)
    if (&o != &u && o.type == Type::Ems)
      o.patients.erase(std::remove(o.patients.begin(), o.patients.end(), p), o.patients.end());
  if (!listed(u.patients, p))
    u.patients.push_back(p);
}

// An officer goes down while the medics are busy with others: the nearest one who hasn't begun to work goes over.
void emsOfficerFirst(Unit& u, double now)
{
  if (now < u.nextFirst)
    return;
  u.nextFirst = now + 0.5;
  std::vector<Ped> who;
  std::vector<triage::Patient> what;
  emsWaiting(game::pos(game::me()), &who, &what);
  const int next = triage::choose(what);
  if (next < 0 || !triage::first(what[size_t(next)]))
    return;
  const Ped p = who[size_t(next)];
  std::vector<triage::Medic> crew;
  for (const Member& m : u.crew)
  {
    triage::Medic k;
    const bool out = game::exists(m.ped) && !game::inVehicle(m.ped);
    k.free = out && m.med == kMedIdle;
    k.leaves = out && (m.med == kMedWalk || m.med == kMedAssess || (m.assisting && m.med != kMedIdle));
    k.forFirst = !m.assisting && game::exists(m.patient) && triage::first(patientOf(m.patient, game::pos(m.ped)));
    k.dist = game::dist(game::pos(m.ped), game::pos(p));
    crew.push_back(k);
  }
  const int goes = triage::calledAway(crew);
  if (goes < 0)
    return;
  core::log("ems: a medic leaves %s for officer %s, who's down", game::ref(u.crew[size_t(goes)].patient).c_str(),
            game::ref(p).c_str());
  emsFree(u.crew[size_t(goes)]);
}

// The dead and the hurt around you, every three seconds: you (on foot, under 80 %), anyone dead, and anyone alive
// under 75 % who isn't still running, fighting or driving. Nobody a medic has already seen to. Officers of yours who were
// knocked out too, and those who fell further off.
void emsScan(Unit& u, double now)
{
  if (now < u.nextScan)
    return;
  u.nextScan = now + 3.0;
  const Ped me = game::me();
  const Vector3 here = game::pos(me);
  auto add = [&](const Ped& p) {
    if (!game::exists(p) || (ours(p) && !game::knockedOut(p)) || listed(u.patients, p) || listed(u.treated, p) || listed(g_pronounced, p))
      return;
    for (const Unit& o : g_units)
      if (&o != &u && o.type == Type::Ems && ((o.stage != Stage::Leaving && listed(o.patients, p)) || listed(o.treated, p)))
        return;
    u.patients.push_back(p);
  };
  // Asked for by name: whatever state they're in.
  for (const Ped& p : g_wanted)
    if (game::exists(p) && !listed(u.patients, p) && !listed(u.treated, p))
      u.patients.push_back(p);
  if (!game::dead(me) && !game::inVehicle(me) && healthPct(me) < 80)
    add(me);
  for (const Ped& p : game::casualties(here, 60.f))
    if (!(p == me))
      add(p);
  for (const Fallen& f : g_fallen)
    if (game::exists(f.ped) && game::dead(f.ped) && game::dist(game::pos(f.ped), here) < triage::kOfficers)
      add(f.ped);
  for (const Unit& o : g_units)
    if (o.type != Type::Ems)
      for (const Member& m : o.crew)
        if (game::exists(m.ped) && game::isHuman(m.ped) && game::knockedOut(m.ped) &&
            game::dist(game::pos(m.ped), here) < triage::kOfficers)
          add(m.ped);
  const std::vector<Ped> hostile = callouts::hostiles();
  for (const Ped& p : game::nearbyPeds(50.f, 32))
  {
    if (p == me || !game::isHuman(p) || game::storyPed(p))
      continue;
    if (game::dead(p))
    {
      add(p);
      continue;
    }
    if (healthPct(p) >= 75 || game::inVehicle(p))
      continue;
    // Someone still fighting or running is no patient yet; nor are the walking wounded on their way somewhere.
    if (!contacts::inCustody(p) &&
        (listed(hostile, p) || pursuit::involves(p) || game::fleeing(p) || (!game::ragdoll(p) && game::speed(p) > 1.2f)))
      continue;
    add(p);
  }
}

// Where the ambulance is going: an officer who's down, else the patient nearest you, else you.
Vector3 emsScene(Unit& u, double now)
{
  const Ped me = game::me();
  const Vector3 here = game::pos(me);
  if (game::exists(u.car) && game::dist(game::pos(u.car), here) < 250.f)
    emsScan(u, now);
  float best = 1e9f;
  u.hasScene = false;
  u.scene = here;
  for (const Ped& p : u.patients)
  {
    if (p == me || !game::exists(p))
      continue;
    const float d = triage::rank(patientOf(p, here));
    if (d < best)
      best = d, u.scene = game::pos(p), u.hasScene = true;
  }
  return u.scene;
}

// At a traffic stop, or with your car parked along the road near the patient: in line behind your car.
bool emsLinesUp(const Unit& u)
{
  return u.type == Type::Ems && g_emsLineUp && game::exists(g_anchor) &&
         game::dist(u.hasScene ? u.scene : game::pos(game::me()), game::pos(g_anchor)) < 45.f;
}

// Beside the patient: to one side of the line the medic came along, the medic helping to the other side.
Vector3 kneelSpot(const Member& m, const Ped& p)
{
  const Vector3 a = game::pos(p), b = game::pos(m.ped);
  float dx = b.x - a.x, dy = b.y - a.y;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.2f)
    dx = 1.f, dy = 0.f;
  else
    dx /= len, dy /= len;
  const float turn = m.assisting ? -0.9f : 0.9f; // about 50 degrees
  const float c = std::cos(turn), s = std::sin(turn);
  return game::vec(a.x + (dx * c - dy * s) * 0.85f, a.y + (dx * s + dy * c) * 0.85f, a.z);
}

void emsDone(Unit& u, const Ped& p)
{
  if (!listed(u.treated, p))
    u.treated.push_back(p);
  u.patients.erase(std::remove(u.patients.begin(), u.patients.end(), p), u.patients.end());
  g_wanted.erase(std::remove(g_wanted.begin(), g_wanted.end(), p), g_wanted.end());
  g_wantedKept.erase(std::remove(g_wantedKept.begin(), g_wantedKept.end(), p), g_wantedKept.end());
}

// A free seat in the back of the ambulance for a patient (-2: none, or it has no back seats).
int emsSeat(const Unit& u)
{
  static bool s_logged = false;
  if (!carUsable(u))
    return -2; // (you took it, or it's a wreck)
  const int seats = game::passengerSeats(u.car);
  if (!s_logged)
  {
    s_logged = true;
    core::log("ems: the ambulance has %d passenger seat(s): %s", seats,
              seats >= 2 ? "patients ride in the back (seat 1 on)" : "no back seat, patients are treated on scene");
  }
  for (int seat = 1; seat < seats; ++seat)
    if (game::seatFree(u.car, seat) && seat - 1 >= int(u.aboard.size()))
      return seat;
  return -2;
}

// Treatment over: what becomes of the patient.
void emsOutcome(Unit& u, Member& m, double now)
{
  const Ped me = game::me();
  const Ped p = m.patient;
  const bool cop = !(p == me) && officer(p);
  const std::string who = patientName(p);
  const bool wasDown = m.wasDown;
  const bool wanted = listed(g_wanted, p);
  g_wanted.erase(std::remove(g_wanted.begin(), g_wanted.end(), p), g_wanted.end());
  emsDone(u, p);
  emsFree(m);
  if (p == me)
  {
    ENTITY::SET_ENTITY_HEALTH(me, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), Entity{}, FALSE, FALSE);
    ++u.treatedYou;
    core::notify("EMS patched you up.");
    return;
  }
  const bool held = contacts::inCustody(p);
  const bool suspect = !held && (contacts::isSuspect(p) || !callouts::reasonFor(p).empty() || pursuit::involves(p));
  bool revived = false;
  if (game::dead(p))
  {
    // Resuscitation: a fair chance soon after, none after about five minutes.
    const double t = game::deadFor(p);
    const float odds = t <= 0.0 ? 0.35f : t < 60.0 ? 0.65f : t < 180.0 ? 0.4f : t < 300.0 ? 0.15f : 0.f;
    game::forgetCasualty(p);
    if (!(core::chance(odds) && game::reviveOnFeet(p)))
    {
      // Left where they lie until the coroner comes for them.
      g_pronounced.push_back(p);
      if (g_pronounced.size() > 48)
        g_pronounced.erase(g_pronounced.begin());
      ++u.pronounced;
      core::notify("EMS couldn't revive %s: pronounced dead at the scene.%s", who.c_str(),
                   coroner::enabled() ? " The coroner has been called." : "");
      coroner::request(p);
      if (!u.saidPronounced)
        radio::unit("Medic unit", coroner::enabled() ? "Medic unit, one deceased, pronounced on scene. Requesting the coroner."
                                                             : "Medic unit, one deceased, pronounced on scene.");
      u.saidPronounced = true;
      core::log("ems: %s pronounced (dead for %.0f s, odds %.2f); the body stays", game::ref(p).c_str(), t, odds);
      return;
    }
    revived = true;
    ++u.revived;
    radio::unit("Medic unit", "Medic unit, we got a pulse back. Patient is stable.");
  }
  else if (game::ragdoll(p) || game::knockedOut(p))
    game::reviveOnFeet(p); // healed and helped to their feet
  else
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE); // on their feet already
  core::log("ems: %s %s (health before %d %%, %s)", game::ref(p).c_str(), revived ? "resuscitated" : "treated",
            m.healthBefore, held ? "your prisoner" : suspect ? "a suspect" : cop ? "an officer" : "a civilian");
  if (held && wanted)
  {
    // Your prisoner, and you called the medic for them: to hospital with a police car behind.
    int seat = emsSeat(u);
    if (seat < 0 && carUsable(u) && game::seatFree(u.car, 0))
      seat = 0;
    if (seat >= 0 && game::enterVehicle(p, u.car, seat, 1.f))
    {
      g_toHospital.push_back(p);
      game::keep(p);
      game::claim(p);
      game::ignoreWorld(p, true);
      u.aboard.push_back(p);
      m.patient = p;
      m.med = kMedEscort;
      m.medAt = now;
      m.patientSeat = seat;
      m.workUntil = now + 20.0 + double(game::dist(game::pos(p), game::pos(u.car))) / 1.2;
      core::notify("EMS is taking %s to hospital. A police car goes with them.", who.c_str());
      return;
    }
    contacts::hold(p, 1.0);
    ++u.handedBack;
    core::notify("The ambulance has no room for %s. Take them in yourself or call a transport.", who.c_str());
    return;
  }
  if (held)
  {
    // Your prisoner stays your prisoner: contacts has them stand or follow again.
    contacts::hold(p, 1.0);
    ++u.handedBack;
    core::notify("EMS treated your prisoner %s: fit to go, and back in your hands.", who.c_str());
    return;
  }
  if (suspect || contacts::known(p))
  {
    // Someone you stopped, or a suspect brought back: not let go and not driven off. They're yours to deal with.
    if (contacts::known(p))
      contacts::hold(p, 1.0);
    else if (!game::claimed(p))
      game::handsUp(p, me, 30000);
    ++u.handedBack;
    core::notify(revived ? "EMS brought %s back: stable, and yours to take in." : "EMS treated %s: all yours again.",
                 who.c_str());
    return;
  }
  // Badly hurt (found lying, or under 60 %) or just brought back: to hospital, in the back of the ambulance, walked
  // there by the medic.
  const int seat = (revived || wasDown || m.healthBefore < 60) && g_emsTransport && !game::claimed(p) ? emsSeat(u) : -2;
  if (seat >= 0 && game::enterVehicle(p, u.car, seat, 1.f))
  {
    game::keep(p);
    game::claim(p);
    game::ignoreWorld(p, true);
    u.aboard.push_back(p);
    m.patient = p;
    m.med = kMedEscort;
    m.medAt = now;
    m.patientSeat = seat;
    // Time to walk there: the ambulance can stand a way off.
    m.workUntil = now + 20.0 + double(game::dist(game::pos(p), game::pos(u.car))) / 1.2;
    core::notify(revived ? "EMS brought %s back! They're being taken to hospital." : "EMS treated %s: stable, going to hospital.",
                 who.c_str());
    core::log("ems: %s walks to the ambulance with a medic (seat %d)", game::ref(p).c_str(), seat);
    return;
  }
  ++u.treatedOnScene;
  if (!game::claimed(p))
  {
    game::wander(p);
    game::release(p); // back to the game's people (not kept for good)
  }
  core::notify(revived ? "EMS brought %s back! They're on their feet." : "EMS treated %s. They're back on their feet.",
               who.c_str());
}

// What the medic tells you before they go ("": there was nobody to see to).
std::string emsSummary(const Unit& u)
{
  std::vector<std::string> parts;
  auto count = [&](int k, const char* one, const char* many) {
    if (k > 0)
      parts.push_back(k == 1 ? std::string(one) : core::fmt(many, k));
  };
  count(u.revived, "we got one back", "we got %d back");
  count(int(u.aboard.size()), "one is coming to hospital with us", "%d are coming to hospital with us");
  count(u.treatedOnScene, "one treated and released here", "%d treated and released here");
  count(u.handedBack, "one patched up and back in your hands", "%d patched up and back in your hands");
  count(u.pronounced, "one didn't make it and stays for the coroner", "%d didn't make it and stay for the coroner");
  count(u.treatedYou, "you're patched up", "you're patched up");
  count(u.unreachable, "one we couldn't get to", "%d we couldn't get to");
  if (parts.empty())
    return std::string();
  std::string text;
  for (size_t i = 0; i < parts.size(); ++i)
    text += (i ? ", " : "") + parts[i];
  text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
  return text + ". We're clearing.";
}

// The medics have nobody left and you come up to one of them with something to look at: told to come over, or they had found
// nobody. Once for each ambulance.
bool walkedUp(const Unit& u)
{
  const Ped me = game::me();
  if (u.treatedYou > 0 || game::dead(me) || game::inVehicle(me) || game::speed(me) > 1.5f || healthPct(me) >= 95)
    return false;
  return std::any_of(u.crew.begin(), u.crew.end(), [&](const Member& m) {
    return game::exists(m.ped) && !game::inVehicle(m.ped) && game::dist(game::pos(m.ped), game::pos(me)) < 4.f;
  });
}

void emsOnScene(Unit& u, double now)
{
  const Ped me = game::me();
  if (u.sceneAt == 0)
    u.sceneAt = now;
  if (now - u.sceneAt > 420.0)
  {
    core::log("ems: seven minutes on scene: the unit clears");
    startLeaving(u, now);
    return;
  }
  emsScan(u, now);
  u.patients.erase(std::remove_if(u.patients.begin(), u.patients.end(), [](const Ped& p) { return !game::exists(p); }),
                   u.patients.end());
  if (g_emsAnim && !u.patients.empty())
    kneelReady(); // (asked for as they get out: in memory by the time they're beside someone)
  // The bag comes out of the ambulance with the medic who carries it.
  if (u.bagState == 1)
  {
    Member* c = bagCarrier(u);
    if (c && game::exists(c->ped) && !game::inVehicle(c->ped))
      bagToHand(u, "taken out of the ambulance");
  }
  emsOfficerFirst(u, now);
  bool busy = false;
  for (Member& m : u.crew)
  {
    if (game::inVehicle(m.ped) && m.med != kMedEscort)
    {
      // Still getting out (asked again now and then; after a minute the others go on without them).
      if (now >= m.nextTask)
      {
        game::leaveVehicle(m.ped);
        m.nextTask = now + 4.0;
      }
      busy = busy || now - u.sceneAt < 60.0;
      continue;
    }
    if (m.med == kMedIdle)
    {
      // The one who needs it most (triage.h), an officer who's down before all; from another ambulance's list too.
      Ped pick;
      {
        std::vector<Ped> who;
        std::vector<triage::Patient> what;
        emsWaiting(game::pos(m.ped), &who, &what);
        const int next = triage::choose(what);
        if (next >= 0)
        {
          pick = who[size_t(next)];
          emsTakeOver(u, pick);
          if (triage::first(what[size_t(next)]) && who.size() > 1)
            core::log("ems: officer %s first (%.0f m from the medic), before %d other(s)", game::ref(pick).c_str(),
                      what[size_t(next)].dist, int(who.size()) - 1);
        }
      }
      // Nobody of their own: they help the other medic with someone who is down.
      bool assisting = false;
      if (!pick.valid())
        for (const Member& o : u.crew)
          if (&o != &m && o.patient.valid() && !o.assisting && !(o.patient == me) && game::exists(o.patient) &&
              down(o.patient) && (o.med == kMedWalk || o.med == kMedAssess || o.med == kMedWork))
            pick = o.patient, assisting = true;
      if (!pick.valid())
        continue;
      m.patient = pick;
      m.assisting = assisting;
      m.med = kMedWalk;
      m.medAt = m.walkSince = now;
      m.nextTask = 0;
      m.walkWay = 0;
      m.walkPace = 0.f;
      m.stuckAt = 0;
      m.walkedOff = 0;
      m.kneeling = false;
      m.wasDead = game::dead(pick);
      m.wasDown = down(pick);
      m.healthBefore = m.wasDead ? 0 : healthPct(pick);
      m.medSpot = kneelSpot(m, pick);
    }
    busy = true;
    const Ped p = m.patient;
    if (!game::exists(p))
    {
      emsFree(m);
      continue;
    }
    const bool player = p == me;
    const Vector3 at = game::pos(m.ped);
    const float d = game::dist(at, game::pos(p));
    // The medic helping: only while the other one is still with this patient, and nobody else needs a medic.
    if (m.assisting)
    {
      bool wanted = false, other = false;
      for (const Member& o : u.crew)
        wanted = wanted || (&o != &m && o.patient == p && !o.assisting &&
                            (o.med == kMedWalk || o.med == kMedAssess || o.med == kMedWork));
      std::vector<Ped> who;
      std::vector<triage::Patient> what;
      emsWaiting(at, &who, &what);
      other = triage::choose(what) >= 0;
      if (!wanted || other)
      {
        emsFree(m);
        continue;
      }
    }
    switch (m.med)
    {
    case kMedWalk:
    {
      bool there = false;
      if (player)
        there = d < 2.6f && game::speed(me) < 1.5f && !game::inVehicle(me);
      else
      {
        if (game::dist2d(m.medSpot, game::pos(p)) > 1.6f)
          m.medSpot = kneelSpot(m, p), m.walkPace = 0.f; // they moved
        there = game::dist2d(at, m.medSpot) < 0.8f || d < 1.2f;
      }
      if (!there && now >= m.nextTask)
      {
        // Jogging over; walking the last steps. Not moving since the last look: the next way of walking there (to
        // the spot beside them, then to a place a step off them, then to them: a body is no walking target for
        // every one of the game's tasks).
        const bool stalled = !player && m.stuckAt != 0 && game::dist(at, m.walkedFrom) < 0.6f;
        if (stalled)
          ++m.walkWay;
        m.walkedFrom = at;
        m.stuckAt = now;
        const float pace = d > 6.f ? 2.f : 1.f;
        const int way = m.walkWay % 3;
        // The walk is given once and left to run (given anew, the game plans the route again and they falter): again
        // only for a new pace, a patient who moved, or a medic who has stopped. You are followed as you move.
        const bool again = stalled || pace != m.walkPace;
        if (player)
          game::goTo(m.ped, me, 1.8f, pace);
        else if (again && way == 2)
          game::goTo(m.ped, p, 0.9f, pace);
        else if (again && (way == 1 || !game::moveTo(m.ped, m.medSpot, pace)))
          game::follow(m.ped, p, game::vec(0.85f, 0.f, 0.f), pace);
        m.walkPace = pace;
        m.nextTask = now + 3.0;
      }
      // Someone who was on their feet and has walked off isn't followed about.
      if (!there && !player && !m.assisting && !down(p) && !listed(g_wanted, p) && now - m.walkSince > 6.0 &&
          (game::speed(p) > 1.5f || d > 70.f))
      {
        core::log("ems: %s walked off before a medic got to them: left", game::ref(p).c_str());
        emsDone(u, p);
        emsFree(m);
        continue;
      }
      if (!there && player && now - m.walkSince > 45.0)
      {
        core::notify("EMS: come over to the medics when you want that looked at.");
        u.toldYou = true;
        emsDone(u, p);
        emsFree(m);
        continue;
      }
      if (!there && !player && (m.walkWay >= 3 || now - m.walkSince > 90.0))
      {
        // No way of walking there worked. A few steps off: they work from where they are. Further: put beside the
        // patient only where you can't see it; in your view they keep trying for a minute, then give up.
        if (d < 3.5f || m.assisting)
          there = true;
        else if (!onScreen(m.ped) && !pointOnScreen(m.medSpot))
        {
          game::teleport(m.ped, m.medSpot);
          there = true;
          core::log("ems: a medic couldn't walk to %s (%.0f m off): put beside them out of your sight", game::ref(p).c_str(), d);
        }
        else if (now - m.walkSince > 60.0)
        {
          ++u.unreachable;
          core::log("ems: a medic couldn't get to %s (%.0f m off, in your view): given up", game::ref(p).c_str(), d);
          if (listed(g_wanted, p))
            stopWaiting(p);
          emsDone(u, p);
          emsFree(m);
          continue;
        }
      }
      if (!there)
        break;
      if (!u.loggedWalk)
      {
        u.loggedWalk = true;
        static const char* const kWays[] = {"to the spot beside them", "to a step off them", "to them"};
        core::log("ems: a medic reached %s on foot in %.0f s (walk task: %s, tried %d)",
                  player ? "you" : game::ref(p).c_str(), now - m.walkSince, player ? "to you" : kWays[m.walkWay % 3],
                  m.walkWay + 1);
      }
      game::clearTasks(m.ped, false);
      game::turnToFace(m.ped, p);
      if (!player && down(p) && g_emsAnim && game::dist(game::pos(m.ped), game::pos(p)) < 3.5f)
      {
        m.kneeling = true;
        m.kneelStep = 0;
        m.kneelAt = now + 0.9; // (turned to them by then)
      }
      else
        game::standStill(m.ped, 25000);
      if (!player && down(p) && u.bagState == 2 && bagCarrier(u) == &m)
        bagDown(u);
      // Someone on their feet holds still for the medic (your contacts aren't given anything new: they stand already).
      if (!player && !down(p) && !m.assisting)
      {
        if (contacts::known(p))
          contacts::hold(p, 25.0);
        else if (!game::claimed(p))
        {
          game::clearTasks(p, false);
          game::turnToFace(p, m.ped);
          game::standStill(p, 20000);
        }
      }
      m.med = kMedAssess;
      m.medAt = now;
      break;
    }
    case kMedAssess:
    case kMedWork:
    {
      emsKneel(m, now);
      if (m.assisting)
        break; // kneeling opposite until the other medic is done
      if (player && (d > 4.5f || game::inVehicle(me)))
      {
        // You walked off: once more, then it's left.
        if (++m.walkedOff >= 2)
        {
          core::notify("EMS: come over to the medics when you want that looked at.");
          u.toldYou = true;
          emsDone(u, p);
          emsFree(m);
          continue;
        }
        m.med = kMedWalk;
        m.walkSince = now;
        m.nextTask = 0;
        break;
      }
      if (m.med == kMedAssess)
      {
        if (now - m.medAt < 3.5)
          break;
        if (m.kneeling && !u.loggedKneel)
        {
          u.loggedKneel = true;
          core::log("ems: medic by the patient: %s", anim::playing(m.ped, kKneelStay) || anim::playing(m.ped, kKneelDown)
                                                         ? "down on a knee"
                                                         : "NOT kneeling (they stand instead)");
        }
        m.med = kMedWork;
        m.medAt = m.healAt = now;
        const std::string who = patientName(p);
        if (player)
        {
          m.workUntil = now + 5.0;
          core::notify("Medic: \"Hold still, officer. Let me look at that.\"");
        }
        else if (game::dead(p))
        {
          m.workUntil = now + core::randFloat(10.f, 13.f);
          core::notify("EMS: %s has no pulse. Starting CPR.", who.c_str());
        }
        else if (down(p))
        {
          m.workUntil = now + 7.5;
          core::notify("EMS: %s is breathing. Treating them where they lie.", who.c_str());
        }
        else
        {
          m.workUntil = now + 5.5;
          core::notify("EMS is treating %s.", who.c_str());
        }
        break;
      }
      // You feel better as they work, not all at once at the end.
      if (player && now - m.healAt > 1.0)
      {
        m.healAt = now;
        const int max = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), cur = ENTITY::GET_ENTITY_HEALTH(me);
        if (cur > 0 && cur < max)
          ENTITY::SET_ENTITY_HEALTH(me, cur + std::max(1, (max - cur) / 3), Entity{}, FALSE, FALSE);
      }
      if (now >= m.workUntil)
        emsOutcome(u, m, now);
      break;
    }
    case kMedEscort:
    {
      const int seat = m.patientSeat;
      bool in = game::inVehicle(p) && game::vehicleOf(p) == u.car;
      if (game::dead(p) || !carUsable(u))
      {
        emsLetGo(u, p);
        emsFree(m);
        continue;
      }
      // You stopped them on the way there: yours to deal with, as anyone you had stopped before (told to stand by you and to
      // get in by the medic, they did neither, and were put in the ambulance after 50 s).
      if (!in && contacts::known(p) && !listed(g_toHospital, p))
      {
        core::log("ems: %s is stopped by you on the way to the ambulance: they stay", game::ref(p).c_str());
        core::notify("EMS treated %s: all yours again.", patientName(p).c_str());
        emsLetGo(u, p);
        ++u.handedBack;
        emsFree(m);
        continue;
      }
      if (!in && now > m.workUntil)
      {
        // Didn't get in: seated only where you can't see it; in your view they're let go where they stand.
        if (!onScreen(p) && !carOnScreen(u.car) && game::seatFree(u.car, seat))
          in = game::seatIn(p, u.car, seat);
        core::log("ems: %s didn't board in %.0f s: %s", game::ref(p).c_str(), now - m.medAt,
                  in ? "seated out of your sight" : "let go on scene (in your view)");
        if (!in)
        {
          emsLetGo(u, p);
          ++u.treatedOnScene;
        }
        emsFree(m);
        continue;
      }
      if (in)
      {
        core::log("ems: %s is in the ambulance (%.0f s after treatment)", game::ref(p).c_str(), now - m.medAt);
        emsFree(m);
        continue;
      }
      if (now >= m.nextTask)
      {
        if (d > 2.5f)
          game::follow(m.ped, p, game::vec(0.9f, -0.6f, 0.f), d > 8.f ? 2.f : 1.f);
        // Standing about: told again. Not while they're at the door getting in, which began all over each time, nor sooner
        // than they could have got in.
        if (now - m.medAt > 12.0 && now - m.stuckAt > 8.0 && game::speed(p) < 0.2f && !onfoot::gettingIn(p))
        {
          game::enterVehicle(p, u.car, seat, 1.f);
          m.stuckAt = now;
        }
        m.nextTask = now + 2.5;
      }
      break;
    }
    default:
      emsFree(m);
      break;
    }
  }
  if (busy || !u.patients.empty())
  {
    u.idleSince = 0;
    if (u.brief == 1)
      u.brief = 0; // someone needs them after all: the word with you comes after
    return;
  }
  if (u.idleSince == 0)
    u.idleSince = now;
  if (walkedUp(u))
  {
    core::log("ems: you came up to the medics (%d %% health): they see to you", healthPct(me));
    u.treated.erase(std::remove(u.treated.begin(), u.treated.end(), me), u.treated.end());
    u.patients.push_back(me);
    return;
  }
  // The bag is picked up again: the medic walks to it.
  if (u.bagState == 3 && game::exists(u.bag))
  {
    Member* c = bagCarrier(u);
    const float d = c ? game::dist(game::pos(c->ped), game::pos(u.bag)) : 0.f;
    if (!c || d < 1.6f || now - u.idleSince > 12.0)
    {
      if (c && (d < 4.f || !onScreen(u.bag)))
        bagToHand(u, "picked up again");
      else
      {
        u.bagState = 4; // left where it stands: it goes when the unit does
        core::log("ems: the bag couldn't be reached (%.0f m off, in your view): left there until the unit has gone", d);
      }
    }
    else if (now >= c->nextTask)
    {
      if (!game::moveTo(c->ped, game::pos(u.bag), 1.f))
        game::goTo(c->ped, u.bag, 1.f, 1.f);
      c->nextTask = now + 3.0;
    }
    if (u.bagState == 3)
      return;
  }
  if (now - u.idleSince < 3.0)
    return; // a moment: someone else may turn out to need them
  Member& lead = u.crew.front();
  // Hurt, and sitting in a car near them: nobody can look at you there.
  // (Not once they've patched you up: they do that one time.)
  const bool hurt = u.treatedYou == 0 && !game::dead(me) && healthPct(me) < 80 && !pursuit::active() &&
                    game::dist(game::pos(lead.ped), game::pos(me)) < 45.f;
  const bool seated = hurt && game::inVehicle(me);
  if (seated && !u.toldYou)
  {
    u.toldYou = true;
    core::notify("EMS: step out and they'll look at you.");
    core::log("ems: you're hurt (%d %%) and in a car: told to step out", healthPct(me));
  }
  const std::string done = emsSummary(u);
  // A word with you before they go: a medic walks over and says what was done.
  if (u.brief < 2)
  {
    const bool close = g_emsBrief && !game::inVehicle(me) && !game::dead(me) && !pursuit::active() &&
                      game::dist(game::pos(lead.ped), game::pos(me)) < 45.f;
    // (With one patient you have only just read what became of them; told to come over, you know what they're waiting for.)
    const std::string word = done.empty() ? (u.toldYou ? "" : "Nobody hurt that we can see. Look at them and pick Call medic.")
                             : u.treated.size() > 1 || u.unreachable > 0 ? done
                                                                         : "";
    if (u.brief == 0)
    {
      u.brief = 1;
      u.briefAt = now;
      lead.nextTask = 0;
    }
    const float d = game::dist(game::pos(lead.ped), game::pos(me));
    if (!close)
    {
      if (!word.empty())
        core::notify("EMS: %s", word.c_str());
      u.brief = 2;
      u.briefAt = now;
    }
    else if (d < 3.2f || now - u.briefAt > 14.0)
    {
      game::clearTasks(lead.ped, false);
      game::turnToFace(lead.ped, me);
      game::speak(lead.ped, game::speech::kGreet, me);
      if (!word.empty())
        core::notify("Medic: \"%s\"", word.c_str());
      core::log("ems: a medic came to tell you what was done, %.1f m from you (%.0f s after setting off): %s", d, now - u.briefAt,
                done.empty() ? "nobody to see to" : word.empty() ? "one patient, no more words" : "said");
      u.brief = 2;
      u.briefAt = now;
    }
    else if (now >= lead.nextTask)
    {
      game::goTo(lead.ped, me, 2.2f, 1.f);
      lead.nextTask = now + 2.5;
    }
    return;
  }
  if (now - u.briefAt < triage::lingers(done.empty(), hurt, seated))
    return; // they stand with you a moment, or wait for somebody to come over
  if (!u.aboard.empty())
  {
    u.transporting = true;
    radio::unit("Medic unit", core::fmt("Medic unit transporting %s to hospital, code three.", u.aboard.size() == 1 ? "one" : "patients"));
  }
  core::log("ems: clearing the scene: %d resuscitated, %d to hospital, %d treated on scene, %d handed back, %d pronounced, "
            "you %d, not reached %d",
            u.revived, int(u.aboard.size()), u.treatedOnScene, u.handedBack, u.pronounced, u.treatedYou, u.unreachable);
  startLeaving(u, now);
}

// Someone going for you or an officer with their fists: no gun for that. The taser when nobody is in the way, else they're
// pulled off, held and cuffed. (Only people with a gun counted before: officers stood and watched you being beaten.)
bool brawlStep(Member& m, double now)
{
  Ped who;
  float d = 60.f;
  for (const Ped& p : scene::brawlers())
  {
    bool taken = false; // somebody is cuffing them: pulling them off again would break that up
    for (const Unit& o : g_units)
      for (const Member& w : o.crew)
        taken = taken || (&w != &m && w.arresting == p);
    if (taken)
      continue;
    const float to = game::dist(game::pos(p), game::pos(m.ped));
    if (to < d)
      d = to, who = p;
  }
  if (!who.valid())
    return false;
  if (game::inVehicle(m.ped))
  {
    if (now >= m.nextTask)
      game::leaveVehicle(m.ped), m.nextTask = now + 2.0;
    return true;
  }
  const bool down = game::ragdoll(who);
  if (d < 1.9f || (down && d < 3.f))
  {
    if (m.tasing)
      taserAway(m);
    game::clearTasks(m.ped, false);
    if (!down)
      game::clearTasks(who, true);
    contacts::stop(who, false, true); // held after swinging at an officer: high risk
    game::handsUp(who, m.ped, 15000);
    contacts::hold(who, 15.0);
    persona::conduct(who).fought = true;
    scene::calmed(who);
    core::log("backup: officer %s pulls %s off (%s)", game::ref(m.ped).c_str(), game::ref(who).c_str(), down ? "down" : "on their feet");
    static const char* const kHeld[] = {"Got you! Hands behind your back!", "That's assault on an officer, pal.", "Stay down! Stop resisting!"};
    radio::pedSay(m.ped, kHeld[core::randInt(0, 2)], true);
    m.target = Ped{};
    takeIntoCustody(m.ped, who);
    return true;
  }
  const float fromYou = game::distTo(who);
  const bool sees = (ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(m.ped, who, 17, FALSE) & 0xFF) != 0;
  const bool shoot = m.taser == 1 && !down && d < 10.f && d > 2.5f && sees && fromYou > 2.8f;
  if (shoot)
  {
    if (!m.tasing)
    {
      WEAPON::SET_CURRENT_PED_WEAPON(m.ped, m.taserHash, TRUE, 0, FALSE, FALSE, 0);
      game::fight(m.ped, who);
      m.tasing = true;
      m.target = who;
      m.nextTask = now + 2.5;
      core::log("backup: officer %s tasing %s (%.0f m), who was fighting", game::ref(m.ped).c_str(), game::ref(who).c_str(), d);
    }
    return true;
  }
  if (m.tasing)
  {
    taserAway(m);
    game::clearTasks(m.ped, false);
    m.nextTask = 0;
  }
  if (who != m.target || now >= m.nextTask)
  {
    if (who != m.target)
    {
      core::log("backup: officer %s goes to pull %s off (%.0f m)", game::ref(m.ped).c_str(), game::ref(who).c_str(), d);
      static double s_nextShout = 0;
      if (now >= s_nextShout)
      {
        s_nextShout = now + 6.0;
        static const char* const kShout[] = {"Hey! Get off them!", "Police! Back off! Now!", "Hands off! Get on the ground!"};
        radio::pedSay(m.ped, kShout[core::randInt(0, 2)], true);
      }
    }
    game::goTo(m.ped, who, 0.7f, 3.f);
    game::sprint(m.ped);
    m.target = who;
    m.nextTask = now + 1.0;
  }
  return true;
}

// Somebody you've stopped who is on foot by now: the nearest to you.
Ped stoppedOnFoot()
{
  Ped best;
  float bestD = 25.f;
  for (const Ped& p : contacts::withYou())
    if (contacts::isStopped(p) && !contacts::inCustody(p) && game::exists(p) && !game::dead(p) && !game::inVehicle(p))
      if (const float d = game::distTo(p); d < bestD)
        bestD = d, best = p;
  return best;
}

// Which of the officers with you on foot this one is, 0 first.
int placeAmong(const Ped& officer)
{
  int n = 0;
  for (const Unit& o : g_units)
    if (police(o.type) && o.stage == Stage::OnScene && !o.mounted && !o.released && !o.guarding.valid())
      for (const Member& m : o.crew)
      {
        if (m.ped == officer)
          return n;
        n += game::exists(m.ped) && !game::dead(m.ped) && !m.arresting.valid() && !m.escorting.valid() ? 1 : 0;
      }
  return n;
}

// Contact and cover: you deal with somebody on foot, and the first officer stands beside them, out of your way and with a
// clear view of their hands; the second watches whoever is still in the car, or stands on the other side.
bool coverYou(Member& m, double now)
{
  const Ped them = stoppedOnFoot(), self = game::me();
  if (!them.valid() || game::inVehicle(self))
    return false;
  const int n = placeAmong(m.ped);
  if (n > 1)
    return false;
  const Vector3 y = game::pos(self), t = game::pos(them), h = game::pos(m.ped);
  const Ped driver = contacts::stoppedDriverNear(45.f);
  const Vehicle car = game::exists(driver) && driver == them ? contacts::carOfStop(driver) : Vehicle{};
  if (n == 1 && game::exists(car))
  {
    bool someone = false;
    for (int i = -1; i < std::min(3, game::passengerSeats(car)); ++i)
      someone = someone || game::exists(i < 0 ? game::driverOf(car) : VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i));
    if (someone)
    {
      const Vector3 spot = game::offset(car, 1.9f, -1.3f, 0.f);
      if (game::dist2d(h, spot) > 1.5f)
        game::moveTo(m.ped, spot, game::dist2d(h, spot) > 12.f ? 2.f : 1.f);
      else
        game::turnToFace(m.ped, car);
      m.nextTask = now + 2.5;
      return true;
    }
  }
  // Fine where they are: near enough, not between the two of you and not on top of either.
  const bool busy = sobriety::busy(them) || arrestscene::busy(them); // (that takes room)
  const float off = busy ? 4.5f : 3.f, d = game::dist2d(h, t);
  const bool good = d > off - 1.f && d < off + 1.5f && codefiverules::offLine(h.x, h.y, y.x, y.y, t.x, t.y) > 1.f && game::dist2d(h, y) > 1.6f;
  if (good)
  {
    game::turnToFace(m.ped, them);
    m.nextTask = now + 2.5;
    return true;
  }
  // The side away from the traffic for the first one (the right of the stopped car, or of yours).
  const codefiverules::Side a = codefiverules::coverOf(y.x, y.y, t.x, t.y, false, off), b = codefiverules::coverOf(y.x, y.y, t.x, t.y, true, off);
  const Vehicle by = game::exists(car) ? car : contacts::lastVehicle();
  bool first = true;
  if (game::exists(by))
  {
    const Vector3 r = game::offset(by, 10.f, 0.f, 0.f), o = game::pos(by);
    first = (a.x - o.x) * (r.x - o.x) + (a.y - o.y) * (r.y - o.y) >= (b.x - o.x) * (r.x - o.x) + (b.y - o.y) * (r.y - o.y);
  }
  codefiverules::Side s = (n == 0) == first ? a : b;
  const Vector3 chest = game::vec(t.x, t.y, t.z + 0.2f);
  constexpr int kInTheWay = 1 | 2 | 16; // the map, vehicles and objects
  if (game::solidBetween(chest, game::vec(s.x, s.y, chest.z), kInTheWay, them))
  {
    s = (n == 0) == first ? b : a;
    if (n > 0 || game::solidBetween(chest, game::vec(s.x, s.y, chest.z), kInTheWay, them))
    {
      game::turnToFace(m.ped, them); // (no room on either side: from where they stand)
      m.nextTask = now + 3.0;
      return true;
    }
  }
  game::moveTo(m.ped, game::vec(s.x, s.y, t.z), game::dist2d(h, t) > 12.f ? 2.f : 1.f);
  m.nextTask = now + 1.5;
  return true;
}

void onSceneMember(Unit& u, Member& m, double now, const std::vector<Ped>& threats, const std::vector<Ped>& runners)
{
  const Ped self = game::me();
  // (Not the walk to a suspect while someone close is shooting: that waits.)
  bool underFire = false;
  if (m.arresting.valid() && m.arrestAt == 0)
    for (const Ped& t : threats)
      underFire = underFire || (!(t == m.arresting) && scene::shootingLately(t) &&
                                game::dist(game::pos(t), game::pos(m.ped)) < 60.f);
  if (underFire)
    m.arrestSince = now;
  else if (arrestStep(m, now))
    return;
  // Just arrived: a moment in the car before getting out (not when there is someone to fight or chase).
  if (m.outAt != 0)
  {
    if (now < m.outAt && threats.empty() && runners.empty())
      return;
    m.outAt = 0;
    if (threats.empty() && runners.empty() && game::inVehicle(m.ped))
    {
      game::leaveVehicle(m.ped);
      m.nextTask = now + 3.0;
      return;
    }
  }
  // A fight: take on the nearest hostile suspect.
  Ped best;
  float bestD = 150.f;
  for (const Ped& t : threats)
  {
    const float d = game::dist(game::pos(t), game::pos(m.ped));
    if (d < bestD && !scene::brawling(t)) // (with their fists: below)
      bestD = d, best = t;
  }
  if (!best.valid() && brawlStep(m, now))
    return;
  if (!game::inVehicle(m.ped))
    m.exitTries = 0;
  if (best.valid())
  {
    if (m.escorting.valid() && escort::by(m.escorting) == m.ped)
      escort::letGo(m.escorting, "there's a fight");
    // Out of the car first, then the fight (after a few tries they fight from where they sit).
    if (game::inVehicle(m.ped) && m.exitTries < 4)
    {
      if (now >= m.nextTask)
      {
        game::leaveVehicle(m.ped);
        ++m.exitTries;
        m.nextTask = now + 2.0;
      }
      return;
    }
    if (m.tasing)
    {
      taserAway(m);
      m.target = Ped{}; // a new fight, with the gun
    }
    // Can't see the shooter for a few seconds (behind cover, round a corner): run in towards them, then fight
    // again from there. Officers find the fight rather than wait behind their car.
    const bool sees = (ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(m.ped, best, 17, FALSE) & 0xFF) != 0;
    if (sees || bestD < 12.f)
      m.blindSince = 0;
    else if (m.blindSince == 0)
      m.blindSince = now;
    if (m.pushUntil > now)
    {
      if (sees || bestD < 12.f)
        m.pushUntil = 0, m.nextTask = 0; // in sight: back to fighting
      else
        return;
    }
    if (m.blindSince != 0 && now - m.blindSince > 5.0 && !game::inVehicle(m.ped))
    {
      game::goTo(m.ped, best, 8.f, 2.f);
      m.pushUntil = now + 6.0;
      m.blindSince = now;
      m.target = best;
      return;
    }
    // Re-tasked when the target changes, or every few seconds while they aren't actually fighting it.
    const bool inCombat = (PED::IS_PED_IN_COMBAT(m.ped, best) & 0xFF) != 0;
    if (best != m.target || (now >= m.nextTask && !inCombat))
    {
      if (best != m.target)
        core::log("backup: officer %s engaging %s (%.0f m)", game::ref(m.ped).c_str(), game::ref(best).c_str(), bestD);
      readyToFight(m.ped);
      game::fight(m.ped, best);
      m.target = best;
      m.nextTask = now + 4.0;
    }
    return;
  }
  if (escortStep(m, now) || guardStep(u, m, now, !runners.empty()))
    return;
  // A runner on foot nearby: run them down flat out (no shooting); the pursuit has them give up when an
  // officer reaches them, and the officer then cuffs them.
  Ped runner;
  float runnerD = 250.f;
  for (const Ped& r : runners)
  {
    const float d = game::dist(game::pos(r), game::pos(m.ped));
    if (d < runnerD)
      runnerD = d, runner = r;
  }
  if (runner.valid())
  {
    // Close behind a runner on foot, in clear sight: the taser. Once they're down, the officer closes in and the
    // pursuit has them give up (the officer cuffs them).
    constexpr uint64_t kIsRagdoll = 0xA7E3A4AAB81B1688ull;
    const bool down = game::has(kIsRagdoll) && (vh::invoke<uint64_t>(kIsRagdoll, runner) & 0xFF);
    const bool sees = (ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(m.ped, runner, 17, FALSE) & 0xFF) != 0;
    if (m.taser == 1 && !game::inVehicle(m.ped) && !down && runnerD < 14.f && sees)
    {
      if (!m.tasing)
      {
        WEAPON::SET_CURRENT_PED_WEAPON(m.ped, m.taserHash, TRUE, 0, FALSE, FALSE, 0);
        game::fight(m.ped, runner);
        m.tasing = true;
        m.target = runner;
        m.nextTask = now + 2.5;
        core::log("backup: officer %s tasing %s (%.0f m)", game::ref(m.ped).c_str(), game::ref(runner).c_str(), runnerD);
      }
      return;
    }
    if (m.tasing && (down || runnerD > 18.f || !sees))
    {
      taserAway(m);
      game::clearTasks(m.ped, false);
      m.nextTask = 0;
    }
    if (runner != m.target || now >= m.nextTask)
    {
      if (game::inVehicle(m.ped))
        game::leaveVehicle(m.ped);
      else
        game::goTo(m.ped, runner, 0.5f, 3.f);
      m.target = runner;
      m.nextTask = now + 1.5;
    }
    return;
  }
  if (m.tasing)
  {
    taserAway(m);
    game::clearTasks(m.ped, false);
  }
  if (m.target.valid())
  {
    m.target = Ped{};
    game::clearTasks(m.ped, false);
    m.nextTask = 0;
  }
  // A Code 5 stop: behind cover with their guns on the car, and one of them orders everyone out (codefive.cpp).
  if (police(u.type) && !u.mounted && codefive::officer(m.ped, u.car, true, now))
  {
    u.reported = true; // (busy: no word with you first)
    m.busyPlaying = m.posting = false;
    m.busyWith = Ped{};
    m.busyUntil = 0;
    m.nextTask = now + 0.3;
    return;
  }
  if (now < m.nextTask || u.mounted)
    return;
  const float d = game::distTo(m.ped);
  if (game::inVehicle(m.ped))
  {
    game::leaveVehicle(m.ped);
    m.nextTask = now + 4.0;
    return;
  }
  if (g_dynamic && !u.reported && police(u.type) && &m == &u.crew.front() && d < 20.f)
  {
    // (One word for all of them: a second unit pulling up right behind the first goes straight to its place.)
    u.reported = true;
    if (g_checkInAt == 0 || now - g_checkInAt > 25.0)
    {
      g_checkInAt = now;
      g_checkInLine = checkIn();
      game::turnToFace(m.ped, self);
      radio::pedSay(m.ped, g_checkInLine);
      m.nextTask = now + 2.5;
      return;
    }
    core::log("backup: %s here without a word: another unit checked in %.0f s ago", kNames[int(u.type)], now - g_checkInAt);
  }
  // On a traffic stop, backup is there to help: the first officer covers the passenger side of the stopped car (a
  // step back from the rear door, watching the occupants), the others stand by you. Guns stay holstered.
  const Ped driver = contacts::stoppedDriverNear(45.f);
  const Vehicle stopped = game::exists(driver) && game::inVehicle(driver) ? game::vehicleOf(driver) : Vehicle{};
  if (game::exists(stopped) && m.slot % 2 == 0)
  {
    // With your partner at the passenger side's rear door, this officer stands back behind them (not shoulder to
    // shoulder in the same spot).
    const Vector3 off = partner::present() ? game::vec(2.8f, -3.6f, 0.f) : game::vec(1.9f, -1.3f, 0.f);
    const Vector3 spot = game::offset(stopped, off.x, off.y, 0.f);
    if (game::dist(game::pos(m.ped), spot) > 1.5f)
      game::follow(m.ped, stopped, off, game::dist(game::pos(m.ped), spot) > 12.f ? 2.f : 1.f);
    else
      game::turnToFace(m.ped, driver);
    m.nextTask = now + 2.5;
    return;
  }
  if (game::exists(stopped))
  {
    // The other officer stays out of the lane: by the right-hand side of your car (the next one a step further
    // back), watching the stopped car. Without your car near, beside you as before.
    const Vehicle mine = contacts::lastVehicle();
    if (game::exists(mine) && mine != stopped && mine != u.car && game::dist(game::pos(mine), game::pos(stopped)) < 40.f)
    {
      const Vector3 off = game::vec(1.9f, -0.6f - 1.3f * float((m.slot / 2) % 3), 0.f);
      const float away = game::dist(game::pos(m.ped), game::offset(mine, off.x, off.y, 0.f));
      if (away > 1.5f)
        game::follow(m.ped, mine, off, away > 12.f ? 2.f : 1.f);
      else
        game::turnToFace(m.ped, driver);
      m.nextTask = now + 2.5;
      return;
    }
    if (d > 4.f)
      game::follow(m.ped, self, slotOffset(m.slot), d > 15.f ? 3.f : 2.f);
    else
      game::turnToFace(m.ped, stopped);
    m.nextTask = now + 4.0;
    return;
  }
  if (police(u.type) && coverYou(m, now))
    return;
  busyOnScene(u, m, now, d);
}

// A Code 2 unit after a suspect, or on its way to a Code 5 stop, goes Code 3 (lights and siren), and back to Code 2 when
// that's over.
void codeForChase(Unit& u, bool chasing)
{
  if (chasing == u.raised || (chasing && u.code3) || !game::exists(u.car))
    return;
  u.raised = u.code3 = chasing;
  u.nextSiren = 0;
  if (!chasing)
    game::siren(u.car, false);
  elights::keep(u.car, chasing);
  core::log("backup: %s %s", kNames[int(u.type)], !chasing ? "is back to Code 2" : codefive::on() ? "goes Code 3 for the Code 5 stop" : "goes Code 3 for the chase");
}

// Shooting while a police unit is still close (getting back in, or only just pulling away): they stay.
bool turnBack(Unit& u, double now, const std::vector<Ped>& threats)
{
  if (u.dismissed || !police(u.type) || u.type == Type::Air || !duty::on() || threats.empty())
    return false;
  const Ped driver = driverOf(u);
  const Vector3 at = game::exists(u.car) ? game::pos(u.car) : game::exists(driver) ? game::pos(driver) : game::pos(game::me());
  bool close_ = false;
  for (const Ped& t : threats)
    close_ = close_ || (game::exists(t) && !game::dead(t) && game::dist(game::pos(t), at) < 90.f);
  bool alive = false;
  for (const Member& m : u.crew)
    alive = alive || (game::exists(m.ped) && !game::dead(m.ped));
  if (!close_ || !alive || now - u.turnedAt < 20.0)
    return false;
  u.turnedAt = now;
  offroad::cancel(u.car);
  u.escort = Vehicle{};
  u.stage = Stage::OnScene;
  u.released = false;
  u.clearAt = 0;
  mark(u);
  u.mounted = false;
  u.chaseTarget = Ped{};
  u.arrivedAt = now;
  u.nextTask = now;
  if (carUsable(u) && game::exists(driver) && game::inVehicle(driver))
  {
    game::haltVehicle(u.car, driver);
    u.halted = true;
  }
  for (Member& m : u.crew)
  {
    m.nextTask = 0;
    m.outAt = 0;
    m.target = Ped{};
    if (!game::exists(m.ped) || game::dead(m.ped))
      continue;
    if (game::inVehicle(m.ped))
      game::leaveVehicle(m.ped);
    else
      game::clearTasks(m.ped, false);
  }
  core::log("backup: %s turns back: shooting", kNames[int(u.type)]);
  radio::unit(radioName(u.type), "Shots fired, we're turning back!");
  return true;
}

// Yours or another unit's car stands right in front of it.
bool carInFront(const Vehicle& car)
{
  const Vector3 at = game::pos(car), nose = game::offset(car, 0.f, 1.f, 0.f);
  const float fx = nose.x - at.x, fy = nose.y - at.y;
  auto front = [&](const Vehicle& v) {
    if (!game::exists(v) || v == car || game::speed(v) > 1.f)
      return false;
    const Vector3 p = game::pos(v);
    const float dx = p.x - at.x, dy = p.y - at.y, ahead = dx * fx + dy * fy, side = dx * fy - dy * fx;
    return ahead > 1.f && ahead < 13.f && std::fabs(side) < 3.2f && std::fabs(p.z - at.z) < 4.f;
  };
  if (front(contacts::lastVehicle()))
    return true;
  for (const Unit& u : g_units)
    if (front(u.car))
      return true;
  return false;
}

// Someone to fight, or to run down on foot, near the unit's car.
bool workNear(const Unit& u, const std::vector<Ped>& threats, const std::vector<Ped>& runners)
{
  const Vector3 at = game::pos(u.car);
  for (const Ped& t : threats)
    if (game::exists(t) && game::dist(game::pos(t), at) < 80.f)
      return true;
  if (police(u.type))
    for (const Ped& p : scene::brawlers())
      if (game::dist(game::pos(p), at) < 60.f)
        return true;
  for (const Ped& r : runners)
    if (game::exists(r) && game::dist(game::pos(r), at) < 100.f)
      return true;
  return false;
}

void tickUnit(Unit& u, double now, const std::vector<Ped>& threats, const std::vector<Ped>& runners)
{
  const Ped self = game::me();
  if (yours(u.car))
    loseCar(u, now);
  if (u.stage == Stage::Leaving && u.type != Type::Air)
    dropTheDead(u);
  const Ped driver = driverOf(u);
  if (game::exists(u.car))
    game::blipMove(u.blip, game::pos(u.car));
  else if (game::exists(driver))
    game::blipMove(u.blip, game::pos(driver));

  if (u.stage == Stage::Leaving && turnBack(u, now, threats))
    return;
  if (u.stage == Stage::Leaving)
  {
    if (!carUsable(u) && u.type != Type::Air)
    {
      // No car to leave in: off on foot.
      if (now >= u.nextTask)
      {
        u.nextTask = now + 5.0;
        for (Member& m : u.crew)
          if (game::inVehicle(m.ped))
            game::leaveVehicle(m.ped);
          else if (game::speed(m.ped) < 0.2f)
            game::wander(m.ped);
      }
      return;
    }
    if (game::exists(driver) && now - u.leaveAt > 3.0 && now >= u.nextTask && u.type != Type::Air)
    {
      bool allIn = true;
      for (Member& m : u.crew)
        allIn = allIn && aboard(u, m);
      // Someone not aboard after 12 s: put in their seat where you can't see it happen. In your view they're told to
      // get in again and given half a minute more (then seated all the same, unless units_board_in_view = 0: the car
      // then waits a minute in all and goes without them; they go with the unit once it's out of sight).
      const double waited = now - u.leaveAt;
      bool wait = false;
      if (!allIn && waited > 12.0)
        for (Member& m : u.crew)
        {
          if (!game::exists(m.ped) || aboard(u, m))
            continue;
          // Still on their way (the car can stand a way off): left to walk it, for two minutes at most.
          if (game::speed(m.ped) > 0.4f && waited < 120.0)
          {
            wait = true;
            continue;
          }
          const bool seen = onScreen(m.ped) && game::distTo(m.ped) < 120.f;
          // (A fallen driver still at the wheel, out of your sight: out of the way of whoever drives now.)
          Ped at = m.seat == -1 ? game::driverOf(u.car) : Ped{};
          if (!seen && game::exists(at) && at != m.ped && game::dead(at) && !carOnScreen(u.car))
            game::removePed(at);
          if ((!seen || (g_boardInView && waited > 30.0)) && seatOpen(u, m))
            game::seatIn(m.ped, u.car, m.seat);
          else if (waited < 60.0 || m.seat == -1)
          {
            board(u, m, 2.f);
            wait = true;
          }
        }
      if (wait)
        u.nextTask = now + 5.0;
      else if (allIn || (waited > 12.0 && aboard(u, u.crew.front())))
      {
        liftHalt(u, driver);
        const Ped lead = game::exists(u.escort) ? game::driverOf(u.escort) : Ped{};
        if (game::exists(lead) && game::dist(game::pos(u.escort), game::pos(u.car)) < 500.f)
        {
          if (now >= u.nextSiren) // (looked after every second, the siren told on as often as ever)
          {
            u.nextSiren = now + 6.0;
            game::siren(u.car, true);
            elights::keep(u.car, true);
          }
          followCar(u, driver, lead, 24.f, game::drive::kRushed, 8.f, now);
          u.nextTask = now + 1.0;
          return;
        }
        if (u.transporting)
        {
          // To hospital with a patient aboard: Code 3.
          game::siren(u.car, true);
          elights::keep(u.car, true);
          offroad::seeOff(kNames[int(u.type)], driver, u.car, 24.f, styleFor(u, 0));
        }
        else
          offroad::seeOff(kNames[int(u.type)], driver, u.car, 18.f, game::drive::kNormal);
        u.nextTask = now + 30.0;
      }
    }
    return;
  }

  // ---- Air unit: overhead, on the suspect in a pursuit ----
  if (u.type == Type::Air)
  {
    // Shot down (or its pilot is): it's out of the fight, and its slot is freed.
    if (!game::exists(u.car) || game::dead(u.car) || !game::exists(driver) || game::dead(driver))
    {
      core::notify("Air One is down!");
      startLeaving(u, now);
      return;
    }
    // The runner nearest the helicopter, however far from you.
    const Ped target = nearestRunner(game::pos(u.car), 8000.f);
    Vector3 seen{};
    double looking = 0;
    const bool searching = target.valid() && pursuit::airSearchFor(target, &seen, &looking);
    Vector3 spot{};
    const bool inView = !target.valid() && codefour::hover(&spot);
    if (inView != u.inView)
      u.nextTask = std::min(u.nextTask, now);
    u.inView = inView;
    if (now >= u.nextTask && game::has(kHeliChase))
    {
      if (searching)
      {
        // Not spotted yet: it doesn't know where they are. It circles where they were last seen, wider as the
        // search goes on (40 m, out to 250 m). The chase task follows an entity, so it's given on you with the
        // offset from you to the point on the circle, every 3 s.
        const float radius = std::min(250.f, 40.f + 3.f * float(looking));
        u.sweepAngle += std::min(1.2f, 3.f * 22.f / radius); // about 22 m/s round the circle
        const Vector3 me = game::pos(self);
        const Vector3 at = game::vec(seen.x + radius * std::cos(u.sweepAngle), seen.y + radius * std::sin(u.sweepAngle), seen.z);
        TASK::TASK_HELI_CHASE(driver, self, game::vec(at.x - me.x, at.y - me.y, at.z - me.z + 50.f));
        u.nextTask = now + 3.0;
      }
      else
      {
        // Over a suspect it stays a little to one side, as in the game's missions: its light then falls on them at a
        // slant, and you can see it coming down.
        TASK::TASK_HELI_CHASE(driver, target.valid() ? target : self,
                              target.valid() ? game::vec(-18.f, -14.f, 42.f) : inView ? spot : game::vec(0.f, 0.f, 45.f));
        u.nextTask = now + 6.0;
      }
      u.stage = Stage::OnScene;
    }
    airlight::tick(u.car, driver, target, searching, seen, now); // (after the chase, which forgets the light's target)
    return;
  }

  // ---- Driving in ----
  // Lost its car or its driver on the way: it can't come, its slot is freed.
  if (u.stage == Stage::Responding && (!game::exists(u.car) || !game::exists(driver) || game::dead(driver)))
  {
    if (u.local)
      replaceLocal(u, now, game::exists(u.car) ? "its driver is gone" : "its car is gone");
    else
      startLeaving(u, now);
    return;
  }
  if (u.stage == Stage::Responding)
  {
    // Held where it was made until it's whole (backup_hold_until_built): it sets off when the hold ends.
    if (!u.rolling)
    {
      if (fleet::held(u.car))
        return;
      const Ped first = police(u.type) ? runnerFor(u, 3000.f) : Ped{};
      const float out = game::dist(game::pos(u.car), first.valid() ? game::pos(first) : game::pos(self));
      u.rolling = true;
      u.rolledAt = u.progressAt = now;
      u.best = 1e9f;
      // How long the drive may take before the unit is helped along: a slow average for the distance, and time to
      // pull away and to park.
      u.budget = std::max(30.0, double(out) / (u.code3 ? 11.0 : 8.0) + 18.0);
      u.nextTask = now;
      u.nextSiren = 0;
      if (u.joinSpeed > 1.f)
        pushAlong(u.car, u.joinSpeed);
      core::log("backup: %s sets off %.1f s after the call, %.0f m out (%.0f s allowed for the drive)",
                kNames[int(u.type)], now - u.dispatchedAt, out, u.budget);
    }
    sirenUpkeep(u, now, true);
    // Pursuit units go after the suspect, everyone else comes to you.
    const Ped runner = police(u.type) ? runnerFor(u, 2000.f) : Ped{};
    const bool chasingCar = runner.valid() && game::inVehicle(runner);
    if (chasingCar && keepUp(u, runner, now))
      return;
    codeForChase(u, runner.valid() || (police(u.type) && codefive::coming()));
    Vector3 goal = runner.valid() ? game::pos(runner) : game::pos(self);
    // The ambulance goes to whoever is down near you (not on top of them: it stops short, as every unit does).
    if (u.type == Type::Ems)
    {
      const bool had = u.hasScene;
      goal = emsScene(u, now);
      if (u.hasScene && !had)
        core::log("ems: the ambulance is going to a patient %.0f m from you", game::dist(goal, game::pos(self)));
    }
    // Your car stands along the road (a traffic stop, or parked at the scene): the unit pulls up right behind it,
    // in its lane and facing its way, a car's length back; the next unit behind that one.
    bool behind = false;
    Vector3 slot{}, stage{};
    float back = 0.f, slotH = 0.f; // slotH: the way it faces there
    if (!runner.valid() && (police(u.type) || emsLinesUp(u)) && game::exists(g_anchor) && g_anchor != u.car)
    {
      if (u.rank < 0)
      {
        u.rank = freeRank(u);
        u.lined = false;
        u.taskedAt = -1e9;
        core::log("backup: %s pulls up behind your car, place %d in the line (%s)", kNames[int(u.type)], u.rank + 1,
                  g_anchorStop ? "a traffic stop" : "your car is parked along the road");
      }
      behind = true;
      back = slotBack(u, g_anchor);
      // On the road you came by; without one, straight behind your car.
      if (!g_yourRoad || !approach::place(g_anchor, back, &slot, &slotH, &stage))
      {
        slotH = game::heading(g_anchor);
        slot = game::offset(g_anchor, 0.f, -back, 0.f);
        stage = game::offset(g_anchor, 0.f, -(back + 20.f), 0.f); // in line behind its place: where the road drive ends
      }
      goal = slot;
    }
    else if (u.rank >= 0)
    {
      // No car to line up behind any more (you drove off, or a chase began): to you, or after the suspect.
      u.rank = -1;
      u.lined = false;
      u.taskedAt = -1e9;
      u.hasRoadGoal = false;
    }
    // Off the road (you in the woods, your car in a field): by the road to where a way in leaves it, then steered along
    // that. The road drive alone went past you and on, looking for a road that goes there. Also as soon as it drives
    // past you on the road.
    bool offThere = false, offDriving = false, offRoad = false;
    const bool onRide = u.ride.on;
    const bool trail = behind && g_yourRoad &&
                       approach::drive(u.ride, kNames[int(u.type)], driver, u.car, g_anchor, back, u.code3 ? 24.f : 17.f, u.code3, now);
    if (trail && u.off.way.busy())
      u.off = offroad::Ride{}; // on the road you came by now
    if (!runner.valid() && !trail && !(!behind && !(u.type == Type::Ems && u.hasScene) && game::inVehicle(self) && game::speed(game::myVehicle()) > 5.f))
    {
      offroad::Where w;
      w.at = behind ? game::pos(g_anchor) : goal;
      w.behind = behind;
      w.place = slot;
      w.placeH = slotH;
      w.truck = u.type == Type::Swat || u.type == Type::Ems;
      Vector3 by{};
      const offroad::Does does = offroad::drive(u.off, kNames[int(u.type)], driver, u.car, w, u.code3 ? 8.5f : 7.f, now, &by);
      offThere = does == offroad::Does::There;
      offDriving = does == offroad::Does::Driving;
      offRoad = does == offroad::Does::Road;
      if (offRoad)
        goal = by, behind = false;
      else if (does == offroad::Does::Not && u.off.off && behind)
        goal = game::pos(g_anchor), behind = false; // no way in: the nearest road, and the crew walk
    }
    if (offRoad != u.offRoad)
      u.offRoad = offRoad, u.best = 1e9f, u.progressAt = now, u.hasRoadGoal = false; // measured to somewhere else now
    const Vector3 here = game::pos(u.car);
    const float d = behind ? game::dist2d(here, goal) : game::dist(here, goal);
    // The chase ended (or began) while it was on its way: a new drive, with its own time (a unit a long way behind
    // a chase that just ended used to count as late at once, and its crew got out 200 m from you).
    const int kind = chasingCar ? 3 : runner.valid() ? 2 : behind ? 1 : 0;
    // You are driving yourself: the unit comes after you and is only "there" once you have slowed down (its crew got
    // out on the road as you drove past). The drive's time starts again then.
    // (Slowed down for 3 s, that is: it follows right behind you, and at every corner its crew would have got out in the road.)
    const bool youInCar = kind == 0 && !(u.type == Type::Ems && u.hasScene) && game::inVehicle(self);
    if (youInCar && game::speed(game::myVehicle()) > 5.f)
      u.youMovedAt = now;
    const bool youMove = youInCar && u.youMovedAt > 0 && (u.youMovedAt == now || (u.youDroveOn && now - u.youMovedAt < 3.0));
    const bool youStopped = u.youDroveOn && !youMove && kind < 2;
    u.youDroveOn = youMove;
    if (youStopped)
    {
      u.rolledAt = u.progressAt = now;
      u.best = 1e9f;
      u.budget = std::max(30.0, double(d) / (u.code3 ? 11.0 : 8.0) + 18.0);
    }
    // (A suspect who bails out after a long chase by car too: the time was up already, and the crew got out where they
    // were, 90 m short.)
    if (kind != u.goalKind && (kind >= 2 || u.goalKind >= 2) && u.goalKind >= 0)
    {
      u.rolledAt = u.progressAt = now;
      u.best = 1e9f;
      u.budget = std::max(30.0, double(d) / (u.code3 ? 11.0 : 8.0) + 18.0);
      u.taskedAt = -1e9;
      u.broughtClose = 0;
      core::log("backup: %s now going %s, %.0f m off (%.0f s allowed for the drive)", kNames[int(u.type)],
                kind == 3 ? "after the suspect's car" : kind == 2 ? "after the suspect on foot" : "to you", d, u.budget);
    }
    u.goalKind = kind;
    const float togo = behind && u.ride.on ? u.ride.order.left : d;
    if (togo < u.best - 8.f)
      u.best = togo, u.progressAt = now;
    const double age = now - u.rolledAt, idle = now - u.progressAt;
    // The way cleared: the game's traffic between the unit and where it's going (and where it pulls up).
    if (d < 400.f)
      clearway::route(here, behind ? stage : goal, behind ? g_anchor : Vehicle{}, !runner.valid());

    // ---- There? ----
    // HOW: why the crew get out short of the place (nullptr: the car got there).
    bool arrived = false;
    const char* how = nullptr;
    // The nearest one to fight, from the car: they get out within reach of the fight, not at the other end of the road
    // (it used to be 80 m from you, wherever the shooting was, and there they stood in the way of the ambulance).
    float fire = 1e9f;
    if (police(u.type))
      for (const Ped& t : threats)
        if (game::exists(t))
          fire = std::min(fire, game::dist(game::pos(t), here));
    if (!chasingCar && !youMove)
    {
      const bool still = game::stopped(u.car);
      // (Where it was sent, that is: a unit waiting at a light 40 m from you had its crew get out in the lane. One after a
      // suspect on foot stops where it can.)
      const bool atGoal = runner.valid() || !u.hasRoadGoal || game::dist2d(here, u.roadGoal) < 20.f;
      const bool there = behind ? (d < 2.2f || (d < 7.f && still && u.lined && now - u.linedAt > 3.0) ||
                                   approach::queued(u.ride, now))
                                : (d < 28.f || (d < 45.f && still && atGoal));
      if (offThere)
        arrived = true;
      else if (offDriving || offRoad)
      {
        // On its way in: only a fight close by or far too long a drive ends it early.
        const float away = game::distTo(u.car);
        if (fire < 35.f || (fire < 90.f && away < 25.f))
          how = "under fire: they fight from here";
        else if (age > u.budget + 100.0 && away < 130.f)
          how = "taking too long";
      }
      else if (there)
        arrived = true;
      else if (d < 110.f && (fire < 35.f || (fire < 90.f && d < 25.f)))
        how = "under fire: they fight from here"; // they stop where they are once close and fight on foot
      else if (d < 110.f && age > 6.0 && idle > 6.0 && game::speed(u.car) < 1.f && carInFront(u.car))
        how = "another unit's car is in the way";
      else if (d < 70.f && age > 10.0 && idle > 8.0 && game::speed(u.car) < 1.5f)
        how = "the car can't get any closer";     // your spot is off the road, a one-way loop...
      else if (d < 60.f && idle > 20.0)
        how = "driving round without getting closer";
      // Past its time and not getting any nearer (4 s: at 5 it's looked at whether it can be moved closer, below). One that
      // still does is let come: crews got out 98 m and 125 m short of you, from a car on its way in.
      else if (age > u.budget + 15.0 && idle > 4.0 && d < 130.f)
        how = "taking too long";
      // (After someone running it drives on until it's near them, unless the car is stuck: two crews set off on foot 316 m
      // and 444 m behind.)
      else if (age > u.budget + 60.0 &&
               (runner.valid() ? d < 280.f && idle > 12.0 && game::speed(u.car) < 1.f : idle > 4.0))
        how = "no way through at all";
      arrived = arrived || how != nullptr;
    }
    if (arrived)
    {
      game::haltVehicle(u.car, driver);
      u.halted = true;
      if (how)
        approach::stoodShort(u.car); // (whoever comes after it may pull out round it)
      u.chaseTarget = Ped{};
      u.off = offroad::Ride{};
      u.offRoad = false;
      if (behind && !how && !(offThere && d > 5.f))
      {
        // Squared up where you can't see it done: exactly in its place, facing the way of the road.
        const float h = slotH * 0.0174532925f, dx = here.x - slot.x, dy = here.y - slot.y;
        const float right = dx * std::cos(h) + dy * std::sin(h), ahead = dy * std::cos(h) - dx * std::sin(h) - back;
        const float turn = turnBetween(game::heading(u.car), slotH);
        const bool squared = (std::fabs(right) > 0.6f || turn > 8.f || std::fabs(ahead + back) > 1.5f) && d < 7.f &&
                             !carOnScreen(u.car);
        if (squared)
        {
          game::teleport(u.car, game::vec(slot.x, slot.y, here.z + 0.15f));
          game::setHeading(u.car, slotH);
          VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(u.car, FALSE, 0, FALSE);
        }
        u.parkedBehind = g_anchor;
        core::log("backup: %s parked behind your car, place %d: stopped %.1f m back, %.1f m off its line, %.0f deg off its "
                  "heading%s",
                  kNames[int(u.type)], u.rank + 1, -ahead, right, turn,
                  squared ? "; squared up out of your sight" : carOnScreen(u.car) ? " (left as it stopped: in your view)" : "");
      }
      else
        u.rank = -1;
      if (how)
        core::log("backup: %s stops %.0f m short (%s): the crew come the rest on foot", kNames[int(u.type)], d, how);
      core::log("backup: %s on scene %.0f s after setting off (%.0f s after the call): moved closer %d time(s), other "
                "ways of driving tried %d time(s); %s; %s",
                kNames[int(u.type)], age, now - u.dispatchedAt, u.broughtClose, u.stalls,
                approach::summary(u.ride, now).c_str(), clearway::summary().c_str());
      if (u.code3)
        fleet::lightsOnly(u.car);
      else if (g_stopLights && behind && g_anchorStop && police(u.type))
      {
        // Behind a traffic stop: lights on, for the traffic coming up behind all of you.
        fleet::lightsOnly(u.car);
        elights::keep(u.car, true);
        u.stopLights = true;
      }
      readSettings();
      if (g_dynamic && police(u.type) && !workNear(u, threats, runners))
      {
        // One after another: the driver first. SWAT pile out quickly.
        double at = now;
        for (Member& m : u.crew)
        {
          at += u.type == Type::Swat || codefive::coming() ? core::randFloat(0.2f, 0.5f) : core::randFloat(0.5f, 1.8f);
          m.outAt = at;
        }
      }
      else
        for (Member& m : u.crew)
          game::leaveVehicle(m.ped);
      u.mounted = false;
      u.arrivedAt = now;
      u.stage = Stage::OnScene;
      const char* const who = u.type == Type::Ems ? "Medic unit" : u.type == Type::Swat ? "SWAT" : "Backup unit";
      radio::unit(who, core::fmt("%s on scene.", who));
      if (u.type != Type::Ems && !g_dynamic) // (backup_dynamic: they check in once they're out)
        radio::react(driver, radio::Line::BackupOfficer);
      return;
    }

    if (offDriving)
    {
      u.progressAt = now, u.best = 1e9f;
      u.taskedAt = -1e9; // (by the road again: the next drive task is given at once)
      u.cruise = 0.f;
      u.hasRoadGoal = false;
      return;
    }

    // ---- Not getting there ----
    if (runner.valid())
    {
      // After a suspect on foot and not closing in for 20 s, far behind and out of your view: from a road nearer to
      // them (keepUp does it for one in a car).
      if (idle > 20.0)
      {
        u.progressAt = now;
        u.best = 1e9f;
        if (!chasingCar && d > 280.f && now - u.movedAt > 25.0 && !carOnScreen(u.car))
        {
          if (repositionForPursuit(u.car, goal))
          {
            u.chaseTarget = Ped{}; // somewhere else now: the chase is given afresh
            ++u.broughtClose;
            u.movedAt = now;
            u.nextTask = now;
            return; // where it was a moment ago no longer counts
          }
        }
      }
    }
    else if (u.local && !youMove && d > 60.f && recruit::giveUp(d, u.broughtClose))
    {
      // One of the game's own, far off: it may have had to turn round or wait at a light first. Never moved from there.
      if (recruit::tooLong(idle, u.code3))
      {
        replaceLocal(u, now, "it isn't getting any nearer");
        return;
      }
    }
    else if ((idle > 15.0 || (age > u.budget && idle > 5.0)) && d > 60.f)
    {
      // Stuck, lost or just too slow: never dropped on the scene. Moved to a road out of your sight and it drives
      // in from there; each time it still doesn't get through, the road it's put on is closer, so it always gets
      // there in the end. A unit that pulls up behind your car is put on your car's own road behind it.
      static const float kLo[] = {80.f, 55.f, 40.f}, kHi[] = {130.f, 85.f, 60.f}, kFromMe[] = {70.f, 50.f, 35.f};
      static const float kBack[] = {100.f, 70.f, 48.f};
      const int step = std::min(u.broughtClose, 2);
      bool moved = behind && d > kBack[step] + 25.f && moveBehind(u, g_anchor, kBack[step]);
      if (!moved && d > kHi[step] + 20.f)
        moved = relocateOutOfView(u.car, goal, kLo[step], kHi[step], kFromMe[step]);
      // Well past its time and nowhere out of sight: the nearest road 25-60 m from you, seen or not.
      if (!moved && !youMove && age > u.budget + 10.0)
        moved = relocateOutOfView(u.car, goal, 25.f, 60.f, 25.f, true);
      if (moved)
      {
        ++u.broughtClose;
        // Time to drive in from there (the first three times): the crew of a unit just moved closer got out at once, a
        // block away, because its time was long up.
        if (u.broughtClose <= 3)
          u.budget = std::max(u.budget, age + double(game::dist2d(game::pos(u.car), goal)) / (u.code3 ? 11.0 : 8.0) + 10.0);
        u.movedAt = now;
        u.taskedAt = -1e9;
        u.lined = false;
        u.chaseTarget = Ped{};
        core::log("backup: %s moved closer (%d) after %.0f s on the road, %.0f s without getting nearer", kNames[int(u.type)],
                  u.broughtClose, age, idle);
      }
      u.progressAt = now;
      u.best = 1e9f;
      u.nextTask = now; // drive on at once
    }

    // ---- Driving ----
    // Along the road you came by to its place behind your car, once it is on it.
    if (trail)
    {
      if (!u.lined && u.ride.order.left < 12.f)
        u.lined = true, u.linedAt = now;
      // How it gets on is measured along that road (round a corner it isn't getting nearer as the crow flies).
      if (!onRide)
        u.best = 1e9f, u.progressAt = now;
      u.taskedAt = -1e9; // (off it: the next drive task is given at once)
      u.cruise = 0.f;
      fleet::watchDrive(u.car, driver, kNames[int(u.type)], u.ride.order.speed, now);
      return;
    }
    if (now < u.nextTask)
      return;
    if (chasingCar)
    {
      if (u.letPass)
      {
        // Ahead of the suspect: on along the road at town speed until they're past (or right behind, or 20 s are
        // up), then after them.
        Vector3 vel{};
        const Vector3 at = game::pos(runner);
        const bool passed = !velocityOf(runner, &vel) || (at.x - here.x) * vel.x + (at.y - here.y) * vel.y > 0.f;
        if (u.letPassAt == 0)
          u.letPassAt = now;
        if (passed || d < 30.f || now - u.letPassAt > 20.0)
        {
          core::log("backup: %s falls in behind the suspect (%s, %.0f m from them)", kNames[int(u.type)],
                    passed ? "they went past it" : d < 30.f ? "they're right behind it" : "they never came past", d);
          u.letPass = false;
          u.letPassAt = 0;
          u.chaseTarget = Ped{};
          // Up to speed as they go by, where you can't see it (from 50 km/h it was 200 m behind before it got going).
          const float s = std::sqrt(vel.x * vel.x + vel.y * vel.y);
          const Vector3 f = game::offset(u.car, 0.f, 1.f, 0.f);
          if (s > 8.f && (f.x - here.x) * vel.x + (f.y - here.y) * vel.y > 0.8f * s && !carOnScreen(u.car))
            pushAlong(u.car, std::max(game::speed(u.car), std::min(32.f, s * 0.85f)));
        }
        else
        {
          if (now - u.taskedAt > 6.0)
          {
            const float s = std::sqrt(vel.x * vel.x + vel.y * vel.y);
            game::driveWander(driver, u.car, std::max(14.f, std::min(22.f, s * 0.6f)), styleFor(u, 0));
            u.taskedAt = now;
          }
          u.nextTask = now + 0.3;
          return;
        }
      }
      chase(u, driver, runner, now);
      u.nextTask = now + 0.1;
      return;
    }
    u.letPass = false;
    u.chaseTarget = Ped{};
    const float fast = u.code3 ? 26.f : 17.f;
    // Not getting closer for 8 s: the next way of driving (said in the log the first times). One that drives along is left to
    // it for longer: the road may lead round, and the new task takes all its speed.
    const bool stalled = !u.lined && !youMove && idle > (game::speed(u.car) < 5.f ? 8.0 : 14.0) && now - u.taskedAt > 8.0;
    if (stalled)
    {
      ++u.stalls;
      if (u.stalls <= 3)
        core::log("backup: %s isn't getting closer (%.0f m out, speed %.1f): driving style %08X next", kNames[int(u.type)],
                  d, game::speed(u.car), unsigned(styleFor(u, u.stalls)));
    }
    const int style = styleFor(u, u.stalls);
    if (behind)
    {
      float right = 0.f, ahead = 0.f;
      seenFrom(g_anchor, here, &right, &ahead);
      const float turn = turnBetween(game::heading(u.car), game::heading(g_anchor));
      const float toStage = game::dist2d(here, stage);
      // In line: behind its place on your car's line, facing your car's way.
      bool inLine = ahead < -(back - 2.f) && ahead > -(back + 40.f) && std::fabs(right) < 5.f && turn < 40.f;
      // Close but not in line (it came up the other way, or out of a side road) and out of your view: put in line
      // behind its place, on the road, never onto another car. In your view it drives in as it is.
      if (!inLine && !u.lined && toStage < 45.f && now - u.alignedAt > 10.0 && !carOnScreen(u.car) && !pointOnScreen(stage) &&
          !fleet::building(u.car))
      {
        u.alignedAt = now;
        Vector3 node;
        if (fleet::roadAt(stage, &node, nullptr) && game::dist2d(node, stage) < 9.f &&
            std::fabs(node.z - game::pos(g_anchor).z) < 6.f && !occupied(stage, 5.5f, u.car))
        {
          game::teleport(u.car, game::vec(stage.x, stage.y, node.z + 0.5f));
          game::setHeading(u.car, game::heading(g_anchor));
          pushAlong(u.car, 5.f);
          inLine = true;
          core::log("backup: %s put in line behind your car out of your sight (it was %.0f m off the line, %.0f deg off "
                    "your car's heading)",
                    kNames[int(u.type)], right, turn);
        }
      }
      // At the end of the road drive and still not in line, in your view: straight to its place all the same.
      if (!inLine && !u.lined && toStage < 7.f)
        inLine = true;
      if (inLine && !u.lined)
      {
        u.lined = true;
        u.linedAt = now;
        u.linedTaskAt = 0;
        core::log("backup: %s in line behind your car, %.0f m from its place: the last stretch straight in",
                  kNames[int(u.type)], d);
      }
      else if (u.lined && (d > 75.f || std::fabs(right) > 14.f))
        u.lined = false, u.taskedAt = -1e9; // your car moved, or it was pushed off the line: by the road again
      if (u.lined)
      {
        if (now - u.linedTaskAt > 0.9)
        {
          u.linedTaskAt = now;
          const float speed = std::max(2.5f, std::min(9.f, d * 0.45f));
          // Something standing between it and its place: the road-driving task, which stops for cars. Otherwise
          // straight at its place (the road's route doesn't reach a spot at the roadside).
          bool blocked = false;
          for (const Vehicle& v : game::nearbyVehicles(80.f, 48))
          {
            if (v == u.car || v == g_anchor)
              continue;
            float r2 = 0.f, a2 = 0.f;
            seenFrom(g_anchor, game::pos(v), &r2, &a2);
            blocked = blocked || (std::fabs(r2 - right * 0.5f) < 3.f && a2 > ahead + 2.f && a2 < -(back - 3.f));
          }
          if (blocked || !driveStraight(driver, u.car, slot, speed))
            game::driveTo(driver, u.car, slot, std::min(speed, 6.f), g_style2, 1.5f);
        }
        u.nextTask = now + 0.3;
        return;
      }
      // By the road to the point in line behind its place, slower as it nears. The drive task is given again only
      // when it's needed (every new one makes the driver work the route out again from where it is).
      const float want = toStage > 90.f ? fast : toStage > 40.f ? 14.f : 9.f;
      if (stalled || u.taskedAt < 0 || u.followAt == u.taskedAt || (now - u.taskedAt > 20.0 && game::speed(u.car) < 2.f) ||
          game::dist2d(u.taskedTo, stage) > 4.f || !pace(u, driver, want, now))
      {
        game::driveTo(driver, u.car, stage, want, style, 4.f);
        u.taskedTo = stage;
        u.taskedAt = now;
        u.cruise = want;
        u.pacedAt = 0;
      }
      fleet::watchDrive(u.car, driver, kNames[int(u.type)], u.cruise, now);
      u.nextTask = now + 0.25;
      return;
    }
    // You're driving: after you.
    if (youMove && !offRoad)
    {
      followCar(u, driver, self, fast, style, 15.f, now);
      fleet::watchDrive(u.car, driver, kNames[int(u.type)], u.cruise, now);
      u.nextTask = now + 0.25;
      return;
    }
    // To you: the road beside you (the game finds no route to a point off the road, a car park, a lawn, a station
    // lot, and the car just sits there), stopping a few car lengths short, slower as it nears.
    if (offRoad)
      u.roadGoal = u.roadFor = goal, u.hasRoadGoal = true;
    else if (!u.hasRoadGoal || game::dist2d(u.roadFor, goal) > 25.f)
    {
      Vector3 at;
      float h = 0.f;
      u.hasRoadGoal = fleet::curbNear(goal, &at) || fleet::roadAt(goal, &at, &h);
      u.roadGoal = u.hasRoadGoal ? at : goal;
      u.roadFor = goal;
    }
    // (Someone on foot 300 m off may move on a good way before it needs to be sent anywhere else.)
    const float want = d > 90.f ? fast : d > 45.f ? 14.f : 9.f;
    if (stalled || u.taskedAt < 0 || u.followAt == u.taskedAt || (now - u.taskedAt > 20.0 && game::speed(u.car) < 2.f) ||
        game::dist2d(u.taskedTo, u.roadGoal) > std::max(15.f, d * 0.12f) || !pace(u, driver, want, now))
    {
      game::driveTo(driver, u.car, u.roadGoal, want, style, 10.f);
      u.taskedTo = u.roadGoal;
      u.taskedAt = now;
      u.cruise = want;
      u.pacedAt = 0;
    }
    fleet::watchDrive(u.car, driver, kNames[int(u.type)], u.cruise, now);
    u.nextTask = now + 0.25;
    return;
  }

  // ---- On scene ----
  dropTheDead(u);
  if (u.crew.empty())
  {
    startLeaving(u, now);
    return;
  }

  // EMS: the medics see to the dead and the hurt, tell you what they did, and go (the EMS part above).
  if (u.type == Type::Ems)
  {
    emsOnScene(u, now);
    return;
  }

  // Police: back in the car and after you when you drive off; out again when you stop near them.
  const bool youDrive = game::inVehicle(self);
  const bool youMove = youDrive && game::speed(game::myVehicle()) > 5.f;
  const bool carOk = carUsable(u);
  const float carD = game::exists(u.car) ? game::distTo(u.car) : 1e9f;
  if (!carOk && youDrive && !u.guarding.valid() && game::distTo(driverOf(u)) > 120.f)
  {
    core::log("backup: %s has no car to follow you in: released", kNames[int(u.type)]);
    startLeaving(u, now);
    return;
  }
  bool busy = u.guarding.valid(); // with your prisoner, or an officer chasing or cuffing someone: not back to the car
  for (const Member& m : u.crew)
    busy = busy || m.arresting.valid() || m.escorting.valid();
  // Another suspect still driving, and nothing left to do here: back in the car and after them, whatever you do.
  const Ped away = carOk && !busy ? runnerFor(u, 1500.f) : Ped{};
  const bool after = away.valid() && game::inVehicle(away) && !workNear(u, threats, runners);
  if (!u.mounted && carOk && !busy && (after || (youDrive && carD > 20.f && threats.empty() && runners.empty())))
  {
    if (after)
      core::log("backup: %s back in the car, after the suspect still driving (%.0f m)", kNames[int(u.type)],
                game::dist(game::pos(u.car), game::pos(away)));
    u.mounted = true;
    if (u.stopLights && !u.code3)
    {
      game::siren(u.car, false);
      elights::keep(u.car, false);
    }
    u.stopLights = false;
    u.rank = -1; // its place in the line behind your car is free again
    u.parkedBehind = Vehicle{};
    for (Member& m : u.crew)
      if (!aboard(u, m))
        board(u, m, 2.f);
    u.taskedAt = -1e9; // (the drive after you is given afresh)
    u.boardAt = now;
    u.boardRetry = now + 6.0;
    u.nextTask = now + (after ? 1.5 : 4.0);
  }
  // Out again when you stop near them, when there is a fight or a runner on foot by their car (you may still be
  // sitting in yours), or when the car is a wreck.
  else if (u.mounted && ((!youDrive && carD < 35.f && !after) || !carOk ||
                         (!youMove && game::speed(u.car) < 8.f && workNear(u, threats, runners)) ||
                         (away.valid() && !game::inVehicle(away) && game::speed(u.car) < 14.f &&
                          game::dist(game::pos(u.car), game::pos(away)) < 40.f)))
  {
    u.mounted = false;
    u.chaseTarget = Ped{};
    if (carOk && game::inVehicle(driverOf(u)))
    {
      game::haltVehicle(u.car, driverOf(u));
      u.halted = true;
    }
    for (Member& m : u.crew)
      if (game::inVehicle(m.ped))
        game::leaveVehicle(m.ped);
      else if (!m.arresting.valid())
        game::clearTasks(m.ped, false);
  }
  if (u.mounted)
  {
    // Following you back to the car: lights only; the siren only while after a runner.
    const Ped runner = runnerFor(u, 1500.f);
    const bool chasing = runner.valid() && game::inVehicle(runner);
    codeForChase(u, chasing);
    if (chasing && !(u.chaseTarget == runner))
      u.nextSiren = 0; // on at once
    sirenUpkeep(u, now, chasing);
    // Whoever isn't in yet is told again (the task gives up after 20 s), and after a while put in their seat where
    // you can't see it. One who still has someone to cuff does that first.
    const double waited = now - u.boardAt;
    const bool tell = now >= u.boardRetry;
    if (tell)
      u.boardRetry = now + 6.0;
    bool all = true;
    for (Member& m : u.crew)
    {
      if (m.arresting.valid() || m.escorting.valid())
      {
        all = false;
        if (!arrestStep(m, now))
          escortStep(m, now);
        continue;
      }
      if (aboard(u, m))
        continue;
      all = false;
      if (!tell)
        continue;
      const bool seen = (onScreen(m.ped) && game::distTo(m.ped) < 120.f) || (carD < 120.f && carOnScreen(u.car));
      if (waited > 40.0 && !seen && seatOpen(u, m))
        game::seatIn(m.ped, u.car, m.seat);
      else if (game::inVehicle(m.ped) || game::speed(m.ped) < 0.4f)
        board(u, m, 2.f);
    }
    const bool driverIn = aboard(u, u.crew.front());
    if (!driverIn && waited > 150.0)
    {
      core::log("backup: %s can't get back into its car: released", kNames[int(u.type)]);
      startLeaving(u, now);
      return;
    }
    if (chasing && driverIn && all && now - u.boardAt > 3.0 && keepUp(u, runner, now))
      return;
    // Following you and left far behind: brought up out of your sight as well.
    if (!chasing && driverIn && all && youDrive && carD > 260.f && now - u.movedAt > 20.0 && !carOnScreen(u.car))
    {
      u.movedAt = now;
      if (relocateOutOfView(u.car, game::pos(self), 100.f, 180.f, 90.f))
        u.nextTask = now, u.taskedAt = -1e9;
    }
    // Not without the rest of the crew, unless they take too long.
    if (now >= u.nextTask && driverIn && (all || waited > (chasing ? 12.0 : 45.0)))
    {
      liftHalt(u, driverOf(u));
      if (chasing)
      {
        u.taskedAt = -1e9;
        chase(u, driverOf(u), runner, now);
      }
      else if (runner.valid() || !youDrive)
      {
        // (A suspect who bailed out: to them, and out of the car there; it used to drive on to you.)
        u.chaseTarget = Ped{};
        const Vector3 to = game::pos(runner.valid() ? runner : self);
        if (u.taskedAt < 0 || u.followAt == u.taskedAt || (now - u.taskedAt > 10.0 && game::speed(u.car) < 2.f) ||
            game::dist2d(u.taskedTo, to) > std::max(15.f, game::dist2d(game::pos(u.car), to) * 0.12f))
        {
          game::driveTo(driverOf(u), u.car, to, 26.f, styleFor(u, 0), 15.f);
          u.taskedTo = to;
          u.taskedAt = now;
          u.cruise = 26.f;
        }
      }
      else
      {
        u.chaseTarget = Ped{};
        followCar(u, driverOf(u), self, 26.f, styleFor(u, 0), 15.f, now);
      }
      u.nextTask = now + (chasing ? 0.1 : 0.5);
    }
    return;
  }
  for (Member& m : u.crew)
    onSceneMember(u, m, now, threats, runners);
}
}

bool lendForTransport(Vehicle* car, Ped* driver, std::vector<Ped>* partners, const Ped& with)
{
  Unit* best = nullptr;
  float bestD = 150.f;
  for (Unit& u : g_units)
  {
    if (!police(u.type) || u.type == Type::Swat || u.stage == Stage::Leaving || !carUsable(u) || yours(u.car) ||
        u.crew.empty() || (with.valid() && !(u.guarding == with)))
      continue;
    bool busy = false;
    for (const Member& m : u.crew)
      busy = busy || m.arresting.valid() || (m.escorting.valid() && game::distTo(m.escorting) > 40.f) ||
             !game::exists(m.ped) || game::dead(m.ped);
    // (The one that's with them already, when there is one.)
    const float d = with.valid() ? game::dist(game::pos(u.car), game::pos(with)) : u.guarding.valid() ? 0.5f : game::distTo(u.car);
    // Somebody sits in the back already, or there is no back (the game calls a seat that isn't there free).
    const int seats = game::passengerSeats(u.car);
    if (!(seatrules::realSeat(seats, 1) && game::seatFree(u.car, 1)) && !(seatrules::realSeat(seats, 2) && game::seatFree(u.car, 2)))
      continue;
    if (!busy && d < bestD)
      bestD = d, best = &u;
  }
  if (!best)
    return false;
  Unit& u = *best;
  *car = u.car;
  *driver = u.crew.front().ped;
  partners->clear();
  for (size_t i = 1; i < u.crew.size(); ++i)
    partners->push_back(u.crew[i].ped);
  for (Member& m : u.crew)
  {
    if (m.escorting.valid() && escort::by(m.escorting) == m.ped)
      escort::letGo(m.escorting, "the unit takes them");
    game::clearTasks(m.ped, false);
    m.target = Ped{};
  }
  liftHalt(u, u.crew.front().ped);
  game::blipRemove(u.blip);
  elights::keep(u.car, false);
  if (u.local)
    g_lentLocal.push_back(u.car);
  core::log("backup: %s takes the prisoners (its car %.0f m from you, crew of %d%s)", kNames[int(u.type)],
            game::distTo(u.car), int(u.crew.size()), u.guarding.valid() ? ", with them already" : "");
  // Off the backup list: the transport has them now (nothing removed here).
  g_units.erase(g_units.begin() + (&u - g_units.data()));
  return true;
}

bool localUnit(const Vehicle& car)
{
  g_lentLocal.erase(std::remove_if(g_lentLocal.begin(), g_lentLocal.end(), [](const Vehicle& v) { return !game::exists(v); }),
                    g_lentLocal.end());
  for (const Unit& u : g_units)
    if (u.local && u.car == car)
      return true;
  return std::find(g_lentLocal.begin(), g_lentLocal.end(), car) != g_lentLocal.end();
}

std::vector<Vehicle> policeCars(float within)
{
  int looks = 0;
  return policeRound(game::pos(game::me()), within, Ped{}, &looks);
}

Vehicle parkedCar()
{
  return g_yourRoad && game::exists(g_anchor) ? g_anchor : Vehicle{};
}

float firstPlace(const Vehicle& car)
{
  return game::halfLength(g_anchor, 2.5f) + game::halfLength(car, 2.6f) + 3.5f;
}

bool spotOnItsRoad(Vector3* at, float* heading)
{
  findAnchor(core::now(), true);
  // You called while still rolling up behind the car you stopped: your car all the same.
  Vehicle car = g_anchor;
  if (!game::exists(car) && game::exists(game::myVehicle()) && game::driverOf(game::myVehicle()) == game::me() &&
      game::speed(game::myVehicle()) < 14.f && game::exists(contacts::stoppedDriverNear(60.f)))
    car = game::myVehicle();
  if (game::exists(car))
    for (float back : {150.f, 130.f, 110.f, 90.f, 75.f})
      if (spotBehind(car, back, 70.f, Vehicle{}, at, heading))
        return true;
  return false;
}

void takeIntoCustody(const Ped& officer, const Ped& suspect)
{
  for (Unit& u : g_units)
    for (Member& m : u.crew)
      if (m.ped == officer)
      {
        const bool down = arrestscene::arresting(officer, suspect);
        if (u.stage == Stage::Leaving && !down)
        {
          contacts::arrest(suspect, true); // the unit is going: the suspect is yours, cuffed
          return;
        }
        if (m.tasing)
          taserAway(m);
        m.arresting = suspect;
        m.arrestAt = 0;
        m.arrestSince = core::now();
        m.nextTask = 0;
        if (!down && game::distTo(suspect) > 25.f) // (nearer you see it, and hear it once the cuffs are on)
          core::notify("A backup officer caught %s.", persona::name(suspect).c_str());
        return;
      }
}

const char* typeName(Type t)
{
  return kNames[int(t)];
}

// Police units with you (EMS has its own limit: a shooting that brought every unit still leaves room for a medic).
int policeUnits()
{
  int n = g_ordersPolice; // ordered and still being made: they count
  for (const Unit& u : g_units)
    n += police(u.type) && u.stage != Stage::Leaving && !u.released ? 1 : 0;
  return n;
}

int airUnits()
{
  int n = g_ordersAir;
  for (const Unit& u : g_units)
    n += u.type == Type::Air && u.stage != Stage::Leaving && !u.released ? 1 : 0;
  return n;
}

int emsUnits()
{
  int n = g_ordersEms;
  for (const Unit& u : g_units)
    n += u.type == Type::Ems && u.stage != Stage::Leaving ? 1 : 0;
  return n;
}

// How many near you need a medic, as far as anybody can tell: whether one ambulance is enough.
int needMedic()
{
  std::vector<Ped> all;
  auto add = [&](const Ped& p) {
    if (!game::exists(p) || !game::isHuman(p) || listed(all, p) || listed(g_pronounced, p))
      return;
    for (const Unit& u : g_units)
      if (listed(u.treated, p))
        return;
    all.push_back(p);
  };
  for (const Ped& p : g_wanted)
    add(p);
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.stage != Stage::Leaving)
      for (const Ped& p : u.patients)
        add(p);
  const Ped me = game::me();
  for (const Ped& p : game::casualties(game::pos(me), 60.f))
    if (!(p == me))
      add(p);
  if (!game::dead(me) && healthPct(me) < 80)
    add(me);
  return int(all.size());
}

// Asked for an ambulance with one on its way: that one is the answer, and how far off it is. TRUE when that's all.
bool oneIsComing()
{
  bool coming = g_ordersEms > 0;
  float away = -1.f;
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.stage == Stage::Responding && game::exists(u.car))
    {
      const float d = game::distTo(u.car);
      coming = true;
      away = away < 0.f ? d : std::min(away, d);
    }
  if (!coming)
    return false;
  const double now = core::now(), ago = g_emsTold == 0 ? -1.0 : now - g_emsTold;
  const int need = needMedic();
  if (triage::another(need, ago))
  {
    core::log("ems: a second ambulance: %d need a medic, told of the first %.0f s ago", need, ago);
    g_emsTold = 0;
    return false;
  }
  core::log("ems: asked for again with one %.0f m off, %d need a medic: no second one yet", away, need);
  g_emsTold = now;
  if (away < 0.f) // (still being made)
    core::notify("Dispatch: an ambulance is already coming. Ask again for a second one.");
  else
    core::notify("Dispatch: an ambulance is %s out. Ask again for a second one.", core::distance(away).c_str());
  return true;
}

void request(Type t)
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (t == Type::Ems && emsUnits() >= kMaxEms)
    return core::notify("Dispatch: %d medic unit%s already on the way to you.", kMaxEms, kMaxEms == 1 ? " is" : "s are");
  if (t == Type::Ems && oneIsComing())
    return;
  if (t == Type::Air && airUnits() >= kMaxAir)
    return core::notify("Dispatch: Air One is already assigned to you.");
  if (t != Type::Ems && t != Type::Air && policeUnits() >= kMaxUnits)
    return core::notify("Dispatch: %d units are already assigned to you. Release some first.", kMaxUnits);
  {
    static const char* const kTypes[] = {"code2", "code3", "swat", "air", "ems"};
    api::emit("lpdfr.backup.requested", core::fmt("{\"type\":\"%s\"}", kTypes[int(t)]));
  }
  radio::chirp();
  const std::string where = radio::district(game::pos(game::me()));
  // One that is near already first.
  if (const std::vector<Joined> near_ = sendLocals(t, false, 1); !near_.empty())
  {
    const Joined& j = near_.front();
    core::notify("The nearest unit is %s away.", core::distance(j.away).c_str());
    radio::say(core::fmt("Copy %s, there's %s near %s. They're attaching to you, code %s.", radio::callsignSpoken().c_str(),
                         j.agency.empty() ? "a unit" : ("a unit from " + j.agency).c_str(), where.c_str(),
                         t == Type::Patrol3 ? "three" : "two"),
               true);
    static int s_word = 0;
    static const char* const kWords[] = {"We're close by, show us attached.", "Show us with them, we're right around the corner.",
                                         "We'll take that, we're just down the road."};
    const char* const word = kWords[s_word++ % 3];
    radio::later(4.0, [word] { radio::unit("Backup unit", word); });
    return;
  }
  if (!spawn(t, false))
  {
    core::notify("Dispatch: no road near you for a unit. Try from a street."); // (the only thing that stops one)
    radio::say(core::fmt("%s, negative, no units available at this time.", radio::callsignSpoken().c_str()), true);
    return;
  }
  // Over the radio only, which has its own card. ("true": asked twice, you get an answer twice.)
  switch (t)
  {
  case Type::Patrol2:
    radio::say(core::fmt("Copy %s, a unit is responding code two to %s.", radio::callsignSpoken().c_str(), where.c_str()), true);
    break;
  case Type::Patrol3:
    radio::say(core::fmt("All available units, %s requesting backup in %s, code three.", radio::callsignSpoken().c_str(),
                         where.c_str()),
               true);
    break;
  case Type::Swat:
    radio::say(core::fmt("Copy %s, SWAT is rolling to %s, code three.", radio::callsignSpoken().c_str(), where.c_str()), true);
    break;
  case Type::Air:
    radio::say(core::fmt("Copy %s, air one is en route to your location.", radio::callsignSpoken().c_str()), true);
    break;
  case Type::Ems:
    radio::say(core::fmt("Copy %s, medic unit responding to %s, code three.", radio::callsignSpoken().c_str(),
                         where.c_str()),
               true);
    break;
  case Type::Count:
    break;
  }
}

void medic(const Ped& p)
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (!game::exists(p) || !game::isHuman(p))
    return;
  if (p == game::me())
    return request(Type::Ems);
  if (listed(g_toHospital, p))
    return core::notify("They're already on their way to hospital.");
  const std::string who = persona::name(p);
  if (pronounced(p))
  {
    // The medics have done what they could: it's the coroner's (asked for again, in case they were left behind).
    coroner::request(p);
    return core::notify(coroner::enabled() ? "%s has been pronounced dead. The coroner comes for them."
                                           : "%s has been pronounced dead.", who.c_str());
  }
  const bool again = listed(g_wanted, p) && emsUnits() > 0;
  if (!listed(g_wanted, p))
    g_wanted.push_back(p);
  g_pronounced.erase(std::remove(g_pronounced.begin(), g_pronounced.end(), p), g_pronounced.end());
  if (!game::kept(p))
    g_wantedKept.push_back(p);
  game::keep(p);
  const bool custody = contacts::inCustody(p);
  // On their feet: asked to wait for the medic.
  if (!game::dead(p) && !game::inVehicle(p) && !game::ragdoll(p))
  {
    if (contacts::known(p))
      contacts::hold(p, 90.0);
    else if (!game::claimed(p))
    {
      game::clearTasks(p, false);
      game::standStill(p, 90000);
    }
  }
  // Asked for already, and a medic is coming: said so. (It went out on the radio again as "another one here".)
  if (again)
    return core::notify("The medics already know about %s.", who.c_str());
  bool here = false;
  for (Unit& u : g_units)
    if (u.type == Type::Ems && u.stage != Stage::Leaving)
    {
      u.treated.erase(std::remove(u.treated.begin(), u.treated.end(), p), u.treated.end());
      if (!listed(u.patients, p))
        u.patients.push_back(p);
      if (u.stage == Stage::OnScene)
        u.sceneAt = core::now();
      u.brief = 0;
      u.idleSince = 0;
      u.askedOff = 0;
      here = true;
      break;
    }
  if (here || g_ordersEms > 0)
    radio::call(core::fmt("medic, I've got another one here: %s.", who.c_str()));
  else
  {
    request(Type::Ems);
    if (emsUnits() == 0)
    {
      // None to be had (dispatch has said so): nobody goes to hospital, and no police car is sent for it.
      stopWaiting(p);
      g_wanted.erase(std::remove(g_wanted.begin(), g_wanted.end(), p), g_wanted.end());
      return;
    }
  }
  if (custody)
  {
    // A police car to go to hospital with them: a transport you asked for does, else a unit with you, else one is sent.
    if (!transport::busy() && policeUnits() == 0)
      request(Type::Patrol2);
    core::notify("%s goes to hospital once treated, with a police escort, and is booked there.", who.c_str());
  }
}

std::vector<Ped> medicPrisoners()
{
  std::vector<Ped> out;
  for (const Ped& p : g_wanted)
    if (game::exists(p) && contacts::inCustody(p))
      out.push_back(p);
  return out;
}

bool hospitalRun()
{
  return !g_toHospital.empty();
}

void officerDown(const Ped& p, bool keep)
{
  noteFallen(p, keep);
}

bool medicsFor(const Ped& p)
{
  return emsUnits() > 0 && fallen(p) && !listed(g_pronounced, p);
}

bool medicHas(const Ped& p)
{
  return listed(g_toHospital, p);
}

bool medicsWith(const Ped& p)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && (listed(u.aboard, p) || listed(u.patients, p)))
    {
      if (listed(u.aboard, p))
        return true;
      for (const Member& m : u.crew)
        if (game::exists(m.ped) && !game::inVehicle(m.ped) && game::dist(game::pos(m.ped), game::pos(p)) < 12.f)
          return true;
    }
  return false;
}

bool pronounced(const Ped& p)
{
  return game::dead(p) && listed(g_pronounced, p);
}

bool medicWaiting(const Ped& p)
{
  return listed(g_wanted, p);
}

bool airPosition(Vector3* out)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Air && u.stage != Stage::Leaving && game::exists(u.car))
    {
      *out = game::pos(u.car);
      return true;
    }
  return false;
}

bool airUnit(Vehicle* heli)
{
  for (const Unit& u : g_units)
    if (u.type == Type::Air && u.stage != Stage::Leaving && game::exists(u.car) && !game::dead(u.car))
    {
      *heli = u.car;
      return true;
    }
  return false;
}

bool trouble()
{
  return g_trouble;
}

int codeFour()
{
  const double now = core::now();
  int n = 0;
  for (Unit& u : g_units)
    if (u.stage == Stage::Leaving)
      continue;
    else if (u.type == Type::Air)
      startLeaving(u, now);
    else if (police(u.type) && u.stage == Stage::Responding && !u.released)
    {
      u.released = true;
      u.clearWhy = standdown::Why::Released;
      u.clearAt = now + core::randFloat(1.5f, 5.f);
      game::blipRemove(u.blip);
      ++n;
    }
  return n;
}

bool airSees(const Ped& p, float range)
{
  if (!game::exists(p))
    return false;
  for (const Unit& u : g_units)
    if (u.type == Type::Air && u.stage != Stage::Leaving && game::exists(u.car) && !game::dead(u.car))
      return game::dist(game::pos(u.car), game::pos(p)) < range && game::clearLos(u.car, p);
  return false;
}

bool unitSees(const Ped& p)
{
  constexpr float kNear = 80.f, kFar = 220.f;
  if (!game::exists(p))
    return false;
  const Vector3 at = game::pos(p);
  auto sees = [&](const Entity& from) {
    const float d = game::dist(game::pos(from), at);
    return d < kNear || (d < kFar && game::clearLos(from, p));
  };
  for (const Unit& u : g_units)
  {
    if (!police(u.type) || u.type == Type::Air || u.stage == Stage::Leaving)
      continue;
    if (u.mounted && game::exists(u.car) && !game::dead(u.car) && sees(u.car))
      return true;
    if (!u.mounted)
      for (const Member& m : u.crew)
        if (game::exists(m.ped) && !game::dead(m.ped) && sees(m.ped))
          return true;
  }
  return false;
}

float nearestUnit(Vector3 at)
{
  float best = 1e9f;
  for (const Unit& u : g_units)
  {
    if (!police(u.type) || u.stage == Stage::Leaving)
      continue;
    if (game::exists(u.car))
      best = std::min(best, game::dist(game::pos(u.car), at));
    for (const Member& m : u.crew)
      if (game::exists(m.ped) && !game::dead(m.ped))
        best = std::min(best, game::dist(game::pos(m.ped), at));
  }
  return best;
}

bool requestAirSearch()
{
  Vector3 at;
  if (airPosition(&at) || g_ordersAir > 0) // up, or being made
    return true;
  if (airUnits() >= kMaxAir || !spawn(Type::Air, true))
    return false;
  return true;
}

void request()
{
  request(Type::Patrol3);
}

int requestPursuit(int cars)
{
  // The first now, the others a few seconds apart: building cars in the same moment is heavy on the game.
  cars = std::min(cars, freeUnits()); // only as many as may still come (what is returned is announced)
  if (cars <= 0)
    return 0;
  // Police cars near the suspect already join first; only the others are made.
  const int joined = int(sendLocals(Type::Patrol3, true, cars).size());
  if (joined >= cars || !spawn(Type::Patrol3, true))
    return joined;
  for (int i = joined + 1; i < cars; ++i)
    radio::later(4.0 * (i - joined), [] {
      if (pursuit::active() && policeUnits() < kMaxUnits)
        spawn(Type::Patrol3, true);
    });
  return cars;
}

bool canDismiss(const Ped& p)
{
  for (const Unit& u : g_units)
    if (police(u.type) && u.stage != Stage::Leaving)
      for (const Member& m : u.crew)
        if (m.ped == p)
          return game::exists(p) && !game::dead(p);
  return false;
}

std::string doing(const Ped& officer)
{
  for (const Unit& u : g_units)
    for (const Member& m : u.crew)
    {
      if (!(m.ped == officer))
        continue;
      if (m.arresting.valid())
        return "Making an arrest";
      if (m.escorting.valid())
        return "Bringing you a suspect";
      if (u.guarding.valid() || (m.busyWith.valid() && contacts::inCustody(m.busyWith)))
        return "With your prisoner";
      if (u.released || u.clearAt != 0 || u.stage == Stage::Leaving)
        return "Clearing soon";
      if (u.stage == Stage::OnScene && u.mounted && !aboard(u, m))
        return "On the way back to the car";
      if (codefive::has(officer))
        return "On the Code 5 stop";
      if (u.stage == Stage::OnScene && game::exists(contacts::stoppedDriverNear(45.f)))
        return "Covering your stop";
      return std::string();
    }
  return std::string();
}

// The unit this officer belongs to goes back to patrol now; the others stay.
void dismissUnit(const Ped& p)
{
  for (Unit& u : g_units)
  {
    if (!police(u.type) || u.stage == Stage::Leaving)
      continue;
    for (const Member& m : u.crew)
      if (m.ped == p)
      {
        u.released = u.dismissed = true;
        startLeaving(u, core::now());
        radio::say(core::fmt("Copy %s, that unit's back in service.", radio::callsignSpoken().c_str()), true);
        return;
      }
  }
}

// An ambulance with somebody to see to, or aboard; on its way to them counts.
bool hasPatients(const Unit& u)
{
  auto there = [](const std::vector<Ped>& v) { return std::any_of(v.begin(), v.end(), [](const Ped& p) { return game::exists(p); }); };
  return there(u.patients) || there(u.aboard) || (u.stage == Stage::Responding && there(g_wanted)) ||
         std::any_of(u.crew.begin(), u.crew.end(), [](const Member& m) { return m.patient.valid() && game::exists(m.patient); });
}

// keepEms: the job the police units came for is over, but the medics stay until they are done (they leave by
// themselves): an ambulance used to drive off in the middle of a resuscitation when the call ended. Without it medics who
// have a patient still finish first, unless you ask again.
void dismiss(bool keepEms)
{
  if (count() == 0 && (keepEms || emsUnits() == 0))
    return core::notify("You have no units with you.");
  g_again.clear();
  bool goes = g_ordersPolice + g_ordersAir > 0 || (g_ordersEms > 0 && !keepEms); // somebody does go
  // Units still being made are called off (what is half made is taken apart when it's done).
  if (g_ordersPolice + g_ordersAir > 0)
  {
    ++g_gen;
    g_ordersPolice = g_ordersAir = 0;
  }
  if (g_ordersEms > 0 && !keepEms)
  {
    ++g_genEms;
    g_ordersEms = 0;
  }
  const double now = core::now();
  readSettings();
  // Calm: each unit goes on its own turn. In the middle of trouble, letting them go means now.
  const bool inTurn = g_dynamic && !g_trouble;
  if (inTurn)
    standDown(standdown::Why::Released, 0, now);
  bool stays = false, medics = false;
  for (Unit& u : g_units)
  {
    if (u.stage == Stage::Leaving || (keepEms && u.type == Type::Ems))
      continue;
    if (u.guarding.valid()) // (it goes once you have your prisoner)
    {
      stays = u.released = true;
      u.clearWhy = standdown::Why::Released;
      u.clearAt = now;
      continue;
    }
    if (u.type == Type::Ems && triage::finishFirst(hasPatients(u), u.askedOff == 0 ? -1.0 : now - u.askedOff))
    {
      medics = true;
      if (u.askedOff == 0)
        u.askedOff = now;
      core::log("ems: let go with %d patient(s) and %d aboard: they finish first", int(u.patients.size()), int(u.aboard.size()));
      continue;
    }
    goes = true;
    if (!(inTurn && u.type != Type::Ems) && !(u.type == Type::Air && codefour::on()))
      startLeaving(u, now);
  }
  if (goes)
    radio::say(core::fmt("Copy %s, units back in service.", radio::callsignSpoken().c_str()), true);
  if (stays)
    core::notify("One unit stays with your prisoner until you're back for them.");
  if (medics)
    core::notify("The medics finish first. Release them again to send them off.");
}

int count()
{
  return policeUnits() + airUnits(); // backup: EMS isn't counted
}

bool policeOut()
{
  return g_ordersPolice > 0 || std::any_of(g_units.begin(), g_units.end(), [](const Unit& u) {
           return police(u.type) && u.stage != Stage::Leaving && !u.released && !u.guarding.valid();
         });
}

int freeUnits()
{
  return std::max(0, kMaxUnits - policeUnits());
}

int emsCount()
{
  return emsUnits();
}

std::vector<Ped> officers()
{
  std::vector<Ped> out;
  for (const Unit& u : g_units)
    if (police(u.type))
      for (const Member& m : u.crew)
        if (game::exists(m.ped) && !game::dead(m.ped))
          out.push_back(m.ped);
  return out;
}

namespace
{
// The bodies of fallen officers: until a medic has seen to them. With none out, they go once out of your sight.
void fallenTick(double now)
{
  for (size_t i = 0; i < g_fallen.size();)
  {
    Fallen& f = g_fallen[i];
    const bool there = game::exists(f.ped), up = there && !game::dead(f.ped);
    const bool given = there && listed(g_pronounced, f.ped); // the coroner's now, when there is one
    const bool unseen = there && !game::inSight(f.ped);
    const bool late = there && (given ? !coroner::enabled() || (unseen && now - f.since > triage::kKeptMost)
                                      : now - f.since > triage::kKeptMost ||
                                            (now - f.since > triage::kKept && emsUnits() == 0 && unseen));
    if (there && !up && !late)
    {
      ++i;
      continue;
    }
    if (f.kept && there && !up)
      game::release(f.ped);
    g_fallen.erase(g_fallen.begin() + long(i));
  }
}
} // namespace

// On duty at the last tick: cleared while off duty right after that, it's the end of the shift (see clear).
bool g_tickedOnDuty = false;

// The police car that goes to hospital behind the ambulance: a transport you asked for, else the nearest unit.
void findEscort(double now)
{
  if (!game::exists(g_needEscort) || !duty::on())
  {
    g_needEscort = Vehicle{};
    return;
  }
  std::vector<Ped> patients;
  for (const Unit& u : g_units)
    if (u.type == Type::Ems && u.car == g_needEscort)
      patients = u.aboard;
  if (patients.empty())
  {
    g_needEscort = Vehicle{};
    return;
  }
  if (transport::escort(g_needEscort, patients))
  {
    g_needEscort = Vehicle{};
    radio::unit("Transport unit", "Transport unit, following the ambulance in.");
    return;
  }
  if (pursuit::active())
    return; // nobody is pulled off a chase for it
  Unit* best = nullptr;
  float bestD = 1e9f;
  for (Unit& u : g_units)
  {
    if (!police(u.type) || u.type == Type::Air || u.stage == Stage::Leaving || !carUsable(u) || yours(u.car) ||
        fleet::held(u.car))
      continue;
    bool busy = u.guarding.valid();
    for (const Member& m : u.crew)
      busy = busy || m.arresting.valid();
    const float d = game::dist(game::pos(u.car), game::pos(g_needEscort));
    if (!busy && d < bestD)
      bestD = d, best = &u;
  }
  if (!best)
  {
    // None with you any more: one is sent for (once a minute at most).
    static double s_nextAsk = 0;
    if (now >= s_nextAsk && policeUnits() == 0)
    {
      s_nextAsk = now + 60.0;
      request(Type::Patrol2);
    }
    return; // the one sent for is still being made
  }
  best->escort = g_needEscort;
  g_needEscort = Vehicle{};
  radio::unit("Backup unit", "We'll follow the ambulance to the hospital.");
  startLeaving(*best, now);
}

bool cuffFor(const Ped& suspect, float range, const Ped& ratherNot)
{
  const Vector3 at = game::pos(suspect);
  Member* best = nullptr;
  float bestD = 1e9f;
  for (Unit& u : g_units)
  {
    if (!police(u.type) || u.stage != Stage::OnScene || u.released)
      continue;
    for (Member& m : u.crew)
    {
      if (!game::exists(m.ped) || game::dead(m.ped) || m.arresting.valid() || m.escorting.valid() ||
          (u.guarding.valid() && &m == &u.crew.front()) || // (stays with your prisoner)
          (game::inVehicle(m.ped) && game::speed(m.ped) > 2.f))
        continue;
      const float far_ = game::dist(game::pos(m.ped), at), d = m.ped == ratherNot ? far_ + range : far_;
      if (far_ < range && d < bestD)
        bestD = d, best = &m;
    }
  }
  if (!best)
    return false;
  bestD = game::dist(game::pos(best->ped), at);
  if (best->tasing)
    taserAway(*best);
  codefive::handsFree(best->ped);
  game::clearTasks(best->ped, false);
  best->arresting = suspect;
  best->arrestAt = 0;
  best->arrestSince = core::now();
  best->nextTask = 0;
  core::log("backup: officer %s goes to cuff %s, who gave up (%.0f m from them, %.0f m from you)",
            game::ref(best->ped).c_str(), game::ref(suspect).c_str(), bestD, game::distTo(suspect));
  if (!codefive::on()) // (you're watching it happen)
    core::notify("A backup officer is taking %s into custody.", persona::name(suspect).c_str());
  return true;
}

bool canWatch(const Ped& p)
{
  if (!g_guard || !game::exists(p))
    return false;
  const Vector3 at = game::pos(p);
  return std::any_of(g_units.begin(), g_units.end(), [&](const Unit& u) {
    return !u.released && canGuard(u) && nearestOf(u, at) < 30.f;
  });
}

bool watching(const Ped& p)
{
  return p.valid() && std::any_of(g_units.begin(), g_units.end(), [&](const Unit& u) {
    return u.guarding.valid() && (u.guarding == p || (game::exists(p) && game::exists(u.guarding) &&
                                                      game::dist(game::pos(u.guarding), game::pos(p)) < 15.f));
  });
}

bool escorting(const Ped& p)
{
  for (const Unit& u : g_units)
    for (const Member& m : u.crew)
      if (m.escorting == p && p.valid())
        return true;
  return false;
}

bool seeingTo(const Ped& p)
{
  for (const Unit& u : g_units)
    for (const Member& m : u.crew)
      if (p.valid() && (m.arresting == p || m.escorting == p))
        return true;
  return false;
}

namespace
{
// The game stood still for BY seconds (paused, or loading): nobody could drive, walk or work meanwhile, so it doesn't
// count. (After ten minutes in the pause menu a unit on its way was far past its time, and its crew got out where they
// were, 136 m short.)
void stoodStill(double from, double by)
{
  auto later = [by](double& t) {
    if (t > 0)
      t += by; // (0 and less: not set)
  };
  for (Unit& u : g_units)
  {
    if (u.progressAt > from + by * 0.5)
      continue; // joined after that, in this very frame
    for (double* t : {&u.nextTask, &u.progressAt, &u.leaveAt, &u.dispatchedAt, &u.movedAt, &u.turnedAt, &u.rolledAt, &u.letPassAt,
                      &u.linedAt, &u.linedTaskAt, &u.alignedAt, &u.taskedAt, &u.followAt, &u.pacedAt, &u.stoodSince, &u.youMovedAt,
                      &u.chaseAt, &u.trailAt, &u.helpAt, &u.pushUntil, &u.slowTick, &u.lagSince, &u.idleSince, &u.briefAt, &u.sceneAt,
                      &u.boardAt, &u.boardRetry, &u.arrivedAt, &u.clearAt, &u.guardAt, &u.farSince, &u.ride.slowSince,
                      &u.ride.behindSince})
      later(*t);
    for (Member& m : u.crew)
      for (double* t : {&m.blindSince, &m.pushUntil, &m.busyUntil, &m.arrestAt, &m.arrestSince, &m.workUntil, &m.walkSince, &m.medAt,
                        &m.stuckAt, &m.kneelAt, &m.nextTask, &m.outAt, &m.walk.since, &m.walk.bestAt, &m.walk.nextTry})
        later(*t);
  }
  later(g_coolSince);
}
} // namespace

void tick(double now)
{
  static double s_last = 0;
  if (s_last > 0 && now - s_last > 1.0)
    stoodStill(s_last, now - s_last);
  s_last = now;
  g_tickedOnDuty = duty::on();
  // A taser for each police officer, one every two seconds (the game hands it over through the inventory). The
  // hand-over waits up to a second or two for the game: on the builder fiber, or the HUD went dark for that long
  // (the log's "slow frame ... backup 1940 ms" was this). Not while a unit is still being made.
  static double s_nextTaser = 0;
  if (now >= s_nextTaser && g_ordersPolice + g_ordersEms + g_ordersAir == 0)
    for (Unit& u : g_units)
    {
      if (!police(u.type) || u.stage == Stage::Leaving)
        continue;
      Member* m = nullptr;
      for (Member& c : u.crew)
        if (c.taser == 0 && game::exists(c.ped) && !game::dead(c.ped))
          m = &c;
      if (!m)
        continue;
      s_nextTaser = now + 2.0;
      m->taser = 2;
      const Ped who = m->ped;
      fleet::inBackground([who] {
        const uint32_t hash = game::exists(who) && !game::dead(who) ? armory::giveTaser(who) : 0;
        // The unit list may have changed while the game handed it over: the officer is looked up again.
        for (Unit& unit : g_units)
          for (Member& c : unit.crew)
            if (c.ped == who)
            {
              c.taserHash = hash;
              c.taser = hash ? 1 : -1;
              if (hash && game::exists(who) && !game::dead(who))
                game::armBasic(who); // back to their gun in hand; the taser is drawn when it's needed
            }
        core::log("backup: officer %s %s a taser", game::ref(who).c_str(), hash ? "carries" : "couldn't be given");
      });
      break;
    }
  fallenTick(now);
  notePassing(now);
  trackRunners(now);
  approach::tick(now);
  findAnchor(now);
  std::vector<Ped> threats = callouts::hostiles();
  for (const Ped& p : pursuit::fighters())
    threats.push_back(p);
  // Anyone shooting at you or your backup: the officers fight them.
  for (const Ped& p : scene::attackers())
    if (std::find(threats.begin(), threats.end(), p) == threats.end())
      threats.push_back(p);
  // Someone in a pursuit who isn't firing or fighting is run down, not shot; nor is anyone you have stopped.
  {
    const std::vector<Ped> fighting = pursuit::fighters();
    threats.erase(std::remove_if(threats.begin(), threats.end(),
                                 [&](const Ped& p) {
                                   return (pursuit::involves(p) || contacts::isStopped(p)) && !scene::shootingLately(p) &&
                                          std::find(fighting.begin(), fighting.end(), p) == fighting.end();
                                 }),
                  threats.end());
    // Nor anyone who's down and not shooting: they're for the medics and the cuffs.
    threats.erase(std::remove_if(threats.begin(), threats.end(),
                                 [&](const Ped& p) { return outOfIt(p, now) && !scene::shootingLately(p); }),
                  threats.end());
  }
  const std::vector<Ped> runners = pursuit::runnersOnFoot();
  readSettings();
  g_trouble = !threats.empty() || !runners.empty() || pursuit::active() || !scene::brawlers().empty();
  // Someone who gave up away from you with nobody at them: an officer goes. Until everyone caught is with you, the units
  // have a job here.
  bool caught = false;
  {
    static double s_nextLook = 0;
    const std::vector<Ped> waiting = contacts::gaveUpAway(60.f);
    const bool look = now >= s_nextLook;
    if (look)
      s_nextLook = now + 1.0;
    for (const Ped& p : waiting)
      if (look && !seeingTo(p))
        cuffFor(p, 400.f);
    for (const Unit& u : g_units)
      for (const Member& m : u.crew)
        caught = caught || m.arresting.valid() || m.escorting.valid();
  }
  // The job they came for is over (no call, chase, stop or prisoner for 20 s): back to patrol, the K9 too.
  // Units called while nothing was going on stay until you release them.
  {
    static bool s_job = false;
    static double s_clearSince = 0;
    std::string t, w;
    float dd = 0;
    bool c3 = false;
    const bool busyNow = callouts::status(&t, &dd, &w, &c3) >= 2 || pursuit::active() || contacts::stoppedCount() > 0 ||
                         contacts::custodyCount() > 0 || transport::busy() || dispatch::engaged() || caught || codefive::on();
    if (g_dynamic)
    {
      // Trouble (again): nobody who was about to go leaves. A new job: nor do those winding down from the last one.
      const int staying = g_trouble ? stayOn(false) : busyNow ? stayOn(true) : 0;
      if (staying > 0)
      {
        s_job = true;
        radio::unit("Backup unit", "Hold that, we're staying with you.");
      }
      if (g_trouble || caught || codefive::on()) // (with people still to be called out nobody is one too many)
        g_hot = true, g_coolSince = 0;
      else if (g_hot)
      {
        if (g_coolSince == 0)
          g_coolSince = now;
        else if (now - g_coolSince > 15.0)
        {
          // It has calmed down but the job goes on (booking, a scene to hold): the extra units go, one or two stay.
          g_hot = false;
          if (busyNow)
          {
            // Enough hands for everyone there: those in cuffs and those of the call still to be dealt with.
            const int cuffed = contacts::custodyCount(), open = callouts::suspectsLeft();
            const int stay = crewload::unitsToKeep(cuffed, open);
            core::log("backup: it has calmed down: %d in custody, %d still to deal with: %d unit(s) stay", cuffed, open, stay);
            standDown(standdown::Why::Surplus, stay, now);
          }
          g_coolSince = 0;
        }
      }
    }
    if (count() == 0 && !k9::onScene())
      s_job = false, s_clearSince = 0;
    else if (busyNow)
      s_job = true, s_clearSince = 0;
    else if (s_job && (!threats.empty() || !scene::brawlers().empty()))
      s_clearSince = 0; // nobody goes home while someone is still shooting
    else if (s_job)
    {
      if (s_clearSince == 0)
        s_clearSince = now;
      else if (now - s_clearSince > 20.0)
      {
        s_job = false;
        s_clearSince = 0;
        if (count() > 0)
        {
          if (!g_dynamic)
            dismiss(true);
          else
          {
            if (g_ordersPolice + g_ordersAir > 0) // still being made: called off
            {
              ++g_gen;
              g_ordersPolice = g_ordersAir = 0;
            }
            standDown(standdown::Why::JobOver, 0, now); // (each says so on the radio as it goes)
          }
        }
        if (k9::onScene())
          k9::dismiss();
      }
    }
  }
  if (g_needEscort.valid())
    findEscort(now);
  guardTick(now);
  g_wanted.erase(std::remove_if(g_wanted.begin(), g_wanted.end(), [](const Ped& p) { return !game::exists(p); }),
                 g_wanted.end());
  if (emsUnits() == 0 && !g_wanted.empty())
  {
    for (const Ped& p : g_wanted)
      stopWaiting(p);
    g_wanted.clear(); // no medic is coming any more
    g_wantedKept.clear();
  }
  for (size_t i = 0; i < g_units.size();)
  {
    Unit& u = g_units[i];
    if (u.clearAt != 0 && now >= u.clearAt && u.stage != Stage::Leaving)
      clearUnit(u, now);
    tickUnit(u, now, police(u.type) ? threats : std::vector<Ped>{}, police(u.type) ? runners : std::vector<Ped>{});
    // Gone once out of sight after leaving (or when there's nothing left of them).
    // (160 m off it went even while you watched it drive away: now only once it's out of your view, or 350 m off.)
    const float off = game::exists(u.car) ? game::distTo(u.car) : 1e9f;
    const float limit = u.type == Type::Air ? 700.f : 350.f; // a helicopter is seen a long way off
    bool seen = off < limit && carOnScreen(u.car);
    if (!game::exists(u.car)) // leaving on foot: gone once you see none of them
      for (const Member& m : u.crew)
        seen = seen || (game::distTo(m.ped) < 200.f && onScreen(m.ped));
    const bool away = u.stage == Stage::Leaving &&
                      ((!game::exists(u.car) && !seen) || (game::exists(u.car) && off > limit) ||
                       (!seen && (off > 160.f || now - u.leaveAt > 45.0)) ||
                       now - u.leaveAt > 240.0);
    if (away || (u.crew.empty() && !game::exists(u.car)))
    {
      removeUnit(u);
      g_units.erase(g_units.begin() + long(i));
      continue;
    }
    ++i;
  }
  // In the place of one of the game's own that couldn't get through.
  if (!g_again.empty())
  {
    std::vector<Again> due;
    due.swap(g_again);
    for (const Again& a : due)
      if (duty::on() && a.gen == genOf(a.type) && policeUnits() < kMaxUnits && (!a.pursuit || pursuit::active()) &&
          !spawn(a.type, a.pursuit))
        core::notify("Dispatch: no road near you for a unit. Try from a street.");
  }
  // An officer went down and their crew asked for an ambulance.
  if (g_crewCall)
  {
    g_crewCall = false;
    if (duty::on() && emsUnits() == 0)
      request(Type::Ems);
  }
  clearway::tick(now); // the routes the units driving in asked for this tick
}

void clear()
{
  // The end of the shift: whoever is still with you drives off as released units do (the tick goes on off duty) and is
  // gone once out of your sight. Otherwise (you died, LPDFR stops) they go now; in your view they are only let go.
  const bool endOfShift = g_tickedOnDuty && !duty::on();
  g_tickedOnDuty = false;
  if (endOfShift)
  {
    const double now = core::now();
    for (Unit& u : g_units)
    {
      for (Member& m : u.crew)
        m.arresting = Ped{}; // nobody is taken into custody any more
      if (u.stage != Stage::Leaving)
        startLeaving(u, now);
    }
  }
  else
  {
    for (Unit& u : g_units)
      removeUnit(u);
    g_units.clear();
    offroad::clear();
  }
  // Anything still being made is taken apart when it's done, instead of joining.
  ++g_gen;
  ++g_genEms;
  g_ordersPolice = g_ordersEms = g_ordersAir = 0;
  g_tracks.clear();
  g_trouble = g_hot = false;
  g_coolSince = g_nextCrowdWord = g_checkInAt = g_emsTold = 0;
  g_crewCall = false;
  approach::clear();
  g_anchor = Vehicle{};
  for (const Fallen& f : g_fallen)
    if (f.kept && game::exists(f.ped) && game::dead(f.ped) && !listed(g_pronounced, f.ped))
      game::release(f.ped);
  g_fallen.clear();
  g_pronounced.clear();
  for (const Ped& p : g_wanted)
    stopWaiting(p);
  g_wanted.clear();
  g_wantedKept.clear();
  g_toHospital.clear();
  if (g_kneelAsked)
  {
    g_kneelAsked = false;
    for (uint32_t d : {kKneelIn, kKneelBase})
      anim::drop(d);
  }
  g_needEscort = Vehicle{};
  g_again.clear();
  g_passed.clear();
}
}
