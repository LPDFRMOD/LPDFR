// Fires and the fire department. A fire call is an ordinary callout (callouts.cpp: kind=fire), which lights it here:
// a real one, started as the game starts them (a petrol bomb's blast). The fire department is called from the scene or
// the police menu: a truck drives in from out of sight, the crew get out, and the fire is put out a bit at a time. On a
// fire call they wait until the road is closed and people are back. It also comes for fires the game starts itself (a
// crash, an explosion). A call's fire never goes out by itself: it is relit wherever it dies, and left alone it spreads.
#include "anim.h"
#include "clearway.h"
#include "fleet.h"
#include "mdt.h"
#include "offroad.h"
#include "police.h"
#include "radio.h"

#include <algorithm>
#include <cmath>

namespace fire
{
namespace
{
constexpr uint64_t kExplosion = 0x6256DACF8290A709ull;  // FIRE::ADD_EXPLOSION
constexpr uint64_t kFireCount = 0x0519E1F7069E8439ull;  // FIRE::GET_NUMBER_OF_FIRES_IN_RANGE
constexpr uint64_t kStopFire = 0x42BDE8F724C70DB8ull;   // FIRE::STOP_FIRE_IN_RANGE
constexpr uint64_t kOnFire = 0x31DA83C1E4283C8Eull;     // FIRE::IS_ENTITY_ON_FIRE
constexpr uint64_t kWaterCannon = 0x2C636492AE6F8691ull; // TASK::TASK_VEHICLE_SHOOT_AT_COORD
constexpr int kMolotov = 2;                             // EXP_TAG_MOLOTOV in this game's numbering
constexpr int kStyle = 0x001040BF;                      // with the traffic, steering round what stands in its lane
constexpr size_t kMaxSpots = 7;                         // how far a fire spreads
constexpr double kPatience = 150.0;                     // the crew wait this long for the road and the onlookers

enum class Truck
{
  None,
  Making,
  Driving,
  Working, // out, at the fire
  Board,
  Leaving
};

// The fire call
bool g_fire = false, g_doused = false;
bool g_ready = true;  // the crew may start (a fire call: road closed, people back)
double g_nextTold = 0;
Vector3 g_spot{};
Vehicle g_burning;
struct Spot
{
  Vector3 at;
  double next; // not lit again before this
};
std::vector<Spot> g_spots; // where it burns; the first is where it started
double g_nextSpread = 0, g_checkAt = 0;
int g_blip = 0;

// The truck
Truck g_stage = Truck::None;
int g_gen = 0;
Vehicle g_truck;
std::vector<Ped> g_crew; // the first drives
int g_truckBlip = 0;
Vector3 g_target{}, g_goal{};
fleet::Drive g_drive;
double g_stageAt = 0, g_nextTask = 0, g_progressAt = 0, g_slowSince = 0;
float g_best = 1e9f;
int g_step = 0, g_moved = 0;
bool g_stand = false; // no fire truck in this game: a stand-in vehicle came

// Down on a knee by the fire: the game's own clips, played as the medics' and the coroner's are. (The scenario they belong
// to, "kneel, inspect ground", never played on the medics: they stood there.)
// ambient@scenarios@kneel@inspect@ground@male_a@average@...
constexpr uint32_t kKneelIn = 0xB925A009u, kKneelBase = 0x6B4DB6F4u;
constexpr anim::Clip kKneelDown{kKneelIn, 0x5055E0ADu};   // enter_front_rf, 5.0 s: they stand about for the first half
constexpr anim::Clip kKneelStay{kKneelBase, 0x44E21C90u}; // base, goes round
int g_kneel = 0;       // 0: they don't, 1: turning to the fire, 2: going down, 3: down
double g_kneelAt = 0;  // when the next of these begins
bool g_kneelAsked = false; // the clips are in memory (or asked for)

int firesAt(Vector3 at, float radius)
{
  return game::has(kFireCount) ? FIRE::GET_NUMBER_OF_FIRES_IN_RANGE(at, radius) : 0;
}

bool onFire(const Entity& e)
{
  return game::has(kOnFire) && game::exists(e) && FIRE::IS_ENTITY_ON_FIRE(e) != FALSE;
}

// Never lit on someone: you a few steps off it, nobody else standing right in it.
bool clearOfPeople(Vector3 at)
{
  if (game::dist(game::pos(game::me()), at) < 4.f)
    return false;
  for (const Ped& p : game::nearbyPeds(200.f, 64))
    if (game::exists(p) && !game::dead(p) && game::dist(game::pos(p), at) < 2.5f)
      return false;
  return true;
}

// Your car, the units' and everyone's here for the job, or a car you're dealing with: the fire doesn't take these.
bool spared(const Vehicle& v)
{
  return v == game::myVehicle() || v == contacts::lastVehicle() || v == g_truck || v == tow::target() ||
         fleet::madeHere(v) || game::claimed(v) || elights::lightBar(v) == 1 || contacts::ownerOf(v).valid();
}

void light(Spot& s, double now, bool loud)
{
  if (!game::has(kExplosion) || now < s.next)
    return;
  if (!clearOfPeople(s.at))
  {
    s.next = now + 0.5; // (not looked for every frame while somebody stands there)
    return;
  }
  s.next = now + 6.0;
  FIRE::ADD_EXPLOSION(s.at, kMolotov, 0.1f, loud ? TRUE : FALSE, FALSE, 0.f);
}

// Left alone it takes hold of what is next to it: a new spot a few metres off, or a parked car beside it.
void spread(double now)
{
  if (now < g_nextSpread || g_spots.empty() || g_spots.size() >= kMaxSpots)
    return;
  g_nextSpread = now + double(core::randFloat(18.f, 30.f));
  if (!core::chance(g_stage == Truck::None ? 0.55f : 0.3f))
    return;
  const Spot from = g_spots[size_t(core::randInt(0, int(g_spots.size()) - 1))];
  Vector3 to{};
  bool car = false;
  const std::vector<Vehicle> cars = game::nearbyVehicles(200.f, 48);
  // Nor does it start right beside one of those.
  auto besideSpared = [&](Vector3 at) {
    return std::any_of(cars.begin(), cars.end(), [&](const Vehicle& v) {
      return game::exists(v) && v != g_burning && game::dist(game::pos(v), at) < 6.f && spared(v);
    });
  };
  for (const Vehicle& v : cars)
    if (game::exists(v) && v != g_burning && !spared(v) && !besideSpared(game::pos(v)) &&
        !game::exists(game::driverOf(v)) && game::speed(v) < 0.2f && game::dist(game::pos(v), from.at) < 7.f &&
        std::none_of(g_spots.begin(), g_spots.end(), [&](const Spot& o) { return game::dist(o.at, game::pos(v)) < 2.f; }) &&
        core::chance(0.5f))
    {
      to = game::pos(v), car = true;
      break;
    }
  if (!car)
  {
    const float a = core::randFloat(0.f, 6.2832f), r = core::randFloat(2.2f, 3.8f);
    to = game::vec(from.at.x + std::cos(a) * r, from.at.y + std::sin(a) * r, from.at.z);
    if (besideSpared(to))
      return;
  }
  g_spots.push_back({to, 0.0});
  light(g_spots.back(), now, true);
  core::log("fire: spread%s, %d spot(s)", car ? " to a parked car" : "", int(g_spots.size()));
  if (game::dist(game::pos(game::me()), to) < 200.f)
    core::notify(car ? "The fire has caught a parked car!" : "The fire is spreading!");
}

// Firefighters in turnout gear (never the ambulance's people): your department's county first where it has its own.
std::vector<std::string> firefighters(bool woman)
{
  std::vector<std::string> codes = {"vd", "lc", "kc", "lx", "mc"};
  const std::string mine = duty::departmentCode();
  const auto it = std::find(codes.begin(), codes.end(), mine);
  if (it != codes.end())
    std::rotate(codes.begin(), it, it + 1);
  std::vector<std::string> out;
  for (const char* sex : {woman ? "f" : "m", woman ? "m" : "f"})
  {
    if (mine == "pg")
      out.push_back(core::fmt("s_%s_x_pg_firefighterstation_00", sex));
    for (const std::string& c : codes)
      out.push_back(core::fmt("s_%s_x_%s_firefighteruniform_00", sex, c.c_str()));
  }
  out.push_back("cs_fire_marshal");
  return out;
}

void endFire()
{
  g_fire = false;
  g_ready = true;
  g_spots.clear();
  g_burning = Vehicle{};
  game::blipRemove(g_blip);
}

void putOut(Vector3 at, float radius)
{
  if (game::has(kStopFire))
    FIRE::STOP_FIRE_IN_RANGE(at, radius);
}

bool kneelReady()
{
  g_kneelAsked = true;
  const bool in = anim::ready(kKneelIn), base = anim::ready(kKneelBase);
  return in && base;
}

// The ones at the fire (the driver stays at the wheel).
std::vector<Ped> atTheFire()
{
  std::vector<Ped> out;
  for (size_t i = 1; i < g_crew.size(); ++i)
    if (game::exists(g_crew[i]) && !game::dead(g_crew[i]) && !game::inVehicle(g_crew[i]))
      out.push_back(g_crew[i]);
  return out;
}

// They stop where they are and turn to the fire; kneelTick takes them down.
void kneel(double now)
{
  constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull; // TASK_ACHIEVE_HEADING
  for (const Ped& p : atTheFire())
  {
    game::clearTasks(p, false);
    const Vector3 a = game::pos(p);
    float to = std::atan2(-(g_target.x - a.x), g_target.y - a.y) * 57.29578f;
    if (game::has(kTurnTo))
      TASK::TASK_ACHIEVE_HEADING(p, game::headingToGame(to < 0.f ? to + 360.f : to), 1200);
  }
  kneelReady();
  g_kneel = 1;
  g_kneelAt = now + 1.2;
}

void kneelTick(double now)
{
  if (g_kneel < 1 || g_kneel > 2 || now < g_kneelAt || !kneelReady())
    return;
  anim::How how;
  int down = 0;
  const std::vector<Ped> crew = atTheFire();
  for (const Ped& p : crew)
    if (g_kneel == 1)
    {
      game::standStill(p, -1);
      how.from = 0.52f, how.in = 0.4f, how.flags = anim::kHoldEnd;
      anim::play(p, kKneelDown, how);
    }
    else
    {
      down += anim::playing(p, kKneelDown) ? 1 : 0;
      how.in = 0.3f, how.flags = anim::kLoop;
      anim::play(p, kKneelStay, how);
    }
  if (g_kneel == 2)
    core::log("fire: %d of %d firefighters down on a knee", down, int(crew.size()));
  ++g_kneel;
  g_kneelAt = now + 2.3;
}

// On their feet again: done, or let go.
void kneelEnd()
{
  if (g_kneel > 0)
    for (const Ped& p : g_crew)
      for (anim::Clip c : {kKneelDown, kKneelStay})
        anim::stop(p, c);
  g_kneel = 0;
}

void putAway()
{
  game::blipRemove(g_truckBlip);
  kneelEnd();
  if (g_kneelAsked)
    for (uint32_t d : {kKneelIn, kKneelBase})
      anim::drop(d);
  g_kneelAsked = false;
  const bool yours = game::exists(g_truck) && (game::myVehicle() == g_truck || contacts::lastVehicle() == g_truck);
  const bool seen = game::exists(g_truck) && game::distTo(g_truck) < 300.f && game::inSight(g_truck);
  for (Ped& p : g_crew)
  {
    game::unclaim(p);
    if (!game::exists(p))
      continue;
    if (!game::dead(p) && !game::inSight(p) && !(game::inVehicle(p) && seen))
      game::removePed(p);
    else
    {
      game::ignoreWorld(p, false);
      if (!game::dead(p) && !game::inVehicle(p))
        game::wander(p);
      game::release(p);
    }
  }
  g_crew.clear();
  if (game::exists(g_truck))
  {
    elights::keep(g_truck, false);
    if (!yours)
      game::siren(g_truck, false); // (let go on its way in, it would wail on)
    if (yours || seen)
      game::release(g_truck);
    else
      game::removeVehicle(g_truck);
  }
  g_truck = Vehicle{};
  g_stage = Truck::None;
}

void make(int gen, Vector3 at, float heading)
{
  core::Ini ini;
  ini.load(core::iniPath());
  std::vector<std::string> names = {"firetruk2", "firetruk", "pumper", "firetruck"}; // firetruk2: the Pumper
  if (const std::string own = ini.get("fire_truck_model"); !own.empty())
    names.insert(names.begin(), own);
  Vehicle v;
  bool stand = false;
  // The fire truck under whichever name this game has it; else an ambulance stands in.
  names.push_back("ambulance");
  for (const std::string& n : names)
  {
    const uint64_t key = game::modelKey(n.c_str());
    if (game::loadModel(key, 1500) && game::createVehicle(key, at, heading, &v) && game::exists(v))
    {
      stand = n == "ambulance";
      core::log("fire: truck made (%s)", n.c_str());
      fleet::keepRolling(v);
      game::releaseModel(key);
      break;
    }
    game::releaseModel(key);
  }
  std::vector<Ped> crew;
  if (game::exists(v))
  {
    game::keep(v);
    for (int i = 0; i < 3; ++i)
    {
      Ped p = fleet::spawnPed(firefighters(i > 0 && core::chance(0.3f)), game::offset(v, -2.5f, float(i), 0.f), heading);
      if (!game::exists(p))
        continue;
      game::keep(p);
      game::claim(p);
      game::ignoreWorld(p, true);
      game::seatIn(p, v, int(crew.size()) - 1);
      crew.push_back(p);
    }
  }
  if (gen != g_gen || crew.empty())
  {
    for (Ped& p : crew)
    {
      game::unclaim(p);
      if (game::exists(p))
        game::removePed(p);
    }
    if (game::exists(v))
      game::removeVehicle(v);
    if (gen != g_gen)
      return;
    core::log("fire: the truck or its crew couldn't be made");
    core::notify("Dispatch: the fire department can't come right now.");
    g_stage = Truck::None;
    return;
  }
  const double now = core::now();
  g_truck = v;
  g_crew = crew;
  g_stand = stand;
  game::engine(g_truck, true);
  game::siren(g_truck, true);
  elights::keep(g_truck, true);
  g_truckBlip = game::blipAdd(game::pos(v), "blip_style_friendly", "blip_car");
  game::blipColour(g_truckBlip, {"color_red"});
  g_best = 1e9f;
  g_progressAt = now;
  g_stageAt = g_nextTask = now;
  g_moved = g_step = 0;
  g_drive.reset();
  g_stage = Truck::Driving;
  if (stand)
    core::notify("Dispatch: no fire truck available, a fire rescue unit is on the way.");
}

void call()
{
  const double now = core::now();
  if (g_stage == Truck::Board || g_stage == Truck::Leaving)
    putAway(); // done with the last one: a truck for this one
  if (g_stage != Truck::None)
    return core::notify("The fire department is already on it.");
  // What it comes for: the fire call, else a car that is burning near you, else fire around where you stand.
  const Vector3 me = game::pos(game::me());
  bool found = g_fire;
  Vector3 at = g_spot;
  if (!found)
    for (const Vehicle& v : game::nearbyVehicles(90.f, 40))
      if (onFire(v))
      {
        at = game::pos(v), found = true;
        break;
      }
  if (!found && firesAt(me, 45.f) > 0)
    at = me, found = true;
  if (!found)
    return core::notify("Dispatch: no fire near you to send them to.");
  Vector3 from{};
  float h = 0.f;
  if (!fleet::awaySpot(at, 110.f, 200.f, 80.f, &from, &h))
    return core::notify("Dispatch: the fire department can't get out to you just now. Try again shortly.");
  g_target = g_goal = at;
  Vector3 kerb{};
  if (fleet::curbNear(at, &kerb))
    g_goal = kerb;
  g_stage = Truck::Making;
  g_stageAt = now;
  const int gen = g_gen;
  fleet::inBackground([gen, from, h] {
    if (gen == g_gen)
      make(gen, from, h);
  });
  radio::say(core::fmt("Copy %s, fire department is responding to %s.", radio::callsignSpoken().c_str(),
                       radio::district(at).c_str()));
  core::notify("Fire department responding.");
}

void leave(double now)
{
  game::siren(g_truck, false);
  elights::keep(g_truck, false);
  game::unhalt(g_crew.front(), g_truck);
  offroad::seeOff("fire truck", g_crew.front(), g_truck, 14.f, kStyle);
  PED::SET_PED_KEEP_TASK(g_crew.front(), TRUE);
  g_stage = Truck::Leaving;
  g_stageAt = g_slowSince = g_nextTask = now;
}

void truckTick(double now)
{
  if (g_stage == Truck::None || g_stage == Truck::Making)
    return;
  const bool lost = !game::exists(g_truck) || g_crew.empty() || !game::exists(g_crew.front()) || game::dead(g_crew.front()) ||
                    game::myVehicle() == g_truck;
  if (lost)
  {
    if (g_stage != Truck::Leaving)
      core::notify("The fire crew can't go on.");
    putAway();
    return;
  }
  game::blipMove(g_truckBlip, game::pos(g_truck));
  const Ped driver = g_crew.front();
  const double in = now - g_stageAt;
  switch (g_stage)
  {
  case Truck::Driving:
  {
    const float d = game::dist2d(game::pos(g_truck), g_goal);
    if (d < g_best - 8.f)
      g_best = d, g_progressAt = now;
    if (d < 300.f)
      clearway::routeFor(clearway::kUnits, game::pos(g_truck), g_goal, true, false);
    const bool stuck = now - g_progressAt > 20.0;
    if (d < 16.f || (d < 35.f && game::stopped(g_truck) && now - g_progressAt > 3.0) ||
        (stuck && d < 70.f && (g_moved > 0 || !game::inSight(g_truck))) || (in > 150.0 && d < 120.f))
    {
      game::haltVehicle(g_truck, driver);
      game::siren(g_truck, false); // lights stay on at the scene
      for (size_t i = 1; i < g_crew.size(); ++i)
        game::leaveVehicle(g_crew[i]);
      g_stage = Truck::Working;
      g_stageAt = now;
      g_nextTask = now + 2.5;
      g_step = 0;
      radio::unit("Fire unit", "Fire unit on scene.");
    }
    else if (in > 300.0)
    {
      core::notify("The fire truck can't get through.");
      putAway();
    }
    else if (stuck && !game::inSight(g_truck))
    {
      fleet::bringClose(g_truck, g_goal);
      ++g_moved;
      g_progressAt = now;
      g_best = 1e9f;
      g_drive.reset();
      g_nextTask = now;
    }
    else if (now >= g_nextTask)
    {
      g_drive.steer(driver, g_truck, g_goal, d > 60.f ? 19.f : 9.f, kStyle, 8.f, now);
      g_nextTask = now + 0.5;
    }
    break;
  }
  case Truck::Working:
  {
    kneelTick(now);
    if (now < g_nextTask)
      break;
    if (g_step == 0 && !g_ready && g_fire && in < kPatience && game::dist(g_spot, g_target) < 25.f)
    {
      // Nobody works with cars coming through and people standing about.
      if (now >= g_nextTold)
      {
        g_nextTold = now + 20.0;
        core::notify("Fire crew: \"Close the road and get those people back, then we'll go in.\"");
      }
      g_nextTask = now + 1.0;
      break;
    }
    if (g_step == 0)
    {
      if (!g_ready && g_fire && in >= kPatience)
      {
        core::log("fire: the crew waited %.0f s for the scene to be made safe: they go in", in);
        core::notify("Fire crew: \"We can't wait any longer. We're going in.\"");
      }
      // The truck's water cannon on it (when the truck has one), the crew round the fire a few steps back.
      if (!g_stand && game::has(kWaterCannon))
        TASK::TASK_VEHICLE_SHOOT_AT_COORD(driver, g_target, 20.f);
      for (size_t i = 1; i < g_crew.size(); ++i)
      {
        const float a = std::atan2(game::pos(g_truck).y - g_target.y, game::pos(g_truck).x - g_target.x) + (i == 1 ? -0.7f : 0.7f);
        const Vector3 at = game::vec(g_target.x + std::cos(a) * 5.f, g_target.y + std::sin(a) * 5.f, g_target.z);
        if (!game::moveTo(g_crew[i], at, 2.f))
          game::runTo(g_crew[i], at);
      }
      g_step = 1;
      g_stageAt = now; // (the wait for the road doesn't count as time spent on the fire)
      g_nextTask = now + 7.0;
    }
    else if (g_fire && game::dist(g_spot, g_target) < 25.f && !g_spots.empty())
    {
      // A call's fire: one spot after another, what spread last first.
      const Vector3 at = g_spots.back().at;
      g_spots.pop_back();
      putOut(at, g_spots.empty() ? 6.f : 2.f);
      if (g_step == 1)
        kneel(now);
      ++g_step;
      if (g_spots.empty())
      {
        g_step = 4; // all of it: the last look round
        g_nextTask = now + (g_kneel == 1 ? 6.0 : 3.0); // (a small fire: they are only just going down on a knee)
      }
      else
        g_nextTask = now + 4.0;
    }
    else if (g_step >= 1 && g_step <= 3)
    {
      // Put out a bit at a time.
      static const float kReach[] = {2.f, 5.f, 14.f};
      putOut(g_target, kReach[g_step - 1]);
      if (g_step == 1)
        kneel(now);
      ++g_step;
      g_nextTask = now + 5.0;
    }
    else
    {
      // Still something burning close by (it spread, or a second car): again.
      if (firesAt(g_target, 20.f) > 0 && in < 90.0)
      {
        putOut(g_target, 20.f);
        g_nextTask = now + 4.0;
        break;
      }
      const bool wasCall = g_fire && game::dist(g_spot, g_target) < 25.f;
      if (wasCall)
      {
        g_doused = true;
        endFire();
      }
      radio::unit("Fire unit", "Fire is out. We're clearing.");
      core::notify("The fire is out.");
      kneelEnd();
      for (const Ped& p : g_crew)
        game::clearTasks(p, false);
      for (size_t i = 1; i < g_crew.size(); ++i)
        game::enterVehicle(g_crew[i], g_truck, int(i) - 1, 1.f);
      g_stage = Truck::Board;
      g_stageAt = now;
      g_nextTask = now + 5.0;
    }
    break;
  }
  case Truck::Board:
  {
    bool all = true;
    for (size_t i = 1; i < g_crew.size(); ++i)
      if (game::exists(g_crew[i]) && !game::dead(g_crew[i]) && !game::inVehicle(g_crew[i]))
      {
        all = false;
        if (now >= g_nextTask && !(in > 25.0 && !game::inSight(g_crew[i]) && game::seatIn(g_crew[i], g_truck, int(i) - 1)))
          game::enterVehicle(g_crew[i], g_truck, int(i) - 1, 1.f);
      }
    if (now >= g_nextTask)
      g_nextTask = now + 6.0;
    if (all || in > 45.0)
      leave(now);
    break;
  }
  case Truck::Leaving:
  {
    const float off = game::distTo(g_truck);
    if (game::speed(g_truck) >= 1.f || offroad::leaving(g_truck))
      g_slowSince = now;
    if (now - g_slowSince > 12.0 && now >= g_nextTask)
    {
      g_nextTask = now + 10.0;
      game::unhalt(driver, g_truck);
      game::driveWander(driver, g_truck, 14.f, 0x4018023F);
    }
    if ((off > 140.f && !game::inSight(g_truck)) || off > 350.f || in > 120.0)
      putAway();
    break;
  }
  case Truck::None:
  case Truck::Making:
    break;
  }
}
} // namespace

void tick(double now)
{
  if (!duty::on())
    return;
  truckTick(now);
  if (!g_fire)
    return;
  if (g_checkAt != 0 && now >= g_checkAt)
  {
    g_checkAt = 0;
    core::log("fire: %d flame(s) at the spot after lighting", firesAt(g_spot, 8.f));
  }
  if (game::dist(game::pos(game::me()), g_spot) > 350.f)
    return; // too far off for the game to have it: it takes up again when you come back
  const bool working = g_stage == Truck::Working && g_step > 0;
  // Nothing but the fire department puts it out: wherever it has died down it is lit again.
  for (size_t i = 0; i < g_spots.size(); ++i)
  {
    Spot& s = g_spots[i];
    if (now >= s.next && firesAt(s.at, 2.5f) == 0 && !(i == 0 && game::exists(g_burning) && onFire(g_burning)))
      light(s, now, false);
  }
  if (!working)
    spread(now);
}

void ignite(Vector3 at, const Vehicle& car)
{
  if (g_fire)
    extinguish();
  g_fire = true;
  g_doused = false;
  g_ready = false;
  g_nextTold = 0;
  g_spot = at;
  g_burning = car;
  const double now = core::now();
  g_spots = {{at, 0.0}};
  g_nextSpread = now + 30.0;
  g_checkAt = now + 3.0;
  light(g_spots.front(), now, true);
  game::blipRemove(g_blip);
  g_blip = game::blipAdd(g_spot, "blip_style_objective_minor", nullptr);
  game::blipColour(g_blip, {"color_red"});
  core::log("fire: lit at %.0f, %.0f", g_spot.x, g_spot.y);
}

void extinguish()
{
  if (g_fire)
  {
    for (const Spot& s : g_spots)
      putOut(s.at, 4.f);
    putOut(g_spot, 14.f);
    endFire();
  }
  g_ready = true;
  g_doused = false;
}

bool burning()
{
  return g_fire;
}

bool doused()
{
  return g_doused;
}

bool sent()
{
  return g_stage == Truck::Making || g_stage == Truck::Driving || g_stage == Truck::Working;
}

void ready(bool yes)
{
  g_ready = yes;
}

void request()
{
  radio::call("I need the fire department at my location.", [] { call(); });
}

// Something is burning that they could come for: the fire call's, a car near you or the ground around you. Looked at twice
// a second while the menu is open.
bool wanted()
{
  static double s_next = 0;
  static bool s_yes = false;
  const double now = core::now();
  if (now < s_next && s_next - now < 1.0)
    return s_yes || g_fire;
  s_next = now + 0.5;
  s_yes = firesAt(game::pos(game::me()), 45.f) > 0;
  for (const Vehicle& v : game::nearbyVehicles(90.f, 40))
    s_yes = s_yes || onFire(v);
  return s_yes || g_fire;
}

void addRows(ui::Items& items)
{
  if (sent() || !wanted())
    return;
  items.push_back(ui::section("Fire"));
  items.push_back(ui::action("Request the fire department", "A fire truck comes to the fire call, or to a fire near you.", [] {
    if (!mdt::up())
      ui::close();
    request();
  }));
}

std::string hudLine()
{
  if (g_stage == Truck::Driving && game::exists(g_truck))
    return "Fire department en route  " + core::distance(game::distTo(g_truck));
  if (g_stage == Truck::Working)
    return "Fire crew on scene";
  return std::string();
}

void clear()
{
  ++g_gen;
  extinguish();
  putAway();
}
} // namespace fire
