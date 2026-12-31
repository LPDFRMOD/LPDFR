#pragma once

// Internal Affairs: what a complaint against you is, how good the evidence for it is, what the board makes of your answers
// and what it costs you. Plain logic with no game calls (affairs.cpp does the game side, witness.cpp who saw it).

#include "careerrules.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace iarules
{
using careerrules::Cert;
using careerrules::Kit;

enum class Area
{
  Force,
  Driving,
  Paperwork
};

enum class Kind // (kept in the career file by number: new ones go before Count)
{
  Killed,
  RunOver,
  Prisoner,
  Hurt,
  Struck,
  Gunpoint,
  Phone,
  NoCharges,
  Bogus,
  Other,
  Count
};
struct Misconduct
{
  const char* text;
  int points;
  Area area;
};
inline const Misconduct& about(Kind k)
{
  static const Misconduct kList[] = {{"you killed someone who was no threat", 3, Area::Force},
                                     {"someone was run down and killed with your car", 3, Area::Driving},
                                     {"a prisoner in your custody was killed", 3, Area::Force},
                                     {"a bystander was hurt by you", 1, Area::Force},
                                     {"a bystander was struck by your car", 1, Area::Driving},
                                     {"you pointed your gun at someone who was filming you", 1, Area::Force},
                                     {"you took a witness's phone off them", 2, Area::Force},
                                     {"you booked someone with nothing to charge them with", 1, Area::Paperwork},
                                     {"a judge found nothing behind your charges", 1, Area::Paperwork},
                                     {"misconduct on duty", 1, Area::Force}};
  static_assert(sizeof(kList) / sizeof(kList[0]) == size_t(Kind::Count), "one row for each kind");
  const int i = int(k);
  return kList[i < 0 || i >= int(Kind::Count) ? int(Kind::Other) : i];
}
inline bool overForce(Kind k)
{
  return k == Kind::Killed || k == Kind::Hurt || k == Kind::RunOver || k == Kind::Struck;
}
inline bool death(Kind k)
{
  return k == Kind::Killed || k == Kind::RunOver || k == Kind::Prisoner;
}
// What an older career file only has as words.
inline Kind kindOf(const std::string& text)
{
  for (int i = 0; i < int(Kind::Other); ++i)
    if (text.rfind(about(Kind(i)).text, 0) == 0)
      return Kind(i);
  return text.rfind("a judge found nothing behind your charge", 0) == 0 ? Kind::Bogus : Kind::Other;
}

enum class Evidence
{
  Statement, // somebody's word
  Video,
  Judge,  // it's in the court's file
  Traced, // nobody saw it: it was worked out afterwards
  Count
};

// What you did afterwards, for or against you.
constexpr unsigned kMedics = 1, kLeft = 2, kAimed = 4, kExplained = 8, kBadge = 16;
constexpr unsigned kHurtYou = 32; // and before it: something had just hurt you
// What a body camera shows of it (footagerules.h). Without one nobody knows any of these.
constexpr unsigned kOnCamera = 64;
constexpr unsigned kProvoked = 128;  // they came at you, or at another officer, before it
constexpr unsigned kWarned = 256;    // you'd told them to drop it and put their hands up
constexpr unsigned kGaveUp = 512;    // their hands were up already
constexpr unsigned kGunfight = 1024; // somebody else was shooting, or fighting you: it wasn't meant for them
constexpr unsigned kResponding = 2048; // you were driving with your lights on
constexpr unsigned kCameraOff = 4096;  // you wear one, and it wasn't recording
constexpr unsigned kOtherCamera = 8192; // it's another officer's
constexpr unsigned kAllFacts = 16383;

// What can be seen on a video, second by second.
enum class Shot : char
{
  Start = 'b',     // them on the ground, you there
  Again = 'x',     // it happens to somebody else
  Weapon = 'g',    // your gun is out
  Medics = 'm',    // the ambulance is there
  Aimed = 'a',     // you aim at whoever films
  Explained = 't', // you tell them what happened
  Badge = 'n',     // you give your name and badge number
  Drove = 'v',     // you get into your car
  Left = 'l'       // and you're gone
};

struct Allegation
{
  long long id = 0, when = 0;
  Kind kind = Kind::Other;
  int points = 1;
  Evidence evidence = Evidence::Statement;
  int seconds = 0; // of video
  int people = 1;  // who came forward
  unsigned facts = 0;
  std::string footage; // "0b12m31l": seconds in, and what's seen then
  std::string by, where, what;
  std::string camera; // your body camera's, "-42c0d12m": seconds before (-) and after it
  std::string stills; // and the pictures from it, their files' names with a comma between
};

inline void film(Allegation* a, int second, Shot s)
{
  if (a->footage.size() < 60)
    a->footage += std::to_string(std::max(0, second)) + char(s);
}
inline std::vector<std::pair<int, Shot>> footage(const std::string& s)
{
  std::vector<std::pair<int, Shot>> out;
  for (size_t at = 0; at < s.size();)
  {
    size_t end = at;
    while (end < s.size() && s[end] >= '0' && s[end] <= '9')
      ++end;
    if (end == at || end >= s.size())
      break;
    out.push_back({std::atoi(s.c_str() + at), Shot(s[end])});
    at = end + 1;
  }
  return out;
}

// Somebody else comes forward about the same thing: the better evidence counts, and so does each of them.
inline void merge(Allegation* into, const Allegation& more)
{
  into->people += std::max(1, more.people);
  into->facts |= more.facts;
  if (into->camera.empty())
    into->camera = more.camera;
  if (into->stills.empty())
    into->stills = more.stills;
  const bool better = more.evidence == Evidence::Video && (into->evidence != Evidence::Video || more.seconds > into->seconds);
  if (better)
  {
    into->evidence = more.evidence;
    into->seconds = more.seconds;
    into->footage = more.footage;
    into->by = more.by;
  }
}

// ---- Kept in the career file ----
inline std::string plain(std::string s)
{
  for (char& c : s)
    if (c == '~' || c == '|' || c == '\n' || c == '\r')
      c = ' ';
  return s;
}
inline std::string write(const Allegation& a)
{
  std::string s;
  for (long long n : {a.id, a.when, (long long)a.kind, (long long)a.points, (long long)a.evidence, (long long)a.seconds,
                      (long long)a.people, (long long)a.facts})
    s += std::to_string(n) + "~";
  s += plain(a.footage) + "~" + plain(a.by) + "~" + plain(a.where) + "~" + plain(a.what);
  return a.camera.empty() && a.stills.empty() ? s : s + "~" + plain(a.camera) + "~" + plain(a.stills);
}
inline std::vector<std::string> cut(const std::string& s, char at)
{
  std::vector<std::string> out;
  size_t from = 0;
  for (size_t i = 0; i <= s.size(); ++i)
    if (i == s.size() || s[i] == at)
      out.push_back(s.substr(from, i - from)), from = i + 1;
  return out;
}
inline bool read(const std::string& s, Allegation* a)
{
  const std::vector<std::string> f = cut(s, '~');
  if (f.size() != 12 && f.size() != 14)
    return false;
  const auto n = [&](int i) { return std::atoll(f[size_t(i)].c_str()); };
  const auto within = [](long long v, int lo, int hi) { return int(std::max((long long)lo, std::min((long long)hi, v))); };
  a->id = n(0), a->when = n(1);
  a->kind = Kind(within(n(2), 0, int(Kind::Count) - 1));
  a->points = within(n(3), 1, 5);
  a->evidence = Evidence(within(n(4), 0, int(Evidence::Count) - 1));
  a->seconds = within(n(5), 0, 3600);
  a->people = within(n(6), 1, 50);
  a->facts = unsigned(within(n(7), 0, int(kAllFacts)));
  a->footage = f[8], a->by = f[9], a->where = f[10], a->what = f[11];
  if (f.size() == 14)
    a->camera = f[12], a->stills = f[13];
  return a->id != 0;
}

// ---- The hearing ----
constexpr int kWindow = 600;   // seconds on duty you have to turn up, from when the board sits
constexpr int kServed = 600;   // seconds on duty before a shift counts as served
constexpr int kCleanShifts = 5; // and a reprimand comes off

enum class Answer
{
  None, // no comment
  Admit,
  Justify,
  Deny,
  Absent // you never turned up
};
enum class Why
{
  Owned,       // you said so yourself
  Lied,        // you denied what the video (or the court's file) shows
  Believed,    // your word against theirs
  Disbelieved, // they were more, or better
  Reasonable,  // what you did afterwards speaks for you
  Unreasonable,
  Proven, // no answer needed
  Thin,   // not enough to go on
  NotThere
};
struct Finding
{
  bool sustained = false;
  float weight = 0.f;
  Why why = Why::Thin;
};

// What force was held against you before LPDFR could see a car as a weapon, or who drove into whom: it can't be told any more
// whether it was right, so it's dropped.
inline bool judgedTooSoon(const Allegation& a)
{
  return overForce(a.kind);
}

// Your camera shows a reason for it: they came at you, or it happened in the middle of a fight. (Not once they'd given up.)
inline bool cameraClears(const Allegation& a)
{
  return (a.facts & kOnCamera) && (a.facts & (kProvoked | kGunfight)) && !(a.facts & kGaveUp);
}
// How well it stands by itself, 0..100.
inline int strength(const Allegation& a)
{
  const int less = !cameraClears(a) ? 0 : a.facts & kProvoked ? 30 : 10;
  switch (a.evidence)
  {
  case Evidence::Video: return 75 + std::min(20, a.seconds / 2) - less;
  case Evidence::Judge: return 95;
  case Evidence::Traced: return 60 - less;
  default: return std::min(88, 42 + (death(a.kind) ? 14 : 0) + 12 * (a.people - 1)) - less; // (somebody did die)
  }
}
// What speaks for you, or against you.
inline int conduct(const Allegation& a)
{
  int c = 0;
  c += a.facts & kProvoked ? 60 : a.facts & (kHurtYou | kGunfight) ? 45 : 0;
  c += a.facts & kWarned ? 10 : 0;
  c += (a.facts & kResponding) && about(a.kind).area == Area::Driving ? 25 : 0;
  c -= a.facts & kGaveUp ? 45 : 0;
  c += a.facts & kMedics ? 20 : 0;
  c += a.facts & kExplained ? 10 : 0;
  c += a.facts & kBadge ? 5 : 0;
  c -= a.facts & kAimed ? 20 : 0;
  c -= a.facts & kLeft ? 20 : 0;
  return c;
}
// Internal Affairs plays your footage before anything else: a complaint it answers never gets to the board. For a death you
// have to have done right by them as well: warned them, or got them an ambulance.
inline bool closedByCamera(const Allegation& a)
{
  if (!cameraClears(a) || (a.facts & (kLeft | kAimed)) || !overForce(a.kind))
    return false;
  return !death(a.kind) || ((a.facts & kProvoked) && (a.facts & (kMedics | kWarned)));
}
// r in 0..1: how the board is that day. It only matters when it's close.
inline Finding weigh(const Allegation& a, Answer answer, float r)
{
  const float swing = (r - 0.5f) * 30.f, held = float(strength(a)) + swing;
  const float good = float(conduct(a)), points = float(a.points);
  const bool onRecord = a.evidence == Evidence::Video || a.evidence == Evidence::Judge || (a.facts & kOnCamera);
  switch (answer)
  {
  case Answer::Admit: return {true, points * 0.75f, Why::Owned};
  case Answer::Justify:
    if (35.f + good - points * 9.f + swing >= 45.f)
      return {false, 0.f, Why::Reasonable};
    return {true, points, Why::Unreasonable};
  case Answer::Deny:
    if (onRecord)
      return {true, points * 1.5f, Why::Lied};
    if (held < 50.f)
      return {false, 0.f, Why::Believed};
    return {true, points * 1.25f, Why::Disbelieved};
  case Answer::None:
    if (held < 45.f)
      return {false, 0.f, Why::Thin};
    return {true, points, Why::Proven};
  case Answer::Absent: return {true, points * 1.5f, Why::NotThere};
  }
  return {};
}

enum class Sanction
{
  None,
  Reprimand,
  Suspension,
  Demotion,
  Dismissal
};
struct Past
{
  int reprimands = 0;
  int probation = 0;         // shifts of it left
  bool finalWarning = false;
  bool mayDismiss = true;    // lpdfr.ini career_dismissal
};
inline Sanction sanction(const std::vector<Allegation>& all, const std::vector<Finding>& found, const Past& past)
{
  float total = 0.f;
  bool any = false, killed = false;
  for (size_t i = 0; i < all.size() && i < found.size(); ++i)
    if (found[i].sustained)
    {
      any = true;
      total += found[i].weight;
      killed = killed || death(all[i].kind);
    }
  if (!any)
    return Sanction::None;
  total += 0.5f * float(std::min(past.reprimands, 4)) + (past.probation > 0 ? 1.f : 0.f);
  if (past.finalWarning && past.mayDismiss && (total >= 4.f || killed))
    return Sanction::Dismissal;
  if (total >= 5.f)
    return Sanction::Demotion;
  return total >= 2.3f || killed ? Sanction::Suspension : Sanction::Reprimand;
}

struct Terms
{
  int points = 0;    // off your record
  int minutes = 0;   // before you may start another shift
  int probation = 0; // shifts served without what's withheld
  int hold = 0;      // shifts served without a promotion
};
inline Terms terms(Sanction s, int suspendedBefore)
{
  switch (s)
  {
  case Sanction::Reprimand: return {50, 0, 0, 2};
  case Sanction::Suspension: return {200, 10 + 5 * std::max(0, std::min(4, suspendedBefore)), 3, 3};
  case Sanction::Demotion: return {200, 15 + 5 * std::max(0, std::min(3, suspendedBefore)), 5, 5};
  case Sanction::Dismissal: return {0, 15, 0, 0};
  default: return {};
  }
}

// What's withheld while you're on probation, by what the misconduct was about. A demotion takes every special unit.
inline unsigned bit(Kit k)
{
  return 1u << int(k);
}
inline unsigned bit(Cert c)
{
  return 1u << int(c);
}
inline unsigned kitsOf(Area a)
{
  unsigned m = 0;
  switch (a)
  {
  case Area::Force: return bit(Kit::Swat) | bit(Kit::K9) | bit(Kit::K9Partner);
  case Area::Driving:
    m = bit(Kit::Pit) | bit(Kit::Spikes);
    for (int i = 0; i < careerrules::kUndercover; ++i)
      m |= bit(careerrules::undercover(i));
    return m;
  case Area::Paperwork: return bit(Kit::PlateReader);
  }
  return m;
}
inline unsigned certsOf(Area a)
{
  return a == Area::Force ? bit(Cert::Tactical) | bit(Cert::Negotiator) : a == Area::Driving ? bit(Cert::Pursuit) : bit(Cert::Investigator);
}
struct Withheld
{
  unsigned kits = 0, certs = 0;
};
inline Withheld withheld(Sanction s, const std::vector<Allegation>& all, const std::vector<Finding>& found)
{
  Withheld w;
  if (s != Sanction::Suspension && s != Sanction::Demotion)
    return w;
  for (size_t i = 0; i < all.size() && i < found.size(); ++i)
    if (found[i].sustained)
      w.kits |= kitsOf(about(all[i].kind).area), w.certs |= certsOf(about(all[i].kind).area);
  if (s == Sanction::Demotion)
    w.kits |= kitsOf(Area::Force) | kitsOf(Area::Driving) | bit(Kit::Air) | bit(Kit::Roadblock);
  return w;
}

// This many points and the board sits; on probation anything at all is enough.
inline bool caseOpens(int points, int probation)
{
  return points >= (probation > 0 ? 1 : careerrules::kHearingAt);
}
} // namespace iarules
