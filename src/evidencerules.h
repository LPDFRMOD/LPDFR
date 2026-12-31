#pragma once

// Evidence: what kinds there are, what each says about somebody, how strong a case it makes and what a judge does with it.
// Plain logic with no game calls (evidence.cpp keeps it, evidencescene.cpp finds it, evidencepages.cpp shows it).
//
// Each charge is weighed by itself: 100 * (1 - (1 - a)(1 - b)...) over what backs it up. Every further piece of the same
// kind counts for less (five statements aren't a confession), and none ever makes a case weaker.

#include "chargelist.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace evidencerules
{
enum class Kind
{
  // Things you pick up and bag
  Gun,
  Blade,
  Weapon, // anything else you hit or threaten with
  Casing, // fired rounds
  Drugs,
  Stolen, // goods, somebody's wallet
  Tool,   // for breaking in
  Item,   // anything else that says something
  // What a lab needs
  Blood, // a swab of a stain
  Touch, // they drank from it, smoked it, wore it: their DNA is on it
  Swab,  // a sample of a suspect's own DNA
  // What you photograph
  Trace, // skid marks, glass, a footprint
  // What people say, and what's on file
  Statement,
  Confession,
  Video,   // a body camera, a phone
  Officer, // you saw it yourself
  Test,    // a breathalyzer, a field test
  Record,  // a warrant, a stolen report
  Count
};

enum class State
{
  Kept, // yours, and it says what it says
  Lab,  // on its way through the lab
  Match,
  NoMatch
};

inline bool forLab(Kind k)
{
  return k == Kind::Blood || k == Kind::Touch || k == Kind::Casing || k == Kind::Gun || k == Kind::Blade || k == Kind::Weapon;
}

// ---- How strong a case is ----
enum class Level
{
  Nothing,
  Thin,
  Fair,
  Strong,
  Airtight
};
constexpr int kFair = 40, kStrong = 70, kAirtight = 90; // from here on

inline Level level(int strength)
{
  return strength >= kAirtight ? Level::Airtight : strength >= kStrong ? Level::Strong : strength >= kFair ? Level::Fair : strength > 0 ? Level::Thin : Level::Nothing;
}
inline const char* levelName(Level l)
{
  static const char* const k[] = {"Nothing yet", "Thin", "Fair", "Strong", "Airtight"};
  return k[std::max(0, std::min(4, int(l)))];
}

// The chance (0 to 1) that a judge throws out a charge that's this strong.
inline float outChance(int strength, bool investigator = false)
{
  static const std::pair<float, float> k[] = {{0.f, 1.f}, {25.f, 0.75f}, {40.f, 0.40f}, {55.f, 0.22f}, {70.f, 0.09f}, {90.f, 0.02f}, {100.f, 0.f}};
  if (strength <= 0)
    return 1.f; // (there's nothing: no course helps with that)
  const float s = std::min(100.f, float(strength));
  float out = 0.f;
  for (size_t i = 1; i < sizeof(k) / sizeof(k[0]); ++i)
    if (s <= k[i].first)
    {
      out = k[i - 1].second + (k[i].second - k[i - 1].second) * (s - k[i - 1].first) / (k[i].first - k[i - 1].first);
      break;
    }
  return investigator ? out * 0.5f : out;
}

// ---- What a piece is worth, 0 to 1 ----
constexpr float kWord = 0.25f;       // only your word for it
constexpr float kSeen = 0.45f;       // you saw it happen
constexpr float kSeenOnYou = 0.70f;  // ... to you, or to another officer
constexpr float kOnThem = 0.65f;     // found in their pockets
constexpr float kInCar = 0.75f;      // of that, in their car: it could be somebody else's
constexpr float kWarrant = 0.90f;
constexpr float kReport = 0.55f;     // a stolen car, on file
constexpr float kLicense = 0.65f;
constexpr float kRadioLog = 0.47f;   // a chase everybody heard
constexpr float kInjuries = 0.40f, kDeath = 0.50f;
constexpr float kTheCall = 0.22f;    // somebody reported them
constexpr float kColleague = 0.30f;  // another officer saw it as well
constexpr float kBreath = 0.72f, kFieldFailed = 0.40f, kFieldRefused = 0.20f, kFieldUnclear = 0.12f;
constexpr float kOtherSide = 0.70f;  // of a statement, by somebody with a reason to blame them
constexpr float kYourGuess = 0.50f;  // of anything you put in their folder yourself, until the lab says it's theirs
constexpr float kAgain = 0.60f;      // each further one of a kind, of the one before

inline float worth(Kind k, State s)
{
  const bool match = s == State::Match;
  if (s == State::NoMatch && (k == Kind::Blood || k == Kind::Touch || k == Kind::Casing))
    return 0.f;
  switch (k)
  {
  case Kind::Gun:
  case Kind::Blade: return match ? 0.75f : 0.50f;
  case Kind::Weapon: return match ? 0.70f : 0.45f;
  case Kind::Casing: return match ? 0.60f : 0.15f;
  case Kind::Blood: return match ? 0.60f : 0.10f;
  case Kind::Touch: return match ? 0.55f : 0.08f;
  case Kind::Drugs: return 0.60f;
  case Kind::Stolen: return 0.55f;
  case Kind::Tool: return 0.50f;
  case Kind::Item: return 0.35f;
  case Kind::Trace: return 0.25f;
  case Kind::Statement: return 0.25f;
  case Kind::Confession: return 0.55f;
  case Kind::Video: return 0.46f;
  case Kind::Officer: return kSeen;
  case Kind::Test: return kFieldFailed;
  case Kind::Record: return kTheCall;
  default: return 0.f; // (a sample alone says nothing)
  }
}

// What a kind speaks for when nobody said (chargelist's facts).
inline unsigned usually(Kind k)
{
  using namespace chargelist;
  switch (k)
  {
  case Kind::Gun: return Fact::Gun | Fact::Weapon;
  case Kind::Blade:
  case Kind::Weapon: return Fact::Weapon;
  case Kind::Casing: return Fact::Shots;
  case Kind::Drugs: return Fact::Drugs;
  case Kind::Stolen: return Fact::Goods;
  case Kind::Tool: return Fact::Tools;
  default: return 0u;
  }
}

// ---- Which piece speaks for which charge ----
// Were they driving, were they arrested before: true of many things, proof of none.
constexpr unsigned kAside = unsigned(chargelist::Driver) | unsigned(chargelist::Priors);
// What leaves something at a scene: DNA there says nothing about a license or a drink.
constexpr unsigned kAtAScene = unsigned(chargelist::Force) | chargelist::Officer | chargelist::Hurt | chargelist::Killed | chargelist::Weapon | chargelist::Gun |
                               chargelist::Shots | chargelist::Threat | chargelist::Domestic | chargelist::Rob | chargelist::Jack | chargelist::Kidnap |
                               chargelist::Theft | chargelist::Goods | chargelist::Car | chargelist::Break | chargelist::Enter | chargelist::Tools |
                               chargelist::Damage | chargelist::Fire;

inline int bits(unsigned u)
{
  int n = 0;
  for (; u; u &= u - 1)
    ++n;
  return n;
}

inline const chargelist::Charge* listed(const std::string& charge)
{
  const std::string name = chargelist::bare(charge);
  for (const chargelist::Group& g : chargelist::groups())
    for (const chargelist::Charge& c : g.charges)
      if (name == c.name)
        return &c;
  return nullptr;
}

// How much something that speaks for PROVES, or for the charge BACKS itself, says about this charge: 0 to 1. A gun is all
// there is to carrying one, and half of an assault with one.
inline float share(const std::string& charge, unsigned proves, const std::string& backs)
{
  if (!backs.empty() && chargelist::bare(backs) == chargelist::bare(charge))
    return 1.f;
  const unsigned says = proves & ~kAside;
  const chargelist::Charge* c = listed(charge);
  const unsigned own = c ? 0u : chargelist::facts(charge) & ~kAside;
  if (proves == 0 && backs.empty()) // (nobody could say what it's about: it's something from there)
  {
    unsigned about = own;
    if (c)
      for (const chargelist::Any* any : {&c->sure, &c->word})
        for (unsigned set : *any)
          about |= set;
    return about & kAtAScene ? 0.5f : 0.f;
  }
  if (!c)
    return own & says ? 0.5f + 0.5f * float(bits(own & says)) / float(bits(own)) : 0.f;
  float best = 0.f;
  auto look = [&](const chargelist::Any& any, float most) {
    for (unsigned set : any)
      if (const unsigned need = set & ~kAside)
        best = std::max(best, most * float(bits(need & says)) / float(bits(need)));
  };
  look(c->sure, 1.f);
  look(c->word, 0.7f);
  return best;
}

struct Piece
{
  Kind kind = Kind::Item;
  State state = State::Kept;
  unsigned proves = 0;
  std::string backs;   // the very charge it's about, when it's about one ("" its facts say)
  float weight = -1.f; // what it's worth (below 0: what its kind is)
  float part = 1.f;    // of that
};
inline float worth(const Piece& p)
{
  const float w = p.weight < 0.f || p.state == State::NoMatch ? worth(p.kind, p.state) : std::max(p.weight, p.state == State::Match ? worth(p.kind, p.state) : 0.f);
  return std::max(0.f, std::min(0.95f, w * p.part));
}

// Kinds that say the same thing, for counting less each time.
inline int family(Kind k)
{
  return int(k == Kind::Touch ? Kind::Blood : k);
}

struct Weight
{
  int strength = 0;
  bool nothing = false;  // not a thing behind it: a judge asks why you charged them with it
  bool word = false;     // your word is all there is
  std::vector<int> by;   // the pieces that speak for it, the best first
};

// KNOWN: chargelist's facts about them, apart from the pieces. ONFILE: it came of what happened, you didn't add it.
inline Weight weigh(const std::string& charge, unsigned known, bool onFile, const std::vector<Piece>& pieces)
{
  Weight out;
  std::vector<std::pair<float, int>> all;
  for (size_t i = 0; i < pieces.size(); ++i)
  {
    const float w = worth(pieces[i]) * share(charge, pieces[i].proves, pieces[i].backs);
    if (w > 0.005f)
    {
      all.push_back({w, int(i)});
      known |= pieces[i].proves;
    }
  }
  const bool backed = std::any_of(all.begin(), all.end(), [&](const std::pair<float, int>& a) {
    return !pieces[size_t(a.second)].backs.empty() && chargelist::bare(pieces[size_t(a.second)].backs) == chargelist::bare(charge);
  });
  if (!onFile && !backed && chargelist::proof(charge, known) == chargelist::Proof::None)
  {
    out.nothing = true;
    return out;
  }
  std::stable_sort(all.begin(), all.end(), [](const std::pair<float, int>& a, const std::pair<float, int>& b) { return a.first > b.first; });
  float left = 1.f, seen = 0.f;
  std::vector<float> again(size_t(Kind::Count), 1.f);
  for (const std::pair<float, int>& a : all)
  {
    float& less = again[size_t(family(pieces[size_t(a.second)].kind))];
    float w = a.first * less;
    less *= kAgain;
    if (pieces[size_t(a.second)].kind == Kind::Officer && seen == 0.f)
      w = seen = std::max(w, kWord); // (what you saw takes the place of your word alone)
    left *= 1.f - w;
    out.by.push_back(a.second);
  }
  if (seen == 0.f)
    left *= 1.f - kWord;
  out.word = out.by.empty();
  out.strength = std::max(1, std::min(99, int(std::lround(100.f * (1.f - left)))));
  return out;
}

// All of a case: how it stands on the worst of the charges, or on the whole of them when that's better. (STRENGTH,
// SEVERITY 1 to 10) of each.
inline int overall(const std::vector<std::pair<int, int>>& charges)
{
  int worst = 0, main = 0;
  float sum = 0.f, all = 0.f;
  for (const std::pair<int, int>& c : charges)
  {
    if (c.second > worst)
      worst = c.second, main = c.first;
    else if (c.second == worst)
      main = std::max(main, c.first);
    sum += float(c.first * c.second), all += float(c.second);
  }
  return all <= 0.f ? 0 : std::max(main, int(sum / all));
}

// ---- What would help ----
struct Help
{
  const char* words = "";
  Piece piece; // what you'd have then
};
// The ones that would make this charge stronger, the best first.
inline std::vector<std::string> helps(const std::string& charge, unsigned known, bool onFile, const std::vector<Piece>& have, const std::vector<Help>& could,
                                      size_t most = 3)
{
  const int now = weigh(charge, known, onFile, have).strength;
  std::vector<std::pair<int, std::string>> all;
  for (const Help& h : could)
  {
    std::vector<Piece> then = have;
    then.push_back(h.piece);
    const int gain = weigh(charge, known, onFile, then).strength - now;
    if (gain >= 3 && std::none_of(all.begin(), all.end(), [&](const std::pair<int, std::string>& a) { return a.second == h.words; }))
      all.push_back({gain, h.words});
  }
  std::stable_sort(all.begin(), all.end(), [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) { return a.first > b.first; });
  std::vector<std::string> out;
  for (size_t i = 0; i < all.size() && i < most; ++i)
    out.push_back(all[i].second);
  return out;
}

// ---- What a judge says ----
// Why it held: the best there was.
inline const char* settled(const Weight& w, const std::vector<Piece>& pieces)
{
  if (w.by.empty())
    return "The judge took your word for it.";
  const Piece& p = pieces[size_t(w.by.front())];
  const bool match = p.state == State::Match;
  switch (p.kind)
  {
  case Kind::Gun: return match ? "The gun with their DNA on it settled it." : "The gun settled it.";
  case Kind::Blade: return match ? "The knife with their DNA on it settled it." : "The knife settled it.";
  case Kind::Weapon: return match ? "The weapon with their DNA on it settled it." : "The weapon settled it.";
  case Kind::Casing: return match ? "The casings from their gun settled it." : "The casings settled it.";
  case Kind::Blood: return "Their blood at the scene settled it.";
  case Kind::Touch: return "Their DNA at the scene settled it.";
  case Kind::Drugs:
  case Kind::Stolen:
  case Kind::Tool:
  case Kind::Item: return "What you found settled it.";
  case Kind::Trace: return "What you found at the scene settled it.";
  case Kind::Statement: return "What the witnesses said settled it.";
  case Kind::Confession: return "They had admitted it.";
  case Kind::Video: return "The body camera video settled it.";
  case Kind::Officer: return "The judge believed what you saw.";
  case Kind::Test: return p.weight >= kBreath ? "The breath test settled it." : "The field sobriety test settled it.";
  case Kind::Record: return "What was on file settled it.";
  default: return "There was enough to back it up.";
  }
}
// Why it didn't.
inline const char* doubted(const Weight& w)
{
  if (w.nothing)
    return "There was nothing behind it.";
  if (w.word)
    return "There was only your word for it.";
  switch (level(w.strength))
  {
  case Level::Nothing:
  case Level::Thin: return "There was too little to back it up.";
  case Level::Fair: return "What there was didn't convince the judge.";
  default: return "The defense got it thrown out on a technicality.";
  }
}
} // namespace evidencerules
