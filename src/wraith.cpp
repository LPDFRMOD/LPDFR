// The Wraith ARS 2X look for the traffic radar and the plate reader: the radar of WolfKnight's FiveM script
// (https://github.com/WolfKnight98/wk_wars2x, MIT), with its panels, its displays and its sounds. wraithart.h draws the
// two panels into pictures, this puts them on the screen: at 1440 lines the size they have there, and in the same
// proportion on any other screen. What they show comes from radar.cpp and platereader.cpp.
//
// lpdfr.ini: radar_look = wraith (Settings, or the radio page), radar_size (percent, 40 to 160,
// for either look).
#include "wraith.h"
#include "police.h"
#include "radio.h"
#include "wraithart.h"

namespace wraith
{
int look = 0;
int size = 100;

namespace
{
using MakeFn = int (*)(const uint32_t*, int, int);
using SetFn = BOOL (*)(int, const uint32_t*, int, int);
MakeFn g_make = nullptr;
SetFn g_set = nullptr;
bool g_looked = false, g_loaded = false, g_told = false, g_failed = false;
int g_winW = 2560, g_winH = 1440;

template <typename Picture, typename State> struct Panel
{
  Picture picture;
  State shown;
  wraithart::Canvas canvas;
  int texture = -1, wide = 0;
  bool drawn = false;

  // Shows `now` at x, y, w by h (dots). FALSE: still being made, for the first time (at another size, the one before is
  // stretched until the new one is there).
  bool put(const State& now, int w, int h, int x, int y, Place* at)
  {
    at->x = float(x) / float(g_winW), at->y = float(y) / float(g_winH);
    at->w = float(w) / float(g_winW), at->h = float(h) / float(g_winH);
    if (w != wide)
    {
      wide = w;
      drawn = false;
      picture.begin(w);
    }
    if (!picture.ready())
    {
      picture.more();
      if (texture < 0)
        return false;
      drawImage(texture, at->x, at->y, at->w, at->h, 1.f);
      return true;
    }
    if (!drawn || !(shown == now))
    {
      picture.draw(now, canvas);
      shown = now;
      if (texture < 0)
        texture = g_make(canvas.px.data(), canvas.w, canvas.h);
      else
        g_set(texture, canvas.px.data(), canvas.w, canvas.h);
      if (texture < 0)
      {
        g_failed = true;
        core::log("wraith: ViceHook made no picture of %d x %d: LPDFR's own look instead", canvas.w, canvas.h);
        return false;
      }
      if (!drawn)
        core::log("wraith: drawing %d x %d on a screen of %d x %d", canvas.w, canvas.h, g_winW, g_winH);
      drawn = true;
    }
    at->h = float(canvas.h) / float(g_winH);
    drawImage(texture, at->x, at->y, at->w, at->h, 1.f);
    return true;
  }
};
Panel<wraithart::RadarPicture, wraithart::Radar> g_radar;
Panel<wraithart::ReaderPicture, wraithart::Reader> g_reader;

// The game's window, looked at now and then.
void window()
{
  static double s_next = 0;
  const double now = core::now();
  if (now < s_next)
    return;
  s_next = now + 2.0;
  const HWND fg = GetForegroundWindow();
  DWORD pid = 0;
  if (fg)
    GetWindowThreadProcessId(fg, &pid);
  RECT r{};
  if (fg && pid == GetCurrentProcessId() && GetClientRect(fg, &r) && r.right >= 640 && r.bottom >= 360)
    g_winW = int(r.right), g_winH = int(r.bottom);
}

float scale()
{
  // (Never wider than two fifths of the screen, however narrow it is.)
  return std::min(float(g_winH) / 1440.f * float(size) / 100.f, float(g_winW) * 0.4f / wraithart::kRadarW);
}

const std::vector<int16_t>& clip(const char* const* parts)
{
  static std::map<const void*, std::vector<int16_t>> s_clips;
  std::vector<int16_t>& c = s_clips[parts];
  if (c.empty())
    c = wraithart::sound(parts);
  return c;
}

void lay(std::vector<int16_t>& out, const std::vector<int16_t>& in, double at)
{
  const size_t from = size_t(at * 22050.0);
  if (out.size() < from + in.size())
    out.resize(from + in.size(), int16_t(0));
  for (size_t i = 0; i < in.size(); ++i)
    out[from + i] = int16_t(std::max(-32768, std::min(32767, int(out[from + i]) + int(in[i]))));
}
} // namespace

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  look = ini.get("radar_look", "lpdfr") == "wraith" ? 1 : 0;
  size = std::max(kSmallest, std::min(kBiggest, ini.geti("radar_size", 100)));
  g_loaded = true;
}

void saveSize()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("radar_size", size);
  ini.save(core::iniPath());
}

void change()
{
  look = look ? 0 : 1;
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("radar_look", look ? "wraith" : "lpdfr");
  ini.save(core::iniPath());
  g_told = false;
  core::log("wraith: the radar's look is %s", look ? "Wraith ARS 2X" : "LPDFR's own");
}

std::string name()
{
  return look ? "WRAITH ARS 2X" : "LPDFR";
}

bool on()
{
  if (!g_loaded)
    load();
  if (!look || g_failed)
    return false;
  if (!g_looked)
  {
    g_looked = true;
    const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");
    g_make = reinterpret_cast<MakeFn>(GetProcAddress(hook, "createTextureFromPixels"));
    g_set = reinterpret_cast<SetFn>(GetProcAddress(hook, "setTexturePixels"));
  }
  if (g_make && g_set)
    return true;
  if (!g_told)
  {
    g_told = true;
    core::notify("The Wraith ARS 2X radar needs a newer ViceHook.");
  }
  return false;
}

bool radar(const wraithart::Radar& r, Place* at)
{
  window();
  const float s = scale();
  const int w = int(wraithart::kRadarW * s + 0.5f), h = int(std::ceil(wraithart::kRadarH * s));
  return g_radar.put(r, w, h, int(float(g_winW) * 0.985f) - w, int(float(g_winH) * 0.7597f) - h, at);
}

float aspect()
{
  window();
  return float(g_winH) / float(g_winW);
}

Place reader(const wraithart::Reader& r, const Place& radarAt)
{
  const float s = scale();
  const int w = int(wraithart::kReaderW * s + 0.5f), h = int(std::ceil(wraithart::kReaderH * s));
  Place at;
  const bool there = g_reader.put(r, w, h, int((radarAt.x + radarAt.w) * float(g_winW) + 0.5f) - w, int(radarAt.y * float(g_winH) + 0.5f) - h - int(8.f * s + 0.5f), &at);
  return there ? at : Place{};
}

void soundPower(bool on)
{
  radio::clip(clip(on ? wraithart::kSoundOn : wraithart::kSoundOff));
}

void soundLock(int side, bool closing)
{
  std::vector<int16_t> s = clip(wraithart::kSoundBeep);
  lay(s, clip(side == 0 ? wraithart::kSoundFront : wraithart::kSoundRear), 0.0);
  lay(s, clip(closing ? wraithart::kSoundClosing : wraithart::kSoundAway), 0.5);
  radio::clip(s);
}

void soundRelease()
{
  radio::clip(clip(wraithart::kSoundBeep));
}

void soundHit()
{
  radio::clip(clip(wraithart::kSoundHit));
}
} // namespace wraith
