// The way cleared for arriving units: the game's traffic in a unit's way is taken out of the world, as LSPDFR does,
// so the unit's driver isn't boxed in behind a queue or left to push through it.
//
// What may go: a car the game put on the road, moving or queueing, with its driver at the wheel, and nobody aboard
// who is anybody's. What never goes: your car, anything LPDFR made or keeps (the car you pulled over and the people
// in it, suspects, prisoners, a call's people and cars, units, the tow truck, the transport, the K9 car), anything a
// mission or another mod keeps (every one of those is a mission entity, and so is everything LPDFR keeps), the
// story's people, police and other emergency vehicles, parked and empty cars, long vehicles and anything with a
// trailer, whatever is off the road, the car you're aiming at, and anything at all while you hold traffic stopped.
//
// Removing follows what was found to work on the game's own vehicles in build 1.0.2.1 (VISE's entity notes: the
// delete native crashes on a world vehicle that still has people in it or isn't a mission entity): the people aboard
// are deleted first (each made a mission entity, its tasks ended), and the vehicle, made a mission entity, a frame
// later, once its seats are empty. The game's nearby-vehicle list is all there is to look through: it reaches about
// 60 m round you, so the way is cleared round you and the last stretch to you, which is where units got stuck.
//
// The tow truck asks too (routeFor, spot), with one thing more: the place it is to stand in, past the car it loads,
// is cleared of a parked car as well, when nobody is in it and it is nobody's (out of your view, unless lpdfr.ini
// tow_clear_parked_in_view says otherwise). A parked car has nobody to delete first: it is made a mission entity and
// deleted, as an emptied one is.
#include "clearway.h"
#include "police.h"
#include "fleet.h"

namespace clearway
{
bool enabled = true;

namespace
{
constexpr uint64_t kIsMission = 0xB24B442EEC7E6F09ull;     // IS_ENTITY_A_MISSION_ENTITY (as game::storyPed uses it)
constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;    // _IS_LAW_ENFORCEMENT_VEHICLE (as the light bar uses it)
constexpr uint64_t kMaxPassengers = 0xEA19D1F9563AA0E3ull; // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS (as the transport)
constexpr uint64_t kTrailerOf = 0x613CF8BE307985DCull;     // GET_VEHICLE_TRAILER_VEHICLE (as the tow truck)

struct Route
{
  Vector3 from, goal;
  Vehicle behind;
  bool scene;
  Who who;
  bool held; // also while you hold traffic stopped
};
std::vector<Route> g_routes;
struct Spot
{
  Vector3 at;
  float fx, fy, halfLength, halfWidth;
  bool unitNear, parkedInView, held;
  Who who;
};
std::vector<Spot> g_spots;
// A vehicle whose people are gone: it goes itself on a later frame.
struct Emptied
{
  Vehicle v;
  double at;
};
std::vector<Emptied> g_emptied;
bool g_loaded = false;
double g_next = 0;
int g_taken[kWhoCount] = {}, g_total = 0;
// Cars that were in a unit's way and were left alone, with why (for the arriving unit's line in the log: it tells
// in one test whether a rule here keeps too much).
enum Why
{
  kTake,
  kKept,     // LPDFR's, a mission's, yours
  kService,  // police or another emergency vehicle
  kBig,      // long, or pulling a trailer
  kNoDriver, // parked or empty
  kSomebody, // somebody aboard who is somebody's (or a body)
  kOffRoad,
  kWhyCount
};
struct Left
{
  Vehicle v;
  int why;
  Who who;
};
std::vector<Left> g_left;

void load()
{
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("backup_clear_traffic", 1) != 0;
}

// In your view: its middle, nose or tail on screen.
bool seen(const Vehicle& v)
{
  float x = 0, y = 0;
  for (float along : {0.f, 2.4f, -2.4f})
    if (game::screenPos(game::offset(v, 0.f, along, 0.6f), &x, &y))
      return true;
  return false;
}

// Somebody the game put there who is nobody's: not you, not the story's or a mission's, not police, not known to
// LPDFR in any way.
bool nobodys(const Ped& p)
{
  return game::exists(p) && !game::dead(p) && game::isHuman(p) && !game::isPlayer(p) && !game::claimed(p) &&
         !ENTITY::IS_ENTITY_A_MISSION_ENTITY(p) && !game::storyModel(game::model(p)) && !game::isCop(p) &&
         !contacts::known(p) && !pursuit::involves(p) && !transport::carrying(p);
}

// kTake for a car of the game's traffic that may be taken out (PEOPLE gets who is aboard), else why not.
// parked: a car with nobody in it at all may go too (it stands in the place a unit is to stand in).
int traffic(const Vehicle& v, std::vector<Ped>* people, bool parked)
{
  people->clear();
  if (!game::exists(v) || game::dead(v))
    return kKept;
  if (v == game::myVehicle() || v == contacts::lastVehicle() || v == duty::patrolCar() || v == lightbar::car() ||
      v == radar::locked())
    return kKept;
  if (fleet::madeHere(v) || game::claimed(v) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) || game::attached(v))
    return kKept;
  if (contacts::ownerOf(v).valid())
    return kKept;
  if (game::sirenOn(v) || (game::has(kLawVehicle) && (vh::invoke<uint64_t>(kLawVehicle, v) & 0xFF)))
    return kService;
  if (game::halfLength(v, 2.5f) > 6.5f)
    return kBig; // a bus, a lorry, a train
  if (game::has(kTrailerOf))
  {
    alignas(16) Entity towed{};
    if (VEHICLE::GET_VEHICLE_TRAILER_VEHICLE(v, reinterpret_cast<Any>(&towed)) && towed.valid())
      return kBig;
  }
  // Its driver at the wheel: a parked or abandoned car is never touched (it may be part of a scene).
  const Ped driver = game::driverOf(v);
  int seats = 3;
  if (game::has(kMaxPassengers))
    seats = std::max(0, std::min(7, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v)));
  if (!game::exists(driver))
  {
    if (!parked)
      return kNoDriver;
    // Parked where a unit is to stand: only with every seat empty (a passenger waiting, a body: it stays).
    for (int seat = 0; seat < seats; ++seat)
      if (game::exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat)))
        return kSomebody;
    return kTake;
  }
  if (!nobodys(driver))
    return kSomebody;
  people->push_back(driver);
  for (int seat = 0; seat < seats; ++seat)
  {
    const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
    if (!game::exists(p))
      continue;
    if (!nobodys(p))
      return kSomebody; // somebody's passenger: the whole car stays
    people->push_back(p);
  }
  // On a road (not a boat, an aircraft, a car in a car park or a driveway).
  const Vector3 at = game::pos(v);
  Vector3 node;
  if (!fleet::roadAt(at, &node, nullptr) || game::dist2d(node, at) > 12.f || std::fabs(node.z - at.z) > 2.5f)
    return kOffRoad;
  return kTake;
}

// How far P is from the line A-B on the map, and how far along it (0 at A, 1 at B).
float offLine(Vector3 p, Vector3 a, Vector3 b, float* along)
{
  const float vx = b.x - a.x, vy = b.y - a.y;
  const float len2 = vx * vx + vy * vy;
  float t = len2 > 0.01f ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / len2 : 0.f;
  *along = t;
  t = std::max(0.f, std::min(1.f, t));
  const float dx = p.x - (a.x + vx * t), dy = p.y - (a.y + vy * t);
  return std::sqrt(dx * dx + dy * dy);
}

// Why this car is in a unit's way (why is nullptr: it isn't), whose unit, and whether it may go though it's parked.
struct Way
{
  const char* why = nullptr;
  Who who = kUnits;
  bool parked = false;
};
Way inTheWay(const Vehicle& v, bool inView, float fromMe)
{
  const Vector3 at = game::pos(v);
  // The place a unit is to stand in: out of your view whatever stands there goes, parked or not (never right beside
  // you); in view only what stands still once the unit is nearly there, as behind your car below.
  for (const Spot& s : g_spots)
  {
    const float dx = at.x - s.at.x, dy = at.y - s.at.y;
    const float ahead = dx * s.fx + dy * s.fy, side = dx * s.fy - dy * s.fx;
    if (std::fabs(ahead) > s.halfLength + 2.f || std::fabs(side) > s.halfWidth + 0.9f || std::fabs(at.z - s.at.z) > 3.f)
      continue;
    if (!inView && fromMe > 8.f)
      return {"standing where a unit is to pull up", s.who, true};
    if (inView && s.unitNear && game::speed(v) < 3.f && fromMe > 9.f)
      return {"standing where a unit is to pull up (in view: the unit is nearly there)", s.who, s.parkedInView};
  }
  for (const Route& r : g_routes)
  {
    // The strip of road behind the car a unit pulls up behind: a queue standing there is where the unit has to go.
    // Out of your view it just goes; in view only a car standing still, once the unit is nearly there, and never
    // right beside you.
    if (game::exists(r.behind))
    {
      const Vector3 o = game::pos(r.behind), f = game::offset(r.behind, 0.f, 1.f, 0.f),
                    s = game::offset(r.behind, 1.f, 0.f, 0.f);
      const float dx = at.x - o.x, dy = at.y - o.y;
      const float side = dx * (s.x - o.x) + dy * (s.y - o.y), ahead = dx * (f.x - o.x) + dy * (f.y - o.y);
      if (std::fabs(side) < 2.6f && ahead < -3.5f && ahead > -45.f)
      {
        if (!inView)
          return {"standing where a unit pulls up behind your car", r.who, false};
        if (game::dist2d(r.from, r.goal) < 90.f && game::speed(v) < 3.f && fromMe > 9.f)
          return {"standing where a unit pulls up behind your car (in view: the unit is nearly there)", r.who, false};
      }
    }
    if (inView || fromMe < 12.f)
      continue;
    float along = 0.f;
    if (offLine(at, r.from, r.goal, &along) < 7.f && along > 0.02f && along < 1.02f && game::dist2d(at, r.from) > 6.f)
      return {"between a unit and where it is going", r.who, false};
    if (r.scene && game::dist2d(at, r.goal) < 22.f)
      return {"on the road where a unit is arriving", r.who, false};
  }
  return {};
}
} // namespace

void route(Vector3 from, Vector3 goal, const Vehicle& behind, bool scene)
{
  if (g_routes.size() < 8)
    g_routes.push_back({from, goal, behind, scene, kUnits, false});
}

void routeFor(Who who, Vector3 from, Vector3 goal, bool scene, bool held)
{
  if (g_routes.size() < 8)
    g_routes.push_back({from, goal, Vehicle{}, scene, who, held});
}

void spot(Who who, Vector3 at, float heading, float halfLength, float halfWidth, bool unitNear, bool parkedInView, bool held)
{
  const float r = heading * 0.0174533f;
  if (g_spots.size() < 4)
    g_spots.push_back({at, -std::sin(r), std::cos(r), halfLength, halfWidth, unitNear, parkedInView, held, who});
}

void tick(double now)
{
  if (!g_loaded)
    load();
  // Cars emptied on an earlier frame: gone now (their seats are empty; one that isn't is left alone).
  for (size_t i = 0; i < g_emptied.size();)
  {
    Emptied& e = g_emptied[i];
    if (now <= e.at)
    {
      ++i;
      continue;
    }
    Vehicle v = e.v;
    if (game::exists(v) && v != game::myVehicle() && !game::exists(game::driverOf(v)))
      game::removeVehicle(v);
    g_emptied.erase(g_emptied.begin() + long(i));
  }
  std::vector<Route> routes;
  std::vector<Spot> spots;
  routes.swap(g_routes); // asked again every tick while a unit is coming
  spots.swap(g_spots);
  // Without the mission-entity test or the on-screen test nothing can be told apart: nothing is taken out.
  constexpr uint64_t kWorldToScreen = 0x3374F13934AF2850ull; // what game::screenPos asks
  if (!enabled || (routes.empty() && spots.empty()) || now < g_next || !game::has(kIsMission) || !game::has(kWorldToScreen))
    return;
  // Traffic you stopped yourself (traffic control) is your scene: nothing is taken out while the road is closed,
  // but for a unit that asked for it (the tow truck, stuck behind the queue you hold), and then out of your view.
  if (scene::trafficStopped())
  {
    routes.erase(std::remove_if(routes.begin(), routes.end(), [](const Route& r) { return !r.held; }), routes.end());
    spots.erase(std::remove_if(spots.begin(), spots.end(), [](const Spot& s) { return !s.held; }), spots.end());
    if (routes.empty() && spots.empty())
      return;
  }
  g_next = now + 0.35;
  g_routes = routes;
  g_spots = spots;
  const Entity aimed = game::aimedAt();
  // The people of the call you're on (they're kept by the call already; asked for all the same).
  std::vector<Ped> called;
  for (const callouts::Person& person : callouts::people())
    called.push_back(person.ped);
  int took = 0;
  std::vector<Ped> people;
  for (const Vehicle& v : game::nearbyVehicles(75.f, 48))
  {
    if (took >= 2)
      break; // a couple a pass: a queue is gone in a second or two, and no frame is long
    if (v == aimed || std::any_of(g_emptied.begin(), g_emptied.end(), [&](const Emptied& e) { return e.v == v; }))
      continue;
    const float fromMe = game::distTo(v);
    const bool inView = seen(v);
    const Way way = inTheWay(v, inView, fromMe);
    const char* why = way.why;
    if (!why)
      continue;
    // (Held traffic goes only out of your view, whatever else is asked.)
    if (inView && scene::trafficStopped())
      continue;
    const int verdict = traffic(v, &people, way.parked);
    if (verdict != kTake)
    {
      if (g_left.size() < 64 &&
          std::none_of(g_left.begin(), g_left.end(), [&](const Left& l) { return l.v == v && l.who == way.who; }))
        g_left.push_back({v, verdict, way.who});
      continue;
    }
    if (std::find(people.begin(), people.end(), aimed) != people.end() ||
        std::any_of(people.begin(), people.end(),
                    [&](const Ped& p) { return std::find(called.begin(), called.end(), p) != called.end(); }))
      continue;
    ++took, ++g_taken[way.who], ++g_total;
    if (people.empty())
      core::log("clearway: a parked car %.0f m from you taken out, nobody in it (%s%s); %d so far", fromMe, why,
                way.who == kTow ? ", for the tow truck" : "", g_total);
    else
      core::log("clearway: a car %.0f m from you taken out with the %d aboard (%s%s); %d so far", fromMe,
                int(people.size()), why, way.who == kTow ? ", for the tow truck" : "", g_total);
    for (const Ped& p : people)
    {
      Entity e = p;
      game::removePed(e);
    }
    g_emptied.push_back({v, now});
  }
  g_routes.clear();
  g_spots.clear();
}

std::string summary(Who who)
{
  int left[kWhyCount] = {}, all = 0;
  for (const Left& l : g_left)
    if (l.who == who)
      ++left[l.why], ++all;
  const std::string text =
      core::fmt("%d car(s) of traffic taken out of the way; %d in the way left alone (%d kept by LPDFR, a mission or "
                "you, %d emergency, %d long or towing, %d with nobody driving, %d with somebody's aboard, %d off the "
                "road)%s",
                g_taken[who], all, left[kKept], left[kService], left[kBig], left[kNoDriver], left[kSomebody],
                left[kOffRoad], enabled ? "" : " (clearing is switched off)");
  g_taken[who] = 0;
  g_left.erase(std::remove_if(g_left.begin(), g_left.end(), [&](const Left& l) { return l.who == who; }), g_left.end());
  return text;
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("backup_clear_traffic", enabled ? 1 : 0);
  ini.save(core::iniPath());
  g_loaded = true;
}
} // namespace clearway
