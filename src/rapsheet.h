#pragma once

// The people who stay between shifts: their history, whether they are wanted or locked up, and who turns up again.
// Plain logic with no game calls (criminals.cpp does the game side). Times are seconds since 1970.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace rapsheet
{
enum class Status
{
  Free,
  Wanted, // got away: a BOLO is out
  Jailed, // until `until`
  Dead
};

struct Entry
{
  long long when = 0;
  std::string text;
};

struct Person
{
  uint32_t id = 0;
  uint64_t model = 0; // their ped model, so they look the same when they turn up
  std::string first, last, license, warrant, desc, district;
  int age = 30, day = 1, month = 1, trait = 0, nerve = 50, attitude = 0;
  bool armed = false;
  bool named = false; // you know who they are (a BOLO on someone you never identified goes by description)
  Status status = Status::Free;
  int arrests = 0, priors = 0, escapes = 0, meetings = 0, severity = 0;
  long long lastSeen = 0;
  long long until = 0; // jailed: out then; otherwise they aren't seen again before this
  long long wantedSince = 0;
  std::string look; // what they wore and looked like when last seen, in words
  std::string car;  // what they got away in ("White Buffalo, plate AH3 76Y")
  uint32_t outfit = 0; // the same clothes, kept by the game while it runs (not in the file)
  std::vector<Entry> history;
};

constexpr long long kWantedLapses = 14 * 24 * 3600; // a BOLO nobody acts on is dropped after two weeks
constexpr size_t kHistory = 12;
constexpr size_t kPeople = 80;

inline void note(Person& p, long long now, const std::string& text)
{
  p.history.push_back({now, text});
  if (p.history.size() > kHistory)
    p.history.erase(p.history.begin(), p.history.end() - kHistory);
}

// How long a sentence keeps them off the street: severity 1..10, r in 0..1.
inline long long jailSeconds(int severity, float r)
{
  const long long lo = severity <= 2 ? 20 * 60 : severity <= 5 ? 60 * 60 : severity <= 8 ? 3 * 3600 : 8 * 3600;
  return lo + (long long)(double(lo) * std::max(0.f, std::min(1.f, r)));
}

inline void escaped(Person& p, long long now, int severity, long long delay, const std::string& district)
{
  if (p.status != Status::Wanted)
    p.wantedSince = now;
  p.status = Status::Wanted;
  ++p.escapes;
  p.severity = std::max(p.severity, std::max(1, severity));
  p.lastSeen = now;
  p.until = now + delay;
  p.district = district;
  note(p, now, "Got away from you in " + district);
}

inline void arrested(Person& p, long long now, int severity, long long jail, const std::string& charges)
{
  p.status = Status::Jailed;
  ++p.arrests;
  ++p.priors;
  p.severity = 0;
  p.wantedSince = 0;
  p.warrant.clear();
  p.lastSeen = now;
  p.until = now + jail;
  note(p, now, "Arrested: " + charges);
}

// Sentences end and old BOLOs lapse.
inline void refresh(Person& p, long long now)
{
  if (p.status == Status::Jailed && now >= p.until)
  {
    p.status = Status::Free;
    note(p, p.until, "Released from custody");
  }
  else if (p.status == Status::Wanted && now - p.wantedSince > kWantedLapses)
  {
    p.status = Status::Free;
    p.warrant.clear();
    p.severity = 0;
    note(p, now, "BOLO lapsed");
  }
}

inline int weight(const Person& p, long long now)
{
  if (p.model == 0 || now < p.until || p.status == Status::Jailed || p.status == Status::Dead)
    return 0;
  if (p.status == Status::Wanted)
    return 5;
  return p.arrests > 0 ? 2 : 1;
}

// Who turns up next, r in 0..1 (-1: nobody can).
inline int pick(const std::vector<Person>& people, long long now, float r)
{
  int total = 0;
  for (const Person& p : people)
    total += weight(p, now);
  if (total == 0)
    return -1;
  int at = std::min(total - 1, int(std::max(0.f, r) * float(total)));
  for (size_t i = 0; i < people.size(); ++i)
  {
    at -= weight(people[i], now);
    if (at < 0)
      return int(i);
  }
  return -1;
}

// Too many on file: the dead go first, then the free and longest unseen, then the jailed, the wanted last.
inline void prune(std::vector<Person>& people, size_t max = kPeople)
{
  auto rank = [](const Person& p) {
    return p.status == Status::Dead ? 0 : p.status == Status::Free ? 1 : p.status == Status::Jailed ? 2 : 3;
  };
  while (people.size() > max)
  {
    auto worst = std::min_element(people.begin(), people.end(), [&](const Person& a, const Person& b) {
      return rank(a) != rank(b) ? rank(a) < rank(b) : a.lastSeen < b.lastSeen;
    });
    people.erase(worst);
  }
}

// What they say when they recognise you (nullptr: they don't remember you). r in 0..1.
inline const char* memoryLine(const Person& p, float r)
{
  static const char* const kArrested[] = {"You again. Last time you put me in cuffs.",
                                          "I did my time because of you, officer.",
                                          "Oh, great. My favorite cop."};
  static const char* const kEscaped[] = {"Thought I'd lost you for good.", "You couldn't keep up last time.",
                                         "Look, about the other day... I panicked."};
  static const char* const kMet[] = {"Hey, I remember you.", "We've talked before, haven't we?",
                                     "You again? I've been behaving."};
  const int i = std::min(2, int(std::max(0.f, r) * 3.f));
  if (p.escapes > 0 && p.status == Status::Wanted)
    return kEscaped[i];
  if (p.arrests > 0)
    return kArrested[i];
  if (p.meetings > 0)
    return kMet[i];
  return nullptr;
}

// How likely a wanted person bolts when you get close.
inline float fleeChance(const Person& p)
{
  if (p.status != Status::Wanted)
    return 0.f;
  float c = 0.4f + (p.nerve < 35 ? 0.2f : 0.f) + 0.1f * float(std::min(p.escapes, 3));
  return std::min(0.8f, c);
}

// ---- The file ----
inline std::string clean(std::string s)
{
  for (char& c : s)
    if (c == '|' || c == '\n' || c == '\r')
      c = ' ';
  return s;
}

inline std::string serialize(const std::vector<Person>& people)
{
  std::string out;
  char buf[512];
  for (const Person& p : people)
  {
    std::snprintf(buf, sizeof(buf), "P|%u|%llu|", p.id, (unsigned long long)p.model);
    out += buf;
    for (const std::string* s : {&p.first, &p.last, &p.license, &p.warrant, &p.desc, &p.district})
      out += clean(*s) + "|";
    std::snprintf(buf, sizeof(buf), "%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%lld|%lld|%lld\n", p.age, p.day,
                  p.month, p.trait, p.nerve, p.attitude, p.armed ? 1 : 0, p.named ? 1 : 0, int(p.status), p.arrests,
                  p.priors, p.escapes, p.meetings, p.severity, p.lastSeen, p.until, p.wantedSince);
    out += buf;
    if (!p.look.empty() || !p.car.empty()) // (a line of its own: older versions skip it)
      out += "L|" + clean(p.look) + "|" + clean(p.car) + "\n";
    for (const Entry& e : p.history)
    {
      std::snprintf(buf, sizeof(buf), "H|%lld|", e.when);
      out += buf + clean(e.text) + "\n";
    }
  }
  return out;
}

inline std::vector<std::string> split(const std::string& s, char sep)
{
  std::vector<std::string> out;
  size_t from = 0;
  for (size_t at; (at = s.find(sep, from)) != std::string::npos; from = at + 1)
    out.push_back(s.substr(from, at - from));
  out.push_back(s.substr(from));
  return out;
}

// Lines it can't make sense of are skipped.
inline std::vector<Person> parse(const std::string& text)
{
  std::vector<Person> out;
  bool open = false;
  for (std::string line : split(text, '\n'))
  {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const std::vector<std::string> f = split(line, '|');
    auto num = [&](size_t i) { return std::strtoll(f[i].c_str(), nullptr, 10); };
    if (f[0] == "P")
    {
      open = f.size() == 26;
      if (!open)
        continue;
      Person p;
      p.id = uint32_t(num(1));
      p.model = std::strtoull(f[2].c_str(), nullptr, 10);
      p.first = f[3], p.last = f[4], p.license = f[5], p.warrant = f[6], p.desc = f[7], p.district = f[8];
      p.age = int(num(9)), p.day = int(num(10)), p.month = int(num(11)), p.trait = int(num(12));
      p.nerve = int(num(13)), p.attitude = int(num(14)), p.armed = num(15) != 0, p.named = num(16) != 0;
      p.status = Status(std::max(0ll, std::min(3ll, num(17))));
      p.arrests = int(num(18)), p.priors = int(num(19)), p.escapes = int(num(20)), p.meetings = int(num(21));
      p.severity = int(num(22)), p.lastSeen = num(23), p.until = num(24), p.wantedSince = num(25);
      out.push_back(p);
    }
    else if (f[0] == "L" && f.size() >= 3 && open)
      out.back().look = f[1], out.back().car = f[2];
    else if (f[0] == "H" && f.size() >= 3 && open)
      out.back().history.push_back({num(1), f[2]});
  }
  return out;
}
}
