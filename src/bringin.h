#pragma once

// A suspect your backup caught away from you: the officer who cuffed them walks them back to you. Plain logic with no
// game calls.

namespace bringin
{
constexpr float kWithYou = 14.f;      // this close they're handed over
constexpr float kFar = 130.f;         // still this far off after kLongWalk: the rest of the way is cut short
constexpr double kLongWalk = 45.0;
constexpr double kNoProgress = 20.0;  // this long without getting nearer: stuck
constexpr double kLongest = 300.0;    // the whole walk
constexpr float kNear = 60.f;         // nobody is moved when they're this close, or while you could see it

struct Walk
{
  double since = 0; // 0: not begun
  float best = 1e9f;
  double bestAt = 0;
  double nextTry = 0; // looking for a place nearer to you
};
enum class Do
{
  Walk,
  Closer, // out of your sight: put nearer to you
  Handed,
  GiveUp  // (they stay yours, and follow you by themselves)
};

// toYou: how far the suspect is from you. seen: you could see the suspect or the officer. driving: you're on the move in a car.
inline Do step(Walk& w, float toYou, bool seen, bool driving, double now)
{
  if (w.since == 0)
    w = Walk{now, toYou, now, 0};
  if (toYou < kWithYou)
    return Do::Handed;
  if (now - w.since > kLongest)
    return Do::GiveUp;
  if (toYou < w.best - 6.f)
    w.best = toYou, w.bestAt = now;
  const bool stuck = now - w.bestAt > kNoProgress, slow = now - w.since > kLongWalk && toYou > kFar;
  if ((stuck || slow) && !seen && !driving && toYou > kNear && now >= w.nextTry)
  {
    w.nextTry = now + 3.0;
    return Do::Closer;
  }
  return Do::Walk;
}
// They were put nearer: from there on foot again.
inline void moved(Walk& w, float toYou, double now)
{
  w.best = toYou, w.bestAt = now;
  w.nextTry = now + kNoProgress;
}

// How hard someone runs (the game's blend: 3 flat out, 2 a jog) after this long on foot: they tire, and are caught.
inline float pace(double seconds)
{
  constexpr double kFresh = 40.0, kSpent = 80.0;
  const double t = seconds <= kFresh ? 0.0 : seconds >= kSpent ? 1.0 : (seconds - kFresh) / (kSpent - kFresh);
  return float(3.0 - 0.8 * t);
}
}
