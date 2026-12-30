// License plates: what is really on the plate of a car in the street. The game's scripts can't ask for it, ViceHook can
// (vehiclePlateGet, 0.21 and later). Dispatch, the plate reader, the MDT and the plate on your screen all take it from
// here. Under an older ViceHook a car gets a plate made up from what it is, always the same one.
#include "plates.h"
#include "cards.h"
#include "platetext.h"

#include <deque>

namespace plates
{
namespace
{
using GetFn = BOOL (*)(Vehicle, char*, int);

GetFn g_get = nullptr;
bool g_looked = false, g_answered = false;
int g_silent = 0; // times in a row it had nothing to say, before it ever answered

struct Known
{
  Vehicle car;
  std::string text;
};
std::deque<Known> g_known; // the newest last

void look()
{
  if (g_looked)
    return;
  g_looked = true;
  const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");
  g_get = reinterpret_cast<GetFn>(GetProcAddress(hook, "vehiclePlateGet"));
  using FeatureFn = int (*)(const char*);
  const FeatureFn feature = reinterpret_cast<FeatureFn>(GetProcAddress(hook, "getHookFeature"));
  const int known = g_get && feature ? feature("vehiclePlateGet") : 1;
  if (!g_get)
    core::log("plates: made up, this ViceHook can't read the cars' own (0.21 and later can)");
  else if (known <= 0)
  {
    g_get = nullptr;
    core::log("plates: made up, ViceHook doesn't know how to read them in this version of the game (%d)", known);
  }
  else
    core::log("plates: read off the cars themselves");
}

// 1: read (into `text`), 0: not yet, -1: this ViceHook can't.
int ask(const Vehicle& v, std::string* text)
{
  look();
  if (!g_get)
    return -1;
  char raw[16] = {};
  if (!g_get(v, raw, int(sizeof(raw))))
  {
    if (!g_answered && ++g_silent == 200)
    {
      g_get = nullptr;
      core::log("plates: made up, ViceHook gets no answer for any car");
    }
    return 0;
  }
  g_answered = true;
  *text = platetext::tidy(raw);
  return 1;
}

Known* find(const Vehicle& v)
{
  for (auto it = g_known.rbegin(); it != g_known.rend(); ++it)
    if (it->car == v)
      return &*it;
  return nullptr;
}

// Everything about a plate that comes from which car it is. The same car always gets the same.
hud::PlateCard madeUp(const Vehicle& v)
{
  uint64_t s = core::mix64(core::mix64(v.a) ^ v.b ^ 0x91A7E5EDull);
  auto roll = [&](int n) {
    s = core::mix64(s + 0x9E3779B97F4A7C15ull);
    return int(s % uint64_t(n));
  };
  const char* const letters = "ABCDEFGHJKLMNPQRSTUVWXYZ";
  auto L = [&] { return std::string(1, letters[roll(24)]); };
  auto N = [&] { return std::string(1, char('0' + roll(10))); };
  static const char* const kCounties[] = {"VICE-DALE COUNTY", "VICE-DALE COUNTY", "LEONARD COUNTY", "KELLY COUNTY",
                                          "GRASSRIVERS COUNTY", "MOUNT KALAGA COUNTY"};
  static const char* const kMonths[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  hud::PlateCard pc;
  switch (roll(3))
  {
  case 0: pc.text = L() + L() + L() + " " + N() + L() + L(); break;
  case 1: pc.text = N() + N() + N() + " " + L() + L() + L(); break;
  default: pc.text = L() + N() + N() + " " + N() + L() + L(); break;
  }
  pc.county = kCounties[roll(6)];
  pc.month = kMonths[roll(12)];
  pc.year = roll(2); // (which of two)
  return pc;
}
} // namespace

// Which of the game's plate designs is on this car: a plate style is one of its parts.
std::string designOf(const Vehicle& v)
{
  uint32_t style = 0;
  int number = 0;
  if (!vparts::slotItem(v, 0x5F2AC772u, &style) || !cards::isStyle(style, &number))
    for (const uint32_t part : vparts::list(v))
      if (cards::isStyle(part, &number))
      {
        style = part;
        break;
      }
  const std::string name = cards::design(style);
  if (name == "Unknown" && number > 0)
    return core::fmt("plate-%d", number);
  return name;
}

std::string of(const Vehicle& v)
{
  std::string text;
  const int got = ask(v, &text);
  Known* k = find(v);
  if (got > 0)
  {
    if (k)
      k->text = text;
    else
    {
      g_known.push_back({v, text});
      if (g_known.size() > 400)
        g_known.pop_front();
      static int s_told = 0;
      if (s_told < 6)
      {
        ++s_told;
        core::log("plates: %s has \"%s\"", game::ref(v).c_str(), text.c_str());
      }
    }
    return text;
  }
  // (Far off, the game may have put its plate away: it's still the one it had.)
  return k ? k->text : madeUp(v).text;
}

bool waiting(const Vehicle& v)
{
  std::string text;
  return ask(v, &text) == 0 && !find(v);
}

hud::PlateCard card(const Vehicle& v, bool valid)
{
  hud::PlateCard pc = madeUp(v);
  pc.text = of(v);
  pc.expired = !valid;
  pc.year += pc.expired ? 2024 : 2027;
  return pc;
}
} // namespace plates
