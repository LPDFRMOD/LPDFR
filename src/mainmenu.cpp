// The police menu. Its first page has what's going on right now on top (a call, a chase, somebody in front of you, prisoners)
// and under that the same categories in the same order, always: hands learn them. Everything LPDFR's modules put in the menu
// has one place in here; what's urgent stands on the first page as well (Item::now, ui::worth).

#include "mainmenu.h"

#include "affairs.h"
#include "api.h"
#include "bare.h"
#include "clearway.h"
#include "codefour.h"
#include "drivetest.h"
#include "evidence.h"
#include "evidencepages.h"
#include "evidencescene.h"
#include "fleet.h"
#include "lang.h"
#include "mdt.h"
#include "navrules.h"
#include "outside.h"
#include "police.h"
#include "radio.h"
#include "repair.h"
#include "wraith.h"
#include "xpbar.h"

namespace transport
{
// (transport.cpp) TRUE while the unit that is coming can still be sent back: nobody is in its car yet.
bool canCancel();
void cancel();
}

namespace mainmenu
{
namespace
{
using careerrules::Kit;
using ui::Keep;

std::string nothing()
{
  return std::string();
}

// Rows with a heading over them, if there are any.
void under(ui::Items& items, const char* heading, const std::function<void(ui::Items&)>& add)
{
  ui::Items rows;
  add(rows);
  if (rows.empty())
    return;
  items.push_back(ui::section(heading));
  for (ui::Item& it : rows)
    items.push_back(std::move(it));
}

// A page of its own, with its row: the row is called what the page is.
ui::Item to(const ui::Page& page, const std::string& desc, const std::function<std::string()>& value = nothing)
{
  return ui::link(page.title, desc, value, [page] { ui::push(page); });
}

// ---- Who you have ----
void addCustody(ui::Items& items)
{
  const std::vector<Ped> list = contacts::custody();
  if (list.empty())
    items.push_back(ui::info("Nobody is in custody", nothing, "The people you arrest are listed here until they're booked."));
  for (const Ped& p : list)
  {
    const std::string status = contacts::status(p);
    items.push_back(ui::link(persona::name(p), "Their charges, and everything else you can do with them.", [status] { return status; },
                             [p] { contacts::openFor(p); }));
  }
}

void addBookAll(ui::Items& items)
{
  if (contacts::custodyCount() == 0 || !duty::canBook())
    return;
  items.push_back(ui::colored(ui::action(core::fmt("Book all suspects (%d)", contacts::custodyCount()),
                                         "Hand everyone in custody over at the station.", [] { contacts::bookAll(); }),
                              ui::kGreen));
  items.back().now = ui::worth::kBook;
}

// The person in front of you, the driver you pulled over and a car you may look through.
void addPeople(ui::Items& items)
{
  if (const Ped owner = contacts::vehicleToSearch(nullptr); owner.valid())
  {
    items.push_back(ui::colored(ui::action("Search the vehicle", "Look through " + persona::name(owner) + "'s car and the trunk.",
                                           [] { contacts::searchVehicleHere(); }),
                                ui::kAmber));
    items.back().now = ui::worth::kSearch;
  }
  const Ped target = contacts::interactionTarget();
  if (target.valid())
  {
    items.push_back(ui::link(core::fmt("Interact: %s", persona::name(target).c_str()),
                             game::inVehicle(target) ? "The driver in front of you." : "The person you are aiming at or facing.",
                             [target] { contacts::openFor(target); }));
    items.back().now = ui::worth::kInteract;
  }
  const Ped driver = contacts::stoppedDriverNear(60.f);
  if (driver.valid() && driver != target)
  {
    items.push_back(ui::link(core::fmt("Traffic stop: %s", persona::name(driver).c_str()), "The driver you pulled over.",
                             [driver] { contacts::openFor(driver); }));
    items.back().now = ui::worth::kDriver;
  }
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

// The keys of the features that have their own, as they are now: changed in lpdfr.ini (and read again after `lpdfr reload`).
bool g_keysRead = false, g_radarKeysRead = false;
std::string g_radarKey, g_lockKey;
void addOtherKeys(ui::Items& items)
{
  struct Other
  {
    const char* label;
    std::string keys, desc;
  };
  static std::vector<Other> s_all;
  static std::string s_pad; // the pad's names in it (a PlayStation pad has its own)
  const std::string pad = input::modifierName() + input::padButtonName("RS", "RS") + mdt::padName();
  if (!g_keysRead || s_pad != pad)
  {
    g_keysRead = true;
    s_pad = pad;
    core::Ini ini;
    ini.load(core::iniPath());
    // (These take a letter or a digit, the lights F1 to F12 too, all but push to talk "none"; with anything else in
    // lpdfr.ini they keep the key they come with.)
    const auto keyOf = [&](const char* name, const char* def, bool none = true, bool f = false) {
      const std::string s = ini.get(name, def);
      const int vk = input::parseKey(s);
      const bool good = s.size() == 1 || (none && vk == 0) || (f && vk >= VK_F1 && vk <= VK_F12);
      return input::keyName(good && vk >= 0 ? vk : input::parseKey(def));
    };
    const auto both = [](const std::string& key, const std::string& button) {
      return button.empty() ? key : key.empty() || key == "none" ? button : key + "  /  " + button;
    };
    const std::string lt = input::modifierName();
    s_all.clear();
    s_all.push_back({"Commands for who you face", both("Right mouse", lt), "Hold it."});
    if (ini.geti("voice", 1) != 0)
      s_all.push_back({"Push to talk", both(keyOf("voice_key", "K", false), input::padButtonName(ini.get("voice_pad", "RS"), "RS")),
                       "Hold it and speak. Change it in lpdfr.ini: voice_key, voice_pad."});
    s_all.push_back({"MDT", both(mdt::key() ? input::keyName(mdt::key()) : std::string(), mdt::padName()),
                     "In a parked police car. Change it in lpdfr.ini: mdt_key, mdt_pad."});
    s_all.push_back({"Traffic radar", keyOf("radar_key", "J"), "While you drive; also under Your car and gear. Change it in lpdfr.ini: radar_key."});
    s_all.push_back({"Lock the radar", keyOf("radar_lock_key", "L"), "Change it in lpdfr.ini: radar_lock_key."});
    s_all.push_back({"Lights and siren off", keyOf("lightbar_off_key", "O", true, true), "Change it in lpdfr.ini: lightbar_off_key."});
  }
  items.push_back(ui::section("Also"));
  for (const Other& o : s_all)
    items.push_back(ui::info(o.label, [keys = o.keys] { return keys; }, o.desc));
}

void addControls(ui::Items& items)
{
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
  addOtherKeys(items);
  items.push_back(ui::section("In menus"));
  items.push_back(ui::info("Move", [] {
    return std::string("Up/Down, D-pad, left stick");
  }));
  items.push_back(ui::info("Select / back", [] {
    const std::string yes = input::padLabel("A"), no = input::padLabel("B");
    return yes == "A" ? std::string("Enter, A  /  Backspace, B")
                      : core::fmt("Enter, %s  /  Backspace, %s", yes.c_str(), no.c_str()); // (a PlayStation pad)
  }));
  items.push_back(ui::info("Change a value", [] {
    return std::string("Left/Right, D-pad");
  }));
  items.push_back(ui::info("The page before or after", [] {
    return core::fmt("Page Up, Page Down  /  %s, %s", input::padLabel("LB").c_str(), input::padLabel("RB").c_str());
  }, "In the police menu: from one category straight to the next, and the same in Settings. Tab goes on to the next one too."));
}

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
                                         "Get into a police car and pick Save the car I'm in."));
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
              items.push_back(ui::section("The motor pool"));
              items.push_back(ui::action(core::fmt("Use this vehicle as patrol car (%d on file)", motorpool::modelCount()),
                                         "The motor pool hands out cars of this model.", [] {
                                           motorpool::useCurrentVehicle();
                                         }));
              if (motorpool::modelCount() > 0)
                items.push_back(ui::action("Forget patrol cars", "Clear the motor pool's list of car models.", [] {
                  motorpool::forgetModels();
                }));
            }});
}

void changeUnits()
{
  core::setMetric(!core::metric());
  radar::reload(); // its limits and tolerance are in these units
}

// ---- Units and services ----
// Somebody was called: the page has done its work. (The MDT stays up.)
void doneCalling()
{
  if (!mdt::up())
    ui::close();
}

// The row that calls a transport off stands where the one that asked for it stood: it takes no press for a moment, or the
// same press made twice sent for one and called it off. (The tow truck's isn't there yet then: tow::canCancel.)
struct CallOff
{
  double since = -1.0; // it can be called off since then (-1: it can't)
  void look(bool can)
  {
    since = !can ? -1.0 : since < 0.0 ? core::now() : since;
  }
  bool ready() const
  {
    if (core::now() - since >= 2.0)
      return true;
    core::log("menu: a press on calling it off left out, it was only just asked for");
    return false;
  }
};
CallOff g_transportOut;

// A transport for your prisoners, or calling it off.
void addTransport(ui::Items& items)
{
  lookCallOff();
  if (contacts::custodyCount() > 0 && !transport::allTaken())
  {
    items.push_back(ui::action("Request a transport unit", "Another unit takes everyone in custody to jail.", [] {
      transport::call();
      doneCalling();
    }));
    items.back().now = duty::canBook() ? 0 : ui::worth::kTransport; // (at the station they're booked)
  }
  else if (transport::canCancel())
    items.push_back(ui::action("Cancel transport", "The transport unit goes back; your prisoners stay with you.", [] {
      if (g_transportOut.ready())
        radio::call("cancel that transport, I'll take them in.", [] { transport::cancel(); });
    }));
}

void addTow(ui::Items& items)
{
  if (!tow::busy())
    items.push_back(ui::action("Call a tow truck...",
                               "Pick a vehicle near you and a tow truck takes it away.",
                               [] { tow::openPicker(); }));
  else if (tow::canCancel())
    items.push_back(ui::action("Cancel the tow truck", "The vehicle stays where it is.", [] { tow::cancel(); }));
}

void addUnit(ui::Items& items, backup::Type type)
{
  static const char* const kDesc[] = {
      "A patrol car with two officers, urgent but no siren.",
      "A patrol car with two officers, lights and siren.",
      "A van of four armed tactical officers, lights and siren.",
      "A police helicopter over you, or over the suspect in a pursuit.",
      "An ambulance: treats you, your prisoners and whoever is down, and takes the badly hurt to hospital."};
  items.push_back(ui::action(backup::typeName(type), kDesc[int(type)], [type] {
    static const char* const kAsk[] = {"can I get another unit out here, code two?", "I need backup, code three!",
                                       "I need SWAT at my location.", "can I get air support over here?",
                                       "I need a medic at my location."};
    radio::call(kAsk[int(type)], [type] { backup::request(type); }, type == backup::Type::Patrol3);
    doneCalling();
  }));
}

// Everybody you can send for: what's asked for most first, what career mode hasn't opened yet last. The same on the MDT.
void addRequests(ui::Items& items)
{
  items.push_back(ui::section("Request backup"));
  addUnit(items, backup::Type::Patrol2);
  addUnit(items, backup::Type::Patrol3);
  addUnit(items, backup::Type::Ems);
  addTransport(items);
  addTow(items);
  fire::addRows(items);
  if (career::unlocked(Kit::Air) && !pursuit::active()) // (the pursuit's own rows have it)
    addUnit(items, backup::Type::Air);
  if (!k9::busy() && career::unlocked(Kit::K9))
    items.push_back(ui::action("K9 unit", "A handler and a police dog: sniffs cars you stopped for drugs, "
                                          "runs down suspects on foot.",
                               [] {
                                 radio::call("I need a K9 unit at my location.", [] { k9::request(); });
                                 doneCalling();
                               }));
  if (career::unlocked(Kit::Swat))
    addUnit(items, backup::Type::Swat);
  career::lockedRows(items, {Kit::Air, Kit::K9, Kit::Swat});
}

void addRelease(ui::Items& items)
{
  if (const int units = backup::count() + backup::emsCount(); units > 0)
    items.push_back(ui::action(core::fmt("Release units (%d)", units),
                               "Send every unit with you back to patrol.", [] {
                                 radio::call("my units can clear. Thanks, guys.", [] {
                                   codefour::sign(); // (with Air One up there: your hand says it too)
                                   backup::dismiss();
                                 });
                               }));
}

// The dog first: it's told something far more often than your partner is sent for.
void addPartners(ui::Items& items)
{
  k9partner::addRows(items);
  if (!items.empty())
    items.push_back(ui::section(k9partner::present() ? "" : "Partners"));
  if (!partner::present())
    items.push_back(ui::action("Partner", "An officer rides with you for the rest of the shift (or turn "
                                          "on Partner in Settings for every shift).",
                               [] {
                                 radio::call("can you send a partner to ride with me?",
                                             [] { partner::bring(); });
                                 doneCalling();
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
                                 doneCalling();
                               }));
  else
    career::lockedRows(items, {Kit::K9Partner});
}

// Somebody is shooting, or about to: the call for help is at hand.
bool inDanger()
{
  return !callouts::in1099() && (scene::offering() || scene::gunfight() || !scene::attackers().empty());
}

void addHelp(ui::Items& items)
{
  items.push_back(ui::action("10-99: officer needs assistance", "Shots fired: dispatch sends two units Code 3.", [] {
    ui::close();
    scene::shotsFired();
  }));
  items.back().now = inDanger() ? ui::worth::kHelp : 0;
}

void addTraffic(ui::Items& items)
{
  if (scene::trafficStopped())
  {
    items.push_back(ui::colored(ui::action(core::fmt("Open the road (%s held)", core::distance(scene::trafficRadius()).c_str()),
                                           "Let the stopped traffic drive on.",
                                           [] {
                                             radio::call("traffic's moving again.");
                                             scene::stopTraffic(false);
                                           }),
                                ui::kGreen));
    items.back().now = ui::worth::kOpenRoad;
    return;
  }
  static int s_radius = 1;
  static const float kRadii[] = {25.f, 50.f, 100.f, 150.f};
  items.push_back(ui::action("Stop all traffic",
                             "Every car that close to you stops and waits. Left and right set how far.",
                             [] { scene::stopTraffic(true, kRadii[s_radius]); }));
  items.back().value = [] { return "< " + core::distance(kRadii[s_radius]) + " >"; };
  items.back().adjust = [](int dir) { s_radius = (s_radius + dir + 4) % 4; };
}

// ---- The categories ----
std::vector<ui::Page> categoryPages();
std::vector<ui::Page> settingsPages();

ui::Page unitsPage()
{
  return {"Backup and units", [](ui::Items& items) {
            if (!duty::on())
              return items.push_back(ui::info("Go on duty to use the radio", nothing));
            // (Up from the first row comes round to the last one: the call for help is up and select, wherever it stands.)
            const bool danger = inDanger();
            if (danger)
              addHelp(items);
            pursuit::addRows(items);
            addRequests(items);
            k9::addRows(items);
            items.push_back(ui::section(""));
            addRelease(items);
            addTraffic(items);
            items.push_back(to({"Partner and K9 partner", addPartners, Keep::Open}, "The officer and the police dog who ride with you.", [] {
              return std::string(partner::present() || k9partner::present() ? "With you" : "");
            }));
            if (!danger && !callouts::in1099())
              addHelp(items);
          },
          Keep::Open, categoryPages};
}

ui::Page callsPage()
{
  return {"Calls and dispatch", [](ui::Items& items) {
            callouts::addRows(items);
            dispatch::addRows(items);
            items.push_back(ui::section(""));
            items.push_back(ui::link("Priority patrol areas", "Where the trouble keeps happening.", [] { town::open(); }));
          },
          Keep::Open, categoryPages};
}

ui::Page peoplePage()
{
  return {"People and cases", [](ui::Items& items) {
            ui::Items here;
            addPeople(here);
            if (here.empty())
              here.push_back(ui::colored(ui::info("Nobody in front of you", nothing, "Face a person, aim at them, or drive behind a car to interact."),
                                         ui::kGrey));
            for (ui::Item& it : here)
              items.push_back(std::move(it));
            if (const int n = contacts::custodyCount(); n > 0)
            {
              items.push_back(to({core::fmt("In custody (%d)", n), addCustody, Keep::No}, "Suspects you have arrested."));
              addBookAll(items);
            }
            items.push_back(ui::section("Records"));
            if (evidence::on())
              items.push_back(ui::link("Evidence", "What you have on everybody, and how strong the case is.", [] { return evidencepages::summary(); },
                                       [] { evidencepages::open(); }));
            items.push_back(ui::link("Court cases", "What happened to the people you arrested.", [] { court::open(); }));
            items.push_back(ui::link("People and plates you ran", "What dispatch had on them, this shift.", [] { records::open(); }));
            items.push_back(ui::link("BOLOs and criminal files", "Who's wanted, and the history of people you've dealt with.", [] {
              const int n = criminals::wanted();
              return n > 0 ? core::fmt("%d wanted", n) : std::string();
            }, [] { criminals::open(); }));
          },
          Keep::Open, categoryPages};
}

// The laptop, or why it isn't there.
void addMdt(ui::Items& items)
{
  const std::string key = mdt::key() ? " Keyboard: " + input::keyName(mdt::key()) + "." : std::string();
  const std::string pad = !mdt::padName().empty() ? " Controller: " + mdt::padName() + "." : std::string();
  if (!mdt::usable())
  {
    const bool moving = game::inVehicle(game::me()) && game::speed(game::vehicleOf(game::me())) > 1.f;
    items.push_back(ui::colored(ui::info("MDT", [moving] { return std::string(moving ? "stop the car" : "at the wheel only"); },
                                         mdt::whyNot() + key + pad),
                                ui::kGrey));
    return;
  }
  items.push_back(ui::action("MDT", "The computer in your car: names, plates, BOLOs, calls and units on the laptop's screen." + key + pad, [] {
    ui::close();
    mdt::open();
  }));
  items.back().now = ui::worth::kMdt;
}

// (It comes out for this, and for nothing else: a gun stays where it is.)
void addFlashlight(ui::Items& items)
{
  if (!evidencescene::lightInHand() && !evidencescene::canLight())
    return;
  items.push_back(ui::action("Flashlight", "Takes it out, or puts it away. Shine it over the ground to find evidence.", [] {
    ui::close();
    evidencescene::takeLight();
  }));
  items.back().value = [] { return std::string(evidencescene::lightInHand() ? "ON" : "OFF"); };
  if (evidencescene::left() > 0 && !evidencescene::lightOn()) // (something lies near you)
    items.back().now = ui::worth::kLight;
}

void addRadar(ui::Items& items)
{
  if (!g_radarKeysRead)
  {
    g_radarKeysRead = true;
    core::Ini ini;
    ini.load(core::iniPath());
    g_radarKey = ini.get("radar_key", "J");
    g_lockKey = ini.get("radar_lock_key", "L");
  }
  items.push_back(ui::section("Radar"));
  items.push_back(ui::action("Traffic radar",
                             "The speed of the cars ahead and behind you, with a tone over your alert speed. "
                             "Keyboard: " + g_radarKey + ".",
                             [] { radar::toggle(); }));
  items.back().value = [] { return std::string(radar::on() ? "ON" : "OFF"); };
  if (radar::on())
    items.push_back(ui::action(game::exists(radar::locked()) ? "Unlock the radar" : "Lock the front target",
                               "Freezes the speed of the car ahead in the beam (keyboard: " + g_lockKey + ").",
                               [] { radar::lock(); }));
  if (!career::unlocked(Kit::PlateReader))
    return career::lockedRows(items, {Kit::PlateReader});
  items.push_back(ui::toggle("Plate reader", &platereader::enabled,
                             "Reads the plates around you while the radar is on. A tone means a stolen car or a wanted owner.",
                             [] { platereader::saveSettings(); }));
  if (platereader::enabled)
    items.push_back(ui::toggle("Show the car it read", &platereader::tags,
                               "Shows the plate over the car. A stolen car or a wanted owner is always marked.",
                               [] { platereader::saveSettings(); }));
}

ui::Page gearPage()
{
  return {"Your car and gear", [](ui::Items& items) {
            if (duty::on())
            {
              addMdt(items);
              addFlashlight(items);
              addRadar(items);
              repair::addRows(items);
              items.push_back(ui::section(""));
              items.push_back(ui::link("Undercover cars", "Drive an unmarked car: no livery, no roof bar, the lights hidden. It's parked beside you.",
                                       [] { return duty::undercoverChoice(); }, [] { duty::openUndercover(); }));
            }
            items.push_back(ui::link("Department vehicles", "Your agency's cars, and copies you saved: your patrol car and "
                                     "units are built like them.", openVehicles));
          },
          Keep::Shift, categoryPages};
}

ui::Page careerPage()
{
  return {"Career and shift", [](ui::Items& items) {
            items.push_back(ui::link("Shift report", duty::on() ? "Arrests, citations, calls and pursuits." : "Your career statistics.", openReport));
            items.push_back(ui::link("Career", "Rank, certifications, commendations and transfers.",
                                     [] { return career::enabled() ? career::rankName() : std::string("Off"); }, [] { career::open(); }));
            if (career::enabled())
              affairs::rows(items);
          },
          Keep::Shift, categoryPages};
}

ui::Page pluginsPage()
{
  return {"Plugins", [](ui::Items& items) {
            api::addRows(items); // their own rows, under a heading that says what the page is called already
            if (!items.empty() && items[0].header)
              items.erase(items.begin());
            if (!items.empty())
              items.push_back(ui::section("On and off"));
            api::addPluginRows(items);
          },
          Keep::Shift, categoryPages};
}

// ---- Settings ----
ui::Page callSettings()
{
  return {"Calls and patrol", [](ui::Items& items) {
            items.push_back(ui::toggle("Automatic callouts", &duty::autoCallouts,
                                       "Dispatch sends you calls on its own while you are on duty.", [] {
                                         duty::save();
                                       }));
            items.push_back(ui::number("Time between callouts", &duty::calloutMinutes, 1, 30, 1, " min",
                                       "Roughly how long dispatch waits between calls.", [] {
                                         duty::save();
                                       }));
            items.push_back(ui::choice("Callout distance", {"Near", "Medium", "Far"}, &callouts::distance,
                                       core::fmt("How far away calls happen: near %s to %s, medium %s to %s, far %s to %s.",
                                                 core::distance(300.f).c_str(), core::distance(550.f).c_str(),
                                                 core::distance(550.f).c_str(), core::distance(1100.f).c_str(),
                                                 core::distance(1000.f).c_str(), core::distance(1800.f).c_str())));
            items.back().adjust = [](int dir) {
              callouts::distance = (callouts::distance + dir + 3) % 3;
              duty::save();
            };
            items.push_back(ui::toggle("Crimes on patrol", &ambient::enabled,
                                       "Things happen near you that nobody called in, like a speeder or a fight.",
                                       [] { ambient::saveSettings(); }));
            items.push_back(ui::number("Time between patrol crimes", &ambient::minutes, 1, 30, 1, " min",
                                       "Roughly how often something happens near you on patrol.",
                                       [] { ambient::saveSettings(); }));
            items.push_back(ui::toggle("No wanted level on duty", &duty::neverWantedOnDuty,
                                       "Other police leave you alone while you are on duty.", [] {
                                         duty::save();
                                       }));
            items.push_back(ui::action(core::fmt("Reload callouts.ini (%d calls)", callouts::definitionCount()),
                                       "Read mods\\lpdfr\\callouts.ini again after editing it.", [] {
                                         callouts::load();
                                         core::notify("%d callouts loaded.", callouts::definitionCount());
                                       }));
          },
          Keep::Shift, settingsPages};
}

ui::Page partnerSettings()
{
  return {"You and your partners", [](ui::Items& items) {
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
            items.push_back(ui::toggle("Partner", &partner::enabled,
                                       "An officer of your department rides with you every shift.",
                                       [] {
                                         partner::saveSettings();
                                         if (partner::enabled && duty::on() && !partner::present())
                                           partner::bring();
                                         else if (!partner::enabled && partner::present())
                                           partner::sendHome();
                                       }));
            k9partner::settingsRows(items);
          },
          Keep::Shift, settingsPages};
}

ui::Page soundSettings()
{
  return {"Sound and voice", [](ui::Items& items) {
            items.push_back(ui::toggle("Dispatcher voice", &radio::voice,
                                       "Dispatch speaks out loud over the radio.", [] {
                                         radio::resetVoice();
                                         duty::save();
                                       }));
            items.push_back(ui::toggle("Your voice", &radio::myVoice,
                                       "Your officer says your questions and your radio calls out loud.", [] {
                                         duty::save();
                                       }));
            // Voices on or off (it used to cycle three states, two of them shown as "On"). Off is ped_voices=off;
            // switching on goes back to the default, game (ped_voices=windows from lpdfr.ini also shows as on).
            items.push_back(ui::action("People talk", "Drivers, suspects and officers speak out loud. OFF: subtitles only.",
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
            const char* const chatter = "Made-up calls for other units. Only heard with dispatch_incidents=0 in lpdfr.ini: "
                                        "otherwise the other units on the radio are real.";
            if (dispatch::enabled())
              items.push_back(ui::colored(ui::info("Radio chatter", [] { return std::string("real units only"); }, chatter), ui::kGrey));
            else
              items.push_back(ui::toggle("Radio chatter", &radio::chatter, chatter, [] { duty::save(); }));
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
          },
          Keep::Shift, settingsPages};
}

ui::Page screenSettings()
{
  return {"Screen", [](ui::Items& items) {
            items.push_back(ui::action("Screen look", "Standard has the status bar, cards and panels. Bare shows only words, so you see "
                                                      "more of the street.",
                                       [] { bare::change(); }));
            items.back().value = [] { return "< " + bare::name() + " >"; };
            items.back().adjust = [](int) { bare::change(); };
            items.push_back(ui::toggle("XP bar", &xpbar::enabled,
                                       "In career mode a bar at the top of the screen fills up when you earn XP: your rank, and "
                                       "what's left to the next one.",
                                       [] { xpbar::saveSettings(); }));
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
            items.push_back(ui::action("Units", "Miles per hour and feet, or kilometers per hour and meters.",
                                       changeUnits));
            items.back().value = [] { return std::string(core::metric() ? "< KM/H >" : "< MPH >"); };
            items.back().adjust = [](int) { changeUnits(); };
            items.push_back(ui::action("Radar look", "LPDFR's own panels, or the Wraith ARS 2X known from FiveM.",
                                     [] { wraith::change(); }));
            items.back().value = [] { return "< " + wraith::name() + " >"; };
            items.back().adjust = [](int) { wraith::change(); };
            items.push_back(ui::number("Radar size", &wraith::size, wraith::kSmallest, wraith::kBiggest, 5, "%",
                                       "How big the traffic radar and the plate reader are, in either look. They show while "
                                       "you change it.",
                                       [] { radar::sizeChanged(); }));
          },
          Keep::Shift, settingsPages};
}

ui::Page controlSettings()
{
  return {"Controls", addControls, Keep::Shift, settingsPages};
}

ui::Page streetSettings()
{
  return {"Lights, traffic and stations", [](ui::Items& items) {
            items.push_back(ui::toggle("Light wash", &wash::enabled,
                                       "Red and blue light thrown onto the street around your car when its lights "
                                       "are on (adapted from VIbrant).",
                                       [] { wash::saveSettings(); }));
            items.push_back(ui::toggle("Light wash on nearby units", &wash::nearby,
                                       "The same around up to four police cars near you with their lights on.",
                                       [] { wash::saveSettings(); }));
            items.push_back(ui::toggle("Clear traffic for units", &clearway::enabled,
                                       "Takes cars out of the way of units coming to you, where you aren't looking.",
                                       [] { clearway::saveSettings(); }));
            items.push_back(ui::action(core::fmt("Add a police station here (%d)", duty::stationCount()),
                                       "Stand where the duty sergeant should be. You can go on duty and book "
                                       "suspects there.",
                                       [] {
                                         duty::addStationHere();
                                       }));
          },
          Keep::Shift, settingsPages};
}

ui::Page aboutSettings()
{
  return {"About and testing", [](ui::Items& items) {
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
            items.push_back(ui::toggle("Start with the game", &duty::autoStart,
                                       "OFF: LPDFR waits until you type lpdfr in the ViceHook console.", [] {
                                         duty::save();
                                       }));
            items.push_back(ui::section("For testing"));
            items.push_back(ui::action("Blip style test", "Shows every known blip style on the map around you.",
                                       [] {
                                         duty::blipTest();
                                       }));
            items.push_back(ui::action(drivetest::on() ? "Stop the drive test" : "Drive test",
                                       "Drives three patrol cars past you and counts how often they lose speed. Start it on "
                                       "foot beside a road; it takes about two minutes.",
                                       [] {
                                         ui::close();
                                         drivetest::toggle();
                                       }));
          },
          Keep::Shift, settingsPages};
}

std::vector<ui::Page> settingsPages()
{
  return {callSettings(), partnerSettings(), soundSettings(), screenSettings(), controlSettings(), streetSettings(), aboutSettings()};
}

// (A press opens your browser.)
void addUpdateRow(ui::Items& items)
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
}

ui::Page settingsPage()
{
  return {"Settings", [](ui::Items& items) {
            addUpdateRow(items);
            items.push_back(to(callSettings(), "How often calls come and how far away, and what happens between them.", [] {
              return duty::autoCallouts ? core::fmt("Every %d min", duty::calloutMinutes) : std::string("On request");
            }));
            items.push_back(to(partnerSettings(), "Who you play, and who rides with you."));
            items.push_back(to(soundSettings(), "Dispatch, voices, the microphone and how loud it all is.", [] {
              return radio::sounds ? core::fmt("Volume %d%%", radio::volume) : std::string("Sounds off");
            }));
            items.push_back(to(screenSettings(), "The look, prompts, units and the radar's size.", [] { return bare::name(); }));
            items.push_back(to(controlSettings(), "See and change every key and button."));
            items.push_back(to(streetSettings(), "Police lights on the street, traffic out of your units' way, and stations of your own."));
            items.push_back(ui::link("Language", "What LPDFR shows in your language, and how to make a translation yourself.",
                                     [] { return lang::current(); }, [] { lang::openPage(); }));
            items.push_back(to(aboutSettings(), "The version, who's playing, and tests to run when something looks wrong.", [] { return std::string(MOD_VERSION); }));
          },
          Keep::Shift, categoryPages};
}

// ---- The first page ----
// The categories, in the order they always have. (Off duty: the ones there's something in.)
void addCategories(ui::Items& items)
{
  if (duty::on())
  {
    items.push_back(to(unitsPage(), "Officers, medics, a transport or a tow truck, and the units with you.", [] {
      const int units = backup::count() + backup::emsCount();
      return units > 0 ? core::fmt("%d with you", units) : std::string();
    }));
    items.push_back(to(callsPage(), "The call you're on, a new one, other units who need a hand, and your status.", [] {
      return std::string(callouts::in1099()    ? "10-99"
                         : callouts::pending() ? "Call waiting"
                         : callouts::active()  ? "On a call"
                         : callouts::busy()    ? "10-6"
                         : pursuit::active()   ? "" // (nobody asks now)
                                               : "Available");
    }));
    items.push_back(to(peoplePage(), "Who's in front of you, your prisoners, evidence, court and wanted people.", [] {
      const int n = contacts::custodyCount();
      return n > 0 ? core::fmt("%d in custody", n) : std::string();
    }));
  }
  items.push_back(to(gearPage(), duty::on() ? "The MDT, radar, plate reader, repairs, ammo, health and other cars." : "The cars of your department.",
                     [] { return std::string(duty::on() && radar::on() ? "Radar on" : ""); }));
  items.push_back(to(careerPage(), "Your rank, your shift report and your file.", [] {
    return !career::enabled() ? std::string() : affairs::badge() ? std::string("Hearing") : career::rankName();
  }));
  items.push_back(to(pluginsPage(), "What your plugins add, and turning them on or off.", [] {
    const int n = api::pluginCount();
    return n > 0 ? std::to_string(n) : std::string();
  }));
  const bool newer = !update::latest().empty();
  items.push_back(to(settingsPage(), "Calls, partners, sound, the screen, controls and your language.",
                     [newer] { return std::string(newer ? "Update available" : ""); }));
  if (newer)
    items.back().color = ui::kAmber;
}

std::vector<ui::Page> categoryPages()
{
  if (!duty::on())
    return {gearPage(), careerPage(), pluginsPage(), settingsPage()};
  return {unitsPage(), callsPage(), peoplePage(), gearPage(), careerPage(), pluginsPage(), settingsPage()};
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

// The rows for what's going on at this moment, the most urgent first: as many as fit over the others.
void addNow(ui::Items& items, const ui::Items& others)
{
  ui::Items all;
  addHelp(all);
  pursuit::addRows(all);
  callouts::addRows(all);
  dispatch::addRows(all);
  k9partner::addRows(all);
  k9::addRows(all);
  addPeople(all);
  addBookAll(all);
  addTransport(all);
  addTraffic(all);
  addFlashlight(all);
  addMdt(all);
  // Asking for a call is for when nothing's going on. (Somebody in front of you is no reason to take it away: people walk by.
  // Nor is something you haven't picked up.)
  const bool busy = pursuit::active() || std::any_of(all.begin(), all.end(), [](const ui::Item& it) {
    return it.now > ui::worth::kRequest && it.now != ui::worth::kInteract && it.now != ui::worth::kDriver && it.now != ui::worth::kLight;
  });
  std::vector<int> worth;
  for (const ui::Item& it : all)
    worth.push_back(it.header || (busy && it.now == ui::worth::kRequest) ? 0 : it.now);
  ui::Items rows;
  for (const size_t i : navrules::best(worth, 4))
    rows.push_back(all[i]);
  rows.resize(size_t(ui::fits(others, rows)));
  for (ui::Item& it : rows)
    items.push_back(std::move(it));
}

// The rows you were on are kept for one shift.
void noteShift()
{
  static bool s_on = false;
  if (duty::on() != s_on)
    ui::forgetRows();
  s_on = duty::on();
}

void buildRoot(ui::Items& items)
{
  noteShift();
  if (duty::on())
  {
    ui::Items others = {ui::section("")};
    addCategories(others);
    others.push_back(ui::link("Go off duty", "End your shift and change back into your own clothes.", openGoOffDuty));
    addNow(items, others);
    if (items.empty())
      others.erase(others.begin());
    for (ui::Item& it : others)
      items.push_back(std::move(it));
    return;
  }
  items.push_back(ui::colored(ui::action("Go on duty...",
                                         "Pick your agency (" + duty::shortName(duty::jurisdiction()) +
                                             " here, or any other), your uniform and your car, and start your shift.",
                                         [] { duty::openClockIn(); }),
                              ui::kGreen));
  if (duty::atStation())
  {
    items.push_back(ui::action("Choose a uniform and go on duty", "Pick any uniform in the locker room.", [] { duty::clockIn(); }));
    career::modeRow(items, {});
  }
  items.push_back(ui::section(""));
  addCategories(items);
  items.push_back(ui::section(""));
  items.push_back(ui::info("Jurisdiction", [] { return duty::shortName(duty::jurisdiction()); },
                           "The department whose station is closest: " + duty::jurisdiction() + "."));
  items.push_back(ui::info("Unit", [] { return radio::callsign(); }, "Your callsign on the radio."));
}
} // namespace

void open()
{
  ui::open({"Main", buildRoot, ui::Keep::No, categoryPages});
}

void openUnits()
{
  noteShift();
  open();
  ui::push(unitsPage());
}

void lookCallOff()
{
  g_transportOut.look(transport::canCancel());
}

void reload()
{
  g_keysRead = g_radarKeysRead = false;
}

// The MDT's tabs (mdt.cpp): the same rows as in the menu, on the laptop in your car.
void setMdtTabs()
{
  std::vector<mdt::Tab> t;
  t.push_back({"Dispatch",
               [] {
                 ui::push({"Dispatch", [](ui::Items& items) {
                             pursuit::addRows(items);
                             callouts::addRows(items);
                             dispatch::addRows(items);
                             under(items, "Fire", fire::addRows);
                           }});
               },
               [] { return callouts::pending() ? 1 : 0; }});
  t.push_back({"People", mdt::openPeople, [] { return int(contacts::withYou().size()); }});
  t.push_back({"Plates", mdt::openPlates, nullptr});
  t.push_back({"BOLOs", [] { criminals::open(); }, [] { return criminals::wanted(); }});
  t.push_back({"Units",
               [] {
                 ui::push({"Units", [](ui::Items& items) {
                             addRequests(items);
                             k9::addRows(items);
                             under(items, "", addRelease);
                             addPartners(items);
                           }});
               },
               [] { return backup::count() + backup::emsCount(); }});
  t.push_back({"Custody",
               [] {
                 ui::push({"Custody", [](ui::Items& items) {
                             addCustody(items);
                             addBookAll(items);
                           }});
               },
               [] { return contacts::custodyCount(); }});
  t.push_back({"Evidence", [] { evidencepages::open(); }, [] { return evidencepages::badge(); }});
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
} // namespace mainmenu
