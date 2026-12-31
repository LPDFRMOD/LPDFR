#pragma once

// Ranks, certifications, commendations and disciplinary hearings as numbers. Plain logic with no game calls
// (career.cpp does the game side).

#include <algorithm>

namespace careerrules
{
struct Sheet
{
  int arrests = 0, citations = 0, warnings = 0, callouts = 0, stops = 0, pursuits = 0, shifts = 0;
  int bolo = 0, assists = 0, commendations = 0;
  int bonus = 0, penalty = 0; // points for courses and stolen cars found, and those hearings took
};
constexpr int kCourse = 40, kStolenCar = 10; // into the bonus

inline int xp(const Sheet& s)
{
  const int earned = s.arrests * 10 + s.citations * 3 + s.warnings * 2 + s.callouts * 8 + s.pursuits * 6 + s.stops +
                     s.bolo * 25 + s.assists * 20 + s.commendations * 30 + s.bonus;
  return std::max(0, earned - s.penalty);
}

struct Rank
{
  const char* name;
  int xp, shifts;
};
constexpr int kRanks = 7;
inline const Rank& rank(int i)
{
  static const Rank k[kRanks] = {{"Probationary Officer", 0, 0}, {"Officer", 150, 2},   {"Senior Officer", 500, 5},
                                 {"Corporal", 1100, 9},          {"Sergeant", 2200, 15}, {"Lieutenant", 4000, 25},
                                 {"Captain", 7000, 40}};
  return k[std::max(0, std::min(kRanks - 1, i))];
}

inline int rankFor(int points, int shifts)
{
  int r = 0;
  while (r + 1 < kRanks && points >= rank(r + 1).xp && shifts >= rank(r + 1).shifts)
    ++r;
  return r;
}

// Points to take so that someone of rank `r` drops one rank (0 when there's none to drop to).
inline int demotion(const Sheet& s, int r)
{
  return r <= 0 ? 0 : std::max(0, xp(s) - rank(r).xp + 1);
}

enum class Cert
{
  Pursuit,     // three units join your pursuits
  Negotiator,  // suspects give up at gunpoint more often
  Tactical,    // your SWAT officers shoot better
  Investigator, // your cases are thrown out less often
  Count
};
struct Course
{
  const char* name;
  const char* gives;
  int rank, arrests, callouts, pursuits;
};
inline const Course& course(Cert c)
{
  static const Course k[] = {
      {"Pursuit Driving", "Three units join your pursuits instead of two.", 1, 0, 0, 8},
      {"Crisis Negotiation", "Suspects give up at gunpoint more often.", 2, 20, 0, 0},
      {"Tactical Operations", "Your SWAT officers shoot more accurately.", 3, 0, 30, 0},
      {"Investigations", "Your court cases are thrown out half as often.", 2, 15, 10, 0}};
  return k[int(c) % int(Cert::Count)];
}
inline bool eligible(Cert c, const Sheet& s, int r)
{
  const Course& k = course(c);
  return r >= k.rank && s.arrests >= k.arrests && s.callouts >= k.callouts && s.pursuits >= k.pursuits;
}

// ---- Equipment and units you're given as you go ----
// Each opens once your record has enough of one thing, and is yours for good; a hearing can withhold it for a while. The
// undercover cars go by your rank, as the marked ones do (carranks.h): lose the rank and they're gone.
enum class Kit
{
  PlateReader,
  Spikes,
  Pit,
  Roadblock,
  K9,
  Air,
  Swat,
  // The undercover cars, in the order of kUndercoverCars (undercover_cars.inc). New kit goes after them: the career file
  // keeps what's unlocked by these places.
  Undercover,
  K9Partner = Undercover + 8,
  Count
};
constexpr int kUndercover = int(Kit::K9Partner) - int(Kit::Undercover);
constexpr Kit undercover(int i)
{
  return Kit(int(Kit::Undercover) + (i < 0 ? 0 : i >= kUndercover ? kUndercover - 1 : i));
}
constexpr bool isUndercover(Kit k)
{
  return int(k) >= int(Kit::Undercover) && int(k) < int(Kit::Undercover) + kUndercover;
}
struct Issue
{
  const char* name;
  const char* gives;
  int Sheet::* stat;
  int need;
  const char* unit; // what is counted, more than one of them
  int rank = -1;    // the undercover cars: open to this rank and up, whatever the record says
};
inline const Issue& issue(Kit k)
{
  static const Issue kList[] = {
      {"Plate reader", "Comes on with the radar: reads the plates around your car and tells you about stolen cars and wanted owners.",
       &Sheet::stops, 10, "stops"},
      {"Spike strips", "Lay one where you stand, or have a unit lay one ahead of the suspect.", &Sheet::pursuits, 3, "pursuits"},
      {"PIT maneuver", "Dispatch hears your requests to spin a suspect's car out.", &Sheet::pursuits, 6, "pursuits"},
      {"Roadblocks", "Two units block the road ahead of the suspect.", &Sheet::pursuits, 10, "pursuits"},
      {"K9 unit", "A handler and a police dog: sniffs cars for drugs and runs down suspects on foot.", &Sheet::arrests, 10, "arrests"},
      {"Air support", "A police helicopter when you ask for one. Dispatch still sends it by itself to look for a suspect who got out of sight.",
       &Sheet::pursuits, 15, "pursuits"},
      {"SWAT", "A van of four armed tactical officers when you ask for them.", &Sheet::callouts, 20, "calls"},
      {"Undercover Stanier", "An unmarked sedan, its lights behind the glass.", &Sheet::shifts, 0, "shifts", 1},
      {"Undercover Lowline", "An unmarked sedan with lights in the grille and the rear bumper.", &Sheet::shifts, 0, "shifts", 2},
      {"Undercover Montagne", "An unmarked SUV with lights in the grille.", &Sheet::shifts, 0, "shifts", 2},
      {"Undercover Buffalo", "A quick unmarked sedan with lights in the grille and the rear bumper.", &Sheet::shifts, 0, "shifts", 3},
      {"Undercover Landstalker", "A big unmarked SUV with lights in the grille and the bumper.", &Sheet::shifts, 0, "shifts", 3},
      {"Undercover Granger", "A big unmarked SUV with lights in the grille and down its sides.", &Sheet::shifts, 0, "shifts", 4},
      {"Undercover Bison 1800", "An unmarked pickup truck with lights all round.", &Sheet::shifts, 0, "shifts", 4},
      {"Undercover Gauntlet", "An unmarked muscle car with lights all round: the fastest of them.", &Sheet::shifts, 0, "shifts", 5},
      {"K9 partner", "Your own police dog: it rides with you, sniffs out drugs and brings runners down. Turn it on in Settings, or ask "
                     "for it under Backup and units.",
       &Sheet::arrests, 15, "arrests"}};
  static_assert(sizeof(kList) / sizeof(kList[0]) == size_t(Kit::Count), "one row for each kit");
  return kList[int(k) % int(Kit::Count)];
}
inline bool reached(Kit k, const Sheet& s, int rankNow)
{
  const Issue& i = issue(k);
  if (i.rank >= 0)
    return rankNow >= i.rank;
  return s.*(i.stat) >= i.need;
}

struct Award
{
  const char* key;
  const char* title;
  int Sheet::* stat;
  int need;
};
constexpr int kAwards = 10;
inline const Award& award(int i)
{
  static const Award k[kAwards] = {{"arrest1", "First Arrest", &Sheet::arrests, 1},
                                   {"arrest25", "25 Arrests", &Sheet::arrests, 25},
                                   {"arrest100", "Centurion: 100 Arrests", &Sheet::arrests, 100},
                                   {"calls25", "Dependable: 25 Calls", &Sheet::callouts, 25},
                                   {"chase15", "Never Let Go: 15 Pursuits", &Sheet::pursuits, 15},
                                   {"bolo1", "Sharp Eye: BOLO Apprehension", &Sheet::bolo, 1},
                                   {"bolo10", "Manhunter: 10 BOLO Apprehensions", &Sheet::bolo, 10},
                                   {"assist1", "Backed a Brother Officer", &Sheet::assists, 1},
                                   {"assist10", "Meritorious Service: 10 Assists", &Sheet::assists, 10},
                                   {"shift20", "20 Shifts Served", &Sheet::shifts, 20}};
  return k[std::max(0, std::min(kAwards - 1, i))];
}

// ---- Discipline ----
constexpr int kHearingAt = 3; // this many points of misconduct and there's a hearing

// Someone you hurt or killed: does it count against you? level: what's been dealt with already (1 an injury, 2 a death).
// justified: hostile or armed just now. involved: a suspect, or someone you're dealing with. hurtFor: seconds since the
// injury was first seen.
enum class Finding
{
  Nothing, // dealt with before
  Settled, // no case: never brought up again (it was, as a "bystander", once the call was over)
  Wait,    // too early to say: who swung first comes out a moment later
  Report
};
constexpr double kLookAgain = 5.0;
inline Finding judge(bool dead, int level, bool justified, bool involved, double hurtFor)
{
  if (level >= (dead ? 2 : 1))
    return Finding::Nothing;
  if (dead)
    return justified ? Finding::Settled : Finding::Report;
  if (justified || involved)
    return Finding::Settled;
  return hurtFor < kLookAgain ? Finding::Wait : Finding::Report;
}

// A transfer is approved, r in 0..1: a clean record almost always, reprimands count against you.
inline bool transferApproved(int rankNow, int reprimands, float r)
{
  const float chance = 0.85f + 0.03f * float(rankNow) - 0.2f * float(reprimands);
  return r < std::max(0.1f, std::min(0.98f, chance));
}
}
