// The coroner: someone EMS couldn't revive is collected. A plain white van with two attendants (the game's funeral home
// staff) is made out of sight, drives in with the traffic, no lights, and stops by the body. They take the gurney out of
// the back, wheel it over and put it down alongside, kneel by the body, lift it onto the gurney, wheel it back, load it
// and drive off.
//
// The gurney (prop_am_gurney_01a) is fixed to whoever pushes it, in their hands: their upper body holds the pose of the
// game's own paramedics pushing this same gurney while their legs walk. Where everything goes (the hands, the patient)
// is that scene's too: gurney.h. A thing that changes hands slides over to its new place, it never jumps there.
//
// A body can't be laid on anything as it is (it's a ragdoll, its own point a metre above it: fixed to the gurney it lay
// on the ground under it), so it is posed: game::layOut and the clip of the patient in that scene. Where its hips are
// is looked at afterwards and put right. When that didn't hold, the body is taken out of the world where you can't see
// it, or (coroner_in_view = 1) after a while with both of them standing over it.
#include "anim.h"
#include "clearway.h"
#include "fleet.h"
#include "gurney.h"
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
  Load,    // kneeling by the body, then up onto the gurney
  ToVan,
  Stow,    // into the back, doors shut
  Board,
  Leaving
};

constexpr uint64_t kDoorOpen = 0x5B98DBEDAAF31C6Dull, kDoorShut = 0xE02F15F695C3DB46ull;
constexpr uint64_t kFreeze = 0x294E68AB82610485ull, kAttach = 0x54F86920946442C7ull;
constexpr uint32_t kPlainVan = 0x282DF691u; // the Speedo's own white panel van: no wrap, no roof rack, nothing inside
constexpr int kStyle = 0x001040BF; // with the traffic, steering round what stands in its lane (as Code 2 units)

// The game's clips.
constexpr uint32_t kStretcher = 0x67D5C514u; // scripted@non_interactive_events@vehicle@paramedic_load@stretcher@g
constexpr anim::Clip kPush{kStretcher, 0x615E042Du};      // action_ped_00: 19.9 s, both hands on the bar from 4.0 to 5.5
constexpr anim::Clip kPatient{kStretcher, 0xDEF67818u};   // scenariostretcher_ped_02: on their back, still
constexpr anim::Clip kLegsDown{kStretcher, 0x96ADDC0Au};  // scenariostretcher_object_00a: the gurney standing
constexpr anim::Clip kLegsUp{kStretcher, 0x6FB3893Cu};    // loopinside_object_00a: as it is inside a vehicle
constexpr float kPushAt = 4.5f / 19.9f;
constexpr uint32_t kUpperBody = 0xA2D3A818u; // upperbodynomover_filter: all but the legs
// ambient@scenarios@kneel@inspect@ground@male_a@average@...
constexpr uint32_t kKneelIn = 0xB925A009u, kKneelBase = 0x6B4DB6F4u, kKneelOut = 0x9A14288Eu;
constexpr anim::Clip kDown[2] = {{kKneelIn, 0x5055E0ADu}, {kKneelIn, 0xBB0525E2u}}; // enter_front_rf 5.0 s, _lf 5.6 s
constexpr float kDownFrom[2] = {0.52f, 0.57f}; // (they stand about before that)
constexpr double kDownFor = 2.3;
constexpr anim::Clip kKneeling{kKneelBase, 0x44E21C90u};  // base, goes round
constexpr anim::Clip kUp{kKneelOut, 0xE9BFF8C2u};         // exit_front: on their feet after 1.2 of 3.6 s
constexpr uint32_t kDicts[] = {kStretcher, kKneelIn, kKneelBase, kKneelOut};

constexpr float kFloor = -0.07f;  // the Speedo's cargo floor, in its own frame (its tyres stand at -0.83)
constexpr float kInVan = -1.1f;   // the gurney in the back, along the van

bool g_enabled = true, g_inView = true, g_loaded = false;
float g_bodyUp = 0.f; // coroner_body_up: the body higher (or lower) on the gurney, metres

Stage g_stage = Stage::None;
int g_gen = 0; // goes up when everything is put away: a van still being made then is taken apart
Vehicle g_van;
Ped g_crew[2]; // the first drives and pushes the gurney
Entity g_gurney;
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

// Something fixed to something else, and moved over to its place there a little every frame.
struct Slide
{
  Entity child, parent;
  gurney::Place from, to, at;
  gurney::Pace pace;
  double start = 0, dur = 0;
  bool on = false; // still on its way
};
Slide g_bed, g_load; // the gurney (in the van, or in the pusher's hands); the body on it

bool g_held = false;    // the gurney is in the pusher's hands
bool g_out = false;     // it's out of the van
bool g_reaching = false; // the pusher's hands are where the bar is, or will be
double g_poseAt = 0;    // the pushing pose was last asked for
int g_poses = 0;
bool g_toldHands = false;
int g_folds = -1;       // its legs fold as the game's clip has them: -1 not known yet
double g_foldAt = 0;
int g_foldLooks = 0;
float g_roll = -1.f, g_tip = 0.f; // on its wheels, in the pusher's hands: its height and its tilt
double g_groundAt = 0;
float g_wantRoll = -1.f, g_wantTip = 0.f;
double g_lastTick = 0;
int g_self = -1;        // "to themselves" when something is fixed to a person (the game's scripts pass that)
int g_loose = 0;
int g_grab = 0;         // fetching the gurney where it stands
double g_grabAt = 0;
gurney::Rest g_rest;    // where it goes beside the body
Vector3 g_restFor{};    // the body lay there then
int g_fixes = 0;        // its place on the gurney was put right that often
double g_layAt = 0;
double g_patientAt = 0; // the pose of the one on the gurney was last asked for

// Someone on their way somewhere.
struct Walk
{
  Vector3 to{};
  double at = -1, still = 0;
};
Walk g_walk[2];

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
  g_grab = 0;
  g_walk[0] = g_walk[1] = Walk{};
}

bool clips()
{
  bool all = true;
  for (uint32_t d : kDicts)
    all = anim::ready(d) && all;
  return all;
}

// Where a point in the world is in something's own frame (its right, forward and up, as the game has them).
Vector3 inFrame(const Entity& of, Vector3 at)
{
  const Vector3 o = game::pos(of);
  float r[3];
  for (int i = 0; i < 3; ++i)
  {
    const Vector3 e = game::offset(of, i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f);
    r[i] = (e.x - o.x) * (at.x - o.x) + (e.y - o.y) * (at.y - o.y) + (e.z - o.z) * (at.z - o.z);
  }
  return game::vec(r[0], r[1], r[2]);
}

gurney::Place placeIn(const Entity& parent, Vector3 at, float heading)
{
  const Vector3 p = inFrame(parent, at);
  gurney::Place r;
  r.x = p.x, r.y = p.y, r.z = p.z;
  r.yaw = gurney::turn(heading - game::heading(parent));
  return r;
}

void fix(const Entity& child, const Entity& parent, const gurney::Place& p, bool fresh)
{
  if (!game::exists(child) || !game::exists(parent) || !game::has(kAttach))
    return;
  if (fresh)
  {
    if (game::has(kFreeze))
      ENTITY::FREEZE_ENTITY_POSITION(child, FALSE);
    game::detach(child);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(child, parent, FALSE);
  }
  // (To someone walking: to themselves, not to a bone of theirs, which sways with every step.)
  const bool person = parent == g_crew[0];
  ENTITY::ATTACH_ENTITY_TO_ENTITY(child, parent, person ? g_self : 0, game::vec(p.x, p.y, p.z),
                                  game::vec(game::degreesToRot(p.pitch), 0.f, game::degreesToRot(p.yaw)), FALSE, FALSE, FALSE,
                                  FALSE, 2);
}

// From where it is now over to its place, in SECONDS.
void slide(Slide& s, const Entity& child, const Entity& parent, const gurney::Place& from, const gurney::Place& to, double seconds,
           double now, const gurney::Pace& pace = gurney::Pace{})
{
  const bool fresh = !(s.child == child) || !(s.parent == parent) || !game::attached(child);
  s.child = child;
  s.parent = parent;
  s.from = from, s.to = to, s.pace = pace;
  s.start = now, s.dur = seconds;
  s.on = seconds > 0;
  s.at = s.on ? from : to;
  fix(child, parent, s.at, fresh);
}

void slideTick(Slide& s, double now)
{
  if (!s.on)
    return;
  if (!game::exists(s.child) || !game::exists(s.parent) || !game::attached(s.child))
  {
    s.on = false;
    return;
  }
  const float k = float((now - s.start) / s.dur);
  s.at = gurney::between(s.from, s.to, std::min(1.f, k), s.pace);
  if (k >= 1.f)
    s.at = s.to, s.on = false;
  fix(s.child, s.parent, s.at, false);
}

// The pusher's hands on the bar (or held out for it), kept there while they walk.
void hands(bool on, double now)
{
  g_reaching = on;
  const Ped& a = g_crew[0];
  if (!on)
  {
    anim::stop(a, kPush);
    return;
  }
  if (now < g_poseAt || anim::playing(a, kPush) || !anim::ready(kStretcher))
    return;
  anim::How how;
  how.from = kPushAt;
  how.rate = 0.002f; // held there: nothing of it moves for a second and a half
  how.in = 0.35f, how.out = 0.35f;
  how.filter = kUpperBody;
  how.flags = anim::kWhileWalking | anim::kLoop;
  anim::play(a, kPush, how);
  g_poseAt = now + 0.6;
  ++g_poses;
}

gurney::Place inHands()
{
  gurney::Place p = gurney::kInHands;
  p.z = g_roll, p.pitch = g_tip;
  return p;
}

// It's in the pusher's hands now, wherever it was: the last bit it comes over by itself.
void take(double now)
{
  g_roll = g_wantRoll = -1.f, g_tip = g_wantTip = 0.f;
  const gurney::Place from = placeIn(g_crew[0], game::pos(g_gurney), game::heading(g_gurney));
  hands(true, now);
  slide(g_bed, g_gurney, g_crew[0], from, inHands(), 0.5, now);
  g_held = g_out = true;
  g_toldHands = false;
}

// Out of their hands, standing where it is.
void setDown(double now)
{
  hands(false, now);
  g_bed = Slide{};
  g_held = false;
  if (!game::exists(g_gurney))
    return;
  game::detach(g_gurney);
  if (game::has(kFreeze))
    ENTITY::FREEZE_ENTITY_POSITION(g_gurney, TRUE);
}

// Pushed along: on its wheels, up and down with the ground under them.
void rollTick(double now, float dt)
{
  if (!g_held || !game::exists(g_gurney))
    return;
  hands(true, now);
  const Ped& a = g_crew[0];
  if (now >= g_groundAt)
  {
    g_groundAt = now + 0.1;
    const Vector3 p = game::pos(a), n = game::offset(a, 0.f, gurney::kInHands.y - gurney::kNearWheels, 0.f),
                  f = game::offset(a, 0.f, gurney::kInHands.y - gurney::kFarWheels, 0.f);
    const float zn = fleet::onGround(game::vec(n.x, n.y, p.z - 1.f)).z - p.z, zf = fleet::onGround(game::vec(f.x, f.y, p.z - 1.f)).z - p.z;
    // (A drop or a wall there is no ground to roll on.)
    if (std::fabs(zn + 1.f) < 0.5f && std::fabs(zf + 1.f) < 0.6f)
    {
      gurney::onWheels(zn, zf, &g_wantRoll, &g_wantTip);
      g_wantRoll = std::max(-1.35f, std::min(-0.75f, g_wantRoll));
      g_wantTip = std::max(-14.f, std::min(14.f, g_wantTip));
    }
  }
  const float z = gurney::towards(g_roll, g_wantRoll, 1.2f * dt), tip = gurney::towards(g_tip, g_wantTip, 60.f * dt);
  const bool moved = std::fabs(z - g_roll) > 0.0005f || std::fabs(tip - g_tip) > 0.05f;
  g_roll = z, g_tip = tip;
  if (g_bed.on)
  {
    g_bed.to = inHands();
    slideTick(g_bed, now);
    return;
  }
  if (!game::attached(g_gurney))
  {
    if (++g_loose == 5 && g_self < 0)
    {
      g_self = 0;
      core::log("coroner: the gurney doesn't stay in the pusher's hands: fixed to their middle bone instead");
    }
    slide(g_bed, g_gurney, a, inHands(), inHands(), 0, now);
  }
  else if (moved)
    fix(g_gurney, a, inHands(), false);
  // Once each time they take it: whether the hands really are on the bar.
  if (!g_toldHands && now - g_poseAt > 1.0)
  {
    g_toldHands = true;
    float off[2] = {-1.f, -1.f};
    for (int i = 0; i < 2; ++i)
    {
      Vector3 h;
      if (anim::bone(a, i == 0 ? "skel_l_hand" : "skel_r_hand", &h))
        off[i] = game::dist(h, game::offset(g_gurney, i == 0 ? gurney::kBarX : -gurney::kBarX, gurney::kBarY, gurney::kBarZ));
    }
    core::log("coroner: pushing the gurney: hands %.2f and %.2f m from its bar (pose playing: %s, asked for %d times)", off[0], off[1],
              anim::playing(a, kPush) ? "yes" : "no", g_poses);
  }
}

// On their back, still, for as long as they're laid out (someone let go of that pose would get to their feet).
void patient(const Ped& p, double now)
{
  if (!game::laidOut(p) || now < g_patientAt || anim::playing(p, kPatient) || !anim::ready(kStretcher))
    return;
  anim::How how;
  how.in = 0.f;
  how.flags = anim::kLoop;
  anim::play(p, kPatient, how);
  g_patientAt = now + 0.1;
}

// The gurney in the back of the van. With its legs folded it hangs lower: its bed stays at the height it had outside.
gurney::Place inVan()
{
  gurney::Place p;
  p.y = kInVan;
  p.z = kFloor - (g_folds == 1 ? gurney::kFolded : 0.f);
  p.yaw = 180.f;
  return p;
}

void legs(bool up, float seconds)
{
  if (g_folds != 1 || !game::exists(g_gurney) || !anim::ready(kStretcher))
    return;
  anim::How how;
  how.in = seconds;
  how.flags = anim::kLoop;
  anim::play(g_gurney, up ? kLegsUp : kLegsDown, how);
}

// On the way there, out of your sight: does the game fold its legs? Looked at on the gurney itself (more than once: far
// away the game may not move it yet), for the LAST time when they arrive.
void tryLegs(double now, bool last)
{
  if (g_folds >= 0 || !game::exists(g_gurney))
    return;
  if (g_foldAt == 0 && !last)
  {
    if (!anim::ready(kStretcher))
      return;
    anim::How how;
    how.in = 0.1f;
    how.flags = anim::kLoop;
    anim::play(g_gurney, kLegsUp, how);
    g_foldAt = now + 1.5;
    return;
  }
  if (now < g_foldAt && !last)
    return;
  Vector3 w{};
  const bool known = anim::bone(g_gurney, "wheel1_l", &w);
  const float up = known ? inFrame(g_gurney, w).z : -1.f;
  if (up < 0.5f && !last)
  {
    g_foldAt = now + 1.5;
    ++g_foldLooks;
    return;
  }
  g_folds = up > 0.5f ? 1 : 0;
  if (!g_folds)
    anim::stop(g_gurney, kLegsUp);
  slide(g_bed, g_gurney, g_van, inVan(), inVan(), 0, now);
  core::log("coroner: the gurney's legs %s (a wheel is %.2f m up, looked at %d times: 0.12 standing, 0.69 folded); the van has %d parts",
            g_folds ? "fold" : "stay down", up, g_foldLooks + 1, int(vparts::list(g_van).size()));
}

void doors(bool open)
{
  for (int door : {2, 3}) // the two at the back
    if (open && game::has(kDoorOpen))
      VEHICLE::SET_VEHICLE_DOOR_OPEN(g_van, door, FALSE, FALSE);
    else if (!open && game::has(kDoorShut))
      VEHICLE::SET_VEHICLE_DOOR_SHUT(g_van, door, FALSE);
}

// Where the one with the gurney stands behind the van, the gurney between them and it (BACK metres further off).
Vector3 behindVan(float back = 0.f)
{
  return game::offset(g_van, 0.f, -(game::halfLength(g_van, 2.8f) + 0.15f + gurney::kEnd + gurney::kInHands.y + back), 0.f);
}

Vector3 besideDoors()
{
  return game::offset(g_van, 1.4f, -(game::halfLength(g_van, 2.8f) + 0.8f), 0.f);
}

void walk(const Ped& p, Vector3 at, float pace = 1.f)
{
  if (!game::moveTo(p, at, pace))
    game::runTo(p, at);
}

// On their way there, sent again when they stopped short. TRUE: there (within TIGHT), or as near as they get (CLOSE).
bool reached(int who, Vector3 to, float tight, float close, double now)
{
  Walk& w = g_walk[who];
  const Ped& p = g_crew[who];
  const float d = game::dist2d(game::pos(p), to);
  if (d < tight)
    return true;
  if (w.at < 0 || game::dist2d(to, w.to) > 0.3f)
  {
    walk(p, to);
    w.to = to, w.at = w.still = now;
  }
  if (game::speed(p) > 0.25f)
    w.still = now;
  else if (now - w.still > 1.2)
  {
    if (d < close)
      return true;
    if (now - w.at > 3.0)
    {
      walk(p, to);
      w.at = w.still = now;
    }
  }
  return false;
}

// Turned that way (degrees) at the pace of someone turning on the spot: with the gurney in hand its far end goes a long way.
bool turned(const Ped& p, float heading, float dt)
{
  const float off = gurney::turn(heading - game::heading(p));
  if (std::fabs(off) < 2.f)
    return true;
  float h = gurney::turn(game::heading(p) + std::max(-110.f * dt, std::min(110.f * dt, off)));
  if (h < 0.f)
    h += 360.f;
  PED::SET_PED_DESIRED_HEADING(p, game::headingToGame(h));
  game::setHeading(p, h);
  return false;
}

// Where a body lies: its hips, and the way to its head.
void lie(const Ped& body, Vector3* hips, Vector3* head)
{
  const Vector3 b = game::pos(body);
  if (!anim::bone(body, "skel_pelvis", hips))
    *hips = game::vec(b.x, b.y, fleet::onGround(b).z + 0.1f);
  if (!anim::bone(body, "skel_head", head))
    *head = *hips;
}

// Beside the body, on the side they come from, unless the ground isn't level with it there.
void planRest(const Ped& body)
{
  Vector3 hips, head;
  lie(body, &hips, &head);
  const Vector3 from = game::pos(g_crew[0]);
  for (int other = 0; other < 2; ++other)
  {
    g_rest = gurney::restBeside(hips.x, hips.y, head.x, head.y, from.x, from.y, other == 1);
    const float z = fleet::onGround(game::vec(g_rest.gx, g_rest.gy, hips.z)).z, s = fleet::onGround(game::vec(g_rest.sx, g_rest.sy, hips.z)).z;
    if (std::fabs(z - hips.z) < 0.5f && std::fabs(s - hips.z) < 0.6f)
      break;
    if (other == 1)
      g_rest = gurney::restBeside(hips.x, hips.y, head.x, head.y, from.x, from.y);
  }
  g_restFor = hips;
}

// The pusher goes to the feet end of the gurney where it stands, faces it and takes it. TRUE once it's in their hands.
bool fetch(double now, float dt)
{
  if (g_held)
    return true;
  const Ped& a = g_crew[0];
  if (g_grab == 0)
  {
    g_grab = 1;
    g_grabAt = now;
    g_walk[0] = Walk{};
  }
  float x, y;
  gurney::standAt(&x, &y);
  const double in = now - g_grabAt;
  if (g_grab == 1)
  {
    const Vector3 at = game::offset(g_gurney, x, y, 0.f);
    const bool late = in > 14.0 && (game::dist2d(game::pos(a), at) < 2.5f || in > 25.0 || !seen(a) || !seen(g_gurney));
    if (reached(0, at, 0.3f, 1.f, now) || late)
    {
      game::clearTasks(a, false);
      g_grab = 2;
      g_grabAt = now;
    }
  }
  else if (turned(a, game::heading(g_gurney) - gurney::kInHands.yaw, dt) || in > 2.5)
  {
    // Hands out first, then it comes the last few centimetres.
    if (g_grab == 2)
    {
      hands(true, now);
      g_grab = 3;
      g_grabAt = now;
    }
    else if (in > 0.3)
    {
      take(now);
      g_grab = 0;
    }
  }
  return g_held;
}

void letBodyGo(const Ped& p)
{
  if (!game::exists(p))
    return;
  if (g_onGurney || game::laidOut(p))
    game::detach(p);
  game::layDown(p);
  game::unclaim(p);
  game::release(p);
}

// The one being seen to is done with (collected, gone, or out of reach).
void nextBody()
{
  if (!g_queue.empty())
    g_queue.erase(g_queue.begin());
  g_onGurney = false;
  g_load = Slide{};
}

// The van, its crew and the gurney: out of the world where you can't see them (FORCE: LPDFR stops; what you see is let
// go), else the game's.
void putAway()
{
  game::blipRemove(g_blip);
  if (g_reaching || g_held)
    hands(false, 0);
  g_held = g_out = g_reaching = false;
  g_bed = g_load = Slide{};
  for (uint32_t d : kDicts)
    anim::drop(d);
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

// It can't go on: the one being seen to is left to the game. (With theirs in the van already, the first in line is
// somebody still waiting: they keep their place, for the next van.)
void callOff(const char* why)
{
  core::log("coroner: called off (%s), %d left", why, int(g_queue.size()));
  if (g_stage < Stage::ToVan || g_onGurney)
  {
    if (!g_queue.empty())
      letBodyGo(g_queue.front());
    nextBody();
  }
  putAway();
  g_callAt = core::now() + 20.0; // another van for anyone else waiting
}

void make(int gen, Vector3 at, float heading)
{
  const double t0 = core::now();
  const uint64_t van = game::modelKey("speedo"), bed = game::modelKey("prop_am_gurney_01a");
  Vehicle v;
  bool plain = false;
  if (game::loadModel(van, 4000))
    if (game::createVehicle(van, at, heading, &v))
    {
      // (The game makes a Speedo in one of its many versions: a florist's, a plumber's with ladders on the roof.)
      plain = game::applyPreset(v, kPlainVan);
      fleet::keepRolling(v);
    }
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
  g_held = g_out = g_reaching = false;
  g_poseAt = 0;
  g_poses = 0;
  g_folds = -1;
  g_foldAt = 0;
  g_foldLooks = 0;
  g_bed = g_load = Slide{};
  if (game::exists(gurney))
  {
    game::keep(gurney);
    slide(g_bed, gurney, v, inVan(), inVan(), 0, now);
  }
  clips();
  g_blip = game::blipAdd(game::pos(v), "blip_style_cop_persistent", "blip_car");
  game::blipColour(g_blip, {"color_grey", "color_white"});
  g_best = 1e9f;
  g_progressAt = now;
  g_slowSince = 0;
  g_moved = g_taken = 0;
  g_drive.reset();
  g_off = offroad::Ride{};
  setStage(Stage::Driving, now);
  core::log("coroner: van made in %.0f ms, %.0f m away, %s; gurney %s", (now - t0) * 1000.0, game::distTo(v),
            plain ? "the plain white one" : "NOT made plain (the game has no presets here)",
            game::exists(gurney) ? "aboard" : "MISSING");
  radio::say(core::fmt("Copy medic unit, coroner is en route to %s.", radio::district(g_goal).c_str()), true);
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
  const float dt = float(std::max(0.0, std::min(0.1, now - g_lastTick)));
  g_lastTick = now;
  // Bodies that are gone (or on their feet again) are off the list.
  for (size_t i = g_queue.size(); i-- > 0;)
    if (!game::exists(g_queue[i]) || !game::dead(g_queue[i]))
    {
      if (game::exists(g_queue[i]))
        letBodyGo(g_queue[i]);
      if (i == 0)
        g_onGurney = false, g_load = Slide{};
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
    g_out = g_out || (g_stage == Stage::Unload && g_step >= 2 && game::exists(g_gurney)); // (on its way out)
    const bool out = g_out;                                                              // wheeled back first
    game::clearTasks(a, false);
    game::clearTasks(b, false);
    setStage(out ? Stage::ToVan : Stage::Board, now);
    return;
  }
  const Ped body = g_queue.empty() ? Ped{} : g_queue.front();
  if (g_held)
    rollTick(now, dt);
  else
    slideTick(g_bed, now);
  slideTick(g_load, now);
  if (body.valid())
    patient(body, now);
  // Knocked down with the gurney in hand: it stays where it is until they're up again.
  if (g_held && game::ragdoll(a))
  {
    setDown(now);
    g_walk[0] = Walk{};
    g_grab = 0;
  }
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
    tryLegs(now, false);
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
      tryLegs(now, true);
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
    const bool have = game::exists(g_gurney) && !g_out;
    if (g_step == 0)
    {
      reached(1, besideDoors(), 0.4f, 1.5f, now);
      if (reached(0, behindVan(), 0.35f, 1.2f, now) || in > 25.0)
      {
        game::clearTasks(a, false);
        doors(true);
        g_step = 1;
        g_nextTask = now + 1.4;
      }
    }
    else if (g_step == 1)
    {
      const bool round = turned(a, game::heading(g_van), dt);
      if (now < g_nextTask || (!round && now < g_nextTask + 2.0))
        break;
      if (!have || game::dist2d(game::pos(a), game::pos(g_van)) > 9.f)
      {
        if (have)
          core::log("coroner: the pusher is %.0f m from the van: the gurney stays in", game::dist2d(game::pos(a), game::pos(g_van)));
        setStage(Stage::ToBody, now);
        break;
      }
      // Out it comes, to the hands held out for it: straight back first, down on its wheels at the end.
      const Vector3 at = game::offset(a, gurney::kInHands.x, gurney::kInHands.y, 0.f);
      gurney::Place to = placeIn(g_van, game::vec(at.x, at.y, fleet::onGround(game::vec(at.x, at.y, game::pos(a).z - 1.f)).z),
                                 game::heading(a) + gurney::kInHands.yaw);
      gurney::Pace pace;
      if (g_folds == 1)
        pace.upFrom = 0.85f;
      else
        pace.upFrom = 0.7f, pace.overTo = 0.75f;
      slide(g_bed, g_gurney, g_van, g_bed.at, to, 2.4, now, pace);
      g_step = 2;
      g_nextTask = now + 1.5; // its wheels are clear of the van
    }
    else if (g_step == 2 && now >= g_nextTask)
    {
      legs(false, 0.8f);
      hands(true, now);
      g_step = 3;
    }
    else if (g_step == 3 && !g_bed.on)
    {
      take(now);
      setStage(Stage::ToBody, now);
      g_nextTask = now + 0.6;
    }
    break;
  }
  case Stage::ToBody:
  {
    const bool rolling = game::exists(g_gurney) && g_out;
    if (rolling && !fetch(now, dt)) // (only after a fall)
      break;
    Vector3 hips, head;
    lie(body, &hips, &head);
    if (g_step == 0 || game::dist2d(hips, g_restFor) > 0.7f)
    {
      if (now < g_nextTask)
        break;
      planRest(body);
      g_step = 1;
      g_walk[0] = g_walk[1] = Walk{};
    }
    reached(1, game::vec(g_rest.kx[1], g_rest.ky[1], hips.z), 0.4f, 1.2f, now);
    const Vector3 stand = game::vec(g_rest.sx, g_rest.sy, hips.z), before = game::vec(g_rest.ax, g_rest.ay, hips.z);
    const float d = game::dist2d(game::pos(a), stand), off = game::dist2d(game::pos(a), hips);
    // First to a few steps before it, then straight up along the body: so the gurney comes in the right way round.
    if (g_step == 1 && (reached(0, before, 0.5f, 1.2f, now) || (in > 20.0 && off < 5.f && now - g_walk[0].still > 2.5)))
    {
      g_step = 2;
      g_walk[0] = Walk{};
      g_nextTask = now;
    }
    else if (g_step == 2 && (reached(0, stand, 0.3f, 1.2f, now) || (now - g_nextTask > 9.0 && off < 5.f)))
    {
      game::clearTasks(a, false);
      g_step = 3;
      g_nextTask = now;
    }
    else if (g_step == 3)
    {
      if (!turned(a, gurney::headingOf(g_rest.dx, g_rest.dy), dt) && now - g_nextTask < 3.0)
        break;
      if (rolling)
        setDown(now);
      core::log("coroner: the gurney stands beside %s (%.1f m from where it should, after %.0f s)", game::ref(body).c_str(),
                rolling ? game::dist2d(game::pos(g_gurney), game::vec(g_rest.gx, g_rest.gy, 0.f)) : d, in);
      setStage(Stage::Load, now);
    }
    if (g_stage == Stage::ToBody && in > 50.0 + double(game::dist2d(game::pos(g_van), hips)))
    {
      if (!seen(a) && !seen(body))
      {
        game::teleport(a, stand);
        g_step = 2;
        g_nextTask = now;
        g_stageAt = now;
        break;
      }
      core::log("coroner: couldn't get to %s (%.0f m off): left", game::ref(body).c_str(), off);
      core::notify("The coroner can't get to the body.");
      letBodyGo(body);
      nextBody();
      setStage(rolling ? Stage::ToVan : Stage::Board, now);
    }
    break;
  }
  case Stage::Load:
  {
    const bool bed = game::exists(g_gurney) && g_out;
    if (g_step == 0)
    {
      // Across the body from the gurney.
      bool there = true;
      for (int i = 0; i < 2; ++i)
        there = reached(i, game::vec(g_rest.kx[i], g_rest.ky[i], g_restFor.z), 0.35f, 1.3f, now) && there;
      if (there || in > 9.0)
      {
        for (const Ped& p : g_crew)
          game::clearTasks(p, false);
        g_step = 1;
        g_nextTask = now;
      }
    }
    else if (g_step == 1)
    {
      bool round = true;
      for (const Ped& p : g_crew)
      {
        const Vector3 at = game::pos(p);
        round = turned(p, gurney::headingOf(g_restFor.x - at.x, g_restFor.y - at.y), dt) && round;
      }
      if (!round && now - g_nextTask < 2.5)
        break;
      const bool have = clips();
      if (have)
        for (int i = 0; i < 2; ++i)
        {
          anim::How how;
          how.from = kDownFrom[i];
          how.in = 0.4f;
          how.flags = anim::kHoldEnd;
          anim::play(g_crew[i], kDown[i], how);
        }
      else
        core::log("coroner: the game's kneeling animations aren't in memory: they stand");
      g_step = 2;
      g_nextTask = now + kDownFor;
    }
    else if (g_step == 2 && now >= g_nextTask)
    {
      if (clips())
        for (const Ped& p : g_crew)
        {
          anim::How how;
          how.in = 0.3f;
          how.flags = anim::kLoop;
          anim::play(p, kKneeling, how);
        }
      g_step = 3;
      g_nextTask = now + 4.5;
    }
    else if (g_step == 3 && now >= g_nextTask)
    {
      if (!bed)
      {
        g_step = 7;
        g_nextTask = now + 5.0;
        break;
      }
      // From here it is posed. While the game takes that in (a frame or two) it isn't drawn: someone standing there
      // for a frame would be worse.
      core::log("coroner: %s goes onto the gurney (they kneel: %s and %s)", game::ref(body).c_str(),
                anim::playing(a, kKneeling) ? "yes" : "no", anim::playing(b, kKneeling) ? "yes" : "no");
      Vector3 hips, head;
      lie(body, &hips, &head);
      gurney::Place from = placeIn(g_gurney, game::vec(hips.x, hips.y, hips.z), game::heading(g_gurney) + gurney::kLying.yaw);
      if (game::dist2d(hips, head) > 0.25f)
        from.yaw = gurney::turn(gurney::headingOf(hips.x - head.x, hips.y - head.y) - game::heading(g_gurney));
      g_load = Slide{};
      g_load.from = from;
      g_layAt = now;
      g_fixes = 0;
      g_step = 4;
    }
    if (g_step == 4)
    {
      const bool posed = anim::ready(kStretcher) && game::layOut(body);
      if (posed || now - g_layAt > 0.4)
      {
        g_onGurney = true;
        gurney::Place to = gurney::kLying;
        to.z += g_bodyUp;
        gurney::Pace pace; // up, then over
        pace.upTo = 0.65f, pace.overFrom = 0.3f;
        if (posed)
        {
          game::unseen(body, true);
          slide(g_load, body, g_gurney, g_load.from, to, 1.7, now, pace);
          g_patientAt = 0;
          patient(body, now);
        }
        else
        {
          core::log("coroner: the game wouldn't let %s be posed: put on the gurney as they lie", game::ref(body).c_str());
          slide(g_load, body, g_gurney, to, to, 0, now);
        }
        for (const Ped& p : g_crew)
          if (anim::ready(kKneelOut))
          {
            anim::How how;
            how.in = 0.25f, how.out = 0.5f;
            anim::play(p, kUp, how);
          }
        g_layAt = now;
        g_step = 5;
      }
    }
    else if (g_step == 5)
    {
      // Seen again once it lies as it should (its head no higher than its hips).
      Vector3 hips, head;
      lie(body, &hips, &head);
      if (now - g_layAt > 0.25 || (now > g_layAt && anim::playing(body, kPatient) && std::fabs(head.z - hips.z) < 0.3f))
        game::unseen(body, false);
      if (g_load.on || now - g_layAt < 0.5)
        break;
      // Its hips are where they should be, or the difference is made up.
      const Vector3 at = inFrame(g_gurney, hips);
      const float dx = gurney::kLying.x - at.x, dy = gurney::kLying.y - at.y, dz = gurney::kHipsUp + g_bodyUp - at.z;
      const float off = std::sqrt(dx * dx + dy * dy + dz * dz);
      const bool on = game::attached(body) && off < 0.3f;
      if (off > 0.07f && off < 3.f && g_fixes < 3 && game::attached(body))
      {
        ++g_fixes;
        gurney::Place to = g_load.at;
        to.x += dx, to.y += dy, to.z += dz;
        slide(g_load, body, g_gurney, g_load.at, to, 0.25, now);
        g_layAt = now;
        break;
      }
      core::log("coroner: %s %s the gurney: hips %.2f m up (the mattress is at 0.90), %.2f m from where they should be, put right %d "
                "times; posed: %s",
                game::ref(body).c_str(), on ? "lies on" : "is NOT on", at.z, off, g_fixes, anim::playing(body, kPatient) ? "yes" : "no");
      if (!on)
      {
        game::detach(body);
        game::layDown(body);
        g_load = Slide{};
      }
      g_onGurney = on;
      g_step = on ? 6 : 7;
      g_nextTask = now + (on ? 0.4 : 8.0);
    }
    if (g_step == 7 && (!seen(body) || (g_inView && now >= g_nextTask) || in > 90.0))
    {
      // It wouldn't hold: gone where you can't see it, or with them standing over it.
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
    if (g_step == 6 && now >= g_nextTask)
    {
      for (const Ped& p : g_crew)
      {
        for (anim::Clip c : {kDown[0], kDown[1], kKneeling, kUp})
          anim::stop(p, c);
        game::clearTasks(p, false);
      }
      setStage(Stage::ToVan, now);
    }
    break;
  }
  case Stage::ToVan:
  {
    const bool rolling = game::exists(g_gurney) && g_out;
    reached(1, besideDoors(), 0.5f, 1.5f, now);
    if (rolling && !fetch(now, dt))
      break;
    // In line with the van first, then straight up to it.
    if (g_step == 0)
    {
      if (reached(0, behindVan(2.f), 0.6f, 1.4f, now) || in > 60.0 + g_apart)
      {
        g_step = 1;
        g_walk[0] = Walk{};
      }
      break;
    }
    const Vector3 spot = behindVan();
    const float d = game::dist2d(game::pos(a), spot);
    if (reached(0, spot, 0.3f, 1.2f, now) || (in > 75.0 + g_apart && (d < 6.f || !seen(a))) || in > 135.0 + 1.5 * g_apart)
    {
      game::clearTasks(a, false);
      setStage(Stage::Stow, now);
    }
    break;
  }
  case Stage::Stow:
    if (g_step == 0)
    {
      if (!turned(a, game::heading(g_van), dt) && in < 2.5)
        break;
      if (!game::exists(g_gurney) || !g_out)
      {
        g_step = 3;
        g_nextTask = now + 0.5;
        break;
      }
      // Lined up with the van, then in: up with the first bit, its legs folding under it, the pusher walking after it.
      const gurney::Place from = placeIn(g_van, game::pos(g_gurney), game::heading(g_gurney));
      gurney::Place line = inVan();
      line.y = -(game::halfLength(g_van, 2.8f) + 0.15f + gurney::kEnd);
      line.z = from.z;
      const float way = std::sqrt((line.x - from.x) * (line.x - from.x) + (line.y - from.y) * (line.y - from.y));
      const double takes = std::max(double(way) / 0.9, double(std::fabs(gurney::turn(line.yaw - from.yaw))) / 60.0);
      g_held = false; // (the hands stay out on it)
      slide(g_bed, g_gurney, g_van, from, line, takes < 0.1 ? 0.0 : std::min(4.0, takes), now);
      g_step = 1;
    }
    if (g_step == 1 && !g_bed.on)
    {
      gurney::Pace pace;
      if (g_folds == 1)
        pace.upTo = 0.2f;
      else
        pace.upTo = 0.35f, pace.overFrom = 0.3f; // (standing on its legs: lifted in)
      slide(g_bed, g_gurney, g_van, g_bed.at, inVan(), 2.4, now, pace);
      legs(true, 0.7f);
      walk(a, game::offset(g_van, 0.f, -(game::halfLength(g_van, 2.8f) + 0.85f), 0.f));
      g_step = 2;
      g_nextTask = now + 1.9;
    }
    else if (g_step == 2)
    {
      hands(now < g_nextTask, now);
      if (g_bed.on)
        break;
      hands(false, now);
      g_out = false;
      // Out of the way of the doors.
      walk(a, game::offset(g_van, -1.5f, -(game::halfLength(g_van, 2.8f) + 1.3f), 0.f));
      g_step = 3;
      g_nextTask = now + 1.8;
    }
    else if (g_step == 3 && now >= g_nextTask)
    {
      doors(false);
      g_step = 4;
      g_nextTask = now + 1.2;
    }
    else if (g_step == 4 && now >= g_nextTask)
    {
      std::string who; // just taken
      if (g_onGurney && body.valid())
      {
        // Behind shut doors now: out of the world.
        Ped gone = body;
        who = persona::name(body);
        game::detach(gone);
        game::unclaim(gone);
        game::removePed(gone);
        ++g_taken;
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
          who.clear(); // (that says it)
        }
        setStage(Stage::Board, now);
        g_nextTask = now + 2.5;
      }
      if (!who.empty())
        core::notify("The coroner has %s.", who.c_str());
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
    return core::fmt("Coroner %s", core::distance(game::distTo(g_van)).c_str());
  if (g_stage >= Stage::Unload && g_stage <= Stage::Stow)
    return "Coroner on scene";
  return std::string();
}
} // namespace coroner
