#pragma once

// Going on or off duty from a seat (shiftscreen.cpp, duty.cpp): in a car that stands still you get out, and it goes on once
// you're on your feet. Never out of one that moves, nor out of a boat, an aircraft or a train.

#include "carlook.h"
#include "core.h"
#include "game.h"

namespace stepout
{
constexpr float kStanding = 1.5f; // m/s: rolling out at a stop is fine, driving isn't
constexpr double kAgain = 2.5;    // the game didn't take it: asked once more
constexpr double kLongest = 6.0;  // something's in the way of the door
constexpr double kOnFeet = 0.4;   // the last of climbing out

enum class Now
{
  Nothing,
  Waiting,
  Out,  // once: go on
  Stuck // once: you're still in there, and have to do it yourself
};

class Step
{
  bool on_ = false;
  double since_ = 0, asked_ = 0, out_ = 0, last_ = 0;

public:
  // FALSE: you have to get out of this one yourself, and nothing was said.
  bool begin()
  {
    const Vehicle v = game::myVehicle();
    if (on_)
      return true; // pressed again: you're on your way out
    if (!game::exists(v) || !carlook::road(v))
      return false;
    if (game::speed(v) > kStanding)
    {
      core::notify("Stop first.");
      return true;
    }
    on_ = true;
    since_ = asked_ = last_ = core::now();
    out_ = 0;
    game::leaveVehicle(game::me());
    return true;
  }

  bool waiting() const { return on_; }
  void cancel() { on_ = false; }

  Now tick(double now)
  {
    if (!on_)
      return Now::Nothing;
    if (const double gap = now - last_; gap > 0.5) // (the game was paused: you couldn't get out meanwhile)
      since_ += gap, asked_ += gap;
    last_ = now;
    const Ped me = game::me();
    if (!game::exists(me) || game::dead(me))
    {
      on_ = false;
      return Now::Nothing;
    }
    if (!game::inVehicle(me))
    {
      if (out_ == 0)
        out_ = now;
      if (now - out_ < kOnFeet)
        return Now::Waiting;
      on_ = false;
      core::log("out of the car by yourself after %.1f s", now - since_);
      return Now::Out;
    }
    out_ = 0;
    if (game::speed(game::myVehicle()) > kStanding) // driving on after all
    {
      on_ = false;
      core::notify("Stop first.");
      return Now::Nothing;
    }
    if (now - since_ > kLongest)
    {
      on_ = false;
      core::log("still in the car after %.1f s", now - since_);
      return Now::Stuck;
    }
    if (now - asked_ > kAgain)
    {
      asked_ = now;
      game::leaveVehicle(me);
    }
    return Now::Waiting;
  }
};
} // namespace stepout
