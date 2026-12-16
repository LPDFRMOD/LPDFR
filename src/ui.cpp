#include "ui.h"

#include <xinput.h>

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
int g_menuKey = VK_F5;

constexpr float kX = 0.015f, kY = 0.22f, kW = 0.235f;
constexpr float kHeaderH = 0.060f, kSubH = 0.030f, kRowH = 0.031f;
constexpr int kVisible = 12;
constexpr float kText = 0.0205f;

constexpr uint32_t kNavy = 0x0A1A3FF2;
constexpr uint32_t kBar = 0x05070DF0;
constexpr uint32_t kRow = 0x000000B4;
constexpr uint32_t kSel = 0xF2F5FAF5;
constexpr uint32_t kSelText = 0x0A1A3FFF;
constexpr uint32_t kHeadRow = 0x10264FD8;

WORD g_padPrev = 0;
double g_padNext = 0;

// Keys come from ViceHook's keyboard handler: GetAsyncKeyState goes quiet while the game's
// keyboard input is blocked, the handler keeps receiving every transition.
volatile bool g_down[256] = {};
volatile LONG g_presses[256] = {};
double g_repeatAt[256] = {};

using PadFn = BOOL (*)(VhPad*);
PadFn padFn()
{
  static PadFn fn = reinterpret_cast<PadFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
  return fn;
}

bool pressed(int vk, double now, bool repeat)
{
  vk &= 0xFF;
  if (InterlockedExchange(&g_presses[vk], 0) > 0)
  {
    g_repeatAt[vk] = now + 0.35;
    return true;
  }
  if (repeat && g_down[vk] && now >= g_repeatAt[vk])
  {
    g_repeatAt[vk] = now + 0.07;
    return true;
  }
  return false;
}

void textAt(const std::string& s, float x, float rowY, float rowH, uint32_t rgba, int align)
{
  drawText(s.c_str(), x, rowY + (rowH - kText) * 0.5f, kText, rgba, align);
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

int menuKey()
{
  return g_menuKey;
}

void setMenuKey(int vk)
{
  if (vk > 0 && vk < 256)
    g_menuKey = vk;
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp)
{
  if (key >= 256)
    return;
  g_down[key] = !isUp;
  if (!isUp && !wasDown)
    InterlockedIncrement(&g_presses[key]);
}

bool keyPressed(int vk)
{
  return InterlockedExchange(&g_presses[vk & 0xFF], 0) > 0;
}

std::string keyName(int vk)
{
  if (vk >= VK_F1 && vk <= VK_F24)
    return "F" + std::to_string(vk - VK_F1 + 1);
  if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
    return std::string(1, char(vk));
  return core::fmt("key 0x%02X", vk);
}

void panel(float x, float y, float w, const std::vector<std::pair<std::string, uint32_t>>& lines, float size)
{
  const float lineH = size * 1.35f;
  const float h = lineH * float(lines.size()) + size * 0.7f;
  size_t longest = 0;
  for (const auto& l : lines)
    longest = std::max(longest, l.first.size());
  w = std::max(w, float(longest) * size * 0.31f + 0.02f);
  if (x < 0.f)
    x = 0.5f - w * 0.5f;
  drawRect(x, y, w, h, 0x05070DD0);
  drawRect(x, y, 0.003f, h, kBlue);
  float ly = y + size * 0.35f;
  for (const auto& l : lines)
  {
    drawText(l.first.c_str(), x + 0.008f, ly, size, l.second, 0);
    ly += lineH;
  }
}

void tick(double now)
{
  bool up = false, down = false, left = false, right = false, ok = false, back = false, toggleMenu = false;
  {
    toggleMenu = pressed(g_menuKey, now, false);
    up = pressed(VK_UP, now, true) | pressed(VK_NUMPAD8, now, true);
    down = pressed(VK_DOWN, now, true) | pressed(VK_NUMPAD2, now, true);
    left = pressed(VK_LEFT, now, true) | pressed(VK_NUMPAD4, now, true);
    right = pressed(VK_RIGHT, now, true) | pressed(VK_NUMPAD6, now, true);
    ok = pressed(VK_RETURN, now, false) | pressed(VK_NUMPAD5, now, false);
    back = pressed(VK_BACK, now, false) | pressed(VK_NUMPAD0, now, false);
  }

  VhPad pad{};
  if (PadFn fn = padFn(); fn && fn(&pad))
  {
    const WORD b = pad.buttons, was = g_padPrev;
    auto edge = [&](WORD bit) {
      return (b & bit) && !(was & bit);
    };
    auto held = [&](WORD bit) {
      if (edge(bit))
      {
        g_padNext = now + 0.35;
        return true;
      }
      if ((b & bit) && now >= g_padNext)
      {
        g_padNext = now + 0.08;
        return true;
      }
      return false;
    };
    if ((b & XINPUT_GAMEPAD_RIGHT_SHOULDER) && edge(XINPUT_GAMEPAD_DPAD_RIGHT))
      toggleMenu = true;
    else if (g_open)
    {
      up |= held(XINPUT_GAMEPAD_DPAD_UP);
      down |= held(XINPUT_GAMEPAD_DPAD_DOWN);
      left |= edge(XINPUT_GAMEPAD_DPAD_LEFT);
      right |= edge(XINPUT_GAMEPAD_DPAD_RIGHT);
      ok |= edge(XINPUT_GAMEPAD_A);
      back |= edge(XINPUT_GAMEPAD_B);
    }
    g_padPrev = b;
  }

  if (toggleMenu && !g_stack.empty())
  {
    if (!g_open)
    {
      g_stack.clear();
      g_stack.push_back({g_root, 0, 0});
    }
    g_open = !g_open;
  }
  if (!g_open || g_stack.empty())
    return;

  blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);

  Level& lv = g_stack.back();
  Items items = current(lv);
  fixSelection(lv, items, 1);
  if (up)
    move(lv, items, -1);
  if (down)
    move(lv, items, 1);
  if (!items.empty())
  {
    Item& it = items[size_t(lv.sel)];
    if ((left || right) && it.adjust)
      it.adjust(left ? -1 : 1);
    if (ok && it.select)
    {
      const size_t depth = g_stack.size();
      it.select();
      if (g_stack.size() != depth || !g_open)
        return;
    }
  }
  if (back)
  {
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
  drawRect(kX, y, kW, kHeaderH, kNavy);
  drawRect(kX, y + kHeaderH - 0.004f, kW * 0.5f, 0.004f, kRed);
  drawRect(kX + kW * 0.5f, y + kHeaderH - 0.004f, kW * 0.5f, 0.004f, kBlue);
  drawText("VCPDFR", kX + kW * 0.5f, y + 0.009f, 0.036f, kWhite, 1);
  y += kHeaderH;

  drawRect(kX, y, kW, kSubH, kBar);
  textAt(core::fmt("%s", top.page.title.c_str()), kX + 0.008f, y, kSubH, kGrey, 0);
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
      textAt(it.label, kX + kW * 0.5f, y, kRowH, kBlue, 1);
    }
    else
    {
      drawRect(kX, y, kW, kRowH, sel ? kSel : kRow);
      const uint32_t col = sel ? kSelText : kWhite;
      textAt(it.label, kX + 0.008f, y, kRowH, col, 0);
      if (it.value)
        textAt(it.value(), kX + kW - 0.008f, y, kRowH, sel ? kSelText : kGrey, 2);
    }
    y += kRowH;
  }
  if (n > kVisible)
  {
    drawRect(kX, y, kW, 0.016f, kBar);
    drawText(top.scroll + kVisible < n ? "v" : "^", kX + kW * 0.5f, y + 0.001f, 0.014f, kGrey, 1);
    y += 0.016f;
  }

  if (n > 0 && !items[size_t(top.sel)].desc.empty())
  {
    const std::string& d = items[size_t(top.sel)].desc;
    std::vector<std::string> lines;
    std::string line, word;
    const size_t perLine = 44;
    auto flush = [&] {
      if (!line.empty())
        lines.push_back(line);
      line.clear();
    };
    for (size_t i = 0; i <= d.size(); ++i)
    {
      if (i == d.size() || d[i] == ' ')
      {
        if (line.size() + word.size() + 1 > perLine)
          flush();
        line += (line.empty() ? "" : " ") + word;
        word.clear();
      }
      else
        word += d[i];
    }
    flush();
    const float lh = 0.019f;
    const float h = lh * float(lines.size()) + 0.012f;
    y += 0.004f;
    drawRect(kX, y, kW, h, kBar);
    drawRect(kX, y, kW, 0.002f, kBlue);
    float ly = y + 0.007f;
    for (const std::string& l : lines)
    {
      drawText(l.c_str(), kX + 0.008f, ly, 0.0165f, kGrey, 0);
      ly += lh;
    }
  }
}
}
