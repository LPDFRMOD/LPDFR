// The MDT's own pages: people and plates, both with a box to type in.
#include "mdt.h"
#include "police.h"
#include "radio.h"

namespace mdt
{
namespace
{
std::string g_name, g_plate;

std::string nothing()
{
  return std::string();
}

// Where a car is from yours.
std::string whereIs(const Vehicle& v)
{
  const Vector3 me = game::pos(game::me()), at = game::pos(v);
  const float h = game::heading(game::me()) * 0.0174533f, fx = -std::sin(h), fy = std::cos(h);
  const float dx = at.x - me.x, dy = at.y - me.y, ahead = dx * fx + dy * fy, right = dx * fy - dy * fx;
  const char* const way = std::fabs(ahead) >= std::fabs(right) ? (ahead >= 0.f ? "ahead" : "behind") : right >= 0.f ? "right" : "left";
  return core::distance(game::distTo(v)) + " " + way;
}

// The cars around you, looked for again every second or so.
struct Seen
{
  Vehicle car;
  std::string plate;
  float distance = 0.f;
};
const std::vector<Seen>& carsAround()
{
  static std::vector<Seen> s_cars;
  static double s_next = 0;
  const double now = core::now();
  if (now < s_next)
    return s_cars;
  s_next = now + 1.0;
  s_cars.clear();
  const Vehicle mine = game::vehicleOf(game::me());
  for (const Vehicle& v : game::nearbyVehicles(60.f, 40))
    if (game::exists(v) && v != mine && !lightbar::policeCar(v))
      s_cars.push_back({v, contacts::plateOf(v), game::distTo(v)});
  std::sort(s_cars.begin(), s_cars.end(), [](const Seen& a, const Seen& b) { return a.distance < b.distance; });
  if (s_cars.size() > 14)
    s_cars.resize(14);
  return s_cars;
}

// Letters and digits only: "abc1de" finds ABC 1DE.
std::string squeezed(const std::string& s)
{
  std::string out;
  for (char c : s)
    if (std::isalnum(static_cast<unsigned char>(c)))
      out += char(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

void people(ui::Items& items)
{
  items.push_back(ui::field("Name", &g_name, "Type a first or last name",
                            "Everyone you've run, stopped or arrested, the BOLOs and the criminal files. The list follows as "
                            "you type; Backspace takes a letter off.",
                            [] { radio::sfx(radio::Sfx::Select); }));
  int found = 0;
  bool heading = false;
  for (const Ped& p : contacts::withYou())
  {
    const std::string name = persona::name(p);
    if (!records::matches(name, g_name))
      continue;
    if (!heading)
      items.push_back(ui::section("With you now")), heading = true;
    ++found;
    const bool known = persona::identified(p);
    ui::Item it = ui::action(name,
                             known ? "Run them and see what's on file: their license, warrants and arrests. Everything else you can "
                                     "do with them is under Commands."
                                   : "You don't know who this is yet: ask for their ID.",
                             [p, name, known] {
                               ui::push({name, [p, known](ui::Items& rows) {
                                           if (!game::exists(p))
                                           {
                                             rows.push_back(ui::info("They're gone", nothing));
                                             return;
                                           }
                                           std::string value, about;
                                           bool flagged = false;
                                           if (records::person(p, &value, &about, &flagged))
                                             rows.push_back(ui::colored(ui::info("On file", [value] { return value; }, about),
                                                                        flagged ? ui::kAmber : ui::kGreen));
                                           if (persona::identified(p))
                                             rows.push_back(ui::action("Run their name", "License, warrants and prior arrests, from the "
                                                                                         "state's files, without the radio.",
                                                                       [p] { contacts::runOnScreen(p); }));
                                           rows.push_back(ui::link("Commands", known ? "Everything you can do with them."
                                                                                     : "Ask for their ID and everything else you can do.",
                                                                   [p] { contacts::openFor(p); }));
                                         }});
                             });
    const std::string status = contacts::status(p);
    it.value = [status] { return status; };
    items.push_back(it);
  }
  found += records::rows(items, "Checked this shift", g_name, true);
  found += criminals::rows(items, "Criminal files", g_name);
  if (!found)
    items.push_back(ui::info(g_name.empty() ? "No one yet" : "No record of " + g_name, nothing,
                             g_name.empty() ? "People you run or arrest are listed here." : "Nobody by that name on file."));
}

void plates(ui::Items& items)
{
  items.push_back(ui::field("Plate", &g_plate, "Type a plate, or part of one",
                            "The cars around you and the ones you've run. The list follows as you type; Backspace takes a "
                            "letter off.",
                            [] { radio::sfx(radio::Sfx::Select); }));
  const std::string want = squeezed(g_plate);
  bool heading = false;
  int found = 0;
  for (const Seen& s : carsAround())
  {
    if (!game::exists(s.car) || squeezed(s.plate).find(want) == std::string::npos)
      continue;
    if (!heading)
      items.push_back(ui::section("Around you")), heading = true;
    ++found;
    const Vehicle v = s.car;
    std::string value, about;
    bool flagged = false;
    const bool run = records::plate(s.plate, &value, &about, &flagged) || platereader::known(v, &value, &about, &flagged);
    ui::Item it = ui::action(s.plate, run ? about : "Select it to run the plate: its owner, registration, insurance, and whether it's stolen.",
                             [v] { contacts::runPlateOnScreen(v); });
    const Ped owner = contacts::ownerOf(v);
    const std::string stopped = owner.valid() ? "stopped, " : "";
    it.value = [run, value, stopped, v] { return (run ? value + "  " : std::string()) + stopped + whereIs(v); };
    if (run)
      it.color = flagged ? (value == "STOLEN" || value == "WANTED OWNER" ? ui::kRed : ui::kAmber) : ui::kGreen;
    items.push_back(it);
  }
  found += platereader::rows(items, [&want](const std::string& plate) { return squeezed(plate).find(want) != std::string::npos; });
  found += records::rows(items, "Run this shift", g_plate, false);
  if (!found)
    items.push_back(ui::info(g_plate.empty() ? "No cars around" : "No match for " + g_plate, nothing,
                             g_plate.empty() ? "Cars within 200 feet or so are listed here." : "None of the cars around you, and none you've run."));
}
} // namespace

void openPeople()
{
  g_name.clear();
  ui::push({"People", people});
}

void openPlates()
{
  g_plate.clear();
  ui::push({"Plates", plates});
}
} // namespace mdt
