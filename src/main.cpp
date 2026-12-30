#include "affairs.h"
#include "airlight.h"
#include "codefour.h"
#include "drivetest.h"
#include "escort.h"
#include "onfoot.h"
#include "arrestscene.h"
#include "mdt.h"
#include "mimic.h"
#include "meeting.h"
#include "panelrules.h"
#include "police.h"
#include "hud.h"
#include "radio.h"
#include "repair.h"
#include "shiftscreen.h"
#include "thirdeye.h"
#include "sobriety.h"
#include "booking.h"
#include "fleet.h"
#include "clearway.h"
#include "lang.h"
#include "offroad.h"
#include "api.h"
#include "outside.h"
#include "witness.h"
#include "wraith.h"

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

// Nothing in here waits: it also runs in the handler before a reload, where a script can't.
void shutdownWorld()
{
  thirdeye::clear();
  shiftscreen::clear(); // first: you're yourself again, where you stood
  repair::clear();
  mdt::clear();
  ambient::clear();
  dispatch::clear();
  criminals::clear();
  town::clear();
  street::clear();
  drivetest::clear();
  tactics::clear();
  k9::clear();
  k9partner::clear();
  partner::clear();
  pursuit::clear();
  transport::clear();
  escort::clear();
  onfoot::clear();
  sobriety::clear();
  codefour::clear();
  arrestscene::clear();
  coroner::clear();
  fire::clear();
  tow::clear();
  shouldermic::clear();
  witness::clear();
  holster::clear();
  weaponparts::clear();
  radar::clear();
  elights::clear();
  scene::clear();
  callouts::clear();
  backup::clear();
  contacts::clearAll();
  if (duty::on())
    duty::set(false);
  duty::shutdown();
  motorpool::shutdown();
  fleet::clearPreview();
  lightbar::clear();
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
              row("Convictions (this game)", court::convictions());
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
              // The page keeps its rows while it waits for a key, so you stay on the row you're changing.
              items.push_back(ui::section(input::capturing() ? "Press the new one now  (Esc cancels)"
                                                             : "Keyboard  (select to change)"));
              for (int i = 0; i < int(Action::Count); ++i)
              {
                const Action a = Action(i);
                items.push_back(ui::action(input::actionName(a), "Select, then press the key you want. Esc cancels.", [a] {
                  input::beginCapture(a, false);
                }));
                items.back().value = [a] {
                  return input::capturing(a, false) ? std::string("press a key...") : input::keyName(input::key(a));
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
                  return input::capturing(a, true) ? std::string("press a button...") : input::padName(a);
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

// Where LPDFR's time goes each frame: every 30 s the average and worst frame, and the parts that cost the most,
// go to lpdfr.log ("perf: ..."). Measured around each part of the script's loop, without the time spent waiting for the
// game (WAIT, game::waitFrame).
namespace Perf
{
struct Slot
{
  const char* name;
  double total = 0, worst = 0;
};
std::vector<Slot> g_slots;
LARGE_INTEGER g_freq{}, g_frameStart{};
double g_frameTotal = 0, g_frameWorst = 0, g_nextReport = 0;
int g_frames = 0, g_menuFrames = 0;
int* g_kept = nullptr; // frames drawn by the second fiber (hudKeeper)
int g_gameSlow = 0;         // long frames that weren't LPDFR's, and the longest
double g_gameLongest = 0, g_waitedAtStart = 0;
const char* g_heavyName = nullptr; // the costliest section of this frame, and its time
double g_heavyMs = 0;

double ms(LARGE_INTEGER a, LARGE_INTEGER b)
{
  return double(b.QuadPart - a.QuadPart) * 1000.0 / double(g_freq.QuadPart);
}

void add(const char* name, double v)
{
  if (v > g_heavyMs)
    g_heavyMs = v, g_heavyName = name;
  for (Slot& s : g_slots)
    if (s.name == name)
    {
      s.total += v;
      s.worst = std::max(s.worst, v);
      return;
    }
  g_slots.push_back({name, v, v});
}

// Long frames: the time from one script frame to the next (the game's whole frame, LPDFR's work and the game's).
// One over 120 ms is logged when LPDFR had a part in it (5 ms or more); the game's own are only counted.
LARGE_INTEGER g_lastStart{};
double g_nextSlowLog = 0;

void frameStart()
{
  if (!g_freq.QuadPart)
    QueryPerformanceFrequency(&g_freq);
  QueryPerformanceCounter(&g_frameStart);
  if (g_lastStart.QuadPart)
  {
    const double gap = ms(g_lastStart, g_frameStart) - (game::waited() - g_waitedAtStart);
    const double now = core::now();
    if (gap > 120.0 && g_heavyMs < 5.0)
    {
      ++g_gameSlow;
      g_gameLongest = std::max(g_gameLongest, gap);
    }
    else if (gap > 120.0 && now >= g_nextSlowLog)
    {
      g_nextSlowLog = now + 0.5;
      core::log("slow frame: %.0f ms (LPDFR before it: %s %.1f ms)", gap, g_heavyName ? g_heavyName : "-", g_heavyMs);
    }
  }
  g_lastStart = g_frameStart;
  g_waitedAtStart = game::waited();
  g_heavyName = nullptr;
  g_heavyMs = 0;
}

void frameEnd(double now)
{
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  const double f = ms(g_frameStart, t) - (game::waited() - g_waitedAtStart);
  g_frameTotal += f;
  g_frameWorst = std::max(g_frameWorst, f);
  ++g_frames;
  g_menuFrames += ui::isOpen() ? 1 : 0;
  if (g_nextReport == 0)
    g_nextReport = now + 30.0;
  if (now < g_nextReport || g_frames == 0)
    return;
  std::sort(g_slots.begin(), g_slots.end(), [](const Slot& a, const Slot& b) { return a.total > b.total; });
  std::string top;
  for (size_t i = 0; i < g_slots.size() && i < 10 && g_slots[i].total / g_frames >= 0.03; ++i)
    top += core::fmt(" %s %.2f (worst %.1f)", g_slots[i].name, g_slots[i].total / g_frames, g_slots[i].worst);
  // The game's frame rate too (script frames a second), and how many of them had the menu open, to tell a slow
  // game from a slow menu.
  core::log("perf: %.2f ms a frame on average, worst %.1f ms, over %d frames (%.0f fps, menu open in %d%s%s); most:%s",
            g_frameTotal / g_frames, g_frameWorst, g_frames, double(g_frames) / 30.0, g_menuFrames,
            g_gameSlow ? core::fmt(", the game's own long frames %d, the longest %.0f ms", g_gameSlow, g_gameLongest).c_str() : "",
            g_kept && *g_kept ? core::fmt(", HUD kept up through %d frames of waiting", *g_kept).c_str() : "", top.c_str());
  if (g_kept)
    *g_kept = 0;
  g_gameSlow = 0;
  g_gameLongest = 0;
  g_slots.clear();
  g_frameTotal = g_frameWorst = 0;
  g_frames = g_menuFrames = 0;
  g_nextReport = now + 30.0;
}

struct Scope
{
  const char* name;
  LARGE_INTEGER t0;
  double waited0;
  explicit Scope(const char* n) : name(n), waited0(game::waited())
  {
    QueryPerformanceCounter(&t0);
  }
  ~Scope()
  {
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    add(name, ms(t0, t1) - (game::waited() - waited0));
  }
};
}
#define PERF(name, expr)                                                                                               \
  do                                                                                                                   \
  {                                                                                                                    \
    Perf::Scope perfScope_(name);                                                                                      \
    expr;                                                                                                              \
  } while (0)

// Department vehicles: the real cars LPDFR copied (each police car of the game you drive near your station is
// saved, exactly as it looks). Your patrol car, backup and transport are built like one of them.
void openVehicles()
{
  static int s_saved = 0;
  ui::push({"Department vehicles", [](ui::Items& items) {
              // The agency you're on duty for, else the one whose area you're in.
              const std::string dept = duty::departmentKey();
              const std::string name = duty::shortName(duty::department());
              const int count = fleet::savedCount(dept);
              s_saved = count ? std::max(0, std::min(count - 1, s_saved)) : 0;
              items.push_back(ui::info("Agency", [name] { return name; },
                                       duty::on() ? "The agency you're on duty for." : "The agency whose area you're in."));
              items.push_back(ui::info("How it works", [] { return std::string(); },
                                       fleet::agencyKnown(dept)
                                           ? "Your patrol car, backup and transport are built as the game builds this "
                                             "agency's cars: their livery, light bar, lights and siren. A car you save "
                                             "here (copied from one you drive) is used instead."
                                           : "Take one of their police cars: LPDFR copies its exact look, and your "
                                             "patrol car, backup and transport are built like it."));
              if (fleet::agencyKnown(dept))
                items.push_back(ui::action("Show their car", "One of this agency's cars, parked in front of you.",
                                           [] {
                                             if (game::inVehicle(game::me()))
                                               return core::notify("Get out of your vehicle first.");
                                             fleet::preview(duty::departmentKey(), duty::departmentCode(),
                                                            duty::department().find("Sheriff") != std::string::npos);
                                           }));
              items.push_back(ui::section(core::fmt("Saved cars: %d of %d", count, fleet::kMaxLearned)));
              if (count > 0)
              {
                std::vector<std::string> names;
                for (int k = 0; k < count; ++k)
                  names.push_back(core::fmt("%d. %s", k + 1, fleet::savedName(dept, k).c_str()));
                items.push_back(ui::choice("Car", names, &s_saved, "Left/right parks each one in front of you."));
                items.back().adjust = [dept, count](int dir) {
                  s_saved = (s_saved + dir + count) % count;
                  if (!game::inVehicle(game::me()))
                    fleet::labShowSaved(dept, s_saved);
                };
                items.push_back(ui::action("Show it", "Park this car in front of you (on foot).", [dept] {
                  if (game::inVehicle(game::me()))
                    return core::notify("Get out of your vehicle first.");
                  fleet::labShowSaved(dept, s_saved);
                }));
                items.push_back(ui::colored(ui::action("Delete it", "Units stop using this look.", [dept] {
                                              fleet::clearPreview();
                                              fleet::labDeleteSaved(dept, s_saved);
                                              duty::save();
                                              core::notify("Deleted.");
                                            }),
                                            ui::kRed));
              }
              else
                items.push_back(ui::info("None yet", [] { return std::string(); },
                                         "Drive a police car from the station lot and it's saved here."));
              items.push_back(ui::section(""));
              items.push_back(ui::action("Save the car I'm in", "Copy the police car you're sitting in now, wherever "
                                         "you are.",
                                         [dept] {
                                           const Vehicle v = game::myVehicle();
                                           if (!game::exists(v))
                                             return core::notify("Get in the police car first.");
                                           if (fleet::savedCount(dept) >= fleet::kMaxLearned)
                                             return core::notify("%d cars saved already: delete one first.",
                                                                 fleet::kMaxLearned);
                                           if (!fleet::learnRealCar(v, dept))
                                             return core::notify("Not saved: it's already saved, it was made by LPDFR, "
                                                                 "or it isn't a police car LPDFR knows.");
                                           duty::save();
                                           core::notify("Saved (%d saved).", fleet::savedCount(dept));
                                         }));
              items.push_back(ui::action("Swap my patrol car", "A new one beside you: built like a saved car, or the undercover car you picked.",
                                         [] {
                                           fleet::clearPreview();
                                           duty::newPatrolCar();
                                         }));
            }});
}

void changeUnits()
{
  core::setMetric(!core::metric());
  radar::reload(); // its limits and tolerance are in these units
}

void openSettings()
{
  ui::push({"Settings", [](ui::Items& items) {
              items.push_back(ui::link("Language", "What LPDFR shows in your language, and how to make a translation yourself.",
                                       lang::openPage));
              items.back().value = [] { return lang::current(); };
              items.push_back(ui::link(core::fmt("Plugins (%d)", api::pluginCount()),
                                       "The plugins in mods\\lpdfr\\plugins and whether each one loaded.", [] {
                                         ui::push({"Plugins", [](ui::Items& rows) { api::addPluginRows(rows); }});
                                       }));
              items.push_back(ui::toggle("Third eye (keyboard and mouse)", &thirdeye::enabled,
                                         "On foot, hold Left Alt to point at someone and click their police commands.",
                                         thirdeye::save));
              items.push_back(ui::section("Gameplay"));
              items.push_back(ui::toggle("Automatic callouts", &duty::autoCallouts,
                                         "Dispatch sends you calls on its own while you are on duty.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::number("Time between callouts", &duty::calloutMinutes, 1, 30, 1, " min",
                                         "Roughly how long dispatch waits between calls.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::toggle("Partner", &partner::enabled,
                                         "An officer of your department rides with you every shift: covers the "
                                         "passenger side on stops, takes on anyone who fights, runs suspects down.",
                                         [] {
                                           partner::saveSettings();
                                           if (partner::enabled && duty::on() && !partner::present())
                                             partner::bring();
                                           else if (!partner::enabled && partner::present())
                                             partner::sendHome();
                                         }));
              k9partner::settingsRows(items);
              items.push_back(ui::toggle("Crimes on patrol", &ambient::enabled,
                                         "Between calls, things happen near you that nobody called in: a speeder, a "
                                         "drunk driver, a fight, a bag snatch, a carjacking. You decide what to do.",
                                         [] { ambient::saveSettings(); }));
              items.push_back(ui::number("Time between patrol crimes", &ambient::minutes, 1, 30, 1, " min",
                                         "Roughly how often something happens near you on patrol.",
                                         [] { ambient::saveSettings(); }));
              items.push_back(ui::choice("Callout distance", {"Near", "Medium", "Far"}, &callouts::distance,
                                         core::fmt("How far away calls happen: near %s to %s, medium %s to %s, far %s to %s.",
                                                   core::distance(300.f).c_str(), core::distance(550.f).c_str(),
                                                   core::distance(550.f).c_str(), core::distance(1100.f).c_str(),
                                                   core::distance(1000.f).c_str(), core::distance(1800.f).c_str())));
              items.back().adjust = [](int dir) {
                callouts::distance = (callouts::distance + dir + 3) % 3;
                duty::save();
              };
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
                                         "Dispatch speaks over the radio, radio filtered: your ElevenLabs voice when "
                                         "elevenlabs_key is set in lpdfr.ini, the Windows voice otherwise.", [] {
                                           radio::resetVoice();
                                           duty::save();
                                         }));
              items.push_back(ui::toggle("Your voice", &radio::myVoice,
                                         "Your officer says your questions and your radio calls out loud, and the answer "
                                         "comes when you've finished. What you say into the microphone isn't said twice.", [] {
                                           duty::save();
                                         }));
              items.push_back(ui::toggle("Radio chatter", &radio::chatter,
                                         "Other calls in the county every few minutes while you're free.", [] {
                                           duty::save();
                                         }));
              // Voices on or off (it used to cycle three states, two of them shown as "On"). Off is ped_voices=off;
              // switching on goes back to the default, game (ped_voices=windows from lpdfr.ini also shows as on).
              items.push_back(ui::action("People talk", "Drivers, suspects and officers say their lines out loud, each in a "
                                                         "voice of their own (ElevenLabs or Windows). OFF: subtitles only.",
                                         [] {
                                           radio::pedVoices = radio::pedVoices == 2 ? 0 : 2;
                                           duty::save();
                                         }));
              items.back().value = [] {
                return std::string(radio::pedVoices == 2 ? "OFF" : "ON");
              };
              items.back().adjust = [](int) {
                radio::pedVoices = radio::pedVoices == 2 ? 0 : 2;
                duty::save();
              };
              items.push_back(ui::toggle("Voices from where they stand", &outside::enabled,
                                         "You hear people from their side, fainter farther off, with the street around "
                                         "them. OFF: the plain recording in both ears.",
                                         [] { duty::save(); }));
              items.push_back(ui::section("Voice commands"));
              items.push_back(ui::action("Microphone", "The microphone your voice commands are heard on.", [] {
                const auto mics = voice::micNames();
                voice::setMic((voice::micIndex() + 1) % int(mics.size()));
              }));
              items.back().value = [] {
                const auto mics = voice::micNames();
                const int i = voice::micIndex();
                return "< " + (i < int(mics.size()) ? mics[size_t(i)] : mics[0]) + " >";
              };
              items.back().adjust = [](int dir) {
                const int n = int(voice::micNames().size());
                voice::setMic((voice::micIndex() + dir + n) % n);
              };
              items.push_back(ui::action("Free speech", "ON: say commands in your own words; what you say is matched to "
                                                        "the nearest command. OFF: only the listed wordings.",
                                         [] { voice::setFreeSpeech(!voice::freeSpeech()); }));
              items.back().value = [] { return std::string(voice::freeSpeech() ? "< On >" : "< Off >"); };
              items.back().adjust = [](int) { voice::setFreeSpeech(!voice::freeSpeech()); };
              items.push_back(ui::section("Sounds"));
              items.push_back(ui::toggle("Sounds", &radio::sounds, "Radio chirps, dispatch tones and menu sounds.", [] {
                duty::save();
              }));
              items.push_back(ui::number("Radio volume", &radio::volume, 0, 100, 10, "%",
                                         "Volume of the dispatcher and all LPDFR sounds.", [] {
                                           duty::save();
                                           radio::chirp();
                                         }));
              items.push_back(ui::action("Radio check", "Hear the dispatcher.", [] {
                radio::call("radio check.");
                radio::say(core::fmt("%s, loud and clear.", radio::callsignSpoken().c_str()), true);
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
              items.push_back(ui::action("Units", "Speeds and distances everywhere LPDFR shows or says them: miles "
                                                  "per hour, feet and miles, or kilometres per hour, metres and "
                                                  "kilometres. The radar follows it too.",
                                         changeUnits));
              items.back().value = [] { return std::string(core::metric() ? "< KM/H >" : "< MPH >"); };
              items.back().adjust = [](int) { changeUnits(); };
              items.push_back(ui::action("Radar look", "How the traffic radar and the plate reader look and sound: LPDFR's own "
                                       "panels, or a Wraith ARS 2X, the radar known from FiveM.",
                                       [] { wraith::change(); }));
              items.back().value = [] { return "< " + wraith::name() + " >"; };
              items.back().adjust = [](int) { wraith::change(); };
              items.push_back(ui::number("Radar size", &wraith::size, wraith::kSmallest, wraith::kBiggest, 5, "%",
                                         "How big the traffic radar and the plate reader are, in either look. They show while "
                                         "you change it.",
                                         [] { radar::sizeChanged(); }));
              items.push_back(ui::link("Controls", "See and change every key and button.", openControls));
              items.push_back(ui::section("World"));
              items.push_back(ui::toggle("Light wash", &wash::enabled,
                                         "Red and blue light thrown onto the street around your car when its lights "
                                         "are on (adapted from VIbrant).",
                                         [] { wash::saveSettings(); }));
              items.push_back(ui::toggle("Light wash on nearby units", &wash::nearby,
                                         "The same around up to four police cars near you with their lights on.",
                                         [] { wash::saveSettings(); }));
              items.push_back(ui::link("Department vehicles", "The real police cars LPDFR copied: your patrol car and "
                                       "units are built like them.", openVehicles));
              items.push_back(ui::action(core::fmt("Use this vehicle as patrol car (%d on file)", motorpool::modelCount()),
                                         "The motor pool hands out cars of this model.", [] {
                                           motorpool::useCurrentVehicle();
                                         }));
              if (motorpool::modelCount() > 0)
                items.push_back(ui::action("Forget patrol cars", "Clear the motor pool's list of car models.", [] {
                  motorpool::forgetModels();
                }));
              items.push_back(ui::toggle("Clear traffic for units", &clearway::enabled,
                                         "Traffic in the way of a unit coming to you is taken off the road where you "
                                         "aren't looking, so backup can get through. Never the car you stopped or "
                                         "anyone involved.",
                                         [] { clearway::saveSettings(); }));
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
              items.push_back(ui::action("Blip style test", "Debug: shows every known blip style on the map around you.",
                                         [] {
                                           duty::blipTest();
                                         }));
              items.push_back(ui::action(drivetest::on() ? "Stop the drive test" : "Drive test",
                                         "Debug: three patrol cars are driven past you, each dressed another way, and "
                                         "LPDFR counts how often each one loses its speed. Start it on foot beside a "
                                         "road; it takes about two minutes.",
                                         [] {
                                           ui::close();
                                           drivetest::toggle();
                                         }));
              items.push_back(ui::info("Version", [] {
                return std::string(MOD_VERSION);
              }));
              if (playing::count() > 0)
                items.push_back(ui::info(
                    "Playing LPDFR right now",
                    [] {
                      const int n = playing::count();
                      return n < 1 ? std::string("Not known") : n == 1 ? std::string("Just you") : core::fmt("%d people", n);
                    },
                    "Everyone in the game with LPDFR at this moment, you included. To leave yourself out, set "
                    "player_count=0 in lpdfr.ini."));
            }});
}

// Units to send for, on the radio page and the MDT.
void addUnitRows(ui::Items& items)
{
  items.push_back(ui::section("Request backup"));
  const char* const desc[] = {
      "A patrol car with two officers, urgent but no siren.",
      "A patrol car with two officers, lights and siren.",
      "A van of four armed tactical officers, lights and siren.",
      "A police helicopter over you, or over the suspect in a pursuit.",
      "An ambulance: treats you, your prisoners and whoever is down, and takes the badly hurt to hospital."};
  using careerrules::Kit;
  for (int t = 0; t < int(backup::Type::Count); ++t)
  {
    if ((t == int(backup::Type::Swat) && !career::unlocked(Kit::Swat)) || (t == int(backup::Type::Air) && !career::unlocked(Kit::Air)))
      continue; // listed at the end, with what opens them
    items.push_back(ui::action(backup::typeName(backup::Type(t)), desc[t], [t] {
      static const char* const kAsk[] = {"can I get another unit out here, code two?", "I need backup, code three!",
                                         "I need SWAT at my location.", "can I get air support over here?",
                                         "I need a medic at my location."};
      radio::call(kAsk[t], [t] { backup::request(backup::Type(t)); }, t == int(backup::Type::Patrol3));
    }));
  }
  if (!partner::present())
    items.push_back(ui::action("Partner", "An officer rides with you for the rest of the shift (or turn "
                                          "on Partner in Settings for every shift).",
                               [] {
                                 radio::call("can you send a partner to ride with me?",
                                             [] { partner::bring(); });
                               }));
  else
    items.push_back(ui::action("Send your partner home", "They head back to the station.",
                               [] { partner::sendHome(); }));
  if (k9partner::present())
    items.push_back(ui::action(core::fmt("Send %s home", k9partner::name().c_str()), "Your K9 partner is done for today.",
                               [] { k9partner::sendHome(); }));
  else if (career::unlocked(Kit::K9Partner))
    items.push_back(ui::action("K9 partner", "Your own police dog comes along for the rest of the shift (or turn on K9 partner in "
                                             "Settings for every shift).",
                               [] {
                                 radio::call("can someone bring my dog out to me?", [] { k9partner::bring(); });
                               }));
  if (!k9::busy() && career::unlocked(Kit::K9))
    items.push_back(ui::action("K9 unit", "A handler and a police dog: sniffs cars you stopped for drugs, "
                                          "runs down suspects on foot.",
                               [] {
                                 radio::call("I need a K9 unit at my location.", [] { k9::request(); });
                               }));
  if (const int units = backup::count() + backup::emsCount(); units > 0)
    items.push_back(ui::action(core::fmt("Release units (%d)", units),
                               "Send every unit with you back to patrol.", [] {
                                 radio::call("my units can clear. Thanks, guys.", [] {
                                   codefour::sign(); // (with Air One up there: your hand says it too)
                                   backup::dismiss();
                                 });
                               }));
  career::lockedRows(items, {Kit::K9, Kit::K9Partner, Kit::Air, Kit::Swat});
}

void openRadio()
{
  static std::string s_radarKey, s_lockKey;
  {
    core::Ini ini;
    ini.load(core::iniPath());
    s_radarKey = ini.get("radar_key", "J");
    s_lockKey = ini.get("radar_lock_key", "L");
  }
  ui::push({"Radio", [](ui::Items& items) {
              if (!duty::on())
              {
                items.push_back(ui::info("Go on duty to use the radio", [] {
                  return std::string();
                }));
                return;
              }
              if (!callouts::in1099())
                items.push_back(ui::action("10-99: officer needs assistance",
                                           "Shots fired: dispatch sends two units Code 3.", [] {
                                             ui::close();
                                             scene::shotsFired();
                                           }));
              callouts::addRows(items);
              pursuit::addRows(items);
              dispatch::addRows(items);
              fire::addRows(items);
              k9::addRows(items);
              k9partner::addRows(items);
              addUnitRows(items);
              items.push_back(ui::section("Radar"));
              items.push_back(ui::action("Traffic radar",
                                         "Front and rear antennas while you drive: target, fastest and patrol "
                                         "speeds, and a tone over your alert speed. Keyboard: " + s_radarKey + ".",
                                         [] { radar::toggle(); }));
              items.back().value = [] { return std::string(radar::on() ? "ON" : "OFF"); };
              if (radar::on())
                items.push_back(ui::action(game::exists(radar::locked()) ? "Unlock the radar" : "Lock the front target",
                                           "Freezes the speed of the car ahead in the beam (keyboard: " + s_lockKey + ").",
                                           [] { radar::lock(); }));
              if (career::unlocked(careerrules::Kit::PlateReader))
                items.push_back(ui::toggle("Plate reader", &platereader::enabled,
                                           "Comes on with the radar. Cameras front and back read the plates around you, and a tone "
                                           "tells you about a stolen car or a wanted owner.",
                                           [] { platereader::saveSettings(); }));
              if (career::unlocked(careerrules::Kit::PlateReader) && platereader::enabled)
                items.push_back(ui::toggle("Show the car it read", &platereader::tags,
                                           "The plate and what came back for it, over the car: in the radar's marker, or for a "
                                           "moment by itself. A stolen car or a wanted owner is always marked.",
                                           [] { platereader::saveSettings(); }));
              if (!career::unlocked(careerrules::Kit::PlateReader))
                career::lockedRows(items, {careerrules::Kit::PlateReader});
              items.push_back(ui::action("Radar look", "How the traffic radar and the plate reader look and sound: LPDFR's own "
                                       "panels, or a Wraith ARS 2X, the radar known from FiveM.",
                                       [] { wraith::change(); }));
              items.back().value = [] { return "< " + wraith::name() + " >"; };
              items.back().adjust = [](int) { wraith::change(); };
              items.push_back(ui::number("Radar size", &wraith::size, wraith::kSmallest, wraith::kBiggest, 5, "%",
                                         "How big the traffic radar and the plate reader are, in either look. They show while "
                                         "you change it.",
                                         [] { radar::sizeChanged(); }));
              items.push_back(ui::section("Traffic control"));
              if (scene::trafficStopped())
                items.push_back(ui::colored(ui::action(core::fmt("Open the road (%s held)", core::distance(scene::trafficRadius()).c_str()),
                                                       "Let the stopped traffic drive on.",
                                                       [] {
                                                         radio::call("traffic's moving again.");
                                                         scene::stopTraffic(false);
                                                       }),
                                            ui::kGreen));
              else
              {
                static int s_radius = 1;
                static const float kRadii[] = {25.f, 50.f, 100.f, 150.f};
                items.push_back(ui::choice("Radius", {core::distance(kRadii[0]), core::distance(kRadii[1]),
                                                      core::distance(kRadii[2]), core::distance(kRadii[3])}, &s_radius,
                                           "How far around you traffic is stopped."));
                items.push_back(ui::action("Stop all traffic",
                                           "Every car within the radius stops and waits, shown on the map. Your "
                                           "units, pursuits and you are left alone.",
                                           [] { scene::stopTraffic(true, kRadii[std::max(0, std::min(3, s_radius))]); }));
              }
              items.push_back(ui::section("Services"));
              if (!tow::busy())
                items.push_back(ui::action("Call a tow truck...",
                                           "Pick the vehicle from the ones around you (numbered on screen): a tow "
                                           "truck comes and takes it away. Police cars can't be towed.",
                                           [] {
                                             tow::openPicker();
                                           }));
              if (contacts::custodyCount() > 0 && !transport::allTaken())
                items.push_back(ui::action("Request a transport unit",
                                           "Another unit takes everyone in custody to jail.", [] {
                                             transport::request();
                                           }));
              items.push_back(ui::link("Police computer", "People and vehicles you ran this shift.", [] {
                records::open();
              }));
              items.push_back(ui::link("Court cases", "What happened to the people you arrested.", [] {
                court::open();
              }));
              items.push_back(ui::link("BOLOs and criminal files", "Who's wanted, and the history of people you've dealt with.",
                                       [] { criminals::open(); }));
              items.push_back(ui::link("Priority patrol areas", "Where the trouble keeps happening.", [] { town::open(); }));
            }});
}

// The MDT's tabs (mdt.cpp): the menu's own pages, on the laptop in your car.
void setMdtTabs()
{
  std::vector<mdt::Tab> t;
  t.push_back({"Dispatch",
               [] {
                 ui::push({"Dispatch", [](ui::Items& items) {
                             callouts::addRows(items);
                             pursuit::addRows(items);
                             dispatch::addRows(items);
                             fire::addRows(items);
                           }});
               },
               [] { return callouts::pending() ? 1 : 0; }});
  t.push_back({"People", mdt::openPeople, [] { return int(contacts::withYou().size()); }});
  t.push_back({"Plates", mdt::openPlates, nullptr});
  t.push_back({"BOLOs", [] { criminals::open(); }, [] { return criminals::wanted(); }});
  t.push_back({"Units",
               [] {
                 ui::push({"Units", [](ui::Items& items) {
                             addUnitRows(items);
                             k9::addRows(items);
                             k9partner::addRows(items);
                             if (contacts::custodyCount() > 0 && !transport::allTaken())
                               items.push_back(ui::action("Request a transport unit",
                                                          "Another unit takes everyone in custody to jail.",
                                                          [] { transport::request(); }));
                           }});
               },
               [] { return backup::count() + backup::emsCount(); }});
  t.push_back({"Custody",
               [] {
                 ui::push({"Custody", [](ui::Items& items) {
                             const std::vector<Ped> list = contacts::custody();
                             if (list.empty())
                               items.push_back(ui::info("Nobody is in custody", [] { return std::string(); },
                                                        "The people you arrest are listed here until they're booked."));
                             for (const Ped& p : list)
                             {
                               ui::Item it = ui::action(persona::name(p),
                                                        "Their charges, and everything else you can do with them.",
                                                        [p] { contacts::openFor(p); });
                               const std::string status = contacts::status(p);
                               it.value = [status] { return status; };
                               items.push_back(it);
                             }
                             if (!list.empty() && duty::canBook())
                               items.push_back(ui::colored(ui::action(core::fmt("Book all suspects (%d)", int(list.size())),
                                                                      "Hand everyone in custody over at the station.",
                                                                      [] { contacts::bookAll(); }),
                                                           ui::kGreen));
                           }});
               },
               [] { return contacts::custodyCount(); }});
  t.push_back({"Court", [] { court::open(); }, nullptr});
  t.push_back({"Discipline", [] { affairs::open(); }, [] { return affairs::badge(); }});
  t.push_back({"My shift",
               [] {
                 ui::push({"My shift", [](ui::Items& items) {
                             items.push_back(ui::link("Shift report", "Arrests, citations, calls and pursuits.", openReport));
                             items.push_back(ui::link("Career", "Rank, certifications, commendations and transfers.",
                                                      [] { career::open(); }));
                             items.push_back(ui::link("Priority patrol areas", "Where the trouble keeps happening.",
                                                      [] { town::open(); }));
                           }});
               },
               nullptr});
  mdt::setTabs(std::move(t));
}

// One press on the wrong row must not end a shift: asked first.
void openGoOffDuty()
{
  ui::push({"Go off duty?", [](ui::Items& items) {
              items.push_back(ui::action("Stay on duty", "Back to the menu.", [] { ui::pop(); }));
              items.push_back(ui::colored(ui::action("End my shift",
                                                     "Your units, calls and prisoners are let go, and you change back "
                                                     "into your own clothes.",
                                                     [] {
                                                       ui::pop();
                                                       if (duty::on())
                                                         duty::clockOut();
                                                     }),
                                          ui::kRed));
            }});
}

void buildRoot(ui::Items& items)
{
  const std::string newer = update::latest();
  if (!newer.empty())
    items.push_back(ui::colored(ui::action("Update available: LPDFR " + newer,
                                           core::fmt("You have %s. Select to open the download page in your browser "
                                                     "(github.com/LPDFRMOD/LPDFR/releases).",
                                                     MOD_VERSION),
                                           [] {
                                             update::openDownload();
                                             core::notify("Opened the LPDFR download page in your browser.");
                                           }),
                                ui::kAmber));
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
    items.push_back(ui::colored(ui::action("Go on duty...",
                                           "Pick your agency (" + duty::shortName(duty::jurisdiction()) +
                                               " here, or any other), your uniform and your car, and start your shift.",
                                           [] {
                                             duty::openClockIn();
                                           }),
                                ui::kGreen));
    if (duty::atStation())
    {
      items.push_back(ui::action("Choose a uniform and go on duty", "Pick any uniform in the locker room.", [] {
        duty::clockIn();
      }));
      career::modeRow(items, {});
    }
    items.push_back(ui::link("Shift report", "Your career statistics.", openReport));
    items.push_back(ui::link("Career", "Rank, certifications, commendations and transfers.", [] { career::open(); }));
    items.push_back(ui::link("Controls", "Keys and buttons.", openControls));
    items.push_back(ui::link("Settings", "Callouts, prompts and keys.", openSettings));
    api::addRows(items);
    return;
  }

  callouts::addRows(items);
  pursuit::addRows(items);
  dispatch::addRows(items);
  k9partner::addRows(items);

  items.push_back(ui::section("Patrol"));
  {
    Vehicle car;
    const Ped owner = contacts::vehicleToSearch(&car);
    if (owner.valid())
      items.push_back(ui::colored(ui::action("Search the vehicle",
                                             "Look through " + persona::name(owner) + "'s car and the trunk.",
                                             [] {
                                               contacts::searchVehicleHere();
                                             }),
                                  ui::kAmber));
  }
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
  if (mdt::usable())
    items.push_back(ui::action("MDT", "The computer in your car: names, plates, BOLOs, calls and units on the laptop's screen." +
                                          (mdt::key() ? " Keyboard: " + input::keyName(mdt::key()) + "." : std::string()) +
                                          (!mdt::padName().empty() ? " Controller: " + mdt::padName() + "." : std::string()),
                               [] {
                                 ui::close();
                                 mdt::open();
                               }));
  items.push_back(ui::link("Radio", "Backup, pursuit units, transport.", openRadio));
  items.push_back(ui::link("Police computer", "People and vehicles you ran this shift.", [] {
    records::open();
  }));

  repair::addRows(items);

  items.push_back(ui::section("Shift"));
  items.push_back(ui::link("Undercover cars", "Drive an unmarked car: no livery, no roof bar, the lights hidden. It's parked beside you.",
                           [] { duty::openUndercover(); }));
  items.back().value = [] { return duty::undercoverChoice(); };
  items.push_back(ui::link("Shift report", "Arrests, citations, calls and pursuits.", openReport));
  items.push_back(ui::link("Career", "Rank, certifications, commendations and transfers.", [] { career::open(); }));
  items.push_back(ui::link("Controls", "Keys and buttons.", openControls));
  items.push_back(ui::link("Settings", "Callouts, prompts and keys.", openSettings));
  api::addRows(items); // plugins' rows
  items.push_back(ui::link("Go off duty", "End your shift and change back into your own clothes.", openGoOffDuty));
}

void openInteraction(const Ped& p)
{
  ui::open({"Main", buildRoot});
  contacts::openFor(p);
}

// Someone in a car you could pull over: also a call's suspect (known, but nobody has stopped them yet).
bool canPullOver(const Ped& p)
{
  return p.valid() && game::inVehicle(p) && !contacts::isStopped(p) && !contacts::inCustody(p) && !pursuit::involves(p);
}

// Hotkeys: interact, traffic stop and radio work with the menu open or closed.
void handleKeys()
{
  if (!duty::on())
  {
    if (input::pressed(input::Action::Interact) || input::pressed(input::Action::Traffic) ||
        input::pressed(input::Action::Radio))
      core::notify("Go on duty first: open the menu (%s) and choose Go on duty.",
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
  // (copying first: asking for a press uses it up, and the pull-over below would never see it.)
  if (Ped copies; contacts::copying(&copies) && input::pressed(input::Action::Traffic))
    contacts::stopThere(copies);
  else if (input::pressed(input::Action::Traffic))
  {
    const Ped target = contacts::interactionTarget();
    const Ped driver = contacts::stoppedDriverNear(game::inVehicle(self) ? 80.f : 25.f);
    if (canPullOver(target))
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

// Someone lying dead that you're looking at, close by (the living are found by contacts).
Ped downedTarget()
{
  Ped best;
  float bestOff = 0.22f; // of the screen, from its middle
  for (const Ped& p : game::nearbyPeds(10.f, 32))
  {
    if (!game::exists(p) || !game::dead(p) || !game::isHuman(p) || (backup::pronounced(p) && !coroner::enabled()))
      continue;
    float x = 0, y = 0;
    if (!game::screenPos(game::pos(p), &x, &y))
      continue;
    const float off = std::fabs(x - 0.5f) + std::fabs(y - 0.5f) * 0.6f;
    if (off < bestOff)
      bestOff = off, best = p;
  }
  return best;
}

// How far from the middle of the screen someone is (big: not in view).
float offCentre(const Ped& p)
{
  float x = 0, y = 0;
  if (!game::screenPos(game::pos(p), &x, &y))
    return 1e9f;
  return std::fabs(x - 0.5f) + std::fabs(y - 0.5f) * 0.6f;
}

// A backup officer you're looking at, close by.
Ped officerTarget()
{
  Ped best;
  float bestOff = 0.22f;
  for (const Ped& p : backup::officers())
  {
    if (game::distTo(p) > 8.f || !backup::canDismiss(p))
      continue;
    const float off = offCentre(p);
    if (off < bestOff)
      bestOff = off, best = p;
  }
  return best;
}

// The controller command panel and the third eye use the same target commands.
std::vector<contacts::ContextAction> targetCommands(const Ped& p)
{
  if (backup::canDismiss(p))
    return {{"Dismiss this unit", [p] { backup::dismissUnit(p); }},
            {"Dismiss all backup", [] { backup::dismiss(true); }}};
  if (game::dead(p))
    return {{backup::pronounced(p) ? "Call the coroner" : "Call medic", [p] { backup::medic(p); }}};
  return contacts::contextActions(p);
}

bool hasInteractionMenu(const Ped& p)
{
  return !backup::canDismiss(p) && !game::dead(p);
}

bool canShowTargetCommands(const Ped& p)
{
  float nearest = 1e9f;
  for (const Ped& runner : pursuit::runnersOnFoot())
    nearest = std::min(nearest, game::distTo(runner));
  panelrules::Facing f;
  f.runner = pursuit::involves(p);
  f.onFoot = !game::inVehicle(p);
  f.yours = contacts::isStopped(p) || contacts::inCustody(p);
  f.away = game::distTo(p);
  return panelrules::shows(f, nearest);
}

thirdeye::Actions thirdEyeCommands(const Ped& p)
{
  if (!canShowTargetCommands(p))
    return {};
  auto actions = targetCommands(p);
  if (hasInteractionMenu(p))
    actions.push_back({"More...", [p] {
                         radio::sfx(radio::Sfx::Open);
                         openInteraction(p);
                       }});
  return actions;
}

// Hold LT (or the right mouse button) on someone close: LPDFR's command list for them on the right of the
// screen. D-pad up / down (arrows) picks a command, A (Enter or 3) does it, d-pad right opens the full menu.
void handleContext()
{
  static Ped s_for;
  static int s_selected = 0;
  static std::string s_label; // the command picked, as it was last shown
  static panelrules::Guard s_guard;
  const Ped self = game::me();
  const double now = core::now();

  Ped facing;
  if (!thirdeye::capturing() && duty::on() && !ui::isOpen() && !game::inVehicle(self) && input::contextHeld() && !scene::fistfight())
  {
    const Ped t = contacts::interactionTarget();
    if (t.valid() && game::distTo(t) < 20.f)
      facing = t;
    else if (!t.valid())
      facing = downedTarget();
    // Your backup officer, when they are what you're looking at.
    const Ped cop = officerTarget();
    if (cop.valid() && (!facing.valid() || offCentre(cop) < offCentre(facing)))
      facing = cop;
  }
  // Chasing someone on foot: no panel. The button is for bringing them down, or for ordering them to stop.
  if (facing.valid())
  {
    if (!canShowTargetCommands(facing))
    {
      if (pursuit::involves(facing))
        contacts::offerSurrender(facing);
      s_guard.changed(now); // (they give up and the panel comes: not with the press that was meant to tackle them)
      facing = Ped{};
    }
  }
  std::vector<contacts::ContextAction> acts = prompt::take(); // first: what you're being asked right now
  input::setContextMode(facing.valid());
  if (facing != s_for)
  {
    if (s_for.valid() && facing.valid())
      s_guard.changed(now); // (someone else stepped into view)
    s_for = facing;
    s_selected = 0;
    s_label.clear();
  }
  if (!facing.valid())
    return;

  const bool officer = backup::canDismiss(facing);
  for (auto& action : targetCommands(facing))
    acts.push_back(std::move(action));
  const bool body = !hasInteractionMenu(facing);
  const int n = int(acts.size()) + (body ? 0 : 1); // the commands, then "More..."
  auto labelOf = [&](int i) { return i < int(acts.size()) ? acts[size_t(i)].label : std::string("More..."); };
  // The list changes as you learn more about them: the highlight stays on its command. If that one is gone, a press
  // meant for it does nothing.
  bool gone = !s_label.empty();
  for (int i = 0; i < n && gone; ++i)
    if (labelOf(i) == s_label)
      s_selected = i, gone = false;
  s_selected = std::max(0, std::min(n - 1, s_selected));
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
  if (gone)
    s_guard.changed(now);
  const bool pressed = input::contextPressed(2), doIt = pressed && s_guard.ready(now);
  if (pressed && !doIt)
    core::log("command panel: a press left out, the list had just changed (now \"%s\")", labelOf(s_selected).c_str());
  s_label = labelOf(s_selected);
  const bool more = !body && input::contextPressed(3);

  std::vector<std::pair<std::string, std::string>> rows;
  for (const auto& a : acts)
    rows.push_back({"", a.label});
  if (!body)
    rows.push_back({"", "More..."});
  ui::commandPanel(officer ? std::string("Backup officer") : persona::name(facing),
                   officer ? std::string("With you") : contacts::status(facing), rows, s_selected);
  const std::pair<std::string, const char*> hints[] = {
      {input::contextMoveHint(), "Choose"},
      {input::contextHint(2), "Do it"},
      {body ? std::string() : input::contextHint(3), "Full menu"}};
  for (const auto& h : hints)
    if (!h.first.empty()) // (an action with no button of its own)
      ui::hintRaw(h.first, h.second);

  if (more || (!body && doIt && s_selected == n - 1))
  {
    radio::sfx(radio::Sfx::Open);
    openInteraction(facing);
  }
  else if (doIt)
  {
    radio::sfx(radio::Sfx::Select);
    core::log("command panel: \"%s\" for %s", acts[size_t(s_selected)].label.c_str(), game::ref(facing).c_str());
    acts[size_t(s_selected)].run();
  }
}

// The person you'd talk to gets a marker over their head (on foot, on duty).
// Name plates: over the person you'd talk to, and over everyone on the call you're on (on the edge of the
// screen when they're out of view), so you can find who you're meant to deal with.
struct Tagged
{
  Ped ped;
  ui::Plate plate;
  bool onCall = false; // on the call: shown on the screen's edge too
};
std::vector<Tagged> g_plates;

// Who has a plate and what it says: worked out seven times a second.
void findPlates()
{
  g_plates.clear();
  if (!duty::on() || ui::isOpen())
    return;
  const bool driving = game::inVehicle(game::me());
  const Ped t = driving ? Ped{} : contacts::interactionTarget();
  std::vector<callouts::Person> people = callouts::people();
  for (const callouts::Person& who : meeting::people()) // (someone who remembers you)
    people.push_back(who);
  for (const callouts::Person& who : witness::people()) // (somebody who saw what you did)
    people.push_back(who);

  auto plateFor = [&](const Ped& p, const callouts::Person* cp) {
    ui::Plate pl;
    pl.name = persona::name(p);
    pl.focus = p == t;
    if (cp)
    {
      pl.tag = cp->tag;
      pl.sub = cp->sub;
      pl.accent = cp->accent;
    }
    else if (contacts::inCustody(p))
      pl.tag = "CUSTODY", pl.sub = contacts::status(p), pl.accent = ui::kGrey;
    else if (pursuit::involves(p))
      pl.tag = "FLEEING", pl.sub = "Stop them", pl.accent = ui::kRed;
    else if (contacts::known(p))
      pl.sub = contacts::status(p), pl.accent = ui::kAmber;
    else
      pl.key = input::prompt(input::Action::Interact), pl.sub = "Talk";
    if (pl.focus && cp)
      pl.key = input::prompt(input::Action::Interact), pl.sub = "Talk  \xC2\xB7  " + pl.sub;
    return pl;
  };

  bool targetIn = false;
  for (const callouts::Person& cp : people)
  {
    g_plates.push_back({cp.ped, plateFor(cp.ped, &cp), true});
    targetIn = targetIn || cp.ped == t;
  }
  if (!targetIn && t.valid())
    g_plates.push_back({t, plateFor(t, nullptr), false});
}

// Drawn every frame, where they are now.
void drawPlates()
{
  if (g_plates.empty() || !duty::on() || ui::isOpen())
    return;
  // Above the head, a little higher than the hair.
  auto draw = [&](const Ped& p, const ui::Plate& pl) {
    float x = 0, y = 0;
    if (game::screenPos(game::offset(p, 0.f, 0.f, 1.05f), &x, &y))
    {
      ui::nameplate(x, y, pl);
      return true;
    }
    return false;
  };
  const Vector3 cam = game::camPos(), fwd = game::camForward();
  for (Tagged& tag : g_plates)
  {
    if (!game::exists(tag.ped))
      continue;
    const float d = game::distTo(tag.ped);
    ui::Plate& pl = tag.plate;
    pl.distance = d;
    if (!tag.onCall)
    {
      if (d <= 25.f)
        draw(tag.ped, pl);
      continue;
    }
    if (d > 250.f || (d < 120.f && draw(tag.ped, pl)))
      continue;
    // Out of view (or far): a chip on the screen's edge in their direction.
    const Vector3 at = game::pos(tag.ped);
    const float dx = at.x - cam.x, dy = at.y - cam.y;
    const float fx = fwd.x, fy = fwd.y;
    const float angle = std::atan2(fx * dy - fy * dx, fx * dx + fy * dy); // anticlockwise from ahead
    ui::edgeMarker(-angle, pl);
  }
}

void drawTargetMarker(double now)
{
  static double s_next = 0;
  if (now >= s_next || !duty::on())
  {
    s_next = now + 0.15;
    findPlates();
  }
  drawPlates();
}

// Your light bar stays on when you get out. The game switches it off as you start getting out, so the
// state is remembered from the last few seconds you sat in the car, and the car is told to keep its
// engine running and its siren without a driver.
void keepLightBar(double now)
{
  constexpr uint64_t kSirenNoDriver = 0x4691430DE010F97Cull, kKeepEngine = 0x17C5DC7CEAB64580ull,
                     kMutedSirens = 0xA8F21F3C1960BF50ull;
  static Vehicle s_car;
  static bool s_inside = false;
  static double s_lastOn = -100, s_reapplyUntil = 0, s_nextReapply = 0;
  // Only police cars and other emergency vehicles: any other car is left as the game has it.
  static Vehicle s_seen;
  static bool s_emergency = false;
  Vehicle v = game::myVehicle();
  if (v != s_seen || !s_emergency)
  {
    constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;
    if (v != s_seen)
      s_emergency = game::exists(v) && (fleet::madeHere(v) || v == duty::patrolCar() ||
                                        (game::has(kLawVehicle) && (vh::invoke<uint64_t>(kLawVehicle, v) & 0xFF)));
    s_emergency = s_emergency || (game::exists(v) && v == lightbar::car());
    s_seen = v;
  }
  if (!s_emergency)
    v = Vehicle{};
  if (game::exists(v))
  {
    if (!s_inside || v != s_car)
    {
      // Getting in: your car keeps its engine and lights when you leave it, and its siren is yours to sound.
      if (game::has(kKeepEngine))
        VEHICLE::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED(v, TRUE);
      if (game::has(kSirenNoDriver))
        AUDIO::SET_SIREN_WITH_NO_DRIVER(v, TRUE);
      // With the light bar stages on, the mute is theirs (muted while off, so the next tap is lights only).
      if (game::has(kMutedSirens) && !lightbar::active())
        vh::invoke<void>(kMutedSirens, v, FALSE);
      s_lastOn = -100;
    }
    s_inside = true;
    s_car = v;
    if (game::sirenOn(v))
      s_lastOn = now;
    return;
  }
  if (s_inside)
  {
    s_inside = false;
    if (now - s_lastOn < 5.0 && game::exists(s_car) && !lightbar::offByPlugin())
    {
      s_reapplyUntil = now + 3.0;
      core::log("light bar: on when you got out, kept on");
    }
  }
  if (now < s_reapplyUntil && now >= s_nextReapply && game::exists(s_car))
  {
    s_nextReapply = now + 0.3;
    if (game::has(kSirenNoDriver))
      AUDIO::SET_SIREN_WITH_NO_DRIVER(s_car, TRUE);
    game::engine(s_car, true);
    fleet::lightsOnly(s_car);
  }
}

// The prompts for what you're facing: worked out seven times a second (it asks the game about everyone near you) and
// shown every frame.
std::vector<std::pair<std::string, std::string>> g_prompts;

void hint(input::Action a, const std::string& text)
{
  g_prompts.push_back({input::prompt(a), text});
}

void findHints()
{
  // Only what isn't on screen already: the status bar shows the respond key for a waiting call and where to book
  // prisoners, so neither is repeated here, and the menu key isn't shown all the time (only when it has something
  // for you here). One hint per key.
  const Ped self = game::me();
  if (pursuit::active() && pursuit::unitCount() < 4 && !callouts::pending())
    hint(input::Action::Radio, "Pursuit units");
  const Ped target = contacts::interactionTarget();
  bool trafficHint = false;
  if (game::inVehicle(self))
  {
    if (canPullOver(target))
    {
      hint(input::Action::Traffic, "Pull over " + persona::name(target));
      trafficHint = true;
    }
  }
  else if (target.valid() && !pursuit::involves(target) && game::distTo(target) < 20.f)
  {
    if (input::contextHeld())
      return; // the command panel is showing
    // The panel opens within 20 m (handleContext): no hint for someone it wouldn't open for.
    const std::string hold = input::holdLabel();
    if (!hold.empty())
      g_prompts.push_back({hold, "Commands: " + persona::name(target)});
  }
  const Ped driver = contacts::stoppedDriverNear(25.f);
  bool moving = false;
  const Ped loud = contacts::loudspeakerTarget(&moving);
  if (contacts::copying())
    hint(input::Action::Traffic, "Stop right there");
  else if (!trafficHint && game::inVehicle(self) && loud.valid())
    hint(input::Action::Traffic, moving ? "Traffic stop: tell them to stop there" : "Traffic stop: loudspeaker");
  else if (!trafficHint && driver.valid() && driver != target)
    hint(input::Action::Traffic, "Traffic stop");
  if (mdt::usable())
  {
    const bool keys = input::device() == input::Device::Keyboard;
    const std::string how = !keys ? mdt::padName() : mdt::key() ? input::keyName(mdt::key()) : std::string();
    if (!how.empty())
      g_prompts.push_back({how, "MDT"});
  }
  Vehicle car;
  if (!(contacts::custodyCount() > 0 && duty::canBook()) && contacts::vehicleToSearch(&car).valid())
    hint(input::Action::Menu, "Police menu: search the vehicle");
}

void addHints(double now)
{
  static double s_next = 0;
  static bool s_held = false;
  const bool held = input::contextHeld();
  if (!duty::showPrompts || ui::isOpen() || !duty::on())
  {
    g_prompts.clear();
    s_next = 0;
    return;
  }
  if (now >= s_next || held != s_held)
  {
    s_next = now + 0.15;
    s_held = held;
    g_prompts.clear();
    findHints();
  }
  for (const auto& p : g_prompts)
    ui::hintRaw(p.first, p.second);
}

hud::Status g_lastStatus;
double g_lastStatusAt = -100;

// The status bar along the top (hud.cpp): who you are, what you're doing, the call or chase, your shift.
void findStatus()
{
  hud::Status s;
  s.unit = duty::shortName(duty::department());
  s.callsign = radio::callsign();
  s.shift = duty::shiftTime();
  s.custody = contacts::custodyCount();
  s.backup = backup::count();
  const Vector3 here = game::pos(game::me());
  uint32_t color = 0;
  const std::string chase = pursuit::hudLine(&color);
  std::string title, where;
  float dist = 0.f;
  bool code3 = false;
  const int call = callouts::status(&title, &dist, &where, &code3);
  std::string chaseTitle, chaseDetail;
  if (affairs::statusLine(&s.title, &s.where))
    s.state = hud::State::Busy;
  else if (!chase.empty() && pursuit::status(&chaseTitle, &chaseDetail))
  {
    s.state = hud::State::Pursuit;
    s.title = chaseTitle + "  \xC2\xB7  " + radio::district(here);
    s.where = chaseDetail;
  }
  else if (callouts::in1099())
  {
    // 10-99 until you say 10-8 (the radio page).
    s.state = hud::State::Emergency;
    s.title = "Shots fired: officer needs assistance";
    s.where = radio::district(here) + "  \xC2\xB7  go 10-8 from the radio page when it's over";
  }
  else if (call == 1)
  {
    s.state = hud::State::Dispatch;
    s.title = title;
    s.where = core::fmt("%s  \xC2\xB7  %s", where.c_str(), core::distance(dist).c_str());
    s.key = input::prompt(input::Action::Radio);
    s.code3 = code3;
  }
  else if (call >= 2)
  {
    s.state = call == 3 ? hud::State::OnScene : hud::State::EnRoute;
    s.title = title;
    s.where = core::fmt("%s  \xC2\xB7  %s", where.c_str(), core::distance(dist).c_str());
    s.code3 = code3;
    if (callouts::wrappingUp())
    {
      // The suspects are dealt with: what's left is to find out what happened.
      Vector3 scene;
      s.state = hud::State::OnScene;
      s.code3 = false;
      s.where = "Case still open";
      if (cases::wayBack(&scene))
        s.where += "  \xC2\xB7  scene " + core::distance(game::dist2d(scene, game::pos(game::me())));
    }
  }
  else if (bool traffic = false; contacts::stoppedCount(&traffic) > 0)
  {
    // 10-11 on a traffic stop; a felony stop or someone detained on foot otherwise. Dispatch holds your calls.
    s.state = hud::State::TrafficStop;
    const Ped driver = contacts::stoppedDriverNear(150.f);
    if (driver.valid() && contacts::highRisk(driver))
      s.title = "Felony stop: " + persona::name(driver);
    else if (traffic)
      s.title = driver.valid() ? "Traffic stop: " + persona::name(driver) : std::string("Traffic stop");
    else
    {
      const Ped who = contacts::voiceTarget();
      s.title = who.valid() && contacts::isStopped(who) ? "Detained: " + persona::name(who) : std::string("Person detained");
    }
    s.where = radio::district(here) + "  \xC2\xB7  calls held";
  }
  else if (contacts::custodyCount() > 0 && !transport::allTaken())
  {
    // 10-15: prisoners in custody (the hint line says where to book them).
    s.state = hud::State::Custody;
    s.title = contacts::custodyCount() == 1 ? std::string("Prisoner in custody")
                                            : core::fmt("%d prisoners in custody", contacts::custodyCount());
    s.where = radio::district(here) + "  \xC2\xB7  calls held";
  }
  else if (callouts::busy())
  {
    s.state = hud::State::Busy;
    s.title = "Busy: dispatch is holding your calls";
    s.where = radio::district(here);
  }
  else
  {
    s.state = hud::State::Patrol;
    s.title = "Patrolling " + radio::district(here);
    s.where = "Available for calls";
  }
  const std::string signing = codefour::hudLine();
  const std::string testing = !signing.empty() ? signing : mimic::active() ? mimic::hudLine() : sobriety::hudLine();
  const std::string trans = transport::hudLine(), towing = tow::hudLine(),
                    coronerLine = coroner::hudLine(), fireLine = fire::hudLine();
  if (!testing.empty())
    s.hint = testing, s.hintColor = ui::kAmber;
  else if (s.custody && !transport::allTaken())
  {
    const std::string coming = booking::hudLine();
    s.hint = !coming.empty() ? coming
             : duty::canBook() ? core::fmt("At the station: book your suspects in the menu (%s)",
                                         input::prompt(input::Action::Menu).c_str())
                             : core::fmt("Take your suspects to %s (%s) or call a transport",
                                         duty::stationName().c_str(), duty::stationDistance().c_str());
    s.hintColor = duty::canBook() ? ui::kGreen : ui::kAmber;
  }
  else if (!trans.empty())
    s.hint = trans, s.hintColor = ui::kGrey;
  else if (!towing.empty())
    s.hint = towing, s.hintColor = ui::kGrey;
  else if (!coronerLine.empty())
    s.hint = coronerLine, s.hintColor = ui::kGrey;
  else if (!fireLine.empty())
    s.hint = fireLine, s.hintColor = ui::kAmber;
  else if (std::string crime; ambient::status(&crime))
    s.hint = crime, s.hintColor = ui::kAmber;
  g_lastStatus = s;
  g_lastStatusAt = core::now();
}

// Worked out seven times a second, drawn every frame.
void drawStatusBar()
{
  if (core::now() - g_lastStatusAt >= 0.15)
    findStatus();
  if (!mdt::up())
    return hud::statusBar(g_lastStatus);
  // The MDT has it all on its own screen.
  mdt::Header h;
  h.unit = g_lastStatus.unit;
  h.department = duty::jurisdiction();
  h.callsign = g_lastStatus.callsign;
  h.shift = g_lastStatus.shift;
  h.state = hud::stateName(g_lastStatus.state);
  h.color = hud::stateColor(g_lastStatus.state);
  mdt::setHeader(h);
}

void drawHud()
{
  if (duty::on())
    drawStatusBar();
}

// While the main script waits for the game (a model loading, people or a car being made, the way to the station): the
// HUD stays up, as it last was, and an open menu keeps the keys. Nothing of the modules is asked here: one of them is
// in the middle of its work.
bool g_drawn = false;    // the main script drew this frame
int g_keptFrames = 0;    // frames the second fiber drew in its place (the perf line says how many)

void drawWaiting()
{
  ui::keepFromGame();
  if (shiftscreen::up())
    shiftscreen::redraw();
  else if (repair::up())
    repair::redraw();
  else if (mdt::up())
    mdt::redraw();
  else if (duty::on() && core::now() - g_lastStatusAt < 30.0)
  {
    hud::statusBar(g_lastStatus);
    drawPlates();
  }
  hud::draw(core::now());
  if (!ui::isOpen() && !repair::up())
    ui::drawHints();
  g_drawn = true;
}

// Started with the game (auto_start=1, the default), or by typing lpdfr in the ViceHook console (` key).
// ViceHook writes every console line to ViceConsole.log, which is read here.
bool g_active = false;
bool g_running = false; // the player is in the world and the modules are loaded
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
  radio::clearLater();
  shutdownWorld();
  uniform::takeOff();
  ui::close();
}

// `lpdfr reload`: every module reads its part of lpdfr.ini again.
void reloadSettings()
{
  thirdeye::load();
  core::reloadUnits();
  lang::load();
  duty::load();
  partner::load();
  k9partner::load();
  motorpool::load();
  callouts::load();
  radar::reload();
  platereader::reload();
  voice::reload();
  lightbar::reload();
  holster::reload();
  shouldermic::reload();
  mdt::reload();
  shiftscreen::reload();
  booking::reload();
  scene::reload();
  wash::reload();
  fleet::reload();
  coroner::reload();
  arrestscene::reload();
  sobriety::reload();
  escort::reload();
  airlight::reload();
  codefour::reload();
}

// Before Insert's reload: the game is put back as it was, since the copy that comes next knows nothing of this
// one's shift (it left story missions off, no wanted level, and every unit and prisoner standing where they were).
// The uniform stays on: the next copy picks it up (changing back waits, which can't be done here).
void beforeReload()
{
  if (!g_running || !owner())
    return;
  g_running = false;
  core::log("reload: the shift and everything LPDFR made is put away");
  radio::clearLater();
  shutdownWorld();
  ui::close();
  core::flushLog(true);
}

// What the binding just made clashes with, or that the key can't be used.
void bindingNotices()
{
  const std::string refused = input::captureRefused();
  if (!refused.empty())
    core::notify("%s is used in the menus: press another key.", refused.c_str());
  if (!input::captureFinished())
    return;
  duty::save();
  core::Ini ini;
  ini.load(core::iniPath());
  const std::string clash = input::capturedClash(ini);
  if (clash.empty())
    core::notify("Binding saved.");
  else
    core::notify("Binding saved, but it's also used for: %s.", clash.c_str());
}

void scriptMain()
{
  api::bindScript();
  thirdeye::setSource(thirdEyeCommands);
  game::setFrameHook(drawWaiting);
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

  double lastTick = 0;
  bool stopped = false;
  bool menuWasOpen = false;
  for (;;)
  {
    if (!owner())
    {
      if (g_running)
      {
        core::log("another LPDFR copy took over: this copy stops");
        shutdownWorld();
        ui::close();
        g_running = false;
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
            if (g_running)
              stopWorld();
            stopped = g_running;
            g_running = false;
            showNotification("LPDFR stopped. Type lpdfr in the console to start it again.");
          }
          g_active = false;
        }
        else if (cmd == "lpdfr reload" && g_running)
        {
          reloadSettings();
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
      // Stopped with `lpdfr off`: Discord goes on saying you're off duty, not what you did last on shift.
      if (stopped && game::exists(game::me()))
        discord::tick(t);
      WAIT(0);
      continue;
    }
    if (!g_running)
    {
      // Wait for the player to be in the world (story mode loaded).
      if (!game::exists(game::me()))
      {
        WAIT(250);
        continue;
      }
      g_running = true;
      stopped = false;
      game::removeLeftoverBlips();
      lang::load();
      thirdeye::load();
      duty::load();
      partner::load();
      k9partner::load();
      motorpool::load();
      callouts::load();
      ui::open({"Main", buildRoot});
      ui::close();
      setMdtTabs();
      core::log("v%s ready (game %u, ViceHook %06X): %s opens the menu", MOD_VERSION, getGameVersion(),
                getHookVersion(), input::keyName(input::key(input::Action::Menu)).c_str());
      core::notify("%s %s ready. %s (keyboard) or %s (controller) opens the police menu.", MOD_NAME, MOD_VERSION,
                   input::keyName(input::key(input::Action::Menu)).c_str(),
                   input::padName(input::Action::Menu).c_str());
    }

    const double now = core::now();
    // Keys pressed before LPDFR ran, or while it waited for the game, are dropped: they'd open the menu by themselves.
    if (now - lastTick > 0.5)
      input::reset();
    lastTick = now;
    input::setBlockWhileHeld(duty::on() && !scene::fistfight()); // (in a fist fight the buttons are the game's)
    input::tick(now, ui::isOpen());
    bindingNotices();
    Perf::frameStart();
    PERF("third eye", thirdeye::tick(now));
    if (game::exists(game::me()))
    {
      PERF("offroad", offroad::tick(now));
      PERF("lightbar", lightbar::tick(now));
      PERF("uniform", uniform::tick(now));
      PERF("duty", duty::tick(now));
      PERF("motorpool", motorpool::tick(now));
      PERF("on foot", onfoot::tick(now));
      PERF("escort", escort::tick(now)); // (before the arrests: whoever is held is let go of when one begins)
      PERF("arrest", arrestscene::tick(now));
      PERF("sobriety", sobriety::tick(now));
      PERF("contacts", contacts::tick(now));
      PERF("api", api::tick(now));
      PERF("callouts", callouts::tick(now));
      PERF("pursuit", pursuit::tick(now));
      PERF("transport", transport::tick(now));
      PERF("coroner", coroner::tick(now));
      PERF("fire", fire::tick(now));
      PERF("tow", tow::tick(now));
      PERF("holster", holster::tick(now));
      PERF("shouldermic", shouldermic::tick(now));
      PERF("aimlight", weaponparts::aimTick(now));
      PERF("radar", radar::tick(now));
      PERF("plates", platereader::tick(now));
      PERF("scene", scene::tick(now));
      PERF("voice", voice::tick(now));
      PERF("fleet", fleet::upkeep(now));
      PERF("elights", elights::tick(now));
      PERF("wash", wash::tick(now));
      PERF("vparts", vparts::tick());
      PERF("backup", backup::tick(now));
      PERF("discord", discord::tick(now));
      PERF("update", update::tick(now));
      PERF("lang", lang::tick(now));
      playing::tick();
      PERF("court", court::tick(now));
      PERF("criminals", criminals::tick(now));
      PERF("dispatch", dispatch::tick(now));
      PERF("career", career::tick(now));
      PERF("witness", witness::tick(now));
      PERF("town", town::tick(now));
      PERF("street", street::tick(now));
      PERF("ambient", ambient::tick(now));
      drivetest::tick(now);
      PERF("tactics", tactics::tick(now));
      PERF("k9", k9::tick(now));
      PERF("partner", partner::tick(now));
      PERF("k9 partner", k9partner::tick(now));
      PERF("code four", codefour::tick(now));
      // (With dispatch_incidents on, what you hear about other units is real: no made-up chatter on top.)
      PERF("chatter", radio::chatterTick(now, duty::on() && !dispatch::enabled(),
                                         callouts::active() || pursuit::active() || callouts::pending() ||
                                             contacts::stoppedCount() > 0 || contacts::custodyCount() > 0 ||
                                             voice::transmitting()));
      PERF("context", handleContext());
      if (!repair::up()) // (the window is dark)
        PERF("keys", handleKeys());
      PERF("hints", addHints(now));
      PERF("keeplights", keepLightBar(now));
    }
    PERF("radio", radio::tick(now));
    if (game::exists(game::me()) && !ui::isOpen() && !shiftscreen::up() && !repair::up())
      PERF("marker", drawTargetMarker(now));
    PERF("start", shiftscreen::tick(now));
    PERF("repair", repair::tick(now));
    PERF("mdt", mdt::tick(now));
    PERF("ui", ui::tick(now));
    thirdeye::draw();
    mdt::after();
    shiftscreen::after();
    repair::after();
    if (menuWasOpen && !ui::isOpen())
      fleet::clearPreview();
    menuWasOpen = ui::isOpen();
    if (!repair::up())
      PERF("hud", drawHud());
    PERF("hudDraw", hud::draw(now));
    if (!repair::up())
      PERF("hintsDraw", ui::drawHints());
    g_drawn = true;
    Perf::frameEnd(now);
    WAIT(0);
  }
}
}

// Beside the main script: a frame it didn't get to draw (it is inside a ViceHook call that waits for the game to make
// somebody, at a scene or for a tow truck) is drawn here, or the whole HUD blinked off until it was done.
void hudKeeper()
{
  Perf::g_kept = &g_keptFrames;
  for (;;)
  {
    if (!g_drawn && g_running && g_active && owner() && game::exists(game::me()))
    {
      drawWaiting();
      ++g_keptFrames;
    }
    g_drawn = false;
    WAIT(0);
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
    // ViceHook 0.11.0+: a second fiber, for making units without the main script (and the HUD it draws) waiting.
    if (auto more = reinterpret_cast<void (*)(HMODULE, void (*)())>(
            GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "scriptRegisterAdditionalThread")))
    {
      more(module, fleet::builderMain);
      more(module, hudKeeper);
    }
    // ViceHook 0.10.0+: a handler run just before a reload, outside the loader lock.
    if (auto reg = reinterpret_cast<void (*)(HMODULE, void (*)())>(
            GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "unloadHandlerRegister")))
      reg(module, [] {
        api::unloadPlugins(); // LPDFR's plugins first: they may still call LPDFR as they go
        // Inside the game's frame: tell the threads to stop, never wait for them (each holds a reference to this
        // module and lets go of it as its very last step, so nothing is unmapped under them).
        radio::shutdown(false);
        voice::shutdown(false);
        discord::shutdown(false);
        update::shutdown(false);
        playing::shutdown();
        beforeReload(); // after the radio is stopped: signing off starts no sound or download
      });
    keyboardHandlerRegister(input::onKeyboard);
    loaderNote(module, "loaded");
    break;
  case DLL_PROCESS_DETACH:
    loaderNote(module, "unloading");
    radio::shutdown(reserved != nullptr);
    voice::shutdown(false);
    discord::shutdown(false);
    update::shutdown(false);
    playing::shutdown();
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
