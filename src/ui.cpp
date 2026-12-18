#include "ui.h"

#include "radio.h"

namespace ui
{
namespace
{
struct Level
{
  Page page;
  int sel = 0;
  int scroll = 0;
};
std::vector<Level> g_stack;
Page g_root;
bool g_open = false;

constexpr float kX = 0.015f, kY = 0.20f, kW = 0.25f;
constexpr float kHeaderH = 0.064f, kSubH = 0.030f, kRowH = 0.031f;
constexpr int kVisible = 13;
constexpr float kText = 0.0205f;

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

std::string g_toastTitle;
std::vector<std::string> g_toastLines;
double g_toastUntil = 0;

// Roughly how wide text is on screen (window widths) at this height: average glyph of the overlay font.
float textWidth(const std::string& s, float size)
{
  return float(s.size()) * size * 0.31f;
}

// Shortens text to fit a width, ending in "..".
std::string fit(const std::string& s, float size, float width)
{
  if (textWidth(s, size) <= width)
    return s;
  size_t keep = size_t(std::max(1, int(width / (size * 0.31f)) - 2));
  while (keep > 0 && keep < s.size() && (static_cast<unsigned char>(s[keep]) & 0xC0) == 0x80)
    --keep; // don't cut a UTF-8 character in half
  return s.substr(0, keep) + "..";
}

void textAt(const std::string& s, float x, float rowY, float rowH, uint32_t rgba, int align)
{
  drawText(s.c_str(), x, rowY + (rowH - kText) * 0.5f, kText, rgba, align);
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

void move(Level& lv, const Items& items, int dir)
{
  const int n = int(items.size());
  if (n == 0)
    return;
  for (int tries = 0; tries < n; ++tries)
  {
    lv.sel = (lv.sel + dir + n) % n;
    if (!items[size_t(lv.sel)].header)
      break;
  }
}

std::vector<std::string> wrap(const std::string& d, size_t perLine)
{
  std::vector<std::string> lines;
  std::string line, word;
  auto flush = [&] {
    if (!line.empty())
      lines.push_back(line);
    line.clear();
  };
  for (size_t i = 0; i <= d.size(); ++i)
  {
    if (i == d.size() || d[i] == ' ' || d[i] == '\n')
    {
      if (!line.empty() && line.size() + word.size() + 1 > perLine)
        flush();
      if (!word.empty())
        line += (line.empty() ? "" : " ") + word;
      word.clear();
      if (i < d.size() && d[i] == '\n')
        flush();
    }
    else
      word += d[i];
  }
  flush();
  return lines;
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
  return it;
}

Item section(std::string label)
{
  Item it;
  it.label = std::move(label);
  it.header = true;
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
  g_stack.push_back({root, 0, 0});
  g_open = true;
}

void show(const Page& page)
{
  g_stack.clear();
  g_stack.push_back({page, 0, 0});
  g_open = true;
}

void push(const Page& page)
{
  g_stack.push_back({page, 0, 0});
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

bool isOpen()
{
  return g_open;
}

void toggle()
{
  if (!g_open)
  {
    g_stack.clear();
    g_stack.push_back({g_root, 0, 0});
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
  size_t longest = 0;
  for (const auto& l : lines)
    longest = std::max(longest, l.first.size());
  w = std::max(w, float(longest) * size * 0.31f + 0.02f);
  if (x < 0.f)
    x = 0.5f - w * 0.5f;
  shadow(x, y, w, h);
  drawRect(x, y, w, h, kPanel);
  drawRect(x, y, 0.003f, h, kBlue);
  drawRect(x, y, w, 0.0015f, 0xFFFFFF18);
  float ly = y + size * 0.35f;
  for (const auto& l : lines)
  {
    drawText(l.first.c_str(), x + 0.008f, ly, size, l.second, 0);
    ly += lineH;
  }
}

void hint(input::Action a, const std::string& text)
{
  hintRaw(input::prompt(a), text);
}

void hintRaw(const std::string& button, const std::string& text)
{
  for (const Hint& h : g_hints)
    if (h.button == button && h.text == text)
      return;
  g_hints.push_back({button, text});
}

void drawHints()
{
  if (g_hints.empty())
    return;
  // One row of "[key] text" chips, centred near the bottom of the screen.
  constexpr float size = 0.019f, pad = 0.006f, gap = 0.010f, h = 0.032f, y = 0.885f;
  auto width = [&](const std::string& s) {
    return float(s.size()) * size * 0.30f;
  };
  float total = 0;
  for (const Hint& hn : g_hints)
    total += width(hn.button) + width(hn.text) + pad * 4 + gap;
  total -= gap;
  float x = 0.5f - total * 0.5f;
  for (const Hint& hn : g_hints)
  {
    const float bw = width(hn.button) + pad * 2, tw = width(hn.text) + pad * 2;
    shadow(x, y, bw + tw, h);
    drawRect(x, y, bw, h, kSel);
    drawText(hn.button.c_str(), x + bw * 0.5f, y + (h - size) * 0.5f, size, kSelText, 1);
    drawRect(x + bw, y, tw, h, kPanel);
    drawRect(x + bw, y + h - 0.002f, tw, 0.002f, kBlue);
    drawText(hn.text.c_str(), x + bw + pad, y + (h - size) * 0.5f, size, kWhite, 0);
    x += bw + tw + gap;
  }
  g_hints.clear();
}

void commandPanel(const std::string& title, const std::string& status,
                  const std::vector<std::pair<std::string, std::string>>& rows, int selected)
{
  constexpr float x = 0.78f, w = 0.20f, size = 0.0195f, rowH = 0.034f;
  float y = 0.56f;
  const float h = 0.064f + rowH * float(rows.size()) + 0.008f;
  shadow(x, y, w, h);
  drawRect(x, y, w, h, kPanel);
  gradient(x, y, w, 0.058f, 0x16305FF0, 0x0B1A38F0, 8);
  lightBar(x, y + 0.058f, w, 0.003f);
  drawText(fit(title, 0.021f, w - 0.02f).c_str(), x + 0.010f, y + 0.008f, 0.021f, kWhite, 0);
  drawText(fit(status, 0.016f, w - 0.02f).c_str(), x + 0.010f, y + 0.036f, 0.016f, kGrey, 0);
  y += 0.064f;
  for (size_t i = 0; i < rows.size(); ++i)
  {
    const auto& r = rows[i];
    const bool sel = int(i) == selected;
    if (sel)
    {
      drawRect(x + 0.004f, y + 0.002f, w - 0.008f, rowH - 0.004f, kSel);
      drawRect(x + 0.004f, y + 0.002f, 0.004f, rowH - 0.004f, kBlue);
    }
    else if (i + 1 < rows.size())
      drawRect(x + 0.012f, y + rowH - 0.001f, w - 0.024f, 0.001f, kRowLine);
    float tx = x + 0.014f;
    if (!r.first.empty())
    {
      const float bw = std::max(0.028f, textWidth(r.first, size) + 0.012f);
      drawRect(tx, y + 0.005f, bw, rowH - 0.010f, sel ? kBlue : 0xF2F5FAF0);
      drawText(r.first.c_str(), tx + bw * 0.5f, y + (rowH - size) * 0.5f, size, sel ? kWhite : kSelText, 1);
      tx += bw + 0.008f;
    }
    drawText(fit(r.second, size, x + w - tx - 0.01f).c_str(), tx, y + (rowH - size) * 0.5f, size,
             sel ? kSelText : kWhite, 0);
    y += rowH;
  }
}

void worldMarker(float x, float y, const std::string& label)
{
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
// Text width from the overlay itself when it can tell, else the estimate.
float measure(const std::string& s, float size)
{
  const float w = getTextWidth(s.c_str(), size);
  return w > 0.f ? w : textWidth(s, size);
}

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
  // Near: full size and colour; far: down to 80% and 55% opacity.
  const float d = std::max(0.f, p.distance);
  const float scale = std::clamp(1.1f - d / 70.f, 0.8f, 1.1f);
  const float a = p.focus ? 1.f : std::clamp(1.15f - d / 60.f, 0.55f, 1.f);

  const float nameSize = 0.0175f * scale, subSize = 0.0135f * scale, tagSize = 0.0118f * scale;
  const float pad = 0.007f * scale, edge = 0.0032f * scale, gap = 0.006f * scale;
  const std::string name = fit(p.name, nameSize, 0.20f);
  const std::string sub = fit(p.sub, subSize, 0.24f);
  const float nameW = measure(name, nameSize);
  const float tagW = p.tag.empty() ? 0.f : measure(p.tag, tagSize) + 0.008f * scale;
  const float subW = sub.empty() ? 0.f : measure(sub, subSize);
  const float lineW = nameW + (tagW > 0.f ? gap + tagW : 0.f);
  const float w = edge + pad * 2.f + std::max(lineW, subW);
  const float h = pad * 1.6f + nameSize * 1.05f + (sub.empty() ? 0.f : subSize * 1.15f);
  const float pointerH = 0.011f * scale;
  const float left = x - w * 0.5f, top = y - pointerH - h;

  // Card: shadow, a dark gradient, a faint top highlight, the coloured edge on the left.
  drawRect(left + 0.002f, top + 0.003f, w, h, fade(0x00000060, a));
  gradient(left, top, w, h, fade(0x111B30EC, a), fade(0x070B16EC, a), 6);
  drawRect(left, top, w, 0.0012f, fade(0xFFFFFF22, a));
  drawRect(left, top, edge, h, fade(p.accent, a));
  if (p.focus)
  {
    // A thin outline in the accent colour round the one you're facing.
    const float t = 0.0011f;
    drawRect(left, top - t, w, t, fade(p.accent, a));
    drawRect(left, top + h, w, t, fade(p.accent, a));
    drawRect(left + w, top - t, t, h + t * 2.f, fade(p.accent, a));
  }

  // Name, then the tag as a pill in the accent colour.
  const float tx = left + edge + pad;
  const float ny = top + pad * 0.8f;
  drawText(name.c_str(), tx, ny, nameSize, fade(kWhite, a), 0);
  if (tagW > 0.f)
  {
    const float px = tx + nameW + gap, ph = tagSize * 1.35f, py = ny + (nameSize - ph) * 0.5f + 0.001f;
    drawRect(px, py, tagW, ph, fade(p.accent, a));
    drawText(p.tag.c_str(), px + tagW * 0.5f, py + (ph - tagSize) * 0.5f, tagSize, fade(kInk, a), 1);
  }
  if (!sub.empty())
    drawText(sub.c_str(), tx, ny + nameSize * 1.05f, subSize, fade(kGrey, a), 0);

  // Pointer: a small downward chevron under the card's middle.
  const uint32_t pc = fade(p.focus ? kWhite : p.accent, a);
  const int rows = 4;
  for (int i = 0; i < rows; ++i)
  {
    const float rw = (0.011f - float(i) * 0.0026f) * scale, rh = pointerH / float(rows);
    drawRect(x - rw * 0.5f, top + h + float(i) * rh, rw, rh + 0.0003f, pc);
  }
}

void edgeMarker(float angle, const Plate& p)
{
  // Round the screen's middle on an oval, kept inside the edges; behind you it sits at the bottom.
  const float sx = std::sin(angle), cy = std::cos(angle);
  const float x = std::clamp(0.5f + sx * 0.44f, 0.06f, 0.94f);
  const float y = std::clamp(0.5f - cy * 0.40f, 0.10f, 0.88f);
  const float size = 0.0135f;
  const std::string text = (p.tag.empty() ? p.name : p.tag) + core::fmt("  %.0f m", p.distance);
  const float tw = measure(text, size), arrow = 0.016f, pad = 0.006f;
  const float w = arrow + tw + pad * 2.f, h = 0.026f;
  const float left = std::clamp(x - w * 0.5f, 0.01f, 0.99f - w), top = y - h * 0.5f;
  drawRect(left + 0.002f, top + 0.003f, w, h, 0x00000060);
  drawRect(left, top, w, h, 0x0B1220E6);
  drawRect(left, top, arrow, h, p.accent);
  // The arrow: which way to turn (left, right, or ahead / behind).
  const char* glyph = std::fabs(sx) < 0.35f ? (cy > 0.f ? "^" : "v") : (sx > 0.f ? ">" : "<");
  drawText(glyph, left + arrow * 0.5f, top + (h - 0.017f) * 0.5f, 0.017f, kInk, 1);
  drawText(text.c_str(), left + arrow + pad, top + (h - size) * 0.5f, size, kWhite, 0);
}

void toast(const std::string& title, const std::vector<std::string>& lines, double seconds)
{
  g_toastTitle = title;
  g_toastLines = lines;
  g_toastUntil = core::now() + seconds;
}

void drawToast(double now)
{
  if (now >= g_toastUntil || (g_toastTitle.empty() && g_toastLines.empty()))
    return;
  std::vector<std::pair<std::string, uint32_t>> lines;
  if (!g_toastTitle.empty())
    lines.push_back({g_toastTitle, kBlue});
  for (const std::string& l : g_toastLines)
    for (const std::string& w : wrap(l, 64))
      lines.push_back({w, kWhite});
  panel(-1.f, 0.64f, 0.30f, lines, 0.0185f);
}

void tick(double)
{
  if (input::pressed(input::Action::Menu) && !g_stack.empty())
    toggle();
  if (!g_open || g_stack.empty())
    return;

  blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
  const input::Nav in = input::nav();

  Level& lv = g_stack.back();
  Items items = current(lv);
  fixSelection(lv, items, 1);
  if (in.up)
    move(lv, items, -1);
  if (in.down)
    move(lv, items, 1);
  if (in.up || in.down)
    radio::sfx(radio::Sfx::Move);
  if (!items.empty())
  {
    Item& it = items[size_t(lv.sel)];
    if ((in.left || in.right) && it.adjust)
    {
      it.adjust(in.left ? -1 : 1);
      radio::sfx(radio::Sfx::Move);
    }
    if (in.ok && it.select)
    {
      radio::sfx(radio::Sfx::Select);
      const size_t depth = g_stack.size();
      const Level* before = &g_stack.back();
      it.select();
      if (g_stack.size() != depth || !g_open || before != &g_stack.back())
        return;
    }
  }
  if (in.back)
  {
    radio::sfx(g_stack.size() > 1 ? radio::Sfx::Back : radio::Sfx::Close);
    pop();
    return;
  }

  Level& top = g_stack.back();
  items = current(top);
  fixSelection(top, items, 1);
  const int n = int(items.size());
  if (top.sel < top.scroll)
    top.scroll = top.sel;
  if (top.sel >= top.scroll + kVisible)
    top.scroll = top.sel - kVisible + 1;
  top.scroll = std::max(0, std::min(top.scroll, std::max(0, n - kVisible)));

  float y = kY;
  {
    // One shadow under the whole menu (header, rows, footer and the help box below).
    const int shown = std::min(n, kVisible);
    float total = kHeaderH + kSubH + kRowH * float(shown) + (n > kVisible ? 0.016f : 0.f) + 0.024f;
    shadow(kX, y, kW, total);
  }
  gradient(kX, y, kW, kHeaderH, 0x1A3A78F4, 0x081530F4, 12);
  drawRect(kX, y, kW, 0.0015f, 0xFFFFFF30);
  // A badge: a small shield shape left of the title.
  drawRect(kX + 0.016f, y + 0.012f, 0.022f, 0.026f, 0xE8C25AFF);
  drawRect(kX + 0.019f, y + 0.038f, 0.016f, 0.006f, 0xE8C25AFF);
  drawRect(kX + 0.0235f, y + 0.044f, 0.007f, 0.004f, 0xE8C25AFF);
  drawRect(kX + 0.020f, y + 0.017f, 0.014f, 0.016f, 0x0B1A38FF);
  drawText(MOD_NAME, kX + 0.046f, y + 0.008f, 0.032f, kWhite, 0);
  drawText("LEONIDA POLICE  -  FIRST RESPONSE", kX + 0.047f, y + 0.040f, 0.0125f, 0xC9D6EAFF, 0);
  lightBar(kX, y + kHeaderH - 0.004f, kW, 0.004f);
  y += kHeaderH;

  drawRect(kX, y, kW, kSubH, kBar);
  textAt(fit(top.page.title, kText, kW * 0.72f), kX + 0.008f, y, kSubH, kGrey, 0);
  int selectable = 0, selIndex = 0;
  for (int i = 0; i < n; ++i)
    if (!items[size_t(i)].header)
    {
      ++selectable;
      if (i <= top.sel)
        selIndex = selectable;
    }
  textAt(core::fmt("%d / %d", selIndex, selectable), kX + kW - 0.008f, y, kSubH, kGrey, 2);
  y += kSubH;

  for (int i = top.scroll; i < n && i < top.scroll + kVisible; ++i)
  {
    const Item& it = items[size_t(i)];
    const bool sel = i == top.sel;
    if (it.header)
    {
      drawRect(kX, y, kW, kRowH, kHeadRow);
      drawRect(kX + 0.010f, y + kRowH * 0.5f, 0.012f, 0.0015f, kBlue);
      textAt(it.label, kX + 0.028f, y, kRowH, 0x7FA8FFFF, 0);
    }
    else
    {
      drawRect(kX, y, kW, kRowH, sel ? kSel : kRow);
      if (sel)
        drawRect(kX, y, 0.005f, kRowH, kBlue);
      else
        drawRect(kX + 0.010f, y + kRowH - 0.001f, kW - 0.020f, 0.001f, kRowLine);
      const uint32_t col = sel ? kSelText : (it.color ? it.color : kWhite);
      // Label first; the value gets what is left (at least a third of the row) so the two never overlap.
      const float room = kW - 0.018f - 0.012f;
      std::string value = it.value ? it.value() : std::string();
      float valueW = value.empty() ? 0.f : std::min(textWidth(value, kText), std::max(room * 0.34f, room - textWidth(it.label, kText)));
      if (!value.empty())
        value = fit(value, kText, valueW);
      const std::string label = fit(it.label, kText, room - (value.empty() ? 0.f : textWidth(value, kText)));
      textAt(label, kX + 0.010f, y, kRowH, col, 0);
      if (!value.empty())
        textAt(value, kX + kW - 0.008f, y, kRowH, sel ? kSelText : kGrey, 2);
    }
    y += kRowH;
  }
  if (n > kVisible)
  {
    drawRect(kX, y, kW, 0.016f, kBar);
    drawText(top.scroll + kVisible < n ? "v  more  v" : "^  more  ^", kX + kW * 0.5f, y + 0.001f, 0.014f, kGrey, 1);
    y += 0.016f;
  }

  // Button help for the device you are using.
  const bool canAdjust = n > 0 && items[size_t(top.sel)].adjust;
  std::string help = input::promptOk() + " select   " + input::promptBack() + " back";
  if (canAdjust)
    help += "   " + input::promptAdjust() + " change";
  drawRect(kX, y, kW, 0.024f, kBar);
  drawRect(kX, y, kW, 0.0012f, 0xFFFFFF14);
  drawText(help.c_str(), kX + kW * 0.5f, y + 0.0045f, 0.0145f, 0x9FB0C8FF, 1);
  y += 0.024f;

  if (n > 0 && !items[size_t(top.sel)].desc.empty())
  {
    const std::vector<std::string> lines = wrap(items[size_t(top.sel)].desc, 46);
    const float lh = 0.019f;
    const float h = lh * float(lines.size()) + 0.012f;
    y += 0.004f;
    shadow(kX, y, kW, h);
    drawRect(kX, y, kW, h, kPanel);
    drawRect(kX, y, 0.003f, h, kBlue);
    float ly = y + 0.007f;
    for (const std::string& l : lines)
    {
      drawText(l.c_str(), kX + 0.008f, ly, 0.0165f, kGrey, 0);
      ly += lh;
    }
  }
}
}
