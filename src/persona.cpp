// Who a person is: name, date of birth, license, warrants, pockets, mood and blood alcohol. Everything is
// worked out from the ped's handle, so the same person always gives the same answers. Callouts can change
// a record (a wanted person, a drunk driver, a stolen car) and every contact keeps a conduct record
// (fled, fought, contraband found) that becomes the list of charges at booking.
#include "chargelist.h"
#include "pedlook.h"
#include "pockets.h"
#include "police.h"

#include <deque>

namespace persona
{
namespace
{
const char* const kFirstMale[] = {"Marcus", "Darnell", "Tyler",  "Luis",   "Kevin",   "Andre",  "Dustin", "Hector",
                                  "Raymond", "Curtis", "Wade",   "Omar",   "Travis",  "Jerome", "Felix",  "Brandon",
                                  "Dale",   "Trent",   "Ramon",  "Bobby",  "Carlos",  "Derek",  "Javier", "Shane",
                                  "Tony",   "Malik",   "Cody",   "Eddie",  "Victor",  "Lamar",  "Mason",  "Rico"};
const char* const kFirstFemale[] = {"Elena",   "Sofia",   "Jasmine", "Brianna", "Monica", "Carmen",  "Tamara", "Kayla",
                                    "Nadia",   "Gabriela", "Destiny", "Heather", "Lucia",  "Amber",   "Rosa",   "Yolanda",
                                    "Marisol", "Keisha",  "Crystal", "Ines",    "Tiffany", "Daniela", "Megan",  "Alexis",
                                    "Brenda",  "Valeria", "Shonda",  "Kristen", "Paola",  "Dana",    "Latoya", "Jenna"};
const char* const kLast[] = {"Alvarez",  "Brooks",  "Castillo", "Dawson",  "Espinoza",  "Fletcher", "Gomez",    "Harper",
                             "Ibarra",   "Jenkins", "Keller",   "Lozano",  "Mercer",    "Navarro",  "Owens",    "Pruitt",
                             "Quintana", "Reyes",   "Sutton",   "Torres",  "Underwood", "Vega",     "Whitaker", "Yates",
                             "Zamora",   "Boone",   "Cruz",     "Delgado", "Ellison",   "Fuentes",  "Grady",    "Holloway",
                             "Pickett",  "Salas",   "Tolliver", "Varela",  "Witt",      "Arceneaux", "Batiste", "Coley"};
const char* const kWarrants[] = {"Failure to appear", "Grand theft auto",  "Armed robbery",       "Aggravated assault",
                                 "Possession with intent", "Probation violation", "Burglary",   "Hit and run",
                                 "Unpaid child support", "Parole violation", "Felony fraud",     "Domestic battery"};
const char* const kHarmless[] = {
    "Wallet", "Phone", "Car keys", "Lighter", "Receipt", "Sunglasses", "Gum", "Loose change", "Bus pass", "Earbuds",
    "Lip balm", "House keys", "Energy drink", "Scratch tickets", "Vape pen", "Parking stub", "Hair tie", "Coupons",
    "Sunscreen", "Pack of cigarettes", "Breath mints", "Phone charger", "Hand sanitizer", "Cash (about $40)",
    "Cash (about $300)", "Debit card", "Gym membership card", "Folded flyer for a club on Ocean Drive",
    "Beach parking permit", "Pocket knife (legal)", "Reading glasses", "Insulin pen", "Inhaler", "Rosary",
    "Lottery ticket", "Business cards", "Keycard for a hotel", "Pack of tissues", "Pen and notepad", "Dog treats",
    "Tube of hair gel", "Laundry ticket", "Prescription bottle (their name)", "Phone with a cracked screen",
    "Concert wristband", "Key fob", "Bandana", "Small flashlight", "Tattoo shop appointment card", "Bottle of water"};
const char* const kContraband[] = {
    "Bag of pills", "Small bag of powder", "Rolled joints", "Brass knuckles", "Stolen credit cards", "Lock picks",
    "Meth pipe", "Counterfeit bills", "Prescription pills (someone else's name)", "Baggies and a digital scale",
    "Fake driver's license", "Someone else's wallet", "Crack pipe", "Syringes", "Bag of crystal", "Slim jim",
    "Shaved car keys", "Stolen jewelry", "Wad of cash in small bills", "Stolen phone", "Pepper spray (illegal size)",
    "Burner phones", "Small bag of mushrooms", "Bottle of codeine syrup", "Stolen gift cards",
    "Card skimmer", "Pawn tickets for stolen goods"};
const char* const kWeapons[] = {"Concealed pistol", "Switchblade", "Unregistered revolver", "Sawn-off shotgun",
                                "Butterfly knife", "Compact 9mm with the serial filed off", "Taser (stolen)",
                                "Extendable baton", "Hunting knife", "Ghost gun", "Machete", "Box cutter"};
// The guns among them: what someone the game armed (a call's armed suspect) is found carrying.
const char* const kGuns[] = {"Concealed pistol", "Unregistered revolver", "Sawn-off shotgun",
                             "Compact 9mm with the serial filed off", "Ghost gun"};
const char* const kTrunk[] = {
    "Spare tire", "Jumper cables", "Gym bag", "Groceries", "Toolbox", "Beach chairs", "Cooler", "Fishing rod",
    "Empty boxes", "Baby seat", "Umbrella", "Golf clubs", "Moving blankets", "Cases of water", "Surfboard",
    "Beach umbrella", "Boogie boards", "Dog crate", "Bag of laundry", "Work boots", "Camping gear", "Car wax",
    "Tarp and rope", "Shopping bags", "Box of old records", "Pool noodles", "Emergency kit", "Folding table"};
const char* const kTrunkBad[] = {
    "Duffel bag of cash", "Bricks of cocaine", "Open liquor bottles", "Stolen electronics", "Pound of marijuana",
    "Unregistered rifle", "Catalytic converters", "Crate of stolen power tools", "Bag of stolen license plates",
    "Pill press", "Zip ties, duct tape and a ski mask", "Garbage bags of stolen clothes with tags on", "Body armor",
    "Box of ammunition", "Spray cans and stolen rims", "Stolen ATM cash cassette", "Cooler of iguanas (wildlife smuggling)",
    "Pallets of counterfeit sneakers"};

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

uint64_t seedOf(const Entity& e, uint64_t salt)
{
  return core::mix64(e.a ^ core::mix64(e.b) ^ salt);
}

template <typename T> struct Registry
{
  // A deque: adding someone never moves the others (a reference to one person's record stays good).
  std::deque<std::pair<Entity, T>> items;
  T* find(const Entity& e)
  {
    for (auto& p : items)
      if (p.first == e)
        return &p.second;
    return nullptr;
  }
  T& get(const Entity& e)
  {
    if (T* t = find(e))
      return *t;
    // Full: first forget people the game has deleted; only then the oldest (someone in custody or on a call is
    // never long in the list before they're dealt with).
    if (items.size() >= 256)
      items.erase(std::remove_if(items.begin(), items.end(),
                                 [](const std::pair<Entity, T>& p) { return !game::exists(p.first); }),
                  items.end());
    if (items.size() >= 256)
      items.erase(items.begin());
    items.emplace_back(e, T{});
    return items.back().second;
  }
  void erase(const Entity& e)
  {
    items.erase(std::remove_if(items.begin(), items.end(), [&](const std::pair<Entity, T>& p) { return p.first == e; }),
                items.end());
  }
};
Registry<Override> g_overrides;
Registry<bool> g_identified; // people whose name you know (ID checked or found their wallet)

// The ped's sex from its model (male when the game won't say).
bool isMale(const Ped& p)
{
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  return !game::has(kIsPedMale) || PED::IS_PED_MALE(p) != FALSE;
}
Registry<Conduct> g_conduct;
Registry<VehicleOverride> g_vehicleOverrides;
Registry<std::vector<std::string>> g_lost; // no longer on them (pockets.h)

template <size_t N> bool oneOf(const char* const (&a)[N], const std::string& item)
{
  return std::any_of(a, a + N, [&](const char* s) { return item == s; });
}
}

void lost(const Ped& p, const std::string& item)
{
  g_lost.get(p).push_back(item);
}

Record of(const Ped& p)
{
  uint64_t s = core::mix64(p.a ^ core::mix64(p.b) ^ game::model(p));
  Record r;
  r.first = isMale(p) ? pick(kFirstMale, s) : pick(kFirstFemale, s);
  r.last = pick(kLast, s);
  r.age = pedlook::fitAge(p, 18 + roll(s, 50)); // an ID that goes with the face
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
  const int drink = roll(s, 100);
  r.bac = drink < 82 ? 0.f : drink < 92 ? 0.01f + float(roll(s, 6)) * 0.01f : 0.08f + float(roll(s, 14)) * 0.01f;
  r.priorArrests = roll(s, 100) < 30 ? 1 + roll(s, 4) : 0;
  r.attitude = roll(s, 100) < 80 ? 0 : roll(s, 100) < 80 ? 1 : 2;
  if ((r.contraband || !r.warrant.empty()) && r.attitude == 0 && roll(s, 100) < 40)
    r.attitude = 1;
  // Rolled last so everything above stays as it was for people met before.
  r.trait = roll(s, kTraitCount);
  r.nerve = roll(s, 100);
  if (r.attitude == 2 && r.trait == kPolite)
    r.trait = kSarcastic; // hostile and polite don't go together

  if (const Override* o = g_overrides.find(p))
  {
    if (!o->warrant.empty())
      r.warrant = o->warrant;
    else if (o->noWarrant)
      r.warrant.clear();
    if (!o->first.empty())
      r.first = o->first;
    if (!o->last.empty())
      r.last = o->last;
    if (!o->license.empty())
      r.license = o->license;
    if (o->bac >= 0.f)
      r.bac = o->bac;
    // Armed by a call: the game gave them a gun, so the pat-down finds a gun (not the machete a random pick could
    // give), even if their own roll already had a knife on them.
    if (o->armed > 0)
    {
      bool gun = false;
      for (const std::string& item : r.pockets)
        for (const char* g : kGuns)
          gun = gun || item == g;
      if (!gun)
        r.pockets.push_back(pick(kGuns, s));
      r.armed = r.contraband = true;
    }
    if (o->attitude >= 0)
      r.attitude = o->attitude;
    if (o->contraband > 0 && !r.contraband)
    {
      r.pockets.push_back(pick(kContraband, s));
      r.contraband = true;
    }
    if (o->age >= 0)
      r.age = o->age, r.year = 2026 - o->age;
    if (o->day >= 0)
      r.day = o->day;
    if (o->month >= 0)
      r.month = o->month;
    if (o->priors >= 0)
      r.priorArrests = o->priors;
    if (o->trait >= 0 && o->trait < kTraitCount)
      r.trait = o->trait;
    if (o->nerve >= 0)
      r.nerve = o->nerve;
  }
  if (const std::vector<std::string>* gone = g_lost.find(p))
  {
    for (const std::string& item : *gone)
      r.pockets.erase(std::remove(r.pockets.begin(), r.pockets.end(), item), r.pockets.end());
    r.armed = std::any_of(r.pockets.begin(), r.pockets.end(), [](const std::string& s) { return oneOf(kWeapons, s) || oneOf(kGuns, s); });
    r.contraband = r.armed || std::any_of(r.pockets.begin(), r.pockets.end(), [](const std::string& s) { return oneOf(kContraband, s); });
  }
  return r;
}

// Nothing wrong with having it on you, or in your car (evidence.cpp: the rest of what's found is kept).
bool harmless(const std::string& thing)
{
  for (const char* t : kHarmless)
    if (thing == t)
      return true;
  for (const char* t : kTrunk)
    if (thing == t)
      return true;
  return false;
}

std::string realName(const Ped& p)
{
  const Record r = of(p);
  return r.first + " " + r.last;
}

// What you call someone: their name once you know it, otherwise what you can see.
std::string name(const Ped& p)
{
  if (identified(p))
    return realName(p);
  return isMale(p) ? "Unknown male" : "Unknown female";
}

bool identified(const Ped& p)
{
  const bool* b = g_identified.find(p);
  return b && *b;
}

void identify(const Ped& p)
{
  g_identified.get(p) = true;
}

std::string randomWarrant()
{
  return kWarrants[size_t(core::randInt(0, int(sizeof(kWarrants) / sizeof(kWarrants[0])) - 1))];
}

void setOverride(const Ped& p, const Override& o)
{
  Override& cur = g_overrides.get(p);
  if (!o.warrant.empty())
    cur.warrant = o.warrant, cur.noWarrant = false;
  else if (o.noWarrant)
    cur.warrant.clear(), cur.noWarrant = true;
  if (!o.first.empty())
    cur.first = o.first;
  if (!o.last.empty())
    cur.last = o.last;
  if (!o.license.empty())
    cur.license = o.license;
  if (o.bac >= 0.f)
    cur.bac = o.bac;
  if (o.armed >= 0)
    cur.armed = o.armed;
  if (o.attitude >= 0)
    cur.attitude = o.attitude;
  for (auto field : {&Override::age, &Override::day, &Override::month, &Override::priors, &Override::trait,
                     &Override::nerve, &Override::contraband})
    if (o.*field >= 0)
      cur.*field = o.*field;
}

namespace
{
struct Read // a car whose plate was run or read: who was at the wheel, and what came back
{
  Ped driver;
  VehicleRecord record;
};
Registry<Read> g_read;

VehicleRecord fileOf(const Vehicle& v, const Ped& driver)
{
  uint64_t s = seedOf(v, 0x5EEDCA7ull);
  VehicleRecord r;
  const bool hasDriver = driver.valid() && game::exists(driver);
  r.ownerIsDriver = hasDriver && roll(s, 100) < 75;
  if (r.ownerIsDriver)
    r.owner = realName(driver);
  else
    r.owner = std::string(roll(s, 2) ? pick(kFirstMale, s) : pick(kFirstFemale, s)) + " " + pick(kLast, s);
  const int reg = roll(s, 100);
  r.registration = reg < 84 ? "Valid" : reg < 96 ? "Expired" : "Unregistered";
  r.insurance = roll(s, 100) < 88 ? "Insured" : "No insurance";
  r.stolen = roll(s, 100) < 3 && !r.ownerIsDriver;
  if (!hasDriver && r.stolen && seedOf(v, 0x9A4CEDull) % 12 != 0)
    r.stolen = false; // (parked: rarer than on the road, a lot full of cars would always have one)
  // Most warrants are filed under the person. Some are tied to their car too: running the plate brings them up.
  if (r.ownerIsDriver)
  {
    const Override* o = g_overrides.find(driver);
    if ((o && !o->warrant.empty()) || seedOf(v, 0x3A44A27ull) % 25 == 0)
      r.ownerWanted = of(driver).warrant;
  }
  const int items = roll(s, 3);
  for (int i = 0; i < items; ++i)
    r.trunk.push_back(pick(kTrunk, s));
  if (roll(s, 100) < 10)
  {
    r.trunk.push_back(pick(kTrunkBad, s));
    r.contraband = true;
  }
  if (const VehicleOverride* o = g_vehicleOverrides.find(v))
  {
    if (o->stolen)
    {
      r.stolen = true;
      if (r.ownerIsDriver)
      {
        r.ownerIsDriver = false;
        r.ownerWanted.clear();
        r.owner = std::string(roll(s, 2) ? pick(kFirstMale, s) : pick(kFirstFemale, s)) + " " + pick(kLast, s);
      }
    }
    if (o->contraband && !r.contraband)
    {
      r.trunk.push_back(pick(kTrunkBad, s));
      r.contraband = true;
    }
  }
  return r;
}

} // namespace

VehicleRecord vehicle(const Vehicle& v, const Ped& driver)
{
  const bool driven = driver.valid() && game::exists(driver);
  const Read* known = g_read.find(v);
  if (!known || (driven && driver == known->driver))
    return fileOf(v, driver);
  // Somebody else at the wheel, or nobody: the car is still who it was.
  VehicleRecord r = known->record;
  if (driven)
    r.ownerIsDriver = false;
  if (const VehicleOverride* o = g_vehicleOverrides.find(v))
    r.stolen = r.stolen || o->stolen;
  return r;
}

void vehicleRead(const Vehicle& v, const Ped& driver)
{
  const bool driven = driver.valid() && game::exists(driver);
  const Read* known = g_read.find(v);
  if (known && !(driven && driver == known->driver))
    return;
  Read r;
  r.driver = driven ? driver : Ped{};
  r.record = fileOf(v, driver);
  g_read.get(v) = r;
}

void setVehicleOverride(const Vehicle& v, const VehicleOverride& o)
{
  VehicleOverride& cur = g_vehicleOverrides.get(v);
  cur.stolen = cur.stolen || o.stolen;
  cur.contraband = cur.contraband || o.contraband;
}

Conduct& conduct(const Ped& p)
{
  return g_conduct.get(p);
}

std::vector<std::string> filed(const Ped& p)
{
  std::vector<std::string> out;
  const Record r = of(p);
  if (!r.warrant.empty())
    out.push_back("Outstanding warrant: " + r.warrant);
  if (const Conduct* c = g_conduct.find(p))
  {
    if (c->fledVehicle)
      out.push_back("Felony evading");
    else if (c->fled)
      out.push_back("Resisting arrest (fled on foot)");
    if (c->fought)
      out.push_back("Assault on a police officer");
    if (c->attacked)
      out.push_back("Assault and battery");
    if (c->dui)
      out.push_back(core::fmt(c->failedDriving ? "DUI (BAC %.3f, failed the field sobriety test)" : "DUI (BAC %.3f)", r.bac));
    else if (c->drunkDriving())
      out.push_back("DUI (failed the field sobriety test)");
    if (c->weaponFound)
      out.push_back("Carrying a concealed weapon");
    if (c->contrabandFound)
      out.push_back("Possession of contraband");
    if (c->stolenVehicle)
      out.push_back("Possession of a stolen vehicle");
    if (c->licenseIssue)
      out.push_back(r.license == "None"      ? "Driving without a license"
                    : r.license == "Expired" ? "Driving with an expired license"
                                             : "Driving with a suspended license");
    for (const std::string& e : c->extra) // each charge once (the call's own can be one they already have)
      if (std::find(out.begin(), out.end(), e) == out.end())
        out.push_back(e);
  }
  return out;
}

std::vector<std::string> charges(const Ped& p)
{
  std::vector<std::string> out = filed(p);
  if (const Conduct* c = g_conduct.find(p))
    chargelist::join(out, c->added);
  if (out.empty())
    out.push_back("No charges on file (released at the station)");
  return out;
}

unsigned against(const Ped& p, const std::vector<std::string>& onFile)
{
  unsigned known = of(p).priorArrests > 0 ? unsigned(chargelist::Priors) : 0u;
  for (const std::string& c : onFile)
    known |= chargelist::facts(c);
  if (const Conduct* c = g_conduct.find(p))
  {
    for (const std::string& f : c->found)
      known |= chargelist::facts(f);
    known |= chargelist::facts(c->call);
    known |= (c->driver ? chargelist::Driver : 0u) | (c->hurtSomeone ? chargelist::Hurt : 0u) |
             (c->killedSomeone ? chargelist::Killed : 0u) |
             (c->hurtOfficer ? chargelist::Officer | chargelist::Force : 0u) |
             (c->fieldTest == sobrietyrules::Result::Failed || c->fieldTest == sobrietyrules::Result::Unclear ? chargelist::Drink : 0u);
  }
  return known;
}

std::vector<chargelist::Proof> proof(const Ped& p)
{
  std::vector<chargelist::Proof> out;
  if (!career::enabled())
    return out;
  const std::vector<std::string> onFile = filed(p);
  const unsigned known = against(p, onFile);
  for (const std::string& c : charges(p))
    out.push_back(std::find(onFile.begin(), onFile.end(), c) != onFile.end() ? chargelist::Proof::Sure
                                                                            : chargelist::proof(c, known));
  return out;
}

bool charged(const Ped& p)
{
  return charges(p).front().rfind("No charges", 0) != 0;
}

void forget(const Ped& p)
{
  g_identified.erase(p);
  g_overrides.erase(p);
  g_conduct.erase(p);
  g_lost.erase(p);
}

void clearAll()
{
  g_overrides.items.clear();
  g_identified.items.clear();
  g_conduct.items.clear();
  g_lost.items.clear();
  g_vehicleOverrides.items.clear();
  g_read.items.clear();
}

}
