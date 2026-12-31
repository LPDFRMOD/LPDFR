// Persistent criminals and BOLOs. Everyone you arrest, cite or lose is kept in mods\lpdfr\criminals.txt. Sentences run
// in real time; once out (or while still wanted) they can turn up again, on foot, looking the same. You recognise them,
// they remember you, and a wanted one may bolt. lpdfr.ini: criminals=0 turns reappearances off, criminal_minutes=N how
// often one may turn up (default 8), bolo_delay_minutes=N the soonest a suspect who got away is seen again (15).
// A BOLO says what they look like (pedlook.cpp), and the map has a circle to look for them in (searcharea.h), not a mark
// on the person: search_areas=0 for the mark where they were reported.
#include "police.h"
#include "carlook.h"
#include "fleet.h"
#include "lookwords.h"
#include "pedlook.h"
#include "plates.h"
#include "radio.h"
#include "rapsheet.h"
#include "searcharea.h"

#include <ctime>

namespace criminals
{
namespace
{
using rapsheet::Person;
using rapsheet::Status;

std::vector<Person> g_people;
bool g_loaded = false, g_unreadable = false, g_enabled = true;
float g_minutes = 8.f, g_delayMinutes = 15.f;
std::vector<std::pair<Ped, uint32_t>> g_bound; // people in the world who are on file
std::vector<std::pair<Ped, Person>> g_running; // who each runner was when they ran (the ped may be gone by the end)

struct Out // the one brought back into the world
{
  uint32_t id = 0;
  Ped ped;
  int blip = 0;
  bool spotted = false, greeted = false;
  double since = 0;
  bool told = false; // the sighting went out over the radio
  bool lost = false; // they got away from you a moment ago, and are still about
  searcharea::Area area;
} g_out;
Ped g_away; // got away just now: looked for from the next tick (the chase is still letting go of them)
uint32_t g_awayId = 0;
double g_awayAt = 0;
bool g_making = false;
int g_gen = 0;
double g_next = 0;

long long wall()
{
  return (long long)std::time(nullptr);
}

std::wstring path()
{
  return core::dataDir() + L"criminals.txt";
}

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("criminals", 1) != 0;
  g_minutes = std::max(1.f, ini.getf("criminal_minutes", 8.f));
  g_delayMinutes = std::max(0.f, ini.getf("bolo_delay_minutes", 15.f));
  FILE* f = _wfopen(path().c_str(), L"rb");
  if (!f)
  {
    // There but not readable: never written over.
    g_unreadable = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES;
    return;
  }
  std::string text;
  char buf[4096];
  for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;)
    text.append(buf, n);
  g_unreadable = ferror(f) != 0;
  fclose(f);
  g_people = rapsheet::parse(text);
  for (Person& p : g_people)
    rapsheet::refresh(p, wall());
  core::log("criminals: %d on file", int(g_people.size()));
}

void save()
{
  if (g_unreadable)
    return;
  rapsheet::prune(g_people);
  const std::wstring temp = path() + L".tmp";
  FILE* f = _wfopen(temp.c_str(), L"wb");
  if (!f)
    return core::log("criminals: could not write criminals.txt");
  const std::string text = rapsheet::serialize(g_people);
  const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
  if (fclose(f) != 0 || !ok || !MoveFileExW(temp.c_str(), path().c_str(), MOVEFILE_REPLACE_EXISTING))
    core::log("criminals: could not save criminals.txt");
}

Person* byId(uint32_t id)
{
  for (Person& p : g_people)
    if (p.id == id)
      return &p;
  return nullptr;
}

Person* bound(const Ped& ped)
{
  for (const auto& b : g_bound)
    if (b.first == ped)
      return byId(b.second);
  return nullptr;
}

void unbind(const Ped& ped)
{
  g_bound.erase(std::remove_if(g_bound.begin(), g_bound.end(),
                               [&](const std::pair<Ped, uint32_t>& b) { return b.first == ped; }),
                g_bound.end());
}

std::string label(const Person& p)
{
  return p.named ? p.first + " " + p.last : "Unknown " + p.desc;
}

// "white Buffalo, plate AH3 76Y": the car they're in, "" on foot.
std::string carOf(const Ped& ped)
{
  const Vehicle v = game::inVehicle(ped) ? game::vehicleOf(ped) : Vehicle{};
  if (!game::exists(v))
    return {};
  const std::string look = lookwords::carWords(carlook::describe(v)), plate = plates::of(v);
  return look.empty() || plate.empty() ? look : core::fmt("%s, plate %s", look.c_str(), plate.c_str());
}

// Who this ped is now, as a new file would have it.
Person describe(const Ped& ped)
{
  const persona::Record r = persona::of(ped);
  Person p;
  p.model = game::model(ped);
  p.first = r.first, p.last = r.last, p.license = r.license, p.warrant = r.warrant;
  p.desc = pedlook::who(ped);
  p.age = r.age, p.day = r.day, p.month = r.month, p.trait = r.trait, p.nerve = r.nerve, p.attitude = r.attitude;
  p.armed = r.armed;
  p.priors = r.priorArrests;
  p.named = persona::identified(ped);
  p.lastSeen = wall();
  return p;
}

// The file for this person: the one they're bound to, one with the same name and face, or a new one.
Person& file(const Ped& ped, const Person& now)
{
  if (Person* p = bound(ped))
  {
    p->named = p->named || now.named;
    return *p;
  }
  for (Person& p : g_people)
    if (p.model == now.model && p.first == now.first && p.last == now.last && p.status != Status::Dead)
    {
      p.named = p.named || now.named;
      g_bound.push_back({ped, p.id});
      return p;
    }
  Person fresh = now;
  for (const Person& p : g_people)
    fresh.id = std::max(fresh.id, p.id);
  ++fresh.id;
  g_people.push_back(fresh);
  g_bound.push_back({ped, fresh.id});
  return g_people.back();
}

const Person* running(const Ped& ped)
{
  for (const auto& r : g_running)
    if (r.first == ped)
      return &r.second;
  return nullptr;
}

void forgetRunner(const Ped& ped)
{
  for (auto& r : g_running)
    if (r.first == ped)
      pedlook::dropOutfit(r.second.outfit);
  g_running.erase(std::remove_if(g_running.begin(), g_running.end(),
                                 [&](const std::pair<Ped, Person>& r) { return r.first == ped; }),
                  g_running.end());
}

// The circle (or, where there can't be one, a mark where they were reported).
void showArea()
{
  game::blipRemove(g_out.blip);
  const searcharea::Area& a = g_out.area;
  if (pedlook::searchAreas())
    g_out.blip = game::blipArea(game::vec(a.x, a.y, a.z), a.radius);
  if (!g_out.blip)
    g_out.blip = game::blipAdd(game::vec(a.seenX, a.seenY, a.z), "blip_style_objective_minor", "blip_npc_target");
  core::log("criminals: search area %.0f m wide round %.0f %.0f, report %d%s", a.radius * 2.f, a.x, a.y, a.reports,
            g_out.lost ? " (just got away)" : "");
}

void reportAt(const Ped& ped)
{
  const Vector3 at = game::pos(ped);
  searcharea::report(g_out.area, at.x, at.y, at.z, game::inVehicle(ped), core::now(), core::randFloat(0.f, 1.f),
                     core::randFloat(0.f, 1.f));
  showArea();
}

// Someone reported them: who to look for, as they look now, and where.
void announce(Person& p)
{
  const Ped ped = g_out.ped;
  g_out.told = true;
  p.look = pedlook::full(ped);
  p.desc = pedlook::who(ped);
  reportAt(ped);
  const std::string brief = pedlook::brief(ped), where = radio::district(game::pos(ped));
  if (p.named)
    radio::say(core::fmt("All units, possible sighting of BOLO suspect %s %s in %s. Look for %s.", p.first.c_str(), p.last.c_str(),
                         where.c_str(), lookwords::withArticle(brief).c_str()));
  else
    radio::say(core::fmt("All units, possible sighting of a BOLO suspect in %s. Look for %s.", where.c_str(),
                         lookwords::withArticle(brief).c_str()));
  core::notify("BOLO sighting: %s. Look for: %s.", label(p).c_str(), p.look.c_str());
  save();
}

void dropOut()
{
  game::blipRemove(g_out.blip);
  g_out = Out{};
  g_next = core::now() + double(g_minutes) * 60.0 * core::randFloat(0.6f, 1.5f);
}

// Is the ped of this file out in the world right now?
bool about(uint32_t id)
{
  for (const auto& b : g_bound)
    if (b.second == id && game::exists(b.first) && !game::dead(b.first))
      return true;
  return false;
}

void build(uint32_t id, Vector3 at, float heading, int gen)
{
  if (gen != g_gen)
    return;
  const Person* p = byId(id);
  if (!p)
  {
    g_making = false;
    return;
  }
  const Person who = *p; // (making a ped waits: the list may change meanwhile)
  Ped ped = fleet::spawnPed({core::fmt("0x%llX", (unsigned long long)who.model)}, at, heading);
  if (who.outfit && game::exists(ped))
  {
    game::keep(ped);
    pedlook::wearOutfit(ped, who.outfit); // in what they had on when they got away (this waits a moment)
  }
  if (gen != g_gen || !byId(id))
  {
    if (game::exists(ped))
      game::removePed(ped);
    if (gen == g_gen)
      g_making = false;
    return;
  }
  g_making = false;
  if (!game::exists(ped))
  {
    core::log("criminals: %s couldn't be made", label(who).c_str());
    if (Person* q = byId(id))
      q->until = wall() + 3600;
    return;
  }
  game::keep(ped);
  persona::Override o;
  o.first = who.first, o.last = who.last, o.license = who.license;
  if (who.status == Status::Wanted)
    o.warrant = who.warrant.empty() ? std::string("Evading police") : who.warrant;
  else
    o.noWarrant = true;
  o.armed = who.armed ? 1 : -1;
  o.attitude = who.arrests > 0 ? (who.nerve > 60 ? 2 : 1) : who.attitude;
  o.age = who.age, o.day = who.day, o.month = who.month, o.priors = who.priors;
  o.trait = who.trait, o.nerve = who.nerve;
  persona::setOverride(ped, o);
  g_bound.push_back({ped, id});
  g_out = Out{};
  g_out.id = id;
  g_out.ped = ped;
  g_out.since = core::now();
  game::wander(ped);
  // (A wanted one's sighting goes out from tickOut, once the game has dressed them and they can be described.)
  core::log("criminals: %s is out and about, %.0f m from you", label(who).c_str(), game::distTo(ped));
}

void bringOne()
{
  const long long now = wall();
  std::vector<Person> pool = g_people;
  for (Person& p : pool)
    if (about(p.id))
      p.model = 0; // already in the world
  const int i = rapsheet::pick(pool, now, core::randFloat(0.f, 1.f));
  if (i < 0)
    return;
  const Vector3 here = game::pos(game::me());
  for (int tries = 0; tries < 10; ++tries)
  {
    const float a = core::randFloat(0.f, 6.2831853f), d = core::randFloat(45.f, 80.f);
    Vector3 spot;
    float x = 0, y = 0;
    if (!fleet::footSpot(game::vec(here.x + std::cos(a) * d, here.y + std::sin(a) * d, here.z), &spot) ||
        game::dist(spot, here) < 40.f || (game::dist(spot, here) < 120.f && game::screenPos(spot, &x, &y)))
      continue; // (the spot can be farther off than asked for: up to 140 m)
    g_making = true;
    const uint32_t id = pool[size_t(i)].id;
    const int gen = g_gen;
    const float heading = core::randFloat(0.f, 360.f);
    fleet::inBackground([id, spot, heading, gen] { build(id, spot, heading, gen); });
    return;
  }
}

void spotted(Person& p)
{
  g_out.spotted = true;
  if (p.named)
    persona::identify(g_out.ped);
  radio::chirp();
  game::blipRemove(g_out.blip); // the reported sighting: the mark is on them now
  if (p.status == Status::Wanted)
  {
    g_out.blip = game::blipAdd(game::pos(g_out.ped), "blip_style_enemy", "blip_npc_target");
    ui::toast("BOLO match: " + label(p),
              {"Wanted: " + (p.warrant.empty() ? std::string("evading police") : p.warrant) + ".",
               p.look.empty() ? "Last lost in " + p.district + ". Stop them." : core::fmt("They match: %s.", p.look.c_str())},
              10.0);
    radio::call("I've got eyes on a BOLO suspect.", nullptr, true);
    radio::say(core::fmt("Copy %s, BOLO suspect. Use caution.", radio::callsignSpoken().c_str()));
  }
  else
  {
    g_out.blip = game::blipAdd(game::pos(g_out.ped), "blip_style_objective_minor", "blip_npc_target");
    ui::toast("Familiar face: " + label(p),
              {p.history.empty() ? std::string("You've dealt with them before.") : p.history.back().text + ".",
               core::fmt("Arrests on your file: %d. Got away: %d.", p.arrests, p.escapes)},
              9.0);
  }
}

void tickOut()
{
  const Ped ped = g_out.ped;
  if (!ped.valid())
    return;
  Person* p = byId(g_out.id);
  if (!p || !game::exists(ped))
    return dropOut();
  if (game::dead(ped))
  {
    died(ped);
    dropOut();
    // (Nobody else has them: the body goes back to the game. It was kept for good.)
    if (!contacts::known(ped) && !pursuit::involves(ped) && !backup::medicsWith(ped) && callouts::reasonFor(ped).empty())
      game::release(ped);
    return;
  }
  const bool engaged = contacts::isStopped(ped) || contacts::inCustody(ped) || pursuit::involves(ped);
  if (engaged)
  {
    game::blipRemove(g_out.blip); // the stop or the chase marks them
    g_out.area.on = false;
    return;
  }
  if (g_out.lost && !game::kept(ped))
    game::keep(ped); // (a call they were part of lets go of them when it ends)
  const float d = game::distTo(ped);
  const double now = core::now();
  if (p->status == Status::Wanted && !g_out.told && !g_out.spotted && (pedlook::ready(ped) || now - g_out.since > 4.0))
    announce(*p);
  const Vector3 at = game::pos(ped);
  if (!g_out.spotted && searcharea::due(g_out.area, at.x, at.y, now))
  {
    // Seen again: a smaller circle. The first few go out over the radio, later ones only when they've left it.
    const searcharea::Area before = g_out.area;
    if (before.reports < searcharea::kReports || !searcharea::inside(before, at.x, at.y))
      reportAt(ped);
    else
      g_out.area.at = now;
    if (before.reports < searcharea::kReports)
      radio::say(searcharea::moved(before, at.x, at.y)
                     ? core::fmt("Update on the BOLO suspect: last seen heading %s in %s.",
                                 radio::headingWord(std::atan2(before.seenX - at.x, at.y - before.seenY) * 57.29578f),
                                 radio::district(at).c_str())
                     : core::fmt("Update on the BOLO suspect: still in the same area in %s.", radio::district(at).c_str()));
  }
  if (g_out.lost && !g_out.spotted && g_out.area.on && now - g_out.since > 300.0)
  {
    game::blipRemove(g_out.blip);
    g_out.area.on = false;
    core::notify("%s wasn't found. The BOLO stays out.", label(*p).c_str());
  }
  if (g_out.blip && g_out.spotted)
    game::blipMove(g_out.blip, game::pos(ped));
  if (!g_out.spotted && d < searcharea::foundAt(game::inVehicle(ped)) && game::clearLos(game::me(), ped))
    spotted(*p);
  if (g_out.spotted && !g_out.greeted && d < 9.f && !game::inVehicle(game::me()))
  {
    g_out.greeted = true;
    if (const char* line = rapsheet::memoryLine(*p, core::randFloat(0.f, 1.f)))
      radio::pedSay(ped, line, true);
    if (core::chance(rapsheet::fleeChance(*p)))
      pursuit::start(ped, "BOLO: wanted suspect");
    return;
  }
  const bool over = g_out.lost ? d > 700.f || (now - g_out.since > 300.0 && d > 90.f)
                               : d > 300.f || (now - g_out.since > 900.0 && d > 90.f);
  if (over && !game::inSight(ped))
  {
    p->until = std::max(p->until, wall() + core::randInt(10, 30) * 60);
    unbind(ped);
    Ped gone = ped;
    game::release(gone);
    game::removePed(gone);
    dropOut();
    save();
  }
}

// They got away a moment ago and are still about: they walk or drive on, and you can look for them.
void lookFor()
{
  const Ped ped = g_away;
  g_away = Ped{};
  if (!byId(g_awayId) || g_out.ped.valid() || g_making || !game::exists(ped) || game::dead(ped) || contacts::known(ped) ||
      pursuit::involves(ped))
    return;
  game::keep(ped);
  g_bound.push_back({ped, g_awayId});
  g_out = Out{};
  g_out.id = g_awayId, g_out.ped = ped, g_out.since = core::now();
  g_out.lost = g_out.told = true;
  g_out.area.wide = 1.7f;
  if (game::inVehicle(ped))
    game::driveWander(ped, game::vehicleOf(ped), 14.f, game::drive::kNormal);
  else
    game::wander(ped);
  reportAt(ped);
}
} // namespace

void fled(const Ped& ped)
{
  load();
  if (!game::exists(ped))
    return;
  Person p = describe(ped);
  if (const Person* on = bound(ped))
    p.named = p.named || on->named;
  p.severity = court::severity(persona::charges(ped));
  p.look = pedlook::full(ped);
  p.car = carOf(ped);
  forgetRunner(ped);
  p.outfit = pedlook::keepOutfit(ped);
  g_running.push_back({ped, p});
}

void escaped(const Ped& ped)
{
  load();
  const Person* snap = running(ped);
  if (!snap)
    return;
  Person now = *snap;
  for (auto& r : g_running)
    if (r.first == ped)
      r.second.outfit = 0; // (theirs from here on)
  forgetRunner(ped);
  const uint32_t outfit = now.outfit;
  now.outfit = 0;
  Person& p = file(ped, now);
  pedlook::dropOutfit(p.outfit);
  p.outfit = outfit;
  p.look = now.look, p.desc = now.desc;
  p.car = game::exists(ped) ? carOf(ped) : now.car; // (what they're in now: they may have left the first one)
  const std::string district = radio::district(game::pos(game::me()));
  if (p.warrant.empty())
    p.warrant = now.warrant.empty() ? std::string("Evading police") : now.warrant;
  const long long delay = (long long)(g_delayMinutes * 60.f * core::randFloat(1.f, 3.f));
  rapsheet::escaped(p, wall(), now.severity, delay, district);
  unbind(ped);
  if (g_out.ped == ped)
    dropOut();
  const bool about = game::exists(ped) && !game::dead(ped) && !g_out.ped.valid() && !g_making;
  if (about)
    g_away = ped, g_awayId = p.id, g_awayAt = core::now();
  // Spoken: the car without its plate, the clothes without the shoes.
  const std::string brief = game::exists(ped) ? pedlook::brief(ped) : p.look;
  const std::string car = p.car.substr(0, p.car.find(','));
  radio::say(core::fmt("All units, be on the lookout: %s, wanted for %s, last seen in %s%s.",
                       p.named ? (p.first + " " + p.last + ", " + brief).c_str() : lookwords::withArticle(brief).c_str(),
                       p.warrant.c_str(), district.c_str(),
                       car.empty() ? "" : core::fmt(" in %s", lookwords::withArticle(car).c_str()).c_str()));
  core::notify("BOLO issued: %s, wanted for %s. Look for: %s%s. %s", label(p).c_str(), p.warrant.c_str(), p.look.c_str(),
               p.car.empty() ? "" : core::fmt(", in %s", lookwords::withArticle(p.car).c_str()).c_str(),
               about ? "Where they were last seen is on your map." : "They stay wanted until someone brings them in.");
  save();
}

void booked(const Ped& ped, const std::vector<std::string>& charges)
{
  load();
  if (!game::exists(ped))
    return;
  Person now = describe(ped);
  now.named = true; // fingerprinted
  Person& p = file(ped, now);
  const bool wasWanted = p.status == Status::Wanted;
  if (!wasWanted && (charges.empty() || charges.front().rfind("No charges", 0) == 0))
  {
    ++p.meetings;
    rapsheet::note(p, wall(), "You booked them with no charges; released");
    p.until = wall() + 30 * 60;
    unbind(ped);
    forgetRunner(ped);
    if (g_out.ped == ped)
      dropOut();
    return save();
  }
  std::string list;
  for (size_t i = 0; i < charges.size() && i < 3; ++i)
    list += (list.empty() ? "" : ", ") + charges[i];
  // Career mode: not by a charge with nothing behind it.
  std::vector<std::string> real;
  const std::vector<chargelist::Proof> proof = persona::proof(ped);
  for (size_t i = 0; i < charges.size(); ++i)
    if (i >= proof.size() || proof[i] != chargelist::Proof::None)
      real.push_back(charges[i]);
  const int severity = court::severity(real);
  rapsheet::arrested(p, wall(), severity, rapsheet::jailSeconds(severity, core::randFloat(0.f, 1.f)), list);
  pedlook::dropOutfit(p.outfit); // (they'll have something else on when they're out)
  p.look.clear(), p.car.clear();
  if (wasWanted)
    career::boloArrest(p.first + " " + p.last);
  unbind(ped);
  forgetRunner(ped);
  if (g_out.ped == ped)
    dropOut();
  save();
}

void letGo(const Ped& ped, bool cited)
{
  load();
  if (!game::exists(ped) || (!cited && !bound(ped)))
    return;
  Person& p = file(ped, describe(ped));
  ++p.meetings;
  p.lastSeen = wall();
  rapsheet::note(p, wall(), cited ? "You cited them" : "You let them go");
  if (p.status != Status::Jailed)
    p.until = wall() + 30 * 60;
  unbind(ped);
  forgetRunner(ped);
  if (g_out.ped == ped)
    dropOut();
  save();
}

void died(const Ped& ped)
{
  load();
  Person* p = bound(ped);
  forgetRunner(ped);
  if (!p)
    return;
  p->status = Status::Dead;
  pedlook::dropOutfit(p->outfit);
  rapsheet::note(*p, wall(), "Deceased");
  unbind(ped);
  save();
}

void tick(double now)
{
  static double s_next = 0, s_refresh = 0;
  if (now < s_next || !duty::on())
    return;
  s_next = now + 0.5;
  load();
  if (now >= s_refresh)
  {
    s_refresh = now + 30.0;
    for (Person& p : g_people)
      rapsheet::refresh(p, wall());
    g_bound.erase(std::remove_if(g_bound.begin(), g_bound.end(),
                                 [](const std::pair<Ped, uint32_t>& b) { return !game::exists(b.first); }),
                  g_bound.end());
  }
  tickOut();
  if (g_away.valid() && now - g_awayAt > 2.0)
    lookFor();
  if (!g_enabled || g_out.ped.valid() || g_making)
    return;
  if (g_next == 0)
    g_next = now + core::randFloat(150.f, 300.f);
  std::string title, where;
  float dist = 0.f;
  bool code3 = false;
  if (now < g_next || pursuit::active() || contacts::stoppedCount() > 0 || contacts::custodyCount() > 0 ||
      dispatch::engaged() || callouts::status(&title, &dist, &where, &code3) >= 2)
    return;
  g_next = now + 60.0; // nobody to bring, or nowhere: tried again in a minute
  bringOne();
}

void clear()
{
  ++g_gen;
  g_making = false;
  if (game::exists(g_out.ped) && !contacts::known(g_out.ped) && !pursuit::involves(g_out.ped))
  {
    Ped gone = g_out.ped;
    game::release(gone);
    if (!game::inSight(gone))
      game::removePed(gone);
  }
  game::blipRemove(g_out.blip);
  g_out = Out{};
  g_away = Ped{};
  g_bound.clear();
  for (auto& r : g_running)
    pedlook::dropOutfit(r.second.outfit);
  g_running.clear();
  g_next = 0;
}

namespace
{
void addRow(ui::Items& items, const Person& p)
{
  std::string history;
  for (auto it = p.history.rbegin(); it != p.history.rend() && it - p.history.rbegin() < 4; ++it)
    history += it->text + ". ";
  const std::string status = p.status == Status::Wanted   ? "WANTED"
                             : p.status == Status::Jailed ? "In custody"
                             : p.status == Status::Dead   ? "Deceased"
                                                          : "At large, no warrant";
  items.push_back(ui::colored(ui::info(label(p), [status] { return status; },
                                       (p.status == Status::Wanted && !p.look.empty()
                                            ? core::fmt("Look for: %s. Last seen in %s%s. ", p.look.c_str(), p.district.c_str(),
                                                        p.car.empty() ? "" : core::fmt(" in %s", lookwords::withArticle(p.car).c_str()).c_str())
                                            : std::string()) +
                                           core::fmt("Age %d. Arrests %d, got away %d. ", p.age, p.arrests, p.escapes) + history),
                              p.status == Status::Wanted ? ui::kRed : 0u));
}
} // namespace

int rows(ui::Items& items, const std::string& heading, const std::string& typed)
{
  load();
  int n = 0;
  for (auto it = g_people.rbegin(); it != g_people.rend() && n < 40; ++it)
    if (records::matches(label(*it), typed))
    {
      if (!n++)
        items.push_back(ui::section(heading));
      addRow(items, *it);
    }
  return n;
}

int wanted()
{
  load();
  int n = 0;
  for (const Person& p : g_people)
    n += p.status == Status::Wanted;
  return n;
}

void open()
{
  load();
  ui::push({"BOLOs and criminal files", [](ui::Items& items) {
              auto row = [&](const Person& p) { addRow(items, p); };
              items.push_back(ui::section("Be on the lookout"));
              bool any = false;
              for (const Person& p : g_people)
                if (p.status == Status::Wanted)
                  row(p), any = true;
              if (!any)
                items.push_back(ui::info("No BOLOs", [] { return std::string(); },
                                         "A suspect who gets away from you is listed here until they're brought in."));
              items.push_back(ui::section("On file"));
              for (auto it = g_people.rbegin(); it != g_people.rend(); ++it)
                if (it->status != Status::Wanted)
                  row(*it);
            }});
}
} // namespace criminals
