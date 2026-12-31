// The XP bar: your rank and what you have on the left, what the next one takes on the right, and what you've just earned
// floating up into it. In the middle at the top of the screen: under the status bar in the standard look, a thin line in the
// Bare one. main.cpp says when it's the moment for it; it only counts in career mode (career.cpp).
// lpdfr.ini xp_bar = 0: no bar.
#include "xpbar.h"

#include "bare.h"
#include "barerules.h"
#include "core.h"
#include "hud.h"
#include "lang.h"

namespace xpbar
{
bool enabled = true;

namespace
{
constexpr uint32_t kGold = 0xF2C85AFF, kLoss = 0xFF7A6CFF;
bool g_loaded = false;
xprules::Bar g_bar;
float g_y = -1.f; // the standard look: where it stands, on its way to where there's room (-1: it isn't up)

// What the bar's words are measured by: it's as wide as these at least, on any screen.
constexpr const char* kWidest = "Probationary Officer 1,860 XP 1,140 XP to Senior Officer";
constexpr float kMost = 0.46f; // of the screen: more words than that are set smaller

uint32_t between(uint32_t a, uint32_t b, double t)
{
  uint32_t c = 0;
  for (int s : {24, 16, 8, 0})
    c |= uint32_t(double((a >> s) & 0xFF) + (double((b >> s) & 0xFF) - double((a >> s) & 0xFF)) * t) << s;
  return c;
}

float wide(const std::string& s, float size)
{
  if (bare::on())
    return bare::width(s, size);
  const float w = getTextWidth(s.c_str(), size);
  return w > 0.f ? w : langrules::width(s) * size * 0.31f;
}

void say(const std::string& s, float x, float y, float size, uint32_t color, int align = 0)
{
  if (s.empty() || !(color & 0xFF))
    return;
  if (bare::on())
    bare::words(s, x, y, size, color, align);
  else
    drawText(s.c_str(), x, y, size, color, align);
}

void rect(float x, float y, float w, float h, uint32_t color)
{
  if ((color & 0xFF) && w > 0.f && h > 0.f)
    drawRect(x, y, w, h, color);
}

// The words over the bar, and how wide that makes it.
struct Text
{
  std::string rank, have, next;
  float size = 0, w = 0, haveX = 0;
};
Text measured(float size)
{
  const xprules::Words w = g_bar.words();
  Text t;
  t.rank = lang::tr(w.rank), t.have = lang::tr(w.have), t.next = lang::tr(w.next);
  const float gap = 0.45f, apart = 1.6f; // of a line's height, in its own width
  const float em = wide("0000", size) / 2.f; // (about as wide as it's high)
  const float need = wide(t.rank, size) + gap * em + wide(t.have, size) + apart * em + wide(t.next, size);
  t.size = need > kMost ? size * kMost / need : size;
  // (In steps: the numbers that run on it don't make it breathe.)
  t.w = std::min(kMost, std::max(wide(kWidest, size), std::ceil(need * 50.f) / 50.f));
  t.haveX = wide(t.rank, t.size) + gap * em * t.size / size;
  return t;
}

// The line itself: what you had, what's new, and the light on it as it's full.
void line(float x, float y, float w, float h, uint32_t track, uint32_t color, uint32_t fresh, float a)
{
  const float is = float(g_bar.filled()), was = float(g_bar.from());
  const uint32_t c = between(color, kGold, g_bar.flash());
  rect(x, y, w, h, bare::faded(track, a));
  rect(x, y, w * is, h, bare::faded(c, a));
  if (g_bar.losing())
    rect(x + w * is, y, w * (was - is), h, bare::faded(kLoss, a * 0.75f * float(g_bar.fresh())));
  else
    rect(x + w * was, y, w * (is - was), h, bare::faded(between(fresh, kGold, g_bar.flash()), a * float(g_bar.fresh())));
}

// "+25 XP  BOLO arrest": from FROM up to TO, into the end of what's filled. BACK: a dark strip behind it (the standard look).
void coming(float x, float w, float from, float to, float size, uint32_t color, bool back, float a)
{
  const int xp = g_bar.coming();
  if (xp == 0)
    return;
  const std::string amount = lang::tr(xprules::amount(xp, true));
  std::string what;
  for (const std::string& s : g_bar.comingFor())
    what += what.empty() ? lang::tr(s) : ", " + barerules::low(lang::tr(s));
  const float first = wide(amount, size), small = size * 0.88f, gap = what.empty() ? 0.f : first * 0.14f;
  const float all = first + gap + wide(what, small), half = all * 0.5f + (back ? 0.010f : 0.f);
  const float tip = x + w * float(g_bar.filled()), left = std::max(x + half, std::min(x + w - half, tip)) - all * 0.5f;
  const float y = from + (to - from) * float(g_bar.comes()), clear = a * float(g_bar.comesIn());
  if (back)
  {
    rect(left - 0.010f, y - size * 0.06f, all + 0.020f, size * 1.6f, bare::faded(0x0B1220EA, clear));
    rect(left - 0.010f, y - size * 0.06f, 0.0024f, size * 1.6f, bare::faded(color, clear));
  }
  say(amount, left, y, size, bare::faded(color, clear));
  say(what, left + first + gap, y + (size - small) * 0.8f, small, bare::faded(back ? 0xD5DEEBFF : bare::kDim, clear));
}

void drawBare(float a)
{
  constexpr float kWords = 0.0195f, kLine = 0.0475f, kThick = 0.0036f, kFrom = 0.0800f;
  const Text t = measured(bare::kText);
  const float x = 0.5f - t.w * 0.5f, edgeY = 0.0013f, edgeX = edgeY * wide("0000", bare::kText) / (2.f * bare::kText);
  const float y = kWords + (bare::kText - t.size) * 0.8f;
  say(t.rank, x, y, t.size, bare::faded(between(bare::kWhite, kGold, g_bar.made()), a));
  say(t.have, x + t.haveX, y, t.size, bare::faded(bare::kDim, a));
  say(t.next, x + t.w, y, t.size, bare::faded(bare::kDim, a), 2);
  rect(x - edgeX, kLine - edgeY, t.w + edgeX * 2.f, kThick + edgeY * 2.f, bare::faded(0x00000090, a));
  line(x, kLine, t.w, kThick, 0xFFFFFF40, bare::kLight, 0xD6E4FFFF, a);
  coming(x, t.w, kFrom, kLine - bare::kText * 0.4f, bare::kText, g_bar.coming() < 0 ? 0xFF8276FF : 0x9DC0FFFF, false, a);
}

// A card like the notices, under whatever the status bar has at this moment.
void drawStandard(float a, float dt)
{
  constexpr float kSize = 0.0148f, kPad = 0.014f, kH = 0.049f, kBarY = 0.0300f, kBarH = 0.0085f;
  const float want = std::max(0.010f, hud::middleTop() + 0.008f);
  g_y = g_y < 0.f || std::fabs(want - g_y) < 0.0005f ? want : g_y + (want - g_y) * std::min(1.f, dt * 14.f);
  const Text t = measured(kSize);
  const float w = t.w + kPad * 2.f, x = 0.5f - t.w * 0.5f, y = g_y - (1.f - a) * 0.012f;
  rect(x - kPad + 0.003f, y + 0.004f, w, kH, bare::faded(0x00000060, a));
  rect(x - kPad, y, w, kH, bare::faded(0x0B1220EA, a));
  rect(x - kPad, y, 0.0028f, kH, bare::faded(between(0x3D7BFFFF, kGold, std::max(g_bar.flash(), g_bar.made())), a));
  const float ty = y + 0.0075f + (kSize - t.size) * 0.8f;
  say(t.rank, x, ty, t.size, bare::faded(between(bare::kWhite, kGold, g_bar.made()), a));
  say(t.have, x + t.haveX, ty, t.size, bare::faded(0xA9B6C8FF, a));
  say(t.next, x + t.w, ty, t.size, bare::faded(0xC9D6EAFF, a), 2);
  line(x, y + kBarY, t.w, kBarH, 0xFFFFFF22, 0x3D7BFFFF, 0xA9C8FFFF, a);
  coming(x, t.w, y + kH + 0.014f, y + kBarY - 0.004f, 0.0165f, g_bar.coming() < 0 ? kLoss : 0x9DC0FFFF, true, a);
}
} // namespace

void reload()
{
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("xp_bar", 1) != 0;
  g_loaded = true;
}

bool on()
{
  if (!g_loaded)
    reload();
  return enabled;
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("xp_bar", enabled ? 1 : 0);
  ini.save(core::iniPath());
}

void start(const xprules::Standing& s)
{
  g_bar.start(s);
}

void tell(const xprules::Standing& s, const xprules::Gain& g)
{
  if (on())
    g_bar.tell(s, g);
  else
    g_bar.start(s); // (switched on later, it begins where you stand then)
}

bool reached(int rank)
{
  return !on() || g_bar.reached(rank);
}

void clear()
{
  g_bar.start(g_bar.truth());
}

void draw(double now, Time time)
{
  static double s_last = 0;
  const double dt = std::max(0.0, now - s_last);
  s_last = now;
  if (!on() || time == Time::Unseen)
    return;
  const int was = g_bar.flights();
  g_bar.step(dt, time != Time::Busy, time == Time::Stop);
  if (const int xp = g_bar.coming(); xp != 0 && g_bar.flights() != was)
  {
    std::string what;
    for (const std::string& s : g_bar.comingFor())
      what += (what.empty() ? "" : ", ") + s;
    core::log("xp bar: %+d XP (%s)", xp, what.c_str());
  }
  if (g_bar.level() <= 0)
  {
    g_y = -1.f;
    return;
  }
  const float a = float(xprules::easeOut(g_bar.level()));
  if (bare::on())
    drawBare(a);
  else
    drawStandard(a, float(std::min(0.1, dt)));
}
} // namespace xpbar
