#include "police.h"
#include "radio.h"

namespace backup
{
namespace
{
constexpr int kMax = 3;
struct Unit
{
  Ped ped;
  int blip = 0;
  Ped target;
  double nextTask = 0;
  int slot = 0;
};
std::vector<Unit> g_units;

bool ours(const Ped& p)
{
  for (const Unit& u : g_units)
    if (u.ped == p)
      return true;
  return false;
}

Vector3 slotOffset(int slot)
{
  static const float k[kMax][2] = {{-1.6f, -1.8f}, {1.6f, -1.8f}, {0.f, -3.0f}};
  return game::vec(k[slot % kMax][0], k[slot % kMax][1], 0.f);
}

void letGo(Unit& u)
{
  game::blipRemove(u.blip);
  game::unclaim(u.ped);
  if (game::exists(u.ped))
  {
    game::ignoreWorld(u.ped, false);
    game::clearTasks(u.ped, false);
    game::release(u.ped);
  }
}

int freeSeat(const Vehicle& v)
{
  for (int s : {0, 1, 2, 3, 4, 5})
    if (game::seatFree(v, s))
      return s;
  return -2;
}
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (int(g_units.size()) >= kMax)
    return core::notify("All %d backup officers are already with you.", kMax);
  int added = 0;
  for (const Ped& p : game::nearbyPeds(220.f, 64))
  {
    if (int(g_units.size()) >= kMax)
      break;
    if (!game::isCop(p) || game::dead(p) || game::isPlayer(p) || ours(p) || contacts::known(p) || game::claimed(p))
      continue;
    Unit u;
    u.ped = p;
    game::claim(p);
    u.slot = int(g_units.size());
    game::keep(p);
    game::ignoreWorld(p, true);
    game::clearTasks(p, !game::inVehicle(p));
    u.blip = game::blipAdd(game::pos(p), "blip_style_cop_persistent", nullptr);
    g_units.push_back(u);
    ++added;
  }
  radio::chirp();
  radio::say(added ? core::fmt("All available units, %s requesting backup in %s. Units responding.",
                               radio::callsignSpoken().c_str(), radio::district(game::pos(game::me())).c_str())
                   : core::fmt("%s, no units available near you at this time.", radio::callsignSpoken().c_str()));
  if (added == 0)
    core::notify("Dispatch: no units close enough. Try again near other officers.");
  else
    core::notify(added == 1 ? "Dispatch: %d officer is on the way." : "Dispatch: %d officers are on the way.",
                 added);
}

void dismiss()
{
  if (g_units.empty())
    return core::notify("You have no backup with you.");
  for (Unit& u : g_units)
    letGo(u);
  core::notify("Backup released: %d officer(s) back on patrol.", int(g_units.size()));
  g_units.clear();
}

int count()
{
  return int(g_units.size());
}

void tick(double now)
{
  const Ped self = game::me();
  const Vehicle mine = game::myVehicle();
  std::vector<Ped> threats = callouts::hostiles();
  for (const Ped& p : pursuit::fighters())
    threats.push_back(p);
  const std::vector<Ped> runners = pursuit::runnersOnFoot();
  for (size_t i = 0; i < g_units.size();)
  {
    Unit& u = g_units[i];
    if (!game::exists(u.ped) || game::dead(u.ped))
    {
      letGo(u);
      core::notify("Officer down!");
      g_units.erase(g_units.begin() + long(i));
      continue;
    }
    game::blipMove(u.blip, game::pos(u.ped));

    Ped best;
    float bestD = 1e9f;
    for (const Ped& t : threats)
    {
      const float d = game::dist(game::pos(t), game::pos(u.ped));
      if (d < bestD && d < 150.f)
        bestD = d, best = t;
    }
    if (best.valid())
    {
      if (best != u.target || now >= u.nextTask)
      {
        if (best != u.target)
          game::fight(u.ped, best);
        u.target = best;
        u.nextTask = now + 8.0;
      }
      ++i;
      continue;
    }
    // A suspect running on foot nearby: run them down (no shooting).
    Ped runner;
    float runnerD = 70.f;
    for (const Ped& r : runners)
    {
      const float d = game::dist(game::pos(r), game::pos(u.ped));
      if (d < runnerD)
        runnerD = d, runner = r;
    }
    if (runner.valid())
    {
      if (runner != u.target || now >= u.nextTask)
      {
        if (game::inVehicle(u.ped))
          game::leaveVehicle(u.ped);
        else
          game::goTo(u.ped, runner, 1.0f, 3.f);
        u.target = runner;
        u.nextTask = now + 3.0;
      }
      ++i;
      continue;
    }
    if (u.target.valid())
    {
      u.target = Ped{};
      game::clearTasks(u.ped, false);
      u.nextTask = 0;
    }

    if (now >= u.nextTask)
    {
      const float d = game::distTo(u.ped);
      if (game::exists(mine))
      {
        const bool riding = game::inVehicle(u.ped) && game::vehicleOf(u.ped) == mine;
        if (!riding && (d > 20.f || game::speed(mine) > 4.f))
        {
          const int s = freeSeat(mine);
          if (s >= 0)
            game::seatIn(u.ped, mine, s);
        }
        u.nextTask = now + 2.0;
      }
      else
      {
        if (game::inVehicle(u.ped))
          game::leaveVehicle(u.ped);
        else if (d > 4.f)
          game::follow(u.ped, self, slotOffset(u.slot), d > 15.f ? 3.f : 2.f);
        u.nextTask = now + 5.0;
      }
    }
    ++i;
  }
}

void clear()
{
  for (Unit& u : g_units)
    letGo(u);
  g_units.clear();
}
}
