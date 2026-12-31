// The light wash: red and blue light thrown onto the street, the buildings and the cars beside police cars with
// their lights on, yours and the units near you, as real emergency lights do at night; and the factory flash
// pattern for each stage of your own car (lights only, lights and siren).
//
// Adapted from VIbrant by Proper (https://github.com/properrrr/VIbrant, GPL-3.0): the two emitters beyond each side
// of the body, placed from the model's own size, the colours, the continuous alternating flash, the intensity and
// range, the nearby units' wash and the factory pattern request a moment after a stage settles (VIbrant in turn took
// the pattern hashes and the availability check from ViceNativeELS, MIT, licenses/ViceNativeELS-LICENSE.txt).
// VIbrant hooks the game itself; here the same is done with the game's natives through ViceHook. Its code patch for
// the horn branch is not used.
#include "fleet.h"
#include "police.h"

#include <algorithm>
#include <cmath>

namespace wash
{
bool enabled = true; // lpdfr.ini light_wash
bool nearby = true;  // lpdfr.ini light_wash_units: the units around you too

namespace
{
constexpr uint64_t kDrawLight = 0xF206D80B2D261FB3ull; // DRAW_LIGHT_WITH_RANGE(pos, r, g, b, range, intensity)
constexpr uint64_t kPatternAvailable = 0xFC9D0AD97D30A03Cull; // (vehicle, pattern hash)
constexpr uint64_t kSetPattern = 0x23E82748BCEE97B8ull;       // (vehicle, pattern, 0, 0)
constexpr uint32_t kPatterns[5] = {0, 0x4033CB99u, 0xD3E033B7u, 0x30A142F2u, 0x4B149EA1u};

int g_intensity = 800; // percent (VIbrant's default)
float g_range = 38.f, g_unitRange = 32.f;
int g_lightsOnlyPattern = 2; // factory pattern for lights only (0: the game's own); Code 3 is always 1
bool g_loaded = false;

struct Box
{
  uint64_t model = 0;
  Vector3 lo{}, hi{};
};
std::vector<Box> g_boxes; // model sizes, read once each

bool boxOf(const Vehicle& v, Box* out)
{
  const uint64_t m = game::model(v);
  for (const Box& b : g_boxes)
    if (b.model == m)
      return *out = b, true;
  Box b;
  b.model = m;
  if (!game::modelBox(v, &b.lo, &b.hi) || b.hi.x - b.lo.x < 0.5f || b.hi.x - b.lo.x > 6.f)
    return false;
  if (g_boxes.size() > 32)
    g_boxes.erase(g_boxes.begin());
  g_boxes.push_back(b);
  *out = b;
  return true;
}

// One car's wash for this frame. VIbrant's layout: on each side, beyond the body (1.5 m off it, more for a wide
// car), at the roof's height; two emitters along the car when it's close, one at its middle further off.
void washCar(const Vehicle& v, double now, float range, bool two)
{
  Box b;
  if (!boxOf(v, &b))
    return;
  // Continuous alternating red and blue, 330 ms each (VIbrant's pattern 7, no dark gap), its own clock per car.
  const uint32_t phase = uint32_t(now * 1000.0 + double((v.b >> 4) & 0x3FF)) % 660u;
  const bool red = phase < 330u;
  const float side = red ? -1.f : 1.f, edge = red ? b.lo.x : b.hi.x;
  const float halfWidth = (b.hi.x - b.lo.x) * 0.5f, halfLen = (b.hi.y - b.lo.y) * 0.5f;
  const float x = edge + side * (1.5f + halfWidth * 1.6f * 0.32f);
  const float cy = (b.lo.y + b.hi.y) * 0.5f, y = halfLen * 0.55f * 1.25f, z = b.hi.z + 0.08f;
  // Blue a touch brighter, as it reads darker; capped at 1200 %.
  const float base = float(std::min(1200, red ? g_intensity : g_intensity * 104 / 100)) / 100.f;
  const int r = red ? 255 : 12, g = 18, bl = red ? 12 : 255;
  auto lamp = [&](float ly, float intensity) {
    const Vector3 at = game::offset(v, x, ly, z);
    vh::invoke<void>(kDrawLight, at, int32_t(r), int32_t(g), int32_t(bl), range, intensity);
  };
  if (two)
  {
    lamp(cy + y, base * 0.5f);
    lamp(cy - y, base * 0.5f);
  }
  else
    lamp(cy, base);
}

// The police cars with their lights on around you: looked for every 3/4 s, at most 4 besides yours.
std::vector<Vehicle> g_units;
Vehicle g_mine; // the emergency car you drove last (the light bar module only knows it while you're in it)
double g_nextScan = 0;
struct Known
{
  Vehicle v;
  bool police = false;
  double until = 0;
};
std::vector<Known> g_known; // which cars are emergency vehicles, remembered for 2 s (VIbrant's memo)

bool policeCar(const Vehicle& v, double now)
{
  for (Known& k : g_known)
    if (k.v == v && now < k.until)
      return k.police;
  const bool police = elights::lightBar(v) == 1;
  g_known.erase(std::remove_if(g_known.begin(), g_known.end(), [&](const Known& k) { return now >= k.until; }),
                g_known.end());
  if (g_known.size() < 128)
    g_known.push_back({v, police, now + 2.0});
  return police;
}

void scan(double now, const Vehicle& mine)
{
  g_units.clear();
  if (!nearby)
    return;
  std::vector<std::pair<float, Vehicle>> found;
  for (const Vehicle& v : game::nearbyVehicles(80.f, 96))
  {
    if (v == mine || !game::sirenOn(v) || !policeCar(v, now) || fleet::held(v)) // (held: out of sight while it's built)
      continue;
    found.push_back({game::distTo(v), v});
  }
  std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (size_t i = 0; i < found.size() && i < 4; ++i)
    g_units.push_back(found[i].second);
}

// Your car's factory flash pattern for its stage, asked for once the stage has held a quarter of a second.
Vehicle g_patternCar;
int g_patternStage = -1;
double g_stageSince = 0;
bool g_patternDone = false;

void factoryPattern(const Vehicle& car, int stage, double now)
{
  if (!game::exists(car) || stage <= 0)
  {
    g_patternCar = Vehicle{}, g_patternStage = -1;
    return;
  }
  if (!(car == g_patternCar) || stage != g_patternStage)
  {
    g_patternCar = car, g_patternStage = stage, g_stageSince = now, g_patternDone = false;
    return;
  }
  if (g_patternDone || now - g_stageSince < 0.25)
    return;
  g_patternDone = true;
  const int p = stage == 2 ? 1 : g_lightsOnlyPattern;
  if (p < 1 || p > 4 || !game::has(kSetPattern))
    return;
  if (game::has(kPatternAvailable) &&
      !(vh::invoke<uint64_t>(kPatternAvailable, car, uint64_t(kPatterns[p])) & 0xFF))
  {
    core::log("wash: factory pattern %d isn't on this car: its own pattern stays", p);
    return;
  }
  vh::invoke<void>(kSetPattern, car, int32_t(p), int32_t(0), int32_t(0));
  core::log("wash: factory pattern %d for %s", p, stage == 2 ? "lights and siren" : "lights only");
}

void load()
{
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("light_wash", 1) != 0;
  nearby = ini.geti("light_wash_units", 1) != 0;
  g_intensity = std::max(0, std::min(1200, ini.geti("light_wash_intensity", 800)));
  g_range = float(std::max(5, std::min(80, ini.geti("light_wash_range", 38))));
  g_unitRange = float(std::max(5, std::min(80, ini.geti("light_wash_unit_range", 32))));
  g_lightsOnlyPattern = std::max(0, std::min(4, ini.geti("lights_only_pattern", 2)));
}
} // namespace

void tick(double now)
{
  if (!g_loaded)
    load();
  const Vehicle driven = lightbar::car();
  if (lightbar::active())
    factoryPattern(driven, lightbar::stage(), now);
  if (game::exists(driven))
    g_mine = driven;
  else if (!game::exists(g_mine))
    g_mine = Vehicle{};
  const Vehicle mine = g_mine;
  if (!enabled || !game::has(kDrawLight))
    return;
  if (now >= g_nextScan)
  {
    g_nextScan = now + 0.75;
    scan(now, mine);
  }
  // Yours: lit, wherever you are (in it or beside it), two emitters along it.
  if (game::exists(mine) && game::sirenOn(mine) && game::distTo(mine) < 120.f)
    washCar(mine, now, g_range, true);
  // The units near you: two emitters within 25 m, one beyond.
  for (const Vehicle& v : g_units)
    if (game::exists(v) && game::sirenOn(v))
      washCar(v, now, g_unitRange, game::distTo(v) < 25.f);
}

void reload()
{
  g_loaded = false;
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("light_wash", enabled ? 1 : 0);
  ini.seti("light_wash_units", nearby ? 1 : 0);
  ini.save(core::iniPath());
}
} // namespace wash
