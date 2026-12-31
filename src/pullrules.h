#pragma once

// Where a driver who is told to pull over goes, how they get in there, and whether they really are out of the way once
// they stand. The rule everything here serves: the whole car past the edge of the driving lane. Nothing of the game in
// here (pullover.cpp asks the game through World), so it can be tried on pretend roads.
//
// Why it's needed: the drivers used to be sent to the game's "side of the road", 0.5 m to the right was enough, the
// game's own route driving ended four metres short of it in the lane, and nobody looked where the car stood.

#include "roomrules.h"
#include "safespot.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pullrules
{
constexpr float kLane = 3.7f; // a lane's width when the game's "is that on a road" gives no answer that makes sense

struct P
{
  float x = 0.f, y = 0.f, z = 0.f;
};
struct Size
{
  float half = 2.5f, wide = 1.0f; // half the car's length and width
};
// The road at a place, as they drive it: X, Y, Z on its line (the middle of a two-way road, the middle of the lanes of a
// one-way one).
struct Road
{
  float x = 0.f, y = 0.f, z = 0.f, dx = 0.f, dy = 1.f;
  int lanes = 1, other = 1; // their way, and the other way (0: a one-way road)
  float median = 0.f, mph = 30.f;
  unsigned flags = 0;
  int density = 5;
  float model() const
  {
    const float all = float(std::max(1, lanes)) * kLane;
    return other <= 0 ? all * 0.5f : std::max(0.f, median) * 0.5f + all;
  }
  // The widest the game's own lanes could be.
  float most() const
  {
    const float all = float(std::max(1, lanes)) * 5.6f;
    return (other <= 0 ? all * 0.5f : std::max(0.f, median) * 0.5f + all) + 0.8f;
  }
};

struct World
{
  virtual ~World() {}
  virtual bool more() = 0; // time left in this frame
  virtual bool node(float x, float y, float z, safespot::Node* out) = 0;
  // Lanes and median of the road at x, y that runs with (or against) dx, dy. FALSE: the game has none there.
  virtual bool lanes(float x, float y, float z, float dx, float dy, Road* out) = 0;
  virtual int lane(const P& p) = 0; // 1 on a driving lane, 0 not, -1 the game won't say
  virtual bool ground(const P& p, float* z, float* level) = 0; // FALSE: none near that height; LEVEL 1 flat
  virtual bool wet(const P& p) = 0;
  virtual bool bridge(const P& p) = 0;
  virtual float hit(const P& a, const P& b) = 0; // metres from a to the first solid thing, -1 none
  virtual float room(const roomrules::Box& b) = 0; // to the nearest car that stands, or person
};

inline float headingOf(float dx, float dy)
{
  const float h = std::atan2(-dx, dy) * 57.29578f;
  return h < 0.f ? h + 360.f : h;
}
inline P side(const Road& r, float right, float along = 0.f)
{
  return {r.x + r.dy * right + r.dx * along, r.y - r.dx * right + r.dy * along, r.z};
}

// ---- The edge of the lanes, and how far out the ground can be used ----
struct Edge
{
  float lane = 0.f;       // the driving lanes end here (m right of the road's line)
  float limit = 0.f;      // and the usable ground here
  bool seen = false;      // the game said where the lanes end (else worked out from their number)
  const char* what = ""; // what ends the ground
};

inline Edge edgeAt(World& w, const Road& r, float along)
{
  constexpr float kStep = 0.4f;
  Edge e;
  const float model = r.model(), mid = std::max(0.6f, model - kLane * 0.5f), far_ = r.most() + 7.f;
  e.lane = model;
  std::vector<float> zs; // the ground from MID out
  float z = r.z, last = 0.f, lv = 1.f;
  if (w.ground(side(r, mid, along), &z, &lv))
    zs.push_back(z);
  else
    z = r.z, zs.push_back(z);
  e.limit = far_, e.what = "nothing";
  for (float o = mid + kStep; o <= far_; o += kStep)
  {
    P p = side(r, o, along);
    p.z = z;
    float gz = z;
    if (!w.ground(p, &gz, &lv))
    {
      e.limit = o - kStep, e.what = "a drop";
      break;
    }
    const float rise = gz - z;
    if (std::fabs(rise - last) > 0.085f && std::fabs(rise) > 0.06f)
    {
      e.what = rise > 0.f ? "a kerb" : "a step down";
      e.limit = o - kStep;
      for (float q = 0.1f; q < kStep - 0.05f; q += 0.1f) // (where in this step, to 10 cm: strips for parking are narrow)
      {
        P n = side(r, o - kStep + q, along);
        n.z = z;
        float nz = z, nl = 1.f;
        if (!w.ground(n, &nz, &nl) || std::fabs(nz - z) > 0.05f)
          break;
        e.limit = o - kStep + q;
      }
      break;
    }
    if (lv < 0.955f)
    {
      e.limit = o - kStep, e.what = "a slope";
      break;
    }
    p.z = gz;
    if (w.wet(p))
    {
      e.limit = o - kStep, e.what = "water";
      break;
    }
    last = std::max(-0.06f, std::min(0.06f, rise));
    z = gz;
    zs.push_back(z);
  }
  if (e.limit > mid + 0.2f)
  {
    P a = side(r, mid, along), b = side(r, e.limit, along);
    a.z = zs.front() + 0.55f, b.z = zs.back() + 0.55f;
    const float d = w.hit(a, b);
    if (d >= 0.f && mid + d - 0.1f < e.limit)
      e.limit = mid + d - 0.1f, e.what = "something solid";
  }
  // Where the lanes end, by the game's own idea of them.
  auto on = [&](float o) {
    P p = side(r, o, along);
    p.z = zs[std::min(zs.size() - 1, size_t(std::max(0.f, (o - mid) / kStep)))];
    return w.lane(p);
  };
  const int first = on(mid);
  float edge = -1.f;
  if (first == 1)
  {
    float in = mid;
    int out = 0;
    for (float o = mid + kStep; o <= far_ && out < 2; o += kStep)
      if (on(o) == 1)
        in = o, out = 0;
      else
        ++out;
    if (out >= 2)
      edge = in + kStep * 0.5f;
  }
  else if (first == 0)
    for (float o = mid - kStep; o > 0.3f && edge < 0.f; o -= kStep)
      if (on(o) == 1)
        edge = o + kStep * 0.5f;
  if (edge > 1.4f && edge <= r.most())
    e.lane = edge, e.seen = true;
  return e;
}

// ---- A place at the side ----
enum class Kind
{
  None,
  Lot,      // a car park, an alley, a driveway
  Side,     // a quiet side street
  Clear,    // beside the lanes: a shoulder, a verge, a parking strip
  Shoulder, // the same on a highway
  Kerb      // no room beside the lanes: right up at the kerb
};
struct Slot
{
  Kind kind = Kind::None;
  P at;
  float dx = 0.f, dy = 1.f;
  float along = 0.f;      // metres of road to it
  float straight = 0.f;   // of them, straight before it
  float clear = 0.f;      // metres between the lane's edge and the car (below 0: that much of it is in the lane)
  float laneX = 0.f;      // how far left of it their lane is
  float cost = 0.f;
  int turn = 0;           // -1 off to the left, 1 to the right, 0 at this road's side
  int grade = 9;
  Edge edge;
  Road road;
  bool nearJunction = false, bridge = false;
};
inline const char* name(Kind k)
{
  switch (k)
  {
  case Kind::Lot: return "a lot or driveway";
  case Kind::Side: return "a side street";
  case Kind::Clear: return "beside the lanes";
  case Kind::Shoulder: return "the hard shoulder";
  case Kind::Kerb: return "at the kerb (no room beside the lanes)";
  default: return "nowhere";
  }
}
inline bool fast(const Road& r) { return r.mph >= 44.f; }
inline bool highway(const Road& r) { return (r.flags & safespot::kHighwayFlag) || r.mph >= 52.f; }
// 0 the best .. 6 in the way: what "somewhere safer" has to better.
inline int grade(Kind k, const Road& r)
{
  switch (k)
  {
  case Kind::Lot: return 0;
  case Kind::Side: return 1;
  case Kind::Clear: return 2;
  case Kind::Shoulder: return 3;
  case Kind::Kerb: return fast(r) ? 5 : 4;
  default: return 6;
  }
}

enum Why
{
  kFine,
  kJunctionNear,
  kBend,
  kTunnelThere,
  kNoRoom,   // too narrow
  kTaken,    // a car or a person there
  kSolid,    // a wall, a post, a tree
  kRough,    // uneven ground
  kMouth,    // another street or an entrance comes in there
  kNoWayIn,  // no way into it from their lane
  kNoBetter, // as bad as where they are
  kOddRoad,  // seen from the place itself, the road runs somewhere else: they'd stand in a lane
  kWhys
};
inline const char* say(Why y)
{
  static const char* const kText[kWhys] = {"fine", "a junction", "a bend", "a tunnel", "too narrow", "taken", "something solid",
                                           "uneven ground", "an entrance or a side street there", "no way in", "no better",
                                           "still in a lane there"};
  return kText[y];
}

// A box of the car's size at p: free, level, nothing solid in it.
inline Why stands(World& w, const P& p, float dx, float dy, const Size& z, float ends)
{
  roomrules::Box b;
  b.x = p.x, b.y = p.y, b.z = p.z, b.heading = headingOf(dx, dy), b.half = z.half + ends, b.wide = z.wide;
  if (w.room(b) < 0.3f)
    return kTaken;
  auto at = [&](float f, float r) { return P{p.x + dx * f + dy * r, p.y + dy * f - dx * r, p.z}; };
  P c[4] = {at(z.half, -z.wide), at(z.half, z.wide), at(-z.half, z.wide), at(-z.half, -z.wide)};
  for (P& q : c)
  {
    float lv = 1.f, gz = q.z;
    if (!w.ground(q, &gz, &lv) || lv < 0.93f)
      return kRough;
    q.z = gz;
  }
  if (std::fabs((c[0].z + c[2].z) - (c[1].z + c[3].z)) > 0.3f || std::fabs((c[0].z + c[3].z) - (c[1].z + c[2].z)) > 0.9f)
    return kRough;
  auto up = [](P q, float h) { q.z += h; return q; };
  if (w.hit(up(c[3], 0.5f), up(c[0], 0.5f)) >= 0.f || w.hit(up(c[2], 0.5f), up(c[1], 0.5f)) >= 0.f ||
      w.hit(up(c[3], 0.5f), up(c[1], 0.5f)) >= 0.f || w.hit(up(at(-z.half, 0.f), 1.2f), up(at(z.half, 0.f), 1.2f)) >= 0.f)
    return kSolid;
  return kFine;
}

// The best place at this road's side beside R. STRICT: for "somewhere safer".
inline Why slotAt(World& w, const Road& r0, const Size& z, bool strict, Slot* out)
{
  Road r = r0;
  if (r.flags & safespot::kTunnel)
    return kTunnelThere;
  float gz = r.z, lv = 1.f;
  if (w.ground({r.x, r.y, r.z}, &gz, &lv))
    r.z = gz;
  Edge e = edgeAt(w, r, 0.f);
  for (float a : {-(z.half + 0.6f), z.half + 0.6f})
  {
    const Edge o = edgeAt(w, r, a);
    if (o.limit < e.limit)
      e.limit = o.limit, e.what = o.what;
    // (Far wider at one end: another street comes in there. The corners are asked about below.)
    if (o.lane > e.lane + 1.5f)
      return kMouth;
    e.lane = std::max(e.lane, o.lane);
    e.seen = e.seen && o.seen;
  }
  const float free = e.limit - e.lane - 2.f * z.wide, spare = strict ? 0.45f : 0.3f;
  Slot s;
  float right;
  if (free >= spare)
  {
    s.clear = std::min(strict ? 1.0f : 0.7f, free - 0.1f);
    right = e.lane + z.wide + s.clear;
    s.kind = highway(r) ? Kind::Shoulder : Kind::Clear;
  }
  else
  {
    right = e.limit - z.wide - 0.25f;
    s.clear = right - z.wide - e.lane;
    s.kind = Kind::Kerb;
    if (right < 0.8f || s.clear < -(2.f * z.wide + 1.2f)) // (what ends the ground is well inside the lane: no place)
      return kNoRoom;
  }
  s.at = side(r, right);
  if (w.ground(s.at, &gz, &lv))
    s.at.z = gz;
  s.dx = r.dx, s.dy = r.dy;
  const Why y = stands(w, s.at, r.dx, r.dy, z, 0.7f);
  if (y != kFine)
    return y;
  if (s.kind != Kind::Kerb && e.seen)
    for (float f : {-z.half, 0.f, z.half})
      for (float q : {-z.wide, z.wide})
      {
        P c = side(r, right + q, f);
        c.z = s.at.z;
        if (w.lane(c) == 1)
          return kMouth;
      }
  s.edge = e;
  s.road = r;
  s.grade = grade(s.kind, r);
  *out = s;
  return kFine;
}

// ---- The way in ----
// Along the lane, over at an angle, straight again, and past the place by TAIL m (so that the driver steers through it).
constexpr float kTail = 4.f;
inline bool wayIn(const Slot& s, const P& from, float fx, float fy, std::vector<P>* out)
{
  const float ox = from.x - s.at.x, oy = from.y - s.at.y;
  const float d = -(ox * s.dx + oy * s.dy), side_ = ox * s.dy - oy * s.dx; // before it; right of it
  if (d < 5.f || std::fabs(side_) > 11.f || fx * s.dx + fy * s.dy < 0.6f || d < 2.4f * std::fabs(side_) + 3.5f)
    return false;
  const float tail = std::min(6.f, d * 0.3f), over = std::min(d - tail, std::max(8.f, std::fabs(side_) * 4.5f));
  if (!out)
    return true;
  out->clear();
  const int n = std::max(3, int((d + kTail) / 2.f));
  for (int i = 0; i <= n; ++i)
  {
    const float at = (d + kTail) * float(i) / float(n), left = d - at; // LEFT to the place
    float t = (left - tail) / std::max(1.f, over);
    t = std::max(0.f, std::min(1.f, t));
    const float q = side_ * t * t * (3.f - 2.f * t);
    const float up = std::max(0.f, std::min(1.f, at / d));
    out->push_back({s.at.x - s.dx * left + s.dy * q, s.at.y - s.dy * left - s.dx * q, from.z + (s.at.z - from.z) * up});
  }
  return true;
}
// Whether a car gets through there: nothing standing on it, nothing solid across it.
inline bool open(World& w, const std::vector<P>& way, const Size& z)
{
  for (size_t i = 1; i + 1 < way.size(); ++i)
  {
    const P &a = way[i - 1], &b = way[i + 1];
    const float l = std::max(0.1f, std::hypot(b.x - a.x, b.y - a.y));
    roomrules::Box q;
    q.x = way[i].x, q.y = way[i].y, q.z = way[i].z, q.heading = headingOf((b.x - a.x) / l, (b.y - a.y) / l);
    q.half = z.half, q.wide = z.wide;
    if (w.room(q) < 0.18f)
      return false;
    if (i % 2 && w.hit({a.x, a.y, a.z + 0.6f}, {b.x, b.y, b.z + 0.6f}) >= 0.f)
      return false;
  }
  return true;
}

// ---- Where a car stands ----
struct Stand
{
  bool road = false;   // there's a road here at all
  bool lot = false, junction = false, tunnel = false;
  float clear = 9.f;   // the whole car this far past the lane's edge; below 0: that much of it is in the lane
  float kerb = 9.f;    // and this far from what ends the ground on its right
  float angle = 0.f;   // degrees to the road
  int grade = 0;
  Edge edge;
  Road r;
};
inline Stand judge(World& w, const P& at, float fx, float fy, const Size& z)
{
  Stand s;
  safespot::Node n;
  if (!w.node(at.x, at.y, at.z, &n))
    return s;
  const float a = n.h * 0.0174533f;
  float dx = -std::sin(a), dy = std::cos(a);
  if (dx * fx + dy * fy < 0.f)
    dx = -dx, dy = -dy;
  Road r;
  r.x = n.x, r.y = n.y, r.z = n.z, r.dx = dx, r.dy = dy;
  if (std::fabs(dx * fx + dy * fy) > 0.7f)
    w.lanes(at.x, at.y, at.z, dx, dy, &r); // (its line there, too)
  // Beside them on that line.
  const float back = (at.x - r.x) * r.dx + (at.y - r.y) * r.dy;
  r.x += r.dx * back, r.y += r.dy * back, r.z = at.z;
  r.mph = n.mph, r.flags = n.flags, r.density = n.density;
  s.r = r;
  const float right = (at.x - r.x) * r.dy - (at.y - r.y) * r.dx;
  if (std::fabs(back) > 60.f || std::fabs(right) > r.most() + 9.f)
    return s; // nowhere near a road
  s.road = true;
  s.lot = safespot::lot(n);
  s.tunnel = (n.flags & safespot::kTunnel) != 0;
  s.junction = (n.flags & safespot::kJunction) != 0 && std::hypot(n.x - at.x, n.y - at.y) < 13.f;
  const float turn = std::fabs(fx * r.dy - fy * r.dx), with = std::fabs(fx * r.dx + fy * r.dy);
  s.angle = std::asin(std::min(1.f, turn)) * 57.29578f;
  const float reach = z.wide * with + z.half * turn; // half of what it takes up across the road
  float gz = r.z, lv = 1.f;
  if (w.ground({r.x, r.y, r.z}, &gz, &lv))
    r.z = gz;
  s.edge = edgeAt(w, r, 0.f);
  s.clear = right - reach - s.edge.lane;
  if (r.other <= 0) // a one-way road has a left side as well
    s.clear = std::max(s.clear, -right - reach - s.edge.lane);
  s.kerb = std::max(0.f, s.edge.limit - right - reach);
  if (s.lot)
    s.grade = 0;
  else if (s.tunnel || s.junction)
    s.grade = 6;
  else if (s.clear >= -0.15f)
    s.grade = highway(r) ? 3 : safespot::quiet(n) ? 1 : 2;
  else if (s.kerb < 1.f)
    s.grade = safespot::quiet(n) && !fast(r) ? 1 : fast(r) ? 5 : 4;
  else
    s.grade = 6;
  return s;
}
// What's wrong with it, for the person playing; "" nothing worth a word.
inline const char* wrong(const Stand& s)
{
  if (!s.road || s.lot)
    return "";
  if (s.tunnel)
    return "in a tunnel";
  if (s.junction)
    return "at a junction";
  if (s.clear < -0.4f && s.kerb >= 1.f)
    return "in the driving lane";
  if (s.clear >= 0.3f)
    return ""; // clear of the lanes: as it should be
  if (highway(s.r))
    return "on a highway";
  if (s.clear < -0.4f && fast(s.r))
    return "partly in the lane of a fast road";
  if (s.r.mph >= 44.f && s.r.density >= 5)
    return "on a fast, busy road";
  return "";
}
// Whether they should move over again: it was meant to be better than this.
inline bool again(const Stand& s, const Slot& meant)
{
  if (!s.road || s.lot || meant.kind == Kind::Lot)
    return false;
  if (s.junction && !meant.nearJunction)
    return true;
  if (meant.kind == Kind::Kerb || meant.clear < 0.f)
    return s.kerb > 1.1f && s.clear < meant.clear - 0.8f;
  return s.clear < -0.15f;
}

// ---- Looking along the road ----
struct Ask
{
  P from;
  float fx = 0.f, fy = 1.f, speed = 0.f;
  Size size;
  bool strict = false;
  bool hurry = false;               // near counts for more than good: they've been held up, or there was nothing better
  float first = 0.f, limit = 260.f; // from and up to how far on
  int grade = 9;                    // strict: what it has to better,
  float clear = -9.f;               // or the same with this much more room
};
struct Search
{
  Ask ask;
  bool on = false, done = false, found = false;
  Slot best;
  int looked = 0, whys[kWhys] = {};
  float lane = 0.f; // how far right of the road's line they drive

  void begin(const Ask& a)
  {
    *this = Search{};
    ask = a;
    on = true;
  }

  // Goes on looking while the world has time. TRUE once done.
  bool step(World& w)
  {
    if (!on || done)
      return done;
    do
    {
      if (road_.empty())
      {
        if (!start(w))
          return finish();
        continue;
      }
      if (reach() < at_ + 30.f && !ended_ && reach() < ask.limit + 30.f)
      {
        extend(w);
        continue;
      }
      if (side_ < road_.size() && road_[side_].along < at_ + 1.f)
      {
        turnOffs(w, road_[side_]);
        ++side_;
        continue;
      }
      const float least = (ask.strict ? -45.f : 0.f) + at_ * perMetre();
      if (at_ > ask.limit || at_ > reach() - (ended_ ? 6.f : 0.f) || (found && best.cost <= least))
        return finish();
      place(w);
      at_ += 7.f;
    } while (w.more());
    return false;
  }

private:
  // What a metre further on costs. Pulling over is a matter of seconds: a place off the lanes is worth about fifty metres
  // more than the kerb beside them. (It was 0.55: they drove up to 125 m for it, 20 s and more.) Sent on to somewhere
  // better, they may take their time.
  float perMetre() const { return ask.strict ? 0.55f : ask.hurry ? 3.f : 1.5f; }
  struct Stop
  {
    safespot::Node node;
    float along = 0.f;
    float dx = 0.f, dy = 1.f; // from here to the next
  };
  std::vector<Stop> road_;
  bool ended_ = false;
  float at_ = 0.f;
  size_t side_ = 1;
  size_t lanesFor_ = size_t(-1);
  Road lanes_;
  std::vector<P> tried_; // turn-offs looked at

  float reach() const { return road_.empty() ? 0.f : road_.back().along; }
  bool finish()
  {
    done = true;
    return true;
  }
  void why(Why y) { ++looked, ++whys[y]; }
  void add(const safespot::Spot& s)
  {
    Stop& b = road_.back();
    const float dx = s.node.x - b.node.x, dy = s.node.y - b.node.y, l = std::hypot(dx, dy);
    if (l < 1.f)
      return;
    b.dx = dx / l, b.dy = dy / l;
    Stop n;
    n.node = s.node;
    n.along = b.along + l;
    n.dx = s.dirX, n.dy = s.dirY;
    road_.push_back(n);
  }
  bool start(World& w)
  {
    auto nearest = [&](float x, float y, float z, safespot::Node* n) { return w.node(x, y, z, n); };
    const auto r = safespot::follow(ask.from.x, ask.from.y, ask.from.z, headingOf(ask.fx, ask.fy), 60.f, nearest);
    if (r.empty())
      return false;
    // Its line, drawn back to where they are now.
    const safespot::Spot& a = r.front();
    float dx = a.dirX, dy = a.dirY;
    if (r.size() > 1)
    {
      const float ex = r[1].node.x - a.node.x, ey = r[1].node.y - a.node.y, l = std::hypot(ex, ey);
      if (l > 4.f && (ex * dx + ey * dy) / l > 0.9f)
        dx = ex / l, dy = ey / l;
    }
    const float ox = a.node.x - ask.from.x, oy = a.node.y - ask.from.y, fwd = ox * dx + oy * dy;
    Stop s;
    s.node = a.node;
    s.node.flags &= ~safespot::kJunction;
    s.node.x = a.node.x - dx * fwd, s.node.y = a.node.y - dy * fwd, s.node.z = ask.from.z;
    s.dx = dx, s.dy = dy;
    lane = -(ox * dy - oy * dx);
    road_.push_back(s);
    for (const auto& q : r)
      add(q);
    at_ = std::max(ask.first, ask.speed * ask.speed / 5.f + 6.f);
    return road_.size() > 1;
  }
  void extend(World& w)
  {
    auto nearest = [&](float x, float y, float z, safespot::Node* n) { return w.node(x, y, z, n); };
    const Stop b = road_.back();
    const auto r = safespot::follow(b.node.x, b.node.y, b.node.z, headingOf(b.dx, b.dy), 45.f, nearest);
    const size_t n = road_.size();
    for (const auto& q : r)
      add(q);
    ended_ = road_.size() == n;
  }
  // The road ALONG metres on; how much it bends there and how long it has run straight; how far the next junction is.
  bool roadAt(World& w, float along, Road* out, float* bend, float* straight, float* cross)
  {
    size_t i = 0;
    while (i + 1 < road_.size() && road_[i + 1].along <= along)
      ++i;
    if (i + 1 >= road_.size())
      return false;
    const Stop &a = road_[i], &b = road_[i + 1];
    const float t = (along - a.along) / std::max(0.1f, b.along - a.along);
    if (lanesFor_ != i)
    {
      lanesFor_ = i;
      lanes_ = Road{};
      if (!w.lanes((a.node.x + b.node.x) * 0.5f, (a.node.y + b.node.y) * 0.5f, (a.node.z + b.node.z) * 0.5f, a.dx, a.dy, &lanes_))
        lanes_ = Road{};
    }
    *out = lanes_;
    const safespot::Node& n = t < 0.5f ? a.node : b.node;
    out->x = a.node.x + (b.node.x - a.node.x) * t, out->y = a.node.y + (b.node.y - a.node.y) * t;
    out->z = a.node.z + (b.node.z - a.node.z) * t;
    out->dx = a.dx, out->dy = a.dy, out->mph = n.mph, out->density = n.density;
    out->flags = (a.node.flags | b.node.flags) & ~safespot::kJunction;
    *bend = 0.f, *cross = 1e9f, *straight = along;
    float turned = 0.f;
    for (size_t k = i + 1; k-- > 1;)
    {
      turned += safespot::turn(headingOf(road_[k].dx, road_[k].dy), headingOf(road_[k - 1].dx, road_[k - 1].dy));
      if (turned > 9.f)
      {
        *straight = along - road_[k].along;
        break;
      }
    }
    for (size_t k = 1; k < road_.size(); ++k)
    {
      const float off = std::fabs(road_[k].along - along);
      if (road_[k].node.flags & safespot::kJunction)
        *cross = std::min(*cross, off);
      if (off < 18.f && k + 1 < road_.size())
        *bend += safespot::turn(headingOf(road_[k].dx, road_[k].dy), headingOf(road_[k - 1].dx, road_[k - 1].dy));
    }
    return true;
  }
  void take(World& w, Slot s, float extra)
  {
    if (ask.strict && !(s.grade < ask.grade || (s.grade == ask.grade && s.clear > ask.clear + 0.5f)))
      return why(kNoBetter);
    s.cost = extra + s.along * perMetre();
    switch (s.kind)
    {
    case Kind::Lot: s.cost += ask.strict ? -45.f : 80.f; break;
    case Kind::Side: s.cost += (ask.strict ? -20.f : 80.f) + std::max(0.f, -s.clear) * 12.f; break;
    case Kind::Clear: s.cost += ask.strict ? 25.f : 0.f; break;
    case Kind::Shoulder: s.cost += ask.strict ? 160.f : 0.f; break;
    default:
      if (ask.strict)
        s.cost += (fast(s.road) ? 260.f : 75.f) + std::max(0.f, -s.clear) * 20.f + 120.f;
      else if (ask.hurry)
        s.cost += (fast(s.road) ? 60.f : 10.f) + std::max(0.f, -s.clear) * 6.f;
      else
        s.cost += (fast(s.road) ? 260.f : 40.f) + std::max(0.f, -s.clear) * 12.f;
    }
    s.cost += (s.nearJunction ? 35.f : 0.f) + (s.bridge ? 160.f : 0.f);
    if (found && s.cost >= best.cost)
      return why(kFine);
    // Looked at the way it will be once they stand there. (The two didn't always agree, at a bend or where two roads run
    // side by side: they drove there, were found to be in the lane, and drove on to the next one.)
    if (again(judge(w, s.at, s.dx, s.dy, ask.size), s))
    {
      if (!ask.hurry)
        return why(kOddRoad);
      s.cost += 40.f;
      if (found && s.cost >= best.cost)
        return why(kOddRoad);
    }
    why(kFine);
    found = true, best = s;
  }
  void place(World& w)
  {
    Road r;
    float bend = 0.f, straight = 0.f, cross = 0.f;
    if (!roadAt(w, at_, &r, &bend, &straight, &cross))
      return;
    if (cross < (ask.hurry ? 6.f : 11.f) + ask.size.half)
      return why(kJunctionNear);
    if (bend > (ask.hurry ? 30.f : 17.f))
      return why(kBend);
    Slot s;
    const Why y = slotAt(w, r, ask.size, ask.strict, &s);
    if (y != kFine)
      return why(y);
    s.along = at_, s.straight = straight;
    s.laneX = lane - ((s.at.x - r.x) * r.dy - (s.at.y - r.y) * r.dx);
    s.nearJunction = cross < 28.f;
    s.bridge = w.bridge({r.x, r.y, r.z});
    // From their lane into it: is there a way, and is it free?
    const float over = std::fabs(s.laneX), run = std::min(at_, std::max(16.f, over * 4.5f + 7.f));
    const P from{s.at.x - s.dx * run + s.dy * s.laneX, s.at.y - s.dy * run - s.dx * s.laneX, r.z};
    std::vector<P> way;
    if (!wayIn(s, from, s.dx, s.dy, &way) || !open(w, way, ask.size))
      return why(kNoWayIn);
    take(w, s, bend > 9.f ? 25.f : 0.f);
  }
  // Quiet streets and lots off this road at S.
  void turnOffs(World& w, const Stop& s)
  {
    if (s.along < std::max(ask.first, ask.speed * ask.speed / 4.f + 20.f) || s.along > ask.limit)
      return;
    const float rx = s.dy, ry = -s.dx;
    for (int sd : {1, -1})
    {
      if (sd < 0 && !ask.strict)
        break; // (across the oncoming traffic: only when they're asked to go somewhere better)
      for (float off : {24.f, 36.f, 50.f})
      {
        safespot::Node n;
        if (!w.node(s.node.x + rx * off * float(sd), s.node.y + ry * off * float(sd), s.node.z, &n))
          continue;
        const float ox = n.x - s.node.x, oy = n.y - s.node.y;
        const float out = (ox * rx + oy * ry) * float(sd), fwd = ox * s.dx + oy * s.dy;
        if (out < 15.f || out > 62.f || std::fabs(fwd) > 20.f || std::fabs(n.z - s.node.z) > 3.5f || !safespot::quiet(n))
          continue;
        if (std::any_of(tried_.begin(), tried_.end(), [&](const P& p) { return std::hypot(p.x - n.x, p.y - n.y) < 3.f; }))
          continue;
        tried_.push_back({n.x, n.y, n.z});
        const float t = safespot::turn(n.h, headingOf(s.dx, s.dy));
        const bool alongside = t < 25.f || t > 155.f, lot = safespot::lot(n);
        if (alongside && !lot)
          continue; // the road's other half, or one like it beside it
        // Which way they drive in there: away from this road.
        const float a = n.h * 0.0174533f;
        float hx = -std::sin(a), hy = std::cos(a);
        if (alongside ? hx * s.dx + hy * s.dy < 0.f : (hx * rx + hy * ry) * float(sd) < 0.f)
          hx = -hx, hy = -hy;
        inside(w, s, n, hx, hy, sd, out, lot);
      }
    }
  }
  void inside(World& w, const Stop& s, const safespot::Node& n, float hx, float hy, int sd, float out, bool lot)
  {
    const float extra = sd < 0 ? 70.f : 0.f;
    auto give = [&](Slot q, float in, const Road& r) {
      q.along = s.along + out + in;
      q.straight = in + (lot ? 6.f : 10.f);
      q.turn = sd;
      q.kind = lot ? Kind::Lot : Kind::Side;
      q.grade = grade(q.kind, r);
      q.laneX = -((q.at.x - r.x) * r.dy - (q.at.y - r.y) * r.dx) + (lot ? 0.f : std::min(1.8f, q.edge.lane * 0.5f));
      take(w, q, extra);
    };
    for (float in : {0.f, 8.f, 16.f, 24.f})
    {
      Road r;
      if (!lot && !w.lanes(n.x + hx * in, n.y + hy * in, n.z, hx, hy, &r))
        r = Road{};
      safespot::Node m = n;
      if (in > 0.f)
      {
        // On along it, as long as it goes on that way.
        if (!w.node(n.x + hx * in, n.y + hy * in, n.z, &m) || std::fabs((m.x - n.x) * hy - (m.y - n.y) * hx) > 2.5f ||
            (m.flags & safespot::kJunction) || (lot && !safespot::lot(m)))
          break;
      }
      r.x = n.x + hx * in, r.y = n.y + hy * in, r.z = in > 0.f ? m.z : n.z, r.dx = hx, r.dy = hy;
      r.mph = n.mph, r.density = n.density, r.flags = n.flags;
      Slot q;
      if (!lot)
      {
        const Why y = slotAt(w, r, ask.size, false, &q);
        if (y != kFine)
        {
          why(y);
          continue;
        }
        return give(q, in, r);
      }
      // A lot has no lanes to stay out of: a little to the right of its middle, so that others get past.
      for (float right : {2.4f, 1.6f, 0.8f})
      {
        q = Slot{};
        q.at = side(r, right);
        float gz = 0.f, lv = 1.f;
        if (w.ground(q.at, &gz, &lv))
          q.at.z = gz;
        q.dx = hx, q.dy = hy, q.clear = 3.f, q.road = r;
        const Why y = stands(w, q.at, hx, hy, ask.size, 0.7f);
        if (y == kFine)
          return give(q, in, r);
        why(y);
      }
    }
  }
};

} // namespace pullrules
