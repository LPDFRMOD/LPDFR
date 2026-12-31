// Cuffing, uncuffing and searching someone with the game's own clips (arrestscene.h, cuffing.h).
//
// The game's task for an arrest (TASK_ARREST_PED) never starts for LPDFR's officers or for you, so its clips are played on
// the two directly. They're made in pairs that only fit together from exact places: the officer is fixed to the suspect
// for as long as it lasts and moved along the officer's side of the clip.
//
//   on their feet:  WalkUp, Grab, Cuff
//   lying there:    WalkUp, Roll (onto their front), Kneel, Ground, GetUp
//   running:        Tackle, Ground, GetUp
//   cuffs off:      WalkUp, Wrists, LetGo
//   pat down:       WalkUp, Pat
#include "arrestscene.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "anim.h"
#include "cuffing.h"
#include "fleet.h"
#include "handsup.h"
#include "police.h"
#include "sobriety.h"
#include "codefour.h"
#include "wakerules.h"

namespace arrestscene
{
namespace
{
const uint32_t kGrabDict = core::joaat("gameplay@grapple@unarmed@arrest@noncombat");
const uint32_t kCuffDict = core::joaat("gameplay@grapple@unarmed@arrest@combat");
const uint32_t kTackleDict = core::joaat("gameplay@grapple@unarmed@arrest_pt2@noncombat"); // (and kneeling down)
const uint32_t kGroundDict = core::joaat("gameplay@grapple@unarmed@arrest_pt2@combat");
const uint32_t kRollDict = core::joaat("gameplay@ai_getup@male_generic@enter@to_prone");
const uint32_t kGetUpDict = core::joaat("gameplay@ai_getup@_legacy@cuffed@base");
const uint32_t kHandsUpDict[2] = {core::joaat("gameplay@locomotion@male_type@arrest@handsup@unarmed@normal"),
                                  core::joaat("gameplay@locomotion@female_type@arrest@handsup@unarmed@normal")};
constexpr uint64_t kAttach = 0x54F86920946442C7ull;     // ATTACH_ENTITY_TO_ENTITY
constexpr uint64_t kClipTime = 0x61D7758C9D8ADFC7ull;   // GET_ENTITY_ANIM_CURRENT_TIME
constexpr uint64_t kCanRagdoll = 0xA95AB1D54ED7C88Full; // SET_PED_CAN_RAGDOLL
constexpr uint64_t kGettingUp = 0x0D0FF113D58B1E2Aull;  // IS_PED_GETTING_UP
constexpr uint64_t kExactPlace = 0x53E25C7ADC65CCAEull; // SET_ENTITY_COORDS_NO_OFFSET
constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull;     // TASK_ACHIEVE_HEADING
constexpr uint64_t kIsMale = 0x8B7745B99260A055ull;      // IS_PED_MALE
constexpr float kHigh = 1.f;       // a person's own point is this far over the ground
constexpr float kCloseBehind = 1.2f; // for the wrists and the pat down

enum class Kind
{
  Arrest,
  Release,
  Search
};

enum class Stage
{
  WalkUp,
  Grab,
  Cuff,
  Roll,
  Kneel,
  Tackle,
  Ground,
  GetUp,
  Wrists,
  LetGo,
  Pat,
  Over
};

struct Scene
{
  Ped officer, suspect;
  Kind kind = Kind::Arrest;
  Stage stage = Stage::WalkUp;
  State result = State::Busy;
  double since = 0, settled = 0, nextWalk = 0, nextTurn = 0, lost = 0, over = 0, stageAt = 0;
  const cuffing::Move* move = nullptr;
  anim::Clip his{0, 0}, theirs{0, 0}; // what the officer and the suspect are playing
  float t = 0.f, t0 = 0.f, rate = 1.f, full = 1.f; // where in it, where it began
  cuffing::At from, base; // where the officer stood when it began, and where the clip has them then
  cuffing::At at;         // where they were put last
  float fromZ = 0.f;
  float faced = 0.f; // the suspect's heading when it began
  int pat = -1;
  bool rolled = false; // they lie as the roll left them, not as the clip on the ground begins
  bool held = false;   // the officer is fixed to them
  bool stiff[2] = {};  // can't be knocked over for now: the officer, the suspect
  bool measured = false, cuffsShown = false;
};

std::vector<Scene> g_scenes;

// Someone a dog brought down: their half of a tackle, and its last moment for as long as they lie there.
struct Fall
{
  Ped who;
  anim::Clip clip{0, 0};
  double since = 0, lost = 0, held = 0;
  bool taken = false; // someone is cuffing them where they lie: theirs from here on
};
std::vector<Fall> g_falls;

// A prisoner, and how they're got back on their feet when they lie there.
struct Rise
{
  enum class Step
  {
    Watch, // nothing to do so far
    Wake,
    Roll,
    Up,
    Forced
  };
  Ped who;
  Step step = Step::Watch;
  anim::Clip clip{0, 0};
  double seen = 0, next = 0;            // asked about last, looked at next
  double since = 0;                     // down since
  double at = 0, stepAt = 0;            // it began, this step began
  double out = 0, upAt = 0, lost = 0, nextWake = 0;
  float t = 0.f, full = 0.f;
  int tries = 0;
  bool stiff = false, said = false;
};
std::vector<Rise> g_rises;
std::vector<uint32_t> g_dicts; // asked for
double g_last = 0, g_standBy = -1e9;
bool g_loaded = false, g_enabled = true;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("arrest_animations", 1) != 0;
}

// ---- Clips ----
bool want(uint32_t dict)
{
  if (std::find(g_dicts.begin(), g_dicts.end(), dict) == g_dicts.end())
    g_dicts.push_back(dict);
  return anim::ready(dict);
}

bool wantGround()
{
  return want(kTackleDict) & want(kGroundDict) & want(kGetUpDict);
}

uint32_t handsUpDict(const Ped& p)
{
  return kHandsUpDict[!game::has(kIsMale) || PED::IS_PED_MALE(p) != FALSE ? 0 : 1];
}

bool wantFor(const Scene& s)
{
  switch (s.kind)
  {
  case Kind::Arrest: return want(kGrabDict) & want(kCuffDict);
  case Kind::Release: return want(kGrabDict) & want(kCuffDict);
  case Kind::Search:
  {
    bool all = want(core::joaat(cuffing::kReachOut.dict)) & want(handsUpDict(s.suspect));
    for (const cuffing::Pat& p : cuffing::kPats)
      all &= want(core::joaat(p.dict));
    return all;
  }
  }
  return false;
}

void playOn(Scene& s, bool officer, anim::Clip c, float in, float phase, float rate = 1.f, uint32_t flags = anim::kHoldEnd)
{
  anim::How how;
  how.from = phase;
  how.rate = rate;
  how.in = in;
  how.out = 0.3f;
  how.flags = flags; // (kHoldEnd: the last of it stays until the next one starts)
  anim::play(officer ? s.officer : s.suspect, c, how);
  (officer ? s.his : s.theirs) = c;
}

void stopOn(Scene& s, bool officer)
{
  anim::Clip& c = officer ? s.his : s.theirs;
  if (c.name)
    anim::stop(officer ? s.officer : s.suspect, c);
  c = {0, 0};
}

void begin(Scene& s, const cuffing::Move& m, float t, float rate, double now)
{
  s.move = &m;
  s.t = s.t0 = t;
  s.rate = rate;
  s.full = m.full;
  s.lost = 0;
  s.stageAt = now;
}

// The two of them, from T seconds into it.
void pair(Scene& s, const cuffing::Move& m, uint32_t dict, float in, double now, float t = 0.f, float rate = 1.f)
{
  begin(s, m, t, rate, now);
  playOn(s, false, {dict, core::joaat(m.suspect)}, in, t / m.full, rate);
  playOn(s, true, {dict, core::joaat(m.officer)}, in, t / m.full, rate);
}

// ---- Where they are ----
cuffing::At seenFrom(const Entity& p, const Vector3& at, float heading)
{
  const Vector3 o = game::pos(p);
  const float r = -game::heading(p) * 0.01745329f, dx = at.x - o.x, dy = at.y - o.y;
  return {dx * std::cos(r) - dy * std::sin(r), dx * std::sin(r) + dy * std::cos(r), cuffing::turn(heading - game::heading(p))};
}

struct Lying
{
  Vector3 hips;
  float way = 0.f, roll = 0.f; // from the hips to the head, and on what (cuffing::rollFor)
};

// They lie on the ground (knocked down, tased): how.
bool lying(const Ped& p, Lying* out)
{
  Vector3 hips, neck, l, r;
  if (!anim::bone(p, "skel_pelvis", &hips) || !anim::bone(p, "skel_neck0", &neck) || !anim::bone(p, "skel_l_upperarm", &l) ||
      !anim::bone(p, "skel_r_upperarm", &r))
    return false;
  const float s[3] = {neck.x - hips.x, neck.y - hips.y, neck.z - hips.z}, a[3] = {r.x - l.x, r.y - l.y, r.z - l.z};
  const float ls = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]), la = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  if (ls < 0.1f || la < 0.05f || s[2] > 0.5f * ls)
    return false; // the body is up
  if (hips.z - fleet::onGround(hips).z > 0.6f)
    return false; // in the air still
  const float front = (s[0] * a[1] - s[1] * a[0]) / (ls * la); // (how far the chest looks up)
  out->hips = hips;
  out->way = std::atan2(-s[0], s[1]) * 57.29578f;
  out->roll = std::atan2(a[2] / la, front) * 57.29578f;
  return true;
}

bool gettingUp(const Ped& p)
{
  return game::has(kGettingUp) && (vh::invoke<uint64_t>(kGettingUp, p) & 0xFF) != 0;
}

void stiffen(Scene& s, bool officer, bool on)
{
  bool& is = s.stiff[officer ? 0 : 1];
  if (is == on || !game::has(kCanRagdoll))
    return;
  is = on;
  const Ped& p = officer ? s.officer : s.suspect;
  if (game::exists(p))
    PED::SET_PED_CAN_RAGDOLL(p, on ? FALSE : TRUE);
}

// Where the officer belongs now, and how much of the difference in height is left.
cuffing::At where(const Scene& s, double now, float* high)
{
  using namespace cuffing;
  const float in = (s.t - s.t0) / std::max(0.1f, s.rate); // (seconds since it began)
  auto left = [&](float over) { *high = 1.f - ease(in / over); };
  *high = 0.f;
  switch (s.stage)
  {
  case Stage::Grab:
    left(0.65f * s.move->seconds);
    return along(*s.move, s.t, s.from, s.base, s.t / (0.75f * s.move->seconds), s.t / (0.4f * s.move->seconds));
  case Stage::Tackle:
  {
    const float over = std::max(0.2f, s.move->hit - s.t0);
    left(over);
    return along(*s.move, s.t, s.from, s.base, in / over, in / (0.8f * over));
  }
  case Stage::Kneel:
    left(0.8f);
    return onto(kRolled, along(*s.move, s.t, s.from, s.base, in / 1.f, in / 0.8f));
  case Stage::Ground:
  {
    const At a = along(*s.move, s.t);
    const float k = s.rolled ? 1.f - ease(in / 0.4f) : 0.f;
    return k > 0.f ? onto({kRolled.x * k, kRolled.y * k, kRolled.yaw * k}, a) : a;
  }
  case Stage::Wrists:
    left(0.5f);
    return along(*s.move, s.t, s.from, s.base, in / 0.6f, in / 0.5f);
  case Stage::LetGo:
    return along(*s.move, s.t, s.from, s.base, in / 0.5f, in / 0.5f);
  case Stage::Pat:
  {
    const float since = float(now - s.stageAt);
    if (s.pat < 0)
      *high = 1.f - ease(since / 0.5f);
    return come(s.from, s.pat < 0 ? kReachOut.at : kPats[s.pat].at, since / (s.pat < 0 ? 0.6f : 0.35f));
  }
  default:
    return along(*s.move, s.t);
  }
}

void place(Scene& s, double now)
{
  float high = 0.f;
  s.at = where(s, now, &high);
  s.held = true;
  ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(s.officer, s.suspect, TRUE); // (this frame)
  // (-1: to the person themselves, not to a bone of theirs, which moves with the clip.)
  ENTITY::ATTACH_ENTITY_TO_ENTITY(s.officer, s.suspect, -1, game::vec(s.at.x, s.at.y, s.fromZ * high),
                                  game::vec(0.f, 0.f, game::degreesToRot(s.at.yaw)), FALSE, FALSE, FALSE, FALSE, 2);
}

// ---- Beginning and ending ----
// The officer is free again; the suspect goes on with it alone.
void letOfficerGo(Scene& s)
{
  stopOn(s, true);
  if (s.held)
    game::detach(s.officer);
  s.held = false;
  stiffen(s, true, false);
}

void letGo(Scene& s)
{
  const bool walking = !s.held && s.nextWalk > 0 && (s.stage == Stage::WalkUp || s.stage == Stage::Roll);
  letOfficerGo(s);
  stopOn(s, false);
  stiffen(s, false, false);
  if (walking && game::exists(s.officer) && !game::dead(s.officer))
    game::clearTasks(s.officer, false); // (still walking up)
}

bool cuffsOn(const Scene& s) // far enough into it
{
  return s.kind == Kind::Arrest && ((s.stage == Stage::Cuff && s.t >= cuffing::kCuffsOn) ||
                                    (s.stage == Stage::Ground && s.t >= cuffing::kGroundCuffsOn) || s.stage == Stage::GetUp);
}

void finish(Scene& s, double now, const char* broken)
{
  static const char* const kWhat[] = {"arrest", "uncuffing", "pat down"};
  bool done = !broken;
  if (broken)
    done = s.kind == Kind::Arrest    ? cuffsOn(s)
           : s.kind == Kind::Release ? s.stage == Stage::LetGo
                                     : s.stage == Stage::Pat && s.pat >= 5;
  letGo(s);
  const bool there = game::exists(s.suspect) && !game::dead(s.suspect);
  done = done && there;
  if (done && s.kind == Kind::Arrest)
  {
    game::cuff(s.suspect);
    game::showCuffs(s.suspect, true);
  }
  s.result = done ? State::Done : State::Failed;
  s.stage = Stage::Over;
  s.over = now;
  if (broken)
    core::log("arrest scene %s: %s broken off after %.1f s: %s", game::ref(s.suspect).c_str(), kWhat[int(s.kind)], now - s.since, broken);
  else
    core::log("arrest scene %s: %s done in %.1f s, cuffed %d", game::ref(s.suspect).c_str(), kWhat[int(s.kind)], now - s.since,
              game::cuffed(s.suspect) ? 1 : 0);
}

// Someone else shooting close by: no time for this.
bool underFire(const Scene& s)
{
  for (const Ped& p : scene::attackers())
    if (!(p == s.suspect) && scene::shootingLately(p) && game::dist(game::pos(p), game::pos(s.officer)) < 60.f)
      return true;
  return false;
}

// Why the two can't (go on with) it now ("" when they can).
const char* trouble(const Scene& s, double now)
{
  for (const Ped& p : {s.officer, s.suspect})
  {
    const bool officer = p == s.officer;
    if (officer && s.stage == Stage::GetUp)
      continue; // (done with it)
    if (!game::exists(p))
      return officer ? "the officer is gone" : "the suspect is gone";
    if (game::dead(p))
      return officer ? "the officer is down" : "the suspect is dead";
    if (game::inVehicle(p))
      return officer ? "the officer is in a vehicle" : "the suspect is in a vehicle";
    // (Someone tased or knocked down is cuffed where they lie, or gets up first.)
    const bool may = !officer && (s.stage == Stage::WalkUp || (s.stage == Stage::Roll && now - s.stageAt < 0.6));
    if (!may && game::ragdoll(p))
      return officer ? "the officer was knocked over" : "the suspect was knocked over";
  }
  if (s.stage != Stage::GetUp && underFire(s))
    return "someone is shooting";
  return "";
}

// A car stands there: someone put there would be inside it.
bool inCar(const std::vector<Vehicle>& cars, Vector3 at)
{
  for (const Vehicle& v : cars)
  {
    Vector3 mn, mx;
    if (!game::modelBox(v, &mn, &mx) || std::fabs(game::pos(v).z - at.z) > 3.f)
      continue;
    const cuffing::At p = seenFrom(v, at, 0.f);
    if (p.x > mn.x - 0.25f && p.x < mx.x + 0.25f && p.y > mn.y - 0.25f && p.y < mx.y + 0.25f)
      return true;
  }
  return false;
}

// From the side the officer is on; from another one if that would end with one of the two inside a car.
int chooseGrab(const Scene& s, bool* moved)
{
  int order[4];
  cuffing::bySide(s.from, order);
  const std::vector<Vehicle> cars = game::nearbyVehicles(8.f, 12);
  for (int i : order)
  {
    const cuffing::Move& m = cuffing::kGrabs[i];
    const cuffing::At officer = cuffing::onto(m.end, m.path[m.count - 1]);
    if (!inCar(cars, game::offset(s.suspect, m.end.x, m.end.y, 0.f)) && !inCar(cars, game::offset(s.suspect, officer.x, officer.y, 0.f)))
    {
      *moved = i != order[0];
      return i;
    }
  }
  return order[0];
}

// The officer stops walking and stands where they stand: from here on they're moved.
void takeHold(Scene& s)
{
  const Vector3 o = game::pos(s.officer);
  s.from = seenFrom(s.suspect, o, game::heading(s.officer));
  s.fromZ = o.z - game::pos(s.suspect).z;
  s.faced = game::heading(s.suspect);
  // Both hands free: the gun goes away first.
  if (game::armed(s.officer))
    holster::emptyHands(s.officer);
  game::clearTasks(s.officer, false);
}

void grab(Scene& s, double now)
{
  takeHold(s);
  bool moved = false;
  const int i = chooseGrab(s, &moved);
  handsup::taken(s.suspect);
  game::clearTasks(s.suspect, false);
  s.stage = Stage::Grab;
  s.base = cuffing::kGrabs[i].path[0];
  pair(s, cuffing::kGrabs[i], kGrabDict, 0.2f, now);
  place(s, now);
  core::log("arrest scene %s: officer %s takes hold of them from %s, %.1f m off (%.1f right, %.1f ahead of them)%s, %.1f s after the start",
            game::ref(s.suspect).c_str(), game::ref(s.officer).c_str(), cuffing::kFrom[i], std::hypot(s.from.x, s.from.y), s.from.x,
            s.from.y, moved ? ", as a car is in the way" : "", now - s.since);
}

// Someone who lies there is put where the clip that rolls them over has its first moment look the same. Their heading then.
float fitToRoll(const Ped& p, const Lying& l, const cuffing::Roll& r)
{
  const float h = l.way - r.hips.yaw, a = h * 0.01745329f, c = std::cos(a), n = std::sin(a);
  const float ground = fleet::onGround(l.hips).z;
  const Vector3 at = game::vec(l.hips.x - (r.hips.x * c - r.hips.y * n), l.hips.y - (r.hips.x * n + r.hips.y * c), ground + kHigh);
  if (game::has(kExactPlace))
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, at, FALSE, FALSE, FALSE, -1.f);
  else
    game::teleport(p, game::vec(at.x, at.y, ground));
  game::setHeading(p, h);
  return h;
}

// They lie there: rolled onto their front from however they do, while the officer comes up.
void roll(Scene& s, const Lying& l, double now)
{
  const int i = cuffing::rollFor(l.roll);
  const cuffing::Roll& r = cuffing::kRolls[i];
  const float ground = fleet::onGround(l.hips).z;
  handsup::taken(s.suspect);
  game::clearTasks(s.suspect, true);
  stiffen(s, false, true);
  const float h = fitToRoll(s.suspect, l, r);
  begin(s, cuffing::kKneel, r.from, 1.f, now);
  s.full = r.full;
  playOn(s, false, {kRollDict, core::joaat(r.name)}, 0.f, r.from / r.full);
  s.stage = Stage::Roll;
  s.nextWalk = 0;
  s.faced = h;
  core::log("arrest scene %s: they lie %s (turned %.0f degrees, hips %.2f m over the ground): rolled over with %s, officer %.1f m off",
            game::ref(s.suspect).c_str(), cuffing::kLying[i], l.roll, l.hips.z - ground, r.name,
            game::dist2d(game::pos(s.officer), l.hips));
}

// Once in each scene: whether the hands really are on the wrists, and the two go through it together.
void measure(Scene& s)
{
  s.measured = true;
  float hold = 99.f;
  Vector3 a[2], b[2], hips;
  const char* names[2] = {"skel_l_hand", "skel_r_hand"};
  for (int i = 0; i < 2; ++i)
    if (!anim::bone(s.officer, names[i], &a[i]) || !anim::bone(s.suspect, names[i], &b[i]))
      return;
  for (const Vector3& p : a)
    for (const Vector3& q : b)
      hold = std::min(hold, game::dist(p, q));
  const bool time = game::has(kClipTime);
  const float over = anim::bone(s.suspect, "skel_pelvis", &hips) ? hips.z - fleet::onGround(hips).z : -1.f;
  core::log("arrest scene %s: cuffs on: hand %.2f m from a wrist (0.15), wrists %.2f m apart (0.2), hips %.2f m up (%s), %s, turned %.0f "
            "degrees; clips at %.2f and %.2f",
            game::ref(s.suspect).c_str(), hold, game::dist(b[0], b[1]), over, s.stage == Stage::Ground ? "0.16" : "0.95",
            game::attached(s.officer) ? "held together" : "NOT held together", cuffing::turn(game::heading(s.suspect) - s.faced),
            time ? ENTITY::GET_ENTITY_ANIM_CURRENT_TIME(s.officer, int(s.his.dict), int(s.his.name)) : -1.f,
            time ? ENTITY::GET_ENTITY_ANIM_CURRENT_TIME(s.suspect, int(s.theirs.dict), int(s.theirs.name)) : -1.f);
}

// ---- Each frame ----
// Time goes on: by the game's own clock for the clip, when it has one that makes sense. FALSE: it doesn't play (any more).
bool advance(Scene& s, bool officerLeads, bool both, float until, double now, float dt)
{
  s.t += dt * s.rate;
  const Ped& lead = officerLeads ? s.officer : s.suspect;
  const anim::Clip c = officerLeads ? s.his : s.theirs;
  if (game::has(kClipTime))
  {
    const float at = ENTITY::GET_ENTITY_ANIM_CURRENT_TIME(lead, int(c.dict), int(c.name)) * s.full;
    if (std::isfinite(at) && at > 0.f && std::fabs(at - s.t) < 0.6f)
      s.t = at;
  }
  if (anim::playing(lead, c) && (!both || anim::playing(officerLeads ? s.suspect : s.officer, officerLeads ? s.theirs : s.his)))
    s.lost = 0;
  else if (s.lost == 0)
    s.lost = now;
  else if (now - s.lost > 0.5 && s.t < until - 0.1f)
    return false;
  return true;
}

void ground(Scene& s, double now, bool rolled)
{
  s.rolled = rolled;
  s.stage = Stage::Ground;
  s.fromZ = 0.f;
  pair(s, cuffing::kGround[core::randInt(0, 1)], kGroundDict, rolled ? 0.4f : 0.15f, now);
  place(s, now);
}

// The clips the two are in together.
void run(Scene& s, double now, float dt)
{
  const bool kneeling = s.stage == Stage::Kneel;
  if (!advance(s, kneeling, !kneeling, s.move->seconds, now, dt))
    return finish(s, now, "the clips don't play");
  place(s, now);
  if (cuffsOn(s) && !s.cuffsShown && s.stage == Stage::Ground)
  {
    s.cuffsShown = true; // (they're on the ground a while yet)
    game::showCuffs(s.suspect, true);
  }
  if (cuffsOn(s) && !s.measured && s.t > (s.stage == Stage::Cuff ? cuffing::kCuffsOn : cuffing::kGroundCuffsOn) + 0.1f)
    measure(s);
  if (s.t < s.move->seconds - 0.02f)
    return;
  switch (s.stage)
  {
  case Stage::Grab:
    s.stage = Stage::Cuff;
    pair(s, cuffing::kCuff, kCuffDict, 0.1f, now);
    return place(s, now);
  case Stage::Kneel:
    return ground(s, now, true);
  case Stage::Tackle:
    core::log("arrest scene %s: down after %.1f s, turned %.0f degrees", game::ref(s.suspect).c_str(), now - s.since,
              cuffing::turn(game::heading(s.suspect) - s.faced));
    return ground(s, now, false);
  case Stage::Ground:
    // The officer is on their feet and free; the suspect gets up by themselves.
    letOfficerGo(s);
    s.stage = Stage::GetUp;
    s.t = s.t0 = 0.f;
    s.full = cuffing::kGetUp;
    s.lost = 0;
    s.stageAt = now;
    return playOn(s, false, {kGetUpDict, core::joaat("front_to_default")}, 0.4f, 0.f);
  case Stage::Wrists:
    // Off they come.
    s.from = s.at;
    s.fromZ = 0.f;
    s.stage = Stage::LetGo;
    s.base = cuffing::kLetGo.path[0];
    game::uncuff(s.suspect);
    game::showCuffs(s.suspect, false);
    pair(s, cuffing::kLetGo, kGrabDict, 0.25f, now);
    return place(s, now);
  default:
    return finish(s, now, nullptr);
  }
}

// They're being rolled over (and lie there then) until the officer is by their feet.
void rolling(Scene& s, double now, float dt)
{
  if (!advance(s, false, false, s.full, now, dt))
  {
    core::log("arrest scene %s: rolling over: knocked out %d, limp %d, getting up %d", game::ref(s.suspect).c_str(),
              game::knockedOut(s.suspect) ? 1 : 0, game::ragdoll(s.suspect) ? 1 : 0, gettingUp(s.suspect) ? 1 : 0);
    return finish(s, now, "the clips don't play");
  }
  const bool clips = wantGround();
  const cuffing::At to = cuffing::onto(cuffing::kRolled, cuffing::kKneel.path[0]);
  const Vector3 spot = game::offset(s.suspect, to.x, to.y, 0.f), o = game::pos(s.officer);
  const float off = game::dist2d(o, spot), d = game::dist2d(o, game::pos(s.suspect));
  const double in = now - s.stageAt;
  const bool over = s.t >= s.full - (cuffing::kKneelsAt - 0.2f);
  if (clips && over && (off < 0.7f || (d < 2.4f && in > double(s.full) + 0.8)))
  {
    takeHold(s);
    s.from = cuffing::into(cuffing::kRolled, s.from);
    s.stage = Stage::Kneel;
    s.base = cuffing::kKneel.path[0];
    stiffen(s, true, true);
    begin(s, cuffing::kKneel, 0.f, 1.f, now);
    playOn(s, true, {kTackleDict, core::joaat(cuffing::kKneel.officer)}, 0.25f, 0.f);
    core::log("arrest scene %s: the officer kneels down on them, %.1f m from where it starts, %.1f s after the start",
              game::ref(s.suspect).c_str(), off, now - s.since);
    return place(s, now);
  }
  if (in > 12.0)
    return finish(s, now, clips ? "the officer didn't get to them" : "the clips didn't load");
  if (off >= 0.7f && now >= s.nextWalk)
  {
    game::moveTo(s.officer, spot, d > 5.f ? 3.f : 1.5f); // (on foot, never by car)
    s.nextWalk = now + 1.5;
  }
}

void gettingUpCuffed(Scene& s, double now, float dt)
{
  if (!advance(s, false, false, s.full, now, dt))
    return finish(s, now, "the clips don't play");
  if (s.t >= s.full - 0.03f)
    finish(s, now, nullptr);
}

void patting(Scene& s, double now)
{
  const double in = now - s.stageAt;
  if (anim::playing(s.officer, s.his))
    s.lost = 0;
  else if (s.lost == 0)
    s.lost = now;
  else if (now - s.lost > 0.5)
    return finish(s, now, "the clips don't play");
  place(s, now);
  if (in < (s.pat < 0 ? 0.6 : double(cuffing::kPatFor)))
    return;
  if (++s.pat >= cuffing::kPatCount)
  {
    --s.pat;
    return finish(s, now, nullptr);
  }
  const cuffing::Pat& p = cuffing::kPats[s.pat];
  s.from = s.at;
  s.fromZ = 0.f;
  s.stageAt = now;
  s.lost = 0;
  playOn(s, true, {core::joaat(p.dict), core::joaat(p.name)}, 0.3f, 0.f, cuffing::kPatRate);
}

// Up to someone who's to be cuffed.
void walkToThem(Scene& s, double now)
{
  const bool clips = wantFor(s);
  const float d = game::dist2d(game::pos(s.officer), game::pos(s.suspect));
  Lying l;
  const bool down = lying(s.suspect, &l);
  if (game::knockedOut(s.suspect) && now - s.since < 4.0)
  {
    // They come to first: nothing plays on someone who's knocked out.
    if (now >= s.nextTurn)
    {
      core::log("arrest scene %s: they're knocked out: brought round", game::ref(s.suspect).c_str());
      game::wake(s.suspect);
      s.nextTurn = now + 1.0;
    }
    s.settled = std::max(s.settled, now + 0.4);
  }
  else if (down && !gettingUp(s.suspect))
  {
    const bool all = wantGround() & want(kRollDict);
    if (!all || game::speed(s.suspect) > 0.8f || d > 8.f)
      s.settled = std::max(s.settled, now + 0.2);
    else if (now >= s.settled)
      return roll(s, l, now);
  }
  else if (game::ragdoll(s.suspect) || down)
    s.settled = std::max(s.settled, now + 0.6);
  const bool late = now > s.settled + 6.0 || now - s.since > 15.0;
  if (clips && now >= s.settled && !down && (d <= cuffing::kReach || (late && d < 3.2f)))
    return grab(s, now);
  if (late)
    return finish(s, now, clips ? "the officer didn't get to them" : "the clips didn't load");
  if (d > cuffing::kReach && now >= s.nextWalk)
  {
    game::goTo(s.officer, s.suspect, 1.4f, 1.f);
    s.nextWalk = now + 2.0;
  }
}

// Up behind someone who stands there and turns their back.
void walkBehind(Scene& s, double now)
{
  const bool clips = wantFor(s);
  const Vector3 o = game::pos(s.officer), p = game::pos(s.suspect);
  const float d = game::dist2d(o, p), away = std::atan2(-(p.x - o.x), p.y - o.y) * 57.29578f;
  const float off = std::fabs(cuffing::turn(away - game::heading(s.suspect)));
  if (off > 25.f && now >= s.nextTurn && game::has(kTurnTo))
  {
    TASK::TASK_ACHIEVE_HEADING(s.suspect, game::headingToGame(cuffing::turn(away)), 1500);
    s.nextTurn = now + 1.5;
  }
  const double in = now - s.since;
  const bool late = in > 8.0, turned = off < 40.f || in > 2.5;
  if (clips && turned && (d <= kCloseBehind || (late && d < 2.4f)))
  {
    core::log("arrest scene %s: officer %s behind them after %.1f s, %.1f m off, their back turned to within %.0f degrees",
              game::ref(s.suspect).c_str(), game::ref(s.officer).c_str(), in, d, off);
    takeHold(s);
    if (s.kind == Kind::Release)
    {
      game::clearTasks(s.suspect, false);
      s.stage = Stage::Wrists;
      s.base = cuffing::along(cuffing::kWrists, cuffing::kWristsFrom);
      pair(s, cuffing::kWrists, kCuffDict, 0.35f, now, cuffing::kWristsFrom, cuffing::kWristsRate);
    }
    else
    {
      if (!game::cuffed(s.suspect))
      {
        handsup::taken(s.suspect);
        game::clearTasks(s.suspect, false);
        playOn(s, false, {handsUpDict(s.suspect), core::joaat("loop")}, 0.6f, 0.f, 1.f, anim::kLoop);
      }
      s.stage = Stage::Pat;
      s.pat = -1;
      s.stageAt = now;
      playOn(s, true, {core::joaat(cuffing::kReachOut.dict), core::joaat(cuffing::kReachOut.name)}, 0.3f, 0.f, 0.7f);
    }
    return place(s, now);
  }
  if (late)
    return finish(s, now, clips ? "the officer didn't get to them" : "the clips didn't load");
  if (d > kCloseBehind && now >= s.nextWalk)
  {
    game::goTo(s.officer, s.suspect, 0.9f, 1.f);
    s.nextWalk = now + 2.0;
  }
}

Scene* find(const Ped& suspect)
{
  for (Scene& s : g_scenes)
    if (s.suspect == suspect)
      return &s;
  return nullptr;
}

// A new scene of these two. FALSE: it can't be played.
bool open(Scene& s)
{
  const char* what = s.kind == Kind::Arrest ? "" : s.kind == Kind::Release ? " (uncuffing)" : " (pat down)";
  const char* why = !anim::available() || !game::has(kAttach) ? "a game function is missing" : trouble(s, core::now());
  if (!*why)
  {
    // The ground each is on, whether they stand or lie (someone's own point is near the ground then).
    Lying l;
    const bool down = lying(s.suspect, &l);
    const float under = down ? fleet::onGround(l.hips).z : game::pos(s.suspect).z - kHigh;
    if (std::fabs(game::pos(s.officer).z - kHigh - under) > 0.9f)
      why = "one stands higher than the other";
    else if (down && s.kind != Kind::Arrest)
      why = "they lie on the ground";
  }
  if (*why)
  {
    core::log("arrest scene %s%s: not played: %s", game::ref(s.suspect).c_str(), what, why);
    return false;
  }
  g_scenes.erase(std::remove_if(g_scenes.begin(), g_scenes.end(), [&](const Scene& o) { return o.suspect == s.suspect; }), g_scenes.end());
  s.since = s.stageAt = core::now();
  return true;
}

bool make(Kind kind, const Ped& officer, const Ped& suspect, double settle)
{
  load();
  if (!g_enabled || officer == suspect || busy(officer) || busy(suspect))
    return false;
  Scene s;
  s.officer = officer;
  s.suspect = suspect;
  s.kind = kind;
  if (!open(s))
    return false;
  s.settled = s.since + settle;
  wantFor(s);
  g_scenes.push_back(s);
  return true;
}

// The tackle that fits the two as they are: -1 none.
int tackleNow(const Ped& officer, const Ped& runner, float* at)
{
  load();
  if (!g_enabled || !anim::available() || !game::has(kAttach) || officer == runner || !game::exists(officer) || !game::exists(runner))
    return -1;
  const Vector3 o = game::pos(officer), p = game::pos(runner);
  if (game::dist2d(o, p) > cuffing::kTackleReach || std::fabs(o.z - p.z) > 0.7f || busy(officer) || busy(runner))
    return -1;
  for (const Ped& q : {officer, runner})
    if (game::dead(q) || game::inVehicle(q) || game::ragdoll(q) || gettingUp(q))
      return -1;
  if (!wantGround())
    return -1;
  const int i = cuffing::tackleFrom(seenFrom(runner, o, game::heading(officer)), at);
  if (i < 0)
    return -1;
  // Nowhere they'd end up in a car.
  const cuffing::At end = cuffing::kTackles[i].end;
  const std::vector<Vehicle> cars = game::nearbyVehicles(9.f, 12);
  for (float k : {0.35f, 0.7f, 1.f})
    if (inCar(cars, game::offset(runner, end.x * k, end.y * k, 0.f)))
      return -1;
  return i;
}
} // namespace

bool start(const Ped& officer, const Ped& suspect, double settle)
{
  return make(Kind::Arrest, officer, suspect, settle);
}

bool release(const Ped& officer, const Ped& suspect)
{
  return make(Kind::Release, officer, suspect, 0);
}

bool search(const Ped& officer, const Ped& suspect)
{
  return make(Kind::Search, officer, suspect, 0);
}

void standBy()
{
  g_standBy = core::now() + 5.0;
}

bool canTackle(const Ped& officer, const Ped& runner)
{
  float at = 0.f;
  return tackleNow(officer, runner, &at) >= 0;
}

bool tackle(const Ped& officer, const Ped& runner)
{
  float at = 0.f;
  const int i = tackleNow(officer, runner, &at);
  if (i < 0)
    return false;
  Scene s;
  s.officer = officer;
  s.suspect = runner;
  if (!open(s))
    return false;
  const float fast = game::speed(runner), own = game::speed(officer);
  takeHold(s);
  handsup::taken(runner);
  game::clearTasks(runner, false);
  stiffen(s, true, true);
  stiffen(s, false, true);
  s.stage = Stage::Tackle;
  s.base = cuffing::along(cuffing::kTackles[i], at);
  pair(s, cuffing::kTackles[i], kTackleDict, 0.15f, s.since, at);
  place(s, s.since);
  core::log("arrest scene %s: officer %s tackles them from %s, %.1f m off (%.1f right, %.1f ahead of them), %.1f s into it; they ran %.1f m/s, "
            "the officer %.1f",
            game::ref(runner).c_str(), game::ref(officer).c_str(), cuffing::kTackledFrom[i], std::hypot(s.from.x, s.from.y), s.from.x,
            s.from.y, at, fast, own);
  g_scenes.push_back(s);
  return true;
}

bool fall(const Ped& who, const Entity& by)
{
  load();
  if (!g_enabled || !anim::available() || !game::exists(who) || game::dead(who) || game::inVehicle(who) || busy(who) || fallen(who) ||
      !want(kTackleDict))
    return false;
  const cuffing::At from = seenFrom(who, game::pos(by), game::heading(by));
  const int i = cuffing::fallFrom(from);
  const cuffing::Move& m = cuffing::kTackles[i];
  Fall f;
  f.who = who;
  f.clip = {kTackleDict, core::joaat(m.suspect)};
  f.since = core::now();
  handsup::taken(who);
  game::clearTasks(who, false);
  if (game::has(kCanRagdoll))
    PED::SET_PED_CAN_RAGDOLL(who, FALSE);
  anim::How how;
  how.from = std::max(0.f, m.hit - 0.25f) / m.full; // (a moment before they're hit)
  how.in = 0.15f;
  how.out = 0.4f;
  how.flags = anim::kHoldEnd;
  anim::play(who, f.clip, how);
  g_falls.push_back(f);
  core::log("arrest scene %s: brought down by a dog from %s, %.1f m off", game::ref(who).c_str(), cuffing::kTackledFrom[i],
            std::hypot(from.x, from.y));
  return true;
}

bool fallen(const Ped& who)
{
  return std::any_of(g_falls.begin(), g_falls.end(), [&](const Fall& f) { return f.who == who; });
}

namespace
{
void getUp(Fall& f, const char* why)
{
  if (game::exists(f.who))
  {
    if (game::has(kCanRagdoll))
      PED::SET_PED_CAN_RAGDOLL(f.who, TRUE);
    if (!game::dead(f.who))
    {
      anim::stop(f.who, f.clip);
      if (!f.taken)
        contacts::hold(f.who, 0.5); // (then they're stood there as anyone else you stopped)
    }
  }
  core::log("arrest scene %s: no longer on the ground after %.0f s: %s", game::ref(f.who).c_str(), core::now() - f.since, why);
}

void falls(double now)
{
  for (size_t i = 0; i < g_falls.size();)
  {
    Fall& f = g_falls[i];
    if (busy(f.who))
    {
      f.taken = true;
      ++i;
      continue;
    }
    const char* why = f.taken ? "cuffed" : "";
    if (*why)
      ;
    else if (!game::exists(f.who) || game::dead(f.who))
      why = "gone";
    else if (game::inVehicle(f.who))
      why = "in a vehicle";
    else if (now - f.since > 240.0)
      why = "nobody came";
    else if (now - f.since > 0.6 && !anim::playing(f.who, f.clip))
    {
      if (f.lost == 0)
        f.lost = now;
      if (now - f.lost > 0.4)
        why = "told to do something else";
    }
    else
      f.lost = 0;
    if (*why)
    {
      getUp(f, why);
      g_falls.erase(g_falls.begin() + long(i));
      continue;
    }
    if (now >= f.held)
    {
      f.held = now + 1.0;
      contacts::hold(f.who, 3.0);
    }
    ++i;
  }
}
} // namespace

namespace
{
// ---- A prisoner who lies there ----
void riseOver(Rise& r, double now, const char* how)
{
  if (game::exists(r.who))
  {
    if (r.clip.name)
      anim::stop(r.who, r.clip);
    if (r.stiff && game::has(kCanRagdoll))
      PED::SET_PED_CAN_RAGDOLL(r.who, TRUE);
  }
  core::log("on the ground %s: %s, %.1f s after it began", game::ref(r.who).c_str(), how, now - r.at);
  r.clip = {0, 0};
  r.stiff = false;
  r.step = Rise::Step::Watch;
  r.since = 0;
  r.at = now;
  r.next = now + 0.5;
}

void riseClip(Rise& r, uint32_t dict, const char* name, float from, float full, float in, double now, Rise::Step step)
{
  r.clip = {dict, core::joaat(name)};
  anim::How how;
  how.from = from / full;
  how.in = in;
  how.out = 0.3f;
  how.flags = anim::kHoldEnd;
  anim::play(r.who, r.clip, how);
  r.t = from;
  r.full = full;
  r.lost = 0;
  r.step = step;
  r.stepAt = now;
}

void riseForced(Rise& r, double now, const char* why)
{
  core::log("on the ground %s: %s: put on their feet", game::ref(r.who).c_str(), why);
  if (r.clip.name)
    anim::stop(r.who, r.clip);
  r.clip = {0, 0};
  game::wake(r.who);
  game::clearTasks(r.who, true);
  r.step = Rise::Step::Forced;
  r.stepAt = now;
}

void rises(double now, float dt)
{
  for (size_t i = 0; i < g_rises.size();)
  {
    Rise& r = g_rises[i];
    const bool there = game::exists(r.who) && !game::dead(r.who);
    if (!there || now - r.seen > 2.0)
    {
      if (r.step != Rise::Step::Watch)
        riseOver(r, now, there ? "no longer in custody" : "gone");
      g_rises.erase(g_rises.begin() + long(i));
      continue;
    }
    ++i;
    if (r.step == Rise::Step::Watch)
      continue;
    if (game::inVehicle(r.who))
    {
      riseOver(r, now, "in a vehicle");
      continue;
    }
    switch (r.step)
    {
    case Rise::Step::Wake:
    {
      Lying l;
      wakerules::Look k;
      k.knockedOut = game::knockedOut(r.who);
      k.lying = lying(r.who, &l);
      k.limp = game::ragdoll(r.who);
      k.gettingUp = gettingUp(r.who);
      k.clips = want(kRollDict) & want(kGetUpDict);
      k.still = game::speed(r.who) < 0.8f;
      if (k.knockedOut || r.out == 0)
        r.out = now;
      if (wakerules::down(k.knockedOut, k.lying, k.limp) || r.upAt == 0)
        r.upAt = now;
      k.in = now - r.at;
      k.awake = now - r.out;
      k.up = now - r.upAt;
      switch (wakerules::next(k))
      {
      case wakerules::Do::Wake:
        if (now >= r.nextWake)
        {
          game::wake(r.who);
          r.nextWake = now + 1.0;
        }
        break;
      case wakerules::Do::Roll:
      {
        const int n = cuffing::rollFor(l.roll);
        const cuffing::Roll& c = cuffing::kRolls[n];
        game::clearTasks(r.who, true);
        if (game::has(kCanRagdoll))
          PED::SET_PED_CAN_RAGDOLL(r.who, FALSE);
        r.stiff = true;
        fitToRoll(r.who, l, c);
        riseClip(r, kRollDict, c.name, c.from, c.full, 0.f, now, Rise::Step::Roll);
        core::log("on the ground %s: they lie %s: rolled over with %s, %.1f s after it began", game::ref(r.who).c_str(),
                  cuffing::kLying[n], c.name, now - r.at);
        break;
      }
      case wakerules::Do::Force: riseForced(r, now, k.knockedOut ? "they don't come to" : "they don't get up"); break;
      case wakerules::Do::Done: riseOver(r, now, "on their feet by themselves"); break;
      case wakerules::Do::Wait: break;
      }
      break;
    }
    case Rise::Step::Roll:
    case Rise::Step::Up:
    {
      r.t += dt;
      if (anim::playing(r.who, r.clip))
        r.lost = 0;
      else if (r.lost == 0)
        r.lost = now;
      if (r.lost != 0 && now - r.lost > 0.5 && r.t < r.full - 0.1f)
        riseForced(r, now, r.step == Rise::Step::Roll ? "the clip that rolls them over doesn't play" : "the clip that gets them up doesn't play");
      else if (r.step == Rise::Step::Roll && r.t >= r.full - 0.05f)
        riseClip(r, kGetUpDict, "front_to_default", 0.f, cuffing::kGetUp, 0.4f, now, Rise::Step::Up);
      else if (r.step == Rise::Step::Up && r.t >= r.full - 0.03f)
        riseOver(r, now, "on their feet");
      break;
    }
    case Rise::Step::Forced:
      if (now - r.stepAt > 1.0)
      {
        Lying l;
        riseOver(r, now, wakerules::down(game::knockedOut(r.who), lying(r.who, &l), game::ragdoll(r.who)) ? "STILL down" : "on their feet");
      }
      break;
    case Rise::Step::Watch: break;
    }
  }
}

bool inScene(const Ped& who)
{
  return std::any_of(g_scenes.begin(), g_scenes.end(), [&](const Scene& s) {
    return s.stage != Stage::Over && ((s.officer == who && s.stage != Stage::GetUp) || s.suspect == who);
  });
}
} // namespace

bool keepUp(const Ped& who, double now)
{
  auto it = std::find_if(g_rises.begin(), g_rises.end(), [&](const Rise& r) { return r.who == who; });
  if (it == g_rises.end())
  {
    Rise r;
    r.who = who;
    g_rises.push_back(r);
    it = g_rises.end() - 1;
  }
  Rise& r = *it;
  r.seen = now;
  if (r.step != Rise::Step::Watch)
    return true;
  if (now < r.next)
    return false;
  r.next = now + 0.25;
  if (inScene(who) || fallen(who) || !game::exists(who) || game::dead(who) || game::inVehicle(who))
  {
    r.since = 0;
    return false;
  }
  Lying l;
  const bool out = game::knockedOut(who), lies = lying(who, &l), limp = game::ragdoll(who);
  if (!wakerules::down(out, lies, limp))
  {
    r.since = 0;
    if (r.tries > 0 && now - r.at > 20.0)
      r.tries = 0, r.said = false;
    return false;
  }
  if (r.since == 0)
    r.since = now;
  if (now - r.since < wakerules::kDownFor)
    return false;
  if (r.tries >= wakerules::kTries)
  {
    if (!r.said)
      core::log("on the ground %s: they stay down after %d tries", game::ref(who).c_str(), r.tries);
    r.said = true;
    return false;
  }
  ++r.tries;
  r.step = Rise::Step::Wake;
  r.at = r.stepAt = now;
  r.out = r.upAt = r.lost = r.nextWake = 0;
  core::log("on the ground %s: a prisoner lies there for %.1f s (knocked out %d, lying %d, limp %d, getting up %d, health %d): got up, try %d",
            game::ref(who).c_str(), now - r.since, out ? 1 : 0, lies ? 1 : 0, limp ? 1 : 0, gettingUp(who) ? 1 : 0, game::health(who), r.tries);
  return true;
}

State state(const Ped& suspect)
{
  const Scene* s = find(suspect);
  return s ? s->result : State::None;
}

bool busy(const Ped& who)
{
  return inScene(who) || sobriety::busy(who) || codefour::busy(who) ||
         std::any_of(g_rises.begin(), g_rises.end(), [&](const Rise& r) { return r.who == who && r.step != Rise::Step::Watch; });
}

bool arresting(const Ped& officer, const Ped& suspect)
{
  const Scene* s = find(suspect);
  return s && s->stage != Stage::Over && s->kind == Kind::Arrest && s->officer == officer;
}

void cancel(const Ped& who)
{
  for (Scene& s : g_scenes)
    if (s.stage != Stage::Over && ((s.officer == who && s.stage != Stage::GetUp) || s.suspect == who))
      finish(s, core::now(), "no longer needed");
  for (Rise& r : g_rises)
    if (r.who == who && r.step != Rise::Step::Watch)
      riseOver(r, core::now(), "something else to do with them");
}

void tick(double now)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  if (now < g_standBy)
    wantGround();
  falls(now);
  rises(now, dt);
  if (g_scenes.empty() && g_falls.empty() &&
      std::none_of(g_rises.begin(), g_rises.end(), [](const Rise& r) { return r.step != Rise::Step::Watch; }))
  {
    if (!g_dicts.empty() && now >= g_standBy)
    {
      for (uint32_t d : g_dicts)
        anim::drop(d);
      g_dicts.clear();
    }
    return;
  }
  for (Scene& s : g_scenes)
  {
    if (s.stage == Stage::Over)
      continue;
    const char* why = trouble(s, now);
    if (*why)
      finish(s, now, why);
    else if (s.stage == Stage::WalkUp)
      s.kind == Kind::Arrest ? walkToThem(s, now) : walkBehind(s, now);
    else if (s.stage == Stage::Roll)
      rolling(s, now, dt);
    else if (s.stage == Stage::GetUp)
      gettingUpCuffed(s, now, dt);
    else if (s.stage == Stage::Pat)
      patting(s, now);
    else
      run(s, now, dt);
  }
  g_scenes.erase(std::remove_if(g_scenes.begin(), g_scenes.end(),
                                [&](const Scene& s) { return s.stage == Stage::Over && now - s.over > 5.0; }),
                 g_scenes.end());
}

void clear()
{
  for (Scene& s : g_scenes)
    if (s.stage != Stage::Over)
      letGo(s);
  g_scenes.clear();
  for (Fall& f : g_falls)
    getUp(f, "cleared away");
  g_falls.clear();
  for (Rise& r : g_rises)
    if (r.step != Rise::Step::Watch)
      riseOver(r, core::now(), "cleared away");
  g_rises.clear();
}

void reload()
{
  g_loaded = false;
}
} // namespace arrestscene
