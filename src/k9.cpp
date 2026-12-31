// K9 unit: a handler and a Belgian Malinois. Called from the police menu, they drive in, the dog jumps out and
// stays with its handler beside you. Two jobs:
//   - Sniff a car: the dog works round the car you stopped. An alert (it sits by the car) means drugs or
//     contraband inside: probable cause to search it.
//   - Track a runner: in a foot chase the dog runs the suspect down and holds them until you get there.
#include "dogs.h"
#include "police.h"
#include "radio.h"
#include "approach.h"
#include "arrestscene.h"
#include "offroad.h"
#include "fleet.h"
#include "input.h"

#include <algorithm>

namespace k9
{
namespace
{
enum class Stage
{
  None,
  Driving,
  OnScene,
  Sniffing,
  Tracking,
  Leaving
};
Stage g_stage = Stage::None;
Vehicle g_car, g_sniffed;
Ped g_handler, g_dog, g_runner;
int g_blip = 0;
fleet::Drive g_drive; // its drive to you
offroad::Ride g_off; // its way to a place off the road
approach::Ride g_ride; // the same, along the road you came by when your car stands at the roadside
constexpr int kCode3Style = 0x4018023F; // as backup's Code 3 units: overtakes, brakes for what it can't get round
double g_until = 0, g_next = 0, g_progressAt = 0;
float g_best = 1e9f;
// Who the handler is fighting (none: not fighting), when to give the order again, the last tick of the fight.
Ped g_fightTarget;
double g_fightRetask = 0, g_fightClock = 0;

// The drive in: the road beside you it goes to, how often it was brought closer, held at the roadside once there.
Vector3 g_goal{}, g_goalFor{};
int g_brought = 0;
bool g_halted = false;
// The sniff: how long the dog has been at the car, and when that was last counted.
double g_sniffDone = 0, g_sniffClock = 0;
constexpr double kSniffTime = 8.0;
// The last look round for someone to fight (a few times a second, not every frame).
Ped g_threat;
double g_nextThreat = 0;

double g_sitUntil = 0; // the dog sits down until then: it has smelled something

double g_dogOutBy = 0; // the dog rode along: out of the car by then, or it's put beside it
double g_dogDue = 0;   // it couldn't ride along: made behind the car once you aren't looking there, or by then
double g_nextSeat = 0; // on leaving: the next try to put it in the car

const char* const kDogs[] = {"crm_dog_malinoisbelgian_m_00", "crm_dog_malinoisbelgian_f_00", "crm_dog_boxer_m_00"};

// (Asked for twice, it's answered twice.)
void say(const std::string& s)
{
  radio::say(s, true);
}

// The car you're in, or the last one you were in: yours now, not the K9 unit's.
bool yours(const Vehicle& v)
{
  return game::exists(v) && (game::myVehicle() == v || contacts::lastVehicle() == v);
}

bool carSeen()
{
  if (!game::exists(g_car) || game::distTo(g_car) > 350.f)
    return false;
  float x = 0, y = 0;
  for (float along : {0.f, 2.4f, -2.4f})
    if (game::screenPos(game::offset(g_car, 0.f, along, 0.6f), &x, &y))
      return true;
  return false;
}

// Where the dog gets out, behind the car, and whether you can see that place (nothing is put where you're looking).
Vector3 dogPlace()
{
  return game::offset(g_car, 1.4f, -3.2f, 0.f);
}
bool dogPlaceSeen()
{
  const Vector3 at = dogPlace();
  float x = 0, y = 0;
  return game::dist(at, game::pos(game::me())) < 120.f && game::screenPos(game::vec(at.x, at.y, at.z + 0.4f), &x, &y);
}

// Lifts the roadside halt it parked with, or the car stays held when the handler drives off.
void liftHalt()
{
  if (!g_halted)
    return;
  g_halted = false;
  game::unhalt(g_handler, g_car);
  game::ignoreWorld(g_handler, true); // (lifting the halt switches it off)
}

// Taken out of the world where you can't see them; in your view (the handler shot in front of you, a new unit called)
// they're only let go. A car that is yours now is never deleted.
void removeAll()
{
  game::blipRemove(g_blip);
  const bool mine = yours(g_car), seenCar = carSeen();
  for (Ped* p : {&g_dog, &g_handler})
    if (game::exists(*p))
    {
      game::unclaim(*p);
      const bool inCar = game::exists(g_car) && game::inVehicle(*p) && game::vehicleOf(*p) == g_car;
      if (!(inCar ? seenCar || mine : game::inSight(*p)))
      {
        game::removePed(*p);
        continue;
      }
      if (p == &g_dog)
        game::setInvincible(*p, false);
      if (!game::dead(*p))
      {
        if (inCar && !mine && p == &g_handler)
        {
          if (!offroad::leaving(g_car))
          {
            liftHalt();
            game::driveWander(*p, g_car, 14.f, game::drive::kNormal);
          }
        }
        else if (!inCar || mine)
        {
          if (inCar)
            game::leaveVehicle(*p);
          else
            game::wander(*p);
          game::ignoreWorld(*p, false);
        }
      }
      game::release(*p);
    }
  if (game::exists(g_car))
  {
    elights::keep(g_car, false);
    if (mine || seenCar)
    {
      if (!mine)
        game::siren(g_car, false);
      game::release(g_car);
      core::log("k9: the car is let go (%s)", mine ? "it's yours now" : "in your view");
    }
    else
      game::removeVehicle(g_car);
  }
  g_car = g_sniffed = Vehicle{};
  g_handler = g_dog = g_runner = g_fightTarget = g_threat = Ped{};
  g_nextThreat = 0;
  g_halted = false;
  g_dogOutBy = g_dogDue = 0;
  g_sitUntil = 0;
  g_stage = Stage::None;
}

// Where the car drives to: the road beside you (the game finds no route to a point off the road, and the car just
// sits there). Worked out again when you have moved.
Vector3 driveGoal()
{
  const Vector3 me = game::pos(game::me());
  if ((g_goalFor.x == 0.f && g_goalFor.y == 0.f) || game::dist2d(me, g_goalFor) > 25.f)
  {
    Vector3 at;
    g_goal = fleet::curbNear(me, &at) || fleet::roadAt(me, &at, nullptr) ? at : me;
    g_goalFor = me;
  }
  return g_goal;
}

bool makeDog()
{
  for (const char* m : kDogs)
  {
    const uint64_t key = game::modelKey(m);
    if (!game::loadModel(key, 3000))
      continue;
    Ped d;
    const bool ok = game::createPed(key, dogPlace(), game::heading(g_car), &d);
    game::releaseModel(key);
    if (ok && game::exists(d))
    {
      g_dog = d;
      game::keep(d);
      game::claim(d);
      game::ignoreWorld(d, true);
      game::setInvincible(d, true);
      core::log("k9: dog %s out of the car", m);
      return true;
    }
  }
  core::log("k9: no dog model could be made");
  return false;
}

Vehicle carToSniff()
{
  return carHere();
}

// Someone armed within 45 m of the handler who is shooting, or fighting you or the handler: the same people your
// partner takes on (the shared attacker lists, plus anyone close by the game says is firing or in combat with you).
Ped threatNear(float within)
{
  // Looked for a few times a second: going through everyone around you each frame is heavy.
  const double now = core::now();
  if (now < g_nextThreat)
  {
    if (game::exists(g_threat) && !game::dead(g_threat) && !contacts::inCustody(g_threat))
      return g_threat;
    return Ped{};
  }
  g_nextThreat = now + 0.4;
  std::vector<Ped> all = callouts::hostiles();
  for (const Ped& p : pursuit::fighters())
    all.push_back(p);
  for (const Ped& p : scene::attackers())
    all.push_back(p);
  constexpr uint64_t kIsShooting = 0x32F80E5ECB9E97D7ull, kInCombatWith = 0x9959D871B7A60E03ull;
  const Ped me = game::me();
  for (const Ped& p : game::nearbyPeds(within + 20.f, 32))
  {
    if (!game::exists(p) || game::dead(p) || p == me || p == g_handler || p == g_dog || game::isPlayer(p) ||
        !game::isHuman(p) || game::isCop(p) || contacts::inCustody(p) || !game::armed(p))
      continue;
    const bool firing = game::has(kIsShooting) && (vh::invoke<uint64_t>(kIsShooting, p) & 0xFF);
    const bool fighting = game::has(kInCombatWith) && ((vh::invoke<uint64_t>(kInCombatWith, p, me) & 0xFF) ||
                                                       (vh::invoke<uint64_t>(kInCombatWith, p, g_handler) & 0xFF));
    if (firing || fighting)
      all.push_back(p);
  }
  Ped best;
  float bestD = within;
  const std::vector<Ped> fighting = pursuit::fighters();
  for (const Ped& p : all)
    if (game::exists(p) && !game::dead(p) && !contacts::inCustody(p))
    {
      // A suspect being chased who isn't firing: not a target (as for your partner).
      if (pursuit::involves(p) && !scene::shootingLately(p) && std::find(fighting.begin(), fighting.end(), p) == fighting.end())
        continue;
      const float d = game::dist(game::pos(p), game::pos(g_handler));
      if (d < bestD)
        bestD = d, best = p;
    }
  g_threat = best;
  return best;
}

// The handler takes on anyone shooting or fighting near you (out of the car first). TRUE while they are at it:
// the stage's own orders for the handler wait. The dog keeps to the handler's side (or stays on its runner).
bool handlerFights(double now, bool dogFree)
{
  const Ped threat = threatNear(45.f);
  if (!threat.valid())
  {
    if (g_fightTarget.valid())
    {
      // Over: back to the stage's own task at once (following you, the car to sniff). They stop shooting first: close
      // to you there's no new task to take the place of the fight.
      g_fightTarget = Ped{};
      if (!game::inVehicle(g_handler))
        game::clearTasks(g_handler, false);
      g_next = 0;
    }
    return false;
  }
  if (game::inVehicle(g_handler))
  {
    if (!g_fightTarget.valid())
      game::leaveVehicle(g_handler);
    g_fightTarget = threat, g_fightRetask = now + 1.5;
    return true;
  }
  if (threat != g_fightTarget || now >= g_fightRetask)
  {
    // This build's combat attributes (VISE): 7 always fight, 17 chase on foot, 43 never flee, 102 use cover.
    if (game::has(0xF86A1FE660886B8Cull))
      for (int a : {7, 17, 43})
        PED::SET_PED_COMBAT_ATTRIBUTES(g_handler, a, TRUE);
    game::fight(g_handler, threat);
    if (!g_fightTarget.valid())
      core::log("k9: handler engaging %s", game::ref(threat).c_str());
    g_fightTarget = threat, g_fightRetask = now + 5.0;
    if (dogFree && game::exists(g_dog))
      game::follow(g_dog, g_handler, game::vec(0.8f, -0.6f, 0.f), 2.f);
  }
  return true;
}

Ped runnerOnFoot()
{
  Ped best;
  float bestD = 220.f;
  for (const Ped& p : pursuit::runnersOnFoot())
    if (game::exists(p) && !game::dead(p) && game::distTo(p) < bestD)
      bestD = game::distTo(p), best = p;
  return best;
}
} // namespace

Vehicle carHere()
{
  Vehicle car;
  if (contacts::vehicleToSearch(&car).valid())
    return car;
  const Ped d = contacts::stoppedDriverNear(30.f);
  if (d.valid() && game::inVehicle(d))
    return game::vehicleOf(d);
  return Vehicle{};
}

bool onScene()
{
  return g_stage == Stage::OnScene || g_stage == Stage::Sniffing || g_stage == Stage::Tracking;
}

bool busy()
{
  return g_stage != Stage::None;
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g_stage != Stage::None && g_stage != Stage::Leaving)
    return core::notify("The K9 unit is already with you.");
  if (g_stage == Stage::Leaving)
    removeAll();
  Vector3 at;
  float h = 0.f;
  const Vector3 here = game::pos(game::me());
  if (!backup::spotOnItsRoad(&at, &h) && !fleet::awaySpot(here, 120.f, 180.f, 80.f, &at, &h) && !fleet::roadNear(here, 160.f, &at, &h) &&
      !fleet::roadNear(here, 90.f, &at, &h))
    return core::notify("Dispatch: no road near you for a unit. Try from a street.");
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  g_car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), code, sheriff), at, h, duty::departmentKey(), code);
  if (!game::exists(g_car))
    return core::notify("Dispatch: no K9 unit available.");
  game::keep(g_car);
  g_handler = fleet::spawnPed(duty::streetOfficers(code, core::chance(0.35f)), game::offset(g_car, -3.f, 0.f, 0.f), h);
  if (!game::exists(g_handler))
  {
    removeAll();
    return core::notify("Dispatch: no K9 unit available.");
  }
  game::keep(g_handler);
  game::claim(g_handler);
  game::ignoreWorld(g_handler, true);
  game::armBasic(g_handler);
  game::seatIn(g_handler, g_car, -1);
  // The dog rides in the back and gets out with its handler (it used to be made beside the car as the unit pulled
  // up, in front of you). lpdfr.ini k9_dog_rides = 0: as before. A dog that can't be seated is made on arrival.
  g_dogOutBy = 0;
  {
    core::Ini ini;
    ini.load(core::iniPath());
    if (ini.geti("k9_dog_rides", 1) != 0 && makeDog())
    {
      const bool seated = game::seatIn(g_dog, g_car, 1);
      core::log("k9: the dog rides in the back of the car: %s", seated ? "seated" : "couldn't be seated (made on arrival instead)");
      if (!seated)
      {
        game::unclaim(g_dog);
        game::removePed(g_dog);
        g_dog = Ped{};
      }
    }
  }
  game::engine(g_car, true);
  elights::keep(g_car, true);
  g_goalFor = Vector3{};
  g_brought = 0;
  g_halted = false;
  g_next = 0;
  g_ride = approach::Ride{};
  g_off = offroad::Ride{};
  g_drive.reset(); // (told where to go by the first tick)
  g_blip = game::blipAdd(game::pos(g_car), "blip_style_friendly", "blip_car");
  game::blipColour(g_blip, {"color_blue"});
  g_stage = Stage::Driving;
  g_until = core::now() + 120.0;
  g_progressAt = core::now();
  g_best = 1e9f;
  radio::chirp();
  core::notify("The K9 unit is %s out.", core::distance(game::distTo(g_car)).c_str());
  say(core::fmt("Copy %s, K9 unit en route to your location.", radio::callsignSpoken().c_str()));
}

void sniff()
{
  if (!onScene())
    return core::notify("Call a K9 unit first: police menu, Backup and units.");
  const Vehicle v = carToSniff();
  if (!game::exists(v))
    return core::notify("The K9 sniffs the car of someone you stopped: stand by it.");
  g_sniffed = v;
  g_stage = Stage::Sniffing;
  g_until = core::now() + 40.0; // the dog has to get to the car first
  g_sniffDone = 0;
  g_sniffClock = core::now();
  g_next = 0;
  say(core::fmt("%s, K9 is running the vehicle.", radio::callsignSpoken().c_str()));
}

void track()
{
  if (!onScene())
    return core::notify("Call a K9 unit first: police menu, Backup and units.");
  const Ped r = runnerOnFoot();
  if (!r.valid())
    return core::notify("No suspect on foot for the dog to track.");
  g_runner = r;
  g_stage = Stage::Tracking;
  g_until = core::now() + 75.0;
  g_next = 0;
  say(core::fmt("%s, K9 has been deployed on the suspect.", radio::callsignSpoken().c_str()));
}

void dismiss()
{
  if (g_stage == Stage::None || g_stage == Stage::Leaving)
    return;
  game::blipRemove(g_blip); // (going: not on the map any more, as backup)
  // The dog goes back to the car with its handler (it's put in once it's there or out of sight), the handler drives
  // off.
  if (game::exists(g_dog) && game::exists(g_car))
    game::goTo(g_dog, g_car, 1.5f, 2.f);
  if (game::exists(g_handler) && game::exists(g_car) && !game::inVehicle(g_handler))
    game::enterVehicle(g_handler, g_car, -1, 1.f);
  else if (game::exists(g_handler) && !game::exists(g_car) && !game::inVehicle(g_handler))
    game::wander(g_handler); // no car to leave in: off on foot
  if (game::exists(g_car))
    elights::keep(g_car, false), game::siren(g_car, false);
  g_stage = Stage::Leaving;
  g_until = core::now() + 60.0;
  g_next = core::now() + 2.0;
  core::notify("The K9 unit is back in service.");
}

void addRows(ui::Items& items)
{
  if (!onScene())
    return;
  items.push_back(ui::section("K9 unit"));
  if (game::exists(carToSniff()))
  {
    items.push_back(ui::colored(ui::action("K9: sniff the car", "The dog works round the car you stopped. An alert "
                                                                "means drugs or contraband inside.",
                                           [] {
                                             ui::close();
                                             sniff();
                                           }),
                                ui::kAmber));
    items.back().now = ui::worth::kK9Sniff;
  }
  if (runnerOnFoot().valid())
  {
    items.push_back(ui::colored(ui::action("K9: send the dog after the suspect", "It runs them down and holds them.",
                                           [] {
                                             ui::close();
                                             track();
                                           }),
                                ui::kRed));
    items.back().now = ui::worth::kSendK9;
  }
  items.push_back(ui::action("Release the K9 unit", "Back in service.", [] { dismiss(); }));
}

void tick(double now)
{
  if (g_stage == Stage::None)
    return;
  // The end of the shift: the unit leaves as when it's released, it doesn't vanish beside you.
  if (!duty::on() && g_stage != Stage::Leaving)
    dismiss();
  if (!game::exists(g_handler) || game::dead(g_handler))
  {
    core::notify("The K9 unit can't continue.");
    return removeAll();
  }
  // You took their car: it's yours, and the unit goes on without it.
  if (yours(g_car))
  {
    core::log("k9: you took their car: the unit goes on without it");
    elights::keep(g_car, false);
    for (const Ped& p : {g_handler, g_dog})
      if (game::exists(p) && game::inVehicle(p))
        game::leaveVehicle(p);
    game::release(g_car);
    g_car = Vehicle{};
    g_halted = false;
  }
  if (g_stage == Stage::Driving && !game::exists(g_car))
    dismiss(); // no car to come in
  if (game::exists(g_car))
    game::blipMove(g_blip, game::pos(g_car));
  else
    game::blipMove(g_blip, game::pos(g_handler));
  const Ped self = game::me();
  const bool youMove = game::inVehicle(self) && game::speed(game::myVehicle()) > 5.f;
  // Gunfire or a fight near you on scene: the handler joins in. Sniffing waits (its time doesn't run out meanwhile);
  // a dog after a runner stays on them.
  if (onScene() && handlerFights(now, g_stage != Stage::Tracking))
  {
    if (g_stage == Stage::Sniffing)
      g_until += now - std::max(g_fightClock, now - 1.0);
    g_fightClock = now;
    if (g_stage != Stage::Tracking)
      return;
  }
  else
    g_fightClock = 0;
  // It couldn't ride along: made behind the car, not while you look there (15 s at most).
  if (onScene() && g_dogDue != 0)
  {
    const bool car = game::exists(g_car);
    if (car && now < g_dogDue && dogPlaceSeen())
    {
      if (g_stage != Stage::OnScene)
        return; // (what you want of the dog waits for it; the handler walks up to you meanwhile)
    }
    else
    {
      g_dogDue = 0;
      g_next = 0;
      if (!car || !makeDog())
      {
        core::notify("The K9 unit arrived without its dog. Releasing it.");
        return dismiss();
      }
    }
  }
  // The dog out of the car after arriving, whatever the unit was told to do meanwhile.
  if (onScene() && g_dogOutBy != 0 && game::exists(g_dog))
  {
    const bool out = !game::inVehicle(g_dog);
    if (out || (now >= g_dogOutBy && game::exists(g_car) && (!dogPlaceSeen() || now >= g_dogOutBy + 15.0)))
    {
      if (!out)
        game::teleport(g_dog, dogPlace());
      core::log("k9: the dog %s", out ? "got out of the car by itself" : "didn't get out in 5 s: put behind the car");
      g_dogOutBy = 0;
      g_next = 0;
    }
  }
  // It smelled something: it sits there, as they're taught to.
  if (g_sitUntil > 0 && game::exists(g_dog))
  {
    if (now < g_sitUntil && g_stage == Stage::OnScene)
      dogs::sit(g_dog, now);
    else if (dogs::rise(g_dog, now))
      g_sitUntil = 0;
  }
  switch (g_stage)
  {
  case Stage::Driving:
  {
    const float d = game::distTo(g_car);
    // Your car at the roadside: up behind it (and behind the units there already), as backup does.
    const Vehicle parked = youMove ? Vehicle{} : backup::parkedCar();
    const bool riding = game::exists(parked) && approach::drive(g_ride, "K9 unit", g_handler, g_car, parked,
                                                                backup::firstPlace(g_car), 24.f, true, now);
    // You're off the road: by a way in found on the ground itself.
    Vector3 by{};
    offroad::Does off = offroad::Does::Not;
    if (!riding && !youMove)
    {
      offroad::Where w;
      w.at = game::pos(self);
      off = offroad::drive(g_off, "K9 unit", g_handler, g_car, w, 8.5f, now, &by);
    }
    const bool offWay = off == offroad::Does::Driving || off == offroad::Does::Road;
    if (d < g_best - 8.f || off == offroad::Does::Driving)
      g_best = d, g_progressAt = now;
    // As close as the road gets it (you're off the road, in a yard or a building): the handler and the dog walk the
    // rest, as backup does. (It was brought round again every 30 s for ever.) Not while you're driving yourself.
    const bool there = riding   ? g_ride.order.left < 1.5f || approach::queued(g_ride, now)
                       : offWay ? false
                                : off == offroad::Does::There || (d < 25.f && (game::stopped(g_car) || d < 12.f));
    const bool shortOf = !there && !offWay && game::speed(g_car) < 1.5f && now - g_progressAt > 8.0 &&
                         (d < 70.f || ((g_brought >= 2 || g_off.noWay) && d < 170.f));
    if (!youMove && (there || shortOf))
    {
      if (shortOf)
        core::log("k9: the car stops %.0f m short (it can't get any closer): they come the rest on foot", d);
      core::log("k9: on scene, %.0f m from you; %s", d, approach::summary(g_ride, now).c_str());
      game::haltVehicle(g_car, g_handler);
      g_halted = true;
      game::leaveVehicle(g_handler);
      if (game::exists(g_dog) && !game::dead(g_dog))
      {
        // It rode along: out of the car with the handler (put beside the car if it hasn't got out in a few seconds).
        game::leaveVehicle(g_dog);
        g_dogOutBy = now + 5.0;
      }
      else
        g_dogDue = now + 15.0;
      g_stage = Stage::OnScene;
      g_next = now + 2.0;
      core::notify("%s: send the dog to sniff a car or after a suspect.", input::prompt(input::Action::Radio).c_str());
      say(core::fmt("%s, K9 unit on scene.", radio::callsignSpoken().c_str()));
    }
    else if (now - g_progressAt > 30.0 || now > g_until)
    {
      fleet::bringClose(g_car, off == offroad::Does::Road ? by : game::pos(self));
      ++g_brought;
      g_progressAt = now, g_best = 1e9f, g_until = now + 60.0;
      g_drive.reset();
      g_next = now;
    }
    else if (riding)
    {
      g_drive.reset(); // (off that road: the next drive task is given at once)
      fleet::watchDrive(g_car, g_handler, "K9 unit", g_ride.order.speed, now);
    }
    else if (off == offroad::Does::Driving)
      g_drive.reset();
    else if (now >= g_next)
    {
      g_next = now + 0.25;
      g_drive.steer(g_handler, g_car, off == offroad::Does::Road ? by : driveGoal(), d > 90.f ? 22.f : d > 45.f ? 14.f : 9.f, kCode3Style, 10.f, now);
      fleet::watchDrive(g_car, g_handler, "K9 unit", g_drive.cruise, now);
    }
    break;
  }
  case Stage::OnScene:
    // You drove off: the unit goes back in service rather than run after your car.
    // (Sitting in your parked car is not driving off: they may still be walking up from theirs.)
    if (game::inVehicle(self) && game::distTo(g_handler) > (youMove ? 60.f : 160.f))
    {
      dismiss();
      break;
    }
    if (now < g_next)
      break;
    g_next = now + 2.5;
    // The handler stays a few steps behind you, the dog at the handler's side.
    if (game::distTo(g_handler) > 6.f)
      game::follow(g_handler, self, game::vec(-1.8f, -2.2f, 0.f), game::distTo(g_handler) > 20.f ? 3.f : 1.f);
    if (g_sitUntil == 0 && game::exists(g_dog) && game::dist(game::pos(g_dog), game::pos(g_handler)) > 3.f)
      game::follow(g_dog, g_handler, game::vec(0.8f, -0.6f, 0.f), 2.f);
    break;
  case Stage::Sniffing:
  {
    if (!game::exists(g_sniffed) || !game::exists(g_dog))
    {
      g_stage = Stage::OnScene;
      break;
    }
    // Only the time the dog is really at the car counts.
    if (!game::inVehicle(g_dog) &&
        game::dist2d(game::pos(g_dog), game::pos(g_sniffed)) < game::halfLength(g_sniffed, 2.5f) + 2.5f)
      g_sniffDone += std::min(0.5, now - g_sniffClock);
    g_sniffClock = now;
    if (now >= g_until && g_sniffDone < kSniffTime)
    {
      core::notify("K9: the dog couldn't get to the car. Try again from closer by.");
      core::log("k9: sniff of %s given up: the dog was at the car for %.0f s", game::ref(g_sniffed).c_str(), g_sniffDone);
      g_stage = Stage::OnScene;
      g_next = 0;
      break;
    }
    if (now >= g_next)
    {
      g_next = now + 3.0;
      game::goTo(g_dog, g_sniffed, 1.2f, 1.f);
      game::goTo(g_handler, g_sniffed, 2.5f, 1.f);
    }
    if (g_sniffDone >= kSniffTime)
    {
      Ped owner = contacts::ownerOf(g_sniffed);
      if (!owner.valid())
        owner = game::driverOf(g_sniffed);
      const persona::VehicleRecord r = persona::vehicle(g_sniffed, owner);
      const bool hit = r.contraband || (owner.valid() && persona::of(owner).contraband);
      if (hit)
      {
        g_sitUntil = now + 8.0;
        ui::toast("K9: positive alert", {"The dog sat down by the car: it smells drugs or contraband inside.",
                                         "Probable cause: search the vehicle."},
                  9.0);
        say(core::fmt("%s, K9 has a positive alert on the vehicle.", radio::callsignSpoken().c_str()));
      }
      else
      {
        ui::toast("K9: no alert", {"The dog worked the whole car and showed no interest."}, 7.0);
        say(core::fmt("%s, K9 negative on the vehicle.", radio::callsignSpoken().c_str()));
      }
      core::log("k9: sniffed %s, %s", game::ref(g_sniffed).c_str(), hit ? "alert" : "no alert");
      g_stage = Stage::OnScene;
      g_next = now + 3.0;
    }
    break;
  }
  case Stage::Tracking:
  {
    if (!game::exists(g_dog) || !game::exists(g_runner) || game::dead(g_runner) || !pursuit::involves(g_runner))
    {
      g_stage = Stage::OnScene;
      break;
    }
    const float d = game::dist(game::pos(g_dog), game::pos(g_runner));
    if (d < 15.f)
      arrestscene::standBy(), dogs::ready();
    if (d < 2.5f && dogs::bringDown(g_dog, g_runner))
    {
      say(core::fmt("%s, K9 has the suspect detained.", radio::callsignSpoken().c_str()));
      g_stage = Stage::OnScene;
      g_next = now + 8.0;
      break;
    }
    if (now > g_until || game::distTo(g_runner) > 260.f)
    {
      core::notify("The dog lost the track.");
      g_stage = Stage::OnScene;
      break;
    }
    if (now >= g_next)
    {
      g_next = now + 1.0;
      game::goTo(g_dog, g_runner, 0.8f, 3.f);
      game::sprint(g_dog);
    }
    break;
  }
  case Stage::Leaving:
    // The dog: in the back once it's at the car or you can't see it (never vanishing at your feet).
    if (now >= g_nextSeat && game::exists(g_dog) && !game::inVehicle(g_dog) && game::exists(g_car) &&
        (game::dist(game::pos(g_dog), game::pos(g_car)) < 3.f || !game::inSight(g_dog)))
    {
      g_nextSeat = now + 1.0;
      if (!game::seatIn(g_dog, g_car, 1))
      {
        if (!game::inSight(g_dog))
        {
          game::unclaim(g_dog);
          game::removePed(g_dog);
          g_dog = Ped{};
        }
      }
    }
    if (now >= g_next)
    {
      g_next = now + 3.0;
      const bool inCar = game::inVehicle(g_handler);
      if (game::exists(g_car) && inCar && game::driverOf(g_car) == g_handler)
      {
        if (!offroad::leaving(g_car))
        {
          liftHalt();
          offroad::seeOff("K9 unit", g_handler, g_car, 14.f, game::drive::kNormal);
        }
      }
      else if (game::speed(g_handler) < 0.4f)
      {
        // Standing about: told again (getting in gives up after 20 s; no car: off on foot).
        if (inCar)
          game::leaveVehicle(g_handler);
        else if (game::exists(g_car) && !game::dead(g_car))
          game::enterVehicle(g_handler, g_car, -1, 1.f), g_next = now + 6.0;
        else
          game::wander(g_handler);
      }
      if (!game::exists(g_car) && game::exists(g_dog))
        game::follow(g_dog, g_handler, game::vec(0.8f, -0.6f, 0.f), 1.f);
    }
    // (150 m off it went even while you watched it drive away: now only out of your view, or 350 m off.)
    if ((now > g_until && !carSeen() && !game::inSight(g_handler) && !game::inSight(g_dog)) ||
        (!game::exists(g_car) && game::distTo(g_handler) > 100.f && !game::inSight(g_handler) && !game::inSight(g_dog)) ||
        (game::exists(g_car) && game::distTo(g_car) > 150.f && game::inVehicle(g_handler) && (!carSeen() || game::distTo(g_car) > 350.f)) ||
        now > g_until + 120.0)
      removeAll();
    break;
  default:
    break;
  }
}

void clear()
{
  removeAll();
}
} // namespace k9
