// Police computer: the people and vehicles you ran this session, newest first.
#include "police.h"

namespace records
{
namespace
{
struct Entry
{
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
    if (it->title == e.title)
    {
      g_entries.erase(it);
      break;
    }
  g_entries.insert(g_entries.begin(), e);
  if (g_entries.size() > kMax)
    g_entries.pop_back();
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
  e.title = "Person: " + r.first + " " + r.last;
  e.flagged = !r.warrant.empty() || r.license == "Suspended";
  e.value = !r.warrant.empty() ? "WANTED" : r.license != "Valid" ? "License " + r.license : "Clear";
  e.detail = core::fmt("Born %02d/%02d/%d (age %d). License: %s. Prior arrests: %d. ", r.month, r.day, r.year, r.age,
                       r.license.c_str(), r.priorArrests) +
             (r.warrant.empty() ? std::string("No warrants.") : "Warrant: " + r.warrant + ".");
  add(e);
}

void addVehicle(const Vehicle& v, const Ped& driver)
{
  addVehicleRecord(persona::vehicle(v, driver));
}

void addVehicleRecord(const persona::VehicleRecord& r)
{
  Entry e;
  e.title = "Vehicle of " + r.owner;
  e.flagged = r.stolen || r.registration != "Valid" || r.insurance != "Insured";
  e.value = r.stolen ? "STOLEN" : r.registration != "Valid" ? r.registration : r.insurance != "Insured" ? "Uninsured" : "Clear";
  e.detail = "Owner: " + r.owner + ". Registration: " + r.registration + ". " + r.insurance + "." +
             (r.stolen ? " REPORTED STOLEN." : "");
  add(e);
}

void open()
{
  ui::push({"Police computer", [](ui::Items& items) {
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
