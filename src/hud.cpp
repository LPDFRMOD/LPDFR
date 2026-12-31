// LPDFR's on-screen pieces outside the menu: the status bar along the top, radio transmissions on a handheld-radio
// card, conversations as subtitles, notification cards and the Leonida driver license a person hands you.
// Everything slides and fades in and out, and text types itself out as it's said.
#include "hud.h"
#include "cards.h"

#include "bare.h"
#include "barerules.h"
#include "lang.h"
#include "menurows.h"
#include "police.h"
#include "ui.h"

#include <cctype>
#include <cmath>
#include <deque>
#include <unordered_map>

namespace hud
{
namespace
{
// ---- Helpers ----
float aspect() // window height over width
{
  static float s_aspect = 9.f / 16.f;
  static double s_next = 0;
  const double now = core::now();
  if (now >= s_next)
  {
    s_next = now + 2.0;
    const HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg)
      GetWindowThreadProcessId(fg, &pid);
    RECT r{};
    if (fg && pid == GetCurrentProcessId() && GetClientRect(fg, &r) && r.right > 0 && r.bottom > 0)
      s_aspect = float(r.bottom) / float(r.right);
  }
  return s_aspect;
}

float tw(const std::string& s, float size, int font = 0)
{
  // (Chinese and the like are in none of the fonts: Windows draws them with the same other one in each.)
  const float letters = langrules::width(s);
  const float w = font == 0 || letters > float(langrules::letters(s)) ? getTextWidth(s.c_str(), size) : 0.f;
  return w > 0.f ? w : letters * size * (font == 2 ? 0.27f : 0.31f);
}

uint32_t fade(uint32_t c, float a)
{
  a = std::max(0.f, std::min(1.f, a));
  const uint32_t al = uint32_t(float(c & 0xFF) * a);
  return al == 0 ? 0 : (c & 0xFFFFFF00u) | al;
}

float ease(float t) // ease-out cubic, 0..1
{
  t = std::max(0.f, std::min(1.f, t));
  return 1.f - (1.f - t) * (1.f - t) * (1.f - t);
}

void text(const std::string& s, float x, float y, float size, uint32_t c, int align = 0, int font = 0)
{
  if (!(c & 0xFF) || s.empty())
    return;
  if (font)
    drawTextFont(s.c_str(), x, y, size, c, align, font);
  else
    drawText(s.c_str(), x, y, size, c, align);
}

// The first `n` characters of a text (whole UTF-8 characters).
std::string firstChars(const std::string& s, size_t n)
{
  size_t i = 0, count = 0;
  while (i < s.size() && count < n)
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    ++count;
  }
  return s.substr(0, std::min(i, s.size()));
}

// Words into lines no wider than `width` at `size`. Kept: a card is drawn every frame, and measuring takes a while.
std::vector<std::string> wrap(const std::string& s, float size, float width, int font = 0)
{
  if (s.empty())
    return {};
  static std::unordered_map<std::string, std::vector<std::string>> kept;
  static float check = 0.f;
  const float now = tw("Leonida 0123", 0.0158f); // another one when the window changes size
  if (std::fabs(now - check) > 1e-6f || kept.size() > 120)
    kept.clear(), check = now;
  const std::string key = core::fmt("%.4f|%.4f|%d|", size, width, font) + s;
  const auto it = kept.find(key);
  if (it != kept.end())
    return it->second;
  return kept[key] = menurows::wrap(s, width, [&](const std::string& t) { return tw(t, size, font); });
}

// How many characters LINES have together, and how many of them are out AGE seconds into the SECONDS they take.
size_t typed(const std::vector<std::string>& lines, float age, float seconds)
{
  size_t all = 0;
  for (const std::string& l : lines)
    all += langrules::letters(l);
  return age >= seconds ? all : size_t(float(all) * std::max(0.f, age) / seconds);
}

void poly(std::initializer_list<float> xy, uint32_t c)
{
  if (!(c & 0xFF))
    return;
  std::vector<float> v(xy);
  drawPoly(v.data(), int(v.size() / 2), c);
}

void circle(float cx, float cy, float rh, uint32_t c, int n = 20)
{
  if (!(c & 0xFF))
    return;
  float pts[64 * 2];
  const float rw = rh * aspect();
  for (int i = 0; i < n; ++i)
  {
    const float a = 6.2831853f * float(i) / float(n);
    pts[i * 2] = cx + std::cos(a) * rw;
    pts[i * 2 + 1] = cy + std::sin(a) * rh;
  }
  drawPoly(pts, n, c);
}

// A rectangle with rounded corners (r as a fraction of the window's height).
void rounded(float x, float y, float w, float h, float r, uint32_t c)
{
  if (!(c & 0xFF))
    return;
  const float rw = std::min(r * aspect(), w * 0.5f), rh = std::min(r, h * 0.5f);
  float pts[20 * 2];
  const float cx[4] = {x + w - rw, x + rw, x + rw, x + w - rw}, cy[4] = {y + rh, y + rh, y + h - rh, y + h - rh};
  for (int i = 0; i < 20; ++i)
  {
    const int k = i / 5;
    const float a = 1.5707963f * float(k) + 1.5707963f * float(i % 5) / 4.f;
    pts[i * 2] = cx[k] + std::cos(a) * rw;
    pts[i * 2 + 1] = cy[k] - std::sin(a) * rh;
  }
  drawPoly(pts, 20, c);
}

void vgrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom, int steps = 8)
{
  auto ch = [](uint32_t c, int s) { return int((c >> s) & 0xFF); };
  for (int i = 0; i < steps; ++i)
  {
    const float t = float(i) / float(std::max(1, steps - 1));
    uint32_t c = 0;
    for (int s : {24, 16, 8, 0})
      c |= uint32_t(int(float(ch(top, s)) + (float(ch(bottom, s)) - float(ch(top, s))) * t) & 0xFF) << s;
    drawRect(x, y + h * float(i) / float(steps), w, h / float(steps) + 0.0006f, c);
  }
}

void shield(float x, float y, float h, uint32_t c, uint32_t inner)
{
  const float w = h * 0.8f * aspect();
  poly({x, y, x + w, y, x + w, y + h * 0.62f, x + w * 0.5f, y + h, x, y + h * 0.62f}, c);
  const float m = h * 0.18f;
  drawRect(x + m * aspect(), y + m, w - 2.f * m * aspect(), h * 0.38f, inner);
}

// ---- Status bar ----
struct BarState
{
  State last = State::Patrol;
  double changedAt = -10.0;
  std::string lastHint;
  double hintAt = -10.0;
  float end = 0.f; // its bottom edge, or its hint's, as it was drawn last
  double drawnAt = -10.0;
};
BarState g_bar;

} // namespace

const char* stateName(State s)
{
  switch (s)
  {
  case State::Patrol: return "ON PATROL";
  case State::Dispatch: return "DISPATCH";
  case State::EnRoute: return "EN ROUTE";
  case State::OnScene: return "ON SCENE";
  case State::Pursuit: return "PURSUIT";
  case State::Busy: return "10-6";
  case State::TrafficStop: return "10-11";
  case State::Custody: return "10-15";
  case State::Emergency: return "10-99";
  }
  return "";
}

uint32_t stateColor(State s)
{
  switch (s)
  {
  case State::Patrol: return 0x2FBF71FF;
  case State::Dispatch: return 0xFFB020FF;
  case State::EnRoute: return 0x3D7BFFFF;
  case State::OnScene: return 0xFF4B4BFF;
  case State::Pursuit: return 0xFF2D2DFF;
  case State::Busy: return 0x8A96A8FF;
  case State::TrafficStop: return 0xFFB020FF;
  case State::Custody: return 0xB07CFFFF;
  case State::Emergency: return 0xFF2D2DFF;
  }
  return 0xFFFFFFFF;
}

namespace
{

// ---- Radio transmissions ----
struct Transmission
{
  std::string from, text;
  double at;
  float y = -1.f; // the Bare look: where it stands now (-1: it hasn't been drawn)
};
std::deque<Transmission> g_radio;
constexpr float kRadioCps = 55.f;

// ---- Conversation ----
struct Line
{
  std::string speaker, line, you;
  std::vector<std::string> notes;
  int mood = 0;
  double at = -100.0;
};
Line g_line;
constexpr float kTalkCps = 48.f;

// ---- Push to talk ----
struct Ptt
{
  std::string to;
  int level = 0;
  double seen = -100.0, since = -100.0; // last frame it was held, when it started
  std::string heard;
  std::string example; // something you could say to them
  bool understood = false;
  double heardAt = -100.0;
  float levels[16] = {};
};
Ptt g_ptt;

// ---- Notifications ----
struct Note
{
  std::string text;
  double at, life;         // when it came, and when it goes (from AT)
  double again = -100.0;   // the same one came once more: it lights up
  float y = -1.f;          // as a transmission's
};
std::deque<Note> g_notes;

// ---- License plate ----
PlateCard g_plate;
double g_plateAt = -100.0, g_plateFor = 0.0;

// ---- ID card ----
IdCard g_card;
double g_cardAt = -100.0, g_cardFor = 0.0;
float g_dialogueTop = 1.f; // the subtitle's top edge last frame (1: none showing)
float g_radioX = 0.012f;   // the radio cards' left edge: beside the police menu while it's open
bool g_under = false;      // the MDT is up: everything under it, right of the map
constexpr float kUnder = 0.752f;
float g_reportEnd = 0.f;   // the report card's bottom edge this frame (0: none showing)

// What's said stays until the voice has said it (the voices speak the English, whatever language is on the screen).
double radioLife(const std::string& s)
{
  return std::max(double(s.size()) / kRadioCps + 5.5, langrules::speakingTime(s));
}

// What has been up for long enough goes.
void pruneRadio(double now)
{
  // (A long one outlives the short ones after it: those don't leave a gap above it.)
  for (auto it = g_radio.begin(); it != g_radio.end();)
    it = now - it->at > radioLife(it->text) ? g_radio.erase(it) : it + 1;
}
void pruneNotes(double now)
{
  for (auto it = g_notes.begin(); it != g_notes.end();)
    it = now - it->at > it->life ? g_notes.erase(it) : it + 1;
  while (g_notes.size() > 4) // (the one with the least time left goes, but not the newest: nobody has seen it yet)
    g_notes.erase(std::min_element(g_notes.begin(), g_notes.end() - 1,
                                   [](const Note& a, const Note& b) { return a.at + a.life < b.at + b.life; }));
}
float talkLife()
{
  return std::max(float(g_line.line.size()) / kTalkCps + 4.5f, float(langrules::speakingTime(g_line.line))) + 0.8f * float(g_line.notes.size());
}

// ===================================================================================================================
void drawRadio(double now)
{
  pruneRadio(now);
  // The police menu covers the left edge (x .015-.265): the cards slide over beside it while it's open.
  const float wantX = g_under ? 0.186f : ui::isOpen() ? 0.28f : 0.012f;
  g_radioX += (wantX - g_radioX) * (g_under ? 1.f : 0.2f);
  if (std::fabs(wantX - g_radioX) < 0.001f)
    g_radioX = wantX;
  const float x0 = g_radioX, w = 0.255f, size = 0.0158f, lineH = 0.0215f, headH = 0.026f;
  float y = g_under ? kUnder : 0.085f;
  // Newest on top.
  for (auto it = g_radio.rbegin(); it != g_radio.rend(); ++it)
  {
    if (g_under && y > 0.88f)
      break;
    const Transmission& t = *it;
    const float age = float(now - t.at);
    const float typeTime = float(t.text.size()) / kRadioCps;
    const float life = float(radioLife(t.text));
    const float in = ease(age / 0.25f), out = std::min(1.f, (life - age) / 0.5f);
    const float a = std::min(in, out);
    const float x = x0 - (1.f - in) * 0.08f;
    const std::vector<std::string> lines = wrap(lang::tr(t.text), size, w - 0.028f, 3);
    const float bodyH = lineH * float(lines.size()) + 0.026f;
    const float h = headH + bodyH;
    drawRect(x + 0.003f, y + 0.005f, w, h, fade(0x00000070, a));
    // header: the radio, the channel, signal
    drawRect(x, y, w, headH, fade(0x0D1A14EE, a));
    drawRect(x, y, w, 0.0012f, fade(0x9CF0B040, a));
    const float ix = x + 0.009f, iy = y + 0.005f;
    drawRect(ix, iy + 0.004f, 0.009f, 0.015f, fade(0x9CF0B0FF, a));        // the radio
    drawRect(ix + 0.0015f, iy + 0.006f, 0.006f, 0.005f, fade(0x0D1A14FF, a)); // its screen
    drawRect(ix + 0.006f, iy - 0.002f, 0.0012f, 0.007f, fade(0x9CF0B0FF, a)); // antenna
    const bool typing = age < typeTime;
    text(lang::tr(core::fmt("CH 1  \xC2\xB7  %s", t.from.c_str())), ix + 0.016f, y + 0.0055f, 0.0128f, fade(0x9CF0B0FF, a), 0, 3);
    // signal bars, and TX blinking while it's coming in
    for (int b = 0; b < 4; ++b)
    {
      const float bh = 0.004f + 0.0025f * float(b);
      drawRect(x + w - 0.038f + float(b) * 0.0045f, y + 0.019f - bh, 0.003f, bh, fade(b < 3 || typing ? 0x9CF0B0FF : 0x2C5A3CFF, a));
    }
    if (typing && std::fmod(now, 0.5) < 0.3)
      circle(x + w - 0.046f, y + 0.013f, 0.0032f, fade(0xFF4B4BFF, a));
    // body: the words, typed as they come in; a waveform while they do
    vgrad(x, y + headH, w, bodyH, fade(0x08130DE8, a), fade(0x050B08E8, a), 5);
    drawRect(x, y + headH, 0.0028f, bodyH, fade(t.from == "DISPATCH" ? 0x2FBF71FF : 0x3D7BFFFF, a));
    const size_t shown = typed(lines, age, typeTime);
    size_t used = 0;
    float ly = y + headH + 0.006f;
    for (const std::string& l : lines)
    {
      if (used >= shown)
        break;
      const std::string part = firstChars(l, shown - used);
      text(part, x + 0.012f, ly, size, fade(0xC4F7D2FF, a), 0, 3);
      used += langrules::letters(l);
      ly += lineH;
    }
    const float wy = y + headH + bodyH - 0.010f;
    for (int b = 0; b < 26; ++b)
    {
      const float k = typing ? 0.5f + 0.5f * std::sin(float(now) * 23.f + float(b) * 1.7f) *
                                          std::sin(float(now) * 7.f + float(b) * 0.6f)
                             : 0.05f;
      const float bh = 0.0015f + 0.0065f * std::fabs(k);
      drawRect(x + 0.012f + float(b) * 0.0088f, wy - bh * 0.5f, 0.0042f, bh, fade(typing ? 0x2FBF71C0 : 0x2FBF7160, a));
    }
    y += h + 0.008f;
  }
}

void drawDialogue(double now)
{
  g_dialogueTop = 1.f;
  if (g_line.at < 0.0)
    return;
  const float age = float(now - g_line.at);
  const float typeTime = float(g_line.line.size()) / kTalkCps;
  const float life = talkLife();
  if (age > life)
    return;
  const float a = std::min(ease(age / 0.2f), std::min(1.f, (life - age) / 0.45f));
  const float w = 0.46f, size = 0.0195f, lineH = 0.026f;
  const std::vector<std::string> lines = wrap(lang::tr(g_line.line), size, w - 0.04f);
  const float youH = g_line.you.empty() ? 0.f : 0.024f;
  const float h = 0.012f + youH + 0.026f + lineH * float(lines.size()) + 0.018f * float(g_line.notes.size()) + 0.010f;
  const float x = 0.5f - w * 0.5f;
  const float y = (g_under ? (ui::hintsUp() ? 0.893f : 0.985f) : 0.865f) - h - (1.f - ease(age / 0.25f)) * 0.02f;
  g_dialogueTop = 0.865f - h;
  const uint32_t moodColor = g_line.mood == 2 ? 0xFF5A4BFF : g_line.mood == 1 ? 0xFFC43DFF : g_line.mood < 0 ? 0x6FA8FFFF : 0x4BE38AFF;
  const std::string moodTag = lang::tr(g_line.mood == 2 ? "HOSTILE" : g_line.mood == 1 ? "NERVOUS" : g_line.mood < 0 ? "OFFICER" : "CALM");
  const std::string speaker = lang::tr(g_line.speaker, false);
  drawRect(x + 0.003f, y + 0.005f, w, h, fade(0x00000060, a));
  vgrad(x, y, w, h, fade(0x0E1628E8, a), fade(0x060A14E8, a), 6);
  drawRect(x, y, 0.0035f, h, fade(moodColor, a));
  drawRect(x, y, w, 0.0012f, fade(0xFFFFFF1C, a));
  float ty = y + 0.008f;
  if (!g_line.you.empty())
  {
    const std::string you = lang::tr("YOU");
    text(you, x + 0.016f, ty + 0.002f, 0.0115f, fade(0x6FA8FFFF, a), 0, 2);
    text("\xE2\x80\x9C" + lang::tr(g_line.you) + "\xE2\x80\x9D", x + std::max(0.040f, 0.022f + tw(you, 0.0115f, 2)), ty, 0.0148f, fade(0xA9B6C8FF, a), 0, 4);
    ty += youH;
  }
  circle(x + 0.020f, ty + 0.010f, 0.0045f, fade(moodColor, a));
  text(speaker, x + 0.030f, ty, 0.0195f, fade(moodColor, a), 0, 2);
  const float nameW = tw(speaker, 0.0195f, 2);
  const float tagW = tw(moodTag, 0.0105f) + 0.010f;
  rounded(x + 0.036f + nameW, ty + 0.003f, tagW, 0.016f, 0.004f, fade((moodColor & 0xFFFFFF00u) | 0x40u, a));
  text(moodTag, x + 0.036f + nameW + tagW * 0.5f, ty + 0.0045f, 0.0105f, fade(moodColor, a), 1);
  ty += 0.026f;
  const size_t shown = typed(lines, age, typeTime);
  size_t used = 0;
  for (const std::string& l : lines)
  {
    if (used >= shown)
      break;
    text(firstChars(l, shown - used), x + 0.020f, ty, size, fade(0xFFFFFFFF, a));
    used += langrules::letters(l);
    ty += lineH;
  }
  if (age >= typeTime)
    for (const std::string& n : g_line.notes)
    {
      text(lang::tr(n), x + 0.020f, ty, 0.0145f, fade(0xFFC43DFF, a));
      ty += 0.018f;
    }
}

void drawPtt(double now)
{
  const bool held = now - g_ptt.seen < 0.15;
  const bool processing = !held && now - g_ptt.seen < 1.2 && g_ptt.heardAt < g_ptt.seen;
  const bool result = !held && now - g_ptt.heardAt < 2.6 && g_ptt.heardAt >= g_ptt.seen - 0.2;
  if (!held && !processing && !result)
    return;
  const float in = held ? ease(float(now - g_ptt.since) / 0.18f) : 1.f;
  const float a = result ? std::min(1.f, float(2.6 - (now - g_ptt.heardAt)) / 0.4f) : in;
  const bool radioMode = g_ptt.to.empty();
  const uint32_t accent = radioMode ? 0xFF4B4BFF : 0x3D7BFFFF;
  const float w = 0.26f, h = 0.050f, x = 0.5f - w * 0.5f, y = 0.098f - (1.f - in) * 0.01f;
  rounded(x + 0.003f, y + 0.005f, w, h, h * 0.5f, fade(0x00000070, a));
  rounded(x, y, w, h, h * 0.5f, fade(0x0A1224F0, a));
  rounded(x + 0.002f, y + 0.002f, w - 0.004f, h * 0.45f, h * 0.45f, fade(0xFFFFFF0C, a));
  // The mic in a disc: it pulses with your voice while you hold the button.
  const float cx = x + h * 0.5f * aspect() + 0.006f, cy = y + h * 0.5f;
  const float lvl = float(g_ptt.level) / 100.f;
  if (held)
    circle(cx, cy, h * 0.42f + 0.010f * lvl, fade((accent & 0xFFFFFF00u) | 0x40u, a));
  circle(cx, cy, h * 0.36f, fade(result ? (g_ptt.understood ? 0x2FBF71FF : 0xFF4B4BFF) : accent, a));
  const uint32_t ink = fade(0x0A1224FF, a);
  if (result)
  {
    if (g_ptt.understood)
    {
      drawLine(cx - 0.006f * aspect() * 1.8f, cy, cx - 0.0015f, cy + 0.006f, 0.0035f, ink);
      drawLine(cx - 0.0015f, cy + 0.006f, cx + 0.008f * aspect() * 1.8f, cy - 0.007f, 0.0035f, ink);
    }
    else
    {
      drawLine(cx - 0.0045f, cy - 0.007f, cx + 0.0045f, cy + 0.007f, 0.0035f, ink);
      drawLine(cx + 0.0045f, cy - 0.007f, cx - 0.0045f, cy + 0.007f, 0.0035f, ink);
    }
  }
  else
  {
    rounded(cx - 0.0042f * aspect() * 1.7f, cy - 0.011f, 0.0084f * aspect() * 1.7f, 0.014f, 0.006f, ink);
    drawLine(cx - 0.006f * aspect() * 1.7f, cy + 0.003f, cx - 0.006f * aspect() * 1.7f, cy + 0.006f, 0.0018f, ink);
    drawLine(cx + 0.006f * aspect() * 1.7f, cy + 0.003f, cx + 0.006f * aspect() * 1.7f, cy + 0.006f, 0.0018f, ink);
    drawLine(cx - 0.006f * aspect() * 1.7f, cy + 0.006f, cx + 0.006f * aspect() * 1.7f, cy + 0.006f, 0.0018f, ink);
    drawLine(cx, cy + 0.006f, cx, cy + 0.011f, 0.0018f, ink);
  }
  // What's happening.
  const float tx = cx + h * 0.42f * aspect() + 0.010f;
  std::string top, bottom;
  uint32_t topColor = 0xFFFFFFFF;
  if (result)
  {
    top = g_ptt.understood ? "HEARD" : "DIDN'T CATCH THAT";
    topColor = g_ptt.understood ? 0x4BE38AFF : 0xFF6A5AFF;
    bottom = g_ptt.understood ? "\xE2\x80\x9C" + g_ptt.heard + "\xE2\x80\x9D" : "Hold the button and say it again";
  }
  else if (processing)
  {
    const int dots = int(now * 4.0) % 4;
    top = "PROCESSING" + std::string(size_t(dots), '.');
    bottom = radioMode ? "CH 1  \xC2\xB7  DISPATCH" : "Talking to " + g_ptt.to;
  }
  else
  {
    top = radioMode ? "TRANSMITTING" : "TALKING TO " + g_ptt.to;
    for (char& c : top)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    topColor = radioMode ? 0xFF8A80FF : 0xA9C8FFFF;
    bottom = !g_ptt.example.empty() ? g_ptt.example
             : radioMode ? std::string("CH 1  \xC2\xB7  DISPATCH  \xC2\xB7  speak now")
                         : std::string("Speak now: ask, order or just talk");
  }
  const float barsW = 0.050f;
  top = lang::tr(top);
  std::string b2 = lang::tr(bottom, !result); // (not what you said yourself)
  const float room2 = w - (tx - x) - barsW - 0.018f;
  if (tw(b2, 0.0128f) > room2)
  {
    // Shortened on whole characters (quotes, "·" and accents are more than one byte).
    while (!b2.empty() && tw(b2 + "...", 0.0128f) > room2)
    {
      size_t n = b2.size() - 1;
      while (n > 0 && (static_cast<unsigned char>(b2[n]) & 0xC0) == 0x80)
        --n;
      b2.erase(n);
    }
    b2 += "...";
  }
  text(top, tx, y + 0.008f, 0.0155f, fade(topColor, a), 0, 2);
  text(b2, tx, y + 0.027f, 0.0128f, fade(0xB8C4D6FF, a), 0, 3);
  // The level meter: your microphone, live.
  const float bx = x + w - barsW - 0.016f, by = y + h * 0.5f;
  for (int i = 0; i < 12; ++i)
  {
    float target = 0.f;
    if (held)
      target = lvl * (0.55f + 0.45f * std::sin(float(now) * 17.f + float(i) * 1.3f)) + 0.05f;
    g_ptt.levels[i] += (target - g_ptt.levels[i]) * 0.35f;
    const float bh = 0.002f + 0.022f * std::max(0.f, g_ptt.levels[i]);
    drawRect(bx + float(i) * 0.0042f, by - bh * 0.5f, 0.0026f, bh, fade(held ? accent : 0x5B6478FF, a));
  }
}

void drawNotes(double now)
{
  pruneNotes(now);
  const float w = 0.235f, size = 0.0148f, lineH = 0.0195f;
  float y = g_under ? std::max(kUnder, g_reportEnd + 0.008f) : 0.085f;
  for (auto it = g_notes.rbegin(); it != g_notes.rend(); ++it)
  {
    if (g_under && y > (ui::hintsUp() ? 0.86f : 0.93f))
      break;
    const float age = float(now - it->at);
    const float in = ease(age / 0.25f), a = std::min(in, std::min(1.f, (float(it->life) - age) / 0.5f));
    const std::vector<std::string> lines = wrap(lang::tr(it->text), size, w - 0.03f);
    const float h = lineH * float(lines.size()) + 0.014f;
    const float x = (g_under ? 0.690f : 0.988f) - w + (1.f - in) * 0.06f;
    drawRect(x + 0.003f, y + 0.004f, w, h, fade(0x00000060, a));
    drawRect(x, y, w, h, fade(0x0B1220EA, a));
    drawRect(x, y, 0.0028f, h, fade(0x3D7BFFFF, a));
    if (const float lit = 1.f - float(now - it->again) / 0.5f; lit > 0.f)
      drawRect(x, y, w, h, fade(0x3D7BFF50, a * lit));
    circle(x + 0.011f, y + 0.007f + lineH * 0.5f, 0.0028f, fade(0x3D7BFFFF, a));
    float ly = y + 0.007f;
    for (const std::string& l : lines)
    {
      text(l, x + 0.019f, ly, size, fade(0xFFFFFFFF, a));
      ly += lineH;
    }
    y += h + 0.006f;
  }
}

void drawPlate(double now)
{
  const float age = float(now - g_plateAt);
  if (age < 0.f || age > float(g_plateFor))
    return;
  const float in = ease(age / 0.35f), a = std::min(in * 1.2f, std::min(1.f, (float(g_plateFor) - age) / 0.5f));
  // 12 x 6 inches on this screen; below the ID card when both show.
  const float w = 0.235f, H = w / (2.f * aspect());
  const bool idShowing = now - g_cardAt < g_cardFor;
  const float x = 0.725f + (1.f - in) * 0.30f, y = !idShowing ? 0.36f : cards::have(g_card) ? 0.66f : 0.64f;
  rounded(x + 0.004f, y + 0.007f, w, H, 0.010f, fade(0x00000070, a));
  // The registration sticker, top right: red and out of date when it has lapsed.
  auto sticker = [&](float sw, float sh, float sx, float sy) {
    const uint32_t col = g_plate.expired ? 0xC8342BFF : (g_plate.year % 2 ? 0x2F6FD6FF : 0x2FA05AFF);
    rounded(sx, sy, sw, sh, 0.003f, fade(col, a));
    text(g_plate.month, sx + sw * 0.5f, sy + sh * 0.08f, sh * 0.40f, fade(0xFFFFFFFF, a), 1, 2);
    text(core::fmt("%02d", g_plate.year % 100), sx + sw * 0.5f, sy + sh * 0.48f, sh * 0.44f, fade(0xFFFFFFFF, a), 1, 2);
  };
  if (cards::plate(g_plate, x, y, w, H, aspect(), a))
    return sticker(w * 0.115f, H * 0.19f, x + w * 0.855f, y + H * 0.055f);
  // Without the pictures: a plain Leonida plate.
  rounded(x, y, w, H, 0.010f, fade(0x9AA3ADFF, a)); // the stamped rim
  rounded(x + 0.003f, y + 0.004f, w - 0.006f, H - 0.008f, 0.008f, fade(0xF7F8F4FF, a));
  // a sunset wash behind the middle, as Leonida's plates have
  for (int i = 0; i < 10; ++i)
  {
    const float t = float(i) / 9.f;
    const uint32_t c = t < 0.5f ? 0xFFD9A8FF : 0xFFE9C8FF;
    drawRect(x + 0.012f, y + H * 0.28f + float(i) * H * 0.045f, w - 0.024f, H * 0.045f, fade((c & 0xFFFFFF00u) | uint32_t(60 - 5 * i), a));
  }
  // bolt holes
  for (float bx : {x + 0.030f, x + w - 0.030f})
    circle(bx, y + H * 0.12f, 0.0035f, fade(0x8A939CFF, a));
  // top: LEONIDA; bottom: the county and the motto
  text("LEONIDA", x + w * 0.5f, y + H * 0.06f, H * 0.20f, fade(0x0B6B45FF, a), 1, 2);
  text(g_plate.county, x + w * 0.5f, y + H * 0.79f, H * 0.11f, fade(0x0B6B45FF, a), 1, 2);
  text("THE VICE STATE", x + 0.016f, y + H * 0.205f, H * 0.068f, fade(0xD9692AFF, a), 0, 3);
  // the characters, split by the orange sun
  const std::string t = g_plate.text;
  const size_t space = t.find(' ');
  const std::string left = space == std::string::npos ? t : t.substr(0, space);
  const std::string right = space == std::string::npos ? std::string() : t.substr(space + 1);
  const float cs = H * 0.44f, cy = y + H * 0.30f;
  if (space == std::string::npos) // a plate of its owner's own words, without the gap: no sun, in the middle
  {
    const float fits = std::min(1.f, (w - 0.030f) / std::max(0.001f, tw(t, cs, 1)));
    text(t, x + w * 0.5f, cy + cs * (1.f - fits) * 0.5f, cs * fits, fade(0x0B4F33FF, a), 1, 1);
  }
  else
  {
    text(left, x + w * 0.5f - 0.016f, cy, cs, fade(0x0B4F33FF, a), 2, 1);
    circle(x + w * 0.5f, cy + cs * 0.52f, H * 0.075f, fade(0xF08A24FF, a));
    poly({x + w * 0.5f - 0.0015f, cy + cs * 0.52f - H * 0.075f, x + w * 0.5f + 0.004f, cy + cs * 0.52f - H * 0.13f,
          x + w * 0.5f + 0.0045f, cy + cs * 0.52f - H * 0.075f},
         fade(0x2E8B3CFF, a)); // a leaf on the sun
    text(right, x + w * 0.5f + 0.016f, cy, cs, fade(0x0B4F33FF, a), 0, 1);
  }
  sticker(0.034f, H * 0.22f, x + w - 0.034f - 0.012f, y + H * 0.05f);
  // a sheen across the plate
  const float sweep = float(std::fmod(now, 3.2) / 3.2);
  const float shx = x - 0.05f + sweep * (w + 0.10f);
  for (int i = 0; i < 5; ++i)
  {
    const float bx = shx + float(i) * 0.004f;
    const float l = std::max(x + 0.004f, bx), r = std::min(x + w - 0.004f, bx + 0.004f);
    if (r > l)
      drawRect(l, y + 0.005f, r - l, H - 0.010f, fade(0xFFFFFF22, a));
  }
}

void drawCard(double now)
{
  const float age = float(now - g_cardAt);
  if (age < 0.f || age > float(g_cardFor))
    return;
  const float in = ease(age / 0.35f), a = std::min(in * 1.2f, std::min(1.f, (float(g_cardFor) - age) / 0.5f));
  // A card's shape (85.6 x 54 mm) on this screen, with the pictures (on a very wide one it is narrower, not squeezed).
  if (cards::have(g_card))
  {
    const float w = std::min(0.300f, 0.345f * 1.586f * aspect()), H = w / (1.586f * aspect());
    const float x = 0.980f - w + (1.f - in) * (w + 0.02f), y = 0.30f;
    rounded(x + 0.004f, y + 0.007f, w, H, 0.018f, fade(0x00000070, a));
    cards::license(g_card, x, y, w, H, aspect(), a);
    return;
  }
  // Without them: a simpler one.
  const float w = 0.275f;
  const float H = std::min(0.36f, w / (1.586f * aspect()));
  const float x = 0.70f + (1.f - in) * 0.30f, y = 0.30f;
  const bool idOnly = g_card.cls == "ID";
  // shadow and card
  rounded(x + 0.004f, y + 0.007f, w, H, 0.012f, fade(0x00000070, a));
  rounded(x, y, w, H, 0.012f, fade(0xE3EFF4FF, a));
  // a faint wave pattern across the card
  for (int i = 0; i < 9; ++i)
  {
    const float yy = y + 0.07f + float(i) * 0.03f;
    if (yy > y + H - 0.01f)
      break;
    for (int s = 0; s < 22; ++s)
    {
      const float xx = x + 0.008f + float(s) * (w - 0.016f) / 22.f;
      const float o = std::sin(float(s) * 0.7f + float(i)) * 0.004f;
      drawRect(xx, yy + o, (w - 0.016f) / 22.f + 0.001f, 0.0012f, fade(0x9CC6D640, a));
    }
  }
  // header band: a sunset over the water, a palm, LEONIDA
  const float hh = 0.058f;
  vgrad(x, y + 0.006f, w, hh - 0.006f, fade(0x0F6E8CFF, a), fade(0x0A4A6EFF, a), 6);
  rounded(x, y, w, 0.016f, 0.012f, fade(0x0F6E8CFF, a));
  circle(x + 0.034f, y + 0.040f, 0.022f, fade(0xFF9A3CFF, a));
  for (int i = 0; i < 4; ++i)
    drawRect(x + 0.016f, y + 0.038f + float(i) * 0.0045f, 0.036f, 0.0018f, fade(0x0B5578FF, a));
  // palm: a trunk and fronds
  const float px = x + 0.056f, py = y + hh;
  poly({px, py, px + 0.002f, py, px + 0.007f, py - 0.040f, px + 0.005f, py - 0.040f}, fade(0x0B3A2EFF, a));
  const float tx = px + 0.006f, tyy = py - 0.040f;
  poly({tx, tyy, tx - 0.018f, tyy + 0.010f, tx - 0.016f, tyy + 0.004f}, fade(0x0B3A2EFF, a));
  poly({tx, tyy, tx + 0.018f, tyy + 0.010f, tx + 0.016f, tyy + 0.004f}, fade(0x0B3A2EFF, a));
  poly({tx, tyy, tx - 0.012f, tyy - 0.008f, tx - 0.004f, tyy - 0.006f}, fade(0x0B3A2EFF, a));
  poly({tx, tyy, tx + 0.012f, tyy - 0.008f, tx + 0.004f, tyy - 0.006f}, fade(0x0B3A2EFF, a));
  text("LEONIDA", x + 0.080f, y + 0.008f, 0.032f, fade(0xFFFFFFFF, a), 0, 1);
  text(lang::tr(idOnly ? "IDENTIFICATION CARD" : "DRIVER LICENSE"), x + w - 0.010f, y + 0.012f, 0.0125f, fade(0xFFE2B0FF, a), 2, 2);
  text("USA", x + w - 0.010f, y + 0.032f, 0.0115f, fade(0xFFFFFFC0, a), 2, 2);
  // portrait
  const float phx = x + 0.010f, phy = y + hh + 0.010f, pw = 0.068f, ph = H - hh - 0.062f;
  vgrad(phx, phy, pw, ph, fade(0x9DB3C2FF, a), fade(0x7F97A8FF, a), 6);
  circle(phx + pw * 0.5f, phy + ph * 0.36f, ph * 0.17f, fade(0x34485AFF, a));
  poly({phx + pw * 0.12f, phy + ph, phx + pw * 0.20f, phy + ph * 0.66f, phx + pw * 0.80f, phy + ph * 0.66f,
        phx + pw * 0.88f, phy + ph},
       fade(0x34485AFF, a));
  // signature under the portrait
  text(g_card.first + " " + g_card.last, phx, phy + ph + 0.008f, 0.020f, fade(0x1C2E5AFF, a), 0, 5);
  // fields
  const float fx = phx + pw + 0.012f;
  float fy = phy - 0.002f;
  auto field = [&](const char* num, const char* label, const std::string& value, float vx, float vy, float vsize,
                   uint32_t vcol) {
    text(std::string(num) + " " + lang::tr(label), vx, vy, 0.0095f, fade(0xB3261EFF, a), 0, 2);
    text(value, vx, vy + 0.011f, vsize, fade(vcol, a), 0, 2);
  };
  field("4d", idOnly ? "ID NO" : "DL", g_card.number, fx, fy, 0.0175f, 0xB3261EFF);
  fy += 0.034f;
  text(g_card.last, fx, fy, 0.0175f, fade(0x0B1A38FF, a), 0, 2);
  text(g_card.first, fx, fy + 0.019f, 0.0165f, fade(0x0B1A38FF, a), 0, 2);
  fy += 0.042f;
  text(g_card.street, fx, fy, 0.0125f, fade(0x0B1A38FF, a), 0, 2);
  text(g_card.city, fx, fy + 0.015f, 0.0125f, fade(0x0B1A38FF, a), 0, 2);
  fy += 0.036f;
  field("3", "DOB", g_card.dob, fx, fy, 0.0145f, 0xB3261EFF);
  field("4b", "EXP", g_card.expires, fx + 0.068f, fy, 0.0145f, 0x0B1A38FF);
  fy += 0.032f;
  field("15", "SEX", g_card.sex, fx, fy, 0.0135f, 0x0B1A38FF);
  field("16", "HGT", g_card.height, fx + 0.030f, fy, 0.0135f, 0x0B1A38FF);
  field("18", "EYES", g_card.eyes, fx + 0.068f, fy, 0.0135f, 0x0B1A38FF);
  field("9", "CLASS", g_card.cls, fx + 0.110f, fy, 0.0135f, 0x0B1A38FF);
  fy += 0.032f;
  field("4a", "ISS", g_card.issued, fx, fy, 0.0125f, 0x0B1A38FF);
  if (g_card.donor)
  {
    circle(fx + 0.074f, fy + 0.016f, 0.0040f, fade(0xD8262BFF, a));
    text(lang::tr("DONOR"), fx + 0.080f, fy + 0.010f, 0.0115f, fade(0xD8262BFF, a), 0, 2);
  }
  // ghost portrait, bottom right
  const float gx = x + w - 0.030f, gy = y + H - 0.050f;
  circle(gx + 0.010f, gy + 0.012f, 0.008f, fade(0x34485A50, a));
  poly({gx, gy + 0.040f, gx + 0.003f, gy + 0.024f, gx + 0.017f, gy + 0.024f, gx + 0.020f, gy + 0.040f}, fade(0x34485A50, a));
  // a hologram sheen sliding across
  const float t = float(std::fmod(now, 3.0) / 3.0);
  const float sx = x - 0.06f + t * (w + 0.12f);
  for (int i = 0; i < 6; ++i)
  {
    const float bx = sx + float(i) * 0.004f;
    const float left = std::max(x + 0.004f, bx), right = std::min(x + w - 0.004f, bx + 0.004f);
    if (right > left)
      drawRect(left, y + 0.004f, right - left, H - 0.008f, fade(0xFFFFFF14, a));
  }
}
} // namespace

// ===================================================================================================================
void underLaptop(bool on)
{
  g_under = on;
}

namespace
{
Status g_status;           // as it was last given
double g_statusAt = -100.0;
bool g_statusNew = false;  // for the frame being drawn (the Bare look draws it with the rest)
}

void statusBar(const Status& s)
{
  if (input::screenTaken())
    return;
  const double now = core::now();
  if (s.state != g_bar.last)
  {
    g_bar.last = s.state;
    g_bar.changedAt = now;
  }
  if (bare::on())
  {
    g_status = s;
    g_statusAt = now;
    g_statusNew = true;
    return;
  }
  const float w = 0.50f, h = 0.050f, x = 0.5f - w * 0.5f, y = 0.010f;
  g_bar.end = y + h + (s.hint.empty() ? 0.f : 0.028f);
  g_bar.drawnAt = now;
  const float pulse = float(now - g_bar.changedAt);
  // body
  drawRect(x + 0.003f, y + 0.005f, w, h, 0x00000060);
  vgrad(x, y, w, h, 0x163266EE, 0x081530EE, 8);
  drawRect(x, y, w, 0.0015f, 0xFFFFFF2E);
  // left: the badge, department and callsign
  const float lw = 0.112f;
  drawRect(x, y, lw, h, 0x0A1630F0);
  shield(x + 0.009f, y + 0.009f, 0.031f, 0xE8C25AFF, 0x0B1A38FF);
  text(lang::tr(s.unit, false), x + 0.031f, y + 0.006f, 0.021f, 0xFFFFFFFF, 0, 2);
  text(s.callsign, x + 0.031f, y + 0.030f, 0.0125f, 0xA9C1E6FF, 0, 3);
  // the status pill: pulses when something new comes in, flashes in a pursuit
  const std::string name = lang::tr(stateName(s.state));
  uint32_t pc = stateColor(s.state);
  if (s.state == State::Pursuit)
    pc = std::fmod(now, 0.6) < 0.3 ? 0xFF2D2DFF : 0x3D7BFFFF;
  else if (s.state == State::Dispatch)
    pc = fade(pc, 0.65f + 0.35f * float(0.5 + 0.5 * std::sin(now * 6.0)));
  const float pw = tw(name, 0.0155f, 2) + 0.020f, px = x + lw + 0.010f, py = y + 0.012f;
  rounded(px, py, pw, 0.026f, 0.006f, pc);
  if (pulse < 0.6f)
    rounded(px - 0.004f * (1.f - pulse / 0.6f) * 2.f, py - 0.004f * (1.f - pulse / 0.6f), pw + 0.016f * (1.f - pulse / 0.6f),
            0.026f + 0.008f * (1.f - pulse / 0.6f), 0.008f, fade(0xFFFFFF80, 1.f - pulse / 0.6f));
  text(name, px + pw * 0.5f, py + 0.0045f, 0.0155f, s.state == State::Busy ? 0xFFFFFFFF : 0x08101FFF, 1, 2);
  // the call or the chase, and where
  const float tx = px + pw + 0.012f, right = x + w - 0.010f;
  float chipsW = 0.f;
  std::vector<std::pair<std::string, uint32_t>> chips;
  if (s.custody)
    chips.push_back({lang::tr(core::fmt("CUSTODY %d", s.custody)), 0xFFC43DFF});
  if (s.backup)
    chips.push_back({lang::tr(core::fmt("UNITS %d", s.backup)), 0x6FA8FFFF});
  for (const auto& c : chips)
    chipsW += tw(c.first, 0.0105f) + 0.016f;
  const std::string shift = lang::tr(s.shift);
  const float clockW = tw(shift, 0.0145f, 3) + 0.020f;
  const float room = right - clockW - chipsW - tx - 0.006f;
  // Shortened to fit, on whole characters (a cut "\xC2\xB7" would show as a box).
  auto fitTo = [](std::string t, float size, float width) {
    if (tw(t, size) <= width)
      return t;
    while (!t.empty() && tw(t + "...", size) > width)
    {
      size_t n = t.size() - 1;
      while (n > 0 && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80)
        --n;
      t.erase(n);
    }
    while (!t.empty() && (t.back() == ' ' || t.back() == ','))
      t.pop_back();
    return t + "...";
  };
  const std::string title =
      fitTo((s.code3 ? lang::tr("CODE 3") + "  \xC2\xB7  " : "") + lang::tr(s.title.empty() ? std::string("Available for calls") : s.title), 0.0165f, room);
  text(title, tx, y + 0.008f, 0.0165f, 0xFFFFFFFF);
  const std::string where = fitTo(lang::tr(s.where), 0.0122f, room - (s.state == State::Dispatch ? 0.06f : 0.f));
  if (!s.key.empty() && s.state == State::Dispatch)
  {
    const float iw = ui::buttonIcons(s.key, tx, y + 0.029f, 0.015f, true);
    text(lang::tr("respond") + "  \xC2\xB7  " + where, tx + iw + 0.004f, y + 0.0295f, 0.0122f, 0xA9B6C8FF);
  }
  else
    text(where, tx, y + 0.0295f, 0.0122f, 0xA9B6C8FF);
  // right: chips, then the shift clock
  float cx = right - clockW - chipsW;
  for (const auto& c : chips)
  {
    const float cw = tw(c.first, 0.0105f) + 0.012f;
    rounded(cx, y + 0.016f, cw, 0.018f, 0.004f, fade(c.second, 0.22f));
    text(c.first, cx + cw * 0.5f, y + 0.0195f, 0.0105f, c.second, 1);
    cx += cw + 0.004f;
  }
  const float kx = right - clockW + 0.008f, ky = y + h * 0.5f;
  circle(kx, ky, 0.0075f, 0xA9C1E6FF);
  circle(kx, ky, 0.0058f, 0x0D1B36FF);
  drawLine(kx, ky, kx, ky - 0.0045f, 0.0012f, 0xA9C1E6FF);
  drawLine(kx, ky, kx + 0.0028f * aspect() * 1.6f, ky, 0.0012f, 0xA9C1E6FF);
  text(shift, kx + 0.008f, y + 0.017f, 0.0145f, 0xE8EEF8FF, 0, 3);
  // bottom: a light bar on Code 3 and in pursuits, a thin line otherwise
  if (s.state == State::Pursuit || (s.code3 && (s.state == State::EnRoute || s.state == State::OnScene)))
  {
    const bool phase = std::fmod(now, 0.9) < 0.45;
    drawRect(x, y + h - 0.004f, w * 0.5f, 0.004f, phase ? 0xFF3B3BFF : 0x7A1C1CFF);
    drawRect(x + w * 0.5f, y + h - 0.004f, w * 0.5f, 0.004f, phase ? 0x24408CFF : 0x3D7BFFFF);
  }
  else
    drawRect(x, y + h - 0.002f, w, 0.002f, fade(stateColor(s.state), 0.8f));
  // the hint under the bar, sliding down when it changes
  // Animated when it's a different hint, not when its numbers change (a distance counting down).
  std::string kind;
  for (char c : s.hint)
    if (!std::isdigit(static_cast<unsigned char>(c)))
      kind += c;
  if (kind != g_bar.lastHint)
  {
    // Slides in when a hint appears or a different one replaces it, never for a changed number.
    if (g_bar.lastHint.empty() || kind.empty() || kind.substr(0, 10) != g_bar.lastHint.substr(0, 10))
      g_bar.hintAt = now;
    g_bar.lastHint = kind;
  }
  if (!s.hint.empty())
  {
    const float in = ease(float(now - g_bar.hintAt) / 0.3f);
    const std::string hint = lang::tr(s.hint);
    const float hw = tw(hint, 0.0135f) + 0.030f, hx = 0.5f - hw * 0.5f, hy = y + h + 0.004f - (1.f - in) * 0.012f;
    drawRect(hx, hy, hw, 0.024f, fade(0x0B1220E6, in));
    drawRect(hx, hy, 0.0028f, 0.024f, fade(s.hintColor, in));
    text(hint, hx + 0.016f, hy + 0.005f, 0.0135f, fade(s.hintColor, in));
  }
}

void listening(const std::string& to, int level)
{
  const double now = core::now();
  const bool begins = now - g_ptt.seen > 0.3;
  if (begins)
    g_ptt.since = now;
  if (begins || g_ptt.to != to)
    g_ptt.example = voice::example();
  g_ptt.seen = now;
  g_ptt.to = to;
  g_ptt.level = std::max(0, std::min(100, level));
}

void heard(const std::string& text, bool understood)
{
  g_ptt.heard = text;
  g_ptt.understood = understood;
  g_ptt.heardAt = core::now();
}

void radio(const std::string& from, const std::string& text)
{
  if (text.empty())
    return;
  g_radio.push_back({from, text, core::now()});
  while (g_radio.size() > 3)
    g_radio.pop_front();
}

void dialogue(const std::string& speaker, int mood, const std::string& line, const std::string& you,
              const std::vector<std::string>& notes)
{
  const double now = core::now();
  // The same line again (said, then shown with your question): update the one showing, don't restart it.
  if (g_line.speaker == speaker && g_line.line == line && now - g_line.at < 1.5)
  {
    if (!you.empty())
      g_line.you = you;
    if (!notes.empty())
      g_line.notes = notes;
    g_line.mood = mood;
    return;
  }
  g_line = Line{speaker, line, you, notes, mood, now};
}

void notify(const std::string& s, double seconds)
{
  // Dispatch's notices go on the notification cards like the rest: the radio card is for what dispatch says out
  // loud (radio::say), which comes with its own card (two cards for one event otherwise, one of them silent).
  const double now = core::now(), life = seconds > 0.0 ? seconds : langrules::readingTime(lang::tr(s));
  // The same one while it's still up (a row pressed again and again): that one stays longer, not another under it.
  for (Note& n : g_notes)
    if (n.text == s && now - n.at < n.life - 0.5)
    {
      n.life = std::max(n.life, now - n.at + life);
      n.again = now;
      return;
    }
  g_notes.push_back({s, now, life});
}

// LPDFR's notifications go to its own cards from the start.
struct RegisterSink
{
  RegisterSink()
  {
    core::setNotifySink([](const std::string& s) { notify(s); });
  }
} g_registerSink;

void plateCard(const PlateCard& p, double seconds)
{
  g_plate = p;
  cards::ready(p);
  g_plateAt = core::now();
  g_plateFor = seconds;
}

void idCard(const IdCard& c, double seconds)
{
  g_card = c;
  cards::ready(c);
  g_cardAt = core::now();
  g_cardFor = seconds;
}

// ---- Reports ----
struct Report
{
  std::string whole; // "Court: Ana Ruiz"
  std::string tag, title;
  std::vector<std::string> lines;
  uint32_t accent = 0x3D7BFFFF;
  double at = -100, life = 0;
};
Report g_report;

// A commendation, what it unlocked and the promotion it brought come at one moment: they're shown one after the other,
// and none of them takes the place of a result you're reading.
std::deque<Report> g_career;
constexpr double kCareerCard = 4.0; // s each, while another one waits

bool careerCard(const Report& r)
{
  for (const char* t : {"Commendation", "Unlocked", "Promotion"})
    if (r.whole.rfind(t, 0) == 0)
      return true;
  return false;
}

void nextCareerCard(double now)
{
  if (g_career.empty() || now - g_report.at < (careerCard(g_report) ? std::min(kCareerCard, g_report.life) : g_report.life))
    return;
  g_report = g_career.front();
  g_report.at = now;
  g_career.pop_front();
  if (!g_career.empty())
    g_report.life = std::min(g_report.life, kCareerCard);
}

void drawReport(double now)
{
  nextCareerCard(now);
  const Report& r = g_report;
  g_reportEnd = 0.f;
  const float age = float(now - r.at);
  if (age < 0.f || age > float(r.life))
    return;
  const float in = ease(age / 0.3f), a = std::min(in * 1.3f, std::min(1.f, (float(r.life) - age) / 0.45f));
  const float w = 0.30f, size = 0.0152f, lineH = 0.0205f, headH = 0.034f;
  std::vector<std::string> lines;
  for (const std::string& l : r.lines)
    for (const std::string& part : wrap(lang::tr(l), size, w - 0.034f))
      lines.push_back(part);
  if (lines.size() > 14) // (what a hearing did to you is ten or eleven)
    lines.resize(14);
  const float bodyH = lineH * float(lines.size()) + 0.020f, h = headH + bodyH;
  // Above the subtitle (a one or two line subtitle starts about .765 down; a taller one showing, above that).
  const float bottom = std::min(0.755f, g_dialogueTop - 0.010f);
  const float x = g_under ? 0.455f : 0.5f - w * 0.5f;
  const float y = (g_under ? std::min(kUnder, 0.985f - h) : std::min(0.585f, bottom - h)) + (1.f - in) * 0.03f;
  g_reportEnd = y + h;
  rounded(x + 0.003f, y + 0.006f, w, h, 0.008f, fade(0x00000070, a));
  rounded(x, y, w, h, 0.008f, fade(0x0B1220F0, a));
  // header: a dark band, a tag in the accent colour, the title
  vgrad(x, y, w, headH, fade(0x16294FF0, a), fade(0x0C1A36F0, a), 4);
  drawRect(x, y, w, 0.0012f, fade(0xFFFFFF22, a));
  // In another language: the title as a whole, then its tag off the front as in report().
  std::string tag = r.tag, title = r.title;
  const std::string said = lang::tr(r.whole);
  if (said != r.whole)
  {
    const size_t colon = said.find(": "), full = said.find("\xEF\xBC\x9A");
    const size_t cut = std::min(colon, full);
    if (r.title != r.whole && cut != std::string::npos && cut < 40)
      tag = lang::upper(said.substr(0, cut)), title = said.substr(cut + (cut == full ? 3 : 2));
    else
      tag = lang::tr("REPORT"), title = said;
  }
  else
    tag = lang::tr(r.tag);
  const float tagW = tw(tag, 0.0118f, 2) + 0.014f;
  rounded(x + 0.010f, y + 0.0085f, tagW, 0.018f, 0.004f, fade(r.accent, a));
  text(tag, x + 0.010f + tagW * 0.5f, y + 0.0095f, 0.0118f, fade(0x0B1220FF, a), 1, 2);
  text(title, x + 0.010f + tagW + 0.008f, y + 0.0085f, 0.0158f, fade(0xFFFFFFFF, a), 0, 2);
  // body: the accent down the left, the lines
  drawRect(x, y + headH, 0.0028f, bodyH, fade(r.accent, a));
  float ly = y + headH + 0.010f;
  for (const std::string& l : lines)
  {
    const bool bullet = l.rfind("- ", 0) == 0;
    if (bullet)
      circle(x + 0.016f, ly + lineH * 0.42f, 0.0024f, fade(r.accent, a));
    text(bullet ? l.substr(2) : l, x + (bullet ? 0.024f : 0.014f), ly, size, fade(0xE8EEF7FF, a));
    ly += lineH;
  }
  // how long it stays: a thin line along the bottom that runs out
  const float left = std::max(0.f, 1.f - age / float(r.life));
  drawRect(x + 0.0028f, y + h - 0.0022f, (w - 0.0028f) * left, 0.0022f, fade((r.accent & 0xFFFFFF00u) | 0x90u, a));
}

void report(const std::string& title, const std::vector<std::string>& lines, double seconds, uint32_t accent)
{
  // "Court: Ana Ruiz" -> tag COURT, title Ana Ruiz; "Vehicle search" -> tag REPORT, title Vehicle search.
  Report r;
  r.whole = title;
  const size_t colon = title.find(": ");
  if (colon != std::string::npos && colon < 20)
    r.tag = title.substr(0, colon), r.title = title.substr(colon + 2);
  else
    r.tag = "REPORT", r.title = title;
  for (char& c : r.tag)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  std::string all = title;
  for (const std::string& l : lines)
    all += " " + l;
  for (char& c : all)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  // (No find: "The judge found no evidence", a weapons charge they're booked for, "You found out 3 of 5 things".)
  const bool find = r.tag != "CASE CLOSED" && all.find("found nothing") == std::string::npos;
  if (accent)
    r.accent = accent;
  else if (r.tag == "COURT" || r.tag == "BOOKED" || r.tag == "END OF WATCH")
    r.accent = 0xE8C25AFF; // gold
  else if (find && (all.find("positive") != std::string::npos || all.find("contraband") != std::string::npos ||
                    all.find("found") != std::string::npos || all.find("over the legal") != std::string::npos ||
                    all.find("weapon") != std::string::npos))
    r.accent = 0xFF5A4AFF; // something found: red
  else if (r.tag == "ON PATROL")
    r.accent = 0xFFB23DFF; // amber
  else
    r.accent = 0x2FBF71FF; // green: nothing found, all clear
  r.lines = lines;
  r.at = core::now();
  r.life = seconds;
  if (careerCard(r))
  {
    g_career.push_back(r);
    if (g_career.size() > 1)
      core::log("report: \"%s\" waits for %d other(s)", title.c_str(), int(g_career.size()) - 1);
    return;
  }
  if (careerCard(g_report) && r.at - g_report.at < std::min(kCareerCard, g_report.life))
    g_career.push_front(g_report); // (it had only just come: once more after this one)
  g_report = r;
}

bool cardShowing()
{
  const double now = core::now();
  return now - g_cardAt < g_cardFor || now - g_plateAt < g_plateFor;
}

struct Marker
{
  float x = 0, y = 0;
  std::string label, sub;
  double at = -10;
};
Marker g_marker;

void marker(float x, float y, const std::string& label, const std::string& sub)
{
  g_marker.x = x;
  g_marker.y = y;
  g_marker.label = lang::tr(label);
  g_marker.sub = lang::tr(sub);
  g_marker.at = core::now();
}

void drawMarker(double now)
{
  if (now - g_marker.at > 0.25)
    return;
  const float bob = 0.006f * float(std::sin(now * 4.0));
  const float x = g_marker.x, tip = g_marker.y - 0.012f + bob;
  const float hw = 0.011f * aspect(), h = 0.020f;
  const uint32_t amber = 0xFFB020FF;
  // The chevron, pointing down at it, with a dark edge so it reads on a bright street.
  poly({x - hw - 0.003f * aspect(), tip - h - 0.003f, x + hw + 0.003f * aspect(), tip - h - 0.003f, x, tip + 0.004f},
       0x000000A0);
  poly({x - hw, tip - h, x + hw, tip - h, x, tip}, amber);
  const float size = 0.0150f;
  const float ly = tip - h - 0.034f;
  const float w = std::max(tw(g_marker.label, size), tw(g_marker.sub, size * 0.85f)) + 0.016f;
  drawRect(x - w * 0.5f, ly - 0.003f, w, 0.031f, 0x0B1220D0);
  drawRect(x - w * 0.5f, ly - 0.003f, w, 0.0025f, amber);
  text(g_marker.label, x, ly, size, 0xFFFFFFFF, 1);
  text(g_marker.sub, x, ly + 0.016f, size * 0.85f, 0xC8D2E6FF, 1);
}

// ===================================================================================================================
// The Bare look (bare.h): the same things as words down the left of the screen, and what people say along the bottom.
namespace
{
constexpr uint32_t kSaysDispatch = 0xFFC04DFF, kSaysYou = 0x62DB9AFF, kSaysUnit = 0x8FB8FFFF;

uint32_t bareColor(State s) // as letters on the picture
{
  switch (s)
  {
  case State::Patrol: return 0x5CDD97FF;
  case State::Dispatch: return kSaysDispatch;
  case State::EnRoute: return 0x86B1FFFF;
  case State::OnScene: return 0xFF8276FF;
  case State::Pursuit: return 0xFF5B4FFF;
  case State::Busy: return 0xCBD4E1FF;
  case State::TrafficStop: return kSaysDispatch;
  case State::Custody: return 0xCBA9FFFF;
  case State::Emergency: return 0xFF5B4FFF;
  }
  return 0xFFFFFFFF;
}

const char* bareState(State s)
{
  switch (s)
  {
  case State::Patrol: return "On patrol";
  case State::Dispatch: return "New call";
  case State::EnRoute: return "En route";
  case State::OnScene: return "On scene";
  case State::Pursuit: return "Pursuit";
  case State::Busy: return "Busy";
  case State::TrafficStop: return "Traffic stop";
  case State::Custody: return "In custody";
  case State::Emergency: return "10-99";
  }
  return "";
}

// One of the pieces down the left.
struct Piece
{
  bare::Block block;
  int worth = 0;           // which ones stay when there isn't room for all
  float* y = nullptr;      // where it stands: it glides when one comes or goes above it
  double* waits = nullptr; // no room for it: its time doesn't run
};

uint32_t between(uint32_t a, uint32_t b, float t)
{
  uint32_t c = 0;
  for (int s : {24, 16, 8, 0})
    c |= uint32_t(float((a >> s) & 0xFF) + (float((b >> s) & 0xFF) - float((a >> s) & 0xFF)) * t) << s;
  return c;
}

Piece bareStatus(double now, float room)
{
  static float s_y = -1.f;
  Piece p;
  p.worth = 100, p.y = &s_y;
  const Status& s = g_status;
  const barerules::Headline h = barerules::headline(bareState(s.state), s.title, s.state == State::TrafficStop || s.state == State::Busy);
  uint32_t c = bareColor(s.state);
  if (s.state == State::Pursuit)
    c = std::fmod(now, 0.9) < 0.45 ? c : 0x86B1FFFF;
  else if (s.state == State::Dispatch)
    c = between(c, 0xFFFFFFFF, 0.55f * float(0.5 + 0.5 * std::sin(now * 6.0)));
  c = between(0xFFFFFFFF, c, std::min(1.f, float(now - g_bar.changedAt) / 0.7f)); // (it lights up when it changes)
  bare::Block& b = p.block;
  bare::add(&b, lang::tr(h.head), bare::kHead, c, room);
  // In custody: how many, when there's more than one (the standard bar's words for it say "in custody" again).
  const std::string title = s.state == State::Custody ? (s.custody > 1 ? core::fmt("%d prisoners", s.custody) : std::string()) : h.rest;
  bare::add(&b, barerules::plain(lang::tr(title)), bare::kText, bare::kWhite, room);
  bare::add(&b, barerules::plain(lang::tr(s.where)), bare::kText, bare::kDim, room);
  std::string more = s.code3 ? lang::tr("Code 3") : std::string();
  const auto also = [&](const std::string& t) { more += (more.empty() ? "" : ", ") + t; };
  if (s.backup)
    also(lang::tr(s.backup == 1 ? std::string("1 unit with you") : core::fmt("%d units with you", s.backup)));
  if (s.custody && s.state != State::Custody)
    also(lang::tr(core::fmt("%d in custody", s.custody)));
  bare::add(&b, more, bare::kText, bare::kDim, room);
  if (s.state == State::Dispatch && !s.key.empty())
    b.lines.push_back({lang::tr("Respond"), bare::kText, bare::kWhite, 0.004f, s.key});
  bare::add(&b, barerules::plain(lang::tr(s.hint)), bare::kText, bare::lifted(s.hintColor), room, 0.012f);
  return p;
}

bool barePtt(double now, float room, Piece* p)
{
  static float s_y = -1.f;
  const bool held = now - g_ptt.seen < 0.15;
  const bool working = !held && now - g_ptt.seen < 1.2 && g_ptt.heardAt < g_ptt.seen;
  bool result = !held && now - g_ptt.heardAt < 2.6 && g_ptt.heardAt >= g_ptt.seen - 0.2;
  // (It went out over the radio: it's there as your transmission.)
  for (const Transmission& t : g_radio)
    result = result && !(g_ptt.to.empty() && t.from == g_status.callsign && t.at > g_ptt.heardAt - 0.5);
  if (!held && !working && !result)
  {
    s_y = -1.f;
    return false;
  }
  p->worth = 95, p->y = &s_y;
  bare::Block& b = p->block;
  b.alpha = result ? std::min(1.f, float(2.6 - (now - g_ptt.heardAt)) / 0.4f) : 1.f;
  const bool missed = result && !g_ptt.understood;
  bare::add(&b, lang::tr(g_ptt.to.empty() ? std::string("You, on the radio") : "You, to " + g_ptt.to), bare::kText,
            missed ? 0xFF8276FF : g_ptt.to.empty() ? kSaysYou : kSaysUnit, room - 0.030f);
  if (held)
    b.level = std::min(1.f, float(g_ptt.level) / 100.f);
  if (result)
    bare::add(&b, missed ? lang::tr("Didn't catch that. Hold the button and say it again.") : "\xE2\x80\x9C" + g_ptt.heard + "\xE2\x80\x9D",
              bare::kText, bare::kWhite, room);
  else if (working)
    bare::add(&b, lang::tr("One moment"), bare::kText, bare::kDim, room);
  else
    bare::add(&b, lang::tr(g_ptt.example.empty() ? std::string("Speak now") : g_ptt.example), bare::kText, bare::kDim, room);
  return true;
}

void bareRadio(double now, float room, std::vector<Piece>* out)
{
  pruneRadio(now);
  int worth = 80;
  for (auto it = g_radio.rbegin(); it != g_radio.rend(); ++it, worth -= 22) // newest on top
  {
    Transmission& t = *it;
    const float age = float(now - t.at), life = float(radioLife(t.text)), typeTime = float(t.text.size()) / kRadioCps;
    Piece p;
    p.worth = worth, p.y = &t.y;
    p.block.alpha = std::min(std::min(1.f, age / 0.16f), (life - age) / 0.5f);
    const bool you = t.from == g_status.callsign, dispatch = t.from == "DISPATCH";
    bare::add(&p.block, lang::tr(you ? std::string("You") : dispatch ? std::string("Dispatch") : t.from, you || dispatch), bare::kText,
              you ? kSaysYou : dispatch ? kSaysDispatch : kSaysUnit, room);
    std::vector<std::string> said = bare::wrapped(lang::tr(t.text), bare::kText, room);
    if (age < typeTime)
      p.block.shown = typed(said, age, typeTime);
    for (std::string& l : said)
      p.block.lines.push_back({std::move(l), bare::kText, bare::kWhite, 0.f, {}});
    out->push_back(std::move(p));
  }
}

bool bareReport(double now, float room, float high, Piece* p)
{
  static float s_y = -1.f;
  nextCareerCard(now);
  const Report& r = g_report;
  const float age = float(now - r.at);
  if (age < 0.f || age > float(r.life))
  {
    s_y = -1.f;
    return false;
  }
  p->worth = 90, p->y = &s_y;
  p->block.alpha = std::min(std::min(1.f, age / 0.16f), (float(r.life) - age) / 0.45f);
  bare::add(&p->block, lang::tr(r.whole), bare::kText * 1.08f, bare::lifted(r.accent), room);
  for (const std::string& l : r.lines)
    bare::add(&p->block, lang::tr(l.rfind("- ", 0) == 0 ? l.substr(2) : l), bare::kText, bare::kWhite, room);
  while (p->block.lines.size() > 2 && bare::height(p->block) > high) // (what a hearing did to you is ten or eleven lines)
    p->block.lines.pop_back();
  return true;
}

void bareNotes(double now, float room, std::vector<Piece>* out)
{
  pruneNotes(now);
  int worth = 70;
  for (auto it = g_notes.rbegin(); it != g_notes.rend(); ++it, worth -= 11)
  {
    const float age = float(now - it->at);
    Piece p;
    p.worth = worth, p.y = &it->y, p.waits = &it->at;
    p.block.alpha = std::min(std::min(1.f, age / 0.16f), (float(it->life) - age) / 0.5f);
    const float lit = std::max(0.f, 1.f - float(now - it->again) / 0.7f);
    bare::add(&p.block, lang::tr(it->text), bare::kText, between(bare::kWhite, bare::kLight, lit), room);
    out->push_back(std::move(p));
  }
}

// One under the other from Y on, for as far as END. Returns where the last one ends.
float bareStack(std::vector<Piece>& pieces, float x, float y, float end, float dt)
{
  constexpr float kGap = 0.020f;
  std::vector<float> heights;
  std::vector<int> worth;
  for (const Piece& p : pieces)
  {
    heights.push_back(bare::height(p.block) + kGap);
    worth.push_back(p.worth);
  }
  const std::vector<bool> show = barerules::fits(heights, worth, end - y + kGap);
  float last = y;
  for (size_t i = 0; i < pieces.size(); ++i)
  {
    Piece& p = pieces[i];
    if (!show[i])
    {
      *p.y = -1.f;
      if (p.waits)
        *p.waits += dt;
      continue;
    }
    *p.y = *p.y < 0.f || std::fabs(*p.y - y) < 0.0005f ? y : *p.y + (y - *p.y) * std::min(1.f, dt * 16.f);
    bare::draw(p.block, x, *p.y);
    y += heights[i];
    last = y - kGap;
  }
  return last;
}

// What somebody says to you, in the middle along the bottom. Returns its top edge (1: nobody does).
float bareTalk(double now)
{
  g_dialogueTop = 1.f;
  if (g_line.at < 0.0)
    return 1.f;
  const float age = float(now - g_line.at), typeTime = float(g_line.line.size()) / kTalkCps, life = talkLife();
  if (age > life)
    return 1.f;
  const float a = std::min(std::min(1.f, age / 0.16f), std::min(1.f, (life - age) / 0.45f));
  constexpr float kRoom = 0.44f, kSaid = 0.0225f, kSaidLine = 0.0290f, kAsked = 0.0175f, kAskedLine = 0.0235f;
  const uint32_t mood = g_line.mood == 2 ? 0xFF8276FF : g_line.mood == 1 ? kSaysDispatch : g_line.mood < 0 ? kSaysUnit : kSaysYou;
  std::string who = lang::tr(g_line.speaker, false);
  if (g_line.mood > 0)
    who += ", " + barerules::low(barerules::quiet(lang::tr(g_line.mood == 2 ? "HOSTILE" : "NERVOUS")));
  who += ":";
  std::vector<std::string> asked, notes;
  if (!g_line.you.empty())
    asked = bare::wrapped("\xE2\x80\x9C" + lang::tr(g_line.you) + "\xE2\x80\x9D", kAsked, kRoom);
  const std::vector<std::string> lines = bare::wrapped(who + " " + lang::tr(g_line.line), kSaid, kRoom);
  for (const std::string& n : g_line.notes)
    for (const std::string& l : bare::wrapped(lang::tr(n), kAsked, kRoom))
      notes.push_back(l);
  const float h = kAskedLine * float(asked.size() + notes.size()) + kSaidLine * float(lines.size());
  const float top = (g_under ? 0.978f : 0.940f) - h;
  float y = top;
  for (const std::string& l : asked)
  {
    bare::words(l, 0.5f, y, kAsked, fade(bare::kDim, a), 1);
    y += kAskedLine;
  }
  // Typed out from where each line will begin; the name is there at once.
  size_t out = langrules::letters(who) + typed(lines, age, typeTime), name = lines.empty() || lines[0].rfind(who, 0) != 0 ? 0 : who.size();
  for (const std::string& l : lines)
  {
    const float x = 0.5f - bare::width(l, kSaid) * 0.5f;
    const std::string part = firstChars(l, out);
    out -= std::min(out, langrules::letters(l));
    if (name)
    {
      bare::words(who, x, y, kSaid, fade(mood, a));
      if (part.size() > name)
        bare::words(part.substr(name), x + bare::width(who, kSaid), y, kSaid, fade(bare::kWhite, a));
      name = 0;
    }
    else
      bare::words(part, x, y, kSaid, fade(bare::kWhite, a));
    y += kSaidLine;
  }
  if (age >= typeTime)
    for (const std::string& l : notes)
    {
      bare::words(l, 0.5f, y, kAsked, fade(kSaysDispatch, a), 1);
      y += kAskedLine;
    }
  return top;
}

void drawBare(double now)
{
  static double s_last = 0;
  static float s_x = 0.016f;
  const float dt = float(std::min(0.1, std::max(0.0, now - s_last)));
  s_last = now;
  const bool fresh = g_statusNew;
  g_statusNew = false;
  if (now - g_marker.at <= 0.25)
    bare::marker(g_marker.x, g_marker.y + 0.006f * float(std::sin(now * 4.0)), g_marker.label, g_marker.sub, kSaysDispatch);
  const float talk = bareTalk(now);
  std::vector<Piece> left, right;
  Piece one;
  if (g_under)
  {
    // Under the laptop, in two columns, and above what's being said.
    constexpr float kLeftW = 0.255f, kRightW = 0.240f;
    const float end = talk < 1.f ? talk - 0.012f : 0.975f;
    if (barePtt(now, kLeftW, &one))
      left.push_back(std::move(one)), one = Piece{};
    bareRadio(now, kLeftW, &left);
    if (bareReport(now, kRightW, end - kUnder, &one))
      right.push_back(std::move(one));
    bareNotes(now, kRightW, &right);
    bareStack(left, 0.186f, kUnder, end, dt);
    bareStack(right, 0.455f, kUnder, end, dt);
    bare::column(0.f, 0.f);
    return;
  }
  // Down the left side, between the game's own bars in the corner (health, stamina, focus) and the map. Beside the menu
  // while that's open, and beside the start of the shift.
  constexpr float kRoom = 0.250f, kEnd = 0.755f;
  const float top = ui::menuUp() ? bare::kMenuTop : ui::isOpen() ? 0.024f : bare::kColumnTop;
  const float want = ui::menuUp() ? 0.352f : ui::isOpen() ? 0.420f : 0.016f;
  s_x += (want - s_x) * std::min(1.f, dt * 14.f);
  if (std::fabs(want - s_x) < 0.001f)
    s_x = want;
  // (The menu is where the status was: beside it only what's going on.)
  if (fresh && (!ui::isOpen() || (g_status.state != State::Patrol && g_status.state != State::Busy)))
    left.push_back(bareStatus(now, kRoom));
  if (barePtt(now, kRoom, &one))
    left.push_back(std::move(one)), one = Piece{};
  bareRadio(now, kRoom, &left);
  // (A report takes what those above it leave: too long for that, it would be left out altogether.)
  float high = kEnd - top;
  for (const Piece& p : left)
    high -= p.worth > 90 ? bare::height(p.block) + 0.020f : 0.f;
  if (bareReport(now, kRoom, high, &one))
    left.push_back(std::move(one));
  bareNotes(now, kRoom, &left);
  const float end = bareStack(left, s_x, top, kEnd, dt);
  bare::column(top, left.empty() || s_x > 0.1f ? 0.f : end);
}
} // namespace

float middleTop()
{
  const double now = core::now();
  const float bar = now - g_bar.drawnAt < 0.25 ? g_bar.end : 0.f;
  return !bare::on() && (now - g_ptt.seen < 1.2 || now - g_ptt.heardAt < 2.6) ? std::max(bar, 0.148f) : bar; // (push to talk: drawPtt)
}

std::string shiftLine()
{
  return core::now() - g_statusAt > 1.0 ? std::string() : lang::tr(g_status.unit, false) + "   " + g_status.callsign + "   " + g_status.shift;
}

// Nobody could see it for this long: it's up for as much longer.
void keepFor(double seconds)
{
  for (auto& n : g_notes)
    n.at += seconds;
  for (auto& t : g_radio)
    t.at += seconds;
  g_report.at += seconds;
  g_cardAt += seconds;
  g_plateAt += seconds;
  if (g_line.at >= 0.0)
    g_line.at += seconds;
}

void draw(double now)
{
  // A plugin has the screen: nothing shows, and what's up or comes in keeps its time for afterwards.
  static double s_hiddenAt = 0, s_drawnAt = 0;
  if (input::screenTaken())
  {
    const double by = s_hiddenAt > 0 ? std::min(1.0, now - s_hiddenAt) : 0.0;
    s_hiddenAt = s_drawnAt = now;
    keepFor(by);
    return;
  }
  s_hiddenAt = 0;
  // Back from a pause: what was up is there again, with the time it had left.
  if (s_drawnAt > 0 && now - s_drawnAt > 1.0)
    keepFor(now - s_drawnAt);
  s_drawnAt = now;
  if (bare::on())
  {
    drawBare(now);
    drawCard(now);
    drawPlate(now);
    return;
  }
  drawMarker(now);
  drawRadio(now);
  drawReport(now);
  drawNotes(now);
  drawDialogue(now);
  drawCard(now);
  drawPlate(now);
  drawPtt(now);
}
} // namespace hud
