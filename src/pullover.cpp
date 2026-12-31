// The game's side of pulling over: the road, the ground and what stands about, for pullrules.h; and its orders to the
// driver. The looking is spread over frames (0.8 ms each at most).
#include "pullover.h"

#include "fleet.h"
#include "parking.h"
#include "police.h"

#include <windows.h>

namespace pullover
{
namespace
{
constexpr uint64_t kGroundZ = 0x9CE61954D5D63565ull;   // GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec3, z*, normal*)
constexpr uint64_t kWater = 0x5D9D3FC0230C96F5ull;     // GET_WATER_HEIGHT_NO_WAVES(vec3, height*)
constexpr uint64_t kOnRoad = 0x03AC94F6EDA40B54ull;    // IS_POINT_ON_ROAD(vec3, vehicle)
constexpr uint64_t kClosestRoad = 0x5A8F016DECD0AD44ull; // GET_CLOSEST_ROAD(vec3, float, int, vec3*, vec3*, int*, int*, float*, BOOL)
constexpr double kShare = 0.8; // ms a frame

int g_on = -1;

double msNow()
{
  static LARGE_INTEGER s_f{};
  if (!s_f.QuadPart)
    QueryPerformanceFrequency(&s_f);
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return double(t.QuadPart) * 1000.0 / double(s_f.QuadPart);
}

pathdrive::Car carOf(const Vehicle& v)
{
  const Vector3 p = game::pos(v);
  const float h = game::heading(v) * 0.0174532925f;
  return {p.x, p.y, p.z, -std::sin(h), std::cos(h), game::speed(v)};
}

bool groundAt(Vector3 from, float* z, float* level)
{
  alignas(16) float at[4] = {}, n[4] = {};
  if (!game::has(kGroundZ) ||
      !MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(from, Any(reinterpret_cast<uintptr_t>(at)), Any(reinterpret_cast<uintptr_t>(n))) ||
      at[0] == 0.f)
    return false;
  *z = at[0];
  *level = n[2] > 0.01f ? n[2] : 1.f;
  return true;
}

struct Real : pullrules::World
{
  const Vehicle car;
  std::vector<roomrules::Box> cars;
  std::vector<pathdrive::Body> bodies;
  bool all = false; // no hurry (one look at where a car stands)
  double from = msNow();
  explicit Real(const Vehicle& v) : car(v) {}

  bool more() override { return all || msNow() - from < kShare; }
  bool node(float x, float y, float z, safespot::Node* out) override { return fleet::roadNode(game::vec(x, y, z), out); }
  bool lanes(float x, float y, float z, float dx, float dy, pullrules::Road* out) override
  {
    if (!game::has(kClosestRoad))
      return false;
    alignas(16) float a[4] = {}, b[4] = {}, gap[4] = {};
    alignas(16) int32_t one[4] = {}, two[4] = {};
    if (!(vh::invoke<uint64_t>(kClosestRoad, game::vec(x, y, z), 0.f, int32_t(0), reinterpret_cast<Any>(a), reinterpret_cast<Any>(b),
                               reinterpret_cast<Any>(one), reinterpret_cast<Any>(two), reinterpret_cast<Any>(gap), TRUE) & 0xFF))
      return false;
    const float ux = b[0] - a[0], uy = b[1] - a[1], l = pathdrive::hyp(ux, uy);
    if (l < 2.f || l > 400.f || one[0] < 0 || one[0] > 8 || two[0] < 0 || two[0] > 8 || one[0] + two[0] == 0)
      return false;
    const float with = (ux * dx + uy * dy) / l;
    if (std::fabs(with) < 0.8f)
      return false; // the street that crosses it
    const float sx = with > 0.f ? ux / l : -ux / l, sy = with > 0.f ? uy / l : -uy / l;
    const float t = std::max(0.f, std::min(l, ((x - a[0]) * ux + (y - a[1]) * uy) / l));
    const float px = a[0] + ux / l * t, py = a[1] + uy / l * t;
    if (pathdrive::hyp(px - x, py - y) > 30.f || std::fabs(a[2] + (b[2] - a[2]) * t / l - z) > 6.f)
      return false;
    out->x = px, out->y = py, out->z = a[2] + (b[2] - a[2]) * t / l;
    out->dx = sx, out->dy = sy;
    out->lanes = with > 0.f ? one[0] : two[0], out->other = with > 0.f ? two[0] : one[0];
    if (out->lanes == 0) // (they're on a one-way road the "wrong" way, as far as this goes)
      out->lanes = out->other, out->other = 0;
    out->median = gap[0] > 0.f && gap[0] < 40.f ? gap[0] : 0.f;
    static int s_said = 0;
    if (s_said < 25)
      ++s_said, core::log("pull over: road at %.0f, %.0f: %d and %d lane(s), median %.1f, %.0f m long, they drive %s it", x, y, one[0],
                          two[0], gap[0], l, with > 0.f ? "along" : "against");
    return true;
  }
  int lane(const pullrules::P& p) override
  {
    if (!game::has(kOnRoad))
      return -1;
    return PATHFIND::IS_POINT_ON_ROAD(game::vec(p.x, p.y, p.z + 0.2f), car) != FALSE ? 1 : 0;
  }
  bool ground(const pullrules::P& p, float* z, float* level) override
  {
    float gz = 0.f, lv = 1.f;
    if (!groundAt(game::vec(p.x, p.y, p.z + 1.5f), &gz, &lv) || std::fabs(gz - p.z) > 2.5f)
      return false;
    *z = gz, *level = lv;
    return true;
  }
  bool wet(const pullrules::P& p) override
  {
    alignas(16) float h[4] = {};
    return game::has(kWater) &&
           WATER::GET_WATER_HEIGHT_NO_WAVES(game::vec(p.x, p.y, p.z + 1.f), Any(reinterpret_cast<uintptr_t>(h))) &&
           h[0] > p.z + 0.25f && h[0] < p.z + 60.f;
  }
  // Ground again well below the road: it's a bridge.
  bool bridge(const pullrules::P& p) override
  {
    float gz = 0.f, lv = 1.f;
    return groundAt(game::vec(p.x, p.y, p.z - 2.5f), &gz, &lv) && gz < p.z - 4.f && gz > p.z - 80.f;
  }
  float hit(const pullrules::P& a, const pullrules::P& b) override
  {
    return solid(game::vec(a.x, a.y, a.z), game::vec(b.x, b.y, b.z), car);
  }
  float room(const roomrules::Box& b) override
  {
    float most = 50.f;
    for (const roomrules::Box& c : cars)
      if (std::fabs(c.z - b.z) < roomrules::kLevel)
        most = std::min(most, roomrules::gap(b, c));
    for (const pathdrive::Body& p : bodies)
      if (p.person && std::fabs(p.z - b.z) < roomrules::kLevel)
        most = std::min(most, roomrules::away(b, p.x, p.y) - 0.3f);
    return most;
  }
};
} // namespace

bool on()
{
  if (g_on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_on = ini.geti("smart_pull_over", 1) != 0 ? 1 : 0;
  }
  return g_on != 0;
}

pullrules::Size sizeOf(const Vehicle& v)
{
  pullrules::Size z;
  const parking::Size s = parking::sizeOf(game::model(v));
  z.half = std::max(1.2f, std::min(6.f, s.half)), z.wide = std::max(0.5f, std::min(1.4f, s.wide));
  return z;
}

float solid(Vector3 a, Vector3 b, const Entity& except)
{
  Vector3 at{};
  if (!game::solidAt(a, b, 1 | 16, except, &at))
    return -1.f;
  return game::dist(a, at);
}

void crowd(std::vector<Entity>* out, Vector3 around, float metres, const Entity& notThis)
{
  out->clear();
  const float reach = std::min(330.f, game::dist2d(game::pos(game::me()), around) + metres);
  for (const Vehicle& v : game::nearbyVehicles(reach, 160))
    if (v != notThis && !game::attached(v) && game::dist2d(game::pos(v), around) < metres)
      out->push_back(v);
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine) && mine != notThis && std::find(out->begin(), out->end(), mine) == out->end())
    out->push_back(mine);
  for (const Ped& p : game::nearbyPeds(reach, 160))
    if (!game::inVehicle(p) && !game::dead(p) && game::dist2d(game::pos(p), around) < metres)
      out->push_back(p);
  if (!game::inVehicle(game::me()))
    out->push_back(game::me());
}

void boxes(const std::vector<Entity>& of, std::vector<roomrules::Box>* cars, std::vector<pathdrive::Body>* bodies)
{
  for (const Entity& e : of)
  {
    if (!game::exists(e))
      continue;
    if (game::isVehicle(e))
    {
      const pathdrive::Car c = carOf(e);
      const pullrules::Size z = sizeOf(e);
      if (cars && c.speed < 1.f)
      {
        roomrules::Box b;
        b.x = c.x, b.y = c.y, b.z = c.z, b.heading = game::heading(e), b.half = z.half, b.wide = z.wide;
        cars->push_back(b);
      }
      if (bodies)
        bodies->push_back({c.x, c.y, c.z, c.fx, c.fy, c.speed, z.half, false, false});
    }
    else if (bodies)
    {
      const Vector3 at = game::pos(e);
      bodies->push_back({at.x, at.y, at.z, 0.f, 1.f, 0.f, 0.3f, true, false});
    }
  }
}

pullrules::Stand stand(const Vehicle& car)
{
  Real w(car);
  w.all = true;
  const pathdrive::Car c = carOf(car);
  return pullrules::judge(w, {c.x, c.y, c.z}, c.fx, c.fy, sizeOf(car));
}

std::string describe(const pullrules::Stand& s)
{
  if (!s.road)
    return "off the road";
  if (s.lot)
    return "in a lot or driveway";
  return core::fmt("%.1f m %s the lane's edge (%.1f m from the road's line, %s), %.1f m to %s, %.0f degrees to the road", std::fabs(s.clear),
                   s.clear >= 0.f ? "past" : "short of being past", s.edge.lane, s.edge.seen ? "seen" : "worked out", s.kerb, s.edge.what,
                   s.angle);
}

void begin(Job& j, const Ped&, const Vehicle& car, bool safer, bool ask, float first, float limit, double now)
{
  j = Job{};
  const pathdrive::Car c = carOf(car);
  const pullrules::Stand s = safer ? stand(car) : pullrules::Stand{};
  const float pace = pullride::paceFor(c.speed);
  pullride::begin(j.ride, c, sizeOf(car), safer, ask, pace, first, limit, safer ? &s : nullptr, now);
}

void go(Job& j, double now)
{
  pullride::go(j.ride, now);
  j.stepAt = now;
  j.told = Do::Nothing;
}

bool busy(const Job& j)
{
  return pullride::busy(j.ride);
}

Do step(Job& j, const Ped& driver, const Vehicle& car, double now)
{
  pullride::Ride& r = j.ride;
  j.away = j.stepAt > 0 && now - j.stepAt > 1.5 ? now - j.stepAt : 0.0;
  j.stepAt = now;
  if (j.away > 0)
    pullride::skip(r, j.away);
  const bool looking = r.phase == pullride::Ride::Looking;
  if (!looking && now - j.planAt < 0.1)
    return Do::Nothing;
  const float dt = float(std::min(0.5, now - j.planAt));
  j.planAt = now;
  const pathdrive::Car c = carOf(car);
  const bool anew = now - j.crowdAt > 0.6 || j.crowdAt == 0;
  if (anew)
  {
    j.crowdAt = now;
    crowd(&j.near_, game::pos(car), looking ? std::min(330.f, r.limit + 40.f) : 80.f, car);
  }
  if (anew || !looking) // (while it looks, a frame's time is for looking)
  {
    j.cars.clear(), j.bodies.clear();
    boxes(j.near_, &j.cars, &j.bodies);
  }
  Real w(car);
  w.cars = j.cars, w.bodies = j.bodies;
  j.frames += looking;
  const pullride::Cmd o = pullride::step(r, w, c, w.bodies, now, dt);
  const std::string ref = game::ref(driver);
  if (r.news)
  {
    std::string passed;
    for (int i = 1; i < pullrules::kWhys; ++i)
      if (r.search.whys[i])
        passed += core::fmt("%s%d %s", passed.empty() ? "" : ", ", r.search.whys[i], pullrules::say(pullrules::Why(i)));
    if (passed.empty())
      passed = "none";
    const std::string news = r.news;
    r.news = nullptr;
    if (news == "a place")
    {
      const pullrules::Slot& s = r.slot;
      core::log("pull over %s: %s, %.0f m on%s: the car %.1f m %s the lane's edge (%.1f m from the road's line, %s; %.1f m to %s), "
                "%d+%d lane(s), %.0f mph, flags %X%s; %d place(s) looked at in %d frame(s), passed over: %s",
                ref.c_str(), pullrules::name(s.kind), s.along, s.turn ? s.turn > 0 ? ", off to the right" : ", off to the left" : "",
                std::fabs(s.clear), s.clear >= 0.f ? "past" : "short of being past", s.edge.lane, s.edge.seen ? "seen" : "worked out",
                s.edge.limit, s.edge.what, s.road.lanes, s.road.other, s.road.mph, s.road.flags, s.bridge ? ", on a bridge" : "",
                r.search.looked, j.frames, passed.c_str());
      j.frames = 0;
    }
    else if (news == "nowhere to go" || news == "nowhere good" || news == "nothing nearer")
      core::log("pull over %s: %s within %.0f m; %d looked at, passed over: %s", ref.c_str(),
                news == "nowhere good" ? "no good place, so the nearest that will do" : news == "nothing nearer" ? "nothing nearer: on to the one they had, past the light"
                                                                                                                : "no place found",
                news == "nowhere good" ? r.search.ask.limit : r.limit, r.search.looked, passed.c_str());
    else if (r.nearer && news.rfind("held up on the road", 0) == 0)
      core::log("pull over %s: held up on the road for %.0f s, %.0f m from the place: looks for one nearer", ref.c_str(), pullride::kHeldUp, r.left);
    else if (news == "parked")
      core::log("pull over %s: stands %s; %.1f m from the place, after %.0f s, %d more tr%s", ref.c_str(), describe(r.stand).c_str(),
                game::dist2d(game::pos(car), game::vec(r.slot.at.x, r.slot.at.y, r.slot.at.z)), now - r.began, r.tries,
                r.tries == 1 ? "y" : "ies");
    else
      core::log("pull over %s: %s (%.1f m from the place%s%s): looks for another, try %d", ref.c_str(), news.c_str(),
                game::dist2d(game::pos(car), game::vec(r.slot.at.x, r.slot.at.y, r.slot.at.z)), r.judged ? ", stands " : "",
                r.judged ? describe(r.stand).c_str() : "", r.tries);
  }
  const bool fresh = o.what != j.told;
  switch (o.what)
  {
  case Do::Cruise:
    if (fresh)
      game::cruiseSpeed(driver, o.speed);
    break;
  case Do::Route:
    if (!game::driveTo(driver, car, game::vec(o.x, o.y, o.z), o.speed, (o.through ? game::drive::kNormal & ~0x80 : game::drive::kNormal) | 0x3C, 2.f)) // (0x3C: steer round what's in the way; 0x80: lights)
      return Do::NoPlace;
    break;
  case Do::Steer:
    if (fresh || now - j.toldAt > 0.28)
    {
      j.toldAt = now;
      fleet::driveStraight(driver, car, game::vec(o.x, o.y, o.z), o.speed);
    }
    break;
  case Do::Brake:
    if (fresh || now - j.toldAt > 0.6)
      j.toldAt = now, game::brake(driver, car, 900);
    break;
  default: break;
  }
  if (o.what != Do::Nothing)
    j.told = o.what;
  if (r.phase == pullride::Ride::In || (r.phase == pullride::Ride::Road && r.left < 60.f))
    game::indicators(car, r.slot.turn < 0 && r.phase == pullride::Ride::Road, !(r.slot.turn < 0 && r.phase == pullride::Ride::Road));
  return o.what;
}
} // namespace pullover
