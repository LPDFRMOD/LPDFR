#pragma once

// The charges you can add to someone yourself, by kind, how they go together with what's on file already, and (in career
// mode) whether there's anything to back them up when a judge looks. Plain data and logic with no game calls.
// What happened puts its own charges on file (persona::filed).

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace chargelist
{
// What there is against someone, from what's on file, what you found and what they did (see facts()).
enum Fact : unsigned
{
  Force = 1u << 0,     // they went for someone
  Officer = 1u << 1,   // ... and it was an officer
  Hurt = 1u << 2,      // someone was hurt by them
  Killed = 1u << 3,    // someone died by them
  Weapon = 1u << 4,
  Gun = 1u << 5,
  Shots = 1u << 6,
  Threat = 1u << 7,    // threatened, harassed or waved a gun at someone
  Domestic = 1u << 8,
  Rob = 1u << 9,
  Jack = 1u << 10,     // took a car from its driver
  Kidnap = 1u << 11,
  Theft = 1u << 12,
  Goods = 1u << 13,    // stolen things on them
  Car = 1u << 14,      // a stolen car
  Break = 1u << 15,    // a break-in
  Enter = 1u << 16,    // where they had no business
  Tools = 1u << 17,    // lock picks and the like
  Damage = 1u << 18,
  Fire = 1u << 19,
  Forged = 1u << 20,   // counterfeit, skimmed, other people's cards
  Drugs = 1u << 21,
  Deal = 1u << 22,     // scales, bricks, small bills
  Drink = 1u << 23,
  Dui = 1u << 24,
  Ran = 1u << 25,
  RanCar = 1u << 26,
  Road = 1u << 27,     // drove dangerously
  Crash = 1u << 28,    // left a crash
  NoLicense = 1u << 29,
  Driver = 1u << 30,   // they were driving when you stopped them
  Priors = 1u << 31    // arrested before
};

enum class Proof
{
  Sure, // on file, or backed up by what there is
  Word, // your word for it
  None  // nothing at all
};

using Any = std::vector<unsigned>; // any one of these sets is enough, each needs all of its facts (0: always)

struct Charge
{
  const char* name;
  Any sure, word;
};
struct Group
{
  const char* name;
  const char* what;
  std::vector<Charge> charges;
};

constexpr size_t kMost = 8; // added by you, for one person

inline const std::vector<Group>& groups()
{
  static const std::vector<Group> k = {
      {"Violence", "Assault, robbery, threats, kidnapping, murder.",
       {{"Assault and battery", {Force, Hurt, Killed}, {}},
        {"Aggravated assault with a deadly weapon", {Force | Weapon, Hurt | Weapon, Killed | Weapon, Shots}, {Force, Hurt}},
        {"Domestic battery", {Domestic}, {Force, Hurt}},
        {"Making violent threats", {Threat, Force}, {0}},
        {"Stalking", {}, {Threat, Domestic, Enter}},
        {"Robbery", {Rob}, {Theft, Goods | Force, Goods | Weapon}},
        {"Armed robbery", {Rob | Weapon}, {Rob, Theft | Weapon, Goods | Weapon}},
        {"Carjacking", {Jack}, {Car | Force, Car | Weapon}},
        {"Attempted kidnapping", {Kidnap}, {}},
        {"Kidnapping", {Kidnap}, {}},
        {"Manslaughter", {Killed}, {}},
        {"Attempted murder", {Hurt | Weapon, Force | Weapon, Shots, Killed}, {Hurt}},
        {"Murder", {Killed | Weapon, Killed | Force}, {Killed}}}},
      {"Theft and property", "Stealing, break-ins, damage, trespassing.",
       {{"Retail theft", {Theft}, {Goods}},
        {"Theft from a person", {Theft, Rob}, {Goods}},
        {"Grand theft auto", {Car}, {}},
        {"Possession of a stolen vehicle", {Car}, {}},
        {"Possession of stolen property", {Goods, Theft, Car}, {}},
        {"Burglary", {Break}, {Enter, Tools, Goods}},
        {"Vehicle burglary", {Break}, {Tools, Goods, Theft}},
        {"Fraud", {Forged}, {}},
        {"Criminal mischief", {Damage}, {0}},
        {"Arson", {Fire}, {}},
        {"Trespassing", {Enter, Break}, {0}}}},
      {"Weapons", "Carrying, showing or firing one.",
       {{"Carrying a concealed weapon", {Weapon}, {}},
        {"Unlawful carrying of a firearm", {Gun}, {Weapon}},
        {"Possession of a firearm by a convicted felon", {Gun | Priors}, {Weapon | Priors}},
        {"Brandishing a firearm", {Gun | Threat, Gun | Force}, {Gun, Weapon}},
        {"Discharging a firearm in public", {Shots}, {Gun | Force, Gun | Hurt}},
        {"Discharging a firearm from a vehicle", {Shots | Driver, Shots | RanCar}, {Shots, Gun | Driver}}}},
      {"Drugs and alcohol", "Possession, dealing, drunk in public.",
       {{"Possession of a controlled substance", {Drugs}, {}},
        {"Sale of a controlled substance", {Drugs | Deal}, {Drugs, Deal}},
        {"Possession of drug paraphernalia", {Drugs, Deal}, {0}},
        {"Drunk and disorderly", {Drink}, {0}},
        {"Open container of alcohol", {Drink}, {0}}}},
      {"Driving", "Drunk, reckless, racing, no license, hit and run.",
       {{"DUI", {Dui}, {Drink | Driver}},
        {"Reckless driving", {Road, RanCar}, {Driver}},
        {"Street racing", {Road}, {RanCar, Driver}},
        {"Careless driving", {Road, RanCar}, {Driver}},
        {"Felony evading", {RanCar}, {}},
        {"Leaving the scene of a crash", {Crash}, {RanCar}},
        {"Hit and run causing injury", {Crash | Hurt, Crash | Killed, Hurt | Driver, Killed | Driver}, {Crash}},
        {"Driving without a license", {NoLicense}, {}},
        {"Driving with a suspended license", {NoLicense}, {}},
        {"Driving with an expired license", {NoLicense}, {}}}},
      {"Police and public order", "Resisting, lying to you, trouble in public.",
       {{"Resisting arrest", {Ran, RanCar, Officer}, {0}},
        {"Assault on a police officer", {Officer}, {}},
        {"Obstructing a police officer", {Ran, RanCar, Officer}, {0}},
        {"Giving a false name to police", {Forged}, {0}},
        {"Disorderly conduct", {Drink, Force, Threat}, {0}},
        {"Affray (fighting in public)", {Force, Hurt}, {}},
        {"Loitering and prowling", {Enter, Break}, {0}},
        {"Harassment", {Threat}, {0}}}},
  };
  return k;
}

// Without what's said about it: "DUI (BAC 0.120)" is a DUI, "Resisting arrest (fled on foot)" is resisting arrest.
inline std::string bare(const std::string& charge)
{
  const size_t at = charge.find(" (");
  return at == std::string::npos ? charge : charge.substr(0, at);
}

inline bool on(const std::vector<std::string>& list, const std::string& charge)
{
  return std::any_of(list.begin(), list.end(), [&](const std::string& c) { return bare(c) == bare(charge); });
}

// What's on file from what happened, then yours: nobody is charged with the same thing twice.
inline void join(std::vector<std::string>& onFile, const std::vector<std::string>& yours)
{
  for (const std::string& c : yours)
    if (!on(onFile, c))
      onFile.push_back(c);
}

// For a card with room for `most` lines: the rest are counted on the last one.
inline std::vector<std::string> brief(std::vector<std::string> list, size_t most)
{
  if (list.size() <= most || most == 0)
    return list;
  const size_t more = list.size() - (most - 1);
  list.resize(most - 1);
  list.push_back("and " + std::to_string(more) + " more charges");
  return list;
}

// What a charge on file, or a thing you found on them, says about what they did.
inline unsigned facts(const std::string& text)
{
  std::string t = text;
  for (char& c : t)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  struct Clue
  {
    const char* word;
    unsigned says;
  };
  static const Clue k[] = {
      // charges
      {"assault", Force}, {"battery", Force}, {"affray", Force}, {"on a police officer", Force | Officer},
      {"law enforcement", Force | Officer}, {"with a weapon", Weapon}, {"carrying a weapon", Weapon},
      {"concealed weapon", Weapon}, {"firearm", Gun | Weapon}, {"armed robbery", Weapon}, {"discharging", Shots},
      {"from a vehicle", Driver}, {"disorderly", Threat},
      {"brandishing", Threat}, {"harass", Threat}, {"panhandling", Threat}, {"domestic", Domestic},
      {"robbery", Rob | Theft | Force}, {"carjacking", Jack | Car | Force}, {"kidnap", Kidnap | Force},
      {"grand theft auto", Car}, {"stolen vehicle", Car}, {"burglary", Break | Theft}, {"burglary tools", Tools},
      {"trespass", Enter}, {"prowling", Enter}, {"mischief", Damage}, {"arson", Fire | Damage}, {"fraud", Forged},
      {"controlled substance", Drugs}, {"sale of", Deal}, {"admitted possession", Drugs}, {"with intent", Drugs | Deal},
      {"dui", Drink | Dui}, {"drunk", Drink}, {"resisting", Ran}, {"escape from custody", Ran},
      {"evading", Ran | RanCar | Driver}, {"fled a traffic stop", Ran | RanCar | Driver}, {"reckless", Road | Driver},
      {"racing", Road | Driver}, {"careless", Road | Driver}, {"scene of a crash", Crash | Driver},
      {"hit and run", Crash | Driver}, {"causing injury", Hurt}, {"without a license", NoLicense | Driver},
      {"expired license", NoLicense | Driver}, {"suspended license", NoLicense | Driver},
      // things found
      {"in their hand", Weapon},
      {"pistol", Gun | Weapon}, {"revolver", Gun | Weapon}, {"shotgun", Gun | Weapon}, {"rifle", Gun | Weapon},
      {"9mm", Gun | Weapon}, {"ghost gun", Gun | Weapon}, {"switchblade", Weapon}, {"butterfly knife", Weapon},
      {"hunting knife", Weapon}, {"machete", Weapon}, {"box cutter", Weapon}, {"extendable baton", Weapon},
      {"taser", Weapon}, {"brass knuckles", Weapon}, {"pepper spray", Weapon}, {"pills", Drugs}, {"powder", Drugs},
      {"joints", Drugs}, {"meth pipe", Drugs}, {"crack pipe", Drugs}, {"syringes", Drugs}, {"bag of crystal", Drugs},
      {"mushrooms", Drugs}, {"codeine", Drugs}, {"cocaine", Drugs | Deal}, {"marijuana", Drugs | Deal},
      {"pill press", Drugs | Deal}, {"digital scale", Deal}, {"small bills", Deal}, {"burner phones", Deal},
      {"stolen", Goods}, {"someone else's wallet", Goods}, {"catalytic converters", Goods}, {"credit cards", Forged},
      {"gift cards", Forged}, {"counterfeit", Forged}, {"fake driver", Forged}, {"skimmer", Forged},
      {"stolen license plates", Forged}, {"lock picks", Tools}, {"slim jim", Tools}, {"shaved car keys", Tools},
      {"zip ties", Tools}, {"spray cans", Damage}, {"liquor", Drink},
  };
  unsigned out = 0;
  for (const Clue& c : k)
    if (t.find(c.word) != std::string::npos)
      out |= c.says;
  // "Theft from a person", "Retail theft": but a stolen car is a charge of its own, not goods or shoplifting.
  if (t.find("theft") != std::string::npos && !(out & Car))
    out |= Theft;
  if (out & Car)
    out &= ~unsigned(Goods);
  return out;
}

inline Proof proof(const std::string& charge, unsigned known)
{
  auto meets = [known](const Any& any) {
    return std::any_of(any.begin(), any.end(), [known](unsigned all) { return (known & all) == all; });
  };
  for (const Group& g : groups())
    for (const Charge& c : g.charges)
      if (bare(c.name) == bare(charge))
        return meets(c.sure) ? Proof::Sure : meets(c.word) ? Proof::Word : Proof::None;
  return Proof::Sure; // not one of these: it didn't come from the menu
}

// A judge who looks at what backs each charge up. What nothing does is thrown out; your word is good for one, and for
// less with every further one that rests on it. rnd(): 0..1.
struct Heard
{
  std::vector<std::string> stand, out, bogus; // bogus: the ones of `out` with nothing at all behind them
};
template <typename Rand>
Heard hear(const std::vector<std::string>& charges, const std::vector<Proof>& backed, bool investigator, Rand rnd)
{
  Heard h;
  float believed = 0.8f;
  for (size_t i = 0; i < charges.size(); ++i)
  {
    const Proof p = i < backed.size() ? backed[i] : Proof::Sure;
    bool stands = p == Proof::Sure;
    if (p == Proof::Word)
    {
      stands = rnd() < (investigator ? 1.f - (1.f - believed) * 0.5f : believed);
      believed = std::max(0.f, believed - 0.25f);
    }
    (stands ? h.stand : h.out).push_back(charges[i]);
    if (p == Proof::None)
      h.bogus.push_back(charges[i]);
  }
  return h;
}

// "murder", "murder and arson", "murder, arson and 3 more".
inline std::string names(const std::vector<std::string>& list)
{
  std::string s;
  for (size_t i = 0; i < list.size() && i < 2; ++i)
  {
    std::string one = bare(list[i]);
    if (one.size() > 1 && std::islower(static_cast<unsigned char>(one[1]))) // (not "DUI")
      one[0] = char(std::tolower(static_cast<unsigned char>(one[0])));
    s += (i == 0 ? "" : list.size() == 2 ? " and " : ", ") + one;
  }
  if (list.size() > 2)
    s += " and " + std::to_string(list.size() - 2) + " more";
  return s;
}
} // namespace chargelist
