// Im2Slothy's keyboard-and-mouse third eye, adapted from VCPDFR for LPDFR's command panel.
// Inspired by FiveM's ox_target. Targeting and drawing use ViceHook in the game process.
#include "thirdeye.h"

#include "eyerules.h"
#include "game.h"
#include "input.h"
#include "lang.h"
#include "mdt.h"
#include "repair.h"
#include "shiftscreen.h"
#include "ui.h"

#include <cmath>

namespace thirdeye
{
bool enabled = false;

namespace
{
using eyerules::State;
constexpr float kReach = 20.f; // Same reach as the on-foot command panel.
constexpr float kRowH = 0.029f, kGap = 0.003f, kHeader = 0.027f, kText = 0.016f;
constexpr int kMaxRows = 10;
constexpr double kClickGuard = 0.2;
constexpr uint32_t kBlockPointer = 8; // VH_BLOCK_MOUSE_POINTER, ViceHook 0.15.0+
constexpr uint64_t kDisableControl = 0xF863094301664992ull;
constexpr uint32_t kLookLeftRight = 0xA987235Fu, kLookUpDown = 0xD2047988u;

Source g_source = nullptr;
eyerules::Machine g_machine;
eyerules::Rest g_rest;
Ped g_target;
Actions g_rows;
int g_scroll = 0, g_hover = -1, g_wheel = 0;
float g_x = 0.5f, g_y = 0.5f, g_left = 0.f, g_top = 0.f, g_width = 0.f;
double g_changed = 0.;
bool g_requireRelease = false;

struct RayHit
{
  Vector3 pos, normal;
  Entity entity;
};
static_assert(sizeof(RayHit) == 48, "as ViceHook's VhRayHit");
using Raycast = int (*)(const Vector3*, const Vector3*, int, Entity, int, RayHit*);

Raycast raycast()
{
  static const auto fn = reinterpret_cast<Raycast>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "raycast"));
  return fn;
}

Vector3 along(const Vector3& from, const Vector3& way, float m)
{
  return game::vec(from.x + way.x * m, from.y + way.y * m, from.z + way.z * m);
}

// The way the pointer points into the world. How wide the camera sees is measured: where do points beside its line land?
Vector3 pointed(const Vector3& cam, float x, float y)
{
  const Vector3 f = game::camForward();
  const float flat = std::max(0.01f, std::hypot(f.x, f.y));
  const Vector3 r = game::vec(f.y / flat, -f.x / flat, 0.f);
  const Vector3 u = game::vec(r.y * f.z, -r.x * f.z, r.x * f.y - r.y * f.x);
  static float midX = 0.5f, midY = 0.5f, wide = 0.6f, high = 1.07f; // a step of one beside one ahead, on the screen
  float x0, y0, x1, y1, x2, y2;
  const Vector3 mid = along(cam, f, 10.f);
  if (game::screenPos(mid, &x0, &y0) && game::screenPos(along(mid, r, 1.5f), &x1, &y1) && game::screenPos(along(mid, u, 1.5f), &x2, &y2) &&
      x1 - x0 > 0.02f && y0 - y2 > 0.02f)
    midX = x0, midY = y0, wide = (x1 - x0) / 0.15f, high = (y0 - y2) / 0.15f;
  const Vector3 way = along(along(f, r, (x - midX) / wide), u, (midY - y) / high);
  const float len = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
  return game::vec(way.x / len, way.y / len, way.z / len);
}


bool withinReach(const Ped& ped)
{
  return game::exists(ped) && game::distTo(ped) < kReach;
}

Ped targetAtPointer(const Ped& self)
{
  const Vector3 cam = game::camPos();
  const Vector3 to = along(cam, pointed(cam, g_x, g_y), 35.f);
  RayHit hit{};
  if (raycast()(&cam, &to, -1, Entity(self), 7, &hit) != 1 || !game::exists(hit.entity))
    return {};
  Ped ped;
  if (game::isPed(hit.entity))
    ped = hit.entity;
  else if (game::isVehicle(hit.entity))
    ped = game::driverOf(Vehicle(hit.entity));
  return withinReach(ped) && ped != self ? ped : Ped{};
}

int visibleRows()
{
  return std::min(kMaxRows, int(g_rows.size()));
}

void refreshRows(const Ped& ped, double now)
{
  Actions rows = ped.valid() ? g_source(ped) : Actions{};
  const auto sameLabel = [](const auto& a, const auto& b) { return a.label == b.label; };
  if (ped != g_target || rows.size() != g_rows.size() ||
      !std::equal(rows.begin(), rows.end(), g_rows.begin(), sameLabel))
  {
    g_changed = now;
    g_hover = -1;
    if (ped != g_target)
      g_scroll = 0;
  }
  g_target = ped;
  g_rows = std::move(rows);
  g_scroll = std::clamp(g_scroll, 0, int(g_rows.size()) - visibleRows());
}

void placeList()
{
  g_width = 0.19f;
  for (const auto& row : g_rows)
    g_width = std::max(g_width, getTextWidth(lang::tr(row.label).c_str(), kText) + 0.035f);
  g_width = std::min(g_width, 0.45f);
  g_left = g_x + 0.018f;
  if (g_left + g_width > 0.99f)
    g_left = std::max(0.01f, g_x - 0.018f - g_width);
  // Reserve room for the longest list so changes to the target's actions stay on screen.
  g_top = std::clamp(g_y - kRowH * 0.5f, 0.01f + kHeader, 0.98f - kMaxRows * (kRowH + kGap));
}

bool pointerIsClipped()
{
  RECT clip{};
  return GetClipCursor(&clip) && clip.right - clip.left <= 4 && clip.bottom - clip.top <= 4;
}

void holdInput()
{
  blockGameInput(g_machine.keepCamera() && pointerIsClipped() ? kBlockPointer : VH_BLOCK_MOUSE);
  blockGameKey(VK_LMENU);
  blockGameKey(VK_MENU);
  blockGameKey(VK_ESCAPE);
  if (g_machine.keepCamera() && game::has(kDisableControl))
    for (uint32_t axis : {kLookLeftRight, kLookUpDown})
      vh::invoke<void>(kDisableControl, int32_t(0), axis, TRUE);
}
} // namespace

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("third_eye", 0) != 0;
}

void save()
{
  core::Ini ini;
  const auto path = core::iniPath();
  ini.load(path);
  ini.seti("third_eye", enabled);
  ini.save(path);
}

void setSource(Source source)
{
  g_source = source;
}

bool capturing()
{
  return g_machine.keepClicks();
}

void clear()
{
  g_machine = {};
  g_target = {};
  g_rows.clear();
  g_scroll = 0;
  g_hover = -1;
  g_requireRelease = true;
}

void tick(double now)
{
  if (!enabled || !g_source || !raycast() || !input::canKeepKeys())
  {
    if (capturing())
      clear();
    return;
  }

  const Ped self = game::me();
  VhMouse mouse{};
  mouse.size = sizeof(mouse);
  const bool focused = getMouseState(&mouse) != FALSE;
  const bool alt = focused && input::keyHeld(VK_LMENU);
  const bool left = focused && (mouse.buttons & 1);
  const bool right = focused && (mouse.buttons & 2);
  if (!focused || input::device() == input::Device::Pad)
  {
    clear();
    if (focused)
      g_requireRelease = alt;
    return;
  }
  if (!alt)
    g_requireRelease = false;

  eyerules::In in;
  in.now = now;
  in.alt = alt;
  in.esc = input::keyHeld(VK_ESCAPE);
  in.left = left;
  in.right = right;
  in.allowed = !g_requireRelease && duty::on() && game::exists(self) && !game::dead(self) && !game::inVehicle(self) &&
               !scene::fistfight() && !ui::isOpen() && !mdt::up() && !shiftscreen::up() && !repair::up() && !input::typing();
  const State before = g_machine.state();
  if (before == State::Idle)
    in.allowed = in.allowed && mouse.inside && !left && !right &&
                 !input::keyHeld(VK_CONTROL) && !input::keyHeld(VK_TAB);

  g_x = mouse.x;
  g_y = mouse.y;
  in.x = g_x;
  in.y = g_y;
  if (in.allowed && before == State::Looking && in.alt)
  {
    refreshRows(mouse.inside ? targetAtPointer(self) : Ped{}, now);
    if (!g_rows.empty())
    {
      placeList();
      in.hasTarget = true;
      in.rested = g_rest.step(g_x, g_y, now) && now - g_changed >= kClickGuard;
    }
  }
  else if (before == State::Menu && in.allowed && withinReach(g_target))
  {
    refreshRows(g_target, now);
    in.targetOk = !g_rows.empty();
    const int wheelDelta = mouse.wheel / WHEEL_DELTA - g_wheel;
    g_scroll = std::clamp(g_scroll - wheelDelta, 0, int(g_rows.size()) - visibleRows());
    const bool across = mouse.inside && g_x >= g_left && g_x < g_left + g_width;
    const int row = across ? eyerules::rowAt(g_y, g_top, kRowH, kGap, visibleRows()) : -1;
    g_hover = row < 0 ? -1 : row + g_scroll;
    if (wheelDelta)
      g_changed = now;
    in.row = now - g_changed >= kClickGuard ? g_hover : -1;
    in.away = !mouse.inside || g_x < g_left - 0.06f || g_x > g_left + g_width + 0.06f ||
              g_y < g_top - 0.08f || g_y > g_top + visibleRows() * (kRowH + kGap) + 0.06f;
  }
  g_wheel = mouse.wheel / WHEEL_DELTA;

  const auto out = g_machine.step(in);
  if (before != State::Idle || capturing())
    holdInput(); // Consume the closing click/key too, including the frame that returns to Idle.
  if (out.started)
  {
    refreshRows(Ped{}, now);
    g_rest.reset(now);
  }
  if (out.pinned)
  {
    g_changed = now;
    g_hover = -1;
  }
  if (out.clicked >= 0)
  {
    const auto action = g_rows[size_t(out.clicked)];
    action.run();
    // Choosing an action ends this gesture even when the user is still holding Alt.
    g_requireRelease = true;
  }
}

void draw()
{
  if (!g_machine.up() || ui::isOpen() || mdt::up() || shiftscreen::up() || repair::up())
    return;
  const bool pinned = g_machine.state() == State::Menu;
  if (!g_rows.empty() && (pinned || !g_machine.quiet()))
  {
    const std::string title = backup::canDismiss(g_target) ? lang::tr("Backup officer") : persona::name(g_target);
    drawRect(g_left, g_top - kHeader, g_width, kHeader, 0x101E35EC);
    drawText(title.c_str(), g_left + 0.009f, g_top - kHeader + 0.002f, kText, 0xFFFFFFFF, 0);
    for (int i = 0; i < visibleRows(); ++i)
    {
      const int index = i + g_scroll;
      const float y = g_top + i * (kRowH + kGap);
      drawRect(g_left, y, g_width, kRowH, index == g_hover && pinned ? 0x2852A0F8 : 0x101827E8);
      drawText(lang::tr(g_rows[size_t(index)].label).c_str(), g_left + 0.009f, y + 0.003f, kText, 0xFFFFFFFF, 0);
    }
    if (g_rows.size() > size_t(kMaxRows))
    {
      const std::string range = core::fmt("%d-%d / %d", g_scroll + 1, g_scroll + visibleRows(), int(g_rows.size()));
      drawText(range.c_str(), g_left + 0.009f, g_top + visibleRows() * (kRowH + kGap), 0.013f, 0xFFFFFFFF, 0);
    }
  }
  // A small crosshair in ViceHook's overlay works with both free and clipped cursors.
  drawRect(g_x - 0.006f, g_y - 0.001f, 0.012f, 0.002f, 0xFFFFFFFF);
  drawRect(g_x - 0.001f, g_y - 0.010f, 0.002f, 0.020f, 0xFFFFFFFF);
}
} // namespace thirdeye
