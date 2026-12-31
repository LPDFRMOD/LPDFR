// Pursuit tactics: what you can do about a fleeing car besides follow it.
//   - Spike strips: a unit lays one across the road ahead of the suspect (or you lay one where you stand). A car
//     that crosses it loses its tyres. The strip is drawn on the road, with the unit's car beside it.
//   - PIT: ask for authorisation; once given, nudging the rear of the suspect's car spins it out.
//   - Roadblock: two patrol cars across the road ahead, lights on, officers behind them.
//   - Radio updates: Air One (or dispatch) calls out where the suspect is heading and how fast.
#include "arrestscene.h"
#include "chaseroute.h"
#include "police.h"
#include "radio.h"
#include "fleet.h"

#include <algorithm>
#include <cmath>

namespace tactics
{
namespace
{
constexpr uint64_t kTyreBurst = 0x7EBEF0D1E7E88C8Dull, kAngular = 0x6C024422F1CAC1EAull,
                   kClearDamage = 0xB23102F044E65382ull, kEngineHealth = 0x74B9AB107423A466ull;

struct Strip
{
  Vector3 a{}, b{};
  double until = 0;
  int blip = 0;
  // Laid by a unit ahead of this car: how near it has come (they may get round it, or turn off).
  Vehicle suspect;
  float nearest = 1e9f;
};
std::vector<Strip> g_strips;

// A strip or a roadblock you asked for that no unit could get ahead for: tried again for a while before the answer is no.
struct Order
{
  double until = 0, next = 0; // until 0: none
};
Order g_stripOrder, g_blockOrder;
constexpr double kTrying = 20.0;
enum class Try
{
  Done,
  NoRoad, // no place on the road ahead of them, or only one in your view
  NoCar
};

// Cars and officers made for spikes and roadblocks: taken away once the chase has moved on.
struct Made
{
  Entity e;
  bool ped = false;
  double madeAt = 0;
  // An officer: has a gun, who they are after, whether they fight them, and since when they are cuffing them.
  bool armed = false, fighting = false, down = false;
  Ped target;
  double nextTask = 0, cuffAt = 0;
};
std::vector<Made> g_made;
std::vector<int> g_blockBlips;

bool g_pit = false; // PIT authorised for this pursuit
double g_nextPit = 0, g_nextUpdate = 0;
double g_airSaidAt = -1000; // Air One last said where they're going
bool g_wasActive = false;

// The suspect's car: the nearest runner still in a vehicle.
Vehicle suspectCar(Ped* driver = nullptr)
{
  Vehicle best;
  float bestD = 1e9f;
  for (const Ped& p : pursuit::runnersAll())
    if (game::exists(p) && game::inVehicle(p))
    {
      const float d = game::distTo(p);
      if (d < bestD)
      {
        bestD = d, best = game::vehicleOf(p);
        if (driver)
          *driver = p;
      }
    }
  return best;
}

const char* compass(float heading)
{
  // Game headings: 0 north, 90 west.
  static const char* names[] = {"north", "northwest", "west", "southwest", "south", "southeast", "east", "northeast"};
  int i = int(std::floor((std::fmod(heading + 360.f, 360.f) + 22.5f) / 45.f)) % 8;
  return names[i];
}

// Too close to you, or in your view: cars and officers put there would appear in front of you. (A suspect who drives
// your way has the road ahead of them right where you are.)
bool inFrontOfYou(Vector3 at)
{
  const float d = game::dist(at, game::pos(game::me()));
  float x = 0, y = 0;
  return d < 40.f || (d < 120.f && game::screenPos(game::vec(at.x, at.y, at.z + 1.f), &x, &y));
}

// A road point about `ahead` metres in front of the car, with the road's heading.
bool roadAhead(const Vehicle& v, float ahead, Vector3* at, float* roadHeading)
{
  for (float d : {ahead, ahead * 0.8f, ahead * 1.25f, ahead * 0.6f})
  {
    const Vector3 probe = game::offset(v, 0.f, d, 0.f);
    if (fleet::roadAt(probe, at, roadHeading) && game::dist2d(*at, probe) < 40.f &&
        game::dist2d(*at, game::pos(v)) > ahead * 0.4f && !inFrontOfYou(*at))
      return true;
  }
  return false;
}

// Right of the road (unit vector across it), from its heading.
void across(float heading, float* rx, float* ry)
{
  const float r = heading * 0.0174533f;
  *rx = std::cos(r);
  *ry = std::sin(r);
}

Vehicle makeCar(Vector3 at, float heading)
{
  const std::string code = duty::departmentCode();
  const bool sheriff = duty::department().find("Sheriff") != std::string::npos;
  const Vehicle car = fleet::spawnVehicle(fleet::forDepartment(duty::departmentKey(), code, sheriff), at, heading,
                                          duty::departmentKey(), code);
  if (game::exists(car))
  {
    game::keep(car);
    elights::keep(car, true);
    g_made.push_back({car, false, core::now()});
  }
  return car;
}

Ped makeOfficer(Vector3 at, float heading, bool armed)
{
  const std::string code = duty::departmentCode();
  Ped p = fleet::spawnPed(duty::streetOfficers(code, core::chance(0.3f)), at, heading);
  if (game::exists(p))
  {
    game::keep(p);
    game::claim(p);
    game::ignoreWorld(p, true);
    if (armed)
    {
      game::armBasic(p);
      game::setAccuracy(p, 40);
    }
    game::standStill(p, 120000);
    Made m{p, true, core::now()};
    m.armed = armed;
    m.nextTask = m.madeAt + 100.0; // stood there again before that runs out
    g_made.push_back(m);
  }
  return p;
}

// Taken out of the world where you can't see it; in your view (and the car you're in or drove last) only let go.
void takeAway(Made& m, bool evenInView)
{
  if (m.ped)
    game::unclaim(m.e);
  else
    elights::keep(Vehicle(m.e), false);
  if (!game::exists(m.e))
    return;
  bool yours = !m.ped && (Vehicle(m.e) == game::myVehicle() || Vehicle(m.e) == contacts::lastVehicle());
  if (!m.ped) // (or one of your prisoners sits in it: the car isn't taken from under them)
    for (const Ped& p : contacts::custody())
      yours = yours || (game::exists(p) && game::inVehicle(p) && game::vehicleOf(p) == Vehicle(m.e));
  if (yours || (!evenInView && game::inSight(m.e)))
  {
    if (m.ped)
      game::ignoreWorld(m.e, false);
    if (m.ped && !game::dead(m.e))
      game::wander(m.e);
    game::release(m.e);
  }
  else if (m.ped)
    game::removePed(m.e);
  else
  {
    Vehicle v(m.e);
    game::removeVehicle(v);
  }
}

// An officer at a roadblock or a spike strip: takes on whoever is shooting near them, runs down a suspect on foot
// near them and cuffs them (they used to stand there whatever happened in front of them).
constexpr float kReach = 40.f, kGiveUp = 100.f; // starts on someone this near, stays after them this far
void officerTick(Made& m, double now, const std::vector<Ped>& threats, const std::vector<Ped>& runners)
{
  const Ped me = m.e;
  if (game::dead(me))
  {
    if (!m.down)
    {
      m.down = true;
      backup::officerDown(me);
      core::notify("Officer down!");
      core::log("tactics: officer %s is down", game::ref(me).c_str());
    }
    return;
  }
  const Vector3 here = game::pos(me);
  // (Someone who gave up is no target, whatever they did before.)
  auto nearest = [&](const std::vector<Ped>& from) {
    Ped best;
    float bestD = kReach;
    for (const Ped& p : from)
      if (game::exists(p) && !game::dead(p) && !contacts::inCustody(p) && !contacts::isStopped(p) &&
          game::dist(game::pos(p), here) < bestD)
        bestD = game::dist(game::pos(p), here), best = p;
    return best;
  };
  auto listed = [](const std::vector<Ped>& in, const Ped& p) { return std::find(in.begin(), in.end(), p) != in.end(); };
  // Cuffing someone they caught.
  if (m.cuffAt != 0)
  {
    if (!game::exists(m.target) || game::dead(m.target) || !contacts::isStopped(m.target))
      m.cuffAt = 0, m.nextTask = now; // somebody else has them, or they are gone
    else if (arrestscene::state(m.target) != arrestscene::State::Busy || now - m.cuffAt > 35.0)
    {
      contacts::arrest(m.target, true);
      core::log("tactics: officer %s cuffed %s", game::ref(me).c_str(), game::ref(m.target).c_str());
      m.cuffAt = 0, m.nextTask = now;
    }
    else
      return;
  }
  if (m.target.valid())
  {
    const bool still = game::exists(m.target) && !game::dead(m.target) && !contacts::isStopped(m.target) &&
                       !contacts::inCustody(m.target) &&
                       game::dist(game::pos(m.target), here) < kGiveUp &&
                       listed(m.fighting ? threats : runners, m.target);
    if (!still)
    {
      m.target = Ped{};
      m.fighting = false;
      game::clearTasks(me, false);
      game::standStill(me, 120000);
      m.nextTask = now + 100.0;
    }
  }
  // Someone shooting comes before someone running.
  const Ped threat = m.armed ? nearest(threats) : Ped{};
  const Ped next = threat.valid() ? threat : m.target.valid() ? m.target : nearest(runners);
  if (next.valid() && (next != m.target || (threat.valid() && !m.fighting)))
  {
    m.target = next;
    m.fighting = threat.valid();
    m.nextTask = now;
    core::log("tactics: officer %s %s %s", game::ref(me).c_str(), m.fighting ? "fights" : "runs after",
              game::ref(next).c_str());
  }
  if (!m.target.valid())
  {
    if (now >= m.nextTask)
    {
      game::standStill(me, 120000);
      m.nextTask = now + 100.0;
    }
    return;
  }
  const float reach = game::dist(game::pos(m.target), here);
  if (!m.fighting && reach < 15.f)
    arrestscene::standBy();
  if (!m.fighting && reach < 3.f && pursuit::tackle(me, m.target))
  {
    m.cuffAt = now;
    return;
  }
  if (!m.fighting && reach < 2.4f && pursuit::forceSurrender(m.target))
  {
    game::clearTasks(me, false);
    contacts::hold(m.target, 35.0);
    arrestscene::start(me, m.target, 0.5);
    m.cuffAt = now;
    return;
  }
  if (now < m.nextTask)
    return;
  if (m.fighting)
  {
    game::fight(me, m.target);
    m.nextTask = now + 8.0;
  }
  else
  {
    game::goTo(me, m.target, 1.0f, 3.f);
    m.nextTask = now + 2.0;
  }
}

void addStrip(Vector3 mid, float roadHeading, double seconds, const Vehicle& suspect = Vehicle{})
{
  float rx = 0, ry = 0;
  across(roadHeading, &rx, &ry);
  Strip s;
  s.a = game::vec(mid.x - rx * 4.f, mid.y - ry * 4.f, mid.z);
  s.b = game::vec(mid.x + rx * 4.f, mid.y + ry * 4.f, mid.z);
  s.until = core::now() + seconds;
  s.blip = game::blipAdd(mid, "blip_style_objective_minor", "blip_npc_target");
  game::blipColour(s.blip, {"color_yellow"});
  s.suspect = suspect;
  g_strips.push_back(s);
}

float segDist(Vector3 p, Vector3 a, Vector3 b)
{
  const float vx = b.x - a.x, vy = b.y - a.y, wx = p.x - a.x, wy = p.y - a.y;
  const float len2 = vx * vx + vy * vy;
  const float t = len2 > 0.f ? std::max(0.f, std::min(1.f, (wx * vx + wy * vy) / len2)) : 0.f;
  const float dx = a.x + vx * t - p.x, dy = a.y + vy * t - p.y;
  return std::sqrt(dx * dx + dy * dy);
}

void burst(const Vehicle& v)
{
  if (!game::has(kTyreBurst))
    return;
  for (int w : {0, 1, 2, 3, 4, 5})
    VEHICLE::SET_VEHICLE_TYRE_BURST(v, w, TRUE, 1000.f);
}

void drawStrip(const Strip& s)
{
  if (input::screenTaken() || game::dist2d(game::pos(game::me()), s.a) > 160.f)
    return;
  // Drawn on the road: a dark band with yellow spikes along it.
  const int n = 8;
  float px = 0, py = 0;
  bool have = false;
  for (int i = 0; i <= n; ++i)
  {
    const float t = float(i) / float(n);
    const Vector3 p = game::vec(s.a.x + (s.b.x - s.a.x) * t, s.a.y + (s.b.y - s.a.y) * t, s.a.z + 0.05f);
    float x = 0, y = 0;
    if (!game::screenPos(p, &x, &y))
    {
      have = false;
      continue;
    }
    if (have)
    {
      drawLine(px, py, x, y, 0.006f, 0x1A1A1AE0);
      drawLine(px, py, x, y, 0.002f, 0xF2C230FF);
    }
    px = x, py = y, have = true;
  }
}
// (What comes of these goes out over the radio only, which has its own card.)
Try stripAhead(const Vehicle& v)
{
  const float kmh = game::speed(v) * 3.6f; // for how far ahead only
  Vector3 at;
  float h = 0.f;
  if (!roadAhead(v, std::max(140.f, std::min(280.f, kmh * 2.2f)), &at, &h))
    return Try::NoRoad;
  // The unit that laid them, on the shoulder beside the strip, lights on, an officer standing back.
  float rx = 0, ry = 0;
  across(h, &rx, &ry);
  const Vector3 carAt = game::vec(at.x + rx * 8.f, at.y + ry * 8.f, at.z);
  const Vehicle car = makeCar(carAt, h);
  if (!game::exists(car))
  {
    core::log("tactics: no car could be made for the spikes");
    return Try::NoCar;
  }
  makeOfficer(game::offset(car, 2.5f, -1.f, 0.f), h + 90.f, false);
  addStrip(at, h, 150.0, v);
  radio::chirp();
  const float away = game::dist2d(at, game::pos(v));
  radio::say(core::fmt("%s, unit is deploying spikes %s ahead of the suspect in %s.", radio::callsignSpoken().c_str(),
                       core::spokenDistance(away).c_str(), radio::district(at).c_str()),
             true);
  core::log("tactics: spikes ahead at %.0f, %.0f, %.0f m from the suspect", at.x, at.y, away);
  return Try::Done;
}

Try blockAhead(const Vehicle& v)
{
  Vector3 at;
  float h = 0.f;
  if (!roadAhead(v, std::max(220.f, std::min(380.f, game::speed(v) * 3.6f * 3.f)), &at, &h))
    return Try::NoRoad;
  float rx = 0, ry = 0;
  across(h, &rx, &ry);
  // Two cars nose to nose across the road, an officer behind each.
  int cars = 0;
  for (int side : {-1, 1})
  {
    const Vector3 c = game::vec(at.x + rx * 2.6f * float(side), at.y + ry * 2.6f * float(side), at.z);
    const Vehicle car = makeCar(c, h + 90.f * float(side));
    if (!game::exists(car))
      continue;
    ++cars;
    makeOfficer(game::offset(car, 0.f, -3.2f, 0.f), h + 180.f, true);
  }
  if (!cars)
  {
    core::log("tactics: no car could be made for the roadblock");
    return Try::NoCar;
  }
  const int blip = game::blipAdd(at, "blip_style_objective_minor", "blip_car");
  game::blipColour(blip, {"color_blue"});
  g_blockBlips.push_back(blip);
  radio::chirp();
  const float away = game::dist2d(at, game::pos(v));
  radio::say(core::fmt("%s, units have a roadblock up %s ahead of the suspect in %s.", radio::callsignSpoken().c_str(),
                       core::spokenDistance(away).c_str(), radio::district(at).c_str()),
             true);
  core::log("tactics: roadblock at %.0f, %.0f, %.0f m from the suspect", at.x, at.y, away);
  return Try::Done;
}

void wait(Order& o, Try t, double now)
{
  o.next = now + (t == Try::NoCar ? 4.0 : 1.0);
}

// Asked for: now, or as soon as a unit can get ahead of them.
void ask(Order& o, Try (*how)(const Vehicle&), const Vehicle& v, const char* what)
{
  o = Order{};
  const Try t = how(v);
  if (t == Try::Done)
    return;
  const double now = core::now();
  o.until = now + kTrying;
  wait(o, t, now);
  radio::say(core::fmt("Copy %s, a unit is trying to get ahead of them.", radio::callsignSpoken().c_str()), true);
  core::log("tactics: %s: not yet (%s), tried again for %.0f s", what,
            t == Try::NoCar ? "no car" : "no place ahead of them", kTrying);
}

void tryAgain(Order& o, Try (*how)(const Vehicle&), double now, const char* what)
{
  if (o.until <= 0 || now < o.next)
    return;
  const Vehicle v = suspectCar();
  if (!game::exists(v)) // (on foot by now, or caught)
  {
    core::log("tactics: %s: no longer needed", what);
    o = Order{};
    return;
  }
  const Try t = how(v);
  if (t == Try::Done)
  {
    core::log("tactics: %s: done %.0f s after it was asked for", what, now - (o.until - kTrying));
    o = Order{};
  }
  else if (now >= o.until)
  {
    core::log("tactics: %s: given up", what);
    o = Order{};
    core::notify("Dispatch: no unit can get ahead of the suspect right now.");
  }
  else
    wait(o, t, now);
}

// The police menu goes once you've picked something. (On the MDT the page stays.)
void shutMenu()
{
  if (ui::menuUp())
    ui::close();
}
} // namespace

void spikesAhead()
{
  const Vehicle v = suspectCar();
  if (!game::exists(v))
    return core::notify("Spikes are for a suspect in a vehicle.");
  ask(g_stripOrder, stripAhead, v, "spikes");
}

void spikesHere()
{
  if (game::inVehicle(game::me()))
    return core::notify("Get out to lay a spike strip.");
  Vector3 at;
  float h = 0.f;
  const Vector3 me = game::pos(game::me());
  if (!fleet::roadAt(me, &at, &h) || game::dist2d(at, me) > 10.f)
    return core::notify("Stand at the road to lay a spike strip across it.");
  addStrip(at, h, 120.0);
  radio::call("spikes are down at my location.");
}

void requestPit()
{
  Ped driver;
  const Vehicle v = suspectCar(&driver);
  if (!game::exists(v))
    return core::notify("PIT is for a suspect in a vehicle.");
  radio::chirp();
  const float kmh = game::speed(v) * 3.6f;
  if (kmh > 140.f)
  {
    radio::say(core::fmt("%s, negative on the PIT, speeds are too high. Ask again when they slow down.",
                         radio::callsignSpoken().c_str()),
               true);
    return;
  }
  g_pit = true;
  // A bump from before doesn't count as the PIT.
  if (game::has(kClearDamage))
    ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(v);
  core::notify("Dispatch: PIT authorized. Match their speed and nudge a rear corner of their car.");
  radio::say(core::fmt("%s, PIT is authorized, use caution.", radio::callsignSpoken().c_str()));
}

void roadblock()
{
  const Vehicle v = suspectCar();
  if (!game::exists(v))
    return core::notify("A roadblock is for a suspect in a vehicle.");
  ask(g_blockOrder, blockAhead, v, "roadblock");
}

void addRows(ui::Items& items)
{
  // What career mode hasn't opened yet is listed at the end of the pursuit's rows (pursuit.cpp).
  using careerrules::Kit;
  const bool spikes = career::unlocked(Kit::Spikes);
  if (!game::exists(suspectCar()))
  {
    if (spikes && (!g_strips.empty() || !game::inVehicle(game::me())))
      items.push_back(ui::action("Lay a spike strip here", "Stand at the road: a strip across it, for a car coming "
                                                           "your way.",
                                 [] {
                                   shutMenu();
                                   spikesHere();
                                 }));
    return;
  }
  if (spikes)
  {
    items.push_back(ui::action("Spike strip ahead", "A unit lays spikes across the road ahead of the suspect.", [] {
      shutMenu();
      radio::call("I need spikes ahead of this vehicle!", [] { spikesAhead(); }, true);
    }));
    items.back().now = ui::worth::kSpikes;
  }
  if (career::unlocked(Kit::Roadblock))
  {
    items.push_back(ui::action("Roadblock ahead", "Two units block the road ahead of the suspect.", [] {
      shutMenu();
      radio::call("I need a roadblock up ahead!", [] { roadblock(); }, true);
    }));
    items.back().now = ui::worth::kRoadblock;
  }
  if (g_pit)
    items.push_back(ui::colored(ui::info("PIT authorized", [] { return std::string(); },
                                         "Nudge a rear corner of their car to spin it out."),
                                ui::kGreen));
  else if (career::unlocked(Kit::Pit))
  {
    items.push_back(ui::action("Request PIT authorization", "Dispatch decides; at lower speeds they usually say yes.",
                               [] {
                                 shutMenu();
                                 radio::call("requesting PIT authorization.", [] { requestPit(); });
                               }));
    items.back().now = ui::worth::kPit;
  }
  if (spikes && !game::inVehicle(game::me()))
    items.push_back(ui::action("Lay a spike strip here", "A strip across the road where you stand.", [] {
      shutMenu();
      spikesHere();
    }));
}

void tick(double now)
{
  const bool active = pursuit::active();
  if (g_wasActive && !active)
    g_pit = false;
  g_wasActive = active;
  if (active)
  {
    tryAgain(g_stripOrder, stripAhead, now, "spikes");
    tryAgain(g_blockOrder, blockAhead, now, "roadblock");
  }
  else
    g_stripOrder = g_blockOrder = Order{};

  // Strips: drawn, and any fleeing car crossing one loses its tyres.
  for (size_t i = 0; i < g_strips.size();)
  {
    Strip& s = g_strips[i];
    if (now > s.until)
    {
      game::blipRemove(s.blip);
      g_strips.erase(g_strips.begin() + long(i));
      continue;
    }
    drawStrip(s);
    for (const Ped& p : pursuit::runnersAll())
      if (game::exists(p) && game::inVehicle(p))
      {
        const Vehicle v = game::vehicleOf(p);
        const float off = segDist(game::pos(v), s.a, s.b);
        // (At its height: not a car on the bridge over it.)
        if (off < 2.2f && std::fabs(game::pos(v).z - s.a.z) < 4.f)
        {
          burst(v);
          s.until = now; // used up
          radio::call("good hit on the spikes, suspect's on the rims!", nullptr, true);
          core::log("tactics: spikes hit %s", game::ref(v).c_str());
          break;
        }
        // Round it, or off another way: said, and off the map (it lay there for two more minutes without a word).
        if (v == s.suspect && chaseroute::gotRound(s.nearest, off))
        {
          core::log("tactics: %s got round the spikes: %.0f m from them at its nearest, %.0f m now", game::ref(v).c_str(),
                    s.nearest, off);
          s.until = now;
          radio::unit("Backup unit", "They got around the spikes.");
          break;
        }
      }
    ++i;
  }

  if (active)
  {
    Ped driver;
    const Vehicle v = suspectCar(&driver);
    const Vehicle mine = game::myVehicle();
    // PIT: your car touched a rear corner of theirs.
    if (g_pit && game::exists(v) && game::exists(mine) && now >= g_nextPit && game::dist(game::pos(v), game::pos(mine)) < 7.f &&
        game::damagedBy(v, mine))
    {
      g_nextPit = now + 4.0;
      if (game::has(kClearDamage))
        ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(v);
      // Where you hit them: behind their middle, on one side.
      const Vector3 me = game::pos(mine), at = game::pos(v);
      const float h = game::heading(v) * 0.0174533f;
      const float fx = -std::sin(h), fy = std::cos(h), dx = me.x - at.x, dy = me.y - at.y;
      const float along = dx * fx + dy * fy, side = dx * fy - dy * fx;
      if (along < 1.0f && game::has(kAngular))
      {
        // Hit on the right rear, the tail goes left and the nose right: clockwise from above (below 0); on the left
        // the other way.
        const float spin = side > 0.f ? -2.6f : 2.6f;
        ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, game::vec(0.f, 0.f, spin));
        if (game::has(kEngineHealth))
          VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 0.15f); // 0..1 in this build (200 meant "like new")
        radio::call("PIT successful!", nullptr, true);
        core::log("tactics: PIT on %s: you were %.1f m to its %s, %.1f m behind its middle; spin %.1f (below 0: "
                  "clockwise)",
                  game::ref(v).c_str(), std::fabs(side), side > 0.f ? "right" : "left", -along, spin);
      }
    }
    // Right behind them you see for yourself where they go: Air One says it far less often.
    static double s_look = 0, s_tailAt = -1000, s_markAt = 0;
    static bool s_quiet = false;
    if (now >= s_look)
    {
      s_look = now + 0.5;
      if (game::exists(v) && game::distTo(v) < chaseroute::kOnTheirTail && game::clearLos(game::me(), v))
        s_tailAt = now;
    }
    // Where they're going, every half minute or so.
    Vector3 air;
    const bool update = game::exists(v) && now >= g_nextUpdate && !pursuit::hidden(v), heli = update && backup::airPosition(&air);
    const bool quiet = heli && chaseroute::leaveItToYou(now - s_tailAt, now - g_airSaidAt);
    if (update && quiet != s_quiet)
      core::log("tactics: %s", quiet ? "you're right behind them: Air One leaves it to you" : "Air One calls out where they go");
    if (update)
      s_quiet = quiet;
    if (quiet)
    {
      g_nextUpdate = now + 1.0;
      if (now >= s_markAt) // (the mark on the map goes on as ever)
      {
        s_markAt = now + 15.0;
        pursuit::airCalledOut(game::pos(v));
      }
    }
    else if (update)
    {
      g_nextUpdate = now + (heli ? core::randFloat(13.f, 19.f) : core::randFloat(22.f, 34.f)); // (overhead: more often)
      if (heli)
        pursuit::airCalledOut(game::pos(v));
      const float sp = game::speed(v);
      if (heli && (sp > 4.2f || game::distTo(v) > 60.f))
        g_airSaidAt = now, s_markAt = now + 15.0;
      if (sp > 4.2f)
        radio::say(core::fmt("%s, suspect vehicle %sbound in %s, speed %d.", heli ? "Air One to all units" : "All units",
                             compass(game::heading(v)), radio::district(game::pos(v)).c_str(), int(core::speedValue(sp) / 5.f) * 5));
      else if (game::distTo(v) > 60.f) // (nearer you see that yourself)
        radio::say(core::fmt("%s, suspect vehicle has slowed in %s.", heli ? "Air One to all units" : "All units",
                             radio::district(game::pos(v)).c_str()));
    }
  }
  else
    g_nextUpdate = now + 15.0, g_airSaidAt = -1000;

  // Their officers act on what happens near them.
  static double s_nextOfficers = 0;
  if (now >= s_nextOfficers && !g_made.empty())
  {
    s_nextOfficers = now + 0.3;
    std::vector<Ped> threats = scene::attackers();
    for (const Ped& p : pursuit::fighters())
      threats.push_back(p);
    const std::vector<Ped> runners = pursuit::runnersOnFoot();
    for (Made& m : g_made)
      if (m.ped && game::exists(m.e))
        officerTick(m, now, threats, runners);
  }

  // Spike and roadblock units are taken away once the chase is over and you're well clear (or after 4 minutes
  // and out of sight).
  for (size_t i = 0; i < g_made.size();)
  {
    Made& m = g_made[i];
    const bool gone = !game::exists(m.e);
    const float d = gone ? 0.f : game::distTo(m.e);
    // (After the chase a roadblock went once you were 90 m off, in view or not: now only out of your view, or 250 m off.)
    const bool busy = m.cuffAt != 0 || (m.target.valid() && active);
    if (gone || busy)
    {
      if (gone)
      {
        game::unclaim(m.e);
        g_made.erase(g_made.begin() + long(i));
      }
      else
        ++i;
      continue;
    }
    if ((!active && d > 90.f && (!game::inSight(m.e) || d > 250.f)) || (now - m.madeAt > 240.0 && d > 150.f))
    {
      takeAway(m, true);
      g_made.erase(g_made.begin() + long(i));
      continue;
    }
    ++i;
  }
  // The roadblock's blip goes with its cars (or at once if none could be made).
  if (g_made.empty())
  {
    for (int& b : g_blockBlips)
      game::blipRemove(b);
    g_blockBlips.clear();
  }
}

void clear()
{
  for (Strip& s : g_strips)
    game::blipRemove(s.blip);
  g_strips.clear();
  for (int& b : g_blockBlips)
    game::blipRemove(b);
  g_blockBlips.clear();
  for (Made& m : g_made)
    takeAway(m, false);
  g_made.clear();
  g_pit = false;
  g_stripOrder = g_blockOrder = Order{};
}
} // namespace tactics
