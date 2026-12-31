// Hands up, dropping what's in them, and walking backwards to you (handsup.h; the sums are in walkback.h).
//
// The hands are the game's own hands-up task while they face you, and looked at: where the wrists are over the hips says
// whether they're really up. Walking backwards is two of the game's clips at once: its ordinary backwards walk for the
// whole body (which takes them along by itself), and the hands-up arms on top of it.
#include "handsup.h"

#include "anim.h"
#include "arrestscene.h"
#include "evidencescene.h"
#include "fleet.h"
#include "police.h"
#include "walkback.h"

#include <algorithm>
#include <vector>

namespace handsup
{
namespace
{
constexpr uint64_t kWeaponAt = 0x465FE2ABC5781BB4ull;   // GET_CURRENT_PED_WEAPON (by the place on the body: 0 and 1 are the hands)
constexpr uint64_t kObjectAt = 0x650F4A03C4C6F56Cull;   // GET_CURRENT_PED_WEAPON_ENTITY_INDEX
constexpr uint64_t kDrop = 0x1AFD2C98310B39A2ull;       // MAKE_PED_DROP_WEAPON
constexpr uint64_t kIsArmed = 0xF5C1568E3496F097ull;    // IS_PED_ARMED
constexpr uint64_t kIsGun = 0x114246A28FA41D68ull;      // IS_WEAPON_A_GUN
constexpr uint64_t kIsMelee = 0x2BDFBF256A6C7C23ull;    // IS_WEAPON_MELEE_WEAPON
constexpr uint64_t kIsKnife = 0x936EE6A686D1C108ull;    // _IS_WEAPON_KNIFE
constexpr uint64_t kIsThrown = 0xED257DEECF183E94ull;   // _IS_WEAPON_THROWABLE
constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull;     // TASK_ACHIEVE_HEADING
constexpr uint64_t kIsMale = 0x8B7745B99260A055ull;     // IS_PED_MALE
constexpr uint64_t kExactPlace = 0x53E25C7ADC65CCAEull; // SET_ENTITY_COORDS_NO_OFFSET
constexpr uint32_t kUnarmed = 0xA2719263u;
constexpr uint32_t kUpperBody = 0xA2D3A818u; // upperbodynomover_filter
constexpr int kSolid = 1 | 2 | 16;           // the map, vehicles and objects
constexpr float kHigh = 1.f;                 // a person's own point is this far over the ground

// The arms: someone giving up while they walk. (Not the clip of the pat down, which begins right after this one.)
const anim::Clip kArms = {core::joaat("gameplay@interaction_ped@surrender@idle"), core::joaat("idle_walk")};
// The legs: an ordinary, calm walk backwards, at about 0.75 m/s.
const anim::Clip kLegs[2] = {
    {core::joaat("gameplay@locomotion@male_character@jason@ifm@standing@walk@stance_neutral@bwd"), core::joaat("move_bwd_180")},
    {core::joaat("gameplay@locomotion@female_character@lucia@ifm@standing@walk@stance_neutral@bwd"), core::joaat("move_bwd_180")}};
constexpr float kPace = 0.75f;

bool g_loaded = false, g_backwards = true;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_backwards = ini.geti("walk_backwards", 1) != 0;
}

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

// ---- What's in their hand ----
struct Drop
{
  Ped who;
  Thing thing = Thing::None;
  uint32_t weapon = 0;
  int point = 0, tries = 1;
  double since = 0, next = 0;
  Entity lies;
};
std::vector<Drop> g_drops;

const char* word(Thing t)
{
  return t == Thing::Gun ? "gun" : t == Thing::Knife ? "knife" : t == Thing::Club ? "blunt weapon" : t == Thing::Other ? "thing" : "nothing";
}

// The weapon in one of their hands, 0 with none. (One that hangs on their belt has no object at 0 or 1.)
uint32_t held(const Ped& p, int* point)
{
  *point = 0;
  if (!game::exists(p) || !game::has(kWeaponAt))
    return 0;
  for (int i = 0; i < 2; ++i)
  {
    alignas(16) uint64_t out[4] = {};
    if (!yes(vh::invoke<uint64_t>(kWeaponAt, p, reinterpret_cast<Any>(out), int32_t(i), FALSE)))
      continue;
    const uint32_t w = uint32_t(out[0]);
    if (!w || w == kUnarmed)
      continue;
    if (game::has(kObjectAt) && !game::exists(vh::invoke<Entity>(kObjectAt, p, int32_t(i))) && !game::armed(p))
      continue;
    *point = i;
    return w;
  }
  return 0;
}

Thing kind(const Ped& p, uint32_t w)
{
  auto is = [w](uint64_t native) { return game::has(native) && yes(vh::invoke<uint64_t>(native, w)); };
  if (w && is(kIsKnife))
    return Thing::Knife;
  if (w && is(kIsThrown))
    return Thing::Other;
  if ((w && is(kIsGun)) || game::armed(p))
    return Thing::Gun;
  if (!w)
    return Thing::None;
  if (is(kIsMelee) || (game::has(kIsArmed) && WEAPON::IS_PED_ARMED(p, 1) != FALSE)) // (never without W: fists may count as one)
    return Thing::Club;
  return Thing::Other;
}

// The game's scripts call it in these three ways, the first by far the most.
Entity letGoOf(const Ped& p, int point, int way)
{
  if (!game::has(kDrop))
    return {};
  return WEAPON::MAKE_PED_DROP_WEAPON(p, way < 3 ? TRUE : FALSE, point, FALSE, way == 2 ? TRUE : FALSE);
}

void bareHands(const Ped& p)
{
  WEAPON::SET_CURRENT_PED_WEAPON(p, kUnarmed, TRUE, 0, FALSE, FALSE, 0);
}

// FALSE: over.
bool goesOn(Drop& d, double now)
{
  if (!game::exists(d.who) || game::dead(d.who))
    return false;
  if (now < d.next)
    return true;
  int point = 0;
  const uint32_t still = held(d.who, &point);
  const bool armed = still != 0 || kind(d.who, 0) != Thing::None;
  if (!armed)
  {
    const bool there = game::exists(d.lies);
    const Vector3 at = there ? game::pos(d.lies) : Vector3{};
    core::log("hands up %s: the %s is out of their hand after %.1f s (try %d); %s, %.1f m from them, %.2f m over the ground",
              game::ref(d.who).c_str(), word(d.thing), now - d.since, d.tries, there ? "it lies there" : "the game didn't say where it is",
              there ? game::dist2d(at, game::pos(d.who)) : -1.f, there ? at.z - fleet::onGround(at).z : -1.f);
    bareHands(d.who); // (nothing else comes out instead)
    using evidencerules::Kind;
    evidencescene::dropped(d.who, d.weapon,
                           d.thing == Thing::Gun     ? Kind::Gun
                           : d.thing == Thing::Knife ? Kind::Blade
                           : d.thing == Thing::Club  ? Kind::Weapon
                                                     : Kind::Item,
                           d.lies);
    return false;
  }
  if (++d.tries <= 3)
  {
    core::log("hands up %s: still has %08X in their hand after %.1f s: dropped again, way %d", game::ref(d.who).c_str(), still, now - d.since,
              d.tries);
    if (const Entity e = letGoOf(d.who, point, d.tries); game::exists(e))
      d.lies = e;
    d.next = now + 0.35;
    return true;
  }
  core::log("hands up %s: %08X won't leave their hand: put away", game::ref(d.who).c_str(), still);
  bareHands(d.who);
  return false;
}

// ---- Their hands ----
enum class Stage
{
  Stand,
  Ready, // told to walk back: the clips are fetched, what they held falls
  Turn,
  Walk,
  Plain // no clips: they walk to you facing you
};

struct Man
{
  Ped who;
  Ped to; // the officer who called them back (none: you)
  double since = 0, seen = 0;
  int unseen = 0; // frames since then
  bool back = false;
  bool clip = false; // the arms are held up by the clip, not by the game's task
  bool task = false;
  // Looked at
  bool shown = false;
  double nextLook = 0, downSince = 0, nextGive = 0, clipAt = 0;
  int gave = 0, lines = 0;
  // Walking
  Stage stage = Stage::Stand;
  double stageAt = 0, nextWay = 0, legsAt = 0, legsLost = 0, movedAt = 0;
  walkback::Walk walk;
  float off = 0.f, walked = 0.f, movedFrom = 0.f;
  bool free = true, waits = false, carry = false;
  int legsAgain = 0;
  Vector3 was{};
};
std::vector<Man> g_men;
double g_last = 0, g_unused = 0;
bool g_have = false;

// Taken over by an officer: nothing of ours may go on playing on them.
struct After
{
  Ped who;
  double at;
  bool task; // the game's hands-up task has no end: nor may that go on for someone nobody has any more
};
std::vector<After> g_after;

Man* find(const Ped& p)
{
  for (Man& m : g_men)
    if (m.who == p)
      return &m;
  return nullptr;
}

const anim::Clip& legsOf(const Ped& p)
{
  return kLegs[!game::has(kIsMale) || PED::IS_PED_MALE(p) != FALSE ? 0 : 1];
}

bool clips(const Ped& p)
{
  g_have = true;
  const bool arms = anim::ready(kArms.dict), legs = anim::ready(legsOf(p).dict);
  return arms && legs;
}

// Who they give up to: the officer who called them back, or you.
Ped goalOf(const Man& m)
{
  return m.to.valid() && game::exists(m.to) && !game::dead(m.to) ? m.to : game::me();
}

const char* goalName(const Man& m)
{
  return goalOf(m) == game::me() ? "you" : "the officer";
}

float awayFrom(const Ped& p, const Ped& from)
{
  const Vector3 a = game::pos(p), b = game::pos(from);
  return walkback::away(a.x, a.y, b.x, b.y);
}

float awayFromYou(const Ped& p)
{
  const Man* m = find(p);
  return awayFrom(p, m ? goalOf(*m) : game::me());
}

float gap(const Man& m)
{
  return game::dist(game::pos(m.who), game::pos(goalOf(m)));
}

// Where their wrists and hips are. FALSE: the game didn't say.
bool look(const Ped& p, bool* up, float* over, bool* standing)
{
  Vector3 l, r, hips;
  if (!anim::bone(p, "skel_l_hand", &l) || !anim::bone(p, "skel_r_hand", &r) || !anim::bone(p, "skel_pelvis", &hips))
    return false;
  *up = walkback::up(l.z, r.z, hips.z);
  *over = (l.z + r.z) * 0.5f - hips.z;
  *standing = hips.z - fleet::onGround(hips).z > 0.6f;
  return true;
}

void playArms(Man& m, double now)
{
  if (!anim::ready(kArms.dict))
    return;
  g_have = true;
  anim::How how;
  how.from = core::randFloat(0.f, 0.8f);
  how.in = 0.35f;
  how.out = 0.35f;
  how.filter = kUpperBody;
  how.flags = anim::kLoop | anim::kWhileWalking;
  anim::play(m.who, kArms, how);
  m.clip = true;
  m.clipAt = now;
}

void playLegs(Man& m, double now)
{
  anim::How how;
  how.in = 0.35f;
  how.out = 0.35f;
  how.flags = anim::kLoop;
  how.under = true;
  anim::play(m.who, legsOf(m.who), how);
  m.legsAt = now;
  m.legsLost = 0;
}

void stopArms(Man& m)
{
  if (m.clip)
    anim::stop(m.who, kArms);
  m.clip = false;
}

// Facing you, by the game's own task (-1: until something else, as the game's scripts give it).
void giveTask(Man& m, double now)
{
  stopArms(m);
  m.task = true;
  game::handsUp(m.who, goalOf(m), -1);
  m.nextLook = now + 0.6;
}

// Whether their hands are really up, and up again if not.
void hands(Man& m, double now)
{
  if (now < m.nextLook)
    return;
  m.nextLook = now + 0.2;
  bool up = false, standing = true;
  float over = 0.f;
  const bool known = look(m.who, &up, &over, &standing);
  if (known && !standing)
  {
    m.downSince = 0;
    return; // (on their knees, or on the ground)
  }
  if (known && up)
  {
    if (!m.shown && ++m.lines <= 8)
      core::log("hands up %s: they're up, %.2f m over the hips, %.1f s after the order (%s)", game::ref(m.who).c_str(), over, now - m.since,
                m.clip ? "clip" : "task");
    m.shown = true;
    m.downSince = 0;
    return;
  }
  if (!known && m.clip && anim::playing(m.who, kArms))
    return;
  if (m.downSince == 0)
    m.downSince = now;
  // (Going up takes them a moment, and so does the game to say so.)
  const double patience = !known ? 8.0 : m.gave > 0 || !m.back ? 0.9 : 0.1;
  if (now - m.downSince < patience || now < m.nextGive)
    return;
  // (The clip has to be there first.)
  // (For many the game's task never raises them, however often it's given: the clip after one more try.)
  const bool byClip = m.back || m.stage != Stage::Stand || (known && m.gave > 0);
  if (byClip && !anim::ready(kArms.dict) && (now - m.downSince < 4.0 || m.stage == Stage::Plain)) // (the task would end the walk)
  {
    g_have = true;
    return;
  }
  ++m.gave;
  if (known && ++m.lines <= 8)
    core::log("hands up %s: they're %s (%.2f m over the hips), %.1f s after the order: up %s, %d", game::ref(m.who).c_str(),
              m.shown ? "down again" : "not up", over, now - m.since, byClip ? "by the clip" : "by the task", m.gave);
  m.shown = false;
  m.downSince = 0;
  m.nextGive = now + 1.5;
  if (byClip && anim::ready(kArms.dict))
  {
    if (m.stage == Stage::Stand)
      game::standStill(m.who, -1);
    playArms(m, now);
  }
  else
  {
    g_have = true;
    anim::ready(kArms.dict); // (asked for now: it's there should this one not do it either)
    giveTask(m, now);
  }
}

// ---- Walking backwards ----
void halt(Man& m, double now, const char* why)
{
  const bool walked = m.stage == Stage::Walk;
  if (walked)
    anim::stop(m.who, legsOf(m.who));
  if (m.stage != Stage::Stand)
    core::log("hands up %s: stops: %s; walked %.1f m backwards in %.1f s%s, %.1f m from %s, back turned to within %.0f degrees",
              game::ref(m.who).c_str(), why, m.walked, walked ? now - m.stageAt : 0.0, m.carry ? " (moved along by LPDFR)" : "",
              gap(m), goalName(m), std::fabs(walkback::turn(awayFromYou(m.who) - game::heading(m.who))));
  if (m.stage == Stage::Plain || m.stage == Stage::Ready)
  {
    m.stage = Stage::Stand;
    m.back = false;
    return giveTask(m, now);
  }
  m.stage = Stage::Stand;
  m.back = true;
  game::standStill(m.who, -1);
  m.nextLook = now + 0.3;
}

void plain(Man& m, double now, const char* why)
{
  core::log("hands up %s: no walking backwards: %s; they walk to you as they are", game::ref(m.who).c_str(), why);
  if (m.stage == Stage::Walk)
    anim::stop(m.who, legsOf(m.who));
  m.stage = Stage::Plain;
  m.stageAt = now;
  m.back = false;
  if (!game::goTo(m.who, goalOf(m), 3.f, 1.f))
    return halt(m, now, "no walk to you either");
  playArms(m, now);
}

// Is the way free, OFF degrees beside the straight way back to you?
bool wayFree(const Man& m, float off, float dist)
{
  const Vector3 p = game::pos(m.who);
  float x, y;
  walkback::behind(awayFromYou(m.who) + off, &x, &y);
  const float reach = std::max(0.5f, std::min(walkback::kLook, dist - 0.6f));
  for (float side : {-0.22f, 0.22f})
  {
    const float sx = p.x + y * side, sy = p.y - x * side;
    if (game::solidBetween(game::vec(sx, sy, p.z - 0.35f), game::vec(sx + x * reach, sy + y * reach, p.z - 0.35f), kSolid, m.who))
      return false;
  }
  float ground = 0.f, own = 0.f;
  if (!fleet::groundBelow(game::vec(p.x, p.y, p.z + 0.2f), &own) || std::fabs(p.z - kHigh - own) > 0.5f)
    return true; // (the game doesn't know the ground here)
  const float step = std::min(reach, 0.9f);
  for (float side : {-0.35f, 0.f, 0.35f}) // (not along an edge either)
    if (fleet::groundBelow(game::vec(p.x + x * step + y * side, p.y + y * step - x * side, p.z + 0.2f), &ground) &&
        std::fabs(ground - own) > walkback::kStep)
      return false;
  return true;
}

void walkOn(Man& m, double now, float dt)
{
  const Vector3 p = game::pos(m.who);
  const float dist = game::dist2d(p, game::pos(goalOf(m))), step = game::dist2d(p, m.was);
  m.was = p;
  if (step < 1.f)
    m.walked += step;
  if (now >= m.nextWay)
  {
    m.nextWay = now + 0.15;
    m.free = walkback::detour([&](float off) { return wayFree(m, off, dist); }, m.off, &m.off);
  }
  // Their back stays to you, whichever way you go.
  const float have = game::heading(m.who), want = awayFromYou(m.who) + (m.free ? m.off : 0.f), next = walkback::steer(have, want, dt);
  if (next != have)
    game::setHeading(m.who, next < 0.f ? next + 360.f : next);
  // The legs go on; with no way to go they wait.
  if (!m.free)
  {
    if (!m.waits)
    {
      anim::stop(m.who, legsOf(m.who));
      game::standStill(m.who, -1);
    }
    m.waits = true;
    m.movedAt = now;
    m.movedFrom = m.walked;
  }
  else if (m.waits)
  {
    m.waits = false;
    playLegs(m, now);
  }
  else if (anim::playing(m.who, legsOf(m.who)))
    m.legsLost = 0;
  else if (m.legsLost == 0)
    m.legsLost = now;
  else if (now - m.legsLost > 0.25 && now - m.legsAt > 0.6)
  {
    if (++m.legsAgain > 3)
      return plain(m, now, "the clip doesn't play");
    playLegs(m, now);
  }
  // The clip takes them along. Should it only move their legs, they're moved at its pace.
  if (now - m.movedAt > 1.5)
  {
    if (m.free && m.walked - m.movedFrom < 0.3f)
    {
      if (m.carry || !game::has(kExactPlace))
        return plain(m, now, "they don't get anywhere");
      m.carry = true;
      core::log("hands up %s: the walk doesn't take them along (%.2f m in 1.5 s): moved at its pace", game::ref(m.who).c_str(),
                m.walked - m.movedFrom);
    }
    m.movedAt = now;
    m.movedFrom = m.walked;
  }
  if (m.carry && m.free)
  {
    float x, y;
    walkback::behind(next, &x, &y);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(m.who, game::vec(p.x + x * kPace * dt, p.y + y * kPace * dt, p.z), FALSE, FALSE, FALSE, -1.f);
  }
  switch (walkback::judge(m.walk, dist, m.free, now))
  {
  case walkback::End::Going:
    return;
  case walkback::End::There:
    return halt(m, now, "near enough");
  case walkback::End::Blocked:
    return halt(m, now, "something's in the way behind them");
  case walkback::End::Stuck:
    return halt(m, now, "not getting any nearer");
  case walkback::End::TooFar:
    return halt(m, now, "you're too far off");
  }
}

void step(Man& m, double now, float dt)
{
  const double in = now - m.stageAt;
  switch (m.stage)
  {
  case Stage::Stand:
    return;
  case Stage::Ready:
  {
    const bool have = clips(m.who);
    if (have && (!dropping(m.who) || in > 1.3))
    {
      const float want = awayFromYou(m.who);
      playArms(m, now);
      if (std::fabs(walkback::turn(want - game::heading(m.who))) > walkback::kTurned && game::has(kTurnTo))
        TASK::TASK_ACHIEVE_HEADING(m.who, game::headingToGame(want < 0.f ? want + 360.f : want), 2500);
      else
        game::standStill(m.who, -1);
      m.stage = Stage::Turn;
      m.stageAt = now;
      m.back = true;
      m.nextLook = now + 0.6;
    }
    else if (in > 3.5)
      plain(m, now, have ? "still dropping something" : "the clips didn't load");
    return;
  }
  case Stage::Turn:
  {
    const float off = std::fabs(walkback::turn(awayFromYou(m.who) - game::heading(m.who)));
    if (off > walkback::kTurned && in < 2.6)
      return;
    if (in < 0.35) // (the arms are on their way up)
      return;
    core::log("hands up %s: back turned to within %.0f degrees after %.1f s, %.1f m from %s", game::ref(m.who).c_str(), off, in,
              gap(m), goalName(m));
    if (off < 60.f && game::dist2d(game::pos(m.who), game::pos(goalOf(m))) <= walkback::kGap + 0.3f)
      return halt(m, now, "near enough already");
    m.stage = Stage::Walk;
    m.stageAt = m.movedAt = now;
    m.walk = {};
    m.walked = m.movedFrom = m.off = 0.f;
    m.free = true;
    m.waits = m.carry = false;
    m.legsAgain = 0;
    m.was = game::pos(m.who);
    playLegs(m, now);
    return;
  }
  case Stage::Walk:
    return walkOn(m, now, dt);
  case Stage::Plain:
    if (gap(m) <= 3.6f || in > 15.0)
      halt(m, now, in > 15.0 ? "it took too long" : "near enough");
    return;
  }
}

// What's played on them ends.
void giveBack(Man& m)
{
  if (!game::exists(m.who))
    return;
  if (m.stage == Stage::Walk)
    anim::stop(m.who, legsOf(m.who));
  stopArms(m);
}

void erase(const Ped& p)
{
  g_men.erase(std::remove_if(g_men.begin(), g_men.end(), [&](const Man& m) { return m.who == p; }), g_men.end());
}

Man& make(const Ped& p, bool back)
{
  if (Man* m = find(p))
    return *m;
  Man m;
  m.who = p;
  m.back = back;
  m.since = m.seen = core::now();
  g_men.push_back(m);
  return g_men.back();
}
} // namespace

Thing inHand(const Ped& p)
{
  if (!game::exists(p) || game::dead(p))
    return Thing::None;
  int point = 0;
  return kind(p, held(p, &point));
}

uint32_t holding(const Ped& p, int* point, Entity* thing)
{
  *thing = Entity{};
  const uint32_t w = held(p, point);
  if (w && game::has(kObjectAt))
    *thing = vh::invoke<Entity>(kObjectAt, p, int32_t(*point));
  return w;
}

Entity letGo(const Ped& p, int point, int way)
{
  return game::exists(p) ? letGoOf(p, point, way) : Entity{};
}

bool dropping(const Ped& p)
{
  return std::any_of(g_drops.begin(), g_drops.end(), [&](const Drop& d) { return d.who == p; });
}

Thing drop(const Ped& p)
{
  if (!game::exists(p) || game::dead(p) || dropping(p))
    return Thing::None;
  Drop d;
  d.who = p;
  d.weapon = held(p, &d.point);
  d.thing = kind(p, d.weapon);
  if (d.thing == Thing::None)
    return d.thing;
  d.since = core::now();
  d.next = d.since + 0.3;
  d.lies = letGoOf(p, d.point, 1);
  core::log("hands up %s: a %s in their %s hand (%08X): told to drop it, %.1f m from you", game::ref(p).c_str(), word(d.thing),
            d.point == 0 ? "right" : "other", d.weapon, game::distTo(p));
  g_drops.push_back(d);
  return d.thing;
}

void keep(const Ped& p, bool back)
{
  Man& m = make(p, back);
  m.seen = core::now();
  m.unseen = 0;
}

bool backTurned(const Ped& p)
{
  const Man* m = find(p);
  return m && m->back;
}

bool walking(const Ped& p)
{
  const Man* m = find(p);
  return m && m->stage != Stage::Stand;
}

bool raised(const Ped& p)
{
  const Man* m = find(p);
  return m && !m->back && m->stage == Stage::Stand && m->shown;
}

void face(const Ped& p)
{
  Man* m = find(p);
  if (!m || raised(p)) // (they are already)
    return;
  if (m->stage == Stage::Walk)
    anim::stop(p, legsOf(p));
  m->stage = Stage::Stand;
  m->back = false;
  m->gave = 0;
  m->shown = false;
  m->since = core::now();
  giveTask(*m, core::now());
}

bool walk(const Ped& p, const Ped& to)
{
  load();
  Man& m = make(p, false);
  m.to = to;
  m.seen = core::now();
  m.unseen = 0;
  if (m.stage == Stage::Ready || m.stage == Stage::Turn || m.stage == Stage::Walk)
    return true; // (on the way already)
  const double now = core::now();
  if (!g_backwards || !anim::available())
  {
    plain(m, now, g_backwards ? "a game function is missing" : "switched off");
    return false;
  }
  clips(p);
  m.stage = Stage::Ready;
  m.stageAt = now;
  core::log("hands up %s: told to walk back, %.1f m from %s", game::ref(p).c_str(), gap(m), goalName(m));
  return true;
}

void stay(const Ped& p)
{
  if (Man* m = find(p); m && m->stage != Stage::Stand)
    halt(*m, core::now(), "told to stay there");
}

void end(const Ped& p, const char* why, bool faceYou)
{
  Man* m = find(p);
  if (!m)
    return;
  core::log("hands up %s: hands down after %.0f s: %s", game::ref(p).c_str(), core::now() - m->since, why);
  giveBack(*m);
  if (faceYou && m->back)
    turnToYou(p);
  else if (faceYou && game::exists(p))
    game::standStill(p, -1);
  erase(p);
}

void turnToYou(const Ped& p)
{
  if (!game::exists(p))
    return;
  if (!game::has(kTurnTo))
    return game::turnToFace(p, game::me());
  TASK::TASK_ACHIEVE_HEADING(p, game::headingToGame(std::fmod(awayFrom(p, game::me()) + 540.f, 360.f)), 2000);
}

void taken(const Ped& p)
{
  Man* m = find(p);
  if (!m)
    return;
  core::log("hands up %s: an officer takes hold of them, %s", game::ref(p).c_str(), m->back ? "back turned" : "facing you");
  if (m->stage == Stage::Walk)
    anim::stop(p, legsOf(p));
  if (m->clip) // (what's played next takes its place; looked at again in a moment)
    g_after.push_back({p, core::now() + 0.7, false});
  erase(p);
}

void tick(double now)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  g_drops.erase(std::remove_if(g_drops.begin(), g_drops.end(), [&](Drop& d) { return !goesOn(d, now); }), g_drops.end());
  for (size_t i = 0; i < g_after.size();)
  {
    if (now < g_after[i].at)
    {
      ++i;
      continue;
    }
    const Ped& p = g_after[i].who;
    if (g_after[i].task)
    {
      bool up = false, standing = false;
      float over = 0.f;
      if (game::exists(p) && !game::dead(p) && !contacts::known(p) && !pursuit::involves(p) && !game::claimed(p) && !game::armed(p) &&
          game::speed(p) < 0.3f && look(p, &up, &over, &standing) && up)
      {
        core::log("hands up %s: nobody has them any more: hands down", game::ref(p).c_str());
        game::clearTasks(p, false);
      }
    }
    else if (anim::playing(p, kArms))
    {
      core::log("hands up %s: the clip was still playing: stopped", game::ref(p).c_str());
      anim::stop(p, kArms);
    }
    g_after.erase(g_after.begin() + long(i));
  }
  for (size_t i = 0; i < g_men.size();)
  {
    Man& m = g_men[i];
    if (!game::exists(m.who) || game::dead(m.who))
    {
      giveBack(m);
      g_men.erase(g_men.begin() + long(i));
      continue;
    }
    // An officer is walking up to them: they stand there, hands up, until they're taken hold of.
    const bool officer = arrestscene::busy(m.who);
    if (officer)
      m.seen = now, m.unseen = 0;
    // (Frames as well as time: after one long frame, or the game paused, nobody has had a chance to say so yet.)
    if ((++m.unseen > 3 && now - m.seen > 0.3) || game::inVehicle(m.who))
    {
      if (now - m.since > 1.0)
        core::log("hands up %s: over after %.0f s", game::ref(m.who).c_str(), now - m.since);
      giveBack(m);
      if (m.task)
        g_after.push_back({m.who, now + 1.0, true});
      g_men.erase(g_men.begin() + long(i));
      continue;
    }
    if (game::ragdoll(m.who) || game::knockedOut(m.who) || arrestscene::fallen(m.who))
    {
      if (m.stage != Stage::Stand)
      {
        giveBack(m);
        m.stage = Stage::Stand;
        core::log("hands up %s: went down", game::ref(m.who).c_str());
      }
      m.downSince = 0;
      m.nextLook = now + 0.5;
    }
    else if (officer)
    {
      if (m.stage != Stage::Stand)
        halt(m, now, "an officer is coming up to them");
    }
    else
    {
      step(m, now, dt);
      hands(m, now);
    }
    ++i;
  }
  // The clips are let go of a while after the last one.
  if (!g_men.empty() || !g_after.empty())
    g_unused = now;
  else if (g_have && now - g_unused > 20.0)
  {
    g_have = false;
    anim::drop(kArms.dict);
    for (const anim::Clip& c : kLegs)
      anim::drop(c.dict);
  }
}

void clear()
{
  for (Man& m : g_men)
    giveBack(m);
  g_men.clear();
  g_drops.clear();
  g_after.clear();
}

void reload()
{
  g_loaded = false;
}
} // namespace handsup
