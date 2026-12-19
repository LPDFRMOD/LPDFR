// A partner: an officer of your department who rides with you all shift. In the car they take the passenger
// seat; on foot they stay at your shoulder. On a traffic stop they cover the passenger side of the car you pulled
// over; when someone fights or shoots they take them on; in a foot chase they run the suspect down. Settings
// (Partner) or the radio page brings one; they go home when your shift ends. lpdfr.ini: partner=1.
#include "police.h"
#include "radio.h"
#include "fleet.h"

#include <algorithm>

namespace partner
{
bool enabled = false;

namespace
{
Ped g_p;
int g_blip = 0;
double g_next = 0, g_nextLine = 0;
bool g_wasOnDuty = false, g_toldDown = false;
enum class Doing
{
  Follow,
  Ride,
  Cover,
  Fight,
  Chase
};
Doing g_doing = Doing::Follow;
Ped g_target;
double g_retaskAt = 0;

// Something to say about what they just started doing: once each time it starts (not while it goes on), at most
// one line every 25 seconds, never one of the last few lines again.
Doing g_saidFor = Doing::Follow;
Ped g_saidAbout;
std::vector<const char*> g_lastLines;

void line(Doing about, const Ped& who, const char* const* lines, int n, double now)
{
  if (!game::exists(g_p) || (about == g_saidFor && who == g_saidAbout))
    return; // already said something about this
  g_saidFor = about, g_saidAbout = who;
  if (now < g_nextLine)
    return;
  std::vector<const char*> fresh;
  for (int i = 0; i < n; ++i)
    if (std::find(g_lastLines.begin(), g_lastLines.end(), lines[i]) == g_lastLines.end())
      fresh.push_back(lines[i]);
  if (fresh.empty())
    return;
  const char* l = fresh[size_t(core::randInt(0, int(fresh.size()) - 1))];
  g_lastLines.push_back(l);
  if (g_lastLines.size() > 8)
    g_lastLines.erase(g_lastLines.begin());
  g_nextLine = now + 25.0;
  radio::pedSay(g_p, l, true);
}

Ped nearestThreat(float within)
{
  Ped best;
  float bestD = within;
  std::vector<Ped> all = callouts::hostiles();
  for (const Ped& p : pursuit::fighters())
    all.push_back(p);
  for (const Ped& p : scene::attackers()) // anyone armed attacking you or an officer
    all.push_back(p);
  for (const Ped& p : all)
    if (game::exists(p) && !game::dead(p) && !contacts::inCustody(p))
    {
      const float d = game::dist(game::pos(p), game::pos(g_p));
      if (d < bestD)
        bestD = d, best = p;
    }
  return best;
}

// Someone fighting you or your partner with their fists (or anything but a gun): in combat with either of you,
// or the one who just hurt you, close by. Armed ones are in nearestThreat (scene::attackers).
int g_lastHealth = -1;
Ped brawler(bool hurt)
{
  constexpr uint64_t kInCombatWith = 0x9959D871B7A60E03ull;
  const Ped me = game::me();
  Ped best;
  float bestD = 25.f;
  for (const Ped& p : game::nearbyPeds(25.f, 32))
  {
    if (!game::exists(p) || game::dead(p) || p == me || p == g_p || game::isPlayer(p) || !game::isHuman(p) ||
        game::isCop(p) || contacts::inCustody(p) || (game::claimed(p) && !contacts::known(p) && !pursuit::involves(p)))
      continue;
    if (contacts::isStopped(p))
      continue; // already pinned and stopped: the stop has them
    const float d = game::distTo(p);
    bool fighting = game::has(kInCombatWith) && (PED::IS_PED_IN_COMBAT(p, me) || PED::IS_PED_IN_COMBAT(p, g_p));
    if (!fighting && hurt && d < 5.f)
      fighting = game::damagedBy(me, p);
    if (fighting && d < bestD)
      bestD = d, best = p;
  }
  return best;
}

Ped nearestRunner(float within)
{
  Ped best;
  float bestD = within;
  for (const Ped& p : pursuit::runnersOnFoot())
    if (game::exists(p) && !game::dead(p))
    {
      const float d = game::dist(game::pos(p), game::pos(g_p));
      if (d < bestD)
        bestD = d, best = p;
    }
  return best;
}
} // namespace

bool present()
{
  return game::exists(g_p) && !game::dead(g_p);
}

Ped ped()
{
  return g_p;
}

void bring()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (present())
    return core::notify("Your partner is already with you.");
  if (game::exists(g_p))
    sendHome(); // the last one fell: their body goes
  const std::string code = duty::departmentCode();
  const Ped self = game::me();
  // Made out of sight (behind you or round a corner, 15-30 m off) and walks up, rather than appearing at your side.
  Vector3 at = game::offset(self, 1.6f, -12.f, 0.f);
  for (int k = 0; k < 10; ++k)
  {
    const float side = core::randFloat(-1.f, 1.f) * 14.f, back = -core::randFloat(15.f, 30.f);
    Vector3 spot;
    if (!fleet::footSpot(game::offset(self, side, back, 0.f), &spot))
      continue;
    float sx = 0, sy = 0;
    const bool seen = game::screenPos(game::vec(spot.x, spot.y, spot.z + 1.f), &sx, &sy) && sx > 0.f && sx < 1.f &&
                      sy > 0.f && sy < 1.f;
    if (!seen && game::dist2d(spot, game::pos(self)) > 10.f)
    {
      at = spot;
      break;
    }
  }
  g_p = fleet::spawnPed(duty::streetOfficers(code, core::chance(0.4f)), at, game::heading(self));
  if (!game::exists(g_p))
    return core::notify("No partner available right now.");
  game::keep(g_p);
  game::claim(g_p);
  game::ignoreWorld(g_p, true);
  game::armBasic(g_p);
  game::setAccuracy(g_p, 55);
  g_blip = game::blipAdd(game::pos(g_p), "blip_style_friendly", "blip_npc_target");
  game::blipColour(g_blip, {"color_blue"});
  game::blipScale(g_blip, 0.7f);
  g_doing = Doing::Follow;
  g_toldDown = false;
  persona::identify(g_p);
  core::notify("Your partner tonight: Officer %s.", persona::realName(g_p).c_str());
  core::log("partner: %s joins you", persona::realName(g_p).c_str());
  static const char* const hello[] = {"Ready when you are.", "Let's have a quiet one for once.", "I'll ride shotgun.",
                                      "Coffee's on you this time.", "Try not to crash the car tonight."};
  g_nextLine = 0;
  line(Doing::Ride, Ped{}, hello, 5, core::now());
}

void sendHome()
{
  game::blipRemove(g_blip);
  if (game::exists(g_p))
  {
    game::unclaim(g_p);
    game::removePed(g_p);
  }
  g_p = Ped{};
}

void tick(double now)
{
  const bool on = duty::on();
  if (on && !g_wasOnDuty && enabled && !present())
    bring();
  if (!on && g_wasOnDuty)
    sendHome();
  g_wasOnDuty = on;
  if (!game::exists(g_p))
    return;
  if (game::dead(g_p))
  {
    if (!g_toldDown)
    {
      g_toldDown = true;
      game::blipRemove(g_blip);
      core::notify("Officer down! Your partner has been hit.");
      radio::say(core::fmt("%s, officer down, officer down! Requesting EMS.", radio::callsignSpoken().c_str()));
    }
    return;
  }
  game::blipMove(g_blip, game::pos(g_p));
  if (now < g_next)
    return;
  g_next = now + 0.6;

  const Ped self = game::me();
  const Vehicle mine = game::myVehicle();
  const bool inCar = game::inVehicle(g_p);
  const int health = game::health(self);
  const bool hurt = g_lastHealth >= 0 && health < g_lastHealth;
  g_lastHealth = health;

  // 0. Someone throwing punches at you (or at them): they grab them and put them against the wall. No gun for a
  // fistfight; the one who swung is stopped and charged with assaulting an officer.
  const Ped fists = brawler(hurt);
  if (fists.valid() && !game::armed(fists))
  {
    if (inCar)
    {
      game::leaveVehicle(g_p);
      return;
    }
    if (game::dist(game::pos(g_p), game::pos(fists)) < 1.8f)
    {
      game::clearTasks(fists, true);
      contacts::stop(fists, false);
      game::handsUp(fists, g_p, 15000);
      contacts::hold(fists, 15.0);
      persona::conduct(fists).fought = true;
      // Forget who hurt you last, or the next scrape would be put on them again.
      if (game::has(0xB23102F044E65382ull))
        ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(self);
      core::notify("Your partner grabbed %s and pinned them. Cuff them.", persona::name(fists).c_str());
      static const char* const l[] = {"Got him! Hands behind your back!", "That's assault on an officer, pal.",
                                      "Stay down! Stay down!"};
      g_nextLine = 0;
      line(Doing::Cover, fists, l, 3, now);
      g_doing = Doing::Follow, g_retaskAt = now + 2.0;
      return;
    }
    if (g_doing != Doing::Fight || g_target != fists || now >= g_retaskAt)
    {
      game::goTo(g_p, fists, 0.8f, 3.f);
      game::sprint(g_p);
      g_doing = Doing::Fight, g_target = fists, g_retaskAt = now + 1.5;
      static const char* const l[] = {"Hey! Back off!", "Get off him!", "Police! Hands off!"};
      g_nextLine = 0;
      line(Doing::Fight, fists, l, 3, now);
    }
    return;
  }

  // 1. Someone fighting or shooting near: take them on (out of the car first).
  const Ped threat = nearestThreat(45.f);
  if (threat.valid())
  {
    if (g_doing != Doing::Fight || g_target != threat || now >= g_retaskAt)
    {
      if (inCar)
        game::leaveVehicle(g_p);
      game::fight(g_p, threat);
      g_doing = Doing::Fight, g_target = threat, g_retaskAt = now + 5.0;
      static const char* const l[] = {"Drop it! Drop it now!", "Get on the ground!", "Police! Don't move!",
                                      "I've got this one!", "Stop resisting!"};
      line(Doing::Fight, threat, l, 5, now);
    }
    return;
  }
  // 2. A suspect running on foot: after them; caught, they give up.
  const Ped runner = game::inVehicle(self) ? Ped{} : nearestRunner(120.f);
  if (runner.valid())
  {
    if (inCar)
    {
      game::leaveVehicle(g_p);
      return;
    }
    if (game::dist(game::pos(g_p), game::pos(runner)) < 2.2f)
    {
      pursuit::forceSurrender(runner);
      core::notify("Your partner caught %s!", persona::name(runner).c_str());
      g_doing = Doing::Follow;
      return;
    }
    if (g_doing != Doing::Chase || g_target != runner || now >= g_retaskAt)
    {
      game::goTo(g_p, runner, 1.f, 3.f);
      game::sprint(g_p);
      g_doing = Doing::Chase, g_target = runner, g_retaskAt = now + 2.0;
      static const char* const l[] = {"Stop! Police!", "We've got a runner!", "I'm on him!", "Don't make me chase you!",
                                      "Foot pursuit!"};
      line(Doing::Chase, runner, l, 5, now);
    }
    return;
  }
  // 3. You're in a car: ride with you (passenger seat).
  if (game::exists(mine))
  {
    if (inCar && game::vehicleOf(g_p) == mine)
    {
      g_doing = Doing::Ride;
      return;
    }
    const float d = game::distTo(g_p);
    if (d > 40.f || (game::speed(mine) > 6.f && d > 8.f))
    {
      // Left behind: they catch up off screen (sat in the seat).
      if (game::seatFree(mine, 0))
        game::seatIn(g_p, mine, 0);
      g_doing = Doing::Ride;
      return;
    }
    if (g_doing != Doing::Ride || now >= g_retaskAt)
    {
      if (game::seatFree(mine, 0))
        game::enterVehicle(g_p, mine, 0, d > 8.f ? 2.f : 1.f);
      g_doing = Doing::Ride, g_retaskAt = now + 4.0;
    }
    return;
  }
  // 4. A car you pulled over: cover its passenger side.
  const Ped driver = contacts::stoppedDriverNear(35.f);
  if (driver.valid() && game::inVehicle(driver))
  {
    if (inCar)
    {
      game::leaveVehicle(g_p);
      return;
    }
    const Vehicle car = game::vehicleOf(driver);
    // The passenger side (right) by the rear door, a step out from the car: they walk there keeping that place
    // beside the driver (the follow task holds an offset from a person; the driver sits still in the car).
    const Vector3 spot = game::offset(car, 2.1f, -0.6f, 0.f);
    const float d = game::dist(game::pos(g_p), spot);
    if (g_doing != Doing::Cover || now >= g_retaskAt)
    {
      if (d > 1.2f)
        game::follow(g_p, driver, game::vec(2.6f, -0.6f, 0.f), d > 8.f ? 2.f : 1.f);
      else
      {
        game::turnToFace(g_p, driver);
        game::standStill(g_p, 6000);
      }
      g_doing = Doing::Cover, g_retaskAt = now + (d > 1.2f ? 2.0 : 6.0);
    }
    // Said once they're actually there.
    if (d <= 2.f)
    {
      static const char* const l[] = {"Passenger side's clear.", "I've got the passenger side.",
                                      "Nothing in the back seat.", "Keep your hands on the wheel, sir."};
      line(Doing::Cover, driver, l, 4, now);
    }
    return;
  }
  // 5. On foot: out of the car and at your shoulder.
  if (inCar)
  {
    game::leaveVehicle(g_p);
    return;
  }
  if (g_doing != Doing::Follow || now >= g_retaskAt)
  {
    const float d = game::distTo(g_p);
    if (d > 80.f)
      game::teleport(g_p, game::offset(self, 1.6f, -2.f, 0.f));
    else if (d > 3.f)
      game::follow(g_p, self, game::vec(1.5f, -1.5f, 0.f), d > 15.f ? 3.f : d > 6.f ? 2.f : 1.f);
    g_doing = Doing::Follow, g_retaskAt = now + 2.5;
  }
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("partner", enabled ? 1 : 0);
  ini.save(core::iniPath());
}

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("partner", 0) != 0;
}

void clear()
{
  sendHome();
}
} // namespace partner
