// The start-of-shift screen. Go on duty, and you see your officer in uniform beside their car, with the choices down the
// left: the agency, the uniform, who's in it, the car. The camera goes to what you're choosing. Start the shift and it's
// that very officer you play and that very car you drive: nothing is picked again.
//
// It's all really there: a car the way LPDFR builds your patrol car, at the curb of the road next to you, and an officer
// standing beside it. The spot is one where the car fits (parking.h), with nobody in the way and nothing between them and
// the camera. Someone who walks into it is waited for; if they stay, the scene moves to another curb. Where no car fits at
// all you see the officer alone, and the car is parked at the nearest free curb once you start. Your own character waits out of sight
// meanwhile where they stood, and is put back there when you leave without starting.
//
// Where everyone stands and what the cameras see is in shiftstage.h, how it looks in shiftpanel.cpp. The page is the menu's
// (ui.h's Host), so the keys and the pad work as in the menu. The right stick or the mouse turns the officer, or goes
// round the car.
//
// Customize opens a page of its own with the pieces the car can have (carsetup.h): each one goes on or comes off the car
// you're looking at, and the camera goes round to it. The picks are kept for each agency's car and each unmarked one.
//
// lpdfr.ini: start_screen = 1 (0: the page in the police menu instead), car_parts_<agency>_<model> = your picks.

#include "shiftscreen.h"

#include "affairs.h"
#include "carsetup.h"
#include "fleet.h"
#include "lang.h"
#include "parking.h"
#include "police.h"
#include "radio.h"
#include "shiftpanel.h"
#include "shiftstage.h"
#include "stepout.h"

namespace shiftscreen
{
namespace
{
using mdtcam::Pose;
using mdtcam::V;
using shiftstage::Stage;

constexpr const char* kTitle = "Start of shift";
constexpr const char* kPartsTitle = "Customize your car";
constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull;  // GET_CONTROL_NORMAL
constexpr uint64_t kDisableControl = 0xF863094301664992ull; // DISABLE_CONTROL_ACTION
constexpr uint64_t kTraffic = 0x03D84ECC9F9C8B14ull;        // SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME
constexpr uint64_t kRandomTraffic = 0x6F1E15F3E06E2BBBull;  // SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME
constexpr uint32_t kLookLeftRight = 0xA987235Fu;
constexpr uint32_t kDefaultCamera = 0x019286A9u;            // DEFAULT_SCRIPTED_CAMERA
constexpr double kGlide = 0.9;     // seconds the camera takes from one to the other
constexpr double kShade = 0.18;    // the picture goes dark, and
constexpr double kUnshade = 0.45;  // comes up again
constexpr double kSettle = 0.22;   // you stopped going through the list: now it's made
constexpr double kPatience = 10.0; // for a model to load
constexpr double kInTheWay = 2.5;  // someone stands where the car or the officer goes: the scene moves after this
constexpr int kMoves = 3;          // so often; then it's the officer alone
constexpr double kCarWait = 7.0;   // the shift starts without the car's last parts after this

enum class State
{
  Closed,
  Open,
  Starting,  // dark: you change, and go where the shift starts
  Revealing  // the picture comes back
};
bool g_loaded = false, g_enabled = true;
State g_state = State::Closed;
double g_since = 0;
bool g_drew = false;

// ---- What you choose ----
struct Uniform
{
  std::string name, man, woman; // the officers' models ("": there's none)
};
struct Car
{
  std::string name;
  std::vector<fleet::Model> model; // one, or none
  int under = -1;                  // an undercover car: which
  int rank = 0;                    // a marked one: the rank it takes in career mode
  std::string parts = {};             // its model by the name carsetup knows ("": it comes as it is)
  std::vector<uint32_t> built = {};   // what it's made from
  carbuild::Setup setup = {};         // your picks
  uint64_t key() const { return under >= 0 ? fleet::undercoverModel(under) : model.empty() ? 0 : model.front().key; }
};
std::vector<std::string> g_agencies; // full names
int g_agency = 0;
std::string g_dept, g_code, g_key;
std::vector<Uniform> g_uniforms;     // the last one: your own clothes (no models)
std::vector<Car> g_cars;             // the last one: none
bool g_woman = false, g_womanPicked = false, g_here = false, g_atStation = false;
int g_uniform = 0, g_car = 0, g_paint = 0, g_face = 0;

bool ownClothes()
{
  return g_uniforms.empty() || (g_uniforms[size_t(g_uniform)].man.empty() && g_uniforms[size_t(g_uniform)].woman.empty());
}
const std::string& modelOf(const Uniform& u, bool woman)
{
  return woman ? u.woman : u.man;
}
// There may be only men, or only women, in a uniform.
bool asWoman()
{
  const Uniform& u = g_uniforms[size_t(g_uniform)];
  return modelOf(u, g_woman).empty() ? !g_woman : g_woman;
}
std::string chosenModel()
{
  return ownClothes() ? std::string() : modelOf(g_uniforms[size_t(g_uniform)], asWoman());
}
const Car& chosenCar()
{
  return g_cars[size_t(g_car)];
}
bool noCar()
{
  return chosenCar().model.empty() && chosenCar().under < 0;
}
bool locked(const Car& c)
{
  return c.under >= 0 ? !career::unlocked(careerrules::undercover(c.under)) : !career::holdsRank(c.rank);
}

// Your picks for the cars of the agency on the page, into lpdfr.ini as soon as you're off the page they're made on.
bool g_partsChanged = false;
void keepParts()
{
  if (!g_partsChanged)
    return;
  g_partsChanged = false;
  core::Ini ini;
  ini.load(core::iniPath());
  for (const Car& c : g_cars)
    carsetup::store(ini, c.under >= 0 ? std::string() : g_key, c.parts, c.setup);
  ini.save(core::iniPath());
}

// What Undo took off, for as long as the page with the parts is up.
carbuild::Setup g_undone;

// The first of the agency's cars that's open to you.
void firstOpenCar()
{
  g_car = 0;
  while (g_car + 1 < int(g_cars.size()) && locked(g_cars[size_t(g_car)]))
    ++g_car;
}

void chooseAgency(int i, const core::Ini& ini)
{
  const int n = int(g_agencies.size());
  g_agency = ((i % n) + n) % n;
  g_dept = g_agencies[size_t(g_agency)];
  duty::chooseAgency(g_dept);
  g_code = duty::codeOf(g_dept);
  g_key = duty::keyFor(g_dept);

  g_uniforms.clear();
  for (const auto& u : duty::uniformsOf(g_code)) // "Patrol officer (male)", its model
  {
    const size_t cut = u.first.rfind(" (");
    const std::string name = u.first.substr(0, cut);
    const bool woman = u.first.find("(female)") != std::string::npos;
    auto it = std::find_if(g_uniforms.begin(), g_uniforms.end(), [&](const Uniform& o) { return o.name == name; });
    if (it == g_uniforms.end())
      it = g_uniforms.insert(g_uniforms.end(), Uniform{name, "", ""});
    std::string& to = woman ? it->woman : it->man;
    if (to.empty())
      to = u.second;
  }
  g_uniforms.push_back({"Your own clothes", "", ""});
  g_uniform = 0;
  const std::string worn = ini.get("start_uniform_" + g_key, "");
  for (int k = 0; k < int(g_uniforms.size()); ++k)
    if (g_uniforms[size_t(k)].name == worn)
      g_uniform = k;

  g_cars.clear();
  std::vector<fleet::Model> theirs = fleet::agencyModels(g_key);
  if (theirs.empty())
    theirs = fleet::forDepartment(g_key, g_code, g_dept.find("Sheriff") != std::string::npos);
  for (const fleet::Model& m : theirs)
    g_cars.push_back({m.name, {m}, -1, career::carRank(g_key, m.name)});
  for (int k = 0; k < careerrules::kUndercover; ++k)
    g_cars.push_back({careerrules::issue(careerrules::undercover(k)).name, {}, k});
  g_cars.push_back({"None: I'll take one from the lot", {}, -1});
  for (Car& c : g_cars)
    if (c.key())
    {
      c.parts = carsetup::model(c.key());
      if (c.parts.empty())
        continue;
      c.built = fleet::buildList(c.under, g_key, c.key());
      c.setup = carsetup::load(ini, c.under >= 0 ? std::string() : g_key, c.parts);
    }
  firstOpenCar();
  const std::string driven = ini.get("start_car_" + g_key, "");
  for (int k = 0; k + 1 < int(g_cars.size()); ++k)
    if (g_cars[size_t(k)].name == driven && !locked(g_cars[size_t(k)]))
      g_car = k;
  const int under = duty::undercoverPick();
  for (int k = 0; k < int(g_cars.size()) && under >= 0; ++k)
    if (g_cars[size_t(k)].under == under)
      g_car = k;
  if (!duty::givePatrolCar)
    g_car = int(g_cars.size()) - 1;
}

void chooseAgency(int i)
{
  core::Ini ini;
  ini.load(core::iniPath());
  chooseAgency(i, ini);
}

// Where you'd work: who you worked for last or your own department (career mode), or whoever polices here.
void startingAgency()
{
  g_agencies = duty::agencyNames();
  const std::string want = duty::shortName(duty::startAgency());
  int at = 0;
  for (int i = 0; i < int(g_agencies.size()); ++i)
    if (duty::shortName(g_agencies[size_t(i)]) == want)
      at = i;
  chooseAgency(at);
}

void remember()
{
  keepParts();
  duty::givePatrolCar = !noCar();
  duty::pickUndercover(chosenCar().under, g_paint);
  if (g_womanPicked) // (left alone, the setting stays: it may be "random")
    duty::setGender(g_woman ? 1 : 0);
  duty::save();
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("start_uniform_" + g_key, g_uniforms[size_t(g_uniform)].name);
  if (chosenCar().under < 0 && !noCar())
    ini.set("start_car_" + g_key, chosenCar().name);
  if (!g_atStation)
    ini.seti("start_here", g_here ? 1 : 0);
  ini.save(core::iniPath());
}

// ---- The picture ----
Ped g_me;                  // your own character
Vector3 g_home{};          // where they stood
float g_homeHeading = 0.f;
bool g_away = false;       // they're out of sight there
bool g_posing = false;     // they stand beside the car themselves: your own clothes
bool g_staged = false;
Stage g_stage;
shiftstage::Size g_size;
parking::Size g_need;      // the place is big enough for this
bool g_noRoom = false;     // no car fits anywhere near: the officer alone, where you stood
int g_moves = 0;
double g_blockedAt = -1, g_nextLook = 0;

Ped g_officer;
std::string g_officerIs, g_officerWant; // the model and which face: what's made, what's asked for
double g_officerAt = 0;
int g_officerTries = 0;
bool g_officerFailed = false;

Vehicle g_vehicle;
std::string g_carIs, g_carWant;
double g_carAt = 0;
int g_carTries = 0;
bool g_carFailed = false, g_carWhole = false;

int g_cam = -1;
Pose g_pose, g_from;
double g_viewAt = -10;
int g_view = 0, g_wantView = 0; // 0 the officer, 1 the car
std::vector<int> g_views;       // of each row
bool g_still = false;           // whoever stands there is held in place
double g_stillAt = 0;
float g_turn = 0.f, g_orbit = 0.f, g_orbitLow = 0.f, g_orbitHigh = 0.f, g_faced = 1e6f, g_look = 0.f;
// The page with the car's parts.
bool g_onParts = false;                 // it's up
float g_roundLow = 0.f, g_roundHigh = 0.f; // how far round the car the camera can go there
int g_kind = -1, g_lookedAt = -1;       // the piece the highlight is on; the one the camera went to
bool g_ownLook = false;                 // you've turned it yourself since
std::vector<int> g_kinds;               // of each row, -1: none
int g_flash = -1;                       // the car's lights run (1) or not (0), silently
double g_facedAt = 0, g_last = 0, g_shownAt = -1;

V of(Vector3 v)
{
  return {v.x, v.y, v.z};
}
Vector3 to(V v)
{
  return game::vec(v.x, v.y, v.z);
}

bool cameraThere()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {0x15B993B9A8320786ull, 0x9EC7FF3778D6A435ull, 0x611B6219061182BEull, 0xF52878E69C20597Eull,
                       0x77262BD6D89991A6ull, 0x1B6BD1B0CCD7EE98ull, 0x2802AEBAB1981F49ull, 0x3AC92C60BBEA0759ull,
                       0xE391F2AC5DB3E2CBull, 0xF467A691A6ACDFDFull, 0xA7D6A859FDAD2D4Aull, 0x311391AF095691A5ull})
      if (!game::has(h))
        ok = 0;
    if (!ok)
      core::log("start screen: a camera function is missing: the page in the menu instead");
  }
  return ok == 1;
}

void aim(const Pose& p)
{
  g_pose = p;
  if (g_cam < 0)
    return;
  static const bool s_radians = [] {
    const float f = CAM::GET_GAMEPLAY_CAM_FOV();
    return f > 0.f && f < 3.2f;
  }();
  const V r = mdtcam::angles(p);
  CAM::SET_CAM_COORD(g_cam, to(p.at), FALSE);
  CAM::SET_CAM_ROT(g_cam, game::vec(game::degreesToRot(r.x), game::degreesToRot(r.y), game::degreesToRot(r.z)), 2, FALSE);
  CAM::SET_CAM_FOV(g_cam, s_radians ? p.fov * 0.01745329f : p.fov);
}

void endCamera()
{
  if (g_cam < 0)
    return;
  CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
  CAM::SET_CAM_ACTIVE(g_cam, FALSE);
  CAM::DESTROY_CAM(g_cam, FALSE);
  g_cam = -1;
}

bool between(V a, V b)
{
  return parking::between(to(a), to(b));
}

parking::Spot carSpot(const Stage& s)
{
  return {to(s.car), s.heading, 0.f};
}

// How much of S is in plain sight: what's solid between, a camera in the ground, and the people standing about in front.
float inSight(const Stage& s, const parking::Crowd& crowd, bool car, int* clear)
{
  shiftstage::Sight sights[shiftstage::kSights];
  shiftstage::sights(s, shiftpanel::aspect(), sights);
  *clear = 0;
  const int n = car ? shiftstage::kSights : 3; // the first three are the officer's
  for (int i = 0; i < n; ++i)
    *clear += between(sights[i].from, sights[i].to) ? 0 : 1;
  float w = float(*clear);
  for (int i : {0, 3})
  {
    if (i >= n)
      break;
    const V a = sights[i].from, c = sights[i].to;
    if (fleet::onGround(game::vec(c.x, c.y, s.car.z)).z > c.z - 0.5f) // over the ground, not in it
      w -= 3.f;
    for (const parking::Crowd::One& o : crowd.all)
      if (std::fabs(o.box.z - a.z) < 3.f &&
          roomrules::offLine(o.box.x, o.box.y, a.x, a.y, c.x, c.y) < (o.car ? o.box.wide + 0.3f : 0.6f))
        w -= o.still ? 1.f : 0.3f;
  }
  return w;
}

// The curb with room for the car and the best view, of the roads round you: the nearest ones first. With no road near, the
// open ground round you. FALSE: nowhere, and the officer stands where you did.
bool findStage()
{
  const Vector3 here = g_home;
  const double began = core::now();
  const parking::Crowd crowd = parking::look({g_me, g_officer, g_vehicle});
  float best = -1e9f;
  int clearest = 0, looked = 0, taken = 0;
  auto consider = [&](const parking::Spot& p) {
    ++looked;
    const parking::Room r = parking::room(p, g_need, crowd, true);
    if (!r.fits())
    {
      ++taken;
      return;
    }
    Stage s;
    s.car = of(p.at);
    s.heading = p.heading;
    for (int side : {1, -1})
    {
      s.side = side;
      s.officerZ = s.car.z;
      const V feet = shiftstage::officer(s);
      s.officerZ = fleet::onGround(to(feet)).z;
      const V chest = shiftstage::officer(s) + V{0.f, 0.f, 0.9f}, x = shiftstage::ahead(s) * 0.4f, y = shiftstage::right(s) * 0.4f;
      if (std::fabs(s.officerZ - s.car.z) > 0.9f || parking::someoneAt(to(feet), 0.7f, crowd) ||
          between(chest - x, chest + x) || between(chest - y, chest + y))
        continue;
      int clear = 0;
      const float sight = inSight(s, crowd, true, &clear) - float(clear);
      const float w = shiftstage::worth(clear, side, false, game::dist2d(p.at, here)) + sight - p.cost -
                      1.5f * float(r.people + r.cars);
      if (w > best)
        best = w, g_stage = s, clearest = clear;
    }
  };
  // (A place this good isn't looked past for one further away.)
  constexpr float kGood = 7.f;
  const float rings[] = {0.f, 30.f, 60.f, 110.f};
  for (int k = 0; k < 3 && best < kGood; ++k)
  {
    std::vector<parking::Spot> spots = parking::curbs(here, rings[k], rings[k + 1]);
    std::sort(spots.begin(), spots.end(), [&](const parking::Spot& a, const parking::Spot& b) {
      return a.cost + game::dist2d(a.at, here) * 0.03f < b.cost + game::dist2d(b.at, here) * 0.03f;
    });
    for (const parking::Spot& p : spots)
    {
      consider(p);
      if (best >= kGood + 0.8f)
        break;
    }
  }
  if (best < 3.f)
    for (float away : {4.f, 9.f, 15.f})
      for (int turn = 0; turn < 8 && best < 3.f; ++turn)
      {
        const float a = (g_homeHeading + 45.f * float(turn)) * 0.01745329f;
        parking::Spot p;
        p.at = fleet::onGround(game::vec(here.x - std::sin(a) * away, here.y + std::cos(a) * away, here.z - 1.f));
        p.cost = 2.f;
        for (float h : {0.f, 90.f})
        {
          p.heading = std::fmod(g_homeHeading + 45.f * float(turn) + h, 360.f);
          consider(p);
        }
      }
  const bool found = best > -1e8f;
  if (!found)
  {
    // The officer where you stood, turned the way that shows them best.
    float most = -1e9f;
    for (int turn = 0; turn < 8; ++turn)
    {
      Stage s;
      s.heading = std::fmod(g_homeHeading + 45.f * float(turn), 360.f);
      s.officerZ = here.z - 1.f;
      s.car = of(here) - shiftstage::ahead(s) * shiftstage::kForward - shiftstage::right(s) * shiftstage::kBeside;
      s.car.z = s.officerZ;
      int clear = 0;
      const float w = inSight(s, crowd, false, &clear) - float(turn) * 0.01f;
      if (w > most)
        most = w, g_stage = s, clearest = clear;
    }
  }
  // How far the camera can go round the car either way.
  const float aspect = shiftpanel::aspect();
  g_orbitLow = g_orbitHigh = g_roundLow = g_roundHigh = 0.f;
  for (int way : {-1, 1})
    for (float o = 10.f; o <= shiftstage::kRound; o += 10.f)
    {
      const V c = shiftstage::carView(g_stage, {}, aspect, o * float(way)).at;
      if (between(g_stage.car + V{0.f, 0.f, 1.7f}, c) || between(shiftstage::officer(g_stage) + V{0.f, 0.f, 1.3f}, c) ||
          fleet::onGround(game::vec(c.x, c.y, g_stage.car.z)).z > c.z - 0.5f)
        break;
      (way < 0 ? g_roundLow : g_roundHigh) = o * float(way);
      if (o <= shiftstage::kOrbit)
        (way < 0 ? g_orbitLow : g_orbitHigh) = o * float(way);
    }
  core::log("start screen: %d place(s) looked at, %d with no room, %d people and cars about: %s, %.0f m from you, %s, %d sights "
            "clear, round the car %.0f to %.0f, its parts %.0f to %.0f (%.0f ms)",
            looked, taken, int(crowd.all.size()), found ? "one found" : "none found, the officer alone",
            game::dist2d(to(g_stage.car), here), g_stage.side > 0 ? "right side" : "left side", clearest, g_orbitLow, g_orbitHigh, g_roundLow, g_roundHigh,
            (core::now() - began) * 1000.0);
  return found;
}

// With their own point (a metre above their feet) at AT. What the game says it did decides: asked for one height, it may
// add a metre of its own.
void put(const Ped& p, Vector3 at)
{
  game::teleport(p, at);
  const float over = game::pos(p).z - at.z;
  if (std::fabs(over) > 0.05f && std::fabs(over) < 3.f)
    game::teleport(p, game::vec(at.x, at.y, at.z - over));
}

// On their feet beside the car.
Vector3 standing()
{
  const V o = shiftstage::officer(g_stage);
  return game::vec(o.x, o.y, o.z + 1.f);
}

// Your own character: out of sight where they stood, or beside the car.
void pose(bool on)
{
  if (!game::exists(g_me))
    return;
  if (on)
  {
    game::hide(g_me, false);
    put(g_me, standing());
    game::setInvincible(g_me, true);
    game::clearTasks(g_me, true);
    g_away = false;
  }
  else
  {
    put(g_me, g_home);
    game::setHeading(g_me, g_homeHeading);
    game::hide(g_me, true);
    g_away = true;
  }
  g_posing = on;
  g_faced = 1e6f;
  g_still = false, g_stillAt = core::now() + 0.8;
}

void setScene(double now)
{
  if (uniform::wearing()) // (still in uniform from before the mod was reloaded)
    uniform::takeOff();
  g_me = game::me();
  g_home = game::pos(g_me);
  g_homeHeading = game::heading(g_me);
  pose(false); // first: you aren't in the way yourself
  g_noRoom = !findStage();
  g_view = g_noRoom ? 0 : g_wantView;
  g_cam = CAM::CREATE_CAMERA(kDefaultCamera, FALSE);
  aim(g_view ? shiftstage::carView(g_stage, g_size, shiftpanel::aspect()) : shiftstage::officerView(g_stage, shiftpanel::aspect()));
  if (g_cam >= 0)
  {
    CAM::SET_CAM_ACTIVE(g_cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
  }
  else
    core::log("start screen: the game made no camera");
  g_staged = true;
  g_officerAt = g_carAt = now - 1.0;
}

void dropCar();

// Another place for all of it, in the dark: someone stands in this one, or the car is too big for it.
void moveScene(double now, const char* why)
{
  core::log("start screen: %s: another place", why);
  g_blockedAt = -1;
  g_shownAt = -1;
  dropCar();
  g_noRoom = ++g_moves > kMoves || !findStage();
  if (g_moves > kMoves)
    core::log("start screen: moved %d times: the officer without the car", kMoves);
  if (g_posing)
    pose(true);
  else if (game::exists(g_officer))
  {
    ENTITY::FREEZE_ENTITY_POSITION(g_officer, FALSE);
    put(g_officer, standing());
    g_faced = 1e6f;
    g_still = false, g_stillAt = now + 0.8;
  }
  g_turn = g_orbit = 0.f;
  g_viewAt = -10;
}

// Whether to wait before something is made at its place: TRUE while someone is there. The scene moves if they stay.
bool blocked(double now, const char* why, bool (*inTheWay)())
{
  if (g_blockedAt >= 0 && now < g_nextLook)
    return true;
  g_nextLook = now + 0.15;
  if (!inTheWay())
  {
    g_blockedAt = -1;
    return false;
  }
  if (g_blockedAt < 0)
    g_blockedAt = now;
  else if (now - g_blockedAt > kInTheWay)
    moveScene(now, why);
  return true;
}

void officerTick(double now)
{
  const std::string model = chosenModel();
  const std::string want = model.empty() ? std::string() : model + "|" + std::to_string(g_face);
  if (want != g_officerWant)
    g_officerWant = want, g_officerAt = now, g_officerTries = 0, g_officerFailed = false;
  if (model.empty())
  {
    if (game::exists(g_officer))
      game::removePed(g_officer);
    g_officer = Ped{};
    g_officerIs.clear();
    if (!g_posing)
      pose(true);
    return;
  }
  if (g_officerIs == want && game::exists(g_officer))
    return;
  if (g_officerFailed || (now - g_officerAt < kSettle && (game::exists(g_officer) || g_officerTries)))
    return;
  const uint64_t key = game::modelKey(model.c_str());
  if (!game::loadModel(key, 0))
  {
    if (now - g_officerAt > kPatience)
      g_officerFailed = true, core::log("start screen: %s didn't load", model.c_str());
    return;
  }
  if (!game::exists(g_officer) && !g_noRoom && g_moves <= kMoves &&
      blocked(now, "someone stands where the officer goes", [] {
        return parking::someoneAt(to(shiftstage::officer(g_stage)), 0.6f, parking::look({g_me, g_officer, g_vehicle}));
      }))
    return;
  // The new one stands where the old one does: that one's in nobody's way until it's gone.
  if (game::exists(g_officer))
  {
    ENTITY::SET_ENTITY_COLLISION(g_officer, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(g_officer, TRUE);
  }
  const V o = shiftstage::officer(g_stage);
  const float facing = shiftstage::headingTo(o, shiftstage::officerView(g_stage, shiftpanel::aspect()).at);
  Ped p;
  const bool made = game::createPed(key, standing(), facing, &p);
  game::releaseModel(key);
  if (!made)
  {
    g_officerAt = now; // once more in a moment
    if (++g_officerTries >= 8)
      g_officerFailed = true;
    core::log("start screen: the game didn't make %s (try %d)", model.c_str(), g_officerTries);
    return;
  }
  if (game::exists(g_officer))
    game::removePed(g_officer);
  if (g_posing)
    pose(false);
  put(p, standing());
  g_officer = p;
  g_officerIs = want;
  game::keep(p);
  game::claim(p);
  game::ignoreWorld(p, true);
  game::setInvincible(p, true);
  game::standStill(p, -1);
  g_faced = 1e6f;
  g_still = false, g_stillAt = now + 0.8;
}

void dropCar()
{
  if (game::exists(g_vehicle))
    game::removeVehicle(g_vehicle);
  g_vehicle = Vehicle{};
  g_carIs.clear();
  g_carWhole = false;
  g_flash = -1;
}

// On the parts page, with the highlight on lights, they run (without a sound): what you've put on is what you see. Dark
// again while a piece goes on, so that the new one starts with the others.
void flashTick()
{
  if (!game::exists(g_vehicle) || !g_carWhole)
    return;
  const int on = g_onParts && g_kind >= 0 && carsetup::kind(g_kind).lights && !fleet::customizing(g_vehicle) ? 1 : 0;
  if (on == g_flash || (g_flash < 0 && !on))
    return;
  g_flash = on;
  if (on)
    fleet::lightsOnly(g_vehicle);
  else
    game::siren(g_vehicle, false);
}

void carTick(double now)
{
  const Car& c = chosenCar();
  const std::string want = noCar() || g_noRoom ? std::string() : c.name + "|" + g_key + (c.under >= 0 ? "|" + std::to_string(g_paint) : std::string());
  if (want != g_carWant)
    g_carWant = want, g_carAt = now, g_carTries = 0, g_carFailed = false;
  if (want.empty())
    return dropCar();
  if (g_carIs == want && game::exists(g_vehicle))
  {
    if (!c.parts.empty())
      fleet::customize(g_vehicle, c.setup, g_key);
    flashTick();
    if (!g_carWhole && !fleet::held(g_vehicle))
    {
      // All its parts are on: how big it is decides how far away the camera stands.
      g_carWhole = true;
      Vector3 lo, hi;
      if (game::modelBox(g_vehicle, &lo, &hi) && hi.y - lo.y > 3.f && hi.y - lo.y < 9.f)
      {
        const shiftstage::Size z{(hi.y - lo.y) * 0.5f, std::max(0.8f, std::min(1.3f, (hi.x - lo.x) * 0.5f)),
                                 std::max(1.3f, std::min(2.4f, hi.z - lo.z))};
        if (g_view && std::fabs(z.half - g_size.half) > 0.05f)
          g_from = g_pose, g_viewAt = now;
        g_size = z;
      }
    }
    return;
  }
  if (g_carFailed || now - g_carAt < kSettle)
    return;
  const uint64_t key = c.key();
  if (!game::loadModel(key, 0))
  {
    if (now - g_carAt > kPatience)
      g_carFailed = true, core::log("start screen: the %s didn't load", c.name.c_str());
    return;
  }
  if (game::exists(g_vehicle))
  {
    dropCar(); // its place has to be free: the next one from the next frame on
    return;
  }
  const parking::Size size = parking::sizeOf(key);
  if (size.half > g_need.half + 0.05f || size.wide > g_need.wide + 0.05f)
  {
    // Bigger than the place was looked for: does it fit here too?
    g_need.half = std::max(g_need.half, size.half), g_need.wide = std::max(g_need.wide, size.wide);
    if (!parking::room(carSpot(g_stage), g_need, parking::look({g_me, g_officer, g_vehicle}), true).fits())
      return moveScene(now, "the car is too big for this place");
  }
  if (blocked(now, "someone stands where the car goes", [] {
        const parking::Room r = parking::room(carSpot(g_stage), g_need, parking::look({g_me, g_officer, g_vehicle}), true);
        return r.people + r.cars > 0;
      }))
    return;
  const Vector3 at = to(g_stage.car);
  Vehicle v = c.under >= 0 ? fleet::spawnUndercover(c.under, g_paint, at, g_stage.heading)
                           : fleet::spawnVehicle(c.model, at, g_stage.heading, g_key, g_code);
  if (!game::exists(v))
  {
    g_carAt = now;
    if (++g_carTries >= 6)
      g_carFailed = true;
    core::log("start screen: the game didn't make the %s (try %d)", c.name.c_str(), g_carTries);
    return;
  }
  game::keep(v);
  if (!c.parts.empty())
    fleet::customize(v, c.setup, g_key);
  fleet::buildHidden(v);
  g_vehicle = v;
  g_carIs = want;
  g_carWhole = false;
}

void look(double now, float dt)
{
  const float aspect = shiftpanel::aspect();
  const int view = g_noRoom ? 0 : g_onParts ? 2 : g_wantView; // 2: the car alone, closer
  if (view != g_view)
  {
    if (!view != !g_view)
      (view ? g_turn : g_orbit) = 0.f;
    g_view = view;
    g_from = g_pose, g_viewAt = now;
    g_lookedAt = -1, g_ownLook = false;
  }
  if (g_view == 2)
  {
    // Round to the piece you're choosing, until you turn it yourself.
    if (g_kind != g_lookedAt)
      g_lookedAt = g_kind, g_ownLook = false;
    g_ownLook = g_ownLook || std::fabs(g_look) > 0.05f;
    if (g_ownLook)
      g_orbit -= g_look * 90.f * dt;
    else if (g_kind >= 0)
    {
      const carsetup::Kind& k = carsetup::kind(g_kind);
      float goal = shiftstage::orbitFor(g_stage, k.look);
      if (goal < g_roundLow - 25.f || goal > g_roundHigh + 25.f)
        goal = shiftstage::orbitFor(g_stage, k.orElse);
      goal = std::max(g_roundLow, std::min(g_roundHigh, goal));
      const float left = goal - g_orbit, most = std::min(150.f, 25.f + std::fabs(left) * 3.f) * dt; // (slower as it gets there)
      g_orbit += std::max(-most, std::min(most, left));
    }
    g_orbit = std::max(g_roundLow, std::min(g_roundHigh, g_orbit));
  }
  else if (g_view)
    g_orbit = std::max(g_orbitLow, std::min(g_orbitHigh, g_orbit - g_look * 70.f * dt));
  else
    g_turn = std::fmod(g_turn + g_look * 190.f * dt, 360.f);
  const Pose want = g_view ? shiftstage::carView(g_stage, g_size, aspect, g_orbit, g_view == 2) : shiftstage::officerView(g_stage, aspect);
  const float t = float((now - g_viewAt) / kGlide);
  aim(t < 1.f ? mdtcam::blend(g_from, want, mdtcam::smooth(t)) : want);

  // The officer faces you, a little to the side, turned as you turn them.
  const Ped p = g_posing ? g_me : g_officer;
  if (!game::exists(p))
    return;
  const float h = std::fmod(shiftstage::headingTo(shiftstage::officer(g_stage), shiftstage::officerView(g_stage, aspect).at) +
                                10.f * float(g_stage.side) + g_turn + 720.f, 360.f);
  if (std::fabs(h - g_faced) > 0.3f || now - g_facedAt > 1.0)
  {
    game::setHeading(p, h);
    PED::SET_PED_DESIRED_HEADING(p, game::headingToGame(h));
    g_faced = h, g_facedAt = now;
  }
  if (!g_still && now >= g_stillAt) // on their feet by now: nobody walks into them, and your stick doesn't move you
  {
    g_still = true;
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
  }
}

// Whether there's something to look at yet: until then the picture stays dark behind the choices.
bool someoneThere()
{
  return g_staged && (g_posing || (game::exists(g_officer) && !g_officerIs.empty()) || g_officerFailed);
}

// Everything it made away, and you back where you stood, as you were.
void putBack()
{
  if (game::exists(g_officer))
  {
    game::unclaim(g_officer);
    game::removePed(g_officer);
  }
  g_officer = Ped{};
  dropCar();
  if (game::exists(g_me) && (g_away || g_posing))
  {
    put(g_me, g_home);
    game::setHeading(g_me, g_homeHeading);
    game::hide(g_me, false);
  }
  g_away = g_posing = g_staged = false;
  endCamera();
}

void start(State s, double now)
{
  g_state = s;
  g_since = now;
}

void hostOn(bool on);
stepout::Step g_getOut; // out of the car first, then the screen

// Back to where you were.
void leave(const char* why, double now)
{
  core::log("start screen: closed: %s", why);
  keepParts();
  g_onParts = false;
  hostOn(false);
  if (ui::isOpen())
    ui::close();
  const bool dark = g_staged;
  putBack();
  duty::chooseAgency("");
  if (dark)
    start(State::Revealing, now);
  else
    g_state = State::Closed, shiftpanel::clear();
}

// ---- The page ----
void go()
{
  if (const int s = career::suspendedSeconds())
    return core::notify("You're suspended for another %d:%02d. Turn Career mode off to play anyway.", s / 60, s % 60);
  if (locked(chosenCar()))
    return core::notify("%s: %s", chosenCar().name.c_str(),
                        chosenCar().under >= 0 ? career::unlockText(careerrules::undercover(chosenCar().under)).c_str()
                                               : core::fmt("that car takes the rank of %s.", careerrules::rank(chosenCar().rank).name).c_str());
  hostOn(false);
  ui::close();
  remember();
  start(State::Starting, core::now());
}

ui::Item choice(const char* label, const std::string& value, const std::string& desc, std::function<void(int)> step)
{
  ui::Item it;
  it.label = label;
  it.desc = desc;
  it.value = [value] { return "< " + value + " >"; };
  it.select = [step] { step(1); };
  it.adjust = std::move(step);
  return it;
}

template <class T> void turnTo(T* i, int by, int n)
{
  *i = ((*i + by) % n + n) % n;
}

// ---- The car's parts ----
// What it's made from before your picks ({}: not known until it stands there).
const std::vector<uint32_t>& builtFrom(const Car& c)
{
  return c.built.empty() && g_carIs == g_carWant ? fleet::customBase(g_vehicle) : c.built;
}
int changesOf(const Car& c)
{
  return int(std::count_if(std::begin(c.setup.pick), std::end(c.setup.pick), [](uint32_t p) { return p != carbuild::kAsBuilt; }));
}

std::string nameOf(const std::vector<const carbuild::Part*>& all, uint32_t part)
{
  for (const carbuild::Part* p : all)
    if (p->put[0] == part && part)
      return p->name;
  return "None";
}

void buildParts(ui::Items& items)
{
  // The order they're gone through in: the roof, the front, round to the back, what's small.
  static const int kOrder[] = {carbuild::Bar,  carbuild::BarLights, carbuild::Push, carbuild::Visor,   carbuild::Grille, carbuild::Front,
                               carbuild::Sides, carbuild::Body,     carbuild::Rear, carbuild::Spot,    carbuild::Readers, carbuild::Aerials};
  const carbuild::Table& t = carsetup::table();
  const Car& c = chosenCar();
  const std::vector<uint32_t>& built = builtFrom(c);
  g_views.clear(), g_kinds.clear();
  auto add = [&](ui::Item it, int k) {
    items.push_back(std::move(it));
    g_views.push_back(1), g_kinds.push_back(k);
  };
  {
    ui::Item it;
    it.label = "Car", it.header = true;
    it.value = [name = c.name] { return name; };
    add(std::move(it), -1);
  }
  const bool here = game::exists(g_vehicle) && g_carIs == g_carWant;
  const uint32_t refused = here ? fleet::customRefused(g_vehicle) : 0u;
  if (built.empty())
    add(ui::info("Parts", [] { return std::string("When the car is there"); }, "It's still being built."), -1);
  else
    for (int k : kOrder)
    {
      const std::vector<const carbuild::Part*> all = t.of(c.parts, k);
      if (all.empty() || (k == carbuild::BarLights && carbuild::now(t, c.parts, carbuild::Bar, built, c.setup) == 0))
        continue;
      const uint32_t cur = carbuild::now(t, c.parts, k, built, c.setup), first = carbuild::has(t, c.parts, k, built);
      const bool swap = all.size() == 1 && std::string(all.front()->name) == "On"; // there or not
      const auto step = [k](int by) {
        Car& mine = g_cars[size_t(g_car)];
        carbuild::step(carsetup::table(), mine.parts, k, std::vector<uint32_t>(builtFrom(mine)), &mine.setup, by);
        g_partsChanged = true;
      };
      const std::string value = swap ? (cur ? "ON" : "OFF") : nameOf(all, cur);
      std::string desc = lang::tr(carsetup::kind(k).what);
      if (refused & (1u << k))
        desc = lang::tr(cur ? "The game won't put this on this car. Try another one." : "The game won't take this off this car.");
      else if (cur != first)
        desc += " " + (!first ? lang::tr("The car comes without.")
                       : swap ? lang::tr("The car comes with them.")
                              : core::fmt("The car comes with: %s.", lang::tr(nameOf(all, first)).c_str()));
      ui::Item it = choice(carsetup::kind(k).label, value, desc, step);
      if (swap)
        it.value = [value] { return value; };
      add(std::move(it), k);
    }
  if (c.setup.own())
  {
    ui::Item it = ui::action("Undo", "Everything back to how the car comes.", [] {
      g_undone = g_cars[size_t(g_car)].setup;
      g_cars[size_t(g_car)].setup = carbuild::Setup{};
      g_partsChanged = true;
    });
    it.value = [] { return std::string("Back to how it comes"); };
    add(std::move(it), -1);
  }
  else if (g_undone.own()) // (the same row: the highlight stays on it)
  {
    ui::Item it = ui::action("Undo", "What you had on it before you undid it all.", [] {
      g_cars[size_t(g_car)].setup = g_undone;
      g_undone = carbuild::Setup{};
      g_partsChanged = true;
    });
    it.value = [] { return std::string("Put my picks back"); };
    add(std::move(it), -1);
  }
  add(ui::action("Done", "Your picks are kept: this car has them each shift.", [] { ui::pop(); }), -1);
}

void build(ui::Items& items)
{
  constexpr int kOfficer = 0, kCar = 1;
  g_kinds.clear();
  g_views.clear();
  auto add = [&](ui::Item it, int view) {
    items.push_back(std::move(it));
    g_views.push_back(view);
  };
  const std::string name = duty::shortName(g_dept);
  const std::string home = career::enabled() ? duty::shortName(career::homeDepartment()) : std::string();
  add(choice("Agency", name,
             !career::enabled() ? "Who you work for this shift. Their uniform, their cars, their backup."
             : home.empty()     ? "Your first career shift makes this your department."
                                : core::fmt("Your career department is %s, but you can work a shift for anyone.", home.c_str()),
             [](int by) { chooseAgency(g_agency + by); }), kCar);
  add(choice("Uniform", g_uniforms[size_t(g_uniform)].name,
             ownClothes() ? "You go on duty as you are, with a badge and a duty weapon." : "What you wear on this shift.",
             [](int by) { turnTo(&g_uniform, by, int(g_uniforms.size())); }), kOfficer);
  if (!ownClothes())
  {
    const Uniform& u = g_uniforms[size_t(g_uniform)];
    if (!u.man.empty() && !u.woman.empty())
      add(choice("Officer", asWoman() ? "Woman" : "Man", "Who's in the uniform.", [](int) { g_woman = !asWoman(), g_womanPicked = true; }), kOfficer);
    add(choice("Face", "Show me another", "Somebody else in the same uniform. You play the one you see.", [](int) { ++g_face; }),
        kOfficer);
  }
  {
    const Car& c = chosenCar();
    std::string desc = "The car you see is the one you drive, in the colors of " + name + ".", tag;
    if (c.under >= 0)
    {
      const careerrules::Kit kit = careerrules::undercover(c.under);
      desc = careerrules::issue(kit).gives;
      if (locked(c))
      {
        tag = career::progress(kit); // (withheld by the board, or the rank it takes)
        if (affairs::withheld(kit) > 0)
        {
          desc = career::unlockText(kit);
          desc[0] = char(toupper(static_cast<unsigned char>(desc[0])));
          desc += " Your file is under Discipline on the MDT.";
        }
        else
          desc = core::fmt("Locked in career mode until you make %s. ", careerrules::rank(careerrules::issue(kit).rank).name) + desc;
      }
    }
    else if (locked(c))
    {
      tag = careerrules::rank(c.rank).name;
      desc = core::fmt("Locked in career mode until you make %s. ", tag.c_str()) + desc;
    }
    else if (noCar())
      desc = "You start on foot. Get into any police car you find: it's yours for the shift.";
    if (g_noRoom && !noCar())
      desc = "There's no room for it here: it's parked at the nearest free curb when you start. " + desc;
    ui::Item it = choice("Car", c.name, desc, [](int by) { turnTo(&g_car, by, int(g_cars.size())); });
    it.hint = tag;
    add(std::move(it), kCar);
    if (c.under >= 0)
    {
      const std::vector<std::string> paints = fleet::undercoverPaints();
      g_paint = std::max(0, std::min(int(paints.size()) - 1, g_paint));
      add(choice("Color", paints[size_t(g_paint)], "The colors the game gives its own unmarked police cars.",
                 [n = int(paints.size())](int by) { turnTo(&g_paint, by, n); }), kCar);
    }
    if (!c.parts.empty())
    {
      const int n = changesOf(c);
      ui::Item row = ui::action("Customize", "Its light bar, ram bar, visor and grille lights and the rest: put them on or take "
                                "them off, one by one.", [] { ui::push({kPartsTitle, buildParts}); });
      row.value = [n] { return n == 0 ? std::string("As it comes") : n == 1 ? std::string("1 change") : core::fmt("%d changes", n); };
      add(std::move(row), kCar);
    }
  }
  if (!g_atStation)
  {
    bool own = false;
    const std::string station = duty::startStation(&own);
    add(choice("Start", g_here || station.empty() ? "Right here" : "At the " + station + " station",
               g_here ? "Your shift starts at this curb, in the car you see."
               : own  ? "You're taken to the station, and your car with you."
                      : "You're taken to the nearest station, and your car with you: " + name + " has none of its own.",
               [](int) { g_here = !g_here; }), kCar);
  }
  {
    ui::Items one;
    // The agency stays the one you picked. A car your rank doesn't open makes way for the first one it does.
    career::modeRow(one, [] {
      if (locked(chosenCar()))
        firstOpenCar();
      core::log("start screen: career mode %s, still %s, car: %s", career::enabled() ? "on" : "off", g_dept.c_str(),
                chosenCar().name.c_str());
    });
    for (ui::Item& it : one)
      add(std::move(it), kCar);
  }
  ui::Item it = ui::colored(ui::action("Start shift", noCar()    ? "You start your shift on foot."
                                                    : g_noRoom ? "You start your shift on foot: your car is parked near you."
                                                               : "You start your shift at the wheel.", [] { go(); }),
                            ui::kGreen);
  // (The button's hint isn't drawn, it only turns it gray: the reason is on the button itself.)
  if (locked(chosenCar()))
    it.label = "Locked car", it.hint = "Locked", it.desc = "Pick a car you've unlocked first.";
  if (const int s = career::suspendedSeconds())
    it.label = core::fmt("Suspended: %d:%02d", s / 60, s % 60), it.hint = "Suspended", it.desc = core::fmt("You're suspended for another %d:%02d. Turn Career mode off to play anyway.", s / 60, s % 60);
  add(std::move(it), kCar);
}

// ---- What you do ----
void onInput(const ui::Items&, int*, input::Nav* in)
{
  VhPad pad{};
  const bool have = getPadState(&pad);
  if (in->pad && (pad.buttons & 0x0100))
    *in = input::Nav{}; // LB and the d-pad, A or B: another plugin's
  float x = 0.f;
  if (game::has(kControlNormal))
  {
    const float v = vh::invoke<float>(kControlNormal, int32_t(0), kLookLeftRight);
    x = std::isfinite(v) ? std::max(-3.f, std::min(3.f, v)) : 0.f;
  }
  if (have)
  {
    const float s = float(pad.thumbRX) / 32767.f;
    if (std::fabs(s) > 0.2f)
      x = (s - (s > 0.f ? 0.2f : -0.2f)) / 0.8f;
  }
  g_look = x;
  static int s_wheel = 0;
  static bool s_seen = false;
  VhMouse m{};
  m.size = sizeof(m);
  if (getMouseState(&m))
  {
    const int now = m.wheel / 120, by = s_seen ? now - s_wheel : 0;
    s_wheel = now, s_seen = true;
    if (by > 0)
      in->up = true, in->upN += by;
    else if (by < 0)
      in->down = true, in->downN -= by;
  }
}

// Nothing you press here is the game's: your own character stands out of sight, and stays there.
void block()
{
  blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_MOUSE);
  input::keepPad();
  if (!game::has(kDisableControl))
    return;
  static const std::vector<uint32_t> kKept = [] {
    std::vector<uint32_t> v;
    for (const char* n : {"INPUT_ATTACK", "INPUT_ENTER", "INPUT_JUMP", "INPUT_SPRINT", "INPUT_COVER", "INPUT_DIVE", "INPUT_DUCK",
                          "INPUT_RELOAD", "INPUT_MELEE_ATTACK", "INPUT_MELEE_ATTACK_LIGHT", "INPUT_MELEE_ATTACK_HEAVY",
                          "INPUT_MELEE_BLOCK", "INPUT_MELEE_GRAPPLE", "INPUT_TALK", "INPUT_PICKUP", "INPUT_LOOT", "INPUT_CONTEXT",
                          "INPUT_CONTEXT_SECONDARY", "INPUT_INTERACT_POS", "INPUT_INTERACT_NEG", "INPUT_TOGGLE_HOLSTER",
                          "INPUT_SPECIAL_ABILITY", "INPUT_NEXT_CAMERA", "INPUT_SWITCH_CHARACTER", "INPUT_PHONE", "INPUT_AIM",
                          "INPUT_MOVE_LR", "INPUT_MOVE_UD", "INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE", "INPUT_VEH_HANDBRAKE",
                          "INPUT_VEH_HORN", "INPUT_VEH_EXIT"})
      v.push_back(core::joaat(n));
    v.push_back(kLookLeftRight);
    return v;
  }();
  for (uint32_t c : kKept)
    vh::invoke<void>(kDisableControl, int32_t(0), c, TRUE);
}

shiftpanel::Info info()
{
  shiftpanel::Info i;
  i.callsign = radio::callsign();
  if (!g_onParts)
    career::standing(&i.rank, &i.next, &i.part);
  if (!g_staged || (!g_officerFailed && !g_posing && !game::exists(g_officer)))
    i.busy = "Your officer is getting dressed";
  else if (g_officerFailed)
    i.busy = "";
  else if (!noCar() && !g_noRoom && !g_carFailed && (!game::exists(g_vehicle) || fleet::held(g_vehicle) || g_carIs != g_carWant))
    i.busy = "Bringing the car round";
  else if (g_onParts && fleet::customizing(g_vehicle))
    i.busy = "Fitting the parts";
  i.canLook = someoneThere();
  return i;
}

void onDraw(const ui::View& v)
{
  const double now = core::now();
  g_drew = true;
  if (v.sel >= 0 && v.sel < int(g_views.size()))
    g_wantView = g_views[size_t(v.sel)];
  g_kind = v.sel >= 0 && v.sel < int(g_kinds.size()) ? g_kinds[size_t(v.sel)] : -1;
  const float dark = g_shownAt < 0 ? std::min(1.f, float((now - g_since) / kShade))
                                   : std::max(0.f, 1.f - float((now - g_shownAt) / kUnshade));
  shiftpanel::draw(v, info(), dark, now);
}

void hostOn(bool on)
{
  static const ui::Host s_host{onInput, onDraw, block};
  ui::setHost(on ? &s_host : nullptr);
}

shiftpanel::Cover coverText()
{
  bool own = false;
  const std::string station = duty::startStation(&own);
  const bool here = g_here || g_atStation || station.empty();
  return {duty::shortName(g_dept), radio::callsign(), here ? "Getting your gear" : "On your way to the " + station + " station"};
}

// Behind the dark: you become the officer you saw, go where the shift starts, and get into the car you saw.
void begin(double now)
{
  const std::string dept = g_dept, model = chosenModel();
  const bool here = g_here || g_atStation;
  bool dressed = false;
  if (model.empty())
  {
    if (!g_posing)
      pose(true);
    game::hide(g_me, false); // (yours to move again, and to hurt)
    dressed = true;
  }
  else if (game::exists(g_officer) && g_officerIs == g_officerWant)
  {
    game::unclaim(g_officer);
    game::setInvincible(g_officer, false);
    ENTITY::FREEZE_ENTITY_POSITION(g_officer, FALSE);
    dressed = uniform::become(g_officer, model.c_str());
    if (dressed)
      g_officer = Ped{};
  }
  if (!dressed)
  {
    // As the page in the menu does it: the uniform is loaded again there, or the next best one.
    core::log("start screen: you couldn't take over the officer: changing where you stood");
    putBack();
    duty::chooseAgency(dept);
    duty::clockInHere(model, here);
    return start(State::Revealing, core::now());
  }
  if (noCar() || g_noRoom || g_carIs != g_carWant)
    dropCar();
  const Vehicle car = g_vehicle;
  if (g_flash == 1 && game::exists(car))
    game::siren(car, false);
  g_flash = -1;
  g_vehicle = Vehicle{};
  g_away = g_posing = g_staged = false; // it's your shift's now, not this screen's
  duty::chooseAgency(dept);
  endCamera(); // before you go: the game loads the world round its camera
  if (!here)
    duty::travel();
  duty::startShift(dept, car, chosenCar().model.empty() ? 0 : chosenCar().model.front().key);
  core::log("start screen: on duty %.1f s after you started the shift", core::now() - now);
  start(State::Revealing, core::now());
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("start_screen", 1) != 0;
  g_loaded = true;
}
} // namespace

bool usable()
{
  if (!g_loaded)
    loadSettings();
  return g_enabled && cameraThere();
}

bool up()
{
  return g_state != State::Closed;
}

void open()
{
  if (g_state == State::Revealing)
    g_state = State::Closed;
  if (up() || duty::on())
    return;
  const Ped me = game::me();
  if (!game::exists(me) || game::dead(me))
    return;
  if (game::inVehicle(me)) // (suspended: it opens all the same, Career mode is switched off here; go() holds you back)
  {
    if (!g_getOut.begin())
      core::notify("Get out of your vehicle first, then go on duty.");
    else if (g_getOut.waiting())
      ui::close();
    return;
  }
  g_getOut.cancel();
  const double now = core::now();
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_here = ini.geti("start_here", 0) != 0;
  }
  g_atStation = duty::atStation();
  g_woman = duty::gender() == 1 || (duty::gender() == 2 && core::chance(0.5f));
  g_paint = duty::undercoverPaint();
  startingAgency();
  g_staged = g_away = g_posing = false;
  g_onParts = g_ownLook = g_partsChanged = false;
  g_undone = carbuild::Setup{};
  g_kind = g_lookedAt = g_flash = -1;
  g_officerIs.clear(), g_officerWant.clear(), g_carIs.clear(), g_carWant.clear();
  g_officerFailed = g_carFailed = g_carWhole = g_womanPicked = g_still = false;
  g_size = shiftstage::Size{};
  g_need = parking::Size{};
  g_noRoom = false;
  g_moves = 0;
  g_blockedAt = -1;
  g_turn = g_orbit = g_look = 0.f;
  g_wantView = g_view = 0;
  g_viewAt = -10;
  g_shownAt = -1;
  g_last = now;
  start(State::Open, now);
  hostOn(true);
  ui::dropPages();
  ui::push({kTitle, build});
  radio::sfx(radio::Sfx::Open);
  core::log("start screen: open, %s", g_dept.c_str());
}

void tick(double now)
{
  g_drew = false;
  if (g_state == State::Closed)
  {
    if (g_getOut.waiting() && (duty::on() || ui::isOpen() || input::screenTaken())) // you're doing something else
      g_getOut.cancel();
    switch (g_getOut.tick(now))
    {
    case stepout::Now::Out: open(); break;
    case stepout::Now::Stuck: core::notify("Get out of your vehicle first, then go on duty."); break;
    default: break;
    }
    return;
  }
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  if (g_state == State::Revealing)
    return;
  if (g_state == State::Open)
  {
    if (!ui::isOpen())
      return leave("you left", now);
    g_onParts = ui::pageTitle() == kPartsTitle;
    if (!g_onParts && ui::pageTitle() != kTitle)
      return leave("the police menu was opened", now);
    if (!g_onParts)
    {
      keepParts();
      g_undone = carbuild::Setup{};
    }
  }
  else
    g_onParts = false;
  if (g_state == State::Starting && ui::isOpen())
    ui::close(); // (the menu key in the dark)
  if (g_staged && (game::me() != g_me || game::dead(g_me)))
    return leave("your character changed", now);
  if (!g_staged)
  {
    if (now - g_since >= kShade) // it's dark: nobody sees the scene being set
      setScene(now);
    return;
  }
  for (uint64_t f : {kTraffic, kRandomTraffic}) // no more cars come by between you and the picture
    if (game::has(f))
      vh::invoke<void>(f, 0.f);
  officerTick(now);
  carTick(now);
  look(now, dt);
  if (g_shownAt < 0 && someoneThere())
  {
    g_shownAt = now;
    core::log("start screen: the picture is there after %.1f s", now - g_since);
  }
  if (g_state == State::Starting && now - g_since > 0.3)
  {
    const bool officer = chosenModel().empty() || g_officerFailed || (game::exists(g_officer) && g_officerIs == g_officerWant);
    const bool car = noCar() || g_noRoom || g_carFailed || (game::exists(g_vehicle) && g_carIs == g_carWant && !fleet::held(g_vehicle));
    if ((officer && car) || now - g_since > kCarWait)
      begin(now);
  }
}

void after()
{
  const double now = core::now();
  if (g_state == State::Open && !g_drew)
    shiftpanel::redraw();
  else if (g_state == State::Starting)
  {
    block();
    shiftpanel::cover(coverText(), std::min(1.f, float((now - g_since) / 0.25)), now);
  }
  else if (g_state == State::Revealing)
  {
    const float t = float((now - g_since) / 0.6);
    if (t >= 1.f)
    {
      g_state = State::Closed;
      shiftpanel::clear();
    }
    else
      shiftpanel::cover({}, 1.f - t, now);
  }
}

void redraw()
{
  if (g_state == State::Starting)
  {
    block();
    shiftpanel::cover(coverText(), 1.f, core::now());
  }
  else
    shiftpanel::redraw();
}

void keepInput()
{
  block();
}

void clear()
{
  g_getOut.cancel();
  if (g_state == State::Closed)
    return;
  keepParts();
  g_onParts = false;
  hostOn(false);
  putBack();
  if (g_state != State::Revealing)
    duty::chooseAgency("");
  g_state = State::Closed;
  shiftpanel::clear();
}

void reload()
{
  g_loaded = false;
}
} // namespace shiftscreen
