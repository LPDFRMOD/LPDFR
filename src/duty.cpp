#include "police.h"

namespace duty
{
bool autoCallouts = true;
int calloutMinutes = 3;

namespace
{
bool g_on = false;
std::string g_mapStyle = "blip_style_friendly";
float g_bookingRange = 80.f;
double g_shiftStart = 0, g_nextWanted = 0;
Stats g_career, g_shift;

struct Station
{
  const char* name;
  float x, y, z;
  int blip = 0, mapBlip = 0;
  Ped sergeant;
  double nextSpawn = 0, nextTask = 0;
  bool facing = false;
};
const char* const kSergeantModel = "s_m_x_vc_policedispatch_00";
Station g_stations[] = {
    {"Hamlet Police Department", -2646.4f, -3536.8f, 10.4f},
};
constexpr float kLockerRange = 2.5f;

Vector3 contactPoint(const Station& s);
const Station* nearest(float* distance)
{
  const Vector3 here = game::pos(game::me());
  const Station* best = nullptr;
  float bestD = 1e9f;
  for (const Station& s : g_stations)
  {
    const float d = game::dist(here, contactPoint(s));
    if (d < bestD)
      bestD = d, best = &s;
  }
  if (distance)
    *distance = bestD;
  return best;
}

void ensureBlips()
{
  for (Station& s : g_stations)
  {
    // The persistent police style is blue and stays on the minimap's edge, but the pause map
    // leaves it out; a second blip (style from station_map_style in vcpdfr.ini) shows it there.
    if (!game::blipExists(s.blip))
    {
      s.blip = game::blipAdd(game::vec(s.x, s.y, s.z), "blip_style_cop_persistent", "blip_wanted_star");
      core::log("station minimap blip for %s: id %d", s.name, s.blip);
    }
    if (!game::blipExists(s.mapBlip))
    {
      s.mapBlip = game::blipAdd(game::vec(s.x, s.y, s.z), g_mapStyle.c_str(), "blip_wanted_star");
      core::log("station map blip for %s: style %s, id %d", s.name, g_mapStyle.c_str(), s.mapBlip);
    }
  }
}

Vector3 spot(const Station& s)
{
  return game::vec(s.x, s.y, s.z);
}

// Where you talk to the station: the sergeant if one stands there, otherwise the locker spot.
Vector3 contactPoint(const Station& s)
{
  return game::exists(s.sergeant) && !game::dead(s.sergeant) ? game::pos(s.sergeant) : spot(s);
}

void keepSergeant(Station& s, double now)
{
  const float d = game::dist(game::pos(game::me()), spot(s));
  if (game::exists(s.sergeant) && !game::dead(s.sergeant))
  {
    if (now < s.nextTask)
      return;
    s.nextTask = now + 1.0;
    if (!game::visible(s.sergeant))
      game::show(s.sergeant);
    const Ped self = game::me();
    if (game::distTo(s.sergeant) < 10.f)
    {
      // You are close: he drops the clipboard and keeps turning to you. The heading the game reports
      // for him does not match what he shows, so the turn task is renewed without checking it.
      if (!s.facing)
      {
        game::clearTasks(s.sergeant, true);
        s.facing = true;
      }
      game::turnToFace(s.sergeant, self);
      const Vector3 sp = game::pos(s.sergeant), me = game::pos(self);
      core::log("sergeant faces you: heading %.0f, towards you %.0f", game::heading(s.sergeant),
                std::atan2(-(me.x - sp.x), me.y - sp.y) * 57.29578f);
      s.nextTask = now + 3.0;
      return;
    }
    s.facing = false;
    if (!game::inScenario(s.sergeant))
      game::scenario(s.sergeant, game::scene::kClipboard);
    s.nextTask = now + 5.0;
    return;
  }
  if (d > 80.f || d < 4.f || now < s.nextSpawn)
    return;
  s.nextSpawn = now + 60.0;

  const uint64_t key = game::modelKey(kSergeantModel);
  for (const Ped& p : game::nearbyPeds(90.f, 64))
    if (game::model(p) == key && game::dist(game::pos(p), spot(s)) < 2.f)
    {
      s.sergeant = p;
      core::log("station %s: found the sergeant from an earlier copy", s.name);
      break;
    }
  if (!s.sergeant.valid() || !game::exists(s.sergeant))
  {
    const bool loaded = game::loadModel(key, 5000);
    Ped p;
    const bool made = loaded && game::createPed(key, spot(s), 75.f, &p);
    game::releaseModel(key);
    core::log("station %s: sergeant model loaded %d, spawned %d", s.name, loaded ? 1 : 0, made ? 1 : 0);
    if (!made)
      return;
    s.sergeant = p;
  }
  game::keep(s.sergeant);
  game::ignoreWorld(s.sergeant, true);
  game::setInvincible(s.sergeant, true);
  game::standStill(s.sergeant, -1);
  s.nextTask = now + 10.0;
}

std::wstring iniPath()
{
  return core::dataDir() + L"vcpdfr.ini";
}
}

void load()
{
  core::Ini ini;
  ini.load(iniPath());
  ui::setMenuKey(ini.geti("menu_key", VK_F5));
  g_mapStyle = ini.get("station_map_style", "blip_style_friendly");
  g_bookingRange = (std::max)(10.f, float(ini.geti("booking_range", 80)));
  autoCallouts = ini.geti("auto_callouts", 1) != 0;
  calloutMinutes = std::max(1, std::min(30, ini.geti("callout_minutes", 3)));
  g_career.arrests = ini.geti("career_arrests", 0);
  g_career.citations = ini.geti("career_citations", 0);
  g_career.callouts = ini.geti("career_callouts", 0);
  g_career.shifts = ini.geti("career_shifts", 0);
  g_career.stops = ini.geti("career_stops", 0);
}

void save()
{
  core::Ini ini;
  ini.load(iniPath());
  ini.seti("menu_key", ui::menuKey());
  ini.seti("auto_callouts", autoCallouts ? 1 : 0);
  ini.seti("callout_minutes", calloutMinutes);
  ini.seti("career_arrests", g_career.arrests);
  ini.seti("career_citations", g_career.citations);
  ini.seti("career_callouts", g_career.callouts);
  ini.seti("career_shifts", g_career.shifts);
  ini.seti("career_stops", g_career.stops);
  ini.save(iniPath());
}

bool on()
{
  return g_on;
}

void set(bool want)
{
  if (want == g_on)
    return;
  g_on = want;
  if (want)
  {
    g_shift = Stats{};
    g_shiftStart = core::now();
    ++g_career.shifts;
    game::storyPaused(true);
    core::notify("Sergeant: Morning, officer. You're on the board at %s. Stay safe out there.",
                 stationName().c_str());
    const int n = armory::equip(game::me());
    core::notify(n > 0 ? "Duty weapons issued: %d." : "No duty weapons could be issued (see vcpdfr.log).", n);
  }
  else
  {
    callouts::clear();
    backup::clear();
    contacts::clearAll();
    game::storyPaused(false);
    if (atStation())
      core::notify("Sergeant: Good work today. Get some rest.");
    core::notify("Off duty. Shift: %d arrests, %d citations, %d calls.", g_shift.arrests, g_shift.citations,
                 g_shift.callouts);
  }
  save();
}

bool atStation()
{
  float d = 0;
  return nearest(&d) && d <= kLockerRange && !game::inVehicle(game::me());
}

bool canBook()
{
  float d = 0;
  return nearest(&d) && d <= g_bookingRange;
}

std::string stationName()
{
  const Station* s = nearest(nullptr);
  return s ? s->name : "";
}

std::string stationDistance()
{
  float d = 0;
  if (!nearest(&d))
    return "-";
  return d < 1000.f ? core::fmt("%.0f m", d) : core::fmt("%.1f km", d / 1000.f);
}

void tick(double now)
{
  static double nextBlipCheck = 0;
  if (now >= nextBlipCheck)
  {
    ensureBlips();
    nextBlipCheck = now + 5.0;
  }
  for (Station& st : g_stations)
    keepSergeant(st, now);

  if (now >= g_nextWanted)
  {
    game::neverWanted(true);
    if (g_on)
      game::storyPaused(true);
    g_nextWanted = now + 1.0;
  }

  // Only read E here when you stand at the locker: reading it elsewhere uses up the press other prompts need.
  if (!atStation())
    return;
  const bool pressed = ui::keyPressed('E');
  const Station* s = nearest(nullptr);
  const bool sergeant = game::exists(s->sergeant) && !game::dead(s->sergeant);
  const std::string prompt =
      sergeant ? core::fmt("Duty sergeant: press E to %s", g_on ? "end your shift" : "start your shift")
               : core::fmt("%s locker room: press E to %s", s->name, g_on ? "go off duty" : "go on duty");
  ui::panel(-1.f, 0.86f, 0.f, {{prompt, ui::kWhite}}, 0.02f);
  if (pressed && !ui::isOpen())
  {
    if (g_on)
      clockOut();
    else
      clockIn();
  }
}

void clockIn()
{
  ui::show(uniform::picker([] {
    set(true);
    ui::close();
  }));
}

void clockOut()
{
  uniform::takeOff();
  set(false);
}

namespace
{
std::vector<int> g_testBlips;
const char* const kTestStyles[] = {
    "blip_style_friendly",       "blip_style_cop",          "blip_style_cop_persistent", "blip_style_enemy",
    "blip_style_neutral",        "blip_style_companion",    "blip_style_dead",           "blip_style_investigation",
    "blip_style_temporary_vehicle", "blip_style_personal_vehicle", "blip_style_objective", "blip_style_objective_minor",
    "blip_style_mission",        "blip_style_activity",     "blip_style_safehouse",      "blip_style_store",
    "blip_style_waypoint",       "blip_style_heat_vehicle", "blip_style_pickup_object",  "blip_style_pickup_weapon",
    "blip_style_loot_objective", "blip_style_parking_spot", "blip_style_race_finish"};
}

void blipTest()
{
  if (!g_testBlips.empty())
  {
    for (int& b : g_testBlips)
      game::blipRemove(b);
    g_testBlips.clear();
    core::notify("Blip test removed.");
    return;
  }
  const Station& s = g_stations[0];
  int i = 0;
  for (const char* st : kTestStyles)
  {
    const Vector3 at = game::vec(s.x + 60.f + float(i % 6) * 45.f, s.y - float(i / 6) * 45.f, s.z);
    const int b = game::blipAdd(at, st, "blip_wanted_star");
    core::log("blip test %d: %s -> id %d", i + 1, st, b);
    g_testBlips.push_back(b);
    ++i;
  }
  core::notify("Blip test: %d stars east of the station, 6 per row from west to east, rows going south.", i);
}

void shutdown()
{
  for (int& b : g_testBlips)
    game::blipRemove(b);
  g_testBlips.clear();
  for (Station& s : g_stations)
  {
    game::blipRemove(s.blip);
    game::blipRemove(s.mapBlip);
    game::removePed(s.sergeant);
  }
  game::neverWanted(false);
}

std::string shiftTime()
{
  if (!g_on)
    return "-";
  const int s = int(core::now() - g_shiftStart);
  return core::fmt("%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
}

Stats& career()
{
  return g_career;
}

Stats& shift()
{
  return g_shift;
}

void countArrest()
{
  ++g_career.arrests;
  ++g_shift.arrests;
  save();
}

void countCitation()
{
  ++g_career.citations;
  ++g_shift.citations;
  save();
}

void countCallout()
{
  ++g_career.callouts;
  ++g_shift.callouts;
  save();
}

void countStop()
{
  ++g_career.stops;
  ++g_shift.stops;
}
}
