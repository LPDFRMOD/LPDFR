// Tow: a flatbed comes for a vehicle (picked from the cars around you, or a stopped driver's), the driver gets out,
// the car is drawn up onto the deck and the truck takes it away. The flatbed is the game's Yankee ("towtruck") with
// its car carrier body (see "The flatbed" below). lpdfr.ini tow_body = hook brings the Yankee as the wrecker instead,
// the car hung behind it nose up; tow_truck_model and tow_trailer_model another truck, with a car trailer. The unit
// is made out of sight on a road near the vehicle; every step has a time limit, so a tow always finishes.
#include "police.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include "radio.h"
#include "fleet.h"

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
  Loading, // the car is drawn up onto the deck
  Back,    // ... and gets back in
  Leaving  // tows it away
};

// "towtruck" is the Yankee: the flatbed, or with tow_body = hook the wrecker (or the look saved under Tow truck).
const char* const kTruckDefault = "towtruck";
const char* const kTrailerDefault = "none";
const std::vector<std::string> kDrivers = {"s_m_x_aa_constructionworker_00", "s_m_x_aa_factoryworker_00",
                                           "s_m_x_aa_dockworker_00", "s_m_x_aa_construction_uniform_mixed_mid_00"};
constexpr double kDriveLimit = 100.0; // not there by then: brought in close

Stage g_stage = Stage::None;
Ped g_driver;
Vehicle g_truck, g_trailer, g_target;
int g_blip = 0, g_targetBlip = 0;
double g_deadline = 0, g_nextTask = 0, g_stageStart = 0, g_requestedAt = 0, g_progressAt = 0;
float g_bestDistance = 1e9f;
Vector3 g_leaveFrom{};
float g_goalX = 0.f, g_goalY = 1.f; // the way the truck came at the car (it pulls up past it)
bool g_goalSet = false;
bool g_secured = false; // the car is on the deck (it goes with the truck)
double g_stoppedSince = 0;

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
  loadFlatbedSettings(ini);
}

void resetLoad(); // loading stops; the truck's own preset number goes back to the game
bool loadedOn();  // the car was put on the deck

void release()
{
  game::blipRemove(g_blip);
  game::blipRemove(g_targetBlip);
  game::unclaim(g_driver);
  const bool playerInTruck = game::exists(g_truck) && game::myVehicle() == g_truck;
  resetLoad();
  if (!playerInTruck)
  {
    if (game::attached(g_target) || loadedOn())
      game::removeVehicle(g_target); // it went with the truck
    game::removePed(g_driver);
    game::removeVehicle(g_trailer);
    game::removeVehicle(g_truck);
  }
  else
  {
    game::detach(g_target);
    if (game::exists(g_driver))
    {
      game::ignoreWorld(g_driver, false);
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

std::vector<Vehicle> g_pick; // the cars on the "Tow which vehicle?" page, numbered on screen while it's open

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
    const Vehicle v = g_pick[i];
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
    const Ped owner = contacts::ownerOf(v);
    const std::string label = "TOW  \xC2\xB7  " + (owner.valid() ? persona::name(owner) + "'s car" : std::string("This vehicle")) +
                              core::fmt("  \xC2\xB7  %.0f m", game::distTo(v));
    const float cw = getTextWidth(label.c_str(), 0.016f) + 0.018f, cx = (x0 + x1) * 0.5f, cy = y0 - 0.036f;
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
  float z = 0.f;
  std::memcpy(&z, end + 8, 4);
  return z - game::pos(truck).z;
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
// the truck does) and pitched PITCH degrees about its own axle line (nose up > 0, as game::attach).
void fixTo(const Vehicle& car, const Vehicle& truck, Vector3 at, float pitch, float yaw, bool fresh)
{
  if (fresh)
  {
    if (ENTITY::IS_ENTITY_ATTACHED(car))
      ENTITY::DETACH_ENTITY(car, TRUE, TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(car, truck, FALSE);
  }
  ENTITY::ATTACH_ENTITY_TO_ENTITY(car, truck, 0, at, game::vec(game::degreesToRot(pitch), 0.f, game::degreesToRot(yaw)),
                                  FALSE, FALSE, FALSE, FALSE, 2);
}

// Loading: the winch line drags the car along the ground to behind the truck, in line with it (round the truck's
// side if it's beside or ahead of it), then draws it up a slope onto the deck, the end nearest the cab first, the
// car level again once both axles are on, in the middle of the deck. The car is fixed to the truck all along and its
// place moved a little every frame.
struct Load
{
  bool on = false;
  int phase = 0; // 1 dragged behind the truck, 2 drawn up, 3 on the deck
  double start = 0, dur = 0;
  std::vector<Vector3> path; // the drag, in the truck's frame
  float pathLen = 0.f;
  float yaw0 = 0.f, yaw1 = 0.f;         // to the truck, degrees
  float bottom = 0.6f, mid = 0.f;       // the car's origin above its wheels; its middle ahead of its origin
  float len = 4.8f, wb = 2.8f;          // its length; between its axles
  float lead0 = 0.f, lead1 = 0.f;       // the leading axle's y at the start and the end of the climb
  float ground = kGroundZ, run = 3.2f;  // under the car; the slope's length
  Deck deck{kDeckZ, kDeckFront, kDeckRear, kGroundZ, false};
  Vector3 want{}, first{};              // where the car was put last frame, and at the start (world)
  bool wantSet = false, reattach = false, tracked = false;
  float worst = 0.f;
};
Load g_load;

float smooth(float s)
{
  s = std::max(0.f, std::min(1.f, s));
  return s * s * (3.f - 2.f * s);
}

// The car's place and pitch with its leading axle at y (truck frame) on the ground, the slope or the deck.
void climbPose(const Load& l, float y, Vector3* at, float* pitch)
{
  const float top = l.deck.rear, foot = top - l.run;
  auto h = [&](float v) {
    if (v >= top)
      return l.deck.z;
    if (v <= foot)
      return l.ground;
    return l.ground + (l.deck.z - l.ground) * (v - foot) / l.run;
  };
  float p = std::atan2(h(y) - h(y - l.wb), l.wb);
  const float yt = y - l.wb * std::cos(p);
  p = std::atan2(h(y) - h(yt), std::max(0.1f, y - yt));
  // The middle of the car: between its axles, its origin's height above them along its own up.
  float cy = (y + yt) * 0.5f - std::sin(p) * l.bottom, cz = (h(y) + h(yt)) * 0.5f + std::cos(p) * l.bottom;
  // Its origin: MID behind its middle along its own forward (which is away from the cab when it goes on backwards).
  const float sgn = std::fabs(l.yaw1) < 90.f ? 1.f : -1.f;
  cy -= sgn * l.mid * std::cos(p);
  cz -= sgn * l.mid * std::sin(p);
  *at = game::vec(0.f, cy, cz);
  *pitch = g_loadTilt ? sgn * p * 57.2958f : 0.f;
}

void startLoad(double now)
{
  Load l;
  l.deck = measureDeck(g_truck);
  Vector3 cMin{}, cMax{};
  const bool box = game::modelBox(g_target, &cMin, &cMax);
  l.bottom = box && cMin.z < -0.1f ? -cMin.z : 0.6f;
  l.len = box && cMax.y - cMin.y > 1.f ? cMax.y - cMin.y : 2.f * game::halfLength(g_target, 2.4f);
  l.mid = box ? (cMax.y + cMin.y) * 0.5f : 0.f;
  l.wb = std::max(1.0f, l.len * 0.58f);
  // Where it is now, in the truck's frame.
  const Vector3 t = game::pos(g_truck), c = game::pos(g_target);
  const float th = game::heading(g_truck) * 0.0174533f;
  const float dx = c.x - t.x, dy = c.y - t.y;
  const Vector3 p0 = game::vec(dx * std::cos(th) + dy * std::sin(th), -dx * std::sin(th) + dy * std::cos(th), c.z - t.z);
  l.yaw0 = std::fmod(game::heading(g_target) - game::heading(g_truck) + 540.f, 360.f) - 180.f;
  l.yaw1 = std::fabs(l.yaw0) <= 90.f ? 0.f : (l.yaw0 > 0.f ? 180.f : -180.f); // nose first, or backwards: the nearer
  // The ground under it: where it stands now when that agrees with the truck's own wheels (level ground).
  l.ground = std::fabs((p0.z - l.bottom) - l.deck.ground) < 0.6f ? p0.z - l.bottom : l.deck.ground;
  // On the deck: in its middle; a car longer than the deck goes up against the headboard and overhangs the tail.
  const float deckLen = l.deck.front - l.deck.rear;
  float centre = l.len + 0.3f <= deckLen ? (l.deck.front + l.deck.rear) * 0.5f : l.deck.front - 0.1f - l.len * 0.5f;
  centre = std::max(centre, l.deck.rear + l.wb * 0.5f + 0.05f); // both axles on the deck
  l.lead1 = centre + l.wb * 0.5f;
  l.lead0 = l.deck.rear - l.run - 0.2f;
  Vector3 first;
  float pitch = 0.f;
  climbPose(l, l.lead0, &first, &pitch);
  // The drag: straight there from behind the truck; from beside or ahead of it, out to its side first and back
  // along it, never through it.
  l.path.push_back(p0);
  if (p0.y > l.deck.rear - 1.f)
  {
    const float side = p0.x >= 0.f ? 1.f : -1.f;
    if (std::fabs(p0.x) < 2.8f)
      l.path.push_back(game::vec(side * 3.2f, p0.y, p0.z));
    l.path.push_back(game::vec(l.path.back().x, first.y, first.z));
  }
  l.path.push_back(first);
  for (size_t i = 1; i < l.path.size(); ++i)
    l.pathLen += game::dist(l.path[i - 1], l.path[i]);
  l.on = true;
  l.phase = 1;
  l.start = now;
  l.dur = std::max(1.0, std::min(9.0, double(l.pathLen) / 2.2));
  core::log("tow: loading: car %.2f m long, %.2f above its wheels, %.1f m and %.0f deg from the truck's line (x %.1f "
            "y %.1f); dragged %.1f m in %.1f s (%d legs) to y %.2f, then up %.1f m of slope onto the deck, %s, its "
            "middle at y %.2f; animation %s, tilt %s",
            l.len, l.bottom, std::sqrt(p0.x * p0.x + p0.y * p0.y), l.yaw0, p0.x, p0.y, l.pathLen, l.dur,
            int(l.path.size()) - 1, first.y, l.run, l.yaw1 == 0.f ? "nose first" : "backwards", centre,
            g_loadAnim ? "on" : "off (lpdfr.ini tow_load_animation)", g_loadTilt ? "on" : "off");
  g_load = l;
  if (!g_loadAnim)
    g_load.phase = 3;
}

// TRUE once the car is on the deck and fixed there.
bool tickLoad(double now)
{
  Load& l = g_load;
  if (!l.on)
    return true;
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
      if (l.tracked)
        core::log("tow: loading: the car follows its place on the truck (%.2f m off after the first metre)", off);
      else
        core::log("tow: loading: the car is %.2f m from where it was put (fixing it again doesn't move it here): let "
                  "go and fixed anew each frame",
                  off);
    }
  }
  const float s = l.dur > 0.01 ? float((now - l.start) / l.dur) : 1.f;
  Vector3 at{};
  float pitch = 0.f, yaw = l.yaw1;
  const bool first = !l.wantSet;
  if (l.phase == 1)
  {
    const float e = smooth(s);
    float go = e * l.pathLen;
    at = l.path.back();
    for (size_t i = 1; i < l.path.size(); ++i)
    {
      const float seg = game::dist(l.path[i - 1], l.path[i]);
      if (go <= seg || i + 1 == l.path.size())
      {
        const float k = seg > 0.001f ? std::min(1.f, go / seg) : 1.f;
        const Vector3 a = l.path[i - 1], b = l.path[i];
        at = game::vec(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k);
        break;
      }
      go -= seg;
    }
    yaw = l.yaw0 + (l.yaw1 - l.yaw0) * e;
    if (s >= 1.f)
    {
      l.phase = 2;
      l.start = now;
      l.dur = std::max(5.0, std::min(10.0, double(l.lead1 - l.lead0) / 1.0));
      core::log("tow: loading: behind the truck (fixed %d), drawn up in %.1f s", game::attached(g_target) ? 1 : 0,
                l.dur);
    }
  }
  else if (l.phase == 2)
  {
    climbPose(l, l.lead0 + (l.lead1 - l.lead0) * smooth(s), &at, &pitch);
    if (s >= 1.f)
      l.phase = 3;
  }
  if (l.phase == 3)
  {
    // On the deck: let go and fixed once more, level, exactly in place (also all there is with the animation off).
    climbPose(l, l.lead1, &at, &pitch);
    at.z += g_bed;
    fixTo(g_target, g_truck, at, 0.f, l.yaw1, true);
    core::log("tow: on the flatbed: fixed %d at y %.2f z %.2f (deck %.2f + the car's %.2f%s), %s; while loading the "
              "car was at most %.2f m from its place%s",
              game::attached(g_target) ? 1 : 0, at.y, at.z, l.deck.z, l.bottom,
              g_bed != 0.f ? core::fmt(" + tow_bed_adjust %.2f", g_bed).c_str() : "",
              l.yaw1 == 0.f ? "facing forward" : "facing backward", l.worst,
              l.reattach ? " (fixed anew each frame)" : "");
    l.on = false;
    g_secured = game::attached(g_target);
    return true;
  }
  fixTo(g_target, g_truck, at, pitch, yaw, first || l.reattach);
  l.want = game::offset(g_truck, at.x, at.y, at.z);
  if (first)
    l.first = l.want;
  l.wantSet = true;
  return false;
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
  const std::string deck = ini.get("tow_deck_height");
  g_deckIni = deck.empty() ? -99.f : float(std::atof(deck.c_str()));
}

void resetLoad()
{
  g_load.on = false;
  if (g_ownPreset)
    game::freePreset(g_ownPreset);
  g_ownPreset = 0;
}

bool loadedOn()
{
  return g_secured;
}

// Where the truck is made: on a road well away from the scene and from you (it drives in, never appears on top of
// the scene), out of sight if it can be, and not on top of another car. Best first: 90 m+ away and unseen, then
// 90 m+ seen, then 60 m+.
// close: for a truck that got stuck on the way, a spot 40-75 m from the scene instead.
bool truckSpot(Vector3 scene, Vector3* out, float* heading, bool close = false)
{
  const Vector3 me = game::pos(game::me());
  const std::vector<Vehicle> cars = game::nearbyVehicles(260.f, 48);
  const float start = core::randFloat(0.f, 360.f);
  for (int pass = 0; pass < 3; ++pass)
  {
    const float minAway = close ? (pass < 2 ? 40.f : 30.f) : (pass < 2 ? 90.f : 60.f);
    const std::vector<float> dists = close ? std::vector<float>{60.f, 50.f, 75.f, 45.f}
                                           : std::vector<float>{170.f, 140.f, 210.f, 120.f};
    for (float dist : dists)
      for (int k = 0; k < 12; ++k)
      {
        const float a = (start + 30.f * float(k)) * 0.0174533f;
        const Vector3 probe = game::vec(scene.x - std::sin(a) * dist, scene.y + std::cos(a) * dist, scene.z);
        Vector3 at;
        float h = 0.f;
        if (!fleet::roadAt(probe, &at, &h) || (at.x == 0.f && at.y == 0.f))
          continue;
        if (game::dist2d(at, scene) < minAway || game::dist2d(at, me) < minAway || fleet::onHighway(at))
          continue;
        float sx = 0, sy = 0;
        if (pass == 0 && game::screenPos(game::vec(at.x, at.y, at.z + 1.f), &sx, &sy) && sx > 0.f && sx < 1.f &&
            sy > 0.f && sy < 1.f)
          continue; // in view: try for one out of sight first
        if (std::any_of(cars.begin(), cars.end(), [&](const Vehicle& v) { return game::dist(game::pos(v), at) < 7.f; }))
          continue;
        // Facing the scene, so it drives in rather than off looking for somewhere to turn round.
        const float r = h * 0.0174533f;
        if (-std::sin(r) * (scene.x - at.x) + std::cos(r) * (scene.y - at.y) < 0.f)
          h = std::fmod(h + 180.f, 360.f);
        *out = at;
        *heading = h;
        core::log("tow: truck made %.0f m from the scene, %.0f m from you%s", game::dist2d(at, scene),
                  game::dist2d(at, me), pass == 0 ? ", out of sight" : "");
        return true;
      }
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
  if (!truckSpot(around, &at, &heading))
  {
    core::log("tow: no road found to bring a truck in on");
    return false;
  }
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

Vector3 truckGoal()
{
  if (g_wantFlatbed)
  {
    // The flatbed pulls up past the car the way it came, its tail to it, the slope's length and a little more
    // between them: the car is then drawn straight on.
    const Vector3 c = game::pos(g_target);
    if (game::exists(g_truck))
    {
      const Vector3 t = game::pos(g_truck);
      const float dx = c.x - t.x, dy = c.y - t.y, len = std::sqrt(dx * dx + dy * dy);
      if (len > 1.f && (len > 35.f || !g_goalSet))
        g_goalX = dx / len, g_goalY = dy / len, g_goalSet = true;
    }
    const float past = game::halfLength(g_target, 2.4f) + 3.8f - kDeckRear;
    return game::vec(c.x + g_goalX * past, c.y + g_goalY * past, c.z);
  }
  // Stop just in front of the vehicle (further with a trailer, so the trailer ends beside it).
  return game::offset(g_target, 0.f, game::exists(g_trailer) ? 4.f : 8.f, 0.f);
}
}

bool busy()
{
  return g_stage != Stage::None;
}

void request(const Vehicle& v)
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (busy())
    return core::notify("A tow truck is already on its way.");
  if (!game::exists(v) || !game::isVehicle(v))
    return core::notify("Look at the vehicle to tow (within 30 m), then call the tow truck.");
  if (const char* why = keptFromTow(v))
    return core::notify("%s", why);
  loadSettings();
  // What the deck can't carry stays (a bus, a lorry, a trailer): over 7.5 m.
  if (g_body != "hook" && g_trailerModels.empty() && 2.f * game::halfLength(v, 2.4f) > 7.5f)
    return core::notify("Dispatch: that vehicle is too long for the flatbed.");
  g_target = v;
  g_swaps = 0;
  if (!dispatchTruck())
  {
    g_target = Vehicle{};
    core::notify("Dispatch: no tow truck available right now.");
    radio::say(core::fmt("%s, negative, no tow available at this time.", radio::callsignSpoken().c_str()));
    return;
  }
  game::keep(g_target);
  g_targetBlip = game::blipAdd(game::pos(g_target), "blip_style_objective_minor", "blip_car");
  radio::chirp();
  const float dist = game::distTo(g_truck);
  core::notify("Dispatch: a tow truck is on its way, %.0f m out.", dist);
  const int minutes = std::max(1, int(dist / 600.f));
  radio::say(core::fmt("Copy %s, tow truck en route to %s, E T A %d minute%s.", radio::callsignSpoken().c_str(),
                       radio::district(game::pos(g_target)).c_str(), minutes, minutes == 1 ? "" : "s"));
}

bool dispatchTruck()
{
  g_goalSet = false;
  g_stoppedSince = 0;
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
  game::driveTo(g_driver, g_truck, truckGoal(), 20.f, game::drive::kNormal, 3.f);
  g_requestedAt = now;
  g_progressAt = now;
  g_bestDistance = 1e9f;
  setStage(Stage::Driving, now, 140.0);
  return true;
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
    g_pick.push_back(f.second);
  ui::push({kPickTitle, [](ui::Items& items) {
              // One row per car (no headers, so the highlighted row is the car marked on screen), its distance and
              // where it is on the right.
              for (size_t i = 0; i < g_pick.size(); ++i)
              {
                const Vehicle v = g_pick[i];
                const Ped owner = contacts::ownerOf(v);
                const std::string label = core::fmt("%d   ", int(i) + 1) +
                                          (owner.valid() ? persona::name(owner) + "'s car" : std::string("Vehicle"));
                ui::Item it = ui::action(label, "The highlighted car is marked on screen. Select it and a tow truck "
                                                "comes and takes it away.",
                                         [v] {
                                           g_pick.clear();
                                           ui::close();
                                           request(v);
                                         });
                it.value = [v] { return core::fmt("%.0f m  %s", game::distTo(v), whereFromMe(v).c_str()); };
                items.push_back(it);
              }
            }});
}

void tick(double now)
{
  drawPicker();
  checkTruck(now);
  if (g_stage == Stage::None)
    return;
  if (!game::exists(g_truck) || !game::exists(g_driver) || game::dead(g_driver))
  {
    if (g_stage != Stage::Leaving)
      core::notify("Dispatch: the tow truck can't make it.");
    release();
    return;
  }
  // (Once it's leaving, the car is its business: the game may well delete it on the way.)
  if (g_stage != Stage::Leaving && (!game::exists(g_target) || game::myVehicle() == g_target))
  {
    core::notify(game::exists(g_target) ? "Tow cancelled: you took the vehicle." : "Tow cancelled: the vehicle is gone.");
    game::resumeDriving(g_driver, g_truck);
    // Already hooked up (the truck was pulling away): let it go first, or you'd ride off on the truck.
    if (game::exists(g_target))
    {
      if (game::attached(g_target))
        game::detach(g_target);
      game::release(g_target);
    }
    resetLoad();
    g_secured = false;
    g_target = Vehicle{};
    setStage(Stage::Leaving, now, 40.0);
    g_leaveFrom = game::pos(g_truck);
  }
  game::blipMove(g_blip, game::pos(g_truck));
  const Ped driver = g_driver;

  switch (g_stage)
  {
  case Stage::Driving:
  {
    const float d = game::dist(game::pos(g_truck), truckGoal());
    if (d < g_bestDistance - 8.f)
      g_bestDistance = d, g_progressAt = now;
    // (The flatbed passes the car to pull up beyond it: only a real stop by the car, 3 s long, counts as there.)
    const bool byCar = game::dist(game::pos(g_truck), game::pos(g_target)) < 18.f && game::stopped(g_truck);
    if (!byCar)
      g_stoppedSince = 0;
    else if (g_stoppedSince == 0)
      g_stoppedSince = now;
    if (d < 6.f || (byCar && (!g_wantFlatbed || now - g_stoppedSince > 3.0)))
    {
      game::haltVehicle(g_truck, driver);
      game::indicators(g_truck, true, true); // hazards while working
      game::leaveVehicle(driver);
      setStage(Stage::Walking, now, 15.0);
      core::notify("The tow truck has arrived.");
    }
    else if (now - g_requestedAt > kDriveLimit || now - g_progressAt > 30.0 || now >= g_deadline)
    {
      // Stuck or lost: brought in closer (still a road 40 m+ from the scene, out of sight if it can be, so it
      // drives the last bit), never cancelled.
      Vector3 spot;
      float h = 0.f;
      if (truckSpot(game::pos(g_target), &spot, &h, true))
      {
        game::teleport(g_truck, game::vec(spot.x, spot.y, spot.z + 0.5f));
        game::setHeading(g_truck, h);
      }
      else
        fleet::bringClose(g_truck, game::pos(g_target));
      g_requestedAt = now;
      g_progressAt = now;
      g_bestDistance = 1e9f;
      g_deadline = now + 60.0;
      game::driveTo(driver, g_truck, truckGoal(), 10.f, game::drive::kNormal, 3.f);
    }
    else if (now >= g_nextTask)
    {
      game::driveTo(driver, g_truck, truckGoal(), d > 60.f ? 20.f : 7.f, game::drive::kNormal, 3.f);
      g_nextTask = now + (d > 60.f ? 6.0 : 3.0);
    }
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
      setStage(Stage::Hooking, now, 5.0);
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
        // The line is on: the driver goes back to the truck's side while the car comes up.
        startLoad(now);
        game::goTo(driver, g_truck, 3.0f, 1.f);
        setStage(Stage::Loading, now, 40.0);
        core::notify("The tow truck is loading the vehicle.");
        break;
      }
      hookUp();
      game::enterVehicle(driver, g_truck, -1, 1.f);
      setStage(Stage::Back, now, 12.0);
    }
    break;
  case Stage::Loading:
    if (now >= g_deadline && g_load.on)
    {
      core::log("tow: loading took too long: put straight on the deck");
      g_load.phase = 3;
    }
    if (tickLoad(now))
    {
      game::clearTasks(driver, false);
      game::enterVehicle(driver, g_truck, -1, 1.f);
      setStage(Stage::Back, now, 14.0);
    }
    break;
  case Stage::Back:
    if ((game::inVehicle(driver) && game::vehicleOf(driver) == g_truck) || now >= g_deadline)
    {
      if (!game::inVehicle(driver))
        game::seatIn(driver, g_truck, -1);
      game::indicators(g_truck, false, false);
      game::resumeDriving(driver, g_truck);
      g_leaveFrom = game::pos(g_truck);
      game::blipRemove(g_targetBlip);
      setStage(Stage::Leaving, now, 60.0);
      core::notify("The tow truck is taking the vehicle away.");
      radio::say(core::fmt("%s, tow is clear with the vehicle.", radio::callsignSpoken().c_str()));
    }
    break;
  case Stage::Leaving:
  {
    const bool away = game::dist(game::pos(g_truck), g_leaveFrom) > 150.f || game::distTo(g_truck) > 170.f;
    if (away || (now >= g_deadline && !game::inSight(g_truck)) || now >= g_deadline + 120.0)
      release();
    else if (now >= g_nextTask && game::speed(g_truck) < 1.f && now - g_stageStart > 3.0)
    {
      if (!(game::inVehicle(driver) && game::vehicleOf(driver) == g_truck))
        game::seatIn(driver, g_truck, -1);
      game::resumeDriving(driver, g_truck);
      g_nextTask = now + 4.0;
    }
    break;
  }
  case Stage::None:
    break;
  }
}

void clear()
{
  if (g_stage == Stage::None)
    return;
  game::detach(g_target);
  release();
}

std::string hudLine()
{
  switch (g_stage)
  {
  case Stage::Driving:
    return core::fmt("Tow truck en route  %.0f m", game::exists(g_truck) ? game::distTo(g_truck) : 0.f);
  case Stage::Walking:
  case Stage::Hooking:
    return "Tow truck hooking up";
  case Stage::Loading:
    return "Tow truck loading the vehicle";
  case Stage::Back:
    return "Tow truck securing the vehicle";
  case Stage::Leaving:
    return "Tow truck leaving";
  case Stage::None:
    break;
  }
  return std::string();
}
}
