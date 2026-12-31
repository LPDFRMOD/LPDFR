#pragma once

// The XP bar of career mode as numbers and words: what was earned and what for, what the bar says, and how it fills, rolls
// over at a promotion and waits when it isn't the moment. Nothing of the game in here (xpbar.cpp draws it).
//
// It shows what career.cpp counts and keeps no count of its own: what's still to be shown is always the difference to that,
// so nothing gets lost on the way and every fill ends on the true number.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "careerrules.h"

namespace xprules
{
using careerrules::Sheet;

// ---- What it was for ----
enum class For // (the order they're named in)
{
  Bolo,
  Arrest,
  Call,
  Pursuit,
  Assist,
  Commendation,
  Course,
  StolenCar,
  Citation,
  Warning,
  Stop,
  Case,
  Hearing, // the only way down
  Count
};
constexpr int kFor = int(For::Count);

struct Reason
{
  const char* one;
  const char* many;
  int Sheet::* stat; // none: it's in the bonus or the penalty
};
inline const Reason& reason(For f)
{
  static const Reason k[] = {{"BOLO arrest", "%d BOLO arrests", &Sheet::bolo},
                             {"Arrest", "%d arrests", &Sheet::arrests},
                             {"Call", "%d calls", &Sheet::callouts},
                             {"Pursuit", "%d pursuits", &Sheet::pursuits},
                             {"Assist", "%d assists", &Sheet::assists},
                             {"Commendation", "%d commendations", &Sheet::commendations},
                             {"Course", "%d courses", nullptr},
                             {"Stolen car", "%d stolen cars", nullptr},
                             {"Citation", "%d citations", &Sheet::citations},
                             {"Warning", "%d warnings", &Sheet::warnings},
                             {"Stop", "%d stops", &Sheet::stops},
                             {"Strong case", "%d strong cases", nullptr},
                             {"Hearing", "%d hearings", nullptr}};
  static_assert(sizeof(k) / sizeof(k[0]) == size_t(kFor), "one row for each reason");
  return k[std::max(0, std::min(kFor - 1, int(f)))];
}

// Somebody convicted on a strong case (court.cpp): into the bonus, as a course (40) and a stolen car (10) are.
constexpr int kStrongCase = 5;

// How many of each.
struct Gain
{
  int n[kFor] = {};
  void add(const Gain& g)
  {
    for (int i = 0; i < kFor; ++i)
      n[i] += g.n[i];
  }
};

// What came in between two looks at the record. CASES: how many strong ones of it (the bonus alone doesn't tell).
inline Gain between(const Sheet& before, const Sheet& now, int cases = 0)
{
  Gain g;
  if (careerrules::xp(now) < careerrules::xp(before)) // (a dismissal empties the whole record)
  {
    g.n[int(For::Hearing)] = 1;
    return g;
  }
  for (int i = 0; i < kFor; ++i)
    if (int Sheet::* const stat = reason(For(i)).stat)
      g.n[i] = std::max(0, now.*stat - before.*stat);
  int bonus = std::max(0, now.bonus - before.bonus);
  cases = std::max(0, std::min(cases, bonus / kStrongCase));
  bonus -= cases * kStrongCase;
  g.n[int(For::Case)] = cases;
  g.n[int(For::Course)] = bonus / careerrules::kCourse;
  g.n[int(For::StolenCar)] = bonus % careerrules::kCourse / careerrules::kStolenCar;
  return g;
}

inline std::string counted(std::string text, int n) // N in the place of its %d
{
  return text.replace(text.find("%d"), 2, std::to_string(n));
}

// "BOLO arrest", "2 citations", "Stop": three at most. LOST: it went down.
inline std::vector<std::string> whatFor(Gain g, bool lost)
{
  std::vector<std::string> out;
  if (lost)
    return {reason(For::Hearing).one};
  int& arrests = g.n[int(For::Arrest)];
  arrests -= std::min(arrests, g.n[int(For::Bolo)]); // (each of those is an arrest as well)
  for (int i = 0; i < int(For::Hearing) && out.size() < 3; ++i)
    if (g.n[i] == 1)
      out.push_back(reason(For(i)).one);
    else if (g.n[i] > 1)
      out.push_back(counted(reason(For(i)).many, g.n[i]));
  return out;
}

// ---- Where you stand ----
struct Standing
{
  int xp = 0, shifts = 0, rank = 0;
  int hold = 0; // shifts the board gives you no promotion for
};

// How far XP is through a rank, 0 to 1.
inline double part(double xp, int rank)
{
  if (rank + 1 >= careerrules::kRanks)
    return 1.0;
  const double from = careerrules::rank(rank).xp, to = careerrules::rank(rank + 1).xp;
  return std::max(0.0, std::min(1.0, (xp - from) / (to - from)));
}

inline std::string thousands(int n)
{
  std::string s = std::to_string(std::abs(n));
  for (int i = int(s.size()) - 3; i > 0; i -= 3)
    s.insert(size_t(i), ",");
  return n < 0 ? "-" + s : s;
}

inline std::string amount(int n, bool gained = false) // "315 XP", "+25 XP"
{
  const std::string s = (gained && n > 0 ? "+" : "") + thousands(n);
  return s + " XP";
}

struct Words
{
  std::string rank; // "Officer"
  std::string have; // "315 XP"
  std::string next; // "185 XP to Senior Officer"
};
// XP and RANK as they're shown at this moment, on their way to S. ROLLS: the next rank is about to be there.
inline Words words(int xp, int rank, const Standing& s, bool rolls)
{
  Words w;
  w.rank = careerrules::rank(rank).name;
  w.have = amount(xp);
  if (rank + 1 >= careerrules::kRanks)
  {
    w.next = "The top rank";
    return w;
  }
  const careerrules::Rank& to = careerrules::rank(rank + 1);
  const int shifts = to.shifts - s.shifts;
  if (xp < to.xp)
    w.next = thousands(to.xp - xp) + " XP to " + to.name;
  else if (rolls)
    w.next = to.name;
  // Enough of it, and still not promoted: what else it takes.
  else if (s.hold > 0 && s.hold >= shifts)
    w.next = s.hold == 1 ? std::string("No promotion for 1 more shift") : counted("No promotion for %d more shifts", s.hold);
  else if (shifts > 0)
    w.next = shifts == 1 ? std::string("1 more shift to ") + to.name : std::to_string(shifts) + " more shifts to " + to.name;
  else
    w.next = to.name;
  return w;
}

// ---- The bar ----
constexpr double kIn = 0.22, kOut = 0.35, kGone = 0.15; // s: it comes, it goes, it makes room for something
constexpr double kCalm = 0.8;    // s it has been the moment for it, before it comes
constexpr double kGather = 0.3;  // s after the last of it came in: what belongs together comes as one
constexpr double kDwell = 0.65;  // s the "+25 XP" stands under the bar, to be read...
constexpr double kRise = 0.50;   // ... and takes to float up into it
constexpr double kLook = 0.50;   // s to see the old rank, when only the rank changes
constexpr double kFlash = 0.45;  // s it stands full before the next rank begins
constexpr double kStays = 1.9, kStaysMade = 2.7; // s once all of it is in; after a promotion
constexpr double kGap = 0.5;     // s between two frames: that was a pause, and nobody saw anything
constexpr double kTick = 1.0 / 240.0;

inline double easeOut(double u)
{
  u = 1.0 - std::max(0.0, std::min(1.0, u));
  return 1.0 - u * u * u;
}
inline double easeInOut(double u)
{
  u = std::max(0.0, std::min(1.0, u));
  return u * u * (3.0 - 2.0 * u);
}

class Bar
{
public:
  // You stand here, and there's nothing to show for it.
  void start(const Standing& s)
  {
    *this = Bar();
    truth_ = goal_ = before_ = s;
    cur_ = at(s);
  }
  // You stand here now; G is what for, since the last time.
  void tell(const Standing& s, const Gain& g)
  {
    if (s.xp != truth_.xp || s.rank != truth_.rank)
      since_ = 0;
    truth_ = s;
    waiting_.add(g);
    if (!owed())
      waiting_ = Gain();
  }
  // DT seconds on. MAY: this is the moment for it. ONSTOP: a traffic stop has just begun, and that alone (1 XP) can wait
  // for what comes of it.
  void step(double dt, bool may, bool onStop)
  {
    if (!(dt > 0) || dt > kGap)
      return;
    for (; dt > 1e-9; dt -= kTick) // (the same whatever the frame rate)
      tick(std::min(dt, kTick), may, onStop);
  }

  // It says this rank, or won't: the card about it can come.
  bool reached(int rank) const { return cur_.rank >= rank || truth_.rank < rank; }
  const Standing& truth() const { return truth_; }
  bool owed() const { return truth_.xp != sent().xp || truth_.rank != sent().rank; }

  // ---- To draw it ----
  double level() const { return level_; } // 0 to 1: how much of it is there
  double filled() const { return cur_.part; }
  double from() const { return mark_; } // where this fill began, in this rank
  bool losing() const { return losing_; }
  double fresh() const { return level_ <= 0 ? 0 : std::max(0.0, 1.0 - stayed_ / 1.4); } // how much what's new stands out
  double flash() const { return rolling_ ? std::sin(3.14159265 * std::min(1.0, roll_ / flashes())) : 0; }
  double made() const { return made_ < 0 ? 0 : std::max(0.0, 1.0 - made_ / 1.6); } // just promoted: the name is lit
  int xp() const { return int(std::lround(cur_.xp)); }
  int rank() const { return cur_.rank; }
  Words words() const { return xprules::words(xp(), cur_.rank, truth_, goal_.rank > cur_.rank); }
  // What's on its way in: its number (0: nothing), what for, and how it stands (0 under the bar, 1 in it).
  int coming() const { return flight_.on ? flight_.xp : 0; }
  int flights() const { return flights_; } // one more with each
  std::vector<std::string> comingFor() const { return whatFor(flight_.what, flight_.xp < 0); }
  double comes() const // (faster and faster: the bar takes it in)
  {
    const double u = std::max(0.0, std::min(1.0, (flight_.t - kDwell) / kRise));
    return u * u;
  }
  double comesIn() const { return std::max(0.0, std::min(1.0, flight_.t / 0.18)) * (1.0 - easeInOut((comes() - 0.7) / 0.3)); } // how clear it is

private:
  struct Place
  {
    double xp = 0;
    int rank = 0;
    double part = 0;
  };
  struct Flight
  {
    bool on = false;
    double t = 0;
    int xp = 0;
    Gain what;
    Standing to;
  };
  static Place at(const Standing& s) { return {double(s.xp), s.rank, part(s.xp, s.rank)}; }
  const Standing& sent() const { return flight_.on ? flight_.to : goal_; }
  double flashes() const { return kFlash * quick_; }

  // Only that a stop has begun.
  bool small() const
  {
    if (truth_.rank != goal_.rank || truth_.xp < goal_.xp)
      return false;
    for (int i = 0; i < kFor; ++i)
      if (i != int(For::Stop) && waiting_.n[i] > 0)
        return false;
    return waiting_.n[int(For::Stop)] > 0;
  }

  void tick(double h, bool may, bool onStop)
  {
    settled_ = may ? settled_ + h : 0;
    since_ += h;
    if (up_ && !may)
      up_ = false, blocked_ = true;
    else if (!up_ && may)
    {
      if (blocked_) // (it was only for a moment)
        up_ = true, blocked_ = false;
      else if (owed() && (level_ > 0 || (settled_ >= kCalm && since_ >= kGather && !(onStop && small()))))
        up_ = true, stayed_ = 0;
      if (up_ && level_ <= 0)
        made_ = -1, mark_ = cur_.part, losing_ = false;
    }
    level_ = up_ ? std::min(1.0, level_ + h / kIn) : std::max(0.0, level_ - h / (blocked_ ? kGone : kOut));
    if (level_ <= 0 && blocked_)
      putBack();
    if (up_ && level_ >= 1.0)
      run(h);
  }

  void run(double h)
  {
    if (!flight_.on && !rolling_ && owed() && since_ >= kGather)
    {
      flight_ = {true, 0, truth_.xp - goal_.xp, waiting_, truth_};
      ++flights_;
      waiting_ = Gain();
    }
    if (flight_.on && (flight_.t += h) >= (flight_.xp ? kDwell + kRise : kLook))
      land();
    if (made_ >= 0)
      made_ += h;
    if (rolling_)
    {
      if ((roll_ += h) >= flashes())
        turn();
    }
    else if (filling_)
    {
      const double u = (leg_ += h) / takes_, e = to_.rank != goal_.rank ? easeInOut(u) : easeOut(u);
      cur_.xp = u >= 1 ? to_.xp : from_.xp + (to_.xp - from_.xp) * e;
      cur_.part = u >= 1 ? to_.part : from_.part + (to_.part - from_.part) * e;
      if (u >= 1)
      {
        filling_ = false;
        if (cur_.rank != goal_.rank)
          rolling_ = true, roll_ = 0, up1_ = goal_.rank > cur_.rank;
      }
    }
    stayed_ = flight_.on || rolling_ || filling_ || owed() ? 0 : stayed_ + h;
    if (stayed_ >= (made_ >= 0 ? kStaysMade : kStays))
      up_ = false;
  }

  void land()
  {
    if (cur_.rank == goal_.rank)
      before_ = goal_, kept_ = flight_.what;
    else
      kept_.add(flight_.what);
    goal_ = flight_.to;
    flight_ = Flight();
    if (!filling_ && !rolling_)
      mark_ = cur_.part;
    if (!rolling_)
      fill();
  }

  // On from where it is: to the end of this rank when there's another to come, else to where you stand.
  void fill()
  {
    from_ = to_ = cur_;
    const int ranks = goal_.rank - cur_.rank;
    if (ranks > 0)
      to_.xp = std::max(cur_.xp, std::min(double(goal_.xp), double(careerrules::rank(cur_.rank + 1).xp))), to_.part = 1;
    else if (ranks < 0)
      to_.xp = std::min(cur_.xp, std::max(double(goal_.xp), double(careerrules::rank(cur_.rank).xp))), to_.part = 0;
    else
      to_ = at(goal_);
    const bool down = ranks < 0 || (ranks == 0 && to_.xp < cur_.xp);
    if (down != losing_)
      losing_ = down, mark_ = cur_.part;
    quick_ = 1.0 / (1.0 + 0.5 * std::max(0, std::abs(ranks) - 1)); // (several ranks at once don't take all day)
    const double way = std::fabs(to_.part - cur_.part);
    takes_ = (way < 1e-6 ? 0.1 : std::min(1.0, 0.35 + 0.65 * std::sqrt(way))) * quick_;
    filling_ = true, leg_ = 0;
  }

  void turn()
  {
    rolling_ = false;
    cur_.rank += up1_ ? 1 : -1;
    cur_.part = mark_ = up1_ ? 0 : 1;
    made_ = up1_ ? 0 : -1;
    fill();
  }

  // Something else had to be seen. What was in the bar counts as seen, but a promotion that hadn't come yet doesn't: it's
  // shown again, and so is what was still floating.
  void putBack()
  {
    if (cur_.rank != goal_.rank)
      goal_ = before_, waiting_.add(kept_);
    if (flight_.on)
      waiting_.add(flight_.what);
    flight_ = Flight();
    cur_ = at(goal_);
    blocked_ = filling_ = rolling_ = false;
  }

  Standing truth_, goal_, before_; // what career.cpp says; what the bar goes to; that before the promotion being shown
  Gain waiting_, kept_;            // what the rest is for; what the promotion being shown came of
  Flight flight_;
  Place cur_, from_, to_;
  double mark_ = 0, leg_ = 0, takes_ = 1, roll_ = 0, quick_ = 1, made_ = -1, stayed_ = 0;
  double level_ = 0, settled_ = 0, since_ = 0;
  int flights_ = 0;
  bool up_ = false, blocked_ = false, filling_ = false, rolling_ = false, up1_ = true, losing_ = false;
};
} // namespace xprules
