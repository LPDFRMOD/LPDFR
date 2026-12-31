#pragma once

// People who saw what you did: who takes a phone out, how long they film, when they send it in, what talking to them does.
// Plain logic with no game calls (witness.cpp does the game side).

#include <algorithm>

namespace witnessrules
{
enum class Role
{
  Watch, // they saw it, and that's all
  Film,
  Call
};
constexpr int kMostFilming = 2, kMostCalling = 1;
constexpr float kSees = 35.f;     // metres: they saw it
constexpr float kLosesYou = 42.f; // they can't film you from further off
constexpr double kHidden = 6.0;   // seconds out of their sight and they stop
constexpr double kSending = 12.0; // seconds it takes to send it in
constexpr double kCalling = 17.0;
constexpr int kLeast = 4;         // seconds of video worth sending

// What a person does about it. death: somebody died. filming, calling: who's at it already. a in 0..1. A crowd isn't all
// phones, but when somebody has died and people saw it, somebody does something.
inline Role role(bool death, int filming, int calling, bool lastOne, float a)
{
  const float film = death ? 0.5f : 0.35f, call = death ? 0.3f : 0.12f;
  if (a < film && filming < kMostFilming)
    return Role::Film;
  if (a < film + call && calling < kMostCalling)
    return Role::Call;
  if (death && lastOne && filming + calling == 0)
    return a < 0.92f ? Role::Film : Role::Watch;
  return Role::Watch;
}

// With nobody there, a death is still looked into and now and then traced to you.
inline bool traced(bool death, int witnesses, float r)
{
  return death && witnesses == 0 && r < 0.25f;
}

// How long they keep it up by themselves (their temper 0..99), in seconds.
inline double filmsFor(int temper)
{
  return 32.0 + 0.3 * double(std::max(0, std::min(99, temper)));
}

// They come after you, back off, or stand: metres to walk towards (+) or away from you (-), 0 stay.
inline float step(float d)
{
  return d > 13.f ? d - 9.f : d < 5.5f ? d - 8.f : 0.f;
}

// Does telling them what happened settle it? They don't send it then. medics: you called an ambulance. armed: your gun is out.
// camera: yours has been recording, and they can see it is.
inline bool persuaded(bool death, bool medics, bool armed, int temper, float r, bool camera = false)
{
  float p = 0.35f + (camera ? 0.15f : 0.f) + (medics ? 0.25f : 0.f) - (death ? 0.25f : 0.f) - (armed ? 0.2f : 0.f) - 0.004f * float(temper - 50);
  p = std::max(0.02f, std::min(0.85f, p));
  return r < p;
}
} // namespace witnessrules
