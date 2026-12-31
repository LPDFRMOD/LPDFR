// Duty holster: while you are on duty, drawing and holstering a pistol or revolver uses the game's own
// right-hip police holster animations instead of the civilian draw from the waistband.
//
// How it works: when you press the holster/draw control with your sidearm in the right holster (or in
// your hand), the game's own action is blocked for that frame and the police clip plays on the upper body
// (you can keep walking or running). Part-way through the clip the weapon is moved: into your hand on a
// draw, back to the holster on a holster. Anything unusual (a ragdoll, a vehicle, another weapon, a
// missing clip) leaves the game's own behaviour in place.
//
// Idea from CopHolster by DutchxArms (a VISE script): https://github.com/dutchxarms/GTA6-Copholster
// This is an independent implementation for LPDFR. lpdfr.ini: duty_holster = 0 turns it off.
//
// And the weapon can be seen in the holster (keep, below): after a ride in a car and after some animations the game leaves it
// there unseen, until you've drawn it once. It's shown again by the rules in holsterrules.h, and never by drawing it: only
// you put it in your hand. lpdfr.ini: holster_keep = 0 turns that off; holster_ways = 0 is written by LPDFR once asking the
// game has done nothing twice in a row: from then on, the next time you play too, it goes straight to one like it hung there.
//
// Where the game hangs it: at place 3 most of the time, at 2 (the back of the belt) when you already had pistol and taser as the
// shift began. While the pistol at 3 can be seen it's in the holster on your hip; once it can't, the game keeps it at the back of
// the belt too (the user's pictures of Dec 29 and 30). So one like it never goes where the unseen one is: always in the holster,
// on the bone the game itself hangs a holstered gun from. And a pistol the game shows on your back is hidden. It's put together
// from the gun's parts (gunparts.h): the game's model of the whole gun is a gray block.

#include "arrestscene.h"
#include "codefour.h"
#include "escort.h"
#include "fleet.h"
#include "gunparts.h"
#include "holsterrules.h"
#include "police.h"
#include "radio.h"
#include "repair.h"
#include "shiftscreen.h"
#include "sobriety.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace holster
{
namespace
{
// Natives (names from the ViceHook SDK).
constexpr uint64_t kPlayScriptedAnim = 0xB818030E885E113Aull; // PLAY_ENTITY_SCRIPTED_ANIM
constexpr uint64_t kIsPlayingAnim = 0x593B6EB7211B62A3ull;    // IS_ENTITY_PLAYING_ANIM
constexpr uint64_t kStopAnim = 0x2BF15FF56800C95Eull;         // STOP_ANIM_TASK
constexpr uint64_t kAnimTime = 0x61D7758C9D8ADFC7ull;         // GET_ENTITY_ANIM_CURRENT_TIME
constexpr uint64_t kRequestDict = 0xCDE06B4B579D5D52ull;      // REQUEST_ANIM_DICT
constexpr uint64_t kDictLoaded = 0xFF64BF35D8009017ull;       // HAS_ANIM_DICT_LOADED
constexpr uint64_t kHeldWeapon = 0xA8FED2547BDA3A0Full;       // _GET_PED_CURRENT_HELD_WEAPON
constexpr uint64_t kWeaponAt = 0x465FE2ABC5781BB4ull;         // GET_CURRENT_PED_WEAPON (by attach point)
constexpr uint64_t kSetWeapon = 0xAB6883F352096D4Dull;        // SET_CURRENT_PED_WEAPON
constexpr uint64_t kHideWeapons = 0x21C39C1303337791ull;      // _HIDE_PED_WEAPONS
constexpr uint64_t kIsPistol = 0xCE1125492239B0A1ull;         // IS_WEAPON_PISTOL
constexpr uint64_t kIsRevolver = 0xA57DCD443DED0E2Full;       // IS_WEAPON_REVOLVER
constexpr uint64_t kJustPressed = 0xE224B6D0A7FBE8EFull;      // IS_CONTROL_JUST_PRESSED
constexpr uint64_t kDisableControl = 0xF863094301664992ull;   // DISABLE_CONTROL_ACTION
constexpr uint64_t kRagdoll = 0xA7E3A4AAB81B1688ull;          // IS_PED_RAGDOLL
constexpr uint64_t kClearSecondary = 0x06DF28F8E8931309ull;   // CLEAR_PED_SECONDARY_TASK

constexpr uint32_t kUnarmed = 0xA2719263u;
constexpr uint32_t kHolsterControl = 0xB238FE0Bu; // the holster / draw action
// The game's right-belt police sidearm clips: one dictionary each for the draw and the holster, the same
// "on the spot" clip name in both, and the upper-body bone filter.
constexpr uint32_t kDrawDict = 0xA354E861u, kHolsterDict = 0x845B5F0Fu, kClip = 0x2FC5A238u;
constexpr uint32_t kUpperBody = 0xA2D3A818u;
constexpr uint32_t kAnimFlags = 16 | 32; // upper body only, as a secondary task (keeps you moving)

enum class Kind
{
  Draw,
  Holster
};

struct Move
{
  Kind kind;
  uint32_t weapon = 0, dict = 0;
  double started = 0;
  bool moved = false, seen = false;
};

bool g_enabled = true, g_keep = true, g_loaded = false;
bool g_byParts = true; // one like it is put together from the gun's parts; lpdfr.ini: holster_parts = 0 hangs the plain block
bool g_deaf = false; // asking the game to show it does nothing here: learned, and kept in lpdfr.ini (holster_ways = 0)
bool g_ready[2] = {}, g_missing = false;
double g_requestUntil = 0;
std::optional<Move> g_move;

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

bool available()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {kPlayScriptedAnim, kIsPlayingAnim, kStopAnim, kRequestDict, kDictLoaded, kHeldWeapon,
                       kWeaponAt, kSetWeapon, kHideWeapons, kIsPistol, kJustPressed, kDisableControl})
      if (!game::has(h))
        ok = 0;
    if (!ok)
      core::log("holster: a game function is missing; the duty holster is off");
  }
  return ok == 1;
}

uint32_t weaponAt(const Ped& p, int point)
{
  alignas(16) uint64_t buf[4] = {};
  if (!yes(vh::invoke<uint64_t>(kWeaponAt, p, reinterpret_cast<Any>(buf), int32_t(point), FALSE)))
    return 0;
  return uint32_t(buf[0]);
}

bool sidearm(uint32_t w)
{
  if (w == 0 || w == kUnarmed)
    return false;
  if (yes(vh::invoke<uint64_t>(kIsPistol, w)))
    return true;
  return game::has(kIsRevolver) && yes(vh::invoke<uint64_t>(kIsRevolver, w));
}

// Keep both dictionaries in memory while on duty.
bool streamed(double now)
{
  if (g_missing)
    return false;
  const uint32_t dicts[2] = {kDrawDict, kHolsterDict};
  bool all = true;
  for (int i = 0; i < 2; ++i)
  {
    if (g_ready[i] && yes(vh::invoke<uint64_t>(kDictLoaded, dicts[i])))
      continue;
    if (g_requestUntil == 0)
      g_requestUntil = now + 15.0;
    vh::invoke<void>(kRequestDict, dicts[i]);
    g_ready[i] = yes(vh::invoke<uint64_t>(kDictLoaded, dicts[i]));
    all = all && g_ready[i];
  }
  if (all)
  {
    g_requestUntil = 0;
    return true;
  }
  if (g_requestUntil > 0 && now > g_requestUntil)
  {
    g_missing = true;
    core::log("holster: the police holster animations would not load; the game's own draw is used");
  }
  return false;
}

bool playing(const Ped& p, const Move& m)
{
  return yes(vh::invoke<uint64_t>(kIsPlayingAnim, p, int32_t(m.dict), int32_t(kClip), int32_t(3)));
}

void stopClip(const Ped& p, const Move& m)
{
  if (playing(p, m))
    vh::invoke<void>(kStopAnim, p, int32_t(m.dict), int32_t(kClip), -4.0f);
}

void dropCopy();

// The weapon changes place part-way through the clip, when the hand reaches the holster.
void moveWeapon(const Ped& p, Move& m)
{
  if (m.moved)
    return;
  m.moved = true;
  if (m.kind == Kind::Draw)
  {
    dropCopy(); // (what stood in for it in the holster: not for one frame with the gun in your hand)
    vh::invoke<void>(kSetWeapon, p, m.weapon, TRUE, int32_t(0), FALSE, FALSE, int32_t(0));
  }
  else
    vh::invoke<void>(kHideWeapons, p, int32_t(0), TRUE);
}

void start(const Ped& p, Kind kind, uint32_t weapon, double now)
{
  Move m;
  m.kind = kind;
  m.weapon = weapon;
  m.dict = kind == Kind::Draw ? kDrawDict : kHolsterDict;
  m.started = now;

  // Block the game's own draw or holster for this press.
  vh::invoke<void>(kDisableControl, int32_t(0), kHolsterControl, TRUE);
  if (kind == Kind::Holster && game::has(kClearSecondary))
    vh::invoke<void>(kClearSecondary, p);

  // PLAY_ENTITY_SCRIPTED_ANIM takes one parameter block (0x90 bytes in build 1.0.2.1).
  alignas(16) uint8_t params[0x90] = {};
  auto put32 = [&](int at, uint32_t v) { std::memcpy(params + at, &v, 4); };
  auto putF = [&](int at, float v) { std::memcpy(params + at, &v, 4); };
  const bool draw = kind == Kind::Draw;
  put32(0x08, m.dict);
  put32(0x0C, kClip);
  putF(0x10, draw ? 0.0f : 0.33f);  // start phase (the holster clip opens with a long reach)
  putF(0x14, 1.25f);                // playback rate
  putF(0x18, 1.0f);                 // weight
  put32(0x1C, kUpperBody);          // bone filter
  putF(0x20, draw ? 0.08f : 0.01f); // blend in (seconds)
  putF(0x24, 0.15f);                // blend out (seconds)
  put32(0x28, draw ? 720 : 850);    // duration (ms): trims the two-handed end of the clip
  put32(0x38, kAnimFlags);
  put32(0x40, 1);
  putF(0x50, -1.0f);
  vh::invoke<void>(kPlayScriptedAnim, p, reinterpret_cast<Any>(params));
  g_move = m;
}

void finish(const Ped& p, bool commit)
{
  if (!g_move)
    return;
  Move m = *g_move;
  g_move.reset();
  if (commit)
    moveWeapon(p, m);
  stopClip(p, m);
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = std::atoi(ini.get("duty_holster", "1").c_str()) != 0;
  g_keep = std::atoi(ini.get("holster_keep", "1").c_str()) != 0;
  g_deaf = std::atoi(ini.get("holster_ways", "1").c_str()) == 0;
  g_byParts = std::atoi(ini.get("holster_parts", "1").c_str()) != 0;
  g_loaded = true;
}

// ---- The weapon can be seen on your belt ----
constexpr uint64_t kObjectAt = 0x650F4A03C4C6F56Cull;   // GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, point)
constexpr uint64_t kSeeable = 0x805BFB3500369134ull;    // IS_ENTITY_VISIBLE
constexpr uint64_t kMakeSeen = 0x37B27ED0E86B4B03ull;   // SET_ENTITY_VISIBLE
constexpr uint64_t kShowAt = 0xA3F368F3981DE533ull;     // _SET_PED_WEAPON_ATTACH_POINT_VISIBILITY(ped, point, on)
constexpr uint64_t kShowUsed = 0x0212658FF8DA5B33ull;   // SET_PED_CURRENT_WEAPON_VISIBLE(ped, on, put away, ?)
constexpr uint64_t kSceneHides = 0x68F53F867A8BBED0ull; // HIDE_PED_WEAPON_FOR_SCRIPTED_CUTSCENE(ped, on)
constexpr uint64_t kPressed = 0x6A8DA5B50C5DE432ull;    // IS_CONTROL_PRESSED
constexpr uint32_t kDutyPistol = 0x5875B5DCu;           // the K17
constexpr uint32_t kTasers[] = {0xF591E1D5u, 0x5BCC9B46u};
constexpr int kPoints = 14;     // places on the body; 0 and 1 are the hands
constexpr int kHips[] = {3, 2}; // the two places for a sidearm (see the top)
constexpr int kHolster = kHips[0];
constexpr double kEvery = 0.1;
const char* const kLogWay[holsterrules::kWays] = {"its place off and on", "the weapon in use shown", "no scripted scene hides it",
                                                  "the gun itself, every frame"};


uint32_t g_gun = 0;     // which one it is
int g_point = kHips[0]; // where the game hangs it, or did last
holsterrules::Keeper g_keeper;
double g_nextKeep = 0;
bool g_placeOn = false; // its place was switched off last frame: on again now
bool g_hold = false;    // the gun itself is made seen every frame
const char* g_after = "nothing LPDFR did";
double g_afterAt = -100;
int g_keepLines = 0, g_beltLines = 0; // (so many a shift)
int g_placeOff = 0;        // a place that's kept hidden: the pistol was on your back there (0: none)
double g_backSince = -1;   // since when it's been seen there
bool g_said = false;       // where the game itself shows it: in the log once a shift
double g_offAt = 0;        // when the place was hidden last
int g_offAgain = 0;        // how often in a row that was undone
bool g_backStays = false;  // hiding it does nothing: it's left there

// One like it, in the holster. Gone the moment you draw, get in a car or the game shows its own: never two guns there.
struct Copy
{
  int id = 0;
  bool wanted = false;
  Entity thing, over; // the copy, and the pistol it stands in for
  std::vector<Entity> parts; // the rest of the copy, when it's put together from its parts (thing is the frame then)
  double at = 0;
  bool looked = false;
};
Copy g_copy;

template <typename... A> void keepLog(const char* f, A... a)
{
  if (++g_keepLines <= 120)
    core::log(f, a...);
}

bool taser(uint32_t w)
{
  return w == kTasers[0] || w == kTasers[1];
}

bool atButtons()
{
  static const uint32_t kThese[] = {kHolsterControl, core::joaat("INPUT_AIM"), core::joaat("INPUT_ATTACK"),
                                    core::joaat("INPUT_OPEN_WHEEL_MENU")};
  if (game::has(kPressed))
    for (uint32_t c : kThese)
      if (yes(vh::invoke<uint64_t>(kPressed, int32_t(0), c)))
        return true;
  return false;
}

// The animation you're in the middle of, for the log (nullptr: none).
const char* animation(const Ped& p)
{
  if (arrestscene::busy(p))
    return "an arrest, a search or a tackle";
  if (escort::busy(p))
    return "taking someone by the arm";
  if (codefour::busy(p))
    return "the four-finger sign";
  if (sobriety::busy(p))
    return "a sobriety test";
  if (scene::fistfight())
    return "a fist fight";
  if (radio::youTalking())
    return "talking on the radio";
  return nullptr;
}

// (For the log only.)
const char* const kLogBelt[] = {"", " (unseen)", " (no thing)"};

// What hangs on you and where, for the log: a line each time it changes.
void logBelt(const Ped& p)
{
  if (!game::has(kObjectAt) || !game::has(kSeeable))
    return;
  static std::string last;
  if (g_beltLines >= 60)
    return;
  std::string now;
  for (int point = 0; point < kPoints; ++point)
  {
    const uint32_t w = weaponAt(p, point);
    if (w == 0 || w == kUnarmed)
      continue;
    const Entity thing = vh::invoke<Entity>(kObjectAt, p, int32_t(point));
    now += core::fmt(" %d %08X%s", point, w,
                     kLogBelt[!game::exists(thing) ? 2 : yes(vh::invoke<uint64_t>(kSeeable, thing)) ? 0 : 1]);
  }
  if (now == last)
    return;
  last = now;
  ++g_beltLines;
  core::log("holster: on you (0 and 1 are the hands):%s", now.empty() ? " nothing" : now.c_str());
}

// Where W hangs on you (-1: nowhere).
int hangsAt(const Ped& p, uint32_t w)
{
  for (int point = 2; point < kPoints; ++point)
    if (weaponAt(p, point) == w)
      return point;
  return -1;
}

// The gun on your belt, wherever the game has hung it; never the taser (0: none).
uint32_t beltGun(const Ped& p)
{
  if (g_gun != 0 && hangsAt(p, g_gun) >= 0)
    return g_gun;
  for (int point : kHips)
    if (const uint32_t w = weaponAt(p, point); !taser(w) && sidearm(w))
      return w;
  return 0;
}

Entity thingAt(const Ped& p, int point)
{
  return game::has(kObjectAt) ? vh::invoke<Entity>(kObjectAt, p, int32_t(point)) : Entity{};
}

bool canBeSeen(const Entity& e)
{
  return yes(vh::invoke<uint64_t>(kSeeable, e));
}

// Where a thing is on you: x to your right, y in front of you, z up (metres).
Vector3 onYou(const Ped& p, const Entity& e)
{
  const Vector3 me = game::pos(p), it = game::pos(e);
  const float h = game::heading(p) * 0.01745329f, dx = it.x - me.x, dy = it.y - me.y;
  return game::vec(dx * std::cos(h) + dy * std::sin(h), dy * std::cos(h) - dx * std::sin(h), it.z - me.z);
}

// The bones the game hangs a sidearm from: one in the holster, one at the back of the belt. It hangs just as the bone is, no
// further off and not turned (measured in the game, Dec 30).
constexpr uint64_t kBoneIndex = 0x3893EDB145357016ull; // GET_ENTITY_BONE_INDEX_BY_NAME
constexpr uint64_t kBoneAt = 0xCB97E35A7D305AF1ull;    // GET_WORLD_POSITION_OF_ENTITY_BONE
constexpr const char* kHolsterBone = "HH_R_WaistSide";
constexpr const char* kBackBone = "HH_R_WaistRear";

int boneOf(const Ped& p, const char* name)
{
  return game::has(kBoneIndex) ? vh::invoke<int>(kBoneIndex, p, core::joaat(name)) : -1;
}

// How far a thing is from one of them (99: no such bone).
float fromBone(const Ped& p, const Entity& e, const char* name)
{
  const int bone = game::has(kBoneAt) ? boneOf(p, name) : -1;
  return bone > 0 ? game::dist(game::pos(e), vh::invoke<Vector3>(kBoneAt, p, int32_t(bone))) : 99.f;
}

// Can one like it go in the holster? Only in uniform (your own clothes have none), and not with something else to be seen there.
bool holsterFree(const Ped& p)
{
  if (!uniform::wearing() || !game::has(kBoneAt) || boneOf(p, kHolsterBone) <= 0)
    return false;
  const Entity other = thingAt(p, kHolster);
  return g_point == kHolster || !game::exists(other) || !canBeSeen(other);
}

// The pistol is at the back of the belt and not in the holster. (While you move, things and bones are a frame apart: not then.)
bool onYourBack(const Ped& p, const Entity& gun)
{
  if (g_point != kHolster)
    return true;
  return game::speed(p) < 0.3f && fromBone(p, gun, kBackBone) < 0.08f && fromBone(p, gun, kHolsterBone) > 0.15f;
}

// The place that was hidden is the game's again.
void placeBack(const Ped& p)
{
  if (g_placeOff != 0 && game::exists(p) && game::has(kShowAt))
    vh::invoke<void>(kShowAt, p, int32_t(g_placeOff), TRUE);
  g_placeOff = 0;
  g_backSince = -1;
}

// The game shows the pistol, but on your back: that place is hidden, and one like it goes into the holster instead.
void offYourBack(const Ped& p, const Entity& gun, bool shown, double now)
{
  if (g_backStays || !game::has(kShowAt))
    return;
  const Vector3 v = onYou(p, gun);
  if (g_placeOff == g_point && !shown)
    g_offAgain = 0;
  else if (g_placeOff == g_point && now - g_offAt > 0.3)
  {
    // Seen there all the same. Putting the pistol away may show it again: once more, but not without end.
    if (++g_offAgain > 3)
    {
      core::log("holster: hiding place %d doesn't hide the pistol there: left as the game has it", g_point);
      placeBack(p);
      g_backStays = true;
      return;
    }
    vh::invoke<void>(kShowAt, p, int32_t(g_point), FALSE);
    g_offAt = now;
  }
  if (g_placeOff != 0 || !shown || !holsterFree(p) || !onYourBack(p, gun))
  {
    g_backSince = -1;
    return;
  }
  if (g_backSince < 0)
    g_backSince = now;
  if (now - g_backSince < 0.4)
    return;
  g_placeOff = g_point;
  g_offAt = now;
  g_offAgain = 0;
  vh::invoke<void>(kShowAt, p, int32_t(g_point), FALSE);
  core::log("holster: the game hung the pistol on your back (place %d, %.2f right, %.2f in front, %.2f up): hidden there, one like it goes in the holster",
            g_point, v.x, v.y, v.z);
}

// It starts afresh, but for what's been learned.
void newKeeper()
{
  g_keeper = holsterrules::Keeper{};
  g_keeper.deaf = g_deaf ? holsterrules::kDeaf : 0;
}

void learnDeaf()
{
  g_deaf = true;
  core::log("holster: asking the game does nothing here: straight to one like it from now on");
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("holster_ways", "0");
  ini.save(core::iniPath());
}

const gunparts::Gun* gunOf(uint64_t model)
{
  for (const gunparts::Gun& g : gunparts::kGuns)
    if (game::modelKey(g.name) == model)
      return &g;
  return nullptr;
}

uint64_t partKey(const gunparts::Gun& g, const gunparts::Part& p)
{
  return game::modelKey((std::string(g.name) + "_" + p.name).c_str());
}

void dropCopy()
{
  for (Entity& e : g_copy.parts)
    if (game::exists(e))
      game::removeObject(e);
  if (game::exists(g_copy.thing))
    game::removeObject(g_copy.thing);
  const int id = g_copy.id + 1; // (one still being made is thrown away when it's done)
  g_copy = Copy{};
  g_copy.id = id;
}

void makeCopy(const Ped& p, const Entity& gun)
{
  dropCopy();
  g_copy.wanted = true;
  g_copy.over = gun;
  const int id = g_copy.id;
  const uint64_t key = game::model(gun);
  fleet::inBackground([id, key, p, gun] {
    const auto still = [&] { return g_copy.wanted && g_copy.id == id && game::exists(gun) && !canBeSeen(gun); };
    std::vector<Entity> made; // the frame first, or the whole gun as one plain block
    // (Unseen until all of it hangs there: it's made where the game keeps its own.)
    const auto hang = [&](uint64_t model, float x, float y, float z) {
      Entity e;
      if (!still() || !game::createObject(model, game::pos(gun), &e))
        return false;
      ENTITY::SET_ENTITY_VISIBLE(e, FALSE);
      ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
      ENTITY::ATTACH_ENTITY_TO_ENTITY(e, p, boneOf(p, kHolsterBone), game::vec(x, y, z), game::vec(0, 0, 0), FALSE, FALSE, FALSE, FALSE, 2);
      made.push_back(e);
      return true;
    };
    const auto drop = [&] {
      for (Entity& e : made)
        if (game::exists(e))
          game::removeObject(e);
      made.clear();
    };
    const auto whole = [&] { return !made.empty() && std::all_of(made.begin(), made.end(), [](const Entity& e) { return game::exists(e); }); };
    int parts = 0;
    if (const gunparts::Gun* g = g_byParts ? gunOf(key) : nullptr)
    {
      for (const gunparts::Part& part : g->part)
        if (part.name)
          game::requestModel(partKey(*g, part)); // (all at once: they come in side by side)
      for (int i = 0; i < gunparts::kMost && g->part[i].name && still(); ++i)
      {
        const uint64_t model = partKey(*g, g->part[i]);
        const bool loaded = game::loadModel(model, i < gunparts::kNeeded ? 3000 : 500);
        const bool hangs = loaded && hang(model, g->part[i].x, g->part[i].y, g->part[i].z);
        game::releaseModel(model);
        parts += hangs;
        if (!hangs && i < gunparts::kNeeded)
          break;
      }
      if (still() && parts < gunparts::kNeeded)
      {
        keepLog("holster: %s can't be put together from its parts here (%d made): the plain one", g->name, parts);
        parts = -1;
        drop();
      }
    }
    bool loaded = !made.empty();
    if (!loaded && still())
    {
      loaded = key != 0 && game::loadModel(key, 3000);
      if (loaded)
      {
        // (That works and the parts don't: the plain one from here on, until the next reload.)
        if (hang(key, 0, 0, 0) && parts < 0)
          g_byParts = false;
        game::releaseModel(key);
      }
    }
    const bool ok = !made.empty(), failed = !ok && still();
    if (ok && still())
    {
      game::waitFrame(60);
      if (still() && whole())
        for (const Entity& e : made)
          ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    }
    if (ok && still() && whole())
    {
      g_copy.thing = made.front();
      g_copy.parts.assign(made.begin() + 1, made.end());
      g_copy.at = core::now();
      if (parts > 0) // (its frame has a bone where its slide goes: that says whether gunparts.h is right)
      {
        const float off = fromBone(made[0], made[1], "WAP_Slide");
        keepLog("holster: that one is put together from %d parts, %s", parts,
                off > 90.f ? "nothing to check it by" : off < 0.005f ? "its slide right where the gun has it" : "its slide NOT where the gun has it");
        if (off >= 0.005f && off < 90.f)
          core::log("holster: the slide hangs %.3f m off", off);
      }
      return;
    }
    drop();
    if (!g_copy.wanted || g_copy.id != id)
      return;
    dropCopy();
    if (failed)
    {
      core::log("holster: one like it couldn't be made (model %016llX, loaded %d)", (unsigned long long)key, loaded ? 1 : 0);
      g_keeper.copyFailed(core::now());
    }
    else // the game's own could be seen again, or was gone, before ours was ready
      g_keeper.fresh();
  });
}

// Every frame. IN_BELT: it hangs on you, and you're on your feet.
void mind(const Ped& p, bool inBelt, double now)
{
  if (g_placeOn)
  {
    g_placeOn = false;
    vh::invoke<void>(kShowAt, p, int32_t(g_point), TRUE);
  }
  if (!g_hold && !g_copy.wanted)
    return;
  const Entity thing = inBelt ? thingAt(p, g_point) : Entity{};
  const bool there = game::exists(thing);
  if (g_hold && there)
    vh::invoke<void>(kMakeSeen, thing, TRUE);
  g_hold = g_hold && there;
  if (!g_copy.wanted)
    return;
  if (!there || !(thing == g_copy.over) || canBeSeen(thing) || !holsterFree(p))
  {
    dropCopy();
    g_keeper.fresh(); // (the game may have made its own anew: that one needs covering too)
    return;
  }
  if (g_copy.looked || !g_copy.thing.valid() || now - g_copy.at < 0.4)
    return;
  g_copy.looked = true;
  const float off = game::exists(g_copy.thing) ? fromBone(p, g_copy.thing, kHolsterBone) : 99.f;
  const bool seen = off < 99.f && canBeSeen(g_copy.thing);
  const Vector3 v = onYou(p, g_copy.thing);
  keepLog("holster: one like it is in the holster: %.2f m from its bone, seen %d (%.2f right, %.2f in front, %.2f up); the game's own is %.2f m from "
          "that bone and %.2f m from the one on your back",
          off, seen ? 1 : 0, v.x, v.y, v.z, fromBone(p, thing, kHolsterBone), fromBone(p, thing, kBackBone));
  // (On the move its place and the bone's are a frame apart.)
  if (off < 0.15f + 0.05f * game::speed(p) && seen)
    return;
  dropCopy();
  g_keeper.copyFailed(now);
}

void show(const Ped& p, int way)
{
  g_hold = false;
  if (way == 0 && game::has(kShowAt))
  {
    vh::invoke<void>(kShowAt, p, int32_t(g_point), FALSE);
    g_placeOn = true;
  }
  else if (way == 1 && game::has(kShowUsed))
    vh::invoke<void>(kShowUsed, p, TRUE, FALSE, FALSE);
  else if (way == 2 && game::has(kSceneHides))
    vh::invoke<void>(kSceneHides, p, int32_t(0));
  else if (way == 3 && game::has(kMakeSeen))
    g_hold = true;
}

// HELD is what's in your hands, 0 for nothing.
void keep(const Ped& p, uint32_t held, uint32_t hand, uint32_t hip, bool ok, double now)
{
  if (!g_keep)
  {
    // Switched off with `lpdfr reload` while one like it hung there: that goes too.
    mind(p, false, now);
    placeBack(p);
    g_keeper.fresh();
    return;
  }
  const bool inHand = g_gun != 0 && (held == g_gun || hand == g_gun);
  mind(p, ok && !inHand, now);
  const char* busy = ok ? animation(p) : nullptr;
  if (busy)
    g_after = busy, g_afterAt = now;
  else if (!ok)
    g_after = "a vehicle, the ground or a dark screen", g_afterAt = now;
  if (now < g_nextKeep)
    return;
  g_nextKeep = now + kEvery;
  if (ok)
    logBelt(p);

  // Which gun it is: the last one seen in your hand or on your belt. In uniform the duty pistol, before any was.
  for (uint32_t w : {held, hip})
    if (w != g_gun && !taser(w) && sidearm(w))
    {
      g_gun = w;
      newKeeper();
      g_hold = false;
      dropCopy();
    }
  if (g_gun == 0 && uniform::wearing())
    g_gun = kDutyPistol;
  if (g_gun == 0 || !game::has(kObjectAt) || !game::has(kSeeable))
    return;
  holsterrules::Seen s;
  s.ok = ok;
  Entity thing;
  if (ok)
  {
    s.carried = WEAPON::IS_PED_CARRYING_WEAPON(p, g_gun) != FALSE;
    s.inHand = held == g_gun || hand == g_gun;
    if (const int at = hangsAt(p, g_gun); at >= 0)
    {
      g_point = at; // the game's choice: never moved
      thing = thingAt(p, at);
      s.hangs = game::exists(thing);
      s.shown = s.hangs && canBeSeen(thing);
      if (g_placeOff != 0 && g_placeOff != at)
        placeBack(p);
      if (s.hangs)
        offYourBack(p, thing, s.shown, now);
      s.ask = at == kHolster && g_placeOff == 0;
      if (s.shown && !g_said && game::speed(p) < 0.3f)
      {
        g_said = true;
        keepLog("holster: the game shows it itself at place %d: %.2f m from the holster's bone, %.2f m from the one on your back", at,
                fromBone(p, thing, kHolsterBone), fromBone(p, thing, kBackBone));
      }
      if (!s.shown && !uniform::wearing()) // your own clothes have no holster to see it in
        s.hangs = false;
    }
    if (s.inHand && g_placeOff == kHolster) // put away, it goes in the holster to be seen
      placeBack(p);
  }
  const bool copied = g_keeper.copy;
  const holsterrules::Do what = g_keeper.step(s, now);
  if (copied && !g_keeper.copy)
    dropCopy();
  if (!g_deaf && g_keeper.deaf >= holsterrules::kDeaf)
    learnDeaf();
  if (g_keeper.back)
    keepLog("holster: your sidearm %08X is seen on the belt again (%s), %.1f s after it went", g_gun, kLogWay[g_keeper.best], g_keeper.backAfter);
  if (what == holsterrules::Do::Show)
  {
    keepLog("holster: your sidearm %08X can't be seen on the belt (place %d; last: %s, %.1f s ago): asking the game, way %d (%s)", g_gun, g_point,
            g_after, now - g_afterAt, g_keeper.way + 1, kLogWay[g_keeper.way]);
    show(p, g_keeper.way);
  }
  else if (what == holsterrules::Do::Copy)
  {
    g_hold = false;
    if (holsterFree(p))
    {
      keepLog("holster: your sidearm %08X stays unseen on the belt (place %d): one like it (%016llX) goes in the holster", g_gun, g_point,
              (unsigned long long)game::model(thing));
      makeCopy(p, thing);
    }
    else
    {
      const Vector3 v = onYou(p, thing);
      keepLog("holster: your sidearm %08X is unseen at place %d (%.2f right, %.2f in front, %.2f up), and the holster can't be used: left", g_gun,
              g_point, v.x, v.y, v.z);
      g_keeper.copyFailed(now);
    }
  }
}

void forget()
{
  placeBack(game::me());
  g_backStays = g_said = false;
  g_keepLines = g_beltLines = 0;
  g_gun = 0;
  newKeeper();
  g_hold = false;
  dropCopy();
}

// Your hands were just emptied for an animation: looked at again a moment later.
double g_emptyCheck = 0;
uint32_t g_emptied = 0;

// (Bare hands have a number of their own for some people.)
bool nothing(const Ped& p, uint32_t held)
{
  return held == 0 || held == kUnarmed ||
         (game::has(0x12D191DEF700EF66ull) && held == uint32_t(WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH(p)));
}

void bareHands(const Ped& p)
{
  WEAPON::SET_CURRENT_PED_WEAPON(p, kUnarmed, TRUE, 0, FALSE, FALSE, 0);
}
} // namespace

// The game's own way of putting a weapon away, as holstering does at the end: it goes onto the belt. The way used
// before (bare hands taken "in hand") freed the hand, but the gun could then hang nowhere until you drew it again.
void emptyHands(const Ped& p)
{
  if (!(p == game::me()) || !game::has(kHideWeapons) || !game::has(kHeldWeapon))
    return bareHands(p);
  const uint32_t held = uint32_t(vh::invoke<uint64_t>(kHeldWeapon, p));
  if (!game::armed(p) && nothing(p, held)) // empty already: the one on your belt is left alone
    return;
  g_emptied = held;
  vh::invoke<void>(kHideWeapons, p, int32_t(0), TRUE);
  g_emptyCheck = core::now() + 0.25;
}

void tick(double now)
{
  if (!g_loaded)
  {
    loadSettings();
    g_keeper.deaf = g_deaf ? holsterrules::kDeaf : 0; // (nothing else: what hangs there stays through `lpdfr reload`)
  }
  const Ped p = game::me();
  if (g_emptyCheck != 0 && now >= g_emptyCheck)
  {
    g_emptyCheck = 0;
    if (game::exists(p) && !game::dead(p) && g_emptied != 0 && game::armed(p) &&
        uint32_t(vh::invoke<uint64_t>(kHeldWeapon, p)) == g_emptied && !atButtons())
    {
      keepLog("holster: %08X was still in your hand after it was put away: emptied the other way", g_emptied);
      bareHands(p);
    }
  }
  if (!g_enabled || !duty::on() || !available() || !game::exists(p))
  {
    g_requestUntil = 0; // the wait for the animations starts again when they're asked for again
    if (g_move && game::exists(p))
      finish(p, true);
    forget();
    return;
  }
  if (game::dead(p) || game::inVehicle(p) || (game::has(kRagdoll) && yes(vh::invoke<uint64_t>(kRagdoll, p))))
  {
    g_requestUntil = 0;
    finish(p, true);
    keep(p, 0, 0, 0, false, now);
    return;
  }

  const uint32_t held = uint32_t(vh::invoke<uint64_t>(kHeldWeapon, p));
  const uint32_t hand = weaponAt(p, 0), hip = beltGun(p);
  const bool empty = nothing(p, held);
  keep(p, empty ? 0 : held, hand, hip, !repair::up() && !shiftscreen::up(), now);
  if (!streamed(now))
    return;

  if (g_move)
  {
    Move& m = *g_move;
    const double age = now - m.started;
    // Another weapon picked from the wheel: let the game have it.
    if (!empty && held != m.weapon)
    {
      const Move ended = m;
      g_move.reset();
      stopClip(p, ended);
      return;
    }
    const bool on = playing(p, m);
    m.seen = m.seen || on;
    if (!m.moved)
    {
      const float phase = on ? vh::invoke<float>(kAnimTime, p, int32_t(m.dict), int32_t(kClip)) : -1.0f;
      const bool draw = m.kind == Kind::Draw;
      if ((phase >= 0 && phase >= (draw ? 0.30f : 0.60f)) || age >= (draw ? 0.36 : 0.30) || (m.seen && !on))
        moveWeapon(p, m);
      return;
    }
    if (age > 1.3 || (!on && (m.seen || age > 0.7)))
      finish(p, false);
    return;
  }

  // Sprinting hard: the game's own draw is quicker and looks right at speed.
  if (game::speed(p) > 12.0f)
    return;
  if (!yes(vh::invoke<uint64_t>(kJustPressed, int32_t(0), kHolsterControl)))
    return;

  if (empty && hip != 0 && hand != hip)
    start(p, Kind::Draw, hip, now);
  else if (!empty && sidearm(held) && hand == held)
    start(p, Kind::Holster, held, now);
}

void clear()
{
  const Ped p = game::me();
  if (game::exists(p))
    finish(p, true);
  g_move.reset();
  forget();
}

void reload()
{
  g_loaded = false;
}

bool busy()
{
  return g_move.has_value();
}
} // namespace holster
