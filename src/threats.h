#pragma once

// Who is a danger to you, and who just was (threats.cpp): it decides whether force against them is held against you. Only
// looked at in career mode, with discipline on (affairs.h).

#include "game.h"
#include "threatrules.h"

namespace threats
{
struct Danger
{
  threatrules::Why why = threatrules::Why::None;
  double since = 0; // when that began
};
Danger of(const Ped& p); // why force against them is justified now (None: it isn't)
// Your car hit them: was it your doing?
bool yourDoing(const Ped& victim);
// Seconds since you last fired, or fought with your hands.
double attackedAgo(double now);
// Something hurt you a moment ago, and it isn't known who: it counts for you at a hearing.
bool hurtLately(double now);
void tick(double now); // every frame
void clear();
} // namespace threats
