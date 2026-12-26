// The coroner's gurney: where things go on it and round it. Plain numbers and geometry, no game calls.
//
// They were read off the game's own scene of two paramedics loading a patient (scripted@non_interactive_events@vehicle@
// paramedic_load@stretcher@g), which uses this same gurney (prop_am_gurney_01a). The gurney's own point is on the ground
// under its middle; its length runs along y, the feet end at +y: that's the end with the bar the one who pushes it holds.
#pragma once

#include <algorithm>
#include <cmath>

namespace gurney
{
// Where a thing is in the frame of what it's fixed to: right, forward, up in metres; turned and tipped in degrees.
struct Place
{
  float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f, pitch = 0.f;
};

// In the hands of the one who pushes it (a standing person's own point is a metre above the ground).
constexpr Place kInHands{0.f, 1.26f, -1.f, 175.f, 0.f};
// Someone lying on it (scenariostretcher_ped_02): on their back, their head at the far end.
constexpr Place kLying{-0.007f, -0.108f, 1.001f, 5.7f, 0.f};
constexpr float kHipsUp = 1.02f;                  // their hips, above the ground under the gurney
constexpr float kBarX = 0.22f, kBarY = 0.99f, kBarZ = 0.89f; // the bar, where the hands hold it
constexpr float kEnd = 0.97f;                     // half its length
constexpr float kNearWheels = 0.23f, kFarWheels = -0.60f;
constexpr float kFolded = 0.57f;                  // its underside above its own point with the legs folded
constexpr float kBeside = 0.85f;                  // from the middle of a body to its middle, side by side

inline float turn(float a) // to -180..180
{
  a = std::fmod(a + 180.f, 360.f);
  return (a < 0.f ? a + 360.f : a) - 180.f;
}

inline float ease(float s)
{
  s = std::max(0.f, std::min(1.f, s));
  return s * s * (3.f - 2.f * s);
}

// Part of the way from one place to another. The move over the ground and the move up or down can each take a part of
// the time only: something is lifted before it goes over, and let down once it's clear.
struct Pace
{
  float overFrom = 0.f, overTo = 1.f, upFrom = 0.f, upTo = 1.f;
};

inline Place between(const Place& a, const Place& b, float s, const Pace& p = Pace{})
{
  const float over = ease((s - p.overFrom) / std::max(0.01f, p.overTo - p.overFrom)),
              up = ease((s - p.upFrom) / std::max(0.01f, p.upTo - p.upFrom));
  Place r;
  r.x = a.x + (b.x - a.x) * over;
  r.y = a.y + (b.y - a.y) * over;
  r.z = a.z + (b.z - a.z) * up;
  r.yaw = turn(a.yaw + turn(b.yaw - a.yaw) * over);
  r.pitch = a.pitch + (b.pitch - a.pitch) * over;
  return r;
}

// Where the one who pushes it stands, seen from the gurney.
inline void standAt(float* x, float* y)
{
  const float r = kInHands.yaw * 0.01745329f, c = std::cos(r), s = std::sin(r);
  *x = -(kInHands.x * c + kInHands.y * s);
  *y = -(-kInHands.x * s + kInHands.y * c);
}

// Beside a body: the gurney comes to rest alongside it, the same way round, on the side they come from, so the body only
// has to be lifted up and over. The one who pushes it walks up along the body from the feet towards the head.
struct Rest
{
  float dx = 0.f, dy = 1.f;       // the way the body lies, feet to head: the way the pusher faces
  float nx = 1.f, ny = 0.f;       // from the body towards the gurney
  float gx = 0.f, gy = 0.f;       // the gurney's point
  float sx = 0.f, sy = 0.f;       // where the pusher stands
  float ax = 0.f, ay = 0.f;       // from where they walk up to it
  float kx[2] = {}, ky[2] = {};   // where the two kneel, across the body from the gurney (feet end, head end)
};

inline Rest restBeside(float hipsX, float hipsY, float headX, float headY, float fromX, float fromY, bool otherSide = false)
{
  Rest r;
  float dx = headX - hipsX, dy = headY - hipsY, len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.25f) // sitting, or folded up: straight on from where they come
    dx = hipsX - fromX, dy = hipsY - fromY, len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.05f)
    dx = 0.f, dy = 1.f, len = 1.f;
  r.dx = dx / len, r.dy = dy / len;
  r.nx = -r.dy, r.ny = r.dx;
  if (((fromX - hipsX) * r.nx + (fromY - hipsY) * r.ny < 0.f) != otherSide)
    r.nx = -r.nx, r.ny = -r.ny;
  r.gx = hipsX + r.nx * kBeside + r.dx * kLying.y;
  r.gy = hipsY + r.ny * kBeside + r.dy * kLying.y;
  r.sx = r.gx - r.dx * kInHands.y, r.sy = r.gy - r.dy * kInHands.y;
  r.ax = r.sx - r.dx * 1.6f, r.ay = r.sy - r.dy * 1.6f;
  for (int i = 0; i < 2; ++i)
  {
    const float along = i == 0 ? -0.42f : 0.42f;
    r.kx[i] = hipsX - r.nx * 0.72f + r.dx * along;
    r.ky[i] = hipsY - r.ny * 0.72f + r.dy * along;
  }
  return r;
}

// The way someone faces when they look along (x, y), in degrees (0 north, 90 west).
inline float headingOf(float x, float y)
{
  return std::atan2(-x, y) * 57.29578f;
}

// Its wheels on the ground: how high its point is and how far it's tipped, from the height of the ground under both
// pairs of wheels.
inline void onWheels(float nearZ, float farZ, float* z, float* pitch)
{
  const float base = kNearWheels - kFarWheels;
  *z = nearZ + (farZ - nearZ) * (kNearWheels / base);
  *pitch = std::atan2(nearZ - farZ, base) * 57.29578f;
}

inline float towards(float from, float to, float most)
{
  return from + std::max(-most, std::min(most, to - from));
}
} // namespace gurney
