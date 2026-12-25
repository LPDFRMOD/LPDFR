#pragma once

// When your hand goes to the shoulder microphone, stays there and comes down again. Plain logic with no game calls: each
// frame it's told what is wanted and what the game is playing, and says which clip to start.

namespace micarm
{
enum class Arm
{
  Down,
  Raising,
  AtMic,
  Lowering
};
enum class Do
{
  Nothing,
  Raise, // the clip that brings the hand up
  Hold,  // thumb on the button
  Again, // the first clip once more, from where the hand is already up
  Lower, // the clip that takes it down
  Stop,  // at once: you need the arm for something else
  Failed // the game didn't play it
};

constexpr double kReach = 0.45;     // into the first clip: the hand is there
constexpr double kLinger = 0.3;     // between two things you say the hand stays
constexpr double kNeverPlayed = 0.6;
constexpr double kLowerFor = 1.0;
constexpr float kRaised = 0.85f;    // this far through the first clip the next one takes over
constexpr double kRetrySoon = 1.5, kRetryAfter = 20.0; // after it failed; the third time in a row
// The hold clip should go round by itself, but the game ended it 1.8 s in (seen three times on 2026-12-24) and wouldn't
// start the same one again. Going over to another clip always worked, so the two take turns before either ends.
constexpr double kHoldFor = 1.4, kAgainFor = 1.1;
constexpr float kAgainFrom = 0.3f; // where in the first clip the hand has been up for a while

struct State
{
  Arm arm = Arm::Down;
  double since = 0;       // when this clip was started
  double wantedAt = -1e9; // last frame it was wanted
  bool seen = false;      // the game has been seen playing this clip
  double notBefore = -1e9;
  bool again = false; // at the microphone with the first clip, not the hold clip
  int fails = 0;      // in a row
  int cutShort = 0;   // times the clip at the microphone ended before its turn was over (for the log)
};

inline void enter(State& s, Arm arm, double now)
{
  s.arm = arm;
  s.since = now;
  s.seen = false;
  s.again = false;
}

// The other clip at the microphone.
inline Do turn(State& s, double now)
{
  const bool again = !s.again;
  enter(s, Arm::AtMic, now);
  s.again = again;
  return again ? Do::Again : Do::Hold;
}

// wanted: you're talking on the radio. can: the arm is free for it. playing, phase: the clip started last (0..1 through it).
inline Do step(State& s, bool wanted, bool can, bool playing, float phase, double now)
{
  if (!can)
  {
    if (s.arm == Arm::Down)
      return Do::Nothing;
    enter(s, Arm::Down, now);
    return Do::Stop;
  }
  if (wanted)
    s.wantedAt = now;
  const bool want = wanted || now - s.wantedAt < kLinger;
  const double age = now - s.since;
  s.seen = s.seen || playing;
  if ((s.arm == Arm::Raising || s.arm == Arm::AtMic) && !s.seen && age > kNeverPlayed)
  {
    enter(s, Arm::Down, now);
    s.notBefore = now + (++s.fails % 3 ? kRetrySoon : kRetryAfter);
    return Do::Failed;
  }
  switch (s.arm)
  {
  case Arm::Down:
    if (!wanted || now < s.notBefore)
      return Do::Nothing;
    enter(s, Arm::Raising, now);
    return Do::Raise;
  case Arm::Raising:
    if (!want && age >= kReach)
    {
      enter(s, Arm::Lowering, now);
      return Do::Lower;
    }
    if (want && s.seen && (!playing || phase >= kRaised))
    {
      enter(s, Arm::AtMic, now);
      return Do::Hold;
    }
    return Do::Nothing;
  case Arm::AtMic:
    if (!want)
    {
      enter(s, Arm::Lowering, now);
      return Do::Lower;
    }
    if (s.seen && !playing) // something ended it
    {
      ++s.cutShort;
      return turn(s, now);
    }
    if (s.seen && age >= (s.again ? kAgainFor : kHoldFor))
      return turn(s, now);
    return Do::Nothing;
  case Arm::Lowering:
    if (wanted) // straight back up from wherever it is
    {
      enter(s, Arm::AtMic, now);
      return Do::Hold;
    }
    if (age > kLowerFor)
    {
      enter(s, Arm::Down, now);
      s.fails = 0;
    }
    return Do::Nothing;
  }
  return Do::Nothing;
}

// The hand is at the microphone: you can start talking.
inline bool there(const State& s, double now)
{
  return s.arm == Arm::AtMic || (s.arm == Arm::Raising && now - s.since >= kReach);
}
} // namespace micarm
