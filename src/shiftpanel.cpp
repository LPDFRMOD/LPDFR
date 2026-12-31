#include "shiftpanel.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "bare.h"
#include "lang.h"
#include "langrules.h"
#include "menurows.h"
#include "shiftstage.h"

namespace shiftpanel
{
namespace
{
constexpr uint32_t kGold = 0xE8C25AFF, kWhite = 0xFFFFFFFF, kSoft = 0xB9C5D8FF, kDim = 0x8593AAFF, kInk = 0x141007FF;
constexpr uint32_t kNight = 0x060B16FF, kPick = 0x2D63D8FF;

// Down the page, in window heights.
constexpr float kLeft = 0.046f, kRight = 0.572f; // the choices' own margins
constexpr float kTop = 0.056f, kHead = 0.104f, kHeadH = 0.070f, kRankY = 0.186f, kRows = 0.236f, kRowH = 0.0505f;
constexpr float kSubRows = 0.196f, kSubNote = 0.076f; // a page behind the first: its rows, and room for the lines under them
constexpr float kValueX = 0.150f;                // a row's value, from its label
constexpr float kButtonY = 0.792f, kButtonH = 0.066f, kFootY = 0.888f;
constexpr float kHeadText = 0.050f, kValueText = 0.0212f, kLabelText = 0.0160f, kNoteText = 0.0162f;

// ---- Everything goes through these, so that it can be drawn again while the main script waits ----
struct Cmd
{
  enum Kind
  {
    kRect,
    kText,
    kPoly,
    kLine
  } kind;
  float a = 0, b = 0, c = 0, d = 0, e = 0;
  uint32_t color = 0;
  int align = 0, font = 0;
  std::string text;
  std::vector<float> points;
};
std::vector<Cmd> g_cmds;
std::vector<std::pair<std::string, std::string>> g_prompts; // the Bare look's, bottom right

void run(const Cmd& c)
{
  switch (c.kind)
  {
  case Cmd::kRect: drawRect(c.a, c.b, c.c, c.d, c.color); break;
  case Cmd::kText:
    if (c.font)
      drawTextFont(c.text.c_str(), c.a, c.b, c.c, c.color, c.align, c.font);
    else
      drawText(c.text.c_str(), c.a, c.b, c.c, c.color, c.align);
    break;
  case Cmd::kPoly: drawPoly(c.points.data(), int(c.points.size() / 2), c.color); break;
  case Cmd::kLine: drawLine(c.a, c.b, c.c, c.d, c.e, c.color); break;
  }
}

void put(Cmd c)
{
  if (!(c.color & 0xFF))
    return;
  run(c);
  g_cmds.push_back(std::move(c));
}

uint32_t faded(uint32_t color, float a)
{
  return (color & 0xFFFFFF00u) | uint32_t(float(color & 0xFF) * std::max(0.f, std::min(1.f, a)));
}

float across(float heights) // a length in window heights as a share of its width
{
  return heights / aspect();
}

void rect(float x, float y, float w, float h, uint32_t color)
{
  Cmd c{Cmd::kRect};
  c.a = x, c.b = y, c.c = w, c.d = h, c.color = color;
  put(std::move(c));
}

void text(const std::string& s, float x, float y, float size, uint32_t color, int align = 0, int font = 0)
{
  if (s.empty())
    return;
  Cmd c{Cmd::kText};
  c.a = x, c.b = y, c.c = size, c.color = color, c.align = align, c.font = font, c.text = s;
  put(std::move(c));
}

void poly(std::vector<float> points, uint32_t color)
{
  Cmd c{Cmd::kPoly};
  c.points = std::move(points), c.color = color;
  put(std::move(c));
}

void line(float x1, float y1, float x2, float y2, float width, uint32_t color)
{
  Cmd c{Cmd::kLine};
  c.a = x1, c.b = y1, c.c = x2, c.d = y2, c.e = width, c.color = color;
  put(std::move(c));
}

void rounded(float x, float y, float w, float h, float r, uint32_t color)
{
  const float rw = std::min(across(r), w * 0.5f), rh = std::min(r, h * 0.5f);
  const float cx[4] = {x + w - rw, x + rw, x + rw, x + w - rw}, cy[4] = {y + rh, y + rh, y + h - rh, y + h - rh};
  std::vector<float> p;
  p.reserve(40);
  for (int i = 0; i < 20; ++i)
  {
    const float a = 1.5707963f * float(i / 5) + 1.5707963f * float(i % 5) / 4.f;
    p.push_back(cx[i / 5] + std::cos(a) * rw);
    p.push_back(cy[i / 5] - std::sin(a) * rh);
  }
  poly(std::move(p), color);
}

// ‹ (way -1) or › (way 1)
void arrow(float x, float y, float size, int way, uint32_t color)
{
  const float dx = across(size) * 0.55f * float(way);
  line(x - dx, y - size, x, y, 0.0030f, color);
  line(x, y, x - dx, y + size, 0.0030f, color);
}

void shield(float x, float y, float h)
{
  const float w = across(h * 0.8f), m = h * 0.2f;
  poly({x, y, x + w, y, x + w, y + h * 0.62f, x + w * 0.5f, y + h, x, y + h * 0.62f}, kGold);
  rect(x + across(m), y + m, w - 2.f * across(m), h * 0.36f, 0x0B1A38FF);
}

// ---- Text, measured once ----
std::unordered_map<std::string, float> g_words;
std::unordered_map<std::string, std::vector<std::string>> g_notes;
float g_check = -1.f;

float measure(const std::string& s, float size)
{
  const std::string key = core::fmt("%.5f|", size) + s;
  const auto it = g_words.find(key);
  if (it != g_words.end())
    return it->second;
  const float w = getTextWidth(s.c_str(), size);
  return g_words[key] = w > 0.f ? w : langrules::width(s) * size * 0.31f;
}

void measuredTick() // (the window's size changed, or there's too much of it)
{
  const float now = getTextWidth("Leonida 0123", kValueText);
  if (std::fabs(now - g_check) > 1e-6f || g_words.size() > 3000 || g_notes.size() > 200)
    g_words.clear(), g_notes.clear();
  g_check = now;
}

// As big as fits, down to 60%.
float sized(const std::string& s, float size, float room)
{
  const float w = measure(s, size);
  return w <= room ? size : std::max(size * 0.60f, size * room / w);
}

const std::vector<std::string>& wrapped(const std::string& s, float size, float width)
{
  const std::string key = core::fmt("%.5f|%.4f|", size, width) + s;
  const auto it = g_notes.find(key);
  return it != g_notes.end() ? it->second : g_notes[key] = menurows::wrap(s, width, [size](const std::string& t) { return measure(t, size); });
}

// What a row shows: its value without the arrows.
struct Shown
{
  std::string value;
  bool both = false, toggle = false;
};
Shown shownOf(const ui::Item& it)
{
  Shown s;
  s.value = it.value ? it.value() : std::string();
  s.toggle = s.value == "ON" || s.value == "OFF";
  if (s.value.size() > 4 && s.value.front() == '<' && s.value.back() == '>')
    s.value = s.value.substr(2, s.value.size() - 4), s.both = true;
  s.value = lang::tr(s.value);
  return s;
}

// Three dots, one after the other.
void dots(float x, float y, float size, uint32_t color, double now)
{
  for (int i = 0; i < 3; ++i)
  {
    const float t = float(std::fmod(now * 1.6 + 3.0 - double(i) * 0.22, 1.0));
    rounded(x + across(size * 1.9f) * float(i), y, across(size), size, size * 0.5f, faded(color, t < 0.5f ? 1.f : 0.35f));
  }
}

void backdrop()
{
  // One on top of the other from the widest in, each as dark as brings the whole to a smooth curve: side by side their
  // edges would show as stripes.
  const float full = across(shiftstage::kPanel), soft = across(0.26f);
  constexpr int kLayers = 36;
  constexpr float kDark = 0.93f;
  float before = 0.f;
  for (int i = 1; i <= kLayers; ++i)
  {
    const float t = float(i) / float(kLayers), dark = kDark * t * t * (3.f - 2.f * t);
    rect(0.f, 0.f, full + soft * (1.f - t), 1.f, faded(kNight, 1.f - (1.f - dark) / (1.f - before)));
    before = 1.f - (1.f - before) * (1.f - float(int(255.f * (1.f - (1.f - dark) / (1.f - before)))) / 255.f);
  }
}

void hints(float x, float right, const Info& info, bool sub)
{
  const bool pad = input::device() == input::Device::Pad;
  std::vector<std::pair<std::string, std::string>> help = {
      {pad ? "D-pad \xE2\x80\xB9 \xE2\x80\xBA" : "\xE2\x80\xB9 \xE2\x80\xBA", "change"}, {pad ? input::promptBack() : "Esc", sub ? "back" : "leave"}};
  if (info.canLook)
    help.push_back({pad ? "Right stick" : "Mouse", "turn"});
  const float size = 0.0152f, h = 0.026f;
  for (auto& e : help)
  {
    const std::string key = lang::tr(e.first), what = lang::tr(e.second);
    const float kw = measure(key, size) + across(0.018f), ww = measure(what, size);
    if (x + kw + across(0.008f) + ww > right)
      break;
    rounded(x, kFootY, kw, h, 0.005f, 0xE9EEF5FF);
    text(key, x + kw * 0.5f, kFootY + (h - size) * 0.5f - 0.001f, size, 0x0E1626FF, 1);
    text(what, x + kw + across(0.008f), kFootY + (h - size) * 0.5f - 0.001f, size, kSoft);
    x += kw + ww + across(0.030f);
  }
}

// ---- The Bare look: the choices as a plain list ----
float wide(const std::string& s, float size)
{
  return bare::width(s, size);
}
float shrunk(const std::string& s, float size, float room)
{
  const float w = wide(s, size);
  return w <= room ? size : std::max(size * 0.60f, size * room / w);
}

void drawBare(const ui::View& view, const Info& info, double now)
{
  const ui::Items& items = *view.items;
  const int last = int(items.size()) - 1;
  const float x = across(0.0285f), right = across(kRight), w = right - x;
  const bool sub = view.path.size() > 1;
  auto say = [](const std::string& s, float sx, float sy, float size, uint32_t color, int align = 0) { text(s, sx, sy, size, color, align, 3); };
  say(lang::tr(sub ? view.path.back() : "Start of shift"), x, 0.040f, bare::kHead * 1.12f, kWhite);
  say(info.callsign, right, 0.0465f, bare::kText, 0xBCC8DBFF, 2);
  float y = 0.084f;
  if (!info.rank.empty())
  {
    const std::string rank = lang::tr(info.rank), next = lang::tr(info.next);
    say(rank, x, y, bare::kText, 0xF0CF72FF);
    const float room = w - wide(rank, bare::kText) - 0.010f;
    if (room > 0.f)
      say(next, right, y + 0.0012f, shrunk(next, bare::kSmall, room), 0xBCC8DBFF, 2);
    y += 0.036f;
  }
  else
    y += 0.010f;
  constexpr float kGap = 0.016f;
  const float rowH = std::min(0.0385f, (0.800f - kGap - y) / float(std::max(1, last + 1)));
  for (int i = 0; i <= last; ++i)
  {
    const ui::Item& it = items[size_t(i)];
    const Shown s = shownOf(it);
    const bool sel = i == view.sel, start = i == last, off = !it.hint.empty();
    if (start)
      y += kGap;
    if (sel)
      rect(0.f, y, right + across(0.016f), rowH, bare::kBlue);
    const float mid = y + rowH * 0.5f;
    const std::string label = lang::tr(it.label);
    const float ls = shrunk(label, bare::kText, start || s.value.empty() ? w : w * 0.46f);
    say(label, x, mid - ls * 0.62f, ls, start && off ? 0xBCC8DBFF : kWhite);
    float edge = right;
    if (off && !start)
    {
      const std::string tag = lang::tr(it.hint);
      say(tag, edge, mid - bare::kText * 0.62f, bare::kText, sel ? kWhite : 0xFFC04DFF, 2);
      edge -= wide(tag, bare::kText) + 0.008f;
    }
    if (!sub && !s.toggle && !it.adjust && it.select && !start) // (it opens a page)
    {
      say("\xE2\x80\xBA", edge, mid - bare::kText * 0.62f, bare::kText, sel ? kWhite : 0x9FB0C8FF, 2);
      edge -= 0.010f;
    }
    if (!s.value.empty() && s.value != ">")
    {
      std::string value = s.toggle ? lang::tr(s.value == lang::tr("ON") ? "On" : "Off") : s.value;
      if (sel && it.adjust && !s.toggle)
        value = "\xE2\x80\xB9 " + value + " \xE2\x80\xBA";
      const float size = shrunk(value, bare::kText, edge - x - wide(label, ls) - 0.012f);
      say(value, edge, mid - size * 0.62f, size, sel ? kWhite : off ? 0x9FB0C8FF : 0xD3DCEAFF, 2);
    }
    y += rowH;
  }
  y += 0.016f;
  const ui::Item& at = items[size_t(std::max(0, std::min(last, view.sel)))];
  for (const std::string& l : bare::wrapped(lang::tr(at.desc), bare::kSmall, w))
  {
    if (y > 0.935f)
      break;
    say(l, x, y, bare::kSmall, 0xD3DCEAFF);
    y += 0.0215f;
  }
  if (!info.busy.empty())
  {
    const std::string s = lang::tr(info.busy);
    const float size = bare::kText, tw = wide(s, size), bx = shiftstage::middle(aspect()) - (tw + across(0.030f)) * 0.5f, by = 0.930f;
    for (const float sx : {-1.f, 1.f})
      for (const float sy : {-1.f, 1.f})
        say(s, bx + across(0.001f) * sx, by + 0.001f * sy, size, 0x000000C0);
    say(s, bx, by, size, kWhite);
    dots(bx + across(0.012f) + tw, by + size * 0.62f, 0.006f, kGold, now);
  }
  const bool pad = input::device() == input::Device::Pad;
  if (at.select)
    g_prompts.push_back({input::promptOk(), "Select"});
  if (at.adjust)
    g_prompts.push_back({input::promptAdjust(), "Change"});
  g_prompts.push_back({pad ? input::promptBack() : std::string("Esc"), sub ? "Back" : "Leave"});
  if (info.canLook)
    g_prompts.push_back({pad ? "RS" : "Mouse", "Turn"});
  bare::prompts(g_prompts, 1.f);
}
} // namespace

float aspect()
{
  static float s_aspect = 16.f / 9.f;
  static double s_next = 0;
  const double now = core::now();
  if (now >= s_next)
  {
    s_next = now + 1.0;
    DWORD pid = 0;
    const HWND fg = GetForegroundWindow();
    if (fg)
      GetWindowThreadProcessId(fg, &pid);
    RECT r{};
    if (fg && pid == GetCurrentProcessId() && GetClientRect(fg, &r) && r.right > 0 && r.bottom > 0)
      s_aspect = float(r.right) / float(r.bottom);
  }
  return s_aspect;
}

void draw(const ui::View& view, const Info& info, float shade, double now)
{
  g_cmds.clear();
  g_prompts.clear();
  if (!view.items || view.items->empty())
    return;
  measuredTick();
  const ui::Items& items = *view.items;
  const int last = int(items.size()) - 1;
  if (shade > 0.f)
    rect(0.f, 0.f, 1.f, 1.f, faded(0x04070EFF, shade));
  backdrop();
  if (bare::on())
    return drawBare(view, info, now);
  const float x = across(kLeft), right = across(kRight), w = right - x;
  const bool sub = view.path.size() > 1; // a page behind the first

  // Who you are on the radio.
  shield(x, kTop, 0.034f);
  text(lang::tr(sub ? view.path.back() : "Start of shift"), x + across(0.040f), kTop + 0.0065f, 0.0200f, kSoft);
  text(info.callsign, right, kTop + 0.0050f, 0.0235f, kGold, 2, 2);

  // The agency, as the headline.
  {
    const ui::Item& it = items[0];
    const Shown s = shownOf(it);
    const bool sel = view.sel == 0, turns = bool(it.adjust);
    if (sel)
      rounded(x - across(0.014f), kHead, w + across(0.028f), kHeadH, 0.010f, kPick);
    const float room = w - across(turns ? 0.060f : 0.f), size = std::min(kHeadText, sized(s.value, kHeadText * 0.92f, room) / 0.92f);
    text(s.value, x, kHead + (kHeadH - size) * 0.5f - 0.003f, size, kWhite, 0, 2);
    const float cy = kHead + kHeadH * 0.5f;
    if (turns)
    {
      arrow(right - across(0.034f), cy, 0.0105f, -1, sel ? kWhite : kDim);
      arrow(right - across(0.004f), cy, 0.0105f, 1, sel ? kWhite : kDim);
    }
  }

  // Career mode: how far you are.
  if (!info.rank.empty())
  {
    const std::string rank = lang::tr(info.rank);
    text(rank, x, kRankY, 0.0175f, kGold);
    text(lang::tr(info.next), right, kRankY + 0.0010f, 0.0158f, kSoft, 2);
    rounded(x, kRankY + 0.0270f, w, 0.0050f, 0.0025f, 0xFFFFFF1E);
    rounded(x, kRankY + 0.0270f, std::max(across(0.005f), w * std::max(0.f, std::min(1.f, info.part))), 0.0050f, 0.0025f, kGold);
  }
  else if (!sub)
    rect(x, kRankY + 0.0270f, w, 0.0010f, 0xFFFFFF22);

  // The choices.
  const float top = sub ? kSubRows : kRows;
  const float rowH = std::min(kRowH, (kButtonY - kSubNote - top) / float(std::max(1, last - 1)));
  float y = top;
  for (int i = 1; i < last; ++i)
  {
    const ui::Item& it = items[size_t(i)];
    const Shown s = shownOf(it);
    const bool sel = i == view.sel;
    if (sel)
      rounded(x - across(0.014f), y + 0.0015f, w + across(0.028f), rowH - 0.003f, 0.008f, kPick);
    else if (i + 1 != view.sel && i + 1 < last)
      rect(x, y + rowH, w, 0.0009f, 0xFFFFFF12);
    const float mid = y + rowH * 0.5f, vx = x + across(kValueX);
    {
      const std::string label = lang::tr(it.label);
      const float size = sized(label, kLabelText, across(kValueX - 0.012f));
      text(label, x, mid - size * 0.62f, size, sel ? 0xDCE6FFFF : kDim);
    }
    float room = right - vx - across(0.030f);
    if (s.toggle)
    {
      const bool on = s.value == lang::tr("ON");
      const float ph = 0.024f, pw = across(0.044f), dot = 0.017f;
      rounded(vx, mid - ph * 0.5f, pw, ph, ph * 0.5f, on ? 0x2FBF71FF : 0x3E495CFF);
      rounded(on ? vx + pw - across(dot + 0.0035f) : vx + across(0.0035f), mid - dot * 0.5f, across(dot), dot, dot * 0.5f, kWhite);
      text(s.value, vx + pw + across(0.012f), mid - 0.0170f * 0.62f, 0.0170f, sel ? kWhite : kSoft);
    }
    else
    {
      if (!it.hint.empty())
      {
        const std::string tag = lang::tr(it.hint);
        const float ts = 0.0145f, tw = measure(tag, ts) + across(0.016f), th = 0.0245f;
        const float tx = right - tw - (sel ? across(0.050f) : 0.f);
        rounded(tx, mid - th * 0.5f, tw, th, 0.006f, 0xFFB84AFF);
        text(tag, tx + tw * 0.5f, mid - ts * 0.62f, ts, kInk, 1);
        room = tx - vx - across(0.010f);
      }
      else if (sel)
        room -= across(0.022f);
      const float size = sized(s.value, kValueText, room);
      text(s.value, vx, mid - size * 0.62f, size, it.hint.empty() ? sel ? kWhite : 0xE6ECF6FF : 0xC3CBD8FF);
    }
    if (!sub && !s.toggle && !it.adjust && it.select) // (it opens a page)
      arrow(right - across(0.004f), mid, 0.0080f, 1, sel ? kWhite : kDim);
    if (sel && !s.toggle && it.adjust)
    {
      arrow(right - across(0.030f), mid, 0.0080f, -1, kWhite);
      arrow(right - across(0.004f), mid, 0.0080f, 1, kWhite);
    }
    y += rowH;
  }

  // What the row does, in a few lines.
  const ui::Item& at = items[size_t(std::max(0, std::min(last, view.sel)))];
  y = std::max(y + 0.016f, top + kRowH * 6.f + 0.016f);
  for (const std::string& l : wrapped(lang::tr(at.desc), kNoteText, w))
  {
    if (y + kNoteText > kButtonY - 0.012f)
      break;
    text(l, x, y, kNoteText, kSoft);
    y += kNoteText * 1.36f;
  }

  // Start.
  {
    const ui::Item& it = items[size_t(last)];
    const bool sel = view.sel == last, off = !it.hint.empty();
    if (sel)
      rounded(x - across(0.0185f), kButtonY - 0.0045f, w + across(0.037f), kButtonH + 0.009f, 0.0135f, off ? 0xFFB84AFF : kWhite);
    rounded(x - across(0.014f), kButtonY, w + across(0.028f), kButtonH, 0.010f, off ? 0x4A505CFF : sel ? 0xF4D06AFF : kGold);
    const std::string label = lang::tr(it.label);
    const float size = std::min(0.0335f, sized(label, 0.0300f, w * 0.9f) * 1.115f);
    text(label, x + w * 0.5f, kButtonY + (kButtonH - size) * 0.5f - 0.002f, size, off ? 0xC9CFD9FF : kInk, 1, 2);
  }
  hints(x, right, info, sub);

  // Under the picture: what isn't in it yet.
  if (!info.busy.empty())
  {
    const std::string s = lang::tr(info.busy);
    const float size = 0.0180f, tw = measure(s, size), h = 0.040f, bw = tw + across(0.072f);
    const float bx = shiftstage::middle(aspect()) - bw * 0.5f, by = 0.918f;
    rounded(bx, by, bw, h, h * 0.5f, faded(kNight, 0.86f));
    text(s, bx + across(0.020f), by + (h - size) * 0.5f - 0.0015f, size, kWhite);
    dots(bx + across(0.030f) + tw, by + (h - 0.007f) * 0.5f, 0.007f, kGold, now);
  }
}

void cover(const Cover& c, float alpha, double now)
{
  g_cmds.clear();
  g_prompts.clear();
  if (alpha <= 0.f)
    return;
  measuredTick();
  rect(0.f, 0.f, 1.f, 1.f, faded(0x04070EFF, alpha));
  if (bare::on())
  {
    const float x = across(0.0285f);
    text(lang::tr(c.title), x, 0.812f, 0.0320f, faded(kWhite, alpha), 0, 3);
    text(c.callsign, x, 0.854f, bare::kText, faded(0xBCC8DBFF, alpha), 0, 3);
    const std::string s = lang::tr(c.line);
    text(s, x, 0.886f, bare::kText, faded(0xD3DCEAFF, alpha), 0, 3);
    if (!s.empty())
      dots(x + bare::width(s, bare::kText) + across(0.010f), 0.886f + bare::kText * 0.62f, 0.006f, faded(kGold, alpha), now);
    return;
  }
  const float x = across(kLeft);
  shield(x, 0.780f, 0.050f * std::min(1.f, alpha * 1.2f));
  text(lang::tr(c.title), x + across(0.056f), 0.772f, 0.0480f, faded(kWhite, alpha), 0, 2);
  text(c.callsign, x + across(0.056f), 0.826f, 0.0270f, faded(kGold, alpha), 0, 2);
  const std::string s = lang::tr(c.line);
  text(s, x, 0.880f, 0.0185f, faded(kSoft, alpha));
  if (!s.empty())
    dots(x + measure(s, 0.0185f) + across(0.010f), 0.8865f, 0.007f, faded(kGold, alpha), now);
}

void redraw()
{
  for (const Cmd& c : g_cmds)
    run(c);
  bare::prompts(g_prompts, 1.f);
}

void clear()
{
  g_cmds.clear();
  g_prompts.clear();
}
} // namespace shiftpanel
