#pragma once

// Handing prisoners over at a station: where the officers come out, how many, when they come by themselves, and when
// somebody who went in may be taken out of the world. Plain logic with no game calls (the game's side of it is booking.cpp).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace bookrules
{
constexpr int kAtOnce = 2;           // officers outside at the same time
constexpr float kNearest = 9.f, kFarthest = 75.f; // from you, where they may come out
constexpr float kReach = 2.2f;       // this near they have them by the arm
constexpr double kWalkIn = 110.0;    // the way in shouldn't take longer: after this, out of your sight is enough
constexpr double kMenuWait = 45.0;   // so long an officer waits while you're still in the menu (their charges)

// A place on foot by the station, for the door.
struct Place
{
  float fromYou = 0.f, fromStation = 0.f, up = 0.f; // up: how much higher than you it lies
  bool wall = false;      // something solid between you and it: nobody sees who comes from there, wherever you look
  bool offScreen = false; // only outside your view for now
};
// The smaller the better; below 0: not there.
inline float worth(const Place& p)
{
  if (!p.wall && !p.offScreen)
    return -1.f;
  if (std::fabs(p.up) > 5.f || p.fromYou < (p.wall ? kNearest : 14.f) || p.fromYou > kFarthest)
    return -1.f;
  return 1.f + p.fromStation + 0.35f * p.fromYou + (p.wall ? 0.f : 40.f);
}

// How many more officers come out. OUT: outside now; IDLE: those of them with nobody to see to; WAITING: prisoners nobody
// sees to yet.
inline int more(int waiting, int out, int idle)
{
  return std::max(0, std::min(kAtOnce - out, waiting - idle));
}

// You've stopped here for good, not at a light. STILL: seconds the car hasn't moved.
inline bool parked(bool onFoot, double still)
{
  return onFoot || still > 3.0;
}

// Somebody inside the station as far as you can tell. AFTER: seconds since they set off in; UNSEEN: seconds you haven't seen
// them. (Never while you look at them, however long it takes.)
inline bool inside(double after, double unseen, bool atDoor, float fromYou)
{
  if (after > kWalkIn)
    return unseen > 0.3;
  return after > 2.0 && unseen > 0.3 && (atDoor || fromYou > 40.f || (unseen > 6.0 && fromYou > 15.f));
}

// On the way in and not getting anywhere: something else is tried. STILL: seconds since they were last 2 m from here.
inline bool stuck(double still, float toDoor)
{
  return still > 12.0 && toDoor > 3.f;
}

// Seconds an officer gets to walk this far, before it's done another way.
inline double walkTime(float metres)
{
  return 20.0 + metres * 1.1;
}

// "assault and resisting arrest", "assault, theft and more": what you tell the officer.
inline std::string spoken(const std::vector<std::string>& charges)
{
  std::vector<std::string> said;
  for (std::string c : charges)
  {
    // (Said in the middle of a sentence; "DUI" stays as it is.)
    if (c.size() > 1 && std::isupper((unsigned char)c[0]) && std::islower((unsigned char)c[1]))
      c[0] = char(std::tolower((unsigned char)c[0]));
    if (!c.empty() && std::find(said.begin(), said.end(), c) == said.end())
      said.push_back(c);
  }
  if (said.empty())
    return "";
  if (said.size() == 1)
    return said[0];
  if (said.size() == 2)
    return said[0] + " and " + said[1];
  return said[0] + ", " + said[1] + " and more";
}
} // namespace bookrules
