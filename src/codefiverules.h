// Code 5 stops (codefive.cpp): when a traffic stop is one, where the officers take cover, who they cuff, and when you're in
// their way. No game calls in here: tested on its own.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace codefiverules
{
enum class Why
{
  None,
  Fled,   // gave up in the car after a chase
  Stolen, // the car is reported stolen
  Wanted, // the driver's name came back with a serious warrant
  Owner,  // the registered owner is wanted, and nobody knows yet whether that's who is driving
  You     // you said so
};

// Only what has been said over the radio (or read off a screen) counts, not what the state's files hold.
struct Known
{
  bool fled = false, stolen = false, wanted = false, owner = false, you = false;
  bool somebodyElse = false; // the driver's name is known, and it isn't the owner's
  bool off = false;          // called off
};

inline Why why(const Known& k)
{
  return k.off                          ? Why::None
         : k.fled                       ? Why::Fled
         : k.stolen                     ? Why::Stolen
         : k.wanted                     ? Why::Wanted
         : k.owner && !k.somebodyElse   ? Why::Owner
         : k.you                        ? Why::You
                                        : Why::None;
}

inline const char* words(Why w)
{
  switch (w)
  {
  case Why::Fled:
    return "they ran from you";
  case Why::Stolen:
    return "the car is reported stolen";
  case Why::Wanted:
    return "the driver is wanted";
  case Why::Owner:
    return "the registered owner is wanted";
  case Why::You:
    return "you called it";
  default:
    return "";
  }
}

// ---- Who goes in cuffs ----
enum class Deal
{
  Ask,  // their name is run first
  Cuff,
  Yours // nothing on them: they stand there, for you to talk to or let go
};
struct Person
{
  bool driver = false, stolen = false, fled = false; // (what the car did is the driver's)
  bool weapon = false;                               // they had one in their hand, or ran or fought
  bool named = false;                                // their name has been run
  int warrant = 0;                                   // what came back: 0 nothing, 1 petty, 2 serious
};
inline Deal deal(const Person& p)
{
  if ((p.driver && (p.stolen || p.fled)) || p.weapon)
    return Deal::Cuff;
  if (!p.named)
    return Deal::Ask;
  return p.warrant > 0 ? Deal::Cuff : Deal::Yours;
}

// ---- Cover ----
struct Spot
{
  float right = 0.f, ahead = 0.f; // m from the middle of the car
};
constexpr int kSpots = 6;
constexpr float kHalfWidth = 1.05f;

// Side by side in one line, so nobody has somebody else in front of their gun. The two corners first, then the side away from
// the traffic. ROW: how far out, SIDE: 1 right, -1 left.
inline void line(int n, int* row, int* side)
{
  constexpr int kRow[kSpots] = {0, 0, 1, 2, 1, 2}, kSide[kSpots] = {1, -1, 1, 1, -1, -1};
  const int i = std::max(0, std::min(kSpots - 1, n));
  *row = kRow[i], *side = kSide[i];
}
// Beside a police car that stands behind theirs: at its front corners.
inline Spot beside(int n)
{
  int row, side;
  line(n, &row, &side);
  return {float(side) * (kHalfWidth + 0.55f + 1.45f * float(row)), 0.95f};
}
// No police car there: on the road behind theirs (HALF: half its length).
inline Spot behind(int n, float half)
{
  int row, side;
  line(n, &row, &side);
  return {float(side) * (1.7f + 1.5f * float(row)), -(half + 6.5f)};
}
// A police car (its middle RIGHT and AHEAD of the middle of theirs, its nose TURN degrees off theirs) they can stand at:
// behind it, near enough, and facing it.
inline bool cover(float right, float ahead, float turn)
{
  return ahead < -4.5f && ahead > -24.f && std::fabs(right) < 7.f && std::fabs(turn) < 40.f;
}

// How far P is from the line from A to B, as seen from above; 1e9 when it isn't between them.
inline float offLine(float px, float py, float ax, float ay, float bx, float by)
{
  const float dx = bx - ax, dy = by - ay, len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.01f)
    return 1e9f;
  const float along = ((px - ax) * dx + (py - ay) * dy) / len;
  if (along < 0.f || along > len)
    return 1e9f;
  return std::fabs((px - ax) * dy - (py - ay) * dx) / len;
}

// You, on foot: too close to their car, or in front of a gun.
constexpr float kYourRoom = 4.5f;
inline bool youreClear(float toCar, float off)
{
  return toCar > kYourRoom && off > 1.0f;
}

// How long a line takes to say, with a breath after it.
inline double spoken(size_t letters)
{
  return 1.2 + double(letters) * 0.055;
}

// ---- Covering an ordinary stop, once the driver is out of the car: contact and cover ----
// Beside them and out of your way: ANGLE degrees round them from you, at OFF m. The side away from the traffic (their right
// side of the road) first.
struct Side
{
  float x = 0.f, y = 0.f;
};
inline Side coverOf(float youX, float youY, float theyX, float theyY, bool right, float off)
{
  const float dx = youX - theyX, dy = youY - theyY, len = std::max(0.01f, std::sqrt(dx * dx + dy * dy));
  const float a = (right ? -1.f : 1.f) * 1.83f; // 105 degrees
  const float ux = dx / len, uy = dy / len;
  return {theyX + (ux * std::cos(a) - uy * std::sin(a)) * off, theyY + (ux * std::sin(a) + uy * std::cos(a)) * off};
}
} // namespace codefiverules
