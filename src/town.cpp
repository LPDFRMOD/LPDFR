// The neighbourhood remembers. What you did to people (helped, ticketed, held at gunpoint, cuffed for nothing, hurt, locked up
// or killed someone close to them) is kept, and they come over later to thank you or to have it out (meeting.cpp); places where trouble keeps
// happening become priority patrol areas; and where there was a shooting you can go back and find officers,
// investigators, a news crew and onlookers. Kept in mods\lpdfr\town.txt.
// lpdfr.ini: neighbourhood_memory, hotspots, crime_scenes (1/0), grudges (2 all, 1 nobody comes with a gun, 0 only words), memory_after_minutes (20), scene_after_minutes (30).
#include "police.h"
#include "anim.h"
#include "booking.h"
#include "fleet.h"
#include "radio.h"
#include "mdt.h"
#include "meeting.h"
#include "phone.h"
#include "townrules.h"
#include "waitrules.h"

#include <ctime>

namespace town
{
namespace
{
using townrules::Memory;

townrules::Town g_town;
bool g_loaded = false, g_unreadable = false, g_dirty = false;
bool g_memory = true, g_hotspots = true, g_scenes = true;
long long g_memoryAfter = 1200, g_sceneAfter = 1800;

// The people of the call you're on who weren't the ones in trouble with you: remembered if it goes on your record.
std::vector<Ped> g_helped;
duty::Stats g_seen;
bool g_shooting = false;

// Someone you're dealing with, or did something to: what you did, for when you part.
struct Dossier
{
  Ped ped;
  std::string first, last;
  uint64_t model = 0;
  Vector3 at{};
  double since = 0;
  bool male = true, yours = false, custody = false;  // (yours: stopped or arrested; custody: when last seen)
  bool gunpoint = false, cuffed = false, hurt = false;
  bool reason = false; // they ran, fought, or had something on them
};
std::vector<Dossier> g_dossiers;
std::vector<Ped> g_settled; // what you did to them is on file already (still around)

townrules::Resident g_visitor; // who's coming over, or talking to you (meeting.cpp)
meetrules::Act g_visit = meetrules::Act::Thanks;
int g_grudges = 2;                                    // lpdfr.ini grudges: 2 everything, 1 no guns, 0 only words
double g_lastVisit = -1e9, g_lastFight = 0, g_lastGun = 0, g_slowSince = 0;

// What somebody there does. Never one of the game's scenarios: some of them are gym moves (pull-ups), whatever they're called.
enum class Job
{
  Watch,
  Kneel, // down by where it happened
  Film,
  Call,
  Read
};
struct Worker
{
  Ped p;
  Job job = Job::Watch;
  int step = 0; // 0 not yet, 1 at it (Kneel: going down), 2 down, -1 not any more
  double at = 0;
};
// Down on a knee: the clips the medics and the coroner go down with (backup.cpp).
constexpr uint32_t kKneelIn = 0xB925A009u, kKneelBase = 0x6B4DB6F4u;
constexpr anim::Clip kKneelDown{kKneelIn, 0x5055E0ADu};   // enter_front_rf, 5.0 s: they stand about for the first half
constexpr anim::Clip kKneelStay{kKneelBase, 0x44E21C90u}; // base, goes round

struct Aftermath // a crime scene you've come back to
{
  bool on = false;
  std::vector<Ped> people;
  std::vector<Worker> jobs;
  std::vector<Vehicle> cars;
  Vector3 at{};
  double since = 0;
} g_aftermath;

bool g_making = false;
int g_gen = 0;
double g_aftermathOver = -1000; // when you last left one
int g_hotBlips[4] = {0, 0, 0, 0};

long long wall()
{
  return (long long)std::time(nullptr);
}

std::wstring path()
{
  return core::dataDir() + L"town.txt";
}

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_memory = ini.geti("neighbourhood_memory", 1) != 0;
  g_hotspots = ini.geti("hotspots", 1) != 0;
  g_grudges = ini.geti("grudges", 2);
  g_scenes = ini.geti("crime_scenes", 1) != 0;
  g_memoryAfter = 60ll * std::max(0, ini.geti("memory_after_minutes", 20));
  g_sceneAfter = 60ll * std::max(0, ini.geti("scene_after_minutes", 30));
  FILE* f = _wfopen(path().c_str(), L"rb");
  if (!f)
  {
    g_unreadable = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES; // there but not readable: kept
    return;
  }
  std::string text;
  char buf[4096];
  for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;)
    text.append(buf, n);
  g_unreadable = ferror(f) != 0;
  fclose(f);
  g_town = townrules::parse(text);
}

void save()
{
  g_dirty = false;
  if (g_unreadable)
    return;
  townrules::prune(g_town, wall());
  const std::wstring temp = path() + L".tmp";
  FILE* f = _wfopen(temp.c_str(), L"wb");
  if (!f)
    return core::log("town: could not write town.txt");
  const std::string text = townrules::serialize(g_town);
  const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
  if (fclose(f) != 0 || !ok || !MoveFileExW(temp.c_str(), path().c_str(), MOVEFILE_REPLACE_EXISTING))
    core::log("town: could not save town.txt");
}

const char* kLogKinds[] = {"helped", "let off with a warning", "ticketed", "kept long", "held at gunpoint", "cuffed and let go",
                           "hurt", "locked up", "killed"};

bool fits(const Ped& p) // someone who could remember you at all
{
  return game::exists(p) && game::isHuman(p) && !game::isPlayer(p) && !game::isCop(p) && !game::storyPed(p);
}

void rememberPed(const Ped& p, Memory kind)
{
  if (!g_memory || !fits(p) || game::dead(p))
    return;
  const persona::Record r = persona::of(p);
  const Vector3 at = game::pos(p);
  townrules::Resident who;
  who.kind = kind;
  who.model = game::model(p);
  who.first = r.first, who.last = r.last;
  who.x = at.x, who.y = at.y, who.z = at.z;
  who.when = who.seen = wall();
  townrules::remember(g_town, who);
  g_dirty = true;
}

// ---- What you did to whom ----
Dossier* dossierOf(const Ped& p)
{
  for (Dossier& d : g_dossiers)
    if (d.ped == p)
      return &d;
  return nullptr;
}

Dossier& dossier(const Ped& p, double now)
{
  if (Dossier* d = dossierOf(p))
    return *d;
  if (g_dossiers.size() >= 24)
    g_dossiers.erase(g_dossiers.begin());
  Dossier d;
  d.ped = p;
  const persona::Record r = persona::of(p);
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  d.first = r.first, d.last = r.last;
  d.male = !game::has(kIsPedMale) || PED::IS_PED_MALE(p) != FALSE;
  d.model = game::model(p);
  d.at = game::pos(p);
  d.since = now;
  g_dossiers.push_back(d);
  return g_dossiers.back();
}

void settled(const Ped& p)
{
  if (g_settled.size() >= 32)
    g_settled.erase(g_settled.begin());
  g_settled.push_back(p);
}

void keepInMind(const Dossier& d, Memory kind)
{
  townrules::Resident who;
  who.kind = kind;
  who.model = d.model;
  who.first = d.first, who.last = d.last;
  who.x = d.at.x, who.y = d.at.y, who.z = d.at.z;
  who.when = who.seen = wall();
  who.deserved = d.reason;
  townrules::remember(g_town, who);
  g_dirty = true;
  core::log("town: %s %s will remember you: %s%s", d.first.c_str(), d.last.c_str(), kLogKinds[int(kind)], d.reason ? " (with reason)" : "");
}

// Locked up, or dead: now and then somebody close to them takes it up with you.
void family(const Dossier& d, Memory kind, float odds)
{
  bool wasFamily = false;
  int n = 0;
  for (const townrules::Resident& r : g_town.residents)
  {
    n += townrules::kin(r.kind) ? 1 : 0;
    wasFamily = wasFamily || (townrules::kin(r.kind) && r.model == d.model && r.first == d.first && r.last == d.last);
  }
  townrules::forget(g_town, d.model, d.first, d.last);
  g_dirty = true;
  if (wasFamily || n >= 8 || !core::chance(odds))
    return;
  std::vector<uint64_t> faces; // somebody who lives around here
  for (const Ped& p : game::nearbyPeds(150.f, 48))
    if (fits(p) && !game::dead(p) && !game::claimed(p) && !contacts::known(p) && game::model(p) != d.model)
      faces.push_back(game::model(p));
  if (faces.empty())
    return core::log("town: nobody around to be family of %s %s", d.first.c_str(), d.last.c_str());
  townrules::Resident who;
  who.kind = kind;
  who.model = faces[size_t(core::randInt(0, int(faces.size()) - 1))];
  who.last = d.last;
  who.about = d.first, who.aboutMale = d.male;
  who.x = d.at.x, who.y = d.at.y, who.z = d.at.z;
  who.when = who.seen = wall();
  who.deserved = d.reason;
  townrules::remember(g_town, who);
  core::log("town: family of %s %s will remember you: %s%s", d.first.c_str(), d.last.c_str(), kLogKinds[int(kind)],
            d.reason ? " (with reason)" : "");
}

bool byYou(const Ped& p)
{
  const Vehicle car = game::myVehicle();
  return game::damagedBy(p, game::me()) || (game::exists(car) && game::damagedBy(p, car));
}

void observe(double now)
{
  if (!g_memory)
    return;
  for (const Ped& p : contacts::withYou())
    if (fits(p))
    {
      Dossier& d = dossier(p, now);
      d.yours = true;
      d.custody = contacts::inCustody(p);
      d.cuffed = d.cuffed || d.custody;
      const persona::Conduct& c = persona::conduct(p);
      d.reason = d.reason || c.fled || c.fledVehicle || c.fought || c.attacked || c.weaponFound || c.contrabandFound || c.stolenVehicle ||
                 c.dui || c.failedDriving || !persona::of(p).warrant.empty();
    }
  for (const std::vector<Ped>& some : {scene::attackers(), scene::brawlers(), callouts::hostiles()})
    for (const Ped& p : some)
      if (fits(p) && !game::dead(p))
        dossier(p, now).reason = true;
  // People who had nothing to do with it, and got hurt by you.
  for (const Ped& p : game::nearbyPeds(35.f, 32))
    if (fits(p) && !dossierOf(p) && std::find(g_settled.begin(), g_settled.end(), p) == g_settled.end() && byYou(p))
      dossier(p, now).hurt = true;

  const Ped aimed = game::armed(game::me()) ? Ped(game::aimedAt()) : Ped{};
  for (size_t i = 0; i < g_dossiers.size();)
  {
    Dossier& d = g_dossiers[i];
    const bool there = game::exists(d.ped);
    if (there && !game::dead(d.ped))
    {
      d.hurt = d.hurt || byYou(d.ped);
      d.gunpoint = d.gunpoint || (aimed.valid() && aimed == d.ped);
      if (contacts::known(d.ped) || pursuit::involves(d.ped) || (meeting::on() && meeting::with() == d.ped))
      {
        if (!contacts::inCustody(d.ped))
          d.custody = false; // (got away)
        ++i;
        continue;
      }
      if (!d.yours && game::distTo(d.ped) < 60.f && now - d.since < 90.0)
      {
        ++i;
        continue;
      }
    }
    // You've parted.
    const Dossier o = d;
    g_dossiers.erase(g_dossiers.begin() + ptrdiff_t(i));
    if (there)
      settled(o.ped);
    if (there && game::dead(o.ped))
    {
      if (byYou(o.ped))
        family(o, Memory::KinKilled, 0.6f);
      else
        townrules::forget(g_town, o.model, o.first, o.last), g_dirty = true;
    }
    else if (o.custody)
      family(o, Memory::KinJailed, 0.45f);
    else if (there && pursuit::lost(o.ped))
      continue; // (on the run from you: they won't come and say hello)
    else if (o.hurt)
      keepInMind(o, Memory::Hurt);
    else if (o.gunpoint && o.yours)
      keepInMind(o, Memory::Gunpoint);
  }
}

// ---- Residents who remember you ----
bool same(const townrules::Resident& a, const townrules::Resident& b)
{
  return a.model == b.model && a.last == b.last && a.about == b.about && (a.first == b.first || a.first.empty());
}

long long waitFor(const townrules::Resident& r)
{
  return g_memoryAfter * (1 + 2 * std::min(3, r.times)); // (each time they've been at you, longer before the next)
}

void buildVisitor(townrules::Resident who, Vector3 at, float heading, int gen)
{
  if (gen != g_gen)
    return;
  Ped p = fleet::spawnPed({core::fmt("0x%llX", (unsigned long long)who.model)}, at, heading);
  if (gen != g_gen)
  {
    if (game::exists(p))
      game::removePed(p);
    return;
  }
  g_making = false;
  if (!game::exists(p))
    return core::log("town: %s %s couldn't be put there", who.first.c_str(), who.last.c_str());
  game::keep(p);
  game::claim(p);
  const double now = core::now();
  meetrules::Lately lately;
  lately.sinceGun = now - g_lastGun, lately.sinceFight = now - g_lastFight;
  lately.onFoot = !game::inVehicle(game::me());
  lately.hostile = g_grudges >= 1, lately.guns = g_grudges >= 2;
  const Vector3 here = game::pos(game::me());
  for (const Ped& o : backup::officers())
    lately.officers += game::dist(game::pos(o), here) < 40.f ? 1 : 0;
  const meetrules::Who w{who.kind, townrules::temper(who), who.deserved, who.times};
  g_visit = meetrules::plan(w, lately, core::randFloat(0.f, 1.f));
  persona::Override o;
  o.first = who.first, o.last = who.last;
  o.noWarrant = true;
  o.attitude = townrules::good(who.kind) ? 0 : meetrules::grudge(w) >= 40 ? 2 : 1;
  if (g_visit == meetrules::Act::Ambush)
    o.armed = 1;
  persona::setOverride(p, o);
  if (who.first.empty()) // family: who they are is settled the first time
    for (townrules::Resident& r : g_town.residents)
      if (r.first.empty() && same(r, who))
      {
        r.first = who.first = persona::of(p).first;
        g_dirty = true;
        break;
      }
  g_visitor = who;
  meeting::begin(p, who, g_visit, g_grudges >= 1, wall());
}

// Somewhere on foot around you, out of your sight.
bool unseenSpot(Vector3 here, Vector3* out)
{
  for (int i = 0; i < 8; ++i)
  {
    const float a = core::randFloat(0.f, 6.2831853f), reach = core::randFloat(34.f, 62.f);
    Vector3 spot;
    float x = 0, y = 0;
    if (!fleet::footSpot(game::vec(here.x + std::cos(a) * reach, here.y + std::sin(a) * reach, here.z), &spot))
      continue;
    const float d = game::dist2d(spot, here);
    if (d < 28.f || d > 85.f || std::fabs(spot.z - here.z) > 7.f || game::screenPos(game::vec(spot.x, spot.y, spot.z + 1.f), &x, &y))
      continue;
    *out = spot;
    return true;
  }
  return false;
}

double betweenVisits()
{
  return g_memoryAfter > 0 ? 240.0 : 20.0;
}

void findVisitor(double now)
{
  const bool slow = !game::inVehicle(game::me()) || game::speed(game::myVehicle()) < 2.f;
  if (!slow)
    g_slowSince = now;
  std::string going;
  if (now - g_slowSince < 6.0 || now - g_lastVisit < betweenVisits() || meeting::on() || ui::isOpen() || mdt::up() ||
      callouts::active() || callouts::pending() || callouts::in1099() || contacts::custodyCount() > 0 || scene::gunfight() ||
      scene::fistfight() || ambient::status(&going))
    return;
  const Vector3 here = game::pos(game::me());
  std::vector<size_t> who;
  for (size_t i = 0; i < g_town.residents.size(); ++i)
  {
    const townrules::Resident& r = g_town.residents[i];
    // The sorer they are, the further they go to find you.
    const float reach = r.kind == Memory::KinKilled ? 450.f : r.kind >= Memory::Gunpoint ? 280.f : 130.f;
    if (townrules::ready(r, wall(), waitFor(r)) && game::dist2d(here, game::vec(r.x, r.y, r.z)) < reach)
      who.push_back(i);
  }
  Vector3 spot;
  if (who.empty() || !unseenSpot(here, &spot))
    return;
  townrules::Resident& r = g_town.residents[who[size_t(core::randInt(0, int(who.size()) - 1))]];
  r.seen = wall() - waitFor(r) + 300; // (missed you: not again for five minutes)
  g_dirty = true;
  g_making = true;
  const townrules::Resident copy = r;
  const int gen = g_gen;
  const float heading = std::atan2(spot.x - here.x, here.y - spot.y) * 57.29578f; // facing you
  fleet::inBackground([copy, spot, heading, gen] { buildVisitor(copy, spot, heading, gen); });
}

// How it went, for the next time.
void visited(meeting::End how, const Ped& who, double now)
{
  if (how == meeting::End::None)
    return;
  g_lastVisit = now;
  if (how != meeting::End::Missed && g_visit == meetrules::Act::Ambush)
    g_lastGun = now;
  if (how == meeting::End::Fought)
    g_lastFight = now;
  if (game::exists(who) && game::dead(who))
  {
    // They died of it: nobody who comes again.
    if (byYou(who))
    {
      if (std::find(g_settled.begin(), g_settled.end(), who) == g_settled.end()) // (it may just have been)
        dossier(who, now); // (their family is told when you part: observe)
    }
    else
    {
      townrules::forget(g_town, g_visitor.model, g_visitor.first, g_visitor.last);
      g_dirty = true;
    }
    return;
  }
  for (size_t i = 0; i < g_town.residents.size(); ++i)
  {
    townrules::Resident& r = g_town.residents[i];
    if (!same(r, g_visitor))
      continue;
    g_dirty = true;
    if (how == meeting::End::Missed)
      r.seen = wall() - waitFor(r) + 300;
    else if (how == meeting::End::Friendly || how == meeting::End::Settled || g_visit == meetrules::Act::Grumble || r.times >= 3)
    {
      core::log("town: %s %s has nothing more to say to you", r.first.c_str(), r.last.c_str());
      g_town.residents.erase(g_town.residents.begin() + ptrdiff_t(i));
    }
    else
      ++r.times, r.seen = wall();
    return;
  }
}

// ---- Trouble that builds up ----
void heat(Vector3 at, float amount)
{
  if (!g_hotspots)
    return;
  g_dirty = true;
  if (townrules::addHeat(g_town, at.x, at.y, amount, wall()))
  {
    const std::string where = radio::district(at);
    radio::say(core::fmt("All units, %s is now a priority patrol area.", where.c_str()));
    core::notify("%s is now a priority patrol area.", where.c_str());
  }
}

void markHot()
{
  std::vector<std::pair<float, const townrules::Cell*>> hot;
  for (const townrules::Cell& c : g_town.cells)
    if (townrules::heatNow(c, wall()) >= townrules::kHot)
      hot.push_back({townrules::heatNow(c, wall()), &c});
  std::sort(hot.begin(), hot.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  for (int i = 0; i < 4; ++i)
  {
    game::blipRemove(g_hotBlips[i]);
    if (g_hotspots && i < int(hot.size()))
    {
      const Vector3 at = game::vec((float(hot[size_t(i)].second->cx) + 0.5f) * townrules::kCell,
                                   (float(hot[size_t(i)].second->cy) + 0.5f) * townrules::kCell, game::pos(game::me()).z);
      g_hotBlips[i] = game::blipAdd(at, "blip_style_objective_minor", nullptr);
    }
  }
}

// What's happened since the last look, from your shift's own counts.
void watch()
{
  const duty::Stats& now = duty::shift();
  const Vector3 here = game::pos(game::me());
  if (now.callouts > g_seen.callouts)
  {
    heat(here, 2.f);
    for (const Ped& p : g_helped)
      rememberPed(p, Memory::Helped);
    g_helped.clear();
  }
  if (now.pursuits > g_seen.pursuits)
    heat(here, 2.f);
  g_seen = now;
  if (!callouts::active())
    g_helped.clear(); // that call didn't go on your record
  const bool shooting = callouts::in1099() || scene::gunfight();
  if (shooting && !g_shooting)
  {
    heat(here, 4.f);
    if (g_scenes)
    {
      townrules::addScene(g_town, here.x, here.y, here.z, wall());
      g_dirty = true;
    }
  }
  g_shooting = shooting;
  if (callouts::active())
    for (const callouts::Person& p : callouts::people())
      if ((p.tag == "VICTIM" || p.tag == "WITNESS") && game::exists(p.ped) &&
          std::find(g_helped.begin(), g_helped.end(), p.ped) == g_helped.end() && g_helped.size() < 8)
        g_helped.push_back(p.ped);
}

// ---- Going back to a scene ----
// They stop what they're doing: the scene is over, or something's up with them.
void leaveJob(Worker& w)
{
  if (w.step > 0 && w.job == Job::Kneel && game::exists(w.p))
    for (anim::Clip c : {kKneelDown, kKneelStay})
      anim::stop(w.p, c);
  if (w.step > 0 && w.job != Job::Kneel && w.job != Job::Watch)
    phone::use(w.p, phone::Use::None);
  w.step = -1;
}

void doJob(Worker& w, double now)
{
  if (w.step < 0)
    return;
  if (!game::exists(w.p) || game::dead(w.p) || game::ragdoll(w.p) || contacts::known(w.p) || pursuit::involves(w.p))
    return leaveJob(w);
  if (now < w.at)
    return;
  if (w.job == Job::Kneel)
  {
    const bool in = anim::ready(kKneelIn), base = anim::ready(kKneelBase);
    if (!anim::available() || !in || !base)
      return;
    anim::How how;
    if (w.step == 0)
    {
      how.from = 0.52f, how.in = 0.4f, how.flags = anim::kHoldEnd;
      anim::play(w.p, kKneelDown, how);
      w.step = 1, w.at = now + 2.3;
      return;
    }
    if (w.step == 1 || !anim::playing(w.p, kKneelStay))
    {
      how.in = 0.3f, how.flags = anim::kLoop;
      anim::play(w.p, kKneelStay, how);
    }
    w.step = 2, w.at = now + 3.0;
    return;
  }
  game::standStill(w.p, 60000);
  if (w.step == 0 && w.job != Job::Watch)
    phone::use(w.p, w.job == Job::Film ? phone::Use::Film : w.job == Job::Call ? phone::Use::Call : phone::Use::Read);
  w.step = 1, w.at = now + 50.0;
}

void endAftermath()
{
  for (Worker& w : g_aftermath.jobs)
    leaveJob(w);
  if (g_aftermath.on)
    for (uint32_t d : {kKneelIn, kKneelBase})
      anim::drop(d);
  for (Ped& p : g_aftermath.people)
    if (game::exists(p))
    {
      if (!contacts::known(p) && (transport::carrying(p) || booking::has(p))) // (booked: they're on their way to jail)
        continue;
      game::unclaim(p);
      if (contacts::known(p) || pursuit::involves(p)) // (one you stopped or took in is yours, not the scene's)
        continue;
      const bool seen = game::inSight(p);
      game::release(p);
      if (!seen)
        phone::drop(p), game::removePed(p);
      else
        game::wander(p);
    }
  for (Vehicle& v : g_aftermath.cars)
    if (game::exists(v) && v != game::myVehicle())
    {
      const bool seen = game::inSight(v);
      game::release(v);
      if (!seen)
        game::removeVehicle(v);
    }
  if (g_aftermath.on)
    g_aftermathOver = core::now();
  g_aftermath = Aftermath{};
}

void buildAftermath(Vector3 at, std::vector<uint64_t> faces, int gen)
{
  if (gen != g_gen)
    return;
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  Vector3 road = at, mid = at;
  float heading = 0.f;
  const bool onRoad = fleet::roadAt(at, &road, &heading);
  if (!fleet::footSpot(at, &mid))
    mid = at;
  Aftermath made;
  made.on = true;
  made.at = mid;
  made.since = core::now();
  auto person = [&](const std::vector<std::string>& models, float dx, float dy, Job job) {
    if (gen != g_gen)
      return;
    const Vector3 spot = game::vec(mid.x + dx, mid.y + dy, mid.z);
    const float face = std::atan2(dx, -dy) * 57.29578f; // looking at the middle of it
    Ped p = fleet::spawnPed(models, spot, face);
    if (!game::exists(p))
      return;
    game::keep(p);
    game::claim(p);
    game::ignoreWorld(p, true);
    made.people.push_back(p);
    Worker w;
    w.p = p, w.job = job;
    made.jobs.push_back(w);
  };
  auto face = [&]() -> std::vector<std::string> {
    return {core::fmt("0x%llX", (unsigned long long)faces[size_t(core::randInt(0, int(faces.size()) - 1))])};
  };
  // Investigators and an officer keeping people back.
  person(duty::streetOfficers(code, false), 0.8f, 0.4f, Job::Kneel);
  person(duty::streetOfficers(code, true), -1.2f, -0.2f, Job::Watch);
  person(duty::streetOfficers(code, false), 3.5f, -2.5f, Job::Watch);
  // The news crew, and people who've stopped to look.
  if (!faces.empty())
  {
    person(face(), -5.f, 3.f, Job::Film);
    person(face(), -3.8f, 4.2f, Job::Call);
    person(face(), 4.5f, 3.8f, Job::Film);
    person(face(), 5.8f, 2.6f, Job::Read);
  }
  if (onRoad && gen == g_gen)
  {
    Vehicle car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), code, sheriff),
                                      game::vec(road.x, road.y, road.z), heading, duty::departmentKey(), code);
    if (game::exists(car))
    {
      game::keep(car);
      fleet::holdUntilBuilt(car);
      elights::keep(car, true);
      made.cars.push_back(car);
    }
    Vehicle van;
    const uint64_t key = game::modelKey("speedo"); // the news van (the coroner's model)
    const Vector3 behind = game::vec(road.x - std::sin(heading * 0.01745329f) * -11.f,
                                     road.y + std::cos(heading * 0.01745329f) * -11.f, road.z);
    if (game::loadModel(key, 4000))
    {
      if (game::createVehicle(key, behind, heading, &van))
      {
        game::keep(van);
        made.cars.push_back(van);
      }
      game::releaseModel(key);
    }
  }
  if (gen != g_gen)
  {
    g_aftermath = made;
    endAftermath();
    return;
  }
  g_making = false;
  g_aftermath = made;
  core::notify("This is where the shooting was. Investigators and a news crew are still here.");
}

void findAftermath()
{
  const Vector3 here = game::pos(game::me());
  for (townrules::Scene& s : g_town.scenes)
  {
    const Vector3 at = game::vec(s.x, s.y, s.z);
    const float d = game::dist2d(here, at);
    float x = 0, y = 0;
    if (!townrules::ready(s, wall(), g_sceneAfter) || d < 70.f || d > 200.f || (d < 110.f && game::screenPos(at, &x, &y)))
      continue;
    std::vector<uint64_t> faces;
    for (const Ped& p : game::nearbyPeds(200.f, 48))
      if (game::isHuman(p) && !game::isCop(p) && !game::storyPed(p) && !game::claimed(p))
        faces.push_back(game::model(p));
    ++s.visits;
    s.when = std::min(s.when, wall() - g_sceneAfter); // (the second visit needs no new wait)
    g_dirty = true;
    g_making = true;
    const int gen = g_gen;
    fleet::inBackground([at, faces, gen] { buildAftermath(at, faces, gen); });
    return;
  }
}

void tickAftermath(double now)
{
  if (!g_aftermath.on)
    return;
  const float d = game::dist2d(game::pos(game::me()), g_aftermath.at);
  if (d > 260.f || now - g_aftermath.since > 600.0 || pursuit::active())
    return endAftermath();
  if (d < 150.f)
    for (Worker& w : g_aftermath.jobs)
      doJob(w, now);
}
} // namespace

void released(const Ped& p, bool cited)
{
  load();
  const double now = core::now();
  Dossier d;
  if (const Dossier* known = dossierOf(p))
    d = *known;
  g_dossiers.erase(std::remove_if(g_dossiers.begin(), g_dossiers.end(), [&](const Dossier& o) { return o.ped == p; }), g_dossiers.end());
  if (!g_memory || !d.ped.valid() || !fits(p))
    return rememberPed(p, cited ? Memory::Cited : Memory::Warned);
  d.reason = d.reason || cited;
  settled(p);
  keepInMind(d, d.hurt || byYou(p)      ? Memory::Hurt
                : d.cuffed              ? Memory::Cuffed
                : d.gunpoint            ? Memory::Gunpoint
                : cited                 ? Memory::Cited
                : now - d.since > 300.0 ? Memory::Kept
                                        : Memory::Warned);
}

void helped(const Ped& p)
{
  load();
  rememberPed(p, Memory::Helped);
}

void incident(Vector3 at, float amount)
{
  load();
  heat(at, amount);
}

bool hot(Vector3 at)
{
  load();
  return g_hotspots && townrules::heatAt(g_town, at.x, at.y, wall()) >= townrules::kHot;
}

void tick(double now)
{
  static double s_next = 0, s_slow = 0, s_marks = 0, s_last = -100;
  if (!duty::on())
    return;
  const Ped visitor = meeting::with();
  visited(meeting::tick(now), visitor, now);
  if (now < s_next)
    return;
  s_next = now + 0.5;
  load();
  if (now - s_last > 5.0) // just come on duty: what's on the counts already isn't news
  {
    g_seen = duty::shift(), g_shooting = callouts::in1099() || scene::gunfight(), s_marks = 0;
    // Nobody starts swinging in the first five minutes of a shift, or comes with a gun in the first fifteen.
    g_lastFight = std::max(g_lastFight, now - meetrules::kFightAgain + 300.0);
    g_lastGun = std::max(g_lastGun, now - meetrules::kGunAgain + 900.0);
    // Nor does anybody wait at the door for you (13 of 16 shifts began with one within six seconds).
    g_lastVisit = std::max(g_lastVisit, now - betweenVisits() + waitrules::kFirstVisit);
  }
  s_last = now;
  watch();
  observe(now);
  tickAftermath(now);
  if (now >= s_marks)
  {
    s_marks = now + 60.0;
    markHot();
    if (g_dirty)
      save();
  }
  if (now < s_slow)
    return;
  s_slow = now + 4.0;
  if (hot(game::pos(game::me())))
    ambient::hurry(150.0);
  if (g_making || pursuit::active() || contacts::stoppedCount() > 0 || dispatch::engaged())
    return;
  if (g_scenes && !g_aftermath.on && now - g_aftermathOver > 600.0)
    findAftermath();
  if (g_memory && !g_making)
    findVisitor(now);
}

void clear()
{
  ++g_gen;
  g_making = false;
  meeting::clear();
  g_dossiers.clear();
  g_settled.clear();
  endAftermath();
  for (int& b : g_hotBlips)
    game::blipRemove(b);
  g_helped.clear();
  if (g_loaded && g_dirty)
    save();
}

void open()
{
  load();
  ui::push({"Priority patrol areas", [](ui::Items& items) {
              std::vector<std::pair<float, townrules::Cell>> hot;
              for (const townrules::Cell& c : g_town.cells)
                if (townrules::heatNow(c, wall()) >= townrules::kHot)
                  hot.push_back({townrules::heatNow(c, wall()), c});
              std::sort(hot.begin(), hot.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
              if (hot.empty())
                items.push_back(ui::info("None yet", [] { return std::string(); },
                                         "Areas where calls, chases and shootings keep happening show up here."));
              for (size_t i = 0; i < hot.size() && i < 8; ++i)
              {
                const Vector3 at = game::vec((float(hot[i].second.cx) + 0.5f) * townrules::kCell,
                                             (float(hot[i].second.cy) + 0.5f) * townrules::kCell, game::pos(game::me()).z);
                items.push_back(ui::action(core::fmt("%s (%s)", radio::district(at).c_str(),
                                                     core::distance(game::dist2d(game::pos(game::me()), at)).c_str()),
                                           "Set the route there.", [at] { game::setWaypoint(at); }));
              }
            }});
}
} // namespace town
