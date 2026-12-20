// The scene around you while on duty:
//  - Calm bystanders: the game's "shocking events" (sirens, a drawn gun, a crash, a body) make passers-by panic,
//    run and drive off wildly. On duty they're suppressed, so the street stays calm around police work.
//    lpdfr.ini: calm_bystanders = 0 turns it off.
//  - Shots fired: when you fire a gun (not the taser) dispatch is told at once, "shots fired, 10-99", and two
//    Code 3 units are sent. lpdfr.ini: shots_fired_backup = 0 turns it off.
//  - Under fire: anyone in a fight with you or your backup, or who just hurt you, is an attacker. Backup units
//    on scene take them on, and being shot at calls the 10-99 like firing yourself.
//  - Traffic control: from the radio page, stop all traffic within a radius of where you stand (shown on the
//    map); drivers wait until you open the road again or walk well away.
#include "api.h"
#include "police.h"
#include "radio.h"

namespace scene
{
namespace
{
constexpr uint64_t kSuppressShocking = 0xB1B1B1967B66B052ull; // SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME
constexpr uint64_t kRemoveShocking = 0xD546F23B2B85E973ull;   // REMOVE_ALL_SHOCKING_EVENTS
constexpr uint64_t kIsShooting = 0x32F80E5ECB9E97D7ull;       // IS_PED_SHOOTING
constexpr uint64_t kHeldWeapon = 0xA8FED2547BDA3A0Full;       // _GET_PED_CURRENT_HELD_WEAPON
constexpr uint64_t kRadiusBlip = 0x15C345EFBC2ED6F4ull;       // BLIP_ADD_FOR_RADIUS

constexpr uint32_t kUnarmed = 0xA2719263u;
constexpr uint32_t kTasers[] = {0xF591E1D5u, 0x5BCC9B46u};
constexpr double kShotsCooldown = 150.0;

bool g_loaded = false, g_calm = true, g_shotsBackup = true;
double g_nextRemove = 0, g_lastShotsCall = -1e9, g_nextShotCheck = 0;

// Attackers
constexpr uint64_t kInCombatWith = 0x9959D871B7A60E03ull;  // IS_PED_IN_COMBAT(ped, target)
constexpr uint64_t kDamagedBy = 0xEEBC537984918413ull;     // HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY
constexpr double kRememberAttacker = 180.0;
struct Attacker
{
  Ped ped;
  double seen;
};
std::vector<Attacker> g_attackers;
double g_nextAttackScan = 0;
int g_lastHealth = -1;

// Traffic control
bool g_trafficStopped = false;
Vector3 g_trafficAt{};
float g_trafficRadius = 40.f;
int g_radiusBlip = 0;
double g_nextTraffic = 0;
struct Held
{
  Vehicle v;
  Ped driver;
};
std::vector<Held> g_held;

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_calm = ini.geti("calm_bystanders", 1) != 0;
  g_shotsBackup = ini.geti("shots_fired_backup", 1) != 0;
  g_loaded = true;
}

void calmTick(double now)
{
  if (!g_calm)
    return;
  if (game::has(kSuppressShocking))
    vh::invoke<void>(kSuppressShocking);
  if (now >= g_nextRemove && game::has(kRemoveShocking))
  {
    g_nextRemove = now + 1.0;
    vh::invoke<void>(kRemoveShocking, FALSE);
  }
}

void shotsTick(double now)
{
  if (!g_shotsBackup || now - g_lastShotsCall < kShotsCooldown || !game::has(kIsShooting))
    return;
  const Ped me = game::me();
  if (!(vh::invoke<uint64_t>(kIsShooting, me) & 0xFF))
    return;
  const uint32_t w = game::has(kHeldWeapon) ? uint32_t(vh::invoke<uint64_t>(kHeldWeapon, me)) : 0;
  if (w == kUnarmed || std::find(std::begin(kTasers), std::end(kTasers), w) != std::end(kTasers))
    return;
  core::log("shots fired: weapon %08X", w);
  shotsFired();
}
bool yesB(uint64_t v)
{
  return (v & 0xFF) != 0;
}

void attackersTick(double now)
{
  if (now < g_nextAttackScan || !game::has(kInCombatWith))
    return;
  g_nextAttackScan = now + 0.5;
  g_attackers.erase(std::remove_if(g_attackers.begin(), g_attackers.end(),
                                   [now](const Attacker& a) {
                                     return !game::exists(a.ped) || game::dead(a.ped) || contacts::inCustody(a.ped) ||
                                            (contacts::isStopped(a.ped) && !game::armed(a.ped)) ||
                                            now - a.seen > kRememberAttacker;
                                   }),
                    g_attackers.end());
  const Ped me = game::me();
  const int health = ENTITY::GET_ENTITY_HEALTH(me);
  const bool hurt = g_lastHealth >= 0 && health < g_lastHealth;
  g_lastHealth = health;
  const std::vector<Ped> officers = backup::officers();
  bool newOne = false;
  for (const Ped& p : game::nearbyPeds(150.f, 64))
  {
    if (!game::exists(p) || game::dead(p) || p == me || game::isPlayer(p) || !game::isHuman(p) || game::isCop(p) ||
        contacts::inCustody(p) || std::find(officers.begin(), officers.end(), p) != officers.end())
      continue;
    // An attacker: someone firing a gun near you, or someone armed who is fighting you or an officer, or who just
    // hurt you. A person you stopped, or who's in custody, is never one unless they open fire (a driver on a
    // traffic stop was taken for an attacker once, and backup shot him).
    const bool shooting = game::has(kIsShooting) && game::dist(game::pos(p), game::pos(me)) < 60.f &&
                          yesB(vh::invoke<uint64_t>(kIsShooting, p));
    const bool dealtWith = contacts::known(p) && !pursuit::involves(p);
    bool attacking = shooting;
    // Someone you stopped who pulls a gun and fights you: an attacker all the same (the game puts them in combat
    // with you; a calm driver never is).
    if (!attacking && dealtWith && game::armed(p) && !contacts::inCustody(p))
      attacking = yesB(vh::invoke<uint64_t>(kInCombatWith, p, me));
    if (!attacking && !dealtWith && game::armed(p))
    {
      attacking = yesB(vh::invoke<uint64_t>(kInCombatWith, p, me));
      if (!attacking && hurt && game::has(kDamagedBy))
        attacking = yesB(vh::invoke<uint64_t>(kDamagedBy, me, p, TRUE, FALSE));
      for (size_t i = 0; !attacking && i < officers.size(); ++i)
        attacking = yesB(vh::invoke<uint64_t>(kInCombatWith, p, officers[i]));
    }
    if (!attacking)
      continue;
    auto it = std::find_if(g_attackers.begin(), g_attackers.end(), [&](const Attacker& a) { return a.ped == p; });
    if (it != g_attackers.end())
      it->seen = now;
    else
    {
      g_attackers.push_back({p, now});
      newOne = true;
      core::log("under fire: %s is attacking (%.0f m away)", game::ref(p).c_str(), game::dist(game::pos(p), game::pos(me)));
    }
  }
  // Shot at with a gun: the same 10-99 as firing yourself.
  if (newOne && g_shotsBackup && now - g_lastShotsCall >= kShotsCooldown && game::has(kIsShooting))
    for (const Attacker& a : g_attackers)
      if (yesB(vh::invoke<uint64_t>(kIsShooting, a.ped)) || game::armed(a.ped))
      {
        shotsFired();
        break;
      }
}
} // namespace

std::vector<Ped> attackers()
{
  std::vector<Ped> out;
  for (const Attacker& a : g_attackers)
    if (game::exists(a.ped) && !game::dead(a.ped))
      out.push_back(a.ped);
  return out;
}

void shotsFired()
{
  const double now = core::now();
  g_lastShotsCall = now;
  const Ped me = game::me();
  const std::string where = radio::district(game::pos(me));
  core::log("shots fired: 10-99 called");
  api::emit("lpdfr.shots_fired", core::fmt("{\"district\":%s}", api::json(where).c_str()));
  callouts::set1099();
  core::notify("Shots fired! Dispatch is sending Code 3 units to you.");
  radio::say(core::fmt("Shots fired, shots fired! %s, ten ninety nine, officer needs assistance in %s!",
                       radio::callsignSpoken().c_str(), where.c_str()));
  // One unit at a time, seconds apart: building two cars in the same moment is heavy on the game.
  radio::later(3.0, [] {
    if (backup::count() < 6)
      backup::request(backup::Type::Patrol3);
  });
  radio::later(8.0, [] {
    if (backup::count() < 6)
      backup::request(backup::Type::Patrol3);
  });
}

namespace
{
bool ignoredDriver(const Ped& d)
{
  // Also anyone you stopped or are chasing: the stop or the chase owns them, the road hold leaves them alone.
  return !game::exists(d) || game::isPlayer(d) || game::claimed(d) || game::isCop(d) || contacts::known(d) ||
         pursuit::involves(d);
}

void releaseTraffic()
{
  for (const Held& h : g_held)
    if (game::exists(h.v) && game::exists(h.driver) && !game::dead(h.driver) && !ignoredDriver(h.driver))
      game::unhalt(h.driver, h.v);
  g_held.clear();
}

void trafficTick(double now)
{
  if (!g_trafficStopped || now < g_nextTraffic)
    return;
  g_nextTraffic = now + 0.5;
  // Walked or drove 100 m past the edge of the zone: the road opens again.
  if (game::dist2d(game::pos(game::me()), g_trafficAt) > g_trafficRadius + 100.f)
  {
    stopTraffic(false);
    core::notify("Traffic control ended: you left the area. The road is open.");
    radio::say(core::fmt("%s, traffic is moving again, clearing the area.", radio::callsignSpoken().c_str()));
    return;
  }
  const Vehicle mine = game::myVehicle();
  for (const Vehicle& v : game::nearbyVehicles(g_trafficRadius + 60.f, 64))
  {
    if (v == mine || game::dist2d(game::pos(v), g_trafficAt) > g_trafficRadius)
      continue;
    const Ped d = game::driverOf(v);
    const std::vector<Ped> runners = pursuit::runnersAll();
    if (ignoredDriver(d) || std::find(runners.begin(), runners.end(), d) != runners.end())
      continue;
    if (std::any_of(g_held.begin(), g_held.end(), [&](const Held& h) { return h.v == v; }))
      continue;
    game::haltVehicle(v, d);
    g_held.push_back({v, d});
  }
  // Keep them stopped (the halt wears off).
  static double s_nextRefresh = 0;
  if (now >= s_nextRefresh)
  {
    s_nextRefresh = now + 15.0;
    // Drop the ones a stop or a chase has taken over since (their own tasks must not be halted again).
    g_held.erase(std::remove_if(g_held.begin(), g_held.end(), [](const Held& h) { return ignoredDriver(h.driver); }),
                 g_held.end());
    for (const Held& h : g_held)
      if (game::exists(h.v) && game::exists(h.driver) && !game::dead(h.driver))
        game::haltVehicle(h.v, h.driver);
  }
}
} // namespace

void stopTraffic(bool on, float radius)
{
  if (on)
  {
    releaseTraffic();
    g_trafficStopped = true;
    g_trafficAt = game::pos(game::me());
    g_trafficRadius = radius;
    g_nextTraffic = 0;
    game::blipRemove(g_radiusBlip);
    if (game::has(kRadiusBlip))
    {
      g_radiusBlip = vh::invoke<int>(kRadiusBlip, core::joaat("blip_style_objective_minor"), g_trafficAt, radius, FALSE);
      game::blipColour(g_radiusBlip, {"color_red"});
    }
    core::log("traffic control: stopped within %.0f m of %.0f, %.0f", radius, g_trafficAt.x, g_trafficAt.y);
    core::notify("Traffic stopped within %.0f m. Open the road from the radio page.", radius);
    radio::say(core::fmt("%s, traffic is held at my location.", radio::callsignSpoken().c_str()));
    return;
  }
  if (!g_trafficStopped)
    return;
  g_trafficStopped = false;
  releaseTraffic();
  game::blipRemove(g_radiusBlip);
  core::log("traffic control: road open");
}

bool trafficStopped()
{
  return g_trafficStopped;
}

float trafficRadius()
{
  return g_trafficRadius;
}

void tick(double now)
{
  if (!g_loaded)
    loadSettings();
  if (!duty::on())
  {
    if (g_trafficStopped)
      stopTraffic(false);
    return;
  }
  calmTick(now);
  if (now >= g_nextShotCheck)
  {
    g_nextShotCheck = now; // every tick: a single shot is short
    shotsTick(now);
  }
  attackersTick(now);
  trafficTick(now);
}

void clear()
{
  stopTraffic(false);
  g_attackers.clear();
  g_lastHealth = -1;
}

void reload()
{
  g_loaded = false;
}
} // namespace scene
