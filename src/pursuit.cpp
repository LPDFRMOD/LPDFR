// Pursuits: suspects who run, by car or on foot. Police cars near you can join the chase; a suspect may
// bail out and keep running on foot, give up when cornered, or get away when you lose sight of them.
//
// The chase and flee tasks come from the native names (not checked in game yet), so every task is
// watched: a suspect who doesn't move gets a simpler task, and the log says which one worked.
#include "bringin.h"
#include "api.h"
#include "arrestscene.h"
#include "carlook.h"
#include "chaseroute.h"
#include "lookwords.h"
#include "pedlook.h"
#include "police.h"
#include "radio.h"
#include "fleet.h"

#include <cmath>

namespace contacts
{
// (contacts.cpp) The car someone who gave up on foot left behind becomes theirs to search and tow, and is kept.
bool takeCar(const Ped& p, const Vehicle& v);
}

namespace pursuit
{
namespace
{
struct Runner
{
  Ped ped;
  Vehicle vehicle;
  int blip = 0;
  bool onFoot = false, resolved = false, fighting = false;
  const char* outcome = nullptr;
  double startedAt = 0, nextTask = 0, slowSince = 0, farSince = 0, nextBlip = 0, nextSurrender = 0;
  int taskTries = 0;
  Vector3 lastSeen{};
  // On foot: where they're running to (a spot well away from you, then the next one further on).
  Vector3 escapeTo{};
  bool hasEscape = false;
  Vector3 lastTaskAt{}; // where they were when last given a task (didn't move from there: the task didn't work)
  double carSince = 0;  // got into the car they're fleeing in at (a car just got into isn't "stuck")
  double bailedAt = -100; // told to bail out at (still climbing out: not "back in a vehicle")
  bool bailing = false;   // and not seen out of it yet: it's said once they are
  // The car they got out of (crashed, stuck, bailed): locked once they're out of it, as a high-risk stop locks the
  // driver's car, so the flee task doesn't walk them straight back into it (in, out, in, out). Unlocked at the end.
  Vehicle abandoned;
  bool abandonedLocked = false;
  bool carGiven = false; // contacts keeps that car now
  double stallSince = 0;
  int stuckTries = 0;   // told to run this many times without getting anywhere
  Vector3 stuckAt{};
  // Out of sight too long: an air unit searches before they count as escaped.
  bool searching = false, spotted = false;
  double searchUntil = 0, nextSpot = 0;
  double searchFrom = 0; // the air unit began looking round where they were last seen at
  double footSince = 0;  // running on foot since: they tire
  double tackleAt = 0;   // you've been close enough to tackle them since
  // Who sees them: you, or only one of your units (then their marker is the kind you see from far off, with a route).
  chaseroute::Sight sight;
  bool blipFar = false, byAir = false;
  bool blipFoot = false; // the marker's picture: someone on foot, or a car
  double nextLook = 0, saidEyesAt = -100;
};
constexpr double kSearchTime = 90.0;  // the air unit's search: no sighting for this long and they got away
constexpr float kSpotRange = 170.f;   // the helicopter sees the suspect within this (with nothing in between)

std::vector<Runner> g_runners;
struct Lost
{
  Ped ped;
  double at;
};
std::vector<Lost> g_lost; // escaped suspects, remembered for a minute so the callout can end
std::string g_reason;
double g_startedAt = 0;
bool g_active = false;
bool g_airSearch = true; // pursuit_air_search in lpdfr.ini
double g_eyesSaidAt = -100; // "eyes on the suspect" last went out over the radio, about any of them
double g_bailSaidAt = -100; // "bailed out" was last said (two who leave a car together: once)
std::string g_lastWord;     // what the last of them did ("... gives up!"): told together with the end of the chase

constexpr float kVisual = chaseroute::kVisual; // closer than this you see the suspect: the blip follows them
constexpr float kLoseRange = 480.f; // farther than this for kLoseTime and they got away
constexpr double kLoseTime = 25.0;

// Where the air unit last called a suspect out (airCalledOut).
int g_airBlip = 0;
Vector3 g_airAt{};
bool g_airRoute = false; // the waypoint is its

// The route to a suspect only a unit sees (pursuit_route in lpdfr.ini), and how many chases have set one.
chaseroute::Route g_route;
bool g_routeOn = true;
int g_routes = 0;

// The chase's waypoint off the map, whoever set it.
void dropRoute()
{
  if (g_route.on || g_airRoute)
    game::clearWaypoint();
  g_route = {};
  g_airRoute = false;
}

void dropAirMark()
{
  game::blipRemove(g_airBlip);
  if (g_airRoute && !g_route.on)
    game::clearWaypoint();
  g_airRoute = false;
}

// Their marker. FAR: only a unit sees them, so it's the kind that shows from anywhere, larger and red (the enemy
// marker you get when you're near them is one for people around you).
void mark(Runner& r, Vector3 at, bool far_, bool afresh = false)
{
  if (!afresh && r.blipFar == far_ && r.blipFoot == r.onFoot && game::blipExists(r.blip))
    return game::blipMove(r.blip, at);
  game::blipRemove(r.blip);
  r.blipFar = far_;
  r.blipFoot = r.onFoot;
  r.blip = game::blipAdd(at, far_ ? "blip_style_objective_minor" : "blip_style_enemy", r.onFoot ? "blip_npc_target" : "blip_car");
  if (far_)
  {
    game::blipColour(r.blip, {"color_red"});
    game::blipScale(r.blip, 1.5f);
  }
}

Runner* find(const Ped& p)
{
  for (Runner& r : g_runners)
    if (r.ped == p)
      return &r;
  return nullptr;
}

// A place to run to: a pavement spot 150-250 m off, away from you (straight away, else up to 90 degrees to either
// side), and further from you than they are now by a good margin.
bool pickEscape(Runner& r)
{
  const Vector3 me = game::pos(game::me()), at = game::pos(r.ped);
  float dx = at.x - me.x, dy = at.y - me.y;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.5f)
  {
    const float a = core::randFloat(0.f, 6.2832f);
    dx = std::cos(a), dy = std::sin(a);
  }
  else
    dx /= len, dy /= len;
  const float side = core::chance(0.5f) ? 1.f : -1.f;
  for (float turn : {0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f})
  {
    const float a = turn * side * 0.0174533f, dist = core::randFloat(150.f, 250.f);
    const float ux = dx * std::cos(a) - dy * std::sin(a), uy = dx * std::sin(a) + dy * std::cos(a);
    Vector3 spot;
    if (!fleet::footSpot(game::vec(at.x + ux * dist, at.y + uy * dist, at.z), &spot))
      continue;
    if (game::dist2d(spot, me) < game::dist2d(at, me) + 60.f)
      continue;
    r.escapeTo = spot;
    r.hasEscape = true;
    return true;
  }
  r.hasEscape = false;
  return false;
}

// The "run to a spot" task, once a runner given it stood still: then it's left out for the rest of the session
// (in this build it may not move them at all) and runners flee from you instead.
bool g_runToWorks = true;
int g_runToStalls = 0;

void fleeTask(Runner& r, double now)
{
  const Ped self = game::me();
  ++r.taskTries;
  if (!r.onFoot && game::exists(r.vehicle) && game::inVehicle(r.ped))
  {
    // Someone else has the wheel: they ride along. (Told to drive off as well, the two of them stopped the car.)
    if (const Ped driver = game::driverOf(r.vehicle); driver != r.ped && game::exists(driver) && !game::dead(driver))
    {
      if (r.taskTries == 1)
        core::log("pursuit %s: a passenger, %s drives", game::ref(r.ped).c_str(), game::ref(driver).c_str());
      r.nextTask = now + 8.0;
      return;
    }
    // Always the flee mission (a "fast wander" fallback drove like any other car): only if it's missing.
    bool ok = game::driveFlee(r.ped, r.vehicle, self, 45.f);
    if (!ok)
      ok = game::driveWander(r.ped, r.vehicle, 40.f, game::drive::kReckless);
    core::log("pursuit %s: vehicle flee %s (try %d)", game::ref(r.ped).c_str(), ok ? "given" : "missing", r.taskTries);
    r.nextTask = now + 8.0;
    return;
  }
  // On foot: run for a spot well away from you, by the game's route (they used to be told to flee every couple of
  // seconds, alternating from you and from your spot, and ran round the same block); else flee from you.
  // Given "run to a spot" and stood still: the task doesn't move them here.
  const bool noMove = r.hasEscape && r.stallSince != 0 && game::dist(game::pos(r.ped), r.lastTaskAt) < 3.f;
  if (noMove && g_runToWorks && ++g_runToStalls >= 2)
  {
    g_runToWorks = false;
    core::log("pursuit: runners given a spot to run to don't move: they flee from you instead from now on");
  }
  r.lastTaskAt = game::pos(r.ped);
  if (game::dist(r.lastTaskAt, r.stuckAt) > 15.f)
    r.stuckAt = r.lastTaskAt, r.stuckTries = 0;
  ++r.stuckTries;
  if (noMove || !(g_runToWorks && pickEscape(r) && game::runTo(r.ped, r.escapeTo)))
  {
    r.hasEscape = false;
    game::flee(r.ped, self);
  }
  game::sprint(r.ped);
  r.stallSince = 0;
  // (Said the first times only: one who had nowhere to go was told every 3 s for six minutes.)
  if (r.stuckTries > 4)
    ;
  else if (r.hasEscape)
    core::log("pursuit %s: on foot, runs for a spot %.0f m off (try %d)", game::ref(r.ped).c_str(),
              game::dist(game::pos(r.ped), r.escapeTo), r.taskTries);
  else
    core::log("pursuit %s: on foot, flees from you (try %d)", game::ref(r.ped).c_str(), r.taskTries);
  r.nextTask = now + (r.stuckTries > 4 ? 8.0 : 3.0);
}

void resolve(Runner& r, const char* outcome)
{
  if (r.resolved)
    return;
  r.resolved = true;
  r.outcome = outcome;
  game::blipRemove(r.blip);
  core::log("pursuit %s: %s", game::ref(r.ped).c_str(), outcome);
}

void unlockAbandoned(Runner& r)
{
  if (r.abandonedLocked && game::exists(r.abandoned))
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(r.abandoned, 1);
  r.abandonedLocked = false;
}

// A chase's car back to the game: not one you drive, nor one contacts or the tow truck has (the driver gave up beside it:
// it's kept for them, whoever else was in it).
void dropCar(const Vehicle& v)
{
  if (std::any_of(g_runners.begin(), g_runners.end(), [&](const Runner& o) { return o.carGiven && o.abandoned == v; }))
    return;
  if (game::exists(v) && v != game::myVehicle() && v != tow::target() && !contacts::ownerOf(v).valid())
    game::release(v);
}

// Someone else in the chase is in this car, or left it.
bool othersCar(const Runner& r, const Vehicle& v)
{
  return std::any_of(g_runners.begin(), g_runners.end(),
                     [&](const Runner& o) { return &o != &r && (o.vehicle == v || o.abandoned == v); });
}

// The car they are leaving now. One left earlier in the chase is unlocked and let go (it used to stay locked for good,
// and the new one was taken for locked already).
void leaveCar(Runner& r)
{
  if (!game::exists(r.vehicle) || r.vehicle == r.abandoned)
    return;
  unlockAbandoned(r);
  if (!othersCar(r, r.abandoned))
    dropCar(r.abandoned);
  r.abandoned = r.vehicle;
}

// TRUE while P fights you, your partner or one of your officers.
bool inCombat(const Ped& p)
{
  constexpr uint64_t kInCombatWith = 0x9959D871B7A60E03ull; // IS_PED_IN_COMBAT(ped, target), as scene.cpp
  if (!game::has(kInCombatWith))
    return false;
  auto with = [&](const Ped& t) {
    return game::exists(t) && (vh::invoke<uint64_t>(kInCombatWith, p, t) & 0xFF) != 0;
  };
  if (with(game::me()) || with(partner::ped()))
    return true;
  for (const Ped& o : backup::officers())
    if (with(o))
      return true;
  return false;
}

// BY: the officer who is bringing them down this moment (they stay in that, nobody tells them to put their hands up).
void surrender(Runner& r, const Ped& by = Ped{})
{
  const Ped p = r.ped;
  const float away = game::distTo(p);
  const std::string who = persona::name(p);
  std::string word;
  if (away > 60.f)
    word = core::fmt("%s gave up %s from you: marked on your map.", who.c_str(), core::distance(away).c_str());
  else if (!by.valid())
    word = core::fmt("%s gives up!", who.c_str());
  else if (by == k9partner::ped())
    word = core::fmt("%s brings %s down! Go and cuff them.", k9partner::name().c_str(), who.c_str());
  else
    word = core::fmt(by == game::me()       ? "You bring %s down."
                     : by == partner::ped() ? "Your partner brings %s down."
                     : !game::isHuman(by)   ? "The police dog brings %s down! Go and cuff them."
                                            : "An officer brings %s down.",
                     who.c_str());
  // The last of them: the chase is over with it, and that's one notice (finishIfDone). Others still run: not over at all.
  const auto others = std::count_if(g_runners.begin(), g_runners.end(), [&](const Runner& o) { return &o != &r && !o.resolved; });
  if (others)
    core::notify("%s", word.c_str());
  else
    g_lastWord = word;
  radio::say(core::fmt(others > 1    ? "Copy %s, one stopped. Stay on the others."
                       : others == 1 ? "Copy %s, one stopped. Stay on the other one."
                                     : "Copy %s, suspect stopped. All units, slow it down.",
                       radio::callsignSpoken().c_str()));
  radio::react(p, radio::Line::Surrender);
  if (game::inVehicle(p))
  {
    game::haltVehicle(game::vehicleOf(p), p);
    game::engine(game::vehicleOf(p), false);
  }
  else
    game::clearTasks(p, !by.valid() && !game::ragdoll(p)); // (at once would have someone tased on their feet again)
  contacts::stop(p, false, true);
  if (!game::inVehicle(p))
  {
    contacts::disarm(p);
    if (!by.valid())
      game::handsUp(p, game::me(), -1); // (contacts sees to it that they stay up)
    contacts::hold(p, by.valid() ? 35.0 : 1.0);
    if (game::exists(r.abandoned))
    {
      unlockAbandoned(r);
      r.carGiven = contacts::takeCar(p, r.abandoned);
      if (r.carGiven)
        core::log("pursuit %s: the car they left is kept for them", game::ref(p).c_str());
    }
  }
  resolve(r, "Suspect surrendered");
}

} // namespace

bool tackle(const Ped& officer, const Ped& p)
{
  Runner* r = find(p);
  if (!r || r->resolved || r->fighting || game::inVehicle(p) || !arrestscene::canTackle(officer, p))
    return false;
  if (!(officer == game::me()) && game::speed(p) < 1.5f)
    return false; // (they stand there: an officer just takes hold of them)
  surrender(*r, officer);
  if (!arrestscene::tackle(officer, p))
    game::handsUp(p, officer, 20000);
  return true;
}

bool broughtDown(const Ped& by, const Ped& p)
{
  Runner* r = find(p);
  if (!r || r->resolved || game::inVehicle(p))
    return false;
  if (r->fighting)
    game::clearTasks(p, true);
  r->fighting = false;
  surrender(*r, by);
  return true;
}

bool forceSurrender(const Ped& p)
{
  Runner* r = find(p);
  if (!r || r->resolved)
    return false;
  if (r->fighting)
    game::clearTasks(p, true);
  r->fighting = false;
  surrender(*r);
  return true;
}

namespace
{
void bailOut(Runner& r, double now)
{
  r.onFoot = true;
  leaveCar(r);
  r.bailedAt = now;
  r.bailing = true;
  game::leaveVehicle(r.ped);
  r.nextTask = now + 2.0; // the flee task once they are out
}

void finishIfDone()
{
  if (!g_active)
    return;
  for (const Runner& r : g_runners)
    if (!r.resolved)
    {
      if (!g_lastWord.empty()) // (somebody else ran in the same moment: it isn't over, but this one did give up)
        core::notify("%s", g_lastWord.c_str());
      g_lastWord.clear();
      return;
    }
  const char* how = "Pursuit over";
  for (const Runner& r : g_runners)
    if (r.outcome)
      how = r.outcome;
  end(how);
}
}

void start(const Ped& suspect, const char* reason, bool autoUnits)
{
  if (!game::exists(suspect) || game::dead(suspect))
    return;
  if (const Runner* old = find(suspect))
  {
    if (!old->resolved)
      return;
    // Ran again after giving up earlier in this pursuit: chase them afresh.
    for (Runner& r : g_runners)
      if (r.ped == suspect)
      {
        unlockAbandoned(r);
        // (The cars of their first run go back to the game: nobody would see to them after this.)
        if (r.vehicle != r.abandoned && !othersCar(r, r.vehicle))
          dropCar(r.vehicle);
        if (!r.carGiven && !othersCar(r, r.abandoned))
          dropCar(r.abandoned);
      }
    g_runners.erase(std::remove_if(g_runners.begin(), g_runners.end(),
                                   [&](const Runner& r) {
                                     return r.ped == suspect;
                                   }),
                    g_runners.end());
  }
  const double now = core::now();
  // Found again within a minute of getting away: no longer lost (their call would end as "escaped" in the new chase).
  g_lost.erase(std::remove_if(g_lost.begin(), g_lost.end(), [&](const Lost& l) { return l.ped == suspect; }), g_lost.end());
  bool fresh = false;
  if (!g_active)
  {
    fresh = true;
    g_active = true;
    g_startedAt = now;
    g_eyesSaidAt = g_bailSaidAt = -100;
    g_lastWord.clear();
    g_reason = reason ? reason : "Fleeing suspect";
    duty::countPursuit();
    game::storyPaused(true);
  }
  Runner r;
  r.ped = suspect;
  r.startedAt = now;
  r.onFoot = !game::inVehicle(suspect);
  if (!r.onFoot)
  {
    r.vehicle = game::vehicleOf(suspect);
    game::keep(r.vehicle);
    r.carSince = now; // the chase starts in this car (it may be standing still)
    persona::conduct(suspect).fledVehicle = true;
  }
  persona::conduct(suspect).fled = true;
  game::keep(suspect);
  game::ignoreWorld(suspect, true);
  // This build's numbers (VISE's 1.0.2.1 tables): combat 65 flee whilst in a vehicle, 75 leave vehicles (off: they
  // stay in it until LPDFR bails them out); config 69 no panic in a vehicle, 801 no surrender of the game's own (the
  // chase decides when they give up).
  // Off unless lpdfr.ini has suspect_flags=1: the first chase with them on crashed the game (config flag 801 is
  // likely past the end of this build's flag table).
  static int s_flags = -1;
  if (s_flags < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    s_flags = ini.geti("suspect_flags", 0);
  }
  if (s_flags == 1)
  {
    core::log("pursuit: suspect flags on (experimental)");
    if (game::has(0xF86A1FE660886B8Cull))
    {
      PED::SET_PED_COMBAT_ATTRIBUTES(suspect, 65, TRUE);
      PED::SET_PED_COMBAT_ATTRIBUTES(suspect, 75, FALSE);
    }
    if (game::has(0x40BE3B9CE6EC01B3ull))
    {
      PED::SET_PED_CONFIG_FLAG(suspect, 69, TRUE);
      PED::SET_PED_CONFIG_FLAG(suspect, 801, TRUE);
    }
  }
  r.lastSeen = game::pos(suspect);
  mark(r, r.lastSeen, false, true);
  r.nextSurrender = now + 6.0;
  // Somebody in the same car was called in a moment ago: one notice and one broadcast do for the car.
  const bool rides = !r.onFoot && std::any_of(g_runners.begin(), g_runners.end(), [&](const Runner& o) {
    return !o.resolved && !o.onFoot && o.vehicle == r.vehicle && now - o.startedAt < 5.0;
  });
  contacts::addSuspect(suspect);
  g_runners.push_back(r);
  criminals::fled(suspect);
  fleeTask(g_runners.back(), now);
  radio::react(suspect, radio::Line::Fleeing);
  if (!rides)
    core::notify("%s %s! %s: pursuit options.", persona::name(suspect).c_str(),
                 r.onFoot ? "is running on foot" : "is fleeing in a vehicle", input::prompt(input::Action::Radio).c_str());
  core::log("pursuit started: %s (%s)%s", game::ref(suspect).c_str(), g_reason.c_str(),
            rides ? ", in a car already called in" : "");
  api::emit("lpdfr.pursuit.started", core::fmt("{\"ped\":%s,\"reason\":%s,\"in_vehicle\":%s}",
                                               api::entity(suspect).c_str(), api::json(g_reason).c_str(),
                                               game::inVehicle(suspect) ? "true" : "false"));
  const Vector3 at = game::pos(suspect);
  if (fresh) // (two racers taking off at once: you call it in once, dispatch puts out both)
    radio::call(r.onFoot ? "I've got a runner! In foot pursuit!" : "vehicle's failing to yield, I'm in pursuit!", nullptr, true);
  // (What they look like, and the car's colour and model: so that other units know who they're after.)
  const std::string look = lookwords::withArticle(pedlook::brief(suspect));
  const std::string car = r.onFoot ? std::string() : lookwords::carWords(carlook::describe(r.vehicle));
  const Ped wheel = r.onFoot ? Ped{} : game::driverOf(r.vehicle);
  const char* const seat = game::exists(wheel) && wheel != suspect ? ", passenger is" : ", driver is";
  if (!rides)
    radio::say(core::fmt("All units, %s in pursuit of %s %s, heading %s in %s.", radio::callsignSpoken().c_str(),
                         r.onFoot      ? "a suspect on foot,"
                         : car.empty() ? "a vehicle,"
                                       : (lookwords::withArticle(car) + seat).c_str(),
                         look.c_str(),
                         radio::headingWord(game::heading(r.onFoot ? Entity(suspect) : Entity(r.vehicle))),
                         radio::district(at).c_str()));
  // A new pursuit: Code 3 units are sent at once (after dispatch's broadcast). pursuit_auto_backup = 0 in
  // lpdfr.ini leaves it to you.
  if (fresh)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_airSearch = ini.get("pursuit_air_search", "1") != "0";
    g_routeOn = ini.get("pursuit_route", "1") != "0";
    if (autoUnits && ini.get("pursuit_auto_backup", "1") != "0")
      radio::later(4.0, [] {
        if (g_active)
          requestUnits();
      });
  }
}

bool active()
{
  return g_active;
}

bool involves(const Ped& p)
{
  const Runner* r = find(p);
  return r && !r->resolved;
}

bool lost(const Ped& p)
{
  for (const Lost& l : g_lost)
    if (l.ped == p)
      return true;
  return false;
}

void requestUnits()
{
  if (!g_active)
    return core::notify("There is no pursuit to join.");
  radio::chirp();
  // (Over the radio only, which has its own card. "true": asked twice, you get an answer twice.)
  const int added = backup::requestPursuit(career::pursuitUnits());
  if (added == 0)
    return radio::say(core::fmt("%s, no units available in your area. Keep the suspect in sight.", radio::callsignSpoken().c_str()),
                      true);
  radio::say(core::fmt("Copy %s, %d unit%s joining the pursuit, code three.", radio::callsignSpoken().c_str(), added,
                       added == 1 ? "" : "s"),
             true);
}

bool demandSurrender(const Ped& p)
{
  Runner* r = find(p);
  if (!r || r->resolved)
    return false;
  const persona::Record rec = persona::of(p);
  float pct = r->fighting ? 0.5f : 0.8f;
  if (rec.armed)
    pct -= 0.2f;
  if (rec.attitude == 2)
    pct -= 0.15f;
  if (game::distTo(p) > 25.f)
    pct -= 0.25f;
  pct += career::surrenderBonus();
  if (!core::chance(std::max(0.1f, pct)))
    return false;
  if (r->fighting)
    game::clearTasks(p, true);
  r->fighting = false;
  surrender(*r);
  return true;
}

int unitCount()
{
  return backup::count();
}

std::vector<Ped> runnersAll()
{
  std::vector<Ped> out;
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped) && !game::dead(r.ped))
      out.push_back(r.ped);
  return out;
}

std::vector<Ped> runnersOnFoot()
{
  std::vector<Ped> out;
  for (const Runner& r : g_runners)
    if (!r.resolved && !r.fighting && game::exists(r.ped) && !game::inVehicle(r.ped))
      out.push_back(r.ped);
  return out;
}

std::vector<Ped> seenOnFoot()
{
  std::vector<Ped> out;
  for (const Runner& r : g_runners)
    if (!r.resolved && (r.sight.mine || r.sight.eyes) && !(r.searching && !r.spotted) && game::exists(r.ped) &&
        !game::dead(r.ped) && !game::inVehicle(r.ped))
      out.push_back(r.ped);
  return out;
}

std::vector<Ped> fighters()
{
  std::vector<Ped> out;
  for (const Runner& r : g_runners)
    if (!r.resolved && r.fighting && game::exists(r.ped))
      out.push_back(r.ped);
  return out;
}

void tick(double now)
{
  g_lost.erase(std::remove_if(g_lost.begin(), g_lost.end(),
                              [now](const Lost& l) {
                                return now - l.at > 60.0;
                              }),
               g_lost.end());
  if (!g_active)
    return;
  const Ped self = game::me();
  const Vector3 here = game::pos(self);
  if (g_airBlip)
  {
    // Done with once you're there or can see them yourself (their own marker follows them then).
    bool close = game::dist2d(here, g_airAt) < 60.f;
    for (const Runner& r : g_runners)
      close = close || (!r.resolved && game::exists(r.ped) && game::dist(game::pos(r.ped), here) < kVisual);
    if (close)
      dropAirMark();
  }
  for (Runner& r : g_runners)
  {
    if (r.resolved)
      continue;
    if (!game::exists(r.ped))
    {
      criminals::escaped(r.ped);
      resolve(r, "Suspect escaped");
      g_lost.push_back({r.ped, now});
      continue;
    }
    if (game::dead(r.ped))
    {
      game::noteCasualty(r.ped);
      criminals::died(r.ped);
      resolve(r, "Suspect neutralized");
      continue;
    }
    if (contacts::inCustody(r.ped))
    {
      resolve(r, "Suspect arrested");
      continue;
    }
    if (contacts::isStopped(r.ped))
    {
      resolve(r, "Suspect stopped");
      continue;
    }

    const Vector3 at = game::pos(r.ped);
    const float d = game::dist(at, here);
    // How close the nearest of you and your units is: a unit right on the suspect keeps the chase going.
    const float seenD = std::min(d, backup::nearestUnit(at));

    // Who sees them. (While the air unit searches it's the search below that says when it has found them.)
    if (now >= r.nextLook)
    {
      r.nextLook = now + 0.5;
      const bool ground = backup::unitSees(r.ped);
      const bool air = r.searching ? r.spotted : !ground && backup::airSees(r.ped, kSpotRange);
      if (ground || air)
        r.byAir = !ground;
      if (chaseroute::update(r.sight, d, ground || air, now))
        core::log("pursuit %s: %s has eyes on them, %.0f m from you: marked with a route", game::ref(r.ped).c_str(),
                  r.byAir ? "the air unit" : "a unit", d);
      // Said only once you've really lost touch: a car length or two over what counts as in sight, on the same road, it was
      // said in nearly every chase. (The air unit's search says so itself. Once for all of them: two suspects gave two.)
      if (!r.searching && now - r.saidEyesAt > 45.0 && chaseroute::worthSaying(r.sight, d))
      {
        r.saidEyesAt = now;
        core::log("pursuit %s: %.0f m from you: said over the radio who sees them", game::ref(r.ped).c_str(), d);
        if (now - g_eyesSaidAt > 10.0)
        {
          g_eyesSaidAt = now;
          const std::string way = radio::headingWord(game::heading(r.onFoot ? Entity(r.ped) : Entity(r.vehicle)));
          radio::unit(r.byAir ? "Air one" : "Backup unit",
                      core::fmt("%s eyes on the suspect, %s from you, %s %s.", r.byAir ? "Air one, we have" : "We've got",
                                core::spokenDistance(d).c_str(), r.onFoot ? "running" : "heading", way.c_str()));
        }
      }
    }

    // Blip: exact while you or a unit can see them, the last known position (every few seconds) when you can't.
    // While the air unit is still looking for them nobody knows where they are: it stays where they were last seen.
    const bool hidden = r.searching && !r.spotted;
    const bool seen = seenD < kVisual || r.sight.eyes;
    if (seen || (!hidden && now >= r.nextBlip))
    {
      mark(r, at, r.sight.remote);
      r.lastSeen = at;
      r.nextBlip = now + (seen ? 0.0 : 6.0);
    }

    // The air unit looking for them: close enough to the helicopter and in its line of sight they're spotted
    // (not always at once), and the blip and your waypoint go to them.
    if (r.searching && now >= r.nextSpot)
    {
      r.nextSpot = now + 2.0;
      if (backup::airSees(r.ped, kSpotRange) && core::chance(0.8f))
      {
        if (!r.spotted)
        {
          r.saidEyesAt = now;
          radio::unit("Air one", core::fmt("Air one, we have the suspect in %s, %s.", radio::district(at).c_str(),
                               game::inVehicle(r.ped) ? "still mobile" : "on foot"));
        }
        r.spotted = true;
        r.searchUntil = now + kSearchTime;
        mark(r, at, r.sight.remote);
        r.lastSeen = at;
        r.nextBlip = now + 6.0;
        airCalledOut(at);
      }
      else if (r.spotted && now - (r.searchUntil - kSearchTime) > 10.0)
      {
        r.spotted = false;
        r.searchFrom = now; // round where they were last seen again, from close in
        radio::unit("Air one", "Air one, we've lost visual. Continuing the search.");
      }
    }

    // (Not while the air unit has them in view: they were called "out of sight" with Air One right above them.)
    if (seenD > kLoseRange && (r.searching || !r.sight.eyes))
    {
      if (r.farSince == 0)
        r.farSince = now;
      else if (now - r.farSince > kLoseTime && !r.searching && g_airSearch)
      {
        // Before giving up on them: the air unit searches.
        if (backup::requestAirSearch())
        {
          r.searching = true;
          r.spotted = false;
          r.searchUntil = now + kSearchTime;
          r.searchFrom = now;
          r.nextSpot = now + 4.0;
          radio::say(core::fmt("All units, suspect out of sight, last seen in %s. Air one, begin a search.",
                               radio::district(r.lastSeen).c_str()));
        }
        else
          r.searching = true, r.searchUntil = now; // no air unit available: they got away
      }
      else if (now - r.farSince > kLoseTime && (!g_airSearch || (r.searching && now >= r.searchUntil)))
      {
        Vector3 heli;
        const bool airUp = r.searching && backup::airPosition(&heli);
        if (r.searching)
        {
          dropRoute();
          dropAirMark(); // (the chase may go on for somebody else: the mark of this one stayed on the map)
        }
        radio::say(core::fmt("All units, suspect lost, last seen in %s.%s Resume normal patrol.",
                             radio::district(r.lastSeen).c_str(), airUp ? " Air one is clear." : ""));
        criminals::escaped(r.ped);
        resolve(r, "Suspect escaped");
        g_lost.push_back({r.ped, now});
        contacts::dropSuspect(r.ped);
        game::ignoreWorld(r.ped, false);
        game::release(r.ped);
        continue;
      }
    }
    else
    {
      r.farSince = 0;
      if (r.searching)
      {
        r.searching = r.spotted = false; // you're back on them, or a unit is
        dropRoute();
      }
    }

    // Climbed back into the car they left (before it was locked behind them): out again and running on foot.
    if (r.onFoot && !r.fighting && game::inVehicle(r.ped) && game::exists(r.abandoned) &&
        game::vehicleOf(r.ped) == r.abandoned)
    {
      // (Not told again while they may still be climbing out: every 1.5 s, that began getting out all over again.)
      if (now - r.bailedAt > 3.5)
      {
        core::log("pursuit %s: %s, told to get out again after %.1f s", game::ref(r.ped).c_str(),
                  r.bailing ? "hasn't got out of the car yet" : "back in the car they left", now - r.bailedAt);
        r.bailedAt = now;
        game::leaveVehicle(r.ped);
        r.nextTask = now + 1.5;
      }
    }
    // Ran and got back into a car (another one): fleeing by car again, not driving off like anyone else.
    else if (r.onFoot && !r.fighting && game::inVehicle(r.ped) && now - r.bailedAt > 5.0)
    {
      r.onFoot = r.bailing = false;
      r.vehicle = game::vehicleOf(r.ped);
      game::keep(r.vehicle);
      r.slowSince = 0;
      r.carSince = now;
      mark(r, at, r.blipFar, true);
      core::notify("The suspect is back in a vehicle!");
      fleeTask(r, now);
    }
    // Out of the car they were told to leave: that's when it's said (it was said while they still sat in it).
    if (r.bailing && !game::inVehicle(r.ped))
    {
      r.bailing = false;
      core::log("pursuit %s: out of the car, %.1f s after they were told to", game::ref(r.ped).c_str(), now - r.bailedAt);
      if (now - g_bailSaidAt > 5.0)
        core::notify("The suspect bailed out of the vehicle and is running on foot!");
      g_bailSaidAt = now;
    }
    // Was in a car and is now out of it: keep running on foot.
    if (!r.onFoot && !game::inVehicle(r.ped))
    {
      r.onFoot = true;
      leaveCar(r);
      r.nextTask = now + 0.5;
      mark(r, at, r.blipFar, true);
    }

    if (!r.onFoot && game::exists(r.vehicle))
    {
      const float sp = game::speed(r.vehicle);
      if (sp < 2.f)
      {
        if (r.slowSince == 0)
          r.slowSince = now;
      }
      else
        r.slowSince = 0;
      // GTA VI reports engine health 0..1 (VISE's notes); older-style 0..1000 is handled too.
      const float eh = game::engineHealth(r.vehicle);
      const bool wrecked = eh <= 1.f ? eh < 0.15f : eh < 150.f;
      // Not "stuck" in the first seconds in a car (pulling away from a standstill): a suspect who had just got into
      // a car was taken for cornered and gave up on the spot.
      const bool stuck = r.slowSince != 0 && now - r.slowSince > 3.0 && now - r.carSince > 8.0;
      if ((wrecked || stuck) && d < 45.f)
      {
        // Cornered: bail out and run, give up, or (armed and hostile) fight.
        const persona::Record rec = persona::of(r.ped);
        const int roll = core::randInt(0, 99);
        if (rec.armed && rec.attitude == 2 && roll < 30)
        {
          r.fighting = true;
          persona::conduct(r.ped).fought = true;
          game::leaveVehicle(r.ped); // the fight once they're out (given at once it took the place of getting out)
          r.onFoot = true;
          leaveCar(r);
          r.nextTask = now + 2.0;
          core::notify("The suspect is getting out to fight!");
          radio::react(r.ped, radio::Line::Fighting);
        }
        else if (roll < 65)
          bailOut(r, now);
        else
        {
          surrender(r);
          continue;
        }
        r.slowSince = 0;
      }
      else if (d >= 45.f && (wrecked || (game::has(0xF09D8C864792D64Eull) &&
                                         !VEHICLE::IS_VEHICLE_DRIVEABLE(r.vehicle, FALSE, FALSE)) ||
                             (r.slowSince != 0 && now - r.slowSince > 6.0 && now - r.carSince > 8.0)))
      {
        // Wrecked, on its rims, or stuck for good, however far from you: out and running.
        bailOut(r, now);
        r.slowSince = 0;
      }
      else if (now >= r.nextTask && d >= 45.f && (stuck || sp < 8.f))
        fleeTask(r, now); // slowed or stopped well ahead of you: the flee is given again
    }

    // Keep a runner running flat out; a new spot only when they reach theirs or stall (not every few seconds:
    // re-routing them that often ran them round in circles).
    if (r.onFoot && !game::inVehicle(r.ped) && !r.abandonedLocked && game::exists(r.abandoned) &&
        std::none_of(g_runners.begin(), g_runners.end(), [&](const Runner& o) {
          return !o.resolved && game::exists(o.ped) && game::inVehicle(o.ped) && game::vehicleOf(o.ped) == r.abandoned;
        }))
    {
      // Out of the car they left (whoever fled in it with them, too): locked behind them. (It was once they were 2.5 m from
      // it, and half of them were back in before that.)
      VEHICLE::SET_VEHICLE_DOORS_LOCKED(r.abandoned, 2);
      r.abandonedLocked = true;
      core::log("pursuit %s: the car they left is locked behind them", game::ref(r.ped).c_str());
    }
    if (r.onFoot && !r.fighting && !game::inVehicle(r.ped))
    {
      if (r.footSince == 0)
        r.footSince = now;
      if (game::speed(r.ped) > 0.5f)
        game::sprint(r.ped, bringin::pace(now - r.footSince));
      const bool arrived = r.hasEscape && game::dist(game::pos(r.ped), r.escapeTo) < 12.f;
      if (game::speed(r.ped) < 1.5f)
      {
        if (r.stallSince == 0)
          r.stallSince = now;
      }
      else
        r.stallSince = 0;
      const bool stalled = r.stallSince != 0 && now - r.stallSince > 1.5;
      // Nowhere left to run: told four times and still in the same place, with you or an officer close by.
      if (stalled && r.stuckTries >= 4 && now >= r.nextTask)
      {
        bool close = d < 30.f;
        for (const Ped& o : backup::officers())
          close = close || game::dist(game::pos(o), at) < 30.f;
        if (close)
        {
          core::log("pursuit %s: cornered on foot (%d tries in the same place): gives up", game::ref(r.ped).c_str(),
                    r.stuckTries);
          surrender(r);
          // Up to the nearest officer, unless you're right there. (Nobody was told to: the suspect stood there with
          // their hands up, the units cleared, and two minutes later they had "left the area".)
          if (d > 12.f || game::inVehicle(self))
            backup::cuffFor(r.ped, 80.f);
          continue;
        }
      }
      if (now >= r.nextTask && (arrived || stalled))
        fleeTask(r, now);
    }

    // Fighting: out of the car first, then at you; given again when they aren't fighting anyone (any more).
    if (r.fighting && now >= r.nextTask && !game::ragdoll(r.ped))
    {
      if (game::inVehicle(r.ped))
      {
        game::leaveVehicle(r.ped);
        r.nextTask = now + 2.5;
      }
      else
      {
        if (!inCombat(r.ped))
          game::fight(r.ped, self);
        r.nextTask = now + 5.0;
      }
    }

    // Close behind them: you can bring them down.
    if (r.onFoot && !r.fighting && !game::inVehicle(r.ped) && !game::inVehicle(self) && d < 12.f)
    {
      arrestscene::standBy();
      if (arrestscene::canTackle(self, r.ped))
      {
        if (r.tackleAt == 0)
          r.tackleAt = now;
        const Ped who = r.ped;
        if (prompt::offer("Tackle them", [who] {
              if (tackle(game::me(), who))
                contacts::arrest(who);
            }))
          continue;
      }
    }
    else
      r.tackleAt = 0;

    // Giving up: caught up with on foot, or held at gunpoint.
    if (r.onFoot && now >= r.nextSurrender)
    {
      r.nextSurrender = now + 1.5;
      // (Not before you've had a moment to tackle them.)
      bool caught = !game::inVehicle(self) && d < 2.6f && (r.tackleAt == 0 || now - r.tackleAt > 2.5);
      // Down on the ground (tased): they give up. The nearest backup officer cuffs them, else you do.
      constexpr uint64_t kIsRagdoll = 0xA7E3A4AAB81B1688ull;
      if (game::has(kIsRagdoll) && (vh::invoke<uint64_t>(kIsRagdoll, r.ped) & 0xFF))
      {
        Ped nearest;
        float nd = 25.f;
        for (const Ped& o : backup::officers())
          if (!game::inVehicle(o) && game::dist(game::pos(o), at) < nd)
            nd = game::dist(game::pos(o), at), nearest = o;
        if (nearest.valid() || d < 25.f)
        {
          core::log("pursuit %s: down (tased): gives up", game::ref(r.ped).c_str());
          r.fighting = false;
          surrender(r);
          if (nearest.valid())
            backup::takeIntoCustody(nearest, r.ped);
          continue;
        }
      }
      // An officer on their heels: they bring the suspect down, or grab them, who mostly gives up there and then.
      bool down = false;
      for (const Ped& o : backup::officers())
      {
        const float od = game::dist(game::pos(o), at);
        if (r.fighting || od > 15.f || game::inVehicle(o))
          continue;
        arrestscene::standBy();
        if (od < 3.f && core::chance(0.75f) && tackle(o, r.ped))
        {
          backup::takeIntoCustody(o, r.ped);
          down = true;
          break;
        }
      }
      if (down)
        continue;
      Ped catcher;
      for (const Ped& o : backup::officers())
        if (!game::inVehicle(o) && game::dist(game::pos(o), at) < 2.4f)
          catcher = o;
      const bool aimed = game::aimedAt() == r.ped && d < 20.f;
      if (catcher.valid() && core::chance(r.fighting ? 0.35f : 0.8f))
      {
        if (r.fighting)
          game::clearTasks(r.ped, true);
        r.fighting = false;
        surrender(r);
        backup::takeIntoCustody(catcher, r.ped);
        continue;
      }
      if ((caught && core::chance(r.fighting ? 0.2f : 0.55f)) || (aimed && core::chance(r.fighting ? 0.1f : 0.3f)))
      {
        if (r.fighting)
          game::clearTasks(r.ped, true);
        r.fighting = false;
        surrender(r);
        continue;
      }
      caught = caught || catcher.valid();
      // An armed, hostile runner who is caught may turn and fight.
      if (caught && !r.fighting && persona::of(r.ped).armed && core::chance(0.15f))
      {
        r.fighting = true;
        persona::conduct(r.ped).fought = true;
        game::fight(r.ped, self);
        r.nextTask = now + 5.0;
        core::notify("The suspect is fighting back!");
        radio::react(r.ped, radio::Line::Fighting);
      }
    }
  }
  // The route: to the nearest one only a unit sees, or was the last to. None while you have one of them in sight.
  const Runner* to = nullptr;
  bool mine = false;
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      mine = mine || r.sight.mine;
      if (r.sight.remote && (!to || game::dist2d(r.lastSeen, here) < game::dist2d(to->lastSeen, here)))
        to = &r;
    }
  const bool wanted = g_routeOn && to && !mine;
  const bool had = g_route.on;
  switch (chaseroute::step(g_route, wanted, wanted ? to->lastSeen.x : 0.f, wanted ? to->lastSeen.y : 0.f, now))
  {
  case chaseroute::Do::Set:
    game::setWaypoint(to->lastSeen);
    if (!had)
      ++g_routes;
    dropAirMark(); // (their own marker says it now)
    break;
  case chaseroute::Do::Clear:
    game::clearWaypoint();
    core::log("pursuit: route off: %s", mine ? "you see them yourself" : "nobody left to follow");
    break;
  case chaseroute::Do::Nothing:
    break;
  }
  finishIfDone();
}

bool routed()
{
  return g_route.on;
}

int routes()
{
  return g_routes;
}

bool airSearchFor(const Ped& runner, Vector3* lastSeen, double* searchingFor)
{
  const Runner* r = find(runner);
  if (!r || r->resolved || !r->searching || r->spotted || r->searchUntil <= core::now())
    return false;
  *lastSeen = r->lastSeen;
  *searchingFor = core::now() - r->searchFrom;
  return true;
}

void end(const char* how)
{
  dropAirMark();
  dropRoute();
  if (!g_active)
    return;
  for (Runner& r : g_runners)
  {
    game::blipRemove(r.blip);
    unlockAbandoned(r);
    const bool held = game::exists(r.ped) && (contacts::inCustody(r.ped) || contacts::isStopped(r.ped));
    if (!r.resolved && !held)
      criminals::escaped(r.ped); // called off: they got away
    // Caught earlier in this chase and booked since: the transport car, the station or the ambulance has them.
    const bool taken = r.resolved && !game::dead(r.ped) && game::claimed(r.ped);
    if (game::exists(r.ped) && !held && !taken)
    {
      // Called off or got away: back to being an ordinary person.
      contacts::dropSuspect(r.ped);
      game::ignoreWorld(r.ped, false);
      game::release(r.ped);
    }
    // (A stopped driver's car is the stop's now, dropCar sees to that; so is one contacts took over.)
    if (r.vehicle != r.abandoned)
      dropCar(r.vehicle);
    if (!r.carGiven)
      dropCar(r.abandoned);
  }
  const int secs = int(core::now() - g_startedAt);
  if (g_lastWord.empty())
    core::notify("Pursuit over (%s) after %d:%02d.", how ? how : "", secs / 60, secs % 60);
  else
    core::notify("%s %s", g_lastWord.c_str(), core::fmt("Pursuit over after %d:%02d.", secs / 60, secs % 60).c_str());
  g_lastWord.clear();
  g_runners.clear();
  g_active = false;
  if (!duty::on())
    game::storyPaused(false);
  // Last: a plugin that hears this and starts or ends a chase then does it to the next one, not to this one again.
  api::emit("lpdfr.pursuit.ended", core::fmt("{\"outcome\":%s}", api::json(how ? how : "").c_str()));
}

bool hidden(const Vehicle& v)
{
  for (const Runner& r : g_runners)
    if (!r.resolved && r.searching && !r.spotted && game::inVehicle(r.ped) && game::vehicleOf(r.ped) == v)
      return true;
  return false;
}

void airCalledOut(Vector3 at)
{
  if (g_route.on)
    return; // their own marker and the route follow them already
  g_airAt = at;
  if (game::blipExists(g_airBlip))
    game::blipMove(g_airBlip, at);
  else
  {
    g_airBlip = game::blipAdd(at, "blip_style_objective_minor", "blip_npc_target");
    game::blipColour(g_airBlip, {"color_red"});
    game::blipScale(g_airBlip, 1.5f);
  }
  const float d = game::dist2d(at, game::pos(game::me()));
  if (d > 200.f)
  {
    game::setWaypoint(at);
    g_airRoute = true;
  }
  else if (g_airRoute)
  {
    game::clearWaypoint();
    g_airRoute = false;
  }
  core::log("pursuit: air unit's call-out marked on the map, %.0f m from you%s", d, d > 200.f ? ", with a route" : "");
}

void clear()
{
  dropAirMark();
  dropRoute();
  for (Runner& r : g_runners)
  {
    game::blipRemove(r.blip);
    unlockAbandoned(r);
    if (game::exists(r.ped))
    {
      game::ignoreWorld(r.ped, false);
      game::release(r.ped);
    }
    if (r.vehicle != r.abandoned)
      dropCar(r.vehicle);
    if (!r.carGiven)
      dropCar(r.abandoned);
  }
  const bool was = g_active;
  g_runners.clear();
  g_lost.clear();
  g_lastWord.clear();
  g_active = false;
  if (was) // (your death or the end of the shift: other mods hear that it's over, as they do with a call)
    api::emit("lpdfr.pursuit.ended", core::fmt("{\"outcome\":%s}", api::json("Cancelled").c_str()));
}

namespace
{
// You're driving: the police menu goes once you've picked something. (On the MDT the page stays.)
void shutMenu()
{
  if (ui::menuUp())
    ui::close();
}

// One press on the wrong row must not let them go: asked first.
void openCallOff()
{
  ui::push({"Call off the pursuit?", [](ui::Items& items) {
              if (!g_active)
                return items.push_back(ui::info("The pursuit is over", [] { return std::string(); }));
              items.push_back(ui::action("Keep chasing", "The pursuit goes on.", [] {
                ui::pop();
                shutMenu();
              }));
              items.push_back(ui::colored(ui::action("Call it off", "Stop chasing. The suspect gets away.",
                                                     [] {
                                                       ui::pop();
                                                       shutMenu();
                                                       end("Called off");
                                                     }),
                                          ui::kRed));
            }});
}
} // namespace

// What you want most comes first: the highlight starts on the first row, and you're driving.
void addRows(ui::Items& items)
{
  if (!g_active)
    return;
  items.push_back(ui::section("Pursuit"));
  using careerrules::Kit;
  if (Vehicle heli; career::unlocked(Kit::Air) && !backup::airUnit(&heli))
  {
    items.push_back(ui::action("Request air support", "A police helicopter finds and follows the suspect from above.",
                               [] {
                                 shutMenu();
                                 radio::call("Can I get air support over this pursuit?",
                                             [] { backup::request(backup::Type::Air); }, true);
                               }));
    items.back().now = ui::worth::kAir;
  }
  tactics::addRows(items);
  if (backup::freeUnits() > 0)
  {
    items.push_back(ui::action(core::fmt("Request pursuit units (%d with you)", backup::count()),
                               "Police cars and officers nearby join the chase.", [] {
                                 shutMenu();
                                 radio::call("I need more units on this pursuit!", [] { requestUnits(); }, true);
                               }));
    items.back().now = ui::worth::kPursuitUnits;
  }
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      const Ped p = r.ped;
      items.push_back(ui::colored(ui::info(
                                      persona::name(p),
                                      [p] {
                                        return core::fmt("%s  %s", game::inVehicle(p) ? "in vehicle" : "on foot",
                                                         core::distance(game::distTo(p)).c_str());
                                      },
                                      g_reason),
                                  ui::kRed));
    }
  items.push_back(ui::link("Call off the pursuit", "Stop chasing. The suspect gets away.", openCallOff));
  career::lockedRows(items, {Kit::Air, Kit::Spikes, Kit::Roadblock, Kit::Pit});
}

bool status(std::string* title, std::string* detail)
{
  if (!g_active)
    return false;
  const Runner* best = nullptr;
  float bestD = 1e9f;
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      const float d = game::distTo(r.ped);
      if (d < bestD)
        bestD = d, best = &r;
    }
  if (!best)
    return false;
  if (best->searching && best->searchUntil > core::now())
  {
    *title = "Air search";
    *detail = core::fmt("%s  \xC2\xB7  %.0f s left", best->spotted ? "Air One has eyes on the suspect" : "Air One is searching",
                        best->searchUntil - core::now());
    return true;
  }
  const bool driving = game::inVehicle(best->ped);
  if (driving)
  {
    const float sp = core::speedValue(game::speed(Entity(game::vehicleOf(best->ped))));
    *title = sp >= 6.f ? core::fmt("Vehicle pursuit  \xC2\xB7  %.0f %s", std::round(sp / 5.f) * 5.f, core::speedUnit())
                         : std::string("Vehicle pursuit");
  }
  else
    *title = "Foot chase";
  // (How many units are with you has its own place on the bar. "Away": they needn't be ahead.)
  *detail = best->sight.mine   ? core::fmt("Suspect in sight, %s away", core::distance(bestD).c_str())
            : best->sight.eyes ? core::fmt("%s has eyes on them, %s away", best->byAir ? "Air One" : "Backup",
                                           core::distance(bestD).c_str())
                               : core::fmt("Suspect out of sight, last seen %s away",
                                           core::distance(game::dist(best->lastSeen, game::pos(game::me()))).c_str());
  return true;
}

std::string hudLine(uint32_t* color)
{
  if (!g_active)
    return std::string();
  const Runner* best = nullptr;
  float bestD = 1e9f;
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      const float d = game::distTo(r.ped);
      if (d < bestD)
        bestD = d, best = &r;
    }
  if (!best)
    return std::string();
  *color = ui::kRed;
  if (best->searching && best->searchUntil > core::now())
    return core::fmt("AIR SEARCH  %s  %s  %.0f s left", best->spotted ? "AIR ONE HAS VISUAL" : "searching",
                     core::distance(bestD).c_str(),
                     best->searchUntil - core::now());
  const bool seen = best->sight.mine || best->sight.eyes;
  const float sp = game::speed(game::inVehicle(best->ped) ? Entity(game::vehicleOf(best->ped)) : Entity(best->ped));
  return core::fmt("PURSUIT  %s  %s  %s  %s  units %d", game::inVehicle(best->ped) ? "vehicle" : "on foot",
                   best->sight.mine ? "IN SIGHT" : seen ? "UNIT HAS EYES" : "LAST SEEN",
                   core::distance(seen ? bestD : game::dist(best->lastSeen, game::pos(game::me()))).c_str(), core::speed(sp).c_str(),
                   backup::count());
}
}
