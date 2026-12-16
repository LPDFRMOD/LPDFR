#include "police.h"

namespace persona
{
namespace
{
const char* const kFirst[] = {"Marcus",  "Elena",  "Darnell", "Sofia",   "Tyler",  "Jasmine", "Luis",   "Brianna",
                              "Kevin",   "Monica", "Andre",   "Carmen",  "Dustin", "Tamara",  "Hector", "Kayla",
                              "Raymond", "Nadia",  "Curtis",  "Gabriela", "Wade",  "Destiny", "Omar",   "Heather",
                              "Travis",  "Lucia",  "Jerome",  "Amber",   "Felix",  "Rosa",    "Brandon", "Yolanda"};
const char* const kLast[] = {"Alvarez", "Brooks",  "Castillo", "Dawson",  "Espinoza", "Fletcher", "Gomez",   "Harper",
                             "Ibarra",  "Jenkins", "Keller",   "Lozano",  "Mercer",   "Navarro",  "Owens",   "Pruitt",
                             "Quintana", "Reyes",  "Sutton",   "Torres",  "Underwood", "Vega",    "Whitaker", "Yates",
                             "Zamora",  "Boone",   "Cruz",     "Delgado", "Ellison",  "Fuentes",  "Grady",   "Holloway"};
const char* const kWarrants[] = {"Failure to appear", "Grand theft auto", "Armed robbery", "Aggravated assault",
                                 "Possession with intent", "Probation violation", "Burglary", "Hit and run"};
const char* const kHarmless[] = {"Wallet",     "Phone",     "Car keys",      "Lighter",       "Receipt",
                                 "Sunglasses", "Gum",       "Loose change",  "Bus pass",      "Earbuds",
                                 "Lip balm",   "House keys", "Energy drink", "Scratch tickets"};
const char* const kContraband[] = {"Bag of pills", "Small bag of powder", "Rolled joints", "Brass knuckles",
                                   "Stolen credit cards", "Lock picks"};
const char* const kWeapons[] = {"Concealed pistol", "Switchblade", "Unregistered revolver"};

template <size_t N> const char* pick(const char* const (&a)[N], uint64_t& s)
{
  s = core::mix64(s + 0x9E3779B97F4A7C15ull);
  return a[s % N];
}

int roll(uint64_t& s, int n)
{
  s = core::mix64(s + 0x9E3779B97F4A7C15ull);
  return int(s % uint64_t(n));
}
}

Record of(const Ped& p)
{
  uint64_t s = core::mix64(p.a ^ core::mix64(p.b) ^ game::model(p));
  Record r;
  r.first = pick(kFirst, s);
  r.last = pick(kLast, s);
  r.age = 18 + roll(s, 50);
  r.year = 2026 - r.age;
  r.month = 1 + roll(s, 12);
  r.day = 1 + roll(s, 28);
  const int lic = roll(s, 100);
  r.license = lic < 70 ? "Valid" : lic < 85 ? "Suspended" : lic < 95 ? "Expired" : "None";
  if (roll(s, 100) < 18)
    r.warrant = pick(kWarrants, s);
  const int items = 1 + roll(s, 3);
  for (int i = 0; i < items; ++i)
    r.pockets.push_back(pick(kHarmless, s));
  if (roll(s, 100) < 15)
  {
    r.pockets.push_back(pick(kContraband, s));
    r.contraband = true;
  }
  if (roll(s, 100) < 7)
  {
    r.pockets.push_back(pick(kWeapons, s));
    r.armed = true;
    r.contraband = true;
  }
  return r;
}

std::string name(const Ped& p)
{
  const Record r = of(p);
  return r.first + " " + r.last;
}
}
