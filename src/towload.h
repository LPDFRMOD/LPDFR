// How a car gets onto the flatbed (tow.cpp; tested by itself: nothing of the game in here).
//
// Everything is in the truck's own frame: x to its right, y ahead, z up, from its middle; angles in degrees, a heading of 0
// faces the way the truck does, more is to the left. The car is two axles. The one that goes up first is pulled along a
// line (its tyres may scrub round, as on a winch), and the other rolls after it: a car never slides sideways. Standing beside
// the truck it is rolled back first. Then up the ramps: each axle is on the ground, on the ramp or on the deck, and the car's
// height and lean come from the two of them.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace towload
{
constexpr float kRad = 0.01745329f;
constexpr float kSteer = 38.f * kRad; // as far as the front wheels turn
constexpr float kScrub = 68.f * kRad; // as far as a winch pulls that end round
constexpr float kStep = 0.05f;        // the way is worked out this finely, m
constexpr float kPull = 0.45f;        // m/s2, the winch taking up speed and letting go
constexpr float kClimb = 0.70f;       // m/s up the ramps
constexpr float kDrive = 0.95f;       // m/s2 and m/s, the same with somebody driving it
constexpr float kDriveUp = 1.05f;
constexpr float kRound = 0.07f;       // m, how much a tyre rounds an edge off
constexpr float kLane = 1.0f;         // the ramps and the deck are this wide to each side

inline float wrap(float a) { return std::remainder(a, 360.f); }
inline float clampTo(float v, float most) { return std::max(-most, std::min(most, v)); }
inline float smooth(float s)
{
  s = std::max(0.f, std::min(1.f, s));
  return s * s * (3.f - 2.f * s);
}

struct P
{
  float x = 0, y = 0;
};
inline float length(P a, P b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct Car
{
  float axF = 1.35f, axR = -1.35f; // its axles, ahead of its middle
  float front = 2.3f, rear = -2.3f; // its ends
  float half = 0.95f;               // half its width
  float bottom = 0.5f;              // its middle above the ground it stands on
  float flip = 0.f;                 // 180: it lies on its roof, and goes up like that
  float wb() const { return axF - axR; }
};

struct Truck
{
  float deck = 0.28f, front = 0.15f, rear = -5.25f; // the deck
  float ground = -0.96f;                            // under its wheels
  float run = 3.2f;                                 // from its tail to the foot of the ramps
  float lip = 0.f;                                  // how thick the ramps are at the foot
  float foot() const { return rear - run; }
};

// The car anywhere: its middle, heading, nose up, and its right side down.
struct Pose
{
  float x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0;
};

inline P ahead(float yaw) { return {-std::sin(yaw * kRad), std::cos(yaw * kRad)}; }
inline P axle(const Pose& c, float at)
{
  const P f = ahead(c.yaw);
  return {c.x + f.x * at, c.y + f.y * at};
}

// Soft corners, as a wheel goes over them.
inline float softMin(float a, float b, float k)
{
  const float h = std::max(k - std::fabs(a - b), 0.f) / k;
  return std::min(a, b) - h * h * k * 0.25f;
}
inline float softMax(float a, float b, float k) { return -softMin(-a, -b, k); }

// The height a wheel stands at: the ground there, the ramp or the deck.
inline float under(const Truck& t, P at, float ground)
{
  if (std::fabs(at.x) > kLane || at.y < t.foot() - 0.3f)
    return ground;
  const float low = t.ground + t.lip, line = low + (t.deck - low) * (at.y - t.foot()) / t.run;
  const float up = softMin(line, t.deck, kRound);
  const float on = softMax(up, ground, kRound);
  return ground + (on - ground) * smooth((at.y - t.foot() + 0.3f) / 0.3f);
}

// The car with its leading axle at A, the other one towards B; GA and GB the ground under each. UP: it's on its way up, the
// ramps count. TILT off: always level.
inline Pose stand(const Car& c, const Truck& t, P a, P b, bool nose, float ga, float gb, float roll, bool tilt, bool up)
{
  const float d = std::max(0.01f, length(a, b)), dx = (a.x - b.x) / d, dy = (a.y - b.y) / d, wb = c.wb();
  const float za = up ? under(t, a, ga) : ga;
  float p = 0.f, zb = gb;
  for (int i = 0; i < 4; ++i)
  {
    b = {a.x - dx * wb * std::cos(p), a.y - dy * wb * std::cos(p)};
    zb = up ? under(t, b, gb) : gb;
    p = std::asin(clampTo((za - zb) / wb, 0.7f));
  }
  if (!tilt)
    p = 0.f, zb = (za + zb) * 0.5f;
  const float s = nose ? 1.f : -1.f, cp = std::cos(p), sp = std::sin(p);
  // From the axle that follows, along the car, to its middle; then up from the wheels.
  const float along = nose ? -c.axR : c.axF;
  Pose o;
  o.x = b.x + dx * (along * cp - c.bottom * sp);
  o.y = b.y + dy * (along * cp - c.bottom * sp);
  o.z = zb + along * sp + c.bottom * cp;
  o.yaw = std::atan2(-dx * s, dy * s) / kRad;
  o.pitch = s * p / kRad;
  o.roll = c.flip + (tilt ? roll : 0.f);
  return o;
}

// ---- The way there ----
struct Spot
{
  P a, b;       // the axle that goes up first, and the other one
  float s = 0;  // m gone
};

struct Way
{
  std::vector<Spot> at;
  bool nose = true;                    // its nose goes up first
  float back = 0;                      // rolled back this far first
  float clear = 0;                     // from here on it is out of the ramps' way
  float foot = 0;                      // the leading axle is at the ramps
  float length = 0, cost = 0, off = 0; // `off`: beside the ramps' line there
  bool rolls = true;                   // FALSE: no way for wheels, dragged
  bool scrubs = false;                 // no way its own steering could take it: the tyres are pulled round
};

inline Spot along(const Way& w, float s)
{
  if (w.at.empty())
    return {};
  size_t lo = 0, hi = w.at.size() - 1;
  while (hi - lo > 1)
    (w.at[(lo + hi) / 2].s <= s ? lo : hi) = (lo + hi) / 2;
  const Spot &p = w.at[lo], &q = w.at[hi];
  const float k = q.s > p.s ? std::max(0.f, std::min(1.f, (s - p.s) / (q.s - p.s))) : 1.f;
  const auto mix = [k](P u, P v) { return P{u.x + (v.x - u.x) * k, u.y + (v.y - u.y) * k}; };
  return {mix(p.a, q.a), mix(p.b, q.b), s};
}

// One axle pulled towards a point, the other rolling after it.
struct Roller
{
  P a, b;
  float steer = 0;
  void go(P to, float ds, float most)
  {
    const float wb = std::max(0.5f, length(a, b)), way = std::atan2(a.y - b.y, a.x - b.x);
    const float want = clampTo(std::remainder(std::atan2(to.y - a.y, to.x - a.x) - way, 6.2831853f), most);
    steer += clampTo(want - steer, most * ds / 0.7f);
    a.x += std::cos(way + steer) * ds, a.y += std::sin(way + steer) * ds;
    const float d = length(a, b);
    b = {a.x - (a.x - b.x) / d * wb, a.y - (a.y - b.y) / d * wb};
  }
  // Reversed by a driver: the back wheels only roll straight, and the front ones, turned as far as they go, swing it round.
  void reverse(P to, float ds)
  {
    const float wb = std::max(0.5f, length(a, b)), way = std::atan2(a.y - b.y, a.x - b.x);
    const float off = std::remainder(std::atan2(to.y - a.y, to.x - a.x) - way, 6.2831853f), far_ = std::max(0.5f, length(to, a));
    const float want = std::fabs(off) > 1.5f ? (off > 0 ? kSteer : -kSteer) : clampTo(std::atan(wb * 2.f * std::sin(off) / far_), kSteer);
    steer += clampTo(want - steer, kSteer * ds / 0.7f);
    a.x += std::cos(way) * ds, a.y += std::sin(way) * ds;
    const float to_ = way + ds * std::tan(steer) / wb;
    b = {a.x - std::cos(to_) * wb, a.y - std::sin(to_) * wb};
  }
};

// Does the car, its axles there, touch a box (x to each side, y from LO to HI)?
inline bool touches(const Car& c, P a, P b, bool nose, float side, float lo, float hi)
{
  const float d = std::max(0.01f, length(a, b)), fx = (a.x - b.x) / d, fy = (a.y - b.y) / d;
  const float before = nose ? c.front - c.axF : c.axR - c.rear, behind = c.wb() + (nose ? c.axR - c.rear : c.front - c.axF);
  for (int i = 0; i <= 8; ++i)
    for (float w : {-1.f, 0.f, 1.f})
    {
      const float l = before - (before + behind) * float(i) / 8.f;
      const float x = a.x + fx * l + fy * c.half * w, y = a.y + fy * l - fx * c.half * w;
      if (std::fabs(x) < side && y > lo && y < hi)
        return true;
    }
  for (float x : {-side, side})
    for (float y : {lo, hi})
    {
      const float l = (x - a.x) * fx + (y - a.y) * fy, w = (x - a.x) * fy - (y - a.y) * fx;
      if (l < before && l > -behind && std::fabs(w) < c.half)
        return true;
    }
  return false;
}

// The way for one end first: rolled straight back BACK metres (under 0: rolled round behind the truck instead), then pulled.
// LOOK: how far ahead on the line it steers, and FAR how much more when it's further off. Dearer than MOST: never mind.
inline bool tryWay(const Car& c, const Truck& t, const Pose& from, bool nose, float back, float look, float far_, float lead, float most, Way* out, bool driven = false)
{
  constexpr float kTruckSide = 1.35f, kTruckNose = 4.f, kMost = 90.f;
  const float extra = nose ? 0.f : 1.5f;
  Way w;
  w.nose = nose;
  Roller r;
  r.a = axle(from, nose ? c.axF : c.axR), r.b = axle(from, nose ? c.axR : c.axF);
  float s = 0;
  const bool inside = touches(c, r.a, r.b, nose, kTruckSide, t.rear, kTruckNose); // (it stands that close already)
  const auto note = [&] {
    w.at.push_back({r.a, r.b, s});
    s += kStep;
    return s < kMost && s + extra < most && (inside || r.a.y > t.foot() || !touches(c, r.a, r.b, nose, kTruckSide, t.rear, kTruckNose));
  };
  const auto lined = [&](float x, float turn) {
    return std::fabs(r.a.x) < x && std::fabs(std::atan2(r.a.x - r.b.x, r.a.y - r.b.y)) < turn * kRad;
  };
  if (back >= 0)
    for (float d = 0; d < back; d += kStep)
    {
      if (!note())
        return false;
      const float l = length(r.a, r.b), x = (r.b.x - r.a.x) / l * kStep, y = (r.b.y - r.a.y) / l * kStep;
      r.a.x += x, r.a.y += y, r.b.x += x, r.b.y += y;
    }
  else
  {
    Roller k; // the other end first, past the truck's side and onto its line behind it
    k.a = r.b, k.b = r.a;
    const float side = k.a.x >= 0 ? std::max(3.4f, k.a.x * 0.6f) : std::min(-3.4f, k.a.x * 0.6f);
    bool past = k.a.y < t.rear - 1.f;
    for (;;)
    {
      r.a = k.b, r.b = k.a;
      if (!note())
        return false;
      past = past || k.a.y < t.rear - 1.f;
      if (past && ((lined(0.12f, 4.f) && r.a.y < t.foot() - 0.5f) || (lined(0.5f, 14.f) && r.a.y < t.foot() - 3.5f)))
        break;
      const P to = past ? P{0.f, k.a.y - look - far_ * std::fabs(k.a.x)} : P{side, std::min(k.a.y - 2.5f, t.rear - 1.f)};
      if (driven && nose)
        k.reverse(to, kStep);
      else
        k.go(to, kStep, kSteer);
    }
    r.steer = 0;
  }
  w.back = s;
  if (r.a.y > t.foot() - 0.2f)
    return false; // no room to get in front of the ramps
  while (r.a.y < lead)
  {
    if (r.a.y < t.foot())
      w.foot = s, w.off = std::fabs(r.a.x);
    if (r.a.y < t.foot() && r.a.y + kStep >= t.foot() && !lined(0.15f, 9.f))
      return false;
    if (!note())
      return false;
    // (Driven, its front wheels turn as far as they do, and no tyre is dragged round.)
    const P to{0.f, r.a.y + look + far_ * std::fabs(r.a.x)};
    const float ds = std::min(kStep, std::max(0.002f, lead - r.a.y));
    if (driven && !nose)
      r.reverse(to, ds);
    else
      r.go(to, ds, driven ? kSteer : kScrub);
  }
  r.a.y = lead;
  w.at.push_back({r.a, r.b, s});
  w.length = s;
  // The ramps can come out once nothing of it passes over where they lie, other than up them.
  w.clear = 0;
  for (const Spot& p : w.at)
    if (p.s < w.foot && touches(c, p.a, p.b, nose, 1.1f, t.foot() - 0.1f, t.rear))
      w.clear = p.s + kStep;
  if (w.clear > w.foot - 0.5f)
    w.clear = std::max(0.f, w.foot - 0.5f);
  w.cost = w.length + w.back * 0.6f + (w.back > 0 ? 2.f : 0.f) + extra;
  *out = w;
  return true;
}

// No way for wheels: dragged as it lies, round the truck's side and turned on the way.
inline Way dragged(const Car& c, const Truck& t, const Pose& from, float lead)
{
  Way w;
  w.rolls = false;
  w.nose = std::fabs(wrap(from.yaw)) <= 90.f;
  const float yaw1 = w.nose ? 0.f : (wrap(from.yaw) > 0 ? 180.f : -180.f), foot = t.foot() - 0.2f;
  const float first = w.nose ? c.axF : -c.axR; // the leading axle ahead of its middle
  std::vector<P> legs{{from.x, from.y}};
  if (from.y > t.rear - 1.f)
  {
    const float side = from.x >= 0 ? 3.2f : -3.2f;
    if (std::fabs(from.x) < 2.8f)
      legs.push_back({side, from.y});
    legs.push_back({legs.back().x, foot - first});
  }
  legs.push_back({0.f, foot - first});
  float all = 0, s = 0;
  for (size_t i = 1; i < legs.size(); ++i)
    all += length(legs[i - 1], legs[i]);
  const auto put = [&](P m, float k) {
    Pose p;
    p.x = m.x, p.y = m.y, p.yaw = wrap(from.yaw) + (yaw1 - wrap(from.yaw)) * smooth(k);
    w.at.push_back({axle(p, w.nose ? c.axF : c.axR), axle(p, w.nose ? c.axR : c.axF), s});
  };
  for (size_t i = 1; i < legs.size(); ++i)
  {
    const float l = length(legs[i - 1], legs[i]);
    for (float d = 0; d < l; d += kStep, s += kStep)
      put({legs[i - 1].x + (legs[i].x - legs[i - 1].x) * d / l, legs[i - 1].y + (legs[i].y - legs[i - 1].y) * d / l}, s / std::max(0.1f, all));
  }
  w.foot = s, w.clear = std::max(0.f, s - 0.5f);
  for (float y = foot; y < lead; y += kStep, s += kStep)
    put({0.f, y - first}, 1.f);
  put({0.f, lead - first}, 1.f);
  w.length = s;
  return w;
}

// The best way there is. LEAD(nose): how far up its leading axle ends.
// DRIVEN: somebody is at the wheel. Only where that finds no way is it pulled round as a winch does.
template <typename F> Way plan(const Car& c, const Truck& t, const Pose& from, F lead, bool driven = false)
{
  Way best;
  bool any = false;
  float most = 1e9f;
  for (float back : {0.f, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 8.f, 10.f, 12.f, -1.f}) // (the last: rolled round behind the truck)
    for (int i = 0; i < 12; ++i)
    {
      const bool nose = i % 2 == 0;
      const float look = i / 2 % 3 == 0 ? 1.f : i / 2 % 3 == 1 ? 1.7f : 2.6f, far_ = i < 6 ? 0.2f : 0.7f;
      Way w;
      if (tryWay(c, t, from, nose, back, look, far_, lead(nose), most, &w, driven) && w.cost < most)
        best = w, any = true, most = w.cost;
    }
  if (!any && driven)
  {
    Way pulled = plan(c, t, from, lead, false);
    pulled.scrubs = true;
    return pulled;
  }
  return any ? best : dragged(c, t, from, lead(std::fabs(wrap(from.yaw)) <= 90.f));
}

// ---- How fast ----
// Takes up speed and lets go of it gently, and is there exactly at the end.
struct Pace
{
  float s = 0, v = 0, a = 0, pull = kPull;
  void step(float dt, float most, float end)
  {
    const float left = std::max(0.f, end - s), was = v;
    const float want = std::min(most, std::sqrt(2.f * pull * 0.8f * left));
    v = want > v ? std::min(want, v + pull * dt) : std::max(want, v - pull * 2.2f * dt);
    if (left < 0.003f || (v < 0.03f && left < 0.02f && most > 0.f))
      s = end, v = 0;
    else
      s = std::min(end, s + v * dt);
    a = dt > 0 ? (v - was) / dt : 0.f;
  }
};

// The ground under a wheel, as a tyre feels it: no steps. MOVED: m since the last time.
struct Feel
{
  float z = 0;
  bool set = false;
  float to(float raw, float moved)
  {
    if (!set)
      z = raw, set = true;
    else
      z += (raw - z) * std::min(1.f, moved / 0.05f);
    return z;
  }
};

// Its springs: it dips and comes back when the winch pulls and lets go, degrees.
struct Springs
{
  float x = 0, v = 0;
  float step(float dt, float pull)
  {
    for (float t = std::min(dt, 0.1f); t > 0; t -= 0.01f)
    {
      const float d = std::min(t, 0.01f);
      v += (pull * 45.f - x * 55.f - v * 4.5f) * d;
      x += v * d;
    }
    return x = clampTo(x, 0.9f);
  }
};

// An empty car brakes by itself between two pushes, the more the longer a frame is (21 frames a second: over half a metre a
// second gone from each push, and it was given up on as one that doesn't roll). What it keeps losing along its way is
// learned from how far it stays behind, and added to the push.
struct Brakes
{
  float lost = 0, most = 0; // m/s: learned now, and the most of it
  P dir;                    // the way it is going
  void turn() { lost = 0, dir = P{0, 0}; }
  // E: m behind its place. V: how fast its place moves. HALT: it is to stand still. Gives what is added to the push, m/s.
  float push(float dt, float e, float v, bool halt)
  {
    if (halt)
    { // (as its place comes to rest, so does the push: it never rolls on into you)
      if (v < 0.03f)
        lost *= std::max(0.f, 1.f - dt);
      return lost * std::min(1.f, v / 0.15f);
    }
    if (e < 0.f)
      lost = std::max(0.f, lost + e * dt * 8.f);
    else if (e > 0.07f && (v > 0.03f || e > 0.1f)) // (one that rolls freely is never that far behind: nothing is added)
      lost = std::min(1.2f, lost + (e - 0.07f) * dt * 1.5f);
    most = std::max(most, lost);
    return lost * std::max(0.f, std::min(1.f, std::max(v / 0.15f, (e - 0.07f) / 0.1f)));
  }
};

// ---- All of it, frame by frame ----
struct In
{
  float dt = 0;
  Pose is;                    // where the car really is
  float ga = 0, gb = 0;       // the ground under its axles (where ask() says)
  float roll = 0;             // how the ground leans it
  bool wait = false;          // somebody in the way
  bool ramps = true;          // they're down (or there are none)
  bool tilt = true;
};
struct Out
{
  bool fixed = false;    // put it at `want`; else push it along: vx, vy m/s, turn degrees a second
  Pose want;
  float vx = 0, vy = 0, turn = 0;
  float steer = 0;       // the front wheels, -1 right .. 1 left
  bool mayRamps = false; // it is out of the ramps' way
  bool done = false;
  bool gaveUp = false;   // just now: it doesn't roll, so it is put in its place from here on
};

struct Job
{
  Car car;
  Truck truck;
  Way way;
  Pace pace;
  Feel feelA, feelB, lean;
  Springs springs;
  Brakes brakes;
  bool fixed = false, first = true, driven = false;
  float top = 1.f, held = 0, behind = 0, jerk = 0, blend = 1, worst = 0, took = 0;
  Pose last, off; // `off`: from its place when it was taken over, fading
  P asked[2];

  template <typename F> void begin(const Car& c, const Truck& t, const Pose& from, F lead, bool canRoll, bool withDriver = false)
  {
    *this = Job{};
    car = c, truck = t;
    driven = withDriver && canRoll;
    way = plan(c, t, from, lead, driven);
    fixed = !canRoll || !way.rolls;
    top = driven && !way.scrubs ? std::max(1.0f, std::min(2.4f, way.foot / 8.f)) : std::max(0.8f, std::min(2.0f, way.foot / 13.f));
    if (driven)
    {
      pace.pull = kDrive, jerk = 1.f; // (no line that tightens)
      // Slower the sharper its sharpest bend: 28 degrees a second at most.
      float bend = 0;
      for (size_t i = 20; i < way.at.size(); i += 10)
      {
        const Spot &p0 = way.at[i - 20], &p1 = way.at[i];
        const float turn = std::remainder(std::atan2(p1.a.y - p1.b.y, p1.a.x - p1.b.x) - std::atan2(p0.a.y - p0.b.y, p0.a.x - p0.b.x), 6.2831853f);
        bend = std::max(bend, std::fabs(turn) / kRad / (20.f * kStep));
      }
      top = std::max(0.9f, std::min(top, 28.f / std::max(1.f, bend)));
    }
    const Spot p = along(way, 0);
    asked[0] = p.a, asked[1] = p.b;
    off = from;
    blend = 0;
  }
  // Where the ground is wanted: under the leading axle and the other one.
  const P* ask() const { return asked; }

  Out step(const In& in)
  {
    Out o;
    const float dt = std::max(0.f, std::min(0.1f, in.dt)), was = pace.s;
    took += in.dt;
    const bool backing = pace.s < way.back - 0.001f;
    if (backing != wasBacking)
      brakes.turn(), wasBacking = backing;
    // How far it may go now: to where it changes direction, and to the foot of the ramps while they aren't down.
    float end = backing ? way.back : way.length, most = top;
    if (!backing && pace.s <= way.foot && !in.ramps)
      end = std::max(pace.s, way.foot - 0.35f);
    if (!backing)
    {
      most = std::min(most, (driven ? kDriveUp : kClimb) + 0.5f * std::max(0.f, way.foot - 0.3f - pace.s));
      if (way.back > 0 && jerk < 0.8f && !fixed)
        most = std::min(most, 0.6f);
      // The line tightens: a short tug, then it really comes.
      jerk += dt;
      most = jerk < 0.35f ? 0.12f : jerk < 0.75f ? 0.f : most;
    }
    if (in.wait && held < 12.f)
      held += dt, most = 0.f;
    else if (!in.wait)
      held = std::max(0.f, held - dt);
    const bool halt = most <= 0.f;
    if (!fixed)
      most *= std::max(0.f, std::min(1.f, 1.f - (behind - 0.3f) / 0.4f));
    pace.step(dt, most, end);
    const Spot p = along(way, pace.s);
    const float moved = std::fabs(pace.s - was);
    const float ga = feelA.to(in.ga, moved), gb = feelB.to(in.gb, moved), roll = lean.to(in.roll, moved * 0.3f);
    const bool up = pace.s > way.foot - 0.6f;
    Pose want = stand(car, truck, p.a, p.b, way.nose, ga, gb, roll, in.tilt, up);
    // The last few centimetres to the middle, and straight.
    if (const float k = smooth((pace.s - way.length + 3.f) / 3.f); k > 0.f && pace.s > way.foot)
    {
      const float to = way.nose ? 0.f : 180.f;
      want.x *= 1.f - k, want.yaw = wrap(want.yaw + wrap(to - want.yaw) * k);
    }
    // (Leaning, its axles are closer together seen from above.)
    const float c = std::cos(want.pitch * kRad);
    asked[0] = p.a, asked[1] = {p.a.x + (p.b.x - p.a.x) * c, p.a.y + (p.b.y - p.a.y) * c};
    const float rock = springs.step(dt, (backing ? -pace.a : pace.a) * (way.nose ? 1.f : -1.f));
    o.mayRamps = pace.s >= way.clear;

    if (!fixed)
    {
      const float ex = want.x - in.is.x, ey = want.y - in.is.y, away = std::hypot(ex, ey);
      behind = away > 0.45f ? std::max(away, behind) : away;
      stuck = away > 0.45f || std::fabs(wrap(want.yaw - in.is.yaw)) > 14.f ? stuck + dt : std::max(0.f, stuck - dt);
      if (stuck > 1.f || pace.s >= way.foot - 0.3f)
      {
        o.gaveUp = pace.s < way.foot - 0.3f;
        fixed = true, first = true;
        off = in.is;
      }
      else
      {
        const Spot q = along(way, std::min(end, pace.s + 0.04f));
        const Pose next = stand(car, truck, q.a, q.b, way.nose, ga, gb, roll, in.tilt, up);
        const float k = pace.v / 0.04f, d = std::max(0.f, q.s - pace.s) > 0.02f ? 1.f : 0.f;
        o.vx = (next.x - want.x) * k * d + clampTo(ex * 2.f, 0.5f), o.vy = (next.y - want.y) * k * d + clampTo(ey * 2.f, 0.5f);
        if (const float l = std::hypot(next.x - want.x, next.y - want.y); d > 0 && l > 1e-4f)
          brakes.dir = {(next.x - want.x) / l, (next.y - want.y) / l};
        const float more = brakes.push(dt, ex * brakes.dir.x + ey * brakes.dir.y, pace.v, halt);
        o.vx += brakes.dir.x * more, o.vy += brakes.dir.y * more;
        o.turn = clampTo(wrap(next.yaw - want.yaw) * k * d + wrap(want.yaw - in.is.yaw) * 2.f, 45.f);
        // The front wheels point where the front axle goes.
        const P f = way.nose ? p.a : p.b, g = way.nose ? q.a : q.b;
        if (length(f, g) > 0.005f && moved > 0)
        {
          float to = wrap(std::atan2(-(g.x - f.x), g.y - f.y) / kRad - want.yaw);
          if (std::fabs(to) > 90.f)
            to = wrap(to + 180.f);
          o.steer = clampTo(to * kRad / kSteer, 1.f);
        }
        worst = std::max(worst, away);
      }
    }
    if (fixed)
    {
      if (first)
      { // taken over where it is, and eased into its place
        first = false;
        off.x -= want.x, off.y -= want.y, off.z -= want.z;
        off.yaw = wrap(off.yaw - want.yaw), off.pitch -= want.pitch, off.roll = wrap(off.roll - want.roll);
        blend = 0;
      }
      if (blend < 1.f)
      {
        blend = std::min(1.f, blend + dt / (1.2f + std::fabs(off.roll) / 60.f));
        const float k = 1.f - smooth(blend);
        want.x += off.x * k, want.y += off.y * k, want.z += off.z * k;
        want.yaw = wrap(want.yaw + off.yaw * k), want.pitch += off.pitch * k, want.roll += off.roll * k;
      }
      if (in.tilt)
        want.pitch += rock * smooth(blend);
      o.fixed = true;
      o.done = pace.s >= way.length && blend >= 1.f && std::fabs(springs.x) < 0.05f && std::fabs(springs.v) < 0.3f;
    }
    o.want = last = want;
    return o;
  }
  float stuck = 0;
  bool wasBacking = false;
};

// Seen from above, does the car stand in the truck's outline (HALF wide to each side, from REAR to FRONT), or within ROOM
// of it? P: the car in the truck's frame.
inline bool inside(const Car& c, const Pose& p, float half, float front, float rear, float room)
{
  const P f = ahead(p.yaw), r{f.y, -f.x};
  const float mid = (c.front + c.rear) * 0.5f, len = (c.front - c.rear) * 0.5f + room, wide = c.half + room;
  const float x = p.x + f.x * mid, y = p.y + f.y * mid - (front + rear) * 0.5f, deep = (front - rear) * 0.5f;
  // Apart along any of the two boxes' sides: apart.
  return std::fabs(x) < half + len * std::fabs(f.x) + wide * std::fabs(r.x) &&
         std::fabs(y) < deep + len * std::fabs(f.y) + wide * std::fabs(r.y) &&
         std::fabs(x * f.x + y * f.y) < len + half * std::fabs(f.x) + deep * std::fabs(f.y) &&
         std::fabs(x * r.x + y * r.y) < wide + half * std::fabs(r.x) + deep * std::fabs(r.y);
}

// ---- The ramps: they slide out from under the deck and tip down onto the ground ----
// The game's own loading ramp (prop_am_bike_ramp_01a), two of them side by side: a metal plate 3 m long and 1 m wide, its
// box from the game's model. The end at +y has the lip that lies on the deck, the one at -y the wedge that meets the ground.
struct Ramp
{
  float x0 = -0.5f, x1 = 0.5f, y0 = -1.5f, y1 = 1.5f, z0 = 0.f, z1 = 0.07f;
  float len() const { return y1 - y0; }
  float thick() const { return z1 - z0; }
  // HEIGHT: from the ground there up to the deck. Not steeper than 28 degrees.
  bool fits(float height) const
  {
    const float w = x1 - x0;
    return len() >= 2.f && len() <= 5.f && w >= 0.18f && w <= 1.15f && thick() <= 0.35f && height > 0.3f && height - thick() < len() * 0.47f;
  }
};

// How far from the truck's tail its foot is.
inline float reach(const Ramp& r, const Truck& t)
{
  const float up = t.deck - 0.01f - (t.ground + r.thick());
  return std::sqrt(std::max(1.f, r.len() * r.len() - up * up));
}

// Where it hangs on the truck, its middle SIDE to the right: OUT 0 (under the deck) .. 1 (down).
inline Pose rampAt(const Ramp& r, const Truck& t, float side, float out)
{
  const float slide = smooth(out / 0.55f), tip = smooth((out - 0.55f) / 0.45f), l = r.len();
  const float down = std::asin(clampTo((t.deck - 0.01f - (t.ground + r.thick())) / l, 0.6f)) * tip;
  // The end nearest the cab, on its top side; its middle seen from there.
  const float y = t.rear + (l - 0.1f) * (1.f - slide), z = t.deck - 0.16f + 0.15f * tip;
  Pose p;
  p.x = side - (r.x0 + r.x1) * 0.5f;
  p.y = y - r.y1 * std::cos(down) + r.z1 * std::sin(down);
  p.z = z - r.y1 * std::sin(down) - r.z1 * std::cos(down);
  p.pitch = down / kRad;
  return p;
}
} // namespace towload
