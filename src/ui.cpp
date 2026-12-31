#include "ui.h"

#include "bare.h"
#include "hud.h"
#include "lang.h"
#include "menurows.h"
#include "navrules.h"
#include "panelrules.h"
#include "radio.h"
#include "evidencewords.h"
#include "rowart.h"

#include <unordered_map>

namespace ui
{
namespace
{
struct Level
{
  Page page;
  int sel = 0;
  int scroll = 0;
  // The highlighted row as it was last shown: its label, and which one of the rows with that label.
  std::string label;
  int nth = 0;
  bool fresh = true; // it hasn't been shown yet
  panelrules::Guard guard; // the row under the highlight went: a press just after that was meant for it
};
std::vector<Level> g_stack;
Page g_root;
bool g_open = false;
const Host* g_host = nullptr;
std::vector<Level> g_parked; // put away for a moment (park)
int g_opened = 0;
// The row you were on, by the page's title (Page::keep).
struct Kept
{
  std::string label;
  int nth = 0, opened = 0;
};
std::unordered_map<std::string, Kept> g_kept;
float g_hintLevel = 0.f; // of the button prompts: 0 none, 1 all there

constexpr float kX = 0.015f, kY = 0.20f, kW = 0.25f;
constexpr float kHeaderH = 0.064f, kSubH = 0.030f, kRowH = 0.031f;
constexpr int kVisible = 13; // rows of one line; fewer when some take more
constexpr float kListH = kRowH * float(kVisible);
constexpr float kRuleH = 0.016f; // a heading without words: a fine line between two groups
constexpr float kArrow = 0.012f; // what the arrow of a page takes at the right
constexpr float kLineH = 0.0228f; // each further line of a row
constexpr float kText = 0.0205f;
constexpr float kUnder = 0.0148f, kUnderH = 0.0182f; // the smaller line under a label
// Segoe UI's letters sit lower than the middle of the line they're drawn in: a row's words go this much higher.
constexpr float kRowTextOffset = kText * 0.229f;

constexpr uint32_t kNavy = 0x0A1A3FF2;
constexpr uint32_t kBar = 0x070B16F2;
constexpr uint32_t kRow = 0x0B1220D8;
constexpr uint32_t kRowLine = 0xFFFFFF10;
constexpr uint32_t kSel = 0xEEF3FAF8;
constexpr uint32_t kSelText = 0x0A1A3FFF;
constexpr uint32_t kHeadRow = 0x0E1A33E6;
constexpr uint32_t kShadow = 0x00000070;
constexpr uint32_t kPanel = 0x0B1220E0;

struct Hint
{
  std::string button, text;
};
std::vector<Hint> g_hints;


// Roughly how wide text is on screen (window widths) at this height: average glyph of the overlay font.
float textWidth(const std::string& s, float size)
{
  return langrules::width(s) * size * 0.31f;
}

// Text width from the overlay itself when it can tell, else the estimate.
float measure(const std::string& s, float size)
{
  const float w = getTextWidth(s.c_str(), size);
  return w > 0.f ? w : textWidth(s, size);
}

// What was measured is kept (a page of notes is a few hundred words, drawn every frame) until the window changes size.
struct Measured
{
  std::unordered_map<std::string, float> words;
  std::unordered_map<std::string, menurows::Row> rows;
  std::unordered_map<std::string, std::vector<std::string>> texts;
  float check = -1.f;
};
Measured g_measured;

void measuredTick()
{
  const float now = measure("Leonida 0123", kText);
  if (std::fabs(now - g_measured.check) > 1e-6f || g_measured.words.size() > 4000 || g_measured.rows.size() > 500 ||
      g_measured.texts.size() > 200)
    g_measured = Measured{};
  g_measured.check = now;
}

menurows::Measure measureAt(float size)
{
  return [size](const std::string& s) {
    const std::string key = core::fmt("%.5f|", size) + s;
    const auto it = g_measured.words.find(key);
    return it != g_measured.words.end() ? it->second : g_measured.words[key] = measure(s, size);
  };
}

// Words into lines no wider than that.
const std::vector<std::string>& wrapped(const std::string& s, float size, float width)
{
  const std::string key = core::fmt("%.5f|%.4f|", size, width) + s;
  const auto it = g_measured.texts.find(key);
  return it != g_measured.texts.end() ? it->second : g_measured.texts[key] = menurows::wrap(s, width, measureAt(size));
}

const menurows::Row& rowOf(const std::string& label, const std::string& value, float fixed, float room)
{
  const std::string key = core::fmt("%.4f|%.4f|", fixed, room) + label + '\x1f' + value;
  const auto it = g_measured.rows.find(key);
  return it != g_measured.rows.end() ? it->second
                                     : g_measured.rows[key] = menurows::row(label, value, fixed, room, 0.010f, measureAt(kText));
}

// Shortens text to fit a width, ending in ".." (where there is only one line for it).
std::string fit(const std::string& s, float size, float width)
{
  if (measure(s, size) <= width)
    return s;
  size_t keep = std::min(s.size(), size_t(std::max(1, int(width / (size * 0.24f)))));
  auto whole = [&] {
    while (keep > 0 && keep < s.size() && (static_cast<unsigned char>(s[keep]) & 0xC0) == 0x80)
      --keep; // don't cut a UTF-8 character in half
  };
  whole();
  while (keep > 1 && measure(s.substr(0, keep) + "..", size) > width)
    --keep, whole();
  return s.substr(0, keep) + "..";
}

// "Case notes..." opens a page: the arrow says so, and the dots look like text that was cut off.
std::string withoutDots(std::string s)
{
  for (const char* dots : {"...", "\xE2\x80\xA6"}) // ("…": a translation's)
    while (s.size() > 3 && s.compare(s.size() - 3, 3, dots) == 0)
      s.resize(s.size() - 3);
  return s;
}

// A row as it's laid out: a text too long for one line goes on over the next ones.
struct Shown
{
  std::string value;
  bool toggle = false, link = false;
  const menurows::Row* row = nullptr;
  float height = kRowH;
  const std::vector<std::string>* under = nullptr;
  float art = 0.f; // its picture's room
};
float aspect();
Shown shape(const Item& it)
{
  Shown s;
  if (it.header)
  {
    s.height = it.label.empty() ? kRuleH : kRowH;
    return s;
  }
  s.value = it.value ? it.value() : std::string();
  s.toggle = s.value == "ON" || s.value == "OFF";
  s.link = s.value == ">" || (it.opens && s.value.empty());
  if (s.value.size() > 4 && s.value.front() == '<' && s.value.back() == '>')
    s.value = "\xE2\x80\xB9 " + lang::tr(s.value.substr(2, s.value.size() - 4)) + " \xE2\x80\xBA";
  else if (!s.toggle && !s.link)
    s.value = lang::tr(s.value);
  const std::string label = lang::tr(it.label);
  s.art = rowart::before(it.icon, aspect());
  const float room = kW - 0.014f - 0.016f - s.art;
  s.row = &rowOf(it.select ? withoutDots(label) : label, s.toggle || s.link ? std::string() : s.value,
                 s.toggle ? 0.040f : s.link ? kArrow : 0.f, room - (it.opens && !s.link ? kArrow : 0.f) - rowart::after(it.meter));
  s.height = kRowH + kLineH * float(s.row->lines - 1);
  if (!it.under.empty())
  {
    s.under = &wrapped(lang::tr(it.under), kUnder, room - (s.link || it.opens ? kArrow : 0.f));
    s.height += kUnderH * float(s.under->size()) + 0.002f;
  }
  s.height = std::min(kListH, s.height);
  return s;
}

// A soft shadow under a card: two dark rectangles a little down and to the right.
void shadow(float x, float y, float w, float h)
{
  drawRect(x + 0.0045f, y + 0.006f, w, h, 0x00000040);
  drawRect(x + 0.0025f, y + 0.0035f, w, h, kShadow);
}

// A vertical gradient from `top` to `bottom` in thin bands.
void gradient(float x, float y, float w, float h, uint32_t top, uint32_t bottom, int steps = 10)
{
  auto ch = [](uint32_t c, int s) { return int((c >> s) & 0xFF); };
  for (int i = 0; i < steps; ++i)
  {
    const float t = float(i) / float(steps - 1);
    uint32_t c = 0;
    for (int s : {24, 16, 8, 0})
      c |= uint32_t(int(float(ch(top, s)) + (float(ch(bottom, s)) - float(ch(top, s))) * t) & 0xFF) << s;
    drawRect(x, y + h * float(i) / float(steps), w, h / float(steps) + 0.0005f, c);
  }
}

// The light bar: red and blue halves that flash in turn, like a patrol car's.
void lightBar(float x, float y, float w, float h)
{
  const double t = core::now();
  const bool phase = std::fmod(t, 0.9) < 0.45;
  const uint32_t red = phase ? 0xFF3B3BFF : 0x7A1C1CFF, blue = phase ? 0x24408CFF : 0x3D7BFFFF;
  drawRect(x, y, w * 0.5f, h, red);
  drawRect(x + w * 0.5f, y, w * 0.5f, h, blue);
}

Items current(Level& lv)
{
  Items items;
  if (lv.page.build)
    lv.page.build(items);
  return items;
}

void fixSelection(Level& lv, const Items& items, int dir)
{
  const int n = int(items.size());
  if (n == 0)
  {
    lv.sel = 0;
    return;
  }
  lv.sel = std::max(0, std::min(n - 1, lv.sel));
  for (int tries = 0; tries < n && items[size_t(lv.sel)].header; ++tries)
    lv.sel = (lv.sel + (dir >= 0 ? 1 : -1) + n) % n;
}

// A label without what changes in it: "Release units (2)" -> "Release units ", "Interact: Ana Ruiz" -> "Interact".
std::string stem(const std::string& label)
{
  std::string s;
  for (char c : label)
  {
    if (c == ':' || c == '(')
      break;
    if (c < '0' || c > '9')
      s += c;
  }
  return s;
}

void remember(Level& lv, const Items& items)
{
  if (lv.sel < 0 || lv.sel >= int(items.size()))
    return;
  lv.label = items[size_t(lv.sel)].label;
  lv.nth = 0;
  for (int i = 0; i < lv.sel; ++i)
    lv.nth += items[size_t(i)].label == lv.label ? 1 : 0;
  if (lv.page.keep != Keep::No && !g_host)
    g_kept[lv.page.title] = {lv.label, lv.nth, g_opened};
}

// Rows come and go while a page is open (a call comes in, a prisoner is booked): the highlight stays on the row it was
// on, wherever that is now. FALSE: that row is gone (the highlight is then on another one).
bool follow(Level& lv, const Items& items)
{
  if (lv.label.empty())
    return true;
  // ("10-6" and "10-8" are one row, "10-99" isn't: from 10-6 the highlight went to calling for help.)
  auto same = [&](int i, bool exact) {
    const Item& it = items[size_t(i)];
    return !it.header && (exact ? it.label == lv.label
                                : !stem(lv.label).empty() && stem(it.label) == stem(lv.label) &&
                                      menurows::costly(it.label) == menurows::costly(lv.label));
  };
  int seen = 0;
  for (int i = 0; i < int(items.size()); ++i)
    if (same(i, true) && seen++ == lv.nth)
    {
      lv.sel = i;
      return true;
    }
  // Its text changed (a count, a name): the row like it nearest to where it was.
  int best = -1;
  for (int i = 0; i < int(items.size()); ++i)
    if (same(i, false) && (best < 0 || std::abs(i - lv.sel) < std::abs(best - lv.sel)))
      best = i;
  if (best < 0)
    return false;
  lv.sel = best;
  return true;
}

std::vector<menurows::Kind> kindsOf(const Items& items)
{
  using menurows::Kind;
  std::vector<Kind> kinds;
  for (const Item& it : items)
  {
    Kind k = it.header ? Kind::Heading : it.select || it.adjust || it.text ? Kind::Action : Kind::Text;
    if (k == Kind::Action && (menurows::costly(it.label) || (it.value && it.value() == "Added"))) // (a charge of yours: it's taken off)
      k = Kind::Costly;
    kinds.push_back(k);
  }
  return kinds;
}

// Where a page opens: on the row you were on, if it's a page that keeps it, or else on the first that does something. (Not on
// another screen: the hearing on the MDT would open on an answer.)
void start(Level& lv, const Items& items)
{
  lv.fresh = false;
  if (g_host)
    return;
  const std::vector<menurows::Kind> kinds = kindsOf(items);
  lv.sel = menurows::firstRow(kinds);
  const auto was = g_kept.find(lv.page.title);
  if (lv.page.keep == Keep::No || was == g_kept.end() || (lv.page.keep == Keep::Open && was->second.opened != g_opened))
    return;
  Level back = lv;
  back.label = was->second.label, back.nth = was->second.nth;
  if (follow(back, items) && kinds[size_t(back.sel)] == menurows::Kind::Action)
    lv.sel = back.sel;
}

// The highlight in its place on the rows as they are now. Its row went: it's on another one, but on none that costs you
// something, and a press right after that does nothing.
void settle(Level& lv, const Items& items)
{
  const bool there = follow(lv, items);
  fixSelection(lv, items, 1);
  if (there)
    return;
  lv.sel = menurows::landOn(kindsOf(items), lv.sel);
  lv.guard.changed(core::now());
}

// Past the end the highlight comes round to the other one: with a new press. HELD down it stops there.
void move(Level& lv, const Items& items, int dir, bool held)
{
  const int n = int(items.size());
  if (n == 0)
    return;
  if (held)
  {
    int to = lv.sel + dir;
    while (to >= 0 && to < n && items[size_t(to)].header)
      to += dir;
    if (to >= 0 && to < n)
      lv.sel = to;
    return;
  }
  for (int tries = 0; tries < n; ++tries)
  {
    lv.sel = (lv.sel + dir + n) % n;
    if (!items[size_t(lv.sel)].header)
      break;
  }
}

// To the page beside this one. Back still leads to the page over them, onto the row of the one you're on.
bool flip(int dir)
{
  if (!g_stack.back().page.beside)
    return false;
  const std::vector<Page> pages = g_stack.back().page.beside();
  int at = -1;
  for (int i = 0; i < int(pages.size()); ++i)
    if (pages[size_t(i)].title == g_stack.back().page.title)
      at = i;
  const int to = navrules::beside(at, int(pages.size()), dir);
  if (to < 0 || to == at)
    return false;
  if (at >= 0)
    g_stack.pop_back();
  g_stack.push_back({pages[size_t(to)]});
  if (g_stack.size() > 1)
  {
    Level& over = g_stack[g_stack.size() - 2];
    over.label = pages[size_t(to)].title, over.nth = 0, over.fresh = false;
  }
  return true;
}
}

Item action(std::string label, std::string desc, std::function<void()> fn)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  it.select = std::move(fn);
  return it;
}

Item info(std::string label, std::function<std::string()> value, std::string desc)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  it.value = std::move(value);
  return it;
}

Item toggle(std::string label, bool* v, std::string desc, std::function<void()> changed)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  it.value = [v] {
    return std::string(*v ? "ON" : "OFF");
  };
  it.select = [v, changed] {
    *v = !*v;
    if (changed)
      changed();
  };
  it.adjust = [v, changed](int) {
    *v = !*v;
    if (changed)
      changed();
  };
  return it;
}

Item number(std::string label, int* v, int lo, int hi, int step, const char* unit, std::string desc,
            std::function<void()> changed)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  const std::string u = unit ? unit : "";
  it.value = [v, u] {
    return "< " + std::to_string(*v) + u + " >";
  };
  it.adjust = [v, lo, hi, step, changed](int dir) {
    *v = std::max(lo, std::min(hi, *v + dir * step));
    if (changed)
      changed();
  };
  return it;
}

Item choice(std::string label, std::vector<std::string> options, int* index, std::string desc,
            std::function<void(int)> chosen)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  const int n = int(options.size());
  it.value = [options, index, n] {
    if (n == 0)
      return std::string();
    *index = std::max(0, std::min(n - 1, *index));
    return "< " + options[size_t(*index)] + " >";
  };
  it.adjust = [index, n](int dir) {
    if (n > 0)
      *index = (*index + dir + n) % n;
  };
  if (chosen)
    it.select = [index, chosen] {
      chosen(*index);
    };
  return it;
}

Item link(std::string label, std::string desc, std::function<void()> openFn)
{
  Item it;
  it.label = std::move(label);
  it.desc = std::move(desc);
  it.select = std::move(openFn);
  it.value = [] {
    return std::string(">");
  };
  it.opens = true;
  return it;
}

Item link(std::string label, std::string desc, std::function<std::string()> value, std::function<void()> openFn)
{
  Item it = link(std::move(label), std::move(desc), std::move(openFn));
  // ("": only the arrow, on the MDT too.)
  it.value = [value] {
    const std::string s = value();
    return s.empty() ? std::string(">") : s;
  };
  return it;
}

Item section(std::string label)
{
  Item it;
  it.label = std::move(label);
  it.header = true;
  return it;
}

Item field(std::string label, std::string* text, std::string hint, std::string desc, std::function<void()> submit)
{
  Item it;
  it.label = std::move(label);
  it.text = text;
  it.hint = std::move(hint);
  it.desc = std::move(desc);
  it.select = std::move(submit);
  return it;
}

Item colored(Item it, uint32_t color)
{
  it.color = color;
  return it;
}

void open(const Page& root)
{
  g_root = root;
  g_stack.clear();
  g_stack.push_back({root});
  g_open = true;
  ++g_opened;
}

void show(const Page& page)
{
  g_stack.clear();
  g_stack.push_back({page});
  g_open = true;
}

void push(const Page& page)
{
  // From the closed menu ("Ask questions" in the list for the one you're looking at): the pages it was closed on aren't
  // under this one, or going back led to them.
  if (!g_open)
    g_stack.clear();
  g_stack.push_back({page});
  g_open = true;
}

void pop()
{
  if (g_stack.size() > 1)
    g_stack.pop_back();
  else
    close();
}

void close()
{
  g_open = false;
}

void forgetRows()
{
  g_kept.clear();
}

int fits(const Items& rows, const Items& more)
{
  const bool words = bare::on();
  if (!words)
    measuredTick();
  const auto tall = [&](const Item& it) { return words ? bare::rowHeight(it) : shape(it).height; };
  float left = (words ? bare::listRoom() : kListH) + 0.0001f;
  for (const Item& it : rows)
    left -= tall(it);
  int n = 0;
  for (const Item& it : more)
    if ((left -= tall(it)) >= 0.f)
      ++n;
    else
      break;
  return n;
}

bool isOpen()
{
  return g_open;
}

std::string pageTitle()
{
  return g_open && !g_stack.empty() ? g_stack.back().page.title : std::string();
}

int selectedRow()
{
  return g_open && !g_stack.empty() ? g_stack.back().sel : -1;
}

void setHost(const Host* host)
{
  g_host = host;
}

void dropPages()
{
  g_stack.clear();
}

bool menuUp()
{
  return g_open && !g_host;
}

int opened()
{
  return g_opened;
}

void keepFromGame()
{
  if (!g_open)
    return;
  if (g_host && g_host->block)
    g_host->block();
  else
  {
    blockGameInput(VH_BLOCK_KEYBOARD);
    input::keepPad(true);
  }
}

void park()
{
  g_parked.swap(g_stack);
  g_stack.clear();
  g_stack.push_back({g_root}); // the menu key works meanwhile
  g_open = false;
}

bool unpark()
{
  if (g_parked.empty() || g_open)
    return false;
  g_stack.swap(g_parked);
  g_parked.clear();
  return g_open = true;
}

void dropParked()
{
  g_parked.clear();
}

bool hintsUp()
{
  return g_hintLevel > 0.f;
}

void toggle()
{
  if (!g_open)
  {
    g_stack.clear();
    g_stack.push_back({g_root});
    ++g_opened;
  }
  g_open = !g_open;
  radio::sfx(g_open ? radio::Sfx::Open : radio::Sfx::Close);
}

void panel(float x, float y, float w, const std::vector<std::pair<std::string, uint32_t>>& lines, float size)
{
  if (lines.empty())
    return;
  const float lineH = size * 1.35f;
  const float h = lineH * float(lines.size()) + size * 0.7f;
  std::vector<std::string> says;
  for (const auto& l : lines)
  {
    says.push_back(lang::tr(l.first));
    w = std::max(w, textWidth(says.back(), size) + 0.02f);
  }
  if (x < 0.f)
    x = 0.5f - w * 0.5f;
  shadow(x, y, w, h);
  drawRect(x, y, w, h, kPanel);
  drawRect(x, y, 0.003f, h, kBlue);
  drawRect(x, y, w, 0.0015f, 0xFFFFFF18);
  float ly = y + size * 0.35f;
  for (size_t i = 0; i < lines.size(); ++i)
  {
    drawText(says[i].c_str(), x + 0.008f, ly, size, lines[i].second, 0);
    ly += lineH;
  }
}

void hint(input::Action a, const std::string& text)
{
  if (a == input::Action::Context)
    input::contextPromptUp();
  hintRaw(input::prompt(a), text);
}

void hintRaw(const std::string& button, const std::string& text)
{
  for (const Hint& h : g_hints)
    if (h.button == button && h.text == text)
      return;
  g_hints.push_back({button, text});
}

// ---- Button icons ----
// Controller buttons drawn as the pad shows them (Xbox: coloured A B X Y, bumpers, triggers, sticks, D-pad,
// View and Menu; PlayStation: cross, circle, square, triangle, L1/R1, L2/R2), keyboard keys as key caps and the
// mouse as a mouse. Labels joined with " + " draw as a row; "Hold " in front draws as a word.
namespace
{
// Window height over width: circles stay round on any screen.
float aspect()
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

void circle(float cx, float cy, float rh, uint32_t c, int n = 24)
{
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

void ring(float cx, float cy, float rh, float th, uint32_t c, int n = 24)
{
  const float rw = rh * aspect();
  for (int i = 0; i < n; ++i)
  {
    const float a0 = 6.2831853f * float(i) / float(n), a1 = 6.2831853f * float(i + 1) / float(n);
    drawLine(cx + std::cos(a0) * rw, cy + std::sin(a0) * rh, cx + std::cos(a1) * rw, cy + std::sin(a1) * rh, th, c);
  }
}

// A rectangle with rounded corners (radius r as a fraction of the window's height).
void rounded(float x, float y, float w, float h, float r, uint32_t c)
{
  const float rw = std::min(r * aspect(), w * 0.5f), rh = std::min(r, h * 0.5f);
  float pts[40 * 2];
  int n = 0;
  const float cx[4] = {x + w - rw, x + rw, x + rw, x + w - rw}, cy[4] = {y + rh, y + rh, y + h - rh, y + h - rh};
  n = 20;
  // Corners anticlockwise from the top right, five points each.
  for (int i = 0; i < n; ++i)
  {
    const int k = i / 5;
    const float a = 1.5707963f * float(k) + 1.5707963f * float(i % 5) / 4.f;
    pts[i * 2] = cx[k] + std::cos(a) * rw;
    pts[i * 2 + 1] = cy[k] - std::sin(a) * rh;
  }
  drawPoly(pts, n, c);
}

// What a row's picture and bar are drawn with.
const rowart::Pen& pen()
{
  static const rowart::Pen k{[](const std::vector<float>& xy, uint32_t c) { drawPoly(xy.data(), int(xy.size() / 2), c); },
                             [](float x1, float y1, float x2, float y2, float w, uint32_t c) { drawLine(x1, y1, x2, y2, w, c); }};
  return k;
}

constexpr uint32_t kKeyFace = 0xE9EEF5FF, kKeyEdge = 0x9AA6B8FF, kKeyInk = 0x0E1626FF;
constexpr uint32_t kPadBody = 0x1A1F2BFF, kPadRim = 0x5B6478FF;

bool is(const std::string& s, std::initializer_list<const char*> l)
{
  for (const char* k : l)
    if (s == k)
      return true;
  return false;
}

std::string upperOf(std::string s)
{
  for (char& c : s)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// One icon. Returns its width; draws it only when draw is true. y is the top, h the height.
float glyph(const std::string& t, float x, float y, float h, bool draw)
{
  const float a = aspect();
  const float cw = h * a; // a circle's width
  const float cx = x + cw * 0.5f, cy = y + h * 0.5f, r = h * 0.5f;
  // Xbox face buttons
  if (is(t, {"A", "B", "X", "Y"}))
  {
    if (draw)
    {
      const uint32_t col = t == "A" ? 0x5DC24BFF : t == "B" ? 0xE5483DFF : t == "X" ? 0x3B8FE8FF : 0xF2C230FF;
      circle(cx, cy, r, kPadBody);
      ring(cx, cy, r * 0.92f, h * 0.07f, col);
      drawTextFont(t.c_str(), cx, cy - h * 0.36f, h * 0.68f, col, 1, 2);
    }
    return cw;
  }
  // PlayStation face buttons
  if (is(t, {"Cross", "Circle", "Square", "Triangle"}))
  {
    if (draw)
    {
      circle(cx, cy, r, kPadBody);
      const float s = r * 0.48f, sw = s * a, th = h * 0.075f;
      if (t == "Cross")
      {
        const uint32_t c = 0x7DB4EBFF;
        drawLine(cx - sw, cy - s, cx + sw, cy + s, th, c);
        drawLine(cx - sw, cy + s, cx + sw, cy - s, th, c);
      }
      else if (t == "Circle")
        ring(cx, cy, s, th, 0xFF6B6BFF);
      else if (t == "Square")
      {
        const uint32_t c = 0xE896CCFF;
        drawLine(cx - sw, cy - s, cx + sw, cy - s, th, c);
        drawLine(cx + sw, cy - s, cx + sw, cy + s, th, c);
        drawLine(cx + sw, cy + s, cx - sw, cy + s, th, c);
        drawLine(cx - sw, cy + s, cx - sw, cy - s, th, c);
      }
      else
      {
        const uint32_t c = 0x48DDB2FF;
        drawLine(cx, cy - s, cx + sw, cy + s * 0.75f, th, c);
        drawLine(cx + sw, cy + s * 0.75f, cx - sw, cy + s * 0.75f, th, c);
        drawLine(cx - sw, cy + s * 0.75f, cx, cy - s, th, c);
      }
    }
    return cw;
  }
  // Bumpers: a flat rounded bar
  if (is(t, {"LB", "RB", "L1", "R1"}))
  {
    const float w = cw * 1.75f;
    if (draw)
    {
      rounded(x, y + h * 0.18f, w, h * 0.64f, h * 0.2f, kPadRim);
      rounded(x + h * 0.05f * a, y + h * 0.22f, w - h * 0.1f * a, h * 0.56f, h * 0.18f, kPadBody);
      drawTextFont(t.c_str(), x + w * 0.5f, y + h * 0.5f - h * 0.27f, h * 0.5f, kWhite, 1, 2);
    }
    return w;
  }
  // Triggers: taller, rounded on top
  if (is(t, {"LT", "RT", "L2", "R2"}))
  {
    const float w = cw * 1.25f;
    if (draw)
    {
      rounded(x, y, w, h, h * 0.42f, kPadRim);
      rounded(x + h * 0.05f * a, y + h * 0.05f, w - h * 0.1f * a, h * 0.9f, h * 0.38f, kPadBody);
      drawRect(x + h * 0.05f * a, y + h * 0.6f, w - h * 0.1f * a, h * 0.35f, kPadBody);
      drawTextFont(t.c_str(), x + w * 0.5f, y + h * 0.5f - h * 0.25f, h * 0.48f, kWhite, 1, 2);
    }
    return w;
  }
  // Sticks: a ring with L / R and a dot
  if (is(t, {"L3", "R3", "LS", "RS"}))
  {
    if (draw)
    {
      circle(cx, cy, r, kPadRim);
      circle(cx, cy, r * 0.8f, kPadBody);
      const std::string l(1, t[0]);
      drawTextFont(l.c_str(), cx, cy - h * 0.3f, h * 0.56f, kWhite, 1, 2);
    }
    return cw;
  }
  // View / Create: two small overlapping squares; Menu / Options: three lines
  if (is(t, {"View", "Create", "Menu", "Options"}))
  {
    if (draw)
    {
      circle(cx, cy, r, kPadBody);
      ring(cx, cy, r * 0.92f, h * 0.05f, kPadRim);
      const float s = r * 0.32f, sw = s * a, th = h * 0.05f;
      if (t == "View" || t == "Create")
      {
        drawRect(cx - sw * 1.3f, cy - s * 1.1f, sw * 1.6f, s * 1.5f, 0xFFFFFFC0);
        drawRect(cx - sw * 0.3f, cy - s * 0.4f, sw * 1.6f, s * 1.5f, kWhite);
      }
      else
        for (int i = -1; i <= 1; ++i)
          drawLine(cx - sw * 1.3f, cy + float(i) * s * 0.8f, cx + sw * 1.3f, cy + float(i) * s * 0.8f, th, kWhite);
    }
    return cw;
  }
  // D-pad: a cross, the arms you press lit
  if (t.rfind("D-pad", 0) == 0)
  {
    if (draw)
    {
      const std::string dir = t.size() > 6 ? t.substr(6) : "";
      const float arm = h * 0.34f, armW = arm * a;
      drawRect(cx - armW * 0.5f, y + h * 0.04f, armW, h * 0.92f, kPadRim);
      drawRect(cx - cw * 0.46f, cy - arm * 0.5f, cw * 0.92f, arm, kPadRim);
      const uint32_t lit = kWhite;
      auto has = [&](const char* d) { return dir.find(d) != std::string::npos; };
      if (has("up"))
        drawRect(cx - armW * 0.5f, y + h * 0.04f, armW, h * 0.3f, lit);
      if (has("down"))
        drawRect(cx - armW * 0.5f, y + h * 0.66f, armW, h * 0.3f, lit);
      if (has("left"))
        drawRect(cx - cw * 0.46f, cy - arm * 0.5f, cw * 0.3f, arm, lit);
      if (has("right"))
        drawRect(cx + cw * 0.16f, cy - arm * 0.5f, cw * 0.3f, arm, lit);
    }
    return cw;
  }
  // The mouse
  if (is(t, {"right mouse", "left mouse", "middle mouse", "Right mouse", "Left mouse", "RMB", "LMB", "Mouse"}))
  {
    const float w = cw * 0.72f;
    if (draw)
    {
      rounded(x, y, w, h, h * 0.36f, kKeyFace);
      const bool right = t[0] == 'r' || t[0] == 'R';
      const bool left = t[0] == 'l' || t[0] == 'L';
      if (right || left)
        drawRect(right ? x + w * 0.5f : x + w * 0.12f, y + h * 0.1f, w * 0.38f, h * 0.34f, kBlue);
      drawLine(x + w * 0.5f, y + h * 0.05f, x + w * 0.5f, y + h * 0.45f, h * 0.04f, kKeyEdge);
      drawLine(x + w * 0.08f, y + h * 0.45f, x + w * 0.92f, y + h * 0.45f, h * 0.04f, kKeyEdge);
    }
    return w;
  }
  // A keyboard key: a key cap with its name (arrows as arrows)
  std::string label = t;
  if (t == "Up")
    label = "\xE2\x86\x91";
  else if (t == "Down")
    label = "\xE2\x86\x93";
  else if (t == "Left")
    label = "\xE2\x86\x90";
  else if (t == "Right")
    label = "\xE2\x86\x92";
  else if (t.size() <= 3)
    label = upperOf(t);
  const float size = h * 0.56f;
  const float tw = getTextWidth(label.c_str(), size);
  const float w = std::max(cw, (tw > 0.f ? tw : textWidth(label, size)) + cw * 0.55f);
  if (draw)
  {
    rounded(x, y + h * 0.02f, w, h * 0.98f, h * 0.18f, kKeyEdge);
    rounded(x, y, w, h * 0.9f, h * 0.18f, kKeyFace);
    drawText(label.c_str(), x + w * 0.5f, y + h * 0.45f - size * 0.55f, size, kKeyInk, 1);
  }
  return w;
}
} // namespace

float buttonIcons(const std::string& label, float x, float y, float h, bool draw)
{
  float cur = x;
  std::string rest = label;
  const float gap = h * aspect() * 0.18f;
  // "Hold X": the word, then the button
  if (rest.rfind("Hold ", 0) == 0)
  {
    const bool words = bare::on(); // (on the picture itself: with a dark edge)
    const float size = h * (words ? 0.72f : 0.55f);
    const std::string hold = lang::tr("Hold");
    if (draw && words)
      bare::words(hold, cur, y + (h - size) * 0.42f, size, bare::kDim);
    else if (draw)
      drawText(hold.c_str(), cur, y + (h - size) * 0.45f, size, kWhite, 0);
    cur += (words ? bare::width(hold, size) : measure(hold, size)) + gap;
    rest = rest.substr(5);
  }
  // "Up/Down", "D-pad up/down": one icon for a D-pad pair, two keys for the arrows
  size_t at = 0;
  bool first = true;
  while (at <= rest.size())
  {
    const size_t plus = rest.find(" + ", at);
    const std::string part = rest.substr(at, plus == std::string::npos ? std::string::npos : plus - at);
    if (!first)
    {
      const float size = h * 0.55f;
      if (draw && bare::on())
        bare::words("+", cur + gap * 0.5f, y + (h - size) * 0.42f, size, kWhite);
      else if (draw)
        drawText("+", cur + gap * 0.5f, y + (h - size) * 0.45f, size, kGrey, 0);
      cur += gap * 2.f + h * aspect() * 0.3f;
    }
    first = false;
    if (part.find('/') != std::string::npos && part.rfind("D-pad", 0) != 0)
    {
      // "Up/Down", "Left/Right": a key for each
      size_t s = 0;
      while (s <= part.size())
      {
        const size_t slash = part.find('/', s);
        cur += glyph(part.substr(s, slash == std::string::npos ? std::string::npos : slash - s), cur, y, h, draw) + gap;
        if (slash == std::string::npos)
          break;
        s = slash + 1;
      }
      cur -= gap;
    }
    else
      cur += glyph(part, cur, y, h, draw);
    if (plus == std::string::npos)
      break;
    at = plus + 3;
  }
  return cur - x;
}

void drawHints()
{
  if (input::screenTaken())
    return g_hints.clear();
  // One capsule along the bottom of the screen: each prompt is its button (the pad's own, or the key / mouse on
  // keyboard and mouse) and what it does, divided by thin lines. It fades and rises in when the prompts change.
  // They stay for a moment after the last frame that asked for them and then fade: one frame without any (the person in
  // front of you changing, the script waiting for the game) used to take them away and fade them in again.
  static std::vector<Hint> s_shown;
  static double s_asked = -100, s_drawn = 0;
  float& s_level = g_hintLevel;
  const double now = core::now();
  const float dt = float(std::min(0.1, std::max(0.0, now - s_drawn)));
  s_drawn = now;
  if (!g_hints.empty())
  {
    s_shown.swap(g_hints);
    s_asked = now;
  }
  g_hints.clear();
  const bool asked = now - s_asked < 0.35;
  s_level = asked ? std::min(1.f, s_level + dt / 0.22f) : std::max(0.f, s_level - dt / 0.18f);
  if (s_shown.empty() || (!asked && (s_level <= 0.f || isOpen())))
  {
    s_shown.clear();
    s_level = 0.f;
    return;
  }
  const float in = 1.f - (1.f - s_level) * (1.f - s_level) * (1.f - s_level);
  if (bare::on())
  {
    std::vector<std::pair<std::string, std::string>> list;
    for (const Hint& hn : s_shown)
      list.push_back({hn.button, hn.text});
    return bare::prompts(list, in);
  }
  auto fadeA = [&](uint32_t c) {
    const uint32_t al = uint32_t(float(c & 0xFF) * in);
    return (c & 0xFFFFFF00u) | al;
  };
  constexpr float size = 0.0168f, icon = 0.025f, h = 0.042f, pad = 0.012f, gap = 0.007f;
  auto textW = [&](const std::string& s) {
    const float w = getTextWidth(s.c_str(), size);
    return w > 0.f ? w * 0.94f : textWidth(s, size);
  };
  float total = pad;
  std::vector<std::string> says;
  for (const Hint& hn : s_shown)
  {
    says.push_back(lang::tr(hn.text));
    total += buttonIcons(hn.button, 0.f, 0.f, icon, false) + gap + textW(says.back()) + pad * 2.f;
  }
  total -= pad;
  const float x0 = 0.5f - total * 0.5f, y = 0.902f + (1.f - in) * 0.012f;
  rounded(x0 + 0.003f, y + 0.005f, total, h, 0.012f, fadeA(0x00000070));
  rounded(x0, y, total, h, 0.012f, fadeA(0x0A1122E8));
  rounded(x0 + 0.002f, y + 0.002f, total - 0.004f, h * 0.48f, 0.010f, fadeA(0xFFFFFF0A));
  float x = x0 + pad;
  for (size_t i = 0; i < s_shown.size(); ++i)
  {
    const Hint& hn = s_shown[i];
    if (i > 0)
      drawRect(x - pad, y + h * 0.24f, 0.0011f, h * 0.52f, fadeA(0xFFFFFF26));
    const float iw = buttonIcons(hn.button, x, y + (h - icon) * 0.5f, icon, in > 0.4f);
    drawTextFont(says[i].c_str(), x + iw + gap, y + (h - size) * 0.5f - 0.001f, size, fadeA(0xE6ECF5FF), 0, 3);
    x += iw + gap + textW(says[i]) + pad * 2.f;
  }
}

void commandPanel(const std::string& title, const std::string& status,
                  const std::vector<std::pair<std::string, std::string>>& rows, int selected)
{
  // The commands for the person you hold LT on: a card on the right, as the HUD looks. The driver license and the
  // plate take the right side (x .70-.975, y .30-.85): while one shows, the panel stands just left of them.
  constexpr float w = 0.205f, size = 0.0185f, rowH = 0.036f, headH = 0.062f;
  const bool card = hud::cardShowing();
  if (bare::on())
    return bare::commands(title, status, rows, selected, card);
  const float x = card ? 0.70f - w - 0.012f : 0.775f;
  // What doesn't fit on a line goes on over the next one.
  measuredTick();
  constexpr float lineH = 0.0205f, statusH = 0.017f;
  const std::vector<std::string>& says = wrapped(lang::tr(status), 0.0145f, w - 0.024f);
  const float head = headH + statusH * float(says.size() - 1);
  std::vector<const std::vector<std::string>*> texts;
  float h = head + 0.006f + 0.010f;
  for (const auto& r : rows)
  {
    const float at = 0.018f + (r.first.empty() ? 0.f : buttonIcons(r.first, 0.f, 0.f, 0.022f, false) + 0.008f);
    texts.push_back(&wrapped(withoutDots(lang::tr(r.second)), size, w - at - 0.024f));
    h += rowH + lineH * float(texts.back()->size() - 1);
  }
  float y = std::min(card ? 0.30f : 0.54f, 0.965f - h);
  rounded(x + 0.004f, y + 0.006f, w, h, 0.012f, 0x00000070);
  rounded(x, y, w, h, 0.012f, 0x0A1122EE);
  // header
  rounded(x, y, w, head, 0.012f, 0x163266F2);
  drawRect(x, y + head * 0.5f, w, head * 0.5f, 0x0E244CF2);
  drawRect(x, y + 0.002f, 0.0032f, head - 0.002f, 0xE8C25AFF);
  drawTextFont(fit(lang::tr(title, false), 0.024f, w - 0.024f).c_str(), x + 0.012f, y + 0.007f, 0.024f, kWhite, 0, 2);
  for (size_t k = 0; k < says.size(); ++k)
    drawText(says[k].c_str(), x + 0.012f, y + 0.036f + statusH * float(k), 0.0145f, 0xA9C1E6FF, 0);
  lightBar(x, y + head - 0.003f, w, 0.003f);
  y += head + 0.006f;
  for (size_t i = 0; i < rows.size(); ++i)
  {
    const auto& r = rows[i];
    const bool sel = int(i) == selected;
    const std::vector<std::string>& lines = *texts[i];
    const float tall = rowH + lineH * float(lines.size() - 1);
    if (sel)
    {
      rounded(x + 0.006f, y + 0.002f, w - 0.012f, tall - 0.004f, 0.007f, 0x2D63D8F2);
      rounded(x + 0.006f, y + 0.002f, w - 0.012f, (rowH - 0.004f) * 0.5f, 0.007f, 0xFFFFFF14);
    }
    float tx = x + 0.018f;
    if (!r.first.empty())
    {
      const float iw = buttonIcons(r.first, tx, y + (rowH - 0.022f) * 0.5f, 0.022f, true);
      tx += iw + 0.008f;
    }
    for (size_t k = 0; k < lines.size(); ++k)
      drawTextFont(lines[k].c_str(), tx, y + (rowH - size) * 0.5f - 0.001f + lineH * float(k), size,
                   sel ? 0xFFFFFFFF : 0xC2CCDAFF, 0, 3);
    if (sel)
      drawTextFont(">", x + w - 0.016f, y + (tall - size) * 0.5f - 0.001f, size, 0xFFFFFFFF, 1, 2);
    y += tall;
  }
}

void worldMarker(float x, float y, const std::string& who)
{
  const std::string label = lang::tr(who, false);
  // A diamond pointing down at the person, with the name above it.
  const float s = 0.010f;
  for (int i = 0; i < 4; ++i)
  {
    const float w = s * float(4 - i) * 0.5f;
    drawRect(x - w * 0.5f - 0.0012f, y - 0.004f - float(i) * 0.004f, w + 0.0024f, 0.0045f, 0x000000A0);
    drawRect(x - w * 0.5f, y - 0.0035f - float(i) * 0.004f, w, 0.0035f, i == 0 ? 0xFFFFFFFF : kBlue);
  }
  if (!label.empty())
  {
    const float size = 0.0165f, tw = textWidth(label, size) + 0.012f, h = 0.026f, ty = y - 0.022f - h;
    shadow(x - tw * 0.5f, ty, tw, h);
    drawRect(x - tw * 0.5f, ty, tw, h, kPanel);
    drawRect(x - tw * 0.5f, ty + h - 0.002f, tw, 0.002f, kBlue);
    drawText(label.c_str(), x, ty + (h - size) * 0.5f, size, kWhite, 1);
  }
}

namespace
{
// The colour with its alpha scaled (0..1).
uint32_t fade(uint32_t c, float a)
{
  const uint32_t al = uint32_t(std::clamp(float(c & 0xFF) * a, 0.f, 255.f));
  return al == 0 ? 0 : (c & 0xFFFFFF00u) | std::max(1u, al);
}

// Dark text for a light pill.
constexpr uint32_t kInk = 0x0A1220FF;
}

void nameplate(float x, float y, const Plate& p)
{
  if (bare::on())
    return bare::nameplate(x, y, p);
  // Near: full size and colour; far: down to 80% and 55% opacity.
  const float d = std::max(0.f, p.distance);
  const float scale = std::clamp(1.1f - d / 70.f, 0.8f, 1.1f);
  const float a = p.focus ? 1.f : std::clamp(1.15f - d / 60.f, 0.55f, 1.f);

  const float nameSize = 0.019f * scale, subSize = 0.0138f * scale, tagSize = 0.0112f * scale;
  const float pad = 0.008f * scale, gap = 0.006f * scale;
  const std::string name = fit(lang::tr(p.name, false), nameSize, 0.20f);
  const std::string sub = fit(lang::tr(p.sub), subSize, 0.24f);
  const std::string tag = lang::tr(p.tag);
  const float nameW = measure(name, nameSize) * 0.92f;
  const float tagW = tag.empty() ? 0.f : measure(tag, tagSize) * 0.92f + 0.011f * scale;
  const float keyH = subSize * 1.3f;
  const float keyW = p.key.empty() ? 0.f : buttonIcons(p.key, 0.f, 0.f, keyH, false) + 0.005f;
  const float subW = (sub.empty() ? 0.f : measure(sub, subSize) * 0.94f) + keyW;
  const float lineW = nameW + (tagW > 0.f ? gap + tagW : 0.f);
  const float w = pad * 2.f + 0.003f + std::max(lineW, subW);
  const bool twoLines = !sub.empty() || !p.key.empty();
  const float h = pad * 1.5f + nameSize * 1.08f + (twoLines ? subSize * 1.35f : 0.f);
  const float pointerH = 0.010f * scale;
  const float left = x - w * 0.5f, top = y - pointerH - h;
  const float r = 0.007f * scale;

  // The one you're facing: a soft glow round the card that breathes.
  if (p.focus)
  {
    const float breathe = 0.5f + 0.5f * float(std::sin(core::now() * 4.0));
    const float g = 0.004f + 0.002f * breathe;
    rounded(left - g * aspect() * 1.6f, top - g, w + 2.f * g * aspect() * 1.6f, h + 2.f * g, r + g,
            fade((p.accent & 0xFFFFFF00u) | 0x50u, a * (0.6f + 0.4f * breathe)));
  }
  // Card: shadow, body, a glass highlight on the top half, the accent on the left.
  rounded(left + 0.002f, top + 0.004f, w, h, r, fade(0x00000070, a));
  rounded(left, top, w, h, r, fade(0x0A1224EC, a));
  rounded(left + 0.0015f, top + 0.0015f, w - 0.003f, h * 0.46f, r, fade(0xFFFFFF0C, a));
  drawRect(left, top + r * 0.6f, 0.0028f * scale, h - r * 1.2f, fade(p.accent, a));

  // Name, then the tag as a rounded pill.
  const float tx = left + pad + 0.003f;
  const float ny = top + pad * 0.7f;
  drawTextFont(name.c_str(), tx, ny, nameSize, fade(kWhite, a), 0, 2);
  if (tagW > 0.f)
  {
    const float px = tx + nameW + gap, ph = tagSize * 1.45f, py = ny + (nameSize - ph) * 0.5f + 0.0012f;
    rounded(px, py, tagW, ph, ph * 0.5f, fade(p.accent, a));
    drawTextFont(tag.c_str(), px + tagW * 0.5f, py + (ph - tagSize) * 0.5f - 0.0004f, tagSize, fade(kInk, a), 1, 2);
  }
  // The line under: the button (its icon) and what's going on.
  if (twoLines)
  {
    const float ly = ny + nameSize * 1.08f;
    float lx = tx;
    if (!p.key.empty())
      lx += buttonIcons(p.key, lx, ly - subSize * 0.12f, keyH, a > 0.5f) + 0.005f;
    if (!sub.empty())
      drawTextFont(sub.c_str(), lx, ly, subSize, fade(0xB8C4D6FF, a), 0, 3);
  }
  // Pointer: a small triangle down at them.
  const float pw = 0.011f * scale;
  const float pts[6] = {x - pw * 0.5f, top + h - 0.0005f, x + pw * 0.5f, top + h - 0.0005f, x, top + h + pointerH};
  drawPoly(pts, 3, fade(p.focus ? kWhite : p.accent, a));
}

void edgeMarker(float angle, const Plate& p)
{
  if (bare::on())
    return bare::edgeMarker(angle, p);
  // Round the screen's middle on an oval, kept inside the edges; behind you it sits at the bottom.
  const float sx = std::sin(angle), cy = std::cos(angle);
  const float x = std::clamp(0.5f + sx * 0.44f, 0.06f, 0.94f);
  const float y = std::clamp(0.5f - cy * 0.40f, 0.10f, 0.88f);
  const float size = 0.0138f;
  const std::string label = p.tag.empty() ? lang::tr(p.name, false) : lang::tr(p.tag);
  const std::string dist = lang::tr(core::distance(p.distance));
  const float h = 0.030f, disc = h * 0.5f;
  const float discW = disc * aspect() * 2.f;
  const float w = discW + 0.010f + measure(label, size) * 0.92f + 0.008f + measure(dist, size) * 0.92f + 0.012f;
  const float left = std::clamp(x - w * 0.5f, 0.01f, 0.99f - w), top = y - h * 0.5f;
  rounded(left + 0.002f, top + 0.004f, w, h, h * 0.5f, 0x00000070);
  rounded(left, top, w, h, h * 0.5f, 0x0A1224EC);
  // A disc in the marker's colour with an arrow pointing the way to them.
  const float cxd = left + discW * 0.5f + 0.002f, cyd = top + h * 0.5f;
  {
    float pts[40];
    for (int i = 0; i < 20; ++i)
    {
      const float t = 6.2831853f * float(i) / 20.f;
      pts[i * 2] = cxd + std::cos(t) * (disc - 0.002f) * aspect();
      pts[i * 2 + 1] = cyd + std::sin(t) * (disc - 0.002f);
    }
    drawPoly(pts, 20, p.accent);
  }
  const float ax = sx, ay = -cy; // the screen direction to them
  const float len = disc * 0.62f;
  const float tipX = cxd + ax * len * aspect(), tipY = cyd + ay * len;
  const float bx = cxd - ax * len * 0.55f * aspect(), by = cyd - ay * len * 0.55f;
  const float px = -ay, py = ax; // across the arrow
  const float tri[6] = {tipX, tipY, bx + px * len * 0.6f * aspect(), by + py * len * 0.6f, bx - px * len * 0.6f * aspect(),
                        by - py * len * 0.6f};
  drawPoly(tri, 3, kInk);
  const float tx = left + discW + 0.010f;
  drawTextFont(label.c_str(), tx, top + (h - size) * 0.5f - 0.0006f, size, kWhite, 0, 2);
  drawTextFont(dist.c_str(), tx + measure(label, size) * 0.92f + 0.008f, top + (h - size) * 0.5f - 0.0006f, size,
               0xB8C4D6FF, 0, 3);
}

void toast(const std::string& title, const std::vector<std::string>& lines, double seconds)
{
  // Drawn by the HUD as a report card (the old centred box is gone).
  hud::report(title, lines, seconds);
}

void tick(double)
{
  // A plugin has the screen and didn't close the menu first: it's closed for it, as closeMenu does.
  if (g_open && input::screenTaken())
    close();
  if (input::pressed(input::Action::Menu) && !g_stack.empty())
    toggle();
  // The key that closed the menu is still down for a moment: the game must not take it for its own (Esc its pause menu).
  static bool s_wasOpen = false;
  static double s_closingUntil = 0;
  if (!g_open || g_stack.empty())
  {
    if (s_wasOpen)
      s_closingUntil = core::now() + 2.0;
    s_wasOpen = false;
    if (core::now() < s_closingUntil && !input::blockHeldMenuKeys())
      s_closingUntil = 0;
    for (int vk : {VK_TAB, VK_NEXT, VK_PRIOR}) // pressed before the menu was open: they flip nothing
      input::keyPressed(vk);
    return;
  }
  s_wasOpen = true;

  keepFromGame();
  input::Nav in = input::nav();
  if (!g_host)
  {
    in.turn += int(input::keyPressed(VK_TAB)) + int(input::keyPressed(VK_NEXT)) - int(input::keyPressed(VK_PRIOR));
    if (in.turn && flip(in.turn))
    {
      radio::sfx(radio::Sfx::Select);
      in = input::Nav{}; // (what was pressed with it was for the page before)
    }
  }

  Level& lv = g_stack.back();
  Items items = current(lv);
  if (lv.fresh)
    start(lv, items);
  settle(lv, items);
  if (in.up || in.down)
    lv.guard = panelrules::Guard{}; // (you've seen where it is)
  if (!lv.guard.ready(core::now()))
  {
    if (in.ok)
      core::log("menu: a press left out, the row under it had just gone (now \"%s\")",
                lv.sel < int(items.size()) ? items[size_t(lv.sel)].label.c_str() : "");
    in.ok = in.left = in.right = false;
  }
  if (g_host && g_host->input)
  {
    g_host->input(items, &lv.sel, &in);
    if (!g_open)
      return;
    fixSelection(lv, items, 1);
  }
  const int from = lv.sel;
  for (int i = 0; i < std::min(in.upN, 8); ++i)
    move(lv, items, -1, in.held);
  for (int i = 0; i < std::min(in.downN, 8); ++i)
    move(lv, items, 1, in.held);
  remember(lv, items);
  bool changed = false; // a value changed or an action ran: the page is built again to show it
  static double s_tick = 0; // (held down, the rows go by faster than a sound can follow)
  if ((in.up || in.down) && (!in.held || (lv.sel != from && core::now() - s_tick >= 0.07)))
  {
    s_tick = core::now();
    radio::sfx(radio::Sfx::Move);
  }
  if (!items.empty())
  {
    Item& it = items[size_t(lv.sel)];
    if ((in.left || in.right) && it.adjust)
    {
      it.adjust(in.left ? -1 : 1);
      radio::sfx(radio::Sfx::Move);
      changed = true;
    }
    if (in.ok && it.select)
    {
      radio::sfx(radio::Sfx::Select);
      const size_t depth = g_stack.size();
      const Level* before = &g_stack.back();
      it.select();
      changed = true;
      if (g_stack.size() != depth || !g_open || before != &g_stack.back())
        return;
    }
  }
  if (input::screenTaken())
    return; // (a plugin's row took it just now: not drawn once more over its picture)
  if (in.back)
  {
    radio::sfx(g_stack.size() > 1 ? radio::Sfx::Back : radio::Sfx::Close);
    pop();
    return;
  }

  Level& top = g_stack.back();
  if (changed)
  {
    items = current(top);
    settle(top, items);
    remember(top, items);
  }
  if (g_host || bare::on())
  {
    View view;
    for (const Level& l : g_stack)
      view.path.push_back(l.page.title);
    view.items = &items;
    view.sel = top.sel;
    view.scroll = &top.scroll;
    view.flips = !g_host && top.page.beside;
    if (!g_host)
      bare::menu(view, hud::shiftLine());
    else if (g_host->draw)
      g_host->draw(view);
    return;
  }
  const int n = int(items.size());
  // The rows as they are laid out: a text too long for one line goes on over the next ones.
  measuredTick();
  std::vector<Shown> rows;
  std::vector<float> heights;
  std::vector<bool> headings;
  float allH = 0.f;
  for (const Item& it : items)
  {
    rows.push_back(shape(it));
    heights.push_back(rows.back().height);
    headings.push_back(it.header);
    allH += heights.back();
  }
  const int visible = menurows::window(heights, headings, top.sel, kListH, &top.scroll);
  const bool more = visible < n;
  float shownH = 0.f;
  for (int i = top.scroll; i < top.scroll + visible; ++i)
    shownH += heights[size_t(i)];

  // ---- Drawing ----
  const double now = core::now();
  static double s_lastFrame = 0, s_openAt = 0;
  if (now - s_lastFrame > 0.3)
    s_openAt = now; // just opened: slide in
  s_lastFrame = now;
  const float openT = std::min(1.f, float(now - s_openAt) / 0.2f);
  const float slide = 1.f - (1.f - openT) * (1.f - openT) * (1.f - openT);
  const float X = kX - (1.f - slide) * 0.035f;
  const float footH = 0.032f;
  const float rowsTop = kY + kHeaderH + kSubH;
  const float totalH = kHeaderH + kSubH + shownH + 0.006f + footH;
  const float r = 0.012f;

  // Card and its shadow.
  rounded(X + 0.004f, kY + 0.007f, kW, totalH, r, 0x00000070);
  rounded(X, kY, kW, totalH, r, 0x0A1122F2);

  // Header: as the banner and the status bar: the gold shield, LPDFR, the light bar.
  rounded(X, kY, kW, kHeaderH, r, 0x1A3A78F6);
  gradient(X, kY + kHeaderH * 0.45f, kW, kHeaderH * 0.55f, 0x12285AF6, 0x0A1834F6, 6);
  rounded(X + 0.002f, kY + 0.0015f, kW - 0.004f, kHeaderH * 0.42f, r, 0xFFFFFF10);
  {
    const float bh = 0.040f, bw = bh * 0.8f * aspect(), bx = X + 0.014f, by = kY + 0.011f;
    const float pts[10] = {bx, by, bx + bw, by, bx + bw, by + bh * 0.62f, bx + bw * 0.5f, by + bh, bx, by + bh * 0.62f};
    drawPoly(pts, 5, 0xE8C25AFF);
    const float m = bh * 0.2f;
    drawRect(bx + m * aspect(), by + m, bw - 2.f * m * aspect(), bh * 0.36f, 0x0B1A38FF);
    drawTextFont(MOD_NAME, bx + bw + 0.010f, kY + 0.006f, 0.036f, kWhite, 0, 2);
    drawTextFont(lang::tr("LEONIDA POLICE  \xC2\xB7  FIRST RESPONSE").c_str(), bx + bw + 0.011f, kY + 0.043f, 0.0118f, 0xC9D6EAFF, 0, 3);
  }
  lightBar(X, kY + kHeaderH - 0.004f, kW, 0.004f);

  // Where you are: the pages you came through, the count as a pill.
  float y = kY + kHeaderH;
  drawRect(X, y, kW, kSubH, 0x070C18F4);
  {
    int selectable = 0, selIndex = 0;
    for (int i = 0; i < n; ++i)
      if (!items[size_t(i)].header)
      {
        ++selectable;
        if (i <= top.sel)
          selIndex = selectable;
      }
    const std::string count = core::fmt("%d / %d", selIndex, selectable);
    const float cw = textWidth(count, 0.0135f) + 0.012f;
    rounded(X + kW - cw - 0.010f, y + (kSubH - 0.020f) * 0.5f, cw, 0.020f, 0.010f, 0x1C2A44FF);
    drawText(count.c_str(), X + kW - 0.010f - cw * 0.5f, y + (kSubH - 0.0135f) * 0.5f, 0.0135f, 0xA9B6C8FF, 1);
    // The pages over this one, as many of the nearest as there's room for: whole names, never half of one.
    const float room = kW - cw - 0.034f;
    const std::string whole = lang::tr(top.page.title);
    const float size = std::max(0.0105f, std::min(0.0165f, 0.0165f * room / std::max(0.001f, measure(whole, 0.0165f)))); // (a long name is set smaller)
    const std::string title = fit(whole, size + 0.0001f > 0.0165f ? 0.0165f : size - 0.0001f, room);
    std::string trail;
    for (size_t k = g_stack.size() - 1; k-- > 0;)
    {
      const std::string longer = lang::tr(g_stack[k].page.title) + "  \xE2\x80\xBA  " + trail;
      if (measure(longer + title, 0.0165f) > room)
        break;
      trail = longer;
    }
    // (This font is a little narrower than the one that's measured; Chinese and the like aren't.)
    const bool wide = std::any_of(trail.begin(), trail.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xE3; });
    drawTextFont(trail.c_str(), X + 0.012f, y + (kSubH - 0.0165f) * 0.5f, 0.0165f, 0x7F8DA3FF, 0, 3);
    drawTextFont(title.c_str(), X + 0.012f + (trail.empty() ? 0.f : getTextWidth(trail.c_str(), 0.0165f) * (wide ? 1.f : 0.92f)),
                 y + (kSubH - size) * 0.5f, size, kWhite, 0, 2);
  }
  y += kSubH;

  // The highlight is on the selected row at once, also when the list scrolls or starts over.
  float selTarget = rowsTop;
  for (int i = top.scroll; i < top.sel && i < n; ++i)
    selTarget += heights[size_t(i)];
  const float selH = n > 0 ? heights[size_t(top.sel)] : kRowH;
  if (n > 0 && !items[size_t(top.sel)].header)
  {
    const float w = kW - 0.012f - (more ? 0.006f : 0.f);
    rounded(X + 0.006f, selTarget + 0.003f, w, selH - 0.006f, 0.008f, 0x2D63D8F4);
    rounded(X + 0.006f, selTarget + 0.003f, w, (kRowH - 0.006f) * 0.48f, 0.008f, 0xFFFFFF16);
  }

  for (int i = top.scroll; i < top.scroll + visible; ++i)
  {
    const Item& it = items[size_t(i)];
    const float rowH = heights[size_t(i)];
    const bool sel = i == top.sel;
    if (it.header)
    {
      // A section: small caps and a fine rule.
      const std::string caps = lang::upper(lang::tr(it.label));
      const float hs = 0.0128f;
      if (!caps.empty())
      {
        drawTextFont(caps.c_str(), X + 0.014f, y + (kRowH - hs) * 0.5f + 0.002f, hs, 0x6F9CFFFF, 0, 2);
        const float lx = X + 0.020f + textWidth(caps, hs) * 0.85f;
        drawRect(lx, y + kRowH * 0.5f + 0.002f, X + kW - 0.014f - lx, 0.0010f, 0x6F9CFF30);
      }
      else
        drawRect(X + 0.014f, y + rowH * 0.5f, kW - 0.028f, 0.0010f, 0xFFFFFF1C);
    }
    else
    {
      const uint32_t col = sel ? kWhite : (it.color ? it.color : 0xD6DEEAFF);
      const float right = X + kW - (more ? 0.016f : 0.012f);
      const Shown& s = rows[size_t(i)];
      const float text = y + (kRowH - kText) * 0.5f - kRowTextOffset;
      for (size_t k = 0; k < s.row->label.size(); ++k)
        drawText(s.row->label[k].c_str(), X + 0.014f + s.art, text + kLineH * float(k), kText, col, 0);
      for (size_t k = 0; s.under && k < s.under->size(); ++k)
        drawText((*s.under)[k].c_str(), X + 0.014f + s.art, y + kRowH - 0.0045f + kLineH * float(s.row->lines - 1) + kUnderH * float(k), kUnder,
                 sel ? 0xDCE6F7FF : 0x8C9AB0FF, 0);
      if (it.icon)
        rowart::icon(pen(), it.icon, X + 0.014f, y + (kRowH - rowart::kIconH) * 0.5f, rowart::kIconH, aspect(), sel ? kWhite : 0x8FB0E8FF,
                     sel ? 0x2D63D8FF : 0x0A1122FF);
      const float end = right - (it.opens && !s.link ? kArrow : 0.f); // where its value ends, or the bar behind that
      if (it.meter >= 0)
        rowart::meter(pen(), end - rowart::kMeterW, y + (kRowH - rowart::kMeterH) * 0.5f, rowart::kMeterW, rowart::kMeterH,
                      evidencewords::filled(it.meter), evidencewords::color(it.meter), sel ? 0xFFFFFF48 : 0xFFFFFF22);
      if (s.toggle)
      {
        const bool onv = s.value == "ON";
        const float pw = 0.036f, ph = 0.019f, px = right - pw, py = y + (rowH - ph) * 0.5f;
        rounded(px, py, pw, ph, ph * 0.5f, onv ? 0x2FBF71FF : 0x3A4456FF);
        drawTextFont(lang::tr(s.value).c_str(), px + pw * 0.5f, py + (ph - 0.0118f) * 0.5f - 0.0004f, 0.0118f,
                     onv ? 0x06140CFF : 0xB8C4D6FF, 1, 2);
      }
      else if (!s.link)
        for (size_t k = 0; k < s.row->value.size(); ++k)
          drawText(s.row->value[k].c_str(), end - rowart::after(it.meter), text + kLineH * float(s.row->valueFrom + int(k)), kText,
                   sel ? 0xE6ECF5FF : it.meter >= 0 ? evidencewords::color(it.meter) : 0x9FB0C8FF, 2);
      if (s.link || (it.opens && !s.toggle))
      {
        const float cx = right - 0.004f, cy = y + rowH * 0.5f, k = 0.0055f;
        drawLine(cx - k * aspect() * 1.2f, cy - k, cx, cy, 0.0022f, sel ? kWhite : 0x7F8DA3FF);
        drawLine(cx, cy, cx - k * aspect() * 1.2f, cy + k, 0.0022f, sel ? kWhite : 0x7F8DA3FF);
      }
      // A fine line under a row of several lines: where the next one begins.
      if ((s.row->lines > 1 || s.under) && !sel && i + 1 < top.scroll + visible && !items[size_t(i + 1)].header && i + 1 != top.sel)
        drawRect(X + 0.014f, y + rowH, kW - 0.030f, 0.0010f, 0xFFFFFF14);
    }
    y += rowH;
  }
  // A slim scrollbar when the page runs past the screen.
  if (more)
  {
    float above = 0.f;
    for (int i = 0; i < top.scroll; ++i)
      above += heights[size_t(i)];
    const float trackY = rowsTop + 0.004f, trackH = shownH - 0.008f;
    drawRect(X + kW - 0.007f, trackY, 0.0022f, trackH, 0xFFFFFF14);
    const float thumbH = std::max(0.02f, trackH * shownH / allH);
    const float thumbY = trackY + (trackH - thumbH) * above / std::max(0.001f, allH - shownH);
    rounded(X + kW - 0.0075f, thumbY, 0.0032f, thumbH, 0.002f, 0x6F9CFFC0);
  }
  y = rowsTop + shownH + 0.006f;

  // Button help for the device you're using.
  const bool canAdjust = n > 0 && items[size_t(top.sel)].adjust;
  std::vector<std::pair<std::string, std::string>> help = {{input::promptOk(), lang::tr("select")}, {input::promptBack(), lang::tr("back")}};
  if (canAdjust)
    help.push_back({input::promptAdjust(), lang::tr("change")});
  if (const std::string flips = top.page.beside ? input::promptPages() : std::string(); !flips.empty())
    help.push_back({flips, lang::tr("pages")});
  {
    // (Four of them on a keyboard: smaller and closer together, so they stay on the card.)
    float icon = 0.020f, size = 0.0145f, gap = 0.014f, total = 0.f;
    drawRect(X + 0.010f, y, kW - 0.020f, 0.0010f, 0xFFFFFF14);
    for (int k = 0; k < 6; ++k)
    {
      total = -gap;
      for (const auto& hp : help)
        total += buttonIcons(hp.first, 0.f, 0.f, icon, false) + 0.004f + measure(hp.second, size) + gap;
      if (total <= kW - 0.016f)
        break;
      icon *= 0.94f, size *= 0.94f, gap *= 0.80f;
    }
    float hx = X + (kW - total) * 0.5f;
    for (const auto& hp : help)
    {
      hx += buttonIcons(hp.first, hx, y + (footH - icon) * 0.5f, icon, true) + 0.004f;
      drawTextFont(hp.second.c_str(), hx, y + (footH - size) * 0.5f, size, 0x9FB0C8FF, 0, 3);
      hx += measure(hp.second, size) + gap;
    }
    y += footH;
  }

  // What the selected row does, on a card below.
  if (n > 0 && !items[size_t(top.sel)].desc.empty())
  {
    const std::vector<std::string>& lines = wrapped(lang::tr(items[size_t(top.sel)].desc), 0.0158f, kW - 0.030f - 0.012f);
    const float lh = 0.019f;
    const float h = lh * float(lines.size()) + 0.016f;
    y += 0.008f;
    rounded(X + 0.003f, y + 0.005f, kW, h, 0.010f, 0x00000060);
    rounded(X, y, kW, h, 0.010f, 0x0A1122EE);
    const float ix = X + 0.016f, iy = y + 0.009f + 0.0065f;
    {
      float pts[40];
      for (int k = 0; k < 20; ++k)
      {
        const float t = 6.2831853f * float(k) / 20.f;
        pts[k * 2] = ix + std::cos(t) * 0.0075f * aspect();
        pts[k * 2 + 1] = iy + std::sin(t) * 0.0075f;
      }
      drawPoly(pts, 20, 0x3D7BFFFF);
    }
    drawTextFont("i", ix, iy - 0.0062f, 0.0125f, kWhite, 1, 2);
    float ly = y + 0.008f;
    for (const std::string& l : lines)
    {
      drawText(l.c_str(), X + 0.030f, ly, 0.0158f, 0xB8C4D6FF, 0);
      ly += lh;
    }
  }
}
}
