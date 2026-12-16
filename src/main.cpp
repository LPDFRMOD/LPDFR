#include "police.h"

HMODULE g_module = nullptr;

namespace
{
// The game can load a plugin twice (straight from mods and as ViceHook's reloadable copy).
// All copies share this block: the newest copy that started owns the game, the others idle.
struct Shared
{
  volatile LONGLONG owner;
  volatile LONG blips[64];
  volatile uint64_t uniform[8];
};
Shared* g_shared = nullptr;
HANDLE g_mapping = nullptr;
LONGLONG g_token = 0;

bool attach()
{
  wchar_t name[64];
  swprintf(name, 64, L"Local\\VCPDFR.Shared.%lu", GetCurrentProcessId());
  g_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
  if (!g_mapping)
    return false;
  g_shared = static_cast<Shared*>(MapViewOfFile(g_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
  return g_shared != nullptr;
}

bool owner()
{
  return g_shared && g_shared->owner == g_token;
}

void shutdownWorld()
{
  callouts::clear();
  backup::clear();
  contacts::clearAll();
  if (duty::on())
    duty::set(false);
  duty::shutdown();
  motorpool::shutdown();
}

void openCustodyList()
{
  ui::push({"In custody", [](ui::Items& items) {
              const std::vector<Ped> list = contacts::custody();
              if (list.empty())
                items.push_back(ui::info("Nobody is in custody", [] {
                  return std::string();
                }));
              for (const Ped& p : list)
                items.push_back(ui::link(persona::name(p), "Open this suspect's actions.", [p] {
                  contacts::openFor(p);
                }));
            }});
}

void openReport()
{
  ui::push({"Shift report", [](ui::Items& items) {
              const duty::Stats& s = duty::shift();
              const duty::Stats& c = duty::career();
              items.push_back(ui::section("This shift"));
              items.push_back(ui::info("Time on duty", [] {
                return duty::shiftTime();
              }));
              items.push_back(ui::info("Arrests", [s] {
                return std::to_string(s.arrests);
              }));
              items.push_back(ui::info("Citations", [s] {
                return std::to_string(s.citations);
              }));
              items.push_back(ui::info("Calls handled", [s] {
                return std::to_string(s.callouts);
              }));
              items.push_back(ui::info("People stopped", [s] {
                return std::to_string(s.stops);
              }));
              items.push_back(ui::section("Career"));
              items.push_back(ui::info("Shifts", [c] {
                return std::to_string(c.shifts);
              }));
              items.push_back(ui::info("Arrests", [c] {
                return std::to_string(c.arrests);
              }));
              items.push_back(ui::info("Citations", [c] {
                return std::to_string(c.citations);
              }));
              items.push_back(ui::info("Calls handled", [c] {
                return std::to_string(c.callouts);
              }));
            }});
}

void openSettings()
{
  ui::push({"Settings", [](ui::Items& items) {
              items.push_back(ui::toggle("Automatic callouts", &duty::autoCallouts,
                                         "Dispatch sends you calls on its own while you are on duty.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::number("Time between callouts", &duty::calloutMinutes, 1, 30, 1, " min",
                                         "Roughly how long dispatch waits between calls.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::info(
                  "Menu key",
                  [] {
                    return ui::keyName(ui::menuKey());
                  },
                  "Change menu_key in mods\\vcpdfr\\vcpdfr.ini (a Windows virtual-key code)."));
              items.push_back(ui::action(core::fmt("Use this vehicle as patrol car (%d on file)", motorpool::modelCount()),
                                         "The motor pool hands out cars of this model.", [] {
                                           motorpool::useCurrentVehicle();
                                         }));
              if (motorpool::modelCount() > 0)
                items.push_back(ui::action("Forget patrol cars", "Clear the motor pool's list of car models.", [] {
                  motorpool::forgetModels();
                }));
              items.push_back(ui::action("Blip style test", "Temporary: shows every known blip style east of the station.",
                                         [] {
                                           duty::blipTest();
                                         }));
              items.push_back(ui::info("Version", [] {
                return std::string(VCPDFR_VERSION);
              }));
            }});
}

void buildRoot(ui::Items& items)
{
  if (!duty::on())
  {
    if (duty::atStation())
      items.push_back(ui::action("Go on duty", "Pick your uniform and clock in.", [] {
        duty::clockIn();
      }));
    else
      items.push_back(ui::info(
          "Nearest station",
          [] {
            return duty::stationDistance();
          },
          "Go to the locker room of " + duty::stationName() +
              " (marked on the map) and press E to go on duty."));
    items.push_back(ui::link("Shift report", "Your career statistics.", openReport));
    items.push_back(ui::link("Settings", "Callouts and keys.", openSettings));
    return;
  }

  callouts::addRows(items);

  items.push_back(ui::section("Patrol"));
  const Ped target = contacts::interactionTarget();
  if (target.valid())
    items.push_back(ui::link(
        core::fmt("Interact: %s", persona::name(target).c_str()),
        game::inVehicle(target) ? "The driver in front of you." : "The person you are aiming at or facing.",
        [target] {
          contacts::openFor(target);
        }));
  else
    items.push_back(ui::info("Interact", [] {
      return std::string("nobody near");
    }, "Face a person, aim at them, or drive behind a car to interact."));
  if (contacts::custodyCount() > 0)
    items.push_back(ui::link(core::fmt("In custody (%d)", contacts::custodyCount()),
                             "Suspects you have arrested.", openCustodyList));
  if (contacts::custodyCount() > 0 && duty::canBook())
    items.push_back(ui::action(core::fmt("Book all suspects (%d)", contacts::custodyCount()),
                               "Hand everyone in custody over at the station.", [] {
                                 contacts::bookAll();
                               }));
  if (backup::count() < 3)
    items.push_back(ui::action("Request backup", "Nearby officers join you and help with hostile suspects.", [] {
      backup::request();
    }));
  if (backup::count() > 0)
    items.push_back(ui::action(core::fmt("Release backup (%d)", backup::count()),
                               "Send your backup officers back on patrol.", [] {
                                 backup::dismiss();
                               }));

  items.push_back(ui::section("Shift"));
  items.push_back(ui::link("Shift report", "Arrests, citations and calls.", openReport));
  items.push_back(ui::link("Settings", "Callouts and keys.", openSettings));
  items.push_back(ui::action("Go off duty", "End your shift and change back into your own clothes.", [] {
    duty::clockOut();
  }));
}

void drawHud()
{
  if (!duty::on())
    return;
  std::vector<std::pair<std::string, uint32_t>> lines;
  lines.push_back({core::fmt("VCPDFR  ON DUTY  %s", duty::shiftTime().c_str()), ui::kBlue});
  uint32_t color = ui::kWhite;
  const std::string call = callouts::hudLine(&color);
  if (!call.empty())
    lines.push_back({call, color});
  const int held = contacts::custodyCount(), units = backup::count();
  if (held || units)
    lines.push_back({core::fmt("Custody: %d   Backup: %d", held, units), ui::kGrey});
  if (held)
    lines.push_back(duty::canBook()
                        ? std::make_pair(std::string("At the station: book suspects in the menu (F5)"), ui::kGreen)
                        : std::make_pair(core::fmt("Take suspects to %s (%s)", duty::stationName().c_str(),
                                                   duty::stationDistance().c_str()),
                                         ui::kAmber));
  ui::panel(-1.f, 0.012f, 0.22f, lines, 0.018f);
}

// VCPDFR starts idle: nothing in the world changes until you type "vcpdfr" in the ViceHook console
// (` key). ViceHook writes every console line to ViceConsole.log, which is read here.
bool g_active = false;
long long g_consoleRead = -1;
double g_nextConsole = 0;

std::wstring consoleLog()
{
  return core::dataDir() + L"..\\ViceConsole.log";
}

// Returns the console commands typed since the last call.
std::vector<std::string> consoleCommands()
{
  std::vector<std::string> out;
  HANDLE h = CreateFileW(consoleLog().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return out;
  LARGE_INTEGER size{};
  GetFileSizeEx(h, &size);
  if (g_consoleRead < 0 || size.QuadPart < g_consoleRead)
    g_consoleRead = size.QuadPart; // start at the end: only lines typed from now on count
  if (size.QuadPart > g_consoleRead)
  {
    std::string text(size_t(size.QuadPart - g_consoleRead), '\0');
    LARGE_INTEGER at{};
    at.QuadPart = g_consoleRead;
    SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
    DWORD got = 0;
    ReadFile(h, &text[0], DWORD(text.size()), &got, nullptr);
    text.resize(got);
    const size_t lastNl = text.find_last_of(char(10));
    if (lastNl != std::string::npos)
    {
      g_consoleRead += (long long)(lastNl + 1);
      size_t start = 0;
      while (start <= lastNl)
      {
        const size_t end = text.find(char(10), start);
        std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t prompt = line.find("] > ");
        if (prompt == std::string::npos)
          continue;
        std::string cmd = line.substr(prompt + 4);
        while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == ' '))
          cmd.pop_back();
        for (char& c : cmd)
          c = char(tolower(static_cast<unsigned char>(c)));
        out.push_back(cmd);
      }
    }
  }
  CloseHandle(h);
  return out;
}

void stopWorld()
{
  shutdownWorld();
  uniform::takeOff();
  ui::close();
}

void scriptMain()
{
  if (!g_shared && !attach())
  {
    core::log("could not create the shared block: this copy does nothing");
    for (;;)
      WAIT(1000);
  }
  InterlockedExchange64(&g_shared->owner, g_token);
  game::blipRegistry(g_shared->blips, 64);

  bool running = false;
  for (;;)
  {
    if (!owner())
    {
      if (running)
      {
        core::log("another VCPDFR copy took over: this copy stops");
        shutdownWorld();
        ui::close();
        running = false;
      }
      g_consoleRead = -1;
      if (g_shared->owner == 0)
        InterlockedCompareExchange64(&g_shared->owner, g_token, 0);
      WAIT(250);
      continue;
    }
    const double t = core::now();
    if (t >= g_nextConsole)
    {
      g_nextConsole = t + 0.5;
      for (const std::string& cmd : consoleCommands())
      {
        if (cmd == "vcpdfr" || cmd == "vcpdfr on" || cmd == "vcpdfr start")
        {
          if (!g_active)
            core::log("console: started");
          g_active = true;
        }
        else if (cmd == "vcpdfr off" || cmd == "vcpdfr stop")
        {
          if (g_active)
          {
            core::log("console: stopped");
            if (running)
              stopWorld();
            running = false;
            showNotification("VCPDFR stopped. Type vcpdfr in the console to start it again.");
          }
          g_active = false;
        }
      }
    }
    if (!g_active)
    {
      static bool told = false;
      if (!told)
      {
        told = true;
        game::removeLeftoverBlips();
        core::log("v%s idle: type vcpdfr in the ViceHook console (` key) to start", VCPDFR_VERSION);
      }
      WAIT(0);
      continue;
    }
    if (!running)
    {
      running = true;
      game::removeLeftoverBlips();
      duty::load();
      motorpool::load();
      ui::open({"Main", buildRoot});
      ui::close();
      core::log("v%s ready (game %u, ViceHook %06X): %s opens the menu", VCPDFR_VERSION, getGameVersion(),
                getHookVersion(), ui::keyName(ui::menuKey()).c_str());
      core::notify("VCPDFR %s ready: %s opens the police menu", VCPDFR_VERSION,
                   ui::keyName(ui::menuKey()).c_str());
    }

    const double now = core::now();
    if (game::exists(game::me()))
    {
      uniform::tick(now);
      duty::tick(now);
      motorpool::tick(now);
      contacts::tick(now);
      callouts::tick(now);
      backup::tick(now);
    }
    ui::tick(now);
    drawHud();
    WAIT(0);
  }
}
}

// Loader steps go straight to vcpdfr.log (no ViceHook calls under the loader lock), so a crash
// during a reload shows how far this plugin got.
void loaderNote(HMODULE module, const char* what)
{
  wchar_t path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
  if (!n || n >= MAX_PATH)
    return;
  std::wstring file(path, n);
  file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"vcpdfr\\vcpdfr.log";
  HANDLE h = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[160];
  const int len = snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03d] loader: %s (module %p)\r\n", t.wHour,
                           t.wMinute, t.wSecond, t.wMilliseconds, what, static_cast<void*>(module));
  DWORD written = 0;
  if (len > 0)
    WriteFile(h, line, DWORD(len), &written, nullptr);
  CloseHandle(h);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
  switch (reason)
  {
  case DLL_PROCESS_ATTACH:
    loaderNote(module, "loading");
    g_module = module;
    g_token = LONGLONG(reinterpret_cast<uintptr_t>(module));
    DisableThreadLibraryCalls(module);
    if (attach())
    {
      game::blipRegistry(g_shared->blips, 64);
      uniform::bind(g_shared->uniform);
    }
    scriptRegister(module, scriptMain);
    keyboardHandlerRegister(ui::onKeyboard);
    loaderNote(module, "loaded");
    break;
  case DLL_PROCESS_DETACH:
    loaderNote(module, "unloading");
    if (g_shared)
    {
      InterlockedCompareExchange64(&g_shared->owner, 0, g_token);
      UnmapViewOfFile(g_shared);
      g_shared = nullptr;
    }
    if (g_mapping)
      CloseHandle(g_mapping);
    keyboardHandlerUnregister(ui::onKeyboard);
    scriptUnregister(module);
    loaderNote(module, "unloaded");
    break;
  }
  return TRUE;
}
