// Career: rank from your record, specialist certifications with real effects, commendations, disciplinary hearings for
// misconduct, and transfers between departments. Kept in mods\lpdfr\career.ini. Career mode is chosen when going on
// duty: with it off there are no ranks, perks, hearings or transfers, and the shift doesn't count toward your career.
// Equipment and special units (the plate reader, spikes, the K9...) open up with your record: careerrules.h has the list.
// lpdfr.ini: career_discipline=0 turns misconduct and hearings off, career_unlocks=0 opens everything from the start.
#include "police.h"
#include "radio.h"
#include "careerrules.h"

#include <ctime>

namespace career
{
namespace
{
using careerrules::Cert;
using careerrules::Kit;
using careerrules::Plea;
using careerrules::Verdict;

struct State
{
  int bolo = 0, assists = 0, bonus = 0, penalty = 0, reprimands = 0, points = 0, rankSeen = -1;
  int certs = 0, awards = 0; // bits
  int kit = -1;              // bits: what's been unlocked (-1: a career from before there was anything to unlock)
  int lastInfractionShift = 0, transferShift = -100;
  long long hearingAt = 0, transferAt = 0, suspendedUntil = 0;
  duty::Stats casual; // done on shifts with career mode off: left out of the career
  std::string department, transferTo, log;
} g;
bool g_loaded = false, g_discipline = true, g_unlocks = true, g_hearingTold = false;
bool g_mode = true;       // career mode: your choice when going on duty

struct Complaint // reported, on its way to Internal Affairs
{
  long long due = 0;
  int points = 0;
  std::string what;
};
std::vector<Complaint> g_complaints;
duty::Stats g_counted;    // of this casual shift, what's been put in g.casual
long long g_toldAt = 0;   // when you were told the hearing is ready
std::vector<std::pair<Ped, double>> g_threats; // hostile or armed lately: force against them is justified
std::vector<std::pair<Ped, int>> g_judged;     // 1 injury counted, 2 death counted
std::vector<Ped> g_clean;                        // seen unhurt on this shift
std::vector<std::pair<Ped, double>> g_fresh;   // hurt just now, and when: looked at again before it counts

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

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_discipline = ini.geti("career_discipline", 1) != 0;
  g_unlocks = ini.geti("career_unlocks", 1) != 0;
  core::Ini c;
  c.load(path());
  g.bolo = c.geti("bolo", 0), g.assists = c.geti("assists", 0);
  g.bonus = c.geti("bonus", 0), g.penalty = c.geti("penalty", 0);
  g.reprimands = c.geti("reprimands", 0), g.points = c.geti("points", 0);
  g.rankSeen = c.geti("rank_seen", -1);
  g.certs = c.geti("certs", 0), g.awards = c.geti("awards", 0);
  g.kit = c.geti("unlocked", -1);
  g.lastInfractionShift = c.geti("infraction_shift", 0), g.transferShift = c.geti("transfer_shift", -100);
  g.hearingAt = std::atoll(c.get("hearing_at", "0").c_str());
  g.transferAt = std::atoll(c.get("transfer_at", "0").c_str());
  g.suspendedUntil = std::atoll(c.get("suspended_until", "0").c_str());
  g.department = c.get("department"), g.transferTo = c.get("transfer_to"), g.log = c.get("log");
  g_mode = c.geti("mode", 1) != 0;
  for (const Figure& f : kFigures)
    g.casual.*(f.stat) = c.geti(f.key, 0);
  // "due,points,what|due,points,what": kept, so quitting doesn't lose a complaint.
  const std::string all = c.get("complaints");
  for (size_t at = 0; at < all.size();)
  {
    size_t end = all.find('|', at);
    if (end == std::string::npos)
      end = all.size();
    const std::string one = all.substr(at, end - at);
    const size_t a = one.find(','), b = a == std::string::npos ? a : one.find(',', a + 1);
    if (b != std::string::npos)
      g_complaints.push_back({std::atoll(one.c_str()), std::atoi(one.c_str() + a + 1), one.substr(b + 1)});
    at = end + 1;
  }
}

void save()
{
  core::Ini c;
  c.load(path());
  c.seti("bolo", g.bolo), c.seti("assists", g.assists);
  c.seti("bonus", g.bonus), c.seti("penalty", g.penalty);
  c.seti("reprimands", g.reprimands), c.seti("points", g.points);
  c.seti("rank_seen", g.rankSeen);
  c.seti("certs", g.certs), c.seti("awards", g.awards), c.seti("unlocked", g.kit);
  c.seti("infraction_shift", g.lastInfractionShift), c.seti("transfer_shift", g.transferShift);
  c.set("hearing_at", std::to_string(g.hearingAt));
  c.set("transfer_at", std::to_string(g.transferAt));
  c.set("suspended_until", std::to_string(g.suspendedUntil));
  c.set("department", g.department), c.set("transfer_to", g.transferTo), c.set("log", g.log);
  c.seti("mode", g_mode ? 1 : 0);
  for (const Figure& f : kFigures)
    c.seti(f.key, g.casual.*(f.stat));
  std::string complaints;
  for (const Complaint& one : g_complaints)
    complaints += std::to_string(one.due) + "," + std::to_string(one.points) + "," + one.what + "|";
  c.set("complaints", complaints);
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
  return careerrules::rankFor(careerrules::xp(s), s.shifts);
}

void foldCasual()
{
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
  for (int i = 0; i < int(Kit::Count); ++i)
  {
    if ((g.kit >> i) & 1 || !careerrules::reached(Kit(i), s))
      continue;
    g.kit |= 1 << i;
    changed = true;
    const careerrules::Issue& k = careerrules::issue(Kit(i));
    core::log("career: unlocked: %s%s", k.name, before ? " (already earned)" : "");
    if (before || !g_unlocks)
      continue;
    core::notify("Unlocked: %s.", k.name);
    ui::toast(std::string("Unlocked: ") + k.name, {k.gives}, 9.0);
  }
  const int r = rankNow();
  if (first)
    g.rankSeen = r, changed = true;
  else if (r > g.rankSeen)
  {
    g.rankSeen = r;
    changed = true;
    ui::toast("Promotion", {std::string("You've made ") + careerrules::rank(r).name + "."}, 10.0);
    radio::say(core::fmt("%s, congratulations on making %s.", radio::callsignSpoken().c_str(), careerrules::rank(r).name));
  }
  // A clean stretch: an old reprimand comes off the file.
  if (g.reprimands > 0 && s.shifts - g.lastInfractionShift >= 5)
  {
    --g.reprimands;
    g.lastInfractionShift = s.shifts;
    changed = true;
    core::notify("A reprimand has been removed from your file.");
  }
  if (changed)
    save();
}

void infraction(int points, const char* what)
{
  if (!g_discipline)
    return;
  g.points += points;
  g.lastInfractionShift = sheet().shifts;
  g.log = g.log.empty() ? std::string(what) : std::string(what) + "; " + g.log;
  if (g.log.size() > 240)
    g.log.resize(240);
  core::notify("Internal Affairs: %s.", what);
  if (g.points >= careerrules::kHearingAt && g.hearingAt == 0)
  {
    g.hearingAt = wall() + core::randInt(120, 240);
    g_hearingTold = false;
    core::notify("Internal Affairs has opened a case on you. A disciplinary hearing will follow.");
  }
  save();
}

void decide(Plea plea)
{
  if (g.hearingAt == 0)
    return;
  const careerrules::Sheet s = sheet();
  const int r = rankNow();
  const Verdict v = careerrules::hearing(g.points, g.reprimands, plea, core::randFloat(0.f, 1.f));
  std::string result;
  switch (v)
  {
  case Verdict::Cleared:
    result = "Cleared. No action is taken.";
    break;
  case Verdict::Reprimand:
    ++g.reprimands;
    g.penalty += 50;
    result = "Written reprimand. 50 points off your record.";
    break;
  case Verdict::Suspension:
    ++g.reprimands;
    g.penalty += 200;
    g.suspendedUntil = wall() + 10 * 60;
    result = "Suspended: no new shift for ten minutes, 200 points off.";
    break;
  case Verdict::Demotion:
    ++g.reprimands;
    g.penalty += std::max(200, careerrules::demotion(s, r));
    result = "Demoted.";
    break;
  }
  g.points = 0;
  g.hearingAt = 0;
  g.log.clear();
  g.rankSeen = rankNow();
  ui::toast("Disciplinary hearing", {result}, 12.0);
  core::log("career: hearing: %s", result.c_str());
  save();
}

// Something that could be complained about just happened to `victim`: who saw it, who's filming, does it get reported.
void witnessed(const Ped& victim, bool death, int points, const char* what)
{
  if (!g_discipline)
    return;
  int witnesses = 0, filming = 0;
  for (const Ped& p : game::nearbyPeds(70.f, 48))
  {
    if (p == victim || !game::exists(p) || game::dead(p) || game::isPlayer(p) || !game::isHuman(p) || game::isCop(p) ||
        game::dist(game::pos(p), game::pos(victim)) > 35.f || !game::clearLos(p, victim))
      continue;
    ++witnesses;
    if (filming < 3 && !game::inVehicle(p) && !game::claimed(p) && !contacts::known(p) && !pursuit::involves(p) &&
        core::chance(death ? 0.3f : 0.2f))
    {
      ++filming;
      game::turnToFace(p, victim);
      game::scenario(p, 0xF7356024u); // holding the phone up (backup.cpp's photo scenario)
    }
  }
  const bool reported = core::chance(careerrules::reportChance(death, witnesses, filming));
  core::log("career: %s (%d saw it, %d filming): %s", what, witnesses, filming, reported ? "reported" : "not reported");
  if (filming > 0)
    core::notify("Somebody is filming you.");
  if (!reported || g_complaints.size() >= 8)
    return;
  g_complaints.push_back({wall() + core::randInt(60, 200), points, what});
  save();
}

// The reports arrive a little later.
void complaintsArrive()
{
  for (size_t i = 0; i < g_complaints.size(); ++i)
    if (wall() >= g_complaints[i].due)
    {
      const Complaint one = g_complaints[i];
      g_complaints.erase(g_complaints.begin() + long(i));
      core::notify("A complaint has been filed against you.");
      infraction(one.points, one.what.c_str());
      save();
      return;
    }
}

bool threat(const Ped& p)
{
  for (const auto& t : g_threats)
    if (t.first == p)
      return true;
  return false;
}

// Force that nothing justified: someone you hurt or killed who hadn't been hostile or armed.
void watchForce(double now)
{
  // Just come on duty (or back from a gap): who's hurt already isn't this shift's doing.
  static double s_last = -100;
  const bool priming = now - s_last > 5.0;
  s_last = now;
  std::vector<Ped> hostile = callouts::hostiles();
  for (const auto& list : {pursuit::fighters(), scene::attackers(), scene::brawlers(), dispatch::hostiles()})
    hostile.insert(hostile.end(), list.begin(), list.end());
  std::vector<Ped> around = game::nearbyPeds(70.f, 48);
  for (const Ped& p : around)
    if (game::armed(p))
      hostile.push_back(p);
  for (const Ped& p : hostile)
  {
    bool had = false;
    for (auto& t : g_threats)
      if (t.first == p)
        t.second = now, had = true;
    if (!had)
      g_threats.push_back({p, now});
  }
  g_threats.erase(std::remove_if(g_threats.begin(), g_threats.end(),
                                 [now](const std::pair<Ped, double>& t) { return now - t.second > 60.0; }),
                  g_threats.end());
  for (const Ped& p : game::casualties(game::pos(game::me()), 70.f))
    around.push_back(p);
  const Vehicle car = game::myVehicle();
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
    const bool justified = !custody && threat(p);
    const bool involved =
        contacts::known(p) || pursuit::involves(p) || pursuit::lost(p) || !callouts::reasonFor(p).empty();
    double hurtFor = 0;
    if (!dead && !(judged && *judged >= level))
    {
      auto f = std::find_if(g_fresh.begin(), g_fresh.end(), [&](const auto& e) { return e.first == p; });
      if (f == g_fresh.end())
      {
        if (g_fresh.size() > 100)
          g_fresh.erase(g_fresh.begin());
        g_fresh.push_back({p, now});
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
      continue;
    // (The mark of your car or your blows stays on someone: one first seen already marked was hurt before.)
    if (priming || std::find(g_clean.begin(), g_clean.end(), p) == g_clean.end())
      continue;
    if (dead)
      witnessed(p, true, 3, custody ? "a prisoner in your custody was killed"
                            : byCar ? "someone was run down and killed with your car"
                                    : "you killed someone who was no threat");
    else
      witnessed(p, false, 1, byCar ? "a bystander was struck by your car" : "a bystander was hurt by you");
  }
}

void requestTransfer(const std::string& to)
{
  if (g.transferAt != 0)
    return core::notify("A transfer request is already being looked at.");
  if (rankNow() < 1)
    return core::notify("Probationary officers can't transfer yet. Make Officer first.");
  if (g.hearingAt != 0)
    return core::notify("Not while a disciplinary case is open.");
  if (sheet().shifts - g.transferShift < 2)
    return core::notify("Serve two shifts before asking to move again.");
  if (to == g.department)
    return core::notify("That's your department already.");
  g.transferTo = to;
  g.transferAt = wall() + core::randInt(90, 200);
  core::notify("Transfer request to %s filed.", to.c_str());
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
  {
    static double s_fold = 0;
    if (now >= s_fold)
      s_fold = now + 3.0, foldCasual();
    return;
  }
  if (g_discipline)
    watchForce(now);
  if (now < s_slow)
    return;
  s_slow = now + 3.0;
  if (g.department.empty())
    g.department = duty::department(), save();
  progress();
  complaintsArrive();
  if (g.hearingAt != 0 && wall() >= g.hearingAt && !pursuit::active())
  {
    if (!g_hearingTold)
    {
      g_hearingTold = true;
      g_toldAt = wall();
      core::notify("Your disciplinary hearing is ready. Police menu > Career to give your account (5 minutes).");
    }
    if (wall() >= g_toldAt + 300) // five minutes from when you were told, not from when it was set
      decide(Plea::NoStatement);
  }
  if (g.transferAt != 0 && wall() >= g.transferAt)
  {
    g.transferAt = 0;
    if (careerrules::transferApproved(rankNow(), g.reprimands, core::randFloat(0.f, 1.f)))
    {
      g.department = g.transferTo;
      g.transferShift = sheet().shifts;
      ui::toast("Transfer approved", {"From your next shift you're with " + g.department + "."}, 10.0);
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
                             "On: ranks, certifications, hearings and transfers, and equipment and units that you unlock; this "
                             "shift counts toward them. Off: just play, with everything open; nothing this shift counts.",
                             [changed] {
                               save();
                               if (changed)
                                 changed();
                             }));
}

void shiftStarted()
{
  load();
  g_hearingTold = false;
  g_counted = duty::Stats{};
  // A new shift starts clean: reports still on their way from before it are dropped, and who is hurt is looked at afresh.
  if (!g_complaints.empty())
  {
    core::log("career: %d report(s) from before this shift dropped", int(g_complaints.size()));
    g_complaints.clear();
    save();
  }
  g_judged.clear();
  g_clean.clear();
  g_fresh.clear();
  if (!g_mode)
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
  core::notify("Assist logged: you backed up %s.", unit.c_str());
  save();
}

void booked(const std::vector<std::string>& charges)
{
  load();
  // They may or may not complain about it.
  if (g_mode && g_discipline && g_complaints.size() < 8 &&
      (charges.empty() || charges.front().rfind("No charges", 0) == 0) && core::chance(0.4f))
  {
    g_complaints.push_back({wall() + core::randInt(60, 200), 1, "you booked someone with nothing to charge them with"});
    save();
  }
}

void bogusCharges(const std::string& what, bool serious)
{
  load();
  if (!g_mode || !g_discipline)
    return;
  const bool reported = g_complaints.size() < 8 && (serious || core::chance(0.4f));
  core::log("career: charged someone with %s with nothing behind it: %s", what.c_str(), reported ? "reported" : "not reported");
  if (!reported)
    return;
  g_complaints.push_back({wall() + core::randInt(60, 200), serious ? 2 : 1,
                          "a judge found nothing behind your charge of " + what});
  save();
}

bool unlocked(Kit k)
{
  load();
  if (!g_mode || !g_unlocks)
    return true;
  return (g.kit >= 0 && ((g.kit >> int(k)) & 1)) || careerrules::reached(k, sheet());
}

std::string unlockText(Kit k)
{
  const careerrules::Issue& i = careerrules::issue(k);
  return core::fmt("unlocks at %d %s, you have %d.", i.need, i.unit, sheet().*(i.stat));
}

void lockedRows(ui::Items& items, std::initializer_list<Kit> kits)
{
  for (Kit k : kits)
  {
    if (unlocked(k))
      continue;
    const careerrules::Issue& i = careerrules::issue(k);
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
  g.bonus += 10;
  save();
}

bool has(Cert c)
{
  load();
  return g_mode && ((g.certs >> int(c)) & 1);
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

int suspendedSeconds()
{
  load();
  return g_mode ? int(std::max(0ll, g.suspendedUntil - wall())) : 0;
}

void open()
{
  load();
  ui::push({"Career", [](ui::Items& items) {
              if (!g_mode)
              {
                if (!duty::on())
                  return modeRow(items, {});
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
                next = core::fmt("Next: %s at %d points and %d shifts (you have %d and %d).",
                                 careerrules::rank(r + 1).name, careerrules::rank(r + 1).xp,
                                 careerrules::rank(r + 1).shifts, points, s.shifts);
              text("Rank", careerrules::rank(r).name, next, ui::kBlue);
              text("Department", g.department.empty() ? std::string("-") : duty::shortName(g.department),
                   "Where the go-on-duty page starts you.", 0u);
              text("Record", core::fmt("%d points", points),
                   core::fmt("BOLO arrests %d. Assists %d. Reprimands %d.", s.bolo, s.assists, g.reprimands), 0u);
              if (g.hearingAt != 0)
              {
                items.push_back(ui::section("Disciplinary hearing"));
                text("On file", core::fmt("%d points", g.points), g.log, ui::kRed);
                if (wall() >= g.hearingAt)
                {
                  items.push_back(ui::action("Own up to it", "Rarely cleared, but the worst outcomes are less likely.",
                                             [] { decide(Plea::OwnUp); }));
                  items.push_back(ui::action("Stand by your actions", "You may be cleared outright, or it goes worse.",
                                             [] { decide(Plea::StandBy); }));
                }
                else
                  text("Not convened yet", "", "You'll be told when it sits.", ui::kAmber);
              }
              if (g_unlocks)
              {
                items.push_back(ui::section("Equipment and units"));
                for (int i = 0; i < int(Kit::Count); ++i)
                {
                  const careerrules::Issue& k = careerrules::issue(Kit(i));
                  if (unlocked(Kit(i)))
                    text(k.name, "Unlocked", k.gives, ui::kGreen);
                  else
                    lockedRows(items, {Kit(i)});
                }
              }
              items.push_back(ui::section("Certifications"));
              for (int i = 0; i < int(Cert::Count); ++i)
              {
                const careerrules::Course& c = careerrules::course(Cert(i));
                if ((g.certs >> i) & 1)
                  text(c.name, "Certified", c.gives, ui::kGreen);
                else if (careerrules::eligible(Cert(i), s, r))
                  items.push_back(ui::action(std::string("Take the course: ") + c.name, c.gives, [i] {
                    g.certs |= 1 << i;
                    g.bonus += 40;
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
                std::vector<std::string> names, labels;
                for (const auto& d : duty::departmentList())
                  names.push_back(d.first), labels.push_back(duty::shortName(d.first));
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
