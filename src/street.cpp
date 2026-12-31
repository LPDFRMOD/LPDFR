// The street reacting to you:
//  - Traffic with some sense: a driver you pull over steers round things and eases off behind whatever is ahead of
//    them, and passing traffic slows and goes round a stop or your parked cruiser.
//  - Police presence: speeders lift off when they see your car; two on a corner dealing break up as you roll in.
//  - Rolling backup: now and then another car slows by your traffic stop. Thumbs up and they carry on.
//  - Flag-downs: somebody waves you over, comes to your window, or flashes their headlights behind you.
//  - Accidents that really happen, the 911 calls from people who saw it, and dispatch passing it on.
// lpdfr.ini: smart_traffic, police_presence, flagdowns, accidents (1/0), rolling_backup_chance (30, percent),
// flagdown_minutes (6), accident_minutes (12).
#include "police.h"
#include "fleet.h"
#include "phone.h"
#include "radio.h"

namespace street
{
namespace
{
constexpr uint64_t kDriveStyle = 0x827750982531E41Cull; // SET_DRIVE_TASK_DRIVING_STYLE
constexpr uint64_t kAbility = 0xFBD03A3C4E6A0057ull;    // SET_DRIVER_ABILITY
constexpr uint64_t kFullBeam = 0x9408EC238C9C66B2ull;   // SET_VEHICLE_FULLBEAM

bool g_loaded = false, g_traffic = true, g_presence = true, g_flags = true, g_crashes = true;
int g_backupChance = 30;
float g_flagMinutes = 6.f, g_crashMinutes = 12.f;
int g_gen = 0;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_traffic = ini.geti("smart_traffic", 1) != 0;
  g_presence = ini.geti("police_presence", 1) != 0;
  g_flags = ini.geti("flagdowns", 1) != 0;
  g_crashes = ini.geti("accidents", 1) != 0;
  g_backupChance = std::max(0, std::min(100, ini.geti("rolling_backup_chance", 30)));
  g_flagMinutes = std::max(1.f, ini.getf("flagdown_minutes", 6.f));
  g_crashMinutes = std::max(1.f, ini.getf("accident_minutes", 12.f));
}

bool ordinary(const Ped& p)
{
  return game::exists(p) && !game::dead(p) && game::isHuman(p) && !game::isPlayer(p) && !game::isCop(p) &&
         !game::storyPed(p) && !game::claimed(p) && !contacts::known(p) && !pursuit::involves(p) && !pursuit::lost(p);
}

// An ordinary driver in an ordinary car.
bool ambientCar(const Vehicle& v, Ped* driver)
{
  if (!game::exists(v) || v == game::myVehicle() || fleet::madeHere(v) || game::claimed(v) || elights::lightBar(v) == 1)
    return false;
  const Ped d = game::driverOf(v);
  if (!ordinary(d))
    return false;
  *driver = d;
  return true;
}

// Where `p` lies as car `v` sees it: metres ahead and to the right.
void seenFrom(const Vehicle& v, Vector3 p, float* along, float* across)
{
  const Vector3 at = game::pos(v), f = game::offset(v, 0.f, 1.f, 0.f), r = game::offset(v, 1.f, 0.f, 0.f);
  const float dx = p.x - at.x, dy = p.y - at.y;
  *along = dx * (f.x - at.x) + dy * (f.y - at.y);
  *across = dx * (r.x - at.x) + dy * (r.y - at.y);
}

bool busy()
{
  std::string title, where;
  float d = 0.f;
  bool code3 = false;
  return pursuit::active() || contacts::stoppedCount() > 0 || contacts::custodyCount() > 0 || dispatch::engaged() ||
         callouts::status(&title, &d, &where, &code3) >= 2;
}

// ---- Traffic with some sense ----
struct Eased
{
  Ped driver;
  float was = 14.f;
  double until = 0;
};
std::vector<Eased> g_eased;

void ease(const Ped& driver, const Vehicle& v, float speed, double until)
{
  for (Eased& e : g_eased)
    if (e.driver == driver)
    {
      e.until = until;
      game::cruiseSpeed(driver, speed);
      return;
    }
  if (g_eased.size() >= 24)
    return;
  g_eased.push_back({driver, std::max(13.f, game::speed(v)), until});
  if (game::has(kAbility))
    PED::SET_DRIVER_ABILITY(driver, 1.f);
  if (game::has(kDriveStyle))
    TASK::SET_DRIVE_TASK_DRIVING_STYLE(driver, Hash(game::drive::kNormal | 0x3C)); // stop for cars, and steer round
  game::cruiseSpeed(driver, speed);
}

void unease(double now)
{
  for (size_t i = 0; i < g_eased.size();)
  {
    const Eased e = g_eased[i];
    if (now < e.until)
    {
      ++i;
      continue;
    }
    if (game::exists(e.driver) && ordinary(e.driver) && game::inVehicle(e.driver))
      game::cruiseSpeed(e.driver, e.was);
    g_eased.erase(g_eased.begin() + long(i));
  }
}

// Speeders who see your police car, and everyone coming up on a stop or your parked cruiser.
void calmTraffic(double now)
{
  const Vehicle mine = game::myVehicle();
  const bool cruiser = game::exists(mine) && lightbar::policeCar(mine) && !duty::lowProfile(); // (one they can tell is)
  Vehicle stopped;
  Ped stoppedDriver;
  bool pulling = false;
  const bool stop = contacts::trafficStop(&stopped, &stoppedDriver, &pulling);
  std::vector<Vehicle> obstacles;
  if (stop && !pulling)
    obstacles.push_back(stopped);
  const Vehicle lit = lightbar::car();
  if (game::exists(lit) && lightbar::stage() >= 1 && game::speed(lit) < 1.f)
    obstacles.push_back(lit);
  const bool presence = g_presence && cruiser && game::inVehicle(game::me()) && !pursuit::active();
  const bool yield = g_traffic && !obstacles.empty() && !pursuit::active();
  if (!presence && !yield)
    return;
  const Vector3 here = game::pos(game::me());
  for (const Vehicle& v : game::nearbyVehicles(55.f, 32))
  {
    Ped driver;
    if (!ambientCar(v, &driver))
      continue;
    const float speed = game::speed(v);
    if (yield)
    {
      bool coming = false;
      for (const Vehicle& o : obstacles)
      {
        if (!game::exists(o) || o == v)
          continue;
        float along = 0, across = 0;
        seenFrom(v, game::pos(o), &along, &across);
        coming = coming || (along > 0.f && along < 12.f + speed * 2.f && std::fabs(across) < 5.f);
      }
      if (coming)
      {
        ease(driver, v, 4.5f, now + 3.0);
        continue;
      }
    }
    if (presence && speed > 17.f && game::dist2d(game::pos(v), here) < 45.f)
      ease(driver, v, 11.f, now + 7.0);
  }
}

// The one you're pulling over: eases off behind whatever is in the way instead of driving into it.
Ped g_careful;
float g_carefulSpeed = -1.f;

void carefulPullOver()
{
  Vehicle car;
  Ped driver;
  bool pulling = false;
  if (!g_traffic || !contacts::trafficStop(&car, &driver, &pulling) || !pulling)
  {
    g_careful = Ped{};
    g_carefulSpeed = -1.f;
    return;
  }
  if (!(driver == g_careful))
  {
    g_careful = driver;
    g_carefulSpeed = -1.f;
    if (game::has(kAbility))
      PED::SET_DRIVER_ABILITY(driver, 1.f);
  }
  const float speed = game::speed(car);
  float gap = 1e9f;
  for (const Vehicle& o : game::nearbyVehicles(70.f, 32))
  {
    if (o == car || !game::exists(o))
      continue;
    float along = 0, across = 0;
    seenFrom(car, game::pos(o), &along, &across);
    if (along > 0.f && std::fabs(across) < 2.3f && std::fabs(game::pos(o).z - game::pos(car).z) < 3.f)
      gap = std::min(gap, along - game::halfLength(o, 2.4f) - game::halfLength(car, 2.4f));
  }
  const float want = gap < 3.f ? 0.f : gap < 6.f + speed ? 2.5f : 5.f;
  if (want != g_carefulSpeed && (g_carefulSpeed >= 0.f || want < 5.f))
  {
    g_carefulSpeed = want;
    game::cruiseSpeed(driver, want);
  }
}

// ---- A corner deal ----
struct Corner
{
  Ped a, b;
  Vector3 at{};
  double since = 0, scattered = 0, next = 0;
} g_corner;
double g_nextCorner = 0;

void dropCorner(bool wander)
{
  for (const Ped& p : {g_corner.a, g_corner.b})
    if (game::exists(p))
    {
      game::unclaim(p);
      if (wander && !contacts::known(p) && !pursuit::involves(p))
      {
        game::ignoreWorld(p, false);
        game::wander(p);
      }
    }
  g_corner = Corner{};
}

void startCorner(double now)
{
  std::vector<Ped> walkers;
  for (const Ped& p : game::nearbyPeds(130.f, 64))
    if (ordinary(p) && !game::inVehicle(p) && game::distTo(p) > 55.f)
      walkers.push_back(p);
  for (size_t i = 0; i < walkers.size(); ++i)
    for (size_t j = i + 1; j < walkers.size(); ++j)
      if (game::dist(game::pos(walkers[i]), game::pos(walkers[j])) < 12.f)
      {
        g_corner = Corner{};
        g_corner.a = walkers[i], g_corner.b = walkers[j];
        g_corner.at = game::pos(walkers[i]);
        g_corner.since = now;
        for (const Ped& p : {g_corner.a, g_corner.b})
        {
          game::claim(p);
          game::ignoreWorld(p, true);
        }
        persona::Override o;
        o.contraband = 1; // one of them is holding
        persona::setOverride(g_corner.a, o);
        game::goTo(g_corner.b, g_corner.a, 1.2f, 1.f);
        return;
      }
}

void tickCorner(double now)
{
  if (!g_presence)
    return;
  if (!g_corner.a.valid())
  {
    if (g_nextCorner == 0)
      g_nextCorner = now + core::randFloat(60.f, 150.f);
    if (now < g_nextCorner || busy())
      return;
    g_nextCorner = now + core::randFloat(150.f, 300.f) * (town::hot(game::pos(game::me())) ? 0.4f : 1.f);
    startCorner(now);
    return;
  }
  const Ped a = g_corner.a, b = g_corner.b;
  if (!game::exists(a) || !game::exists(b) || game::dead(a) || game::dead(b) || contacts::known(a) || contacts::known(b))
    return dropCorner(true); // yours now, or gone: the other one walks on (they used to stand there for good)
  if (game::distTo(a) > 250.f || now - g_corner.since > 420.0 || (g_corner.scattered > 0 && now - g_corner.scattered > 20.0))
    return dropCorner(true);
  if (now < g_corner.next || g_corner.scattered > 0)
    return;
  g_corner.next = now + 1.0;
  const Ped me = game::me();
  const bool inCar = game::inVehicle(me) && lightbar::policeCar(game::vehicleOf(me));
  // (From an undercover car you can watch them from across the street: it's right beside them that they catch on.)
  if (game::distTo(a) < (duty::lowProfile() ? 12.f : inCar ? 45.f : 22.f) && game::clearLos(me, a))
  {
    g_corner.scattered = now;
    const Vector3 here = game::pos(me);
    float side = 1.f;
    for (const Ped& p : {a, b})
    {
      const Vector3 at = game::pos(p);
      const float dx = at.x - here.x, dy = at.y - here.y, d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
      game::clearTasks(p, false);
      game::moveTo(p, game::vec(at.x + dx / d * 40.f - dy / d * 12.f * side, at.y + dy / d * 40.f + dx / d * 12.f * side, at.z),
                   1.2f);
      side = -side;
      game::unclaim(p); // yours to stop, if you want them
    }
    core::notify("Two people on the corner broke it up as you showed up.");
    return;
  }
  if (game::dist(game::pos(a), game::pos(b)) < 2.f) // (turning them would cancel the walk over)
  {
    game::turnToFace(a, b);
    game::turnToFace(b, a);
  }
}

// ---- Rolling backup ----
struct Roller
{
  Vehicle car;
  Ped officer;
  std::string unit;
  int stage = 0; // 0 driving up, 1 asked you, 2 staying with you, 3 leaving
  double since = 0, next = 0, turn = 0;
} g_roller;
Vehicle g_stopSeen;
double g_rollAt = 0;
bool g_rollMaking = false;

void dropRoller()
{
  Ped officer = g_roller.officer;
  if (game::exists(officer))
  {
    game::unclaim(officer);
    game::release(officer);
    if (!game::inSight(officer))
      game::removePed(officer);
  }
  Vehicle car = g_roller.car;
  if (game::exists(car) && car != game::myVehicle())
  {
    const bool seen = game::inSight(car);
    game::release(car);
    if (!seen)
      game::removeVehicle(car);
  }
  g_roller = Roller{};
}

void driveOff(double now)
{
  g_roller.stage = 3;
  g_roller.since = now;
  g_roller.next = 0;
  if (game::inVehicle(g_roller.officer))
  {
    game::unhalt(g_roller.officer, g_roller.car);
    game::driveWander(g_roller.officer, g_roller.car, 14.f, game::drive::kNormal | 0x3C);
  }
  else
    game::enterVehicle(g_roller.officer, g_roller.car, -1, 1.f);
}

void buildRoller(Vector3 at, float heading, int gen)
{
  if (gen != g_gen)
    return;
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  Roller r;
  r.car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), code, sheriff), at, heading, duty::departmentKey(), code);
  if (game::exists(r.car))
  {
    game::keep(r.car);
    fleet::holdUntilBuilt(r.car);
  }
  if (gen == g_gen && game::exists(r.car))
    r.officer = fleet::spawnPed(duty::streetOfficers(code, core::chance(0.3f)), game::vec(at.x, at.y, at.z + 1.f), heading);
  if (gen == g_gen)
    g_rollMaking = false;
  if (gen != g_gen || !game::exists(r.car) || !game::exists(r.officer))
  {
    g_roller = r;
    dropRoller();
    return;
  }
  game::keep(r.officer);
  game::claim(r.officer);
  game::ignoreWorld(r.officer, true);
  game::seatIn(r.officer, r.car, -1);
  r.unit = core::chance(0.5f) ? "2 Adam 7" : "4 David 12";
  r.since = core::now();
  g_roller = r;
}

void tickRoller(double now)
{
  Vehicle stopCar;
  Ped driver;
  bool pulling = false;
  const bool stop = contacts::trafficStop(&stopCar, &driver, &pulling) && !pulling;
  if (g_roller.car.valid())
  {
    const Ped o = g_roller.officer;
    if (!game::exists(o) || game::dead(o) || !game::exists(g_roller.car) || pursuit::active())
      return dropRoller();
    const float d = game::distTo(g_roller.car);
    switch (g_roller.stage)
    {
    case 0:
    {
      if (!stop || now - g_roller.since > 60.0)
        return driveOff(now);
      if (d < 16.f)
      {
        g_roller.stage = 1;
        g_roller.since = now;
        game::cruiseSpeed(o, 1.f);
        radio::unit(g_roller.unit, "You good over there?");
        ui::toast(g_roller.unit + ": you good?", {input::prompt(input::Action::Context) + ": thumbs up"}, 9.0);
        return;
      }
      if (now >= g_roller.next && !fleet::held(g_roller.car))
      {
        g_roller.next = now + 8.0; // (not often: each new drive task makes them brake)
        // Alongside and a bit past, in the next lane over.
        game::driveTo(o, g_roller.car, game::offset(stopCar, -3.5f, 6.f, 0.f), d > 50.f ? 12.f : 7.f,
                      game::drive::kNormal | 0x3C, 3.f);
      }
      return;
    }
    case 1:
      if (prompt::offer("Thumbs up: you're good", [] {
            if (g_roller.stage != 1)
              return;
            radio::unit(g_roller.unit, "Copy. Stay safe.");
            driveOff(core::now());
          }))
        return;
      if (now - g_roller.since > 9.0)
      {
        if (!stop)
          return driveOff(now);
        radio::unit(g_roller.unit, "No thumbs up? I'm sticking around.");
        g_roller.stage = 2;
        g_roller.since = now;
        game::haltVehicle(g_roller.car, o);
        g_roller.next = now + 4.0;
      }
      return;
    case 2:
      if (!stop)
        return driveOff(now);
      if (now >= g_roller.next && game::inVehicle(o) && game::speed(g_roller.car) < 0.5f)
      {
        game::leaveVehicle(o);
        g_roller.next = now + 1e6;
      }
      else if (!game::inVehicle(o) && now >= g_roller.turn)
      {
        g_roller.turn = now + 3.0;
        game::turnToFace(o, stopCar);
      }
      return;
    default:
      if (game::exists(o) && !game::inVehicle(o))
      {
        if (now >= g_roller.next)
        {
          g_roller.next = now + 4.0;
          game::enterVehicle(o, g_roller.car, -1, 1.f);
        }
      }
      else if (now >= g_roller.next && now - g_roller.since > 1.0)
      {
        g_roller.next = now + 1e6;
        game::unhalt(o, g_roller.car);
        game::driveWander(o, g_roller.car, 14.f, game::drive::kNormal | 0x3C);
      }
      if ((now - g_roller.since > 10.0 && !game::inSight(g_roller.car)) || now - g_roller.since > 90.0)
        dropRoller();
      return;
    }
  }
  if (!stop)
  {
    if (!pulling)
      g_stopSeen = Vehicle{};
    g_rollAt = 0;
    return;
  }
  if (!(stopCar == g_stopSeen))
  {
    // Once per stop: will somebody happen by?
    g_stopSeen = stopCar;
    g_rollAt = core::randInt(0, 99) < g_backupChance && backup::count() == 0 ? now + core::randFloat(10.f, 35.f) : 0;
  }
  if (g_rollAt == 0 || now < g_rollAt || g_rollMaking)
    return;
  g_rollAt = 0;
  Vector3 road;
  float heading = 0.f, x = 0, y = 0;
  if (!fleet::roadAt(game::offset(stopCar, 0.f, -90.f, 0.f), &road, &heading) ||
      game::dist2d(road, game::pos(stopCar)) < 45.f || game::screenPos(road, &x, &y))
    return;
  g_rollMaking = true;
  const int gen = g_gen;
  fleet::inBackground([road, heading, gen] { buildRoller(road, heading, gen); });
}

// ---- Flag-downs ----
struct Flag
{
  Ped ped;
  Vehicle car; // theirs, when they flashed you down from behind
  int stage = 0; // 0 none, 1 flashing, 2 walking up, 3 talked
  int blip = 0;
  double since = 0, next = 0;
  int flashes = 0;
} g_flag;
double g_nextFlag = 0;

void endFlag()
{
  game::blipRemove(g_flag.blip);
  const Ped p = g_flag.ped;
  if (g_flag.car.valid() && game::exists(g_flag.car) && game::has(kFullBeam))
    VEHICLE::SET_VEHICLE_FULLBEAM(g_flag.car, FALSE);
  if (game::exists(p))
  {
    game::unclaim(p);
    if (!contacts::known(p) && !pursuit::involves(p))
    {
      game::ignoreWorld(p, false);
      if (g_flag.car.valid() && game::exists(g_flag.car) && game::inVehicle(p))
        game::resumeDriving(p, g_flag.car);
      else if (!game::dead(p) && g_flag.stage >= 2 && game::exists(g_flag.car) && game::enterVehicle(p, g_flag.car, -1, 1.f))
      {
        // Back to the car they got out of, and away (it used to be left in the lane).
        const Vehicle theirs = g_flag.car;
        for (double t : {5.0, 10.0, 15.0})
          radio::later(t, [p, theirs] {
            if (game::exists(p) && game::exists(theirs) && !contacts::known(p) && !pursuit::involves(p) && game::inVehicle(p) &&
                game::vehicleOf(p) == theirs && game::speed(theirs) < 1.f)
              game::resumeDriving(p, theirs);
          });
      }
      else
        game::wander(p);
    }
  }
  g_flag = Flag{};
}

void startFlag(double now)
{
  const Ped me = game::me();
  const bool driving = game::inVehicle(me);
  const Vehicle mine = game::myVehicle();
  if (driving && (!lightbar::policeCar(mine) || duty::lowProfile())) // (nobody waves down a car they can't tell is yours)
    return;
  // Someone behind you, flashing their lights.
  if (driving && game::has(kFullBeam) && core::chance(0.4f))
    for (const Vehicle& v : game::nearbyVehicles(35.f, 16))
    {
      Ped d;
      if (!ambientCar(v, &d) || game::speed(v) < 3.f)
        continue;
      float along = 0, across = 0;
      seenFrom(mine, game::pos(v), &along, &across);
      if (along > -5.f || along < -30.f || std::fabs(across) > 4.f)
        continue;
      g_flag = Flag{};
      g_flag.ped = d, g_flag.car = v, g_flag.stage = 1, g_flag.since = now;
      game::claim(d);
      core::notify("The car behind you is flashing its headlights. Pull up and stop.");
      return;
    }
  if (driving && game::speed(mine) > 14.f)
    return;
  for (const Ped& p : game::nearbyPeds(35.f, 32))
    if (ordinary(p) && !game::inVehicle(p) && game::distTo(p) > 7.f && game::clearLos(me, p))
    {
      g_flag = Flag{};
      g_flag.ped = p, g_flag.stage = 2, g_flag.since = now;
      game::claim(p);
      game::ignoreWorld(p, true);
      game::standStill(p, 40000);
      game::turnToFace(p, me);
      g_flag.blip = game::blipAdd(game::pos(p), "blip_style_friendly", "blip_npc_target");
      radio::pedSay(p, "Officer! Officer, over here!", true);
      core::notify(driving ? "Someone is trying to flag you down. Stop for them." : "Someone is trying to get your attention.");
      return;
    }
}

void report()
{
  std::string line;
  const Ped p = g_flag.ped;
  if (!ambient::report(&line))
    line = "Somebody was trying car doors down the street. I think they've gone now. Just thought you should know.";
  radio::pedSay(p, line, true);
  town::helped(p);
}

void tickFlag(double now)
{
  if (!g_flags)
    return;
  if (g_flag.stage == 0)
  {
    if (g_nextFlag == 0)
      g_nextFlag = now + core::randFloat(90.f, 200.f);
    if (now < g_nextFlag)
      return;
    if (busy() || !callouts::available())
    {
      g_nextFlag = now + 30.0;
      return;
    }
    g_nextFlag = now + double(g_flagMinutes) * 60.0 * core::randFloat(0.6f, 1.5f) *
                           (town::hot(game::pos(game::me())) ? 0.5f : 1.f);
    startFlag(now);
    if (g_flag.stage == 0)
      g_nextFlag = now + 25.0; // nobody suitable: soon again
    return;
  }
  const Ped p = g_flag.ped;
  if (!game::exists(p) || game::dead(p) || contacts::known(p) || pursuit::involves(p) || pursuit::active())
    return endFlag();
  const Ped me = game::me();
  const float d = game::distTo(p);
  if (d > 90.f || now - g_flag.since > (g_flag.stage == 3 ? 12.0 : 40.0))
    return endFlag();
  const bool driving = game::inVehicle(me);
  const bool stopped = !driving || game::speed(game::myVehicle()) < 1.f;
  if (g_flag.stage == 1)
  {
    if (now >= g_flag.next && g_flag.flashes < 10)
    {
      g_flag.next = now + 0.35;
      VEHICLE::SET_VEHICLE_FULLBEAM(g_flag.car, (g_flag.flashes++ % 2) == 0 ? TRUE : FALSE);
    }
    if (stopped && now - g_flag.since > 2.0 && d < 40.f)
    {
      VEHICLE::SET_VEHICLE_FULLBEAM(g_flag.car, FALSE);
      game::haltVehicle(g_flag.car, p);
      game::ignoreWorld(p, true);
      g_flag.stage = 2;
      g_flag.since = now;
      g_flag.next = now + 2.0;
      g_flag.blip = game::blipAdd(game::pos(p), "blip_style_friendly", "blip_npc_target");
    }
    return;
  }
  if (g_flag.stage != 2 || now < g_flag.next)
    return;
  g_flag.next = now + 1.0;
  game::blipMove(g_flag.blip, game::pos(p));
  if (game::inVehicle(p))
  {
    if (game::speed(game::vehicleOf(p)) < 0.6f)
      game::leaveVehicle(p);
    return;
  }
  if (!stopped)
    return;
  // To your window when you're in the car, else up to you.
  const Vector3 to = driving ? game::offset(game::myVehicle(), -1.6f, 0.3f, 0.f) : game::offset(me, 0.f, 1.4f, 0.f);
  if (game::dist2d(game::pos(p), to) > 1.6f)
  {
    game::moveTo(p, to, 2.f);
    return;
  }
  game::clearTasks(p, false);
  game::turnToFace(p, me);
  g_flag.stage = 3;
  g_flag.since = now;
  game::blipRemove(g_flag.blip);
  report();
}

// ---- Accidents, and the calls that follow ----
struct Crash
{
  int stage = 0; // 0 none, 1 about to hit, 2 hit (witnesses phoning), 3 dispatched
  Vehicle a, b;
  Ped da, db;
  std::vector<Ped> callers;
  Vector3 at{};
  int blip = 0;
  double since = 0, stand = 0;
  bool visited = false;
} g_crash;
double g_nextCrash = 0;

void endCrash()
{
  game::blipRemove(g_crash.blip);
  for (const Ped& p : g_crash.callers)
    if (game::exists(p))
    {
      phone::use(p, phone::Use::None);
      game::unclaim(p);
      if (!contacts::known(p))
      {
        game::ignoreWorld(p, false);
        game::wander(p);
      }
    }
  for (const Ped& p : {g_crash.da, g_crash.db})
    if (game::exists(p))
    {
      game::unclaim(p);
      if (!contacts::known(p) && !pursuit::involves(p))
      {
        game::ignoreWorld(p, false);
        game::release(p);
      }
    }
  for (const Vehicle& v : {g_crash.a, g_crash.b})
    if (game::exists(v) && tow::target() != v)
    {
      Vehicle copy = v;
      game::release(copy);
    }
  g_crash = Crash{};
}

// A car on the move with another just ahead of it in the same line, both where you can see them.
void startCrash(double now)
{
  const std::vector<Vehicle> cars = game::nearbyVehicles(90.f, 40);
  for (const Vehicle& a : cars)
  {
    Ped da;
    float x = 0, y = 0;
    if (!ambientCar(a, &da) || game::speed(a) < 5.f || game::distTo(a) < 15.f || !game::screenPos(game::pos(a), &x, &y))
      continue;
    for (const Vehicle& b : cars)
    {
      Ped db;
      if (b == a || !ambientCar(b, &db) || game::speed(b) > 5.f)
        continue;
      float along = 0, across = 0;
      seenFrom(a, game::pos(b), &along, &across);
      if (along < 7.f || along > 28.f || std::fabs(across) > 1.6f || std::fabs(game::pos(a).z - game::pos(b).z) > 1.5f)
        continue;
      // Nobody on foot (you neither) in or beside the way it will take.
      const float reach = along + 4.f;
      auto inTheWay = [&](const Ped& p) {
        float on = 0, off = 0;
        if (!game::exists(p) || game::inVehicle(p))
          return false;
        seenFrom(a, game::pos(p), &on, &off);
        return on > 0.f && on < reach && std::fabs(off) < 4.f;
      };
      const std::vector<Ped> walkers = game::nearbyPeds(120.f, 64);
      if (inTheWay(game::me()) || std::any_of(walkers.begin(), walkers.end(), inTheWay))
        continue;
      g_crash = Crash{};
      g_crash.stage = 1;
      g_crash.a = a, g_crash.b = b, g_crash.da = da, g_crash.db = db;
      g_crash.since = now;
      game::keep(a), game::keep(b);
      game::claim(da), game::claim(db);
      game::ignoreWorld(da, true);
      return;
    }
  }
}

void tickCrash(double now)
{
  if (!g_crashes)
    return;
  if (g_crash.stage == 0)
  {
    if (g_nextCrash == 0)
      g_nextCrash = now + core::randFloat(200.f, 420.f);
    if (now < g_nextCrash)
      return;
    if (busy() || !callouts::available())
    {
      g_nextCrash = now + 30.0;
      return;
    }
    g_nextCrash = now + double(g_crashMinutes) * 60.0 * core::randFloat(0.6f, 1.5f);
    startCrash(now);
    if (g_crash.stage == 0)
      g_nextCrash = now + 8.0; // no two cars lined up: look again shortly
    return;
  }
  if (!game::exists(g_crash.a) || !game::exists(g_crash.b))
    return endCrash();
  if (g_crash.stage == 1)
  {
    // The one behind doesn't brake.
    const float gap = game::dist(game::pos(g_crash.a), game::pos(g_crash.b)) - game::halfLength(g_crash.a, 2.4f) -
                      game::halfLength(g_crash.b, 2.4f);
    if (now - g_crash.since > 3.0)
      return endCrash(); // it got away with it
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_crash.a, 15.f, FALSE);
    if (gap > 0.7f)
      return;
    g_crash.stage = 2;
    g_crash.since = now;
    g_crash.at = game::pos(g_crash.b);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(g_crash.a, game::engineHealth(g_crash.a) * 0.35f); // (0..1 in this game)
    game::haltVehicle(g_crash.a, g_crash.da);
    game::haltVehicle(g_crash.b, g_crash.db);
    for (const Ped& p : game::nearbyPeds(100.f, 48))
      if (g_crash.callers.size() < 3 && ordinary(p) && !game::inVehicle(p) && game::dist(game::pos(p), g_crash.at) < 35.f)
      {
        g_crash.callers.push_back(p);
        game::claim(p);
        game::ignoreWorld(p, true);
        game::turnToFace(p, g_crash.b);
        game::standStill(p, 60000);
        g_crash.stand = now + 50.0;
        phone::use(p, g_crash.callers.size() == 2 ? phone::Use::Film : phone::Use::Call); // (never a scenario: some are gym moves)
      }
    return;
  }
  const float d = game::dist2d(game::pos(game::me()), g_crash.at);
  for (const Ped& p : g_crash.callers)
    if (!game::exists(p) || game::dead(p) || contacts::known(p)) // (you're talking to them)
      phone::use(p, phone::Use::None);
  if (now >= g_crash.stand)
  {
    g_crash.stand = now + 50.0;
    for (const Ped& p : g_crash.callers)
      if (game::exists(p) && !game::dead(p) && !contacts::known(p))
        game::standStill(p, 60000);
  }
  if (g_crash.stage == 2)
  {
    if (now - g_crash.since > 2.5)
      for (const Ped& p : {g_crash.da, g_crash.db})
        if (game::exists(p) && !game::dead(p) && game::inVehicle(p))
          game::leaveVehicle(p);
    if (now - g_crash.since < 7.0)
      return;
    g_crash.stage = 3;
    const std::string where = radio::district(g_crash.at);
    radio::say(core::fmt(g_crash.callers.empty() ? "All units, a crash alarm from a vehicle: two cars in %s."
                                                 : "All units, we're getting 911 calls: two-vehicle collision in %s.",
                         where.c_str()));
    core::notify("911: collision in %s.", where.c_str());
    g_crash.blip = game::blipAdd(g_crash.at, "blip_style_heat_vehicle", "blip_car");
    town::incident(g_crash.at, 1.f);
    return;
  }
  g_crash.visited = g_crash.visited || (d < 15.f && !game::inVehicle(game::me()));
  if ((g_crash.visited && d > 70.f) || d > 350.f || now - g_crash.since > 420.0)
  {
    if (g_crash.visited)
      radio::say(core::fmt("Copy %s, code four on that collision.", radio::callsignSpoken().c_str()));
    return endCrash();
  }
}
} // namespace

// For evidencescene.cpp, whose prompts come first on the same button: these few seconds it's theirs.
bool asking()
{
  return g_roller.car.valid() && g_roller.stage == 1;
}

void tick(double now)
{
  if (!duty::on())
    return;
  load();
  // Every frame: the key press for the rolling backup, and a car being driven into another.
  tickRoller(now);
  if (g_crash.stage == 1)
    tickCrash(now);
  static double s_fast = 0, s_next = 0;
  if (now >= s_fast)
  {
    s_fast = now + 0.2;
    carefulPullOver();
  }
  if (now < s_next)
    return;
  s_next = now + 0.5;
  unease(now);
  calmTraffic(now);
  tickCorner(now);
  tickFlag(now);
  if (g_crash.stage != 1)
    tickCrash(now);
}

void clear()
{
  ++g_gen;
  g_rollMaking = false;
  for (const Eased& e : g_eased)
    if (game::exists(e.driver) && game::inVehicle(e.driver))
      game::cruiseSpeed(e.driver, e.was);
  g_eased.clear();
  g_careful = Ped{};
  g_carefulSpeed = -1.f;
  dropCorner(true);
  if (g_roller.car.valid())
    dropRoller();
  g_stopSeen = Vehicle{};
  g_rollAt = 0;
  if (g_flag.stage != 0)
    endFlag();
  if (g_crash.stage != 0)
    endCrash();
  g_nextCorner = g_nextFlag = g_nextCrash = 0;
}
} // namespace street
