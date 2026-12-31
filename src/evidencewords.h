#pragma once

// How evidence is put on the screen (evidencepages.cpp): how strong a case is in one word and four blocks, times, and which
// of the things that come in are told together. Plain logic with no game calls.

#include "evidencerules.h"
#include "rowart.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace evidencewords
{
// ---- How strong (evidencerules::Level) ----
inline int grade(int strength) // 0 nothing, 1 thin to 4 airtight
{
  return int(evidencerules::level(strength));
}
inline const char* word(int strength)
{
  return evidencerules::levelName(evidencerules::level(strength));
}
inline uint32_t color(int strength)
{
  static constexpr uint32_t k[] = {0xA9B6C8FF, 0xFF6A5AFF, 0xFFC43DFF, 0x4BE38AFF, 0x5CC8FFFF};
  return k[grade(strength)];
}
// What it comes to in court.
inline const char* outlook(int strength)
{
  static constexpr const char* k[] = {"A judge will throw this out", "A judge would most likely throw this out", "This could go either way in court",
                                      "This should hold up in court", "Hard to argue with in court"};
  return k[grade(strength)];
}
constexpr int kFrom[] = {0, evidencerules::kFair, evidencerules::kStrong, evidencerules::kAirtight, 100}; // where the bar's blocks begin
// 0 to 1 over the bar's four blocks: each word has one, so where the bar ends says the word.
inline float filled(int strength)
{
  const int s = std::max(0, std::min(100, strength)), g = std::max(0, grade(s) - 1);
  return (float(g) + float(s - kFrom[g]) / float(kFrom[g + 1] - kFrom[g])) / 4.f;
}

// ---- Kinds ----
inline int icon(evidencerules::Kind k)
{
  using evidencerules::Kind;
  switch (k)
  {
  case Kind::Gun: return rowart::kGun;
  case Kind::Blade: return rowart::kBlade;
  case Kind::Weapon: return rowart::kClub;
  case Kind::Casing: return rowart::kCasing;
  case Kind::Drugs: return rowart::kPill;
  case Kind::Stolen: return rowart::kBox;
  case Kind::Tool: return rowart::kTool;
  case Kind::Item: return rowart::kBag;
  case Kind::Blood: return rowart::kDrop;
  case Kind::Touch: return rowart::kCup;
  case Kind::Swab: return rowart::kSwab;
  case Kind::Trace: return rowart::kPhoto;
  case Kind::Statement: return rowart::kSaid;
  case Kind::Confession: return rowart::kAdmitted;
  case Kind::Video: return rowart::kFilm;
  case Kind::Officer: return rowart::kBadge;
  case Kind::Test: return rowart::kGauge;
  case Kind::Record: return rowart::kPaper;
  case Kind::Count: break;
  }
  return rowart::kBag;
}
// What goes on file by itself: no notice for that alone, unless it makes another word of the case.
inline bool quiet(evidencerules::Kind k)
{
  using evidencerules::Kind;
  return k == Kind::Video || k == Kind::Officer || k == Kind::Record || k == Kind::Test || k == Kind::Swab;
}

// ---- Times ----
inline std::string clock(double seconds) // "1:05"
{
  const int s = std::max(0, int(seconds + 0.5));
  char b[24];
  std::snprintf(b, sizeof(b), "%d:%02d", s / 60, s % 60);
  return b;
}

// ---- What has come in, told together ----
struct Thing
{
  int id = 0;
  std::string what, where;
  int icon = 0;
  bool quiet = false;
};
struct Notice
{
  int folder = 0; // 0: nobody's yet
  bool lab = false;
  std::vector<Thing> things;
  int from = -1, to = -1; // the case before and after (-1: no charges)
  double first = 0, last = 0;
};

// The same thing more than once is one line: "Casing (3)".
inline std::vector<Thing> together(const std::vector<Thing>& all)
{
  std::vector<Thing> out;
  std::vector<int> times;
  for (const Thing& t : all)
  {
    size_t i = 0;
    while (i < out.size() && out[i].what != t.what)
      ++i;
    if (i == out.size())
      out.push_back(t), times.push_back(0);
    else if (out[i].where != t.where)
      out[i].where.clear();
    ++times[i];
  }
  for (size_t i = 0; i < out.size(); ++i)
    if (times[i] > 1)
      out[i].what += " (" + std::to_string(times[i]) + ")";
  return out;
}

inline bool worth(const Notice& n)
{
  if (n.things.empty())
    return false;
  for (const Thing& t : n.things)
    if (!t.quiet)
      return true;
  return n.to >= 0 && (n.from < 0 || grade(n.from) != grade(n.to));
}

class Notices
{
public:
  static constexpr double kGather = 0.8, kLongest = 3.0; // seconds: this long after the last one, and no longer after the first
  static constexpr size_t kMost = 4;

  void came(int folder, const Thing& t, bool lab, int from, int to, double now)
  {
    for (Notice& n : all_)
      if (n.folder == folder && n.lab == lab)
      {
        for (const Thing& o : n.things)
          if (o.id == t.id)
            return;
        n.things.push_back(t);
        n.to = to, n.last = now;
        return;
      }
    Notice n;
    n.folder = folder, n.lab = lab, n.things = {t}, n.from = from, n.to = to, n.first = n.last = now;
    all_.push_back(n);
    if (all_.size() > kMost)
      all_.erase(all_.begin());
  }
  void stands(int folder, int strength) // meanwhile
  {
    for (Notice& n : all_)
      if (n.folder == folder)
        n.to = strength;
  }
  // The next one nothing has been added to for a moment.
  bool next(double now, Notice* out)
  {
    for (size_t i = 0; i < all_.size(); ++i)
    {
      if (now - all_[i].last < kGather && now - all_[i].first < kLongest)
        continue;
      const Notice n = all_[i];
      all_.erase(all_.begin() + std::ptrdiff_t(i));
      if (worth(n))
      {
        *out = n;
        return true;
      }
      --i;
    }
    return false;
  }
  // More of what's on the screen: it goes with that.
  bool take(int folder, bool lab, Notice* out)
  {
    for (size_t i = 0; i < all_.size(); ++i)
      if (all_[i].folder == folder && all_[i].lab == lab)
      {
        *out = all_[i];
        all_.erase(all_.begin() + std::ptrdiff_t(i));
        return true;
      }
    return false;
  }
  void drop(int folder)
  {
    all_.erase(std::remove_if(all_.begin(), all_.end(), [folder](const Notice& n) { return n.folder == folder; }), all_.end());
  }
  void clear() { all_.clear(); }
  bool empty() const { return all_.empty(); }
  size_t size() const { return all_.size(); }

private:
  std::vector<Notice> all_;
};
} // namespace evidencewords
