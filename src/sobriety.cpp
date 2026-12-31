// The field sobriety test and the breathalyzer (sobriety.h, sobrietyrules.h).
//
// The game made these clips for its own police stops, in pairs: the officer in front, the driver on their feet a metre off.
// The driver's half moves them by itself; while the officer shows or holds something, the officer is fixed to the driver
// and moved along their side of the clip (as in arrestscene.cpp). In between you're free to walk about and watch.
//
//   the test:     Come (both to a place with room), Eyes, Come, Tell, Walk [Lost, Back], Come, Show, Leg [Down, Again]
//   the breath:   Come, Breath; without the clips (through a car's window, their hands cuffed): Hold
//   a DNA swab:   Come, Swab (your half of the breath clip, as far as the raised hand); in a car: Hold
//
// The breath tester itself, its screen and what's heard of it, is in pbt.cpp.
#include "sobriety.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "anim.h"
#include "arrestscene.h"
#include "fleet.h"
#include "pbt.h"
#include "police.h"
#include "radio.h"

namespace sobriety
{
namespace
{
using namespace sobrietyrules;

#define SOBRIETY_DICT(n) "scripted@non_interactive_events@vehicle@police_pulled_over@sobriety_test@" n
const uint32_t kWalkDict = core::joaat(SOBRIETY_DICT("walk_and_turn"));
const uint32_t kLegDict = core::joaat(SOBRIETY_DICT("one_leg_stand"));
const uint32_t kBreathDict = core::joaat(SOBRIETY_DICT("breathalyzer_sober_g"));
const uint32_t kOfficerClip = core::joaat("action_ped_00"), kDriverClip = core::joaat("action_ped_01");
constexpr uint64_t kAttach = 0x54F86920946442C7ull;     // ATTACH_ENTITY_TO_ENTITY
constexpr uint64_t kClipTime = 0x61D7758C9D8ADFC7ull;   // GET_ENTITY_ANIM_CURRENT_TIME
constexpr uint64_t kCanRagdoll = 0xA95AB1D54ED7C88Full; // SET_PED_CAN_RAGDOLL
constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull;     // TASK_ACHIEVE_HEADING
constexpr uint64_t kBoneIndex = 0x3893EDB145357016ull;  // GET_ENTITY_BONE_INDEX_BY_NAME
constexpr uint64_t kDrunk = 0xA4FB052CBF9330AAull;      // _SET_PED_DRUNKNESS (the game's missions use it on anyone)
// Both sit in the game's own place for a thing in the right hand, as the clip has the breathalyzer; the pen upright
// against the fingers.
constexpr const char* kPropBone = "ph_r_hand";

enum class Stage
{
  Come,   // the driver to their place, you in front of them
  Eyes,
  Tell,   // how to walk
  Walk,
  Lost,   // off the line, to its end
  Back,   // and back again
  Show,   // how to stand on one leg
  Leg,
  Down,   // the foot came down
  Again,
  Close,  // a moment before it's over
  Breath,
  Swab,
  Hold,
  Over
};

// One of the two in a clip of theirs.
struct Play
{
  Ped who;
  anim::Clip clip{0, 0};
  float t = 0.f, full = 1.f, rate = 1.f;
  double lost = 0;
};

struct Test
{
  Ped who;
  Vehicle car;
  bool breath = false, on = false, plain = false; // (PLAIN: no clips, you just hold it out to them)
  bool swab = false; // (with BREATH: where they stand, and nobody walks anywhere)
  Stage stage = Stage::Over, then = Stage::Over; // (THEN: after Come)
  State result = State::None;
  std::string why;
  double since = 0, stageAt = 0, over = 0, nextWalk = 0, nextStep = 0, nextTurn = 0, thereAt = 0, closeAt = 0, awayAt = 0, spoke = 0, restUntil = 0;
  At place;            // where the driver stands and faces, on the map
  bool line = false, there = false, called = false, told = false, spoken = false, begun = false;
  Clues clues;
  uint64_t seed = 0;
  float bac = 0.f;
  Play you, them;
  At from;             // where you were when a clip of yours began, seen from them
  float fromZ = 0.f;
  bool held = false, stiff = false, stiffThem = false;
  Entity thing;        // the pen or the breathalyzer
  bool shown = false, measured = false;
};
Test g;
int g_gen = 0; // (a thing that's made after its test is over is thrown away)
std::vector<uint32_t> g_dicts;
std::vector<Ped> g_swaying;
double g_last = 0, g_nextSway = 0;
bool g_loaded = false, g_enabled = true, g_swayOn = true;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("sobriety_animations", 1) != 0;
  g_swayOn = ini.geti("drunk_walk", 1) != 0;
}

const char* const kLogStages[] = {"coming", "the eyes", "telling them how to walk", "the walk", "off the line", "coming back",
                                  "showing the one-leg stand", "one leg", "the foot is down", "one leg again", "the end",
                                  "the breathalyzer", "the swab", "holding it out to them", "over"};
const char* stageName(Stage s)
{
  return kLogStages[int(s)];
}
const char* logOnly(const char* text) // (no text for the screen: tools/gen_lang.py leaves these out)
{
  return text;
}

// ---- Clips ----
bool want(uint32_t dict)
{
  if (std::find(g_dicts.begin(), g_dicts.end(), dict) == g_dicts.end())
    g_dicts.push_back(dict);
  return anim::ready(dict);
}

bool wantAll(bool breath)
{
  return breath ? want(kBreathDict) : (want(kBreathDict) & want(kWalkDict) & want(kLegDict));
}

void begin(Play& p, const Ped& who, uint32_t dict, uint32_t name, float from, float full, float in, float rate = 1.f)
{
  p.who = who;
  p.clip = {dict, name};
  p.t = from;
  p.full = full;
  p.rate = rate;
  p.lost = 0;
  anim::How how;
  how.from = from / full;
  how.rate = rate;
  how.in = in;
  how.out = 0.4f;
  how.flags = anim::kHoldEnd;
  anim::play(who, p.clip, how);
}

void end(Play& p)
{
  if (p.clip.name)
    anim::stop(p.who, p.clip);
  p.clip = {0, 0};
}

// FALSE: it isn't playing (any more).
bool step(Play& p, double now, float dt)
{
  if (!p.clip.name)
    return true;
  p.t += dt * p.rate;
  if (game::has(kClipTime))
  {
    const float at = ENTITY::GET_ENTITY_ANIM_CURRENT_TIME(p.who, int(p.clip.dict), int(p.clip.name)) * p.full;
    if (std::isfinite(at) && at > 0.f && std::fabs(at - p.t) < 0.6f)
      p.t = at;
  }
  if (anim::playing(p.who, p.clip))
    p.lost = 0;
  else if (p.lost == 0)
    p.lost = now;
  return p.lost == 0 || now - p.lost < 0.5;
}

// ---- Places ----
At onMap(const Entity& e)
{
  const Vector3 p = game::pos(e);
  return {p.x, p.y, game::heading(e)};
}

float headingTo(const Vector3& from, const Vector3& to)
{
  return std::atan2(-(to.x - from.x), to.y - from.y) * 57.29578f;
}

std::vector<Box> carsAround(const Vehicle& theirs, Box* mine, bool* has)
{
  std::vector<Box> out;
  *has = false;
  std::vector<Vehicle> cars = game::nearbyVehicles(22.f, 24, true);
  if (game::exists(theirs) && std::none_of(cars.begin(), cars.end(), [&](const Vehicle& v) { return v == theirs; }))
    cars.push_back(theirs);
  for (const Vehicle& v : cars)
  {
    Vector3 mn, mx;
    if (!game::modelBox(v, &mn, &mx) || std::fabs(game::pos(v).z - game::pos(g.who).z) > 3.f)
      continue;
    const Box b = {onMap(v), mn.x, mx.x, mn.y, mx.y};
    out.push_back(b);
    if (v == theirs && game::distTo(v) < 25.f)
      *mine = b, *has = true;
  }
  return out;
}

// Even ground and nothing in the way (walls, posts, bins): looked at with the game's own rays.
bool openGround(const Place& p, float z)
{
  auto point = [&](float x, float y) {
    const At m = cuffing::onto(p.at, {x, y, 0.f});
    return fleet::onGround(game::vec(m.x, m.y, z));
  };
  const std::vector<At> where = p.line ? std::vector<At>{{0.f, 0.f}, {-0.05f, 1.f}, {-0.6f, 0.5f}, {-1.3f, 0.5f}, {-2.f, 0.5f}, {-2.7f, 0.5f}}
                                       : std::vector<At>{{0.f, 0.f}, {-0.05f, 1.f}, {0.73f, 0.94f}};
  std::vector<Vector3> at;
  for (const At& w : where)
    at.push_back(point(w.x, w.y));
  for (size_t i = 1; i < at.size(); ++i)
    if (std::fabs(at[i].z - at[i == 1 || !p.line ? 0 : i - 1].z) > 0.16f)
      return false; // a kerb, a step or a slope
  auto free = [&](Vector3 a, Vector3 b) {
    a.z += 0.6f, b.z += 0.6f;
    return !game::solidBetween(a, b, 1 | 16, g.who);
  };
  if (!free(at[0], at[1]) || !free(at[1], point(0.8f, 0.94f)))
    return false;
  return !p.line || (free(point(0.3f, 0.5f), point(-3.f, 0.5f)) && free(point(0.3f, 0.85f), point(-3.f, 0.85f)));
}

// Where to do it. FALSE: there's no room at all.
bool choose(bool canWalk)
{
  Box theirs;
  bool has = false;
  const std::vector<Box> cars = carsAround(g.car, &theirs, &has);
  const Vector3 here = game::pos(g.who);
  Road road;
  Vector3 node;
  float h = 0.f;
  if (fleet::roadAt(here, &node, &h) && game::dist2d(node, here) < 16.f && std::fabs(node.z - here.z) < 3.f)
  {
    road.known = true;
    road.at = {node.x, node.y, h};
    road.car = has ? fromRoad(road, theirs.at.x, theirs.at.y) : 0.f;
  }
  At now = onMap(g.who);
  now.yaw = headingTo(here, game::pos(game::me())); // (facing you as they are)
  int looked = 0;
  for (const Place& p : places(now, has ? &theirs : nullptr, cars, road))
  {
    if (p.line && !canWalk)
      continue;
    if (++looked > 40)
      break;
    if (!openGround(p, here.z - 1.f))
      continue;
    g.place = p.at;
    g.line = p.line;
    core::log("sobriety %s: %s, %.1f m from where they stand (cost %.2f, place %d looked at), %.1f m from the middle of the road (their car %.1f)",
              game::ref(g.who).c_str(), p.line ? "room for all of it" : "no room for the walk",
              std::hypot(p.at.x - here.x, p.at.y - here.y), p.cost, looked, road.known ? fromRoad(road, p.at.x, p.at.y) : -1.f, road.car);
    return true;
  }
  // Nothing passed: the first place free of cars, without the walk.
  std::vector<At> turns;
  for (int i = 0; i < 16; ++i)
    turns.push_back({now.x, now.y, cuffing::turn(now.yaw + 22.5f * float((i + 1) / 2) * (i % 2 ? 1.f : -1.f))});
  for (const At& t : turns)
    if (clear(t, kSpot, cars))
    {
      g.place = t;
      g.line = false;
      core::log("sobriety %s: no good place near by (%d looked at): where they stand, without the walk", game::ref(g.who).c_str(), looked);
      return true;
    }
  return false;
}

// ---- You, fixed to them ----
void stiffen(const Ped& p, bool& is, bool on)
{
  if (is == on || !game::has(kCanRagdoll))
    return;
  is = on;
  if (game::exists(p))
    PED::SET_PED_CAN_RAGDOLL(p, on ? FALSE : TRUE);
}

At seenFrom(const Entity& p, const Entity& other)
{
  return cuffing::into(onMap(p), onMap(other));
}

void takeHold()
{
  const Ped self = game::me();
  g.from = seenFrom(g.who, self);
  g.fromZ = game::pos(self).z - game::pos(g.who).z;
  if (game::armed(self))
    holster::emptyHands(self);
  game::clearTasks(self, false);
  stiffen(self, g.stiff, true);
  g.held = true;
}

void place(const Path& path, float turned = 0.f)
{
  const Ped self = game::me();
  const double in = core::now() - g.stageAt;
  const float left = 1.f - cuffing::ease(float(in / 0.7));
  const At on = along(path, g.you.t);
  At at = left > 0.f ? cuffing::come(g.from, on, float(in / 0.7)) : on;
  at.yaw = cuffing::turn(at.yaw + turned);
  ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(self, g.who, TRUE); // (this frame)
  ENTITY::ATTACH_ENTITY_TO_ENTITY(self, g.who, -1, game::vec(at.x, at.y, g.fromZ * left), game::vec(0.f, 0.f, game::degreesToRot(at.yaw)),
                                  FALSE, FALSE, FALSE, FALSE, 2);
}

void letYouGo()
{
  end(g.you);
  if (g.held)
    game::detach(game::me());
  g.held = false;
  stiffen(game::me(), g.stiff, false);
}

// The driver comes out of a clip and stands there.
void letThemStand()
{
  end(g.them);
  stiffen(g.who, g.stiffThem, false);
  if (game::exists(g.who) && !game::dead(g.who))
    game::standStill(g.who, -1);
}

void playThem(uint32_t dict, float from, float full, float in, float rate = 1.f)
{
  game::clearTasks(g.who, false);
  stiffen(g.who, g.stiffThem, true);
  begin(g.them, g.who, dict, kDriverClip, from, full, in, rate);
}

// ---- The thing in your hand ----
void show(bool on)
{
  if (g.shown == on || !game::exists(g.thing))
    return;
  g.shown = on;
  game::unseen(g.thing, !on);
}

void makeThing()
{
  const int gen = g_gen;
  const bool breath = g.breath && !g.swab; // (the pen is about as thin as a swab)
  fleet::inBackground([gen, breath] {
    const uint64_t key = game::modelKey(breath ? "prop_am_breathalyser_01a" : "prop_am_ped_pen_01a");
    const Ped self = game::me();
    Entity made;
    const bool loaded = game::loadModel(key, 4000);
    const bool ok = loaded && gen == g_gen && game::createObject(key, game::offset(self, 0.25f, 0.f, -0.1f), &made);
    game::releaseModel(key);
    if (!ok || gen != g_gen || !g.on)
    {
      if (game::exists(made))
        game::removeObject(made);
      if (!ok && gen == g_gen)
        core::log("sobriety: the %s couldn't be made (model loaded %d)", breath ? "breathalyzer" : "pen", loaded ? 1 : 0);
      return;
    }
    const int bone = game::has(kBoneIndex) ? vh::invoke<int>(kBoneIndex, self, core::joaat(kPropBone)) : -1;
    ENTITY::ATTACH_ENTITY_TO_ENTITY(made, self, bone, breath ? game::vec(0.f, 0.f, 0.f) : game::vec(-0.022f, 0.012f, 0.10f),
                                    breath ? game::vec(0.f, 0.f, 0.f) : game::vec(0.f, game::degreesToRot(-90.f), 0.f), FALSE, FALSE, FALSE,
                                    FALSE, 2);
    game::unseen(made, true);
    g.thing = made;
    g.shown = false;
    core::log("sobriety: the %s is ready (bone %d)", breath ? "breathalyzer" : "pen", bone);
  });
}

// Once: whether it's where the clip has it, for the log.
void measure()
{
  if (g.measured || !g.shown || !game::exists(g.thing))
    return;
  g.measured = true;
  Vector3 hand, head;
  if (!anim::bone(game::me(), "skel_r_hand", &hand) || !anim::bone(g.who, "skel_head", &head))
    return;
  const bool tester = g.breath && !g.swab;
  const Vector3 low = game::pos(g.thing), top = game::offset(g.thing, tester ? 0.f : 0.08f, 0.f, tester ? 0.127f : 0.f);
  const At you = seenFrom(g.who, game::me());
  core::log("sobriety: held up: %.2f m from your wrist, %.2f m from their head, its top %.2f m over its middle or foot; the wrist %.2f m over your "
            "middle; you stand %.2f right, %.2f ahead of them, turned %.0f; they face %.0f off",
            game::dist(low, hand), game::dist(top, head), top.z - low.z, hand.z - game::pos(game::me()).z, you.x, you.y, you.yaw,
            cuffing::turn(game::heading(g.who) - g.place.yaw));
}

// ---- Beginning and ending ----
void to(Stage s, double now)
{
  core::log("sobriety %s: %s, %.1f s in", game::ref(g.who).c_str(), stageName(s), now - g.since);
  g.stage = s;
  g.stageAt = now;
  g.told = g.spoken = g.begun = false;
}

void come(Stage then, double now)
{
  letYouGo();
  end(g.them);
  show(false);
  to(Stage::Come, now);
  g.then = then;
  g.thereAt = g.closeAt = 0;
  g.there = false;
  g.nextWalk = g.nextStep = g.nextTurn = 0;
}

void tidy()
{
  const bool walking = g.stage == Stage::Come && g.nextStep > 0 && !g.held;
  letYouGo();
  end(g.them);
  stiffen(g.who, g.stiffThem, false);
  if (game::exists(g.thing))
    game::removeObject(g.thing);
  g.thing = Entity{};
  ++g_gen;
  const Ped self = game::me();
  if (walking && game::exists(self) && !game::dead(self))
    game::clearTasks(self, false);
}

void finish(const std::string& why)
{
  const Stage was = g.stage;
  tidy();
  g.result = why.empty() ? State::Done : State::Failed;
  g.why = why;
  g.on = false;
  g.stage = Stage::Over;
  g.over = core::now();
  if (g.breath && !g.swab && !why.empty())
    pbt::away();
  core::log("sobriety %s: %s after %.1f s%s%s%s", game::ref(g.who).c_str(), why.empty() ? "done" : "broken off", g.over - g.since,
            why.empty() ? "" : " during ", why.empty() ? "" : stageName(was), why.empty() ? "" : (": " + why).c_str());
}

// The game doesn't play it: you've done it all the same.
void unplayed(const char* why)
{
  core::log("sobriety %s: %s during %s: the result without the rest of it", game::ref(g.who).c_str(), why, stageName(g.stage));
  finish("");
}

// Why it can't go on ("" when it can).
std::string trouble(double now)
{
  const Ped self = game::me();
  if (!game::exists(g.who) || game::dead(g.who))
    return "They're gone.";
  if (game::dead(self) || game::inVehicle(self))
    return "You left them.";
  if (game::inVehicle(g.who) && !g.plain)
    return "They got in a vehicle.";
  if (pursuit::involves(g.who) || game::fleeing(g.who))
    return "They're running.";
  if (game::ragdoll(g.who) || game::ragdoll(self))
    return "Someone was knocked over.";
  if (scene::fistfight())
    return "You're in a fight.";
  for (const Ped& p : scene::attackers())
    if (scene::shootingLately(p) && game::distTo(p) < 60.f)
      return "Someone is shooting.";
  // You may walk about while they do their part, but not away.
  if (game::distTo(g.who) < (g.plain ? 5.f : 14.f))
    g.awayAt = now;
  else if (now - g.awayAt > (g.plain ? 1.5 : 4.0))
    return "You walked away.";
  return {};
}

// ---- What's said ----
void say(const char* words)
{
  if (g.told)
    return;
  g.told = true;
  g.spoke = core::now();
  const int gen = g_gen;
  radio::youSay(words, [gen] {
    if (gen == g_gen)
      g.spoken = true;
  });
}

template <size_t N> void theySay(const char* const (&lines)[N])
{
  radio::pedSay(g.who, lines[size_t(core::randInt(0, int(N) - 1))], true);
}

bool drunk()
{
  return g.bac >= 0.08f;
}

// You've said it all, or you were given time enough to.
bool heard(double now)
{
  return g.spoken || now - g.spoke > 9.0;
}

// ---- Each part ----
// They go to their place and face you; you step up in front of them.
void without(bool loaded, double now);
void coming(double now)
{
  const Ped self = game::me();
  const Vector3 them = game::pos(g.who), spot = game::vec(g.place.x, g.place.y, them.z);
  const float off = game::dist2d(them, spot);
  const double in = now - g.stageAt;
  if (!g.there)
  {
    const bool late = in > 16.0;
    if (off > 1.6f && !g.breath)
    {
      if (g.then == Stage::Eyes)
        say("Step over here for me, please.");
      if (late)
      {
        core::log("sobriety %s: they don't get there (%.1f m off): where they stand then", game::ref(g.who).c_str(), off);
        if (!choose(false))
          return finish("There's no room for it here.");
        g.place.x = them.x, g.place.y = them.y;
        if (g.then != Stage::Show) // (what they've walked already counts)
        {
          g.clues = sobrietyrules::clues(g.bac, persona::of(g.who).attitude == 1, g.seed, false);
          if (g.then == Stage::Tell)
            g.then = Stage::Show;
        }
      }
    }
    if (off < 0.55f || late || g.breath || (off < 1.f && in > 6.0))
    {
      g.there = true;
      g.thereAt = now;
      game::standStill(g.who, -1);
      // (From here they stand where they are: a step off it doesn't matter.)
      g.place.x = them.x, g.place.y = them.y;
    }
    else if (now >= g.nextWalk)
    {
      game::moveTo(g.who, spot, 1.f);
      g.nextWalk = now + 3.0;
    }
  }
  const float turned = std::fabs(cuffing::turn(g.place.yaw - game::heading(g.who)));
  if (g.there && turned > 8.f && now >= g.nextTurn && now - g.thereAt < 3.5)
  {
    if (game::has(kTurnTo))
      TASK::TASK_ACHIEVE_HEADING(g.who, game::headingToGame(cuffing::turn(g.place.yaw)), 1500);
    g.nextTurn = now + 1.6;
  }
  const bool facing = g.there && (turned < 14.f || now - g.thereAt > 3.5);

  // You: the last steps are walked for you once you're near them.
  const At spotYou = cuffing::onto(g.place, kInFront);
  const Vector3 mine = game::pos(self), goal = game::vec(spotYou.x, spotYou.y, mine.z);
  const float left = game::dist2d(mine, goal);
  if (!g.there || game::dist2d(mine, them) > 3.6f)
    g.closeAt = 0;
  else if (g.closeAt == 0)
    g.closeAt = now;
  const double close = g.closeAt != 0 ? now - g.closeAt : 0.0;
  if (g.closeAt != 0 && left > 0.35f && now >= g.nextStep && close < 9.0)
  {
    // (From behind them: round them, past the side you're on.)
    const At is = cuffing::into(g.place, onMap(self));
    const bool behind = is.y < 0.35f;
    const At by = cuffing::onto(g.place, {is.x < 0.f ? -1.2f : 1.2f, 0.8f, 0.f});
    game::moveTo(self, behind ? game::vec(by.x, by.y, mine.z) : goal, 1.f);
    g.nextStep = now + (behind ? 0.5 : 1.4);
  }
  const bool clips = wantAll(g.breath);
  const bool set = left <= 0.4f || (close > 5.0 && left < 0.9f) || (close > 8.0 && left < 1.6f);
  if (facing && set && close > 0.4 && clips && (!radio::asking() || close > 9.0))
  {
    // (Exactly this way from here on: the clip begins from it.)
    g.place.yaw = game::heading(g.who);
    if (left > 0.4f)
      core::log("sobriety %s: you stand %.1f m from your place", game::ref(g.who).c_str(), left);
    return to(g.then, now);
  }
  if (g.closeAt == 0 && g.there && now - g.thereAt > 4.0 && !g.called)
  {
    g.called = true;
    if (g.swab)
      core::notify("Walk up to %s to take the sample.", persona::name(g.who).c_str());
    else
      core::notify("Walk up to %s to go on with the test.", persona::name(g.who).c_str());
  }
  if (g.breath && !clips && in > 12.0)
    return without(false, now);
  if (in > 60.0 || (g.breath && in > 12.0) || (!clips && in > 15.0))
    clips ? finish("You didn't walk up to them.") : unplayed("the clips didn't load");
}

// You hold the pen up and move it; they follow it.
void eyes(double now, float dt)
{
  if (!g.begun)
  {
    g.begun = true;
    say("Look at the pen. Follow it with your eyes only, and keep your head still.");
    takeHold();
    begin(g.you, game::me(), kBreathDict, kOfficerClip, kEyesFrom, kBreathFull, 0.4f, kEyesRate);
  }
  if (!step(g.you, now, dt))
    return unplayed("the clips don't play");
  place(kStand, sweep(g.you.t));
  show(g.you.t >= kPenOut && g.you.t < kPenIn);
  if (g.you.t > 7.f)
    measure();
  if (!g.them.clip.name && g.you.t >= kFollowFrom && g.you.t < kFollowTo)
  {
    playThem(kBreathDict, g.you.t, kBreathFull, 0.5f, kEyesRate);
  }
  else if (g.them.clip.name && g.you.t >= kFollowTo)
    letThemStand();
  if (g.you.t >= kEyesTo && heard(now))
    come(g.line ? Stage::Tell : Stage::Show, now);
}

void tell(double now, float dt)
{
  if (!g.begun)
  {
    g.begun = true;
    say("Take nine steps in a straight line, heel to toe. Then turn around, and nine steps back.");
    takeHold();
    begin(g.you, game::me(), kWalkDict, kOfficerClip, kTellFrom, kWalkFull, 0.4f);
  }
  if (g.you.clip.name)
  {
    if (!step(g.you, now, dt))
      return unplayed("the clips don't play");
    place(kStepBack);
    if (g.you.t >= kTellTo)
      letYouGo(); // (you're free: watch them)
  }
  if (!g.you.clip.name && heard(now))
  {
    static const char* const kDrunk[] = {"Nine steps. Sure. Easy.", "I can't even do this sober!", "Heel to... what was it?", "Okay, okay. Watch this."};
    static const char* const kSober[] = {"Okay.", "Heel to toe. Got it.", "Alright, here goes."};
    drunk() ? theySay(kDrunk) : theySay(kSober);
    to(Stage::Walk, now);
  }
}

void walk(double now, float dt)
{
  if (!g.begun)
  {
    g.begun = true;
    g.place = onMap(g.who);
    playThem(kWalkDict, kWalkFrom, kWalkFull, 0.4f);
  }
  if (!step(g.them, now, dt))
    return unplayed("the clips don't play");
  const float lost = losesLineAt(g.clues, g.seed);
  if (lost > 0.f && g.them.t >= lost)
  {
    static const char* const kLines[] = {"Whoa. The ground moved.", "Hold on, hold on. I've got this.", "That line isn't straight.",
                                         "Was that nine? I think that was nine."};
    core::log("sobriety %s: off the line at %.1f s", game::ref(g.who).c_str(), g.them.t);
    theySay(kLines);
    letThemStand();
    return to(Stage::Lost, now);
  }
  if (g.them.t >= kWalkTo)
  {
    const At is = cuffing::into(g.place, onMap(g.who));
    core::log("sobriety %s: walked it, %.1f m from where they began", game::ref(g.who).c_str(), std::hypot(is.x, is.y));
    letThemStand();
    come(Stage::Show, now);
  }
}

// Off the line: on their own two feet (the game has them stagger), to one side of its end, then back past the start.
void wander(double now, bool back)
{
  const float side = (g.seed & 1) ? 0.5f : -0.35f;
  const At at = cuffing::onto(g.place, back ? At{-0.1f, 0.35f, 0.f} : At{kLineEnd.x, kLineEnd.y + side, 0.f});
  const Vector3 goal = game::vec(at.x, at.y, game::pos(g.who).z);
  const double in = now - g.stageAt;
  if (now >= g.nextWalk || !g.begun)
  {
    g.begun = true;
    game::moveTo(g.who, goal, 1.f);
    g.nextWalk = now + 3.0;
  }
  if (g.restUntil == 0 && game::dist2d(game::pos(g.who), goal) > 0.6f && in < 8.0)
    return;
  // They stand there for a moment, swaying, before they turn round.
  if (g.restUntil == 0)
  {
    g.restUntil = now + (back ? 0.3 : 1.3);
    game::standStill(g.who, -1);
  }
  g.nextWalk = now + 3.0;
  if (now < g.restUntil)
    return;
  g.nextWalk = g.restUntil = 0;
  if (!back)
    return to(Stage::Back, now);
  come(Stage::Show, now);
}

void showLeg(double now, float dt)
{
  if (!g.begun)
  {
    g.begun = true;
    say("Now stand on one leg, like this, and count out loud until I tell you to stop.");
    takeHold();
    begin(g.you, game::me(), kLegDict, kOfficerClip, kShowFrom, kLegFull, 0.4f);
  }
  if (g.you.clip.name)
  {
    if (!step(g.you, now, dt))
      return unplayed("the clips don't play");
    place(kStepAside);
    if (g.you.t >= kShowTo)
      letYouGo();
  }
  if (!g.you.clip.name && heard(now))
    to(Stage::Leg, now);
}

void leg(double now, float dt, bool again)
{
  if (!g.begun)
  {
    g.begun = true;
    playThem(kLegDict, again ? kLegAgain : kLegFrom, kLegFull, 0.4f);
  }
  if (!step(g.them, now, dt))
    return unplayed("the clips don't play");
  const float down = footDownAt(g.clues, g.seed);
  if (!again && !g.told && g.them.t >= kLegUp)
  {
    g.told = true;
    if (down > 0.f)
      radio::pedSay(g.who, "One thousand one... one thousand... uh... two...", true);
    else
      radio::pedSay(g.who, "One thousand one, one thousand two, one thousand three, one thousand four...", true);
  }
  const float until = down <= 0.f ? kLegTo : again ? kLegUp + 0.9f : down;
  if (g.them.t < until)
    return;
  letThemStand();
  if (down <= 0.f || again)
    return to(Stage::Close, now);
  static const char* const kLines[] = {"Whoa! That one doesn't count.", "Wait, let me try the other leg.", "These shoes, man. It's the shoes."};
  core::log("sobriety %s: the foot came down at %.1f s", game::ref(g.who).c_str(), g.them.t);
  theySay(kLines);
  to(Stage::Down, now);
}

constexpr const char* kBlowInto = "Take a deep breath and blow into this until I tell you to stop.";
constexpr float kPuffFrom = 4.1f, kPuffLate = 5.3f; // of the clip, s: it's at their mouth from 5 to 11

// The clips can't be had: you hold it out to them all the same.
void without(bool loaded, double now)
{
  core::log("sobriety %s: the clips %s: without them", game::ref(g.who).c_str(), loaded ? "don't play" : "didn't load");
  tidy();
  const bool told = g.told, spoken = g.spoken;
  g.plain = true;
  to(Stage::Hold, now);
  g.told = told, g.spoken = spoken;
}

constexpr const char* kOpenUp = "Open your mouth for me. I'm taking a DNA sample.";
void holding(double now)
{
  const double in = now - g.stageAt;
  if (g.swab)
  {
    say(kOpenUp);
    if (in > 3.0)
      finish("");
    return;
  }
  say(kBlowInto);
  pbt::show();
  if ((g.spoken && in > 1.4) || in > 6.0)
    pbt::blow(9.f);
  if (pbt::read() || in > 20.0)
    finish("");
}

void breathing(double now, float dt)
{
  if (!g.begun)
  {
    g.begun = true;
    say(kBlowInto);
    takeHold();
    begin(g.you, game::me(), kBreathDict, kOfficerClip, kBreathFrom, kBreathFull, 0.4f);
  }
  if (!step(g.you, now, dt))
    return without(true, now);
  place(kStand);
  show(g.you.t >= kDeviceOut && g.you.t < kDeviceIn);
  // Close up on your screen as it comes out. They blow while it's at their mouth, once you've told them to.
  if (g.you.t >= kDeviceOut)
    pbt::show();
  if (g.you.t >= kPuffFrom && (g.spoken || g.you.t >= kPuffLate))
    pbt::blow(kBreathRead + 1.2f - g.you.t); // (time for a second try; you put it away after 16.6)
  if (g.you.t > 8.f)
    measure();
  if (!g.them.clip.name && g.you.t >= kBlowFrom && g.you.t < kBlowTo)
  {
    playThem(kBreathDict, g.you.t, kBreathFull, 0.5f);
  }
  else if (g.them.clip.name && g.you.t >= kBlowTo)
    letThemStand();
  // It's read: that's the result. You put it away meanwhile.
  if (g.you.t >= kBreathRead && (pbt::read() || g.you.t >= kBreathRead + 1.5f) && g.result == State::Busy)
  {
    g.result = State::Done;
    core::log("sobriety %s: the breathalyzer is read", game::ref(g.who).c_str());
  }
  if (g.you.t >= kBreathTo)
    finish("");
}

// The swab: your hand goes up to their mouth as it does with the tester, stays there for a moment, and that's it.
constexpr float kSwabRate = 1.25f, kSwabTo = 8.6f;
void swabbing(double now, float dt)
{
  if (!g.begun)
  {
    if (game::armed(game::me())) // (it stays where it is: that's yours to put away)
      return finish("You had a weapon in your hand.");
    g.begun = true;
    say(kOpenUp);
    takeHold();
    begin(g.you, game::me(), kBreathDict, kOfficerClip, kBreathFrom, kBreathFull, 0.4f, kSwabRate);
  }
  if (!step(g.you, now, dt))
    return without(true, now);
  place(kStand);
  show(g.you.t >= kDeviceOut && g.you.t < kSwabTo);
  if (g.you.t > 7.f)
    measure();
  if (g.you.t >= kSwabTo)
    finish("");
}

// The tester, for the one who's going to blow. Some don't blow hard enough the first time: the ones who'd rather not most of
// all, and the drunk ones more than the sober.
void ready()
{
  const uint64_t roll = core::mix64(g.seed ^ uint64_t(int64_t(core::now() * 10.0)));
  const int odds = persona::of(g.who).attitude == 1 ? 50 : drunk() ? 25 : 8;
  pbt::begin(g.bac, roll, int((roll >> 8) % 100) < odds);
}

// Held out to them, without the clips.
bool openPlain(const Ped& who, bool swab = false)
{
  load();
  const Ped self = game::me();
  if (g.on || !game::exists(who) || game::dead(who) || game::inVehicle(self) || game::ragdoll(who) || game::knockedOut(who) || game::distTo(who) > 5.f)
    return false;
  ++g_gen;
  g = Test();
  g.who = who;
  g.breath = g.plain = g.on = true;
  g.bac = persona::of(who).bac;
  g.seed = core::mix64(who.a ^ core::mix64(who.b));
  g.since = g.stageAt = g.awayAt = core::now();
  g.result = State::Busy;
  g.stage = Stage::Hold;
  g.swab = swab;
  if (!swab)
    ready();
  core::log("sobriety %s: %s, held out to them", game::ref(who).c_str(), swab ? "a swab" : "the breathalyzer");
  return true;
}

bool open(const Ped& who, const Vehicle& car, bool breath, bool swab = false)
{
  load();
  const Ped self = game::me();
  const char* why = "";
  if (!g_enabled)
    why = logOnly("switched off");
  else if (!anim::available() || !game::has(kAttach))
    why = logOnly("a game function is missing");
  else if (g.on)
    why = logOnly("you're at it already");
  else if (game::inVehicle(who) || game::inVehicle(self))
    why = logOnly("in a vehicle");
  else if (game::cuffed(who) && !swab)
    why = logOnly("they're cuffed");
  else if (arrestscene::busy(self) || arrestscene::busy(who))
    why = logOnly("your hands are on someone");
  else if (game::ragdoll(who) || game::knockedOut(who))
    why = logOnly("they're on the ground");
  else if (std::fabs(game::pos(self).z - game::pos(who).z) > 0.7f)
    why = logOnly("one stands higher than the other");
  if (!*why)
  {
    ++g_gen;
    g = Test();
    g.who = who;
    g.car = car;
    g.breath = breath;
    g.swab = swab;
    g.bac = persona::of(who).bac;
    g.seed = core::mix64(who.a ^ core::mix64(who.b));
    g.since = g.stageAt = g.awayAt = core::now();
    if (breath)
    {
      Box theirs;
      bool has = false;
      g.place = onMap(who);
      g.place.yaw = headingTo(game::pos(who), game::pos(self));
      if (!clear(g.place, {-0.3f, 0.2f, 0.2f, 1.2f}, carsAround(car, &theirs, &has)))
        why = logOnly("a car is in the way");
    }
    else if (!choose(true))
      why = logOnly("there's no room");
  }
  if (*why)
  {
    core::log("sobriety %s: %s not played: %s", game::ref(who).c_str(), swab ? "the swab is" : breath ? "the breathalyzer is" : "the test is", why);
    return false;
  }
  g.clues = sobrietyrules::clues(g.bac, persona::of(who).attitude == 1, g.seed, breath || g.line);
  g.on = true;
  g.result = State::Busy;
  g.stage = Stage::Come;
  g.then = swab ? Stage::Swab : breath ? Stage::Breath : Stage::Eyes;
  wantAll(breath);
  makeThing();
  if (breath && !swab)
    ready();
  return true;
}
} // namespace

bool start(const Ped& who, const Vehicle& car)
{
  if (!open(who, car, false))
    return false;
  core::log("sobriety %s: the test begins: BAC %.3f, clues to come: eyes %d, walk %d, one leg %d", game::ref(who).c_str(), g.bac, g.clues.eyes,
            g.clues.walk, g.clues.leg);
  return true;
}

bool breath(const Ped& who)
{
  return open(who, Vehicle{}, true);
}

bool holdOut(const Ped& who)
{
  return openPlain(who);
}

bool swab(const Ped& who)
{
  return open(who, Vehicle{}, true, true) || openPlain(who, true);
}

Clues clues(const Ped& who)
{
  if (who == g.who && (g.on || g.result != State::None))
    return g.clues;
  const persona::Record r = persona::of(who);
  return sobrietyrules::clues(r.bac, r.attitude == 1, core::mix64(who.a ^ core::mix64(who.b)), true);
}

bool refuses(const Ped& who)
{
  const persona::Record r = persona::of(who);
  return sobrietyrules::refuses(r.attitude, r.bac, core::mix64(who.a ^ core::mix64(who.b)));
}

State state(const Ped& who)
{
  return who == g.who ? g.result : State::None;
}

std::string why(const Ped& who)
{
  return who == g.who ? g.why : std::string();
}

bool busy(const Ped& who)
{
  if (!g.on)
    return false;
  if (who == g.who)
    return true;
  return who == game::me() && (g.held || (g.stage == Stage::Come && g.nextStep > 0));
}

std::string hudLine()
{
  if (!g.on)
    return {};
  if (g.swab)
    return "Taking a DNA sample";
  if (g.breath)
    return "Breathalyzer";
  switch (g.stage == Stage::Come ? g.then : g.stage)
  {
  case Stage::Eyes: return "Field sobriety test: the eyes";
  case Stage::Tell:
  case Stage::Walk:
  case Stage::Lost:
  case Stage::Back: return "Field sobriety test: walk and turn";
  default: return "Field sobriety test: one-leg stand";
  }
}

void cancel(const Ped& who, const std::string& why)
{
  if (g.on && who == g.who)
    finish(why.empty() ? std::string("You stopped it.") : why);
}

void sway(const Ped& who, bool on)
{
  load();
  if (!game::has(kDrunk) || !game::exists(who))
    return;
  const auto it = std::find(g_swaying.begin(), g_swaying.end(), who);
  if ((it != g_swaying.end()) == on)
    return;
  const float level = sobrietyrules::sway(persona::of(who).bac);
  if (on && (level <= 0.f || !g_swayOn))
    return;
  PED::_SET_PED_DRUNKNESS(who, on ? TRUE : FALSE, on ? level : 0.f);
  if (on)
    g_swaying.push_back(who);
  else
    g_swaying.erase(it);
  core::log("sobriety %s: %s", game::ref(who).c_str(), on ? core::fmt("unsteady on their feet (%.2f)", level).c_str() : "steady again");
}

void tick(double now)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  pbt::tick(now);
  g_swaying.erase(std::remove_if(g_swaying.begin(), g_swaying.end(), [](const Ped& p) { return !game::exists(p); }), g_swaying.end());
  if (now >= g_nextSway)
  {
    g_nextSway = now + 0.5;
    const std::vector<Ped> all = g_swaying;
    for (const Ped& p : all) // (they run, or they're led away in cuffs: as anyone else then)
      if (pursuit::involves(p) || game::cuffed(p) || game::inVehicle(p) || game::dead(p))
        sway(p, false);
  }
  if (!g.on)
  {
    if (g.result != State::None && now - g.over > 5.0)
    {
      g.result = State::None;
      for (uint32_t d : g_dicts)
        anim::drop(d);
      g_dicts.clear();
    }
    return;
  }
  if (const std::string bad = trouble(now); !bad.empty())
  {
    pbt::away();
    return finish(g.result == State::Done ? std::string() : bad); // (the breathalyzer was read already)
  }
  switch (g.stage)
  {
  case Stage::Come: return coming(now);
  case Stage::Eyes: return eyes(now, dt);
  case Stage::Tell: return tell(now, dt);
  case Stage::Walk: return walk(now, dt);
  case Stage::Lost: return wander(now, false);
  case Stage::Back: return wander(now, true);
  case Stage::Show: return showLeg(now, dt);
  case Stage::Leg: return leg(now, dt, false);
  case Stage::Down:
    if (now - g.stageAt > 2.2)
      to(Stage::Again, now);
    return;
  case Stage::Again: return leg(now, dt, true);
  case Stage::Close:
    say("Okay, that's all. Stay right there for me.");
    if (now - g.stageAt > 0.8 && heard(now))
      finish("");
    return;
  case Stage::Breath: return breathing(now, dt);
  case Stage::Swab: return swabbing(now, dt);
  case Stage::Hold: return holding(now);
  case Stage::Over: return;
  }
}

void clear()
{
  if (g.on)
    finish("Cleared away.");
  pbt::clear();
  g = Test();
  while (!g_swaying.empty())
  {
    const Ped p = g_swaying.back();
    if (game::exists(p) && game::has(kDrunk))
      PED::_SET_PED_DRUNKNESS(p, FALSE, 0.f);
    g_swaying.pop_back();
  }
  for (uint32_t d : g_dicts)
    anim::drop(d);
  g_dicts.clear();
}

void reload()
{
  g_loaded = false;
}
} // namespace sobriety
