// Transport: a unit with two officers drives to you. Each of them takes one of the prisoners in your custody by the arm and
// walks them to the car (out of yours first, when they sit in it), both at the same time, one to each back door, and off they
// go to jail. A car takes two: with more prisoners than that more units come by themselves, one car for every two. Units of
// your backup already on scene do it when there are any; when their car stands further off the driver goes and gets it first,
// while the other officer stays with the prisoners. Otherwise a police car on patrol nearby is sent, or one is made on a road
// out of sight. They only ever use their own car.
// Every step has a time limit: a step that doesn't happen in game (a blocked door, a ped that won't walk) is done for them, so
// a transport always finishes.
#include "api.h"
#include "arrestscene.h"
#include "clearway.h"
#include "crewload.h"
#include "escort.h"
#include "evidence.h"
#include "onfoot.h"
#include "police.h"
#include "radio.h"
#include "approach.h"
#include "offroad.h"
#include "fleet.h"
#include "seatrules.h"

#include <memory>

namespace transport
{
namespace
{
enum class Stage
{
  Fetch,   // their car stands further off: the driver goes to get it, the other one stays with the prisoners
  Driving, // the car is on its way to you
  Exiting, // the officers get out
  Loading, // each of them walks a prisoner to the car and puts them in the back
  Return,  // the officers get back in
  Leaving, // drives off
  Done
};

constexpr uint64_t kMaxPassengers = 0xEA19D1F9563AA0E3ull;
constexpr uint64_t kDoorOpen = 0x5B98DBEDAAF31C6Dull, kDoorShut = 0xE02F15F695C3DB46ull;
constexpr double kDriveLimit = 120.0; // not there by then: brought in close to you
// Code 3: lights and siren, expedited. Fast and pushing through traffic, slowing only for the last stretch.
constexpr float kCode3Speed = 26.f; // as backup's Code 3 units
constexpr int kCode3Style = 0x4018023F; // theirs too: overtakes, brakes for what it can't get round
// Driving off (as the tow truck does, tow.cpp): with the traffic but steering round what stands in its lane. The
// game's default style only stops behind it, and a unit that had parked behind your car sat there until it was taken
// out of the world.
constexpr int kLeaveStyle = 0x001040BF, kLeaveStuck = 0x4018023F;
constexpr uint64_t kForwardSpeed = 0x60ED09180606D50Bull; // SET_VEHICLE_FORWARD_SPEED (as the tow truck backs up)
constexpr float kDoorWalk = 9.f;       // this near the car: straight to the door
constexpr double kLoadLimit = 240.0;   // loading for longer than this: off with those who are in
constexpr size_t kMostCars = 4;

// In your view: on screen and within 300 m (a step done for someone, or the car taken away, happens out of it).
bool seen(const Entity& e)
{
  float x = 0, y = 0;
  return game::exists(e) && game::distTo(e) < 300.f && game::screenPos(game::pos(e), &x, &y) && x > 0.f && x < 1.f &&
         y > 0.f && y < 1.f;
}

crewload::Spot flat(Vector3 p)
{
  return {p.x, p.y};
}

// What an officer is doing for the prisoner they see to.
enum class Step
{
  Free,
  ToThem, // walks up to them
  Walk,   // brings them to the car
  Board,  // they get in
  Back    // nobody left for this one: back in the car
};

struct Hand
{
  Ped ped;
  int own = -1; // their own seat
  Step step = Step::Free;
  Ped who;      // the prisoner
  int seat = 0; // ...and the one they get
  double since = 0, deadline = 0, next = 0, nearSince = 0;
  double outAt = 0; // a prisoner in your car was told to get out at
  int outTries = 0, boardTries = 0;
  bool atDoor = false; // walks to the door itself now (before: to the car)
  double wrongAt = -1e9;
};

struct Job
{
  Ped ped;
  bool aboard = false; // seated in the transport car: only these go to jail
  bool filed = false;  // the arrest is on file: they're the jail's from then on
};

double g_saidAt = -1e9; // an officer spoke to a prisoner (not both at once)
int g_number = 0;

// One car with its officers and who they came for.
struct Run
{
  int id = ++g_number;
  Stage stage = Stage::Driving;
  Vehicle car;
  Vehicle ambulance; // it follows this one to hospital
  std::vector<Hand> crew; // the driver first
  std::vector<Job> jobs;
  bool spawned = false, fromBackup = false, fetched = false;
  int blip = 0;
  double requestedAt = 0, deadline = 0, nextTask = 0, stageStart = 0;
  Vector3 leaveFrom{};
  float bestDistance = 1e9f;
  double progressAt = 0;
  Vector3 parkAt{}; // the curb beside you where the car stops
  bool hasPark = false;
  fleet::Drive drive;  // its drive to you
  offroad::Ride off;   // its way to a place off the road
  approach::Ride ride; // the same, along the road you came by when your car stands at the roadside
  double slowSince = 0;  // the car has been (nearly) still since
  bool altStyle = false; // switched to the more aggressive driving style after getting stuck
  int exitTries = 0, leaveStalls = 0;
  bool askedStop = false;
  double reverseUntil = 0, watchAt = 0, illAt = 0;

  Ped driver() const { return crew.empty() ? Ped{} : crew.front().ped; }
  int aboard() const
  {
    return int(std::count_if(jobs.begin(), jobs.end(), [](const Job& j) { return j.aboard; }));
  }
  bool has(const Ped& p) const
  {
    return std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return j.ped == p; });
  }
  bool inside(const Ped& p) const { return game::inVehicle(p) && game::vehicleOf(p) == car; }
  // Still at it for you: not one that only drives off (with them, or sent back with nobody).
  bool working() const { return stage != Stage::Leaving && stage != Stage::Done && !(stage == Stage::Return && jobs.empty()); }
  // Prisoners in it, or waiting for it, that are still yours.
  bool hasYours() const
  {
    return std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !j.filed; });
  }
  // Sitting in your car (not in this one).
  bool inYours(const Ped& p) const
  {
    return game::inVehicle(p) && game::vehicleOf(p) != car && game::vehicleOf(p) == contacts::lastVehicle();
  }

  void setStage(Stage s, double now, double limit)
  {
    stage = s;
    stageStart = now;
    deadline = now + limit;
    nextTask = now;
  }

  void file(std::vector<std::string>* names);
  void releaseCar();
  void finish();
  Vector3 loadCentre() const;
  void choosePlace();
  Vector3 parkTarget() const { return hasPark ? parkAt : loadCentre(); }
  void rearDoors(bool open);
  bool spawnUnit(Vector3 around);
  bool recruitUnit(int prisoners);
  Vector3 doorSpot(int seat) const;
  bool seatOpen(int seat) const;
  int room() const;
  void driveOff();
  bool clearBehind() const;
  void toSeats(double now);
  void depart(double now);
  void handBack();
  void sendBack(double now);
  void start(double now);
  void keepWatch(double now);
  void drop(const Ped& p);
  void free(Hand& h);
  bool astray(Hand& h, double now);
  void shareOut(double now);
  void toDoor(Hand& h, double now);
  void handStep(Hand& h, double now);
  void fetchTick(double now);
  void driveTick(double now);
  void exitTick(double now);
  void loadTick(double now);
  void returnTick(double now);
  void leaveTick(double now);
  void tick(double now);
};
std::vector<std::unique_ptr<Run>> g_runs;

// More cars called for, sent one after the other.
struct Order
{
  std::vector<Ped> who;
  double at = 0;
};
std::vector<Order> g_orders;

// The arrests of those in the car go on file, and they're no longer yours: as it pulls away, or when your shift ends before
// that. (They stay in the list, for ridesOn when the car is let go.)
void Run::file(std::vector<std::string>* names)
{
  for (Job& j : jobs)
  {
    const Ped p = j.ped;
    if (j.filed || !j.aboard || !game::exists(p) || game::dead(p) || !contacts::inCustody(p))
      continue;
    j.filed = true;
    persona::identify(p); // fingerprinted at the jail
    const std::string who = persona::name(p);
    core::log("transport %d: %s (%s) is booked, %d charge(s)", id, game::ref(p).c_str(), who.c_str(), int(persona::charges(p).size()));
    court::file(who, persona::charges(p), persona::of(p).priorArrests, persona::proof(p), persona::conduct(p).filmed,
                evidence::handIn(p));
    {
      std::string charges;
      for (const std::string& ch : persona::charges(p))
        charges += (charges.empty() ? "" : ",") + api::json(ch);
      api::emit("lpdfr.ped.booked", core::fmt("{\"name\":%s,\"charges\":[%s],\"how\":\"transport\"}",
                                              api::json(who).c_str(), charges.c_str()));
    }
    criminals::booked(p, persona::charges(p));
    career::booked(persona::charges(p), who);
    contacts::handOver(p);
    duty::countArrest();
    game::keep(p); // (ours until the car is gone)
    game::claim(p);
    game::ignoreWorld(p, true);
    names->push_back(who);
  }
}

void tellBooked(const std::vector<std::string>& names)
{
  if (names.size() == 1)
    core::notify("%s is on the way to jail. Arrest counted.", names.front().c_str());
  else if (!names.empty())
    core::notify("%d suspects are on the way to jail. Arrests counted.", int(names.size()));
}

// Booked, but their car was let go in your view: they stay in it until you look away.
std::vector<Ped> g_riders;

// Somebody booked, once their car is let go: out of the world where you can't see it. FALSE: not yet, you're looking.
bool takenAway(Ped p)
{
  if (game::exists(p) && !game::dead(p) && seen(p))
    return false;
  game::unclaim(p);
  if (game::exists(p) && game::dead(p))
    game::release(p);
  else if (game::exists(p))
    game::removePed(p);
  return true;
}

void ridesOn(const Ped& p)
{
  if (!takenAway(p))
    g_riders.push_back(p);
}

// An officer of the unit back to the game: taken away where you can't see it, else left to go their own way.
// BACK: their car, with somebody in it for the jail: they get in and drive on.
void letGo(Ped p, bool ours, bool hidden, const Vehicle& back = Vehicle{}, int seat = -1)
{
  game::unclaim(p);
  if (!game::exists(p))
    return;
  if (game::dead(p))
  {
    backup::officerDown(p, true); // (let go there, once the medics have seen to them)
  }
  else if (ours && (hidden || !seen(p)))
    game::removePed(p);
  else
  {
    game::ignoreWorld(p, false);
    if (game::exists(back) && !game::inVehicle(p))
    {
      game::enterVehicle(p, back, seat, 1.f);
      PED::SET_PED_KEEP_TASK(p, TRUE);
    }
    else if (!game::inVehicle(p))
      game::wander(p);
    game::release(p);
  }
}

void Run::releaseCar()
{
  game::blipRemove(blip);
  // Ours goes out of the world only where you can't see it, and never the car you are in or drove last: that and
  // anything in your view is only let go.
  const bool yours = game::exists(car) && (game::myVehicle() == car || contacts::lastVehicle() == car);
  const bool hidden = game::exists(car) && fleet::held(car); // still being built: nobody can see it or its crew
  const bool remove = spawned && !yours && (hidden || !seen(car));
  const bool drivesOn = !remove && !yours && aboard() > 0 && !hasYours(); // with somebody for the jail
  if (game::exists(car))
  {
    game::siren(car, false);
    elights::keep(car, false);
    game::indicators(car, false, false);
    // Left in your view with its officer at the wheel: it drives on.
    if (!remove && !yours && game::exists(driver()) && !game::dead(driver()) && inside(driver()))
    {
      game::resumeDriving(driver(), car);
      game::indicators(car, false, false);
    }
  }
  for (size_t i = crew.size(); i-- > 0;)
  {
    if (escort::busy(crew[i].ped) && crew[i].who.valid())
      escort::letGo(crew[i].who, "the transport is off");
    letGo(crew[i].ped, spawned, hidden, drivesOn ? car : Vehicle{}, crew[i].own);
  }
  crew.clear();
  if (remove)
    game::removeVehicle(car);
  else if (game::exists(car))
    game::release(car);
  car = Vehicle{};
  spawned = fromBackup = false;
}

// Gone: out of the world with those in it.
void Run::finish()
{
  for (const Job& j : jobs)
    ridesOn(j.ped);
  releaseCar();
  jobs.clear();
  stage = Stage::Done;
}

Vector3 Run::loadCentre() const
{
  for (const Job& j : jobs)
    if (!j.aboard && game::exists(j.ped))
      return game::pos(j.ped);
  for (const Job& j : jobs)
    if (game::exists(j.ped))
      return game::pos(j.ped);
  return game::pos(game::me());
}

// Where the car stops: at the curb by the suspects; for those in your car a length or two behind it; behind whatever stands
// there already (the first of two cars, usually).
void Run::choosePlace()
{
  Vector3 by = loadCentre();
  for (const Job& j : jobs)
    if (!j.aboard && game::exists(j.ped))
    {
      if (inYours(j.ped))
        by = game::offset(game::vehicleOf(j.ped), 0.f, -11.f, 0.f);
      break;
    }
  hasPark = fleet::curbNear(by, &parkAt);
  Vector3 road;
  float heading = 0.f;
  if (!hasPark || !fleet::roadAt(parkAt, &road, &heading))
    return;
  const float a = heading * 0.0174533f;
  const Vector3 ahead = game::vec(-std::sin(a), std::cos(a), 0.f); // (0 is north and it turns anticlockwise)
  const std::vector<Vehicle> cars = game::nearbyVehicles(120.f, 48);
  auto taken = [&](Vector3 p) {
    for (const std::unique_ptr<Run>& r : g_runs)
      if (r.get() != this && r->stage != Stage::Leaving && r->stage != Stage::Done && game::exists(r->car) &&
          (game::dist2d(game::pos(r->car), p) < 6.f || (r->stage == Stage::Driving && r->hasPark && game::dist2d(r->parkAt, p) < 6.f)))
        return true;
    return std::any_of(cars.begin(), cars.end(), [&](const Vehicle& c) {
      return c != car && game::dist2d(game::pos(c), p) < 4.5f && game::stopped(c);
    });
  };
  for (int i = 0; i < 4 && taken(parkAt); ++i)
    parkAt = game::vec(parkAt.x - ahead.x * 8.f, parkAt.y - ahead.y * 8.f, parkAt.z);
}

void Run::rearDoors(bool open)
{
  if (!game::exists(car))
    return;
  // Doors 2 and 3 are the rear left and right.
  for (int door : {3, 2})
    if (open && game::has(kDoorOpen))
      VEHICLE::SET_VEHICLE_DOOR_OPEN(car, door, FALSE, FALSE);
    else if (!open && game::has(kDoorShut))
      VEHICLE::SET_VEHICLE_DOOR_SHUT(car, door, FALSE);
}

// Two officers of your department in a patrol car, out of sight on a road near you.
bool Run::spawnUnit(Vector3 around)
{
  Vector3 at;
  float heading = 0.f;
  if (!backup::spotOnItsRoad(&at, &heading) && !fleet::awaySpot(around, 110.f, 170.f, 70.f, &at, &heading) &&
      !fleet::roadNear(around, 110.f, &at, &heading) && !fleet::roadNear(around, 60.f, &at, &heading))
  {
    core::log("transport %d: no road found to bring a car in on", id);
    return false;
  }
  // A real patrol car: the model with one of its police presets (light bar, sirens, livery).
  car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), duty::departmentCode(),
                                                 duty::department().find("Sheriff") != std::string::npos),
                            at, heading, duty::departmentKey(), duty::departmentCode());
  if (!game::exists(car))
  {
    core::log("transport %d: no patrol car model could be made", id);
    return false;
  }
  // Hidden and held where it was made until its parts are all on: it doesn't drive off half built.
  fleet::holdUntilBuilt(car);
  for (int seat : {-1, 0})
  {
    const Ped officer = fleet::spawnPed(duty::streetOfficers(duty::departmentCode(), false),
                                        game::offset(car, seat < 0 ? -2.5f : 2.5f, 0.f, 0.f), heading);
    if (!game::exists(officer))
      continue;
    Hand h;
    h.ped = officer;
    h.own = crew.empty() ? -1 : 0;
    game::seatIn(officer, car, h.own);
    crew.push_back(h);
  }
  if (crew.empty())
  {
    core::log("transport %d: no officer model could be made", id);
    game::removeVehicle(car);
    car = Vehicle{};
    return false;
  }
  spawned = true;
  core::log("transport %d: unit made on the road %.0f m away, crew of %d", id, game::dist2d(at, around), int(crew.size()));
  return true;
}

// A police car on patrol nearby: with a second officer in it when there's more than one prisoner.
bool Run::recruitUnit(int prisoners)
{
  const Vehicle mine = game::myVehicle();
  auto usable = [](const Ped& p) {
    return game::exists(p) && game::isCop(p) && !game::dead(p) && !contacts::known(p) && !game::claimed(p);
  };
  Vehicle best;
  float bestD = 400.f;
  for (const Vehicle& v : backup::policeCars(400.f))
  {
    if (v == mine || v == contacts::lastVehicle() || !usable(game::driverOf(v)))
      continue;
    // A car with a back seat, and nobody in it (not a bike, boat or helicopter with no room).
    if (game::has(kMaxPassengers) && VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) < 3)
      continue;
    if (!game::seatFree(v, 1) || !game::seatFree(v, 2))
      continue;
    if (prisoners > 1 && !usable(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, 0)))
      continue;
    const float dist = game::distTo(v);
    if (dist < bestD)
      bestD = dist, best = v;
  }
  if (!game::exists(best))
    return false;
  car = best;
  Hand first;
  first.ped = game::driverOf(best);
  crew.push_back(first);
  const Ped beside = VEHICLE::GET_PED_IN_VEHICLE_SEAT(best, 0);
  if (usable(beside))
  {
    Hand second;
    second.ped = beside;
    second.own = 0;
    crew.push_back(second);
  }
  spawned = false;
  core::log("transport %d: a unit on patrol %.0f m away, crew of %d", id, bestD, int(crew.size()));
  return true;
}

// Where the officer stands with someone on their arm for them to get in at this seat: by the rear door, room to open it.
Vector3 Run::doorSpot(int seat) const
{
  Vector3 mn = game::vec(-1.f, -2.4f, 0.f), mx = game::vec(1.f, 2.4f, 0.f);
  game::modelBox(car, &mn, &mx);
  return game::offset(car, seat == 1 ? mn.x - 1.f : mx.x + 1.f, -1.5f, 0.f);
}

// A back seat this car really has (the game calls one that isn't there free: a prisoner sat in a two-seater's trunk), and
// nobody in it.
bool backSeatFree(const Vehicle& car, int seat)
{
  return seatrules::realSeat(game::passengerSeats(car), seat) && game::seatFree(car, seat);
}

// Nobody sits there, and nobody is on their way to it.
bool Run::seatOpen(int seat) const
{
  return backSeatFree(car, seat) &&
         std::none_of(crew.begin(), crew.end(), [&](const Hand& h) { return h.who.valid() && h.seat == seat; });
}

int Run::room() const
{
  return (backSeatFree(car, 1) ? 1 : 0) + (backSeatFree(car, 2) ? 1 : 0);
}

// With the traffic, steering round what stands in its lane; the overtaking style once it has stood still.
void Run::driveOff()
{
  // Going to hospital with a prisoner in the ambulance: behind it.
  const Ped lead = game::exists(ambulance) ? game::driverOf(ambulance) : Ped{};
  if (game::exists(lead))
  {
    game::siren(car, true);
    elights::keep(car, true);
    game::driveFollow(driver(), car, lead, 24.f, game::drive::kRushed, 8.f);
    return;
  }
  const int style = leaveStalls > 0 ? kLeaveStuck : kLeaveStyle;
  offroad::seeOff("transport", driver(), car, 14.f, style);
  PED::SET_PED_KEEP_TASK(driver(), TRUE);
}

// Nothing and nobody just behind the car (you, another unit, a prisoner).
bool Run::clearBehind() const
{
  const Vector3 back = game::offset(car, 0.f, -5.5f, 0.f); // 3 m behind its bumper
  if (game::dist2d(game::pos(game::me()), back) < 4.5f)
    return false;
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine) && mine != car && game::dist2d(game::pos(mine), back) < 5.f)
    return false;
  for (const Vehicle& v : game::nearbyVehicles(95.f, 48))
    if (v != car && game::dist2d(game::pos(v), back) < 5.f)
      return false;
  for (const Ped& p : game::nearbyPeds(95.f, 64))
    if (!game::inVehicle(p) && game::dist2d(game::pos(p), back) < 3.5f)
      return false;
  return true;
}

// Everyone of the unit who isn't in the car yet gets in, each on their own side.
void Run::toSeats(double now)
{
  for (Hand& h : crew)
  {
    free(h);
    h.step = Step::Back;
    h.next = now;
    if (!game::exists(h.ped) || game::dead(h.ped) || inside(h.ped))
      continue;
    if (game::inVehicle(h.ped))
      game::leaveVehicle(h.ped);
    else
      game::enterVehicle(h.ped, car, h.own, 1.f);
  }
}

void Run::depart(double now)
{
  rearDoors(false);
  for (const Job& j : std::vector<Job>(jobs))
    if (!inside(j.ped))
    {
      core::log("transport %d: %s got out of it again: they stay yours", id, game::ref(j.ped).c_str());
      if (game::exists(j.ped) && !game::dead(j.ped))
        core::notify("%s couldn't be put in the transport car: they stay with you.", persona::name(j.ped).c_str());
      drop(j.ped);
    }
  leaveStalls = 0;
  reverseUntil = 0;
  slowSince = 0;
  game::indicators(car, true, false); // signal out of the curb
  const Vehicle v = car;
  radio::later(4.0, [v] {
    game::indicators(v, false, false);
  });
  // Lift the roadside halt it was parked with, engine on, drive on (kept after it's no longer ours).
  // The other officer rides along in front: they were told to get in when the driver was (the Return stage waits for
  // them); one who still isn't aboard is seated only where you can't see it, and otherwise stays behind (taken out of the
  // world with the unit once it has gone).
  for (size_t i = 1; i < crew.size(); ++i)
    if (game::exists(crew[i].ped) && !game::dead(crew[i].ped) && !inside(crew[i].ped) && !seen(crew[i].ped))
      game::seatIn(crew[i].ped, car, crew[i].own);
  game::resumeDriving(driver(), car);
  driveOff();
  leaveFrom = game::pos(car);
  setStage(Stage::Leaving, now, 45.0);
  const int n = aboard();
  core::log("transport %d: leaving with %d, driving style %08X", id, n, unsigned(kLeaveStyle));
  if (n == 0)
    return; // (you know: called off, or they stayed with you)
  // As at a station: on file as they take them, and you're free. (It used to be once the car was out of sight, up to two
  // minutes on, and lost when the shift ended before that.)
  std::vector<std::string> names;
  file(&names);
  tellBooked(names);
  radio::unit("Transport unit", core::fmt("Transport unit, en route to county jail with %d.", n));
}

void Run::free(Hand& h)
{
  if (h.who.valid() && escort::by(h.who) == h.ped)
    escort::letGo(h.who, "the transport officer lets go");
  h.who = Ped{};
  h.step = Step::Free;
  h.outAt = 0;
  h.outTries = h.boardTries = 0;
  h.atDoor = false;
}

// Yours again: they stop where they are, and contacts has them.
void toYou(const Ped& p, const Vehicle& car)
{
  if (!game::exists(p) || game::dead(p) || !contacts::inCustody(p))
    return;
  if (game::inVehicle(p) && game::vehicleOf(p) == car && game::myVehicle() != car)
    game::leaveVehicle(p);
  else if (!game::inVehicle(p) && !(escort::by(p) == game::me())) // (not off your arm)
  {
    escort::letGo(p, "the transport is off");
    game::clearTasks(p, false);
    game::standStill(p, -1);
  }
  contacts::hold(p, 2.0);
}

// This one doesn't come along after all.
void Run::drop(const Ped& who)
{
  const Ped p = who; // (it may be the one in the list)
  for (Hand& h : crew)
    if (h.who == p)
      free(h);
  jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [&](const Job& j) { return j.ped == p; }), jobs.end());
  toYou(p, car);
}

void Run::handBack()
{
  while (!jobs.empty())
    if (jobs.back().filed)
    {
      ridesOn(jobs.back().ped);
      jobs.pop_back();
    }
    else
      drop(jobs.back().ped);
}

// Nobody to take after all: the officers get back in and drive off (the car used to vanish where it stood).
void Run::sendBack(double now)
{
  handBack();
  game::blipRemove(blip);
  game::siren(car, false);
  elights::keep(car, false);
  toSeats(now);
  setStage(Stage::Return, now, 18.0);
  core::log("transport %d: sent back empty", id);
}

// The car, its officers and who they came for are known: off they go.
void Run::start(double now)
{
  requestedAt = progressAt = now;
  game::keep(car);
  for (Hand& h : crew)
  {
    game::claim(h.ped);
    game::keep(h.ped);
    game::ignoreWorld(h.ped, true);
  }
  for (const Job& j : jobs)
    if (!game::inVehicle(j.ped) && !escort::held(j.ped)) // (those in your car stay sitting; one on your arm stays there)
    {
      game::clearTasks(j.ped, false);
      game::standStill(j.ped, -1); // wait where they are for the car
    }
  choosePlace();
  const float off = game::dist2d(game::pos(car), loadCentre()), place = hasPark ? game::dist2d(parkAt, loadCentre()) : -1.f;
  core::log("transport %d: for %d, %d of them in your car; crew of %d; its car %.0f m from them, the place at the curb %.0f m%s", id,
            int(jobs.size()), int(std::count_if(jobs.begin(), jobs.end(), [&](const Job& j) { return inYours(j.ped); })), int(crew.size()),
            off, place, fromBackup ? "; on scene already" : "");
  blip = game::blipAdd(game::pos(car), "blip_style_cop_persistent", "blip_car");
  game::blipColour(blip, {"color_white"}); // prisoner transport: white
  game::blipScale(blip, 1.3f);
  if (!fromBackup)
  {
    game::siren(car, true);
    elights::keep(car, true);
    if (!fleet::held(car)) // a car still being built gets its drive once it's whole (the Driving stage)
      drive.steer(driver(), car, parkTarget(), kCode3Speed, kCode3Style, 4.f, now);
    setStage(Stage::Driving, now, 120.0);
  }
  else if (inside(driver()))
  {
    drive.steer(driver(), car, parkTarget(), 12.f, game::drive::kNormal, 4.f, now);
    setStage(Stage::Driving, now, 60.0);
  }
  else if (crewload::bringCar(off, place))
    setStage(Stage::Fetch, now, 25.0 + off * 0.6);
  else
    setStage(Stage::Loading, now, kLoadLimit);
}

// The other officer meanwhile: by the prisoners, an eye on them.
void Run::keepWatch(double now)
{
  if (now < watchAt)
    return;
  watchAt = now + 3.0;
  const auto j = std::find_if(jobs.begin(), jobs.end(), [](const Job& o) { return !o.aboard && game::exists(o.ped); });
  if (j == jobs.end())
    return;
  for (size_t i = 1; i < crew.size(); ++i)
  {
    const Ped p = crew[i].ped;
    if (!game::exists(p) || game::dead(p) || crew[i].who.valid())
      continue;
    const float d = game::dist(game::pos(p), game::pos(j->ped));
    if (game::inVehicle(p))
      game::leaveVehicle(p);
    else if (d > 3.5f)
      game::goTo(p, j->ped, 1.8f, d > 12.f ? 2.f : 1.f);
    else
      game::turnToFace(p, j->ped);
  }
}

// An officer in, or reaching for, a car that isn't theirs: out of it, at once. TRUE while that is so.
bool Run::astray(Hand& h, double now)
{
  const bool in = game::inVehicle(h.ped) && !inside(h.ped);
  const bool reaching = !game::inVehicle(h.ped) && h.step != Step::Back && onfoot::gettingIn(h.ped);
  if (!in && !reaching)
    return false;
  if (now - h.wrongAt < (in ? 1.5 : 0.4))
    return true;
  const bool first = now - h.wrongAt > 5.0;
  h.wrongAt = now;
  if (first)
    core::log("transport %d: officer %s %s a car that isn't theirs%s: stopped", id, game::ref(h.ped).c_str(), in ? "sits in" : "goes for",
              in && game::vehicleOf(h.ped) == contacts::lastVehicle() ? " (yours)" : "");
  if (in)
    game::leaveVehicle(h.ped);
  else
    game::clearTasks(h.ped, !first);
  // Their prisoner doesn't go after them.
  if (h.step == Step::Walk && h.who.valid() && !escort::held(h.who) && !game::inVehicle(h.who))
    game::standStill(h.who, -1);
  h.next = now + 0.5;
  return true;
}

// Everyone with nothing to do gets a prisoner who is waiting, as many at once as there are officers.
void Run::shareOut(double now)
{
  std::vector<size_t> hands;
  std::vector<Ped> waiting;
  std::vector<crewload::Spot> from, to;
  for (size_t i = 0; i < crew.size(); ++i)
    if (!crew[i].who.valid() && game::exists(crew[i].ped) && !game::dead(crew[i].ped))
      hands.push_back(i), from.push_back(flat(game::pos(crew[i].ped)));
  for (const Job& j : jobs)
    if (!j.aboard && !backup::medicWaiting(j.ped) && !backup::medicHas(j.ped) &&
        std::none_of(crew.begin(), crew.end(), [&](const Hand& h) { return h.who == j.ped; }))
      waiting.push_back(j.ped), to.push_back(flat(game::pos(j.ped)));
  if (hands.empty() || waiting.empty())
    return;
  const bool right = seatOpen(2), left = seatOpen(1); // the curb side (rear right) first
  const std::vector<crewload::Pair> pairs = crewload::share(from, to, (right ? 1 : 0) + (left ? 1 : 0));
  const bool swap = pairs.size() == 2 && !crewload::firstRight(to[size_t(pairs[0].prisoner)], to[size_t(pairs[1].prisoner)],
                                                                flat(doorSpot(1)), flat(doorSpot(2)));
  for (size_t i = 0; i < pairs.size(); ++i)
  {
    Hand& h = crew[hands[size_t(pairs[i].officer)]];
    free(h);
    h.who = waiting[size_t(pairs[i].prisoner)];
    h.seat = pairs.size() == 2 ? ((i == 0) != swap ? 2 : 1) : right ? 2 : 1;
    h.step = Step::ToThem;
    const float d = game::dist(game::pos(h.ped), game::pos(h.who));
    h.since = h.next = now;
    h.deadline = now + 20.0 + d;
    core::log("transport %d: officer %s sees to %s, %.0f m off, for the %s back seat", id, game::ref(h.ped).c_str(),
              game::ref(h.who).c_str(), d, h.seat == 2 ? "right" : "left");
  }
}

// To the car while it's further off (that way of walking never takes a car), then to the door itself.
void Run::toDoor(Hand& h, double now)
{
  h.atDoor = game::dist2d(game::pos(h.ped), game::pos(car)) <= kDoorWalk;
  if (!h.atDoor || !game::moveTo(h.ped, doorSpot(h.seat), 1.f))
    game::goTo(h.ped, car, h.atDoor ? 2.f : 4.f, 1.f);
  h.next = now + 4.0;
}

void Run::handStep(Hand& h, double now)
{
  const Ped s = h.who;
  switch (h.step)
  {
  case Step::Free:
  case Step::Back:
    return;
  case Step::ToThem:
  {
    if (backup::medicWaiting(s) || backup::medicHas(s))
    {
      free(h); // the medics have them first
      game::standStill(h.ped, -1);
      return;
    }
    if (game::inVehicle(h.ped)) // (sat in their car already)
    {
      if (now >= h.next)
      {
        game::leaveVehicle(h.ped);
        h.next = now + 2.5;
      }
      h.deadline = std::max(h.deadline, now + 10.0);
      return;
    }
    const float d = game::dist(game::pos(h.ped), game::pos(s));
    if (inside(s))
    {
      h.step = Step::Board;
      return;
    }
    if (game::inVehicle(s))
    {
      const Vehicle yours = game::vehicleOf(s);
      const float from = game::dist(game::pos(yours), game::pos(car));
      if (from > 120.f || game::speed(yours) > 1.5f)
      {
        // You're driving: nobody is taken out of a moving car. You're asked to stop; drive off and you keep them.
        h.deadline = now + 25.0;
        if (from > 120.f)
        {
          core::notify("You drove off: %s stays in your car.", persona::name(s).c_str());
          core::log("transport %d: %s was driven off in your car", id, game::ref(s).c_str());
          drop(s);
        }
        else if (!askedStop)
        {
          askedStop = true;
          core::notify("Stop your car: the transport officer is here for %s.", persona::name(s).c_str());
        }
        return;
      }
      if (h.outAt == 0 && (d < 3.4f || now >= h.deadline))
      {
        // At your car: out they get.
        h.outAt = now;
        h.outTries = 0;
        game::leaveVehicle(s);
        h.deadline = now + 7.0;
        core::log("transport %d: %s gets out of your car (officer %.1f m away)", id, game::ref(s).c_str(), d);
      }
      else if (h.outAt != 0 && now >= h.deadline)
      {
        h.deadline = now + 6.0;
        if (++h.outTries < 3 || (seen(s) && h.outTries < 6))
          game::leaveVehicle(s);
        else
        {
          core::log("transport %d: %s wouldn't get out of your car: put beside it", id, game::ref(s).c_str());
          game::teleport(s, game::offset(yours, 1.9f, -0.9f, 0.f));
        }
      }
      else if (h.outAt == 0 && now >= h.next)
      {
        game::goTo(h.ped, s, 1.2f, d > 12.f ? 2.f : 1.f);
        h.next = now + 4.0;
      }
      return;
    }
    if (h.outAt != 0)
    {
      // Out of your car: they wait there for the officer.
      h.outAt = 0;
      game::standStill(s, -1);
      h.deadline = now + 15.0;
      h.next = now;
    }
    if (d < 2.2f && arrestscene::busy(s)) // (getting up off the ground)
    {
      h.deadline = std::max(h.deadline, now + 2.0);
      return;
    }
    if (d < 2.2f || now >= h.deadline)
    {
      // Didn't get to them: put beside them only where you can't see it. In your view the suspect is called over
      // instead (they walk to the officer and on to the car with them, which is what comes next anyway).
      if (d >= 2.2f && !seen(h.ped) && !seen(s))
        game::teleport(h.ped, game::offset(s, 0.8f, -0.8f, 0.f));
      // The officer takes the suspect by the arm and walks them to the car.
      if (now - g_saidAt > 3.5)
      {
        g_saidAt = now;
        radio::react(h.ped, radio::Line::TransportOfficer);
      }
      if (escort::take(h.ped, s))
        game::clearTasks(h.ped, false);
      else
      {
        escort::letGo(s, "the transport officer takes them");
        game::follow(s, h.ped, game::vec(0.5f, -0.7f, 0.f), 1.f);
      }
      h.nearSince = 0;
      h.atDoor = false;
      h.step = Step::Walk;
      h.since = h.next = now;
      h.deadline = now + 35.0 + game::dist2d(game::pos(h.ped), game::pos(car));
    }
    else if (now >= h.next)
    {
      game::goTo(h.ped, s, 1.2f, d > 12.f ? 2.f : 1.f);
      h.next = now + 4.0;
    }
    return;
  }
  case Step::Walk:
  {
    if (inside(s))
    {
      h.step = Step::Board;
      return;
    }
    const bool arm = escort::by(s) == h.ped;
    if (!arm && arrestscene::busy(s)) // (fell on the way, and gets up again)
    {
      h.deadline = std::max(h.deadline, now + 5.0);
      return;
    }
    const float gap = game::dist(game::pos(h.ped), game::pos(car));
    bool there = gap < 4.f && game::dist(game::pos(s), game::pos(car)) < 5.f;
    if (arm)
    {
      // By the arm, all the way to the door they get in by.
      const float off = game::dist2d(game::pos(h.ped), doorSpot(h.seat));
      if (!there || game::speed(h.ped) > 0.4f)
        h.nearSince = 0;
      else if (h.nearSince == 0)
        h.nearSince = now;
      there = off < 0.9f || (there && now - h.nearSince > 1.5); // (something in the way of the last step)
    }
    if (there || now >= h.deadline)
    {
      if (arm)
        escort::letGo(s, there ? "at the car" : "out of time on the way to the car");
      // Not at the car in time: told to get in from where they are (the game walks them to the door), with more
      // time for it. Seated by hand only when the game has no such task.
      if (!game::enterVehicle(s, car, h.seat, 1.f))
        game::seatIn(s, car, h.seat);
      game::standStill(h.ped, -1);
      h.step = Step::Board;
      h.since = now;
      h.boardTries = 0;
      h.deadline = now + (there ? 12.0 : 22.0);
    }
    else if (arm)
    {
      if (escort::settled(s) && (now >= h.next || (!h.atDoor && gap <= kDoorWalk)))
        toDoor(h, now);
    }
    else if (now >= h.next)
    {
      // (It had to let go on the way: once more.)
      if (game::dist(game::pos(s), game::pos(h.ped)) < 2.3f && now - h.since < 60.0 && escort::take(h.ped, s))
      {
        game::clearTasks(h.ped, false);
        h.next = now + 0.5;
        return;
      }
      toDoor(h, now);
      if (game::dist(game::pos(s), game::pos(h.ped)) > 3.f)
        game::follow(s, h.ped, game::vec(0.5f, -0.7f, 0.f), 1.f);
    }
    return;
  }
  case Step::Board:
  {
    bool in = inside(s);
    if (!in && now < h.deadline)
      return;
    if (!in && seen(s) && h.boardTries < 2 && game::enterVehicle(s, car, h.seat, 1.f))
    {
      ++h.boardTries; // (with you watching: asked again before they're put there)
      h.deadline = now + 12.0;
      return;
    }
    if (!in && game::seatFree(car, h.seat))
      in = game::seatIn(s, car, h.seat);
    if (!in)
    {
      core::notify("%s couldn't be put in the transport car: they stay with you.", persona::name(s).c_str());
      drop(s);
      return;
    }
    for (Job& j : jobs)
      if (j.ped == s)
        j.aboard = true;
    core::log("transport %d: %s is in, %.0f s after the officer had them", id, game::ref(s).c_str(), now - h.since);
    free(h);
    return;
  }
  }
}

void Run::fetchTick(double now)
{
  keepWatch(now);
  Hand& h = crew.front();
  if (inside(h.ped))
  {
    fetched = true;
    game::unhalt(h.ped, car); // (parked with the brake held)
    game::ignoreWorld(h.ped, true);
    drive.reset();
    bestDistance = 1e9f;
    requestedAt = progressAt = now;
    setStage(Stage::Driving, now, 45.0);
    core::log("transport %d: the driver has the car, %.0f m to go", id, game::dist2d(game::pos(car), parkTarget()));
    return;
  }
  if (astray(h, now))
    return;
  if (now >= deadline)
  {
    if (!seen(h.ped) && !seen(car) && game::seatIn(h.ped, car, -1))
      return;
    core::log("transport %d: the driver didn't get to the car: they walk there with them instead", id);
    setStage(Stage::Loading, now, kLoadLimit);
    return;
  }
  if (now >= nextTask)
  {
    h.step = Step::Back; // (this car is theirs to get in)
    game::enterVehicle(h.ped, car, -1, 2.f);
    nextTask = now + 12.0;
  }
}

void Run::driveTick(double now)
{
  if (fetched)
    keepWatch(now);
  const Ped officer = driver();
  if (fleet::held(car))
  {
    // Still being built out of sight: no drive task yet, and the time it takes isn't counted against it.
    requestedAt = now;
    progressAt = now;
    deadline = std::max(deadline, now + 40.0);
    nextTask = now;
    slowSince = 0;
    return;
  }
  const float d = game::dist(game::pos(car), parkTarget());
  const float dSuspects = game::dist(game::pos(car), loadCentre());
  if (d < bestDistance - 8.f)
    bestDistance = d, progressAt = now;
  if (game::speed(car) < 1.f)
  {
    if (slowSince == 0)
      slowSince = now;
  }
  else
    slowSince = 0;
  // Your car at the roadside with the prisoners by it: up behind it (and behind the units there already).
  const Vehicle parked = dSuspects < 1e8f && game::distTo(jobs.front().ped) < 30.f ? backup::parkedCar() : Vehicle{};
  const bool riding = game::exists(parked) && parked != car &&
                      approach::drive(ride, "transport", officer, car, parked, backup::firstPlace(car), 24.f, true, now);
  // The prisoners off the road: by a way in found on the ground itself.
  Vector3 by{};
  offroad::Does way = offroad::Does::Not;
  if (!riding)
  {
    offroad::Where w;
    w.at = loadCentre();
    way = offroad::drive(off, "transport", officer, car, w, 8.f, now, &by);
    if (way == offroad::Does::Driving)
      progressAt = now, bestDistance = 1e9f, slowSince = 0, deadline = std::max(deadline, now + 30.0);
  }
  const bool offWay = way == offroad::Does::Driving || way == offroad::Does::Road;
  // (One that only came round the corner, in your sight all along: never moved closer by hand. It stops where it got to.)
  const bool enough = fetched && (now >= deadline || now - progressAt > 15.0);
  if (enough || (riding   ? ride.order.left < 1.5f || approach::queued(ride, now)
                 : offWay ? false
                          : way == offroad::Does::There || d < 7.f ||
                                (dSuspects < (fetched ? 18.f : 30.f) && game::stopped(car)) ||
                                (off.noWay && d < 25.f && game::stopped(car))))
  {
    core::log("transport %d: there, %.0f m from the prisoners%s; %s", id, dSuspects, enough ? " (that's as near as it gets)" : "",
              approach::summary(ride, now).c_str());
    game::haltVehicle(car, officer);
    game::siren(car, false);
    elights::keep(car, false);
    game::indicators(car, true, true); // hazards while parked
    for (const Hand& h : crew)
      if (inside(h.ped))
        game::leaveVehicle(h.ped);
    exitTries = 0;
    setStage(Stage::Exiting, now, 8.0);
    if (!fetched)
      radio::unit("Transport unit", "Transport unit on scene.");
  }
  else if (!fetched && now - requestedAt > kDriveLimit + (offWay ? 60.0 : 0.0))
  {
    // Too slow: brought in close to you, never cancelled.
    fleet::bringClose(car, parkTarget());
    requestedAt = now;
    progressAt = now;
    bestDistance = 1e9f;
    drive.reset();
    nextTask = now;
  }
  else if (slowSince != 0 && now - slowSince > 6.0 && d > 40.f && !altStyle)
  {
    // Sitting still in traffic: push through harder.
    altStyle = true;
    slowSince = 0;
    nextTask = now; // (the new way of driving is given below)
    core::log("transport %d: stuck, more aggressive driving", id);
  }
  else if (!fetched && (now >= deadline || now - progressAt > 25.0))
  {
    // Stuck in traffic or lost: brought in close to you (or to where the way in leaves the road).
    fleet::bringClose(car, way == offroad::Does::Road ? by : parkTarget());
    progressAt = now;
    bestDistance = 1e9f;
    deadline = now + 40.0;
    altStyle = false;
    drive.reset();
    nextTask = now;
  }
  else if (riding)
  {
    drive.reset(); // (off that road: the next drive task is given at once)
    slowSince = 0;
    fleet::watchDrive(car, officer, "transport", ride.order.speed, now);
  }
  else if (way == offroad::Does::Driving)
    drive.reset();
  else if (way == offroad::Does::Road)
  {
    const float left = game::dist2d(game::pos(car), by);
    drive.steer(officer, car, by, left > 90.f ? kCode3Speed : left > 45.f ? 14.f : 9.f,
                altStyle ? game::drive::kRushed : kCode3Style, 4.f, now);
  }
  else if (now >= nextTask)
  {
    // Slower in steps over the last 90 m, to stop beside you.
    // Re-aim at the curb if the suspects moved.
    if (game::dist(loadCentre(), parkAt) > 45.f)
      choosePlace();
    drive.steer(officer, car, parkTarget(), d > 90.f ? (fetched ? 14.f : kCode3Speed) : d > 45.f ? 14.f : 9.f,
                altStyle ? game::drive::kRushed : kCode3Style, 4.f, now);
    fleet::watchDrive(car, officer, "transport", drive.cruise, now);
    nextTask = now + 0.25;
  }
}

void Run::exitTick(double now)
{
  const bool out = std::none_of(crew.begin(), crew.end(), [&](const Hand& h) { return inside(h.ped); });
  if (!out && now < deadline)
    return;
  if (!out && exitTries < 2 && seen(car))
  {
    // Still in the seat with you watching: asked to get out again (twice) before being put beside the car.
    ++exitTries;
    for (const Hand& h : crew)
      if (inside(h.ped))
        game::leaveVehicle(h.ped);
    deadline = now + 6.0;
    return;
  }
  exitTries = 0;
  for (Hand& h : crew)
  {
    if (inside(h.ped))
      game::teleport(h.ped, game::offset(car, h.own < 0 ? -2.2f : 2.2f, 0.f, 0.f));
    free(h);
  }
  if (!fetched)
    radio::react(driver(), radio::Line::TransportArrive);
  rearDoors(true);
  setStage(Stage::Loading, now, kLoadLimit);
}

void Run::loadTick(double now)
{
  // Those with the medics ride in the ambulance when there are others to take; else the unit waits for them.
  if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !backup::medicHas(j.ped); }))
    for (size_t i = jobs.size(); i-- > 0;)
      if (!jobs[i].aboard && backup::medicHas(jobs[i].ped))
      {
        const Ped p = jobs[i].ped;
        for (Hand& h : crew)
          if (h.who == p)
            free(h);
        jobs.erase(jobs.begin() + long(i));
      }
  if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !j.aboard && (backup::medicWaiting(j.ped) || backup::medicHas(j.ped)); }))
    deadline = std::max(deadline, now + 60.0);
  shareOut(now);
  for (size_t i = 0; i < crew.size(); ++i)
    if (!astray(crew[i], now))
      handStep(crew[i], now);
  // (Counted after that: one of them may have got in, or stayed behind.)
  std::vector<Ped> left; // nobody has these yet
  bool walking = false;
  for (const Job& j : jobs)
    if (!j.aboard)
    {
      const bool has = std::any_of(crew.begin(), crew.end(), [&](const Hand& h) { return h.who == j.ped; });
      walking = walking || has;
      if (!has)
        left.push_back(j.ped);
    }
  if (left.empty() && !walking)
  {
    toSeats(now);
    setStage(Stage::Return, now, 18.0);
    return;
  }
  if (now >= deadline)
  {
    for (const Job& j : std::vector<Job>(jobs))
      if (!j.aboard)
      {
        core::log("transport %d: %s isn't in after %.0f s: they stay", id, game::ref(j.ped).c_str(), now - stageStart);
        core::notify("%s couldn't be put in the transport car: they stay with you.", persona::name(j.ped).c_str());
        drop(j.ped);
      }
    return;
  }
  if (!left.empty() && !walking && !seatOpen(1) && !seatOpen(2))
  {
    core::log("transport %d: no seat left for %d", id, int(left.size()));
    for (const Ped& p : left)
    {
      core::notify("No room for %s in the transport car: they stay with you.", persona::name(p).c_str());
      drop(p);
    }
    return;
  }
  // Nobody left for this one: back in the car while the other one is still at it.
  if (left.empty())
    for (Hand& h : crew)
      if (h.step == Step::Free && game::exists(h.ped) && !game::dead(h.ped))
      {
        h.step = Step::Back;
        if (!game::inVehicle(h.ped))
          game::enterVehicle(h.ped, car, h.own, 1.f);
      }
}

void Run::returnTick(double now)
{
  const Ped officer = driver();
  const bool driverIn = inside(officer);
  bool in = driverIn;
  for (Hand& h : crew)
  {
    in = in && (!game::exists(h.ped) || game::dead(h.ped) || inside(h.ped));
    if (astray(h, now))
      h.next = now + 1.0;
    else if (!game::inVehicle(h.ped) && h.next != 0 && now - h.next > 6.0) // (still outside: told once more)
    {
      game::enterVehicle(h.ped, car, h.own, 1.f);
      h.next = now;
    }
  }
  if (!driverIn && now >= deadline && now - stageStart < 45.0 && (seen(officer) || seen(car)))
  {
    // Not at the wheel yet with you watching: told to get in again before being put there.
    game::enterVehicle(officer, car, -1, 1.f);
    deadline = now + 8.0;
    return;
  }
  if (in || now >= deadline)
  {
    if (!driverIn)
      game::seatIn(officer, car, -1);
    depart(now);
  }
}

void Run::leaveTick(double now)
{
  const Ped officer = driver();
  // Out of sight before it goes (it never vanishes in front of you: 140 m down the road it used to, in plain
  // view), or after two minutes more regardless.
  const bool away = (game::dist(game::pos(car), leaveFrom) > 140.f || game::distTo(car) > 160.f) && !seen(car);
  // (Called off while its car was still being built out of sight: nothing to drive off.)
  if (away || fleet::held(car) || game::distTo(car) > 350.f ||
      (now >= deadline && !seen(car) && (game::distTo(car) > 40.f || now >= deadline + 60.0)) || now >= deadline + 120.0)
  {
    core::log("transport %d: gone %.0f s after it left, %.0f m from you%s", id, now - stageStart, game::distTo(car),
              seen(car) ? ", in your view (out of time: only let go)" : "");
    finish();
    return;
  }
  if (reverseUntil != 0)
  {
    // Backing up from what it is stuck behind, stopped at once when something comes up behind it.
    if (now < reverseUntil && clearBehind())
    {
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, -3.f, FALSE);
      return;
    }
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, 0.f, FALSE);
    reverseUntil = 0;
    nextTask = now + 4.0;
    driveOff();
    return;
  }
  if (offroad::leaving(car))
  {
    slowSince = 0; // off the road: steered back to it first
    nextTask = now + 3.0;
    return;
  }
  // The lane ahead of it kept clear for the first half minute (out of your view, as ever).
  if (now - stageStart < 30.0)
    clearway::routeFor(clearway::kUnits, game::pos(car), game::offset(car, 0.f, 45.f, 0.f), false, false);
  if (game::speed(car) >= 1.f)
    slowSince = 0;
  else if (slowSince == 0)
    slowSince = now;
  // Standing still: at once near where it loaded, further on only after 15 s (it may be waiting at a light).
  const bool closeBy = game::dist(game::pos(car), leaveFrom) < 60.f;
  if (now >= nextTask && now - stageStart > 3.0 && slowSince != 0 && now - slowSince > (closeBy ? 1.0 : 15.0))
  {
    ++leaveStalls;
    nextTask = now + (leaveStalls < 5 ? 4.0 : 12.0);
    if (!inside(officer))
      game::seatIn(officer, car, -1);
    if (leaveStalls == 1)
      game::unhalt(officer, car); // whatever still holds it from the boarding; once, not at every try
    if (leaveStalls % 3 == 2 && game::has(kForwardSpeed) && clearBehind())
    {
      game::clearTasks(officer, false);
      reverseUntil = now + 1.6;
      if (leaveStalls <= 5)
        core::log("transport %d: stuck on its way out: backing up, then off again", id);
      return;
    }
    if (leaveStalls <= 5)
      core::log("transport %d: standing still on its way out (%.0f m from where it loaded): sent off again with driving style %08X", id,
                game::dist(game::pos(car), leaveFrom), unsigned(kLeaveStuck));
    driveOff();
  }
}

void Run::tick(double now)
{
  for (size_t i = jobs.size(); i-- > 0;)
  {
    const Ped p = jobs[i].ped;
    if (game::exists(p) && !game::dead(p) && (jobs[i].filed || contacts::inCustody(p)))
    {
      // (Booked, they're nobody's: the call or the chase they were part of lets go of them when it ends.)
      if (jobs[i].filed && !game::kept(p))
      {
        core::log("transport %d: %s was let go of by a call that ended: kept until the car has gone", id, game::ref(p).c_str());
        game::keep(p);
        game::ignoreWorld(p, true);
        game::clearTasks(p, false);
      }
      continue;
    }
    if (jobs[i].filed)
      ridesOn(p);
    for (Hand& h : crew) // the one who had them is free for the next
      if (h.who == p)
        free(h);
    jobs.erase(jobs.begin() + long(i));
  }
  // An officer beside the driver is down or gone: the other one goes on alone.
  for (size_t i = crew.size(); i-- > 1;)
    if (!game::exists(crew[i].ped) || game::dead(crew[i].ped))
    {
      free(crew[i]);
      letGo(crew[i].ped, spawned, false);
      crew.erase(crew.begin() + long(i));
    }
  // You took the car: whoever is in it is in your car now, and yours to book.
  if (game::exists(car) && game::myVehicle() == car)
  {
    core::notify(!hasYours() ? "You took the transport car." : "You took the transport car: the prisoners are yours to book.");
    core::log("transport %d: you took its car, called off", id);
    handBack();
    releaseCar();
    stage = Stage::Done;
    return;
  }
  const Ped officer = driver();
  if (!game::exists(car) || !game::exists(officer) || game::dead(officer))
  {
    const bool down = game::exists(officer) && game::dead(officer);
    // (Gone from the world on its way to jail, not killed: that is as good as there.)
    if (stage == Stage::Leaving && !down)
      finish();
    else
    {
      if (!hasYours())
        core::notify(down ? "The transport officer is down!" : "Dispatch: the transport unit is gone.");
      else if (down)
        core::notify("The transport officer is down! Your prisoners are yours again.");
      else
        core::notify("Dispatch: the transport unit can't make it. Book the suspects yourself.");
      core::log("transport %d: %s, called off", id, down ? "its driver is dead" : "its car or driver is gone");
      handBack();
      releaseCar();
      stage = Stage::Done;
    }
    return;
  }
  if (jobs.empty() && stage != Stage::Leaving && stage != Stage::Return)
  {
    core::notify("Transport cancelled: nobody left to pick up.");
    sendBack(now);
    return;
  }
  game::blipMove(blip, game::pos(car));
  switch (stage)
  {
  case Stage::Fetch: return fetchTick(now);
  case Stage::Driving: return driveTick(now);
  case Stage::Exiting: return exitTick(now);
  case Stage::Loading: return loadTick(now);
  case Stage::Return: return returnTick(now);
  case Stage::Leaving: return leaveTick(now);
  case Stage::Done: return;
  }
}

// The next car's worth out of WHO: those on foot before those in your car before those the medics have, the nearest first.
std::vector<Ped> nextLoad(std::vector<Ped>& who, Vector3 from, int room)
{
  auto rank = [&](const Ped& p) {
    const int kind = backup::medicHas(p) || backup::medicWaiting(p) ? 2 : game::inVehicle(p) ? 1 : 0;
    return float(kind) * 1e5f + game::dist2d(game::pos(p), from);
  };
  std::stable_sort(who.begin(), who.end(), [&](const Ped& a, const Ped& b) { return rank(a) < rank(b); });
  const size_t n = std::min(who.size(), size_t(std::max(0, room)));
  std::vector<Ped> out(who.begin(), who.begin() + long(n));
  who.erase(who.begin(), who.begin() + long(n));
  return out;
}

// A car comes for these. FALSE: there is none.
bool bring(const std::vector<Ped>& who, double now)
{
  if (g_runs.size() >= kMostCars)
    return false;
  auto r = std::make_unique<Run>();
  for (const Ped& p : who)
    r->jobs.push_back({p});
  if (!r->recruitUnit(int(who.size())) && !r->spawnUnit(r->loadCentre()))
    return false;
  r->start(now);
  g_runs.push_back(std::move(r));
  return true;
}

// Cars for all of these: your units on scene first, then as many more as it takes, one after the other.
// WITH: called by nobody, the unit that stays with this prisoner takes them.
void sendFor(std::vector<Ped> who, const Ped& with)
{
  const double now = core::now();
  const int total = int(who.size());
  int units = 0;
  while (!who.empty() && g_runs.size() < kMostCars && !(with.valid() && units > 0))
  {
    auto r = std::make_unique<Run>();
    Ped lead;
    std::vector<Ped> others;
    if (!backup::lendForTransport(&r->car, &lead, &others, with))
      break;
    r->fromBackup = true;
    r->spawned = !backup::localUnit(r->car); // made by LPDFR: taken out of the world once it's gone (one of the game's own isn't)
    Hand first;
    first.ped = lead;
    r->crew.push_back(first);
    for (const Ped& p : others)
    {
      Hand h;
      h.ped = p;
      h.own = 0;
      r->crew.push_back(h);
    }
    for (const Ped& p : nextLoad(who, game::pos(r->car), std::min(crewload::kPerCar, r->room())))
      r->jobs.push_back({p});
    const bool full = r->jobs.empty(); // (somebody sits in the back already)
    r->start(now);
    if (full)
      r->sendBack(now);
    else
      ++units;
    g_runs.push_back(std::move(r));
  }
  if (with.valid() && units == 0)
    return;
  const int taken = total - int(who.size());
  const int rest = int(who.size());
  if (units > 0)
  {
    // (Said whenever you ask: the radio card is all there is about it.)
    if (with.valid())
      radio::unit("Backup unit", "We'll take your prisoner in for you.");
    else if (rest > 0)
      radio::say(core::fmt("Copy %s, the unit on scene takes %d. Another transport unit is on the way for the rest.",
                           radio::callsignSpoken().c_str(), taken),
                 true);
    else
      radio::say(units == 1 ? core::fmt("Copy %s, the unit on scene will transport.", radio::callsignSpoken().c_str())
                            : core::fmt("Copy %s, the units on scene will transport.", radio::callsignSpoken().c_str()),
                 true);
  }
  else
  {
    const std::vector<Ped> first = nextLoad(who, game::pos(game::me()), crewload::kPerCar);
    if (!bring(first, now))
    {
      core::notify("Dispatch: no transport unit available right now. Book the suspects yourself.");
      radio::say(core::fmt("%s, negative, no transport available at this time.", radio::callsignSpoken().c_str()));
      return;
    }
    const float d = game::distTo(g_runs.back()->car);
    if (!who.empty())
      core::notify("A car takes %d: another one comes for the other%s.", crewload::kPerCar, who.size() == 1 ? "" : "s");
    const int minutes = std::max(1, int(d / 750.f));
    radio::say(core::fmt("Copy %s, transport unit responding code three to your location in %s, E T A %d minute%s.",
                         radio::callsignSpoken().c_str(), radio::district(game::pos(first.front())).c_str(), minutes,
                         minutes == 1 ? "" : "s"),
               true);
  }
  for (int i = 0; !who.empty(); ++i)
  {
    Order o;
    o.who = nextLoad(who, game::pos(game::me()), crewload::kPerCar);
    o.at = now + 4.0 + 5.0 * i; // (one car made at a time)
    for (const Ped& p : o.who)
      if (!game::inVehicle(p) && !escort::held(p))
      {
        game::clearTasks(p, false);
        game::standStill(p, -1);
      }
    core::log("transport: another car for %d in %.0f s", int(o.who.size()), o.at - now);
    g_orders.push_back(std::move(o));
  }
}

void ordersTick(double now)
{
  for (size_t i = 0; i < g_orders.size();)
  {
    std::vector<Ped>& who = g_orders[i].who;
    who.erase(std::remove_if(who.begin(), who.end(),
                             [](const Ped& p) { return !game::exists(p) || game::dead(p) || !contacts::inCustody(p); }),
              who.end());
    if (!who.empty() && now < g_orders[i].at)
    {
      ++i;
      continue;
    }
    const std::vector<Ped> now_ = who;
    g_orders.erase(g_orders.begin() + long(i));
    if (now_.empty())
      continue;
    if (!bring(now_, now)) // (that it comes was said when you asked; the status bar has how far off it is)
    {
      core::log("transport: no other car for %d", int(now_.size()));
      if (now_.size() == 1)
        core::notify("No other transport unit is available right now: %s stays with you.", persona::name(now_.front()).c_str());
      else
        core::notify("No other transport unit is available right now: %d prisoners stay with you.", int(now_.size()));
      for (const Ped& p : now_)
        toYou(p, Vehicle{});
    }
    return; // (one car made at a time)
  }
}
} // namespace

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  // Those standing with you, then those in your car (the officers get them out of it), then those the medics have: a unit
  // comes for them too, and follows the ambulance if that's how they go.
  std::vector<Ped> who;
  for (const std::vector<Ped>& some : {contacts::custodyOnFoot(), contacts::custodyInCar(), backup::medicPrisoners()})
    for (const Ped& p : some)
      if (!carrying(p) && std::find(who.begin(), who.end(), p) == who.end())
        who.push_back(p);
  if (who.empty() && busy())
    return core::notify("A transport unit is already on its way.");
  if (who.empty() && backup::hospitalRun())
    return core::notify("Your prisoner is on the way to hospital with a police car already.");
  if (who.empty())
    return core::notify(contacts::custodyCount() ? "The cuffs are still going on: call transport again in a moment."
                                                 : "Nobody is in custody.");
  radio::chirp();
  sendFor(who, Ped{});
}

void takeIn(const Ped& prisoner)
{
  if (!duty::on() || carrying(prisoner))
    return;
  std::vector<Ped> who;
  const Vector3 at = game::pos(prisoner);
  for (const Ped& p : contacts::leftBehind())
    if (!game::inVehicle(p) && !carrying(p) && game::dist(game::pos(p), at) < 15.f)
      who.push_back(p);
  if (!who.empty())
    sendFor(who, prisoner);
}

// (Not while one only drives away: your prisoners are booked and off your hands by then.)
bool busy()
{
  return !g_orders.empty() ||
         std::any_of(g_runs.begin(), g_runs.end(), [](const std::unique_ptr<Run>& r) { return r->working(); });
}

bool allTaken()
{
  const std::vector<Ped> all = contacts::custody();
  return busy() && std::all_of(all.begin(), all.end(), [](const Ped& p) { return carrying(p); });
}

void call()
{
  radio::call("I need a transport unit at my location.", [] { request(); });
}

namespace
{
bool stoppable(const Run& r)
{
  return r.aboard() == 0 && !r.jobs.empty() && r.stage != Stage::Return && r.stage != Stage::Leaving && r.stage != Stage::Done &&
         game::exists(r.car) && game::exists(r.driver()) && !game::dead(r.driver());
}
}

bool canCancel()
{
  return !g_orders.empty() || std::any_of(g_runs.begin(), g_runs.end(), [](const std::unique_ptr<Run>& r) { return stoppable(*r); });
}

void cancel()
{
  if (!canCancel())
    return;
  core::notify("Your prisoners stay with you.");
  radio::say(core::fmt("Copy %s, transport is cancelled.", radio::callsignSpoken().c_str()), true);
  for (const Order& o : g_orders)
    for (const Ped& p : o.who)
      toYou(p, Vehicle{});
  g_orders.clear();
  for (const std::unique_ptr<Run>& r : g_runs)
    if (stoppable(*r))
      r->sendBack(core::now());
}

// Booked without a ride in the transport car (the hospital run: their escort sees to it).
void book(const Ped& p, const char* how)
{
  persona::identify(p);
  const std::string who = persona::name(p);
  const std::vector<std::string> list = persona::charges(p);
  core::log("booked: %s (%s), %d charge(s)", who.c_str(), how, int(list.size()));
  court::file(who, list, persona::of(p).priorArrests, persona::proof(p), persona::conduct(p).filmed,
                evidence::handIn(p));
  std::string text;
  for (const std::string& ch : list)
    text += (text.empty() ? "" : ",") + api::json(ch);
  api::emit("lpdfr.ped.booked", core::fmt("{\"name\":%s,\"charges\":[%s],\"how\":%s}", api::json(who).c_str(),
                                          text.c_str(), api::json(how).c_str()));
  criminals::booked(p, list);
  career::booked(list, who);
  contacts::handOver(p);
  duty::countArrest();
}

// The ambulance has the only one it came for: it follows them to hospital instead.
bool escort(const Vehicle& ambulance, const std::vector<Ped>& patients)
{
  for (const std::unique_ptr<Run>& r : g_runs)
  {
    if (r->stage == Stage::Leaving || r->stage == Stage::Done || r->aboard() > 0 || r->jobs.empty() || !game::exists(r->car) ||
        !game::exists(r->driver()) || game::dead(r->driver()))
      continue;
    if (std::any_of(r->jobs.begin(), r->jobs.end(),
                    [&](const Job& j) { return std::find(patients.begin(), patients.end(), j.ped) == patients.end(); }))
      continue;
    r->jobs.clear();
    r->ambulance = ambulance;
    r->sendBack(core::now());
    return true;
  }
  return false;
}

bool carrying(const Ped& p)
{
  for (const std::unique_ptr<Run>& r : g_runs)
    if (r->stage != Stage::Done && r->has(p))
      return true;
  for (const Order& o : g_orders)
    if (std::find(o.who.begin(), o.who.end(), p) != o.who.end())
      return true;
  return false;
}

bool loading(const Ped& p)
{
  for (const std::unique_ptr<Run>& r : g_runs)
    for (const Hand& h : r->crew)
      if (h.who == p && (h.step == Step::Walk || h.step == Step::Board))
        return true;
  return false;
}

void tick(double now)
{
  if (!g_orders.empty())
    ordersTick(now);
  for (size_t i = 0; i < g_runs.size(); ++i) // (by number: a car sent off may add to the list)
    g_runs[i]->tick(now);
  g_runs.erase(std::remove_if(g_runs.begin(), g_runs.end(), [](const std::unique_ptr<Run>& r) { return r->stage == Stage::Done; }),
               g_runs.end());
  g_riders.erase(std::remove_if(g_riders.begin(), g_riders.end(), takenAway), g_riders.end());
}

void clear()
{
  // Anyone already sitting in a transport car is on their way to jail: booked now, if they aren't yet.
  std::vector<std::string> names;
  for (const std::unique_ptr<Run>& r : g_runs)
  {
    for (Job& j : r->jobs)
      j.aboard = game::exists(r->car) && r->inside(j.ped);
    r->file(&names);
    // The others are nobody's here any more (contacts lets them go).
    r->jobs.erase(std::remove_if(r->jobs.begin(), r->jobs.end(), [](const Job& j) { return !j.filed; }), r->jobs.end());
    r->finish();
  }
  tellBooked(names);
  for (const Ped& p : g_riders) // (nobody looks after them any more: the game's, in a car that drives on)
  {
    game::unclaim(p);
    game::ignoreWorld(p, false);
    game::release(p);
  }
  g_riders.clear();
  g_runs.clear();
  g_orders.clear();
}

std::string hudLine()
{
  // The one nearest to being done with your prisoners.
  int in = 0, all = 0;
  const Run* coming = nullptr;
  for (const std::unique_ptr<Run>& r : g_runs)
  {
    if (!r->working())
      continue;
    if (r->stage == Stage::Driving && !r->fetched && !r->jobs.empty())
    {
      if (!coming || game::distTo(r->car) < game::distTo(coming->car))
        coming = r.get();
    }
    else
      in += r->aboard(), all += int(r->jobs.size());
  }
  // (Short: it stands beside the tow truck's and the coroner's.)
  if (all > 0)
    return core::fmt("Transport loading %d/%d", in, all);
  if (coming)
    return core::fmt("Transport %s", core::distance(game::exists(coming->car) ? game::distTo(coming->car) : 0.f).c_str());
  return g_orders.empty() ? std::string() : std::string("Transport on its way");
}
}
