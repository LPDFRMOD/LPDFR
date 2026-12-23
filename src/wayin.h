#pragma once

// The way in to somewhere off the road (you in the woods, a car in a field), and out again. The game's route driving
// only knows roads: a unit sent to a point in the trees drove past it and on, looking for a road that goes there.
//
// The ground round the place is looked at in squares of 3 m: is there ground, how steep, water, a tree or a wall in it.
// A search from the place outwards finds the shortest way a car can drive it, by position and heading (a car can't turn
// on the spot), first to the nearest road, then, once the unit is near, to the unit itself. It is then driven as a
// recorded road is (pathdrive.h). A unit that gets stuck notes what it ran into, backs up and looks again.
//
// Nothing of the game in here (offroad.cpp asks the game), so it can be tried without it. The work is done a little a
// frame: World::more says when this frame's share is used up.

#include "pathdrive.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <vector>

namespace wayin
{
using pathdrive::hyp;
using P = pathdrive::Point;

constexpr float kCell = 3.f;
constexpr int kHalf = 60, kSide = 2 * kHalf + 1; // 180 m each way
constexpr float kSteep = 0.42f;                  // up or down along the way: 23 degrees
constexpr float kLean = 0.86f;                   // sideways: 30 degrees
constexpr float kOnRoad = 3.5f;                  // this near a road's line is on it

// Headings: 0 +y, then clockwise by 45 degrees.
constexpr int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, kDy[8] = {1, 1, 0, -1, -1, -1, 0, 1};
inline float stepOf(int h) { return h & 1 ? kCell * 1.41421f : kCell; }
inline int headingOf(float fx, float fy) { return int(std::floor(std::atan2(fx, fy) / 0.785398f + 8.5f)) & 7; }
inline int turnOf(int a, int b) { return std::min((a - b) & 7, (b - a) & 7); }

struct World
{
  virtual ~World() {}
  // The ground at X, Y near height Z, and how level it is (1: flat). FALSE: none there.
  virtual bool ground(float x, float y, float z, float* gz, float* level) = 0;
  // Under water, with the ground at Z.
  virtual bool wet(float x, float y, float z) = 0;
  // Something solid between A and B (a trunk, a wall, a rock; not cars or people).
  virtual bool hit(const P& a, const P& b) = 0;
  // How far the nearest road's line is (a large number: none).
  virtual float toRoad(float x, float y, float z) = 0;
  // FALSE when this frame's share of the work is done.
  virtual bool more() = 0;
};

struct Cell
{
  float z = 0.f;
  uint8_t state = 0; // 0 not looked at, 1 free, 2 not
};
struct Disc
{
  float x, y, r;
};
struct Box // a car standing there
{
  float x, y, fx, fy, half;
};

// What is known of the ground round one place, shared by every unit that goes there.
struct Ground
{
  P mid{};
  std::vector<Cell> cells;
  std::vector<Disc> bumped;  // where units got stuck
  std::vector<Disc> looks;   // road distances already asked for
  int looked = 0, shut = 0;

  void begin(const P& at)
  {
    mid = at;
    cells.assign(size_t(kSide * kSide), Cell{});
    bumped.clear(), looks.clear();
    looked = shut = 0;
  }
  int cellAt(float x, float y) const
  {
    const int i = int(std::floor((x - mid.x) / kCell + 0.5f)) + kHalf, j = int(std::floor((y - mid.y) / kCell + 0.5f)) + kHalf;
    return i < 0 || j < 0 || i >= kSide || j >= kSide ? -1 : j * kSide + i;
  }
  int next(int c, int dx, int dy) const
  {
    const int i = c % kSide + dx, j = c / kSide + dy;
    return i < 0 || j < 0 || i >= kSide || j >= kSide ? -1 : j * kSide + i;
  }
  P at(int c) const
  {
    return {mid.x + float(c % kSide - kHalf) * kCell, mid.y + float(c / kSide - kHalf) * kCell, cells[size_t(c)].z};
  }
  // Somebody drove there: it can be driven.
  void driven(const P& p)
  {
    const int c = cellAt(p.x, p.y);
    if (c >= 0)
      cells[size_t(c)] = {p.z, 1};
  }
  // Can a car stand in it (whatever stands there now: Search)? FROM: the height next to it.
  bool open(World& w, int c, float from)
  {
    if (c < 0)
      return false;
    Cell& k = cells[size_t(c)];
    if (k.state == 0)
    {
      ++looked;
      k.state = look(w, c, from) ? 1 : 2;
      shut += k.state == 2 ? 1 : 0;
    }
    if (k.state != 1)
      return false;
    const P p = at(c);
    for (const Disc& d : bumped)
      if (hyp(p.x - d.x, p.y - d.y) < d.r + 1.2f)
        return false;
    return true;
  }
  bool shutAt(int c) const { return c < 0 || cells[size_t(c)].state == 2; }
  bool onRoad(World& w, int c)
  {
    const P p = at(c);
    for (const Disc& l : looks)
      if (l.r - hyp(p.x - l.x, p.y - l.y) > kOnRoad)
        return false; // too far from where a road was that far off
    const float d = w.toRoad(p.x, p.y, p.z);
    if (d <= kOnRoad)
      return true;
    looks.push_back({p.x, p.y, d});
    if (looks.size() > 400)
      looks.erase(looks.begin(), looks.begin() + 200);
    return false;
  }

private:
  bool look(World& w, int c, float from)
  {
    const P p = at(c);
    float z = 0.f, level = 1.f;
    if (!w.ground(p.x, p.y, from, &z, &level) || level < kLean || w.wet(p.x, p.y, z))
      return false;
    cells[size_t(c)].z = z;
    // Its corners' heights by its neighbours' ground: rays 0.6 m above it, half a metre apart one way (no trunk fits
    // between them), and two across for a wall that runs along them.
    float zw = z, ze = z, zs = z, zn = z, l = 1.f;
    const float h = kCell * 0.5f;
    if (!w.ground(p.x - h, p.y, z, &zw, &l) || !w.ground(p.x + h, p.y, z, &ze, &l) || !w.ground(p.x, p.y - h, z, &zs, &l) ||
        !w.ground(p.x, p.y + h, z, &zn, &l))
      return false;
    if (std::max({std::fabs(zw - z), std::fabs(ze - z), std::fabs(zs - z), std::fabs(zn - z)}) > 0.9f)
      return false; // a bank, a ditch
    auto height = [&](float x, float y) {
      return z + (x < 0.f ? (zw - z) * -x : (ze - z) * x) / h + (y < 0.f ? (zs - z) * -y : (zn - z) * y) / h + 0.6f;
    };
    for (float o : {-0.25f, 0.25f, -0.75f, 0.75f, -1.25f, 1.25f})
      if (w.hit({p.x - h, p.y + o, height(-h, o)}, {p.x + h, p.y + o, height(h, o)}))
        return false;
    for (float o : {-0.75f, 0.75f})
      if (w.hit({p.x + o, p.y - h, height(o, -h)}, {p.x + o, p.y + h, height(o, h)}))
        return false;
    return true;
  }
};

struct Start
{
  int cell, h;
  float cost;
};

// The search, backwards from where the way ends: a state is a square, the heading it is driven through with, and how
// many squares ago it last turned (LEGS squares straight between two turns of 45 degrees: 1 is a circle of 7 m, a car;
// 2 is 11 m, a truck; 0 as tight as it gets).
struct Search
{
  bool on = false, done = false, found = false;
  bool road = false; // to any road, or to a car
  bool roomy = false; // a square free on both sides of the way as well
  int legs = 1, popped = 0;
  std::vector<Box> cars; // standing about when it began
  float gap = 0.25f;     // what it keeps from them all round
  float half = 2.7f;     // its own half length
  int self = -1;         // the square the unit that is looking stands in: it is there, so it can be
  std::vector<P> way; // from where it was looking for to where it began

  void begin(const Ground& g, const std::vector<Start>& starts, bool toRoad, const P& aim, int carH, int straight, bool room,
             const std::vector<Box>& standing, float keep, int own, float halfLength)
  {
    roomy = room, cars = standing, gap = keep, self = own, half = halfLength;
    m_clear.assign(size_t(kSide * kSide), 0);
    on = true, done = found = false, road = toRoad, legs = straight, popped = 0, want = carH, to = aim;
    way.clear();
    m_open = {};
    const size_t n = size_t(kSide * kSide * 8 * (legs + 1));
    m_cost.assign(n, 1e9f);
    m_from.assign(n, -1);
    for (const Start& s : starts)
      if (s.cell >= 0)
        push(g, state(s.cell, s.h, legs), s.cost, -1);
  }

  // A share of the work. FALSE while there is more to do.
  bool run(Ground& g, World& w)
  {
    if (!work(g, w))
      return false;
    m_cost = {}, m_from = {}, m_open = {}, m_clear = {}; // (a few MB)
    return true;
  }

private:
  // Standing at X, Y with heading H it touches nobody's car (two boxes apart along one of their four sides).
  bool clearOf(float x, float y, int h) const
  {
    const float l = h & 1 ? 0.70711f : 1.f, fx = float(kDx[h]) * l, fy = float(kDy[h]) * l;
    const float mine = half + gap, wide = 1.f + gap;
    for (const Box& b : cars)
    {
      const float dx = x - b.x, dy = y - b.y;
      if (std::fabs(dx) + std::fabs(dy) > (mine + b.half + 2.5f) * 1.42f)
        continue;
      const float c = std::fabs(fx * b.fx + fy * b.fy), s = std::fabs(fx * b.fy - fy * b.fx);
      if (std::fabs(dx * b.fx + dy * b.fy) < b.half + mine * c + wide * s && std::fabs(dx * b.fy - dy * b.fx) < 1.f + mine * s + wide * c &&
          std::fabs(dx * fx + dy * fy) < mine + b.half * c + s && std::fabs(dx * fy - dy * fx) < wide + b.half * s + c)
        return false;
    }
    return true;
  }
  bool open(Ground& g, World& w, int c, float from, int h)
  {
    if (c >= 0 && c == self)
      return g.cells[size_t(c)].state == 1;
    if (!g.open(w, c, from))
      return false;
    uint8_t& k = m_clear[size_t(c)]; // (the same either way round)
    const int bit = h & 3;
    if (!(k >> bit & 1))
    {
      const P p = g.at(c);
      k = uint8_t(k | 1 << bit | (clearOf(p.x, p.y, h) ? 0 : 16 << bit));
    }
    return !(k >> bit & 16);
  }

  bool work(Ground& g, World& w)
  {
    while (on && !done)
    {
      if (m_open.empty() || popped > (roomy ? 30000 : 90000))
      {
        done = true;
        break;
      }
      if (!w.more())
        return false;
      const Node top = m_open.top();
      m_open.pop();
      if (top.g > m_cost[size_t(top.s)] + 0.001f)
        continue; // a better way there was found since
      ++popped;
      const int c = top.s / ((legs + 1) * 8), h = top.s / (legs + 1) % 8, since = top.s % (legs + 1);
      if (m_from[size_t(top.s)] < 0 && !(open(g, w, c, g.mid.z, h) && std::fabs(g.cells[size_t(c)].z - g.mid.z) < 5.f))
        continue; // (where it may begin is looked at only now)
      const P here = g.at(c);
      if (road ? g.onRoad(w, c) : hyp(here.x - to.x, here.y - to.y) < 3.2f && std::fabs(here.z - to.z) < 3.f && turnOf(h, want) <= 1)
      {
        for (int s = top.s; s >= 0; s = m_from[size_t(s)])
          way.push_back(g.at(s / ((legs + 1) * 8)));
        done = found = true;
        break;
      }
      const int p = g.next(c, -kDx[h], -kDy[h]);
      if (!open(g, w, p, here.z, h))
        continue;
      if (h & 1)
      {
        // Not cutting a corner of something solid, nor a car's between the two.
        if (!g.open(w, g.next(c, -kDx[h], 0), here.z) || !g.open(w, g.next(c, 0, -kDy[h]), here.z))
          continue;
        const P q = g.at(p);
        if (p != self && c != self && !clearOf((q.x + here.x) * 0.5f, (q.y + here.y) * 0.5f, h))
          continue;
      }
      const float len = stepOf(h), dz = std::fabs(g.cells[size_t(p)].z - here.z);
      if (dz > kSteep * len)
        continue;
      float cost = len * (1.f + 1.5f * dz / len);
      bool room = true;
      for (int k = 0; k < 8 && room; k += 2)
      {
        const int n = g.next(p, kDx[k], kDy[k]);
        if (roomy)
          room = p == self || open(g, w, n, g.cells[size_t(p)].z, h);
        else if (g.shutAt(n))
          cost += 1.2f; // room to spare is better
      }
      if (!room)
        continue;
      for (int turn : {0, -1, 1})
      {
        if (turn && since < legs)
          continue;
        const int h2 = (h + turn) & 7;
        push(g, state(p, h2, turn ? 0 : std::min(legs, since + 1)), top.g + cost + (turn ? 2.f : 0.f), top.s);
      }
    }
    return true;
  }

  struct Node
  {
    float f, g;
    int s;
    bool operator<(const Node& o) const { return f > o.f; }
  };
  int want = 0;
  P to{};
  std::vector<float> m_cost;
  std::vector<int32_t> m_from;
  std::vector<uint8_t> m_clear; // squares looked at for cars, by heading: 1 << (h & 3) looked, 16 << (h & 3) not free
  std::priority_queue<Node> m_open;

  int state(int cell, int h, int since) const { return (cell * 8 + h) * (legs + 1) + since; }
  void push(const Ground& g, int s, float cost, int from)
  {
    if (cost >= m_cost[size_t(s)])
      return;
    m_cost[size_t(s)] = cost;
    m_from[size_t(s)] = from;
    const P p = g.at(s / ((legs + 1) * 8));
    m_open.push({cost + hyp(p.x - to.x, p.y - to.y), cost, s});
  }
};

// Corners rounded off, a point every 2.5 m.
inline std::vector<P> smooth(std::vector<P> w)
{
  for (int pass = 0; pass < 2 && w.size() > 2; ++pass)
  {
    std::vector<P> o{w.front()};
    for (size_t i = 0; i + 1 < w.size(); ++i)
    {
      const P &a = w[i], &b = w[i + 1];
      if (i > 0)
        o.push_back({a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f, a.z * 0.75f + b.z * 0.25f});
      if (i + 2 < w.size())
        o.push_back({a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f, a.z * 0.25f + b.z * 0.75f});
    }
    o.push_back(w.back());
    w.swap(o);
  }
  std::vector<P> o;
  float left = 0.f;
  for (size_t i = 0; i + 1 < w.size(); ++i)
  {
    const P &a = w[i], &b = w[i + 1];
    const float len = hyp(b.x - a.x, b.y - a.y);
    for (; left < len; left += 2.5f)
    {
      const float f = left / std::max(0.01f, len);
      o.push_back({a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f});
    }
    left -= len;
  }
  if (!w.empty())
  {
    if (!o.empty() && hyp(o.back().x - w.back().x, o.back().y - w.back().y) < 0.8f)
      o.pop_back();
    o.push_back(w.back());
  }
  return o;
}

// Where a unit is to end up.
struct Goal
{
  P at{};
  float ring = 11.f;   // about this far from it, any way round
  bool tail = false;   // a tow truck: PAST metres from the car at AT, its tail to it; else as near as RING
  float past = 12.f;
  bool slot = false;   // behind your car: exactly there, facing (fx, fy); else near AT as above
  P place{};
  float fx = 0.f, fy = 1.f;
  bool out = false;    // the other way round: from where the unit stands to any road (PLACE: the nearest)
};

inline std::vector<Start> startsOf(const Ground& g, const Goal& goal)
{
  std::vector<Start> s;
  float extra = 0.f;
  if (goal.tail)
  {
    extra = 40.f;
    for (int h = 0; h < 8; ++h)
    {
      const float l = stepOf(h) / kCell;
      s.push_back({g.cellAt(goal.at.x + float(kDx[h]) / l * goal.past, goal.at.y + float(kDy[h]) / l * goal.past), h, 0.f});
    }
  }
  if (goal.slot)
  {
    extra = 40.f;
    const int c = g.cellAt(goal.place.x, goal.place.y), h = headingOf(goal.fx, goal.fy);
    s.push_back({c, h, 0.f}), s.push_back({c, (h + 1) & 7, 6.f}), s.push_back({c, (h + 7) & 7, 6.f});
  }
  const int r = int((goal.ring + 5.f) / kCell) + 1, mid = g.cellAt(goal.at.x, goal.at.y);
  for (int j = -r; j <= r && mid >= 0; ++j)
    for (int i = -r; i <= r; ++i)
    {
      const float d = hyp(float(i), float(j)) * kCell;
      if (d < goal.ring - 2.f || d > goal.ring + 5.f)
        continue;
      for (int h = 0; h < 8; ++h)
        s.push_back({g.next(mid, i, j), h, extra + std::fabs(d - goal.ring) * 0.7f});
    }
  return s;
}

enum class Do
{
  Nothing, // not its business (it says why once)
  Road,    // drive by the road to X, Y, Z first
  Brake,
  Steer,   // at X, Y, Z, SPEED
  Back,    // backwards at SPEED
  There
};
struct Cmd
{
  Do what = Do::Nothing;
  float x = 0, y = 0, z = 0, speed = 0;
};

struct Ride
{
  enum Phase
  {
    Idle,
    Planning,
    Riding,
    Backing,
    Arrived,
    Failed
  };
  Phase phase = Idle;
  Search search;
  std::vector<P> way;
  uint64_t serial = 0;
  pathdrive::State state;
  pathdrive::Order order;
  float best = 1e9f, bestIn = 1e9f, backLeft = 0.f, bx = 0.f, by = 0.f, sx = 0.f, sy = 0.f;
  bool backThenRide = false;
  bool cantBack = false; // it tried
  bool loose = false;  // it joins its way from beside it: not on it yet
  int attempt = 0, stuck = 0, plans = 0, joins = 0;
  double standing = 0, blocked = 0, waiting = 0, until = 0, slowSince = 0, planFrom = 0;
  // For the log: what happened since it was last asked.
  const char* news = nullptr;
  float newsA = 0.f, newsB = 0.f;
  bool busy() const { return phase == Planning || phase == Riding || phase == Backing; }
};

struct Setting
{
  float top = 8.f;      // m/s
  int legs = 1;         // 2: a truck
  float half = 2.7f;    // the unit's half length
  bool offRoad = true;  // the place is off the road; else this only steps in when the unit drives past it
  bool haveEntry = false, noWay = false;
  P entry{};            // where the way in leaves the road
  const std::vector<P>* known = nullptr; // that way, from there to the place
};

// Off along WAY (its first point: where the unit is, or will be once it has backed up).
inline float follow(Ride& r, std::vector<P> way, bool loose)
{
  r.way = smooth(std::move(way));
  ++r.plans;
  ++r.serial;
  r.state = pathdrive::State{};
  r.state.on = true; // (it is on it, whichever way it faces)
  r.state.id = r.serial << 20;
  r.waiting = r.slowSince = 0;
  r.loose = loose;
  r.phase = Ride::Riding;
  float len = 0.f;
  for (size_t i = 1; i < r.way.size(); ++i)
    len += hyp(r.way[i].x - r.way[i - 1].x, r.way[i].y - r.way[i - 1].y);
  return len;
}

// What the unit is to do now. CARS: what stands about (for the search), BODIES: what is near it.
inline Cmd drive(Ride& r, Ground& g, World& w, const Goal& goal, const Setting& set, const pathdrive::Car& c,
                 const std::vector<Box>& cars, const std::vector<pathdrive::Body>& bodies, double now, float dt)
{
  Cmd cmd;
  auto say = [&](const char* what, float a = 0.f, float b = 0.f) { r.news = what, r.newsA = a, r.newsB = b; };
  const float d = hyp(c.x - goal.at.x, c.y - goal.at.y);
  const P me{c.x, c.y, c.z};
  if (r.phase == Ride::Arrived)
  {
    cmd.what = Do::There;
    return cmd;
  }
  if (r.phase == Ride::Failed)
  {
    if (now < r.until)
      return cmd;
    r = Ride{};
  }
  if (r.phase == Ride::Idle)
  {
    if (c.speed > 1.f || r.standing == 0)
      r.standing = now;
    const bool inside = g.cellAt(c.x, c.y) >= 0;
    // Gone by: the place, or (that may well be further along the road) where the way in begins.
    const float in = set.offRoad && set.haveEntry ? hyp(c.x - set.entry.x, c.y - set.entry.y) : -1.f;
    const bool away = inside && !goal.out && (in >= 0.f ? r.bestIn < 130.f && in > r.bestIn + 12.f : r.best < 130.f && d > r.best + 12.f);
    if (!away || in >= 0.f || !set.offRoad || set.noWay)
      r.best = std::min(r.best, d);
    if (in >= 0.f)
      r.bestIn = std::min(r.bestIn, in);
    bool go = away;
    const char* why = "it was driving past";
    if (go && set.offRoad && !set.haveEntry && !set.noWay)
    {
      cmd.what = Do::Brake; // it has gone by, and the way in is still being looked for: not further away
      return cmd;
    }
    if (!go && inside && set.offRoad)
    {
      if (goal.out)
        go = true, why = "off the road";
      else if (in >= 0.f && (in < 10.f || (in < 35.f && now - r.standing > 1.5)))
        go = true, why = "where the way in leaves the road";
      else if ((d < 45.f && set.noWay) || (d < 150.f && now - r.standing > 4.0))
        go = true, why = d < 45.f ? "near" : "standing still";
    }
    if (!go)
    {
      if (set.offRoad && set.haveEntry)
        cmd = {Do::Road, set.entry.x, set.entry.y, set.entry.z, 0.f};
      else if (set.offRoad && !set.noWay && d < 60.f)
        cmd.what = Do::Brake; // near already, and the way in is still being looked for
      return cmd;
    }
    r.phase = Ride::Planning;
    r.attempt = 0;
    r.search.on = false;
    r.planFrom = now;
    say(why, d);
  }
  if (r.phase == Ride::Planning)
  {
    cmd.what = Do::Brake;
    if (c.speed > 1.f && !r.search.on)
      return cmd; // (from where it stops)
    while (true)
    {
      if (!r.search.on)
      {
        // From where it stands, with room to spare, then without, then turning as tight as it gets; the same from
        // further back (it backs up first).
        static constexpr struct
        {
          float back, keep;
          bool room, tight;
        } kTries[] = {{0, 0.5f, true, false}, {0, 0.3f, false, false}, {0, 0.15f, false, true},
                      {6, 0.3f, false, false}, {6, 0.15f, false, true}, {12, 0.15f, false, true}};
        if (r.attempt >= int(sizeof kTries / sizeof kTries[0]))
        {
          // None from the way it stands there. The way in is known all the same: straight to it, and along it (the
          // driver turns round as they can; what they run into is found out as ever).
          if (set.known && set.known->size() >= 4 && r.joins < 2 && !goal.out)
          {
            const std::vector<P>& k = *set.known;
            size_t at = 0;
            for (size_t i = 1; i < k.size(); ++i)
              if (hyp(k[i].x - c.x, k[i].y - c.y) < hyp(k[at].x - c.x, k[at].y - c.y))
                at = i;
            const float off = hyp(k[at].x - c.x, k[at].y - c.y);
            if (off < 40.f && at + 3 < k.size())
            {
              std::vector<P> way{me};
              for (size_t i = at; i < k.size(); ++i)
                if (way.size() > 1 || hyp(k[i].x - c.x, k[i].y - c.y) > 5.f)
                  way.push_back(k[i]);
              ++r.joins;
              r.bx = c.x, r.by = c.y;
              follow(r, std::move(way), true);
              say("no way of its own from where it stands: joins the way in", d);
              return cmd;
            }
          }
          r.phase = Ride::Failed;
          r.until = now + 6.0;
          say("no way through", d, float(r.search.popped));
          cmd.what = Do::Nothing;
          return cmd;
        }
        const auto& how = kTries[r.attempt];
        const P from{c.x - c.fx * how.back, c.y - c.fy * how.back, c.z};
        const int h = headingOf(c.fx, c.fy), legs = how.tight ? 0 : set.legs;
        g.driven(me);
        const int own = g.cellAt(me.x, me.y);
        bool behind = how.back < 1.f || !r.cantBack;
        for (float b = kCell; b <= how.back && behind; b += kCell)
          behind = g.open(w, g.cellAt(c.x - c.fx * b, c.y - c.fy * b), c.z);
        if (!behind)
        {
          ++r.attempt;
          continue;
        }
        if (goal.out) // from here to a road (PLACE: the nearest): the search the other way round
          r.search.begin(g, {{g.cellAt(from.x, from.y), (h + 4) & 7, 0.f}}, true, goal.place, 0, legs, how.room, cars, how.keep, own, set.half);
        else
          r.search.begin(g, startsOf(g, goal), false, from, h, legs, how.room, cars, how.keep, own, set.half);
        r.backLeft = how.back;
      }
      if (!r.search.run(g, w))
        return cmd;
      r.search.on = false;
      if (r.search.found)
      {
        // (Right round the block to face the other way: joining the way in and turning round there is shorter.)
        float len = 0.f, straight = 0.f;
        for (size_t i = 1; i < r.search.way.size(); ++i)
          len += hyp(r.search.way[i].x - r.search.way[i - 1].x, r.search.way[i].y - r.search.way[i - 1].y);
        if (set.known && !goal.out && r.joins < 2)
          for (size_t i = 1; i < set.known->size(); ++i)
            straight += hyp((*set.known)[i].x - (*set.known)[i - 1].x, (*set.known)[i].y - (*set.known)[i - 1].y);
        if (straight < 1.f || len < straight * 1.7f + 60.f)
          break;
      }
      ++r.attempt;
    }
    r.way = r.search.way;
    if (goal.out)
      std::reverse(r.way.begin(), r.way.end());
    // The place itself, not the middle of its square.
    if (!r.way.empty() && !goal.out)
    {
      P& e = r.way.back();
      if (goal.slot && hyp(e.x - goal.place.x, e.y - goal.place.y) < 2.2f)
        e.x = goal.place.x, e.y = goal.place.y;
      else if (goal.tail)
      {
        const float x = e.x - goal.at.x, y = e.y - goal.at.y, l = std::max(0.1f, hyp(x, y));
        if (std::fabs(l - goal.past) < 2.2f)
          e.x = goal.at.x + x / l * goal.past, e.y = goal.at.y + y / l * goal.past;
      }
    }
    if (r.backLeft < 0.5f)
      r.way.insert(r.way.begin(), me);
    const float len = follow(r, r.way, false);
    say("a way was found", len, float(now - r.planFrom));
    if (r.backLeft > 0.5f)
      r.phase = Ride::Backing, r.backThenRide = true, r.bx = c.x, r.by = c.y, r.blocked = now;
    if (r.way.size() < 4)
    {
      r.phase = goal.out ? Ride::Failed : Ride::Arrived; // it is there already
      r.until = now + 5.0;
      cmd.what = goal.out ? Do::Nothing : Do::There;
      return cmd;
    }
  }
  if (r.phase == Ride::Backing)
  {
    const float gone = hyp(c.x - r.bx, c.y - r.by);
    bool behind = false;
    for (const pathdrive::Body& b : bodies)
    {
      const float x = b.x - c.x, y = b.y - c.y, back = -(x * c.fx + y * c.fy);
      behind = behind || (back > 0.f && back < set.half + (b.person ? 2.5f : b.half + 1.5f) && std::fabs(x * c.fy - y * c.fx) < 2.f);
    }
    if (gone >= r.backLeft || behind || now - r.blocked > 6.0)
    {
      r.cantBack = gone < r.backLeft * 0.6f;
      r.phase = r.backThenRide && !r.cantBack ? Ride::Riding : Ride::Planning;
      if (r.phase == Ride::Planning)
        r.attempt = 0, r.search.on = false, r.planFrom = now;
      cmd.what = Do::Brake;
      return cmd;
    }
    cmd.what = Do::Back;
    cmd.speed = -2.5f;
    return cmd;
  }
  // ---- Along it ----
  pathdrive::Want want;
  want.top = set.top;
  want.gap = 0.f;
  want.grip = 3.5f;
  want.lead = 4.5f;
  const P end = r.way.back();
  r.order = pathdrive::plan(r.state, r.way, r.serial << 20, end.x, end.y, end.z, c, bodies, want, dt);
  auto again = [&](const char* why) {
    r.phase = Ride::Planning;
    r.attempt = 0, r.search.on = false, r.planFrom = now;
    say(why, d);
    cmd.what = Do::Brake;
    return cmd;
  };
  float off = 1e9f; // how far it is beside its way
  for (size_t i = 1; i < r.way.size(); ++i)
  {
    const P &a = r.way[i - 1], &b = r.way[i];
    const float x = b.x - a.x, y = b.y - a.y, l2 = std::max(0.01f, x * x + y * y);
    const float t = std::max(0.f, std::min(1.f, ((c.x - a.x) * x + (c.y - a.y) * y) / l2));
    off = std::min(off, hyp(c.x - a.x - x * t, c.y - a.y - y * t));
  }
  if (r.loose && off < 1.5f && hyp(c.x - r.bx, c.y - r.by) > 10.f)
    r.loose = false;
  if (!r.order.on || off > (r.loose ? 14.f : 5.f))
    return again("off the way it had: another is looked for");
  if (r.order.left < 1.6f || (r.order.left < 4.f && c.speed < 0.4f))
  {
    r.phase = goal.out ? Ride::Failed : Ride::Arrived;
    r.until = now + 5.0;
    say(goal.out ? "back on a road" : "there", d);
    cmd.what = goal.out ? Do::Nothing : Do::There;
    return cmd;
  }
  // Somebody in the way: waited for, then round them, or near enough.
  if (r.order.speed > 0.8f)
    r.waiting = 0;
  else if (r.waiting == 0)
    r.waiting = now;
  else if (now - r.waiting > 5.0)
  {
    if (!goal.out && d < goal.ring + 14.f)
    {
      r.phase = Ride::Arrived;
      say("near enough, somebody is in its way", d);
      cmd.what = Do::There;
      return cmd;
    }
    for (const pathdrive::Body& b : bodies)
      if (b.person && hyp(b.x - c.x, b.y - c.y) < 12.f)
        g.bumped.push_back({b.x, b.y, 0.6f});
    return again("somebody stands in its way: round them");
  }
  // Told to drive and standing: it ran into something the look didn't show.
  // (By the ground it covers, not its speed: fleet's rolling guard gives a car against a trunk its speed back.)
  if (hyp(c.x - r.sx, c.y - r.sy) > 1.2f || r.order.speed < 1.5f || r.slowSince == 0)
  {
    r.cantBack = r.cantBack && !(r.slowSince != 0 && r.order.speed >= 1.5f);
    r.slowSince = now, r.sx = c.x, r.sy = c.y;
  }
  else if (now - r.slowSince > 2.5)
  {
    ++r.stuck;
    if (r.stuck > 5)
    {
      const bool nigh = !goal.out && d < goal.ring + 25.f;
      r.phase = nigh ? Ride::Arrived : Ride::Failed;
      r.until = now + 45.0;
      say(nigh ? "near enough: it can't get any nearer" : "stuck too often", d);
      cmd.what = nigh ? Do::There : Do::Nothing;
      return cmd;
    }
    const float x = r.order.x - c.x, y = r.order.y - c.y, l = std::max(0.1f, hyp(x, y)); // the way it was going
    const float ax = c.fx * 0.7f + x / l * 0.3f, ay = c.fy * 0.7f + y / l * 0.3f;
    g.bumped.push_back({c.x + ax * (set.half + 1.2f), c.y + ay * (set.half + 1.2f), 0.7f + 0.4f * float(r.stuck)});
    r.phase = Ride::Backing;
    r.backThenRide = false;
    r.backLeft = 4.5f + float(r.stuck);
    r.bx = c.x, r.by = c.y, r.blocked = now;
    say("ran into something: backs up and looks for another way", d);
    cmd.what = Do::Brake;
    return cmd;
  }
  cmd = {r.order.speed < 0.5f ? Do::Brake : Do::Steer, r.order.x, r.order.y, r.order.z, r.order.speed};
  return cmd;
}
} // namespace wayin
