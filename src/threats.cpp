// Who is a danger to you (threats.h). Besides whoever fights you with fists or a gun (the lists the rest of LPDFR keeps),
// a car is a weapon too: it runs you or an officer down, comes straight at you without stopping, or rams yours again and
// again. The game only says that something hurt you, so the cars around you are looked at ten times a second: how fast each
// was, whether it touched you, and whether you went down in that moment. It's the driver who counts, also after they've
// got out, and for a few seconds whoever sat with them.
//
// It's over once they've put their hands up. threatrules.h has the rules.
#include "threats.h"

#include "affairs.h"
#include "footage.h"
#include "police.h"

#include <algorithm>
#include <cmath>

namespace threats
{
namespace
{
using threatrules::Box;
using threatrules::Why;

constexpr uint64_t kIsShooting = 0x32F80E5ECB9E97D7ull; // IS_PED_SHOOTING, as scene.cpp
constexpr uint64_t kInMelee = 0xE152AEA6B1DF64D3ull;    // IS_PED_IN_MELEE_COMBAT
constexpr uint64_t kTouching = 0xB3C37BDC65DCFB59ull;   // IS_ENTITY_TOUCHING_ENTITY
constexpr double kNever = -1e9;

struct Threat
{
  Ped p;
  Why why;
  double since, at; // when it began, and the last time
};
std::vector<Threat> g_list;

struct Given // hands up, nothing in them
{
  Ped p;
  double since;
  bool told;
};
std::vector<Given> g_given;

struct Car // one near you
{
  Vehicle v;
  Ped driver;
  Box box;
  float vx = 0, vy = 0, wasX = 0, wasY = 0; // m/s now, and a look before
  float fast = 0;                           // the most in the last second
  double fastAt = kNever, contactAt = kNever, hitAt = kNever, ramAt = kNever, looked = kNever;
  bool marked = false; // the game says it has hurt you (it goes on saying so)
  int coming = 0, rams = 0;
};
std::vector<Car> g_cars;

double g_last = kNever, g_nextCars = 0, g_nextLists = 0;
double g_shotAt = kNever, g_hurtAt = kNever, g_unknownAt = kNever, g_askAt = kNever;
int g_health = -1;
bool g_down = false;
// Yourself, or the car you're in.
Vehicle g_mine;
Box g_box;
float g_vx = 0, g_vy = 0, g_wasX = 0, g_wasY = 0, g_fast = 0;
double g_fastAt = kNever, g_shovedAt = kNever, g_jolt = kNever;
int g_carHealth = -1;
bool g_driving = false;
std::vector<Entity> g_marks;                      // whoever the game says has hurt you, already seen to
std::vector<std::pair<Ped, bool>> g_officers;     // on the ground?

bool yes(uint64_t native, const Entity& a)
{
  return game::has(native) && (vh::invoke<uint64_t>(native, a) & 0xFF) != 0;
}
bool touching(const Entity& a, const Entity& b)
{
  return game::has(kTouching) && (vh::invoke<uint64_t>(kTouching, a, b) & 0xFF) != 0;
}
bool in(const std::vector<Entity>& list, const Entity& e)
{
  return std::find(list.begin(), list.end(), e) != list.end();
}

bool counts(const Ped& p)
{
  return game::exists(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p) && !game::storyPed(p);
}

bool givenUp(const Ped& p, double now)
{
  for (const Given& g : g_given)
    if (g.p == p)
      return now - g.since >= threatrules::kGaveUp;
  return false;
}

// What a body camera has of it.
void onCamera(const Ped& p, Why why)
{
  using footagerules::Seen;
  switch (why)
  {
  case Why::RanYouDown:
  case Why::RammedYou:
  case Why::DroveAtYou: return footage::saw(Seen::Car, p);
  case Why::RanOfficerDown: return footage::saw(Seen::CarOfficer, p);
  case Why::Armed: return footage::saw(Seen::Gun, p);
  case Why::HurtYou: return footage::saw(Seen::Hurt, p);
  case Why::Hostile:
  case Why::Brawl: return footage::saw(Seen::Fists, p);
  default: return;
  }
}

// how: for the log ("" says nothing).
void add(const Ped& p, Why why, double now, const std::string& how = std::string())
{
  if (!counts(p) || givenUp(p, now))
    return;
  onCamera(p, why);
  for (Threat& t : g_list)
    if (t.p == p && t.why == why)
    {
      t.at = now;
      return;
    }
  g_list.push_back({p, why, now, now});
  if (g_list.size() > 200)
    g_list.erase(g_list.begin());
  if (!how.empty())
    core::log("threat: %s: %s (%s)", game::ref(p).c_str(), threatrules::about(why).text, how.c_str());
}

Box boxOf(const Vehicle& v)
{
  Box b;
  const Vector3 at = game::pos(v), nose = game::offset(v, 0.f, 1.f, 0.f);
  const float fx = nose.x - at.x, fy = nose.y - at.y, len = std::max(0.001f, std::sqrt(fx * fx + fy * fy));
  b.x = at.x, b.y = at.y, b.fx = fx / len, b.fy = fy / len;
  Vector3 mn, mx;
  const bool known = game::modelBox(v, &mn, &mx) && mx.y - mn.y > 0.5f && mx.y - mn.y < 30.f;
  b.length = known ? (mx.y - mn.y) * 0.5f : 2.4f;
  b.width = known ? (mx.x - mn.x) * 0.5f : 1.0f;
  return b;
}

void place(Box& b, const Entity& e)
{
  const Vector3 at = game::pos(e), nose = game::offset(e, 0.f, 1.f, 0.f);
  const float fx = nose.x - at.x, fy = nose.y - at.y, len = std::sqrt(fx * fx + fy * fy);
  b.x = at.x, b.y = at.y;
  if (len > 0.001f)
    b.fx = fx / len, b.fy = fy / len;
}

std::string mph(float metres)
{
  return core::fmt("%.0f mph", metres * 2.2369f);
}

// Whoever was driving, also when they've just got out or been thrown out.
Ped driver(Car& c)
{
  if (const Ped d = game::driverOf(c.v); game::exists(d))
    c.driver = d;
  return c.driver;
}

void byCar(Car& c, Why why, double now, const std::string& how)
{
  const Ped d = driver(c);
  add(d, why, now, how);
  if (!counts(d))
    return;
  for (int seat = 0; seat < 3; ++seat)
    if (const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(c.v, seat); p.valid() && !(p == d))
      add(p, Why::WithDriver, now);
}

// The cars around you, as they are this moment.
void look(double now, float dt)
{
  const Ped me = game::me();
  if (now >= g_nextCars)
  {
    g_nextCars = now + 0.3;
    for (const Vehicle& v : game::nearbyVehicles(45.f, 16))
      if (std::none_of(g_cars.begin(), g_cars.end(), [&](const Car& c) { return c.v == v; }))
      {
        Car c;
        c.v = v;
        c.box = boxOf(v);
        c.marked = game::damagedBy(me, v); // (an old one)
        driver(c);
        g_cars.push_back(c);
      }
    g_cars.erase(std::remove_if(g_cars.begin(), g_cars.end(),
                                [&](const Car& c) { return !game::exists(c.v) || c.v == g_mine || game::distTo(c.v) > 60.f; }),
                 g_cars.end());
    for (Car& c : g_cars)
      driver(c);
  }
  for (Car& c : g_cars)
  {
    if (!game::exists(c.v))
      continue;
    const float x = c.box.x, y = c.box.y;
    place(c.box, c.v);
    c.wasX = c.vx, c.wasY = c.vy;
    if (now - c.looked < 0.5 && dt > 0.f)
      c.vx = (c.box.x - x) / dt, c.vy = (c.box.y - y) / dt;
    else
      c.vx = c.vy = c.wasX = c.wasY = 0.f, c.coming = 0;
    c.looked = now;
    float speed = std::sqrt(c.vx * c.vx + c.vy * c.vy);
    if (speed > 90.f) // (moved there, not driven)
      speed = c.vx = c.vy = 0.f;
    if (speed > c.fast || now - c.fastAt > 1.0)
      c.fast = speed, c.fastAt = now;
  }
}

// You're on foot.
void onFoot(double now, float dt)
{
  const Ped me = game::me();
  for (Car& c : g_cars)
  {
    if (!game::exists(c.v))
      continue;
    const bool close = threatrules::touch(c.box, g_box, 6.f);
    if (close)
    {
      const bool mark = game::damagedBy(me, c.v);
      if ((mark && !c.marked) || threatrules::touch(c.box, g_box, 0.35f) || touching(me, c.v))
        c.contactAt = now;
      c.marked = mark;
      if (g_hurtAt == now)
      {
        // Along the way it was going before it hit you.
        const bool before = c.wasX * c.wasX + c.wasY * c.wasY > c.vx * c.vx + c.vy * c.vy;
        const float gx = before ? c.wasX : c.vx, gy = before ? c.wasY : c.vy, go = std::sqrt(gx * gx + gy * gy);
        const float dx = g_box.x - c.box.x, dy = g_box.y - c.box.y;
        if (go > 0.1f && threatrules::struckSince((dx * gx + dy * gy) / go - c.box.length, (dx * gy - dy * gx) / go, c.box.length, c.box.width, go, dt))
          c.contactAt = now;
      }
    }
    if (threatrules::ranDown(now - c.contactAt, now - g_hurtAt, c.fast) && now - c.hitAt > 1.0)
    {
      c.hitAt = now;
      g_askAt = kNever; // (it's known who)
      byCar(c, Why::RanYouDown, now, "at " + mph(c.fast));
      continue;
    }
    // Straight at you.
    const float speed = std::sqrt(c.vx * c.vx + c.vy * c.vy), was = std::sqrt(c.wasX * c.wasX + c.wasY * c.wasY);
    if (speed < 5.f)
    {
      c.coming = 0;
      continue;
    }
    const float ux = c.vx / speed, uy = c.vy / speed, dx = g_box.x - c.box.x, dy = g_box.y - c.box.y;
    const float ahead = dx * ux + dy * uy - c.box.length, aside = dx * uy - dy * ux;
    if (threatrules::comesAtYou(ahead, aside, c.box.width, speed, dt > 0.f ? (was - speed) / dt : 0.f))
    {
      if (++c.coming == 2)
        byCar(c, Why::DroveAtYou, now, core::fmt("%.0f m off, at ", ahead) + mph(speed));
    }
    else
      c.coming = 0;
  }
}

// You're in a car: whoever drives into it.
void inCar(double now)
{
  for (Car& c : g_cars)
  {
    if (!game::exists(c.v) || !threatrules::touch(c.box, g_box, 3.f))
      continue;
    const bool mark = game::damagedBy(g_mine, c.v);
    // (Jolted since the last look: the two may have come apart again by now.)
    if ((mark && !c.marked) || threatrules::touch(c.box, g_box, g_jolt == now ? 1.f : 0.3f) || touching(g_mine, c.v))
      c.contactAt = now;
    c.marked = mark;
    if (now - c.contactAt > threatrules::kMoment || now - g_jolt > threatrules::kMoment || now - c.hitAt < 1.0)
      continue;
    // How fast each was going towards the other before it happened.
    const float dx = g_box.x - c.box.x, dy = g_box.y - c.box.y, len = std::max(0.1f, std::sqrt(dx * dx + dy * dy));
    const float theirs = std::max(c.vx * dx + c.vy * dy, c.wasX * dx + c.wasY * dy) / len;
    const float yours = -std::min(g_vx * dx + g_vy * dy, g_wasX * dx + g_wasY * dy) / len;
    if (!threatrules::theyHitYou(theirs, yours))
      continue;
    c.rams = now - c.hitAt < threatrules::kAgain ? c.rams + 1 : 1;
    c.hitAt = c.ramAt = g_shovedAt = now;
    core::log("threat: %s drives into your car at %s (you: %s): %d time(s)", game::ref(c.v).c_str(), mph(theirs).c_str(), mph(std::max(0.f, yours)).c_str(), c.rams);
    if (c.rams >= threatrules::kRams)
      byCar(c, Why::RammedYou, now, core::fmt("%d times", c.rams));
  }
}

// An officer with you is run down.
void officers(double now)
{
  std::vector<Ped> ours = backup::officers();
  if (partner::present())
    ours.push_back(partner::ped());
  std::vector<std::pair<Ped, bool>> next;
  for (const Ped& o : ours)
  {
    if (next.size() >= 8)
      break;
    if (!game::exists(o) || game::inVehicle(o) || game::distTo(o) > 45.f)
      continue;
    const bool down = game::dead(o) || game::ragdoll(o);
    const auto was = std::find_if(g_officers.begin(), g_officers.end(), [&](const auto& e) { return e.first == o; });
    if (down && was != g_officers.end() && !was->second)
    {
      Box b;
      place(b, o);
      b.length = b.width = 0.3f;
      for (Car& c : g_cars)
        if (game::exists(c.v) && c.fast > 4.f && (threatrules::touch(c.box, b, 0.6f) || touching(o, c.v)))
          byCar(c, Why::RanOfficerDown, now, "at " + mph(c.fast));
    }
    next.push_back({o, down});
  }
  g_officers.swap(next);
}

// You've lost health and no car did it: whoever the game says did.
void whoHurtYou(double now)
{
  const Ped me = game::me();
  bool known = false;
  for (const Ped& p : game::nearbyPeds(80.f, 48))
  {
    if (!game::exists(p) || p == me || game::isPlayer(p) || !game::damagedBy(me, p))
      continue;
    if (in(g_marks, p))
    {
      known = known || of(p).why != Why::None;
      continue;
    }
    g_marks.push_back(p);
    known = true;
    // (In a car: it was the car.)
    if (const Vehicle v = game::inVehicle(p) ? game::vehicleOf(p) : Vehicle{}; game::exists(v))
      add(p, Why::RanYouDown, now, "the game says so");
    else
      add(p, Why::HurtYou, now, core::fmt("%.0f m away", game::distTo(p)));
  }
  if (!known)
  {
    g_unknownAt = g_hurtAt;
    footage::saw(footagerules::Seen::Hurt);
  }
}

void lists(double now)
{
  // Hands up, and nothing in them.
  g_given.erase(std::remove_if(g_given.begin(), g_given.end(), [](const Given& g) { return !contacts::gaveUp(g.p); }), g_given.end());
  for (const Threat& t : g_list)
    if (contacts::gaveUp(t.p) && std::none_of(g_given.begin(), g_given.end(), [&](const Given& g) { return g.p == t.p; }))
      g_given.push_back({t.p, now, false});
  for (Given& g : g_given)
    if (!g.told && now - g.since >= threatrules::kGaveUp)
    {
      g.told = true;
      core::log("threat: %s has given up: no danger any more", game::ref(g.p).c_str());
    }
  g_list.erase(std::remove_if(g_list.begin(), g_list.end(),
                              [now](const Threat& t) {
                                return now - t.at > threatrules::about(t.why).lasts || !game::exists(t.p) ||
                                       (!game::dead(t.p) && givenUp(t.p, now));
                              }),
               g_list.end());
  // Those the rest of LPDFR knows of.
  for (const auto& list : {callouts::hostiles(), pursuit::fighters(), dispatch::hostiles()})
    for (const Ped& p : list)
      add(p, Why::Hostile, now);
  for (const Ped& p : scene::attackers())
    add(p, Why::Armed, now);
  for (const Ped& p : scene::brawlers())
    add(p, Why::Brawl, now);
  for (const Ped& p : game::nearbyPeds(70.f, 48))
    if (game::armed(p))
      add(p, Why::Armed, now);
  g_marks.erase(std::remove_if(g_marks.begin(), g_marks.end(), [](const Entity& e) { return !game::exists(e) || !game::damagedBy(game::me(), e); }),
                g_marks.end());
}

// What was seen a moment ago says nothing about now.
void afresh()
{
  g_cars.clear();
  g_officers.clear();
  g_health = g_carHealth = -1;
  g_down = true; // (not "went down just now")
  g_hurtAt = g_jolt = g_askAt = kNever;
  g_vx = g_vy = g_wasX = g_wasY = 0.f;
  g_mine = Vehicle{};
}
} // namespace

Danger of(const Ped& p)
{
  Danger d;
  for (const Threat& t : g_list)
    if (t.p == p && t.why > d.why)
      d = {t.why, t.since};
  return d;
}

bool yourDoing(const Ped& victim)
{
  const double now = core::now();
  bool theirs = false;
  const Vehicle v = game::inVehicle(victim) ? game::vehicleOf(victim) : Vehicle{};
  for (const Car& c : g_cars)
    theirs = theirs || (now - c.ramAt < 6.0 && (c.driver == victim || (v.valid() && c.v == v)));
  return threatrules::yourDoing(g_driving, g_fast, now - g_shovedAt, theirs);
}

double attackedAgo(double now)
{
  return now - g_shotAt;
}

bool hurtLately(double now)
{
  return now - g_unknownAt < 20.0;
}

void tick(double now)
{
  if (!affairs::on())
    return clear();
  const Ped me = game::me();
  if (yes(kIsShooting, me) || (now - g_last >= 0.1 && yes(kInMelee, me)))
    g_shotAt = now;
  if (now - g_last < 0.1)
    return;
  const float dt = float(now - g_last);
  g_last = now;
  if (dt > 1.0f || game::dead(me))
  {
    afresh();
    return;
  }
  const Vehicle mine = game::myVehicle();
  const bool in = game::exists(mine);
  if (!(mine == g_mine))
  {
    g_mine = mine;
    g_box = in ? boxOf(mine) : Box{};
    g_vx = g_vy = g_wasX = g_wasY = 0.f;
    g_carHealth = -1;
    for (Car& c : g_cars)
      c.marked = in ? game::damagedBy(mine, c.v) : game::damagedBy(me, c.v);
    place(g_box, in ? mine : me);
    if (in)
      g_fast = 0.f, g_fastAt = now;
  }
  // You.
  const float x = g_box.x, y = g_box.y;
  place(g_box, in ? mine : me);
  g_wasX = g_vx, g_wasY = g_vy;
  g_vx = (g_box.x - x) / dt, g_vy = (g_box.y - y) / dt;
  if (g_vx * g_vx + g_vy * g_vy > 90.f * 90.f)
    g_vx = g_vy = 0.f;
  if (in)
  {
    g_driving = game::driverOf(mine) == me;
    const float speed = std::sqrt(g_vx * g_vx + g_vy * g_vy);
    if (speed > g_fast || now - g_fastAt > 1.2)
      g_fast = speed, g_fastAt = now;
    const int health = game::health(mine);
    const float jx = g_vx - g_wasX, jy = g_vy - g_wasY;
    if ((g_carHealth >= 0 && health < g_carHealth) || jx * jx + jy * jy > 2.f * 2.f)
      g_jolt = now;
    g_carHealth = health;
  }
  else
    g_box.length = g_box.width = 0.3f;
  const int health = game::health(me);
  const bool down = game::ragdoll(me), hurt = g_health >= 0 && health < g_health;
  if (hurt || (down && !g_down))
    g_hurtAt = now;
  if (hurt && !in)
    g_askAt = now;
  g_health = health;
  g_down = down;

  look(now, dt);
  if (in)
    inCar(now);
  else
    onFoot(now, dt);
  officers(now);
  if (g_askAt > kNever && now - g_askAt >= threatrules::kMoment) // (a car's had its moment to be found)
  {
    g_askAt = kNever;
    whoHurtYou(now);
  }
  if (now >= g_nextLists)
  {
    g_nextLists = now + 0.25;
    lists(now);
  }
}

void clear()
{
  if (g_last == kNever)
    return;
  afresh();
  g_list.clear();
  g_given.clear();
  g_marks.clear();
  g_last = g_shotAt = g_unknownAt = g_shovedAt = g_fastAt = kNever;
  g_fast = 0.f;
  g_driving = false;
}
} // namespace threats
