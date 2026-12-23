// The neighbourhood remembers. People you helped recognise you later and come over; places where trouble keeps
// happening become priority patrol areas; and where there was a shooting you can go back and find officers,
// investigators, a news crew and onlookers. Kept in mods\lpdfr\town.txt.
// lpdfr.ini: neighbourhood_memory, hotspots, crime_scenes (1/0), memory_after_minutes (20), scene_after_minutes (30).
#include "police.h"
#include "fleet.h"
#include "radio.h"
#include "townrules.h"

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

struct Neighbour // a resident back in the world
{
  Ped ped;
  int blip = 0;
  int index = -1;
  bool greeted = false;
  double since = 0, next = 0;
} g_neighbour;

struct Aftermath // a crime scene you've come back to
{
  bool on = false;
  std::vector<Ped> people;
  std::vector<std::pair<Ped, uint32_t>> jobs;
  std::vector<Vehicle> cars;
  Vector3 at{};
  double since = 0, nextJob = 0;
} g_aftermath;

bool g_making = false;
int g_gen = 0;
double g_aftermathOver = -1000; // when you last left one
int g_hotBlips[4] = {0, 0, 0, 0};

// The game's scenarios (the ones backup.cpp's officers use).
constexpr uint32_t kNotebook = 0x34609DACu, kClipboard = 0xD5BA327Du, kPhone = 0x924F0761u, kPhonePhoto = 0xF7356024u,
                   kCamera = 0x7A36875Au, kArms = 0x03F4C5C7u;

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

void rememberPed(const Ped& p, Memory kind)
{
  if (!g_memory || !game::exists(p) || game::dead(p) || !game::isHuman(p) || game::isCop(p) || game::storyPed(p))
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

// ---- Residents who remember you ----
void dropNeighbour()
{
  game::blipRemove(g_neighbour.blip);
  Ped p = g_neighbour.ped;
  if (game::exists(p))
  {
    game::unclaim(p);
    if (!contacts::known(p) && !pursuit::involves(p))
    {
      game::wander(p);
      game::release(p);
    }
  }
  g_neighbour = Neighbour{};
}

void buildNeighbour(int index, Vector3 at, float heading, int gen)
{
  if (gen != g_gen || index >= int(g_town.residents.size()))
    return;
  const townrules::Resident who = g_town.residents[size_t(index)];
  Ped p = fleet::spawnPed({core::fmt("0x%llX", (unsigned long long)who.model)}, at, heading);
  if (gen != g_gen)
  {
    if (game::exists(p))
      game::removePed(p);
    return;
  }
  g_making = false;
  if (!game::exists(p))
    return;
  game::keep(p);
  game::claim(p);
  persona::Override o;
  o.first = who.first, o.last = who.last;
  o.noWarrant = true;
  persona::setOverride(p, o);
  game::wander(p);
  g_neighbour = Neighbour{};
  g_neighbour.ped = p;
  g_neighbour.index = index;
  g_neighbour.since = core::now();
}

void findNeighbour()
{
  const Vector3 here = game::pos(game::me());
  for (size_t i = 0; i < g_town.residents.size(); ++i)
  {
    const townrules::Resident& r = g_town.residents[i];
    const Vector3 home = game::vec(r.x, r.y, r.z);
    const float d = game::dist2d(here, home);
    if (!townrules::ready(r, wall(), g_memoryAfter) || d > 90.f || d < 25.f)
      continue;
    Vector3 spot;
    float x = 0, y = 0;
    if (!fleet::footSpot(home, &spot) || (game::dist(spot, here) < 60.f && game::screenPos(spot, &x, &y)))
      continue;
    g_making = true;
    g_town.residents[i].seen = wall() - g_memoryAfter + 300; // (missed you: not again for five minutes)
    g_dirty = true;
    const int index = int(i), gen = g_gen;
    fleet::inBackground([index, spot, gen] { buildNeighbour(index, spot, core::randFloat(0.f, 360.f), gen); });
    return;
  }
}

void tickNeighbour(double now)
{
  const Ped p = g_neighbour.ped;
  if (!p.valid())
    return;
  if (!game::exists(p) || game::dead(p) || contacts::known(p) || pursuit::involves(p))
    return dropNeighbour();
  const float d = game::distTo(p);
  if (d > 150.f || (g_neighbour.greeted && now - g_neighbour.since > 45.0) || now - g_neighbour.since > 240.0)
    return dropNeighbour();
  if (now < g_neighbour.next || g_neighbour.index >= int(g_town.residents.size()))
    return;
  g_neighbour.next = now + 1.5;
  townrules::Resident& r = g_town.residents[size_t(g_neighbour.index)];
  const bool slow = !game::inVehicle(game::me()) || game::speed(game::myVehicle()) < 6.f;
  if (!g_neighbour.greeted)
  {
    if (d > 35.f || !slow || !game::clearLos(game::me(), p))
      return;
    if (r.kind != Memory::Cited && d > 3.5f)
    {
      if (!g_neighbour.blip)
      {
        g_neighbour.blip = game::blipAdd(game::pos(p), "blip_style_friendly", "blip_npc_target");
        core::notify("Someone who knows you is coming over.");
      }
      game::blipMove(g_neighbour.blip, game::pos(p));
      game::moveTo(p, game::offset(game::me(), 1.6f, 0.8f, 0.f), 2.f);
      return;
    }
    g_neighbour.greeted = true;
    g_neighbour.since = now;
    game::unclaim(p); // yours to talk to
    game::clearTasks(p, false);
    game::turnToFace(p, game::me());
    const char* line = r.kind == Memory::Helped    ? "Officer! I remember you. Thanks for helping me out."
                       : r.kind == Memory::Warned  ? "Hey, officer. You let me off with a warning. I've been careful since."
                                                   : "You're the one who wrote me that ticket. Great.";
    radio::pedSay(p, line, true);
    game::speak(p, r.kind == Memory::Cited ? game::speech::kInsult : game::speech::kGreetFriendly, game::me());
    r.seen = wall();
    g_dirty = true;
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
void endAftermath()
{
  for (Ped& p : g_aftermath.people)
    if (game::exists(p))
    {
      game::unclaim(p);
      const bool seen = game::inSight(p);
      game::release(p);
      if (!seen && !contacts::known(p))
        game::removePed(p);
      else if (seen)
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
  auto person = [&](const std::vector<std::string>& models, float dx, float dy, uint32_t job) {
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
    made.jobs.push_back({p, job});
  };
  auto face = [&]() -> std::vector<std::string> {
    return {core::fmt("0x%llX", (unsigned long long)faces[size_t(core::randInt(0, int(faces.size()) - 1))])};
  };
  // Investigators and an officer keeping people back.
  person(duty::streetOfficers(code, false), 0.8f, 0.4f, kClipboard);
  person(duty::streetOfficers(code, true), -1.2f, -0.2f, kNotebook);
  person(duty::streetOfficers(code, false), 3.5f, -2.5f, kArms);
  // The news crew, and people who've stopped to look.
  if (!faces.empty())
  {
    person(face(), -5.f, 3.f, kCamera);
    person(face(), -3.8f, 4.2f, kPhone);
    person(face(), 4.5f, 3.8f, kPhonePhoto);
    person(face(), 5.8f, 2.6f, kArms);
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
  if (now < g_aftermath.nextJob || d > 150.f)
    return;
  g_aftermath.nextJob = now + 6.0;
  for (const auto& j : g_aftermath.jobs)
    if (game::exists(j.first) && !game::dead(j.first) && !contacts::known(j.first) && !game::inScenario(j.first))
      game::scenario(j.first, j.second);
}
} // namespace

void released(const Ped& p, bool cited)
{
  load();
  rememberPed(p, cited ? Memory::Cited : Memory::Warned);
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
  if (!duty::on() || now < s_next)
    return;
  s_next = now + 0.5;
  load();
  if (now - s_last > 5.0) // just come on duty: what's on the counts already isn't news
    g_seen = duty::shift(), g_shooting = callouts::in1099() || scene::gunfight(), s_marks = 0;
  s_last = now;
  watch();
  tickNeighbour(now);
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
  if (g_memory && !g_neighbour.ped.valid() && !g_making)
    findNeighbour();
}

void clear()
{
  ++g_gen;
  g_making = false;
  dropNeighbour();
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
