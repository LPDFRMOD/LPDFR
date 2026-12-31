// Dynamic dispatch: other units work their own incidents at the game's named places, and you hear it on the radio.
// Some turn into an officer calling for help or a pursuit: get there (Radio menu > Respond sets the route) and the
// scene is real. lpdfr.ini: dispatch_incidents=0 turns it off, dispatch_minutes=N how often one starts (default 4).
#include "police.h"
#include "booking.h"
#include "fleet.h"
#include "radio.h"
#include "incidents.h"

namespace dispatch
{
namespace
{
#include "places.inc"
using incidents::Stage;
using incidents::Type;

struct Incident
{
  Type type = Type::TrafficStop;
  std::string unit, place;
  Vector3 at{}, to{};
  Stage stage = Stage::Assigned;
  double until = 0, report = 0;
  bool accepted = false;
  int blip = 0;
};
std::vector<Incident> g_list;

struct Scene // the incident you got to: its people are real
{
  bool on = false, pursuit = false, there = false; // there: you got close
  std::string unit;
  Vector3 at{};
  Vehicle car;
  Ped officer;
  std::vector<Ped> suspects;
  std::vector<bool> reacted;
  double closeSince = 0, farSince = 0, started = 0;
} g_scene;

struct Leaving
{
  Ped officer;
  Vehicle car;
  double since = 0, drive = 0;
};
std::vector<Leaving> g_leaving;

bool g_read = false, g_enabled = true, g_making = false;
float g_minutes = 4.f;
double g_next = 0;
int g_gen = 0;

void settings()
{
  if (g_read)
    return;
  g_read = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("dispatch_incidents", 1) != 0;
  g_minutes = std::max(1.f, ini.getf("dispatch_minutes", 4.f));
}

const Place* placeNear(Vector3 from, float lo, float hi)
{
  std::vector<const Place*> options;
  for (const Place& p : kPlaces)
  {
    const float d = game::dist2d(from, game::vec(p.x, p.y, p.z));
    if (d >= lo && d <= hi)
      options.push_back(&p);
  }
  return options.empty() ? nullptr : options[size_t(core::randInt(0, int(options.size()) - 1))];
}

std::string otherUnit()
{
  static const char* const kUnits[] = {"1 Adam 4",  "2 Mary 14",   "3 David 9",  "4 King 22",
                                       "5 Lincoln 7", "6 Robert 31", "2 Frank 18", "3 Sam 6"};
  for (int tries = 0; tries < 20; ++tries)
  {
    const std::string u = kUnits[core::randInt(0, 7)];
    bool used = u == radio::callsignSpoken() || u == g_scene.unit;
    for (const Incident& i : g_list)
      used = used || i.unit == u;
    if (!used)
      return u;
  }
  return "9 Ocean 2";
}

bool joinable(Stage s)
{
  return s == Stage::NeedsHelp || s == Stage::Pursuit;
}

void setStage(Incident& i, Stage s, double now)
{
  float lo = 0, hi = 0;
  incidents::lasts(s, &lo, &hi);
  i.stage = s;
  i.until = now + core::randFloat(lo, hi);
}

void create(double now)
{
  const Place* p = placeNear(game::pos(game::me()), 250.f, 1500.f);
  if (!p)
    p = placeNear(game::pos(game::me()), 250.f, 4000.f);
  if (!p)
    return;
  Incident i;
  i.type = Type(core::randInt(0, int(Type::Count) - 1));
  i.unit = otherUnit();
  i.place = p->name;
  i.at = game::vec(p->x, p->y, p->z);
  setStage(i, Stage::Assigned, now);
  g_list.push_back(i);
  radio::say(core::fmt("%s, %s at %s, %s.", i.unit.c_str(), incidents::kind(i.type).radio, i.place.c_str(),
                       radio::district(i.at).c_str()));
  radio::unit(i.unit, "Copy, en route.");
}

void advance(Incident& i, double now)
{
  bool free = callouts::available() && !pursuit::active() && !g_scene.on && !g_making;
  for (const Incident& o : g_list)
    free = free && !joinable(o.stage);
  const Stage from = i.stage;
  const Stage next = incidents::advance(from, i.type, core::randFloat(0.f, 1.f), free);
  setStage(i, next, now);
  const std::string where = radio::district(i.at);
  switch (next)
  {
  case Stage::OnScene:
    radio::unit(i.unit, core::fmt("%s, on scene at %s.", i.unit.c_str(), i.place.c_str()));
    break;
  case Stage::NeedsHelp:
    radio::unit(i.unit, core::fmt("%s, I need another unit at %s, now!", i.unit.c_str(), i.place.c_str()));
    radio::say(core::fmt("All units, officer needs assistance at %s, %s.", i.place.c_str(), where.c_str()));
    core::notify("%s needs help at %s. Respond from the police menu.", i.unit.c_str(), i.place.c_str());
    i.blip = game::blipAdd(i.at, "blip_style_enemy", nullptr);
    break;
  case Stage::Pursuit:
  {
    const Place* to = placeNear(i.at, 600.f, 1800.f);
    i.to = to ? game::vec(to->x, to->y, to->z) : i.at;
    radio::unit(i.unit, core::fmt("%s, I'm in pursuit from %s!", i.unit.c_str(), i.place.c_str()));
    radio::say(core::fmt("All units, %s is in pursuit in %s. Any unit able to join?", i.unit.c_str(), where.c_str()));
    core::notify("%s is in a pursuit. Join from the police menu.", i.unit.c_str());
    i.blip = game::blipAdd(i.at, "blip_style_enemy", "blip_car");
    i.report = now + 25.0;
    break;
  }
  case Stage::Closed:
    if (from == Stage::OnScene)
      radio::unit(i.unit, core::fmt("%s, code four at %s.", i.unit.c_str(), i.place.c_str()));
    else
      radio::say(core::fmt("All units, %s has enough hands now. Disregard.", i.unit.c_str()));
    break;
  case Stage::Assigned:
    break;
  }
}

// An ordinary driver nearby to be the one they're chasing.
Ped findDriver(Vector3 toward)
{
  Ped best;
  float bestD = 1e9f;
  for (const Vehicle& v : game::nearbyVehicles(220.f, 48))
  {
    const Ped d = game::driverOf(v);
    if (v == game::myVehicle() || !game::exists(d) || game::dead(d) || game::isPlayer(d) || !game::isHuman(d) ||
        game::isCop(d) || game::storyPed(d) || game::claimed(d) || contacts::known(d) || elights::lightBar(v) == 1 ||
        game::distTo(v) < 25.f)
      continue;
    const float to = game::dist(game::pos(v), toward);
    if (to < bestD)
      bestD = to, best = d;
  }
  return best;
}

bool joinPursuit(const Incident& i, double now)
{
  const Ped driver = findDriver(i.at);
  if (!driver.valid())
    return false;
  persona::conduct(driver).extra.push_back("Fled a traffic stop");
  pursuit::start(driver, "Assisting another unit");
  if (!pursuit::involves(driver))
    return false;
  g_scene = Scene{};
  g_scene.on = g_scene.pursuit = true;
  g_scene.unit = i.unit;
  g_scene.suspects = {driver};
  g_scene.started = now;
  radio::unit(i.unit, "That's them right by you! Take the lead, I'm behind!");
  return true;
}

// Stopped, in custody, in a chase or booked (on the way to jail, no longer in your custody): not this scene's to let go.
bool taken(const Ped& s)
{
  return contacts::isStopped(s) || contacts::inCustody(s) || pursuit::involves(s) ||
         (!contacts::known(s) && (transport::carrying(s) || booking::has(s)));
}

void abandon(Ped officer, Vehicle car, std::vector<Ped> suspects)
{
  for (Ped& s : suspects)
    if (game::exists(s) && !taken(s))
    {
      contacts::dropSuspect(s);
      game::ignoreWorld(s, false);
      game::release(s);
      if (!game::inSight(s))
        game::removePed(s);
    }
  if (game::exists(officer))
  {
    game::unclaim(officer);
    game::release(officer);
    if (!game::inSight(officer))
      game::removePed(officer);
  }
  if (game::exists(car) && car != game::myVehicle())
  {
    const bool seen = game::inSight(car);
    game::release(car);
    if (!seen)
      game::removeVehicle(car);
  }
}

// The officer in trouble, their car and whoever is on them, made at the place.
void build(std::string unit, Vector3 at, std::vector<uint64_t> faces, int gen)
{
  if (gen != g_gen)
    return;
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  Vector3 road = at, foot = at;
  float heading = 0.f;
  fleet::roadAt(at, &road, &heading);
  if (!fleet::footSpot(at, &foot))
    foot = road;
  Vehicle car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), code, sheriff), road, heading,
                                    duty::departmentKey(), code);
  if (game::exists(car))
  {
    game::keep(car);
    fleet::holdUntilBuilt(car); // not seen half built
    elights::keep(car, true);
  }
  Ped officer = fleet::spawnPed(duty::streetOfficers(code, false), foot, heading);
  std::vector<Ped> suspects;
  const int n = core::chance(0.35f) ? 2 : 1;
  for (int k = 0; k < n && gen == g_gen; ++k)
  {
    const uint64_t face = faces[size_t(core::randInt(0, int(faces.size()) - 1))];
    const Ped s = fleet::spawnPed({core::fmt("0x%llX", (unsigned long long)face)},
                                  game::vec(foot.x + 1.5f + float(k), foot.y + 1.f - 2.f * float(k), foot.z), heading);
    if (game::exists(s))
      suspects.push_back(s);
  }
  if (gen != g_gen || !game::exists(officer) || suspects.empty())
  {
    if (gen == g_gen)
    {
      g_making = false;
      radio::unit(unit, "Disregard, they've run off. Code four.");
    }
    abandon(officer, car, suspects);
    return;
  }
  g_making = false;
  game::keep(officer);
  game::claim(officer);
  game::ignoreWorld(officer, true);
  for (const Ped& s : suspects)
  {
    game::keep(s);
    game::ignoreWorld(s, true);
    contacts::addSuspect(s);
    persona::conduct(s).extra.push_back("Assault on a police officer");
    game::fight(s, officer);
  }
  game::fight(officer, suspects.front());
  g_scene = Scene{};
  g_scene.on = true;
  g_scene.unit = unit;
  g_scene.at = foot;
  g_scene.car = car;
  g_scene.officer = officer;
  g_scene.suspects = suspects;
  g_scene.reacted.assign(suspects.size(), false);
  g_scene.started = core::now();
  core::notify("%s is fighting with %d suspect%s. Help them.", unit.c_str(), int(suspects.size()),
               suspects.size() == 1 ? "" : "s");
}

bool materialize(const Incident& i)
{
  // Their faces: people of the kind that are about here.
  std::vector<uint64_t> faces;
  for (const Ped& p : game::nearbyPeds(200.f, 48))
    if (game::isHuman(p) && !game::isCop(p) && !game::storyPed(p) && !game::inVehicle(p) && !game::claimed(p))
      faces.push_back(game::model(p));
  if (faces.empty())
    return false;
  g_making = true;
  const std::string unit = i.unit;
  const Vector3 at = i.at;
  const int gen = g_gen;
  fleet::inBackground([unit, at, faces, gen] { build(unit, at, faces, gen); });
  return true;
}

void finish(bool helped, const char* why)
{
  core::log("dispatch: %s's incident over (%s)", g_scene.unit.c_str(), why);
  if (helped)
  {
    radio::unit(g_scene.unit, "Thanks for the backup. I owe you one.");
    career::assisted(g_scene.unit);
  }
  if (!g_scene.pursuit)
  {
    std::vector<Ped> loose = g_scene.suspects;
    if (game::exists(g_scene.officer) && !game::dead(g_scene.officer) && game::exists(g_scene.car) &&
        !game::dead(g_scene.car))
    {
      for (Ped& s : loose)
        if (game::exists(s) && !taken(s))
        {
          contacts::dropSuspect(s);
          game::ignoreWorld(s, false);
          game::release(s);
        }
      game::clearTasks(g_scene.officer, false);
      game::enterVehicle(g_scene.officer, g_scene.car, -1, 1.f);
      g_leaving.push_back({g_scene.officer, g_scene.car, core::now(), 0});
    }
    else
      abandon(g_scene.officer, g_scene.car, loose);
  }
  g_scene = Scene{};
}

void tickScene(double now)
{
  if (!g_scene.on)
    return;
  if (g_scene.pursuit)
  {
    const Ped s = g_scene.suspects.front();
    for (const Ped& r : pursuit::runnersAll())
      if (r == s)
        return;
    const bool caught = game::exists(s) && !pursuit::lost(s) && (contacts::known(s) || game::dead(s));
    return finish(caught, caught ? "suspect caught" : "suspect lost");
  }
  if (!game::exists(g_scene.officer) || game::dead(g_scene.officer))
  {
    radio::say("All units, officer down! Officer down!");
    return finish(false, "officer down");
  }
  const Ped me = game::me();
  int open = 0, held = 0;
  for (size_t k = 0; k < g_scene.suspects.size(); ++k)
  {
    const Ped s = g_scene.suspects[k];
    if (game::exists(s) && (contacts::inCustody(s) || game::dead(s) || (contacts::isStopped(s) && !pursuit::involves(s))))
      ++held;
    else if (game::exists(s) && (pursuit::involves(s) ? !pursuit::lost(s) : game::dist2d(game::pos(s), g_scene.at) < 150.f))
      ++open;
  }
  g_scene.there = g_scene.there || game::distTo(g_scene.officer) < 60.f;
  if (open == 0)
    return finish(held > 0 && g_scene.there, "no suspects left");
  // You've walked up to it: each of them decides once what to do about you.
  if (!game::inVehicle(me) && game::distTo(g_scene.officer) < 14.f)
  {
    if (g_scene.closeSince == 0)
      g_scene.closeSince = now;
  }
  if (g_scene.closeSince != 0 && now - g_scene.closeSince > 3.0)
  {
    bool gaveUp = false;
    Ped fighting;
    for (size_t k = 0; k < g_scene.suspects.size(); ++k)
    {
      const Ped s = g_scene.suspects[k];
      if (g_scene.reacted[k] || !game::exists(s) || game::dead(s) || contacts::inCustody(s))
        continue;
      g_scene.reacted[k] = true;
      const float r = core::randFloat(0.f, 1.f);
      if (r < 0.45f)
      {
        game::clearTasks(s, true);
        game::handsUp(s, me, 60000);
        contacts::hold(s, 60.0);
        radio::react(s, radio::Line::Surrender);
        gaveUp = true;
      }
      else if (r < 0.7f)
        pursuit::start(s, "Attacked an officer");
      else
      {
        game::fight(s, me);
        fighting = s;
      }
    }
    if (gaveUp)
    {
      game::clearTasks(g_scene.officer, false); // no hitting someone with their hands up
      if (fighting.valid())
        game::fight(g_scene.officer, fighting);
    }
  }
  g_scene.farSince = game::dist2d(game::pos(game::me()), g_scene.at) > 350.f && !pursuit::active() ? (g_scene.farSince == 0 ? now : g_scene.farSince)
                                                                            : 0;
  if ((g_scene.farSince != 0 && now - g_scene.farSince > 30.0) || now - g_scene.started > 600.0)
    finish(false, "left behind");
}

void tickLeaving(double now)
{
  for (size_t i = 0; i < g_leaving.size();)
  {
    Leaving& l = g_leaving[i];
    if (!game::exists(l.officer) || !game::exists(l.car) || now - l.since > 90.0 ||
        (now - l.since > 8.0 && !game::inSight(l.officer)))
    {
      abandon(l.officer, l.car, {});
      g_leaving.erase(g_leaving.begin() + long(i));
      continue;
    }
    if (game::inVehicle(l.officer) && l.drive == 0)
    {
      l.drive = now;
      elights::keep(l.car, false);
      game::driveWander(l.officer, l.car, 16.f, game::drive::kNormal);
    }
    ++i;
  }
}
} // namespace

bool enabled()
{
  settings();
  return g_enabled;
}

// (On your way there counts: 4 of the first 6 had a call offered on top.)
bool engaged()
{
  return g_scene.on || g_making ||
         std::any_of(g_list.begin(), g_list.end(), [](const Incident& i) { return i.accepted && joinable(i.stage); });
}

std::vector<Ped> hostiles()
{
  std::vector<Ped> out;
  if (g_scene.on && !g_scene.pursuit)
    for (const Ped& s : g_scene.suspects)
      if (game::exists(s) && !game::dead(s) && !contacts::inCustody(s) && !contacts::isStopped(s))
        out.push_back(s);
  return out;
}

std::vector<Ped> officers()
{
  std::vector<Ped> out;
  if (g_scene.on && !g_scene.pursuit && game::exists(g_scene.officer) && !game::dead(g_scene.officer))
    out.push_back(g_scene.officer);
  return out;
}

namespace
{
// You're working with people: who goes where can wait until you're done.
bool handsFull(double now)
{
  std::string title, where;
  float dist = 0.f;
  bool code3 = false;
  return callouts::status(&title, &dist, &where, &code3) == 3 || contacts::stoppedCount() > 0 || now - contacts::lastTalk() < 10.0;
}
} // namespace

void tick(double now)
{
  static double s_next = 0;
  if (now < s_next || !duty::on())
    return;
  const double dt = s_next == 0 ? 0.5 : std::min(2.0, now - s_next + 0.5);
  s_next = now + 0.5;
  settings();
  tickLeaving(now);
  tickScene(now);
  if (!g_enabled)
    return;
  if (g_next == 0)
    g_next = now + core::randFloat(40.f, 90.f);
  const bool talking = voice::transmitting();
  // Routine radio of the others waits, a little apart, so that it doesn't all come the moment you're done. What asks for
  // you (a unit in trouble or in a chase, and how it ends) comes through.
  const bool full = handsFull(now);
  static double s_fullSince = 0;
  if (full != (s_fullSince != 0))
  {
    if (!full && now - s_fullSince > 30.0)
      core::log("dispatch: the other units kept quiet for %.0f s", now - s_fullSince);
    s_fullSince = full ? now : 0;
  }
  if (full)
  {
    if (now >= g_next)
      g_next = now + core::randFloat(15.f, 40.f);
    for (Incident& i : g_list)
      if (now >= i.until && !joinable(i.stage))
        i.until = now + core::randFloat(5.f, 20.f);
  }
  if (now >= g_next && !talking)
  {
    g_next = now + double(g_minutes) * 60.0 * core::randFloat(0.6f, 1.4f);
    if (g_list.size() < 2 && !pursuit::active())
      create(now);
  }
  // You took a call or are in a chase of your own since you said you'd come: the route on the map is that one's.
  static int s_routes = 0;
  const int routes = (callouts::active() ? 1 : 0) | (pursuit::routed() ? 2 : 0);
  if (routes & ~s_routes)
    for (Incident& i : g_list)
      i.accepted = false;
  s_routes = routes;
  const Vector3 here = game::pos(game::me());
  for (size_t k = 0; k < g_list.size();)
  {
    Incident& i = g_list[k];
    if (i.stage == Stage::Pursuit)
    {
      // Where their chase has got to.
      const float dx = i.to.x - i.at.x, dy = i.to.y - i.at.y, d = std::sqrt(dx * dx + dy * dy);
      if (d > 20.f)
      {
        const float step = float(17.0 * dt);
        i.at.x += dx / d * step, i.at.y += dy / d * step;
      }
      else if (const Place* to = placeNear(i.at, 600.f, 1800.f))
        i.to = game::vec(to->x, to->y, to->z);
      game::blipMove(i.blip, i.at);
      if (now >= i.report && !talking && (!full || i.accepted))
      {
        i.report = now + 25.0;
        radio::unit(i.unit, core::fmt("%s, still in pursuit, now in %s!", i.unit.c_str(), radio::district(i.at).c_str()));
        if (i.accepted)
          game::setWaypoint(i.at);
      }
    }
    const float d = game::dist2d(here, i.at);
    bool taken = false;
    if (i.stage == Stage::NeedsHelp && d < 170.f && !g_scene.on && !g_making && !pursuit::active())
      taken = materialize(i);
    else if (i.stage == Stage::Pursuit && d < 220.f && !g_scene.on && !pursuit::active())
      taken = joinPursuit(i, now);
    if (!taken && now >= i.until && !talking)
      advance(i, now);
    if (taken || i.stage == Stage::Closed)
    {
      game::blipRemove(i.blip);
      if (i.accepted)
        game::clearWaypoint();
      g_list.erase(g_list.begin() + long(k));
      continue;
    }
    ++k;
  }
}

void addRows(ui::Items& items)
{
  bool header = false;
  for (const Incident& i : g_list)
  {
    if (!joinable(i.stage))
      continue;
    if (!header)
      items.push_back(ui::section("Other units"));
    header = true;
    const std::string unit = i.unit;
    items.push_back(ui::colored(
        ui::action(core::fmt("Respond: %s %s (%s)", i.stage == Stage::Pursuit ? "join" : "assist", unit.c_str(),
                             core::distance(game::dist2d(game::pos(game::me()), i.at)).c_str()),
                   i.stage == Stage::Pursuit ? "Their pursuit: get close and it's yours too."
                                             : "They're in trouble at " + i.place + ".",
                   [unit] {
                     for (Incident& o : g_list)
                       if (o.unit == unit && joinable(o.stage))
                       {
                         if (!o.accepted)
                           o.until += 180.0;
                         o.accepted = true;
                         game::setWaypoint(o.at);
                         radio::call(core::fmt("I'm on my way to %s.", o.unit.c_str()));
                       }
                   }),
        ui::kAmber));
    items.back().now = ui::worth::kAssist;
  }
}

void clear()
{
  ++g_gen;
  g_making = false;
  for (Incident& i : g_list)
  {
    game::blipRemove(i.blip);
    if (i.accepted)
      game::clearWaypoint();
  }
  g_list.clear();
  if (g_scene.on && !g_scene.pursuit)
    abandon(g_scene.officer, g_scene.car, g_scene.suspects);
  g_scene = Scene{};
  for (Leaving& l : g_leaving)
    abandon(l.officer, l.car, {});
  g_leaving.clear();
  g_next = 0;
}
} // namespace dispatch
