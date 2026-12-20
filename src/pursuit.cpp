// Pursuits: suspects who run, by car or on foot. Police cars near you can join the chase; a suspect may
// bail out and keep running on foot, give up when cornered, or get away when you lose sight of them.
//
// The chase and flee tasks come from the native names (not checked in game yet), so every task is
// watched: a suspect who doesn't move gets a simpler task, and the log says which one worked.
#include "police.h"
#include "radio.h"
#include "fleet.h"

#include <cmath>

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
  double stallSince = 0;
  // Out of sight too long: an air unit searches before they count as escaped.
  bool searching = false, spotted = false;
  double searchUntil = 0, nextSpot = 0;
};
constexpr double kSearchTime = 90.0;  // the air unit's search: no sighting for this long and they got away
constexpr float kSpotRange = 170.f;   // the helicopter sees the suspect within this

struct Unit
{
  Ped driver;
  Vehicle vehicle;
  int blip = 0;
  double nextTask = 0;
  bool onFoot = false;
};

std::vector<Runner> g_runners;
std::vector<Unit> g_units;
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

constexpr float kVisual = 140.f;    // closer than this you see the suspect: the blip follows them
constexpr float kLoseRange = 480.f; // farther than this for kLoseTime and they got away
constexpr double kLoseTime = 25.0;
constexpr int kMaxUnits = 4;

Runner* find(const Ped& p)
{
  for (Runner& r : g_runners)
    if (r.ped == p)
      return &r;
  return nullptr;
}

bool isUnit(const Ped& p)
{
  for (const Unit& u : g_units)
    if (u.driver == p)
      return true;
  return false;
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
  if (noMove || !(g_runToWorks && pickEscape(r) && game::runTo(r.ped, r.escapeTo)))
  {
    r.hasEscape = false;
    game::flee(r.ped, self);
  }
  game::sprint(r.ped);
  r.stallSince = 0;
  if (r.hasEscape)
    core::log("pursuit %s: on foot, runs for a spot %.0f m off (try %d)", game::ref(r.ped).c_str(),
              game::dist(game::pos(r.ped), r.escapeTo), r.taskTries);
  else
    core::log("pursuit %s: on foot, flees from you (try %d)", game::ref(r.ped).c_str(), r.taskTries);
  r.nextTask = now + 3.0;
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

void surrender(Runner& r)
{
  const Ped p = r.ped;
  core::notify("%s gives up!", persona::name(p).c_str());
  radio::say(core::fmt("Copy %s, suspect stopped. All units, slow it down.", radio::callsignSpoken().c_str()));
  radio::react(p, radio::Line::Surrender);
  if (game::inVehicle(p))
  {
    game::haltVehicle(game::vehicleOf(p), p);
    game::engine(game::vehicleOf(p), false);
  }
  else
    game::clearTasks(p, true);
  contacts::stop(p, false, true);
  if (!game::inVehicle(p))
  {
    game::handsUp(p, game::me(), 20000);
    contacts::hold(p, 20.0);
  }
  resolve(r, "Suspect surrendered");
}

} // namespace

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
  r.bailedAt = now;
  game::leaveVehicle(r.ped);
  r.nextTask = now + 2.0; // the flee task once they are out
  core::notify("The suspect bailed out of the vehicle and is running on foot!");
}

void releaseUnit(Unit& u)
{
  game::blipRemove(u.blip);
  game::unclaim(u.driver);
  if (game::exists(u.driver))
  {
    game::ignoreWorld(u.driver, false);
    game::clearTasks(u.driver, false);
    game::release(u.driver);
  }
  if (game::exists(u.vehicle))
    game::release(u.vehicle);
}

Runner* nearestRunner(Vector3 from)
{
  Runner* best = nullptr;
  float bestD = 1e9f;
  for (Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      const float d = game::dist(game::pos(r.ped), from);
      if (d < bestD)
        bestD = d, best = &r;
    }
  return best;
}

void tickUnits(double now)
{
  for (size_t i = 0; i < g_units.size();)
  {
    Unit& u = g_units[i];
    if (!game::exists(u.driver) || game::dead(u.driver))
    {
      releaseUnit(u);
      g_units.erase(g_units.begin() + long(i));
      continue;
    }
    game::blipMove(u.blip, game::pos(u.driver));
    if (now >= u.nextTask)
    {
      Runner* r = nearestRunner(game::pos(u.driver));
      if (!r)
      {
        ++i;
        continue;
      }
      const float d = game::dist(game::pos(u.driver), game::pos(r->ped));
      if (r->fighting)
        game::fight(u.driver, r->ped);
      else if (game::inVehicle(r->ped) && !game::exists(u.vehicle) && !game::inVehicle(u.driver))
        game::goTo(u.driver, r->ped, 2.0f, 3.f); // an officer on foot runs after the car
      else if (game::inVehicle(r->ped))
      {
        if (!game::inVehicle(u.driver) && game::exists(u.vehicle))
          game::enterVehicle(u.driver, u.vehicle, -1, 2.f);
        else
          game::driveChase(u.driver, game::vehicleOf(u.driver), r->ped);
      }
      else
      {
        // On foot: drive up close, then run the suspect down. Officers don't shoot a runner.
        if (game::inVehicle(u.driver) && d < 30.f)
          game::leaveVehicle(u.driver);
        else if (game::inVehicle(u.driver))
          game::driveTo(u.driver, game::vehicleOf(u.driver), game::pos(r->ped), 25.f, game::drive::kRushed, 10.f);
        else
          game::goTo(u.driver, r->ped, 1.0f, 3.f);
      }
      u.nextTask = now + 4.0;
    }
    ++i;
  }
}

void finishIfDone()
{
  if (!g_active)
    return;
  for (const Runner& r : g_runners)
    if (!r.resolved)
      return;
  const char* how = "Pursuit over";
  for (const Runner& r : g_runners)
    if (r.outcome)
      how = r.outcome;
  end(how);
}
}

void start(const Ped& suspect, const char* reason)
{
  if (!game::exists(suspect) || game::dead(suspect))
    return;
  if (const Runner* old = find(suspect))
  {
    if (!old->resolved)
      return;
    // Ran again after giving up earlier in this pursuit: chase them afresh.
    g_runners.erase(std::remove_if(g_runners.begin(), g_runners.end(),
                                   [&](const Runner& r) {
                                     return r.ped == suspect;
                                   }),
                    g_runners.end());
  }
  const double now = core::now();
  bool fresh = false;
  if (!g_active)
  {
    fresh = true;
    g_active = true;
    g_startedAt = now;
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
  r.lastSeen = game::pos(suspect);
  r.blip = game::blipAdd(r.lastSeen, "blip_style_enemy", r.onFoot ? "blip_npc_target" : "blip_car");
  r.nextSurrender = now + 6.0;
  contacts::addSuspect(suspect);
  g_runners.push_back(r);
  fleeTask(g_runners.back(), now);
  radio::react(suspect, radio::Line::Fleeing);
  core::notify("Pursuit: %s %s! %s opens pursuit options, %s calls for units.", persona::name(suspect).c_str(),
               r.onFoot ? "is running on foot" : "is fleeing in a vehicle",
               input::prompt(input::Action::Menu).c_str(), input::prompt(input::Action::Radio).c_str());
  core::log("pursuit started: %s (%s)", game::ref(suspect).c_str(), g_reason.c_str());
  const Vector3 at = game::pos(suspect);
  radio::say(core::fmt("All units, %s in pursuit of %s %s, heading %s in %s.", radio::callsignSpoken().c_str(),
                       r.onFoot ? "a suspect on foot," : "a vehicle,",
                       radio::describe(suspect, persona::of(suspect).age).c_str(),
                       radio::headingWord(game::heading(r.onFoot ? Entity(suspect) : Entity(r.vehicle))),
                       radio::district(at).c_str()));
  // A new pursuit: Code 3 units are sent at once (after dispatch's broadcast). pursuit_auto_backup = 0 in
  // lpdfr.ini leaves it to you.
  if (fresh)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_airSearch = ini.get("pursuit_air_search", "1") != "0";
    if (ini.get("pursuit_auto_backup", "1") != "0")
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
  const int added = backup::requestPursuit(2);
  if (added == 0)
  {
    core::notify("Dispatch: no units available to join. Keep them in sight!");
    radio::say(core::fmt("%s, no units available in your area. Keep the suspect in sight.", radio::callsignSpoken().c_str()));
    return;
  }
  core::notify(added == 1 ? "Dispatch: %d unit is joining the pursuit, Code 3." : "Dispatch: %d units are joining the pursuit, Code 3.",
               added);
  radio::say(core::fmt("Copy %s, %d unit%s joining the pursuit, code three.", radio::callsignSpoken().c_str(), added,
                       added == 1 ? "" : "s"));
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
  for (Runner& r : g_runners)
  {
    if (r.resolved)
      continue;
    if (!game::exists(r.ped))
    {
      resolve(r, "Suspect escaped");
      g_lost.push_back({r.ped, now});
      continue;
    }
    if (game::dead(r.ped))
    {
      game::noteCasualty(r.ped);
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

    // Blip: exact while you can see them, the last known position (every few seconds) when you can't.
    if (d < kVisual || now >= r.nextBlip)
    {
      game::blipMove(r.blip, at);
      r.lastSeen = at;
      r.nextBlip = now + (d < kVisual ? 0.0 : 6.0);
    }

    // The air unit looking for them: within range of the helicopter they're spotted (not always at once:
    // trees, roofs, tunnels), and the blip and your waypoint go to them.
    if (r.searching && now >= r.nextSpot)
    {
      r.nextSpot = now + 2.0;
      Vector3 heli;
      if (backup::airPosition(&heli) && game::dist2d(heli, at) < kSpotRange && core::chance(0.7f))
      {
        if (!r.spotted)
        {
          core::notify("Air one has eyes on %s. Waypoint set.", persona::name(r.ped).c_str());
          radio::say(core::fmt("Air one, we have the suspect in %s, %s.", radio::district(at).c_str(),
                               game::inVehicle(r.ped) ? "still mobile" : "on foot"));
        }
        r.spotted = true;
        r.searchUntil = now + kSearchTime;
        game::blipMove(r.blip, at);
        r.lastSeen = at;
        r.nextBlip = now + 6.0;
        game::setWaypoint(at);
      }
      else if (r.spotted && now - (r.searchUntil - kSearchTime) > 10.0)
      {
        r.spotted = false;
        radio::say("Air one, we've lost visual. Continuing the search.");
      }
    }

    if (d > kLoseRange)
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
          r.nextSpot = now + 4.0;
          core::notify("Dispatch: %s is out of sight. Air one is searching %s.", persona::name(r.ped).c_str(),
                       radio::district(r.lastSeen).c_str());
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
          game::clearWaypoint();
        core::notify("Dispatch: all units, we lost %s. Suspect escaped.", persona::name(r.ped).c_str());
        radio::say(core::fmt("All units, suspect lost, last seen in %s.%s Resume normal patrol.",
                             radio::district(r.lastSeen).c_str(), airUp ? " Air one is clear." : ""));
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
        r.searching = r.spotted = false; // you're back on them
        game::clearWaypoint();
      }
    }

    // Ran and got back into a car (theirs or another): fleeing by car again, not driving off like anyone else.
    if (r.onFoot && !r.fighting && game::inVehicle(r.ped) && now - r.bailedAt > 5.0)
    {
      r.onFoot = false;
      r.vehicle = game::vehicleOf(r.ped);
      game::keep(r.vehicle);
      r.slowSince = 0;
      r.carSince = now;
      game::blipRemove(r.blip);
      r.blip = game::blipAdd(at, "blip_style_enemy", "blip_car");
      core::notify("The suspect is back in a vehicle!");
      fleeTask(r, now);
    }
    // Was in a car and is now out of it: keep running on foot.
    if (!r.onFoot && !game::inVehicle(r.ped))
    {
      r.onFoot = true;
      r.nextTask = now + 0.5;
      game::blipRemove(r.blip);
      r.blip = game::blipAdd(at, "blip_style_enemy", "blip_npc_target");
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
          game::leaveVehicle(r.ped);
          game::fight(r.ped, self);
          r.onFoot = true;
          r.nextTask = now + 10.0;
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
    if (r.onFoot && !r.fighting && !game::inVehicle(r.ped))
    {
      if (game::speed(r.ped) > 0.5f)
        game::sprint(r.ped);
      const bool arrived = r.hasEscape && game::dist(game::pos(r.ped), r.escapeTo) < 12.f;
      if (game::speed(r.ped) < 1.5f)
      {
        if (r.stallSince == 0)
          r.stallSince = now;
      }
      else
        r.stallSince = 0;
      const bool stalled = r.stallSince != 0 && now - r.stallSince > 1.5;
      if (now >= r.nextTask && (arrived || stalled))
        fleeTask(r, now);
    }

    // Giving up: caught up with on foot, or held at gunpoint.
    if (r.onFoot && now >= r.nextSurrender)
    {
      r.nextSurrender = now + 1.5;
      bool caught = !game::inVehicle(self) && d < 2.6f;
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
      // An officer on their heels: they grab the suspect, who mostly gives up there and then.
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
        core::notify("The suspect is fighting back!");
        radio::react(r.ped, radio::Line::Fighting);
      }
    }
  }
  tickUnits(now);
  finishIfDone();
}

void end(const char* how)
{
  if (!g_active)
    return;
  for (Runner& r : g_runners)
  {
    game::blipRemove(r.blip);
    const bool held = game::exists(r.ped) && (contacts::inCustody(r.ped) || contacts::isStopped(r.ped));
    if (game::exists(r.ped) && !held)
    {
      // Called off or got away: back to being an ordinary person.
      contacts::dropSuspect(r.ped);
      game::ignoreWorld(r.ped, false);
      game::release(r.ped);
    }
    // A stopped driver still sitting in the car: the traffic stop owns the car now.
    const bool stoppedInCar = held && contacts::isStopped(r.ped) && game::inVehicle(r.ped) &&
                              game::vehicleOf(r.ped) == r.vehicle;
    if (game::exists(r.vehicle) && !stoppedInCar)
      game::release(r.vehicle);
  }
  for (Unit& u : g_units)
    releaseUnit(u);
  const int secs = int(core::now() - g_startedAt);
  core::notify("Pursuit over (%s) after %d:%02d. Units released.", how, secs / 60, secs % 60);
  g_runners.clear();
  g_units.clear();
  g_active = false;
  if (!duty::on())
    game::storyPaused(false);
}

void clear()
{
  for (Runner& r : g_runners)
  {
    game::blipRemove(r.blip);
    if (game::exists(r.ped))
    {
      game::ignoreWorld(r.ped, false);
      game::release(r.ped);
    }
    if (game::exists(r.vehicle))
      game::release(r.vehicle);
  }
  for (Unit& u : g_units)
    releaseUnit(u);
  g_runners.clear();
  g_units.clear();
  g_lost.clear();
  g_active = false;
}

void addRows(ui::Items& items)
{
  if (!g_active)
    return;
  items.push_back(ui::section("Pursuit"));
  for (const Runner& r : g_runners)
    if (!r.resolved && game::exists(r.ped))
    {
      const Ped p = r.ped;
      items.push_back(ui::colored(ui::info(
                                      persona::name(p),
                                      [p] {
                                        return core::fmt("%s  %.0f m", game::inVehicle(p) ? "in vehicle" : "on foot",
                                                         game::distTo(p));
                                      },
                                      g_reason),
                                  ui::kRed));
    }
  tactics::addRows(items);
  if (backup::count() < 4)
    items.push_back(ui::action(core::fmt("Request pursuit units (%d with you)", backup::count()),
                               "Police cars and officers nearby join the chase.", [] {
                                 requestUnits();
                               }));
  items.push_back(ui::action("Call off the pursuit", "Stop chasing. The suspect gets away.", [] {
    end("Called off");
  }));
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
  const int units = backup::count();
  const std::string with =
      units > 0 ? core::fmt("  \xC2\xB7  %d unit%s with you", units, units == 1 ? "" : "s") : std::string();
  if (best->searching && best->searchUntil > core::now())
  {
    *title = "Air search";
    *detail = core::fmt("%s  \xC2\xB7  %.0f s left%s", best->spotted ? "Air One has eyes on the suspect" : "Air One is searching",
                        best->searchUntil - core::now(), with.c_str());
    return true;
  }
  const bool driving = game::inVehicle(best->ped);
  if (driving)
  {
    const float kmh = game::speed(Entity(game::vehicleOf(best->ped))) * 3.6f;
    *title = kmh >= 10.f ? core::fmt("Vehicle pursuit  \xC2\xB7  %.0f km/h", std::round(kmh / 5.f) * 5.f)
                         : std::string("Vehicle pursuit");
  }
  else
    *title = "Foot chase";
  *detail = bestD < kVisual ? core::fmt("Suspect in sight, %.0f m ahead%s", bestD, with.c_str())
                            : core::fmt("Suspect out of sight, last seen %.0f m away%s", bestD, with.c_str());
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
    return core::fmt("AIR SEARCH  %s  %.0f m  %.0f s left", best->spotted ? "AIR ONE HAS VISUAL" : "searching", bestD,
                     best->searchUntil - core::now());
  const bool seen = bestD < kVisual;
  const float kmh = game::speed(game::inVehicle(best->ped) ? Entity(game::vehicleOf(best->ped)) : Entity(best->ped)) * 3.6f;
  return core::fmt("PURSUIT  %s  %s  %.0f m  %.0f km/h  units %d", game::inVehicle(best->ped) ? "vehicle" : "on foot",
                   seen ? "IN SIGHT" : "LAST SEEN", bestD, kmh, backup::count());
}
}
