// Someone with their hands up walking backwards to you: the sums only, no game calls (handsup.cpp plays it,
// tested on its own). Headings are degrees, 0 is north, growing to the left, as everywhere in LPDFR.
#pragma once

#include <algorithm>
#include <cmath>

namespace walkback
{
constexpr float kGap = 2.5f;       // they stop this far from you
constexpr float kTurned = 25.f;    // near enough to having their back to you
constexpr float kTurnRate = 80.f;  // degrees a second they can swing round while they walk
constexpr float kLook = 1.3f;      // how far behind them the ground and the way are looked at
constexpr float kStep = 0.6f;      // a drop or a ledge higher than this: not that way
constexpr float kNearer = 0.4f;    // this much nearer to you counts as getting somewhere
constexpr double kStuck = 7.0;     // seconds without getting anywhere
constexpr double kLongest = 75.0;
constexpr float kFarthest = 60.f;  // you went off: they stop where they are

inline float turn(float d)
{
  d = std::fmod(d, 360.f);
  return d > 180.f ? d - 360.f : d < -180.f ? d + 360.f : d;
}

// The way to face at (X, Y) to have your back to (YOUX, YOUY).
inline float away(float x, float y, float youX, float youY)
{
  return std::atan2(-(x - youX), y - youY) * 57.29578f;
}

// Where backwards is, for someone facing HEADING.
inline void behind(float heading, float* x, float* y)
{
  const float a = heading * 0.01745329f;
  *x = std::sin(a);
  *y = -std::cos(a);
}

// HAVE swings to WANT, a little each frame; within a degree or so it's left alone.
inline float steer(float have, float want, float dt)
{
  const float off = turn(want - have);
  if (std::fabs(off) < 1.5f)
    return have;
  const float most = kTurnRate * std::max(0.f, dt) * std::min(1.f, 0.25f + std::fabs(off) / 30.f); // (easing in)
  return turn(have + std::max(-most, std::min(most, off)));
}

// Round what's in the way: straight to you first, then a bit more to either side; the side they're on already before the
// other one, so that they don't swing to and fro. CLEAR(degrees off straight) says whether that way is free.
template <typename F> bool detour(F clear, float now, float* off)
{
  static constexpr float kTry[] = {0.f, 25.f, 50.f, 75.f};
  const float side = now < 0.f ? -1.f : 1.f;
  for (float t : kTry)
    for (float s : {side, -side})
      if ((t > 0.f || s == side) && clear(t * s))
      {
        *off = t * s;
        return true;
      }
  return false;
}

// Hands that are up are well over the hips (0.3 m and more in the game's clips; hanging down they're a bit under them).
inline bool up(float leftZ, float rightZ, float hipsZ)
{
  return (leftZ + rightZ) * 0.5f - hipsZ > 0.15f;
}

enum class End
{
  Going,
  There,   // near enough
  Blocked, // no way round it
  Stuck,   // not getting any nearer
  TooFar   // you left
};

struct Walk
{
  double since = 0, betterAt = 0, shutAt = 0; // shutAt: no way free since then
  float best = 1e9f;
};

inline End judge(Walk& w, float dist, bool free, double now)
{
  if (w.since == 0)
    w.since = w.betterAt = now, w.best = dist;
  if (dist <= kGap)
    return End::There;
  if (dist > kFarthest)
    return End::TooFar;
  // (You step back and they keep coming: what counts is that they get nearer than a moment ago.)
  if (dist < w.best - kNearer || dist > w.best + 1.5f)
    w.best = dist, w.betterAt = now;
  if (free)
    w.shutAt = 0;
  else if (w.shutAt == 0)
    w.shutAt = now;
  if (w.shutAt != 0 && now - w.shutAt > 1.2)
    return End::Blocked;
  return now - w.betterAt > kStuck || now - w.since > kLongest ? End::Stuck : End::Going;
}
} // namespace walkback
