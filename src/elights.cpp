// Emergency lights on cars an AI drives (backup, EMS, transport, tow).
//
// Why: a police car's light bar only shows when its emergency component has a light pattern's flag on. The AI
// locks the flags it sets (+0x28), and _SET_VEHICLE_SPECIAL_LIGHTS can't change a locked one: the siren reads on
// but the bar stays dark. The locked flags are turned off one by one through the game's own flag call with the
// player's say (which unlocks them), then the lights go on again with _SET_VEHICLE_SPECIAL_LIGHTS.
//
// The component reading and the unlock are ported from ViceNativeELS by paulohenriquekavasouza (MIT License,
// https://github.com/paulohenriquekavasouza/vicenativeels; licenses/ViceNativeELS-LICENSE.txt). They use fixed
// addresses of game build 1.0.2.1 (PE stamp 1794606036): on any other build, or when the code there doesn't look
// like code, nothing is called.
#include "police.h"

#include <cstring>

namespace elights
{
namespace
{
constexpr uint32_t kBuild = 1794606036u;
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kHandleToEntity = 0x140d35050; // (const Vehicle*) -> entity
constexpr uint64_t kEmergencyOf = 0x144e9dbe0;    // (entity +0x9c) -> emergency component
constexpr uint64_t kSetFlag = 0x14006c4f0;        // (comp, &hash, reason, on, player, unlock, 0, 0, request, override)
constexpr uint64_t kSpecialLights = 0x1B9107B9A2DDFF65ull; // _SET_VEHICLE_SPECIAL_LIGHTS
constexpr uint64_t kPattern = 0x23E82748BCEE97B8ull;       // the light pattern (v, n, 0, 0)

// The light pattern flags' hashes (pattern 1 to 5, from the game's pattern table).
constexpr uint32_t kPatterns[6] = {0, 0x4033CB99u, 0xD3E033B7u, 0x30A142F2u, 0x4B149EA1u, 0x27C96086u};

int g_state = 0; // 0 not checked, 1 usable, -1 not
uint64_t g_base = 0;

bool readable(uint64_t p, size_t n)
{
  // The emergency component and its light set sit in a few heap regions: remembered for a few seconds, so the
  // lights check each second costs no VirtualQuery most of the time.
  static uint64_t s_lo[8] = {}, s_hi[8] = {};
  static int s_next = 0;
  static double s_at = 0;
  const double now = core::now();
  if (now - s_at > 5.0)
  {
    for (int i = 0; i < 8; ++i)
      s_lo[i] = s_hi[i] = 0;
    s_at = now;
  }
  for (int i = 0; i < 8; ++i)
    if (p >= s_lo[i] && p + n <= s_hi[i])
      return true;
  if (p >= 0x10000 && p + n >= p)
  {
    MEMORY_BASIC_INFORMATION one;
    if (VirtualQuery(reinterpret_cast<void*>(p), &one, sizeof(one)) && one.State == MEM_COMMIT &&
        !(one.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (one.Protect & 0xEE))
    {
      const uint64_t lo = reinterpret_cast<uint64_t>(one.BaseAddress), hi = lo + one.RegionSize;
      s_lo[s_next] = lo, s_hi[s_next] = hi, s_next = (s_next + 1) % 8;
      if (p + n <= hi)
        return true;
    }
  }
  if (p < 0x10000 || p + n < p)
    return false;
  MEMORY_BASIC_INFORMATION mi;
  for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
    if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
      return false;
  return true;
}

bool executable(uint64_t p)
{
  MEMORY_BASIC_INFORMATION mi;
  return VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi)) && mi.State == MEM_COMMIT &&
         (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

uint64_t at(uint64_t va)
{
  return g_base + (va - 0x140000000ull);
}

bool usable()
{
  if (g_state)
    return g_state > 0;
  g_state = -1;
  g_base = reinterpret_cast<uint64_t>(getGameBase());
  uint32_t pe = 0, stamp = 0, size = 0;
  if (!g_base || !readable(g_base + 0x3C, 4))
    return false;
  std::memcpy(&pe, reinterpret_cast<void*>(g_base + 0x3C), 4);
  if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60))
    return false;
  std::memcpy(&stamp, reinterpret_cast<void*>(g_base + pe + 8), 4);
  std::memcpy(&size, reinterpret_cast<void*>(g_base + pe + 0x18 + 0x38), 4);
  if (stamp != kBuild || size != kImageSize)
  {
    core::log("lights: AI light fix off (only game build 1.0.2.1 is known)");
    return false;
  }
  // Each function: in executable memory, and not padding.
  for (uint64_t f : {kHandleToEntity, kEmergencyOf, kSetFlag})
  {
    const uint64_t p = at(f);
    uint8_t b[12] = {};
    if (!executable(p) || !readable(p, sizeof(b)))
    {
      core::log("lights: AI light fix off (%llX isn't code)", (unsigned long long)f);
      return false;
    }
    std::memcpy(b, reinterpret_cast<void*>(p), sizeof(b));
    if (b[0] == 0xCC || b[0] == 0x00)
    {
      core::log("lights: AI light fix off (%llX is padding)", (unsigned long long)f);
      return false;
    }
    core::log("lights: %llX starts %02X %02X %02X %02X %02X %02X %02X %02X", (unsigned long long)f, b[0], b[1], b[2],
              b[3], b[4], b[5], b[6], b[7]);
  }
  g_state = 1;
  return true;
}

char* emergencyOf(const Vehicle& v)
{
  if (!usable() || !game::exists(v))
    return nullptr;
  alignas(16) Vehicle cell = v;
  char* e = reinterpret_cast<char* (*)(const Vehicle*)>(at(kHandleToEntity))(&cell);
  if (!e || !readable(reinterpret_cast<uint64_t>(e) + 0x9c, 4))
    return nullptr;
  char* comp = reinterpret_cast<char* (*)(unsigned)>(at(kEmergencyOf))(*reinterpret_cast<unsigned*>(e + 0x9c));
  return comp && readable(reinterpret_cast<uint64_t>(comp), 0x78) ? comp : nullptr;
}

// The car's light flags: +0x20 the bits on now, +0x28 the locked ones, +0x6C the count and +0x70 the entries
// (0x28 bytes each: +0 the bits the flag brings along, +8 its definition with the hash at +0x10, +0x24 its bit).
struct LightSet
{
  char* e = nullptr;
  unsigned n = 0;
  char* set = nullptr;
  unsigned long long mask = 0; // every bit a pattern brings along
  unsigned long long on() const { return e ? *reinterpret_cast<unsigned long long*>(e + 0x20) : 0; }
  unsigned long long locks() const { return e ? *reinterpret_cast<unsigned long long*>(e + 0x28) : 0; }
  const char* def(unsigned i) const { return *reinterpret_cast<char* const*>(set + i * 0x28 + 8); }
};

LightSet lightSet(const Vehicle& v)
{
  LightSet l;
  l.e = emergencyOf(v);
  if (!l.e)
    return l;
  l.n = std::min(*reinterpret_cast<unsigned*>(l.e + 0x6c), 64u);
  l.set = *reinterpret_cast<char**>(l.e + 0x70);
  if (!l.set || !readable(reinterpret_cast<uint64_t>(l.set), size_t(l.n) * 0x28))
  {
    l.n = 0;
    return l;
  }
  for (unsigned i = 0; i < l.n; ++i)
  {
    const char* d = l.def(i);
    if (!d || !readable(reinterpret_cast<uint64_t>(d) + 0x10, 4))
      continue;
    for (int p = 1; p <= 5; ++p)
      if (*reinterpret_cast<const unsigned*>(d + 0x10) == kPatterns[p])
        l.mask |= *reinterpret_cast<unsigned long long*>(l.set + i * 0x28);
  }
  l.mask &= ~(1ull << 5); // on in every lights-off reading of every car: not a light
  return l;
}

// The flags the AI left on or locked go off, each as itself, with the player's say (unlocked).
void unlock(const LightSet& l)
{
  const unsigned long long stuck = (l.on() | l.locks()) & l.mask;
  if (!stuck)
    return;
  for (unsigned i = 0; i < l.n; ++i)
  {
    const char* it = l.set + i * 0x28;
    const unsigned bit = static_cast<unsigned char>(it[0x24]);
    const char* d = l.def(i);
    if (!d || bit > 63 || !((stuck >> bit) & 1) || !readable(reinterpret_cast<uint64_t>(d) + 0x10, 4))
      continue;
    alignas(16) char request[0x80] = {};
    reinterpret_cast<void (*)(char*, const unsigned*, unsigned char, bool, bool, bool, int, int, char*, bool)>(
        at(kSetFlag))(l.e, reinterpret_cast<const unsigned*>(d + 0x10), 3, false, true, false, 0, 0, request, true);
  }
}

struct Tracked
{
  Vehicle v;
  int tries = 0;
  bool logged = false;
};
std::vector<Tracked> g_cars;
} // namespace

bool ensureLit(const Vehicle& v);

namespace
{
std::vector<Vehicle> g_keep; // cars whose lights stay on (Code 3 units)
double g_next = 0;
}

void keep(const Vehicle& v, bool on)
{
  g_keep.erase(std::remove_if(g_keep.begin(), g_keep.end(), [&](const Vehicle& k) { return k == v || !game::exists(k); }),
               g_keep.end());
  if (on && game::exists(v))
    g_keep.push_back(v);
}

// Emergency lights drawn into the world each frame on Code 3 units near you (DRAW_LIGHT_WITH_RANGE: red and blue
// light that flashes on the car and the street around it, as TenEight does it), whatever the car's own parts show.
// lpdfr.ini drawn_unit_lights = 0 turns it off.
void drawLights(const Vehicle& v, double now)
{
  constexpr uint64_t kDrawLight = 0xF206D80B2D261FB3ull; // DRAW_LIGHT_WITH_RANGE(pos, r, g, b, range, intensity)
  if (!game::has(kDrawLight) || game::distTo(v) > 180.f)
    return;
  // Left red, right blue: a double flash on each side in turn (8 steps of 75 ms).
  const int step = int(now * 1000.0 / 75.0) % 8;
  const bool left = step == 0 || step == 2, right = step == 4 || step == 6;
  auto light = [&](float x, float y, float z, bool red, float range, float bright) {
    const Vector3 at = game::offset(v, x, y, z);
    vh::invoke<void>(kDrawLight, at, int32_t(red ? 255 : 30), int32_t(red ? 25 : 70), int32_t(red ? 20 : 255), range,
                     bright);
  };
  if (left)
  {
    light(-0.55f, 0.4f, 1.05f, true, 14.f, 7.f);  // windscreen / roof, front left
    light(-0.5f, 2.3f, 0.2f, true, 12.f, 6.f);    // grille
    light(-0.6f, -2.4f, 0.5f, true, 10.f, 5.f);   // rear
  }
  if (right)
  {
    light(0.55f, 0.4f, 1.05f, false, 14.f, 7.f);
    light(0.5f, 2.3f, 0.2f, false, 12.f, 6.f);
    light(0.6f, -2.4f, 0.5f, false, 10.f, 5.f);
  }
}

int g_drawn = -1; // lpdfr.ini drawn_unit_lights, read once
std::vector<Vehicle> g_ownLights; // kept cars whose own light set has a pattern
void forgetWatched();
int lightBar(const Vehicle& v);
void watchTick(double now);

void tick(double now)
{
  watchTick(now);
  if (g_keep.empty())
    return;
  if (g_drawn < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_drawn = ini.geti("drawn_unit_lights", 1) != 0 ? 1 : 0;
  }
  // Drawn only on a car with no light set of its own (its lights would be the real ones, and drawn ones beside
  // them looked off): checked each second.
  if (g_drawn)
    for (const Vehicle& v : g_keep)
      if (game::exists(v) && std::find(g_ownLights.begin(), g_ownLights.end(), v) == g_ownLights.end())
        drawLights(v, now);
  if (now < g_next)
    return;
  g_next = now + 1.0;
  for (const Vehicle& v : g_keep)
    if (game::exists(v))
    {
      ensureLit(v);
      const bool own = lightBar(v) == 1;
      const bool listed = std::find(g_ownLights.begin(), g_ownLights.end(), v) != g_ownLights.end();
      if (own && !listed)
        g_ownLights.push_back(v);
      else if (!own && listed)
        g_ownLights.erase(std::remove(g_ownLights.begin(), g_ownLights.end(), v), g_ownLights.end());
    }
}

void clear()
{
  g_keep.clear();
  g_cars.clear();
  forgetWatched();
}

int lightBar(const Vehicle& v)
{
  const LightSet l = lightSet(v);
  if (!l.e)
    return -1;
  return l.mask != 0 ? 1 : 0;
}

bool lit(const Vehicle& v)
{
  const LightSet l = lightSet(v);
  return (l.on() & l.mask) != 0;
}

bool ensureLit(const Vehicle& v)
{
  if (!game::exists(v) || !game::has(kSpecialLights))
    return false;
  auto it = std::find_if(g_cars.begin(), g_cars.end(), [&](const Tracked& t) { return t.v == v; });
  if (it == g_cars.end())
  {
    g_cars.erase(std::remove_if(g_cars.begin(), g_cars.end(), [](const Tracked& t) { return !game::exists(t.v); }),
                 g_cars.end());
    g_cars.push_back({v});
    it = g_cars.end() - 1;
  }
  const LightSet before = lightSet(v);
  if (!before.e)
  {
    // Not readable here (another build): the plain switch only.
    vh::invoke<void>(kSpecialLights, v, TRUE);
    return false;
  }
  if (before.mask == 0)
  {
    // No pattern in the car's light set: it has no light bar (yet: a preset's parts still going on).
    if (!it->logged && ++it->tries > 5)
    {
      it->logged = true;
      core::log("lights: %s has no light pattern in its light set (%u entries): no light bar on this car",
                game::ref(v).c_str(), before.n);
    }
    return false;
  }
  if (before.on() & before.mask)
    return true;
  const unsigned long long locks = before.locks() & before.mask;
  unlock(before);
  vh::invoke<void>(kSpecialLights, v, TRUE);
  const LightSet after = lightSet(v);
  const bool ok = (after.on() & after.mask) != 0;
  if (!it->logged || ok != (it->tries >= 0))
    core::log("lights: %s was dark (locks %016llX): lit %d (bits now %016llX)", game::ref(v).c_str(), locks, ok ? 1 : 0,
              after.on() & after.mask);
  it->logged = true;
  it->tries = ok ? 0 : -1;
  return ok;
}
// ---- The car's own lights (headlights) ----
// Read from the game's code (build 1.0.2.1) and its vehicle data. A car's lights are flags in the same component as
// the light bar's patterns, named by the light channels of the game's data: Nighttime C6A2C4F2 is the low beams (the
// chassis part's light set has the lamps for it), HighBeam E3A0BAC9, "Lights Off" 964DEABD, Daytime 3EDD8F5C and
// "Parking Lights" 82C20DEF. The switch is the low three bits of the component's byte +0x60: 0 automatic (the game
// picks day or night each frame while the ignition is on, 0x04EC17D0), 1 off, 2 on, 3 parking lights. Everything that
// moves the switch goes through 0x04EC4230 (component, who, switch, 0, 0), which sets the four flags with the flag
// call above: the player's own switch (0x05D96750, who = 3: the only one that takes a flag's lock off), the
// automatic update (who = 10) and the script native 4F5D183C846CFE99 (vehicle, switch, 0, 0; who = 4). A locked flag
// (+0x28) is left alone by everyone but the player (0x0006C4F0: the lock test, and the lock itself, at +0x28).
namespace
{
struct OwnLight
{
  uint32_t hash;
  const char* name;
};
constexpr OwnLight kOwnLights[] = {{0xC6A2C4F2u, "night"},   {0x3EDD8F5Cu, "day"},  {0x964DEABDu, "off"},
                                   {0x82C20DEFu, "parking"}, {0xE3A0BAC9u, "high"}, {0xDB343CA9u, "headlights"},
                                   {0x9A7EC23Cu, "fog"}};
constexpr uint64_t kLightSwitch = 0x4F5D183C846CFE99ull; // (vehicle, 0 automatic / 1 off / 2 on / 3 parking, 0, 0)

// The place of a flag in the car's light set, -1 when the car hasn't got it.
int ownLight(const LightSet& l, uint32_t hash)
{
  for (unsigned i = 0; i < l.n; ++i)
  {
    const char* d = l.def(i);
    if (d && readable(reinterpret_cast<uint64_t>(d) + 0x10, 4) && *reinterpret_cast<const unsigned*>(d + 0x10) == hash)
      return int(i);
  }
  return -1;
}
} // namespace

int headlights(const Vehicle& v, std::string* text)
{
  const LightSet l = lightSet(v);
  if (!l.e)
  {
    if (text)
      *text = "can't be read here";
    return -1;
  }
  const unsigned char* b = reinterpret_cast<const unsigned char*>(l.e) + 0x60;
  const int sw = b[0] & 7;
  int key = sw;
  std::string flags, none;
  for (size_t k = 0; k < sizeof kOwnLights / sizeof kOwnLights[0]; ++k)
  {
    const int i = ownLight(l, kOwnLights[k].hash);
    const unsigned bit = i < 0 ? 64u : static_cast<unsigned char>(l.set[i * 0x28 + 0x24]);
    if (bit > 63)
    {
      none += std::string(" ") + kOwnLights[k].name;
      continue;
    }
    const bool on = (l.on() >> bit) & 1, locked = (l.locks() >> bit) & 1;
    flags += core::fmt(" %s[%u] %s%s", kOwnLights[k].name, bit, on ? "ON" : "off", locked ? " LOCKED" : "");
    if (k < 5)
      key |= (on ? 1 : 0) << (3 + k) | (locked ? 1 : 0) << (8 + k);
    if (k == 0)
      key |= 1 << 13; // the car has low beams at all
  }
  if (text)
  {
    static const char* const kSwitch[] = {"automatic", "off", "on", "parking lights"};
    const bool night = (key >> 3) & 1, high = (key >> 7) & 1;
    *text = core::fmt("switch %s, %s; %u light flags:%s%s%s", sw < 4 ? kSwitch[sw] : "?",
                      high ? "high beams lit" : night ? "low beams lit" : "dark", l.n, flags.c_str(),
                      none.empty() ? "" : "; not on this car:", none.c_str());
  }
  return key;
}

bool setHeadlights(const Vehicle& v, bool on, int* unlocked)
{
  if (unlocked)
    *unlocked = 0;
  if (!game::exists(v) || !game::has(kLightSwitch))
    return false;
  // A locked flag doesn't move for a script: the lock comes off first, with the player's say (as for the light bar).
  const LightSet l = lightSet(v);
  for (size_t k = 0; l.e && k < 4; ++k)
  {
    const int i = ownLight(l, kOwnLights[k].hash);
    const unsigned bit = i < 0 ? 64u : static_cast<unsigned char>(l.set[i * 0x28 + 0x24]);
    if (bit > 63 || !((l.locks() >> bit) & 1))
      continue;
    alignas(16) char request[0x80] = {};
    reinterpret_cast<void (*)(char*, const unsigned*, unsigned char, bool, bool, bool, int, int, char*, bool)>(
        at(kSetFlag))(l.e, reinterpret_cast<const unsigned*>(l.def(unsigned(i)) + 0x10), 3, false, true, false, 0, 0,
                      request, true);
    if (unlocked)
      ++*unlocked;
  }
  vh::invoke<void>(kLightSwitch, v, int32_t(on ? 2 : 1), int32_t(0), int32_t(0));
  return true;
}
// ---- A car's lights registered again ----
// Read from the game's code (build 1.0.2.1). A car's light flags (the table at +0x6C / +0x70 of the component above)
// are put there part by part: when a part is fitted, the animations of its light set are added, one entry a light
// channel (0x03D435D0 -> 0x05362830 -> 0x05362DC0; an entry is found by its channel, 0x0006BD30), and taken out again
// when the part comes off (0x03818960 -> 0x05DB0030 -> 0x03D40690). The headlights, the brake, reversing and indicator
// lights are channels of the chassis part's light set and of no other part. On a car LPDFR built, the table held the
// channels of the parts the police preset had added and nothing else (13 flags on a Highway Patrol Buffalo, 14 on a
// Vice City one: the count of their emergency parts' channels in the game's data; the chassis has 20 more): the
// parts the car already had when the preset came were not in it, the chassis among them, so the car had no
// headlights to switch on. The game has a routine that goes through every part on the car and adds the light set of
// each (0x03D40780: it's what the game runs after it takes an entry out, an entry that is there already is left
// alone). It is called here, on the car's light component, when the low beams aren't among the flags. Its first 31
// bytes and the first 24 of the routine it calls for each part are checked first, and it is never called again once
// a call leaves a car with fewer flags than before.
namespace
{
constexpr uint64_t kRegisterLights = 0x143d40780; // void (light component): every fitted part's light set, added
constexpr uint64_t kAddLightSet = 0x145362830;    // (light component, part, bool): what it calls for each part
constexpr uint64_t kLightsOn = 0x14763b94a;       // a byte the add tests first (0x053633E0): it must not be 0
constexpr uint32_t kLowBeams = 0xC6A2C4F2u, kHighBeams = 0xE3A0BAC9u, kBrake = 0x6D5BC0DCu;
const uint8_t kRegisterSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B,
                                0x41, 0x08, 0x48, 0x89, 0xCE, 0x48, 0x83, 0xE0, 0xF0, 0x8B, 0x88,
                                0x9C, 0x00, 0x00, 0x00, 0xE8, 0xB1, 0x79, 0x12, 0x01};
const uint8_t kAddLightSetSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                   0x48, 0x81, 0xEC, 0x98, 0x02, 0x00, 0x00, 0x48, 0x8D, 0x7C, 0x24, 0x58};
int g_register = 0; // 0 not checked, 1 usable, -1 not

bool canRegister()
{
  if (g_register)
    return g_register > 0;
  if (!usable())
    return false;
  g_register = -1;
  const auto is = [](uint64_t va, const uint8_t* sig, size_t n) {
    return executable(at(va)) && readable(at(va), n) && std::memcmp(reinterpret_cast<void*>(at(va)), sig, n) == 0;
  };
  if (!is(kRegisterLights, kRegisterSig, sizeof kRegisterSig) || !is(kAddLightSet, kAddLightSetSig, sizeof kAddLightSetSig))
  {
    core::log("lights: the game's light registration isn't what 1.0.2.1 has: a car's missing lights are left alone");
    return false;
  }
  g_register = 1;
  return true;
}

struct Watched
{
  Vehicle v;
  double made = 0, at = 0;
  int looks = 0;
  bool said = false;
  int flags0 = -1, low0 = -1; // the light flags and the low beams when the car was handed over (just dressed)
};
std::vector<Watched> g_watch;
} // namespace

void forgetWatched()
{
  g_watch.clear();
}

int registerLights(const Vehicle& v, std::string* text)
{
  std::string dummy;
  std::string& say = text ? *text : dummy;
  LightSet l = lightSet(v);
  if (!l.e)
  {
    say = "its light flags can't be read here";
    return -1;
  }
  if (ownLight(l, kLowBeams) >= 0)
  {
    say = core::fmt("%u light flags, the low beams among them", l.n);
    return 1;
  }
  const unsigned before = l.n;
  const char* why = nullptr;
  if (!canRegister())
    why = "the game's light registration can't be used here";
  else if (vparts::list(v).empty())
    why = "its parts can't be read";
  else if (!readable(at(kLightsOn), 1) || !*reinterpret_cast<const uint8_t*>(at(kLightsOn)))
    why = "the game's lights aren't up";
  if (why)
  {
    say = core::fmt("%u light flags and no low beams; %s", before, why);
    return 0;
  }
  reinterpret_cast<void (*)(char*)>(at(kRegisterLights))(l.e);
  l = lightSet(v);
  if (!l.e || l.n < before)
  {
    g_register = -1;
    core::log("lights: the game's light registration left %s with %u light flags (%u before): not used again",
              game::ref(v).c_str(), l.n, before);
  }
  const bool low = ownLight(l, kLowBeams) >= 0;
  say = core::fmt("%u light flags and no low beams: every part's lights registered again, now %u light flags, low "
                  "beams %s, high beams %s, brake lights %s",
                  before, l.n, low ? "yes" : "NO", ownLight(l, kHighBeams) >= 0 ? "yes" : "NO",
                  ownLight(l, kBrake) >= 0 ? "yes" : "NO");
  return low ? 1 : 0;
}

void watch(const Vehicle& v)
{
  if (!game::exists(v) ||
      std::any_of(g_watch.begin(), g_watch.end(), [&](const Watched& w) { return w.v == v; }))
    return;
  Watched w;
  w.v = v;
  w.made = core::now();
  w.at = w.made + 1.5;
  const LightSet l = lightSet(v);
  if (l.e)
    w.flags0 = int(l.n), w.low0 = ownLight(l, kLowBeams) >= 0 ? 1 : 0;
  g_watch.push_back(w);
}

// Each car LPDFR built is looked at 1.5, 4, 8 and 15 s after it was made (its parts go on over the first seconds):
// one line says whether the low beams are among its light flags (and how the flags were in the frame the car was
// dressed, the preset just given), and one more each time they had to be registered.
void watchTick(double now)
{
  static const double kNext[] = {2.5, 4.0, 7.0};
  for (size_t i = 0; i < g_watch.size();)
  {
    Watched& w = g_watch[i];
    if (!game::exists(w.v))
    {
      g_watch.erase(g_watch.begin() + long(i));
      continue;
    }
    if (now < w.at)
    {
      ++i;
      continue;
    }
    const LightSet l = lightSet(w.v);
    const bool had = l.e && ownLight(l, kLowBeams) >= 0;
    std::string text;
    const int r = registerLights(w.v, &text);
    if (!had || !w.said)
      core::log("headlights: %s, %.1f s after it was made: %s%s", game::ref(w.v).c_str(), now - w.made, text.c_str(),
                w.said || w.flags0 < 0 ? ""
                                       : core::fmt(" (%d light flags %s the low beams in the frame it was dressed)",
                                                   w.flags0, w.low0 ? "with" : "without")
                                             .c_str());
    w.said = true;
    if (r < 0 || (!had && r == 0) || w.looks >= 3)
    {
      g_watch.erase(g_watch.begin() + long(i));
      continue;
    }
    w.at = now + kNext[w.looks++];
    ++i;
  }
}
} // namespace elights
