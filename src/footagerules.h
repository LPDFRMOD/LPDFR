#pragma once

// What a body camera has of the moment you used force: which of it is on tape, what a board sees when it plays it back, and
// what that says for you or against you. Plain logic with no game calls (footage.cpp does the game side).

#include "iarules.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace footagerules
{
// (The letters are kept in the career file.)
enum class Seen : char
{
  Car = 'c',       // a car comes at you
  CarOfficer = 'o', // or runs an officer down
  Fists = 'f',     // they go for you, or for another officer
  Gun = 'w',       // there's a gun in their hand
  Fire = 'g',      // and they fire it
  Hurt = 'h',      // something hurts you
  Told = 't',      // "Drop it! Hands up!"
  GaveUp = 'u',    // their hands are up, nothing in them
  Hit = 'k',       // you hit them
  Taser = 'z',     // you fire your taser
  Shot = 's',      // your gun
  Responding = 'p', // you drive with your lights on
  Down = 'd',      // the moment itself
  Medics = 'm',
  Explained = 'e', // you tell a witness what happened
  Badge = 'n',
  Aimed = 'a', // you aim at a witness
  Left = 'l'
};

struct Moment
{
  double at = 0, last = 0; // it goes on until then
  Seen what = Seen::Down;
  uint64_t who = 0; // whose doing, or to whom (0: nobody known)
  int still = -1;   // the picture of it
};
constexpr double kSame = 6.0;     // seconds in which it's still the same thing
constexpr double kBefore = 120.0; // seconds of it a board looks at, before and after
constexpr double kAfter = 150.0;
constexpr double kProvokedFor = 90.0; // seconds since they last came at you
constexpr double kGunfight = 15.0; // seconds since somebody else last came at you

// Adds it, or makes the one that's going on last longer. The index of it, or -1 when it was there already.
inline int note(std::vector<Moment>* all, Seen what, uint64_t who, double now)
{
  for (size_t i = all->size(); i-- > 0;)
  {
    Moment& m = (*all)[i];
    if (now - m.at > 600.0)
      break;
    if (m.what == what && m.who == who && now - m.last <= kSame)
    {
      m.last = now;
      return -1;
    }
  }
  Moment m;
  m.at = m.last = now, m.what = what, m.who = who;
  all->push_back(m);
  return int(all->size()) - 1;
}

// ---- What's on tape ----
class Reel
{
public:
  // BUFFERED: seconds kept from before it starts.
  void set(bool on, double now, double buffered)
  {
    if (on == rolling())
      return;
    if (!on)
    {
      m_tapes.back().to = now;
      return;
    }
    const double from = now - std::max(0.0, std::min(120.0, buffered));
    m_tapes.push_back({m_tapes.empty() ? from : std::max(from, m_tapes.back().to), kOn});
    if (m_tapes.size() > 40)
      m_tapes.erase(m_tapes.begin());
  }
  bool rolling() const { return !m_tapes.empty() && m_tapes.back().to == kOn; }
  bool has(double at) const
  {
    for (const Tape& t : m_tapes)
      if (at >= t.from && at <= t.to)
        return true;
    return false;
  }
  void clear() { m_tapes.clear(); }

private:
  static constexpr double kOn = 1e18;
  struct Tape
  {
    double from = 0, to = 0;
  };
  std::vector<Tape> m_tapes;
};

inline bool threat(Seen s)
{
  return s == Seen::Car || s == Seen::CarOfficer || s == Seen::Fists || s == Seen::Gun || s == Seen::Fire || s == Seen::Hurt;
}

// ---- What a board sees on it ----
struct Cut
{
  unsigned facts = 0;
  std::vector<Moment> shown; // in order, `at` in seconds from the moment itself
};
// AT: when it happened; WHO: to whom. ALL has to be in order.
inline Cut watch(const std::vector<Moment>& all, const Reel& reel, double at, uint64_t who)
{
  Cut c;
  if (!reel.has(at))
    return c;
  c.facts = iarules::kOnCamera;
  bool cameAtYou = false, youFirst = false, gaveUp = false, fight = false;
  double hitAt = 0;
  for (const Moment& m : all)
  {
    if (m.at > at + kAfter)
      break;
    if (m.last < at - kBefore)
      continue;
    // (What went on for a while is on tape when any of it is.)
    double from = std::max(m.at, at - kBefore);
    if (!reel.has(from))
    {
      while (from < m.last && !reel.has(from))
        from = std::min(m.last, from + 1.0);
      if (!reel.has(from))
        continue;
    }
    const bool theirs = m.who == who && who != 0, before = from <= at + 0.3;
    bool show = false;
    if (threat(m.what))
    {
      if (!before)
        continue; // (what they do after it is no reason for it)
      if (theirs)
      {
        // Somebody who only fights back didn't come at you.
        if (m.last >= at - kProvokedFor && (m.what != Seen::Fists || !youFirst || m.at <= hitAt + 1.0))
          cameAtYou = true, gaveUp = false;
        show = true;
      }
      else if (m.last >= at - kGunfight)
        fight = fight || (m.what != Seen::Hurt && m.what != Seen::Gun), show = true;
    }
    else
      switch (m.what)
      {
      case Seen::Told: show = theirs && before; c.facts |= show && at - m.last < 60.0 ? iarules::kWarned : 0u; break;
      case Seen::GaveUp:
        show = theirs && before;
        if (show)
          gaveUp = true, cameAtYou = false;
        break;
      case Seen::Hit:
        show = theirs && before && from < at - 1.0;
        if (theirs && before && !cameAtYou && !youFirst)
          youFirst = true, hitAt = m.at;
        break;
      case Seen::Taser:
      case Seen::Shot: show = from <= at + 0.5 && m.last >= at - 30.0; break;
      case Seen::Responding: show = before && m.last >= at - 5.0; c.facts |= show ? iarules::kResponding : 0u; break;
      case Seen::Medics:
        show = m.last >= at;
        from = std::max(from, at);
        c.facts |= show ? iarules::kMedics : 0u;
        break;
      case Seen::Explained: show = !before; c.facts |= show ? iarules::kExplained : 0u; break;
      case Seen::Badge: show = !before; c.facts |= show ? iarules::kBadge : 0u; break;
      case Seen::Aimed: show = !before; c.facts |= show ? iarules::kAimed : 0u; break;
      case Seen::Left: show = !before; c.facts |= show ? iarules::kLeft : 0u; break;
      default: show = m.what == Seen::Down && theirs && std::fabs(m.at - at) < 0.5; break;
      }
    if (!show)
      continue;
    Moment s = m;
    s.at = from - at, s.last = m.last - at;
    c.shown.push_back(s);
  }
  c.facts |= cameAtYou ? iarules::kProvoked : 0u;
  c.facts |= gaveUp ? iarules::kGaveUp : 0u;
  c.facts |= fight ? iarules::kGunfight : 0u;
  std::stable_sort(c.shown.begin(), c.shown.end(), [](const Moment& a, const Moment& b) { return a.at < b.at; });
  // Not the same line over and over: the nearest of each kind before it, and the first after it.
  std::vector<Moment> few;
  for (const Moment& m : c.shown)
  {
    const auto same = std::find_if(few.begin(), few.end(), [&](const Moment& f) { return f.what == m.what && (f.at < 0) == (m.at < 0); });
    if (same == few.end())
      few.push_back(m);
    else if (m.at < 0)
    {
      few.erase(same);
      few.push_back(m);
    }
  }
  while (few.size() > 9)
    few.erase(few.begin());
  c.shown.swap(few);
  return c;
}

// ---- Kept with the complaint: "-42c-3s0d12m" ----
inline std::string write(const std::vector<Moment>& shown)
{
  std::string s;
  for (const Moment& m : shown)
    s += std::to_string(int(m.at < 0 ? m.at - 0.5 : m.at + 0.5)) + char(m.what);
  return s;
}
struct Line
{
  int at = 0; // seconds from the moment itself, before it below 0
  Seen what = Seen::Down;
};
inline std::vector<Line> read(const std::string& s)
{
  std::vector<Line> out;
  for (size_t at = 0; at < s.size();)
  {
    size_t end = at + (s[at] == '-' ? 1 : 0);
    const size_t digits = end;
    while (end < s.size() && s[end] >= '0' && s[end] <= '9')
      ++end;
    if (end == digits || end >= s.size() || end - digits > 5)
      break;
    out.push_back({std::atoi(s.c_str() + at), Seen(s[end])});
    at = end + 1;
  }
  return out;
}

inline const char* text(Seen s)
{
  switch (s)
  {
  case Seen::Car: return "A car comes at you";
  case Seen::CarOfficer: return "A car runs an officer down";
  case Seen::Fists: return "They go for you or another officer";
  case Seen::Gun: return "There's a gun in their hand";
  case Seen::Fire: return "You're being shot at";
  case Seen::Hurt: return "You get hurt";
  case Seen::Told: return "You tell them to drop it and put their hands up";
  case Seen::GaveUp: return "Their hands are up";
  case Seen::Hit: return "You hit them";
  case Seen::Taser: return "You fire your taser";
  case Seen::Shot: return "You fire your gun";
  case Seen::Responding: return "You're driving with your lights on";
  case Seen::Down: return "They go down";
  case Seen::Medics: return "The ambulance is there";
  case Seen::Explained: return "You tell a witness what happened";
  case Seen::Badge: return "You give your name and badge number";
  case Seen::Aimed: return "You aim at a witness";
  case Seen::Left: return "You leave";
  }
  return "";
}

// ---- The stills ----
// Worth a picture? URGENT: also when there was one a moment ago.
inline bool picture(Seen s, bool* urgent)
{
  *urgent = s == Seen::Shot || s == Seen::Taser || s == Seen::Down;
  return *urgent || (threat(s) && s != Seen::Hurt) || s == Seen::GaveUp;
}
constexpr double kStillGap = 6.0, kUrgentGap = 1.5; // seconds between two
constexpr size_t kStills = 10;                      // kept at a time
} // namespace footagerules
