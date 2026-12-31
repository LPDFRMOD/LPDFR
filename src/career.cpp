// Career: rank from your record, specialist certifications with real effects, commendations, disciplinary hearings for
// misconduct, and transfers between departments. Kept in mods\lpdfr\career.ini. Career mode is chosen when going on
// duty: with it off there are no ranks, perks, hearings or transfers, and the shift doesn't count toward your career.
// Equipment and special units (the plate reader, spikes, the K9...) open up with your record, cars with your rank:
// careerrules.h and carranks.h have the lists.
// lpdfr.ini: career_discipline=0 turns misconduct and hearings off, career_unlocks=0 opens everything from the start.
// What's held against you and what the board does about it is affairs.cpp's; who saw it and films it, witness.cpp's.
#include "affairs.h"
#include "carranks.h"
#include "evidence.h"
#include "fleet.h"
#include "footage.h"
#include "police.h"
#include "radio.h"
#include "careerrules.h"
#include "threats.h"
#include "witness.h"
#include "xpbar.h"

#include <ctime>

namespace career
{
namespace
{
using careerrules::Cert;
using careerrules::Kit;

struct State
{
  int bolo = 0, assists = 0, bonus = 0, penalty = 0, rankSeen = -1;
  int certs = 0, awards = 0; // bits
  int kit = -1;              // bits: what's been unlocked (-1: a career from before there was anything to unlock)
  int transferShift = -100;
  long long transferAt = 0;
  duty::Stats casual; // done on shifts with career mode off: left out of the career
  std::string department, transferTo;
  std::string lastDept; // who you worked for last, when it wasn't your own department
} g;
bool g_loaded = false, g_unlocks = true;
bool g_mode = true;       // career mode: your choice when going on duty

duty::Stats g_counted;    // of this casual shift, what's been put in g.casual
bool g_deptNoted = false; // who this shift is for has been put in g
bool g_shiftOwed = false; // a shift began before career.ini could be read: whether it's a casual one is known then
careerrules::Sheet g_told; // the record as the XP bar knows it
int g_cases = 0;           // strong cases since then (court.cpp)
bool g_barKnows = false;   // ... on this shift
std::vector<std::pair<Ped, int>> g_judged;     // 1 injury counted, 2 death counted
std::vector<Ped> g_clean;                        // seen unhurt on this shift
std::vector<std::pair<Ped, double>> g_fresh;   // hurt just now, and when: looked at again before it counts
std::vector<Ped> g_rightly;                    // hurt with every reason to

struct Figure
{
  const char* key;
  int duty::Stats::*stat;
};
const Figure kFigures[] = {{"casual_arrests", &duty::Stats::arrests},   {"casual_citations", &duty::Stats::citations},
                           {"casual_warnings", &duty::Stats::warnings}, {"casual_callouts", &duty::Stats::callouts},
                           {"casual_stops", &duty::Stats::stops},       {"casual_pursuits", &duty::Stats::pursuits},
                           {"casual_shifts", &duty::Stats::shifts}};

long long wall()
{
  return (long long)std::time(nullptr);
}

std::wstring path()
{
  return core::dataDir() + L"career.ini";
}

void save();

void load()
{
  static double s_again = 0;
  if (g_loaded || core::now() < s_again)
    return;
  core::Ini c, ini;
  c.load(path());
  ini.load(core::iniPath()); // (your record is in there, and whether there are hearings)
  if (c.unread || ini.unread)
  {
    // There, but another program has it: asked for again in a moment. Until then nothing is saved, or a career that starts
    // at nothing would be written over yours.
    if (s_again == 0)
      core::log("career: %s couldn't be read: trying again, and nothing is saved until then", c.unread ? "career.ini" : "lpdfr.ini");
    s_again = core::now() + 1.0;
    return;
  }
  g_unlocks = ini.geti("career_unlocks", 1) != 0;
  g.bolo = c.geti("bolo", 0), g.assists = c.geti("assists", 0);
  g.bonus = c.geti("bonus", 0), g.penalty = c.geti("penalty", 0);
  g.rankSeen = c.geti("rank_seen", -1);
  g.certs = c.geti("certs", 0), g.awards = c.geti("awards", 0);
  g.kit = c.geti("unlocked", -1);
  g.transferShift = c.geti("transfer_shift", -100);
  g.transferAt = std::atoll(c.get("transfer_at", "0").c_str());
  g.department = c.get("department"), g.transferTo = c.get("transfer_to");
  // (The list of departments to move to had the tow truck in it once. Nobody works there.)
  if (g.department.rfind("Tow truck", 0) == 0)
    g.department.clear();
  if (g.transferTo.rfind("Tow truck", 0) == 0)
    g.transferTo.clear(), g.transferAt = 0;
  g.lastDept = c.get("last_department");
  g_mode = c.geti("mode", 1) != 0;
  for (const Figure& f : kFigures)
    g.casual.*(f.stat) = c.geti(f.key, 0);
  affairs::load(ini, c);
  g_loaded = true;
  if (g_shiftOwed && !g_mode)
  {
    ++g.casual.shifts;
    save();
  }
  g_shiftOwed = false;
}

void save()
{
  if (!g_loaded)
    return;
  core::Ini c;
  c.load(path());
  c.seti("bolo", g.bolo), c.seti("assists", g.assists);
  c.seti("bonus", g.bonus), c.seti("penalty", g.penalty);
  c.seti("rank_seen", g.rankSeen);
  c.seti("certs", g.certs), c.seti("awards", g.awards), c.seti("unlocked", g.kit);
  c.seti("transfer_shift", g.transferShift);
  c.set("transfer_at", std::to_string(g.transferAt));
  c.set("department", g.department), c.set("transfer_to", g.transferTo), c.set("last_department", g.lastDept);
  c.seti("mode", g_mode ? 1 : 0);
  for (const Figure& f : kFigures)
    c.seti(f.key, g.casual.*(f.stat));
  affairs::save(c);
  c.save(path());
}

int awardCount()
{
  int n = 0;
  for (int i = 0; i < careerrules::kAwards; ++i)
    n += (g.awards >> i) & 1;
  return n;
}

careerrules::Sheet sheet()
{
  duty::Stats s = duty::career();
  for (const Figure& f : kFigures)
    s.*(f.stat) = std::max(0, s.*(f.stat) - g.casual.*(f.stat));
  careerrules::Sheet out;
  out.arrests = s.arrests, out.citations = s.citations, out.warnings = s.warnings, out.callouts = s.callouts;
  out.stops = s.stops, out.pursuits = s.pursuits, out.shifts = s.shifts;
  out.bolo = g.bolo, out.assists = g.assists, out.commendations = awardCount();
  out.bonus = g.bonus, out.penalty = g.penalty;
  return out;
}

int rankNow()
{
  const careerrules::Sheet s = sheet();
  return std::min(careerrules::rankFor(careerrules::xp(s), s.shifts), affairs::topRank());
}

struct RankedCar
{
  std::string name;
  int rank;
};
// The marked cars of a department (its key) and the rank each takes.
std::vector<RankedCar> carsOf(const std::string& key)
{
  std::vector<std::string> names;
  for (const fleet::Model& m : fleet::agencyModels(key))
    names.push_back(m.name);
  const std::vector<int> need = carranks::needed(names);
  std::vector<RankedCar> out;
  for (size_t i = 0; i < names.size(); ++i)
    out.push_back({names[i], need[i]});
  return out;
}

// What opens with the ranks FROM to TO: your department's cars and the undercover ones.
std::string carsFrom(int from, int to)
{
  std::string out;
  const auto add = [&](const std::string& name, int rank) {
    if (rank >= from && rank <= to)
      out += (out.empty() ? "" : ", ") + name;
  };
  for (const RankedCar& c : carsOf(duty::departmentKey()))
    add(c.name, c.rank);
  for (int i = 0; i < careerrules::kUndercover; ++i)
    add(careerrules::issue(careerrules::undercover(i)).name, careerrules::issue(careerrules::undercover(i)).rank);
  return out;
}

// The courses you can take at rank TO and couldn't at rank FROM.
std::string coursesFrom(const careerrules::Sheet& s, int from, int to)
{
  std::string out;
  for (int i = 0; i < int(Cert::Count); ++i)
    if (!((g.certs >> i) & 1) && careerrules::eligible(Cert(i), s, to) && !careerrules::eligible(Cert(i), s, from))
      out += (out.empty() ? "" : ", ") + std::string(careerrules::course(Cert(i)).name);
  return out;
}

void foldCasual()
{
  if (!g_loaded)
    return; // (counted once it can be kept)
  const duty::Stats& now = duty::shift();
  bool changed = false;
  for (const Figure& f : kFigures)
    if (now.*(f.stat) > g_counted.*(f.stat))
    {
      g.casual.*(f.stat) += now.*(f.stat) - g_counted.*(f.stat);
      changed = true;
    }
  g_counted = now;
  if (changed)
    save();
}

// The promotion that has come about.
void promoted(int r)
{
  std::vector<std::string> lines = {std::string("You've made ") + careerrules::rank(r).name + "."};
  if (const std::string cars = carsFrom(g.rankSeen + 1, r); g_unlocks && !cars.empty())
    lines.push_back(core::fmt("You can now drive: %s.", cars.c_str()));
  if (const std::string courses = coursesFrom(sheet(), g.rankSeen, r); !courses.empty())
    lines.push_back(core::fmt("Course open on the Career page: %s.", courses.c_str()));
  g.rankSeen = r;
  save();
  ui::toast("Promotion", lines, 10.0);
  radio::say(core::fmt("%s, congratulations on making %s.", radio::callsignSpoken().c_str(), careerrules::rank(r).name));
}

// The XP bar hears where you stand, and what for: whatever the record counts, there is no other way to earn any.
void tellBar(int r)
{
  const careerrules::Sheet s = sheet();
  const xprules::Standing is{careerrules::xp(s), s.shifts, r, affairs::hold()};
  if (!g_barKnows)
  {
    xprules::Standing was = is;
    was.rank = std::min(r, g.rankSeen); // (a promotion nobody has told you about, by the shift that has just begun)
    xpbar::start(was);
    g_barKnows = true;
    g_told = s;
  }
  xpbar::tell(is, xprules::between(g_told, s, g_cases));
  g_told = s;
  g_cases = 0;
}

void progress()
{
  const careerrules::Sheet s = sheet();
  const bool first = g.rankSeen < 0; // a career from before this: what's already earned is taken as read
  bool changed = false;
  for (int i = 0; i < careerrules::kAwards; ++i)
  {
    const careerrules::Award& a = careerrules::award(i);
    if ((g.awards >> i) & 1 || s.*(a.stat) < a.need)
      continue;
    g.awards |= 1 << i;
    changed = true;
    if (!first)
      ui::toast("Commendation", {a.title}, 8.0);
  }
  // What the record has opened. A career from before there was anything to unlock: what it earned is there already.
  const bool before = g.kit < 0;
  if (before)
    g.kit = 0, changed = true;
  std::vector<std::string> opened; // (several at once, from a record made before there was that much to unlock: one toast)
  std::string gives;
  for (int i = 0; i < int(Kit::Count); ++i)
  {
    if (careerrules::isUndercover(Kit(i)) || (g.kit >> i) & 1 || !careerrules::reached(Kit(i), s, 0))
      continue; // (cars go by your rank: below)
    g.kit |= 1 << i;
    changed = true;
    const careerrules::Issue& k = careerrules::issue(Kit(i));
    core::log("career: unlocked: %s%s", k.name, before ? " (already earned)" : "");
    if (before || !g_unlocks)
      continue;
    opened.push_back(k.name);
    gives = k.gives;
  }
  if (opened.size() == 1)
    ui::toast("Unlocked: " + opened[0], {gives}, 9.0);
  else if (!opened.empty())
    ui::toast("Unlocked", opened, 10.0);
  const int r = rankNow();
  if (first)
    g.rankSeen = r, changed = true;
  tellBar(r);
  if (changed)
    save();
  if (r > g.rankSeen && xpbar::reached(r)) // (as the bar rolls over to it)
    promoted(r);
}

// Force that nothing justified: someone you hurt or killed who was no danger to you or anybody else (threats.cpp).
void watchForce(double now)
{
  // Just come on duty (or back from a gap): who's hurt already isn't this shift's doing.
  static double s_last = -100;
  const bool priming = now - s_last > 5.0;
  s_last = now;
  std::vector<Ped> around = game::nearbyPeds(70.f, 48);
  for (const Ped& p : game::casualties(game::pos(game::me()), 70.f))
    around.push_back(p);
  const Vehicle car = game::myVehicle();
  static Vehicle s_car; // yours, also just after you got out
  if (game::exists(car))
    s_car = car;
  if (priming)
    g_clean.clear();
  for (const Ped& p : around)
  {
    if (!game::exists(p) || !game::isHuman(p) || game::isPlayer(p) || game::isCop(p) || game::storyPed(p))
      continue;
    const bool byCar = game::exists(car) && game::damagedBy(p, car);
    if (!byCar && !game::damagedBy(p, game::me()))
    {
      // Seen unhurt on this shift: if you hurt them now, it is this shift's doing.
      if (!game::dead(p) && std::find(g_clean.begin(), g_clean.end(), p) == g_clean.end())
      {
        g_clean.push_back(p);
        if (g_clean.size() > 400)
          g_clean.erase(g_clean.begin());
      }
      continue;
    }
    int* judged = nullptr;
    for (auto& j : g_judged)
      if (j.first == p)
        judged = &j.second;
    const bool dead = game::dead(p);
    const int level = dead ? 2 : 1;
    const bool custody = contacts::inCustody(p);
    const bool involved =
        !witness::saw(p) && // (somebody who saw it and stayed isn't one of your suspects)
        (contacts::known(p) || pursuit::involves(p) || pursuit::lost(p) || !callouts::reasonFor(p).empty());
    const threats::Danger danger = threats::of(p);
    const auto f = std::find_if(g_fresh.begin(), g_fresh.end(), [&](const auto& e) { return e.first == p; });
    // (You swung first, and all they did was fight back: that isn't a reason.)
    const bool started = !involved && threatrules::youStarted(danger.why, f == g_fresh.end() ? -1.0 : f->second, danger.since);
    const bool rightly = std::find(g_rightly.begin(), g_rightly.end(), p) != g_rightly.end();
    std::string why; // it's justified
    if (level > (judged ? *judged : 0))
    {
      const Entity killer = dead ? game::killerOf(p) : Entity{};
      if (!custody && !started && danger.why != threatrules::Why::None)
        why = threatrules::about(danger.why).text;
      else if (byCar && !threats::yourDoing(p))
        why = "it wasn't your driving";
      else if (game::exists(killer) && !(killer == game::me()) && !(killer == s_car) && !(killer == p) && !byCar)
        why = "it was " + game::ref(killer) + " who killed them";
      else if (dead && threatrules::ofTheirWounds(rightly, threats::attackedAgo(now)))
        why = "they died of what you did when they were a danger";
    }
    const bool justified = !why.empty();
    double hurtFor = 0;
    if (!dead && !(judged && *judged >= level))
    {
      if (f == g_fresh.end())
      {
        if (g_fresh.size() > 100)
          g_fresh.erase(g_fresh.begin());
        g_fresh.push_back({p, now});
        footage::saw(footagerules::Seen::Hit, p);
      }
      else
        hurtFor = now - f->second;
    }
    using careerrules::Finding;
    const Finding found = careerrules::judge(dead, judged ? *judged : 0, justified, involved, hurtFor);
    if (found == Finding::Nothing || found == Finding::Wait)
      continue;
    if (judged)
      *judged = level;
    else
      g_judged.push_back({p, level});
    if (g_judged.size() > 200)
      g_judged.erase(g_judged.begin());
    if (found == Finding::Settled)
    {
      if (!justified)
        continue;
      if (!rightly)
        g_rightly.push_back(p);
      if (g_rightly.size() > 100)
        g_rightly.erase(g_rightly.begin());
      if (priming)
        continue;
      core::log("career: %s %s by you, and nothing comes of it: %s", game::ref(p).c_str(), dead ? "killed" : "hurt", why.c_str());
      if (dead && threatrules::about(danger.why).car && why == threatrules::about(danger.why).text)
        witness::standsUp(p, why);
      continue;
    }
    // (The mark of your car or your blows stays on someone: one first seen already marked was hurt before.)
    if (priming || std::find(g_clean.begin(), g_clean.end(), p) == g_clean.end())
      continue;
    using iarules::Kind;
    witness::happened(p, dead ? custody ? Kind::Prisoner : byCar ? Kind::RunOver : Kind::Killed : byCar ? Kind::Struck : Kind::Hurt);
  }
}

void requestTransfer(const std::string& to)
{
  if (g.transferAt != 0)
    return core::notify("A transfer request is already being looked at.");
  if (rankNow() < 1)
    return core::notify("Probationary officers can't transfer yet. Make Officer first.");
  if (affairs::caseOpen())
    return core::notify("Not while a disciplinary case is open.");
  if (affairs::probation() > 0)
    return core::notify("Not while you're on probation.");
  if (sheet().shifts - g.transferShift < 2)
    return core::notify("Serve two shifts before asking to move again.");
  if (duty::shortName(to) == duty::shortName(g.department))
    return core::notify("That's your department already.");
  g.transferTo = to;
  g.transferAt = wall() + core::randInt(90, 200);
  core::notify("Transfer request to %s filed.", duty::shortName(to).c_str());
  save();
}
} // namespace

void tick(double now)
{
  static double s_watch = 0, s_slow = 0;
  if (!duty::on() || now < s_watch)
    return;
  s_watch = now + 0.25;
  load();
  if (!g_mode)
    return foldCasual(); // (at once: closed before it's left out, the game would count it toward your career)
  if (affairs::on())
    watchForce(now);
  affairs::tick(now);
  if (g_loaded)
    progress();
  if (now < s_slow)
    return;
  s_slow = now + 3.0;
  if (!affairs::relieved()) // (they've just let you go: the next one takes you on)
  {
    if (g.department.empty())
      g.department = duty::department(), save();
    if (g_loaded && !g_deptNoted) // (once: a transfer during the shift starts the next one there)
    {
      g_deptNoted = true;
      const std::string dept = duty::department(),
                        other = duty::shortName(dept) == duty::shortName(g.department) ? std::string() : dept;
      if (other != g.lastDept)
        g.lastDept = other, save();
    }
  }
  if (g.transferAt != 0 && wall() >= g.transferAt)
  {
    g.transferAt = 0;
    if (careerrules::transferApproved(rankNow(), affairs::reprimands(), core::randFloat(0.f, 1.f)))
    {
      g.department = g.transferTo;
      g.lastDept.clear();
      g.transferShift = sheet().shifts;
      ui::toast("Transfer approved", {"From your next shift you're with " + duty::shortName(g.department) + "."}, 10.0);
    }
    else
      ui::toast("Transfer refused", {"Try again later. A clean record helps."}, 8.0);
    g.transferTo.clear();
    save();
  }
}

bool enabled()
{
  load();
  return g_mode;
}

void modeRow(ui::Items& items, std::function<void()> changed)
{
  load();
  items.push_back(ui::toggle("Career mode", &g_mode,
                             "On: this shift counts, and cars, equipment and units open with your rank and record. Off: "
                             "everything is open and nothing counts.",
                             [changed] {
                               save();
                               if (changed)
                                 changed();
                             }));
}

void shiftStarted()
{
  load();
  g_counted = duty::Stats{};
  g_deptNoted = g_barKnows = false;
  affairs::shiftStarted();
  // (Who is hurt is looked at afresh. What's been reported stays reported.)
  g_judged.clear();
  g_clean.clear();
  g_fresh.clear();
  g_rightly.clear();
  g_shiftOwed = !g_loaded;
  if (g_loaded && !g_mode)
  {
    ++g.casual.shifts;
    save();
  }
}

void shiftEnded()
{
  load();
  if (!g_mode)
    foldCasual();
  else if (const int r = rankNow(); g_loaded && g.rankSeen >= 0 && r > g.rankSeen) // (the bar had no chance to get to it)
    promoted(r);
  xpbar::clear();
  affairs::shiftEnded();
}

std::string shiftLine()
{
  return enabled() ? "Rank: " + rankName() : std::string("Career mode off");
}

void boloArrest(const std::string& name)
{
  load();
  if (!g_mode)
    return core::notify("BOLO closed: %s is in custody.", name.c_str());
  ++g.bolo;
  core::notify("BOLO closed: %s is in custody. Good work.", name.c_str());
  save();
}

void assisted(const std::string& unit)
{
  load();
  if (!g_mode)
    return;
  ++g.assists;
  if (!xpbar::on()) // (they've thanked you, and the bar says the rest)
    core::notify("Assist logged: you backed up %s.", unit.c_str());
  save();
}

void booked(const std::vector<std::string>& charges, const std::string& who)
{
  // They may or may not complain about it.
  if (affairs::on() && (charges.empty() || charges.front().rfind("No charges", 0) == 0) && core::chance(0.5f))
    affairs::file(affairs::make(iarules::Kind::NoCharges, game::pos(game::me()), who), core::randFloat(60.f, 200.f));
}

void bogusCharges(const std::string& what, bool serious)
{
  if (!affairs::on())
    return;
  const bool reported = serious || core::chance(0.4f);
  core::log("career: charged someone with %s with nothing behind it: %s", what.c_str(), reported ? "reported" : "not reported");
  if (!reported)
    return;
  iarules::Allegation a = affairs::make(iarules::Kind::Bogus, game::pos(game::me()), "the judge", "a judge found nothing behind your charge of " + what);
  a.evidence = iarules::Evidence::Judge;
  a.points = serious ? 2 : 1;
  a.where.clear();
  affairs::file(a, core::randFloat(60.f, 200.f));
}

bool unlocked(Kit k)
{
  load();
  if (g_mode && affairs::withheld(k) > 0)
    return false;
  if (!g_mode || !g_unlocks)
    return true;
  if (careerrules::isUndercover(k))
    return careerrules::reached(k, sheet(), rankNow());
  return (g.kit >= 0 && ((g.kit >> int(k)) & 1)) || careerrules::reached(k, sheet(), 0);
}

int carRank(const std::string& key, const std::string& name)
{
  for (const RankedCar& c : carsOf(key))
    if (c.name == name)
      return c.rank;
  return 0;
}

bool holdsRank(int need)
{
  load();
  return need <= 0 || !g_mode || !g_unlocks || rankNow() >= need;
}

bool mayDrive(uint64_t model)
{
  const std::string key = duty::departmentKey();
  for (const fleet::Model& m : fleet::agencyModels(key))
    if (m.key == model)
      return holdsRank(carRank(key, m.name));
  return true;
}

std::string unlockText(Kit k)
{
  if (const int left = affairs::withheld(k))
    return left == 1 ? std::string("withheld by the board for one more shift.") : core::fmt("withheld by the board for %d more shifts.", left);
  const careerrules::Issue& i = careerrules::issue(k);
  if (i.rank >= 0)
    return core::fmt("that car takes the rank of %s.", careerrules::rank(i.rank).name);
  return core::fmt("unlocks at %d %s, you have %d.", i.need, i.unit, sheet().*(i.stat));
}

std::string progress(Kit k)
{
  if (affairs::withheld(k) > 0)
    return "Withheld";
  const careerrules::Issue& i = careerrules::issue(k);
  if (i.rank >= 0)
    return careerrules::rank(i.rank).name;
  return core::fmt("%d of %d %s", sheet().*(i.stat), i.need, i.unit);
}

bool standing(std::string* rank, std::string* next, float* part)
{
  load();
  if (!g_mode)
    return false;
  const careerrules::Sheet s = sheet();
  const int points = careerrules::xp(s), r = rankNow();
  *rank = careerrules::rank(r).name;
  *part = 1.f;
  *next = "The top rank";
  if (affairs::hold() > 0)
  {
    *next = affairs::hold() == 1 ? std::string("No promotion for 1 more shift") : core::fmt("No promotion for %d more shifts", affairs::hold());
    *part = 0.f;
    return true;
  }
  if (r + 1 >= careerrules::kRanks)
    return true;
  const careerrules::Rank &from = careerrules::rank(r), &to = careerrules::rank(r + 1);
  if (points < to.xp)
  {
    *next = core::fmt("%d of %d XP to %s", points, to.xp, to.name);
    *part = float(points - from.xp) / float(to.xp - from.xp);
  }
  else
  {
    *next = core::fmt("%d of %d shifts to %s", s.shifts, to.shifts, to.name);
    *part = float(s.shifts) / float(to.shifts);
  }
  *part = std::max(0.f, std::min(1.f, *part));
  return true;
}

namespace
{
std::string upperFirst(std::string s)
{
  if (!s.empty())
    s[0] = char(toupper(static_cast<unsigned char>(s[0])));
  return s;
}
} // namespace

void lockedRows(ui::Items& items, std::initializer_list<Kit> kits)
{
  for (Kit k : kits)
  {
    if (unlocked(k))
      continue;
    const careerrules::Issue& i = careerrules::issue(k);
    if (affairs::withheld(k) > 0)
    {
      items.push_back(ui::colored(ui::info(i.name, [] { return std::string("Withheld"); },
                                           upperFirst(unlockText(k)) + " Your file is under Discipline on the MDT."),
                                  ui::kRed));
      continue;
    }
    if (i.rank >= 0)
    {
      items.push_back(ui::colored(ui::info(i.name, [i] { return std::string(careerrules::rank(i.rank).name); },
                                           core::fmt("Locked in career mode until you make %s. ", careerrules::rank(i.rank).name) + i.gives),
                                  ui::kGrey));
      continue;
    }
    const std::string value = core::fmt("%d of %d %s", sheet().*(i.stat), i.need, i.unit);
    items.push_back(ui::colored(ui::info(i.name, [value] { return value; },
                                         core::fmt("Locked in career mode until you have %d %s on your record. ", i.need, i.unit) + i.gives),
                                ui::kGrey));
  }
}

bool refused(Kit k)
{
  if (unlocked(k))
    return false;
  core::notify("%s: %s", careerrules::issue(k).name, unlockText(k).c_str());
  radio::say(core::fmt("%s, negative. You're not cleared to call for that yet.", radio::callsignSpoken().c_str()), true);
  return true;
}

void recovered()
{
  load();
  if (!g_mode)
    return;
  g.bonus += careerrules::kStolenCar;
  save();
}

// Somebody was convicted, and your evidence was why (court.cpp).
void strongCase()
{
  load();
  if (!g_mode)
    return;
  ++g_cases;
  g.bonus += xprules::kStrongCase;
  save();
  core::log("career: a conviction on a strong case: %d XP", xprules::kStrongCase);
}

bool has(Cert c)
{
  load();
  return g_mode && ((g.certs >> int(c)) & 1) && affairs::withheld(c) == 0;
}

int pursuitUnits()
{
  return has(Cert::Pursuit) ? 3 : 2;
}

float surrenderBonus()
{
  return has(Cert::Negotiator) ? 0.15f : 0.f;
}

int swatAccuracy()
{
  return has(Cert::Tactical) ? 85 : 70;
}

bool investigator()
{
  return has(Cert::Investigator);
}

std::string rankName()
{
  load();
  return careerrules::rank(rankNow()).name;
}

std::string homeDepartment()
{
  load();
  return g_mode ? g.department : std::string();
}

std::string lastDepartment()
{
  load();
  return g_mode ? g.lastDept : std::string();
}

int suspendedSeconds()
{
  load();
  return g_mode ? affairs::suspendedSeconds() : 0;
}

// ---- What the board does (affairs.h) ----
void store()
{
  if (g_loaded) // (not while it's being read)
    save();
}

int rankIndex()
{
  return rankNow();
}

int shiftsDone()
{
  return sheet().shifts;
}

bool earned(Kit k)
{
  if (careerrules::isUndercover(k))
    return !g_unlocks || careerrules::reached(k, sheet(), rankNow());
  return !g_unlocks || (g.kit >= 0 && ((g.kit >> int(k)) & 1));
}

bool certified(Cert c)
{
  return (g.certs >> int(c)) & 1;
}

void sanctioned(int points, bool dropRank)
{
  const int before = rankNow();
  g.penalty += dropRank ? std::max(points, careerrules::demotion(sheet(), before)) : points;
  g.rankSeen = rankNow();
  core::log("career: %d points off, rank %d, was %d", points, g.rankSeen, before);
}

// It starts over with what you've done so far left out of it. (The file as it was is kept beside it.)
void dismissed()
{
  const std::wstring kept = core::dataDir() + L"career-" + std::to_wstring(wall()) + L".ini";
  const bool copied = CopyFileW(path().c_str(), kept.c_str(), FALSE) != 0;
  core::log("career: dismissed: it starts over (the old file is %s)", copied ? "kept as career-<time>.ini" : "not kept: it couldn't be copied");
  State fresh;
  fresh.casual = duty::career();
  fresh.kit = 0;
  fresh.rankSeen = 0;
  g = fresh;
}

void open()
{
  load();
  ui::push({"Career", [](ui::Items& items) {
              if (!duty::on())
                modeRow(items, {});
              if (!g_mode)
              {
                if (!duty::on())
                  return;
                items.push_back(ui::info("Career mode is off", [] { return std::string(); },
                                         "You can turn it on the next time you go on duty."));
                return;
              }
              const careerrules::Sheet s = sheet();
              const int points = careerrules::xp(s), r = rankNow();
              const auto text = [&](const std::string& name, const std::string& value, const std::string& desc,
                                    uint32_t color) {
                items.push_back(ui::colored(ui::info(name, [value] { return value; }, desc), color));
              };
              std::string next = "You hold the top rank.";
              if (r + 1 < careerrules::kRanks)
                next = core::fmt("Next: %s at %d XP and %d shifts (you have %d and %d).",
                                 careerrules::rank(r + 1).name, careerrules::rank(r + 1).xp,
                                 careerrules::rank(r + 1).shifts, points, s.shifts);
              text("Rank", careerrules::rank(r).name, next, ui::kBlue);
              text("Department", g.department.empty() ? std::string("-") : duty::shortName(g.department),
                   "Your own department, until a transfer. You can work a shift for anyone.", 0u);
              // What one of each is worth, asked of the sum itself.
              const auto worth = [](int careerrules::Sheet::* stat) {
                careerrules::Sheet one;
                one.*stat = 1;
                return careerrules::xp(one);
              };
              using Sheet = careerrules::Sheet;
              text("Record", core::fmt("%d XP", points),
                   core::fmt("XP: arrest %d, call %d, pursuit %d, citation %d, warning %d, stop %d, BOLO arrest %d, assist %d, "
                             "commendation %d. You have %d BOLO arrests and %d assists.",
                             worth(&Sheet::arrests), worth(&Sheet::callouts), worth(&Sheet::pursuits), worth(&Sheet::citations),
                             worth(&Sheet::warnings), worth(&Sheet::stops), worth(&Sheet::bolo), worth(&Sheet::assists),
                             worth(&Sheet::commendations), s.bolo, s.assists) +
                       (evidence::used() ? " " + core::fmt("A conviction on evidence you found is worth %d XP.", xprules::kStrongCase) : std::string()), 0u);
              if (g_unlocks)
              {
                items.push_back(ui::section("Equipment and units"));
                const auto kit = [&](Kit one) {
                  const careerrules::Issue& k = careerrules::issue(one);
                  if (unlocked(one)) // (withheld ones too: lockedRows says so)
                    text(k.name, "Unlocked", k.gives, ui::kGreen);
                  else
                    lockedRows(items, {one});
                };
                for (int i = 0; i < int(Kit::Undercover); ++i)
                {
                  kit(Kit(i));
                  if (Kit(i) == Kit::K9)
                    kit(Kit::K9Partner);
                }
                if (const std::vector<RankedCar> cars = carsOf(duty::keyFor(g.department)); !g.department.empty() && !cars.empty())
                {
                  items.push_back(ui::section("Department cars"));
                  for (const RankedCar& c : cars)
                    if (r >= c.rank)
                      text(c.name, "Unlocked", "Pick it when you go on duty.", ui::kGreen);
                    else
                      text(c.name, careerrules::rank(c.rank).name,
                           core::fmt("Locked in career mode until you make %s.", careerrules::rank(c.rank).name), ui::kGrey);
                }
                items.push_back(ui::section("Undercover cars"));
                for (int i = 0; i < careerrules::kUndercover; ++i)
                  kit(careerrules::undercover(i));
              }
              items.push_back(ui::section("Certifications"));
              for (int i = 0; i < int(Cert::Count); ++i)
              {
                const careerrules::Course& c = careerrules::course(Cert(i));
                if ((g.certs >> i) & 1)
                  text(c.name, has(Cert(i)) ? "Certified" : "Withheld", c.gives, has(Cert(i)) ? ui::kGreen : ui::kRed);
                else if (careerrules::eligible(Cert(i), s, r))
                  items.push_back(ui::action(std::string("Take the course: ") + c.name, c.gives, [i] {
                    g.certs |= 1 << i;
                    g.bonus += careerrules::kCourse;
                    core::notify("You're certified: %s.", careerrules::course(Cert(i)).name);
                    save();
                  }));
                else
                  text(c.name, "Locked",
                       core::fmt("%s Needs %s, %d arrests, %d calls, %d pursuits.", c.gives,
                                 careerrules::rank(c.rank).name, c.arrests, c.callouts, c.pursuits),
                       0u);
              }
              items.push_back(ui::section("Commendations"));
              if (awardCount() == 0)
                text("None yet", "", "They're awarded for what you do on the street.", 0u);
              for (int i = 0; i < careerrules::kAwards; ++i)
                if ((g.awards >> i) & 1)
                  text(careerrules::award(i).title, "", "", ui::kGreen);
              items.push_back(ui::section("Transfer"));
              if (g.transferAt != 0)
                text("Request pending", duty::shortName(g.transferTo), "The answer comes while you're on duty.",
                     ui::kAmber);
              else
              {
                static int s_dept = 0;
                const std::vector<std::string> names = duty::agencyNames();
                std::vector<std::string> labels;
                for (const std::string& d : names)
                  labels.push_back(duty::shortName(d));
                if (names.empty())
                  return;
                s_dept = std::max(0, std::min(int(names.size()) - 1, s_dept));
                items.push_back(ui::choice("Department", labels, &s_dept, "Where you'd like to move."));
                const std::string to = names[size_t(s_dept)];
                items.push_back(ui::action("Request the transfer", "Needs the rank of Officer and a clean enough file.",
                                           [to] { requestTransfer(to); }));
              }
            }});
}
} // namespace career
