#pragma once

// How long things wait: the first call and the first visitor of a shift, a call for your answer, and the wait until the
// next call or crime on patrol when its setting is changed while it runs. Plain logic with no game calls. Seconds, and
// the setting in minutes.

#include <algorithm>

namespace waitrules
{
constexpr double kLeast = 20.0; // a shorter setting never brings the next one on at once
constexpr double kFirstCall = 90.0;   // no call sooner after you come on duty: time to get to your car
constexpr double kFirstVisit = 120.0; // nor anybody who remembers you
constexpr double kAnswer = 40.0;      // a call nobody answers goes to another unit
constexpr double kLooking = 30.0;     // a call you picked that has no place here: dispatch goes on looking this long
constexpr double kTryAgain = 2.5;     // ...this often

// A call waiting for your answer. Its time stands still while you can't give one, and while the game is paused.
struct Answer
{
  double waited = 0, last = -1;
  // Every frame it's up. HELD: you've got your hands full, or a menu open. TRUE: too late.
  bool over(double now, bool held)
  {
    if (last >= 0 && !held)
      waited += std::max(0.0, std::min(1.0, now - last));
    last = now;
    return waited > kAnswer;
  }
};

// LEFT seconds to go when the setting went from WAS to IS: what there is to go now, the same share of the new wait.
inline double refit(double left, int was, int is)
{
  if (left <= 0.0 || was < 1 || is < 1)
    return left;
  const double share = left * double(is) / double(was);
  return is < was ? std::max(share, std::min(left, kLeast)) : share;
}
} // namespace waitrules
