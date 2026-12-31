// Evidence lying about (evidencescene.h; what goes where, and when a light has found it, is in scenerules.h).
//
// People with a weapon in hand, on the run or bleeding are looked at five times a second, for what they leave behind. The
// thing on the ground is the game's own weapon when the game says which one it is; else the place where they fell is kept.
// What there's no prop for (casings, blood, skid marks) is a place too, with a marker over it once your light was on it.
#include "evidencescene.h"

#include "anim.h"
#include "arrestscene.h"
#include "curtain.h"
#include "escort.h"
#include "evidence.h"
#include "fleet.h"
#include "handsup.h"
#include "input.h"
#include "mdt.h"
#include "pockets.h"
#include "police.h"
#include "radio.h"
#include "repair.h"
#include "scenerules.h"
#include "shiftscreen.h"
#include "ui.h"

#include <algorithm>
#include <vector>

namespace street
{
bool asking(); // (street.cpp) a colleague in a passing car waits for your thumbs up
}

namespace evidencescene
{
namespace
{
using evidencerules::Kind;
using scenerules::Look;

constexpr uint32_t kTorch = 0xEBA4BBDEu;                // the handheld flashlight (duty_loadout has it)
constexpr uint64_t kLightIsOn = 0x0EDAF24C4F42011Dull;  // _IS_FLASHLIGHT_ON_WEAPON_OBJECT(object)
constexpr uint64_t kSetLight = 0xF293FF178DF6CD4Bull;   // _SET_FLASHLIGHT_ON_WEAPON_OBJECT(object, on)
constexpr uint64_t kGotWeapon = 0x770BD74372134FD0ull;  // HAS_PED_GOT_WEAPON
constexpr uint64_t kFreeAiming = 0xB41E31626C906982ull; // IS_PLAYER_FREE_AIMING(player)
constexpr uint64_t kAimCam = 0x46F61F889670BA90ull;     // IS_AIM_CAM_ACTIVE()
constexpr uint64_t kShooting = 0x32F80E5ECB9E97D7ull;   // IS_PED_SHOOTING
constexpr uint64_t kIsPickup = 0xFC9F28BE7220A67Eull;   // VI_IS_OBJECT_A_PICKUP
constexpr uint64_t kNoCollect = 0x8F449242470AF9DFull;  // BLOCK_PICKUP_FROM_PLAYER_COLLECTION(object, on)
constexpr uint64_t kNoLoot = 0x0DE5F3C56D17809Full;     // SET_PICKUP_NOT_LOOTABLE(object, on)
constexpr uint64_t kOnGround = 0x11DF055CA757AF15ull;   // PLACE_OBJECT_ON_GROUND_PROPERLY
constexpr uint64_t kIsGun = 0x114246A28FA41D68ull;      // IS_WEAPON_A_GUN
constexpr uint64_t kPistol = 0xCE1125492239B0A1ull, kRevolver = 0xA57DCD443DED0E2Full, kRifle = 0x81403BDFF57DCE84ull,
                   kShotgun = 0xB1316A2A38AC79E8ull, kSmg = 0xA3A19F618E10F58Dull; // IS_WEAPON_...
constexpr int kSolid = 1 | 2 | 16;                      // the map, vehicles and objects

// The game's own way of picking a small thing up: down to it with the left hand (the light or a gun may be in the right
// one), and up again into the pocket.
constexpr const char* kPickUp = "gameplay@interaction_prop@pickup@sml_item_generic@default@stand@lh@pocket@ground";
constexpr double kDown = 0.98, kUpAgain = 1.45; // s: the hand is there; upright again
constexpr double kLetGo = 0.6; // s: on a controller the button is held together with LT, which has to come up first

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

const char* logOnly(const char* text) // (no text for the screen: tools/gen_lang.py leaves these out)
{
  return text;
}

scenerules::Vec v(Vector3 a)
{
  return {a.x, a.y, a.z};
}

// ---- What lies there ----
enum class Origin
{
  Weapon,
  Casings,
  Blood,
  Thrown,
  Touched,
  Clue
};
struct Spot
{
  int id = 0;
  Origin origin = Origin::Weapon;
  Kind kind = Kind::Item;
  std::string name, act;
  unsigned proves = 0;
  Vector3 at{};
  Entity thing;                // what lies there: the weapon itself, or a prop of ours
  bool ours = false;           // ... a prop
  const char* model = nullptr; // one is wanted there
  bool asked = false;          // ... and being made
  bool happens = false;        // this moment: it may be made where you see it
  Ped from;                    // whose it really is
  uint32_t weapon = 0;
  bool victims = false;        // blood of somebody who did nothing
  bool stranger = false;       // of somebody who was only near you with a weapon: no case of yours
  bool seen = false;           // it came down before your eyes: you know whose it is
  bool had = false;            // you had such a weapon already
  int serial = 0, clue = -1;   // a call's
  double born = 0, awaySince = 0, foundAt = 0;
  bool found = false;
  scenerules::Lit lit;
  int blip = 0;
};
std::vector<Spot> g_spots;
std::vector<Entity> g_litter; // props of ours nobody needs any more: gone once you don't look
int g_next = 0, g_gen = 0;

// Somebody worth keeping an eye on.
struct Man
{
  Ped who;
  double seen = 0;
  // The weapon in their hand
  uint32_t weapon = 0;
  Kind kind = Kind::Gun;
  int point = 0, loose = 0;
  Entity thing;
  uint64_t model = 0;
  double heldAt = -100;
  bool done = true, fired = false; // done: that one lies somewhere already
  // Down
  double outAt = 0, nextTry = 0;
  int tries = 0;
  bool armed = false; // when they went down
  Vector3 at{};
  // What they lose
  int health = 0, most = 0, bloods = 0, casings = 0;
  Vector3 lastBlood{}, lastCasings{};
  bool victim = false, stranger = true; // (stranger: nobody of yours, only armed near you)
  // Running
  double runs = 0, throwAt = 0;
  std::string item;
};
std::vector<Man> g_men;

// What a call's story says there is when nothing lies there: yours once you've looked round.
struct Round
{
  int clue = -1;
  double have = 0;
};
std::vector<Round> g_rounds;
std::vector<cases::Lying> g_toLay;
int g_serial = 0;
bool g_touch = false; // something touched is still to be put down
int g_layTries = 0;

double g_nextPeople = 0, g_nextAround = 0, g_nextPlace = 0, g_nextSpots = 0, g_nextBeam = 0, g_beamAt = 0;
bool g_any = false;

// How it stands, for the button, the marker and the status bar.
bool g_calm = false;
double g_calmSince = 0;
int g_near = 0, g_marked = 0, g_all = 0; // not found yet, found, and all of them, near you
int g_reach = 0;                         // the one at your feet
std::string g_hint;
double g_searched = 0, g_offered = 0, g_offeredAt = 0, g_awayUntil = 0;
int g_offeredFor = 0;

float toYou(Vector3 at)
{
  return game::dist(game::pos(game::me()), at);
}

Vector3 feet()
{
  return fleet::onGround(game::vec(game::pos(game::me()).x, game::pos(game::me()).y, game::pos(game::me()).z - 1.f));
}

// Between the two there's nothing solid (right in front of AT doesn't count: grass, the curb it lies at).
bool inView(Vector3 from, Vector3 at, const Entity& except)
{
  Vector3 hit{};
  at.z += 0.12f;
  return !game::solidAt(from, at, kSolid, except, &hit) || game::dist(hit, at) < 0.6f;
}

bool onScreen(Vector3 at)
{
  float x = 0, y = 0;
  return game::screenPos(at, &x, &y);
}

// It happened before your eyes.
bool youSaw(Vector3 at)
{
  at.z += 0.5f;
  return toYou(at) < 40.f && !curtain::aside() && onScreen(at) && inView(game::camPos(), at, Entity{});
}

// Nobody would see something appear or vanish there.
bool unseenAt(Vector3 at)
{
  at.z += 0.2f;
  return toYou(at) > 70.f || !onScreen(at) || !inView(game::camPos(), at, Entity{});
}

Spot* spot(int id)
{
  for (Spot& s : g_spots)
    if (s.id == id)
      return &s;
  return nullptr;
}

int countOf(Origin o)
{
  return int(std::count_if(g_spots.begin(), g_spots.end(), [o](const Spot& s) { return s.origin == o; }));
}

const char* word(Origin o)
{
  static const char* const kLogWords[] = {"weapon", "casings", "blood", "thrown away", "touched", "clue"};
  return kLogWords[int(o)];
}

// The game doesn't hand it to you, or anybody, for walking over it.
void guard(const Entity& e, bool on)
{
  if (!game::exists(e))
    return;
  if (game::has(kNoCollect))
    vh::invoke<void>(kNoCollect, e, on ? TRUE : FALSE);
  if (game::has(kNoLoot))
    vh::invoke<void>(kNoLoot, e, on ? TRUE : FALSE);
}

// What lay there is left to the game (a weapon), or goes once nobody looks (a prop).
void leave(Spot& s)
{
  game::blipRemove(s.blip);
  if (!game::exists(s.thing))
    return;
  if (s.ours)
    g_litter.push_back(s.thing);
  else
  {
    guard(s.thing, false);
    game::release(s.thing);
  }
  s.thing = Entity{};
}

void drop(int id, const char* why)
{
  for (size_t i = 0; i < g_spots.size(); ++i)
    if (g_spots[i].id == id)
    {
      core::log("evidence: the %s (%s) is no longer looked for: %s", g_spots[i].name.c_str(), word(g_spots[i].origin), why);
      leave(g_spots[i]);
      g_spots.erase(g_spots.begin() + long(i));
      return;
    }
}

Spot& put(Origin o, const Look& look, Vector3 at, const Ped& from)
{
  // Too much of it: the oldest nobody has found makes room (never a weapon or what belongs to the call).
  while (int(g_spots.size()) - countOf(Origin::Clue) - countOf(Origin::Touched) >= scenerules::kMostSpots)
  {
    auto old = std::find_if(g_spots.begin(), g_spots.end(), [](const Spot& s) {
      return !s.found && (s.origin == Origin::Casings || s.origin == Origin::Blood || s.origin == Origin::Thrown);
    });
    if (old == g_spots.end())
      old = std::find_if(g_spots.begin(), g_spots.end(), [](const Spot& s) { return s.origin != Origin::Clue && s.origin != Origin::Touched; });
    drop(old->id, logOnly("there's too much lying about"));
  }
  Spot s;
  s.id = ++g_next;
  s.origin = o;
  s.kind = look.kind;
  s.name = look.name;
  s.act = look.act;
  s.model = look.model;
  s.at = at;
  s.from = from;
  s.born = core::now();
  g_spots.push_back(s);
  return g_spots.back();
}

void found(Spot& s, const char* how)
{
  if (s.found)
    return;
  s.found = true;
  s.foundAt = core::now();
  g_searched = 0;
  if (g_calm)
    radio::sfx(radio::Sfx::Move);
  core::log("evidence: found the %s (%s), %.1f m from you: %s", s.name.c_str(), word(s.origin), toYou(s.at), how);
}

// ---- Weapons ----
const Look& weaponLook(uint32_t w, Kind k)
{
  static const Look kLooks[] = {{"", Kind::Gun, "Pistol", "Bag the pistol", nullptr},
                                {"", Kind::Gun, "Revolver", "Bag the revolver", nullptr},
                                {"", Kind::Gun, "Shotgun", "Bag the shotgun", nullptr},
                                {"", Kind::Gun, "Submachine gun", "Bag the submachine gun", nullptr},
                                {"", Kind::Gun, "Rifle", "Bag the rifle", nullptr},
                                {"", Kind::Gun, "Gun", "Bag the gun", nullptr},
                                {"", Kind::Weapon, "Taser", "Bag the taser", nullptr},
                                {"", Kind::Blade, "Knife", "Bag the knife", nullptr},
                                {"", Kind::Weapon, "Blunt weapon", "Bag the weapon", nullptr}};
  auto is = [w](uint64_t native) { return w && game::has(native) && yes(vh::invoke<uint64_t>(native, w)); };
  if (w == 0xF591E1D5u || w == 0x5BCC9B46u)
    return kLooks[6];
  if (k == Kind::Blade)
    return kLooks[7];
  if (k != Kind::Gun)
    return kLooks[8];
  return kLooks[is(kRevolver) ? 1 : is(kShotgun) ? 2 : is(kSmg) ? 3 : is(kRifle) ? 4 : is(kPistol) ? 0 : 5];
}

bool youHave(uint32_t weapon)
{
  return weapon && game::has(kGotWeapon) && yes(WEAPON::HAS_PED_GOT_WEAPON(game::me(), weapon, 0, FALSE));
}

// It isn't on them any more: the pat down doesn't find it a second time.
void offThem(const Ped& p, unsigned fact, bool blade)
{
  for (const std::string& item : persona::of(p).pockets)
  {
    const unsigned f = chargelist::facts(item);
    const Look* l = scenerules::thrown(item);
    if (blade ? l && l->kind == Kind::Blade : (f & fact) != 0)
    {
      core::log("evidence: %s: \"%s\" isn't on them any more", game::ref(p).c_str(), item.c_str());
      return persona::lost(p, item);
    }
  }
}

// THING: the weapon on the ground (none: the place is all there is). WHERE: where they are, for that.
void weaponDown(const Ped& who, uint32_t weapon, Kind kind, bool fired, bool stranger, const Entity& thing, Vector3 where, const char* how)
{
  const double now = core::now();
  const bool real = game::exists(thing);
  for (Spot& s : g_spots)
    if (s.origin == Origin::Weapon && s.from == who && s.weapon == weapon && now - s.born < 20.0)
    {
      if (!game::exists(s.thing) && real) // (told twice: the second one knows where it is)
      {
        s.thing = thing;
        s.at = game::pos(thing);
        game::keep(thing);
        guard(thing, true);
        core::log("evidence: the %s of %s is found as an object after all: %s", s.name.c_str(), game::ref(who).c_str(), how);
      }
      return;
    }
  const Vector3 at = real ? game::pos(thing) : fleet::onGround(where);
  Spot& s = put(Origin::Weapon, weaponLook(weapon, kind), at, who);
  s.stranger = stranger;
  s.weapon = weapon;
  s.had = youHave(weapon);
  s.proves = kind == Kind::Gun ? chargelist::Gun | chargelist::Weapon | (fired ? unsigned(chargelist::Shots) : 0u) : unsigned(chargelist::Weapon);
  s.seen = youSaw(at);
  const bool pickup = real && game::has(kIsPickup) && yes(vh::invoke<uint64_t>(kIsPickup, thing));
  if (real)
  {
    s.thing = thing;
    game::keep(thing);
    guard(thing, true);
  }
  core::log("evidence: %s lost a %s (%08X): %s; %s, %.1f m from them, %.2f m over the ground, %.1f m from you, %s", game::ref(who).c_str(),
            s.name.c_str(), weapon, how, real ? pickup ? logOnly("DROPPED GUN FOUND as an object (a pickup)") : logOnly("DROPPED GUN FOUND as an object")
                                              : logOnly("NO OBJECT: the place is marked instead"),
            game::exists(who) ? game::dist2d(at, game::pos(who)) : -1.f, at.z - fleet::onGround(at).z, toYou(at),
            s.seen ? logOnly("you saw it") : logOnly("you didn't see it"));
  if (kind == Kind::Gun || kind == Kind::Blade) // (seen or not: one weapon isn't found twice)
    offThem(who, chargelist::Gun, kind == Kind::Blade);
  if (!s.seen)
    return;
  found(s, logOnly("it came down before your eyes"));
  if (kind == Kind::Gun || kind == Kind::Blade)
  {
    persona::Conduct& c = persona::conduct(who);
    const char* what = kind == Kind::Gun ? "Firearm in their hand" : "Knife in their hand";
    if (std::find(c.found.begin(), c.found.end(), what) == c.found.end())
      c.found.push_back(what);
    c.weaponFound = true;
  }
}

// The same weapon lying beside them as another object than the one they held.
Entity besideThem(const Man& m)
{
  using Near = int (*)(int, const Vector3*, float, Entity*, int); // worldGetNear, since ViceHook 0.32.0
  static const Near s_near = reinterpret_cast<Near>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "worldGetNear")));
  if (!s_near || !m.model)
    return {};
  alignas(16) Vector3 at = game::pos(m.who);
  alignas(16) Entity list[48] = {};
  const int n = s_near(2, &at, 4.f, list, 48);
  for (int i = 0; i < std::min(n, 48); ++i)
    if (game::exists(list[i]) && game::model(list[i]) == m.model && !game::attached(list[i]))
      return list[i];
  return {};
}

float fromHand(const Man& m)
{
  float best = 1e9f;
  for (const char* b : {"skel_r_hand", "skel_l_hand"})
  {
    Vector3 h{};
    if (anim::bone(m.who, b, &h))
      best = std::min(best, game::dist(h, game::pos(m.thing)));
  }
  return best < 1e8f ? best : -1.f;
}

void lies(Man& m, const Entity& thing, const char* how)
{
  m.done = true;
  weaponDown(m.who, m.weapon, m.kind, m.fired, m.stranger, thing, m.at, how);
}

// ---- The people ----
bool watched(const Ped& p)
{
  return p.valid() && !(p == game::me()) && game::exists(p) && game::isHuman(p) && !game::isPlayer(p) && !game::isCop(p) && !game::storyPed(p);
}

Man* watch(const Ped& p, double now)
{
  for (Man& m : g_men)
    if (m.who == p)
    {
      m.seen = now;
      return &m;
    }
  if (g_men.size() >= 24 || !watched(p) || game::distTo(p) > 90.f)
    return nullptr;
  Man m;
  m.who = p;
  m.seen = now;
  m.health = m.most = game::dead(p) ? 0 : game::health(p);
  g_men.push_back(m);
  return &g_men.back();
}

void bleeds(Man& m, bool out)
{
  const int h = game::health(m.who);
  m.most = std::max(m.most, h);
  if (m.most <= 0)
    return;
  const float hurt = float(m.health - h) / float(m.most), have = float(h) / float(m.most);
  m.health = h;
  if (out || game::inVehicle(m.who)) // (where they lie it's plain to see)
    return;
  const Vector3 at = game::pos(m.who);
  if (!scenerules::newBlood(m.bloods, countOf(Origin::Blood), game::dist2d(at, m.lastBlood), hurt, have))
    return;
  static const Look kBlood{"", Kind::Blood, "Blood on the ground", "Swab the blood", nullptr}, kDrops{"", Kind::Blood, "Drops of blood", "Swab the blood", nullptr};
  Spot& s = put(Origin::Blood, m.bloods ? kDrops : kBlood, fleet::onGround(at), m.who);
  s.victims = m.victim;
  s.stranger = m.stranger;
  s.proves = m.victim ? unsigned(chargelist::Hurt) : 0u;
  s.seen = !m.victim && youSaw(at);
  ++m.bloods;
  m.lastBlood = at;
  core::log("evidence: blood of %s (%d of theirs, %.0f%% health lost, %.0f%% left)%s", game::ref(m.who).c_str(), m.bloods, hurt * 100.f, have * 100.f,
            m.victim ? logOnly(", a victim") : "");
}

// Not on the other side of a wall they're beside, where nobody finds it: then it lies at their feet.
Vector3 thisSide(const Ped& p, Vector3 to)
{
  const Vector3 at = game::pos(p);
  return game::solidBetween(at, game::vec(to.x, to.y, at.z), kSolid, p) ? game::vec(at.x, at.y, to.z) : to;
}

// On the run with something on them: it may go over a fence.
void runs(Man& m, double now)
{
  if (m.runs == 0)
  {
    m.runs = now;
    const persona::Record r = persona::of(m.who);
    const std::vector<std::string>& known = persona::conduct(m.who).found;
    std::vector<std::string> could;
    for (const std::string& item : r.pockets)
      if (const Look* l = scenerules::thrown(item); l && std::find(known.begin(), known.end(), item) == known.end() && !(l->kind == Kind::Gun && now - m.heldAt < 5.0))
        could.push_back(item);
    if (could.empty())
      return;
    m.item = could[size_t(core::randInt(0, int(could.size()) - 1))];
    const Kind k = scenerules::thrown(m.item)->kind;
    m.throwAt = scenerules::throwsAfter(k == Kind::Drugs, k == Kind::Gun || k == Kind::Blade, core::randFloat(0.f, 1.f), core::randFloat(0.f, 1.f));
    core::log("evidence: %s runs with \"%s\" on them: %s", game::ref(m.who).c_str(), m.item.c_str(),
              m.throwAt > 0 ? core::fmt("gone in %.0f s", m.throwAt).c_str() : logOnly("they keep it"));
    m.throwAt = m.throwAt > 0 ? now + m.throwAt : 0;
  }
  if (m.throwAt == 0 || now < m.throwAt || game::speed(m.who) < 2.f || game::inVehicle(m.who))
    return;
  m.throwAt = 0;
  const Look* l = scenerules::thrown(m.item);
  if (!l)
    return;
  const Vector3 at = fleet::onGround(thisSide(m.who, game::offset(m.who, core::chance(0.5f) ? 0.9f : -0.9f, -0.7f, -0.9f)));
  Spot& s = put(Origin::Thrown, *l, at, m.who);
  s.proves = chargelist::facts(m.item);
  s.happens = true;
  s.seen = youSaw(at);
  persona::lost(m.who, m.item);
  core::log("evidence: %s threw away \"%s\", %.0f m from you%s", game::ref(m.who).c_str(), m.item.c_str(), toYou(at),
            s.seen ? logOnly(": you saw it") : logOnly(": you didn't see it"));
  if (s.seen)
    found(s, logOnly("thrown away before your eyes"));
}

// FALSE: nothing more from them.
bool look(Man& m, double now)
{
  if (!game::exists(m.who))
  {
    if (m.armed && !m.done) // (taken away before it was clear where it went)
      weaponDown(m.who, m.weapon, m.kind, m.fired, m.stranger, m.thing, m.at, logOnly("they are gone"));
    return false;
  }
  m.at = game::pos(m.who);
  if (handsup::dropping(m.who)) // (handsup.cpp sees to that one, and says when it's down)
    return true;
  const bool dead = game::dead(m.who);
  const bool out = dead || game::knockedOut(m.who) || contacts::inCustody(m.who) || arrestscene::busy(m.who);
  bleeds(m, out);
  int point = 0;
  Entity thing;
  const uint32_t w = handsup::holding(m.who, &point, &thing);
  if (!out)
  {
    m.outAt = 0;
    m.armed = false;
    if (w)
    {
      m.loose = 0;
      if (w != m.weapon || !(thing == m.thing) || (m.done && game::attached(thing)))
      {
        const handsup::Thing t = handsup::inHand(m.who);
        if (w != m.weapon)
          m.fired = false;
        m.weapon = w;
        m.thing = thing;
        m.model = game::model(thing);
        m.kind = t == handsup::Thing::Gun ? Kind::Gun : t == handsup::Thing::Knife ? Kind::Blade : Kind::Weapon;
        m.done = !handsup::weapon(t); // (a phone, a bottle to throw: nothing for a judge)
      }
      m.point = point;
      m.heldAt = now;
    }
    else if (!m.done && now - m.heldAt < scenerules::kLastHeld && game::exists(m.thing) && !game::attached(m.thing) &&
             game::dist(game::pos(m.thing), game::pos(m.who)) < 8.f && ++m.loose >= 2)
      lies(m, m.thing, logOnly("it fell out of their hand"));
    return now - m.seen < 30.0;
  }
  if (m.outAt == 0)
  {
    m.outAt = now;
    m.tries = 0;
    m.nextTry = now + scenerules::kSettles;
    m.armed = !m.done && m.weapon != 0 && now - m.heldAt <= scenerules::kLastHeld;
    if (m.armed)
      core::log("evidence: %s is %s with %08X in their hand: object %s, attached %d, the game says %08X, %.2f m from the hand", game::ref(m.who).c_str(),
                dead ? logOnly("dead") : logOnly("down or held"), m.weapon, game::ref(m.thing).c_str(), game::attached(m.thing) ? 1 : 0, w,
                game::exists(m.thing) ? fromHand(m) : -1.f);
  }
  if (!m.armed || m.done)
    return now - m.seen < 30.0;
  if (game::inVehicle(m.who))
  {
    // It stays in the car with them: taken out through their door.
    const Vehicle car = game::vehicleOf(m.who);
    m.done = true;
    weaponDown(m.who, m.weapon, m.kind, m.fired, m.stranger, Entity{}, game::offset(car, game::driverOf(car) == m.who ? -1.5f : 1.5f, 0.2f, 0.f), logOnly("they're in a car"));
    return true;
  }
  const bool there = game::exists(m.thing);
  const scenerules::Weapon is = scenerules::where(there, there && game::attached(m.thing), w == m.weapon && thing == m.thing, there ? fromHand(m) : -1.f);
  if (is == scenerules::Weapon::Loose)
    lies(m, m.thing, m.tries ? logOnly("they were made to let go of it") : logOnly("it fell from their hand"));
  else if (now >= m.nextTry)
  {
    m.nextTry = now + 0.4;
    if (is == scenerules::Weapon::Gone)
    {
      if (const Entity e = besideThem(m); game::exists(e))
        return lies(m, e, logOnly("another object of that kind lies beside them")), true;
    }
    else if (m.tries < scenerules::kDropTries)
    {
      ++m.tries;
      if (const Entity e = handsup::letGo(m.who, m.point, m.tries); game::exists(e))
        m.thing = e;
      return true;
    }
    if (now - m.outAt > scenerules::kGiveUp)
      lies(m, Entity{}, is == scenerules::Weapon::Gone ? logOnly("its object is gone") : logOnly("it won't leave their hand"));
  }
  return true;
}

void people(double now)
{
  for (const std::vector<Ped>& list : {scene::attackers(), scene::brawlers(), callouts::hostiles(), dispatch::hostiles(), pursuit::fighters()})
    for (const Ped& p : list)
      if (Man* m = watch(p, now))
        m->stranger = false;
  for (const callouts::Person& p : callouts::people())
    if (Man* m = watch(p.ped, now)) // (the victim, a witness, somebody hurt or looking on: not their case)
    {
      m->victim = p.tag != "SUSPECT" && p.tag != "HOSTILE" && p.tag != "FLEEING";
      m->stranger = m->stranger && m->victim;
    }
  if (now >= g_nextAround)
  {
    g_nextAround = now + 0.6;
    for (const Ped& p : game::nearbyPeds(45.f, 40))
      if (game::armed(p))
        watch(p, now);
  }
  for (const Ped& p : pursuit::runnersOnFoot())
    if (Man* m = watch(p, now))
      m->stranger = false, runs(*m, now);
  for (size_t i = 0; i < g_men.size();)
    if (look(g_men[i], now))
      ++i;
    else
      g_men.erase(g_men.begin() + long(i));
}

// Every frame, for the few with a gun in hand: a shot lasts no longer.
void shots(double now)
{
  if (!game::has(kShooting))
    return;
  for (Man& m : g_men)
  {
    if (m.kind != Kind::Gun || m.done || now - m.heldAt > 0.5 || !game::exists(m.who) || !yes(vh::invoke<uint64_t>(kShooting, m.who)))
      continue;
    m.fired = true;
    const Vector3 at = game::pos(m.who);
    if (!scenerules::newCasings(m.casings, countOf(Origin::Casings), game::dist2d(at, m.lastCasings)))
      continue;
    const Look& gun = weaponLook(m.weapon, m.kind);
    if (std::string(gun.name) == "Revolver" || gun.kind != Kind::Gun)
      continue; // (keeps them in the cylinder)
    static const Look kShells{"", Kind::Casing, "Shotgun shells", "Bag the shells", nullptr}, kCases{"", Kind::Casing, "Shell casings", "Bag the casings", nullptr};
    // (Out to the right, and they roll a little.)
    const Vector3 lie = fleet::onGround(thisSide(m.who, game::offset(m.who, core::randFloat(0.7f, 1.6f), core::randFloat(-0.6f, 0.5f), -0.9f)));
    Spot& s = put(Origin::Casings, std::string(gun.name) == "Shotgun" ? kShells : kCases, lie, m.who);
    s.weapon = m.weapon;
    s.proves = chargelist::Shots;
    s.seen = youSaw(at);
    s.stranger = m.stranger;
    ++m.casings;
    m.lastCasings = at;
    core::log("evidence: casings where %s fired (%d of theirs), %.0f m from you", game::ref(m.who).c_str(), m.casings, toYou(lie));
  }
}

// ---- What a call left there ----
// Room for something on the ground round AT, that you can walk to from there. FALSE: no ground to be found yet.
bool roomNear(Vector3 at, float least, float most, Vector3* out)
{
  float z = 0.f;
  if (!fleet::groundBelow(game::vec(at.x, at.y, at.z + 1.2f), &z) || std::fabs(z - at.z) > 3.f)
    return false;
  at.z = z;
  for (int i = 0; i < 12; ++i)
  {
    const float a = core::randFloat(0.f, 6.2832f), r = core::randFloat(least, most);
    Vector3 to = game::vec(at.x + r * std::cos(a), at.y + r * std::sin(a), at.z);
    if (!fleet::groundBelow(game::vec(to.x, to.y, to.z + 1.2f), &z) || std::fabs(z - at.z) > 1.3f)
      continue;
    to.z = z;
    if (std::any_of(g_spots.begin(), g_spots.end(), [&](const Spot& s) { return game::dist(s.at, to) < 2.f; }) ||
        game::solidBetween(game::vec(at.x, at.y, at.z + 1.f), game::vec(to.x, to.y, to.z + 0.6f), kSolid, Entity{}))
      continue;
    *out = to;
    return true;
  }
  *out = at;
  return true;
}

void place()
{
  cases::Place pl;
  const bool open = cases::place(&pl);
  if (!open || pl.serial != g_serial)
  {
    // The call is over (or it's another one): what you didn't get there is gone.
    for (size_t i = 0; i < g_spots.size();)
      if (g_spots[i].serial != 0 && (!open || g_spots[i].serial != pl.serial))
        drop(g_spots[i].id, logOnly("that call is over"));
      else
        ++i;
    g_serial = open ? pl.serial : 0;
    g_toLay = pl.clues;
    g_rounds.clear();
    g_layTries = 0;
    g_touch = open && !pl.charge.empty() && pl.suspect.valid() && core::chance(0.6f);
  }
  if (!open)
    return;
  // Got in the meantime (looked over the scene).
  auto still = [&](int clue) { return std::any_of(pl.clues.begin(), pl.clues.end(), [&](const cases::Lying& l) { return l.clue == clue; }); };
  g_rounds.erase(std::remove_if(g_rounds.begin(), g_rounds.end(), [&](const Round& r) { return !still(r.clue); }), g_rounds.end());
  g_toLay.erase(std::remove_if(g_toLay.begin(), g_toLay.end(), [&](const cases::Lying& l) { return !still(l.clue); }), g_toLay.end());
  for (size_t i = 0; i < g_spots.size();)
    if (g_spots[i].clue >= 0 && !still(g_spots[i].clue))
      drop(g_spots[i].id, logOnly("you have it already"));
    else
      ++i;
  if ((g_toLay.empty() && !g_touch) || game::dist2d(game::pos(game::me()), pl.at) > 110.f)
    return;
  if (!g_toLay.empty()) // (one at a time)
  {
    const cases::Lying l = g_toLay.front();
    const Look* look = scenerules::clue(l.text);
    Vector3 at{};
    if (!look)
      g_rounds.push_back({l.clue, 0.0});
    else if (roomNear(pl.at, 3.f, 8.f, &at) || ++g_layTries > 20)
    {
      if (g_layTries > 20)
        at = fleet::onGround(pl.at);
      Spot& s = put(Origin::Clue, *look, at, l.who);
      s.serial = pl.serial;
      s.clue = l.clue;
      core::log("evidence: the call's %s lies %.1f m from where it happened, %.0f m from you%s", s.name.c_str(), game::dist2d(at, pl.at), toYou(at),
                g_layTries > 20 ? logOnly(" (no ground was found round there)") : "");
    }
    else
      return;
    g_toLay.erase(g_toLay.begin());
    return;
  }
  g_touch = false;
  if (!game::exists(pl.suspect) || game::inVehicle(pl.suspect) || pursuit::involves(pl.suspect) || game::dist2d(game::pos(pl.suspect), pl.at) > 40.f)
    return;
  const Vector3 stands = game::pos(pl.suspect);
  Vector3 at{};
  if (!roomNear(game::vec(stands.x, stands.y, stands.z - 0.9f), 1.f, 2.2f, &at))
    return;
  static const Look kLooks[] = {{"", Kind::Touch, "Paper cup", "Bag the paper cup", scenerules::kCup},
                                {"", Kind::Touch, "Cigarette butt", "Bag the cigarette butt", scenerules::kButt}};
  Spot& s = put(Origin::Touched, kLooks[core::randInt(0, 1)], at, pl.suspect);
  s.serial = pl.serial;
  core::log("evidence: %s left a %s where they stood", game::ref(pl.suspect).c_str(), s.name.c_str());
}

// ---- Props ----
void makeProp(Spot& s)
{
  s.asked = true;
  const int id = s.id, gen = g_gen;
  const char* const model = s.model;
  const Vector3 at = s.at;
  fleet::inBackground([id, gen, model, at] {
    const uint64_t key = game::modelKey(model);
    Entity made;
    const bool loaded = game::loadModel(key, 4000), ok = loaded && game::createObject(key, game::vec(at.x, at.y, at.z + 0.05f), &made);
    game::releaseModel(key);
    Spot* mine = gen == g_gen ? spot(id) : nullptr;
    if (!ok || !mine)
    {
      if (game::exists(made))
        game::removeObject(made);
      if (!ok)
        core::log("evidence: no prop for %s (model loaded %d): only the marker", model, loaded ? 1 : 0);
      if (mine)
        mine->model = nullptr;
      return;
    }
    game::setHeading(made, core::randFloat(0.f, 360.f));
    if (game::has(kOnGround))
      vh::invoke<uint64_t>(kOnGround, made, TRUE, FALSE);
    mine->thing = made;
    mine->ours = true;
  });
}

int props()
{
  return int(g_litter.size()) + int(std::count_if(g_spots.begin(), g_spots.end(), [](const Spot& s) { return s.ours || (s.asked && s.model); }));
}

// ---- The light ----
struct Beam
{
  bool on = false, torch = false, aiming = false;
  Entity thing;
  Vector3 from{}, dir{};
};
bool g_lit = false, g_torchHeld = false, g_haveTorch = false;
bool g_torchSays = false;   // the game has said "on" of the handheld one: it can be believed when it says "off"
double g_torchSince = 0;
int g_torchLook = 0;        // what was done about this time it's in your hand
scenerules::Axis g_axis[2]; // a gun's, the handheld one's
bool g_aimLogged[2] = {};
bool g_ours = false;        // LPDFR's button took it out: it offers to put it away too
struct Take
{
  int step = 0; // 0 nothing asked for
  double at = 0;
} g_take;

Vector3 along(const Entity& e, int axis)
{
  const float s = axis % 2 ? -1.f : 1.f;
  const Vector3 o = game::pos(e), to = game::offset(e, axis / 2 == 0 ? s : 0.f, axis / 2 == 1 ? s : 0.f, axis / 2 == 2 ? s : 0.f);
  return game::vec(to.x - o.x, to.y - o.y, to.z - o.z);
}

bool saysOn(const Entity& e)
{
  return game::has(kLightIsOn) && yes(vh::invoke<uint64_t>(kLightIsOn, e));
}

Beam beamNow(double now)
{
  Beam b;
  const Ped self = game::me();
  int point = 0;
  const uint32_t w = game::inVehicle(self) ? 0u : handsup::holding(self, &point, &b.thing);
  b.torch = w == kTorch;
  if (b.torch != g_torchHeld)
  {
    g_torchHeld = b.torch;
    g_torchSince = now;
    g_torchLook = 0;
    g_aimLogged[1] = false;
    if (!b.torch)
      g_ours = false;
  }
  if (!w || !game::exists(b.thing))
  {
    b.on = b.torch && !g_torchSays; // (no object to ask: it's in your hand, so it shines)
    b.from = game::pos(self);
    const Vector3 to = game::offset(self, 0.f, 1.f, -0.15f);
    b.dir = game::vec(to.x - b.from.x, to.y - b.from.y, to.z - b.from.z);
  }
  else
  {
    // (Only a light or a gun is asked about a light.)
    bool says = (b.torch || (game::has(kIsGun) && yes(vh::invoke<uint64_t>(kIsGun, w)))) && saysOn(b.thing);
    if (b.torch)
    {
      // Dark in your hand it's no use: switched on once each time you take it out. After that it's yours to switch.
      if (g_torchLook == 0 && now - g_torchSince > 0.5)
      {
        g_torchLook = 1;
        const bool was = says;
        if (!says && game::has(kSetLight))
        {
          vh::invoke<void>(kSetLight, b.thing, TRUE);
          says = saysOn(b.thing);
        }
        core::log("evidence: LIGHT: the flashlight is in your hand (object %s), the game says it was %s%s", game::ref(b.thing).c_str(), was ? "on" : "off",
                  was ? "" : says ? logOnly(", switched on: on") : logOnly(", switched on: still \"off\", so it counts as shining while it's in your hand"));
      }
      g_torchSays = g_torchSays || says;
      b.on = says || !g_torchSays;
    }
    else
      b.on = says;
    const int which = b.torch ? 1 : 0;
    b.dir = along(b.thing, g_axis[which].now);
    const Vector3 o = game::pos(b.thing);
    b.from = game::vec(o.x + b.dir.x * 0.12f, o.y + b.dir.y * 0.12f, o.z + b.dir.z * 0.12f);
  }
  b.aiming = (game::has(kFreeAiming) && yes(vh::invoke<uint64_t>(kFreeAiming, game::playerId()))) || (game::has(kAimCam) && yes(vh::invoke<uint64_t>(kAimCam)));
  if (b.on && b.aiming && game::exists(b.thing))
  {
    const int which = b.torch ? 1 : 0;
    const scenerules::Vec cam = v(game::camForward());
    float offs[6];
    for (int i = 0; i < 6; ++i)
      offs[i] = scenerules::off({}, cam, v(along(b.thing, i)));
    static const char* const kLogAxes[] = {"+X", "-X", "+Y", "-Y", "+Z", "-Z"};
    if (g_axis[which].look(offs))
      core::log("evidence: LIGHT: the beam of the %s goes along %s of its object, not +X", b.torch ? "flashlight" : "gun", kLogAxes[g_axis[which].now]);
    if (!g_aimLogged[which])
    {
      g_aimLogged[which] = true;
      core::log("evidence: LIGHT: aiming the %s: its beam (%s) is %.0f degrees from the camera (X %.0f, Y %.0f, Z %.0f)", b.torch ? "flashlight" : "gun light",
                kLogAxes[g_axis[which].now], offs[g_axis[which].now], offs[0], offs[2], offs[4]);
    }
  }
  return b;
}

void beam(double now)
{
  const double dt = g_beamAt > 0 ? now - g_beamAt : 0.0;
  g_beamAt = now;
  const Beam b = beamNow(now);
  if (b.on != g_lit)
    core::log("evidence: LIGHT %s (%s), %d not found near you", b.on ? "ON" : "OFF", b.torch ? "the flashlight" : b.on ? "the one on your gun" : "nothing shines", g_near);
  g_lit = b.on;
  if (!b.on)
    return;
  const Vector3 cam = game::camPos(), fwd = game::camForward();
  bool searching = false;
  for (Spot& s : g_spots)
  {
    const float d = toYou(s.at);
    if (s.found || d > scenerules::kReach + 1.f)
      continue;
    searching = true;
    const bool byLight = scenerules::inBeam(v(b.from), v(b.dir), v(s.at)) && inView(b.from, s.at, b.thing);
    bool byEye = false;
    if (!byLight && (b.aiming ? d <= scenerules::kReach : d <= scenerules::kLookReach))
      byEye = scenerules::inCone(v(cam), v(fwd), v(s.at), b.aiming ? scenerules::kCone : scenerules::kLookCone, 1e6f) && inView(cam, s.at, b.thing);
    if (s.lit.look(byLight || byEye, dt))
      found(s, core::fmt(logOnly("in the light for %.1f s: by %s, %.0f degrees from the beam, %.0f from the camera%s"), s.lit.have,
                         byLight ? logOnly("THE LIGHT'S OWN DIRECTION") : logOnly("WHERE THE CAMERA LOOKS"), scenerules::off(v(b.from), v(b.dir), v(s.at)),
                         scenerules::off(v(cam), v(fwd), v(s.at)), b.aiming ? logOnly(", aiming") : "")
                   .c_str());
  }
  // The story says there's nothing: you know once you've been round with your light.
  cases::Place pl;
  if (!g_rounds.empty() && g_calm && cases::place(&pl) && game::dist2d(game::pos(game::me()), pl.at) < 9.f)
  {
    searching = true;
    g_rounds.front().have += std::min(dt, 0.25);
    if (g_rounds.front().have > 6.0)
    {
      const int clue = g_rounds.front().clue;
      core::log("evidence: you've been round the scene with your light: nothing lies there");
      g_rounds.erase(g_rounds.begin());
      cases::foundAtScene(pl.serial, clue);
    }
  }
  if (searching && g_calm)
    g_searched += std::min(dt, 0.25);
}

// The flashlight on its way into your hand.
void taking(double now)
{
  if (g_take.step == 0 || now < g_take.at)
    return;
  int point = 0;
  Entity thing;
  const Ped self = game::me();
  if (handsup::holding(self, &point, &thing) == kTorch)
  {
    core::log("evidence: LIGHT: the flashlight came out (%s)", g_take.step == 1 ? "drawn" : "put in your hand");
    g_take = Take{};
    g_ours = true;
    return;
  }
  if (g_take.step == 1 && canLight())
  {
    WEAPON::SET_CURRENT_PED_WEAPON(self, kTorch, TRUE, 0, FALSE, FALSE, 0);
    g_take = {2, now + 0.8};
    return;
  }
  core::log("evidence: LIGHT: the flashlight didn't come out (in your hand: %08X)", handsup::holding(self, &point, &thing));
  g_take = Take{};
}

// ---- Into a bag ----
struct Bagging
{
  int id = 0; // 0: not at it
  double at = 0;
  bool waits = false, clip = false, taken = false; // waits: for LT to come up
  int health = 0;
  Vector3 from{};
} g_bag;
bool g_clipAsked = false;

anim::Clip clipIn()
{
  static const anim::Clip k{core::joaat(kPickUp), core::joaat("lf_enter")};
  return k;
}
anim::Clip clipUp()
{
  static const anim::Clip k{core::joaat(kPickUp), core::joaat("lf_base")};
  return k;
}

bool pushed(uint32_t control)
{
  constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull; // GET_CONTROL_NORMAL
  if (!game::has(kControlNormal))
    return true; // (no way to tell: you stay on your feet)
  const float x = vh::invoke<float>(kControlNormal, int32_t(0), control);
  return std::isfinite(x) && std::fabs(x) > 0.3f;
}

bool aims()
{
  static const uint32_t kAim = core::joaat("INPUT_AIM");
  return pushed(kAim);
}

// You push the stick, or a button for something else: you want to get on.
bool busyHands()
{
  static const uint32_t kThese[] = {core::joaat("INPUT_MOVE_LR"), core::joaat("INPUT_MOVE_UD"), core::joaat("INPUT_ATTACK"),
                                    core::joaat("INPUT_ENTER"), core::joaat("INPUT_JUMP"), core::joaat("INPUT_MELEE_ATTACK")};
  return std::any_of(std::begin(kThese), std::end(kThese), pushed);
}

// Your hands are full or needed: no animation (nullptr: they're free).
const char* handsFull()
{
  const Ped self = game::me();
  int point = 0;
  Entity thing;
  const uint32_t w = handsup::holding(self, &point, &thing);
  if (w && w != kTorch)
    return logOnly("something in your hand");
  if (game::inVehicle(self) || game::ragdoll(self) || holster::busy() || arrestscene::busy(self) || escort::busy(self))
    return logOnly("something else to do");
  if (busyHands())
    return logOnly("you move on");
  return nullptr;
}

void take(Spot& s, const char* how)
{
  // Whose it is: you saw it, or they lie right beside it.
  const bool beside = !s.victims && game::exists(s.from) && (game::dead(s.from) || contacts::inCustody(s.from) || game::knockedOut(s.from)) &&
                      game::dist2d(game::pos(s.from), s.at) <= 3.f;
  // (Not somebody who was only near you with a weapon, nor one who has been before the judge and is gone.)
  const bool yours = s.from.valid() && (evidence::folderOf(s.from, false) != 0 || (!s.stranger && game::exists(s.from)));
  const Ped about = !s.victims && (s.seen || beside) && yours ? s.from : Ped{};
  core::log("evidence: BAGGED the %s (%s) of %s, %s; it's %s; the thing %s", s.name.c_str(), word(s.origin), game::ref(s.from).c_str(), how,
            about.valid() ? s.seen ? logOnly("known whose: you saw it") : logOnly("known whose: they lie beside it") : logOnly("not known whose"),
            game::exists(s.thing) ? logOnly("goes with it") : logOnly("is only a place"));
  if (game::exists(s.thing))
  {
    Entity e = s.thing;
    if (!game::removeObject(e))
    {
      core::log("evidence: the game keeps %s: hidden instead", game::ref(e).c_str());
      game::unseen(e, true);
      g_litter.push_back(e);
    }
    s.thing = Entity{};
  }
  game::blipRemove(s.blip);
  radio::sfx(radio::Sfx::Select);
  const Spot was = s;
  g_spots.erase(std::remove_if(g_spots.begin(), g_spots.end(), [&](const Spot& o) { return o.id == was.id; }), g_spots.end());
  if (was.clue >= 0)
    return cases::foundAtScene(was.serial, was.clue); // (its text is on screen then, and it's with the case)
  if (evidence::add(was.kind, was.name, radio::district(was.at), was.proves, about, was.from) == 0)
    return core::log("evidence: ... and it wasn't taken in");
  // (What it is, whose case it's for and what it does for it is on a card then: evidencepages.cpp.)
}

void bagEnd()
{
  if (g_bag.clip)
    for (const anim::Clip& c : {clipIn(), clipUp()})
      anim::stop(game::me(), c);
  g_bag = Bagging{};
}

void bagging(double now)
{
  // The clips are fetched when there's something to pick up near you.
  const bool wanted = g_bag.id != 0 || std::any_of(g_spots.begin(), g_spots.end(), [](const Spot& s) { return s.found && s.kind != Kind::Trace && toYou(s.at) < 8.f; });
  if (wanted && !g_clipAsked)
    g_clipAsked = true, anim::ready(core::joaat(kPickUp));
  else if (!wanted && g_clipAsked)
    g_clipAsked = false, anim::drop(core::joaat(kPickUp));
  if (g_bag.id == 0)
    return;
  const Ped self = game::me();
  if (g_bag.waits)
  {
    const bool aim = aims();
    const char* no = handsFull();
    if (!no && aim && now - g_bag.at < kLetGo)
      return;
    g_bag.waits = false;
    if (no || aim)
      core::log("evidence: no animation: %s", no ? no : logOnly("you go on aiming"));
    else
    {
      g_bag.clip = true;
      g_bag.at = now;
      anim::How how;
      how.in = 0.2f, how.flags = anim::kHoldEnd;
      how.ms = int(kDown * 1000.0) + 500; // (over by itself, should the next one not come)
      anim::play(self, clipIn(), how);
    }
  }
  const char* why = g_bag.clip ? game::dead(self) || game::health(self) < g_bag.health          ? logOnly("you're hurt")
                                 : game::dist2d(game::pos(self), g_bag.from) > 1.5f ? logOnly("you've left")
                                 : aims()                                           ? logOnly("you aim")
                                                                                    : handsFull()
                               : nullptr;
  if (!g_bag.taken && (!g_bag.clip || why || now - g_bag.at >= kDown))
  {
    g_bag.taken = true;
    if (Spot* s = spot(g_bag.id); s && !game::dead(self))
      take(*s, !g_bag.clip ? logOnly("standing") : why ? why : logOnly("down to it"));
    if (g_bag.clip && !why)
    {
      anim::How how;
      how.in = 0.12f, how.out = 0.3f;
      how.ms = int(kUpAgain * 1000.0) + 200;
      anim::play(self, clipUp(), how);
    }
  }
  if (!g_bag.clip || why || now - g_bag.at >= kDown + kUpAgain)
    bagEnd();
}

void begin(Spot& s)
{
  if (g_bag.id != 0)
    return;
  const Ped self = game::me();
  g_bag = Bagging{};
  g_bag.id = s.id;
  g_bag.at = core::now();
  g_bag.health = game::health(self);
  g_bag.from = game::pos(self);
  const char* why = s.kind == Kind::Trace ? logOnly("a photograph") : !anim::available() || !anim::ready(core::joaat(kPickUp)) ? logOnly("the clip isn't there") : handsFull();
  if (why || game::speed(self) > 0.8f)
    return core::log("evidence: no animation for the %s: %s", s.name.c_str(), why ? why : "you're walking");
  g_clipAsked = g_bag.waits = true;
}

// ---- How things stand ----
bool calmNow()
{
  const Ped self = game::me();
  return !game::dead(self) && !pursuit::active() && callouts::hostiles().empty() && dispatch::hostiles().empty() && scene::attackers().empty() && !scene::fistfight() &&
         !arrestscene::busy(self);
}

// Somebody of yours who isn't in cuffs yet, right there: they come first.
bool handsNeeded(float within)
{
  const Ped t = contacts::interactionTarget();
  return scene::offering() || street::asking() || escort::busy(game::me()) || (t.valid() && game::distTo(t) < within && contacts::isStopped(t) && !contacts::inCustody(t));
}

std::string hintNow()
{
  if (!g_calm || game::inVehicle(game::me()))
    return "";
  const Spot* next = nullptr;
  float best = scenerules::kAround;
  for (const Spot& s : g_spots)
    if (!s.found && toYou(s.at) < best)
      best = toYou(s.at), next = &s;
  if (next && !g_lit)
    return g_haveTorch ? g_torchHeld ? "Evidence near you: switch on your flashlight" : "Evidence near you: take out your flashlight" : "Evidence near you: look over the scene";
  if (next)
    switch (scenerules::help(g_searched))
    {
    case scenerules::Help::Sweep: return "Evidence near you: shine your light over the ground";
    case scenerules::Help::Near: return core::fmt("Evidence within %s of you: shine your light over the ground", core::distance(scenerules::band(best)).c_str());
    case scenerules::Help::Side:
    {
      const Vector3 f = game::camForward(), me = game::pos(game::me());
      switch (scenerules::side(scenerules::clockwise(f.x, f.y, next->at.x - me.x, next->at.y - me.y)))
      {
      case scenerules::Side::Ahead: return "Evidence near you: look ahead of you";
      case scenerules::Side::Right: return "Evidence near you: look on your right";
      case scenerules::Side::Behind: return "Evidence near you: look behind you";
      case scenerules::Side::Left: return "Evidence near you: look on your left";
      }
    }
    }
  if (g_marked > 0)
    return g_marked == 1 ? std::string("Evidence marked: walk up to it and bag it") : core::fmt("%d pieces of evidence marked: walk up and bag them", g_marked);
  for (const Spot& s : g_spots)
    if (s.blip)
      return "What they threw away is marked on your map";
  return "";
}

void spots(double now)
{
  const bool calm = calmNow();
  if (calm != g_calm)
    g_calmSince = now;
  g_calm = calm;
  const Ped self = game::me();
  const bool onFoot = !game::inVehicle(self);
  g_haveTorch = g_torchHeld || youHave(kTorch);
  for (size_t i = 0; i < g_litter.size();)
    if (!game::exists(g_litter[i]) || (unseenAt(game::pos(g_litter[i])) && game::removeObject(g_litter[i])))
      g_litter.erase(g_litter.begin() + long(i));
    else
      ++i;
  int made = props();
  std::vector<std::pair<int, const char*>> gone;
  g_near = g_marked = g_all = 0;
  g_reach = 0;
  float nearest = 1e9f;
  const scenerules::Vec you = v(feet());
  for (Spot& s : g_spots)
  {
    if (s.origin == Origin::Weapon && s.thing.valid())
    {
      if (game::attached(s.thing))
      {
        gone.push_back({s.id, logOnly("somebody has it in their hand")});
        continue;
      }
      if (game::exists(s.thing))
        s.at = game::pos(s.thing);
      else
      {
        const bool yours = toYou(s.at) < 3.f && !s.had && youHave(s.weapon);
        core::log("evidence: the %s on the ground is GONE from the game, %.1f m from you%s", s.name.c_str(), toYou(s.at),
                  yours ? logOnly(": you have one now: it counts as bagged") : logOnly(": the place stays marked"));
        s.thing = Entity{};
        if (yours)
        {
          g_bag = Bagging{};
          g_bag.id = s.id; // (bagged where it is: in your hand already)
          g_bag.at = now;
        }
      }
    }
    const float d = toYou(s.at);
    s.awaySince = d > scenerules::kTooFar ? s.awaySince > 0 ? s.awaySince : now : 0;
    if (scenerules::over(now - s.born, s.kind == Kind::Gun, s.awaySince > 0 ? now - s.awaySince : 0.0) && s.clue < 0)
    {
      gone.push_back({s.id, s.awaySince > 0 ? logOnly("you've left") : logOnly("it has lain there long enough")});
      continue;
    }
    if (s.model && !s.asked && made < scenerules::kMostProps && d < 110.f && (s.happens || unseenAt(s.at)))
      ++made, makeProp(s);
    s.happens = s.happens && now - s.born < 1.0;
    // A gun at your feet is plain to see. The rest is small, and takes a light.
    if (!s.found && onFoot && game::exists(s.thing) && !s.ours && d < scenerules::kAtFeet + 1.f && calm && onScreen(s.at) &&
        scenerules::flat(you, v(s.at)) < scenerules::kAtFeet)
      found(s, logOnly("at your feet, plain to see"));
    if (s.found && scenerules::inReach(you, v(s.at)) && d < nearest)
      nearest = d, g_reach = s.id;
    if (d < 40.f)
      ++g_all;
    if (d < scenerules::kAround)
      ++(s.found ? g_marked : g_near);
    // Thrown away before your eyes, and the chase went on: you'll want to get back to it.
    const bool mark = s.origin == Origin::Thrown && s.seen && calm && d > scenerules::kAround;
    if (mark && !s.blip)
      s.blip = game::blipAdd(s.at, "blip_style_objective_minor", nullptr);
    else if (!mark && s.blip)
      game::blipRemove(s.blip);
  }
  for (const auto& g : gone)
    drop(g.first, g.second);
  if (g_near == 0)
    g_searched = 0;
  g_hint = hintNow();
}

void prompts(double now)
{
  if (!g_calm || g_bag.id != 0 || game::inVehicle(game::me()) || g_take.step != 0)
    return;
  if (const Spot* s = spot(g_reach); s && !handsNeeded(6.f))
  {
    prompt::offer(s->act, [] { bag(); });
    return;
  }
  // (Once for each scene, for as long as it takes to read: the status bar goes on saying it.)
  if (g_near == 0)
  {
    if (g_all == 0)
      g_offered = 0, g_offeredFor = 0;
    if (g_torchHeld && g_ours && g_awayUntil == 0)
      g_awayUntil = now + 15.0;
    if (g_torchHeld && g_ours && now < g_awayUntil && !handsNeeded(20.f))
      prompt::offer("Put your flashlight away", [] { takeLight(); });
    return;
  }
  g_awayUntil = 0;
  if (g_near > g_offeredFor)
    g_offeredFor = g_near, g_offered = std::min(g_offered, 10.0);
  if (!g_haveTorch && now - g_calmSince > 2.0 && !handsNeeded(20.f) && closeBy() > 0) // (on a call cases.cpp has offered it already)
    prompt::offer("Look over the scene", [] { lookAround(); });
  const Ped t = contacts::interactionTarget();
  if (g_lit || now - g_calmSince < 2.0 || g_offered > 25.0 || !g_haveTorch || handsNeeded(20.f) || (t.valid() && game::distTo(t) < 6.f) || !canLight())
    return;
  g_offered += now - g_offeredAt < 0.25 ? now - g_offeredAt : 0.0;
  g_offeredAt = now;
  prompt::offer(g_torchHeld ? "Switch on your flashlight" : "Take out your flashlight", [] { light(true); });
}

void draw()
{
  if (!g_calm || g_spots.empty() || curtain::aside() || ui::isOpen() || shiftscreen::up() || repair::up() || input::screenTaken() || mdt::up() ||
      game::inVehicle(game::me()))
    return;
  std::vector<std::pair<float, const Spot*>> shown;
  for (const Spot& s : g_spots)
    if (s.found)
      if (const float d = toYou(s.at); d < scenerules::kShown)
        shown.push_back({d, &s});
  std::sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (shown.size() > 5)
    shown.resize(5);
  for (auto it = shown.rbegin(); it != shown.rend(); ++it) // (the nearest on top)
  {
    float x = 0, y = 0;
    Vector3 at = it->second->at;
    at.z += 0.28f;
    if (!game::screenPos(at, &x, &y))
      continue;
    ui::Plate p;
    p.name = it->first < scenerules::kNamed ? it->second->name : std::string("Evidence");
    p.sub = core::distance(it->first);
    p.accent = 0xFFC43DFF;
    p.distance = it->first;
    p.focus = it->second->id == g_reach;
    ui::nameplate(x, y, p);
  }
}

void wipe()
{
  bagEnd();
  if (g_clipAsked)
    anim::drop(core::joaat(kPickUp));
  g_clipAsked = false;
  for (Spot& s : g_spots)
  {
    game::blipRemove(s.blip);
    if (!game::exists(s.thing))
      continue;
    if (s.ours)
      g_litter.push_back(s.thing);
    else
      guard(s.thing, false), game::release(s.thing);
  }
  for (Entity& e : g_litter) // (nothing vanishes before your eyes: what you can see is left to the game)
    if (!unseenAt(game::pos(e)) || !game::removeObject(e))
      game::release(e);
  ++g_gen; // (a prop still being made is thrown out again)
  g_spots.clear();
  g_litter.clear();
  g_men.clear();
  g_rounds.clear();
  g_toLay.clear();
  g_serial = 0;
  g_touch = g_calm = g_lit = g_any = g_ours = false;
  g_near = g_marked = g_all = g_reach = 0;
  g_searched = g_offered = g_awayUntil = 0;
  g_offeredFor = 0;
  g_nextPeople = g_nextAround = g_nextPlace = g_nextSpots = g_nextBeam = g_beamAt = 0;
  g_take = Take{};
  g_hint.clear();
}
} // namespace

void dropped(const Ped& who, uint32_t weapon, Kind kind, const Entity& thing)
{
  if (!evidence::on() || kind == Kind::Item || !watched(who))
    return;
  bool fired = false;
  for (Man& m : g_men)
    if (m.who == who)
    {
      fired = m.fired && m.weapon == weapon;
      if (m.weapon == weapon)
        m.done = true;
    }
  g_any = true;
  weaponDown(who, weapon, kind, fired, false, thing, game::pos(who), logOnly("dropped on your order, or giving up"));
}

bool lightOn()
{
  return g_lit;
}

bool lightInHand()
{
  int point = 0;
  Entity thing;
  return handsup::holding(game::me(), &point, &thing) == kTorch;
}

bool canLight()
{
  const Ped self = game::me();
  return game::exists(self) && !game::dead(self) && !game::inVehicle(self) && !game::ragdoll(self) && !arrestscene::busy(self) && !escort::busy(self) &&
         !scene::fistfight() && !holster::busy() && (youHave(kTorch) || lightInHand());
}

void light(bool out)
{
  const Ped self = game::me();
  const bool held = lightInHand();
  if (!out)
  {
    if (!held)
      return core::notify("Your flashlight is away already.");
    core::log("evidence: LIGHT: put away");
    radio::sfx(radio::Sfx::Back);
    g_ours = false;
    return holster::emptyHands(self);
  }
  if (held)
  {
    int point = 0;
    Entity thing;
    handsup::holding(self, &point, &thing);
    if (game::exists(thing) && !saysOn(thing) && game::has(kSetLight))
      vh::invoke<void>(kSetLight, thing, TRUE);
    core::log("evidence: LIGHT: switched on in your hand: the game says %s", game::exists(thing) && saysOn(thing) ? "on" : "off");
    return radio::sfx(radio::Sfx::Open);
  }
  if (!canLight())
    return core::notify(game::inVehicle(self) ? "Get out of your car to use your flashlight."
                        : youHave(kTorch)     ? "Your hands are full."
                                              : "You don't have a flashlight with you: your station's armory has one.");
  if (g_take.step != 0)
    return;
  core::log("evidence: LIGHT: you ask for the flashlight");
  radio::sfx(radio::Sfx::Open);
  WEAPON::SET_CURRENT_PED_WEAPON(self, kTorch, FALSE, 0, FALSE, FALSE, 0);
  g_take = {1, core::now() + 1.0};
}

void takeLight()
{
  light(!lightInHand());
}

int left()
{
  return g_all;
}

std::string hint()
{
  return g_hint;
}

bool canBag()
{
  return g_calm && g_bag.id == 0 && spot(g_reach) != nullptr;
}

void bag()
{
  if (!evidence::on())
    return core::notify("You only collect evidence in career mode.");
  if (g_bag.id != 0)
    return;
  Spot* s = spot(g_reach);
  if (!s)
    return core::notify(g_marked ? "Walk up to the evidence first." : "There's nothing to bag here.");
  if (!g_calm)
    return core::notify("Not now: it isn't safe yet.");
  begin(*s);
}

// How near a call's own thing has to be. (With no flashlight there's no other way to it: all of the scene then.)
float clueReach()
{
  return g_haveTorch ? 8.f : 17.f;
}

int closeBy()
{
  if (!evidence::on())
    return 0;
  return int(std::count_if(g_spots.begin(), g_spots.end(), [](const Spot& s) { return !s.found && toYou(s.at) <= (s.clue >= 0 ? clueReach() : scenerules::kClose); }));
}

int lookedOver()
{
  int n = 0;
  Spot* clue = nullptr;
  for (Spot& s : g_spots)
    if (s.clue >= 0)
    {
      if (toYou(s.at) <= clueReach() && (!clue || toYou(s.at) < toYou(clue->at)))
        clue = &s;
    }
    else if (!s.found && toYou(s.at) <= scenerules::kClose)
      ++n, found(s, logOnly("you looked round"));
  if (clue)
  {
    ++n;
    take(*clue, logOnly("you looked round"));
  }
  else if (!g_rounds.empty() && g_serial != 0)
  {
    ++n;
    const int c = g_rounds.front().clue;
    g_rounds.erase(g_rounds.begin());
    cases::foundAtScene(g_serial, c);
  }
  if (n == 0 && (g_serial == 0 || !g_toLay.empty()))
    return -1;
  return n;
}

void lookAround()
{
  if (lookedOver() <= 0)
    core::notify(canLight() ? "Nothing right here. Look further around with your flashlight." : "Nothing right here. Look further around.");
}

bool offersLook()
{
  if (!evidence::on())
    return true;
  if (g_bag.id != 0 || spot(g_reach))
    return false;
  if (g_lit)
    return g_searched >= scenerules::kHelpNear || g_near == 0;
  return !g_haveTorch || g_near == 0 || g_offered > 25.0;
}

void tick(double now)
{
  if (!evidence::on() || !game::exists(game::me()))
  {
    if (g_any)
    {
      core::log("evidence: off (off duty, or not in career mode): %d things are let go of", int(g_spots.size()));
      wipe();
    }
    taking(now); // (asked for by voice: that needs no career)
    return;
  }
  g_any = true;
  shots(now);
  if (now >= g_nextPeople)
    g_nextPeople = now + 0.2, people(now);
  if (now >= g_nextPlace)
    g_nextPlace = now + 0.5, place();
  if (now >= g_nextSpots)
    g_nextSpots = now + 0.25, spots(now);
  if (now >= g_nextBeam)
    g_nextBeam = now + scenerules::kLook, beam(now);
  taking(now);
  bagging(now);
  prompts(now);
  draw();
}

void clear()
{
  wipe();
}

void reload()
{
  clear();
}
} // namespace evidencescene
