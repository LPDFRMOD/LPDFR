#pragma once

// When what's drawn over the game is put aside, and when it's back. Plain logic with no game or Windows calls (curtain.cpp).

namespace curtainrules
{
struct Now
{
  bool paused = false;    // ViceHook says so
  bool told = false;      // ... or it can't tell (an old one)
  double since = 0;       // seconds since the script last ran a frame
  bool focused = true;    // a window of the game is in front
  bool nobody = false;    // no window at all is in front: between two windows, and always so on some systems
};
constexpr double kStill = 2.0;   // seconds without a frame: a pause, or a long load. Shorter ones are only the game catching up
constexpr double kSettles = 0.2; // seconds: focus goes past other windows on its way

struct State
{
  bool aside = false;
  double other = 0; // since when another program has been in front
};
// Every few hundredths of a second. TRUE: put it aside, or leave it there.
inline bool step(State* s, const Now& n, double now)
{
  if (n.focused || n.nobody)
    s->other = n.focused ? 0 : s->other;
  else if (s->other == 0)
    s->other = now;
  const bool elsewhere = s->other != 0 && now - s->other >= kSettles;
  // Once it's aside it takes a frame of the script to bring it back: the pause menu closes a moment before that.
  const bool still = n.since > (s->aside ? 0.25 : kStill);
  s->aside = (n.told && n.paused) || still || elsewhere;
  return s->aside;
}
} // namespace curtainrules
