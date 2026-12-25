// Transport: an officer drives to you, walks each suspect in your custody to the car (out of yours first, when they
// sit in it), puts them in the back
// and drives them to jail. A police car on patrol nearby is sent when there is one; otherwise one is made on
// a road out of sight (an officer of your department in a patrol car). Every step has a time limit: a step
// that doesn't happen in game (a blocked door, a ped that won't walk) is done for them, so a transport
// always finishes.
#include "api.h"
#include "clearway.h"
#include "police.h"
#include "radio.h"
#include "approach.h"
#include "offroad.h"
#include "fleet.h"

namespace transport
{
namespace
{
enum class Stage
{
  None,
  Driving,   // the car is on its way to you
  Exiting,   // the officer gets out
  ToSuspect, // the officer walks up to the next suspect
  Escort,    // the suspect walks with the officer to the car
  Boarding,  // the suspect gets in the back
  Return,    // the officer gets back in
  Leaving    // drives off
};

constexpr uint64_t kMaxPassengers = 0xEA19D1F9563AA0E3ull;
constexpr uint64_t kDoorOpen = 0x5B98DBEDAAF31C6Dull, kDoorShut = 0xE02F15F695C3DB46ull;
constexpr double kDriveLimit = 120.0; // not there by then: brought in close to you
// Code 3: lights and siren, expedited. Fast and pushing through traffic, slowing only for the last stretch.
constexpr float kCode3Speed = 26.f; // as backup's Code 3 units
constexpr int kCode3Style = 0x4018023F; // theirs too: overtakes, brakes for what it can't get round

Stage g_stage = Stage::None;
Ped g_driver;
Vehicle g_car;
Vehicle g_follow; // the ambulance it goes to hospital behind
bool g_spawned = false;
bool g_fromBackup = false;   // a backup unit on scene took the job
std::vector<Ped> g_partners; // that unit's other officers (they ride along)
int g_blip = 0;
std::vector<Ped> g_load;
std::vector<Ped> g_boarded; // seated in the transport car: only these go to jail
double g_requestedAt = 0;
size_t g_next = 0; // the suspect being escorted
double g_deadline = 0, g_nextTask = 0, g_stageStart = 0;
Vector3 g_leaveFrom{};
float g_bestDistance = 1e9f;
double g_progressAt = 0;
Vector3 g_parkAt{};        // the curb beside you where the car stops
bool g_hasPark = false;
fleet::Drive g_drive;      // its drive to you
offroad::Ride g_off;       // its way to a place off the road
approach::Ride g_ride;     // the same, along the road you came by when your car stands at the roadside
double g_slowSince = 0;    // the car has been (nearly) still since
bool g_altStyle = false;   // switched to the more aggressive driving style after getting stuck

// In your view: on screen and within 300 m (a step done for someone, or the car taken away, happens out of it).
bool seen(const Entity& e)
{
  float x = 0, y = 0;
  return game::exists(e) && game::distTo(e) < 300.f && game::screenPos(game::pos(e), &x, &y) && x > 0.f && x < 1.f &&
         y > 0.f && y < 1.f;
}
int g_exitTries = 0;
double g_outAt = 0; // a suspect in your car was told to get out at
int g_outTries = 0;
bool g_askedStop = false;

// Sitting in your car (not the transport's).
bool inYours(const Ped& p)
{
  return game::inVehicle(p) && game::vehicleOf(p) != g_car && game::vehicleOf(p) == contacts::lastVehicle();
}

// Driving off (as the tow truck does, tow.cpp): with the traffic but steering round what stands in its lane. The
// game's default style only stops behind it, and a unit that had parked behind your car sat there until it was taken
// out of the world.
constexpr int kLeaveStyle = 0x001040BF, kLeaveStuck = 0x4018023F;
constexpr uint64_t kForwardSpeed = 0x60ED09180606D50Bull; // SET_VEHICLE_FORWARD_SPEED (as the tow truck backs up)
int g_leaveStalls = 0;
double g_reverseUntil = 0;

void setStage(Stage s, double now, double limit)
{
  g_stage = s;
  g_stageStart = now;
  g_deadline = now + limit;
  g_nextTask = now;
}

void collect(const char* how)
{
  int n = 0;
  for (Ped p : g_boarded)
  {
    if (!game::exists(p) || game::dead(p) || !contacts::inCustody(p))
      continue;
    persona::identify(p); // fingerprinted at the jail
    const std::string who = persona::name(p);
    core::log("transport: %s collected (%s), %d charge(s)", who.c_str(), how, int(persona::charges(p).size()));
    court::file(who, persona::charges(p), persona::of(p).priorArrests, persona::proof(p));
    {
      std::string charges;
      for (const std::string& ch : persona::charges(p))
        charges += (charges.empty() ? "" : ",") + api::json(ch);
      api::emit("lpdfr.ped.booked", core::fmt("{\"name\":%s,\"charges\":[%s],\"how\":\"transport\"}",
                                              api::json(who).c_str(), charges.c_str()));
    }
    criminals::booked(p, persona::charges(p));
    career::booked(persona::charges(p));
    contacts::handOver(p);
    if (seen(p))
      game::release(p); // out of time and still in your view: they ride on in the car, which is only let go too
    else
      game::removePed(p);
    duty::countArrest();
    ++n;
  }
  if (n)
    core::notify(n == 1 ? "Transport: %d suspect booked into jail. Arrest counted."
                        : "Transport: %d suspects booked into jail. Arrests counted.",
                 n);
  g_load.clear();
  g_boarded.clear();
}

// An officer of the unit back to the game: taken away where you can't see it, else left to go their own way.
void letGo(Ped& p, bool ours, bool hidden)
{
  game::unclaim(p);
  if (!game::exists(p))
    return;
  if (game::dead(p))
  {
    game::noteCasualty(p);
    game::release(p);
  }
  else if (ours && (hidden || !seen(p)))
    game::removePed(p);
  else
  {
    game::ignoreWorld(p, false);
    if (!game::inVehicle(p))
      game::wander(p);
    game::release(p);
  }
}

void releaseCar()
{
  game::blipRemove(g_blip);
  // Ours goes out of the world only where you can't see it, and never the car you are in or drove last: that and
  // anything in your view is only let go.
  const bool yours = game::exists(g_car) && (game::myVehicle() == g_car || contacts::lastVehicle() == g_car);
  const bool hidden = game::exists(g_car) && fleet::held(g_car); // still being built: nobody can see it or its crew
  const bool remove = g_spawned && !yours && (hidden || !seen(g_car));
  if (game::exists(g_car))
  {
    game::siren(g_car, false);
    elights::keep(g_car, false);
    game::indicators(g_car, false, false);
    // Left in your view with its officer at the wheel: it drives on.
    if (!remove && !yours && game::exists(g_driver) && !game::dead(g_driver) && game::inVehicle(g_driver) &&
        game::vehicleOf(g_driver) == g_car)
    {
      game::resumeDriving(g_driver, g_car);
      game::indicators(g_car, false, false);
    }
  }
  for (Ped& p : g_partners)
    letGo(p, g_spawned, hidden);
  g_partners.clear();
  g_fromBackup = false;
  letGo(g_driver, g_spawned, hidden);
  if (remove)
    game::removeVehicle(g_car);
  else if (game::exists(g_car))
    game::release(g_car);
  g_driver = Ped{};
  g_car = Vehicle{};
  g_spawned = false;
}

Vector3 loadCentre()
{
  for (const Ped& p : g_load)
    if (game::exists(p))
      return game::pos(p);
  return game::pos(game::me());
}

bool roadNear(Vector3 around, float distance, Vector3* out, float* heading)
{
  return fleet::roadNear(around, distance, out, heading);
}

bool curbNear(Vector3 around, Vector3* out)
{
  return fleet::curbNear(around, out);
}

// Where to look for a place at the curb: by the suspects; for those in your car, a length or two behind it.
Vector3 parkBy()
{
  for (const Ped& p : g_load)
    if (game::exists(p))
      return inYours(p) ? game::offset(game::vehicleOf(p), 0.f, -11.f, 0.f) : game::pos(p);
  return loadCentre();
}

Vector3 parkTarget()
{
  return g_hasPark ? g_parkAt : loadCentre();
}

void openRearDoor(bool open)
{
  if (!game::exists(g_car))
    return;
  // Doors 2 and 3 are the rear left and right.
  for (int door : {3, 2})
    if (open && game::has(kDoorOpen))
      VEHICLE::SET_VEHICLE_DOOR_OPEN(g_car, door, FALSE, FALSE);
    else if (!open && game::has(kDoorShut))
      VEHICLE::SET_VEHICLE_DOOR_SHUT(g_car, door, FALSE);
}

// An officer of your department in a patrol car, out of sight on a road near you.
bool spawnUnit(Vector3 around)
{
  Vector3 at;
  float heading = 0.f;
  if (!backup::spotOnItsRoad(&at, &heading) && !fleet::awaySpot(around, 110.f, 170.f, 70.f, &at, &heading) && !roadNear(around, 110.f, &at, &heading) &&
      !roadNear(around, 60.f, &at, &heading))
  {
    core::log("transport: no road found to bring a car in on");
    return false;
  }
  // A real patrol car: the model with one of its police presets (light bar, sirens, livery).
  Vehicle car =
      fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), duty::departmentCode(),
                                               duty::department().find("Sheriff") != std::string::npos),
                          at, heading, duty::departmentKey(), duty::departmentCode());
  if (!game::exists(car))
  {
    core::log("transport: no patrol car model could be made");
    return false;
  }
  // Hidden and held where it was made until its parts are all on: it doesn't drive off half built.
  fleet::holdUntilBuilt(car);
  Ped officer = fleet::spawnPed(duty::streetOfficers(duty::departmentCode(), false),
                                      game::offset(car, -2.5f, 0.f, 0.f), heading);
  if (!game::exists(officer))
  {
    core::log("transport: no officer model could be made");
    game::removeVehicle(car);
    return false;
  }
  game::seatIn(officer, car, -1);
  g_car = car;
  g_driver = officer;
  g_spawned = true;
  core::log("transport: unit made on the road %.0f m away", game::dist2d(at, around));
  return true;
}

bool recruitUnit()
{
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
    // A car with a back seat (not a bike, boat or helicopter with no room).
    if (game::has(kMaxPassengers) && VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) < 3)
      continue;
    const float dist = game::distTo(v);
    if (dist < bestD)
      bestD = dist, best = v;
  }
  if (!game::exists(best))
    return false;
  g_car = best;
  g_driver = game::driverOf(best);
  g_spawned = false;
  return true;
}

int rearSeat(size_t index)
{
  static const int seats[] = {2, 1}; // the curb side (rear right) first
  for (size_t i = 0; i < 2; ++i)
  {
    const int s = seats[(index + i) % 2];
    if (game::seatFree(g_car, s))
      return s;
  }
  return -1;
}

void finishAll(const char* how)
{
  collect(how);
  releaseCar();
  g_stage = Stage::None;
  g_follow = Vehicle{};
}

// With the traffic, steering round what stands in its lane; the overtaking style once it has stood still.
void driveOff()
{
  // Going to hospital with a prisoner in the ambulance: behind it.
  const Ped lead = game::exists(g_follow) ? game::driverOf(g_follow) : Ped{};
  if (game::exists(lead))
  {
    game::siren(g_car, true);
    elights::keep(g_car, true);
    game::driveFollow(g_driver, g_car, lead, 24.f, game::drive::kRushed, 8.f);
    return;
  }
  const int style = g_leaveStalls > 0 ? kLeaveStuck : kLeaveStyle;
  offroad::seeOff("transport", g_driver, g_car, 14.f, style);
  PED::SET_PED_KEEP_TASK(g_driver, TRUE);
}

// Nothing and nobody just behind the car (you, another unit, a prisoner).
bool clearBehind()
{
  const Vector3 back = game::offset(g_car, 0.f, -5.5f, 0.f); // 3 m behind its bumper
  if (game::dist2d(game::pos(game::me()), back) < 4.5f)
    return false;
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine) && mine != g_car && game::dist2d(game::pos(mine), back) < 5.f)
    return false;
  for (const Vehicle& v : game::nearbyVehicles(95.f, 48))
    if (v != g_car && game::dist2d(game::pos(v), back) < 5.f)
      return false;
  for (const Ped& p : game::nearbyPeds(95.f, 64))
    if (!game::inVehicle(p) && game::dist2d(game::pos(p), back) < 3.5f)
      return false;
  return true;
}

void depart(double now)
{
  openRearDoor(false);
  g_leaveStalls = 0;
  g_reverseUntil = 0;
  g_slowSince = 0;
  game::indicators(g_car, true, false); // signal out of the curb
  const Vehicle car = g_car;
  radio::later(4.0, [car] {
    game::indicators(car, false, false);
  });
  // Lift the roadside halt it was parked with, engine on, drive on (kept after it's no longer ours).
  // The backup unit's partner rides along in front: they were told to get in when the driver was (the Return stage
  // waits for them); one who still isn't aboard is seated only where you can't see it, and otherwise stays behind
  // (taken out of the world with the unit once it has gone).
  for (const Ped& p : g_partners)
    if (game::exists(p) && !game::dead(p) && !(game::inVehicle(p) && game::vehicleOf(p) == g_car) && !seen(p))
      game::seatIn(p, g_car, 0);
  game::resumeDriving(g_driver, g_car);
  driveOff();
  g_leaveFrom = game::pos(g_car);
  setStage(Stage::Leaving, now, 45.0);
  core::log("transport: leaving with %d, driving style %08X", int(g_boarded.size()), unsigned(kLeaveStyle));
  if (g_boarded.empty())
  {
    core::notify("The transport unit goes back to patrol.");
    return;
  }
  core::notify("The transport unit is leaving with %d suspect%s.", int(g_boarded.size()), g_boarded.size() == 1 ? "" : "s");
  radio::unit("Transport unit", core::fmt("Transport unit, en route to county jail with %d.", int(g_boarded.size())));
}

// Those waiting for it (and anyone in its car) are yours again: they stop where they are, and contacts has them.
void handBack()
{
  for (const Ped& p : g_load)
    if (game::exists(p) && !game::dead(p) && contacts::inCustody(p))
    {
      if (game::inVehicle(p) && game::vehicleOf(p) == g_car && game::myVehicle() != g_car)
        game::leaveVehicle(p);
      else if (!game::inVehicle(p))
      {
        game::clearTasks(p, false);
        game::standStill(p, -1);
      }
      contacts::hold(p, 2.0);
    }
  g_load.clear();
  g_boarded.clear();
  g_next = 0;
}

// Nobody to take after all: the officers get back in and drive off (the car used to vanish where it stood).
void sendBack(double now)
{
  handBack();
  game::blipRemove(g_blip);
  game::siren(g_car, false);
  elights::keep(g_car, false);
  if (!(game::inVehicle(g_driver) && game::vehicleOf(g_driver) == g_car))
    game::enterVehicle(g_driver, g_car, -1, 1.f);
  for (const Ped& p : g_partners)
    if (game::exists(p) && !game::dead(p) && !(game::inVehicle(p) && game::vehicleOf(p) == g_car))
      game::enterVehicle(p, g_car, 0, 1.f);
  setStage(Stage::Return, now, 18.0);
  core::log("transport: sent back empty");
}
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g_stage != Stage::None)
    return core::notify("A transport unit is already on its way.");
  // Those standing with you, then those in your car (the officer gets them out of it).
  g_load = contacts::custodyOnFoot();
  const std::vector<Ped> seated = contacts::custodyInCar();
  g_load.insert(g_load.end(), seated.begin(), seated.end());
  // Those the medics have: the unit comes for them too, and follows the ambulance if that's how they go.
  const std::vector<Ped> ill = backup::medicPrisoners();
  g_load.insert(g_load.end(), ill.begin(), ill.end());
  g_follow = Vehicle{};
  g_outAt = 0;
  g_outTries = 0;
  g_askedStop = false;
  if (g_load.empty() && backup::hospitalRun())
    return core::notify("Your prisoner is on the way to hospital with a police car already.");
  if (g_load.empty())
    return core::notify(contacts::custodyCount() ? "The cuffs are still going on: call transport again in a moment."
                                                 : "Nobody is in custody.");
  const double now = core::now();
  radio::chirp();
  // A backup unit already on scene takes them: no car has to come.
  g_fromBackup = backup::lendForTransport(&g_car, &g_driver, &g_partners);
  if (g_fromBackup)
  {
    g_spawned = true; // made by LPDFR: taken out of the world once it's gone
    if (game::inVehicle(g_driver) && game::vehicleOf(g_driver) != g_car)
      game::leaveVehicle(g_driver);
    else if (!game::inVehicle(g_driver) && game::distTo(g_car) > 35.f)
      game::enterVehicle(g_driver, g_car, -1, 2.f);
  }
  if (!g_fromBackup && !recruitUnit() && !spawnUnit(loadCentre()))
  {
    core::notify("Dispatch: no transport unit available right now. Book the suspects yourself.");
    radio::say(core::fmt("%s, negative, no transport available at this time.", radio::callsignSpoken().c_str()));
    g_load.clear();
    return;
  }
  // As many as the back seat holds; the rest wait with you for the next transport.
  int room = 0;
  for (int s : {1, 2})
    room += game::seatFree(g_car, s) ? 1 : 0;
  room = std::max(1, room);
  if (int(g_load.size()) > room)
  {
    g_load.resize(size_t(room));
    core::notify("The transport car takes %d; call another for the rest.", room);
  }
  g_boarded.clear();
  g_exitTries = 0;
  g_requestedAt = now;
  game::claim(g_driver);
  game::keep(g_car);
  game::keep(g_driver);
  game::ignoreWorld(g_driver, true);
  for (const Ped& p : g_load)
    if (!game::inVehicle(p)) // (those in your car stay sitting)
    {
      game::clearTasks(p, false);
      game::standStill(p, -1); // wait where they are for the car
    }
  core::log("transport: called for %d, %d of them in your car", int(g_load.size()),
            int(std::count_if(g_load.begin(), g_load.end(), inYours)));
  g_hasPark = curbNear(parkBy(), &g_parkAt);
  g_drive.reset();
  g_ride = approach::Ride{};
  g_off = offroad::Ride{};
  g_slowSince = 0;
  g_altStyle = false;
  g_blip = game::blipAdd(game::pos(g_car), "blip_style_cop_persistent", "blip_car");
  game::blipColour(g_blip, {"color_white"}); // prisoner transport: white
  game::blipScale(g_blip, 1.3f);
  if (g_fromBackup)
  {
    g_next = 0;
    g_bestDistance = 1e9f;
    g_progressAt = now;
    // On scene already: the officer goes straight to the prisoners (the car comes to them first if it's far).
    if (game::inVehicle(g_driver))
    {
      g_drive.steer(g_driver, g_car, parkTarget(), 12.f, game::drive::kNormal, 4.f, now);
      setStage(Stage::Driving, now, 60.0);
    }
    else
      setStage(Stage::ToSuspect, now, 25.0);
    core::notify("Backup will transport: the officers put your prisoner%s in their car.", g_load.size() == 1 ? "" : "s");
    radio::say(core::fmt("Copy %s, the unit on scene will transport.", radio::callsignSpoken().c_str()));
    return;
  }
  game::siren(g_car, true);
  elights::keep(g_car, true);
  if (!fleet::held(g_car)) // a car still being built gets its drive once it's whole (the Driving stage)
    g_drive.steer(g_driver, g_car, parkTarget(), kCode3Speed, kCode3Style, 4.f, now);
  g_next = 0;
  g_bestDistance = 1e9f;
  g_progressAt = now;
  setStage(Stage::Driving, now, 120.0);
  const float d = game::distTo(g_car);
  core::notify("Dispatch: a transport unit is responding Code 3, lights and siren, %s away.",
               core::distance(d).c_str());
  const int minutes = std::max(1, int(d / 750.f));
  radio::say(core::fmt("Copy %s, transport unit responding code three to your location in %s, E T A %d minute%s.",
                       radio::callsignSpoken().c_str(), radio::district(loadCentre()).c_str(), minutes,
                       minutes == 1 ? "" : "s"));
}

bool busy()
{
  return g_stage != Stage::None;
}

void call()
{
  radio::call("I need a transport unit at my location.", [] { request(); });
}

bool canCancel()
{
  return g_boarded.empty() && !g_load.empty() &&
         (g_stage == Stage::Driving || g_stage == Stage::Exiting || g_stage == Stage::ToSuspect || g_stage == Stage::Escort);
}

void cancel()
{
  if (!canCancel() || !game::exists(g_car) || !game::exists(g_driver) || game::dead(g_driver))
    return;
  core::notify("Transport cancelled: your prisoners stay with you.");
  radio::say(core::fmt("Copy %s, transport is cancelled.", radio::callsignSpoken().c_str()));
  sendBack(core::now());
}

// Booked without a ride in the transport car (the hospital run: their escort sees to it).
void book(const Ped& p, const char* how)
{
  persona::identify(p);
  const std::string who = persona::name(p);
  const std::vector<std::string> list = persona::charges(p);
  core::log("booked: %s (%s), %d charge(s)", who.c_str(), how, int(list.size()));
  court::file(who, list, persona::of(p).priorArrests, persona::proof(p));
  std::string text;
  for (const std::string& ch : list)
    text += (text.empty() ? "" : ",") + api::json(ch);
  api::emit("lpdfr.ped.booked", core::fmt("{\"name\":%s,\"charges\":[%s],\"how\":%s}", api::json(who).c_str(),
                                          text.c_str(), api::json(how).c_str()));
  criminals::booked(p, list);
  career::booked(list);
  contacts::handOver(p);
  duty::countArrest();
}

// The ambulance has the only one it came for: it follows them to hospital instead.
bool escort(const Vehicle& ambulance, const std::vector<Ped>& patients)
{
  if (g_stage == Stage::None || g_stage == Stage::Leaving || !g_boarded.empty() || !game::exists(g_car) ||
      !game::exists(g_driver) || game::dead(g_driver))
    return false;
  std::vector<Ped> rest = g_load;
  for (const Ped& p : patients)
    rest.erase(std::remove(rest.begin(), rest.end(), p), rest.end());
  if (!rest.empty() || rest.size() == g_load.size())
    return false;
  g_load.clear();
  g_next = 0;
  g_follow = ambulance;
  sendBack(core::now());
  return true;
}

bool carrying(const Ped& p)
{
  if (g_stage == Stage::None)
    return false;
  if (std::find(g_boarded.begin(), g_boarded.end(), p) != g_boarded.end())
    return true;
  // Still waiting for (or being walked by) the officer.
  for (size_t i = g_next; i < g_load.size(); ++i)
    if (g_load[i] == p)
      return g_stage != Stage::Leaving;
  return false;
}

void tick(double now)
{
  if (g_stage == Stage::None)
    return;
  for (size_t i = 0; i < g_load.size();)
  {
    const Ped p = g_load[i];
    if (game::exists(p) && !game::dead(p) && contacts::inCustody(p))
    {
      ++i;
      continue;
    }
    g_load.erase(g_load.begin() + long(i));
    g_boarded.erase(std::remove(g_boarded.begin(), g_boarded.end(), p), g_boarded.end());
    if (i < g_next)
      --g_next; // someone already seated: the next one keeps their place
    else if (i == g_next && (g_stage == Stage::Escort || g_stage == Stage::Boarding))
      setStage(Stage::ToSuspect, now, 25.0); // the one being escorted is gone: on to the next
  }
  // You took the car: whoever is in it is in your car now, and yours to book.
  if (game::exists(g_car) && game::myVehicle() == g_car)
  {
    core::notify(g_load.empty() ? "You took the transport car." : "You took the transport car: the prisoners are yours to book.");
    core::log("transport: you took its car, called off");
    handBack();
    releaseCar();
    g_stage = Stage::None;
    return;
  }
  if (!game::exists(g_car) || !game::exists(g_driver) || game::dead(g_driver))
  {
    const bool down = game::exists(g_driver) && game::dead(g_driver);
    // (Gone from the world on its way to jail, not killed: that is as good as there.)
    if (g_stage == Stage::Leaving && !down)
      finishAll("transport car");
    else
    {
      if (g_load.empty())
        core::notify(down ? "The transport officer is down!" : "Dispatch: the transport unit is gone.");
      else if (down)
        core::notify("The transport officer is down! Your prisoners are yours again.");
      else
        core::notify("Dispatch: the transport unit can't make it. Book the suspects yourself.");
      core::log("transport: %s, called off", down ? "its driver is dead" : "its car or driver is gone");
      handBack();
      releaseCar();
      g_stage = Stage::None;
    }
    return;
  }
  if (g_load.empty() && g_stage != Stage::Leaving && g_stage != Stage::Return)
  {
    core::notify("Transport cancelled: nobody left to pick up.");
    sendBack(now);
    return;
  }
  game::blipMove(g_blip, game::pos(g_car));
  const Ped officer = g_driver;
  if (g_next > g_load.size())
    g_next = g_load.size();

  switch (g_stage)
  {
  case Stage::Driving:
  {
    if (fleet::held(g_car))
    {
      // Still being built out of sight: no drive task yet, and the time it takes isn't counted against it.
      g_requestedAt = now;
      g_progressAt = now;
      g_deadline = std::max(g_deadline, now + 40.0);
      g_nextTask = now;
      g_slowSince = 0;
      break;
    }
    const float d = game::dist(game::pos(g_car), parkTarget());
    const float dSuspects = game::dist(game::pos(g_car), loadCentre());
    if (d < g_bestDistance - 8.f)
      g_bestDistance = d, g_progressAt = now;
    if (game::speed(g_car) < 1.f)
    {
      if (g_slowSince == 0)
        g_slowSince = now;
    }
    else
      g_slowSince = 0;
    // Your car at the roadside with the prisoners by it: up behind it (and behind the units there already).
    const Vehicle parked = dSuspects < 1e8f && game::distTo(g_load.front()) < 30.f ? backup::parkedCar() : Vehicle{};
    const bool riding = game::exists(parked) && parked != g_car &&
                        approach::drive(g_ride, "transport", officer, g_car, parked, backup::firstPlace(g_car), 24.f, true, now);
    // The prisoners off the road: by a way in found on the ground itself.
    Vector3 by{};
    offroad::Does off = offroad::Does::Not;
    if (!riding)
    {
      offroad::Where w;
      w.at = loadCentre();
      off = offroad::drive(g_off, "transport", officer, g_car, w, 8.f, now, &by);
      if (off == offroad::Does::Driving)
        g_progressAt = now, g_bestDistance = 1e9f, g_slowSince = 0, g_deadline = std::max(g_deadline, now + 30.0);
    }
    const bool offWay = off == offroad::Does::Driving || off == offroad::Does::Road;
    if (riding   ? g_ride.order.left < 1.5f || approach::queued(g_ride, now)
        : offWay ? false
                 : off == offroad::Does::There || d < 7.f || (dSuspects < 30.f && game::stopped(g_car)) ||
                       (g_off.noWay && d < 25.f && game::stopped(g_car)))
    {
      core::log("transport: there, %.0f m from the prisoners; %s", dSuspects, approach::summary(g_ride, now).c_str());
      game::haltVehicle(g_car, officer);
      game::siren(g_car, false);
      elights::keep(g_car, false);
      game::indicators(g_car, true, true); // hazards while parked
      game::leaveVehicle(officer);
      setStage(Stage::Exiting, now, 8.0);
      core::notify("The transport unit has arrived.");
      radio::unit("Transport unit", "Transport unit on scene.");
    }
    else if (now - g_requestedAt > kDriveLimit + (offWay ? 60.0 : 0.0))
    {
      // Too slow: brought in close to you, never cancelled.
      fleet::bringClose(g_car, parkTarget());
      g_requestedAt = now;
      g_progressAt = now;
      g_bestDistance = 1e9f;
      g_drive.reset();
      g_nextTask = now;
    }
    else if (g_slowSince != 0 && now - g_slowSince > 6.0 && d > 40.f && !g_altStyle)
    {
      // Sitting still in traffic: push through harder.
      g_altStyle = true;
      g_slowSince = 0;
      g_nextTask = now; // (the new way of driving is given below)
      core::log("transport: stuck, more aggressive driving");
    }
    else if (now >= g_deadline || now - g_progressAt > 25.0)
    {
      // Stuck in traffic or lost: brought in close to you (or to where the way in leaves the road).
      fleet::bringClose(g_car, off == offroad::Does::Road ? by : parkTarget());
      g_progressAt = now;
      g_bestDistance = 1e9f;
      g_deadline = now + 40.0;
      g_altStyle = false;
      g_drive.reset();
      g_nextTask = now;
    }
    else if (riding)
    {
      g_drive.reset(); // (off that road: the next drive task is given at once)
      g_slowSince = 0;
      fleet::watchDrive(g_car, officer, "transport", g_ride.order.speed, now);
    }
    else if (off == offroad::Does::Driving)
      g_drive.reset();
    else if (off == offroad::Does::Road)
    {
      const float left = game::dist2d(game::pos(g_car), by);
      g_drive.steer(officer, g_car, by, left > 90.f ? kCode3Speed : left > 45.f ? 14.f : 9.f,
                    g_altStyle ? game::drive::kRushed : kCode3Style, 4.f, now);
    }
    else if (now >= g_nextTask)
    {
      // Slower in steps over the last 90 m, to stop beside you.
      // Re-aim at the curb if the suspects moved.
      if (game::dist(loadCentre(), g_parkAt) > 45.f)
        g_hasPark = curbNear(parkBy(), &g_parkAt);
      g_drive.steer(officer, g_car, parkTarget(), d > 90.f ? kCode3Speed : d > 45.f ? 14.f : 9.f,
                    g_altStyle ? game::drive::kRushed : kCode3Style, 4.f, now);
      fleet::watchDrive(g_car, officer, "transport", g_drive.cruise, now);
      g_nextTask = now + 0.25;
    }
    break;
  }
  case Stage::Exiting:
    if (game::inVehicle(officer) && now >= g_deadline && g_exitTries < 2 && seen(g_car))
    {
      // Still in the seat with you watching: asked to get out again (twice) before being put beside the car.
      ++g_exitTries;
      game::leaveVehicle(officer);
      g_deadline = now + 6.0;
      break;
    }
    if (!game::inVehicle(officer) || now >= g_deadline)
    {
      g_exitTries = 0;
      if (game::inVehicle(officer))
        game::teleport(officer, game::offset(g_car, -2.2f, 0.f, 0.f));
      radio::react(officer, radio::Line::TransportArrive);
      openRearDoor(true);
      g_next = 0;
      setStage(Stage::ToSuspect, now, 25.0);
    }
    break;
  case Stage::ToSuspect:
  {
    if (g_next >= g_load.size())
    {
      game::enterVehicle(officer, g_car, -1, 1.f);
      for (const Ped& p : g_partners)
        if (game::exists(p) && !game::dead(p) && !(game::inVehicle(p) && game::vehicleOf(p) == g_car))
          game::enterVehicle(p, g_car, 0, 1.f);
      setStage(Stage::Return, now, g_partners.empty() ? 12.0 : 18.0);
      break;
    }
    const Ped s = g_load[g_next];
    const float d = game::dist(game::pos(officer), game::pos(s));
    if (backup::medicHas(s) &&
        std::any_of(g_load.begin() + long(g_next), g_load.end(), [](const Ped& p) { return !backup::medicHas(p); }))
    {
      g_load.erase(g_load.begin() + long(g_next)); // they ride in the ambulance: on to the others
      break;
    }
    if (backup::medicWaiting(s) || backup::medicHas(s))
    {
      g_deadline = now + 25.0; // the medics have them first
      break;
    }
    if (inYours(s))
    {
      const Vehicle yours = game::vehicleOf(s);
      const float from = game::dist(game::pos(yours), game::pos(g_car));
      if (from > 120.f || game::speed(yours) > 1.5f)
      {
        // You're driving: nobody is taken out of a moving car. You're asked to stop; drive off and you keep them.
        g_deadline = now + 25.0;
        if (from > 120.f)
        {
          core::notify("You drove off: %s stays in your car.", persona::name(s).c_str());
          core::log("transport: %s was driven off in your car", game::ref(s).c_str());
          contacts::hold(s, 2.0);
          g_load.erase(g_load.begin() + long(g_next));
        }
        else if (!g_askedStop)
        {
          g_askedStop = true;
          core::notify("Stop your car: the transport officer is here for %s.", persona::name(s).c_str());
        }
        break;
      }
      if (g_outAt == 0 && (d < 3.4f || now >= g_deadline))
      {
        // At your car: out they get.
        g_outAt = now;
        g_outTries = 0;
        game::leaveVehicle(s);
        g_deadline = now + 7.0;
        core::log("transport: %s gets out of your car (officer %.1f m away)", game::ref(s).c_str(), d);
      }
      else if (g_outAt != 0 && now >= g_deadline)
      {
        g_deadline = now + 6.0;
        if (++g_outTries < 3 || (seen(s) && g_outTries < 6))
          game::leaveVehicle(s);
        else
        {
          core::log("transport: %s wouldn't get out of your car: put beside it", game::ref(s).c_str());
          game::teleport(s, game::offset(yours, 1.9f, -0.9f, 0.f));
        }
      }
      else if (g_outAt == 0 && now >= g_nextTask)
      {
        game::goTo(officer, s, 1.2f, d > 12.f ? 2.f : 1.f);
        g_nextTask = now + 4.0;
      }
      break;
    }
    if (g_outAt != 0)
    {
      // Out of your car: they wait there for the officer.
      g_outAt = 0;
      game::standStill(s, -1);
      g_deadline = now + 15.0;
      g_nextTask = now;
    }
    if (d < 2.2f || now >= g_deadline)
    {
      // Didn't get to them: put beside them only where you can't see it. In your view the suspect is called over
      // instead (they walk to the officer and on to the car with them, which is what comes next anyway).
      if (d >= 2.2f && !seen(officer))
        game::teleport(officer, game::offset(s, 0.8f, -0.8f, 0.f));
      // The officer takes the suspect by the arm and walks them to the car.
      radio::react(officer, radio::Line::TransportOfficer);
      game::follow(s, officer, game::vec(0.5f, -0.7f, 0.f), 1.f);
      game::goTo(officer, g_car, 2.5f, 1.f);
      setStage(Stage::Escort, now, 30.0);
    }
    else if (now >= g_nextTask)
    {
      game::goTo(officer, s, 1.2f, d > 12.f ? 2.f : 1.f);
      g_nextTask = now + 4.0;
    }
    break;
  }
  case Stage::Escort:
  {
    if (g_next >= g_load.size())
    {
      setStage(Stage::ToSuspect, now, 25.0);
      break;
    }
    const Ped s = g_load[g_next];
    const bool there = game::dist(game::pos(officer), game::pos(g_car)) < 4.f &&
                       game::dist(game::pos(s), game::pos(g_car)) < 5.f;
    if (there || now >= g_deadline)
    {
      const int seat = rearSeat(g_next);
      if (seat < 0)
      {
        core::notify("No room for %s in the transport car: they stay with you.", persona::name(s).c_str());
        game::clearTasks(s, false);
        ++g_next;
        setStage(Stage::ToSuspect, now, 25.0);
        break;
      }
      // Not at the car in time: told to get in from where they are (the game walks them to the door), with more
      // time for it. Seated by hand only when the game has no such task.
      if (!game::enterVehicle(s, g_car, seat, 1.f))
        game::seatIn(s, g_car, seat);
      setStage(Stage::Boarding, now, there ? 12.0 : 22.0);
    }
    else if (now >= g_nextTask)
    {
      game::goTo(officer, g_car, 2.5f, 1.f);
      if (game::dist(game::pos(s), game::pos(officer)) > 3.f)
        game::follow(s, officer, game::vec(0.5f, -0.7f, 0.f), 1.f);
      g_nextTask = now + 4.0;
    }
    break;
  }
  case Stage::Boarding:
  {
    if (g_next >= g_load.size())
    {
      setStage(Stage::ToSuspect, now, 25.0);
      break;
    }
    const Ped s = g_load[g_next];
    bool in = game::inVehicle(s) && game::vehicleOf(s) == g_car;
    if (in || now >= g_deadline)
    {
      const int seat = rearSeat(g_next);
      if (!in && seat >= 0)
        in = game::seatIn(s, g_car, seat);
      if (in)
      {
        g_boarded.push_back(s);
        core::notify("%s is in the transport car.", persona::name(s).c_str());
      }
      else
      {
        game::clearTasks(s, false);
        core::notify("%s couldn't be put in the transport car: they stay with you.", persona::name(s).c_str());
      }
      ++g_next;
      setStage(Stage::ToSuspect, now, 25.0);
    }
    break;
  }
  case Stage::Return:
  {
    bool in = game::inVehicle(officer) && game::vehicleOf(officer) == g_car;
    const bool driverIn = in;
    for (const Ped& p : g_partners)
      in = in && (!game::exists(p) || game::dead(p) || (game::inVehicle(p) && game::vehicleOf(p) == g_car));
    if (!driverIn && now >= g_deadline && now - g_stageStart < 45.0 && (seen(officer) || seen(g_car)))
    {
      // Not at the wheel yet with you watching: told to get in again before being put there.
      game::enterVehicle(officer, g_car, -1, 1.f);
      g_deadline = now + 8.0;
      break;
    }
    if (in || now >= g_deadline)
    {
      if (!driverIn)
        game::seatIn(officer, g_car, -1);
      depart(now);
    }
    break;
  }
  case Stage::Leaving:
  {
    // Out of sight before it goes (it never vanishes in front of you: 140 m down the road it used to, in plain
    // view), or after two minutes more regardless.
    const bool away = (game::dist(game::pos(g_car), g_leaveFrom) > 140.f || game::distTo(g_car) > 160.f) && !seen(g_car);
    // (Called off while its car was still being built out of sight: nothing to drive off.)
    if (away || fleet::held(g_car) || game::distTo(g_car) > 350.f ||
        (now >= g_deadline && !seen(g_car) && (game::distTo(g_car) > 40.f || now >= g_deadline + 60.0)) ||
        now >= g_deadline + 120.0)
    {
      core::log("transport: gone %.0f s after it left, %.0f m from you%s", now - g_stageStart, game::distTo(g_car),
                seen(g_car) ? ", in your view (out of time: only let go)" : "");
      finishAll("transport car");
      break;
    }
    if (g_reverseUntil != 0)
    {
      // Backing up from what it is stuck behind, stopped at once when something comes up behind it.
      if (now < g_reverseUntil && clearBehind())
      {
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_car, -3.f, FALSE);
        break;
      }
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_car, 0.f, FALSE);
      g_reverseUntil = 0;
      g_nextTask = now + 4.0;
      driveOff();
      break;
    }
    if (offroad::leaving(g_car))
    {
      g_slowSince = 0; // off the road: steered back to it first
      g_nextTask = now + 3.0;
      break;
    }
    // The lane ahead of it kept clear for the first half minute (out of your view, as ever).
    if (now - g_stageStart < 30.0)
      clearway::routeFor(clearway::kUnits, game::pos(g_car), game::offset(g_car, 0.f, 45.f, 0.f), false, false);
    if (game::speed(g_car) >= 1.f)
      g_slowSince = 0;
    else if (g_slowSince == 0)
      g_slowSince = now;
    // Standing still: at once near where it loaded, further on only after 15 s (it may be waiting at a light).
    const bool closeBy = game::dist(game::pos(g_car), g_leaveFrom) < 60.f;
    if (now >= g_nextTask && now - g_stageStart > 3.0 && g_slowSince != 0 && now - g_slowSince > (closeBy ? 1.0 : 15.0))
    {
      ++g_leaveStalls;
      g_nextTask = now + (g_leaveStalls < 5 ? 4.0 : 12.0);
      if (!(game::inVehicle(officer) && game::vehicleOf(officer) == g_car))
        game::seatIn(officer, g_car, -1);
      if (g_leaveStalls == 1)
        game::unhalt(officer, g_car); // whatever still holds it from the boarding; once, not at every try
      if (g_leaveStalls % 3 == 2 && game::has(kForwardSpeed) && clearBehind())
      {
        game::clearTasks(officer, false);
        g_reverseUntil = now + 1.6;
        if (g_leaveStalls <= 5)
          core::log("transport: stuck on its way out: backing up, then off again");
        break;
      }
      if (g_leaveStalls <= 5)
        core::log("transport: standing still on its way out (%.0f m from where it loaded): sent off again with driving "
                  "style %08X",
                  game::dist(game::pos(g_car), g_leaveFrom), unsigned(kLeaveStuck));
      driveOff();
    }
    break;
  }
  case Stage::None:
    break;
  }
}

void clear()
{
  // Anyone already sitting in the transport car stays in your custody: put them beside it before the car
  // is released or removed.
  int moved = 0;
  for (const Ped& p : g_load)
    if (game::exists(p) && game::exists(g_car) && game::inVehicle(p) && game::vehicleOf(p) == g_car)
    {
      // (In your view they get out by themselves.)
      if (seen(g_car))
        game::leaveVehicle(p);
      else
        game::teleport(p, game::offset(g_car, -2.5f, -1.f - float(moved), 0.f));
      ++moved;
    }
  if (moved && g_stage != Stage::None)
    core::notify("Transport cancelled: %d suspect%s taken back out of the car.", moved, moved == 1 ? "" : "s");
  releaseCar();
  g_load.clear();
  g_boarded.clear();
  g_stage = Stage::None;
}

std::string hudLine()
{
  switch (g_stage)
  {
  case Stage::Driving:
    return "Transport unit en route  " + core::distance(game::exists(g_car) ? game::distTo(g_car) : 0.f);
  case Stage::Exiting:
  case Stage::ToSuspect:
  case Stage::Escort:
  case Stage::Boarding:
  case Stage::Return:
    if (g_load.empty())
      return "Transport unit leaving";
    return core::fmt("Transport officer loading suspects  %d / %d", int(std::min(g_next, g_load.size())),
                     int(g_load.size()));
  case Stage::Leaving:
    return "Transport unit leaving";
  case Stage::None:
    break;
  }
  return std::string();
}
}
