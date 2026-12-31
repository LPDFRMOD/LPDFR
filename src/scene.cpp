// The scene around you while on duty:
//  - Calm bystanders: the game's "shocking events" (sirens, a drawn gun, a crash, a body) make passers-by panic,
//    run and drive off wildly. On duty they're suppressed, so the street stays calm around police work.
//    lpdfr.ini: calm_bystanders = 0 turns it off.
//  - Shots fired: when you fire a gun (not the taser) or are shot at, you're asked "10-99?". Press the Context
//    button and two Code 3 units are sent; ignore it and nothing is. lpdfr.ini: shots_fired_backup = 0: never asked,
//    2: not asked, they're sent at once.
//  - Under fire: anyone in a fight with you or your backup, or who just hurt you, is an attacker. Backup units
//    on scene take them on, and if they run for it a pursuit starts and the officers go after them.
//  - Traffic control: from the police menu, stop all traffic within a radius of where you stand (shown on the
//    map); drivers wait until you open the road again or walk well away.
#include "api.h"
#include "footage.h"
#include "outofit.h"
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

bool g_loaded = false, g_calm = true;
int g_shotsBackup = 1; // 0 nothing, 1 you're asked, 2 sent at once
double g_nextRemove = 0, g_lastShotsCall = -1e9, g_nextShotCheck = 0;
double g_offerUntil = -1e9, g_lastAttackerShot = -1e9;
constexpr double kOfferFor = 12.0; // how long the "10-99?" prompt stays after the last shot
std::vector<Ped> g_watch;          // armed people near you: watched every frame for a shot

// Attackers
constexpr uint64_t kInCombatWith = 0x9959D871B7A60E03ull;  // IS_PED_IN_COMBAT(ped, target)
constexpr uint64_t kDamagedBy = 0xEEBC537984918413ull;     // HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY
constexpr double kRememberAttacker = 180.0;
struct Attacker
{
  Ped ped;
  double seen;
  double lastShot = -1e9; // fired a shot
  int away = 0;           // scans in a row running away from you
  Vector3 lastPos{};
  bool placed = false;    // lastPos is set
};
std::vector<Attacker> g_attackers;
double g_nextAttackScan = 0;
int g_lastHealth = -1;

// Fists
std::vector<Attacker> g_brawlers, g_grabbed; // grabbed: just grabbed (seen: when)
double g_nextBrawl = 0, g_fistsUntil = 0, g_nextFistNote = 0;
int g_brawlHealth = -1, g_fistNotes = 0;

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
  g_shotsBackup = ini.geti("shots_fired_backup", 1);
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

// Shots: you're asked (or it's called at once: shots_fired_backup = 2). The prompt stays a few seconds past the last
// shot; ignored, nothing is sent.
void offerShots(double now)
{
  if (!g_shotsBackup || callouts::in1099() || now - g_lastShotsCall < kShotsCooldown)
    return;
  if (g_shotsBackup == 2)
    return scene::shotsFired();
  if (now >= g_offerUntil)
  {
    core::log("shots fired: asking about a 10-99");
    ui::toast("10-99?", {input::prompt(input::Action::Context) + ": officer needs assistance",
                         "Ignore it to handle this yourself"}, kOfferFor);
  }
  g_offerUntil = now + kOfferFor;
}

void offerTick(double now)
{
  if (now >= g_offerUntil)
    return;
  if (callouts::in1099() || game::dead(game::me()))
  {
    g_offerUntil = -1e9;
    return;
  }
  prompt::offer("10-99? Call for help", [] { scene::shotsFired(); });
}

// An armed person near you is checked every frame: a shot lasts one frame or two, and looking twice a second
// missed most of them.
void gunfireTick(double now)
{
  if (!game::has(kIsShooting))
    return;
  const Ped me = game::me();
  for (const Ped& p : g_watch)
  {
    if (!game::exists(p) || game::dead(p) || contacts::inCustody(p) ||
        !(vh::invoke<uint64_t>(kIsShooting, p) & 0xFF) || game::dist(game::pos(p), game::pos(me)) > 80.f)
      continue;
    auto it = std::find_if(g_attackers.begin(), g_attackers.end(), [&](const Attacker& a) { return a.ped == p; });
    if (it == g_attackers.end())
    {
      g_attackers.push_back({p, now});
      it = g_attackers.end() - 1;
      core::log("under fire: %s opens fire (%.0f m away)", game::ref(p).c_str(), game::dist(game::pos(p), game::pos(me)));
    }
    it->seen = it->lastShot = g_lastAttackerShot = now;
    footage::saw(footagerules::Seen::Fire, p);
    offerShots(now);
  }
}

// Someone who attacked and now runs for it: a pursuit, so the officers with you go after them instead of standing
// there (or shooting them in the back).
void fleeCheck(std::vector<Attacker>& list, const char* reason, double now)
{
  const Ped me = game::me();
  const std::vector<Ped> others = dispatch::hostiles(); // another unit's incident: theirs to chase
  for (Attacker& a : list)
  {
    if (!game::exists(a.ped) || game::dead(a.ped) || contacts::inCustody(a.ped) || contacts::isStopped(a.ped) ||
        pursuit::involves(a.ped) || game::storyPed(a.ped) || std::find(others.begin(), others.end(), a.ped) != others.end())
      continue;
    const Vector3 at = game::pos(a.ped), mine = game::pos(me);
    const bool car = game::inVehicle(a.ped);
    bool leaving = false;
    if (a.placed)
    {
      // Moved since the last look, and away from you (not just further off because you moved).
      const float mx = at.x - a.lastPos.x, my = at.y - a.lastPos.y, ox = at.x - mine.x, oy = at.y - mine.y;
      const float moved = std::sqrt(mx * mx + my * my), off = std::sqrt(ox * ox + oy * oy);
      const bool running = moved > (car ? 4.f : 1.1f) && moved < 40.f && off > 1.f && (mx * ox + my * oy) > 0.6f * moved * off;
      leaving = (running || game::fleeing(a.ped)) && now - a.lastShot > 2.5 && off > 14.f;
    }
    a.lastPos = at;
    a.placed = true;
    a.away = leaving ? a.away + 1 : 0;
    if (a.away < 4)
      continue;
    a.away = 0;
    core::log("under fire: %s is running for it: pursuit", game::ref(a.ped).c_str());
    pursuit::start(a.ped, reason, false);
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
  offerShots(now);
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
                                            // On the ground, and not shooting from there.
                                            (outOfIt(a.ped, now) && now - a.lastShot > 1.5) ||
                                            // Stopped: no longer one a second after they last fired or fought
                                            // (a gun still on them doesn't count: they gave up).
                                            (contacts::isStopped(a.ped) && (!game::armed(a.ped) || now - a.seen > 1.0)) ||
                                            now - a.seen > kRememberAttacker;
                                   }),
                    g_attackers.end());
  const Ped me = game::me();
  const int health = ENTITY::GET_ENTITY_HEALTH(me);
  const bool hurt = g_lastHealth >= 0 && health < g_lastHealth;
  g_lastHealth = health;
  const std::vector<Ped> officers = backup::officers();
  bool newOne = false;
  g_watch.clear();
  for (const Ped& p : game::nearbyPeds(150.f, 64))
  {
    if (!game::exists(p) || game::dead(p) || p == me || game::isPlayer(p) || !game::isHuman(p) || game::isCop(p) ||
        contacts::inCustody(p) || std::find(officers.begin(), officers.end(), p) != officers.end() ||
        (partner::present() && p == partner::ped()))
      continue;
    if (g_watch.size() < 24 && game::armed(p) && game::dist(game::pos(p), game::pos(me)) < 90.f)
      g_watch.push_back(p);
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
    if (!attacking || (!shooting && outOfIt(p, now))) // (the game may still call it a fight while they lie there)
      continue;
    auto it = std::find_if(g_attackers.begin(), g_attackers.end(), [&](const Attacker& a) { return a.ped == p; });
    if (shooting)
      g_lastAttackerShot = now;
    if (it != g_attackers.end())
    {
      it->seen = now;
      if (shooting)
        it->lastShot = now;
    }
    else
    {
      g_attackers.push_back({p, now});
      if (shooting)
        g_attackers.back().lastShot = now;
      newOne = true;
      core::log("under fire: %s is attacking (%.0f m away)", game::ref(p).c_str(), game::dist(game::pos(p), game::pos(me)));
    }
  }
  // Attacked with a gun: asked about a 10-99, like firing yourself.
  if (newOne)
    for (const Attacker& a : g_attackers)
      if (a.lastShot == now || game::armed(a.ped))
      {
        offerShots(now);
        break;
      }
  fleeCheck(g_attackers, "Fled after attacking officers", now);
}

// What the game thinks of your fists, for the log: twice a fight at most, twelve times a session.
void noteFists(const Ped& me, double now)
{
  if (now < g_nextFistNote || g_fistNotes >= 12)
    return;
  g_nextFistNote = now + 4.0;
  ++g_fistNotes;
  std::string on;
  if (game::has(0x376D4AEC811ACEE7ull))
    for (int f : {25, 131, 197, 724})
      if (PED::GET_PED_CONFIG_FLAG(me, f) != FALSE)
        on += core::fmt(" %d", f);
  const uint32_t held = game::has(kHeldWeapon) ? uint32_t(vh::invoke<uint64_t>(kHeldWeapon, me)) : 0;
  const uint32_t bare = game::has(0x12D191DEF700EF66ull) ? uint32_t(WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH(me)) : 0;
  core::log("fists: you: in the hands %08X (bare hands are %08X), brawling style %08X, in melee %d, blocks set [%s ], health %d", held,
            bare, game::has(0xBBA013AE1394A641ull) ? uint32_t(PED::_GET_PED_BRAWLING_STYLE(me)) : 0,
            game::has(0xE152AEA6B1DF64D3ull) && PED::IS_PED_IN_MELEE_COMBAT(me) != FALSE ? 1 : 0, on.c_str(), game::health(me));
}

void brawlTick(double now)
{
  if (now < g_nextBrawl || !game::has(kInCombatWith))
    return;
  g_nextBrawl = now + 0.25;
  g_brawlers.erase(std::remove_if(g_brawlers.begin(), g_brawlers.end(),
                                  [now](const Attacker& a) {
                                    return !game::exists(a.ped) || game::dead(a.ped) || contacts::inCustody(a.ped) ||
                                           game::armed(a.ped) || now - a.seen > 12.0;
                                  }),
                   g_brawlers.end());
  const Ped me = game::me();
  const int health = game::health(me);
  const bool hurt = g_brawlHealth >= 0 && health < g_brawlHealth;
  g_brawlHealth = health;
  std::vector<Ped> ours = backup::officers();
  if (partner::present())
    ours.push_back(partner::ped());
  for (const Ped& o : dispatch::officers())
    ours.push_back(o);
  bool atYou = false;
  for (const Ped& p : game::nearbyPeds(45.f, 40))
  {
    // (With a gun in the hand they're an attacker above. One of LPDFR's own people, a witness say, isn't one; someone
    // you've stopped is as soon as they swing.)
    if (!game::exists(p) || game::dead(p) || p == me || game::isPlayer(p) || !game::isHuman(p) || game::isCop(p) ||
        game::armed(p) || game::inVehicle(p) || contacts::inCustody(p) || std::find(ours.begin(), ours.end(), p) != ours.end() ||
        (game::claimed(p) && !contacts::known(p) && !pursuit::involves(p)))
      continue;
    const float d = game::distTo(p);
    const bool struck = hurt && d < 4.f && game::has(kDamagedBy) && game::damagedBy(me, p);
    const bool you = struck || (d < 25.f && yesB(vh::invoke<uint64_t>(kInCombatWith, p, me)));
    bool us = you;
    for (size_t i = 0; !us && i < ours.size(); ++i)
      us = game::dist(game::pos(p), game::pos(ours[i])) < 12.f && yesB(vh::invoke<uint64_t>(kInCombatWith, p, ours[i]));
    if (!us)
      continue;
    // Just grabbed: the game goes on calling it a fight for a moment. A real blow counts.
    if (!struck && std::any_of(g_grabbed.begin(), g_grabbed.end(), [&](const Attacker& a) { return a.ped == p && now - a.seen < 4.0; }))
      continue;
    if (struck && game::has(0xB23102F044E65382ull))
      ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(me); // seen to: the next scrape isn't put on them again
    atYou = atYou || (you && d < 8.f);
    auto it = std::find_if(g_brawlers.begin(), g_brawlers.end(), [&](const Attacker& a) { return a.ped == p; });
    if (it != g_brawlers.end())
      it->seen = now;
    else
    {
      g_brawlers.push_back({p, now});
      core::log("fists: %s goes for %s, %.0f m from you (%s%s; %d officer(s) and %s partner to help)", game::ref(p).c_str(),
                you ? "you" : "an officer", d, contacts::isStopped(p) ? "you had them stopped" : contacts::known(p) ? "a suspect" : "nobody you know",
                struck ? ", they hit you" : "", int(backup::officers().size()), partner::present() ? "a" : "no");
    }
  }
  const bool melee = game::has(0xE152AEA6B1DF64D3ull) && PED::IS_PED_IN_MELEE_COMBAT(me) != FALSE;
  if (!game::armed(me) && !game::inVehicle(me) && !game::dead(me) && (atYou || melee))
  {
    if (now >= g_fistsUntil)
    {
      // Nothing at all in the hands (a gun just holstered): bare hands are a weapon of their own to the game.
      const uint32_t held = game::has(kHeldWeapon) ? uint32_t(vh::invoke<uint64_t>(kHeldWeapon, me)) : kUnarmed;
      const uint32_t bare = game::has(0x12D191DEF700EF66ull) ? uint32_t(WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH(me)) : 0;
      if (held == 0 && bare != 0)
        WEAPON::SET_CURRENT_PED_WEAPON(me, bare, TRUE, 0, FALSE, FALSE, 0);
    }
    g_fistsUntil = now + 4.0;
    noteFists(me, now);
  }
}
} // namespace

std::vector<Ped> brawlers()
{
  std::vector<Ped> out;
  for (const Attacker& a : g_brawlers)
    if (game::exists(a.ped) && !game::dead(a.ped) && !contacts::inCustody(a.ped))
      out.push_back(a.ped);
  return out;
}

bool brawling(const Ped& p)
{
  return std::any_of(g_brawlers.begin(), g_brawlers.end(), [&](const Attacker& a) { return a.ped == p; });
}

void calmed(const Ped& p)
{
  const double now = core::now();
  g_grabbed.erase(std::remove_if(g_grabbed.begin(), g_grabbed.end(), [&](const Attacker& a) { return a.ped == p || now - a.seen > 10.0; }), g_grabbed.end());
  g_grabbed.push_back({p, now});
  g_brawlers.erase(std::remove_if(g_brawlers.begin(), g_brawlers.end(), [&](const Attacker& a) { return a.ped == p; }), g_brawlers.end());
}

bool fistfight()
{
  return core::now() < g_fistsUntil && !game::armed(game::me());
}

std::vector<Ped> attackers()
{
  std::vector<Ped> out;
  for (const Attacker& a : g_attackers)
    if (game::exists(a.ped) && !game::dead(a.ped))
      out.push_back(a.ped);
  return out;
}

bool offering()
{
  return core::now() < g_offerUntil;
}

bool gunfight()
{
  return core::now() - g_lastAttackerShot < 90.0;
}

bool shootingLately(const Ped& p)
{
  const double now = core::now();
  return std::any_of(g_attackers.begin(), g_attackers.end(),
                     [&](const Attacker& a) { return a.ped == p && now - a.lastShot < 4.0; });
}

void shotsFired()
{
  const double now = core::now();
  g_offerUntil = -1e9;
  g_lastShotsCall = now;
  const Ped me = game::me();
  const std::string where = radio::district(game::pos(me));
  core::log("shots fired: 10-99 called");
  api::emit("lpdfr.shots_fired", core::fmt("{\"district\":%s}", api::json(where).c_str()));
  callouts::set1099();
  const int freeUnits = backup::freeUnits();
  core::notify(freeUnits > 1    ? "Shots fired! Dispatch is sending Code 3 units to you."
               : freeUnits == 1 ? "Shots fired! Dispatch is sending a Code 3 unit to you."
                                : "Shots fired! Dispatch knows; every unit there is has already been sent to you.");
  radio::call("Shots fired, shots fired! Officer needs assistance!", nullptr, true, true);
  radio::say(core::fmt("All units, shots fired! %s is ten ninety nine, officer needs assistance in %s!",
                       radio::callsignSpoken().c_str(), where.c_str()));
  // One unit at a time, seconds apart: building two cars in the same moment is heavy on the game.
  // Not any more once you're off duty, back 10-8 or died in between.
  for (double wait : {3.0, 8.0})
    radio::later(wait, [] {
      if (duty::on() && callouts::in1099() && backup::freeUnits() > 0)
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
    if (game::exists(h.v) && game::exists(h.driver) && !game::dead(h.driver) && !ignoredDriver(h.driver) &&
        game::inVehicle(h.driver) && game::vehicleOf(h.driver) == h.v)
    {
      // Lifting the halt clears their tasks: they're told to drive on, or they'd stay sitting there.
      game::unhalt(h.driver, h.v);
      game::driveWander(h.driver, h.v, 14.f, game::drive::kNormal);
    }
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
    radio::call("traffic's moving again.");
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
    core::notify("Traffic stopped within %s. Open the road from the police menu.", core::distance(radius).c_str());
    radio::call("I'm holding traffic at my location.");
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
  gunfireTick(now);
  brawlTick(now);
  {
    static double s_nextFled = 0;
    if (now >= s_nextFled)
    {
      s_nextFled = now + 0.5;
      fleeCheck(g_brawlers, "Fled after assaulting an officer", now);
    }
  }
  offerTick(now);
  trafficTick(now);
}

void clear()
{
  stopTraffic(false);
  g_attackers.clear();
  g_brawlers.clear();
  g_watch.clear();
  g_offerUntil = g_lastAttackerShot = -1e9;
  g_lastHealth = g_brawlHealth = -1;
  g_fistsUntil = 0;
}

void reload()
{
  g_loaded = false;
}
} // namespace scene
