// Court: what happens after booking. Everyone you book (or a transport takes to jail) goes before a judge a few
// minutes later, and you hear how it went: charges dropped, a plea deal, a fine, probation, jail or prison, by
// how serious the charges are and the person's record. The cases of this game are on the police computer.
#include "api.h"
#include "evidence.h"
#include "evidencepages.h"
#include "evidencewords.h"
#include "police.h"

#include <algorithm>
#include <cctype>

namespace career
{
void strongCase(); // (career.cpp) somebody convicted on a strong case
}

namespace court
{
namespace
{
// Career mode, with their evidence (evidence.h): how each charge stood when the judge had it, and what came of it.
struct Point
{
  std::string charge;
  int strength = 0; // 0 to 100 (evidencerules::level says it in a word)
  bool stands = false;
  std::string why; // a sentence
};
struct Case
{
  std::string name;
  std::vector<std::string> charges;
  std::vector<chargelist::Proof> proof; // career mode: what backs each up (empty: nobody looks)
  int priors = 0;
  double filedAt = 0, hearingAt = 0;
  bool decided = false;
  std::string outcome; // "Sentenced to 18 months in state prison"
  std::string detail;  // the plea, which charges stuck
  bool convicted = false;
  bool filmed = false; // the arrest is on a body camera
  int folder = 0;      // the evidence handed in with them (evidence.h)
  int strength = -1;   // of the whole case, once it was decided on the evidence (-1: it wasn't, or not yet)
  std::vector<Point> points; // ... and each charge
};
std::vector<Case> g_cases;
int g_convictions = 0;

std::string lower(std::string s)
{
  for (char& c : s)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// How serious a charge is (points; 1 a minor offence, 10 the worst).
int weight(const std::string& charge)
{
  const std::string c = lower(charge);
  struct Rule
  {
    const char* word;
    int points;
  };
  static const Rule rules[] = {
      {"manslaughter", 8}, {"convicted felon", 5}, {"aggravated", 5}, {"arson", 5}, {"stalking", 3}, {"fraud", 3},
      {"paraphernalia", 1}, {"open container", 1}, {"careless", 1}, {"false name", 1}, {"loitering", 1},
      {"attempted murder", 9}, {"murder", 10}, {"homicide", 10}, {"kidnap", 9},       {"armed robbery", 7},
      {"robbery", 6},     {"carjack", 6},    {"shots", 6},            {"shooting", 6},     {"assault on a police", 5},
      {"battery on a law", 5}, {"discharging a firearm", 6}, {"controlled substance", 4},
      {"burglary", 4},    {"break-in", 4},   {"felony evading", 4},   {"stolen vehicle", 4}, {"grand theft", 4},
      {"trafficking", 5}, {"drug deal", 4},  {"weapon", 3},           {"brandish", 3},     {"assault", 3},
      {"firearm", 3},
      {"battery", 3},     {"domestic", 3},   {"dui", 3},              {"warrant", 3},      {"hit and run", 4},
      {"contraband", 2},  {"possession", 2}, {"resisting", 2},        {"vandalism", 2},    {"trespass", 1},
      {"shoplift", 1},    {"disorderly", 1}, {"license", 1},          {"drunk", 1},        {"panhandl", 1},
  };
  for (const Rule& r : rules)
    if (c.find(r.word) != std::string::npos)
      return r.points;
  return 2;
}

std::string months(int m)
{
  if (m >= 24 && m % 12 == 0)
    return core::fmt("%d years", m / 12);
  return core::fmt("%d month%s", m, m == 1 ? "" : "s");
}

void sentence(Case& c, const std::vector<std::string>& stand, const std::string& thrownOut, const std::string& settled = "");

// How serious they are together.
struct Grave
{
  int total = 0, worst = 0;
};
Grave grave(const std::vector<std::string>& charges)
{
  Grave g;
  for (const std::string& ch : charges)
  {
    const int w = weight(ch);
    g.total += w;
    g.worst = std::max(g.worst, w);
  }
  return g;
}

// Career mode: every charge stands or falls with what there is behind it at this moment (what the lab found since the
// arrest counts too). FALSE: there's no evidence to go by.
bool onEvidence(Case& c)
{
  if (c.folder == 0 || !career::enabled())
    return false;
  const std::vector<evidence::Weighed> all = evidence::weighed(c.folder);
  if (all.empty())
    return false;
  c.decided = true;
  c.strength = evidence::strength(c.folder);
  std::vector<std::string> stand, out, bogus;
  std::string log;
  const Point* best = nullptr;
  c.points.reserve(all.size());
  for (const evidence::Weighed& w : all)
  {
    const float chance = evidencerules::outChance(w.nothing ? 0 : w.strength, career::investigator());
    Point p;
    p.charge = w.charge;
    p.strength = w.nothing ? 0 : w.strength;
    p.stands = !w.nothing && core::randFloat(0.f, 1.f) >= chance;
    p.why = p.stands ? w.held : w.lost;
    c.points.push_back(p);
    (p.stands ? stand : out).push_back(p.charge);
    if (w.nothing)
      bogus.push_back(p.charge);
    // What the verdict is about: the most serious one that stands, else the most serious of all.
    const Point& now = c.points.back();
    if (!best || (now.stands && !best->stands) || (now.stands == best->stands && weight(now.charge) > weight(best->charge)))
      best = &now;
    log += core::fmt("%s%s %d %s", log.empty() ? "" : ", ", w.charge.c_str(), p.strength, p.stands ? "stands" : "out");
  }
  core::log("court: %s: on the evidence in folder %d (%d): %s", c.name.c_str(), c.folder, c.strength, log.c_str());
  evidence::decided(c.folder);
  if (!bogus.empty())
    career::bogusCharges(chargelist::names(bogus), severity(bogus) >= 5);
  if (stand.empty())
  {
    c.outcome = "Case thrown out";
    c.detail = best->why;
    return true;
  }
  std::string lost;
  if (!out.empty())
  {
    const auto first = std::find_if(c.points.begin(), c.points.end(), [](const Point& p) { return !p.stands; });
    lost = " " + core::fmt("Thrown out: %s.", chargelist::names(out).c_str()) + (out.size() == 1 ? " " + first->why : std::string());
  }
  sentence(c, stand, lost, " " + best->why);
  // (Any warrant is a strong case: this is for the ones you worked for.)
  if (evidencerules::level(best->strength) >= evidencerules::Level::Strong && evidence::yourWork(c.folder))
    career::strongCase();
  return true;
}

void decide(Case& c)
{
  if (onEvidence(c))
    return;
  c.decided = true;
  // In career mode the judge looks at what there is behind each charge you added.
  const chargelist::Heard heard =
      chargelist::hear(c.charges, c.proof, career::investigator(), [] { return core::randFloat(0.f, 1.f); });
  if (!heard.out.empty())
    core::log("court: %s: thrown out: %s (%d with nothing behind them)", c.name.c_str(), chargelist::names(heard.out).c_str(),
              int(heard.bogus.size()));
  if (!heard.bogus.empty())
    career::bogusCharges(chargelist::names(heard.bogus), severity(heard.bogus) >= 5);
  if (heard.stand.empty())
  {
    c.outcome = "Case thrown out";
    c.detail = "The judge found no evidence for " + chargelist::names(heard.out) + ".";
    return;
  }
  const std::string thrownOut = heard.out.empty() ? std::string() : " Thrown out, no evidence: " + chargelist::names(heard.out) + ".";
  const int worst = grave(heard.stand).worst;
  // A thin case (one minor charge) may be dropped.
  int dropChance = heard.stand.size() == 1 && worst <= 2 ? 25 : worst <= 3 ? 8 : 3;
  // Drunk driving: the field test alone is an officer's word, a breath test is a number, and the two together hold.
  if (worst <= 3)
    for (const std::string& ch : heard.stand)
      if (ch.rfind("DUI (", 0) == 0)
      {
        const bool number = ch.find("BAC") != std::string::npos, field = ch.find("field") != std::string::npos;
        dropChance = number && field ? 2 : number ? std::min(dropChance, 8) : std::max(dropChance, 20);
        core::log("court: %s: drunk driving, breath test %d, field test %d: dropped in %d%% of cases", c.name.c_str(), number ? 1 : 0,
                  field ? 1 : 0, dropChance);
        break;
      }
  if (career::investigator())
    dropChance /= 2;
  if (c.filmed) // (hard to argue with)
    dropChance /= 2;
  if (core::randInt(0, 99) < dropChance)
  {
    c.outcome = "Charges dropped";
    c.detail = core::chance(0.5f) ? "The prosecutor declined to file: not enough evidence."
                                  : "Dismissed at the first hearing.";
    return;
  }
  sentence(c, heard.stand, thrownOut);
}

// Most cases end in a plea; a record makes it worse.
void sentence(Case& c, const std::vector<std::string>& stand, const std::string& thrownOut, const std::string& settled)
{
  const Grave g = grave(stand);
  const int score = g.worst + (g.total - g.worst) / 2 + std::min(c.priors, 4);
  c.convicted = true;
  ++g_convictions;
  const bool plea = core::chance(0.7f);
  if (score <= 2)
    c.outcome = core::fmt("Fined $%d", core::randInt(2, 10) * 100);
  else if (score <= 4)
    c.outcome = core::chance(0.5f) ? core::fmt("%d months probation and a $%d fine", core::randInt(6, 18),
                                               core::randInt(3, 15) * 100)
                                   : core::fmt("%d days in county jail", core::randInt(10, 90));
  else if (score <= 7)
    c.outcome = core::fmt("%s in county jail", months(core::randInt(3, 12)).c_str());
  else if (score <= 10)
    c.outcome = core::fmt("%s in state prison", months(core::randInt(18, 60)).c_str());
  else
    c.outcome = core::fmt("%d years in state prison", core::randInt(6, 25));
  if (c.priors >= 3 && score >= 5)
    c.outcome += " (habitual offender)";
  c.detail = plea ? "Pleaded guilty" + std::string(stand.size() > 1 ? " to the main charge, the rest dropped." : ".")
                  : "Found guilty at trial.";
  c.detail += settled + thrownOut;
}
} // namespace

int severity(const std::vector<std::string>& charges)
{
  int worst = 1;
  for (const std::string& c : charges)
    worst = std::max(worst, weight(c));
  return std::min(worst, 10);
}

void file(const std::string& name, const std::vector<std::string>& charges, int priors,
          std::vector<chargelist::Proof> proof, bool filmed, int folder)
{
  // Nothing to answer for: released at the station, no case.
  if (charges.empty() || (charges.size() == 1 && charges[0].rfind("No charges", 0) == 0))
    return;
  Case c;
  c.name = name;
  c.charges = charges;
  c.proof = std::move(proof);
  c.filmed = filmed;
  c.folder = folder;
  c.priors = priors;
  c.filedAt = core::now();
  c.hearingAt = c.filedAt + core::randFloat(150.f, 360.f);
  g_cases.push_back(c);
  if (g_cases.size() > 30)
  {
    // The oldest case already heard goes (a pending one would vanish without a verdict).
    auto old = std::find_if(g_cases.begin(), g_cases.end(), [](const Case& k) { return k.decided; });
    g_cases.erase(old != g_cases.end() ? old : g_cases.begin());
  }
  core::log("court: case filed against %s, %d charge(s), %d prior(s)%s", name.c_str(), int(charges.size()), priors, filmed ? ", the arrest is on a body camera" : "");
}

void tick(double now)
{
  static double next = 0;
  if (now < next)
    return;
  next = now + 2.0;
  // Not in the middle of a chase or with the menu open: the verdict waits until you can read it.
  if (pursuit::active() || ui::isOpen())
    return;
  for (Case& c : g_cases)
    if (!c.decided && now >= c.hearingAt)
    {
      decide(c);
      core::log("court: %s: %s. %s", c.name.c_str(), c.outcome.c_str(), c.detail.c_str());
      api::emit("lpdfr.court.verdict", core::fmt("{\"name\":%s,\"outcome\":%s,\"detail\":%s}",
                                                 api::json(c.name).c_str(), api::json(c.outcome).c_str(),
                                                 api::json(c.detail).c_str()));
      ui::toast("Court: " + c.name, {c.outcome + ".", c.detail}, 9.0);
      break; // one at a time
    }
}

int convictions()
{
  return g_convictions;
}

// ---- "Court cases" ----
namespace
{
std::string chargesText(size_t n)
{
  return n == 1 ? std::string("1 charge") : core::fmt("%d charges", int(n));
}

std::string hearingText(double at)
{
  const int s = std::max(0, int(at - core::now()));
  return s ? core::fmt("Hearing in %d:%02d", s / 60, s % 60) : std::string("The hearing is about to start");
}

// Career mode: it's decided, or will be, on what's in their folder. Any other case is one row, as it always was.
bool withEvidence(const Case& c)
{
  return !c.points.empty() || (!c.decided && c.folder != 0 && career::enabled() && evidence::folder(c.folder) && !evidence::weighed(c.folder).empty());
}

// "Pleaded guilty." of "Pleaded guilty. The gun settled it. ..." (the charges say the rest)
std::string plea(const Case& c)
{
  return c.convicted ? c.detail.substr(0, c.detail.find('.') + 1) : std::string("There's no case left without a charge that stands.");
}

void addRecord(const Case& c, ui::Items& items)
{
  if (c.folder != 0 && evidence::folder(c.folder))
    items.push_back(ui::link("The evidence", "Everything that went to court with them.", [folder = c.folder] { evidencepages::openFolder(folder); }));
  if (c.priors)
    items.push_back(ui::info("Prior arrests", [n = c.priors] { return core::fmt("%d", n); }, "A record makes the sentence worse."));
}

void buildWaiting(const Case& c, ui::Items& items)
{
  ui::Item when = ui::info(hearingText(c.hearingAt), [] { return std::string(); }, "You're told how it went as soon as it's over.");
  when.under = "The judge decides on every charge by itself.";
  items.push_back(when);
  const int strength = evidence::strength(c.folder);
  items.push_back(evidencepages::strengthRow("The case", strength, evidencewords::outlook(strength)));
  bool any = false;
  for (const evidence::Item& i : evidence::items(c.folder))
  {
    if (i.state != evidence::State::Lab || i.kind == evidence::Kind::Swab)
      continue;
    if (!any)
      any = true, items.push_back(ui::section("Still at the lab"));
    const bool late = i.labDone > c.hearingAt;
    ui::Item it = ui::colored(ui::info(i.what, [done = i.labDone] { return evidencewords::clock(done - core::now()); },
                                       late ? "What the lab finds after the hearing doesn't count any more." : "A match makes the case stronger."),
                              ui::kAmber);
    it.icon = evidencewords::icon(i.kind);
    it.under = late ? "Not back before the hearing" : "Back before the hearing";
    items.push_back(it);
  }
  items.push_back(ui::section("Charges"));
  for (const evidence::Weighed& w : evidence::weighed(c.folder))
    items.push_back(evidencepages::chargeRow(w));
  items.push_back(ui::section("On file"));
  addRecord(c, items);
}

void buildHeard(const Case& c, ui::Items& items)
{
  ui::Item how = ui::colored(ui::info(c.outcome, [] { return std::string(); }), c.convicted ? ui::kGreen : ui::kAmber);
  how.under = plea(c);
  items.push_back(how);
  for (const bool stands : {true, false})
  {
    bool any = false;
    for (const Point& p : c.points)
    {
      if (p.stands != stands)
        continue;
      if (!any)
        any = true, items.push_back(ui::section(stands ? "What stood" : "Thrown out"));
      const std::string lacked = stands ? std::string() : evidencepages::lacked(c.folder, p.charge);
      items.push_back(evidencepages::strengthRow(p.charge, p.strength, lacked.empty() ? p.why : p.why + " What would have helped: " + lacked + "."));
    }
  }
  items.push_back(ui::section("On file"));
  addRecord(c, items);
}

// (The hearing's time is what tells one from another with the same name.)
void openCase(const std::string& name, double hearingAt)
{
  ui::push({name, [name, hearingAt](ui::Items& items) {
              const auto c = std::find_if(g_cases.begin(), g_cases.end(), [&](const Case& k) { return k.hearingAt == hearingAt && k.name == name; });
              if (c == g_cases.end() || !withEvidence(*c))
              {
                ui::Item gone = ui::info("This case isn't there any more", [] { return std::string(); });
                gone.under = "Go back for the others.";
                items.push_back(gone);
              }
              else if (c->decided)
                buildHeard(*c, items);
              else
                buildWaiting(*c, items);
              if (items.back().header) // (there was nothing more)
                items.pop_back();
            }});
}

ui::Item evidenceRow(const Case& c)
{
  const std::function<void()> go = [name = c.name, at = c.hearingAt] { openCase(name, at); };
  if (c.decided)
  {
    ui::Item it = ui::colored(ui::link(c.name, chargelist::names(c.charges) + ".", go), c.convicted ? ui::kGreen : ui::kAmber);
    it.value = [convicted = c.convicted] { return std::string(convicted ? "Convicted" : "Thrown out"); };
    it.under = c.convicted ? c.outcome : c.points.size() == 1 ? c.points[0].why : std::string("Not one charge stood");
    return it;
  }
  const int strength = evidence::strength(c.folder);
  ui::Item it = ui::link(c.name, std::string(evidencewords::outlook(strength)) + ".", go);
  it.value = [strength] { return std::string(evidencewords::word(strength)); };
  it.meter = strength;
  it.under = hearingText(c.hearingAt) + ", " + chargesText(c.charges.size());
  return it;
}

ui::Item plainRow(const Case& c)
{
  std::string list;
  for (const std::string& ch : c.charges)
    list += (list.empty() ? "" : "; ") + ch;
  const double at = c.hearingAt;
  const bool decided = c.decided;
  const std::string outcome = c.outcome;
  return ui::colored(ui::info(c.name,
                              [decided, outcome, at] {
                                if (decided)
                                  return outcome;
                                const int s = std::max(0, int(at - core::now()));
                                return core::fmt("hearing in %d:%02d", s / 60, s % 60);
                              },
                              (decided ? c.detail + " " : std::string("Awaiting the hearing. ")) + "Charges: " + list +
                                  (c.priors ? core::fmt(". %d prior arrest%s.", c.priors, c.priors == 1 ? "" : "s") : std::string(".")) +
                                  (c.filmed ? " The arrest is on a body camera." : "")),
                     !decided ? 0u : c.convicted ? ui::kGreen : ui::kAmber);
}
} // namespace

void open()
{
  ui::push({"Court cases", [](ui::Items& items) {
              if (g_cases.empty())
              {
                items.push_back(ui::info("No cases yet", [] { return std::string(); },
                                         "Book someone at the station (or have a transport take them) and their case "
                                         "comes up a few minutes later."));
                return;
              }
              if (std::none_of(g_cases.begin(), g_cases.end(), withEvidence))
              {
                for (auto it = g_cases.rbegin(); it != g_cases.rend(); ++it)
                  items.push_back(plainRow(*it));
                return;
              }
              for (const bool heard : {false, true})
              {
                bool any = false;
                for (auto it = g_cases.rbegin(); it != g_cases.rend(); ++it)
                {
                  if (it->decided != heard)
                    continue;
                  if (!any)
                    any = true, items.push_back(ui::section(heard ? "Decided" : "Waiting for the hearing"));
                  items.push_back(withEvidence(*it) ? evidenceRow(*it) : plainRow(*it));
                }
              }
            }});
}
} // namespace court
