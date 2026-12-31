// When the weapon on your belt can't be seen, and what to do about it (holster.cpp; tested by itself: nothing of the game in
// here).
//
// The game shows a holstered weapon by itself, at a place on the body. But it leaves it there unseen after a ride in a car
// and after some animations, until you've drawn it once. This says when it's time to have it seen again, and in which way.
// Never by drawing it: nothing in here ever puts a weapon in your hand.
#pragma once

namespace holsterrules
{
constexpr double kSettle = 0.15;  // unseen this long before anything's done
constexpr double kArrive = 0.3;   // and this long after getting out of a car, up from the ground and the like
constexpr double kBetween = 0.25; // one way to the next
constexpr double kRest = 60.0;    // nothing helps: left alone this long, or until you've had it in your hand
constexpr double kOften = 10.0;   // hidden again kMany times in this many seconds: the copy, which nobody hides
constexpr int kMany = 4;
constexpr int kWays = 4;          // ways to ask the game (holster.cpp has them)
constexpr int kDeaf = 2;          // all of them for nothing this often in a row: straight to the copy from then on

enum class Do
{
  Nothing,
  Show,  // ask the game, by `way`
  Copy,  // it won't: hang one like it in the holster
  GiveUp // nor that
};

struct Seen
{
  bool ok = false;     // on duty, on your feet, nothing on screen that hides you
  bool carried = false; // it's still yours
  bool inHand = false;
  bool hangs = false;  // the game says it hangs on you, and it's a thing in the world
  bool shown = true;   // that can be seen
  bool ask = true;     // the game may be asked to show it there
};

struct Keeper
{
  double okAt = -1, goneAt = -1, nextAt = 0, againAt = 0;
  double backs[kMany] = {-1e9, -1e9, -1e9, -1e9}; // when it was seen again the last few times
  int at = 0;
  int tries = 0, way = 0, best = 0; // best: what worked last is tried first
  int deaf = 0;                     // times in a row that no way did it (kDeaf from the start once that's been learned)
  bool copy = false;                // it's covered by one like it
  bool gaveUp = false, everGood = false;
  int gaveUps = 0;
  // Set for one step when it's seen again after we did something.
  bool back = false;
  double backAfter = 0;

  void fresh()
  {
    goneAt = -1;
    tries = 0;
    copy = false;
  }

  Do stop(double now)
  {
    gaveUp = true;
    ++gaveUps;
    againAt = now + kRest;
    fresh();
    return Do::GiveUp;
  }

  Do step(const Seen& s, double now)
  {
    back = false;
    if (!s.ok || !s.carried)
    {
      okAt = -1;
      gaveUp = false;
      fresh();
      return Do::Nothing;
    }
    if (okAt < 0)
      okAt = now;
    if (s.inHand)
    {
      gaveUp = false;
      fresh();
      return Do::Nothing;
    }
    if (!s.hangs) // nowhere on you: the game hangs it there once you've had it in your hand
    {
      fresh();
      return Do::Nothing;
    }
    if (s.shown)
    {
      everGood = true;
      if (goneAt >= 0 && tries > 0 && !copy)
      {
        back = true;
        backAfter = now - goneAt;
        best = way;
        deaf = 0;
        backs[at] = now;
        at = (at + 1) % kMany;
      }
      fresh();
      return Do::Nothing;
    }
    if (copy || (gaveUp && now < againAt) || (!everGood && gaveUps >= 2)) // (never seen there at all: the game can't be asked)
      return Do::Nothing;
    if (goneAt < 0)
      goneAt = now;
    if (now - goneAt < kSettle || now - okAt < kArrive || now < nextAt)
      return Do::Nothing;
    nextAt = now + kBetween;
    if (s.ask && tries < kWays && deaf < kDeaf && now - backs[at] > kOften)
    {
      way = tries == 0 ? best : tries <= best ? tries - 1 : tries;
      ++tries;
      return Do::Show;
    }
    deaf += s.ask && tries == kWays;
    copy = true;
    return Do::Copy;
  }

  // One like it couldn't be made.
  Do copyFailed(double now)
  {
    return stop(now);
  }
};
} // namespace holsterrules
