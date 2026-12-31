// The screen is the game's own while it's paused (curtain.h).
//
// With the pause menu up the game runs no scripts, so nobody can tell ViceHook to draw nothing: what was drawn last, the
// status, the menu, the radar, stays over the pause menu. Only a thread of our own still runs then. It asks ViceHook whether
// the game is paused, and moves the window everything is drawn in (LPDFR's, its plugins' and other mods') off the screen
// until the game goes on. Moved, not hidden: ViceHook keeps count of whether it's showing, and puts it in its place again by
// itself with the next picture. The same while another program is in front.
//
// lpdfr.ini hide_when_paused = 0 leaves it alone.
#include "curtain.h"

#include "core.h"
#include "curtainrules.h"

#include <windows.h>

#include <atomic>
#include <string>

namespace curtain
{
namespace
{
constexpr uint32_t kPaused = 32; // VH_STATE_PAUSED
constexpr int kOff = -32000;     // where no screen is
constexpr ULONGLONG kAnswers = 300; // ms the window's own thread takes to move it, at most

std::atomic<bool> g_quit{false}, g_wanted{true}, g_aside{false};
std::atomic<ULONGLONG> g_beat{0}; // the last frame of the script
HANDLE g_thread = nullptr;

HWND window()
{
  for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"ViceHookOverlay", nullptr)) != nullptr;)
  {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId())
      return w;
  }
  return nullptr;
}

void move(HWND w, int x, int y)
{
  SetWindowPos(w, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
}

// One copy of LPDFR at a time does this: the newest. (An older one that was never told to stop would see its script
// standing still, and take that for a pause.)
constexpr const wchar_t* kWho = L"LPDFR_CURTAIN";
std::wstring g_me;

bool newest()
{
  wchar_t who[64] = {};
  return GetEnvironmentVariableW(kWho, who, 64) == 0 || g_me == who;
}

void worker()
{
  g_me = std::to_wstring(GetCurrentThreadId()) + L"-" + std::to_wstring(GetTickCount64());
  SetEnvironmentVariableW(kWho, g_me.c_str());
  // In the screen's own pixels, as the window's thread counts.
  if (const auto set = reinterpret_cast<HANDLE(WINAPI*)(HANDLE)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext")))
    set(reinterpret_cast<HANDLE>(LONG_PTR(-4)));
  const auto state = reinterpret_cast<uint32_t (*)(uint32_t*)>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "gameState")); // (0.32.0 and newer)
  curtainrules::State s;
  bool aside = false;
  HWND put = nullptr; // moved away by us, from here:
  POINT home{};
  ULONGLONG asked = 0;
  int told = 0;
  for (; !g_quit && newest(); Sleep(aside ? 60 : 30))
  {
    const ULONGLONG now = GetTickCount64();
    curtainrules::Now n;
    uint32_t known = 0;
    const uint32_t bits = state ? state(&known) : 0;
    n.told = (known & kPaused) != 0;
    n.paused = (bits & kPaused) != 0;
    n.since = double(now - std::min(now, g_beat.load())) / 1000.0;
    const HWND front = GetForegroundWindow();
    DWORD pid = 0;
    if (front)
      GetWindowThreadProcessId(front, &pid);
    n.nobody = front == nullptr;
    n.focused = front != nullptr && pid == GetCurrentProcessId();
    const bool was = aside;
    aside = curtainrules::step(&s, n, double(now) / 1000.0) && g_wanted;
    g_aside = aside;
    if (aside != was && ++told <= 12)
      core::log("screen: %s", !aside ? "drawn on again" : n.told && n.paused ? "the game is paused: nothing is shown over it"
                                                       : !n.focused          ? "another program is in front: nothing is shown over the game"
                                                                             : "the game stands still: nothing is shown over it");
    if (aside)
    {
      const HWND w = window();
      RECT r{};
      if (!w || !IsWindowVisible(w) || !GetWindowRect(w, &r) || r.left <= kOff / 2 || (put == w && now - asked < kAnswers))
        continue;
      put = w;
      home = {r.left, r.top};
      asked = now;
      move(w, kOff, kOff);
    }
    else if (put && now - asked >= kAnswers) // (it has been moved by now, if it was to be)
    {
      RECT r{};
      if (IsWindow(put) && GetWindowRect(put, &r) && r.left <= kOff / 2)
        move(put, home.x, home.y);
      put = nullptr;
    }
  }
  if (put && IsWindow(put))
  {
    // It may still be on its way out: it's told to come back after that.
    RECT r{};
    if (GetWindowRect(put, &r) && (r.left <= kOff / 2 || GetTickCount64() - asked < kAnswers))
      move(put, home.x, home.y);
  }
}
} // namespace

void reload()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_wanted = ini.geti("hide_when_paused", 1) != 0;
}

bool aside()
{
  return g_aside;
}

void tick()
{
  static bool started = false;
  g_beat = GetTickCount64();
  if (started || g_quit)
    return;
  started = true;
  reload();
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&curtain::tick), &self))
    return;
  // Holds a reference to this module and lets go as its very last step, so a reload never unmaps running code.
  g_thread = CreateThread(
      nullptr, 0,
      [](LPVOID m) -> DWORD {
        worker();
        FreeLibraryAndExitThread(static_cast<HMODULE>(m), 0);
        return 0;
      },
      self, 0, nullptr);
  if (!g_thread)
    FreeLibrary(self);
}

void shutdown()
{
  g_quit = true;
  if (g_thread)
    CloseHandle(g_thread);
  g_thread = nullptr;
}
} // namespace curtain
