#pragma once

// How another unit's incident goes: assigned, on scene, then code 4, a call for help or a pursuit. Plain logic with
// no game calls (dispatch.cpp does the game side).

namespace incidents
{
enum class Type
{
  TrafficStop,
  Domestic,
  Shoplifter,
  Disturbance,
  Alarm,
  Suspicious,
  Collision,
  Count
};
enum class Stage
{
  Assigned,
  OnScene,
  NeedsHelp, // another officer is in trouble: you can go
  Pursuit,   // another officer is chasing someone: you can join
  Closed
};

struct Kind
{
  const char* radio; // what dispatch calls it
  float help;        // chance it turns into a call for help
  float chase;       // chance it turns into a pursuit
};

inline const Kind& kind(Type t)
{
  static const Kind k[] = {
      {"a traffic stop", 0.10f, 0.28f},   {"a domestic disturbance", 0.30f, 0.04f},
      {"a shoplifter", 0.14f, 0.12f},     {"a disturbance", 0.30f, 0.04f},
      {"an alarm", 0.08f, 0.18f},         {"a suspicious person", 0.12f, 0.16f},
      {"a traffic collision", 0.05f, 0.f}};
  return k[int(t) % int(Type::Count)];
}

// The next stage from `s`. r in 0..1. joinable: you're free, so it may turn into something you can go to.
inline Stage advance(Stage s, Type t, float r, bool joinable)
{
  if (s == Stage::Assigned)
    return Stage::OnScene;
  if (s != Stage::OnScene)
    return Stage::Closed;
  const Kind& k = kind(t);
  if (joinable && r < k.help)
    return Stage::NeedsHelp;
  if (joinable && r >= k.help && r < k.help + k.chase)
    return Stage::Pursuit;
  return Stage::Closed;
}

// Seconds a stage lasts before it moves on by itself (lo, hi). NeedsHelp and Pursuit: how long you have to get there.
inline void lasts(Stage s, float* lo, float* hi)
{
  switch (s)
  {
  case Stage::Assigned:
    *lo = 35.f, *hi = 80.f;
    break;
  case Stage::OnScene:
    *lo = 45.f, *hi = 110.f;
    break;
  case Stage::NeedsHelp:
    *lo = 150.f, *hi = 210.f;
    break;
  case Stage::Pursuit:
    *lo = 120.f, *hi = 180.f;
    break;
  case Stage::Closed:
    *lo = 0.f, *hi = 0.f;
    break;
  }
}
}
