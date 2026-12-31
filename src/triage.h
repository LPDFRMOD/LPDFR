// Who the medics see to first (backup.cpp, tested by itself: nothing of the game in here).
//
// An officer who's down goes before everybody else, then whoever you asked a medic for by name, then the nearest of the
// others who are down, and those still on their feet last.
#pragma once

#include <cstddef>
#include <vector>

namespace triage
{
constexpr double kHopeless = 300.0; // dead this long: nobody is brought back any more
constexpr float kOfficers = 150.f;  // officers who went down this far from you are looked for (the others: 60 m)
constexpr double kKept = 180.0, kKeptMost = 600.0; // a fallen officer's body stays for the medics this long

struct Patient
{
  float dist = 0.f;     // from the medic, or from you for where the ambulance goes
  bool officer = false;
  bool dead = false;
  bool down = false;    // dead, or lying there
  bool asked = false;   // you asked a medic for them by name
  bool you = false;
  double deadFor = 0;   // seconds, 0 when it isn't known
  bool taken = false;   // a medic has them already
};

// An officer who's down and can still be helped.
inline bool first(const Patient& p)
{
  return p.officer && p.down && !p.you && !(p.dead && p.deadFor > kHopeless);
}

// The lowest goes first.
inline float rank(const Patient& p)
{
  float r = p.dist;
  if (first(p))
    r -= p.dead ? 20000.f : 10000.f; // no pulse before one who's breathing
  if (p.asked)
    r -= 2000.f;
  if (p.you || !p.down)
    r += 40.f;
  return r;
}

// Which of them a free medic goes to (-1: nobody is waiting).
inline int choose(const std::vector<Patient>& all)
{
  int best = -1;
  for (size_t i = 0; i < all.size(); ++i)
    if (!all[i].taken && (best < 0 || rank(all[i]) < rank(all[size_t(best)])))
      best = int(i);
  return best;
}

struct Medic
{
  bool free = false;     // out of the ambulance with nobody to see to
  bool leaves = false;   // on the way to somebody, looking them over or helping the other medic: could still go elsewhere
  bool forFirst = false; // that somebody is an officer who's down
  float dist = 0.f;      // to the officer who's waiting
};

// An officer is waiting and no medic is free: which one leaves who they're with (-1: none). Never one who has begun to
// work on somebody.
inline int calledAway(const std::vector<Medic>& crew)
{
  int best = -1;
  for (size_t i = 0; i < crew.size(); ++i)
  {
    if (crew[i].free)
      return -1;
    if (crew[i].leaves && !crew[i].forFirst && (best < 0 || crew[i].dist < crew[size_t(best)].dist))
      best = int(i);
  }
  return best;
}

constexpr int kTakes = 2;            // as many as the two medics of one ambulance see to at once
constexpr double kAskAgain = 20 + 9; // seconds to ask for a second one: 20, and what your own words on the radio can take

// You ask for an ambulance with one on its way: TRUE when another is sent. NEED: how many need a medic. TOLD: seconds since
// you were last told that one is coming (below 0: you weren't).
inline bool another(int need, double told)
{
  return need > kTakes || (told >= 0 && told <= kAskAgain);
}

// You let the medics go: TRUE when they finish with their patient first. ASKED: seconds since you first let them go (below 0:
// this is the first time). The same words heard twice in a moment are one time.
inline bool finishFirst(bool patient, double asked)
{
  return patient && asked < 2.0;
}

// Nobody left to see to: how long they wait before they go. NOBODY: there was nobody at all. HURT: you are, near them and not
// seen to; SEATED: in a car.
inline double lingers(bool nobody, bool hurt, bool seated)
{
  return hurt && seated ? 20.0 : nobody || hurt ? 12.0 : 3.5;
}
} // namespace triage
