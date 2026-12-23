#pragma once

// A driven car whose speed is gone from one frame to the next (fleet.cpp, "kept rolling"). In the log, frame by frame,
// units on their way lost all of it every half second: 13 km/h, the car still moving its 9 cm that frame, then 0.0, with
// the throttle open and no brake. Brakes can't do that and neither can a crash (it leaves marks and a bounce): the speed
// was taken off the car. It is given back in the same frame. No game calls here, so it can be tested outside the game.

namespace rolling
{
struct Frame
{
  double t = 0;        // seconds
  float speed = 0.f;   // m/s
  float ahead = 0.f;   // metres moved since the last frame, along the way the car faced then
  float health = 0.f;  // of the body
  float brake = 0.f;   // 0..1, what the driver does
};

struct State
{
  bool on = false;     // the last frame is known
  Frame last;
  float asked = 0.f;   // the speed given back in the last frame
  int tries = 0;       // frames in a row it was given back without it taking
  bool other = false;  // which of the two ways of giving it back is used
  double pauseUntil = 0;
  int lost = 0, back = 0, failed = 0; // times it was lost, given back and kept, given up on
};

constexpr float kHardest = 14.f; // m/s2: more than any brakes

// What this frame says. The speed to give back now, 0 when nothing was taken.
inline float look(State& s, const Frame& f)
{
  const Frame was = s.last;
  const bool known = s.on;
  const float asked = s.asked;
  s.last = f;
  s.on = true;
  s.asked = 0.f;
  const double dt = f.t - was.t;
  if (!known || dt <= 0.0 || dt > 0.25) // the first look, or the game stood still
  {
    s.tries = 0;
    return 0.f;
  }
  if (f.health < was.health - 0.5f) // it hit something
  {
    s.tries = 0;
    s.pauseUntil = f.t + 1.0;
    return 0.f;
  }
  if (asked > 0.f)
  {
    if (f.speed >= asked * 0.5f)
    {
      ++s.back;
      s.tries = 0;
      return 0.f;
    }
    if (++s.tries < 4) // it didn't take: again, the other way
    {
      s.other = !s.other;
      return asked;
    }
    // Something holds it there: left alone for a while.
    s.tries = 0;
    ++s.failed;
    s.pauseUntil = f.t + 2.0;
    return 0.f;
  }
  if (f.t < s.pauseUntil || was.speed < 1.2f || f.speed > 0.15f)
    return 0.f;
  if (was.speed - f.speed < kHardest * float(dt) + 0.4f) // brakes could have done it
    return 0.f;
  const float due = was.speed * float(dt);
  if (f.ahead < due * 0.5f || f.ahead > due * 2.5f + 0.5f) // held back by something, backing up, or put somewhere else
    return 0.f;
  if (was.brake > 0.3f && was.speed < 3.f) // coming to a stop anyway
    return 0.f;
  ++s.lost;
  return was.speed;
}

// The speed was given back.
inline void given(State& s, float speed) { s.asked = speed; }
// It wasn't, after all (somebody is in front of it).
inline void leave(State& s) { s.asked = 0.f, s.tries = 0; }
} // namespace rolling
