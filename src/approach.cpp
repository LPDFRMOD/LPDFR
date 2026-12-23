// Units driving in to your parked car (a traffic stop, a scene by the road). The road you drove there is kept, a point
// every few metres; a unit joins it and is steered along it to its place behind your car: the driver is told a point
// about a second ahead and how fast, again every 0.3 s. The game's own route driving made units stop in the road and set
// off again with the wheels spinning (in the log: 40 m in 23 s, then the last 48 m, steered straight, in 6.6 s).

#include "approach.h"

#include "core.h"
#include "fleet.h"
#include "police.h"

#include <algorithm>
#include <cmath>

namespace approach
{
namespace
{
constexpr float kStep = 4.5f;      // metres between points
constexpr size_t kKeep = 180;      // about 800 m of road
constexpr float kNear = 75.f;      // what is this near a unit is looked at

Vehicle g_car;                     // whose road it is
std::vector<pathdrive::Point> g_road;
uint64_t g_base = 0;               // the id of g_road[0]
double g_next = 0;

pathdrive::Car carOf(const Vehicle& v)
{
  const Vector3 p = game::pos(v);
  const float h = game::heading(v) * 0.0174532925f; // 0 north, 90 west
  return {p.x, p.y, p.z, -std::sin(h), std::cos(h), game::speed(v)};
}

float headingOf(float x, float y)
{
  const float h = std::atan2(-x, y) * 57.2957795f;
  return h < 0.f ? h + 360.f : h;
}

// NOT_WHY (may be null): why there is none.
bool route(const Vehicle& anchor, float gap, std::vector<pathdrive::Point>* road, pathdrive::Place* place,
           const char** notWhy = nullptr)
{
  auto none = [&](const char* why) {
    if (notWhy)
      *notWhy = why;
    return false;
  };
  if (!game::exists(anchor) || anchor != g_car || g_road.empty())
    return none("the road your car came by isn't known");
  const pathdrive::Car a = carOf(anchor);
  // (Moved there by the game or pushed away since: not where the road ends.)
  if (pathdrive::hyp(g_road.back().x - a.x, g_road.back().y - a.y) > 10.f || std::fabs(g_road.back().z - a.z) > 4.f)
    return none("your car isn't where that road ends");
  return pathdrive::route(g_road, a, gap, road, place) || none("no place behind your car on that road (too short, or you turned round)");
}

// LPDFR's, yours or a mission's: followed, never overtaken.
bool ours(const Vehicle& v)
{
  return v == game::myVehicle() || v == contacts::lastVehicle() || fleet::madeHere(v) || game::claimed(v) ||
         contacts::ownerOf(v).valid() || ENTITY::IS_ENTITY_A_MISSION_ENTITY(v);
}
} // namespace

void tick(double now)
{
  if (now < g_next)
    return;
  g_next = now + 0.1;
  const Vehicle car = game::myVehicle();
  if (!game::exists(car) || game::driverOf(car) != game::me())
    return;
  if (car != g_car)
    clear(), g_car = car;
  const pathdrive::Car c = carOf(car);
  // Backed over: that part of the road goes again.
  while (!g_road.empty())
  {
    const pathdrive::Point& p = g_road.back();
    const float x = p.x - c.x, y = p.y - c.y;
    if (pathdrive::hyp(x, y) > 6.f || x * c.fx + y * c.fy < 0.8f)
      break;
    g_road.pop_back();
  }
  const float off = g_road.empty() ? 0.f : pathdrive::hyp(g_road.back().x - c.x, g_road.back().y - c.y);
  if (off > 60.f) // put somewhere else, not driven
  {
    g_base += g_road.size() + 1000;
    g_road.clear();
  }
  if (!g_road.empty() && off < kStep)
    return;
  g_road.push_back({c.x, c.y, c.z});
  if (g_road.size() > kKeep)
  {
    g_road.erase(g_road.begin(), g_road.begin() + 20);
    g_base += 20;
  }
}

void clear()
{
  g_car = Vehicle{};
  g_base += g_road.size() + 1000; // (a unit on the old road finds itself off it)
  g_road.clear();
}

const std::vector<pathdrive::Point>& road(Vehicle* car)
{
  if (car)
    *car = g_car;
  return g_road;
}

bool place(const Vehicle& anchor, float gap, Vector3* at, float* heading, Vector3* before)
{
  std::vector<pathdrive::Point> road;
  pathdrive::Place p{};
  if (!route(anchor, gap, &road, &p))
    return false;
  *at = game::vec(p.x, p.y, p.z);
  *heading = headingOf(p.hx, p.hy);
  float h = 0.f;
  if (before && !behind(anchor, gap + 20.f, before, &h))
    *before = game::vec(p.x - p.hx * 20.f, p.y - p.hy * 20.f, p.z);
  return true;
}

bool behind(const Vehicle& anchor, float back, Vector3* at, float* heading)
{
  if (!game::exists(anchor) || anchor != g_car || g_road.size() < 6)
    return false;
  const Vector3 a = game::pos(anchor);
  if (pathdrive::hyp(g_road.back().x - a.x, g_road.back().y - a.y) > 10.f)
    return false;
  float gone = pathdrive::hyp(g_road.back().x - a.x, g_road.back().y - a.y);
  for (size_t i = g_road.size() - 1; i > 0; --i)
  {
    const pathdrive::Point &q = g_road[i], &p = g_road[i - 1];
    const float step = pathdrive::hyp(q.x - p.x, q.y - p.y);
    gone += step;
    if (gone < back || step < 0.3f)
      continue;
    *at = game::vec(p.x, p.y, p.z);
    *heading = headingOf(q.x - p.x, q.y - p.y);
    return true;
  }
  return false;
}

bool drive(Ride& r, const char* who, const Ped& driver, const Vehicle& car, const Vehicle& anchor, float gap, float top,
           bool pass, double now)
{
  auto leave = [&](const char* why) {
    if (r.on)
      core::log("approach: %s leaves your road %.0f m from its place (%s)", who, r.order.left, why);
    else if (r.notWhy != why && now - r.notSaid > 3.0)
    {
      r.notWhy = why;
      r.notSaid = now;
      core::log("approach: %s comes by the game's own route for now: %s", who, why);
    }
    r.on = false;
    r.state.on = false;
    return false;
  };
  if (now < r.offUntil)
    return false;
  if (r.on && now - r.planAt < 0.1)
    return true;
  if (!r.on && now - r.planAt < 0.4)
    return false; // (whether it has come to that road yet: a few times a second)
  const float dt = float(std::min(0.5, now - r.planAt));
  r.planAt = now;
  std::vector<pathdrive::Point> road;
  pathdrive::Place p{};
  const char* notWhy = "";
  if (!route(anchor, gap, &road, &p, &notWhy))
    return leave(notWhy);
  const pathdrive::Car c = carOf(car);
  if (now >= r.lookAt)
  {
    r.lookAt = now + 0.5;
    r.cars.clear();
    r.people.clear();
    const float reach = std::min(260.f, game::distTo(car) + kNear);
    for (const Vehicle& v : game::nearbyVehicles(reach, 160))
      if (v != car && game::dist2d(game::pos(v), game::vec(c.x, c.y, c.z)) < kNear)
        r.cars.push_back(v);
    const Vehicle mine = game::myVehicle();
    if (game::exists(mine) && mine != car)
      r.cars.push_back(mine);
    for (const Ped& q : game::nearbyPeds(reach, 160))
      if (!game::inVehicle(q) && game::dist2d(game::pos(q), game::vec(c.x, c.y, c.z)) < kNear)
        r.people.push_back(q);
    if (!game::inVehicle(game::me()))
      r.people.push_back(game::me());
  }
  std::vector<pathdrive::Body> bodies;
  for (const Vehicle& v : r.cars)
    if (game::exists(v))
    {
      const pathdrive::Car o = carOf(v);
      bodies.push_back({o.x, o.y, o.z, o.fx, o.fy, o.speed, game::halfLength(v, 2.5f), false, ours(v)});
    }
  for (const Ped& q : r.people)
    if (game::exists(q))
    {
      const Vector3 at = game::pos(q);
      bodies.push_back({at.x, at.y, at.z, 0.f, 1.f, 0.f, 0.3f, true, false});
    }
  pathdrive::Want w;
  w.top = top;
  w.gap = gap;
  w.pass = pass;
  w.grip = pass ? 6.f : 4.5f;
  const Vector3 end = game::pos(anchor);
  r.order = pathdrive::plan(r.state, road, g_base, end.x, end.y, end.z, c, bodies, w, dt);
  if (!r.order.on)
    return leave("it isn't on the road you came by (too far off it, or facing the other way)");
  if (!r.on)
  {
    r.on = true;
    r.toldAt = 0;
    r.slowSince = now;
    r.behindSince = 0;
    if (r.since == 0)
      r.since = now, r.from = r.order.left;
    core::log("approach: %s drives the road you came by, %.0f m to its place", who, r.order.left);
  }
  // Stops on the way are counted, with what they were for.
  if (c.speed > 4.f)
    r.moving = true;
  else if (r.moving && c.speed < 0.7f && r.order.left > 6.f)
  {
    r.moving = false;
    ++r.stops;
    r.why = r.order.why;
    core::log("approach: %s stopped %.0f m from its place: %s (told to do %.0f km/h)", who, r.order.left, r.order.why,
              r.order.speed * 3.6f);
  }
  if (!r.order.behindOurs)
    r.behindSince = 0;
  else if (r.behindSince == 0)
    r.behindSince = now;
  // Told to drive and standing all the same: it can't be steered this way now (stuck, or the game won't have it).
  if (c.speed > 1.5f || r.order.speed < 3.f)
    r.slowSince = now;
  else if (now - r.slowSince > 5.0)
  {
    r.offUntil = now + 15.0;
    return leave("told to drive for 5 s and still standing: by the game's own route for a while");
  }
  if (now - r.toldAt >= 0.3)
  {
    r.toldAt = now;
    if (r.order.speed < 0.5f)
      game::brake(driver, car, 600);
    else if (!fleet::driveStraight(driver, car, game::vec(r.order.x, r.order.y, r.order.z), r.order.speed))
    {
      r.offUntil = now + 1e6;
      return leave("this build has no way to steer it");
    }
  }
  return true;
}

bool queued(const Ride& r, double now)
{
  return r.on && r.behindSince != 0 && now - r.behindSince > 2.5 && r.order.left < 45.f;
}

std::string summary(const Ride& r, double now)
{
  if (r.since == 0)
    return "not by your road";
  return core::fmt("%.0f m of your road in %.0f s, ", r.from, now - r.since) +
         (r.stops ? core::fmt("%d stop(s) on the way, the last for %s", r.stops, r.why.c_str()) : std::string("without a stop"));
}
} // namespace approach
