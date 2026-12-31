#pragma once

// When force is justified: what counts as an attack on you, how long it counts, when it's over, and when your car hitting
// somebody isn't your doing. Plain logic with no game calls (threats.cpp does the game side).

#include <algorithm>
#include <cmath>

namespace threatrules
{
enum class Why // the better the reason, the further down
{
  None,
  WithDriver, // they were in the car that came at you
  Brawl,      // fists
  Hostile,    // a call's, a chase's, or another unit's suspect who fights
  HurtYou,
  Armed,
  DroveAtYou,
  RammedYou,
  RanOfficerDown,
  RanYouDown,
  Count
};
struct Reason
{
  const char* text;
  double lasts; // seconds since the last time
  bool car;     // the car was the weapon: nobody would guess it from who's lying there
};
inline const Reason& about(Why w)
{
  static const Reason kList[] = {{"", 0.0, false},
                                 {"they were in the car that came at you", 12.0, true},
                                 {"they were fighting you or another officer", 60.0, false},
                                 {"they were fighting you or another officer", 60.0, false},
                                 {"they hurt you", 45.0, false},
                                 {"they had a gun", 60.0, false},
                                 {"they drove straight at you", 15.0, true},
                                 {"they kept ramming your car", 30.0, true},
                                 {"they ran down an officer with their car", 45.0, true},
                                 {"they ran you down with their car", 45.0, true}};
  static_assert(sizeof(kList) / sizeof(kList[0]) == size_t(Why::Count), "one row for each reason");
  const int i = int(w);
  return kList[i < 0 || i >= int(Why::Count) ? 0 : i];
}
constexpr double kGaveUp = 2.5; // seconds with their hands up and nothing in them: from then on it's over

// ---- Two boxes on the ground ----
struct Box
{
  float x = 0, y = 0;   // the middle
  float fx = 0, fy = 1; // which way it faces
  float length = 0, width = 0; // half of each
};
// TRUE: they touch, or are less than MARGIN from it.
inline bool touch(const Box& a, const Box& b, float margin)
{
  const float dx = b.x - a.x, dy = b.y - a.y;
  const auto apart = [&](float ax, float ay) {
    const auto half = [&](const Box& o) { return o.length * std::fabs(o.fx * ax + o.fy * ay) + o.width * std::fabs(o.fy * ax - o.fx * ay); };
    return std::fabs(dx * ax + dy * ay) > half(a) + half(b) + margin;
  };
  return !apart(a.fx, a.fy) && !apart(a.fy, -a.fx) && !apart(b.fx, b.fy) && !apart(b.fy, -b.fx);
}

// You were hurt since the last look, DT seconds ago, and may have been thrown on already: you're in line with the car, no
// further before its bumper (AHEAD) than it throws somebody in that time. LENGTH and WIDTH are half its own.
inline bool struckSince(float ahead, float aside, float length, float width, float fast, float dt)
{
  return fast > 2.5f && ahead > -2.f * length && ahead < 0.35f + std::min(6.f, fast * dt * 1.3f) && std::fabs(aside) < width + 0.5f;
}

// ---- A car against you ----
// On foot: it touched you (or the game says it hurt you), and you went down or lost health in that moment. FAST: its
// greatest speed in the last second, since hitting you slows it. A car that stands still and is walked into isn't it.
constexpr float kHitSpeed = 2.5f;
constexpr double kMoment = 0.4;
inline bool ranDown(double sinceContact, double sinceHurt, float fast)
{
  return fast > kHitSpeed && sinceContact < kMoment && sinceHurt < kMoment;
}

// It's coming at you and isn't stopping: less than a second away, at the speed it's doing, with you in its way.
// ahead: metres from its nose to you along its way. aside: how far off its middle you are. slowing: m/s each second.
inline bool comesAtYou(float ahead, float aside, float halfWidth, float speed, float slowing)
{
  return speed > 8.f && ahead > -0.5f && ahead < speed * 0.9f && std::fabs(aside) < halfWidth + 0.25f && slowing < 3.f;
}

// Two cars hit: did they drive into you? theirs, yours: how fast each was going towards the other.
inline bool theyHitYou(float theirs, float yours)
{
  return theirs > 3.f && theirs > yours * 1.3f;
}
constexpr double kAgain = 25.0; // twice in this time is no accident
constexpr int kRams = 2;

// Your car hit somebody. FALSE: not your doing. fast: your greatest speed in the last second or so. shoved: seconds since
// another car hit yours. theirs: they drove into you.
inline bool yourDoing(bool driving, float fast, double shoved, bool theirs)
{
  return driving && fast > 1.3f && shoved > 1.5 && !theirs;
}

// ---- Who started it ----
// With nothing but fists: somebody you hurt first, who then fights back, doesn't make it right. hurtAt: when you were first
// seen to have hurt them (below 0: you hadn't). since: when they started. A second to spare: both are only looked at
// four times a second, and a blow lands before anybody is told about the fight.
inline bool youStarted(Why w, double hurtAt, double since)
{
  return w == Why::Brawl && hurtAt >= 0 && since > hurtAt + 1.0;
}

// They die some time after you had every reason to hurt them, and you haven't touched them since: it's the same thing.
inline bool ofTheirWounds(bool wasJustified, double sinceYouAttacked)
{
  return wasJustified && sinceYouAttacked > 4.0;
}
} // namespace threatrules
