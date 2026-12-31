#pragma once

// Driving a recorded road: where to steer and how fast, worked out from the road and what is on it. Nothing of the
// game in here (approach.cpp asks the game and gives the driver the order), so it can be tried without the game.
//
// The game's own route driving left units standing in the road, setting off and stopping again. A driver steered at a
// point about a second ahead, told again a few times a second, just drives (VISE's notes; the last stretch in behind
// your car always worked that way). The road to steer along is the one you drove to where your car stands.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pathdrive
{
struct Point
{
  float x, y, z;
};
// Something on the road: another vehicle (HALF its length) or someone on foot.
struct Body
{
  float x, y, z;
  float fx, fy; // the way it faces
  float speed;
  float half;
  bool person;
  bool ours; // LPDFR's or yours: never passed, only followed
};
struct Car
{
  float x, y, z;
  float fx, fy;
  float speed;
};
struct Want
{
  float top = 17.f;     // m/s
  float gap = 12.f;     // how far short of the end it stops (middle to middle)
  float grip = 4.5f;    // sideways m/s2 it takes a bend with
  bool pass = false;    // overtakes traffic (Code 3); else only what has stood in front of it for a while
  float lead = 6.f;     // the least it looks ahead (shorter: closer round corners)
  float swing = 0.f;    // m of room it wants in front to pull out round something that stands; closer, it waits behind it
};
struct State
{
  bool on = false;
  uint64_t id = 0;     // the road point it is at
  float shift = 0.f;   // how far beside the road's line it drives (right > 0), to pass something
  float waited = 0.f;  // seconds it has stood behind something
  bool passing = false; // on its way round something: carried through, not thought over again half way out
};
struct Order
{
  bool on = false; // FALSE: not on this road
  float x = 0, y = 0, z = 0;
  float speed = 0.f;
  float left = 0.f;           // metres to where it stops
  const char* why = "";       // what sets its speed
  bool behindOurs = false;    // standing behind one of LPDFR's cars (the end of the line)
};

inline float hyp(float x, float y) { return std::sqrt(x * x + y * y); }

// BASE: the id of road[0] (points are dropped from the front as the road grows). EX, EY: its end (the car it goes to).
inline Order plan(State& s, const std::vector<Point>& road, uint64_t base, float ex, float ey, float ez, const Car& c,
                  const std::vector<Body>& bodies, const Want& w, float dt)
{
  constexpr float kJoin = 14.f, kOff = 28.f, kBrake = 3.f, kSide = 2.15f, kPass = 3.5f;
  Order o;
  const int n = int(road.size());
  if (n < 3)
  {
    s.on = false;
    return o;
  }
  auto off = [&](int i) { return hyp(road[size_t(i)].x - c.x, road[size_t(i)].y - c.y); };
  auto tangent = [&](int i, float* tx, float* ty) {
    const Point &a = road[size_t(std::max(0, i - 1))], &b = road[size_t(std::min(n - 1, i + 1))];
    const float l = std::max(0.01f, hyp(b.x - a.x, b.y - a.y));
    *tx = (b.x - a.x) / l, *ty = (b.y - a.y) / l;
  };
  // Where on the road it is: the nearest point, near where it was (a road may come past itself).
  int at = -1;
  if (s.on && s.id >= base && s.id < base + uint64_t(n))
  {
    const int from = int(s.id - base);
    float best = kOff;
    for (int i = std::max(0, from - 2); i < n && i <= from + 10; ++i)
      if (off(i) < best)
        best = off(i), at = i;
  }
  else
  {
    float best = kJoin;
    for (int i = 0; i < n; ++i) // (of two as near, the later)
    {
      if (off(i) > best || std::fabs(road[size_t(i)].z - c.z) > 5.f)
        continue;
      float tx, ty;
      tangent(i, &tx, &ty);
      if (tx * c.fx + ty * c.fy < 0.5f)
        continue; // facing another way
      best = off(i) + (at < 0 ? 0.f : 0.5f), at = i;
      best = std::min(best, kJoin);
    }
    if (at >= 0)
      s.shift = 0.f, s.waited = 0.f, s.passing = false;
  }
  s.on = at >= 0;
  if (!s.on)
    return o;
  s.id = base + uint64_t(at);

  // The road from a little behind it to the end, with the distance along it (0: where the car is).
  struct Node
  {
    float x, y, z, along;
  };
  std::vector<Node> r;
  r.reserve(size_t(n) + 1);
  for (int i = std::max(0, at - 4); i < n; ++i)
  {
    const Point& p = road[size_t(i)];
    if (!r.empty() && hyp(p.x - r.back().x, p.y - r.back().y) < 0.5f)
      continue;
    r.push_back({p.x, p.y, p.z, 0.f});
  }
  if (hyp(ex - r.back().x, ey - r.back().y) > 1.f)
    r.push_back({ex, ey, ez, 0.f});
  if (r.size() < 2)
  {
    s.on = false;
    return o;
  }
  for (size_t i = 1; i < r.size(); ++i)
    r[i].along = r[i - 1].along + hyp(r[i].x - r[i - 1].x, r[i].y - r[i - 1].y);
  // P seen from the road: how far along, how far to its right, from node FROM on and up to distance FAR.
  auto locate = [&](float px, float py, float farAlong, float* along, float* right, float* tx, float* ty) {
    float best = 1e9f;
    for (size_t i = 1; i < r.size() && r[i - 1].along < farAlong; ++i)
    {
      const Node &a = r[i - 1], &b = r[i];
      const float len = b.along - a.along, ux = (b.x - a.x) / len, uy = (b.y - a.y) / len;
      float t = (px - a.x) * ux + (py - a.y) * uy;
      const float t0 = i == 1 ? t : 0.f; // before the first node: along its line
      t = std::max(std::min(t, len), std::min(0.f, t0));
      const float qx = a.x + ux * t, qy = a.y + uy * t, d = hyp(px - qx, py - qy);
      if (d < best)
      {
        best = d;
        *along = a.along + t;
        *right = (px - qx) * uy - (py - qy) * ux;
        *tx = ux, *ty = uy;
        if (std::fabs(*right) < d) // past a corner or an end: its distance counts
          *right = *right < 0.f ? -d : d;
      }
    }
    return best;
  };
  float zero = 0.f, side = 0.f, hx = 0.f, hy = 1.f;
  locate(c.x, c.y, r[std::min(r.size() - 1, size_t(8))].along + 0.1f, &zero, &side, &hx, &hy);
  for (Node& p : r)
    p.along -= zero;
  const float total = r.back().along;

  float v = w.top;
  o.why = "its own speed";
  auto limit = [&](float speed, const char* why) {
    if (speed < v)
      v = std::max(0.f, speed), o.why = why;
  };
  // Bends.
  for (size_t i = 1; i + 1 < r.size() && r[i].along < 170.f; ++i)
  {
    if (r[i].along < -3.f)
      continue;
    const Node &a = r[i >= 2 ? i - 2 : i - 1], &b = r[i], &d = r[std::min(r.size() - 1, i + 2)];
    const float ax = b.x - a.x, ay = b.y - a.y, bx = d.x - b.x, by = d.y - b.y;
    const float ang = std::fabs(std::atan2(ax * by - ay * bx, ax * bx + ay * by));
    const float ds = std::max(1.f, (d.along - a.along) * 0.5f), before = std::max(0.f, b.along - 2.f);
    if (ang > 0.02f)
    {
      const float bend = std::max(4.f, std::sqrt(w.grip * ds / ang));
      limit(std::sqrt(bend * bend + 2.f * kBrake * before), "a bend");
    }
  }
  // Where it stops.
  o.left = total - w.gap;
  limit(o.left > 0.4f ? std::max(1.2f, std::sqrt(2.f * 2.f * o.left)) : 0.f, "its place");

  // What is on the road.
  struct Seen
  {
    float along, right, speed, half;
    bool person, ours;
  };
  std::vector<Seen> seen;
  const float farOff = std::min(total + 12.f, 30.f + c.speed * c.speed / 4.f + c.speed * 2.f);
  for (const Body& b : bodies)
  {
    if (std::fabs(b.z - c.z) > 7.f || hyp(b.x - c.x, b.y - c.y) > farOff + 45.f)
      continue;
    float along = 0.f, right = 0.f, tx = 0.f, ty = 1.f;
    locate(b.x, b.y, farOff + 45.f, &along, &right, &tx, &ty);
    const float with = b.fx * tx + b.fy * ty;
    if (!b.person && b.speed > 2.f && std::fabs(with) < 0.8f && std::fabs(right) > kSide && along > 4.f)
    {
      // Crossing: would it be where this car is, when it gets there?
      const float toward = (b.fx * ty - b.fy * tx) * b.speed * (right > 0.f ? -1.f : 1.f); // m/s towards the road
      if (toward > 1.f)
      {
        const float t = std::fabs(right) / toward, meet = along + with * b.speed * t;
        if (t < 5.f && meet > 3.f && std::fabs(meet - std::max(c.speed, 4.f) * t) < 9.f)
          limit(std::sqrt(2.f * kBrake * std::max(0.f, meet - 9.f)), "a car crossing");
      }
    }
    seen.push_back({along, right, b.person ? 0.f : with * b.speed, b.half, b.person, b.ours});
  }
  float shift = 0.f;
  bool stands = false, passing = false;
  const bool tight = w.swing > 0.f && !s.passing && std::any_of(seen.begin(), seen.end(), [&](const Seen& b) {
    return !b.person && b.speed < 1.f && std::fabs(b.right) <= kSide && b.along > 2.f && b.along - b.half - 2.6f < w.swing;
  });
  for (const Seen& b : seen)
  {
    if (b.along > farOff)
      continue;
    if (b.person)
    {
      if (std::fabs(b.right - s.shift) < 1.7f && b.along > 0.5f)
        limit(std::sqrt(2.f * kBrake * std::max(0.f, b.along - 5.f)), "someone on foot");
      continue;
    }
    const float touch = b.half + 2.6f; // middle to middle, bumper to bumper
    // Still out beside the road's line after passing something, and this stands there: slowly, until back in line.
    if (std::fabs(b.right) > kSide && std::fabs(side) > 0.8f && std::fabs(s.shift) < std::fabs(side) + 0.3f &&
        std::fabs(b.right - side) < 2.3f && b.along > 2.f && b.along < touch + 6.f + std::fabs(side) / 0.3f)
    {
      limit(b.along - touch > std::fabs(side) / 0.3f + 2.f ? 7.f : 3.f, "getting back in line");
      continue;
    }
    if (b.along < -(touch + 2.f) || std::fabs(b.right) > kSide)
      continue;
    const bool beside = b.along < touch; // (alongside it already: passing)
    if (beside && std::fabs(s.shift) < 1.5f && b.along < 2.f)
      continue; // behind it, or overlapping: not in front
    if (b.speed > v && !beside)
      continue; // going away
    // Behind one of ours it closes up; behind traffic it leaves room to pull out round it.
    const float room = std::max(0.f, b.along - touch - (b.ours ? 3.f : 12.f));
    const float behind = std::sqrt(std::max(0.f, b.speed) * std::max(0.f, b.speed) + 2.f * 2.5f * room);
    const bool may = !b.ours && b.along < total - w.gap - 4.f && (w.pass || s.waited > 3.f || s.passing) && b.speed < 14.f && !tight;
    float to = 0.f;
    if (may)
      for (float cand : {s.shift > 0.5f ? kPass : -kPass, s.shift > 0.5f ? -kPass : kPass})
      {
        bool open = true;
        for (const Seen& q : seen)
        {
          if (q.person ? (std::fabs(q.right - cand) < 1.7f && q.along > 0.f && q.along < b.along + 14.f)
                       : (std::fabs(q.right - cand) < 2.f && q.along > -(q.half + 3.f) &&
                          q.along < b.along + touch + 8.f + (q.speed < -1.f ? (-q.speed + c.speed) * 3.f : 0.f)))
          {
            open = false;
            break;
          }
        }
        if (open)
        {
          to = cand;
          break;
        }
      }
    if (to != 0.f)
    {
      passing = true;
      if (shift == 0.f)
        shift = to;
      const float by = std::max(0.f, b.speed) + (w.pass ? 11.f : 6.f);
      const bool clear = std::fabs(side - to) < 1.2f;
      // Out from behind it first: no faster than it gets beside the lane before it's there.
      // (By where it is, not by where it is steered to: the car comes after.)
      const float need = std::fabs(side - to) / 0.4f + 5.f, have = b.along - touch;
      limit(clear || beside ? by : have > need + 4.f ? std::sqrt(by * by + 2.f * kBrake * (have - need)) : 3.f, "passing");
    }
    else
    {
      if (beside)
        shift = s.shift, passing = s.passing; // no way back in yet
      else
        limit(room <= 0.f ? std::max(0.f, b.speed - 2.f) : behind, b.ours ? "one of ours in front" : "traffic");
      if (!beside && b.speed < 1.f && b.along < touch + 18.f)
        stands = true, o.behindOurs = o.behindOurs || (b.ours && room < 1.5f);
    }
  }
  s.waited = stands && c.speed < 2.f ? s.waited + dt : 0.f;
  s.passing = passing;
  o.behindOurs = o.behindOurs && c.speed < 1.f;
  const float turn = (c.speed < 0.5f ? 0.6f : std::max(1.8f, std::min(3.2f, c.speed * 0.45f))) * dt;
  s.shift += std::max(-turn, std::min(turn, shift - s.shift));

  // The point to steer at.
  // (Never much past its place: should nobody tell the driver anything for a second, they stop there by themselves.)
  const float lead = std::min(std::max(2.5f, o.left + 3.f), std::max(w.lead, std::min(34.f, c.speed * 0.95f)));
  float tx = 0.f, ty = 1.f;
  o.x = r.back().x, o.y = r.back().y, o.z = r.back().z;
  for (size_t i = 1; i < r.size(); ++i)
  {
    const Node &a = r[i - 1], &b = r[i];
    const float len = b.along - a.along;
    tx = (b.x - a.x) / len, ty = (b.y - a.y) / len;
    if (b.along < lead)
      continue;
    const float f = std::max(0.f, std::min(1.f, (lead - a.along) / len));
    o.x = a.x + (b.x - a.x) * f, o.y = a.y + (b.y - a.y) * f, o.z = a.z + (b.z - a.z) * f;
    break;
  }
  o.x += ty * s.shift, o.y -= tx * s.shift;
  o.speed = v < 0.5f ? 0.f : v;
  o.on = true;
  return o;
}

// The place GAP m behind a car that was driven along TRAIL to where it stands, and the road there (it ends at the car).
struct Place
{
  float x, y, z;
  float hx, hy; // the way a car in it faces
};

// On the car's own line (it has pulled over, whoever comes up behind it pulls over as well), unless the road came
// round a corner or a bend there: then on the road as it was driven, not in the building beside it. FALSE: it didn't
// come from behind (it turned round where it stands), or there is no road to speak of.
inline bool route(const std::vector<Point>& trail, const Car& a, float gap, std::vector<Point>* road, Place* place)
{
  const size_t n = trail.size();
  if (n < 6)
    return false;
  auto ahead = [&](const Point& p) { return (p.x - a.x) * a.fx + (p.y - a.y) * a.fy; };
  auto right = [&](const Point& p) { return (p.x - a.x) * a.fy - (p.y - a.y) * a.fx; };
  // The road as driven, GAP back from the car.
  float back = 0.f, px = a.x, py = a.y, pz = a.z;
  bool found = false;
  Place on{};
  for (size_t i = n; i-- > 0 && !found;)
  {
    const Point& p = trail[i];
    const float step = hyp(p.x - px, p.y - py);
    if (step < 0.3f)
      continue;
    if (back + step >= gap)
    {
      const float f = (gap - back) / step;
      on = {px + (p.x - px) * f, py + (p.y - py) * f, pz + (p.z - pz) * f, (px - p.x) / step, (py - p.y) / step};
      found = true;
    }
    back += step;
    px = p.x, py = p.y, pz = p.z;
  }
  if (!found || on.hx * a.fx + on.hy * a.fy < -0.2f)
    return false;
  road->clear();
  const Point there{on.x, on.y, on.z};
  if (std::fabs(right(there)) < 4.5f && ahead(there) < -gap * 0.8f && on.hx * a.fx + on.hy * a.fy > 0.8f)
    for (float before : {14.f, 8.f})
    {
      size_t i = n;
      float gone = 0.f;
      while (i > 1 && ahead(trail[i - 1]) >= -(gap + before) && gone < gap + 60.f)
        --i, gone += hyp(trail[i].x - trail[i - 1].x, trail[i].y - trail[i - 1].y);
      if (i < 3 || gone >= gap + 60.f)
        continue;
      const Point &p = trail[i - 1], &q = trail[i - 2];
      const float l = std::max(0.01f, hyp(p.x - q.x, p.y - q.y));
      if (std::fabs(right(p)) > 6.f || ((p.x - q.x) * a.fx + (p.y - q.y) * a.fy) / l < 0.8f)
        continue;
      road->assign(trail.begin(), trail.begin() + long(i));
      *place = {a.x - a.fx * gap, a.y - a.fy * gap, on.z, a.fx, a.fy};
      road->push_back({place->x - a.fx * 2.f, place->y - a.fy * 2.f, on.z});
      road->push_back({place->x, place->y, on.z});
      return true;
    }
  *road = trail;
  *place = on;
  return true;
}
} // namespace pathdrive
