// The evidence you have (evidence.h, evidencerules.h).
//
// Most of it comes in by itself: what somebody did in front of you, what's on file, a test, the body camera (sync() goes
// through all of that once a second for everybody you deal with, and each of those is in their folder once). The rest is
// added as it's found: a pat down, a statement, what lay on the ground. The lab compares what was found with the DNA you've
// taken and with the guns you have, and dispatch tells you what came of it, also after they're booked, until the judge has
// decided. Nothing of it is kept from one game to the next, as the court's cases aren't.
#include "evidence.h"

#include "booking.h"
#include "footage.h"
#include "police.h"
#include "radio.h"

#include <algorithm>
#include <list>

namespace contacts
{
// (contacts.cpp) What has been looked at so far.
struct Looked
{
  bool searched = false, breath = false, car = false, carHere = false;
};
Looked looked(const Ped& p);
} // namespace contacts
namespace cases
{
// (cases.cpp) What the call they're part of still has to give.
struct Still
{
  bool people = false, scene = false, caller = false, admission = false;
};
Still still(const Ped& p);
} // namespace cases
namespace persona
{
bool harmless(const std::string& thing); // (persona.cpp) nothing wrong with having it on you
}

namespace evidence
{
namespace
{
using evidencerules::Piece;
using chargelist::Fact;

constexpr const char* kContraband = "Possession of contraband"; // (persona.cpp's)
constexpr size_t kFolders = 40, kDecided = 12, kInFolder = 30, kNobodys = 40;
constexpr double kLabFrom = 60.0, kLabTo = 150.0; // s: what the lab takes (no longer than any hearing takes to come)

// What comes in by itself, once for each person.
enum Tag
{
  kPicked, // it didn't: found, said or bagged
  kWarrantTag,
  kStolenTag,
  kWheelTag,
  kRanTag,
  kChaseTag,
  kFoughtTag,
  kAttackedTag,
  kFiredTag,
  kInHandTag,
  kInjuriesTag,
  kDeathTag,
  kColleagueTag,
  kLicenseTag,
  kBreathTag,
  kFieldTag,
  kDrivingTag,
  kCallTag,
  kVideoTag,
  kExtraTag = 1000 // and up: a charge on file that came of what an officer saw
};

struct Held : Item
{
  int tag = kPicked;
  bool onThem = false; // from their pockets or their car: nobody has to ask whose it is
  bool police = false; // left by you or another officer
  float weight = -1.f, part = 1.f; // (see evidencerules::Piece)
  std::string text;                // what was plain to see: the lab's answer comes after it
};

struct Case : Folder
{
  std::string about;               // the title without how it ended
  int level = -1;                  // how good that title is
  std::vector<std::string> calls;  // what the call they're part of comes to, as charges
  std::vector<std::string> charges, filed; // as they were when last looked at
  unsigned known = 0;
  bool met = false, chased = false, filmed = false, blew = false;
  double leftAt = 0, dnaAt = 0, synced = -1e9, bookedAt = 0;
  // weighed(), for a moment
  double weighedAt = -1e9;
  int weighedRev = -1;
  std::vector<Weighed> last, asked; // (what they're charged with, and what they could be)
};
std::list<Case> g_cases; // (a list: folder() hands out pointers)
std::vector<Held> g_items;
int g_next = 0;
int g_on = -1;
int g_rev = 0; // goes up with every change

struct News
{
  std::string line;
  bool match = false;
  double at = 0;
};
std::vector<News> g_news; // from the lab, not told yet

bool enabled()
{
  if (g_on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_on = ini.geti("evidence", 1) != 0 ? 1 : 0;
  }
  return g_on == 1 && career::enabled();
}

Case* find(int id)
{
  for (Case& c : g_cases)
    if (id != 0 && c.id == id)
      return &c;
  return nullptr;
}

// Theirs, until the judge has decided.
Case* find(const Ped& p)
{
  for (Case& c : g_cases)
    if (!c.heard && c.who == p)
      return &c;
  return nullptr;
}

bool isWarrant(const std::string& charge)
{
  return charge.rfind("Outstanding warrant", 0) == 0;
}

void addTo(std::vector<std::string>& list, const std::string& s)
{
  if (!s.empty() && std::find(list.begin(), list.end(), s) == list.end())
    list.push_back(s);
}

// What the call is about for them. (The story's own charge first: that's what they're arrested for.)
void noteCalls(Case& c)
{
  if (!game::exists(c.who))
    return;
  if (cases::part(c.who))
    addTo(c.calls, cases::charge(c.who));
  addTo(c.calls, callouts::chargeFor(callouts::reasonFor(c.who)));
}

unsigned factsOf(const std::vector<std::string>& charges)
{
  unsigned f = 0;
  for (const std::string& s : charges)
    f |= chargelist::facts(s);
  return f;
}

// What a thing says when nobody told: what its kind says, else what the call is about.
void speaks(Held& h, const Case* c)
{
  if (h.proves != 0 || !h.backs.empty())
    return;
  h.proves = evidencerules::usually(h.kind);
  if (h.proves == 0 && c && !c->calls.empty())
    h.proves = factsOf(c->calls), h.backs = c->calls.front();
}

void retitle(Case& c)
{
  c.title = c.fate == Fate::Dead ? core::fmt("%s (died)", c.about.c_str()) : c.fate == Fate::Away ? core::fmt("%s (got away)", c.about.c_str()) : c.about;
}

void nameIt(Case& c)
{
  if (!game::exists(c.who))
    return;
  if (c.name.empty() || persona::identified(c.who))
    c.name = persona::name(c.who);
  int level = 0;
  std::string about = "Stopped on foot";
  callouts::Info call;
  if ((!callouts::reasonFor(c.who).empty() || cases::part(c.who)) && callouts::info(&call))
    level = 3, about = call.title;
  else if (pursuit::involves(c.who))
    level = 2, about = "Pursuit";
  else if (persona::conduct(c.who).driver || game::exists(contacts::carOfStop(c.who)))
    level = 1, about = "Traffic stop";
  if (level > c.level)
    c.level = level, c.about = about;
  retitle(c);
}

Case& make(const Ped& p)
{
  if (Case* c = find(p))
    return *c;
  g_cases.emplace_front();
  Case& c = g_cases.front();
  c.id = ++g_next;
  c.who = p;
  c.at = core::now();
  noteCalls(c);
  nameIt(c);
  ++g_rev;
  return c;
}

int inFolder(int id)
{
  return int(std::count_if(g_items.begin(), g_items.end(), [id](const Held& h) { return h.folder == id; }));
}

// ---- The lab ----
bool dnaOn(const Held& h) // there may be somebody's on it, and it isn't plain already whose it is
{
  return !h.onThem && h.tag == kPicked && h.state != State::Match &&
         (h.kind == Kind::Blood || h.kind == Kind::Touch || h.kind == Kind::Gun || h.kind == Kind::Blade || h.kind == Kind::Weapon);
}
// Taken from C: worth comparing this with it? (Not what somebody else was seen to drop.)
bool concerns(const Held& h, const Case& c)
{
  return h.folder == 0 || h.folder == c.id || h.guess;
}
bool aGun(const Held& h) // one they can have fired (not what was in their trunk)
{
  return h.kind == Kind::Gun && h.tag == kPicked && !(h.onThem && h.part < 1.f);
}
bool open(const Held& h) // the judge hasn't decided about it
{
  const Case* c = find(h.folder);
  return !c || !c->heard;
}

void toLab(Held& h, double done)
{
  if (h.state == State::Lab)
    h.labDone = std::max(h.labDone, done);
  else
    h.labDone = done;
  h.state = State::Lab;
  ++g_rev;
  core::log("evidence: %d (%s) is at the lab for %.0f s", h.id, h.what.c_str(), h.labDone - core::now());
}

// Nobody's yet, and lying there for long: no reason any more to ask each new prisoner for a sample.
bool recent(const Held& h)
{
  return h.folder != 0 || core::now() - h.at < 900.0;
}

// (What's bagged one after the other comes back together: one call from the lab instead of one for each.)
double labTime()
{
  const double now = core::now();
  for (const Held& h : g_items)
    if (h.state == State::Lab && h.labDone > now + kLabFrom / 2.0 && h.labDone <= now + kLabTo)
      return h.labDone;
  return now + double(core::randFloat(float(kLabFrom), float(kLabTo)));
}

// Something new: is there anything to compare it with?
void compare(size_t at)
{
  Held& h = g_items[at];
  if (dnaOn(h))
  {
    double ready = -1;
    for (const Case& c : g_cases)
      if (c.swabbed && !c.heard && concerns(h, c))
        ready = std::max(ready, c.dnaAt);
    if (ready >= 0)
      toLab(h, std::max(labTime(), ready));
  }
  if (h.kind == Kind::Casing)
  {
    if (std::any_of(g_items.begin(), g_items.end(), aGun))
      toLab(h, labTime());
  }
  else if (aGun(h))
  {
    const double done = labTime();
    for (Held& o : g_items)
      if (o.kind == Kind::Casing && o.state != State::Match && open(o))
        toLab(o, done);
  }
}

std::string called(const Case& c)
{
  return c.name.empty() || c.name.rfind("Unknown", 0) == 0 ? std::string("the suspect") : c.name;
}

void tellOf(const std::string& line, bool match)
{
  if (std::none_of(g_news.begin(), g_news.end(), [&](const News& n) { return n.line == line; }))
    g_news.push_back({line, match, core::now()});
}

void moveTo(Held& h, Case& c)
{
  h.folder = c.id;
  h.guess = false;
  h.part = 1.f;
  speaks(h, &c);
}

void answer(Held& h, const std::string& s)
{
  h.says = h.text.empty() ? s : h.text + " " + s;
}

void noMatch(Held& h)
{
  h.state = h.text.empty() ? State::NoMatch : State::Kept; // (what was plain to see goes on saying that)
  answer(h, h.police ? "It came from a police officer." : h.kind == Kind::Casing ? "Not fired from a gun you have." : "No match with the DNA you've taken.");
  tellOf(h.kind == Kind::Blood    ? "No match on the blood."
         : h.kind == Kind::Casing ? (h.police ? "Some casings came from a police gun." : "No match on the casings.")
         : h.kind == Kind::Gun    ? "No match on the gun."
         : h.kind == Kind::Blade  ? "No match on the knife."
         : h.kind == Kind::Weapon ? "No match on the weapon."
                                  : "No match on what they touched.",
         false);
  core::log("evidence: the lab: %d (%s): no match", h.id, h.what.c_str());
}

void fromLab(size_t at, double now)
{
  ++g_rev;
  Held& h = g_items[at];
  if (h.kind == Kind::Swab)
  {
    h.state = State::Kept;
    return;
  }
  if (!open(h)) // (too late: it was decided without it)
  {
    h.state = State::Kept;
    return;
  }
  if (h.kind == Kind::Casing)
  {
    // (One that lay there rather than one they still had on them.)
    auto gun = g_items.end();
    for (auto o = g_items.begin(); o != g_items.end(); ++o)
      if (aGun(*o) && h.from.valid() && o->from == h.from && (gun == g_items.end() || (gun->onThem && !o->onThem)))
        gun = o;
    if (h.police || gun == g_items.end())
      return noMatch(h);
    h.state = State::Match;
    answer(h, core::fmt("Fired from this gun: %s.", gun->what.c_str()));
    Case* c = find(gun->folder);
    if (c && !c->heard)
      moveTo(h, *c), tellOf(core::fmt("The casings were fired from %s's gun.", called(*c).c_str()), true);
    else
      tellOf("The casings were fired from the gun you have.", true);
    core::log("evidence: the lab: %d (%s): from the gun %d, folder %d", h.id, h.what.c_str(), gun->id, h.folder);
    return;
  }
  Case* theirs = nullptr;
  for (Case& c : g_cases)
    if (c.swabbed && !c.heard && now >= c.dnaAt && h.from.valid() && c.who == h.from)
      theirs = &c;
  if (!theirs || h.police)
    return noMatch(h);
  const int was = h.folder;
  h.state = State::Match;
  moveTo(h, *theirs);
  const std::string who = called(*theirs);
  switch (h.kind)
  {
  case Kind::Blood: answer(h, "It's their blood."); tellOf(core::fmt("The blood is from %s.", who.c_str()), true); break;
  case Kind::Gun: answer(h, "Their DNA is on it."); tellOf(core::fmt("The DNA on the gun is from %s.", who.c_str()), true); break;
  case Kind::Blade: answer(h, "Their DNA is on it."); tellOf(core::fmt("The DNA on the knife is from %s.", who.c_str()), true); break;
  case Kind::Weapon: answer(h, "Their DNA is on it."); tellOf(core::fmt("The DNA on the weapon is from %s.", who.c_str()), true); break;
  default: answer(h, "Their DNA is on it."); tellOf(core::fmt("The DNA from the scene is from %s.", who.c_str()), true); break;
  }
  core::log("evidence: the lab: %d (%s): a match with %s, folder %d (was %d)", h.id, h.what.c_str(), theirs->name.c_str(), theirs->id, was);
  if (h.kind == Kind::Gun) // (what was fired from it goes along)
    for (Held& o : g_items)
      if (o.kind == Kind::Casing && o.state == State::Match && o.from == h.from && o.folder != theirs->id && open(o))
        moveTo(o, *theirs);
}

bool calm()
{
  return !pursuit::active() && callouts::hostiles().empty() && scene::attackers().empty() && !scene::fistfight();
}

// One message, however much came back.
void tellNews(double now)
{
  if (g_news.empty())
    return;
  double first = now;
  for (const News& n : g_news)
    first = std::min(first, n.at);
  const bool more = std::any_of(g_items.begin(), g_items.end(), [&](const Held& h) { return h.state == State::Lab && h.kind != Kind::Swab && h.labDone < now + 12.0; });
  if ((more && now - first < 25.0) || !duty::on() || !calm())
    return;
  std::stable_sort(g_news.begin(), g_news.end(), [](const News& a, const News& b) { return a.match && !b.match; });
  std::string text = core::fmt("%s, the lab called.", radio::callsignSpoken().c_str());
  for (size_t i = 0; i < g_news.size() && i < 3; ++i)
    text += " " + g_news[i].line;
  if (g_news.size() > 3)
    text += " The rest is with your evidence.";
  radio::say(text, true);
  core::log("evidence: told what the lab found: %s", text.c_str());
  g_news.clear();
}

// ---- What comes in by itself ----
// TRUE: it's new.
bool put(Case& c, int tag, Kind kind, const std::string& what, unsigned proves, float weight, const std::string& says = "", const std::string& backs = "")
{
  for (Held& h : g_items)
    if (h.folder == c.id && h.tag == tag)
    {
      if ((h.proves | proves) != h.proves || h.says != says || h.weight != weight)
        h.proves |= proves, h.says = says, h.weight = weight, ++g_rev;
      if (h.backs.empty() && !backs.empty())
        h.backs = backs, ++g_rev;
      return false;
    }
  Held h;
  h.id = ++g_next;
  h.tag = tag;
  h.kind = kind;
  h.what = what;
  h.where = game::exists(c.who) ? radio::district(game::pos(c.who)) : std::string();
  h.says = says;
  h.at = core::now();
  h.proves = proves;
  h.backs = backs;
  h.weight = weight;
  h.folder = c.id;
  g_items.push_back(h);
  ++g_rev;
  core::log("evidence: %s: %s%s%s", c.name.c_str(), what.c_str(), says.empty() ? "" : ": ", says.c_str());
  return true;
}

bool anotherOfficer(const Ped& p)
{
  const Vector3 at = game::pos(p);
  if (partner::present() && game::exists(partner::ped()) && !game::dead(partner::ped()) && game::dist(game::pos(partner::ped()), at) < 40.f)
    return true;
  for (const Ped& o : backup::officers())
    if (game::exists(o) && !game::dead(o) && game::dist(game::pos(o), at) < 40.f)
      return true;
  return false;
}

// BOOKED: their prints have been taken, so what they're wanted for is known whether you asked or not.
void sync(Case& c, bool booked = false)
{
  const Ped p = c.who;
  c.synced = core::now();
  if (!game::exists(p))
    return;
  noteCalls(c);
  nameIt(c);
  const persona::Record r = persona::of(p);
  const persona::Conduct d = persona::conduct(p);
  addTo(c.calls, d.call);

  // ---- On file ----
  if (!r.warrant.empty() && (booked || contacts::nameKnown(p)))
    put(c, kWarrantTag, Kind::Record, "Outstanding warrant", 0, evidencerules::kWarrant, r.warrant + ".", "Outstanding warrant: " + r.warrant);
  if (d.stolenVehicle)
    put(c, kStolenTag, Kind::Record, "Stolen vehicle report", Fact::Car, evidencerules::kReport);
  if (d.licenseIssue)
    put(c, kLicenseTag, Kind::Record, "Their driving record", Fact::NoLicense, evidencerules::kLicense,
        r.license == "None" ? std::string("No license on file.") : core::fmt("License: %s.", r.license.c_str()));
  if (!c.calls.empty() && (!d.call.empty() || !callouts::reasonFor(p).empty()))
    put(c, kCallTag, Kind::Record, "The 911 call", factsOf(c.calls), evidencerules::kTheCall, "", c.calls.front());
  if (d.fled || d.fledVehicle)
    put(c, kChaseTag, Kind::Record, "The chase on the radio log", Fact::Ran | (d.fledVehicle ? unsigned(Fact::RanCar) : 0u), evidencerules::kRadioLog);
  if (d.hurtSomeone || d.hurtOfficer)
    put(c, kInjuriesTag, Kind::Record, "The medic's report", Fact::Hurt | Fact::Force | (d.hurtOfficer ? unsigned(Fact::Officer) : 0u), evidencerules::kInjuries,
        d.hurtOfficer ? "An officer was hurt." : "Somebody was hurt.");
  if (d.killedSomeone)
    put(c, kDeathTag, Kind::Record, "The coroner's report", Fact::Killed | Fact::Hurt | Fact::Force, evidencerules::kDeath, "Somebody died.");

  // ---- Tests ----
  if (d.dui || c.blew)
    put(c, kBreathTag, Kind::Test, "Breath test", Fact::Drink | (d.dui ? unsigned(Fact::Dui) : 0u), evidencerules::kBreath,
        core::fmt("BAC %.3f, over the limit.", r.bac));
  using sobrietyrules::Result;
  if (d.fieldTest == Result::Failed || d.fieldTest == Result::Refused || d.fieldTest == Result::Unclear)
    put(c, kFieldTag, Kind::Test, "Field sobriety test", Fact::Drink | (d.failedDriving || (d.driver && d.fieldTest != Result::Failed) ? unsigned(Fact::Dui) : 0u),
        d.fieldTest == Result::Failed    ? evidencerules::kFieldFailed
        : d.fieldTest == Result::Refused ? evidencerules::kFieldRefused
                                         : evidencerules::kFieldUnclear,
        d.fieldTest == Result::Failed ? "They failed it." : d.fieldTest == Result::Refused ? "They refused it." : "It wasn't clear.");

  // ---- What was seen ----
  unsigned seen = 0, attack = 0;
  bool fresh = false, freshAttack = false;
  auto saw = [&](int tag, const char* what, unsigned proves, float weight, const std::string& says = "", const std::string& backs = "") {
    const bool isNew = put(c, tag, Kind::Officer, what, proves, weight, says, backs);
    fresh = fresh || isNew;
    seen |= proves;
    return isNew;
  };
  auto did = [&](int tag, const char* what, unsigned proves, float weight) {
    freshAttack = saw(tag, what, proves, weight) || freshAttack;
    attack |= proves;
  };
  if (d.fled || d.fledVehicle)
    did(kRanTag, "Seen running from the police", Fact::Ran | (d.fledVehicle ? unsigned(Fact::RanCar) : 0u), evidencerules::kSeen);
  if (d.fought)
    did(kFoughtTag, "Seen attacking an officer", Fact::Force | Fact::Officer, evidencerules::kSeenOnYou);
  if (d.attacked)
    did(kAttackedTag, "Seen attacking somebody", Fact::Force, evidencerules::kSeen);
  if (scene::shootingLately(p) || std::any_of(g_items.begin(), g_items.end(), [&](const Held& h) { return h.folder == c.id && h.tag == kFiredTag; }))
    did(kFiredTag, "Seen firing a gun", Fact::Shots | Fact::Gun | Fact::Weapon | Fact::Force, evidencerules::kSeenOnYou);
  unsigned held = 0;
  for (const std::string& f : d.found)
    if (f.find("in their hand") != std::string::npos)
      held |= chargelist::facts(f);
  if (held)
    saw(kInHandTag, held & Fact::Gun ? "Seen with a gun in their hand" : "Seen with a weapon in their hand", held, evidencerules::kSeen);
  const bool driving = d.driver || game::exists(contacts::carOfStop(p));
  if (d.stolenVehicle && driving)
    saw(kWheelTag, "Seen at the wheel of it", Fact::Car, evidencerules::kSeen);
  if (d.dui || d.failedDriving)
    saw(kDrivingTag, "Seen driving", Fact::Dui, evidencerules::kSeen);
  // A charge that was put on file as it happened, and isn't what a caller said: somebody was there to see it.
  std::string bare;
  for (const std::string& e : d.extra)
  {
    if (std::find(c.calls.begin(), c.calls.end(), e) != c.calls.end())
      continue;
    const int tag = kExtraTag + int(core::joaat(e.c_str()) & 0xFFFFFFu);
    const unsigned facts = chargelist::facts(e);
    if (e.rfind("Admitted", 0) == 0)
      put(c, tag, Kind::Confession, "They admitted it", facts, -1.f, e + ".", e);
    else
    {
      saw(tag, "Seen by an officer", facts, evidencerules::kSeen, e + ".", e);
      if (facts == 0)
        bare = e;
    }
  }
  if (freshAttack && anotherOfficer(p))
    put(c, kColleagueTag, Kind::Statement, "Another officer", attack, evidencerules::kColleague, "They saw it too.");

  // ---- On camera ----
  for (const Held& h : g_items)
    if (h.folder == c.id && (h.onThem || h.kind == Kind::Test))
      seen |= h.proves;
  if (d.filmed || (fresh && footage::recording() && game::distTo(p) < 40.f))
    c.filmed = true;
  if (c.filmed && (seen || !bare.empty()))
    put(c, kVideoTag, Kind::Video, "Body camera video", seen, -1.f, "", bare);

  c.filed = persona::filed(p);
  c.charges = persona::charges(p);
  c.known = persona::against(p, c.filed);
  if (!booked && !contacts::nameKnown(p)) // (nobody has told you)
    for (std::vector<std::string>* list : {&c.filed, &c.charges})
      list->erase(std::remove_if(list->begin(), list->end(), isWarrant), list->end());
}

// ---- What there is to weigh ----
std::vector<Piece> pieces(int folder, std::vector<const Held*>* of = nullptr)
{
  std::vector<Piece> out;
  for (const Held& h : g_items)
    if (h.folder == folder && folder != 0)
    {
      Piece p;
      p.kind = h.kind, p.state = h.state, p.proves = h.proves, p.backs = h.backs, p.weight = h.weight;
      p.part = h.guess ? h.part * (h.state == State::NoMatch ? 0.f : evidencerules::kYourGuess) : h.part;
      out.push_back(p);
      if (of)
        of->push_back(&h);
    }
  return out;
}

// What can still be had, and what it would be then.
std::vector<evidencerules::Help> could(const Case& c)
{
  std::vector<evidencerules::Help> out;
  const std::string about = c.calls.empty() ? std::string() : c.calls.front();
  const unsigned facts = factsOf(c.calls);
  auto help = [&](const char* words, Kind kind, State state, unsigned proves, const std::string& backs, float weight = -1.f) {
    evidencerules::Help h;
    h.words = words;
    h.piece.kind = kind, h.piece.state = state, h.piece.proves = proves, h.piece.backs = backs, h.piece.weight = weight;
    out.push_back(h);
  };
  bool gun = false, lab = false, fired = false, dna = false, bagged = false;
  for (const Held& h : g_items)
  {
    const bool theirs = h.folder == c.id;
    gun = gun || (theirs && (h.kind == Kind::Gun || h.kind == Kind::Blade || h.kind == Kind::Weapon));
    if ((theirs || h.folder == 0) && h.state == State::Lab && h.kind != Kind::Swab)
      (h.kind == Kind::Casing ? fired : lab) = true;
    if ((theirs || h.folder == 0) && dnaOn(h) && !h.police && recent(h))
      (h.kind == Kind::Blood || h.kind == Kind::Touch ? dna : bagged) = true;
  }
  if (lab && c.swabbed)
    help("What the lab says", Kind::Blood, State::Match, facts, about);
  if (fired)
    help("What the lab says", Kind::Casing, State::Match, Fact::Shots, "");
  if (c.closed || c.fate != Fate::Open || !game::exists(c.who) || game::dead(c.who))
    return out;
  if (!c.swabbed && dna)
    help("A DNA sample", Kind::Blood, State::Match, facts, about);
  if (!c.swabbed && bagged)
    help("A DNA sample", Kind::Gun, State::Match, Fact::Gun | Fact::Weapon, "");
  const persona::Conduct d = persona::conduct(c.who);
  unsigned held = 0;
  for (const std::string& f : d.found)
    if (f.find("in their hand") != std::string::npos)
      held |= chargelist::facts(f);
  if (held && !gun)
    help(held & Fact::Gun ? "The gun they dropped" : "The weapon they dropped", held & Fact::Gun ? Kind::Gun : Kind::Weapon, State::Kept, held, "");
  const contacts::Looked seen = contacts::looked(c.who);
  const bool driving = d.driver || game::exists(contacts::carOfStop(c.who));
  if (!seen.breath && !d.breathUnder && !c.blew && !d.dui)
    help("A breath test", Kind::Test, State::Kept, Fact::Drink | (driving ? unsigned(Fact::Dui) : 0u), "", evidencerules::kBreath);
  if (!seen.searched)
    help("A pat down", Kind::Item, State::Kept, Fact::Gun | Fact::Weapon | Fact::Drugs | Fact::Goods | Fact::Forged | Fact::Tools, "", evidencerules::kOnThem);
  if (!seen.car && seen.carHere)
    help("A search of their car", Kind::Item, State::Kept, Fact::Gun | Fact::Weapon | Fact::Drugs | Fact::Deal | Fact::Goods | Fact::Forged | Fact::Tools, "",
         evidencerules::kOnThem * evidencerules::kInCar);
  const cases::Still still = cases::still(c.who);
  if (still.admission)
    help("An admission", Kind::Confession, State::Kept, facts, about);
  if (still.people)
    help("What a witness says", Kind::Statement, State::Kept, facts, about);
  if (still.scene)
    help("What's at the scene", Kind::Trace, State::Kept, facts, about);
  if (still.caller)
    help("What the caller says", Kind::Statement, State::Kept, facts, about);
  return out;
}

Weighed weighOne(const Case& c, const std::string& charge, const std::vector<Piece>& have, const std::vector<const Held*>& of,
                 const std::vector<evidencerules::Help>& more)
{
  const bool onFile = std::find(c.filed.begin(), c.filed.end(), charge) != c.filed.end();
  const evidencerules::Weight w = evidencerules::weigh(charge, c.known, onFile, have);
  Weighed out;
  out.charge = charge;
  out.strength = w.strength;
  out.nothing = w.nothing;
  for (int i : w.by)
  {
    const Held& h = *of[size_t(i)];
    if (out.by.size() < 5)
      addTo(out.by, h.state == State::Match ? core::fmt("%s (a match)", h.what.c_str()) : h.what);
  }
  if (w.word)
    out.by.push_back("Only your word");
  if (w.strength < evidencerules::kAirtight)
    out.missing = evidencerules::helps(charge, c.known, onFile, have, more);
  out.held = evidencerules::settled(w, have);
  out.lost = evidencerules::doubted(w);
  return out;
}

const std::vector<Weighed>& weighedNow(Case& c)
{
  const double now = core::now();
  if (!c.closed && now - c.synced > 0.9)
    sync(c);
  if (c.weighedRev == g_rev && (c.closed || now - c.weighedAt < 0.3) && now >= c.weighedAt) // (with the court only the lab can change it)
    return c.last;
  c.weighedAt = now;
  c.asked.clear();
  std::vector<const Held*> of;
  const std::vector<Piece> have = pieces(c.id, &of);
  const std::vector<evidencerules::Help> more = could(c);
  c.last.clear();
  if (!c.closed && game::exists(c.who) && !game::dead(c.who)) // (you may have added one since)
  {
    c.charges = persona::charges(c.who);
    if (!contacts::nameKnown(c.who))
      c.charges.erase(std::remove_if(c.charges.begin(), c.charges.end(), isWarrant), c.charges.end());
  }
  for (const std::string& charge : c.charges)
    if (charge.rfind("No charges", 0) != 0)
      c.last.push_back(weighOne(c, charge, have, of, more));
  c.weighedRev = g_rev;
  return c.last;
}

// ---- Who goes, and what stays ----
// The things you picked up are nobody's again (not once the judge has decided); what was only said or seen goes with them.
void drop(int id)
{
  const Case* was = find(id);
  const bool decided = was && was->heard;
  for (Held& h : g_items)
    if (!decided && h.folder == id && h.tag == kPicked && !h.onThem && evidencerules::forLab(h.kind))
      h.folder = 0, h.guess = false;
  g_items.erase(std::remove_if(g_items.begin(), g_items.end(), [id](const Held& h) { return h.folder == id; }), g_items.end());
  g_cases.remove_if([id](const Case& c) { return c.id == id; });
  ++g_rev;
}

void ends(Case& c, Fate how)
{
  if (c.fate == how)
    return;
  c.fate = how;
  retitle(c);
  ++g_rev;
  if (how != Fate::Open)
    core::log("evidence: %s: %s", c.name.c_str(), how == Fate::Dead ? "died, their folder stays" : how == Fate::Away ? "got away, their folder stays" : "booked");
}

// The victim, a witness, somebody looking on: talking to them doesn't make a case against them. (An arrest does.)
bool bystander(const Ped& p)
{
  if (contacts::inCustody(p))
    return false;
  if (p == cases::witness())
    return true;
  for (const callouts::Person& o : callouts::people())
    if (o.ped == p)
      return o.tag != "SUSPECT" && o.tag != "HOSTILE" && o.tag != "FLEEING";
  return false;
}

void people(double now)
{
  for (const Ped& p : contacts::withYou())
  {
    if (!find(p) && bystander(p))
      continue;
    Case& c = make(p);
    c.met = true, c.chased = false;
  }
  for (const Ped& p : pursuit::runnersAll())
    if (!game::isCop(p))
      make(p).chased = true;
  for (const Ped& p : scene::attackers())
    if (scene::shootingLately(p) && !game::isCop(p))
      make(p);
  std::vector<int> gone;
  for (Case& c : g_cases)
  {
    const Ped& p = c.who;
    if (c.closed || (c.fate == Fate::Dead && (!game::exists(p) || game::dead(p)))) // (the medics bring some of them back)
      continue;
    if (game::exists(p) && game::dead(p))
    {
      if (inFolder(c.id) == 0)
        gone.push_back(c.id);
      else
        ends(c, Fate::Dead);
      continue;
    }
    const bool there = game::exists(p);
    const bool yours = there && (contacts::known(p) || pursuit::involves(p) || transport::carrying(p) || booking::has(p) || backup::medicHas(p));
    const bool about = there && (cases::part(p) || !callouts::reasonFor(p).empty() || scene::shootingLately(p));
    if (yours || (about && !pursuit::lost(p)))
    {
      c.leftAt = 0;
      ends(c, Fate::Open);
      if (now - c.synced > 0.9)
        sync(c);
      continue;
    }
    if (c.fate == Fate::Away)
      continue;
    if (c.leftAt == 0)
      c.leftAt = now;
    if (now - c.leftAt < 5.0)
      continue;
    // Out of the chase and not caught: that's got away. Anybody else you let go, or never had to do with.
    if (c.chased && inFolder(c.id) > 0)
      ends(c, Fate::Away);
    else
      gone.push_back(c.id);
  }
  for (int id : gone)
    drop(id);
}

void tidy(double now)
{
  size_t decided = 0;
  int oldest = 0;
  for (Case& c : g_cases)
  {
    if (c.closed && now - c.bookedAt > 1200.0) // (the court has forgotten about it)
      c.heard = true;
    if (c.heard)
      ++decided, oldest = c.id; // (the newest are first)
  }
  if (decided > kDecided)
    drop(oldest);
  if (g_cases.size() > kFolders)
    for (auto it = g_cases.rbegin(); it != g_cases.rend(); ++it)
      if (it->heard || (!it->closed && it->fate != Fate::Open))
      {
        drop(it->id);
        break;
      }
}

// Room for one more: what says the least goes first, never what's at the lab.
void makeRoom(int folder, size_t most)
{
  if (size_t(inFolder(folder)) < most)
    return;
  size_t which = g_items.size();
  float least = 1e9f;
  for (size_t i = 0; i < g_items.size(); ++i)
  {
    const Held& h = g_items[i];
    if (h.folder != folder || h.tag != kPicked || h.state == State::Lab || h.kind == Kind::Swab)
      continue;
    const float w = folder == 0 ? 0.f : evidencerules::worth(h.kind, h.state) * h.part;
    if (w < least)
      least = w, which = i;
  }
  if (which >= g_items.size())
    return;
  core::log("evidence: too much in folder %d: %s goes", folder, g_items[which].what.c_str());
  g_items.erase(g_items.begin() + long(which));
}

int take(Held h, const Ped& about)
{
  if (!on())
    return 0;
  // (Somebody who isn't there any more, and had no folder or has been before the judge: no new one for them.)
  Case* c = !about.valid() ? nullptr : game::exists(about) ? &make(about) : find(about);
  const bool words = h.kind == Kind::Trace || h.kind == Kind::Statement || h.kind == Kind::Confession;
  if (about.valid() && !c && words)
    return 0;
  h.folder = c ? c->id : 0;
  if (c)
    noteCalls(*c);
  for (const Held& o : g_items)
  {
    if (o.folder != h.folder || o.tag != kPicked)
      continue;
    if (h.onThem ? o.onThem && o.what == h.what && o.where == h.where : words && !h.says.empty() && (o.says == h.says || o.what == h.says))
      return o.id; // (the same thing found again, the same clue told twice)
  }
  makeRoom(h.folder, c ? kInFolder : kNobodys);
  h.id = ++g_next;
  h.at = core::now();
  speaks(h, c);
  if (h.from.valid() && game::exists(h.from))
  {
    h.fromName = persona::realName(h.from);
    h.police = h.from == game::me() || game::isCop(h.from);
  }
  g_items.push_back(h);
  ++g_rev;
  core::log("evidence: %d: %s (%s), folder %d%s%s, facts %08X%s%s", h.id, h.what.c_str(), h.where.c_str(), h.folder, c ? " of " : "", c ? c->name.c_str() : "",
            h.proves, h.says.empty() ? "" : ": ", h.says.c_str());
  const int id = h.id;
  compare(g_items.size() - 1);
  return id;
}
} // namespace

bool on()
{
  return enabled() && duty::on();
}

int folderOf(const Ped& p, bool makeOne)
{
  if (const Case* c = find(p))
    return c->id;
  return makeOne && p.valid() && on() ? make(p).id : 0;
}

const Folder* folder(int id)
{
  return find(id);
}

std::vector<Folder> folders()
{
  std::vector<Folder> out;
  for (int closed = 0; closed < 2; ++closed)
    for (const Case& c : g_cases)
      if (c.closed == (closed == 1))
        out.push_back(c);
  return out;
}

std::vector<Item> items(int folder)
{
  std::vector<Item> out;
  for (const Held& h : g_items)
    if (h.folder == folder)
      out.push_back(h);
  return out;
}

int count(int folder)
{
  return inFolder(folder);
}

int add(Kind kind, const std::string& what, const std::string& where, unsigned proves, const Ped& about, const Ped& from, const std::string& says)
{
  Held h;
  h.kind = kind;
  h.what = what;
  h.where = where;
  h.proves = proves;
  h.from = from;
  h.says = says;
  return take(h, about);
}

void foundOn(const Ped& p, const std::vector<std::string>& things, const std::string& where)
{
  if (!on())
    return;
  const bool car = where.find("car") != std::string::npos;
  for (const std::string& t : things)
  {
    const unsigned facts = chargelist::facts(t);
    if (facts == 0 && persona::harmless(t))
      continue;
    static const char* const kBlades[] = {"knife", "blade", "machete", "box cutter"};
    std::string low = t;
    for (char& ch : low)
      ch = char(std::tolower(static_cast<unsigned char>(ch)));
    const bool blade = std::any_of(std::begin(kBlades), std::end(kBlades), [&](const char* b) { return low.find(b) != std::string::npos; });
    Held h;
    h.kind = facts & Fact::Gun                      ? Kind::Gun
             : facts & Fact::Weapon                 ? (blade ? Kind::Blade : Kind::Weapon)
             : facts & (Fact::Drugs | Fact::Deal)   ? Kind::Drugs
             : facts & Fact::Goods                  ? Kind::Stolen
             : facts & Fact::Tools                  ? Kind::Tool
                                                    : Kind::Item;
    h.what = t;
    h.where = where;
    h.proves = facts;
    h.backs = kContraband;
    h.from = p;
    h.onThem = true;
    h.weight = evidencerules::kOnThem;
    h.part = car ? evidencerules::kInCar : 1.f;
    take(h, p);
  }
  look(p);
}

void statement(const Ped& about, const std::string& who, const std::string& says, float part)
{
  Held h;
  h.kind = Kind::Statement;
  h.what = who;
  h.says = says;
  h.part = part;
  take(h, about);
}

void clue(const Ped& about, Kind kind, const std::string& what, const std::string& where, const std::string& text)
{
  Case* const c = !on() || !about.valid() ? nullptr : game::exists(about) ? &make(about) : find(about);
  if (!c)
    return;
  noteCalls(*c);
  Held h;
  h.kind = kind;
  h.what = what;
  h.where = where;
  h.says = h.text = text;
  h.from = about;
  h.proves = evidencerules::usually(kind) | factsOf(c->calls);
  h.backs = c->calls.empty() ? std::string() : c->calls.front();
  h.weight = std::max(evidencerules::worth(Kind::Trace, State::Kept), evidencerules::worth(kind, State::Kept));
  take(h, about);
}

void confessed(const Ped& p, const std::string& says, const std::string& charge)
{
  Held h;
  h.kind = Kind::Confession;
  h.what = "They admitted it";
  h.says = says;
  h.from = p;
  h.backs = charge;
  h.proves = chargelist::facts(charge);
  take(h, p);
}

void blew(const Ped& p)
{
  if (!on())
    return;
  make(p).blew = true;
  look(p);
}

void look(const Ped& p)
{
  if (!on())
    return;
  if (Case* c = find(p); c && !c->closed)
    sync(*c);
}

bool attach(int item, int folder)
{
  const auto h = std::find_if(g_items.begin(), g_items.end(), [item](const Held& i) { return i.id == item; });
  const Case* to = find(folder);
  if (h == g_items.end() || h->tag != kPicked || h->state == State::Match || !open(*h) || (folder != 0 && (!to || to->heard)))
    return false;
  if (h->folder == folder)
    return true;
  makeRoom(folder, to ? kInFolder : kNobodys);
  // (That may have moved it.)
  for (Held& i : g_items)
    if (i.id == item)
    {
      core::log("evidence: you put %d (%s) in folder %d (was %d)", i.id, i.what.c_str(), folder, i.folder);
      i.folder = folder;
      i.guess = folder != 0;
      speaks(i, to);
      ++g_rev;
      return true;
    }
  return false;
}

bool canSwab(const Ped& p)
{
  if (!on() || !game::exists(p) || game::dead(p) || !contacts::inCustody(p) || transport::carrying(p) || backup::medicHas(p))
    return false;
  const Case* c = find(p);
  return !(c && c->swabbed);
}

int swab(const Ped& p)
{
  if (!on())
    return 0;
  Case& c = make(p);
  if (c.swabbed)
    return 0;
  c.swabbed = true;
  c.dnaAt = labTime();
  Held h;
  h.kind = Kind::Swab;
  h.what = "Their DNA sample";
  h.where = radio::district(game::pos(p));
  h.from = p;
  h.id = ++g_next;
  h.at = core::now();
  h.folder = c.id;
  int with = 0;
  for (Held& o : g_items)
    if (dnaOn(o) && open(o) && concerns(o, c))
      toLab(o, c.dnaAt), ++with;
  h.state = State::Lab;
  h.labDone = c.dnaAt;
  g_items.push_back(h);
  ++g_rev;
  core::log("evidence: %s's DNA is at the lab for %.0f s, to be compared with %d thing(s)", c.name.c_str(), c.dnaAt - core::now(), with);
  return with;
}

bool worthSwabbing(const Ped& p, std::string* why)
{
  if (!canSwab(p))
    return false;
  const Case* c = find(p);
  const Held* best = nullptr;
  for (const Held& h : g_items)
    if (dnaOn(h) && !h.police && recent(h) && (h.folder == 0 || (c && h.folder == c->id)) && (!best || h.kind == Kind::Blood))
      best = &h;
  if (!best)
    return false;
  if (why)
    *why = best->kind == Kind::Blood   ? "The lab can compare it with the blood you found."
           : best->kind == Kind::Touch ? "The lab can compare it with what you found."
           : best->kind == Kind::Gun   ? "The lab can look for it on the gun you bagged."
                                       : "The lab can look for it on the weapon you bagged.";
  return true;
}

int strength(int folder)
{
  Case* c = find(folder);
  if (!c)
    return 0;
  std::vector<std::pair<int, int>> all;
  for (const Weighed& w : weighedNow(*c))
    all.push_back({w.strength, court::severity({w.charge})});
  return evidencerules::overall(all);
}

Level level(int folder)
{
  return evidencerules::level(strength(folder));
}

std::string levelText(int folder)
{
  return evidencerules::levelName(level(folder));
}

std::vector<Weighed> weighed(int folder)
{
  Case* c = find(folder);
  return c ? weighedNow(*c) : std::vector<Weighed>();
}

Weighed weighedAs(const Ped& p, const std::string& charge)
{
  Weighed none;
  none.charge = charge;
  if (!on() || !p.valid())
    return none;
  Case& c = make(p);
  weighedNow(c);
  for (const Weighed& w : c.asked)
    if (w.charge == charge)
      return w;
  std::vector<const Held*> of;
  const std::vector<Piece> have = pieces(c.id, &of);
  c.asked.push_back(weighOne(c, charge, have, of, could(c)));
  return c.asked.back();
}

int handIn(const Ped& p)
{
  Case* c = find(p);
  if (!enabled() || (!c && !duty::on()))
    return 0;
  if (!c)
    c = &make(p);
  if (c->closed)
    return c->id;
  c->met = true;
  sync(*c, true);
  if (c->charges.empty() || c->charges.front().rfind("No charges", 0) == 0)
  {
    drop(c->id); // (released at the station: there's no case)
    return 0;
  }
  c->closed = true;
  c->bookedAt = core::now();
  c->fate = Fate::Booked;
  c->name = persona::name(p);
  retitle(*c);
  ++g_rev;
  std::string how;
  for (const Weighed& w : weighedNow(*c))
    how += core::fmt("%s%s %d", how.empty() ? "" : ", ", w.charge.c_str(), w.strength);
  core::log("evidence: %s is booked: folder %d with %d thing(s) goes to court, %s (%d): %s", c->name.c_str(), c->id, inFolder(c->id),
            evidencerules::levelName(level(c->id)), strength(c->id), how.c_str());
  return c->id;
}

bool used()
{
  return enabled();
}

// (Not what comes with any arrest: their record, what you saw, what was in their pockets.)
bool yourWork(int folder)
{
  return std::any_of(g_items.begin(), g_items.end(), [folder](const Held& h) {
    return h.folder == folder && h.tag == kPicked && !h.onThem && !h.guess && h.kind != Kind::Swab && h.state != State::NoMatch;
  });
}

void decided(int folder)
{
  if (Case* c = find(folder))
    c->heard = true, ++g_rev;
}

std::string labLine()
{
  const Held* next = nullptr;
  for (const Held& h : g_items)
    if (h.state == State::Lab && h.kind != Kind::Swab && open(h) && (!next || h.labDone < next->labDone))
      next = &h;
  if (!next)
    return "";
  const int s = std::max(0, int(std::ceil(next->labDone - core::now())));
  return core::fmt(next->kind == Kind::Casing ? "Casings back in %d:%02d" : "DNA back in %d:%02d", s / 60, s % 60);
}

void tick(double now)
{
  static double s_next = 0;
  if (now < s_next && s_next - now < 5.0)
    return;
  s_next = now + 0.5;
  for (size_t i = 0; i < g_items.size(); ++i)
    if (g_items[i].state == State::Lab && now >= g_items[i].labDone)
      fromLab(i, now);
  tellNews(now);
  if (!on())
  {
    g_news.clear(); // (by the next shift it's old news)
    // The shift is over: who you still had was let go. What's with the court stays there.
    if (std::any_of(g_cases.begin(), g_cases.end(), [](const Case& c) { return !c.closed; }) ||
        std::any_of(g_items.begin(), g_items.end(), [](const Held& h) { return h.folder == 0; }))
      clear();
    return;
  }
  people(now);
  tidy(now);
}

// Off duty, or LPDFR stops: only what the court still has to decide on is kept.
void clear()
{
  std::vector<int> open;
  for (const Case& c : g_cases)
    if (!c.closed)
      open.push_back(c.id);
  for (int id : open)
    drop(id);
  g_items.erase(std::remove_if(g_items.begin(), g_items.end(), [](const Held& h) { return h.folder == 0; }), g_items.end());
  g_news.clear();
  ++g_rev;
}

void reload()
{
  g_on = -1;
}
} // namespace evidence
