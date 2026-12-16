#include "police.h"
#include "radio.h"
#include "gameprompt.h"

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
  swprintf(name, 64, L"Local\\LPDFR.Shared.%lu", GetCurrentProcessId());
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
  pursuit::clear();
  transport::clear();
  callouts::clear();
  backup::clear();
  contacts::clearAll();
  if (duty::on())
    duty::set(false);
  duty::shutdown();
  motorpool::shutdown();
}

std::string yesNo(bool b)
{
  return b ? "ON" : "OFF";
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
              const duty::Stats s = duty::shift();
              const duty::Stats c = duty::career();
              auto row = [&](const char* label, int v) {
                items.push_back(ui::info(label, [v] {
                  return std::to_string(v);
                }));
              };
              items.push_back(ui::section("This shift"));
              items.push_back(ui::info("Time on duty", [] {
                return duty::shiftTime();
              }));
              row("Arrests", s.arrests);
              row("Citations", s.citations);
              row("Warnings", s.warnings);
              row("Calls handled", s.callouts);
              row("Pursuits", s.pursuits);
              row("People stopped", s.stops);
              items.push_back(ui::section("Career"));
              row("Shifts", c.shifts);
              row("Arrests", c.arrests);
              row("Citations", c.citations);
              row("Warnings", c.warnings);
              row("Calls handled", c.callouts);
              row("Pursuits", c.pursuits);
              row("People stopped", c.stops);
            }});
}

void openControls()
{
  ui::push({"Controls", [](ui::Items& items) {
              using input::Action;
              if (input::capturing())
              {
                items.push_back(ui::colored(ui::info("Press the new key or button now", [] {
                                              return std::string("Esc cancels");
                                            }),
                                            ui::kAmber));
                return;
              }
              items.push_back(ui::section("Keyboard  (select to change)"));
              for (int i = 0; i < int(Action::Count); ++i)
              {
                const Action a = Action(i);
                items.push_back(ui::action(input::actionName(a), "Select, then press the key you want. Esc cancels.", [a] {
                  input::beginCapture(a, false);
                }));
                items.back().value = [a] {
                  return input::keyName(input::key(a));
                };
              }
              items.push_back(ui::section("Controller  (select to change)"));
              for (int i = 0; i < int(Action::Count); ++i)
              {
                const Action a = Action(i);
                items.push_back(ui::action(input::actionName(a),
                                           "Select, then press the button you want (held together with the modifier, "
                                           "pad_modifier in lpdfr.ini).",
                                           [a] {
                                             input::beginCapture(a, true);
                                           }));
                items.back().value = [a] {
                  return input::padName(a);
                };
              }
              items.push_back(ui::section("In menus"));
              items.push_back(ui::info("Move", [] {
                return std::string("Up/Down, D-pad, left stick");
              }));
              items.push_back(ui::info("Select / back", [] {
                return std::string("Enter, A  /  Backspace, B");
              }));
              items.push_back(ui::info("Change a value", [] {
                return std::string("Left/Right, D-pad");
              }));
            }});
}

void openSettings()
{
  ui::push({"Settings", [](ui::Items& items) {
              items.push_back(ui::section("Gameplay"));
              items.push_back(ui::toggle("Automatic callouts", &duty::autoCallouts,
                                         "Dispatch sends you calls on its own while you are on duty.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::number("Time between callouts", &duty::calloutMinutes, 1, 30, 1, " min",
                                         "Roughly how long dispatch waits between calls.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::toggle("No wanted level on duty", &duty::neverWantedOnDuty,
                                         "Other police leave you alone while you are on duty.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::action("Officer", "Who you play when you go on duty.", [] {
                duty::setGender(duty::gender() + 1);
              }));
              items.back().value = [] {
                const char* k[] = {"Male", "Female", "Random"};
                return "< " + std::string(k[duty::gender()]) + " >";
              };
              items.back().adjust = [](int dir) {
                duty::setGender(duty::gender() + dir);
              };
              items.push_back(ui::toggle("Start with the game", &duty::autoStart,
                                         "OFF: LPDFR waits until you type lpdfr in the ViceHook console.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::section("Radio & sound"));
              items.push_back(ui::toggle("Dispatcher voice", &radio::voice,
                                         "Dispatch speaks over the radio (Windows text-to-speech, radio filtered).", [] {
                                           radio::resetVoice();
                                           duty::save();
                                         }));
              items.push_back(ui::toggle("Radio chatter", &radio::chatter,
                                         "Other calls in the county every few minutes while you're free.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::action("People talk", "Game voices: people say the game's own lines in their own voice. "
                                                         "Windows voices: LPDFR's lines, spoken by Windows.",
                                         [] {
                                           radio::pedVoices = (radio::pedVoices + 1) % 3;
                                           duty::save();
                                         }));
              items.back().value = [] {
                const char* k[] = {"Game voices", "Windows voices", "Off"};
                return "< " + std::string(k[radio::pedVoices % 3]) + " >";
              };
              items.back().adjust = [](int dir) {
                radio::pedVoices = (radio::pedVoices + dir + 3) % 3;
                duty::save();
              };
              items.push_back(ui::toggle("Sounds", &radio::sounds, "Radio chirps, dispatch tones and menu sounds.", [] {
                duty::save();
              }));
              items.push_back(ui::number("Radio volume", &radio::volume, 0, 100, 10, "%",
                                         "Volume of the dispatcher and all LPDFR sounds.", [] {
                                           duty::save();
                                           radio::chirp();
                                         }));
              items.push_back(ui::action("Radio check", "Hear the dispatcher.", [] {
                radio::say(core::fmt("%s, radio check, loud and clear.", radio::callsignSpoken().c_str()));
              }));
              items.push_back(ui::section("Screen"));
              items.push_back(ui::toggle("Button prompts", &duty::showPrompts,
                                         "Show what to press along the bottom of the screen.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::action("Prompts show", "Which buttons the prompts show. Automatic follows what you "
                                                         "used last.",
                                         [] {
                                           input::cyclePromptMode();
                                           duty::save();
                                         }));
              items.back().value = [] {
                return "< " + input::promptModeName() + " >";
              };
              items.back().adjust = [](int) {
                input::cyclePromptMode();
                duty::save();
              };
              items.push_back(ui::link("Controls", "See and change every key and button.", openControls));
              items.push_back(ui::section("Commands in the game's UI (experimental)"));
              items.push_back(ui::action("Show commands", "Try LPDFR's commands in the game's own hold-LT menu, or as "
                                                          "the game's own button prompts on the person. LPDFR's panel "
                                                          "stays as a fallback.",
                                         [] {
                                           gameprompt::mode = (gameprompt::mode + 1) % 3;
                                           gameprompt::clear();
                                           duty::save();
                                         }));
              items.back().value = [] {
                return std::string("< ") + gameprompt::modeName() + " >";
              };
              items.back().adjust = [](int dir) {
                gameprompt::mode = (gameprompt::mode + dir + 3) % 3;
                gameprompt::clear();
                duty::save();
              };
              items.push_back(ui::info("Status", [] {
                return gameprompt::status();
              }, "What the game did with the commands. lpdfr.log has every step."));
              items.push_back(ui::action("Try the LT menu again", "After it fell back to world prompts.", [] {
                gameprompt::retry();
                core::notify("LPDFR will try the game's LT menu again.");
              }));
              items.push_back(ui::section("World"));
              items.push_back(ui::action(core::fmt("Use this vehicle as patrol car (%d on file)", motorpool::modelCount()),
                                         "The motor pool hands out cars of this model.", [] {
                                           motorpool::useCurrentVehicle();
                                         }));
              if (motorpool::modelCount() > 0)
                items.push_back(ui::action("Forget patrol cars", "Clear the motor pool's list of car models.", [] {
                  motorpool::forgetModels();
                }));
              items.push_back(ui::action(core::fmt("Add a police station here (%d)", duty::stationCount()),
                                         "Stand where the duty sergeant should be. You can go on duty and book "
                                         "suspects there.",
                                         [] {
                                           duty::addStationHere();
                                         }));
              items.push_back(ui::action(core::fmt("Reload callouts.ini (%d calls)", callouts::definitionCount()),
                                         "Read mods\\lpdfr\\callouts.ini again after editing it.", [] {
                                           callouts::load();
                                           core::notify("%d callouts loaded.", callouts::definitionCount());
                                         }));
              items.push_back(ui::action("Blip style test", "Debug: shows every known blip style east of the station.",
                                         [] {
                                           duty::blipTest();
                                         }));
              items.push_back(ui::info("Version", [] {
                return std::string(MOD_VERSION);
              }));
            }});
}

void openRadio()
{
  ui::push({"Radio", [](ui::Items& items) {
              if (!duty::on())
              {
                items.push_back(ui::info("Go on duty to use the radio", [] {
                  return std::string();
                }));
                return;
              }
              callouts::addRows(items);
              pursuit::addRows(items);
              items.push_back(ui::section("Units"));
              if (backup::count() < 3)
                items.push_back(ui::action("Request backup", "Nearby officers join you and help with hostile suspects.",
                                           [] {
                                             backup::request();
                                           }));
              if (backup::count() > 0)
                items.push_back(ui::action(core::fmt("Release backup (%d)", backup::count()),
                                           "Send your backup officers back on patrol.", [] {
                                             backup::dismiss();
                                           }));
              if (contacts::custodyCount() > 0 && !transport::busy())
                items.push_back(ui::action("Request a transport unit",
                                           "Another unit takes everyone in custody to jail.", [] {
                                             transport::request();
                                           }));
              items.push_back(ui::link("Police computer", "People and vehicles you ran this shift.", [] {
                records::open();
              }));
            }});
}

void buildRoot(ui::Items& items)
{
  if (!duty::on())
  {
    items.push_back(ui::section("Off duty"));
    items.push_back(ui::info(
        "Jurisdiction",
        [] {
          return duty::shortName(duty::jurisdiction());
        },
        "The department whose station is closest: " + duty::jurisdiction() + "."));
    items.push_back(ui::info("Unit", [] {
      return radio::callsign();
    }, "Your callsign on the radio."));
    items.push_back(ui::colored(ui::action("Go on duty here",
                                           "Change into a " + duty::shortName(duty::jurisdiction()) +
                                               " uniform and start your shift right where you stand.",
                                           [] {
                                             duty::clockInHere();
                                           }),
                                ui::kGreen));
    if (duty::atStation())
      items.push_back(ui::action("Choose a uniform and go on duty", "Pick any uniform in the locker room.", [] {
        duty::clockIn();
      }));
    items.push_back(ui::link("Shift report", "Your career statistics.", openReport));
    items.push_back(ui::link("Controls", "Keys and buttons.", openControls));
    items.push_back(ui::link("Settings", "Callouts, prompts and keys.", openSettings));
    return;
  }

  callouts::addRows(items);
  pursuit::addRows(items);

  items.push_back(ui::section("Patrol"));
  const Ped target = contacts::interactionTarget();
  if (target.valid())
    items.push_back(ui::link(core::fmt("Interact: %s", persona::name(target).c_str()),
                             game::inVehicle(target) ? "The driver in front of you." : "The person you are aiming at or facing.",
                             [target] {
                               contacts::openFor(target);
                             }));
  else
    items.push_back(ui::info(
        "Interact",
        [] {
          return std::string("nobody near");
        },
        "Face a person, aim at them, or drive behind a car to interact."));
  const Ped driver = contacts::stoppedDriverNear(60.f);
  if (driver.valid() && driver != target)
    items.push_back(ui::link(core::fmt("Traffic stop: %s", persona::name(driver).c_str()),
                             "The driver you pulled over.", [driver] {
                               contacts::openFor(driver);
                             }));
  if (contacts::custodyCount() > 0)
    items.push_back(ui::link(core::fmt("In custody (%d)", contacts::custodyCount()), "Suspects you have arrested.",
                             openCustodyList));
  if (contacts::custodyCount() > 0 && duty::canBook())
    items.push_back(ui::colored(ui::action(core::fmt("Book all suspects (%d)", contacts::custodyCount()),
                                           "Hand everyone in custody over at the station.", [] {
                                             contacts::bookAll();
                                           }),
                                ui::kGreen));
  items.push_back(ui::link("Radio", "Backup, pursuit units, transport.", openRadio));
  items.push_back(ui::link("Police computer", "People and vehicles you ran this shift.", [] {
    records::open();
  }));

  items.push_back(ui::section("Shift"));
  items.push_back(ui::link("Shift report", "Arrests, citations, calls and pursuits.", openReport));
  items.push_back(ui::link("Controls", "Keys and buttons.", openControls));
  items.push_back(ui::link("Settings", "Callouts, prompts and keys.", openSettings));
  items.push_back(ui::action("Go off duty", "End your shift and change back into your own clothes.", [] {
    duty::clockOut();
  }));
}

void openInteraction(const Ped& p)
{
  ui::open({"Main", buildRoot});
  contacts::openFor(p);
}

// Hotkeys: interact, traffic stop and radio work with the menu open or closed.
void handleKeys()
{
  if (!duty::on())
  {
    if (input::pressed(input::Action::Interact) || input::pressed(input::Action::Traffic) ||
        input::pressed(input::Action::Radio))
      core::notify("Go on duty first: open the menu (%s) and choose Go on duty here.",
                   input::prompt(input::Action::Menu).c_str());
    return;
  }
  const Ped self = game::me();
  if (input::pressed(input::Action::Interact))
  {
    const Ped target = contacts::interactionTarget();
    const Ped driver = contacts::stoppedDriverNear(25.f);
    if (target.valid())
      openInteraction(target);
    else if (driver.valid())
      openInteraction(driver);
    else
      core::notify("Nobody to talk to: face a person, aim at them, or drive behind a car.");
  }
  if (input::pressed(input::Action::Traffic))
  {
    const Ped target = contacts::interactionTarget();
    const Ped driver = contacts::stoppedDriverNear(game::inVehicle(self) ? 60.f : 25.f);
    if (target.valid() && game::inVehicle(target) && !contacts::known(target) && !pursuit::involves(target))
      contacts::stop(target);
    else if (target.valid() && contacts::isStopped(target))
      openInteraction(target);
    else if (driver.valid())
      openInteraction(driver);
    else
      core::notify(game::inVehicle(self) ? "No car in front of you to pull over." : "No traffic stop near you.");
  }
  if (input::pressed(input::Action::Radio))
  {
    if (callouts::pending())
      callouts::accept();
    else
    {
      ui::open({"Main", buildRoot});
      openRadio();
    }
  }
}

// Hold LT (or the right mouse button) on someone close: commands for them. In the game's own prompt above
// their head (one command at a time: d-pad up / down changes it, the prompt's button or A does it), or in
// LPDFR's panel on the right when the game's prompts are off.
void handleContext()
{
  static Ped s_for;
  static int s_selected = 0;
  const Ped self = game::me();

  Ped facing;
  if (duty::on() && !ui::isOpen() && !game::inVehicle(self))
  {
    const Ped t = contacts::interactionTarget();
    if (t.valid() && game::distTo(t) < 12.f)
      facing = t;
  }
  if (facing != s_for)
  {
    s_for = facing;
    s_selected = 0;
  }
  const std::vector<contacts::ContextAction> acts =
      facing.valid() ? contacts::contextActions(facing) : std::vector<contacts::ContextAction>{};
  // The commands, then "More..." for the full menu.
  std::vector<std::string> labels;
  for (const auto& a : acts)
    labels.push_back(a.label);
  if (facing.valid())
    labels.push_back("More...");
  s_selected = labels.empty() ? 0 : std::max(0, std::min(int(labels.size()) - 1, s_selected));

  auto run = [&](int i) {
    if (i >= 0 && size_t(i) < acts.size())
    {
      radio::sfx(radio::Sfx::Select);
      acts[size_t(i)].run();
    }
    else if (facing.valid())
    {
      radio::sfx(radio::Sfx::Open);
      openInteraction(facing);
    }
  };
  const Ped who = facing;
  gameprompt::tick(facing, input::contextHeld(), labels, s_selected, [acts, who](int i) {
    if (i >= 0 && size_t(i) < acts.size())
    {
      radio::sfx(radio::Sfx::Select);
      acts[size_t(i)].run();
    }
    else if (game::exists(who))
    {
      radio::sfx(radio::Sfx::Open);
      openInteraction(who);
    }
  });
  const bool scrolling = gameprompt::scrolling();
  // The game's LT menu (if it ever takes the commands) needs its own buttons; otherwise LPDFR keeps the
  // d-pad, A and B from the game while LT is held (no phone).
  input::setBlockWhileHeld(!gameprompt::showing() || scrolling);

  const bool held = facing.valid() && input::contextHeld();
  input::setContextMode(held);
  if (!held)
    return;

  if (scrolling)
  {
    const int n = int(labels.size());
    if (input::contextPressed(0) || input::contextPressed(1))
    {
      s_selected = (s_selected + n - 1) % n;
      radio::sfx(radio::Sfx::Move);
    }
    if (input::contextPressed(4))
    {
      s_selected = (s_selected + 1) % n;
      radio::sfx(radio::Sfx::Move);
    }
    if (input::contextPressed(2))
      run(s_selected);
    else if (input::contextPressed(3))
      run(int(acts.size())); // More...
    const bool pad = input::device() == input::Device::Pad;
    ui::hintRaw(pad ? "D-pad up/down" : "Up/Down", "Change command");
    ui::hintRaw(pad ? "A" : "3", "Do it");
    ui::hintRaw(pad ? "D-pad right" : "Right", "More");
    return;
  }

  // LPDFR's own panel.
  std::vector<std::pair<std::string, std::string>> rows;
  for (size_t i = 0; i < acts.size() && i < 3; ++i)
    rows.push_back({input::contextPrompt(int(i)), acts[i].label});
  rows.push_back({input::contextPrompt(3), "More..."});
  ui::commandPanel(persona::name(facing), contacts::status(facing), rows);
  for (size_t i = 0; i < acts.size() && i < 3; ++i)
    if (input::contextPressed(int(i)))
    {
      run(int(i));
      return;
    }
  if (input::contextPressed(3))
    run(int(acts.size()));
}

void addHints()
{
  if (!duty::showPrompts || ui::isOpen())
    return;
  if (!duty::on())
    return;
  const Ped self = game::me();
  if (callouts::pending())
    ui::hint(input::Action::Radio, "Respond to the call");
  if (pursuit::active() && pursuit::unitCount() < 4)
    ui::hint(input::Action::Radio, "Pursuit units");
  const Ped target = contacts::interactionTarget();
  if (game::inVehicle(self))
  {
    if (target.valid() && game::inVehicle(target) && !contacts::known(target) && !pursuit::involves(target))
      ui::hint(input::Action::Traffic, "Pull over " + persona::name(target));
  }
  else if (target.valid() && !pursuit::involves(target))
  {
    if (input::contextHeld())
      return; // the command panel is showing
    ui::hintRaw(input::device() == input::Device::Pad ? "Hold LT" : "Hold right mouse", "Commands: " + persona::name(target));
  }
  const Ped driver = contacts::stoppedDriverNear(25.f);
  if (driver.valid() && driver != target)
    ui::hint(input::Action::Traffic, "Traffic stop");
  if (contacts::custodyCount() > 0 && duty::canBook())
    ui::hint(input::Action::Menu, "Book suspects");
  else
    ui::hint(input::Action::Menu, "Police menu");
}

void drawHud()
{
  if (!duty::on())
    return;
  std::vector<std::pair<std::string, uint32_t>> lines;
  lines.push_back({core::fmt("%s  %s  ON DUTY  %s", duty::shortName(duty::department()).c_str(),
                             radio::callsign().c_str(), duty::shiftTime().c_str()),
                   ui::kBlue});
  uint32_t color = ui::kWhite;
  const std::string chase = pursuit::hudLine(&color);
  if (!chase.empty())
    lines.push_back({chase, color});
  color = ui::kWhite;
  const std::string call = callouts::hudLine(&color);
  if (!call.empty())
    lines.push_back({call, color});
  const std::string trans = transport::hudLine();
  if (!trans.empty())
    lines.push_back({trans, ui::kGrey});
  const int held = contacts::custodyCount(), units = backup::count();
  if (held || units)
    lines.push_back({core::fmt("Custody: %d   Backup: %d", held, units), ui::kGrey});
  if (held && !transport::busy())
    lines.push_back(duty::canBook()
                        ? std::make_pair(core::fmt("At the station: book suspects in the menu (%s)",
                                                   input::prompt(input::Action::Menu).c_str()),
                                         ui::kGreen)
                        : std::make_pair(core::fmt("Take suspects to %s (%s) or call transport",
                                                   duty::stationName().c_str(), duty::stationDistance().c_str()),
                                         ui::kAmber));
  ui::panel(-1.f, 0.012f, 0.22f, lines, 0.018f);
}

// Started with the game (auto_start=1, the default), or by typing lpdfr in the ViceHook console (` key).
// ViceHook writes every console line to ViceConsole.log, which is read here.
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
  gameprompt::clear();
  radio::clearLater();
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
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_active = ini.geti("auto_start", 1) != 0;
  }

  bool running = false;
  for (;;)
  {
    if (!owner())
    {
      if (running)
      {
        core::log("another LPDFR copy took over: this copy stops");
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
        if (cmd == "lpdfr" || cmd == "lpdfr on" || cmd == "lpdfr start")
        {
          if (!g_active)
            core::log("console: started");
          g_active = true;
        }
        else if (cmd == "lpdfr off" || cmd == "lpdfr stop")
        {
          if (g_active)
          {
            core::log("console: stopped");
            if (running)
              stopWorld();
            running = false;
            showNotification("LPDFR stopped. Type lpdfr in the console to start it again.");
          }
          g_active = false;
        }
        else if (cmd == "lpdfr reload" && running)
        {
          duty::load();
          callouts::load();
          core::notify("LPDFR settings and %d callouts reloaded.", callouts::definitionCount());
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
        core::log("v%s idle: type lpdfr in the ViceHook console (` key) to start", MOD_VERSION);
      }
      WAIT(0);
      continue;
    }
    if (!running)
    {
      // Wait for the player to be in the world (story mode loaded).
      if (!game::exists(game::me()))
      {
        WAIT(250);
        continue;
      }
      running = true;
      game::removeLeftoverBlips();
      duty::load();
      motorpool::load();
      callouts::load();
      ui::open({"Main", buildRoot});
      ui::close();
      core::log("v%s ready (game %u, ViceHook %06X): %s opens the menu", MOD_VERSION, getGameVersion(),
                getHookVersion(), input::keyName(input::key(input::Action::Menu)).c_str());
      core::notify("%s %s ready. %s (keyboard) or %s (controller) opens the police menu.", MOD_NAME, MOD_VERSION,
                   input::keyName(input::key(input::Action::Menu)).c_str(),
                   input::padName(input::Action::Menu).c_str());
    }

    const double now = core::now();
    input::tick(now, ui::isOpen());
    if (input::captureFinished())
    {
      duty::save();
      core::notify("Binding saved.");
    }
    if (game::exists(game::me()))
    {
      uniform::tick(now);
      duty::tick(now);
      motorpool::tick(now);
      contacts::tick(now);
      callouts::tick(now);
      pursuit::tick(now);
      transport::tick(now);
      backup::tick(now);
      radio::chatterTick(now, duty::on(), callouts::active() || pursuit::active() || callouts::pending());
      handleContext();
      handleKeys();
      addHints();
    }
    radio::tick(now);
    ui::tick(now);
    drawHud();
    ui::drawToast(now);
    ui::drawHints();
    WAIT(0);
  }
}
}

// Loader steps go straight to lpdfr.log (no ViceHook calls under the loader lock), so a crash
// during a reload shows how far this plugin got.
void loaderNote(HMODULE module, const char* what)
{
  wchar_t path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
  if (!n || n >= MAX_PATH)
    return;
  std::wstring file(path, n);
  file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"lpdfr";
  CreateDirectoryW(file.c_str(), nullptr);
  file += L"\\lpdfr.log";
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

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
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
    keyboardHandlerRegister(input::onKeyboard);
    loaderNote(module, "loaded");
    break;
  case DLL_PROCESS_DETACH:
    loaderNote(module, "unloading");
    radio::shutdown(reserved != nullptr);
    if (g_shared)
    {
      InterlockedCompareExchange64(&g_shared->owner, 0, g_token);
      UnmapViewOfFile(g_shared);
      g_shared = nullptr;
    }
    if (g_mapping)
      CloseHandle(g_mapping);
    keyboardHandlerUnregister(input::onKeyboard);
    scriptUnregister(module);
    loaderNote(module, "unloaded");
    break;
  }
  return TRUE;
}
