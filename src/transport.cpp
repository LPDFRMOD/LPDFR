// Transport: another unit picks up the people in your custody and takes them to jail, so you can stay on
// patrol. A police car near you is sent over; when none is around (or it can't get to you), dispatch sends
// one from the station and it collects them when it arrives.
#include "police.h"

namespace transport
{
namespace
{
enum class Stage
{
  None,
  Driving,   // a real police car is on its way
  Boarding,  // suspects get in
  Leaving,   // the car drives off with them
  Virtual    // a unit from the station: arrives after a while
};

Stage g_stage = Stage::None;
Ped g_driver;
Vehicle g_car;
int g_blip = 0;
std::vector<Ped> g_load;
double g_deadline = 0, g_nextTask = 0, g_eta = 0;
Vector3 g_leaveFrom{};

void collect(const char* how)
{
  int n = 0;
  for (Ped p : g_load)
  {
    if (!game::exists(p) || game::dead(p))
      continue;
    const std::string who = persona::name(p);
    const std::vector<std::string> charges = persona::charges(p);
    core::log("transport: %s collected (%s), %d charge(s)", who.c_str(), how, int(charges.size()));
    contacts::handOver(p);
    game::removePed(p);
    duty::countArrest();
    ++n;
  }
  if (n)
    core::notify(n == 1 ? "Transport: %d suspect is on the way to jail. Arrest counted."
                        : "Transport: %d suspects are on the way to jail. Arrests counted.",
                 n);
  g_load.clear();
}

void releaseCar()
{
  game::blipRemove(g_blip);
  game::unclaim(g_driver);
  if (game::exists(g_driver))
  {
    game::ignoreWorld(g_driver, false);
    game::release(g_driver);
  }
  if (game::exists(g_car))
    game::release(g_car);
  g_driver = Ped{};
  g_car = Vehicle{};
}

void goVirtual(double now, const char* why)
{
  core::log("transport: %s, a unit from the station comes instead", why);
  releaseCar();
  g_stage = Stage::Virtual;
  g_eta = now + core::randFloat(35.f, 55.f);
  core::notify("Dispatch: a transport unit is on the way from the station, about %d seconds out.",
               int(g_eta - now));
}

Vector3 loadCentre()
{
  for (const Ped& p : g_load)
    if (game::exists(p))
      return game::pos(p);
  return game::pos(game::me());
}
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g_stage != Stage::None)
    return core::notify("A transport unit is already on its way.");
  g_load = contacts::custodyOnFoot();
  if (g_load.empty())
    return core::notify(contacts::custodyCount() ? "Take the suspects out of your car first: transport picks up "
                                                   "people standing with you."
                                                 : "Nobody is in custody.");
  const double now = core::now();
  // A police car with an officer at the wheel within 400 m.
  const Vehicle mine = game::myVehicle();
  Vehicle best;
  float bestD = 400.f;
  for (const Vehicle& v : game::nearbyVehicles(400.f, 64))
  {
    if (v == mine || v == contacts::lastVehicle())
      continue;
    const Ped d = game::driverOf(v);
    if (!game::exists(d) || !game::isCop(d) || game::dead(d) || contacts::known(d) || game::claimed(d))
      continue;
    const float dist = game::distTo(v);
    if (dist < bestD)
      bestD = dist, best = v;
  }
  if (!game::exists(best))
  {
    goVirtual(now, "no police car nearby");
    return;
  }
  g_car = best;
  g_driver = game::driverOf(best);
  game::claim(g_driver);
  game::keep(g_car);
  game::keep(g_driver);
  game::ignoreWorld(g_driver, true);
  g_blip = game::blipAdd(game::pos(g_car), "blip_style_cop_persistent", "blip_car");
  game::driveTo(g_driver, g_car, loadCentre(), 18.f, game::drive::kRushed, 8.f);
  g_stage = Stage::Driving;
  g_deadline = now + 75.0;
  g_nextTask = now + 6.0;
  core::notify("Dispatch: a transport unit is %.0f m away and on its way to you.", bestD);
}

bool busy()
{
  return g_stage != Stage::None;
}

bool carrying(const Ped& p)
{
  return g_stage != Stage::None && std::find(g_load.begin(), g_load.end(), p) != g_load.end();
}

void tick(double now)
{
  if (g_stage == Stage::None)
    return;
  g_load.erase(std::remove_if(g_load.begin(), g_load.end(),
                              [](const Ped& p) {
                                return !game::exists(p) || game::dead(p) || !contacts::inCustody(p);
                              }),
               g_load.end());
  if (g_load.empty() && g_stage != Stage::Leaving)
  {
    core::notify("Transport cancelled: nobody left to pick up.");
    clear();
    return;
  }

  switch (g_stage)
  {
  case Stage::Virtual:
    if (now >= g_eta)
    {
      if (game::dist(loadCentre(), game::pos(game::me())) > 150.f)
      {
        g_eta = now + 10.0;
        break;
      }
      collect("unit from the station");
      g_stage = Stage::None;
    }
    break;
  case Stage::Driving:
  {
    if (!game::exists(g_car) || !game::exists(g_driver) || game::dead(g_driver))
    {
      goVirtual(now, "the car is gone");
      break;
    }
    game::blipMove(g_blip, game::pos(g_car));
    const float d = game::dist(game::pos(g_car), loadCentre());
    if (d < 14.f || (d < 30.f && game::stopped(g_car)))
    {
      // Suspects get in on their own; whoever can't (blocked doors) is seated directly.
      int seat = 1;
      for (const Ped& p : g_load)
      {
        game::clearTasks(p, false);
        if (!game::enterVehicle(p, g_car, seat, 1.f))
          game::seatIn(p, g_car, seat);
        ++seat;
      }
      g_stage = Stage::Boarding;
      g_deadline = now + 15.0;
      core::notify("The transport unit has arrived.");
    }
    else if (now >= g_deadline)
      goVirtual(now, "the car could not reach you");
    else if (now >= g_nextTask)
    {
      game::driveTo(g_driver, g_car, loadCentre(), 18.f, game::drive::kRushed, 8.f);
      g_nextTask = now + 8.0;
    }
    break;
  }
  case Stage::Boarding:
  {
    bool all = true;
    int seat = 1;
    for (const Ped& p : g_load)
    {
      const bool in = game::inVehicle(p) && game::vehicleOf(p) == g_car;
      if (!in && now >= g_deadline)
        game::seatIn(p, g_car, seat);
      all = all && (in || (game::inVehicle(p) && game::vehicleOf(p) == g_car));
      ++seat;
    }
    if (all || now >= g_deadline + 3.0)
    {
      game::driveWander(g_driver, g_car, 16.f, game::drive::kNormal);
      g_leaveFrom = game::pos(g_car);
      g_stage = Stage::Leaving;
      g_deadline = now + 30.0;
      core::notify("The transport unit is leaving with the suspects.");
    }
    break;
  }
  case Stage::Leaving:
  {
    const bool away = !game::exists(g_car) || game::dist(game::pos(g_car), g_leaveFrom) > 120.f ||
                     game::distTo(g_car) > 150.f;
    if (away || now >= g_deadline)
    {
      collect("transport car");
      releaseCar();
      g_stage = Stage::None;
    }
    else if (game::exists(g_car))
      game::blipMove(g_blip, game::pos(g_car));
    break;
  }
  case Stage::None:
    break;
  }
}

void clear()
{
  releaseCar();
  g_load.clear();
  g_stage = Stage::None;
}

std::string hudLine()
{
  switch (g_stage)
  {
  case Stage::Driving:
    return core::fmt("Transport unit en route  %.0f m", game::exists(g_car) ? game::distTo(g_car) : 0.f);
  case Stage::Boarding:
    return "Transport unit loading suspects";
  case Stage::Leaving:
    return "Transport unit leaving";
  case Stage::Virtual:
    return core::fmt("Transport unit from the station  %ds", std::max(0, int(g_eta - core::now())));
  case Stage::None:
    break;
  }
  return std::string();
}
}
