#include "repair.h"

#include "fleet.h"
#include "game.h"
#include "input.h"
#include "mdt.h"
#include "police.h"
#include "radio.h"
#include "shiftpanel.h"
#include "shiftscreen.h"

#include <algorithm>

namespace repair
{
namespace
{
constexpr uint64_t kFixed = 0x562E51A9867EED7Dull;      // SET_VEHICLE_FIXED
constexpr uint64_t kBody = 0x81CC3E91BDEEC47Aull, kTank = 0x92AF6741E1A564CAull;
constexpr uint64_t kSetEngine = 0x74B9AB107423A466ull;
constexpr uint64_t kTyreBurst = 0x0522993D57192214ull, kTyreFixed = 0xE96DF8FD94B93678ull;
constexpr uint64_t kDirt = 0x116EA2F58A73CB9Full, kDoorsShut = 0xA4EE0DA55B00329Bull;
constexpr uint64_t kUndriveable = 0x8EC5D56B9177B454ull, kEngineOn = 0x3465D18749B305EBull;
constexpr uint64_t kUpright = 0x2B04D9A709095027ull, kSetRotation = 0x0121BBE16337CEB2ull;
constexpr uint64_t kOnFire = 0x31DA83C1E4283C8Eull, kStopFire = 0x3BF3E1677C6F8AE2ull;
constexpr uint64_t kVital = 0x8A0D044446E8FB87ull, kVitalMax = 0x9B2B5774602469A3ull, kSetVital = 0xC3357AF4A6E5DEC9ull;
constexpr uint64_t kCleanBlood = 0x5A5BA7E8701DD98Aull;

constexpr float kNear = 40.f;     // on foot: your patrol car from this far
constexpr float kStanding = 3.f;  // m/s: rolling out at a stop is fine, driving isn't
constexpr double kFadeIn = 0.25, kFadeOut = 0.6;
constexpr double kDark = 2.4;     // the shortest the window stays dark: long enough to read the line
constexpr double kLongest = 6.0;  // and the longest, whatever the car does
constexpr int kLooks = 4;         // times its parts are looked at, and put back

enum class State
{
  Closed,
  FadeIn,
  Dark,
  FadeOut
};
State g_state = State::Closed;
double g_since = 0;
Vehicle g_car;
bool g_held = false;              // the car stands still and you can't be hurt: ours to undo
Ped g_safe;
std::vector<uint32_t> g_parts;    // what was on it before
int g_looks = 0;
bool g_whole = false;             // everything it had is on it
double g_nextLook = 0;
int g_stage = -1;                 // of its emergency lights, before
double g_began = 0;

struct Shape
{
  float engine = -1.f, body = -1.f, tank = -1.f;
  int tyres = 0;
};
Shape g_before;

Shape shapeOf(const Vehicle& v)
{
  Shape s;
  s.engine = game::engineHealth(v);
  if (game::has(kBody))
    s.body = VEHICLE::GET_VEHICLE_BODY_HEALTH(v);
  if (game::has(kTank))
    s.tank = VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(v);
  if (game::has(kTyreBurst))
    for (int i = 0; i < 8; ++i)
      s.tyres += VEHICLE::IS_VEHICLE_TYRE_BURST(v, i, FALSE) != FALSE ? 1 : 0;
  return s;
}

std::string shapeText(const Shape& s)
{
  return core::fmt("engine %.2f, body %.1f, tank %.1f, %d flat tyre(s)", s.engine, s.body, s.tank, s.tyres);
}

// The car you sit in, else your patrol car when you stand near it.
Vehicle carHere()
{
  const Vehicle in = game::myVehicle();
  if (game::exists(in))
    return in;
  const Vehicle mine = duty::patrolCar();
  return game::exists(mine) && game::distTo(mine) < kNear ? mine : Vehicle{};
}

shiftpanel::Cover coverText()
{
  return {"Repairing your vehicle", radio::callsign(), "Getting it back on the road"};
}

// The car on its wheels again, where it lies.
void setUpright(const Vehicle& v)
{
  if (!game::has(kUpright) || !game::has(kSetRotation) || ENTITY::IS_ENTITY_UPRIGHT(v, 60.f) != FALSE)
    return;
  const float heading = game::heading(v);
  Vector3 at = game::pos(v);
  ENTITY::SET_ENTITY_ROTATION(v, game::vec(0.f, 0.f, 0.f), 2, TRUE);
  game::setHeading(v, heading);
  at.z += 0.8f;
  game::teleport(v, at);
  VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
  core::log("repair: it lay on its side or roof: put on its wheels (%s)",
            ENTITY::IS_ENTITY_UPRIGHT(v, 60.f) != FALSE ? "it stands" : "it still doesn't stand");
}

void hold()
{
  if (g_held)
    return;
  g_held = true;
  g_safe = game::me();
  game::setInvincible(g_safe, true); // you can't see what's coming
  if (game::has(0x91692E90E3664484ull))
    ENTITY::SET_ENTITY_VELOCITY(g_car, game::vec(0.f, 0.f, 0.f));
  ENTITY::FREEZE_ENTITY_POSITION(g_car, TRUE);
}

void letGo()
{
  if (!g_held)
    return;
  g_held = false;
  if (game::exists(g_car))
    ENTITY::FREEZE_ENTITY_POSITION(g_car, FALSE);
  if (game::exists(g_safe))
    game::setInvincible(g_safe, false);
  g_safe = Ped{};
}

void fix()
{
  const Vehicle v = g_car;
  g_before = shapeOf(v);
  g_parts = vparts::list(v);
  g_looks = 0;
  g_whole = g_parts.empty(); // (can't be read here: nothing to compare with)
  g_nextLook = core::now() + 0.6;
  if (game::has(kOnFire) && game::has(kStopFire) && FIRE::IS_ENTITY_ON_FIRE(v) != FALSE)
    FIRE::STOP_ENTITY_FIRE(v, FALSE, FALSE);
  setUpright(v);
  hold();
  VEHICLE::SET_VEHICLE_FIXED(v);
  if (game::has(kTyreBurst) && game::has(kTyreFixed))
    for (int i = 0; i < 8; ++i)
      if (VEHICLE::IS_VEHICLE_TYRE_BURST(v, i, FALSE) != FALSE)
        VEHICLE::SET_VEHICLE_TYRE_FIXED(v, i);
  if (game::has(kSetEngine) && game::engineHealth(v) < 0.99f)
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1.f); // 0..1 in this game
  if (game::has(kUndriveable))
    VEHICLE::SET_VEHICLE_UNDRIVEABLE(v, FALSE);
  if (game::has(kDirt))
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
  if (game::has(kDoorsShut))
    VEHICLE::SET_VEHICLE_DOORS_SHUT(v, FALSE);
  // An engine that had given up is started again, for whoever sits at the wheel.
  if (g_before.engine < 0.15f && game::has(kEngineOn) && game::myVehicle() == v)
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
  core::log("repair: %s: %s; %d parts on it", game::ref(v).c_str(), shapeText(g_before).c_str(), int(g_parts.size()));
}

// A repair undoes some of what was fitted to a car (Kerosene's notes): what it had before goes back on.
void lookAtParts(double now)
{
  if (g_whole || g_looks >= kLooks || now < g_nextLook)
    return;
  std::string text;
  const int off = fleet::partsBack(g_car, g_parts, g_looks == 1, &text);
  ++g_looks;
  g_nextLook = now + 0.5;
  g_whole = off == 0;
  if (!text.empty() || off != 0)
    core::log("repair: look %d: %s%s", g_looks, off < 0 ? "its parts can't be read now" : core::fmt("%d part(s) were off", off).c_str(),
              text.c_str());
}

void lightUp(double now, bool done)
{
  letGo();
  g_state = State::FadeOut;
  g_since = now;
  if (!done)
    return;
  const Vehicle v = g_car;
  if (g_stage > 0 && lightbar::car() == v && lightbar::stage() != g_stage)
  {
    core::log("repair: its emergency lights were on stage %d, now %d: set back", g_stage, lightbar::stage());
    lightbar::set(g_stage);
  }
  if (fleet::madeHere(v))
    elights::watch(v); // its headlights, as after it was built
  const Shape after = shapeOf(v);
  core::log("repair: done after %.1f s: %s; %s", now - g_began, shapeText(after).c_str(),
            g_parts.empty() ? "its parts can't be read" : g_whole ? "every part it had is on it" : "some parts didn't go back on");
  core::notify("Your vehicle is repaired.");
}

void start()
{
  if (up() || shiftscreen::up())
    return;
  const Vehicle v = carHere();
  if (!game::exists(v) || game::dead(v)) // (gone since the row was made)
    return core::notify("No vehicle to repair. Get in one, or stand near your patrol car.");
  if (fleet::held(v) || fleet::building(v))
    return core::notify("Your car is still being put together. Try again in a moment.");
  if (game::speed(v) > kStanding)
    return core::notify("Stop the vehicle first.");
  if (!game::has(kFixed))
    return core::notify("This version of the game can't repair vehicles.");
  if (mdt::up())
    mdt::close();
  ui::close();
  g_car = v;
  g_stage = lightbar::car() == v ? lightbar::stage() : -1;
  g_state = State::FadeIn;
  g_since = core::now();
  g_began = g_since;
}

int healthPart()
{
  const Ped p = game::me();
  const int most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
  return most > 0 ? std::max(0, std::min(100, (game::health(p) * 100 + most / 2) / most)) : 100;
}

// Ammo and health come out of the car: any vehicle you sit in.
bool inCar()
{
  return game::exists(game::myVehicle());
}

void refillHealth()
{
  const Ped p = game::me();
  if (!game::exists(p) || game::dead(p))
    return;
  if (!inCar())
    return core::notify("Get in a vehicle to refill your health.");
  const int most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), was = game::health(p);
  if (most > 0 && was < most)
    ENTITY::SET_ENTITY_HEALTH(p, most, Entity{}, FALSE, FALSE);
  // Stamina and the others, and the armour of whoever wears a vest: each of the six has its own full (Kerosene's Heal &
  // Restore Vitals); one you haven't got has none. An officer has none of them (they read -1 of -1 in the game), so on
  // duty this is health alone, and the menu promises no more than that.
  std::string vitals;
  bool more = false;
  if (game::has(kVital) && game::has(kVitalMax) && game::has(kSetVital))
    for (int i = 0; i < 6; ++i)
    {
      const float full = PED::VI_GET_PED_VITAL_MAX(p, i), have = PED::VI_GET_PED_VITAL(p, i);
      vitals += core::fmt(" %.0f/%.0f", have, full);
      if (full > 0.f && full < 100000.f && have < full)
      {
        PED::VI_SET_PED_VITAL(p, full, i);
        more = more || have < full * 0.98f;
      }
    }
  if (game::has(kCleanBlood))
    PED::CLEAR_PED_BLOOD_DAMAGE(p);
  core::log("health: %d of %d -> %d; vitals before:%s", was, most, game::health(p), vitals.empty() ? " not here" : vitals.c_str());
  core::notify(was < most || more ? "Your health is full again." : "Your health is full already.");
}

void refillAmmo()
{
  const Ped p = game::me();
  if (!game::exists(p) || game::dead(p))
    return;
  if (!inCar())
    return core::notify("Get in a vehicle to refill your ammo.");
  int filled = 0;
  const int guns = armory::refill(p, &filled);
  if (guns == 0)
  {
    if (armory::equip(p) == 0) // (says what it issued)
      core::notify("You carry no weapon that takes ammo.");
  }
  else if (filled == 0)
    core::notify("Your ammo is full already.");
  else
    core::notify("Your ammo is full again.");
}
} // namespace

void addRows(ui::Items& items)
{
  items.push_back(ui::section("You and your car"));
  const Vehicle here = carHere();
  if (duty::on() && (!game::exists(here) || game::dead(here)))
  {
    // Nothing here to repair: another one instead.
    items.push_back(ui::action("New patrol car", "Parked at the nearest curb with room.", [] {
      ui::close();
      duty::askNewCar();
    }));
    items.back().value = [] {
      const Vehicle mine = duty::patrolCar();
      return !game::exists(mine) ? std::string()
             : game::dead(mine)  ? std::string("yours is a wreck")
                                 : core::fmt("yours is %s away", core::distance(game::distTo(mine)).c_str());
    };
  }
  else
  {
    items.push_back(ui::action("Repair vehicle",
                               "The car you're in, or your patrol car when you stand near it: damage, tires, windows and dirt. Stop first.",
                               start));
    items.back().value = [] {
      const Vehicle v = carHere();
      return std::string(!game::exists(v) ? "no car near" : game::dead(v) ? "a wreck" : "");
    };
  }
  items.push_back(ui::action("Refill ammo", "Every weapon you carry, the taser too. Only in a vehicle.", refillAmmo));
  items.back().value = [] { return std::string(inCar() ? "" : "get in a vehicle"); };
  items.push_back(ui::action("Refill health", "Brings you back to full health. Only in a vehicle.", refillHealth));
  items.back().value = [] { return inCar() ? core::fmt("%d %%", healthPart()) : std::string("get in a vehicle"); };
}

bool up()
{
  return g_state != State::Closed;
}

void tick(double now)
{
  if (g_state != State::FadeIn && g_state != State::Dark)
    return;
  if (ui::isOpen())
    ui::close();
  const Ped self = game::me();
  if (!game::exists(self) || game::dead(self) || !game::exists(g_car) || game::dead(g_car))
  {
    core::log("repair: given up: %s", !game::exists(g_car) ? "the car is gone" : game::dead(g_car) ? "the car is a wreck" : "you're down");
    lightUp(now, false);
    return;
  }
  if (g_state == State::FadeIn)
  {
    if (now - g_since < kFadeIn + 0.05)
      return;
    fix(); // it's dark now
    g_state = State::Dark;
    g_since = now;
    return;
  }
  lookAtParts(now);
  if (now - g_since >= kDark && (g_whole || g_looks >= kLooks || now - g_began > kLongest))
    lightUp(now, true);
}

void after()
{
  const double now = core::now();
  if (g_state == State::FadeIn || g_state == State::Dark)
  {
    shiftscreen::keepInput();
    shiftpanel::cover(coverText(), g_state == State::Dark ? 1.f : std::min(1.f, float((now - g_since) / kFadeIn)), now);
  }
  else if (g_state == State::FadeOut)
  {
    const float t = float((now - g_since) / kFadeOut);
    if (t >= 1.f)
    {
      g_state = State::Closed;
      g_car = Vehicle{};
      g_parts.clear();
      shiftpanel::clear();
    }
    else
      shiftpanel::cover({}, 1.f - t, now);
  }
}

void redraw()
{
  if (g_state == State::FadeOut)
    return shiftpanel::redraw();
  if (g_state != State::Closed)
    after();
}

void clear()
{
  if (g_state == State::Closed)
    return;
  letGo();
  g_state = State::Closed;
  g_car = Vehicle{};
  g_parts.clear();
  shiftpanel::clear();
}
} // namespace repair
