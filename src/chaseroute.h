// Who sees a fleeing suspect, and when the map gets a route to them: yours while you're close, a unit's when only a
// unit is. And whether they got round a spike strip. Plain numbers with no game in them, so it can be tried out on its
// own (used by pursuit.cpp and tactics.cpp).
#pragma once

#include <algorithm>
#include <cmath>

namespace chaseroute
{
constexpr float kVisual = 140.f; // closer than this you see the suspect
constexpr float kBack = 110.f;   // and once only a unit did, this close before you're the one who does again
constexpr double kHold = 6.0;    // a unit that loses sight for a corner or two still has them
constexpr float kFarOff = 250.f; // a unit's sighting is said over the radio from here on (nearer, the map is enough)

struct Sight
{
  bool mine = false;   // you see them
  bool eyes = false;   // a unit does
  bool remote = false; // it's a unit's sighting that's on your map (until you see them yourself)
  bool said = false;   // and it was said over the radio
  double eyesAt = -100;
};

// D: how far you are from them. TRUE when a unit's sighting goes on your map in place of your own.
inline bool update(Sight& s, float d, bool unitSees, double now)
{
  if (unitSees)
    s.eyesAt = now;
  s.eyes = now - s.eyesAt < kHold;
  s.mine = d < (s.remote ? kBack : kVisual);
  const bool was = s.remote;
  s.remote = !s.mine && (s.eyes || s.remote);
  s.said = s.said && s.remote;
  return s.remote && !was;
}

// TRUE once for each time you've dropped back: far enough off that you want to hear who has them.
inline bool worthSaying(Sight& s, float d)
{
  if (!s.remote || !s.eyes || s.said || d < kFarOff)
    return false;
  return s.said = true;
}

struct Route
{
  bool on = false;
  float x = 0, y = 0;
  double next = 0;
};
enum class Do
{
  Nothing,
  Set,
  Clear
};

// WANTED: there's someone to be led to, at X, Y. The route follows them, but isn't set again for a few steps.
inline Do step(Route& r, bool wanted, float x, float y, double now)
{
  if (!wanted)
  {
    const bool was = r.on;
    r = Route{};
    return was ? Do::Clear : Do::Nothing;
  }
  if (r.on && (now < r.next || std::hypot(x - r.x, y - r.y) < 40.f))
    return Do::Nothing;
  r.on = true, r.x = x, r.y = y, r.next = now + 3.0;
  return Do::Set;
}

// ---- Air One calls out where they're going ----
constexpr float kOnTheirTail = 100.f;   // you're this close and see them: you know where they're going yourself
constexpr double kTailLost = 3.0;       // seconds out of your sight before that's over (a corner, a truck in between)
constexpr double kTailEvery = 50.0;     // seconds between two of its calls then, instead of 13 to 19

// SINCESEEN: seconds since you were that close and saw them. SINCESAID: since Air One last said where they go. TRUE: it says
// nothing now.
inline bool leaveItToYou(double sinceSeen, double sinceSaid)
{
  return sinceSeen < kTailLost && sinceSaid < kTailEvery;
}

// ---- A spike strip on the road ahead of them ----
constexpr float kPassed = 25.f;  // they were this near to it: over or round it
constexpr float kBehind = 60.f;  // and are this much further off again
constexpr float kTurned = 130.f; // never got near it: this much further off than they were (a bend leads away for a bit)

// D: how far the suspect's car is from the strip. NEAREST: the nearest it has been so far (moves on). TRUE: they've got
// round it, or turned off before it.
inline bool gotRound(float& nearest, float d)
{
  nearest = std::min(nearest, d);
  return d > nearest + (nearest < kPassed ? kBehind : kTurned);
}
}
