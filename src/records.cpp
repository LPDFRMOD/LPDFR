// People and plates you ran: the people and vehicles you ran this session, newest first.
#include "police.h"

namespace records
{
namespace
{
struct Entry
{
  // What makes two checks the same record: the person or the car itself (its plate or handle), not the name on
  // it (two cars of one owner, or two people of one name, would replace each other).
  std::string key;
  std::string title, value, detail;
  bool flagged = false;
  double at = 0;
};
std::vector<Entry> g_entries;
constexpr size_t kMax = 30;

void add(Entry e)
{
  e.at = core::now();
  for (auto it = g_entries.begin(); it != g_entries.end(); ++it)
    if (it->key == e.key)
    {
      g_entries.erase(it);
      break;
    }
  g_entries.insert(g_entries.begin(), e);
  if (g_entries.size() > kMax)
    g_entries.pop_back();
}

std::string handleKey(const char* kind, const Entity& e)
{
  return core::fmt("%s:%llx:%llx", kind, (unsigned long long)e.a, (unsigned long long)e.b);
}

std::string upper(const std::string& s, bool lettersOnly)
{
  std::string out;
  for (char c : s)
    if (!lettersOnly || std::isalnum(static_cast<unsigned char>(c)))
      out += char(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

bool about(const std::string& key, std::string* value, std::string* detail, bool* flagged)
{
  for (const Entry& e : g_entries)
    if (e.key == key)
    {
      *value = e.value, *detail = e.detail, *flagged = e.flagged;
      return true;
    }
  return false;
}

std::string ago(double at)
{
  const int s = int(core::now() - at);
  return s < 60 ? core::fmt("%ds ago", s) : core::fmt("%dm ago", s / 60);
}
}

void addPerson(const Ped& p)
{
  const persona::Record r = persona::of(p);
  Entry e;
  e.key = handleKey("ped", p);
  e.title = "Person: " + r.first + " " + r.last;
  // Any license that isn't valid (suspended, expired or none at all) is worth a second look.
  e.flagged = !r.warrant.empty() || r.license != "Valid";
  e.value = !r.warrant.empty() ? "WANTED" : r.license != "Valid" ? "License " + r.license : "Clear";
  e.detail = core::fmt("Born %02d/%02d/%d (age %d). License: %s. Prior arrests: %d. ", r.month, r.day, r.year, r.age,
                       r.license.c_str(), r.priorArrests) +
             (r.warrant.empty() ? std::string("No warrants.") : "Warrant: " + r.warrant + ".");
  add(e);
}

void addVehicle(const Vehicle& v, const Ped& driver)
{
  addVehicleRecord(persona::vehicle(v, driver), v);
}

void addVehicleRecord(const persona::VehicleRecord& r, const Vehicle& v, const std::string& plate)
{
  Entry e;
  // The car itself (two cars in the game can carry the same plate), else its plate; the owner's name only as a last resort.
  e.key = v.valid() ? handleKey("veh", v) : !plate.empty() ? "plate:" + plate : "owner:" + r.owner;
  e.title = plate.empty() ? "Vehicle of " + r.owner : "Plate " + plate + " (" + r.owner + ")";
  e.flagged = r.stolen || !r.ownerWanted.empty() || r.registration != "Valid" || r.insurance != "Insured";
  e.value = r.stolen ? "STOLEN" : !r.ownerWanted.empty() ? "WANTED OWNER" : r.registration != "Valid" ? r.registration : r.insurance != "Insured" ? "Uninsured" : "Clear";
  e.detail = (plate.empty() ? std::string() : "Plate: " + plate + ". ") + "Owner: " + r.owner + ". Registration: " + r.registration + ". " + r.insurance + "." +
             (r.stolen ? " REPORTED STOLEN." : "") + (r.ownerWanted.empty() ? std::string() : " Owner wanted: " + r.ownerWanted + ".");
  add(e);
}

bool matches(const std::string& name, const std::string& typed)
{
  const std::string all = upper(typed, true);
  if (all.empty() || upper(name, true).find(all) != std::string::npos)
    return true;
  // Or every word of it, in any order ("SMITH J" finds John Smith).
  const std::string in = upper(name, false);
  std::string word;
  for (char c : upper(typed, false) + " ")
    if (c != ' ')
      word += c;
    else
    {
      if (!word.empty() && in.find(word) == std::string::npos)
        return false;
      word.clear();
    }
  return true;
}

int rows(ui::Items& items, const std::string& heading, const std::string& typed, bool people)
{
  int n = 0;
  for (const Entry& e : g_entries)
  {
    const bool person = e.title.rfind("Person: ", 0) == 0;
    const std::string name = person ? e.title.substr(8) : e.title.rfind("Plate ", 0) == 0 ? e.title.substr(6) : e.title;
    if (person != people || !matches(name, typed))
      continue;
    if (!n++)
      items.push_back(ui::section(heading));
    const std::string value = e.value;
    const double at = e.at;
    items.push_back(ui::colored(ui::info(name, [value, at] { return value + "  " + ago(at); }, e.detail), e.flagged ? ui::kAmber : 0u));
  }
  return n;
}

bool person(const Ped& p, std::string* value, std::string* detail, bool* flagged)
{
  return about(handleKey("ped", p), value, detail, flagged);
}

bool car(const Vehicle& v, std::string* value, std::string* detail, bool* flagged)
{
  return about(handleKey("veh", v), value, detail, flagged);
}

void open()
{
  ui::push({"People and plates you ran", [](ui::Items& items) {
              if (g_entries.empty())
              {
                items.push_back(ui::info("No checks yet", [] {
                  return std::string();
                }, "Ask people for ID or run a vehicle's registration: the results are kept here."));
                return;
              }
              for (const Entry& e : g_entries)
              {
                const std::string value = e.value;
                const double at = e.at;
                items.push_back(ui::colored(ui::info(
                                                e.title,
                                                [value, at] {
                                                  return value + "  " + ago(at);
                                                },
                                                e.detail),
                                            e.flagged ? ui::kAmber : 0u));
              }
            }});
}
}
