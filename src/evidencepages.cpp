// The evidence on the screen (evidencepages.h). The pages are the menu's own (ui.h), so they're the same in the police menu
// and on the MDT: who you have something on and how strong it is, one page a person with every charge, what would help and
// what there is, and a page for each thing. How strong a case is, is a word and a bar of four blocks, one for each word.
//
// When something comes in, a small card says what it is, where, whose case, and how the case stands now: on the left above
// the map. What comes in at one moment is one card. In a chase, a fight, a menu or on the MDT it waits.
#include "evidencepages.h"

#include "bare.h"
#include "codefive.h"
#include "curtain.h"
#include "evidence.h"
#include "evidencewords.h"
#include "hud.h"
#include "lang.h"
#include "mdt.h"
#include "menurows.h"
#include "police.h"
#include "repair.h"
#include "rowart.h"
#include "shiftscreen.h"

#include <map>
#include <set>
#include <unordered_map>

namespace evidencepages
{
namespace
{
using evidencerules::Kind;
using evidencerules::State;
using evidencewords::Notice;
using evidencewords::Thing;

// ---- What there is, looked at again a few times a second ----
struct Case
{
  evidence::Folder f;
  std::vector<evidence::Weighed> charges;
  std::vector<evidence::Item> items;
  int strength = -1; // -1: no charges
  bool here = false; // with you: stopped, or in custody
  bool swab = false; // you can take their sample now
  std::string why;   // ... and there's something to compare it with
};
struct All
{
  std::vector<Case> cases;
  std::vector<evidence::Item> loose; // nobody's yet
  double at = -100;
};
All g_all;
bool g_stale = true;
std::unordered_map<int, State> g_known; // everything that has come in, as it was last seen
std::unordered_map<int, int> g_stood;   // how strong each case was, by its folder
std::set<int> g_new;                    // not looked at yet
std::set<int> g_closed;                 // cases that were seen closed
evidencewords::Notices g_waiting;
std::map<int, std::vector<evidence::Weighed>> g_lacked; // the charges of each case, as they were before the booking

void compare(double now);

const All& all()
{
  const double now = core::now();
  if (!g_stale && now >= g_all.at && now - g_all.at < 0.25)
    return g_all;
  g_stale = false;
  g_all.at = now;
  g_all.cases.clear();
  g_all.loose = evidence::items(0);
  const std::vector<Ped> with = contacts::withYou();
  for (const evidence::Folder& f : evidence::folders())
  {
    Case c;
    c.f = f;
    c.items = evidence::items(f.id);
    c.charges = evidence::weighed(f.id);
    c.strength = c.charges.empty() ? -1 : std::max(0, std::min(100, evidence::strength(f.id)));
    const bool there = !f.heard && game::exists(f.who);
    c.here = there && std::find(with.begin(), with.end(), f.who) != with.end();
    c.swab = there && evidence::canSwab(f.who);
    if (c.swab && !evidence::worthSwabbing(f.who, &c.why))
      c.why.clear();
    if (!f.closed && !c.charges.empty())
      g_lacked[f.id] = c.charges;
    g_all.cases.push_back(std::move(c));
  }
  while (g_lacked.size() > 40)
    g_lacked.erase(g_lacked.begin());
  compare(now);
  return g_all;
}

const Case* caseOf(int folder)
{
  for (const Case& c : all().cases)
    if (c.f.id == folder)
      return &c;
  return nullptr;
}

// (Nobody has seen their ID yet: they're "Unknown male" then.)
bool nameless(const std::string& name)
{
  return name.empty() || name.rfind("Unknown", 0) == 0;
}

bool atLab(const evidence::Item& i)
{
  return i.state == State::Lab;
}

// What has come in since the last look goes on the list for the cards.
void compare(double now)
{
  std::set<int> there, stands;
  const auto one = [&](const evidence::Item& i, int folder, int strength) {
    there.insert(i.id);
    const auto it = g_known.find(i.id);
    const bool fresh = it == g_known.end(), answer = !fresh && it->second == State::Lab && i.state == State::Match;
    g_known[i.id] = i.state;
    if (!fresh && !answer)
      return;
    const bool quiet = !answer && evidencewords::quiet(i.kind);
    if (!quiet)
      g_new.insert(i.id);
    const auto before = g_stood.find(folder);
    g_waiting.came(folder, Thing{i.id, i.what, answer ? i.says : i.where, evidencewords::icon(i.kind), quiet}, answer,
                   before == g_stood.end() ? -1 : before->second, strength, now);
  };
  for (const evidence::Item& i : g_all.loose)
    one(i, 0, -1);
  for (const Case& c : g_all.cases)
  {
    for (const evidence::Item& i : c.items)
      one(i, c.f.id, c.strength);
    g_waiting.stands(c.f.id, c.strength);
    g_stood[c.f.id] = c.strength;
    stands.insert(c.f.id);
    if (c.f.closed && g_closed.insert(c.f.id).second) // (handed in: only what comes in from now on is new)
      for (const evidence::Item& i : c.items)
        g_new.erase(i.id);
  }
  // What's gone with its case is forgotten.
  const auto without = [](auto& all, const std::set<int>& kept, auto id) {
    for (auto it = all.begin(); it != all.end();)
      it = kept.count(id(*it)) ? std::next(it) : all.erase(it);
  };
  without(g_new, there, [](int id) { return id; });
  without(g_known, there, [](const auto& e) { return e.first; });
  without(g_stood, stands, [](const auto& e) { return e.first; });
  without(g_closed, stands, [](int id) { return id; });
}

// ---- Words ----
std::string nothing()
{
  return std::string();
}

std::string capital(std::string s)
{
  if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
    s[0] = char(s[0] - 'a' + 'A');
  return s;
}

std::string small(std::string s) // in the middle of a sentence: "a sample", but "DNA" and "9mm"
{
  if (s.size() > 1 && s[0] >= 'A' && s[0] <= 'Z' && ((s[1] >= 'a' && s[1] <= 'z') || (s[0] == 'A' && s[1] == ' ')))
    s[0] = char(s[0] - 'A' + 'a');
  return s;
}

std::string stop(std::string s) // a full stop at its end
{
  if (!s.empty() && s.back() != '.' && s.back() != '!' && s.back() != '?' && s.back() != '"')
    s += '.';
  return s;
}

// What it says, for a line in a list: all of it, or its first sentence, or not there.
std::string shortly(const std::string& says)
{
  constexpr size_t kMost = 90;
  if (says.size() <= kMost)
    return says;
  const size_t end = says.find(". ");
  return end != std::string::npos && end < kMost ? says.substr(0, end + 1) : std::string();
}

std::string itemsText(size_t n)
{
  return n == 1 ? std::string("1 item") : core::fmt("%d items", int(n));
}

std::string goneText()
{
  return "This case isn't there any more";
}

ui::Item row(ui::Item it, int icon, const std::string& under, int meter = -1)
{
  it.icon = icon;
  it.under = under;
  it.meter = meter;
  return it;
}

// How far the lab is with it, or what it found.
std::string labText(const evidence::Item& i)
{
  switch (i.state)
  {
  case State::Lab: return "At the lab";
  case State::Match: return "The lab found a match";
  case State::NoMatch: return "The lab found no match";
  case State::Kept: break;
  }
  return "";
}

// Without a judge: they're gone.
std::string noHearing(evidence::Fate f)
{
  return f == evidence::Fate::Dead ? "There's no hearing without them." : "What you have still counts if you catch them.";
}

void openItem(int id);

ui::Item itemRow(const evidence::Item& i)
{
  // Where it's from and what it says; what the lab makes of it counts more than where it was.
  std::string under = capital(shortly(i.says));
  if (i.state == State::Lab || (i.state != State::Kept && under.empty()))
    under = labText(i);
  else if (under.empty() || (i.state == State::Kept && under.size() + i.where.size() < 80 && !i.where.empty()))
    under = under.empty() ? capital(i.where) : stop(capital(i.where)) + " " + under;
  ui::Item it = row(ui::link(i.what, "", [id = i.id] { openItem(id); }), evidencewords::icon(i.kind), under);
  if (atLab(i))
    it.value = [done = i.labDone] { return evidencewords::clock(done - core::now()); };
  if (atLab(i))
    it.desc = "The lab is comparing it. The answer comes over the radio.";
  else if (!i.says.empty() && shortly(i.says) != i.says)
    it.desc = i.says;
  else if (!i.where.empty() && i.state != State::Kept)
    it.desc = stop(capital(i.where));
  it.color = i.state == State::Match ? ui::kGreen : i.state == State::Lab ? ui::kAmber : i.state == State::NoMatch ? ui::kGrey : 0;
  return it;
}

void labRow(ui::Items& items, const std::vector<const evidence::Item*>& there)
{
  if (there.empty())
    return;
  double first = there[0]->labDone;
  std::vector<std::string> what;
  for (const evidence::Item* i : there)
  {
    first = std::min(first, i->labDone);
    what.push_back(i->what);
  }
  items.push_back(row(ui::info("At the lab", [first] { return evidencewords::clock(first - core::now()); },
                               "The lab compares it with the DNA samples and the guns you have. The answer comes over the radio."),
                      rowart::kSwab, joined(what)));
}

// ---- Every case ----
void howItStarts(ui::Items& items)
{
  items.push_back(row(ui::info("Nothing yet", nothing, "The more there is behind a charge, the harder it is for a judge to throw it out."), 0,
                      "What you find and what people tell you is kept here."));
  items.push_back(ui::section("Where it comes from"));
  items.push_back(row(ui::info("On people and in their cars", nothing,
                               "What you find on somebody goes into their case by itself, and so does what the breathalyzer says."),
                      rowart::kGun, "Pat them down and search the car."));
  items.push_back(row(ui::info("On the ground", nothing,
                               "Guns, casings and blood lie where it happened. With your light on them they get a marker: walk up and pick them up."),
                      rowart::kLight, "Shine your flashlight over the scene."));
  items.push_back(row(ui::info("What people say", nothing, "Ask what happened. Somebody who admits it makes your case."), rowart::kSaid,
                      "The caller, witnesses, the suspect."));
  items.push_back(row(ui::info("The lab", nothing, "The lab compares the sample with blood and with things that were touched. It takes a minute or two."),
                      rowart::kSwab, "Take a DNA sample of somebody in custody."));
}

ui::Item caseRow(const Case& c, const std::string& under, const std::string& desc)
{
  ui::Item it = row(ui::link(c.f.name, desc, [id = c.f.id] { openFolder(id); }), rowart::kNone, under, c.strength);
  it.value = [s = c.strength] { return std::string(s < 0 ? "No charges" : evidencewords::word(s)); };
  return it;
}

// FALSE: there's nothing to show, and the page says why.
bool usable(ui::Items& items)
{
  if (evidence::on() || !evidence::folders().empty())
    return true;
  if (!career::enabled())
    items.push_back(row(ui::info("Career mode is off", nothing, "You can turn it on the next time you go on duty."), 0,
                        "Evidence counts in career mode, where a judge looks at it."));
  else
    items.push_back(row(ui::info("Evidence is off", nothing, "evidence = 1 in lpdfr.ini turns it on."), 0, "It's turned off in lpdfr.ini."));
  return false;
}

void build(ui::Items& items)
{
  if (!usable(items))
    return;
  const All& a = all();
  if (a.cases.empty() && a.loose.empty())
    return howItStarts(items);
  std::vector<const evidence::Item*> lab;
  std::vector<const Case*> court, gone;
  bool open = false;
  for (const Case& c : a.cases)
  {
    for (const evidence::Item& i : c.items)
      if (atLab(i))
        lab.push_back(&i);
    if (c.f.closed || c.f.heard)
    {
      court.push_back(&c);
      continue;
    }
    if (c.f.fate != evidence::Fate::Open)
    {
      gone.push_back(&c);
      continue;
    }
    if (!open)
      open = true, items.push_back(ui::section("Open cases"));
    const int fresh = int(std::count_if(c.items.begin(), c.items.end(), [](const evidence::Item& i) { return g_new.count(i.id) > 0; }));
    std::string under = c.f.title.empty() ? itemsText(c.items.size()) : c.f.title + ", " + itemsText(c.items.size());
    if (fresh)
      under += ", " + core::fmt("%d new", fresh);
    // What would do the most for it: what's missing for the weakest charge.
    std::string help;
    int weakest = 101;
    for (const evidence::Weighed& w : c.charges)
      if (!w.missing.empty() && w.strength < weakest)
        weakest = w.strength, help = w.missing[0];
    items.push_back(caseRow(c, under,
                            c.strength < 0 ? "No charges against them yet."
                            : help.empty() ? std::string(evidencewords::outlook(c.strength)) + "."
                                           : std::string(evidencewords::outlook(c.strength)) + ". What would help: " + stop(small(help))));
  }
  for (const evidence::Item& i : a.loose)
    if (atLab(i))
      lab.push_back(&i);
  if (!a.loose.empty())
  {
    items.push_back(ui::section("Nobody's yet"));
    for (const evidence::Item& i : a.loose)
    {
      ui::Item it = itemRow(i);
      if (it.desc.empty())
        it.desc = "You don't know whose it is yet.";
      items.push_back(it);
      g_new.erase(i.id);
    }
  }
  if (!lab.empty())
    items.push_back(ui::section("Under way"));
  labRow(items, lab);
  if (!court.empty())
    items.push_back(ui::section("With the court"));
  for (const Case* c : court)
    items.push_back(caseRow(*c, std::string(c->f.heard ? "Heard" : "Waiting for the hearing") + ", " + itemsText(c->items.size()),
                            c->f.heard ? "How it went is under Court cases." : "Handed in when they were booked. The hearing is under Court cases."));
  if (!gone.empty())
    items.push_back(ui::section("No hearing"));
  for (const Case* c : gone)
    items.push_back(caseRow(*c, c->f.title + ", " + itemsText(c->items.size()), noHearing(c->f.fate)));
}

// ---- One of them ----
void takeSample(int folder)
{
  const Case* c = caseOf(folder);
  g_stale = true;
  if (!c || !game::exists(c->f.who) || !evidence::canSwab(c->f.who))
    return;
  const Ped who = c->f.who;
  core::log("evidence: a DNA sample of %s, from their page", c->f.name.c_str());
  ui::close(); // (you see yourself take it)
  evidence::takeSample(who);
}

void buildFolder(int id, ui::Items& items)
{
  const Case* c = caseOf(id);
  if (!c)
  {
    items.push_back(row(ui::info(goneText(), nothing), 0, "Go back for the ones you have."));
    return;
  }
  for (const evidence::Item& i : c->items)
    g_new.erase(i.id);
  const ui::Item sample = row(ui::action("Take a DNA sample",
                                         "A swab from the inside of their cheek. The lab compares it with the blood and the things that were "
                                         "touched, and calls you in a minute or two.",
                                         [id] { takeSample(id); }),
                              rowart::kSwab, c->why.empty() ? std::string("There's nothing to compare it with yet.") : c->why);
  if (!c->why.empty())
    items.push_back(ui::colored(sample, ui::kGreen));
  if (c->f.closed)
    items.push_back(row(ui::info("With the court", nothing, "They're booked, and this went to court with them. The hearing is under Court cases."), 0,
                        c->f.heard ? "The judge has decided: nothing more goes in." : "What comes in before the hearing still counts."));
  else if (c->f.fate != evidence::Fate::Open)
    items.push_back(row(ui::info(c->f.fate == evidence::Fate::Dead ? "They're dead" : "They got away", nothing), 0, noHearing(c->f.fate)));
  if (c->strength >= 0)
    items.push_back(strengthRow("The case", c->strength, evidencewords::outlook(c->strength),
                                "A judge looks at every charge by itself and at what backs it up. What nothing backs up is thrown out."));
  std::vector<std::pair<int, std::string>> help; // the weakest charge's first
  if (c->charges.empty())
    items.push_back(row(ui::info("No charges yet", nothing, "They're charged with what they did in front of you. You can add charges yourself on their page."), 0,
                        "A case needs a charge that the evidence belongs to."));
  else
    items.push_back(ui::section("Charges"));
  const bool over = c->f.heard || c->f.fate == evidence::Fate::Dead;
  for (const evidence::Weighed& w : c->charges)
  {
    items.push_back(chargeRow(w, !over));
    for (const std::string& m : w.missing)
      if (std::none_of(help.begin(), help.end(), [&](const auto& h) { return h.second == m; }))
        help.push_back({w.strength, m});
  }
  std::stable_sort(help.begin(), help.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (!over && !help.empty())
  {
    items.push_back(ui::section("What would help"));
    for (size_t i = 0; i < help.size() && i < 5; ++i)
      items.push_back(ui::info(capital(help[i].second), nothing, "You can still get this."));
  }
  if (c->here)
    items.push_back(row(ui::link("Commands", "Everything you can do with them.",
                                 [who = c->f.who] {
                                   if (game::exists(who))
                                     contacts::openFor(who);
                                   g_stale = true;
                                 }),
                        0, "Search them, ask them, add a charge."));
  if (c->swab && c->why.empty())
    items.push_back(sample);
  items.push_back(ui::section("Evidence"));
  if (c->items.empty())
    items.push_back(row(ui::info("Nothing yet", nothing, "What you find on them and what people tell you is listed here."), 0,
                        c->f.closed ? "They were booked without any." : "Pat them down, search their car and ask what happened."));
  for (const evidence::Item& i : c->items)
    items.push_back(itemRow(i));
}

// ---- One thing ----
const evidence::Item* find(int id, const Case** in)
{
  *in = nullptr;
  for (const evidence::Item& i : all().loose)
    if (i.id == id)
      return &i;
  for (const Case& c : g_all.cases)
    for (const evidence::Item& i : c.items)
      if (i.id == id)
      {
        *in = &c;
        return &i;
      }
  return nullptr;
}

std::string since(double at)
{
  const int m = int((core::now() - at) / 60.0);
  return m < 1 ? std::string("Just now") : m == 1 ? std::string("1 minute ago") : core::fmt("%d minutes ago", m);
}

void putWith(int item, int folder)
{
  g_stale = true;
  if (!evidence::attach(item, folder))
  {
    core::log("evidence: item %d can't go into case %d", item, folder);
    return;
  }
  core::log("evidence: you put item %d into case %d", item, folder);
  ui::pop();
  if (folder)
    openFolder(folder); // (you see what it did for the case)
}

// Its page has its name for a title. (One too long for that stands in the first row.)
bool titled(const evidence::Item& i)
{
  return i.what.size() <= 32;
}

void buildItem(int id, ui::Items& items)
{
  const Case* c = nullptr;
  const evidence::Item* i = find(id, &c);
  if (!i)
  {
    items.push_back(row(ui::info("It isn't there any more", nothing), 0, "Go back for the ones you have."));
    return;
  }
  g_new.erase(id);
  if (!titled(*i))
    items.push_back(row(ui::info(i->what, nothing), evidencewords::icon(i->kind), ""));
  if (!i->says.empty())
    items.push_back(ui::info(capital(i->says), nothing));
  if (!i->where.empty())
    items.push_back(ui::info(i->kind == Kind::Statement || i->kind == Kind::Confession ? "Where" : "Found", [w = capital(i->where)] { return w; }));
  items.push_back(ui::info("When", [at = i->at] { return since(at); }));
  if (atLab(*i))
    items.push_back(ui::colored(ui::info("At the lab", [done = i->labDone] { return "answer in " + evidencewords::clock(done - core::now()); },
                                         "The answer comes over the radio, also after they're booked."),
                                ui::kAmber));
  else if (i->state != State::Kept)
    items.push_back(ui::colored(ui::info(labText(*i), nothing, i->state == State::Match ? "That's hard to argue with in court." : "It's from somebody else."),
                                i->state == State::Match ? ui::kGreen : ui::kGrey));
  if (c)
  {
    items.push_back(row(ui::link(nameless(c->f.name) ? std::string("In their case") : "In the case against " + c->f.name, "Everything there is against them.",
                                 [folder = c->f.id] { openFolder(folder); }),
                        0, ""));
    if (!c->f.heard && i->guess && i->state != State::Match)
      items.push_back(ui::action("It isn't theirs after all", "Out of their case again.", [id] { putWith(id, 0); }));
    return;
  }
  if (!atLab(*i) && (i->kind == Kind::Blood || i->kind == Kind::Touch))
    items.push_back(row(ui::info("The lab can tell whose it is", nothing, "Take the sample once they're in custody and next to you: it's on their page."), rowart::kSwab,
                        "It needs a DNA sample to compare it with."));
  items.push_back(ui::section("Whose is it?"));
  bool any = false;
  for (const Case& o : all().cases)
    if (!o.f.heard && o.f.fate != evidence::Fate::Dead)
    {
      any = true;
      ui::Item it = row(ui::action(o.f.name, "Put it into their case.", [id, folder = o.f.id] { putWith(id, folder); }), 0, o.f.title, o.strength);
      it.value = [s = o.strength] { return std::string(s < 0 ? "No charges" : evidencewords::word(s)); };
      items.push_back(it);
    }
  if (!any)
    items.push_back(row(ui::info("There's no open case", nothing, "Then you can say whose it is, right here."), 0, "The people you stop or arrest are listed here."));
}

void openItem(int id)
{
  const Case* c = nullptr;
  const evidence::Item* i = find(id, &c);
  ui::push({i && titled(*i) ? i->what : std::string("Evidence"), [id](ui::Items& items) { buildItem(id, items); }});
}

// ===================================================================================================================
// The card: what has just come in.
struct Line
{
  std::string text;
  float x = 0, y = 0, size = 0;
  uint32_t color = 0;
  int icon = 0, font = 0;
};
struct Card
{
  Notice n;
  std::string who;
  double up = 0, life = 0; // seconds it has been seen, and will be
  double moved = 0;        // since the bar began to move
  float shown = 0.f;       // 0 to 1: it slides in and out
  bool on = false;
  // As it's laid out, from its own top.
  std::vector<Line> lines;
  float h = 0.f, bar = -1.f, rule = -1.f;
  double laid = -1;
};
Card g_card;
double g_painted = -1; // the last frame it was on the screen

constexpr float kX = 0.012f, kW = 0.235f, kBottom = 0.775f; // on the left, above the map
constexpr float kBareX = 0.016f, kBareW = 0.250f, kBareBottom = 0.755f;
constexpr float kBarW = 0.112f;
constexpr uint32_t kTape = 0xFFC43DFF; // the yellow of an evidence bag
constexpr double kBarAt = 0.55, kBarTakes = 0.9;

float ease(float t)
{
  t = std::max(0.f, std::min(1.f, t));
  return 1.f - (1.f - t) * (1.f - t) * (1.f - t);
}

float wide(const std::string& s, float size)
{
  if (bare::on())
    return bare::width(s, size);
  const float w = getTextWidth(s.c_str(), size);
  return w > 0.f ? w : langrules::width(s) * size * 0.31f;
}

float aspect() // the window's height over its width
{
  constexpr float kEm = 5.929f; // "Leonida 0123" in Segoe UI SemiBold, in letters' heights
  const float w = getTextWidth("Leonida 0123", 0.0185f);
  return w > 0.f ? w / kEm / 0.0185f : 9.f / 16.f;
}

void lay(Card* c)
{
  const bool words = bare::on();
  const float room = words ? kBareW : kW - 0.026f, left = words ? 0.f : 0.014f;
  c->lines.clear();
  float y = words ? 0.f : 0.009f;
  const auto put = [&](const std::string& s, float size, float pitch, uint32_t color, float in = 0.f, int icon = 0) {
    bool first = true;
    for (const std::string& l : menurows::wrap(lang::tr(s), room - in, [size](const std::string& t) { return wide(t, size); }))
    {
      c->lines.push_back({l, left + in, y, size, color, first ? icon : 0, 0});
      first = false, y += pitch;
    }
  };
  const char* const tag = c->n.lab ? "Lab" : "Evidence";
  if (words)
    put(tag, bare::kText, bare::kLine, bare::lifted(kTape));
  else
  {
    c->lines.push_back({lang::upper(lang::tr(tag)), left, y, 0.0112f, 0x0B1220FF, 0, 2});
    y += 0.0245f;
  }
  // What it is: up to three of them by name.
  const std::vector<Thing> t = evidencewords::together(c->n.things);
  const size_t named = t.size() <= 3 ? t.size() : 2;
  const float size = words ? bare::kText : 0.0158f, pitch = words ? bare::kLine : 0.0205f, in = words ? 0.f : 0.0158f * aspect() + 0.006f;
  const float small = words ? bare::kSmall : 0.0134f, smallPitch = words ? 0.0215f : 0.0178f;
  bool same = true;
  for (size_t i = 0; i < named; ++i)
  {
    put(t[i].what, size, pitch, 0xFFFFFFFF, in, t[i].icon);
    same = same && t[i].where == t[0].where;
  }
  if (t.size() > named)
    put(core::fmt("and %d more", int(t.size() - named)), size, pitch, 0xFFFFFFFF, in);
  else if (same && !t.empty())
  {
    const std::string where = capital(shortly(t[0].where));
    if (!where.empty())
      put(where, small, smallPitch, words ? bare::kDim : 0xA9B6C8FF, in);
  }
  // Whose, and what it does for the case.
  c->rule = c->bar = -1.f;
  if (words)
    y += 0.004f;
  else
    y += 0.004f, c->rule = y, y += 0.007f;
  if (c->n.folder == 0)
    put("You don't know whose it is yet.", small, smallPitch, words ? bare::kDim : 0xC9D6EAFF);
  else
  {
    put(nameless(c->who) ? std::string("For their case") : "Case against " + c->who, small, smallPitch, words ? bare::kDim : 0xC9D6EAFF);
    if (c->n.to < 0)
      put("No charges yet", small, smallPitch, words ? bare::kDim : 0xA9B6C8FF);
    else
      c->bar = y, y += words ? bare::kLine : 0.0205f;
  }
  c->h = y + (words ? 0.f : 0.007f);
}

const rowart::Pen& pen()
{
  static const rowart::Pen k{[](const std::vector<float>& xy, uint32_t c) {
                               if (c & 0xFF)
                                 drawPoly(xy.data(), int(xy.size() / 2), c);
                             },
                             [](float x1, float y1, float x2, float y2, float w, uint32_t c) {
                               if (c & 0xFF)
                                 drawLine(x1, y1, x2, y2, w, c);
                             }};
  return k;
}

void paint(double now)
{
  Card& c = g_card;
  if (!c.on || c.shown <= 0.f)
    return;
  g_painted = now;
  const bool words = bare::on();
  const float a = ease(c.shown), top = (words ? kBareBottom : kBottom) - c.h, x = words ? kBareX : kX - (1.f - a) * 0.012f;
  if (!words)
  {
    drawRect(x + 0.003f, top + 0.004f, kW, c.h, bare::faded(0x00000060, a));
    drawRect(x, top, kW, c.h, bare::faded(0x0B1220EA, a));
    drawRect(x, top, 0.0028f, c.h, bare::faded(kTape, a));
    if (c.rule >= 0.f)
      drawRect(x + 0.014f, top + c.rule, kW - 0.026f, 0.0010f, bare::faded(0xFFFFFF1C, a));
  }
  for (const Line& l : c.lines)
  {
    const float lx = x + l.x, ly = top + l.y;
    if (words)
      bare::words(l.text, lx, ly, l.size, bare::faded(l.color, a));
    else if (l.font)
    {
      const float w = std::max(getTextWidth(l.text.c_str(), l.size), langrules::width(l.text) * l.size * 0.27f) * 0.96f + 0.012f;
      drawRect(lx, ly, w, 0.0168f, bare::faded(kTape, a));
      drawTextFont(l.text.c_str(), lx + w * 0.5f, ly + 0.0014f, l.size, bare::faded(l.color, a), 1, l.font);
    }
    else
      drawText(l.text.c_str(), lx, ly, l.size, bare::faded(l.color, a), 0);
    if (l.icon && !words)
      rowart::icon(pen(), l.icon, x + 0.014f, ly + 0.0030f, 0.0158f, aspect(), bare::faded(0x8FB0E8FF, a), bare::faded(0x0B1220FF, a));
  }
  if (c.bar < 0.f)
    return;
  // From where the case stood to where it stands now; the word follows as the bar gets there.
  const int from = c.n.from < 0 ? 0 : std::min(c.n.from, c.n.to), to = c.n.to;
  const float t = ease(float((c.moved - kBarAt) / kBarTakes)), was = evidencewords::filled(from), full = evidencewords::filled(to);
  const float is = was + (full - was) * t, y = top + c.bar;
  const int at = t >= 1.f || to <= 0 ? to : std::max(1, evidencewords::kFrom[std::min(3, int(is * 4.f))]); // (as strong as the bar says)
  const uint32_t color = evidencewords::color(at);
  const float lit = std::max(0.f, 1.f - float(std::max(0.0, c.moved - kBarAt - kBarTakes)) / 1.2f);
  const uint32_t fresh = bare::faded(0xFFFFFFFF, a * (0.35f + 0.65f * lit));
  std::string word = lang::tr(evidencewords::word(at));
  if (from > 0 && evidencewords::grade(at) > evidencewords::grade(from))
    word = lang::tr(evidencewords::word(from)) + " \xE2\x80\xBA " + word;
  if (words)
  {
    bare::meter(x, y + 0.0095f, kBarW, 0.0045f, is, bare::lifted(color), a, lit > 0.f ? was : 2.f, 0xFFFFFFFF);
    bare::words(word, x + kBarW + 0.009f, y, bare::kText, bare::faded(bare::lifted(color), a));
    return;
  }
  rowart::meter(pen(), x + 0.014f, y + 0.0062f, kBarW, 0.0085f, is, bare::faded(color, a), bare::faded(0xFFFFFF22, a), lit > 0.f ? was : 2.f, fresh);
  drawText(word.c_str(), x + kW - 0.012f, y + 0.0005f, 0.0152f, bare::faded(color, a), 2);
}

// Your eyes are on something else, or the screen is taken: it waits.
bool busy()
{
  const Ped me = game::me();
  return !duty::on() || !game::exists(me) || game::dead(me) || ui::isOpen() || mdt::up() || shiftscreen::up() || repair::up() ||
         pursuit::active() || codefive::working() || scene::fistfight() || !scene::attackers().empty();
}

double lifeOf(const Notice& n)
{
  return std::min(8.0, 4.0 + 0.7 * double(std::min<size_t>(n.things.size(), 3) - 1) + (n.to >= 0 ? 1.0 : 0.0));
}

void step(double now, double dt)
{
  Card& c = g_card;
  if (!c.on && g_waiting.empty())
    return;
  bool wait = busy();
  if (!c.on && !wait && g_waiting.next(now, &c.n))
  {
    const evidence::Folder* f = c.n.folder ? evidence::folder(c.n.folder) : nullptr;
    if (c.n.folder && (!f || f->heard))
      return core::log("evidence: %s isn't shown any more: that case is closed", c.n.things[0].what.c_str());
    c.on = true;
    c.who = f ? f->name : std::string();
    c.up = c.moved = 0, c.shown = 0.f, c.laid = -1;
    c.life = lifeOf(c.n);
    core::log("evidence: on the screen: %s%s, %s, %d -> %d", c.n.things[0].what.c_str(),
              c.n.things.size() > 1 ? core::fmt(" and %d more", int(c.n.things.size()) - 1).c_str() : "",
              c.n.folder ? c.who.c_str() : "nobody's yet", c.n.from, c.n.to);
  }
  if (!c.on)
    return;
  // More of the same while it's up: one card, a little longer.
  Notice more;
  if (!wait && c.up < c.life && g_waiting.take(c.n.folder, c.n.lab, &more))
  {
    c.n.things.insert(c.n.things.end(), more.things.begin(), more.things.end());
    if (c.moved > kBarAt)
      c.n.from = c.n.to, c.moved = kBarAt;
    c.n.to = more.to;
    c.life = std::min(14.0, std::max(c.life, c.up + lifeOf(more)));
    c.laid = -1;
  }
  if (c.laid < 0 || now - c.laid > 0.5 || now < c.laid)
    lay(&c), c.laid = now;
  // The Bare look: the words down the left may reach that far.
  if (bare::on() && bare::columnEnd() + 0.016f > kBareBottom - c.h)
    wait = true;
  const bool going = wait || c.up >= c.life;
  c.shown = std::max(0.f, std::min(1.f, c.shown + float(dt / (going ? -0.18 : 0.25))));
  if (!going)
    c.up += dt, c.moved += dt;
  else if (c.up >= c.life && c.shown <= 0.f)
    c.on = false;
  else if (c.shown <= 0.f && c.up > 0.0)
  {
    // (It was cut short: once more, or not at all when it had nearly gone.)
    if (c.life - c.up < 1.5)
      c.on = false;
    else
      c.up = 0, c.moved = std::min(c.moved, kBarAt);
  }
}
} // namespace

std::string joined(const std::vector<std::string>& all)
{
  std::string s;
  for (size_t i = 0; i < all.size(); ++i)
    s += (i == 0 ? "" : i + 1 == all.size() ? " and " : ", ") + (i ? small(all[i]) : all[i]);
  return s;
}

ui::Item strengthRow(const std::string& label, int strength, const std::string& under, const std::string& desc)
{
  // (With nothing at all the line under it says so.)
  return row(ui::info(label, [word = strength <= 0 && !under.empty() ? "" : evidencewords::word(strength)] { return std::string(word); }, desc), 0, under,
             strength);
}

ui::Item chargeRow(const evidence::Weighed& w, bool open)
{
  return strengthRow(w.charge, w.strength, w.by.empty() ? std::string("Nothing backs this up yet") : capital(joined(w.by)),
                     std::string(evidencewords::outlook(w.strength)) + "." +
                         (w.missing.empty() || !open ? std::string() : " What would help: " + stop(small(joined(w.missing)))));
}

std::string lacked(int folder, const std::string& charge)
{
  const auto it = g_lacked.find(folder);
  if (it != g_lacked.end())
    for (const evidence::Weighed& w : it->second)
      if (w.charge == charge)
        return small(joined(w.missing));
  return "";
}

void open()
{
  g_stale = true;
  ui::push({"Evidence", build});
}

void openFolder(int id)
{
  g_stale = true;
  const Case* c = caseOf(id);
  ui::push({c ? c->f.name : std::string("Case"), [id](ui::Items& items) { buildFolder(id, items); }});
}

int badge()
{
  return int(g_new.size());
}

std::string summary()
{
  if (!evidence::on())
    return "";
  int open = 0, lab = 0;
  const All& a = all();
  for (const Case& c : a.cases)
  {
    open += c.f.closed || c.f.fate != evidence::Fate::Open ? 0 : 1;
    lab += int(std::count_if(c.items.begin(), c.items.end(), atLab));
  }
  lab += int(std::count_if(a.loose.begin(), a.loose.end(), atLab));
  std::string s = open == 0 ? std::string() : open == 1 ? std::string("1 open case") : core::fmt("%d open cases", open);
  if (lab)
    s += (s.empty() ? "" : ", ") + core::fmt("%d at the lab", lab);
  return s;
}

void draw(double now)
{
  static double s_last = 0;
  const double dt = std::max(0.0, std::min(0.1, now - s_last));
  s_last = now;
  if (evidence::on())
    all();
  if (curtain::aside() || input::screenTaken()) // (nobody can see it: it stands still)
    return;
  step(now, dt);
  paint(now);
}

void redraw()
{
  const double now = core::now();
  if (now - g_painted < 0.5 && !curtain::aside() && !input::screenTaken())
    paint(now);
}

void clear()
{
  g_all = All{};
  g_stale = true;
  g_known.clear();
  g_stood.clear();
  g_new.clear();
  g_closed.clear();
  g_waiting.clear();
  g_lacked.clear();
  g_card = Card{};
}
} // namespace evidencepages
