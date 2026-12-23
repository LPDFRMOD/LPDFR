// Units coming to you off the road, and leaving again. The search and the driving are worked out in wayin.h; here the
// game is asked about the ground, the trees and the roads (a millisecond a frame at most), and the driver is told.

#include "offroad.h"

#include "approach.h"
#include "core.h"
#include "fleet.h"
#include "police.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace offroad
{
namespace
{
constexpr uint64_t kGroundZ = 0x9CE61954D5D63565ull;  // GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec3, z*, normal*)
constexpr uint64_t kWater = 0x5D9D3FC0230C96F5ull;    // GET_WATER_HEIGHT_NO_WAVES(vec3, height*)
constexpr uint64_t kRay = 0x5CE1AA79C886F927ull;      // START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE
constexpr uint64_t kRayResult = 0xAEF704E212175383ull; // GET_SHAPE_TEST_RESULT
constexpr uint64_t kForward = 0x60ED09180606D50Bull;  // SET_VEHICLE_FORWARD_SPEED
constexpr int kSolid = 1 | 16;                        // the map and objects (as game::clearLos)
constexpr double kShare = 1.2;                        // ms a frame

double g_used = 0;    // ms of this frame
int g_enabled = -1;   // lpdfr.ini units_off_road
int g_rays = 0, g_answers = 0, g_hits = 0;
bool g_raysOff = false; // the game doesn't answer them: trees are found out by driving into them

double msNow()
{
  static LARGE_INTEGER s_f{};
  if (!s_f.QuadPart)
    QueryPerformanceFrequency(&s_f);
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return double(t.QuadPart) * 1000.0 / double(s_f.QuadPart);
}

// How far the nearest road's line is: its node there, and 20 m of road either way along it (nodes can be 50 m apart).
float roadLine(Vector3 at, Vector3* node)
{
  float h = 0.f;
  if (!fleet::roadAt(at, node, &h))
    return 1e6f;
  h *= 0.0174532925f;
  const float x = at.x - node->x, y = at.y - node->y;
  const float along = std::fabs(y * std::cos(h) - x * std::sin(h)), side = std::fabs(x * std::cos(h) + y * std::sin(h));
  return pathdrive::hyp(std::max(0.f, along - 20.f), side);
}

struct Real : wayin::World
{
  double from = msNow();
  ~Real() override { g_used += msNow() - from; }
  bool more() override { return g_used + msNow() - from < kShare; }
  bool ground(float x, float y, float z, float* gz, float* level) override
  {
    alignas(16) float at[4] = {}, n[4] = {};
    if (!game::has(kGroundZ) ||
        !MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(game::vec(x, y, z + 2.f), Any(reinterpret_cast<uintptr_t>(at)),
                                                    Any(reinterpret_cast<uintptr_t>(n))) ||
        at[0] == 0.f || std::fabs(at[0] - z) > 3.5f)
      return false;
    *gz = at[0];
    *level = n[2] > 0.01f ? n[2] : 1.f;
    return true;
  }
  bool wet(float x, float y, float z) override
  {
    alignas(16) float h[4] = {};
    return game::has(kWater) &&
           WATER::GET_WATER_HEIGHT_NO_WAVES(game::vec(x, y, z + 1.f), Any(reinterpret_cast<uintptr_t>(h))) && h[0] > z + 0.5f &&
           h[0] < z + 60.f;
  }
  bool hit(const wayin::P& a, const wayin::P& b) override
  {
    if (g_raysOff || !game::has(kRay) || !game::has(kRayResult))
      return false;
    ++g_rays;
    const int h = int(vh::invoke<uint64_t>(kRay, game::vec(a.x, a.y, a.z), game::vec(b.x, b.y, b.z), int32_t(kSolid), Entity{},
                                           int32_t(7)) & 0xFFFFFFFF);
    alignas(16) uint8_t yes[32] = {}, end[32] = {}, normal[32] = {}, ent[32] = {};
    const int st = int(vh::invoke<uint64_t>(kRayResult, int32_t(h), reinterpret_cast<Any>(yes), reinterpret_cast<Any>(end),
                                           reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE) & 0xFF);
    if (st == 2)
      ++g_answers;
    else if (g_answers == 0 && g_rays >= 60)
    {
      g_raysOff = true;
      core::log("offroad: the game doesn't answer the rays that look for trees: units find their way round them by trying");
    }
    if (st != 2 || !yes[0])
      return false;
    ++g_hits;
    return true;
  }
  float toRoad(float x, float y, float z) override
  {
    Vector3 node{};
    const float d = roadLine(game::vec(x, y, z), &node);
    return d > 1e5f || std::fabs(node.z - z) > 4.f ? 14.f : d; // (none, or one above or below: asked again 8 m on)
  }
};

// The ground round one place, for every unit that goes there.
struct Spot
{
  wayin::Goal goal;
  wayin::Ground ground;
  wayin::Search entry; // from the place to the nearest road
  bool have = false, noWay = false;
  int legs = 1;
  wayin::P at{};       // where the way in leaves the road
  double begun = 0, wanted = 0;
  std::vector<wayin::Box> cars;
};
std::vector<std::unique_ptr<Spot>> g_spots;

struct End // where a unit is going to stand, or stands: another picks a place of its own
{
  Vehicle car;
  wayin::Box box;
  double at;
};
std::vector<End> g_ends;

struct Leaver
{
  std::string who;
  Ped driver;
  Vehicle car;
  Ride ride;
  Vector3 from{}, road{};
  float speed;
  int style;
  double since;
};
std::vector<std::unique_ptr<Leaver>> g_leavers;

wayin::P point(Vector3 v) { return {v.x, v.y, v.z}; }

bool enabled()
{
  if (g_enabled < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_enabled = ini.geti("units_off_road", 1) != 0 ? 1 : 0;
  }
  return g_enabled == 1;
}

// (The middle of a car is about 0.6 m above the ground.)
pathdrive::Car carOf(const Vehicle& v)
{
  const Vector3 p = game::pos(v);
  const float h = game::heading(v) * 0.0174532925f;
  return {p.x, p.y, p.z - 0.6f, -std::sin(h), std::cos(h), game::speed(v)};
}

void begin(Spot& s, double now)
{
  s.begun = now;
  s.ground.begin(s.goal.at);
  // Where you drove yourself can be driven: the trees there needn't be looked for.
  const std::vector<pathdrive::Point>& road = approach::road(nullptr);
  for (size_t i = 1; i < road.size(); ++i)
  {
    const pathdrive::Point &a = road[i - 1], &b = road[i];
    if (pathdrive::hyp(b.x - a.x, b.y - a.y) < 12.f)
      for (float f : {0.f, 0.33f, 0.67f, 1.f})
        s.ground.driven({a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f - 0.6f});
  }
}

// From the place to the nearest road, round what stands about now.
void lookForWay(Spot& s)
{
  Vector3 node{};
  const Vector3 at = game::vec(s.goal.at.x, s.goal.at.y, s.goal.at.z);
  const wayin::P aim = fleet::roadAt(at, &node, nullptr) ? point(node) : s.goal.at;
  s.entry.begin(s.ground, wayin::startsOf(s.ground, s.goal), true, aim, 0, 1, false, s.cars, 0.3f, -1, 2.7f);
}

Spot* spotFor(const Where& w, double now)
{
  for (auto& s : g_spots)
    if (!s->goal.out && s->goal.tail == w.tow && s->goal.slot == w.behind && s->legs == (w.truck ? 2 : 1) &&
        pathdrive::hyp(s->goal.at.x - w.at.x, s->goal.at.y - w.at.y) < (w.tow || w.behind ? 2.5f : 10.f) &&
        std::fabs(s->goal.at.z - w.at.z) < 6.f)
    {
      s->wanted = now;
      return s.get();
    }
  auto s = std::make_unique<Spot>();
  const float h = w.placeH * 0.0174532925f;
  s->goal.at = point(w.at);
  s->goal.at.z -= 0.6f;
  s->goal.ring = w.ring;
  s->goal.tail = w.tow;
  s->goal.past = w.past;
  s->goal.slot = w.behind;
  s->goal.place = point(w.place);
  s->goal.fx = -std::sin(h), s->goal.fy = std::cos(h);
  s->legs = w.truck ? 2 : 1;
  s->wanted = now;
  begin(*s, now);
  if (g_spots.size() >= 6)
    g_spots.erase(std::min_element(g_spots.begin(), g_spots.end(), [](const auto& a, const auto& b) { return a->wanted < b->wanted; }));
  g_spots.push_back(std::move(s));
  return g_spots.back().get();
}

// The ground a unit leaves over: what was looked at on the way in, if it stands on it.
Spot* spotOut(Vector3 at, double now)
{
  for (auto& s : g_spots)
    if (pathdrive::hyp(s->goal.at.x - at.x, s->goal.at.y - at.y) < 70.f && std::fabs(s->goal.at.z - at.z) < 4.f)
    {
      s->wanted = now;
      return s.get();
    }
  auto s = std::make_unique<Spot>();
  s->goal.at = point(at);
  s->goal.at.z -= 0.6f;
  s->goal.out = true;
  s->wanted = now;
  begin(*s, now);
  g_spots.push_back(std::move(s));
  return g_spots.back().get();
}

// What stands about, and who is near the unit, twice a second.
void lookRound(Ride& r, const Vehicle& car, double now)
{
  if (now < r.lookAt)
    return;
  r.lookAt = now + 0.5;
  r.cars.clear();
  r.people.clear();
  for (const Vehicle& v : game::nearbyVehicles(190.f, 96))
    if (v != car && !game::attached(v))
      r.cars.push_back(v);
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine) && mine != car && std::find(r.cars.begin(), r.cars.end(), mine) == r.cars.end())
    r.cars.push_back(mine);
  const Vector3 here = game::pos(car);
  for (const Ped& p : game::nearbyPeds(std::min(190.f, game::distTo(car) + 40.f), 96))
    if (!game::inVehicle(p) && !game::dead(p) && game::dist2d(game::pos(p), here) < 40.f)
      r.people.push_back(p);
  if (!game::inVehicle(game::me()))
    r.people.push_back(game::me());
}

void around(const Ride& r, const Vehicle& car, double now, std::vector<wayin::Box>* boxes, std::vector<pathdrive::Body>* bodies)
{
  const Vector3 here = game::pos(car);
  for (const Vehicle& v : r.cars)
    if (game::exists(v))
    {
      const pathdrive::Car o = carOf(v);
      const float half = game::halfLength(v, 2.5f);
      if (o.speed < 1.f)
        boxes->push_back({o.x, o.y, o.fx, o.fy, half});
      if (pathdrive::hyp(o.x - here.x, o.y - here.y) < 70.f)
        bodies->push_back({o.x, o.y, o.z, o.fx, o.fy, o.speed, half, false, true}); // (never passed: the way goes round it)
    }
  for (const Ped& p : r.people)
    if (game::exists(p))
    {
      const Vector3 at = game::pos(p);
      bodies->push_back({at.x, at.y, at.z, 0.f, 1.f, 0.f, 0.3f, true, false});
    }
  g_ends.erase(std::remove_if(g_ends.begin(), g_ends.end(), [now](const End& e) { return !game::exists(e.car) || now - e.at > 60.0; }),
               g_ends.end());
  for (const End& e : g_ends)
    if (e.car != car)
      boxes->push_back(e.box);
}

// Asks wayin.h what to do and tells the driver. Every frame while it looks for a way or backs up, else ten times a second.
wayin::Do step(Ride& r, const char* who, const Ped& driver, const Vehicle& car, Spot& s, const wayin::Goal& goal,
               const wayin::Setting& set, double now, Vector3* by)
{
  using wayin::Do;
  const wayin::Ride::Phase was = r.way.phase;
  if (was != wayin::Ride::Planning && was != wayin::Ride::Backing && now - r.planAt < 0.1)
    return r.told;
  const float dt = float(std::min(0.5, now - r.planAt));
  r.planAt = now;
  lookRound(r, car, now);
  std::vector<wayin::Box> boxes;
  std::vector<pathdrive::Body> bodies;
  around(r, car, now, &boxes, &bodies);
  wayin::Cmd c;
  {
    Real world;
    c = wayin::drive(r.way, s.ground, world, goal, set, carOf(car), boxes, bodies, now, dt);
  }
  if (r.way.news)
  {
    if (!std::strcmp(r.way.news, "a way was found"))
    {
      core::log("offroad: %s: a way of %.0f m found in %.1f s%s", who, r.way.newsA, r.way.newsB,
                r.way.phase == wayin::Ride::Backing ? ", after backing up" : "");
      if (!goal.out && !r.way.way.empty())
      {
        const wayin::P &e = r.way.way.back(), &b = r.way.way[r.way.way.size() >= 2 ? r.way.way.size() - 2 : 0];
        const float l = std::max(0.1f, pathdrive::hyp(e.x - b.x, e.y - b.y));
        g_ends.erase(std::remove_if(g_ends.begin(), g_ends.end(), [&](const End& x) { return x.car == car; }), g_ends.end());
        g_ends.push_back({car, {e.x, e.y, (e.x - b.x) / l, (e.y - b.y) / l, set.half}, now});
      }
    }
    else if (!std::strcmp(r.way.news, "no way through"))
      core::log("offroad: %s: no way through, %.0f m from the place (%.0f squares tried last, %d cars standing about, the "
                "way in %s)",
                who, r.way.newsA, r.way.newsB, int(boxes.size()), set.known ? "is known" : "isn't");
    else
      core::log("offroad: %s: %s, %.0f m from %s", who, r.way.news, r.way.newsA, goal.out ? "where it stood" : "the place");
    r.way.news = nullptr;
  }
  if (r.way.phase == wayin::Ride::Backing && was != wayin::Ride::Backing)
    game::clearTasks(driver, false);
  switch (c.what)
  {
  case Do::Brake:
    if (r.told != Do::Brake || now - r.toldAt > 0.4)
      r.toldAt = now, game::brake(driver, car, 600);
    break;
  case Do::Steer:
    if (r.told != Do::Steer || now - r.toldAt > 0.25)
    {
      r.toldAt = now;
      fleet::driveStraight(driver, car, game::vec(c.x, c.y, c.z), c.speed);
    }
    break;
  case Do::Back:
    if (game::has(kForward))
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, c.speed, FALSE);
    break;
  case Do::Road:
    *by = game::vec(c.x, c.y, c.z);
    break;
  case Do::Nothing:
  case Do::There:
    break;
  }
  if (r.told == Do::Back && c.what != Do::Back && game::has(kForward))
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, 0.f, FALSE);
  r.told = c.what;
  return c.what;
}

// Would you see a car there? On screen, and the ground, the trees and the buildings don't hide it.
bool shown(Vector3 at)
{
  const float d = game::dist2d(game::pos(game::me()), at);
  if (d < 22.f)
    return true;
  if (d > 260.f)
    return false;
  const Vector3 cam = game::camPos();
  Real world;
  for (const auto& o : {std::pair<float, float>{0.f, 0.f}, {2.6f, 0.f}, {-2.6f, 0.f}, {0.f, 2.6f}, {0.f, -2.6f}})
    for (float up : {0.5f, 1.7f})
    {
      const Vector3 p = game::vec(at.x + o.first, at.y + o.second, at.z + up);
      float x = 0.f, y = 0.f;
      if (game::screenPos(p, &x, &y) && (g_answers == 0 || !world.hit(point(cam), point(p))))
        return true;
    }
  return false;
}

// A unit that found no way through is put further along the way in (MUST: near the place, when there's no way in at
// all), where you can see neither it nor the spot, and drives the rest. FALSE: not just now.
bool putFurther(Ride& r, const char* who, const Vehicle& car, Spot& s, const Where& where, const std::vector<wayin::Box>& cars)
{
  if (fleet::building(car) || shown(game::pos(car)))
    return false;
  const float half = game::halfLength(car, 2.7f);
  auto freeAt = [&](const wayin::P& p) {
    for (const wayin::Box& b : cars)
      if (pathdrive::hyp(p.x - b.x, p.y - b.y) < half + b.half + 0.8f)
        return false;
    return pathdrive::hyp(p.x - where.at.x, p.y - where.at.y) > half + 3.f;
  };
  const std::vector<wayin::P>& k = s.entry.way;
  std::vector<std::pair<float, size_t>> spots; // how good, which point
  std::vector<wayin::P> near_;
  if (s.have && k.size() >= 6)
  {
    std::vector<float> left(k.size(), 0.f);
    for (size_t i = k.size() - 1; i-- > 0;)
      left[i] = left[i + 1] + pathdrive::hyp(k[i + 1].x - k[i].x, k[i + 1].y - k[i].y);
    for (size_t i = 0; i + 1 < k.size(); ++i)
      if (left[i] > 6.f && left[i] < left[0] - 12.f)
        spots.push_back({std::fabs(left[i] - 40.f), i}); // you see it drive up the last stretch
  }
  else if (s.noWay && where.must)
    for (int c = 0; c < int(s.ground.cells.size()); ++c)
      if (s.ground.cells[size_t(c)].state == 1)
      {
        const wayin::P p = s.ground.at(c);
        const float d = pathdrive::hyp(p.x - where.at.x, p.y - where.at.y);
        if (d > 7.f && d < 45.f)
          spots.push_back({std::fabs(d - 14.f), near_.size()}), near_.push_back(p);
      }
  std::sort(spots.begin(), spots.end());
  int looked = 0;
  for (const auto& at : spots)
  {
    const wayin::P p = near_.empty() ? k[at.second] : near_[at.second];
    if (!freeAt(p))
      continue;
    if (++looked > 24)
      break;
    if (shown(game::vec(p.x, p.y, p.z)))
      continue;
    const wayin::P to = near_.empty() ? k[at.second + 1] : point(where.at);
    game::teleport(car, game::vec(p.x, p.y, p.z + 0.7f));
    game::setHeading(car, float(std::fmod(std::atan2(-(to.x - p.x), to.y - p.y) * 57.29578 + 360.0, 360.0)));
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
    r.way = wayin::Ride{};
    if (near_.empty())
      wayin::follow(r.way, std::vector<wayin::P>(k.begin() + long(at.second), k.end()), false);
    else
    {
      r.way.phase = wayin::Ride::Arrived;
      r.way.way = {p};
    }
    core::log("offroad: %s: put %s, %.0f m from the place, out of your view", who,
              near_.empty() ? "further along the way in" : "near it (there's no way in at all)",
              pathdrive::hyp(p.x - where.at.x, p.y - where.at.y));
    return true;
  }
  return false;
}
} // namespace

bool away(Vector3 at, float far_)
{
  Vector3 node{};
  return roadLine(at, &node) > far_ || std::fabs(node.z - at.z) > 5.f;
}

Does drive(Ride& r, const char* who, const Ped& driver, const Vehicle& car, const Where& where, float top, double now, Vector3* by)
{
  r.noWay = false;
  if (!enabled() || !game::exists(driver) || !game::exists(car) || game::driverOf(car) != driver ||
      !game::has(kGroundZ))
    return Does::Not;
  if (r.over)
  {
    if (game::dist2d(where.at, r.overFor) < 25.f)
    {
      r.noWay = r.off;
      return Does::Not;
    }
    r = Ride{}; // somewhere else now
  }
  const Vector3 target = where.behind ? where.place : where.at;
  if (now >= r.offAt || game::dist2d(target, r.offFor) > 6.f)
  {
    r.offAt = now + 2.0;
    r.offFor = target;
    r.off = away(target, where.tow || where.behind ? 13.f : 21.f);
  }
  // You went somewhere else since it got there, or since it was given up.
  if (!r.way.busy() && r.way.phase != wayin::Ride::Idle && !r.way.way.empty() &&
      pathdrive::hyp(r.way.way.back().x - where.at.x, r.way.way.back().y - where.at.y) > where.ring + 30.f)
    r.way = wayin::Ride{};
  // Beside a road: only when it drives past you.
  const float d = game::dist2d(game::pos(car), where.at);
  if (!r.off && !r.way.busy())
  {
    if (r.way.phase == wayin::Ride::Arrived)
      return Does::There;
    r.way.best = std::min(r.way.best, d);
    if ((r.way.phase == wayin::Ride::Failed && now < r.way.until) || r.way.best > 70.f || d < r.way.best + 12.f || d > 160.f)
      return Does::Not;
  }
  else if (d > 700.f)
    return Does::Not;
  Spot* s = spotFor(where, now);
  wayin::Setting set;
  set.top = top;
  set.legs = where.truck ? 2 : 1;
  set.half = game::halfLength(car, 2.7f);
  set.offRoad = r.off;
  set.haveEntry = s->have, set.noWay = s->noWay;
  set.entry = s->at;
  set.known = s->have ? &s->entry.way : nullptr;
  switch (step(r, who, driver, car, *s, s->goal, set, now, &r.by))
  {
  case wayin::Do::There:
    return Does::There;
  case wayin::Do::Road:
    *by = r.by;
    if (!r.said)
    {
      r.said = true;
      core::log("offroad: %s comes by road to where the way in leaves it, %.0f m from the place", who,
                game::dist2d(r.by, where.at));
    }
    return Does::Road;
  case wayin::Do::Nothing:
  {
    const bool failed = r.way.phase == wayin::Ride::Failed || (s->noWay && where.must);
    r.noWay = r.off && (s->noWay || failed);
    if (!r.off || !failed)
      return Does::Not;
    if (r.failedAt == 0)
      r.failedAt = now;
    if (r.put < 2 && now - r.failedAt < 12.0 && (s->have || where.must))
    {
      // It waits a moment for you to look elsewhere.
      if (r.way.phase == wayin::Ride::Failed)
        r.way.until = now + 1.0;
      if (now >= r.nextPut)
      {
        r.nextPut = now + 0.5;
        std::vector<wayin::Box> boxes;
        std::vector<pathdrive::Body> bodies;
        lookRound(r, car, now);
        around(r, car, now, &boxes, &bodies);
        if (putFurther(r, who, car, *s, where, boxes))
        {
          ++r.put;
          r.failedAt = 0;
          r.toldAt = 0;
          r.noWay = false;
          return Does::Driving;
        }
        game::brake(driver, car, 900);
      }
      return Does::Driving;
    }
    r.over = true;
    r.overFor = where.at;
    core::log("offroad: %s: given up, %.0f m from the place: as near as the road goes", who, d);
    return Does::Not;
  }
  default:
    return Does::Driving;
  }
}

bool leaving(const Vehicle& car)
{
  return std::any_of(g_leavers.begin(), g_leavers.end(), [&](const auto& l) { return l->car == car; });
}

void cancel(const Vehicle& car)
{
  g_leavers.erase(std::remove_if(g_leavers.begin(), g_leavers.end(), [&](const auto& l) { return l->car == car; }),
                  g_leavers.end());
}

bool seeOff(const char* who, const Ped& driver, const Vehicle& car, float speed, int style)
{
  if (leaving(car))
    return true;
  g_ends.erase(std::remove_if(g_ends.begin(), g_ends.end(), [&](const End& e) { return e.car == car; }), g_ends.end());
  if (!game::exists(driver) || !game::exists(car))
    return false;
  const Vector3 at = game::pos(car);
  Vector3 node{};
  if (!enabled() || !game::has(kGroundZ) || game::driverOf(car) != driver || game::distTo(car) > 170.f || !away(at, 9.f) ||
      !fleet::roadAt(at, &node, nullptr) || game::dist2d(node, at) > 170.f)
  {
    game::driveWander(driver, car, speed, style);
    return false;
  }
  auto l = std::make_unique<Leaver>();
  l->who = who, l->driver = driver, l->car = car, l->from = at, l->road = node, l->speed = speed, l->style = style;
  l->since = core::now();
  g_leavers.push_back(std::move(l));
  return true;
}

void tick(double now)
{
  g_used = 0;
  // The ways in still being looked for.
  g_spots.erase(std::remove_if(g_spots.begin(), g_spots.end(), [now](const auto& s) { return now - s->wanted > 90.0; }), g_spots.end());
  for (auto& s : g_spots)
  {
    if (s->goal.out || s->have || s->noWay || now - s->wanted > 2.0)
      continue;
    if (s->cars.empty())
    {
      Ride r;
      std::vector<pathdrive::Body> none;
      lookRound(r, Vehicle{}, now);
      for (const Vehicle& v : r.cars)
      {
        const pathdrive::Car o = carOf(v);
        if (o.speed < 1.f)
          s->cars.push_back({o.x, o.y, o.fx, o.fy, game::halfLength(v, 2.5f)});
      }
      s->cars.push_back({1e7f, 1e7f, 0.f, 1.f, 1.f}); // (looked)
      lookForWay(*s);
    }
    Real world;
    if (!s->entry.run(s->ground, world))
      break; // this frame's share is used up
    if (s->entry.found && !s->entry.way.empty())
    {
      s->have = true;
      s->at = s->entry.way.front();
      float len = 0.f;
      for (size_t i = 1; i < s->entry.way.size(); ++i)
        len += pathdrive::hyp(s->entry.way[i].x - s->entry.way[i - 1].x, s->entry.way[i].y - s->entry.way[i - 1].y);
      core::log("offroad: a way in to a place off the road: %.0f m from the road at (%.0f, %.0f), found in %.1f s (%d squares "
                "of ground looked at, %d can't be driven; %d rays, %d hit something)",
                len, s->at.x, s->at.y, now - s->begun, s->ground.looked, s->ground.shut, g_rays, g_hits);
    }
    else
    {
      s->noWay = true;
      core::log("offroad: no way in from any road to a place off it (%.1f s; %d squares of ground looked at, %d can't be "
                "driven; %d rays, %d hit something)",
                now - s->begun, s->ground.looked, s->ground.shut, g_rays, g_hits);
    }
  }
  // Units on their way out.
  for (size_t i = 0; i < g_leavers.size();)
  {
    Leaver& l = *g_leavers[i];
    const bool there = game::exists(l.car) && game::exists(l.driver) && !game::dead(l.driver) && game::driverOf(l.car) == l.driver;
    bool done = !there;
    if (there)
    {
      Spot* s = spotOut(l.from, now);
      wayin::Goal goal;
      goal.out = true;
      goal.at = point(l.from);
      goal.place = point(l.road);
      wayin::Setting set;
      set.top = 7.f;
      set.half = game::halfLength(l.car, 2.7f);
      set.legs = set.half > 3.6f ? 2 : 1;
      Vector3 by{};
      const wayin::Do what = step(l.ride, l.who.c_str(), l.driver, l.car, *s, goal, set, now, &by);
      if (what == wayin::Do::Nothing || what == wayin::Do::There || now - l.since > 90.0)
      {
        done = true;
        core::log("offroad: %s drives on with the traffic, %.0f s after setting off", l.who.c_str(), now - l.since);
        game::driveWander(l.driver, l.car, l.speed, l.style);
        PED::SET_PED_KEEP_TASK(l.driver, TRUE);
      }
    }
    if (done)
      g_leavers.erase(g_leavers.begin() + long(i));
    else
      ++i;
  }
}

void clear()
{
  g_spots.clear();
  g_ends.clear();
  g_leavers.clear();
}
} // namespace offroad
