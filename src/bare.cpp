// The Bare look: words on the picture, nothing behind them. The pieces of hud.cpp use its lines and blocks; the menu, the
// prompts, the commands and what stands over people are drawn here, called from ui.cpp in place of its own.
#include "bare.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "barerules.h"
#include "core.h"
#include "evidencewords.h"
#include "lang.h"
#include "menurows.h"
#include "rowart.h"
#include "ui.h"

namespace bare
{
namespace
{
int g_look = -1; // lpdfr.ini screen_look: 0 standard, 1 bare, -1 not read yet

// ---- Measuring ----
// ViceHook only measures its first font, so a text of known width in that one says how wide a letter's height is on this
// screen, at each size, and the letters' own widths do the rest.
constexpr const char* kRuler = "Leonida 0123";
constexpr float kRulerEm = 5.929f; // in Segoe UI SemiBold
struct Kept
{
  std::unordered_map<int, float> size; // a letter's height at this size, in screen widths
  std::unordered_map<std::string, std::vector<std::string>> texts;
  std::unordered_map<std::string, menurows::Row> rows;
};
Kept g_kept;
bool g_holding = false; // the menu has some of it in hand: nothing is thrown away meanwhile
float g_top = 0.f, g_end = 0.f; // the left of the screen is taken from here to here
struct Taken       // by the commands, a moment ago: x0, y0 to x1, y1
{
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  double at = -1;
};
Taken g_commands;

void refresh() // the window changed size, or there's too much of it
{
  static double s_next = 0;
  static float s_check = -1.f;
  const double now = core::now();
  if (now < s_next && g_kept.texts.size() < 300 && g_kept.rows.size() < 600)
    return;
  s_next = now + 0.5;
  const float is = getTextWidth(kRuler, kText);
  if (std::fabs(is - s_check) > 1e-6f || g_kept.texts.size() >= 300 || g_kept.rows.size() >= 600)
    g_kept = Kept{};
  s_check = is;
}

float tall(float size)
{
  const int key = int(size * 100000.f + 0.5f);
  const auto it = g_kept.size.find(key);
  if (it != g_kept.size.end())
    return it->second;
  const float w = getTextWidth(kRuler, size);
  return g_kept.size[key] = w > 0.f ? w / kRulerEm : size * 9.f / 16.f;
}

float aspect() // the window's height over its width
{
  return tall(kText) / kText;
}

const menurows::Row& rowOf(const std::string& label, const std::string& value, float fixed, float room)
{
  const std::string key = core::fmt("%.4f|%.4f|", fixed, room) + label + '\x1f' + value;
  const auto it = g_kept.rows.find(key);
  return it != g_kept.rows.end() ? it->second : g_kept.rows[key] = menurows::row(label, value, fixed, room, 0.010f, [](const std::string& s) {
    return width(s, kText);
  });
}

// "Case notes..." opens a page: the arrow says so.
std::string withoutDots(std::string s)
{
  for (const char* dots : {"...", "\xE2\x80\xA6"})
    while (s.size() > 3 && s.compare(s.size() - 3, 3, dots) == 0)
      s.resize(s.size() - 3);
  return s;
}

// ---- The shade behind a list ----
// Dark at the screen's edge, gone where the picture matters and above the list, where the game has its own bars: a small
// picture, stretched.
using MakeFn = int (*)(const uint32_t*, int, int);
int g_shade = -2; // -2: not tried, -1: this ViceHook can't

constexpr float kShadeIn = 0.10f; // of its height, until it's all there
void shade(float top, float w, float h, float alpha)
{
  constexpr int kN = 64;
  auto smooth = [](float t) { return t = std::max(0.f, std::min(1.f, t)), t * t * (3.f - 2.f * t); };
  auto across = [&](float u) { return u < 0.66f ? 0.86f - 0.12f * u / 0.66f : 0.74f * (1.f - smooth((u - 0.66f) / 0.34f)); };
  if (g_shade == -2)
  {
    g_shade = -1;
    if (const auto make = reinterpret_cast<MakeFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "createTextureFromPixels")))
    {
      std::vector<uint32_t> px(size_t(kN * kN));
      for (int y = 0; y < kN; ++y)
        for (int x = 0; x < kN; ++x)
        {
          const float v = float(y) / float(kN - 1);
          const float a = across(float(x) / float(kN - 1)) * smooth(v / kShadeIn) * (1.f - smooth((v - 0.74f) / 0.26f));
          const auto of = [&](int c) { return uint32_t(float(c) * a + 0.5f); };
          px[size_t(y * kN + x)] = uint32_t(255.f * a + 0.5f) << 24 | of(6) << 16 | of(10) << 8 | of(22); // (premultiplied)
        }
      g_shade = make(px.data(), kN, kN);
    }
    if (g_shade < 0)
      core::log("bare look: no picture for the shade, plain bands instead");
  }
  if (g_shade >= 0)
    return drawImage(g_shade, 0.f, top, w, h, alpha);
  constexpr int kBands = 24;
  for (int i = 0; i < kBands; ++i)
    drawRect(w * float(i) / float(kBands), top + h * kShadeIn * 0.5f, w / float(kBands), h * 0.80f, faded(0x060A16FF, across((float(i) + 0.5f) / float(kBands)) * alpha));
}

// How far something that came up at once is there: a quick fade.
float arrives(double since)
{
  return std::max(0.f, std::min(1.f, float(since) / 0.16f));
}

void point(float x, float y, float w, float h, uint32_t color) // a triangle, pointing down
{
  const float e = 0.0016f, ew = e * aspect();
  const float dark[6] = {x - w * 0.5f - ew * 2.f, y - h - e, x + w * 0.5f + ew * 2.f, y - h - e, x, y + e * 1.8f};
  drawPoly(dark, 3, faded(0x000000A0, float(color & 0xFF) / 255.f));
  const float in[6] = {x - w * 0.5f, y - h, x + w * 0.5f, y - h, x, y};
  drawPoly(in, 3, color);
}
} // namespace

bool on()
{
  if (g_look < 0)
    load();
  return g_look == 1;
}

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_look = ini.get("screen_look", "standard") == "bare" ? 1 : 0;
}

void change()
{
  g_look = on() ? 0 : 1;
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("screen_look", g_look ? "bare" : "standard");
  ini.save(core::iniPath());
  core::log("screen look: %s", g_look ? "bare" : "standard");
}

std::string name()
{
  return on() ? "Bare" : "Standard";
}

uint32_t faded(uint32_t color, float a)
{
  return (color & 0xFFFFFF00u) | uint32_t(float(color & 0xFF) * std::max(0.f, std::min(1.f, a)));
}

uint32_t lifted(uint32_t color)
{
  uint32_t out = color & 0xFF;
  for (int s : {24, 16, 8})
  {
    const uint32_t c = (color >> s) & 0xFF;
    out |= (c + (255 - c) * 38 / 100) << s;
  }
  return out;
}

float width(const std::string& s, float size)
{
  const float em = barerules::em(s);
  if (em >= 0.f)
    return em * tall(size);
  const float w = getTextWidth(s.c_str(), size); // (Chinese and the like: Windows draws them with the same other font in each)
  return w > 0.f ? w : langrules::width(s) * size * 0.31f;
}

const std::vector<std::string>& wrapped(const std::string& s, float size, float room)
{
  if (!g_holding)
    refresh();
  const std::string key = core::fmt("%.5f|%.4f|", size, room) + s;
  const auto it = g_kept.texts.find(key);
  return it != g_kept.texts.end() ? it->second
                                  : g_kept.texts[key] = menurows::wrap(s, room, [size](const std::string& t) { return width(t, size); });
}

void words(const std::string& s, float x, float y, float size, uint32_t color, int align)
{
  const float a = float(color & 0xFF) / 255.f;
  if (a <= 0.f || s.empty())
    return;
  const float d = std::max(0.0009f, size * 0.052f), dx = d * aspect();
  const uint32_t dark = faded(0x000000C0, a);
  for (const float sx : {-dx, dx})
    for (const float sy : {-d, d})
      drawTextFont(s.c_str(), x + sx, y + sy, size, dark, align, 3);
  drawTextFont(s.c_str(), x, y + d * 2.2f, size, faded(0x00000070, a), align, 3);
  drawTextFont(s.c_str(), x, y, size, color, align, 3);
}

// ---- Lines that belong together ----
void add(Block* b, const std::string& text, float size, uint32_t color, float room, float gap)
{
  if (text.empty())
    return;
  bool first = true;
  for (const std::string& l : wrapped(text, size, room))
  {
    b->lines.push_back({l, size, color, first ? gap : 0.f, {}});
    first = false;
  }
}

namespace
{
float pitch(float size)
{
  return size * kLine / kText;
}
}

float height(const Block& b)
{
  float h = 0.f;
  for (const Line& l : b.lines)
    h += l.gap + pitch(l.size);
  return h;
}

void draw(const Block& b, float x, float y)
{
  if (b.alpha <= 0.f)
    return;
  size_t out = b.shown;
  for (size_t i = 0; i < b.lines.size(); ++i)
  {
    const Line& l = b.lines[i];
    y += l.gap;
    float at = x;
    if (!l.button.empty())
      at += ui::buttonIcons(l.button, x, y - 0.0005f, l.size * 1.25f, b.alpha > 0.5f) + 0.005f;
    std::string says = l.text;
    if (i > 0 && b.shown != size_t(-1))
    {
      size_t n = 0, got = 0;
      while (n < says.size() && got < out)
        n = menurows::nextChar(says, n), ++got;
      out -= got;
      says.resize(n);
    }
    words(says, at, y, l.size, faded(l.color, b.alpha));
    if (i == 0 && b.level >= 0.f)
    {
      // Your voice, live.
      static float s_bars[5] = {};
      const double now = core::now();
      const float left = at + width(l.text, l.size) + 0.007f, mid = y + l.size * 0.62f;
      for (int k = 0; k < 5; ++k)
      {
        const float want = std::min(1.f, 0.10f + b.level * (0.75f + 0.55f * std::sin(float(now) * 17.f + float(k) * 1.9f)));
        s_bars[k] += (std::max(0.08f, want) - s_bars[k]) * 0.35f;
        const float h = l.size * 0.95f * s_bars[k], bx = left + float(k) * 0.0036f;
        drawRect(bx - 0.0007f, mid - h * 0.5f - 0.0012f, 0.0034f, h + 0.0024f, faded(0x000000A0, b.alpha));
        drawRect(bx, mid - h * 0.5f, 0.0020f, h, faded(l.color, b.alpha));
      }
    }
    y += pitch(l.size);
  }
}

void column(float top, float end)
{
  g_top = top, g_end = end;
}

float columnEnd()
{
  return g_end;
}

void meter(float x, float y, float w, float h, float filled, uint32_t color, float a, float was, uint32_t fresh)
{
  static const rowart::Pen k{[](const std::vector<float>& xy, uint32_t c) { drawPoly(xy.data(), int(xy.size() / 2), c); }, nullptr};
  const float e = 0.0013f, ex = e * aspect();
  drawRect(x - ex, y - e, w + ex * 2.f, h + e * 2.f, faded(0x00000090, a));
  rowart::meter(k, x, y, w, h, filled, faded(color, a), faded(0xFFFFFF40, a), was, faded(fresh, a));
}

// ---- The menu ----
namespace
{
constexpr float kLeft = 0.016f, kRight = 0.262f, kBar = 0.272f, kTop = kMenuTop, kRows = kTop + 0.050f, kRowH = 0.0345f,
                kMore = 0.0235f, kRoom = kRowH * 13.f, kNote = 0.0215f; // (it ends above the map)
constexpr float kArrow = 0.010f; // what the arrow of a page takes at the right
constexpr float kUnder = 0.0152f, kUnderH = 0.0200f; // the smaller line under a label

struct Shown
{
  std::string value;
  bool toggle = false, link = false, both = false; // both: left and right change it
  const menurows::Row* row = nullptr;
  float height = kRowH;
  const std::vector<std::string>* under = nullptr;
};
struct Hold // what's laid out stays in hand
{
  bool was = g_holding;
  Hold() { g_holding = true; }
  ~Hold() { g_holding = was; }
};
Shown shape(const ui::Item& it)
{
  const Hold hold;
  Shown s;
  if (it.header)
  {
    s.height = it.label.empty() ? 0.014f : 0.040f;
    return s;
  }
  s.value = it.value ? it.value() : std::string();
  s.toggle = s.value == "ON" || s.value == "OFF";
  s.link = s.value == ">" || (it.opens && s.value.empty());
  if (s.value.size() > 4 && s.value.front() == '<' && s.value.back() == '>')
    s.value = "\xE2\x80\xB9 " + lang::tr(s.value.substr(2, s.value.size() - 4)) + " \xE2\x80\xBA", s.both = true;
  else if (s.toggle)
    s.value = lang::tr(s.value == "ON" ? "On" : "Off");
  else if (!s.link)
    s.value = lang::tr(s.value);
  const std::string label = lang::tr(it.label);
  s.row = &rowOf(it.select ? withoutDots(label) : label, s.link ? std::string() : s.value, s.link ? kArrow : 0.f,
                 kRight - kLeft - (it.opens && !s.link ? kArrow : 0.f) - rowart::after(it.meter));
  s.height = kRowH + kMore * float(s.row->lines - 1);
  if (!it.under.empty())
  {
    s.under = &wrapped(lang::tr(it.under), kUnder, kRight - kLeft - (s.link || it.opens ? kArrow : 0.f));
    s.height += kUnderH * float(s.under->size());
  }
  s.height = std::min(kRoom, s.height);
  return s;
}
}

float rowHeight(const ui::Item& it)
{
  refresh();
  return shape(it).height;
}

float listRoom()
{
  return kRoom;
}

void menu(const ui::View& v, const std::string& corner)
{
  refresh();
  const Hold hold;
  const ui::Items& items = *v.items;
  const int n = int(items.size());
  std::vector<Shown> rows;
  std::vector<float> heights;
  std::vector<bool> headings;
  float all = 0.f;
  for (const ui::Item& it : items)
  {
    rows.push_back(shape(it));
    heights.push_back(rows.back().height);
    headings.push_back(it.header);
    all += heights.back();
  }
  const int visible = menurows::window(heights, headings, v.sel, kRoom, v.scroll), from = *v.scroll;
  float shownH = 0.f, above = 0.f;
  for (int i = 0; i < from + visible && i < n; ++i)
    (i < from ? above : shownH) += heights[size_t(i)];
  static const std::vector<std::string> kNone;
  const std::vector<std::string>& notes =
      n > 0 && !items[size_t(v.sel)].desc.empty() ? wrapped(lang::tr(items[size_t(v.sel)].desc), kSmall, kRight - kLeft) : kNone;
  const float notesY = kRows + shownH + 0.014f, bottom = notesY + kNote * float(notes.size());

  const double now = core::now();
  static double s_last = 0, s_openedAt = 0;
  static float s_bottom = 0.f;
  if (now - s_last > 0.3)
    s_openedAt = now, s_bottom = bottom;
  s_last = now;
  const float a = arrives(now - s_openedAt);
  s_bottom += (bottom - s_bottom) * 0.25f; // (the shade doesn't jump with the lines under the list)
  constexpr float kFrom = kTop - 0.055f;
  shade(kFrom, 0.375f, (s_bottom + 0.02f - kFrom) / 0.76f, a);

  // Where you are; who you are on the radio, on the first page.
  const bool first = v.path.size() == 1 && v.path[0] == "Main";
  const std::string title = v.path.empty() ? std::string() : lang::tr(first ? std::string("Police menu") : v.path.back());
  const float fits = std::max(0.6f, std::min(1.f, (kRight - kLeft) / std::max(0.001f, width(title, kHead)))); // (a long name is set smaller)
  words(title, kLeft, kTop + kHead * (1.f - fits) * 0.8f, kHead * fits, faded(kWhite, a));
  if (v.path.size() <= 1 && !corner.empty() && width(title, kHead) + width(corner, kSmall) + 0.012f < kRight - kLeft)
    words(corner, kRight, kTop + (kHead - kSmall) * 0.8f, kSmall, faded(kDim, a), 2);

  float target = kRows;
  for (int i = from; i < v.sel && i < n; ++i)
    target += heights[size_t(i)];
  const float tallSel = n > 0 ? heights[size_t(v.sel)] : kRowH;
  if (n > 0 && !items[size_t(v.sel)].header)
    drawRect(0.f, target, kBar, tallSel, faded(kBlue, a));

  float y = kRows;
  for (int i = from; i < from + visible; ++i)
  {
    const ui::Item& it = items[size_t(i)];
    const float h = heights[size_t(i)], text = y + (kRowH - kText) * 0.5f - 0.0015f;
    const bool sel = i == v.sel;
    if (it.header)
    {
      if (!it.label.empty())
        words(lang::tr(it.label), kLeft, y + h - kSmall - 0.0065f, kSmall, faded(0x8FB4FFFF, a));
      y += h;
      continue;
    }
    const Shown& s = rows[size_t(i)];
    const uint32_t ink = faded(sel ? kWhite : it.color ? lifted(it.color) : 0xE6EBF4FF, a);
    const uint32_t soft = faded(sel ? kWhite : s.toggle && s.value == lang::tr("On") ? 0x7FE3AAFF : 0xBCC8DBFF, a);
    for (size_t k = 0; k < s.row->label.size(); ++k)
      words(s.row->label[k], kLeft, text + kMore * float(k), kText, ink);
    for (size_t k = 0; s.under && k < s.under->size(); ++k)
      words((*s.under)[k], kLeft, y + kRowH - 0.0060f + kMore * float(s.row->lines - 1) + kUnderH * float(k), kUnder, faded(sel ? kWhite : 0xBCC8DBFF, a));
    const float end = kRight - (it.opens && !s.link ? kArrow : 0.f); // where its value ends, or the bar behind that
    if (it.meter >= 0)
      meter(end - rowart::kMeterW, y + kRowH * 0.5f - 0.0010f, rowart::kMeterW, 0.0042f, evidencewords::filled(it.meter),
            lifted(evidencewords::color(it.meter)), a);
    if (s.link || (it.opens && !s.toggle))
      words("\xE2\x80\xBA", kRight, text, kText, faded(sel ? kWhite : 0x9FB0C8FF, a), 2);
    if (!s.link)
      for (size_t k = 0; k < s.row->value.size(); ++k)
      {
        std::string part = s.row->value[k];
        if (s.both && !sel) // (the arrows only where they do something)
        {
          if (k == 0 && part.rfind("\xE2\x80\xB9 ", 0) == 0)
            part.erase(0, 4);
          if (k + 1 == s.row->value.size() && part.size() > 4 && part.compare(part.size() - 4, 4, " \xE2\x80\xBA") == 0)
            part.resize(part.size() - 4);
        }
        words(part, end - rowart::after(it.meter), text + kMore * float(s.row->valueFrom + int(k)), kText,
              it.meter >= 0 && !sel ? faded(lifted(evidencewords::color(it.meter)), a) : soft, 2);
      }
    y += h;
  }
  if (visible < n) // there's more of it
  {
    const float th = std::max(0.02f, shownH * shownH / std::max(0.001f, all));
    drawRect(kBar + 0.0022f, kRows, 0.0016f, shownH, faded(0xFFFFFF24, a));
    drawRect(kBar + 0.0022f, kRows + (shownH - th) * above / std::max(0.001f, all - shownH), 0.0016f, th, faded(0xFFFFFFB0, a));
  }
  y = notesY;
  for (const std::string& l : notes)
  {
    words(l, kLeft, y, kSmall, faded(kDim, a));
    y += kNote;
  }

  std::vector<std::pair<std::string, std::string>> help = {{input::promptOk(), "Select"}};
  if (n > 0 && items[size_t(v.sel)].adjust)
    help.push_back({input::promptAdjust(), "Change"});
  help.push_back({input::promptBack(), "Back"});
  if (const std::string flips = v.flips ? input::promptPages() : std::string(); !flips.empty())
    help.push_back({flips, "Pages"});
  prompts(help, a);
}

// ---- What to press ----
void prompts(const std::vector<std::pair<std::string, std::string>>& list, float alpha)
{
  refresh();
  if (list.empty() || alpha <= 0.f)
    return;
  constexpr float kRight = 0.984f, kBottom = 0.970f, kIcon = 0.0235f;
  // (The radar's panels end at three quarters down.)
  const float step = std::min(0.0335f, 0.200f / float(list.size()));
  float y = kBottom - step * float(list.size());
  for (const auto& e : list)
  {
    const float icon = std::min(kIcon, step * 0.86f), w = ui::buttonIcons(e.first, 0.f, 0.f, icon, false);
    ui::buttonIcons(e.first, kRight - w, y + (step - icon) * 0.5f, icon, alpha > 0.4f);
    words(lang::tr(e.second), kRight - w - 0.006f, y + (step - kText) * 0.5f - 0.0015f, kText, faded(kWhite, alpha), 2);
    y += step;
  }
}

// ---- What you can tell somebody ----
void commands(const std::string& title, const std::string& status, const std::vector<std::pair<std::string, std::string>>& rows, int selected,
              bool card)
{
  refresh();
  constexpr float kRoom = 0.225f, kBig = 0.0210f, kStep = 0.0335f, kMore = 0.0245f;
  // (The driver license and the plate stand from .70 on.)
  const float right = card ? 0.688f : 0.984f, x = right - 0.0070f;
  const std::vector<std::string> says = status.empty() ? std::vector<std::string>{} : wrapped(barerules::plain(lang::tr(status)), kSmall, kRoom);
  float h = 0.030f + 0.0215f * float(says.size()) + 0.010f;
  std::vector<std::vector<std::string>> texts; // (measured at the size of the picked one: a row doesn't break as you come to it)
  for (const auto& r : rows)
  {
    texts.push_back(wrapped(withoutDots(lang::tr(r.second)), kBig, kRoom - (r.first.empty() ? 0.f : ui::buttonIcons(r.first, 0.f, 0.f, 0.022f, false) + 0.006f)));
    h += kStep + kMore * float(texts.back().size() - 1);
  }
  float y = std::max(0.030f, std::min(card ? 0.30f : 0.35f, 0.765f - h));
  words(lang::tr(title, false), x, y, 0.0225f, kWhite, 2);
  y += 0.030f;
  for (const std::string& l : says)
  {
    words(l, x, y, kSmall, kDim, 2);
    y += 0.0215f;
  }
  y += 0.010f;
  static float s_y = -1.f, s_h = 0.f;
  static double s_last = 0;
  const double now = core::now();
  g_commands = {x - kRoom, y - 0.060f, right, y + h, now};
  for (size_t i = 0; i < rows.size(); ++i)
  {
    const bool sel = int(i) == selected;
    const float rowH = kStep + kMore * float(texts[i].size() - 1), size = sel ? kBig : kText;
    float at = x;
    if (!rows[i].first.empty())
    {
      const float w = ui::buttonIcons(rows[i].first, 0.f, 0.f, 0.022f, false);
      ui::buttonIcons(rows[i].first, x - w, y + (kStep - 0.022f) * 0.5f, 0.022f, true);
      at -= w + 0.006f;
    }
    for (size_t k = 0; k < texts[i].size(); ++k)
      words(texts[i][k], at, y + (kStep - size) * 0.5f - 0.0015f + kMore * float(k), size, sel ? kWhite : kDim, 2);
    if (sel)
    {
      if (now - s_last > 0.3 || std::fabs(s_y - y) > 0.4f)
        s_y = y, s_h = rowH;
      s_last = now;
      s_y += (y - s_y) * 0.4f;
      s_h += (rowH - s_h) * 0.4f;
      drawRect(right - 0.0028f, s_y + 0.0025f, 0.0040f, s_h - 0.005f, 0x000000A0);
      drawRect(right - 0.0022f, s_y + 0.0035f, 0.0028f, s_h - 0.007f, kLight);
    }
    y += rowH;
  }
}

// ---- Over people ----
void nameplate(float x, float y, const ui::Plate& p)
{
  refresh();
  const float away = std::max(0.f, p.distance);
  const float k = std::max(0.82f, std::min(1.08f, 1.1f - away / 70.f)), a = p.focus ? 1.f : std::max(0.62f, std::min(1.f, 1.15f - away / 60.f));
  const float big = kText * 1.05f * k, small = kSmall * 0.96f * k;
  const std::string who = lang::tr(p.name, false), tag = barerules::quiet(lang::tr(p.tag)), under = barerules::plain(lang::tr(p.sub), true);
  const float whoW = width(who, big), tagW = tag.empty() ? 0.f : width(tag, small) + 0.006f, half = std::max(whoW + tagW, width(under, small) + 0.02f) * 0.5f;
  // (Not through the commands: whose they are stands over them.)
  if (core::now() - g_commands.at < 0.1 && x + half > g_commands.x0 && x - half < g_commands.x1 && y > g_commands.y0 && y - 0.06f < g_commands.y1)
    return;
  const uint32_t color = faded(lifted(p.accent), a);
  point(x, y, 0.0095f * k, 0.0085f * k, color);
  float at = y - 0.0125f * k;
  if (!under.empty() || !p.key.empty())
  {
    at -= small * 1.22f;
    const float icon = small * 1.25f, iw = p.key.empty() ? 0.f : ui::buttonIcons(p.key, 0.f, 0.f, icon, false) + 0.005f;
    const float left = x - (iw + width(under, small)) * 0.5f;
    if (iw > 0.f)
      ui::buttonIcons(p.key, left, at - 0.0005f, icon, a > 0.5f);
    words(under, left + iw, at, small, faded(p.focus ? kWhite : kDim, a));
  }
  const float left = x - (whoW + tagW) * 0.5f;
  words(who, left, at - big * 1.2f, big, color);
  words(tag, left + whoW + 0.006f, at - big * 1.2f + (big - small) * 0.8f, small, faded(kWhite, a));
}

void edgeMarker(float angle, const ui::Plate& p)
{
  refresh();
  const float sx = std::sin(angle), cy = std::cos(angle);
  const float y = std::max(0.10f, std::min(0.86f, 0.5f - cy * 0.40f));
  const std::string label = p.tag.empty() ? lang::tr(p.name, false) : barerules::quiet(lang::tr(p.tag)), away = lang::tr(core::distance(p.distance));
  const float size = kSmall, r = 0.0115f, disc = r * 2.f * aspect();
  const float lw = width(label, size) + 0.005f, w = disc + 0.006f + lw + width(away, size);
  float left = std::max(0.016f, std::min(0.984f - w, 0.5f + sx * 0.44f - w * 0.5f));
  if (left < 0.285f && y > g_top - 0.03f && y < g_end + 0.03f) // (beside the words that are there)
    left = 0.285f;
  // An arrow the way to them.
  const float cx = left + disc * 0.5f, up = y;
  const auto arrow = [&](float s, uint32_t c) {
    const float ax = sx, ay = -cy, px = -ay, py = ax, len = r * s, q = aspect();
    const float tri[6] = {cx + ax * len * q, up + ay * len, cx + (-ax * len * 0.6f + px * len * 0.75f) * q, up - ay * len * 0.6f + py * len * 0.75f,
                          cx + (-ax * len * 0.6f - px * len * 0.75f) * q, up - ay * len * 0.6f - py * len * 0.75f};
    drawPoly(tri, 3, c);
  };
  arrow(1.32f, 0x000000A0);
  arrow(1.f, lifted(p.accent));
  const float ty = y - size * 0.62f;
  words(label, left + disc + 0.006f, ty, size, kWhite);
  words(away, left + disc + 0.006f + lw, ty, size, kDim);
}

void marker(float x, float y, const std::string& label, const std::string& sub, uint32_t color)
{
  refresh();
  point(x, y, 0.0125f, 0.0115f, color);
  float at = y - 0.0165f;
  if (!sub.empty())
    words(sub, x, at -= kSmall * 1.2f, kSmall, kDim, 1);
  words(label, x, at - kText * 1.25f, kText, color, 1);
}
} // namespace bare
