// Tow: a flatbed comes for a vehicle (picked from the cars around you, or a stopped driver's), the driver gets out,
// the car is drawn up onto the deck and the truck takes it away. The flatbed is the game's Yankee ("towtruck") with
// its car carrier body (see "The flatbed" below). lpdfr.ini tow_body = hook brings the Yankee as the wrecker instead,
// the car hung behind it nose up; tow_truck_model and tow_trailer_model another truck, with a car trailer. The unit
// is made out of sight on a road near the vehicle; every step has a time limit, so a tow always finishes.
// How it gets there, pulls up and leaves is under "Getting there" below.
#include "police.h"
#include "bare.h"
#include "barerules.h"
#include "carlook.h"
#include "clearway.h"
#include "anim.h"
#include "mimicrules.h"
#include "towload.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include "lang.h"
#include "radio.h"
#include "fleet.h"
#include "offroad.h"
#include "onfoot.h"

namespace tow
{
bool dispatchTruck(); // makes the truck (spawnTruck) and sends it in
namespace
{
enum class Stage
{
  None,
  Driving, // the truck is on its way
  Walking, // the driver walks round to the vehicle
  Hooking, // ... hooks it up
  Boarding, // ... gets in behind its wheel
  Loading, // the car goes up onto the deck, driven or drawn
  Back,    // ... and gets back in
  Leaving  // tows it away
};

// "towtruck" is the Yankee: the flatbed, or with tow_body = hook the wrecker (or the look saved under Tow truck).
const char* const kTruckDefault = "towtruck";
const char* const kTrailerDefault = "none";
const std::vector<std::string> kDrivers = {"s_m_x_aa_constructionworker_00", "s_m_x_aa_factoryworker_00",
                                           "s_m_x_aa_dockworker_00", "s_m_x_aa_construction_uniform_mixed_mid_00"};

Stage g_stage = Stage::None;
Ped g_driver;
Vehicle g_truck, g_trailer, g_target;
int g_blip = 0, g_targetBlip = 0;
double g_deadline = 0, g_nextTask = 0, g_stageStart = 0, g_requestedAt = 0;
Vector3 g_leaveFrom{};
bool g_secured = false; // the car is on the deck (it goes with the truck)
int g_leaveStalls = 0;
double g_signalOff = 0; // when the signal it pulls out with goes off (0: it is off)
double g_walkBack = 0;  // called off with the driver out at the car: until when he has to get back in by himself (0: he's in)
double g_ticked = 0;    // the last frame this ran
bool g_climbs = false; // he has yet to climb down from the car on the deck
double g_outAt = 0;   // ... and got out of it
bool g_calledOff = false;    // you sent it back: seen to in the next frame
double g_cancelAsked = -1e9; // ... and when you asked for that

// lpdfr.ini, how it drives and what is done for it (see "Getting there"): tow_style and tow_style_stuck (hex, the
// game's driving flags), tow_clear_traffic, tow_clear_parked_in_view, tow_clear_held_traffic, tow_reverse,
// tow_road_spot.
int g_style = 0x001040BF, g_styleStuck = 0x4018023F;
bool g_clear = true, g_clearParkedInView = false, g_clearHeld = true, g_reverse = true, g_roadSpot = true;

// lpdfr.ini: the models (comma lists, first that can be made; tow_trailer_model = none for no trailer), where the
// vehicle sits on the trailer (bed height adjust, metres) and, with no trailer, where it hangs behind the truck
// (gap and lift in metres, nose lift in degrees).
std::vector<std::string> g_truckModels, g_trailerModels;
float g_bed = 0.f, g_gap = 0.4f, g_lift = 0.35f, g_pitch = 7.f;

std::vector<std::string> splitList(const std::string& s)
{
  std::vector<std::string> out;
  std::string cur;
  for (char c : s + ",")
    if (c == ',')
    {
      const size_t a = cur.find_first_not_of(" \t"), b = cur.find_last_not_of(" \t");
      if (a != std::string::npos)
        out.push_back(cur.substr(a, b - a + 1));
      cur.clear();
    }
    else
      cur += c;
  return out;
}

void loadFlatbedSettings(const core::Ini& ini);

void setStage(Stage s, double now, double limit)
{
  g_stage = s;
  g_stageStart = now;
  g_deadline = now + limit;
  g_nextTask = now;
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_truckModels = splitList(ini.get("tow_truck_model", kTruckDefault));
  const std::string trailer = ini.get("tow_trailer_model", kTrailerDefault);
  g_trailerModels = trailer == "none" ? std::vector<std::string>{} : splitList(trailer);
  g_bed = float(std::atof(ini.get("tow_bed_adjust", "0").c_str()));
  g_gap = float(std::atof(ini.get("tow_gap", "0.4").c_str()));
  g_lift = float(std::atof(ini.get("tow_lift", "0.35").c_str()));
  g_pitch = float(std::atof(ini.get("tow_pitch", "7").c_str()));
  auto hex = [&](const char* key, int def) {
    const std::string text = ini.get(key);
    char* end = nullptr;
    const unsigned long v = std::strtoul(text.c_str(), &end, 16);
    return text.empty() || end == text.c_str() ? def : int(v);
  };
  g_style = hex("tow_style", 0x001040BF);
  g_styleStuck = hex("tow_style_stuck", 0x4018023F);
  g_clear = ini.geti("tow_clear_traffic", 1) != 0;
  g_clearParkedInView = ini.geti("tow_clear_parked_in_view", 0) != 0;
  g_clearHeld = ini.geti("tow_clear_held_traffic", 1) != 0;
  g_reverse = ini.geti("tow_reverse", 1) != 0;
  g_roadSpot = ini.geti("tow_road_spot", 1) != 0;
  loadFlatbedSettings(ini);
}

void letDown();   // the car comes off the truck
bool atWheel(const Vehicle& v); // the driver sits at its wheel
void resetLoad(); // loading stops; the truck's own preset number goes back to the game
void dropRamps(bool keep); // KEEP: they are left on the truck if you can see them
bool loadedOn();  // the car was put on the deck
void driveOff(const Ped& driver);

// You can see any of it: the truck, its driver, the trailer or the car on it.
bool inView()
{
  return game::inSight(g_truck) || game::inSight(g_driver) || game::inSight(g_trailer) ||
         (game::attached(g_target) && game::inSight(g_target));
}

void release()
{
  game::blipRemove(g_blip);
  game::blipRemove(g_targetBlip);
  game::unclaim(g_driver);
  const bool playerInTruck = game::exists(g_truck) && game::myVehicle() == g_truck;
  // Up on the deck, or hung behind the truck and leaving: it belongs with the truck. (Half way up the slope it doesn't.)
  const bool aboard = game::attached(g_target) && (loadedOn() || g_stage == Stage::Back || g_stage == Stage::Leaving);
  const bool seen = inView();
  if (aboard && loadedOn() && (seen || playerInTruck)) // (it stays on there for good, with nobody here to see to it)
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_target, g_truck, FALSE);
  resetLoad();
  dropRamps(playerInTruck || seen);
  if (!playerInTruck && seen)
  {
    // You can see it: nothing is taken away. The truck, its driver and the car on it are the world's from now on, and
    // the driver drives off (or gets back in).
    core::log("tow: let go in your view (nothing taken away); the car %s", aboard ? "stays on the truck" : "stays where it is");
    if (!aboard)
      letDown();
    if (game::exists(g_driver) && !game::dead(g_driver))
    {
      if (game::inVehicle(g_driver) && game::vehicleOf(g_driver) == g_truck)
        driveOff(g_driver);
      else
      {
        game::ignoreWorld(g_driver, false);
        game::enterVehicle(g_driver, g_truck, -1, 1.f);
        PED::SET_PED_KEEP_TASK(g_driver, TRUE);
      }
    }
    game::indicators(g_truck, false, false);
    game::release(g_driver);
    game::release(g_trailer);
    game::release(g_truck);
  }
  else if (!playerInTruck)
  {
    if (aboard || loadedOn())
      game::removeVehicle(g_target); // it went with the truck
    else
      game::detach(g_target); // not up yet: it stays
    game::removePed(g_driver);
    game::removeVehicle(g_trailer);
    game::removeVehicle(g_truck);
  }
  else
  {
    if (!aboard)
      letDown();
    if (game::exists(g_driver))
    {
      game::ignoreWorld(g_driver, false);
      if (atWheel(g_target)) // (or he'd drive off in it)
        game::leaveVehicle(g_driver);
      game::release(g_driver);
    }
    game::release(g_truck);
    if (game::exists(g_trailer))
      game::release(g_trailer);
  }
  if (game::exists(g_target))
    game::release(g_target);
  g_driver = Ped{};
  g_truck = Vehicle{};
  g_trailer = Vehicle{};
  g_target = Vehicle{};
  g_secured = false;
  g_stage = Stage::None;
}

// Not the flatbed: on the trailer's bed (its wheels on the top of the trailer's box), else behind the truck, nose
// lifted.
void hookUp()
{
  if (game::exists(g_trailer))
  {
    Vector3 tMin{}, tMax{}, cMin{}, cMax{};
    const float bedTop = game::modelBox(g_trailer, &tMin, &tMax) ? tMax.z : 0.9f;
    const float carBottom = game::modelBox(g_target, &cMin, &cMax) ? -cMin.z : 0.6f;
    const Vector3 off = game::vec(0.f, 0.f, bedTop + carBottom + g_bed);
    game::attach(g_target, g_trailer, off, 0.f);
    core::log("tow: on the trailer (bed top %.2f, vehicle bottom %.2f, adjust %.2f): %d", bedTop, carBottom, g_bed,
              game::attached(g_target) ? 1 : 0);
    return;
  }
  const float truckHalf = game::halfLength(g_truck, 3.4f), carHalf = game::halfLength(g_target, 2.4f);
  const Vector3 off = game::vec(0.f, -(truckHalf + carHalf + g_gap), g_lift);
  game::attach(g_target, g_truck, off, g_pitch);
  core::log("tow: attached (truck half %.2f, vehicle half %.2f, offset y %.2f z %.2f, pitch %.1f): %d", truckHalf,
            carHalf, off.y, off.z, g_pitch, game::attached(g_target) ? 1 : 0);
}

bool ownedByPlayer(const Vehicle& v)
{
  return v == game::myVehicle() || v == contacts::lastVehicle();
}

// Empty vehicles (or ones whose driver is out of the picture) near the middle of the screen, within 30 m.
Vehicle lookedAtVehicle()
{
  const Vector3 cam = game::camPos(), fwd = game::camForward();
  Vehicle best;
  float bestScore = 1e9f;
  for (const Vehicle& v : game::nearbyVehicles(30.f, 32))
  {
    if (ownedByPlayer(v))
      continue;
    const Vector3 at = game::pos(v);
    const float dx = at.x - cam.x, dy = at.y - cam.y, dz = at.z - cam.z;
    const float len = std::max(0.1f, std::sqrt(dx * dx + dy * dy + dz * dz));
    const float dot = std::max(-1.f, std::min(1.f, (dx * fwd.x + dy * fwd.y + dz * fwd.z) / len));
    const float angle = std::acos(dot) * 57.2958f;
    if (angle > 25.f)
      continue;
    const float score = angle + game::distTo(v) * 0.8f;
    if (score < bestScore)
      bestScore = score, best = v;
  }
  return best;
}

// Why a tow truck won't take this vehicle (nullptr: it may): yours (the one you're in or got out of last, your patrol
// car, the one whose light bar you work), a police car (a light bar or a siren on: the department's, not the tow
// yard's), a unit LPDFR sent or keeps (backup, the ambulance, the transport, the K9 car, the tow truck itself), one
// fixed to another vehicle (on a trailer or a carrier already), one with someone at the wheel (unless in custody).
const char* keptFromTow(const Vehicle& v)
{
  if (ownedByPlayer(v))
    return "That's your own vehicle.";
  if (v == duty::patrolCar() || v == lightbar::car() || elights::lightBar(v) == 1 || game::sirenOn(v))
    return "That's a police vehicle. The tow truck won't take it.";
  if (fleet::madeHere(v) || game::claimed(v) || v == g_truck || v == g_trailer)
    return "That's a unit's vehicle. The tow truck won't take it.";
  if (game::attached(v))
    return "That vehicle is fixed to another. The tow truck won't take it.";
  const Ped d = game::driverOf(v);
  if (game::exists(d) && !game::dead(d) && !contacts::inCustody(d))
    return "Someone is still at the wheel. Get them out first.";
  return nullptr;
}

// The cars around you that a tow truck may take.
bool towable(const Vehicle& v)
{
  return game::exists(v) && game::isVehicle(v) && !keptFromTow(v);
}

// The cars on the "Tow which vehicle?" page, numbered on screen while it's open.
struct Pick
{
  Vehicle car;
  std::string look;     // "White Buffalo"
  bool tooLong = false; // for the flatbed: listed, with the reason
};
std::vector<Pick> g_pick;

// "Ana Ruiz's White Buffalo", "White Buffalo", or the plain word when the game has no name for it.
std::string nameOf(const Pick& p, const char* plain)
{
  const Ped owner = contacts::ownerOf(p.car);
  if (!owner.valid())
    return p.look.empty() ? std::string(plain) : p.look;
  return p.look.empty() ? persona::name(owner) + "'s car" : core::fmt("%s's %s", persona::name(owner).c_str(), p.look.c_str());
}

// Where a car is from you, as you face: "ahead", "behind you", "on your left"...
std::string whereFromMe(const Vehicle& v)
{
  const Vector3 me = game::pos(game::me()), at = game::pos(v);
  const float h = game::heading(game::me()) * 0.0174533f;
  const float fx = -std::sin(h), fy = std::cos(h); // facing
  const float dx = at.x - me.x, dy = at.y - me.y;
  const float ahead = dx * fx + dy * fy, right = dx * fy - dy * fx;
  if (std::fabs(ahead) >= std::fabs(right))
    return ahead >= 0 ? "ahead" : "behind you";
  return right >= 0 ? "on your right" : "on your left";
}

// The screen box around a car (its model's corners projected). FALSE when it's behind you.
bool screenBox(const Vehicle& v, float* x0, float* y0, float* x1, float* y1)
{
  Vector3 mn, mx;
  if (!game::modelBox(v, &mn, &mx))
    mn = game::vec(-1.f, -2.4f, -0.5f), mx = game::vec(1.f, 2.4f, 1.f);
  *x0 = *y0 = 2.f, *x1 = *y1 = -1.f;
  int seen = 0;
  for (int i = 0; i < 8; ++i)
  {
    const Vector3 c = game::offset(v, (i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z);
    float x = 0, y = 0;
    if (!game::screenPos(c, &x, &y))
      continue;
    ++seen;
    *x0 = std::min(*x0, x), *y0 = std::min(*y0, y), *x1 = std::max(*x1, x), *y1 = std::max(*y1, y);
  }
  return seen >= 4;
}

const char* const kPickTitle = "Tow which vehicle?";

void drawPicker()
{
  if (g_pick.empty())
    return;
  if (!ui::isOpen() || ui::pageTitle() != kPickTitle)
  {
    if (!ui::isOpen())
      g_pick.clear();
    return;
  }
  const int sel = ui::selectedRow();
  const float t = float(std::fmod(core::now(), 1.2) / 1.2);
  const float pulse = 0.5f + 0.5f * std::sin(t * 6.2832f);
  for (size_t i = 0; i < g_pick.size(); ++i)
  {
    const Vehicle v = g_pick[i].car;
    if (!game::exists(v))
      continue;
    if (int(i) != sel)
    {
      // The others: a small dim dot with the number, so you can see what else is on the list.
      Vector3 top = game::pos(v);
      top.z += 1.3f;
      float x = 0, y = 0;
      if (game::screenPos(top, &x, &y))
      {
        if (bare::on())
        {
          bare::words(core::fmt("%d", int(i) + 1), x, y - 0.0145f, 0.018f, bare::kDim, 1);
          continue;
        }
        drawRect(x - 0.009f, y - 0.016f, 0.018f, 0.026f, 0x0B1220C0);
        drawText(core::fmt("%d", int(i) + 1).c_str(), x, y - 0.0145f, 0.018f, 0xC8D2E0FF, 1);
      }
      continue;
    }
    // The highlighted one: corner brackets round it that breathe, and a chip above it.
    float x0, y0, x1, y1;
    if (!screenBox(v, &x0, &y0, &x1, &y1))
      continue;
    const float pad = 0.006f + 0.003f * pulse;
    x0 -= pad, y0 -= pad, x1 += pad, y1 += pad;
    const float lx = std::min(0.035f, (x1 - x0) * 0.3f), ly = std::min(0.05f, (y1 - y0) * 0.3f);
    const uint32_t c = 0xFFB23D00u | uint32_t(170 + 85 * pulse);
    const float th = 0.0035f;
    drawLine(x0, y0, x0 + lx, y0, th, c), drawLine(x0, y0, x0, y0 + ly, th, c);
    drawLine(x1, y0, x1 - lx, y0, th, c), drawLine(x1, y0, x1, y0 + ly, th, c);
    drawLine(x0, y1, x0 + lx, y1, th, c), drawLine(x0, y1, x0, y1 - ly, th, c);
    drawLine(x1, y1, x1 - lx, y1, th, c), drawLine(x1, y1, x1, y1 - ly, th, c);
    const std::string label = lang::tr("TOW  \xC2\xB7  " + nameOf(g_pick[i], "This vehicle") + "  \xC2\xB7  " +
                                       (g_pick[i].tooLong ? std::string("too long for the flatbed") : core::distance(game::distTo(v))));
    const float cw = getTextWidth(label.c_str(), 0.016f) + 0.018f, cx = (x0 + x1) * 0.5f, cy = y0 - 0.036f;
    if (bare::on())
    {
      bare::words(barerules::plain(label), cx, cy + 0.004f, bare::kText, 0xFFC04DFF, 1);
      continue;
    }
    drawRect(cx - cw * 0.5f + 0.002f, cy + 0.003f, cw, 0.026f, 0x00000070);
    drawRect(cx - cw * 0.5f, cy, cw, 0.026f, 0x0B1220EE);
    drawRect(cx - cw * 0.5f, cy, 0.003f, 0.026f, 0xFFB23DFF);
    drawText(label.c_str(), cx, cy + 0.004f, 0.016f, 0xFFFFFFFF, 1);
  }
}

// ---- The flatbed --------------------------------------------------------------------------------------------------
// GTA VI has no flatbed model of its own. The Yankee ("towtruck") is one cab and chassis that takes a body in its
// Truck Bed slot (1C9DD6FE); the bodies are models of their own (vehicles_mods_common.rpf) that the game puts on the
// chassis bone cmnb_truckbed_attach: boxes, tippers, a garbage body, a landscaper's, the wrecker with its boom
// (truckbeds_tow_01, part 1F527E9A) and one car carrier, truckbeds_cartransport_01 (part E5AD64B7): a flat deck 5.3 m
// long and 2.2 m wide between its side rails with a headboard, rope points (bones carrier_rope_attach_*) and a
// beacon. Of the Yankee's 13 presets only 689467FE has it (11 have the wrecker, 7CA87402 a box: the box truck that
// sometimes came). Read from the game's files with vicerpf: towtruck/vehicleinfo and common_vehicle (the presets,
// the parts and their models) and the two models (the body's, and the Yankee's for where the bone is).
// The truck is made with that preset and its body is then read back from the truck's own part list (checkTruck).
// The body's model has bones for a tilting deck (cargo_bed, ctbc01m_cargobed_rotation) but no native of this build
// moves them (none of ViceHook's 6829 is for a tow arm, a tipper or a deck), so the deck stays flat and the car is
// drawn up a slope onto it.
constexpr uint32_t kFlatbedPreset = 0x689467FEu; // the game's preset with the car carrier body
constexpr uint32_t kTowSpec = 0xFC6A76CBu;       // the Yankee's kit (the preset's spec)
constexpr uint32_t kCarBed = 0xE5AD64B7u;        // truckbeds_cartransport_01
constexpr uint32_t kHookPreset = 0xC9BD063Cu;    // the wrecker (lpdfr.ini tow_body = hook)
// Preset 689467FE's own part list (144), should the game not take the preset by its name.
const uint32_t kFlatbedParts[] = {
    0xF9FE7907u, 0xF2718899u, 0x22935640u, 0xACA2C19Du, 0x56DA48E9u, 0x71031138u, 0x053FE8DDu, 0x1DC5EED7u,
    0x9DBF0777u, 0x0F6F331Du, 0x80A306CFu, 0x78A686BBu, 0x785D7AF9u, 0xC37BFB6Bu, 0x19E54102u, 0x2A99048Eu,
    0xBCF151CDu, 0x674D1AA8u, 0x89F88AB3u, 0x5E7B5550u, 0x1771567Au, 0x13DFA405u, 0x582AE550u, 0xBC9E52E4u,
    0xE4B53D8Du, 0x05F50F71u, 0xA31539F1u, 0x44C046E7u, 0x3174597Au, 0x8C93750Au, 0xE27A9E34u, 0x4C8DBFE7u,
    0xCC77E5BBu, 0x84B3E14Eu, 0xC30FEFDEu, 0x00D34C67u, 0x5B569236u, 0xCA50A6D2u, 0x08FD33B2u, 0xFB76CEB1u,
    0x6FDFBF3Fu, 0xF33FD98Eu, 0x07446F7Bu, 0xBE2AB100u, 0x5EFDCEEDu, 0xC3A8A3FBu, 0xF124D5AAu, 0x3FEE5791u,
    0xE5AD64B7u, 0x10E5910Du, 0x34060C1Eu, 0x88026F18u, 0xEF84A368u, 0x6A043B0Au, 0xED3B5F2Cu, 0xA6476245u,
    0x1A3E4FDBu, 0xD8C8E9C1u, 0x818C605Fu, 0x00ADCC14u, 0x4F3402E4u, 0x1B4F4A9Eu, 0x00FCE4ABu, 0x1A082A9Eu,
    0x6BA50E80u, 0x0E5AF301u, 0xD3631334u, 0x58B554BCu, 0x37100CF2u, 0xF6F10845u, 0x94C04466u, 0x847F6076u,
    0xFD4E0AA4u, 0xCADA0A1Cu, 0x9AA0F688u, 0xD8882D17u, 0xB6831B62u, 0xE8B1E807u, 0xFC5DD4BBu, 0x19F49B7Bu,
    0x83F17461u, 0x3D6B5B2Bu, 0x951D9C0Cu, 0x240DEA09u, 0x6E9DF9E4u, 0x59CF37E0u, 0xA98E959Du, 0x74CAE11Cu,
    0x8B1EA617u, 0xDC67ECA1u, 0x01A23786u, 0x86DC1A2Au, 0x8F6C99F0u, 0xCD31F242u, 0x0D4B6F95u, 0x14D5CA7Fu,
    0xF2CD8E3Eu, 0x87027462u, 0x565BD799u, 0x69F4D17Au, 0xF5A0CB8Fu, 0xDC70043Bu, 0x0E138BB4u, 0x42F9FBFDu,
    0x7ADED864u, 0xEBB563DEu, 0xF3DD47EFu, 0x19ACF96Au, 0xB53C3796u, 0x1C06D296u, 0xD2A86560u, 0xCBA0E700u,
    0xA63D93E7u, 0x1247CADCu, 0x7062DED2u, 0xD8F61C7Fu, 0xFDC9D78Au, 0x683F9392u, 0xA4EE90AAu, 0xBADDC54Bu,
    0x3DA2E72Au, 0xF8C1628Fu, 0x5DBE22D4u, 0x6E48E7FBu, 0x99F16C5Du, 0x5B57D780u, 0xC387ADFCu, 0x1F73B2E9u,
    0x9D4BF146u, 0xB8A8476Eu, 0xDE3BAB4Fu, 0xF5AD699Fu, 0xD10FED8Fu, 0xF95B2EB3u, 0x172CC303u, 0x6EA87D37u,
    0xF20D3E14u, 0xD2F9D6BDu, 0xA56CD96Eu, 0x5B4DA05Cu, 0x43598A94u, 0xF77FAAEDu, 0xF4B32989u, 0x41C9FAC3u,
};
// Every body the Truck Bed slot takes (common_vehicle), to say in the log which one a truck has.
struct BedName
{
  uint32_t part;
  const char* model; // without "truckbeds_"
};
const BedName kBeds[] = {
    {0x68A0F7A2u, "box_01"},
    {0x39EF9A40u, "box_02"},
    {0x4C3E3EDDu, "box_03"},
    {0x44051AB3u, "box_01_lrg"},
    {0x9162B571u, "box_02_lrg"},
    {0x6015D2D4u, "box_03_lrg"},
    {0xF380D6EDu, "fifthwheel_01_lrg"},
    {0x3AC0D668u, "flatbed_01"},
    {0x553A8B5Bu, "flatbed_02"},
    {0x61F0A4C7u, "flatbed_03"},
    {0x6FBD4060u, "flatbed_04"},
    {0x8E1C7D1Eu, "flatbed_05"},
    {0x9C44196Du, "flatbed_06"},
    {0x1C20A854u, "flatbed_01_lrg"},
    {0x2FE84FE3u, "flatbed_02_lrg"},
    {0xF8D5E1BFu, "flatbed_03_lrg"},
    {0x0AE085D4u, "flatbed_04_lrg"},
    {0xCC24085Cu, "flatbed_05_lrg"},
    {0xDE8FAD33u, "flatbed_06_lrg"},
    {0x734FE861u, "pickup_01"},
    {0xE5AD64B7u, "cartransport_01"},
    {0xEFCB1CB7u, "cartransport_01_med"},
    {0x09C65B81u, "cartransport_01_lrg"},
    {0x4DB30A2Eu, "garbage_01"},
    {0x3C87E7D4u, "garbage_02"},
    {0x00D5BF6Bu, "garbage_01_med"},
    {0xEECC1B58u, "garbage_02_med"},
    {0xB045571Bu, "garbage_01_lrg"},
    {0x9EDDB44Cu, "garbage_02_lrg"},
    {0x9CD8658Fu, "garbage_02_lrg_alt"},
    {0xA79AC7F1u, "landscape_01"},
    {0xCD7864FAu, "landscape_01_med"},
    {0xD546A57Au, "landscape_01_lrg"},
    {0x37A45766u, "mixer_01_lrg"},
    {0x72358C93u, "tanker_01"},
    {0xDFF7E816u, "tanker_02"},
    {0xC5BB33D5u, "tanker_03"},
    {0x7F7C1558u, "tanker_01_med"},
    {0x176FC539u, "tanker_02_med"},
    {0x05F9224Cu, "tanker_03_med"},
    {0x6A7B2FCAu, "tanker_01_lrg"},
    {0xB8AD4C2Du, "tanker_02_lrg"},
    {0xF0E95B6Du, "tipper_01"},
    {0x02F2FF80u, "tipper_02"},
    {0x8C631262u, "tipper_03"},
    {0x9E79B68Fu, "tipper_04"},
    {0x5C97B324u, "tipper_05"},
    {0xFD01667Au, "tipper_01_med"},
    {0x26B1B9DAu, "tipper_02_med"},
    {0xDB3422E0u, "tipper_03_med"},
    {0xCD1586A3u, "tipper_04_med"},
    {0xBFB96BE7u, "tipper_05_med"},
    {0x7444543Du, "tipper_01_lrg"},
    {0x826EF092u, "tipper_02_lrg"},
    {0x121F0FF4u, "tipper_03_lrg"},
    {0x1F54AA5Fu, "tipper_04_lrg"},
    {0x58EB9D90u, "tipper_05_lrg"},
    {0xAB581DDBu, "tipper_01_lrg_alt"},
    {0xD65573D9u, "tipper_02_lrg_alt"},
    {0x7085A83Bu, "tipper_03_lrg_alt"},
    {0x7EC6C4BDu, "tipper_04_lrg_alt"},
    {0x8CF86120u, "tipper_05_lrg_alt"},
    {0x1F527E9Au, "tow_01"},
    {0xB2D32587u, "tow_01_med"},
    {0x1658E23Au, "utility_01"},
    {0x0B85CC94u, "utility_02"},
    {0xB9C3A911u, "utility_03"},
    {0xB11797B9u, "utility_04"},
    {0xDF61744Cu, "utility_05"},
    {0xD48C5EA2u, "utility_06"},
    {0x7FA834C7u, "utility_07"},
    {0x705E9634u, "utility_08"},
    {0x09849BBDu, "utility_01_med"},
    {0x1B363F20u, "utility_02_med"},
    {0x251952E6u, "utility_03_med"},
    {0x36B3F61Bu, "utility_04_med"},
    {0x3FA80803u, "utility_05_med"},
    {0x526DAD8Eu, "utility_06_med"},
    {0x63534F59u, "utility_07_med"},
    {0x2D29C684u, "utility_02_lrg"},
    {0x745DD4EFu, "utility_01_lrg"},
    {0x5AFFA233u, "utility_03_lrg"},
    {0x57840A9Cu, "utility_01_lrg_alt"},
    {0x894BEE2Bu, "utility_02_lrg_alt"},
    {0xBB2151D5u, "utility_03_lrg_alt"},
    {0x61538069u, "billboard_01"},
    {0xAD05BAF0u, "flatbed_07"},
    {0x3B1CC6F9u, "utility_spreader"},
};
// The deck in the truck's own frame (x right, y forward, z up, from the truck's middle): the body's model put on the
// Yankee's bone cmnb_truckbed_attach (the bone the part's record names, at y -3.33 z -0.04) is flat at z 0.26 from
// y 0.15 (the headboard is at y 0.4) back to y -5.27, between side rails at x +-1.1; the wheels' middles are at
// z -0.48, the ground about 1 m below the truck's middle. In game a ray found the wrecker's deck 3 cm or more above
// where the same sum puts it (0.36 against 0.33), so 0.28. Measured again on the real truck with rays when it has
// stopped (measureDeck). (The game's far-away model of this truck, towtruck_loader1_batchlod, has its deck at 0.13
// and 0.45 m shorter: a rough stand-in, not used.)
constexpr float kDeckZ = 0.28f, kDeckFront = 0.15f, kDeckRear = -5.25f, kGroundZ = -1.0f;

std::string g_body = "flatbed";            // lpdfr.ini tow_body: flatbed, or hook (the wrecker, car hung behind)
uint32_t g_flatbedPreset = kFlatbedPreset; // lpdfr.ini tow_flatbed_preset (another preset with the car carrier body)
bool g_loadAnim = true, g_loadTilt = true; // lpdfr.ini tow_load_animation, tow_load_tilt
bool g_driverDrives = true;                // lpdfr.ini tow_driver_drives
float g_deckIni = -99.f;                   // lpdfr.ini tow_deck_height (empty: measured, else the game's data)
bool g_wantFlatbed = false;                // this truck was made as the flatbed
enum class Bed
{
  Unknown, // not read yet
  Flatbed, // the car carrier body is on (read from its parts)
  Assumed, // its parts can't be read here: the preset's word for it
  Other    // another body, and it couldn't be changed
};
Bed g_bedKind = Bed::Unknown;
int g_bedStep = 0, g_bedReads = 0, g_swaps = 0;
double g_bedNext = 0;
uint32_t g_ownPreset = 0;

const BedName* bedOn(const std::vector<uint32_t>& parts)
{
  for (uint32_t p : parts)
    for (const BedName& b : kBeds)
      if (b.part == p)
        return &b;
  return nullptr;
}

// A vehicle's own axes, and places seen from it: right, ahead, up (on a slope the truck's up isn't the world's).
struct Frame
{
  Vector3 o, r, f, u;
};

float dot(const Vector3& a, const Vector3& b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

Frame frameOf(const Entity& e)
{
  const Vector3 o = game::offset(e, 0.f, 0.f, 0.f);
  auto axis = [&](float x, float y, float z) {
    const Vector3 p = game::offset(e, x, y, z);
    return game::vec(p.x - o.x, p.y - o.y, p.z - o.z);
  };
  return {o, axis(1.f, 0.f, 0.f), axis(0.f, 1.f, 0.f), axis(0.f, 0.f, 1.f)};
}

Vector3 seenFrom(const Frame& t, const Vector3& at)
{
  const Vector3 d = game::vec(at.x - t.o.x, at.y - t.o.y, at.z - t.o.z);
  return game::vec(dot(d, t.r), dot(d, t.f), dot(d, t.u));
}

Vector3 placeIn(const Frame& t, float x, float y, float z)
{
  return game::vec(t.o.x + t.r.x * x + t.f.x * y + t.u.x * z, t.o.y + t.r.y * x + t.f.y * y + t.u.y * z,
                   t.o.z + t.r.z * x + t.f.z * y + t.u.z * z);
}

// One downward ray at (x, y) on the truck: the height of what it hits above the truck's middle, -99 for nothing.
float rayAt(const Vehicle& truck, float x, float y)
{
  constexpr uint64_t kProbe = 0x5CE1AA79C886F927ull;  // START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE
  constexpr uint64_t kResult = 0xAEF704E212175383ull; // GET_SHAPE_TEST_RESULT
  if (!game::has(kProbe) || !game::has(kResult))
    return -99.f;
  const Vector3 from = game::offset(truck, x, y, 6.f), to = game::offset(truck, x, y, -2.f);
  const int h = int(vh::invoke<uint64_t>(kProbe, from, to, int32_t(2), Entity{}, int32_t(7)) & 0xFFFFFFFF);
  alignas(16) uint8_t hit[32] = {}, end[32] = {}, normal[32] = {}, ent[32] = {};
  const int st = int(vh::invoke<uint64_t>(kResult, int32_t(h), reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end),
                                         reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE) & 0xFF);
  if (st != 2 || !hit[0])
    return -99.f;
  float at[3] = {};
  std::memcpy(at, end, sizeof at);
  return seenFrom(frameOf(truck), game::vec(at[0], at[1], at[2])).z;
}

struct Deck
{
  float z, front, rear, ground; // truck frame: deck height, its front and rear ends (y), the ground
  bool measured;
};

// The deck of this truck: rays straight down along its middle from the cab to behind its tail. The level most of
// them land on, within 10 cm, between 0 and 0.55 m (the chassis rails are at -0.27, the headboard's top at 1.66)
// is the deck, and where those rays start and stop is its length. Fewer than 8 on one level: the game's data.
Deck measureDeck(const Vehicle& truck)
{
  Deck d{kDeckZ, kDeckFront, kDeckRear, kGroundZ, false};
  Vector3 mn{}, mx{};
  if (game::modelBox(truck, &mn, &mx) && mn.z < -0.6f && mn.z > -1.5f)
    d.ground = mn.z;
  std::vector<std::pair<float, float>> hits; // y, height
  int rays = 0, any = 0;
  for (float y = 0.4f; y > -5.7f; y -= 0.2f)
  {
    ++rays;
    const float z = rayAt(truck, 0.f, y);
    if (z > -50.f)
      ++any;
    if (z > 0.f && z < 0.55f)
      hits.push_back({y, z});
  }
  int best = 0;
  float level = 0.f;
  for (const auto& c : hits)
  {
    int n = 0;
    for (const auto& o : hits)
      if (std::fabs(o.second - c.second) < 0.05f)
        ++n;
    if (n > best)
      best = n, level = c.second;
  }
  if (best >= 8)
  {
    float sum = 0.f, front = -99.f, rear = 99.f;
    int n = 0;
    for (const auto& o : hits)
      if (std::fabs(o.second - level) < 0.05f)
        sum += o.second, ++n, front = std::max(front, o.first), rear = std::min(rear, o.first);
    d.z = sum / float(n);
    d.measured = true;
    if (front - rear > 3.f) // (a shorter run is not the whole deck: the data's ends)
      d.front = front, d.rear = rear - 0.1f; // (a ray every 20 cm: the ends are up to that much further out)
  }
  if (g_deckIni > -50.f)
    d.z = g_deckIni;
  core::log("tow: deck %s: %.2f m above the truck's middle, from y %.2f back to y %.2f, ground at %.2f (%d of %d rays "
            "hit the truck, %d on the deck's level; the game's data says %.2f, %.2f to %.2f)%s",
            d.measured ? "measured on the truck" : "from the game's data (too few rays found one flat level)", d.z,
            d.front, d.rear, d.ground, any, rays, best, kDeckZ, kDeckFront, kDeckRear,
            g_deckIni > -50.f ? "; height from lpdfr.ini tow_deck_height" : "");
  return d;
}

// The car is fixed to the truck at a place in the truck's frame, turned YAW degrees to the truck (0: facing the way
// the truck does), pitched PITCH degrees about its own axle line (nose up > 0, as game::attach), its right side ROLL down.
// (Not solid to the truck this frame; tick sees to the ones after it while the car is up there: said for good, the two
// would go through each other ever after, once somebody has taken the car.)
void fixTo(const Entity& car, const Vehicle& truck, Vector3 at, float pitch, float roll, float yaw, bool fresh)
{
  if (fresh)
  {
    if (ENTITY::IS_ENTITY_ATTACHED(car))
      ENTITY::DETACH_ENTITY(car, TRUE, TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(car, truck, TRUE);
  }
  ENTITY::ATTACH_ENTITY_TO_ENTITY(car, truck, 0, at, game::vec(game::degreesToRot(pitch), game::degreesToRot(roll), game::degreesToRot(yaw)),
                                  FALSE, FALSE, FALSE, FALSE, 2);
}

// ---- Loading ----
// Pulled along the ground to the truck's tail on its own wheels (the end that goes up first on the line, the other
// rolling after it; from beside the truck it is rolled back first), then up two ramps onto the deck: each axle stands on
// the ground, a ramp or the deck, and the car's height and lean come from the two. The maths: towload.h. On the ground the
// car is pushed, so that its wheels turn; from the ramps on it is fixed to the truck and its place moved every frame (so is
// a car that won't roll, or lies on its roof).
constexpr uint64_t kForwardSpeed = 0x60ED09180606D50Bull; // SET_VEHICLE_FORWARD_SPEED (Kerosene's Auto Drive uses it)
constexpr uint64_t kVelocity = 0x91692E90E3664484ull;     // SET_ENTITY_VELOCITY
constexpr uint64_t kAngular = 0x6C024422F1CAC1EAull;      // SET_ENTITY_ANGULAR_VELOCITY
constexpr uint64_t kSteer = 0x1611B03C7B2551EEull;        // SET_VEHICLE_STEER_BIAS (-1 right .. 1 left, held a frame)
constexpr uint64_t kHandbrake = 0x3B1668EF6E41AE51ull;    // SET_VEHICLE_HANDBRAKE
constexpr uint64_t kWake = 0x0F1DF8CF8EFCEE52ull;         // ACTIVATE_PHYSICS
constexpr float kRampSide = 0.78f;                        // the ramps' middles to each side: a car's track

struct Load
{
  bool on = false;
  bool straight = false; // onto the deck in one go
  towload::Job job;
  towload::Car car;
  towload::Truck truck;
  bool ramps = false;                        // it goes up LPDFR's ramps
  float lead = 0.f;                          // where the axle that goes up first ends, ahead of the truck's middle
  float ga = 0.f, gb = 0.f, lean = 0.f;      // the ground under its axles, and how it leans
  double start = 0, last = 0, wakeAt = 0;
  bool loose = false;                        // pushed along the ground just now
  Frame was{};                               // the car a frame ago
  float asked = 0.f;                         // turn asked for then, radians a second
  mimicrules::Spin spin;                     // what the game takes that turn for
  Vector3 want{}, first{};                   // fixed: where it was put last frame, and at the start (world)
  bool wantSet = false, reattach = false, tracked = false;
  float worst = 0.f;
};
Load g_load;
double g_seatedAt = 0; // the driver sits at the wheel of the car since (0: he doesn't)

struct Ramps
{
  Entity at[2];
  towload::Ramp box;
  bool made = false, down = false, over = false; // DOWN: on their way out, or out. OVER: no longer needed
  float out = 0.f;                               // 0 under the deck .. 1 on the ground
  double last = 0;
  int gen = 0;
};
Ramps g_ramps;

// The game's own loading ramp, two of them, made under the deck and not drawn until they slide out.
void makeRamps()
{
  dropRamps(false);
  const int gen = g_ramps.gen;
  fleet::inBackground([gen] {
    const uint64_t key = game::modelKey("prop_am_bike_ramp_01a");
    const bool loaded = game::loadModel(key, 4000);
    Entity made[2];
    towload::Ramp box;
    Vector3 mn{}, mx{};
    if (loaded && game::modelBox(key, &mn, &mx))
      box.x0 = mn.x, box.x1 = mx.x, box.y0 = mn.y, box.y1 = mx.y, box.z0 = mn.z, box.z1 = mx.z;
    bool ok = loaded;
    for (int i = 0; i < 2 && ok; ++i)
    {
      const float x = i ? kRampSide : -kRampSide;
      ok = gen == g_ramps.gen && game::exists(g_truck) && game::createObject(key, game::offset(g_truck, x, -2.f, 0.05f), &made[i]);
      if (!ok || gen != g_ramps.gen || !game::exists(g_truck))
        break;
      game::unseen(made[i], true);
      ENTITY::SET_ENTITY_COLLISION(made[i], FALSE, FALSE, FALSE);
      fixTo(made[i], g_truck, game::vec(x, -2.f, 0.05f), 0.f, 0.f, 0.f, true);
    }
    game::releaseModel(key);
    if (!ok || gen != g_ramps.gen || !game::exists(g_truck))
    {
      for (Entity& e : made)
        if (game::exists(e))
          game::removeObject(e);
      if (gen == g_ramps.gen)
        core::log("tow: loading: the ramps couldn't be made (model loaded %d): the car goes up without them", loaded ? 1 : 0);
      return;
    }
    g_ramps.at[0] = made[0], g_ramps.at[1] = made[1];
    g_ramps.box = box;
    g_ramps.made = true;
  });
}

void dropRamps(bool keep)
{
  for (Entity& e : g_ramps.at)
  {
    if (game::exists(e))
    {
      if (keep && g_ramps.out > 0.f)
        game::release(e);
      else
        game::removeObject(e);
    }
    e = Entity{};
  }
  const int gen = g_ramps.gen + 1;
  g_ramps = Ramps{};
  g_ramps.gen = gen;
}

// Out from under the deck and down in 3 seconds, and back the same way.
void tickRamps(double now)
{
  Ramps& p = g_ramps;
  const float dt = std::max(0.f, std::min(0.1f, float(now - p.last)));
  p.last = now;
  if (!p.made)
    return;
  if (!game::exists(g_truck) || !game::exists(p.at[0]) || !game::exists(p.at[1]))
    return dropRamps(false);
  const float was = p.out;
  p.out = std::max(0.f, std::min(1.f, was + (p.down ? dt : -dt) / 3.f));
  if (p.out != was)
    for (int i = 0; i < 2; ++i)
    {
      const towload::Pose at = towload::rampAt(p.box, g_load.truck, i ? kRampSide : -kRampSide, p.out);
      fixTo(p.at[i], g_truck, game::vec(at.x, at.y, at.z), at.pitch, at.roll, at.yaw, false);
      if (was <= 0.f)
        game::unseen(p.at[i], false);
    }
  if (p.out >= 1.f && was < 1.f)
  {
    const Vector3 at = seenFrom(frameOf(g_truck), game::pos(p.at[0]));
    const towload::Pose want = towload::rampAt(p.box, g_load.truck, -kRampSide, 1.f);
    core::log("tow: loading: the ramps are down (%.2f m from their place)", std::hypot(at.x - want.x, at.y - want.y, at.z - want.z));
  }
  if (p.out <= 0.f && p.over)
    dropRamps(false);
}

// The ground straight under (or a little over) a place in the truck's frame, in that frame. FALSE: none within REACH of it.
bool groundIn(const Frame& t, float x, float y, float about, float reach, float* z)
{
  Vector3 at = placeIn(t, x, y, about);
  at.z += 1.f;
  float ground = 0.f;
  if (!fleet::groundBelow(at, &ground))
    return false;
  at.z = ground;
  const float found = seenFrom(t, at).z;
  if (std::fabs(found - about) > reach)
    return false;
  *z = found;
  return true;
}

towload::Pose poseIn(const Frame& t, const Frame& c)
{
  const Vector3 at = seenFrom(t, c.o);
  towload::Pose p;
  p.x = at.x, p.y = at.y, p.z = at.z;
  p.yaw = std::atan2(-dot(c.f, t.r), dot(c.f, t.f)) / towload::kRad;
  p.pitch = std::asin(towload::clampTo(dot(c.f, t.u), 1.f)) / towload::kRad;
  p.roll = std::atan2(-dot(c.r, t.u), dot(c.u, t.u)) / towload::kRad;
  return p;
}

// The car: its ends and axles, and how high its middle is above the ground it stands on.
towload::Car carOf(const Frame& t, const Frame& c, const towload::Pose& is, float ground, bool* rolls, bool* wheels)
{
  towload::Car k;
  Vector3 mn{}, mx{};
  const bool box = game::modelBox(g_target, &mn, &mx);
  const float half = game::halfLength(g_target, 2.4f);
  k.front = box ? mx.y : half, k.rear = box ? mn.y : -half;
  k.half = box ? std::max(0.5f, std::min(1.4f, (mx.x - mn.x) * 0.5f)) : 0.95f;
  const float len = k.front - k.rear, mid = (k.front + k.rear) * 0.5f, wb = std::max(1.f, len * 0.58f);
  k.axF = mid + wb * 0.5f, k.axR = mid - wb * 0.5f;
  Vector3 a{}, b{};
  *wheels = false;
  if (anim::bone(g_target, "wheel_lf", &a) && anim::bone(g_target, "wheel_lr", &b))
  {
    const float f = seenFrom(c, a).y, r = seenFrom(c, b).y;
    if (f - r > 1.2f && f - r < 6.f && f < k.front && r > k.rear)
      k.axF = f, k.axR = r, *wheels = true;
  }
  const float up = dot(c.u, t.u);
  *rolls = up > 0.5f && game::has(kVelocity) && game::has(kForwardSpeed);
  k.bottom = box && mn.z < -0.1f ? -mn.z : 0.6f;
  if (up < -0.3f)
  { // on its roof, and it goes up like that
    k.flip = 180.f;
    k.bottom = box && mx.z > 0.3f ? mx.z : 0.9f;
    return k;
  }
  // As it really stands, when that is near what its model says.
  float za = ground, zb = ground;
  const towload::P f = towload::axle(is, k.axF), r = towload::axle(is, k.axR);
  if (up > 0.5f && groundIn(t, f.x, f.y, ground, 1.f, &za) && groundIn(t, r.x, r.y, ground, 1.f, &zb))
  {
    const float slope = (za - zb) / k.wb(), stands = (is.z - (zb - slope * k.axR)) / std::sqrt(1.f + slope * slope);
    if (std::fabs(stands - k.bottom) < 0.35f)
      k.bottom = stands;
  }
  return k;
}

void startLoad(double now)
{
  Load l;
  l.start = l.last = now;
  const Deck deck = measureDeck(g_truck);
  const Frame t = frameOf(g_truck), c = frameOf(g_target);
  towload::Truck& k = l.truck;
  k.deck = deck.z, k.front = deck.front, k.rear = deck.rear, k.ground = deck.ground;
  // The ground where the foot of the ramps goes.
  float left = 0.f, right = 0.f;
  if (groundIn(t, -kRampSide, k.rear - 2.8f, deck.ground, 1.5f, &left) && groundIn(t, kRampSide, k.rear - 2.8f, deck.ground, 1.5f, &right))
    k.ground = (left + right) * 0.5f;
  l.ramps = g_ramps.made && g_ramps.box.fits(k.deck - k.ground);
  if (l.ramps)
    k.run = towload::reach(g_ramps.box, k), k.lip = g_ramps.box.thick();

  const towload::Pose is = poseIn(t, c);
  bool rolls = false, wheels = false;
  l.car = carOf(t, c, is, is.z - 0.5f, &rolls, &wheels);
  // On the deck: in its middle; a car longer than the deck goes up against the headboard and overhangs the tail. Both
  // axles on the deck.
  const towload::Car& v = l.car;
  const float len = v.front - v.rear, mid = (v.front + v.rear) * 0.5f;
  const float centre = len + 0.3f <= k.front - k.rear ? (k.front + k.rear) * 0.5f : k.front - 0.1f - len * 0.5f;
  const auto lead = [&](bool nose) {
    const float first = nose ? v.axF : -v.axR; // the leading axle ahead of the car's origin
    return std::max(nose ? centre - mid : centre + mid, k.rear + 0.05f + v.wb() - first) + first;
  };
  l.job.begin(v, k, is, lead, rolls, atWheel(g_target));
  l.lead = lead(l.job.way.nose);
  l.ga = l.gb = is.z - v.bottom;
  const towload::P* under = l.job.ask();
  groundIn(t, under[0].x, under[0].y, l.ga, 1.5f, &l.ga);
  groundIn(t, under[1].x, under[1].y, l.gb, 1.5f, &l.gb);
  l.was = c;
  l.on = true;
  l.straight = !g_loadAnim;
  g_load = l;
  g_ramps.over = !l.ramps;
  const towload::Way& w = g_load.job.way;
  core::log("tow: loading: car %.2f m long, axles %.2f and %.2f (%s), %.2f m high on its wheels, at x %.1f y %.1f, %.0f deg to "
            "the truck%s; %s, %.1f m to go%s, %s",
            len, v.axF, v.axR, wheels ? "its wheels" : "guessed", v.bottom, is.x, is.y, is.yaw,
            v.flip != 0.f ? ", on its roof" : !rolls ? ", can't roll" : l.job.driven ? ", the driver at its wheel" : "", w.nose ? "nose first" : "tail first", w.length,
            w.back > 0.f ? core::fmt(" (%.1f m rolled back first)", w.back).c_str() : "",
            l.straight ? "put on the deck in one go (lpdfr.ini tow_load_animation)"
            : l.ramps  ? core::fmt("up the ramps (%.2f m, %.2f up)", k.run, k.deck - k.ground).c_str()
            : g_ramps.made ? core::fmt("no ramps: %.2f m is too high or too low for them", k.deck - k.ground).c_str()
                           : "no ramps");
}

// It isn't pushed along any more: it stands.
void letGo()
{
  Load& l = g_load;
  if (!l.loose)
    return;
  l.loose = false;
  if (!game::exists(g_target))
    return;
  VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_target, 0.f, FALSE);
  if (game::has(kSteer))
    VEHICLE::SET_VEHICLE_STEER_BIAS(g_target, 0.f);
}

// ---- Taken off again ----
// A car let go half way up the ramps, or on the deck, comes down where it is: through the truck, onto its own wheels. The
// two aren't solid to each other until it has got clear, and are from then on.
Vehicle g_offCar, g_offTruck;
double g_offAt = 0;

void tickOff(double now)
{
  if (!g_offCar.valid())
    return;
  bool in = game::exists(g_offCar) && game::exists(g_offTruck) && !game::attached(g_offCar);
  if (in)
  {
    Vector3 mn = game::vec(-1.3f, -5.5f, 0.f), mx = game::vec(1.3f, 4.f, 0.f), cn = game::vec(-1.f, -2.5f, 0.f), cx = game::vec(1.f, 2.5f, 0.f);
    game::modelBox(g_offTruck, &mn, &mx);
    game::modelBox(g_offCar, &cn, &cx);
    towload::Car c;
    c.front = cx.y, c.rear = cn.y, c.half = std::max(cx.x, -cn.x);
    in = towload::inside(c, poseIn(frameOf(g_offTruck), frameOf(g_offCar)), std::max(mx.x, -mn.x), mx.y, mn.y, 0.1f);
  }
  if (in)
  {
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_offCar, g_offTruck, TRUE); // (this frame)
    return;
  }
  if (game::exists(g_offCar) && game::exists(g_offTruck))
    core::log("tow: the car that was let go is clear of the truck after %.1f s: solid to each other", now - g_offAt);
  g_offCar = g_offTruck = Vehicle{};
}

void letDown()
{
  if (!game::attached(g_target))
    return;
  const float up = game::exists(g_truck) ? poseIn(frameOf(g_truck), frameOf(g_target)).z - g_load.car.bottom - g_load.truck.ground : 0.f;
  game::detach(g_target);
  if (game::has(kWake))
    PHYSICS::ACTIVATE_PHYSICS(g_target);
  core::log("tow: the car is let off the truck, %.2f m up", up);
  g_offCar = g_target, g_offTruck = g_truck;
  g_offAt = core::now();
  if (game::exists(g_truck)) // (this frame: tickOff sees to it from the next one on)
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_target, g_truck, TRUE);
}

// Pushed along the ground (as Copy my car does): the game keeps its wheels on the ground and turns them.
void pushAlong(const towload::Out& o, const Frame& t, const Frame& c, float dt, double now)
{
  Load& l = g_load;
  if (!l.loose)
  {
    l.loose = true;
    l.was = c;
    l.asked = 0.f;
    if (game::attached(g_target))
      game::detach(g_target);
    if (game::has(kHandbrake))
      VEHICLE::SET_VEHICLE_HANDBRAKE(g_target, FALSE);
  }
  // (This frame: called off half way, the car and the truck are solid to each other again.)
  ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_target, g_truck, TRUE);
  if (now >= l.wakeAt && game::has(kWake))
  {
    l.wakeAt = now + 0.5; // (a car that has stood a while sleeps)
    PHYSICS::ACTIVATE_PHYSICS(g_target);
  }
  // What it did by itself since the last frame: up and down and over its springs is left to the game, only calmed.
  auto cross = [](const Vector3& p, const Vector3& q) {
    return game::vec(p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x);
  };
  const Vector3 f = cross(l.was.f, c.f), r = cross(l.was.r, c.r), u = cross(l.was.u, c.u);
  const float k = 0.5f / dt;
  const Vector3 spun = game::vec((f.x + r.x + u.x) * k, (f.y + r.y + u.y) * k, (f.z + r.z + u.z) * k);
  const Vector3 moved = game::vec((c.o.x - l.was.o.x) / dt, (c.o.y - l.was.o.y) / dt, (c.o.z - l.was.o.z) / dt);
  // (After a pause or a long halt of the game it has hardly turned for the time gone by: taken for a car that doesn't take the
  // turn, it was then whirled round 57 times too fast.)
  if (dt < 0.3f && l.spin.learn(l.asked, dot(spun, c.u), dt))
    core::log("tow: loading: turned by hand x%.2f%s", l.spin.mul, l.spin.sure ? "" : " (trying)");
  auto calm = [](float v, float most) { return std::fabs(v) < 1.f ? v * 0.7f : std::max(-most, std::min(most, v)); };
  auto sum = [](const Vector3& a, float x, const Vector3& b, float y, const Vector3& d, float z) {
    return game::vec(a.x * x + b.x * y + d.x * z, a.y * x + b.y * y + d.y * z, a.z * x + b.z * y + d.z * z);
  };
  const Vector3 go = sum(t.r, o.vx, t.f, o.vy, t.u, 0.f);
  const float ahead = dot(go, c.f), side = dot(go, c.r);
  VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_target, ahead, FALSE); // (the wheels roll with it)
  ENTITY::SET_ENTITY_VELOCITY(g_target, sum(c.f, ahead, c.r, side, c.u, calm(dot(moved, c.u), 4.f)));
  l.asked = o.turn * towload::kRad;
  if (game::has(kAngular))
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(g_target, sum(c.u, l.asked * l.spin.mul, c.f, calm(dot(spun, c.f), 1.5f), c.r, calm(dot(spun, c.r), 1.5f)));
  if (game::has(kSteer))
    VEHICLE::SET_VEHICLE_STEER_BIAS(g_target, o.steer);
}

// Somebody on foot just ahead of where it is being pulled.
bool inItsWay(const Frame& c, const Ped& p)
{
  const Load& l = g_load;
  if (!game::exists(p) || game::inVehicle(p))
    return false;
  const Vector3 at = seenFrom(c, game::pos(p));
  const bool backing = l.job.pace.s < l.job.way.back - 0.001f, nose = l.job.way.nose != backing;
  const float ahead = nose ? at.y - l.car.front : l.car.rear - at.y;
  return std::fabs(at.x) < l.car.half + 0.35f && std::fabs(at.z) < 1.8f && ahead > -1.f && ahead < 1.4f;
}

// On the deck for good: level, exactly in place.
void onDeck()
{
  Load& l = g_load;
  letGo();
  const bool nose = l.job.way.nose;
  const Vector3 at = game::vec(0.f, l.lead - (nose ? l.car.axF : -l.car.axR), l.truck.deck + l.car.bottom + g_bed);
  fixTo(g_target, g_truck, at, 0.f, l.car.flip, nose ? 0.f : 180.f, true);
  l.on = false;
  g_secured = game::attached(g_target);
  g_ramps.down = false;
  g_ramps.over = true;
  core::log("tow: on the flatbed: fixed %d at y %.2f z %.2f%s, %s, in %.1f s; %s; at most %.2f m from its place while pushed, "
            "%.2f m while fixed%s; its brakes made up for with up to %.2f m/s",
            g_secured ? 1 : 0, at.y, at.z, g_bed != 0.f ? core::fmt(" (tow_bed_adjust %.2f)", g_bed).c_str() : "",
            nose ? "facing forward" : "facing backward", core::now() - l.start,
            l.straight ? "put there in one go" : l.ramps ? "up the ramps" : "without ramps", l.job.worst, l.worst,
            l.reattach ? " (fixed anew each frame)" : "", l.job.brakes.most);
}

// TRUE once the car is on the deck and fixed there.
bool tickLoad(double now)
{
  Load& l = g_load;
  if (!l.on)
    return true;
  if (l.straight)
  {
    onDeck();
    return true;
  }
  const float dt = float(now - l.last);
  if (dt < 0.001f)
    return false;
  l.last = now;
  // Did the car go where it was put last frame? (The game moves a fixed thing when it's fixed again somewhere else;
  // should this build not, it is let go and fixed anew every frame from then on.) Settled once its place is 1 m
  // from where it started: with it there, or left behind.
  if (l.wantSet)
  {
    const float off = game::dist(game::pos(g_target), l.want);
    if (l.tracked || l.reattach)
      l.worst = std::max(l.worst, off);
    else if (game::dist(l.want, l.first) > 1.0f)
    {
      l.tracked = off < 0.4f;
      l.reattach = !l.tracked;
      if (!l.tracked)
        core::log("tow: loading: the car is %.2f m from where it was put (fixing it again doesn't move it here): let "
                  "go and fixed anew each frame",
                  off);
    }
  }
  const Frame t = frameOf(g_truck), c = frameOf(g_target);
  towload::In in;
  in.dt = dt;
  in.is = poseIn(t, c);
  // The ground under its axles, and how it leans it (a hole or a wall in the reading: as it was).
  const towload::P* ask = l.job.ask();
  if (l.loose)
  { // (it stands on its own wheels: the ground is where they are)
    const float lean = std::sin(in.is.pitch * towload::kRad);
    const bool nose = l.job.way.nose;
    l.ga = in.is.z - l.car.bottom + lean * (nose ? l.car.axF : l.car.axR);
    l.gb = in.is.z - l.car.bottom + lean * (nose ? l.car.axR : l.car.axF);
  }
  groundIn(t, ask[0].x, ask[0].y, l.ga, 0.5f, &l.ga);
  groundIn(t, ask[1].x, ask[1].y, l.gb, 0.5f, &l.gb);
  const float up = l.job.pace.s - l.job.way.foot;
  if (up < 2.f)
  {
    const float x = (ask[0].x + ask[1].x) * 0.5f, y = (ask[0].y + ask[1].y) * 0.5f, z = (l.ga + l.gb) * 0.5f;
    const towload::P f = towload::ahead(in.is.yaw);
    float left = z, right = z;
    if (groundIn(t, x - f.y * 0.75f, y + f.x * 0.75f, z, 0.5f, &left) && groundIn(t, x + f.y * 0.75f, y - f.x * 0.75f, z, 0.5f, &right))
      l.lean = towload::clampTo(std::atan2(left - right, 1.5f) / towload::kRad, 12.f);
  }
  in.ga = l.ga, in.gb = l.gb;
  in.roll = l.lean * (1.f - towload::smooth(up / 2.f)); // (the ramps and the deck are the truck's: straight)
  in.tilt = g_loadTilt;
  in.ramps = !l.ramps || !g_ramps.made || g_ramps.out >= 1.f;
  // (It also waits while you are getting in: then it is let go of.)
  in.wait = inItsWay(c, game::me()) || (onfoot::gettingIn(game::me()) && game::distTo(g_target) < 4.f) || (now - l.start < 8.0 && inItsWay(c, g_driver));

  const bool pushed = l.loose;
  const towload::Out o = l.job.step(in);
  if (l.ramps && o.mayRamps && !g_ramps.down)
    g_ramps.down = true;
  if (!o.fixed)
  {
    pushAlong(o, t, c, dt, now);
    l.was = c;
    return false;
  }
  if (o.gaveUp)
    core::log("tow: loading: the car won't roll %.1f m on (%.2f m off its way, %.2f m/s added for its brakes): moved along by its place on the "
              "truck instead",
              l.job.pace.s, l.job.behind, l.job.brakes.lost);
  else if (pushed)
    core::log("tow: loading: at the ramps after %.1f s, at most %.2f m off its way", now - l.start, l.job.worst);
  letGo();
  if (o.done)
  {
    onDeck();
    return true;
  }
  const towload::Way& w = l.job.way;
  const float bed = g_bed * towload::smooth(up / std::max(1.f, w.length - w.foot));
  const bool first = !l.wantSet;
  fixTo(g_target, g_truck, game::vec(o.want.x, o.want.y, o.want.z + bed), o.want.pitch, o.want.roll, o.want.yaw, first || l.reattach);
  l.want = placeIn(t, o.want.x, o.want.y, o.want.z + bed);
  if (first)
    l.first = l.want;
  l.wantSet = true;
  return false;
}

// ---- At its wheel ----
// The driver sits in it and drives it up himself, as far as anybody can see: he gets in, the engine starts, and it goes the
// way it would have been drawn. (The game brakes an empty car by itself, too: one with somebody in it rolls.)
bool atWheel(const Vehicle& v)
{
  return game::exists(g_driver) && game::inVehicle(g_driver) && game::vehicleOf(g_driver) == v && game::driverOf(v) == g_driver;
}

bool canDriveIt()
{
  if (!g_driverDrives || !g_loadAnim || game::dead(g_target) || dot(frameOf(g_target).u, frameOf(g_truck).u) < 0.5f)
    return false; // (burnt out, or on its side or roof)
  const Ped at = game::driverOf(g_target);
  return !game::exists(at) || !game::dead(at); // (somebody dead at the wheel stays there)
}

// Getting in. TRUE: he sits at the wheel, or isn't going to.
bool tickBoarding(double now)
{
  const Ped driver = g_driver;
  if (atWheel(g_target))
  {
    if (g_seatedAt == 0)
    {
      g_seatedAt = now;
      game::engine(g_target, true);
    }
    return now - g_seatedAt > 1.3; // (the belt, the key)
  }
  if (now >= g_deadline && !(onfoot::gettingIn(driver) && now < g_deadline + 6.0))
  {
    core::log("tow: the driver didn't get in at the wheel (%.1f m from the car): it is drawn up instead", game::dist(game::pos(driver), game::pos(g_target)));
    if (game::inVehicle(driver))
      game::leaveVehicle(driver); // (in another seat)
    else
      game::clearTasks(driver, false);
    return true;
  }
  if (now >= g_nextTask && !onfoot::gettingIn(driver))
  {
    const bool free = game::seatFree(g_target, -1); // (whoever sat there gets out first)
    if (free)
    {
      VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_target, 1);
      game::enterVehicle(driver, g_target, -1, 1.f);
    }
    g_nextTask = now + (free ? 5.0 : 0.5);
  }
  return false;
}

// The driver stands beside the deck while the winch runs, on the side the car doesn't come by, and watches it.
void tendWinch(const Ped& driver, double now)
{
  const Load& l = g_load;
  if (!l.on || now < g_nextTask || game::inVehicle(driver))
    return;
  const float x = l.job.way.at.empty() ? 0.f : l.job.way.at.front().a.x, side = x > 1.2f ? -2.1f : 2.1f;
  const Vector3 at = fleet::onGround(game::offset(g_truck, side, -3.2f, l.truck.ground)), me = game::pos(driver);
  if (game::dist2d(me, at) > 1.2f)
  {
    game::moveTo(driver, at, 1.f);
    g_nextTask = now + 5.0;
    return;
  }
  constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull; // TASK_ACHIEVE_HEADING
  const Vector3 car = game::pos(g_target);
  const float to = std::atan2(-(car.x - me.x), car.y - me.y) / towload::kRad;
  if (std::fabs(towload::wrap(to - game::heading(driver))) > 25.f && game::has(kTurnTo))
    TASK::TASK_ACHIEVE_HEADING(driver, game::headingToGame(to < 0.f ? to + 360.f : to), 1500);
  g_nextTask = now + 2.5;
}

// The truck on its way is read once its preset is on: the body in its Truck Bed slot, from its own part list. Not
// the car carrier: the preset's whole part list is handed to the game as a preset of LPDFR's own (as police cars are
// built), then the body alone is put on with the game's own add; still not, the truck is swapped for another while
// it's out of sight, and failing that the car is hung behind it as before.
void checkTruck(double now)
{
  if (!g_wantFlatbed || g_bedStep > 3 || now < g_bedNext || g_stage == Stage::None || !game::exists(g_truck))
    return;
  const std::vector<uint32_t> on = vparts::list(g_truck);
  if (on.empty())
  {
    if (++g_bedReads < 6)
    {
      g_bedNext = now + 1.5; // its parts aren't readable yet
      return;
    }
    g_bedStep = 9;
    g_bedKind = Bed::Assumed;
    core::log("tow: the truck's parts can't be read here: taken as the flatbed on its preset's word (%08X)",
              g_flatbedPreset);
    return;
  }
  const BedName* bed = bedOn(on);
  const bool carrier = bed && std::strncmp(bed->model, "cartransport", 12) == 0;
  if (!bed && g_bedStep == 0 && ++g_bedReads < 6)
  {
    // The game puts a preset on part by part over a few seconds: no body yet is not the wrong body.
    core::log("tow: no body among the truck's %d parts yet: read again in 1.5 s", int(on.size()));
    g_bedNext = now + 1.5;
    return;
  }
  if (carrier)
  {
    int listed = 0;
    for (uint32_t p : kFlatbedParts)
      listed += std::find(on.begin(), on.end(), p) != on.end() ? 1 : 0;
    core::log("tow: flatbed confirmed: body %s (part %08X) in the truck's %d parts, %d of preset %08X's %d among "
              "them%s",
              bed->model, bed->part, int(on.size()), listed, kFlatbedPreset, int(std::size(kFlatbedParts)),
              g_bedStep == 0   ? ""
              : g_bedStep == 1 ? ", after the preset's part list was put on as LPDFR's own preset"
                               : ", after the body was put on by itself");
    if (g_ownPreset)
      game::freePreset(g_ownPreset);
    g_ownPreset = 0;
    g_bedStep = 9;
    g_bedKind = Bed::Flatbed;
    return;
  }
  core::log("tow: not the flatbed yet (check %d): body %s (part %08X) in the truck's %d parts", g_bedStep + 1,
            bed ? bed->model : "none", bed ? bed->part : 0u, int(on.size()));
  if (g_bedStep == 0)
  {
    const std::vector<uint32_t> list(std::begin(kFlatbedParts), std::end(kFlatbedParts));
    g_ownPreset = g_flatbedPreset == kFlatbedPreset ? game::makePreset(kTowSpec, list) : 0;
    if (g_ownPreset)
    {
      game::applyPreset(g_truck, g_ownPreset);
      std::string slots;
      const int reopened = vparts::openSlots(g_truck, list, &slots);
      core::log("tow: preset %08X's part list put on as a preset of LPDFR's own (number %08X, %d slot(s) opened again%s)",
                kFlatbedPreset, g_ownPreset, reopened, slots.c_str());
    }
    else
    {
      game::applyPreset(g_truck, g_flatbedPreset);
      core::log("tow: preset %08X applied again", g_flatbedPreset);
    }
    g_bedStep = 1;
    g_bedNext = now + 3.0;
    return;
  }
  if (g_ownPreset)
    game::freePreset(g_ownPreset);
  g_ownPreset = 0;
  if (g_bedStep == 1)
  {
    const bool added = vparts::add(g_truck, kCarBed);
    core::log("tow: body cartransport_01 (part %08X) put on by itself: %d", kCarBed, added ? 1 : 0);
    g_bedStep = 2;
    g_bedNext = now + 2.5;
    return;
  }
  g_bedStep = 9;
  // Not a flatbed and it won't become one: swapped for another while it's still on its way and out of sight.
  float sx = 0, sy = 0;
  const bool seen = game::screenPos(game::pos(g_truck), &sx, &sy) && sx > 0.f && sx < 1.f && sy > 0.f && sy < 1.f &&
                    game::distTo(g_truck) < 150.f;
  if (g_stage == Stage::Driving && !seen && g_swaps < 2)
  {
    ++g_swaps;
    game::blipRemove(g_blip);
    game::unclaim(g_driver);
    game::removePed(g_driver);
    game::removeVehicle(g_trailer);
    game::removeVehicle(g_truck);
    g_driver = Ped{};
    g_truck = g_trailer = Vehicle{};
    core::log("tow: that truck was swapped for another before it arrived (%d)", g_swaps);
    if (!dispatchTruck())
    {
      core::notify("Dispatch: no tow truck available right now.");
      release();
    }
    return;
  }
  g_bedKind = Bed::Other;
  core::log("tow: this truck is not a flatbed (lpdfr.ini tow_flatbed_preset %08X): the car will be hung behind it",
            g_flatbedPreset);
}

void loadFlatbedSettings(const core::Ini& ini)
{
  g_body = ini.get("tow_body", "flatbed");
  const std::string preset = ini.get("tow_flatbed_preset");
  const uint32_t given = preset.empty() ? 0 : uint32_t(std::strtoul(preset.c_str(), nullptr, 16));
  // (C9BD063C was written there by an earlier LPDFR that took the wrecker for the flatbed.)
  g_flatbedPreset = given && given != kHookPreset ? given : kFlatbedPreset;
  g_loadAnim = ini.geti("tow_load_animation", 1) != 0;
  g_loadTilt = ini.geti("tow_load_tilt", 1) != 0;
  g_driverDrives = ini.geti("tow_driver_drives", 1) != 0;
  const std::string deck = ini.get("tow_deck_height");
  g_deckIni = deck.empty() ? -99.f : float(std::atof(deck.c_str()));
}

void resetLoad()
{
  letGo();
  g_load.on = false;
  g_climbs = false;
  g_ramps.down = false; // (they go back under the deck)
  g_ramps.over = true;
  if (g_ownPreset)
    game::freePreset(g_ownPreset);
  g_ownPreset = 0;
}

bool loadedOn()
{
  return g_secured;
}

// ---- Getting there ------------------------------------------------------------------------------------------------
// The truck is made on a road out of your sight, on the side that brings it up behind the car in the car's own lane
// when there is such a road, and drives in as Code 2 backup does: with the traffic, stopping for what it can't pass
// and steering round what stands in its lane (style 001040BF, lpdfr.ini tow_style). The game's traffic between it
// and the car, round the car and in the place it is to stand in is taken out of the world by clearway, under
// clearway's rules (nothing of yours, LPDFR's, a mission's or another mod's, no police; out of your view).
//
// Its place: past the car the way it comes, on the road's own line there, its tail to the car and the slope's
// length between them. A car across the road from the truck's side is loaded from the truck's own side (the truck
// doesn't park against the traffic). What stands in that place is cleared (a parked car too, if it is nobody's); what
// can't be, and the truck pulls up a length further on. Once it is past the car it drives the last metres straight
// in (the road's route ends in the lane, not at the roadside).
//
// Not getting closer, in this order: the route again with the style that overtakes (4018023F: the oncoming lane,
// no waiting at lights, still braking for what it can't pass; from the start while you hold traffic stopped), then
// backed up a few metres and the route again, then the route once more, and only then moved: to a road nearer the
// car out of your view, never while you watch it, to drive the rest. Close to the car and out of ways, it works from
// where it stands (the car is drawn to it). Each step is said in the log.
struct Drive
{
  double setOff = 0, progressAt = 0, taskedAt = -1e9, stallAt = 0, stoppedSince = 0, spotAt = 0, checkAt = 0;
  double reverseUntil = 0, linedAt = 0, linedTaskAt = 0, blockedSince = 0, budget = 60, lastCall = 0;
  float best = 1e9f, cruise = 0.f, past = 12.f, further = 0.f, shift = 0.f;
  float dirX = 0.f, dirY = 1.f; // the way the truck faces in its place (past the car, the way it came)
  int stalls = 0, repaths = 0, reversed = 0, moved = 0, spotLogs = 0, style = 0;
  Vector3 spot{}, taskedTo{}, reverseFrom{};
  bool spotSet = false, onRoad = false, lined = false, flipped = false, spotChecked = false, settle = false;
  bool waitSaid = false, wasStuck = false;
  bool byRoad = false; // to where a way in to a car off the road begins
};
Drive g_drive;
offroad::Ride g_off; // its way to a car off the road

// The road's line at a place: the road's middle there (its node) and the way along it (one of the two ways).
bool roadLine(Vector3 at, Vector3* node, float* rx, float* ry)
{
  float h = 0.f;
  if (!fleet::roadAt(at, node, &h) || game::dist2d(*node, at) > 14.f || std::fabs(node->z - at.z) > 4.f)
    return false;
  const float r = h * 0.0174533f;
  *rx = -std::sin(r), *ry = std::cos(r);
  return true;
}

// The way traffic goes on the car's side of its road: the way along the road that has the car on its right (a car
// in the middle of the road: the way it faces). FALSE for a car off the road.
bool laneWay(const Vehicle& car, float* lx, float* ly)
{
  const Vector3 c = game::pos(car);
  Vector3 node{};
  float rx = 0.f, ry = 1.f;
  if (!roadLine(c, &node, &rx, &ry))
    return false;
  const float right = (c.x - node.x) * ry - (c.y - node.y) * rx;
  float sign = right > 0.f ? 1.f : -1.f;
  if (std::fabs(right) <= 1.5f)
  {
    const Vector3 f = game::offset(car, 0.f, 1.f, 0.f);
    sign = (f.x - c.x) * rx + (f.y - c.y) * ry >= 0.f ? 1.f : -1.f;
  }
  *lx = rx * sign, *ly = ry * sign;
  return true;
}

// A road for the truck LO to HI m from the scene and at least FROMME from you: where it is made, and where a truck
// that can't get through is put. Every road round the scene is weighed: out of your sight first (one in sight only
// when there is none, and never with unseenOnly), then one that brings the truck up behind the car on the car's own
// side of the road, near the car's level (not a bridge over it), not a highway, not on top of another car.
bool truckSpot(Vector3 scene, float lo, float hi, float fromMe, bool unseenOnly, Vector3* out, float* heading,
               std::string* what)
{
  const Vector3 me = game::pos(game::me());
  const std::vector<Vehicle> cars = game::nearbyVehicles(hi + 90.f, 48);
  float lx = 0.f, ly = 0.f;
  const bool lane = game::exists(g_target) && laneWay(g_target, &lx, &ly);
  struct Road
  {
    Vector3 at;
    float h, score;
    bool seen, behind;
  };
  std::vector<Road> roads;
  const float start = core::randFloat(0.f, 360.f), ideal = (lo + hi) * 0.5f;
  for (float dist : {ideal, lo + (hi - lo) * 0.25f, hi, lo})
    for (int k = 0; k < 12; ++k)
    {
      const float a = (start + 30.f * float(k)) * 0.0174533f;
      const Vector3 probe = game::vec(scene.x - std::sin(a) * dist, scene.y + std::cos(a) * dist, scene.z);
      Road r{};
      if (!fleet::roadAt(probe, &r.at, &r.h) || (r.at.x == 0.f && r.at.y == 0.f))
        continue;
      const float ds = game::dist2d(r.at, scene);
      if (ds < lo * 0.9f || ds > hi + 40.f || game::dist2d(r.at, me) < fromMe || std::fabs(r.at.z - scene.z) > 15.f)
        continue;
      if (std::any_of(roads.begin(), roads.end(), [&](const Road& o) { return game::dist2d(o.at, r.at) < 5.f; }))
        continue; // the same piece of road again
      float sx = 0, sy = 0;
      r.seen = game::screenPos(game::vec(r.at.x, r.at.y, r.at.z + 1.f), &sx, &sy) && sx > 0.f && sx < 1.f && sy > 0.f &&
               sy < 1.f;
      r.behind = lane && ((scene.x - r.at.x) * lx + (scene.y - r.at.y) * ly) / std::max(1.f, ds) > 0.3f;
      r.score = (r.seen ? 1000.f : 0.f) + (lane && !r.behind ? 60.f : 0.f) + std::fabs(ds - ideal) * 0.3f +
                std::fabs(r.at.z - scene.z) * 2.f + core::randFloat(0.f, 8.f);
      roads.push_back(r);
    }
  std::sort(roads.begin(), roads.end(), [](const Road& a, const Road& b) { return a.score < b.score; });
  // (A scene on a highway has nothing but highway round it: any road then.)
  for (int pass = 0; pass < 2; ++pass)
    for (const Road& r : roads)
    {
      if (unseenOnly && r.seen)
        break;
      if (pass == 0 && fleet::onHighway(r.at))
        continue;
      if (std::any_of(cars.begin(), cars.end(), [&](const Vehicle& v) { return game::dist(game::pos(v), r.at) < 7.f; }))
        continue;
      // Facing the scene, so it drives in rather than off looking for somewhere to turn round.
      float h = r.h;
      const float rad = h * 0.0174533f;
      if (-std::sin(rad) * (scene.x - r.at.x) + std::cos(rad) * (scene.y - r.at.y) < 0.f)
        h = std::fmod(h + 180.f, 360.f);
      *out = r.at;
      *heading = h;
      *what = core::fmt("a road %.0f m from the car and %.0f m from you, %s%s%s (%d roads weighed)",
                        game::dist2d(r.at, scene), game::dist2d(r.at, me),
                        r.seen ? "in your view (none out of it)" : "out of sight",
                        !lane ? ", the car isn't on a road"
                              : r.behind ? ", coming up behind the car on its side of the road"
                                         : ", not from behind the car (no such road free)",
                        pass ? ", a highway" : "", int(roads.size()));
      return true;
    }
  return false;
}

bool spawnTruck(const Vehicle& target)
{
  g_wantFlatbed = false;
  g_bedKind = Bed::Unknown;
  g_bedStep = g_bedReads = 0;
  g_secured = false;
  resetLoad();
  g_trailer = Vehicle{};
  Vector3 at;
  float heading = 0.f;
  const Vector3 around = game::pos(target);
  std::string where;
  if (!truckSpot(around, 120.f, 210.f, 90.f, false, &at, &heading, &where) &&
      !truckSpot(around, 65.f, 120.f, 60.f, false, &at, &heading, &where))
  {
    core::log("tow: no road found to bring a truck in on");
    return false;
  }
  core::log("tow: spawn spot: %s", where.c_str());
  Vehicle truck;
  for (const std::string& m : g_truckModels)
  {
    if (m == "towtruck")
    {
      // Made with one preset, applied once (never left to the game, which rolls any of the Yankee's bodies): the
      // flatbed's, under a key no saved look goes by; its body is read back once it's built (checkTruck).
      // tow_body = hook: the wrecker, or the look saved under Tow truck, as before.
      const bool flatbed = g_body != "hook";
      fleet::Model tm = fleet::towTruck();
      const uint32_t pick = flatbed ? g_flatbedPreset : kHookPreset;
      tm.presets = {pick};
      truck = fleet::spawnVehicle({tm}, at, heading, flatbed ? "Tow_Flatbed" : "Tow_Truck");
      if (game::exists(truck))
      {
        g_wantFlatbed = flatbed;
        g_bedNext = core::now() + 3.0;
        core::log("tow: Yankee made with preset %08X (%s)", pick,
                  flatbed ? "the flatbed: car carrier body" : "the wrecker, lpdfr.ini tow_body = hook");
      }
    }
    else
      game::createVehicle(game::modelKey(m.c_str()), at, heading, &truck);
    if (game::exists(truck))
    {
      fleet::keepRolling(truck);
      core::log("tow: truck %s", m.c_str());
      break;
    }
  }
  if (!game::exists(truck))
  {
    core::log("tow: no tow truck model could be made");
    return false;
  }
  // The trailer, made behind the truck and hitched; not hitched, it's taken away and the truck tows alone. (The
  // flatbed pulls none.)
  for (const std::string& m : g_wantFlatbed ? std::vector<std::string>{} : g_trailerModels)
  {
    Vehicle trailer;
    const float back = game::halfLength(truck, 3.f) + 4.5f;
    if (!game::createVehicle(game::modelKey(m.c_str()), game::offset(truck, 0.f, -back, 0.5f), heading, &trailer))
      continue;
    if (game::hitchTrailer(truck, trailer))
    {
      g_trailer = trailer;
      core::log("tow: trailer %s hitched", m.c_str());
      break;
    }
    core::log("tow: trailer %s would not hitch", m.c_str());
    game::removeVehicle(trailer);
  }
  Ped driver = fleet::spawnPed(kDrivers, game::offset(truck, -2.5f, 0.f, 0.f), heading);
  if (!game::exists(driver))
  {
    core::log("tow: no driver model could be made");
    if (game::exists(g_trailer))
      game::removeVehicle(g_trailer);
    g_trailer = Vehicle{};
    game::removeVehicle(truck);
    return false;
  }
  game::seatIn(driver, truck, -1);
  g_truck = truck;
  g_driver = driver;
  core::log("tow: truck made on the road %.0f m away", game::dist2d(at, around));
  return true;
}

// The truck's place from where the car is now.
Vector3 spotFrom(Vector3 c)
{
  const Drive& g = g_drive;
  return game::vec(c.x + g.dirX * g.past + g.dirY * g.shift, c.y + g.dirY * g.past - g.dirX * g.shift, c.z);
}

bool onTheRoad(Vector3 at, float z)
{
  Vector3 node{};
  return fleet::roadAt(at, &node, nullptr) && game::dist2d(node, at) < 12.f && std::fabs(node.z - z) < 4.f;
}

// How far to the side of the car's line the truck stands when it goes the way (wx, wy) along the car's road: a car
// across the road from the side the truck drives on is loaded from the truck's own side (2 m right of the road's
// middle), any other car from straight ahead of it.
float sideShift(Vector3 c, Vector3 node, float wx, float wy)
{
  const float right = (c.x - node.x) * wy - (c.y - node.y) * wx;
  return right < -2.5f ? 2.f - right : 0.f;
}

// Where the truck stands to load, and the way it faces there. Worked out again while it is more than 35 m off (the
// way it is coming is known for sure only near the end), then kept; it moves with the car all the same.
void placeSpot(double now)
{
  Drive& g = g_drive;
  if (g.spotSet && now < g.spotAt)
    return;
  g.spotAt = now + 0.4;
  const Vector3 c = game::pos(g_target), t = game::pos(g_truck);
  if (!g_wantFlatbed)
  {
    // The wrecker, or a truck with a trailer: just in front of the vehicle, facing its way (further with a trailer,
    // so the trailer ends beside it).
    const Vector3 f = game::offset(g_target, 0.f, 1.f, 0.f);
    g.dirX = f.x - c.x, g.dirY = f.y - c.y;
    g.past = game::exists(g_trailer) ? 4.f : 8.f;
    g.shift = 0.f;
    g.spot = spotFrom(c);
    g.spotSet = true;
    return;
  }
  // The flatbed pulls up past the car, its tail to it, the slope's length and a little more between them: the car
  // is then drawn straight on.
  const float base = game::halfLength(g_target, 2.4f) + 3.8f - kDeckRear;
  const float dx = c.x - t.x, dy = c.y - t.y, len = std::sqrt(dx * dx + dy * dy);
  Vector3 node{};
  float rx = 0.f, ry = 1.f;
  if (!g.lined && len > 1.f && (len > 35.f || !g.spotSet))
  {
    float wx = dx / len, wy = dy / len; // the way it is coming at the car
    bool road = g_roadSpot && roadLine(c, &node, &rx, &ry);
    float shift = 0.f;
    if (road)
    {
      // Along the road's own line. Coming across it (out of a side road, or still streets away): the way it was,
      // and before that the way the traffic goes on the car's side.
      const float dot = wx * rx + wy * ry;
      float sign = 1.f, lx = 0.f, ly = 0.f;
      if (g.onRoad)
      {
        sign = g.dirX * rx + g.dirY * ry >= 0.f ? 1.f : -1.f;
        if (std::fabs(dot) > 0.65f)
          sign = dot > 0.f ? 1.f : -1.f;
      }
      else if (std::fabs(dot) > 0.5f)
        sign = dot > 0.f ? 1.f : -1.f;
      else if (laneWay(g_target, &lx, &ly))
        sign = lx * rx + ly * ry >= 0.f ? 1.f : -1.f;
      wx = rx * sign, wy = ry * sign;
      shift = sideShift(c, node, wx, wy);
      const float on = base + g.further;
      road = onTheRoad(game::vec(c.x + wx * on + wy * shift, c.y + wy * on - wx * shift, c.z), c.z);
    }
    if (!road)
      wx = dx / len, wy = dy / len, shift = 0.f; // no road there (a car park, a dead end): past it the way it comes
    const bool news = !g.spotSet || road != g.onRoad || wx * g.dirX + wy * g.dirY < 0.5f;
    g.dirX = wx, g.dirY = wy, g.shift = shift, g.onRoad = road;
    g.past = base + g.further;
    if (news && g.spotLogs < 6)
    {
      ++g.spotLogs;
      if (road)
        core::log("tow: its place: %.1f m past the car along the road's line, %s (the truck %.0f m off)", g.past,
                  shift > 0.f ? core::fmt("%.1f m to the side: the car is across the road from the truck's side", shift).c_str()
                              : "in line with the car",
                  len);
      else
        core::log("tow: its place: %.1f m past the car the way the truck comes (%s; the truck %.0f m off)", g.past,
                  !g_roadSpot ? "lpdfr.ini tow_road_spot = 0" : "no road's line there to pull up on", len);
    }
  }
  // Came in from beyond its place, nose to the car (the last junction was on that side): its place is the other
  // side of the car then, so it passes the car and stops tail to it.
  if (g.spotSet && g.onRoad && !g.lined && !g.flipped && len <= 35.f)
  {
    const float along = -(dx * g.dirX + dy * g.dirY);
    const Vector3 f = game::offset(g_truck, 0.f, 1.f, 0.f);
    if (along > g.past + 4.f && (f.x - t.x) * g.dirX + (f.y - t.y) * g.dirY < -0.3f)
    {
      g.flipped = true;
      const float wx = -g.dirX, wy = -g.dirY;
      const float shift = roadLine(c, &node, &rx, &ry) ? sideShift(c, node, wx, wy) : 0.f;
      if (onTheRoad(game::vec(c.x + wx * g.past + wy * shift, c.y + wy * g.past - wx * shift, c.z), c.z))
      {
        g.dirX = wx, g.dirY = wy, g.shift = shift;
        core::log("tow: it came in from beyond its place (%.0f m past the car, facing it): its place is the other side "
                  "of the car now, so it passes the car and stops tail to it",
                  along);
      }
    }
  }
  g.spot = spotFrom(c);
  g.spotSet = true;
}

// The heading of the way the truck faces in its place (degrees, as game::heading).
float spotHeading()
{
  return std::atan2(-g_drive.dirX, g_drive.dirY) * 57.2958f;
}

// The middle of the truck's length when its origin is at S (its tail is 5.4 m behind its origin, its nose 3 m ahead).
Vector3 spotMiddle(Vector3 s)
{
  return game::vec(s.x - g_drive.dirX * 1.2f, s.y - g_drive.dirY * 1.2f, s.z);
}

// How many vehicles stand where the truck would stand with its origin at S (not the truck, not the car).
int standingIn(Vector3 s)
{
  const Drive& g = g_drive;
  const Vector3 m = spotMiddle(s);
  auto inside = [&](const Vehicle& v) {
    if (!game::exists(v) || v == g_truck || v == g_trailer || v == g_target || game::speed(v) > 1.f)
      return false;
    const Vector3 p = game::pos(v);
    const float dx = p.x - m.x, dy = p.y - m.y;
    return std::fabs(dx * g.dirX + dy * g.dirY) < 6.3f && std::fabs(dx * g.dirY - dy * g.dirX) < 2.6f &&
           std::fabs(p.z - m.z) < 3.f;
  };
  int n = inside(game::myVehicle()) ? 1 : 0;
  for (const Vehicle& v : game::nearbyVehicles(95.f, 48))
    n += inside(v) ? 1 : 0;
  return n;
}

// Something stands in the truck's place and stays there (it couldn't be cleared: somebody's, or in your view): a
// length further on, if that is free and still on the road. Looked at once a second while the truck is near.
void checkSpot(double now, float d)
{
  Drive& g = g_drive;
  if (now < g.checkAt || !g_wantFlatbed || g.lined || g.spotChecked || d > 80.f)
    return;
  g.checkAt = now + 1.0;
  if (!standingIn(g.spot))
  {
    g.blockedSince = 0;
    return;
  }
  if (g.blockedSince == 0)
    g.blockedSince = now;
  // (With clearing on it is given 5 s to go.)
  if (now - g.blockedSince < (g_clear && clearway::enabled ? 5.0 : 1.0) || d > 60.f)
    return;
  g.spotChecked = true;
  const Vector3 c = game::pos(g_target);
  const Vector3 on = game::vec(g.spot.x + g.dirX * 6.5f, g.spot.y + g.dirY * 6.5f, g.spot.z);
  if (!standingIn(on) && (!g.onRoad || onTheRoad(on, c.z)))
  {
    g.further = 6.5f;
    g.past += 6.5f;
    g.spot = spotFrom(c);
    core::log("tow: a vehicle stands in its place and wasn't cleared (somebody's, or in your view): it pulls up "
              "6.5 m further on, %.1f m past the car",
              g.past);
  }
  else
    core::log("tow: a vehicle stands in its place and wasn't cleared, and so does one further on (or the road ends): "
              "it pulls up where it can");
}

// The way cleared for it: the game's traffic between it and its place, round the car, and what stands in its place.
// While you hold traffic stopped only once it has got stuck (the queue you hold is then what it sits behind).
void clearFor(Vector3 here, float d)
{
  const Drive& g = g_drive;
  if (!g_clear || d > 400.f)
    return;
  const bool held = g_clearHeld && g.wasStuck;
  clearway::routeFor(clearway::kTow, here, g.spot, true, held);
  clearway::spot(clearway::kTow, spotMiddle(g.spot), spotHeading(), 4.3f, 1.7f, d < 90.f, g_clearParkedInView, held);
}

// The way it drives now: with the traffic, and the overtaking style once it has got stuck (the first style once
// more on the third try) or while you hold traffic stopped.
int styleNow()
{
  const int stalls = g_drive.stalls;
  if (stalls == 0 || stalls == 3)
    return scene::trafficStopped() ? g_styleStuck : g_style;
  return g_styleStuck;
}

// Nothing and nobody just behind the truck (you, a car, the car it came for).
bool clearBehind()
{
  const Vector3 back = game::offset(g_truck, 0.f, -8.5f, 0.f); // 3 m behind its tail
  if (game::dist2d(game::pos(game::me()), back) < 5.5f)
    return false;
  auto close = [&](const Vehicle& v) {
    return game::exists(v) && v != g_truck && v != g_trailer && !(v == g_target && g_secured) &&
           game::dist2d(game::pos(v), back) < 5.f;
  };
  for (const Vehicle& v : game::nearbyVehicles(95.f, 48))
    if (close(v))
      return false;
  return !close(game::myVehicle());
}

// Backs the truck up for a second and a half, as Kerosene's Auto Drive backs a stuck car up: the drive task ended
// and the truck's speed set to -3 m/s each frame, stopped at once when something comes up behind. FALSE: not now.
bool startBackUp(double now)
{
  Drive& g = g_drive;
  if (!g_reverse || !game::has(kForwardSpeed) || game::exists(g_trailer) || !clearBehind())
    return false;
  game::clearTasks(g_driver, false);
  g.reverseUntil = now + 1.6;
  g.reverseFrom = game::pos(g_truck);
  ++g.reversed;
  return true;
}

// TRUE while it is backing up (nothing else is asked of the driver then).
bool backingUp(double now)
{
  Drive& g = g_drive;
  if (g.reverseUntil <= 0)
    return false;
  if (now < g.reverseUntil && clearBehind())
  {
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_truck, -3.f, FALSE);
    return true;
  }
  VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_truck, 0.f, FALSE);
  core::log("tow: backed up %.1f m%s", game::dist2d(game::pos(g_truck), g.reverseFrom),
            now < g.reverseUntil ? " (stopped: something came up behind it)" : "");
  g.reverseUntil = 0;
  g.taskedAt = -1e9;
  g_nextTask = now;
  return false;
}

// Straight at a point, no route (the last metres into its place: the road's route ends in the lane).
bool driveStraight(const Ped& driver, const Vehicle& car, Vector3 at, float speed)
{
  // TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT(driver, vehicle, point, speed m/s, radius 2.0, 0, false): as backup's units
  // drive the last stretch in behind your car (VISE drove cars with it in game).
  constexpr uint64_t kStraight = 0x69A0F5D6F7600D04ull;
  if (!game::exists(driver) || !game::exists(car) || !game::has(kStraight))
    return false;
  vh::invoke<void>(kStraight, driver, car, at, speed, 2.0f, 0, FALSE);
  return true;
}

// The drive starts over from where the truck is now (made, or moved).
void startDrive(double now)
{
  Drive& g = g_drive;
  g.setOff = g.progressAt = g.stallAt = now;
  g.best = 1e9f;
  g.stalls = 0;
  g.lined = false;
  g.stoppedSince = 0;
  g.reverseUntil = 0;
  g.waitSaid = false;
  g.spotSet = false;
  placeSpot(now);
  const float d = game::dist2d(game::pos(g_truck), g.spot);
  g.budget = std::max(45.0, double(d) / 8.0 + 25.0);
  g.style = styleNow();
  g.cruise = d > 90.f ? 16.f : d > 40.f ? 11.f : 6.5f;
  game::driveTo(g_driver, g_truck, g.spot, g.cruise, g.style, 3.f);
  g.taskedTo = g.spot;
  g.taskedAt = now;
  g_nextTask = now + 0.5;
}

// Out of other ways. Neither the truck nor its place in your view, and its place free: put in its place. Else, near
// the car: it works from where it stands. Further off: put on a road nearer the car, out of your view (nearer each
// time), to drive the rest; never while you are looking at it, until it is well past its time.
void lastResort(double now, float toCar, double age)
{
  Drive& g = g_drive;
  if (fleet::building(g_truck))
    return; // still taking its parts
  const Vector3 car = game::pos(g_target);
  const bool seen = game::inSight(g_truck);
  float sx = 0, sy = 0;
  if (!seen && toCar < 100.f && !game::screenPos(spotMiddle(g.spot), &sx, &sy) &&
      !game::screenPos(game::vec(g.spot.x, g.spot.y, g.spot.z + 1.5f), &sx, &sy) &&
      game::dist2d(game::pos(game::me()), g.spot) > 12.f && !standingIn(g.spot) && (g.onRoad || onTheRoad(g.spot, car.z)))
  {
    game::teleport(g_truck, game::vec(g.spot.x, g.spot.y, g.spot.z + 0.5f));
    game::setHeading(g_truck, spotHeading());
    ++g.moved;
    core::log("tow: last resort, put in its place out of your view (%d) after %.0f s on the road and %d other tries; it "
              "was %.0f m from the car",
              g.moved, age, g.stalls - 1, toCar);
    return;
  }
  if (toCar < 45.f)
  {
    g.settle = true;
    return;
  }
  // (From here the tries start over if it isn't moved: the overtaking style, backed up, the route again, and back
  // here 27 s on.)
  const bool overdue = age > g.budget + 30.0;
  if (seen && !overdue)
  {
    if (!g.waitSaid)
      core::log("tow: still not getting closer, %.0f m from the car, but in your view: not moved while you watch it "
                "(the other ways again)",
                toCar);
    g.waitSaid = true;
    g.stalls = 0;
    return;
  }
  static const float kLo[] = {45.f, 35.f, 28.f}, kHi[] = {80.f, 60.f, 50.f}, kFromMe[] = {40.f, 35.f, 28.f};
  int step = std::min(g.moved, 2);
  while (step < 2 && toCar <= kHi[step] + 15.f)
    ++step; // nearer than that already: the next ring in
  Vector3 at{};
  float h = 0.f;
  std::string where;
  const bool unseenOnly = !(age > g.budget + 45.0 || g.moved >= 2);
  bool found = toCar > kHi[step] + 15.f && truckSpot(car, kLo[step], kHi[step], kFromMe[step], unseenOnly, &at, &h, &where);
  if (found && game::dist2d(at, car) + 10.f > toCar)
    found = false; // no nearer than it is
  if (found)
  {
    game::teleport(g_truck, game::vec(at.x, at.y, at.z + 0.5f));
    game::setHeading(g_truck, h);
    if (game::has(kForwardSpeed))
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(g_truck, 5.f, FALSE); // rolling, not from a standstill
    ++g.moved;
    core::log("tow: last resort, moved (%d) after %.0f s on the road and %d other tries: to %s", g.moved, age,
              g.stalls - 1, where.c_str());
    startDrive(now);
    return;
  }
  if (age > g.budget + 75.0 && toCar > 95.f)
  {
    // Nowhere out of sight for over a minute past its time: the nearest road, seen or not.
    fleet::bringClose(g_truck, car);
    ++g.moved;
    core::log("tow: last resort, brought close (%d) after %.0f s on the road: no road out of your view was found", g.moved,
              age);
    startDrive(now);
    return;
  }
  if (!g.waitSaid)
    core::log("tow: still not getting closer, %.0f m from the car, and no road nearer it out of your view: the other "
              "ways again",
              toCar);
  g.waitSaid = true;
  g.stalls = 0;
}

// Off with the traffic, steering round what stands in its lane (the overtaking style once it has stood still).
void driveOff(const Ped& driver)
{
  game::resumeDriving(driver, g_truck);
  offroad::seeOff("tow truck", driver, g_truck, 13.f, g_leaveStalls > 0 ? g_styleStuck : g_style); // (off the road: back to it first)
  g_signalOff = core::now() + 4.0;
}
}

// (Not while an empty one drives away, sent back or without the car: you can call the next.)
bool busy()
{
  return g_stage != Stage::None && !(g_stage == Stage::Leaving && !game::exists(g_target));
}

Vehicle target()
{
  return g_stage != Stage::None && game::exists(g_target) ? g_target : Vehicle{};
}

namespace
{
// What the deck can't carry stays (a bus, a lorry, a trailer): over 7.5 m. (loadSettings first.)
bool tooLong(const Vehicle& v)
{
  return g_body != "hook" && g_trailerModels.empty() && 2.f * game::halfLength(v, 2.4f) > 7.5f;
}

// Whether a truck can come for this one; you're told when not.
bool can(const Vehicle& v)
{
  const char* why = !duty::on() ? "Go on duty first."
                    : busy()    ? "A tow truck is already on its way."
                    : !game::exists(v) || !game::isVehicle(v)
                        ? "Look at the vehicle to tow (within 30 m), then call the tow truck."
                        : keptFromTow(v);
  if (!why)
  {
    loadSettings();
    if (tooLong(v))
    {
      core::log("tow: %s is %.1f m long: too long for the flatbed", carlook::describe(v).c_str(), 2.f * game::halfLength(v, 2.4f));
      why = "That vehicle is too long for the flatbed.";
    }
  }
  if (why)
    core::notify("%s", why);
  return !why;
}
} // namespace

void request(const Vehicle& v)
{
  if (!can(v))
    return;
  if (g_stage != Stage::None)
    release(); // (the last one, on its way home with nothing on it)
  g_target = v;
  g_swaps = 0;
  g_calledOff = false;
  g_cancelAsked = -1e9;
  // Kept from here on: making the truck waits for its models, and the game could take the car away meanwhile. (Given
  // back when no truck comes, unless it was somebody's already.)
  constexpr uint64_t kIsMission = 0xB24B442EEC7E6F09ull;
  const bool wasKept = !game::has(kIsMission) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(v);
  game::keep(g_target);
  if (!dispatchTruck())
  {
    if (!wasKept)
      game::release(g_target);
    g_target = Vehicle{};
    core::notify("Dispatch: no tow truck available right now.");
    radio::say(core::fmt("%s, negative, no tow available at this time.", radio::callsignSpoken().c_str()));
    return;
  }
  g_targetBlip = game::blipAdd(game::pos(g_target), "blip_style_objective_minor", "blip_car");
  radio::chirp();
  const int minutes = std::max(1, int(game::distTo(g_truck) / 600.f));
  radio::say(core::fmt("Copy %s, tow truck en route to %s, E T A %d minute%s.", radio::callsignSpoken().c_str(),
                       radio::district(game::pos(g_target)).c_str(), minutes, minutes == 1 ? "" : "s"),
             true);
}

bool dispatchTruck()
{
  if (!spawnTruck(g_target))
    return false;
  const double now = core::now();
  game::keep(g_truck);
  if (game::exists(g_trailer))
    game::keep(g_trailer);
  game::keep(g_driver);
  game::claim(g_driver);
  game::ignoreWorld(g_driver, true);
  g_blip = game::blipAdd(game::pos(g_truck), "blip_style_friendly", "blip_car");
  game::blipColour(g_blip, {"color_orange", "color_yellow"}); // tow truck: orange
  game::blipScale(g_blip, 1.3f);
  g_requestedAt = now;
  g_leaveStalls = 0;
  g_walkBack = 0;
  setStage(Stage::Driving, now, 600.0);
  g_drive = Drive{};
  g_off = offroad::Ride{};
  clearway::summary(clearway::kTow); // (what was counted for the last truck is not this one's)
  startDrive(now);
  core::log("tow: setting off: %.0f m to its place, %.0f s allowed before it counts as late, driving style %08X%s, "
            "traffic in its way %s",
            game::dist2d(game::pos(g_truck), g_drive.spot), g_drive.budget, unsigned(g_drive.style),
            scene::trafficStopped() ? " (the overtaking one: you hold traffic stopped)" : " (with the traffic, steering round)",
            !g_clear ? "left alone (lpdfr.ini tow_clear_traffic = 0)"
                     : !clearway::enabled ? "left alone (Clear traffic for units is off)" : "cleared out of your view");
  return true;
}

void call(const Vehicle& v)
{
  if (can(v)) // (before the radio: nobody waits for a no)
    radio::call("I need a tow truck at my location.", [v] { request(v); });
}

// Until the car starts up the ramps. (Not in the first two seconds: the row to cancel stands where the one to call was.)
bool canCancel()
{
  const double now = core::now();
  return (g_stage == Stage::Driving || g_stage == Stage::Walking || g_stage == Stage::Hooking || g_stage == Stage::Boarding) && game::exists(g_target) &&
         !g_calledOff && now - g_requestedAt > 2.0 && now - g_cancelAsked > 15.0;
}

void cancel()
{
  if (!canCancel())
    return;
  g_cancelAsked = core::now();
  radio::call("cancel that tow.", [] {
    if (g_stage == Stage::Driving || g_stage == Stage::Walking || g_stage == Stage::Hooking || g_stage == Stage::Boarding)
    {
      g_calledOff = true; // (tick sends it back)
      radio::say(core::fmt("Copy %s, tow is cancelled.", radio::callsignSpoken().c_str()), true);
    }
    else if (busy())
      core::notify("Too late to cancel: the vehicle is on the truck.");
  });
}

void requestLooking()
{
  if (game::inVehicle(game::me()))
    return core::notify("Get out and look at the vehicle to tow.");
  request(lookedAtVehicle());
}

void openPicker()
{
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your car first, then call the tow truck.");
  if (busy())
    return core::notify("A tow truck is already on its way.");
  loadSettings();
  const Vehicle looked = lookedAtVehicle();
  std::vector<std::pair<float, Vehicle>> found;
  for (const Vehicle& v : game::nearbyVehicles(45.f, 32))
    if (towable(v))
    {
      // The one you're looking at first, then the cars of people you stopped, then the nearest.
      float key = game::distTo(v);
      if (v == looked)
        key -= 1000.f;
      else if (contacts::ownerOf(v).valid())
        key -= 500.f;
      found.push_back({key, v});
    }
  std::sort(found.begin(), found.end(), [](const std::pair<float, Vehicle>& a, const std::pair<float, Vehicle>& b) {
    return a.first < b.first;
  });
  if (found.size() > 9)
    found.resize(9);
  if (found.empty())
    return core::notify("No vehicle to tow within 45 m (police cars and your own can't be towed).");
  g_pick.clear();
  for (const auto& f : found)
    g_pick.push_back({f.second, carlook::describe(f.second), tooLong(f.second)});
  ui::push({kPickTitle, [](ui::Items& items) {
              // One row per car (no headers, so the highlighted row is the car marked on screen), its distance and
              // where it is on the right.
              for (size_t i = 0; i < g_pick.size(); ++i)
              {
                const Vehicle v = g_pick[i].car;
                const bool stays = g_pick[i].tooLong;
                const std::string label = core::fmt("%d   ", int(i) + 1) + nameOf(g_pick[i], "Vehicle");
                ui::Item it = ui::action(label, "The highlighted car is marked on screen. Select it and a tow truck "
                                                "comes and takes it away.",
                                         [v, stays] {
                                           if (stays)
                                             return core::notify("That vehicle is too long for the flatbed.");
                                           g_pick.clear();
                                           ui::close();
                                           call(v);
                                         });
                it.value = [v, stays] {
                  return stays ? std::string("too long for the flatbed") : core::distance(game::distTo(v)) + "  " + whereFromMe(v);
                };
                items.push_back(it);
              }
            }});
}

void tick(double now)
{
  drawPicker();
  // (Nothing of LPDFR runs while the game is paused: those minutes don't count, or the car would be put straight on the deck and
  // the driver in his seat before your eyes when you come back.)
  if (const double gap = now - g_ticked; gap > 1.0)
  {
    g_deadline += gap, g_stageStart += gap, g_load.start += gap;
    if (g_walkBack > 0)
      g_walkBack += gap;
  }
  g_ticked = now;
  tickOff(now);
  // You're in the truck: it is yours, and nothing here drives or moves it any more.
  if (g_stage != Stage::None && game::exists(g_truck) && game::myVehicle() == g_truck)
  {
    core::log("tow: you took the tow truck: the tow is off");
    core::notify(g_stage == Stage::Leaving ? "You took the tow truck." : "Tow cancelled: you took the tow truck.");
    release();
    return;
  }
  checkTruck(now);
  if (g_stage == Stage::None)
    return;
  tickRamps(now);
  if ((g_load.on || g_secured) && game::attached(g_target) && game::exists(g_truck)) // up there: not solid to the truck (this frame)
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_target, g_truck, TRUE);
  if (!game::exists(g_truck) || !game::exists(g_driver) || game::dead(g_driver))
  {
    if (g_stage != Stage::Leaving)
      core::notify("Dispatch: the tow truck can't make it.");
    release();
    return;
  }
  // (Once it's leaving, the car is its business: the game may well delete it on the way.)
  // Somebody at the wheel again before it's loaded (the driver was let go and got back in): it isn't dragged off with them.
  // (Whoever sat in it when the loading began is given time to get out.)
  bool driven = false;
  if ((g_stage == Stage::Driving || g_stage == Stage::Walking || g_stage == Stage::Hooking ||
       (g_stage == Stage::Boarding && now - g_stageStart > 8.0) ||
       (g_stage == Stage::Loading && now - g_load.start > 8.0)) && game::exists(g_target))
  {
    const Ped at = game::driverOf(g_target);
    driven = game::exists(at) && !(at == g_driver) && !game::dead(at) && !game::isPlayer(at) && !contacts::inCustody(at);
  }
  // (You in it, that is at any time: also on the deck while the truck pulls away.)
  const bool yours = game::exists(g_target) && game::myVehicle() == g_target;
  const bool calledOff = g_calledOff && (g_stage == Stage::Driving || g_stage == Stage::Walking || g_stage == Stage::Hooking || g_stage == Stage::Boarding);
  g_calledOff = false;
  if (yours || calledOff || (g_stage != Stage::Leaving && (!game::exists(g_target) || driven)))
  {
    if (!calledOff) // (dispatch has said that)
      core::notify(!game::exists(g_target) ? "Tow cancelled: the vehicle is gone."
                   : yours                 ? "Tow cancelled: you took the vehicle."
                                           : "Tow cancelled: someone is at the wheel of the vehicle again.");
    core::log("tow: cancelled (%s)", calledOff                 ? "you called it off"
                                     : !game::exists(g_target) ? "the car is gone"
                                     : driven                  ? "a driver is in the car again"
                                                               : "you took the car");
    game::blipRemove(g_targetBlip);
    g_drive.reverseUntil = 0;
    // Out at the car: he walks back and gets in first (he was sent off on foot, then put in the cab before your eyes).
    const bool inCab = atWheel(g_truck);
    if (inCab && g_ramps.out <= 0.f)
      driveOff(g_driver);
    else
    {
      if (!inCab)
      {
        game::clearTasks(g_driver, false);
        game::enterVehicle(g_driver, g_truck, -1, 1.f);
      }
      g_walkBack = now + 30.0; // (and until the ramps are in)
    }
    // Already up there, or hooked up (the truck was pulling away): let it go first, or you'd ride off on the truck.
    if (game::exists(g_target))
    {
      letDown();
      if (!calledOff || !contacts::ownerOf(g_target).valid()) // (still kept for somebody you have there: stays so)
        game::release(g_target);
    }
    resetLoad();
    g_secured = false;
    g_target = Vehicle{};
    setStage(Stage::Leaving, now, 40.0);
    g_leaveFrom = game::pos(g_truck);
  }
  game::blipMove(g_blip, game::pos(g_truck));
  if (g_targetBlip && game::exists(g_target))
    game::blipMove(g_targetBlip, game::pos(g_target));
  const Ped driver = g_driver;

  switch (g_stage)
  {
  case Stage::Driving:
  {
    Drive& g = g_drive;
    placeSpot(now);
    const Vector3 here = game::pos(g_truck), car = game::pos(g_target);
    // The car stands off the road: by the road to where a way in leaves it, then steered along that, tail to the car.
    // Beside a road: only when the truck drives on past its place.
    offroad::Does off = offroad::Does::Not;
    if (g.reverseUntil <= 0 && !g.lined && (!g.onRoad || g_off.way.busy() || game::dist2d(here, car) > g.past + 20.f))
    {
      offroad::Where w;
      w.at = car;
      w.ring = g_wantFlatbed ? 14.f : 9.f;
      w.tow = g_wantFlatbed;
      w.past = game::halfLength(g_target, 2.4f) + 3.8f - kDeckRear;
      w.truck = true;
      Vector3 by{};
      off = offroad::drive(g_off, "tow truck", driver, g_truck, w, 6.f, now, &by);
      if (off == offroad::Does::Road)
        g.spot = by;
      else if (off == offroad::Does::Not && g_off.off)
      {
        Vector3 node{};
        if (fleet::roadAt(car, &node, nullptr))
          g.spot = node; // no way in: as near as the road goes
      }
      else if (off == offroad::Does::There)
      {
        // Its place is where it stands: it is loaded from there.
        const float x = here.x - car.x, y = here.y - car.y, l = std::max(1.f, std::sqrt(x * x + y * y));
        g.dirX = x / l, g.dirY = y / l, g.past = l, g.shift = 0.f, g.onRoad = false;
        g.spot = here;
      }
    }
    const bool offWay = off == offroad::Does::Driving || off == offroad::Does::Road;
    if ((off == offroad::Does::Road) != g.byRoad)
      g.byRoad = !g.byRoad, g.best = 1e9f, g.progressAt = now; // measured to somewhere else now
    const float d = game::dist2d(here, g.spot), toCar = game::dist2d(here, car);
    const float along = (here.x - car.x) * g.dirX + (here.y - car.y) * g.dirY; // how far past the car it is
    const float carHalf = game::halfLength(g_target, 2.4f);
    if (d < g.best - 8.f)
      g.best = d, g.progressAt = now;
    const double age = now - g.setOff, idle = now - g.progressAt;
    if (!game::stopped(g_truck))
      g.stoppedSince = 0;
    else if (g.stoppedSince == 0)
      g.stoppedSince = now;
    const double stood = g.stoppedSince > 0 ? now - g.stoppedSince : 0.0;
    clearFor(here, d);
    if (backingUp(now))
      break;
    if (off == offroad::Does::Driving && now - g_requestedAt < 420.0)
    {
      g.progressAt = g.stallAt = now, g.best = 1e9f, g.taskedAt = -1e9, g.stoppedSince = 0;
      g_nextTask = now;
      break;
    }
    if (!offWay && !g_off.off)
      checkSpot(now, d);

    // ---- There? ----
    // (The flatbed passes the car to pull up beyond it: a stop short of the car counts only once another way round
    // has been tried and given 5 s.)
    const bool past = !g_wantFlatbed || along > carHalf + 3.f;
    const char* how = nullptr;
    if (off == offroad::Does::There)
      how = "in its place off the road";
    else if (off == offroad::Does::Road && now - g_requestedAt < 300.0)
      ; // (at the roadside where its way in begins)
    else if (d < (!g_wantFlatbed ? 6.f : g.lined ? 2.2f : 3.5f))
      how = g_off.off && !offWay ? "as near as the road goes: no way in to the car" : "in its place";
    else if (g.lined && along > g.past - 1.f)
      how = "level with its place";
    else if (g.lined && stood > 2.0 && now - g.linedAt > 3.0)
      how = "stopped past the car, short of its place";
    else if (!g_wantFlatbed && toCar < 18.f && stood > 0.0)
      how = "stopped by the car";
    else if (toCar < 22.f && stood > 5.0 && (past || (g.stalls > 0 && now - g.stallAt > 5.0)))
      how = past ? "stopped past the car" : "as near as it can get: something it can't pass is in its way";
    else if (g.settle)
      how = "out of ways to get nearer: it works from where it stands";
    else if (now - g_requestedAt > 300.0 && now > g.lastCall)
    {
      // Five minutes: if it is still far off it is brought close whatever you see, given 45 s more, and then works
      // from where it stands. A tow always finishes.
      if (toCar > 60.f && g.lastCall == 0 && !fleet::building(g_truck))
      {
        fleet::bringClose(g_truck, car);
        ++g.moved;
        core::log("tow: out of time %.0f m from the car: brought close (%d), 45 s more", toCar, g.moved);
        startDrive(now);
        g.lastCall = now + 45.0;
        break;
      }
      how = "out of time: it works from where it stands";
    }
    if (how)
    {
      game::haltVehicle(g_truck, driver);
      game::indicators(g_truck, true, true); // hazards while working
      game::leaveVehicle(driver);
      setStage(Stage::Walking, now, 15.0);
      if (g_wantFlatbed && g_loadAnim && g_bedKind != Bed::Other && !game::exists(g_trailer))
        makeRamps();
      core::notify("The tow truck has arrived.");
      const Vector3 f = game::offset(g_truck, 0.f, 1.f, 0.f);
      const float facing = std::max(-1.f, std::min(1.f, (f.x - here.x) * g.dirX + (f.y - here.y) * g.dirY));
      core::log("tow: arrived and positioned %.0f s after the call (%.0f s since it last set off): %s; %.1f m from its "
                "place, %.1f m %s the car, %.0f deg off the line it should stand on (%s), tail to the car %s; re-pathed "
                "%d time(s), backed up %d, moved %d; %s",
                now - g_requestedAt, age, how, d, std::fabs(along), along >= 0.f ? "past" : "short of",
                std::acos(facing) * 57.2958f, g.onRoad ? "the road's" : "the way it came",
                along > carHalf && facing > 0.3f ? "yes" : "no", g.repaths, g.reversed, g.moved,
                clearway::summary(clearway::kTow).c_str());
      break;
    }

    // ---- Stuck? ----
    // No nearer for 9 s (near the car, where metres no longer tell: standing still for 6 s), or past its time and
    // no nearer for 5 s: the next thing is tried, 9 s apart.
    const bool noGain = d >= 30.f ? idle > 9.0 : stood > 6.0;
    const bool late = age > g.budget && idle > 5.0;
    if ((noGain || late) && !g.lined && now - g.stallAt > 9.0)
    {
      g.stallAt = now;
      ++g.stalls;
      g.wasStuck = true;
      if (age > g.budget + 30.0 && g.stalls < 4)
        g.stalls = 4; // half a minute past its time: no more tries first
      const float speed = game::speed(g_truck);
      const std::string where = core::fmt("%.0f m from its place, speed %.1f, %.0f s without getting nearer, %.0f s of "
                                          "%.0f on the road",
                                          d, speed, idle, age, g.budget);
      g.taskedAt = -1e9; // the route afresh, whatever is done
      g_nextTask = now;
      if (g.stalls == 2 && speed < 1.f && startBackUp(now))
      {
        core::log("tow: stuck (%s): backing up, then the route again", where.c_str());
        break;
      }
      if (g.stalls < 4)
      {
        ++g.repaths;
        core::log("tow: stuck (%s): re-pathing with driving style %08X%s", where.c_str(), unsigned(styleNow()),
                  g.stalls != 2 ? "" : g_reverse ? " (not backed up: moving, or no room behind it)" : " (lpdfr.ini tow_reverse = 0)");
      }
      else
        lastResort(now, toCar, age);
      break;
    }

    // ---- Driving ----
    if (now < g_nextTask)
      break;
    const int style = styleNow();
    if (g_wantFlatbed && !g.lined && !g_off.off && !offWay && along > carHalf + 3.f && d < 18.f)
    {
      g.lined = true;
      g.linedAt = now;
      g.linedTaskAt = 0;
      core::log("tow: past the car (%.1f m), %.1f m from its place: the last stretch straight in", along, d);
    }
    else if (g.lined && (d > 30.f || along < carHalf))
      g.lined = false, g.taskedAt = -1e9; // the car was moved: by the road again
    if (g.lined)
    {
      if (now - g.linedTaskAt > 0.9)
      {
        g.linedTaskAt = now;
        const float speed = std::max(2.f, std::min(4.5f, d * 0.5f));
        // Something standing in its place: the road-driving task, which stops for cars. Otherwise straight in.
        if (standingIn(g.spot) || !driveStraight(driver, g_truck, g.spot, speed))
          game::driveTo(driver, g_truck, g.spot, std::min(speed, 4.f), style, 1.5f);
      }
      g_nextTask = now + 0.3;
      break;
    }
    // By the road, slower as it nears. The drive task is given again only when it's needed (every new one makes the
    // driver work the route out again from where it is): its place moved, another speed, another style, or stuck.
    const float band = d > 90.f ? 16.f : d > 40.f ? 11.f : 6.5f;
    const float want = g.cruise > 0.f && band > g.cruise && now - g.taskedAt < 20.0 ? g.cruise : band;
    const float shifted = game::dist2d(g.taskedTo, g.spot);
    if (now - g.taskedAt > 20.0 || shifted > 15.f || (shifted > 4.f && now - g.taskedAt > 5.0) ||
        std::fabs(want - g.cruise) > 0.5f || style != g.style)
    {
      game::driveTo(driver, g_truck, g.spot, want, style, 3.f);
      g.taskedTo = g.spot;
      g.taskedAt = now;
      g.cruise = want;
      g.style = style;
    }
    g_nextTask = now + 0.5;
    break;
  }
  case Stage::Walking:
    if (now >= g_nextTask && !game::inVehicle(driver))
    {
      game::goTo(driver, g_target, 2.0f, 1.f);
      g_nextTask = now + 3.0;
    }
    if ((!game::inVehicle(driver) && game::dist(game::pos(driver), game::pos(g_target)) < 3.5f) || now >= g_deadline)
    {
      game::clearTasks(driver, false);
      setStage(Stage::Hooking, now, canDriveIt() ? 2.5 : 5.0);
    }
    break;
  case Stage::Hooking:
    if (now >= g_deadline)
    {
      // The vehicle's people (none at the wheel by now) get out before it goes up.
      // (Looked for round the car, not you: you may be 40 m off.)
      for (const Ped& p : game::nearbyPeds(game::distTo(g_target) + 8.f, 48))
        if (game::inVehicle(p) && game::vehicleOf(p) == g_target && !game::isPlayer(p))
          game::leaveVehicle(p);
      if (g_wantFlatbed && g_bedKind != Bed::Other && !game::exists(g_trailer))
      {
        g_seatedAt = 0;
        if (canDriveIt())
        {
          setStage(Stage::Boarding, now, 14.0);
          break;
        }
        // The line is on: the driver goes to the truck's side while the car comes up.
        startLoad(now);
        setStage(Stage::Loading, now, 100.0);
        break;
      }
      hookUp();
      game::enterVehicle(driver, g_truck, -1, 1.f);
      setStage(Stage::Back, now, 12.0);
    }
    break;
  case Stage::Boarding:
    if (tickBoarding(now))
    {
      startLoad(now);
      setStage(Stage::Loading, now, 100.0);
    }
    break;
  case Stage::Loading:
    if (now >= g_deadline && g_load.on)
    {
      core::log("tow: loading took too long: put straight on the deck");
      g_load.straight = true;
    }
    tendWinch(driver, now);
    if (tickLoad(now))
    {
      if (game::inVehicle(driver)) // in the car: out of it first
      {
        game::engine(g_target, false);
        setStage(Stage::Back, now, 45.0);
        g_nextTask = now + 1.0;
        g_outAt = 0;
        g_climbs = true;
        break;
      }
      g_climbs = false;
      game::clearTasks(driver, false);
      game::enterVehicle(driver, g_truck, -1, 1.f);
      setStage(Stage::Back, now, 14.0);
    }
    break;
  case Stage::Back:
    if (g_climbs)
    {
      const bool inside = game::inVehicle(driver) && game::vehicleOf(driver) == g_target;
      if (inside && now - g_stageStart < 20.0)
      {
        if (now >= g_nextTask)
          game::leaveVehicle(driver), g_nextTask = now + 5.0;
        break;
      }
      if (inside)
        core::log("tow: the driver can't get out of the car up there: put in the cab");
      else
      {
        // Down from the deck, and on his feet, before he walks to the cab.
        if (g_outAt == 0)
          g_outAt = now;
        if (now - g_outAt < 0.8 || (game::ragdoll(driver) && now - g_outAt < 5.0))
          break;
        core::log("tow: the driver is out of the car %.1f s after it was up, %.1f m from the truck", now - g_stageStart, game::dist2d(game::pos(driver), game::pos(g_truck)));
        game::clearTasks(driver, false);
        game::enterVehicle(driver, g_truck, -1, 1.f);
      }
      g_climbs = false;
      g_stageStart = now;
      g_deadline = inside ? now : now + 14.0;
    }
    if ((game::inVehicle(driver) && game::vehicleOf(driver) == g_truck && g_ramps.out <= 0.f) || now >= g_deadline)
    {
      if (!game::inVehicle(driver) && game::inSight(driver) && now - g_stageStart < 40.0)
      {
        // Not at the wheel yet with you watching: told to get in once more before he is put there.
        game::enterVehicle(driver, g_truck, -1, 1.f);
        g_deadline = now + 10.0;
        break;
      }
      if (!atWheel(g_truck))
        game::seatIn(driver, g_truck, -1);
      game::indicators(g_truck, false, false);
      g_leaveStalls = 0;
      g_drive.reverseUntil = 0;
      driveOff(driver);
      g_leaveFrom = game::pos(g_truck);
      game::blipRemove(g_targetBlip);
      setStage(Stage::Leaving, now, 60.0);
      if (!game::attached(g_target))
      {
        // It never got fixed to the truck: it stays here, and nobody says otherwise.
        core::log("tow: the car isn't fixed to the truck: the truck leaves without it");
        core::notify("The tow truck couldn't load the vehicle and is leaving without it.");
        game::release(g_target);
        g_target = Vehicle{};
        g_secured = false;
        break;
      }
      core::log("tow: leaving with the car %.0f s after the call (on the deck %d), driving style %08X", now - g_requestedAt,
                g_secured ? 1 : 0, unsigned(g_style));
      radio::unit("Tow truck", "Tow is loaded up and clear of the scene.");
    }
    break;
  case Stage::Leaving:
  {
    // Gone once it is well away and you can't see it (or, a minute on, as soon as you can't; 3 minutes on, anyway).
    const float gone = game::dist(game::pos(g_truck), g_leaveFrom);
    const bool away = gone > 150.f || game::distTo(g_truck) > 170.f, seen = inView();
    if ((away && !seen) || (now >= g_deadline && !seen) || now >= g_deadline + 120.0)
    {
      core::log("tow: gone %.0f s after it left, %.0f m down the road and %.0f m from you, %s; the whole job took %.0f s",
                now - g_stageStart, gone, game::distTo(g_truck), seen ? "in your view (out of time)" : "out of sight",
                now - g_requestedAt);
      release();
      break;
    }
    if (g_walkBack > 0)
    {
      const bool in = game::inVehicle(driver) && game::vehicleOf(driver) == g_truck;
      if ((!in || g_ramps.out > 0.f) && now < g_walkBack)
        break;
      if (!in && game::inSight(driver))
      {
        release(); // (never put there before your eyes: he goes on trying, and the truck is the world's)
        break;
      }
      if (!in)
        game::seatIn(driver, g_truck, -1);
      g_walkBack = 0;
      driveOff(driver);
      setStage(Stage::Leaving, now, 40.0);
      break;
    }
    if (g_signalOff > 0 && now >= g_signalOff)
    {
      g_signalOff = 0;
      game::indicators(g_truck, false, false);
    }
    if (backingUp(now))
      break;
    if (offroad::leaving(g_truck))
    {
      g_nextTask = now + 3.0; // off the road: steered back to it first
      break;
    }
    // The lane ahead of it kept clear for the first half minute (out of your view, as ever).
    if (g_clear && now - g_stageStart < 30.0)
      clearway::routeFor(clearway::kTow, game::pos(g_truck), game::offset(g_truck, 0.f, 45.f, 0.f), false, false);
    if (now >= g_nextTask && game::speed(g_truck) < 1.f && now - g_stageStart > 3.0)
    {
      if (!(game::inVehicle(driver) && game::vehicleOf(driver) == g_truck))
        game::seatIn(driver, g_truck, -1);
      // Standing still: off again with the overtaking style; the second time backed up first.
      ++g_leaveStalls;
      g_nextTask = now + 4.0;
      if (g_leaveStalls == 2 && startBackUp(now))
      {
        core::log("tow: stuck on its way out (%.0f m from where it loaded): backing up, then off again", gone);
        break;
      }
      if (g_leaveStalls <= 3)
        core::log("tow: standing still on its way out (%.0f m from where it loaded): sent off again with driving style "
                  "%08X",
                  gone, unsigned(g_styleStuck));
      driveOff(driver);
    }
    break;
  }
  case Stage::None:
    break;
  }
}

void clear()
{
  if (g_stage != Stage::None)
    release();
  // One that was let go and stands in the truck still: when LPDFR stops here (a reload) nobody sees to the two any more, and
  // solid all at once it would be flung out. (Off duty tickOff goes on, until it is clear.)
  if (game::exists(g_offCar) && game::exists(g_offTruck))
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_offCar, g_offTruck, FALSE);
}

std::string hudLine()
{
  switch (g_stage)
  {
  case Stage::Driving:
    return "Tow truck " + core::distance(game::exists(g_truck) ? game::distTo(g_truck) : 0.f);
  case Stage::Walking:
  case Stage::Hooking:
    return "Tow truck hooking up";
  case Stage::Boarding:
  case Stage::Loading:
  case Stage::Back:
    return "Tow truck loading";
  case Stage::Leaving:
  case Stage::None:
    break;
  }
  return std::string();
}
}
