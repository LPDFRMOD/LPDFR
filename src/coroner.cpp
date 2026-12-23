// The coroner: someone EMS couldn't revive is collected. A plain van with two attendants (the game's funeral home
// staff) is made out of sight, drives in with the traffic, no lights, and stops by the body. They take the gurney out of
// the back, wheel it over, kneel by the body, put it on the gurney, wheel it back, load it and drive off.
// The gurney (prop_am_gurney_01a) is fixed in front of whoever pushes it, as the medics' bag is to the hand carrying it.
// Whether the game lets a body be fixed to it is looked at each time: when it didn't hold, the body is taken out of the
// world where you can't see it, or (coroner_in_view = 1) after a while with both of them kneeling over it.
#include "clearway.h"
#include "fleet.h"
#include "offroad.h"
#include "police.h"
#include "radio.h"

#include <algorithm>
#include <cmath>

namespace coroner
{
namespace
{
enum class Stage
{
  None,
  Making,  // the van and its crew are being made
  Driving,
  Unload,  // out, round to the back, the gurney out
  ToBody,
  Load,    // kneeling by the body, then onto the gurney
  ToVan,
  Stow,    // into the back, doors shut
  Board,
  Leaving
};

constexpr uint64_t kDoorOpen = 0x5B98DBEDAAF31C6Dull, kDoorShut = 0xE02F15F695C3DB46ull;
constexpr uint64_t kFreeze = 0x294E68AB82610485ull, kAttach = 0x54F86920946442C7ull;
constexpr int kStyle = 0x001040BF; // with the traffic, steering round what stands in its lane (as Code 2 units)

bool g_enabled = true, g_inView = true, g_loaded = false;
float g_bodyUp = 0.f; // coroner_body_up: the body higher (or lower) on the gurney, metres

Stage g_stage = Stage::None;
int g_gen = 0; // goes up when everything is put away: a van still being made then is taken apart
Vehicle g_van;
Ped g_crew[2]; // the first drives and pushes the gurney
Entity g_gurney;
Vector3 g_lo{}, g_hi{}; // the gurney's box
bool g_long = true;     // its length runs forward (its model may lie across)
int g_blip = 0;
std::vector<Ped> g_queue; // the bodies to collect, the first is the one being seen to
double g_callAt = 0, g_stageAt = 0, g_nextTask = 0, g_progressAt = 0, g_slowSince = 0;
float g_best = 1e9f;
float g_apart = 0.f; // from the van to the body when it arrived: they walk that far, there and back
Vector3 g_goal{};
fleet::Drive g_drive; // the van's drive to the body
offroad::Ride g_off;  // its way to a body off the road
int g_step = 0, g_moved = 0, g_taken = 0;
bool g_onGurney = false;

void load()
{
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("coroner", 1) != 0;
  g_inView = ini.geti("coroner_in_view", 1) != 0;
  g_bodyUp = std::max(-1.f, std::min(1.f, float(std::atof(ini.get("coroner_body_up", "0").c_str()))));
}

bool seen(const Entity& e)
{
  float x = 0, y = 0;
  return game::exists(e) && game::distTo(e) < 300.f && game::screenPos(game::pos(e), &x, &y);
}

void setStage(Stage s, double now)
{
  g_stage = s;
  g_stageAt = g_nextTask = now;
  g_step = 0;
}

void fix(const Entity& child, const Entity& parent, Vector3 at, float yaw)
{
  if (!game::exists(child) || !game::exists(parent) || !game::has(kAttach))
    return;
  if (game::has(kFreeze))
    ENTITY::FREEZE_ENTITY_POSITION(child, FALSE);
  game::detach(child);
  ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(child, parent, FALSE);
  ENTITY::ATTACH_ENTITY_TO_ENTITY(child, parent, 0, at, game::vec(0.f, 0.f, game::degreesToRot(yaw)), FALSE, FALSE, FALSE,
                                  FALSE, 2);
}

float gurneyHalf()
{
  return g_long ? (g_hi.y - g_lo.y) * 0.5f : (g_hi.x - g_lo.x) * 0.5f;
}

// In front of the attendant who pushes it, its wheels on the ground (a person's own point is a metre up).
void pushGurney()
{
  fix(g_gurney, g_crew[0], game::vec(0.f, gurneyHalf() + 0.45f, -1.f - g_lo.z), g_long ? 0.f : 90.f);
}

void stowGurney()
{
  Vector3 lo{}, hi{};
  const float floor = game::modelBox(g_van, &lo, &hi) ? lo.z + 0.55f : -0.3f;
  fix(g_gurney, g_van, game::vec(0.f, -1.1f, floor - g_lo.z), g_long ? 0.f : 90.f);
}

void doors(bool open)
{
  for (int door : {2, 3}) // the two at the back
    if (open && game::has(kDoorOpen))
      VEHICLE::SET_VEHICLE_DOOR_OPEN(g_van, door, FALSE, FALSE);
    else if (!open && game::has(kDoorShut))
      VEHICLE::SET_VEHICLE_DOOR_SHUT(g_van, door, FALSE);
}

// Where the one with the gurney stands behind the van.
Vector3 behindVan()
{
  return game::offset(g_van, 0.f, -(game::halfLength(g_van, 2.8f) + 2.f * gurneyHalf() + 0.6f), 0.f);
}

void walk(const Ped& p, Vector3 at, float pace = 1.f)
{
  if (!game::moveTo(p, at, pace))
    game::runTo(p, at);
}

// A point OUT m from the body, on the side it is looked at from by FROM, turned by TURN radians.
Vector3 beside(const Ped& body, Vector3 from, float out, float turn)
{
  const Vector3 b = game::pos(body);
  float dx = from.x - b.x, dy = from.y - b.y;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.2f)
    dx = 1.f, dy = 0.f;
  else
    dx /= len, dy /= len;
  const float c = std::cos(turn), s = std::sin(turn);
  return game::vec(b.x + (dx * c - dy * s) * out, b.y + (dx * s + dy * c) * out, b.z);
}

void letBodyGo(const Ped& p)
{
  if (!game::exists(p))
    return;
  if (g_onGurney)
    game::detach(p);
  game::unclaim(p);
  game::release(p);
}

// The one being seen to is done with (collected, gone, or out of reach).
void nextBody()
{
  if (!g_queue.empty())
    g_queue.erase(g_queue.begin());
  g_onGurney = false;
}

// The van, its crew and the gurney: out of the world where you can't see them (FORCE: LPDFR stops; what you see is let
// go), else the game's.
void putAway()
{
  game::blipRemove(g_blip);
  const bool yours = game::exists(g_van) && (game::myVehicle() == g_van || contacts::lastVehicle() == g_van);
  const bool vanSeen = seen(g_van);
  for (Ped& p : g_crew)
  {
    game::unclaim(p);
    if (!game::exists(p))
      continue;
    if (game::dead(p))
      game::release(p);
    else if (!seen(p) && !(game::inVehicle(p) && vanSeen))
      game::removePed(p);
    else
    {
      game::ignoreWorld(p, false);
      if (!game::inVehicle(p))
        game::wander(p);
      game::release(p);
    }
    p = Ped{};
  }
  if (game::exists(g_gurney))
  {
    const bool aboard = game::exists(g_van) && game::attached(g_gurney) && game::dist(game::pos(g_gurney), game::pos(g_van)) < 2.5f;
    if (aboard ? !vanSeen : !seen(g_gurney))
      game::removeObject(g_gurney);
    else if (aboard)
      game::release(g_gurney); // inside the van, which drives on
    else
    {
      game::detach(g_gurney);
      if (game::has(kFreeze))
        ENTITY::FREEZE_ENTITY_POSITION(g_gurney, FALSE);
      game::release(g_gurney);
    }
  }
  g_gurney = Entity{};
  if (game::exists(g_van))
  {
    if (yours || vanSeen)
      game::release(g_van);
    else
      game::removeVehicle(g_van);
  }
  g_van = Vehicle{};
  g_stage = Stage::None;
}

// It can't go on: the one being seen to is left to the game.
void callOff(const char* why)
{
  core::log("coroner: called off (%s), %d left", why, int(g_queue.size()));
  if (!g_queue.empty())
    letBodyGo(g_queue.front());
  nextBody();
  putAway();
  g_callAt = core::now() + 20.0; // another van for anyone else waiting
}

void make(int gen, Vector3 at, float heading)
{
  const double t0 = core::now();
  const uint64_t van = game::modelKey("speedo"), bed = game::modelKey("prop_am_gurney_01a");
  Vehicle v;
  if (game::loadModel(van, 4000))
    if (game::createVehicle(van, at, heading, &v))
      fleet::keepRolling(v);
  game::releaseModel(van);
  Ped crew[2];
  if (game::exists(v))
  {
    game::keep(v);
    for (int i = 0; i < 2; ++i)
    {
      const bool man = i == 0 || core::chance(0.5f);
      crew[i] = fleet::spawnPed({man ? "s_m_x_aa_funeralhomestaff_00" : "s_f_x_aa_funeralhomestaff_00", "s_m_x_aa_medicalstaff_00"},
                                game::offset(v, -2.5f, float(i), 0.f), heading);
      if (!game::exists(crew[i]))
        continue;
      game::keep(crew[i]);
      game::claim(crew[i]);
      game::ignoreWorld(crew[i], true);
      game::seatIn(crew[i], v, i - 1);
    }
  }
  Entity gurney;
  if (game::exists(crew[0]) && game::exists(crew[1]) && game::loadModel(bed, 3000))
    game::createObject(bed, game::offset(v, 0.f, -1.1f, 0.4f), &gurney);
  game::releaseModel(bed);
  if (gen != g_gen || !game::exists(crew[0]) || !game::exists(crew[1]))
  {
    for (Ped& p : crew)
    {
      game::unclaim(p);
      if (game::exists(p))
        game::removePed(p);
    }
    if (game::exists(gurney))
      game::removeObject(gurney);
    if (game::exists(v))
      game::removeVehicle(v);
    if (gen != g_gen)
      return;
    core::log("coroner: the van or its crew couldn't be made");
    core::notify("Dispatch: no coroner available right now.");
    for (const Ped& p : g_queue)
      letBodyGo(p);
    g_queue.clear();
    g_stage = Stage::None;
    return;
  }
  const double now = core::now();
  g_van = v;
  g_crew[0] = crew[0];
  g_crew[1] = crew[1];
  g_gurney = gurney;
  g_lo = game::vec(-0.3f, -1.f, 0.f), g_hi = game::vec(0.3f, 1.f, 0.9f);
  if (game::exists(gurney))
  {
    game::keep(gurney);
    game::modelBox(gurney, &g_lo, &g_hi);
    g_long = g_hi.y - g_lo.y >= g_hi.x - g_lo.x;
    stowGurney();
  }
  g_blip = game::blipAdd(game::pos(v), "blip_style_cop_persistent", "blip_car");
  game::blipColour(g_blip, {"color_grey", "color_white"});
  g_best = 1e9f;
  g_progressAt = now;
  g_slowSince = 0;
  g_moved = g_taken = 0;
  g_drive.reset();
  g_off = offroad::Ride{};
  setStage(Stage::Driving, now);
  core::log("coroner: van made in %.0f ms, %.0f m away; gurney %s (box %.2f x %.2f x %.2f)", (now - t0) * 1000.0,
            game::distTo(v), game::exists(gurney) ? "aboard" : "MISSING", g_hi.x - g_lo.x, g_hi.y - g_lo.y, g_hi.z - g_lo.z);
  core::notify("Dispatch: the coroner is on the way.");
  radio::say(core::fmt("Copy medic unit, coroner is en route to %s.", radio::district(g_goal).c_str()));
}

void leave(double now)
{
  doors(false);
  game::resumeDriving(g_crew[0], g_van);
  game::indicators(g_van, false, false);
  offroad::seeOff("coroner", g_crew[0], g_van, 14.f, kStyle);
  PED::SET_PED_KEEP_TASK(g_crew[0], TRUE);
  g_slowSince = now;
  setStage(Stage::Leaving, now);
  core::log("coroner: leaving with %d", g_taken);
}
} // namespace

void request(const Ped& body)
{
  if (!g_loaded)
    load();
  if (!g_enabled || !game::exists(body) || !game::dead(body) || body == game::me() || game::storyPed(body) ||
      g_queue.size() >= 8 || std::find(g_queue.begin(), g_queue.end(), body) != g_queue.end())
    return;
  game::keep(body); // stays where it lies until they come
  g_queue.push_back(body);
  if (g_stage == Stage::None && g_queue.size() == 1)
    g_callAt = core::now() + 6.0; // after the medic's word on the radio
  core::log("coroner: asked for %s (%d waiting)", game::ref(body).c_str(), int(g_queue.size()));
}

bool enabled()
{
  if (!g_loaded)
    load();
  return g_enabled;
}

void tick(double now)
{
  // Bodies that are gone (or on their feet again) are off the list.
  for (size_t i = g_queue.size(); i-- > 0;)
    if (!game::exists(g_queue[i]) || !game::dead(g_queue[i]))
    {
      if (game::exists(g_queue[i]))
        letBodyGo(g_queue[i]);
      if (i == 0)
        g_onGurney = false;
      g_queue.erase(g_queue.begin() + long(i));
    }
  if (g_stage == Stage::Making)
    return;
  if (g_stage == Stage::None)
  {
    if (g_queue.empty() || now < g_callAt)
      return;
    const Vector3 body = game::pos(g_queue.front());
    if (game::distTo(g_queue.front()) > 350.f)
    {
      core::log("coroner: %s is %.0f m from you: left to the game", game::ref(g_queue.front()).c_str(),
                game::distTo(g_queue.front()));
      letBodyGo(g_queue.front());
      nextBody();
      return;
    }
    Vector3 at;
    float h = 0.f;
    if (!fleet::awaySpot(body, 110.f, 190.f, 80.f, &at, &h))
    {
      g_callAt = now + 10.0; // no road out of sight just now
      return;
    }
    g_goal = body;
    fleet::curbNear(body, &g_goal);
    g_stage = Stage::Making;
    g_stageAt = now;
    const int gen = g_gen;
    fleet::inBackground([gen, at, h] {
      if (gen == g_gen)
        make(gen, at, h);
    });
    return;
  }

  // Lost its van or one of its crew, or you took the van.
  if (!game::exists(g_van) || game::dead(g_van) || !game::exists(g_crew[0]) || !game::exists(g_crew[1]) ||
      game::dead(g_crew[0]) || game::dead(g_crew[1]))
  {
    if (g_stage != Stage::Leaving)
      core::notify("Dispatch: the coroner can't go on.");
    callOff("its van or crew is lost");
    return;
  }
  if (game::myVehicle() == g_van)
  {
    core::notify("You took the coroner's van.");
    callOff("you took the van");
    return;
  }
  game::blipMove(g_blip, game::pos(g_van));
  const Ped a = g_crew[0], b = g_crew[1];
  const double in = now - g_stageAt;
  const bool working = g_stage != Stage::ToVan && g_stage != Stage::Stow && g_stage != Stage::Board && g_stage != Stage::Leaving;
  if (g_queue.empty() && working)
  {
    // Nobody to collect any more: the gurney goes back in and they go.
    core::log("coroner: nobody left to collect");
    const bool out = g_stage == Stage::ToBody || g_stage == Stage::Load; // the gurney is: wheeled back first
    game::clearTasks(a, false);
    game::clearTasks(b, false);
    setStage(out ? Stage::ToVan : Stage::Board, now);
    return;
  }
  const Ped body = g_queue.empty() ? Ped{} : g_queue.front();
  // You've gone somewhere else: they see to it without you, out of your sight (the van went round and round there).
  if (body.valid() && working && g_stage != Stage::Load && game::distTo(body) > 260.f && game::distTo(g_van) > 200.f && !seen(body) &&
      !seen(g_van))
  {
    Ped gone = body;
    const std::string who = persona::name(body);
    core::log("coroner: you're %.0f m away: %s is taken care of out of your sight", game::distTo(body), game::ref(body).c_str());
    game::detach(gone);
    game::unclaim(gone);
    game::removePed(gone);
    ++g_taken;
    core::notify("The coroner has %s.", who.c_str());
    nextBody();
    putAway();
    g_callAt = now + 5.0;
    return;
  }

  switch (g_stage)
  {
  case Stage::Driving:
  {
    const float d = game::dist2d(game::pos(g_van), g_goal), dBody = game::dist2d(game::pos(g_van), game::pos(body));
    // The body off the road: by a way in found on the ground itself.
    Vector3 by{};
    offroad::Where w;
    w.at = game::pos(body);
    w.ring = 8.f;
    w.must = true;
    const offroad::Does off = offroad::drive(g_off, "coroner", a, g_van, w, 6.5f, now, &by);
    const bool offWay = off == offroad::Does::Driving || off == offroad::Does::Road;
    if (d < g_best - 8.f || off == offroad::Does::Driving)
      g_best = d, g_progressAt = now;
    if (d < 300.f)
      clearway::routeFor(clearway::kUnits, game::pos(g_van), g_goal, true, false);
    const bool still = game::stopped(g_van);
    const bool stuck = now - g_progressAt > 25.0;
    // As near as the road goes, or far too long about it: they walk the rest with the gurney, however far that is.
    const char* how = nullptr;
    if (!offWay && dBody < 180.f)
    {
      if (g_off.noWay && (d < 12.f || (still && now - g_progressAt > 5.0)))
        how = "as near as the road goes";
      else if (g_moved > 1 && (still || in > 260.0))
        how = "it can't get any nearer";
    }
    if (off == offroad::Does::There || (!offWay && d < 6.f) || (!offWay && still && std::min(d, dBody) < 22.f && now - g_progressAt > 3.0) || (stuck && dBody < 60.f && !seen(g_van)) ||
        (stuck && dBody < 60.f && g_moved > 1) || how)
    {
      g_apart = dBody;
      if (how)
        core::log("coroner: stops %.0f m short (%s): they walk the rest with the gurney", dBody, how);
      game::haltVehicle(g_van, a);
      game::indicators(g_van, true, true);
      game::leaveVehicle(a);
      game::leaveVehicle(b);
      core::log("coroner: arrived %.0f s after setting off, %.0f m from the body", in, dBody);
      core::notify("The coroner has arrived.");
      setStage(Stage::Unload, now);
    }
    else if (in > 420.0)
    {
      core::notify("The coroner can't get to the body.");
      callOff("seven minutes on the road and still not there");
    }
    else if (stuck || (g_moved == 0 && in > 150.0))
    {
      // (To the road where the way in begins, when there is one: round the body no road is near.)
      fleet::bringClose(g_van, off == offroad::Does::Road ? by : g_goal);
      ++g_moved;
      g_progressAt = now;
      g_best = 1e9f;
      g_drive.reset();
      g_nextTask = now;
    }
    else if (off == offroad::Does::Driving)
      g_drive.reset();
    else if (now >= g_nextTask)
    {
      g_drive.steer(a, g_van, off == offroad::Does::Road ? by : g_goal, d > 60.f ? 15.f : 8.f, kStyle, 4.f, now);
      g_nextTask = now + 0.5;
    }
    break;
  }
  case Stage::Unload:
  {
    if (game::inVehicle(a) || game::inVehicle(b))
    {
      if (now >= g_nextTask)
      {
        if (game::inVehicle(a))
          game::leaveVehicle(a);
        if (game::inVehicle(b))
          game::leaveVehicle(b);
        g_nextTask = now + 5.0;
      }
      if (in > 40.0)
        callOff("the crew couldn't get out");
      break;
    }
    const Vector3 spot = behindVan();
    if (g_step == 0)
    {
      if (now >= g_nextTask)
      {
        walk(a, spot);
        walk(b, game::offset(g_van, 1.4f, -(game::halfLength(g_van, 2.8f) + 0.8f), 0.f));
        g_nextTask = now + 4.0;
      }
      if (game::dist2d(game::pos(a), spot) < 1.3f || in > 25.0)
      {
        game::turnToFace(a, g_van);
        doors(true);
        g_step = 1;
        g_nextTask = now + 2.0;
      }
    }
    else if (now >= g_nextTask)
    {
      if (game::exists(g_gurney) && game::dist2d(game::pos(a), game::pos(g_van)) < 9.f)
        pushGurney();
      setStage(Stage::ToBody, now);
    }
    break;
  }
  case Stage::ToBody:
  {
    const float need = 2.f * gurneyHalf() + 0.9f; // the gurney is between them
    const float d = game::dist2d(game::pos(a), game::pos(body));
    if (now >= g_nextTask)
    {
      if (g_step == 0 || game::speed(a) < 0.2f)
        walk(a, beside(body, game::pos(a), need, 0.f));
      if (g_step == 0 || game::speed(b) < 0.2f)
        walk(b, beside(body, game::pos(a), 1.f, 1.6f));
      g_step = 1;
      g_nextTask = now + 3.0;
    }
    if (d < need + 0.7f)
    {
      // Set down next to the body, held still while they work.
      if (game::exists(g_gurney) && game::attached(g_gurney))
      {
        game::detach(g_gurney);
        if (game::has(kFreeze))
          ENTITY::FREEZE_ENTITY_POSITION(g_gurney, TRUE);
      }
      setStage(Stage::Load, now);
    }
    else if (in > 40.0 + double(game::dist2d(game::pos(g_van), game::pos(body))))
    {
      if (!seen(a) && !seen(body))
      {
        game::teleport(a, beside(body, game::pos(a), need, 0.f));
        g_stageAt = now;
        break;
      }
      core::log("coroner: couldn't get to %s (%.0f m off): left", game::ref(body).c_str(), d);
      core::notify("The coroner can't get to the body.");
      letBodyGo(body);
      nextBody();
      if (game::exists(g_gurney))
        setStage(Stage::ToVan, now);
      else
        setStage(Stage::Board, now);
    }
    break;
  }
  case Stage::Load:
  {
    if (g_step == 0)
    {
      walk(a, beside(body, game::pos(a), 0.9f, -1.f));
      walk(b, beside(body, game::pos(a), 0.9f, 1.f));
      g_step = 1;
      g_nextTask = now + 4.0;
    }
    else if (g_step == 1 && now >= g_nextTask)
    {
      for (const Ped& p : g_crew)
      {
        game::clearTasks(p, false);
        game::turnToFace(p, body);
      }
      g_step = 2;
      g_nextTask = now + 1.2;
    }
    else if (g_step == 2 && now >= g_nextTask)
    {
      for (const Ped& p : g_crew)
        game::scenario(p, game::scene::kKneelInspectGround);
      g_step = 3;
      g_nextTask = now + 9.0;
    }
    else if (g_step == 3 && now >= g_nextTask)
    {
      if (game::exists(g_gurney))
      {
        g_onGurney = true;
        fix(body, g_gurney, game::vec((g_lo.x + g_hi.x) * 0.5f, (g_lo.y + g_hi.y) * 0.5f, std::min(g_hi.z, 1.1f) + 0.12f + g_bodyUp),
            g_long ? 0.f : 90.f);
      }
      g_step = 4;
      g_nextTask = now + 1.0;
    }
    else if (g_step == 4 && now >= g_nextTask)
    {
      const float off = game::exists(g_gurney) ? game::dist(game::pos(body), game::pos(g_gurney)) : 1e3f;
      const bool holds = g_onGurney && game::attached(body) && off < 1.9f;
      core::log("coroner: %s %s the gurney (%.1f m from it, fixed to it: %s)", game::ref(body).c_str(),
                holds ? "is on" : "did NOT go on", off < 999.f ? off : -1.f, game::attached(body) ? "yes" : "no");
      if (!holds && g_onGurney)
        game::detach(body);
      g_onGurney = holds;
      g_step = holds ? 6 : 5;
      g_nextTask = now + 10.0;
    }
    if (g_step == 5 && (!seen(body) || (g_inView && now >= g_nextTask) || in > 90.0))
    {
      // It wouldn't hold: gone where you can't see it, or with them kneeling over it.
      Ped gone = body;
      if (!seen(body) || g_inView)
      {
        game::unclaim(gone);
        game::removePed(gone);
        ++g_taken;
      }
      else
        letBodyGo(body);
      nextBody();
      g_step = 6;
    }
    if (g_step == 6)
    {
      game::clearTasks(a, false);
      game::clearTasks(b, false);
      setStage(Stage::ToVan, now);
    }
    break;
  }
  case Stage::ToVan:
  {
    const bool rolling = game::exists(g_gurney);
    if (rolling && g_step == 0)
    {
      // Back to its end first.
      if (now >= g_nextTask)
      {
        game::goTo(a, g_gurney, gurneyHalf() + 0.5f, 1.f);
        g_nextTask = now + 3.0;
      }
      if (game::attached(g_gurney) || game::dist2d(game::pos(a), game::pos(g_gurney)) < gurneyHalf() + 0.9f || in > 10.0)
      {
        game::clearTasks(a, false);
        if (!game::attached(g_gurney))
          pushGurney();
        g_step = 1;
        g_nextTask = now;
      }
      break;
    }
    const Vector3 spot = behindVan();
    if (now >= g_nextTask)
    {
      if (g_step < 2 || game::speed(a) < 0.2f)
        walk(a, spot);
      if (g_step < 2 || game::speed(b) < 0.2f)
        walk(b, game::offset(g_van, 1.4f, -(game::halfLength(g_van, 2.8f) + 0.8f), 0.f));
      g_step = 2;
      g_nextTask = now + 3.0;
    }
    const float d = game::dist2d(game::pos(a), spot);
    if (d < 1.4f || (in > 60.0 + g_apart && (d < 6.f || !seen(a))) || in > 120.0 + 1.5 * g_apart)
    {
      game::turnToFace(a, g_van);
      setStage(Stage::Stow, now);
    }
    break;
  }
  case Stage::Stow:
    if (g_step == 0 && in > 1.5)
    {
      if (game::exists(g_gurney))
        stowGurney();
      g_step = 1;
      g_nextTask = now + 1.0;
    }
    else if (g_step == 1 && now >= g_nextTask)
    {
      doors(false);
      g_step = 2;
      g_nextTask = now + 1.2;
    }
    else if (g_step == 2 && now >= g_nextTask)
    {
      if (g_onGurney && body.valid())
      {
        // Behind shut doors now: out of the world.
        Ped gone = body;
        const std::string who = persona::name(body);
        game::detach(gone);
        game::unclaim(gone);
        game::removePed(gone);
        ++g_taken;
        core::notify("The coroner has %s.", who.c_str());
        nextBody();
      }
      // Someone else close by: the gurney comes out again.
      // (Further off: another van, once this one has gone.)
      const auto closest = std::min_element(g_queue.begin(), g_queue.end(), [](const Ped& x, const Ped& y) {
        return game::dist(game::pos(x), game::pos(g_van)) < game::dist(game::pos(y), game::pos(g_van));
      });
      if (closest != g_queue.end())
        std::iter_swap(g_queue.begin(), closest);
      if (!g_queue.empty() && game::dist(game::pos(g_queue.front()), game::pos(g_van)) < 90.f)
        setStage(Stage::Unload, now);
      else
      {
        if (g_taken && game::distTo(b) < 25.f && !game::inVehicle(game::me()))
        {
          game::turnToFace(b, game::me());
          core::notify("Coroner: \"We'll take it from here, officer.\"");
        }
        setStage(Stage::Board, now);
        g_nextTask = now + 2.5;
      }
    }
    break;
  case Stage::Board:
  {
    const bool aIn = game::inVehicle(a) && game::vehicleOf(a) == g_van, bIn = game::inVehicle(b) && game::vehicleOf(b) == g_van;
    if ((aIn && bIn) || (aIn && in > 60.0))
      leave(now);
    else if (now >= g_nextTask)
    {
      const bool late = in > 25.0;
      if (!aIn && !(late && !seen(a) && !seen(g_van) && game::seatIn(a, g_van, -1)))
        game::enterVehicle(a, g_van, -1, 1.f);
      if (!bIn && !(late && !seen(b) && !seen(g_van) && game::seatIn(b, g_van, 0)))
        game::enterVehicle(b, g_van, 0, 1.f);
      g_nextTask = now + 6.0;
    }
    if (g_stage == Stage::Board && in > 90.0)
      callOff("the crew couldn't get back in");
    break;
  }
  case Stage::Leaving:
  {
    const float off = game::distTo(g_van);
    if (game::speed(g_van) >= 1.f || offroad::leaving(g_van))
      g_slowSince = now;
    if (now - g_slowSince > 12.0 && now >= g_nextTask && in > 4.0)
    {
      g_nextTask = now + 10.0;
      game::unhalt(a, g_van);
      game::driveWander(a, g_van, 14.f, 0x4018023F); // stuck: overtaking
    }
    if ((off > 140.f && !seen(g_van)) || off > 350.f || (in > 60.0 && !seen(g_van)) || in > 180.0)
    {
      core::log("coroner: gone %.0f s after it left, %.0f m from you", in, off);
      putAway();
      g_callAt = now + 5.0;
    }
    break;
  }
  case Stage::None:
  case Stage::Making:
    break;
  }
}

void clear()
{
  ++g_gen;
  for (const Ped& p : g_queue)
  {
    letBodyGo(p);
    g_onGurney = false;
  }
  g_queue.clear();
  putAway();
}

void reload()
{
  g_loaded = false;
}

std::string hudLine()
{
  if (g_stage == Stage::Driving && game::exists(g_van))
    return "Coroner en route  " + core::distance(game::distTo(g_van));
  if (g_stage >= Stage::Unload && g_stage <= Stage::Stow)
    return "Coroner on scene";
  return std::string();
}
} // namespace coroner
