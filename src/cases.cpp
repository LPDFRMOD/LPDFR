// The investigation behind a call. Every call has a story (stories.inc): what really happened, who did it, what each
// person says about it (true or not), a witness, things to find at the scene, on people and on their cars, and a caller
// dispatch can ring back. You put it together: ask everyone, look things over, put what you found to whoever it points
// at, then arrest, ticket or let go. When the call is over you're told what really happened and how you did.
// lpdfr.ini: investigations = 0 turns it off (calls as they were before).
#include "police.h"
#include "radio.h"

namespace cases
{
namespace
{
constexpr int kA = 1, kB = 2;
constexpr int kPressed = 1000; // Question::fact of what you found, put to them

enum class Fit
{
  None,  // nobody did wrong
  Cite,  // a ticket
  Arrest,
  Help   // they need help, not handcuffs
};
struct Said
{
  char who;
  const char* question;
  const char* answer;
  const char* note;
  char against;
};
struct Clue
{
  char where;
  const char* text;
  char against;
};
struct Press
{
  const char* say = nullptr;
  const char* admit = nullptr;
  const char* deny = nullptr;
};
struct Story
{
  const char* call;
  int guilt;
  Fit fit;
  const char* charge;
  float bac;
  const char* truth;
  const char* update;
  const char* shoutA;
  const char* shoutB;
  std::vector<Said> said;
  std::vector<Clue> clues;
  Press a, b;
};

#include "stories.inc"

struct Case
{
  const Story* story = nullptr;
  std::string call, title;
  int serial = 0;
  bool cast = false;   // the people are there
  bool moving = false; // everyone's driving: nothing to find at the scene, no witness
  Vector3 scene{};
  Ped a, witness;
  std::vector<Ped> b;
  bool bVictim = false; // B is the victim, not a suspect
  std::string nameA, nameB;
  std::vector<char> heard, found; // by index into the story's questions and clues
  std::vector<std::string> statements, evidence;
  bool admittedA = false, admittedB = false, toldA = false, toldB = false;
  int refusedA = 0, refusedB = 0; // what you had on them when they last stuck to their story
  Deal dealA = Deal::None, dealB = Deal::None;
  bool groundsA = false, groundsB = false; // other grounds to arrest them (a warrant, they fought you...)
  std::vector<Ped> gone;                   // ran off: no longer there to talk to
  bool updated = false, waved = false, rang = false;
  double searchUntil = 0, nextTend = 0, lingerSince = 0;
};
Case g;
int g_serial = 0;

bool has(const char* s)
{
  return s && *s;
}

char roleIn(const Ped& p)
{
  if (!g.story || !g.cast || !p.valid())
    return 0;
  if (p == g.a)
    return 'A';
  if (p == g.witness)
    return 'W';
  return std::find(g.b.begin(), g.b.end(), p) != g.b.end() ? 'B' : 0;
}

bool guiltyRole(char r)
{
  return g.story && ((r == 'A' && (g.story->guilt & kA)) || (r == 'B' && (g.story->guilt & kB)));
}

std::string fillIn(std::string s)
{
  const std::pair<const char*, std::string> keys[] = {
      {"{A}", g.nameA.empty() ? std::string("The suspect") : g.nameA},
      {"{B}", g.nameB.empty() ? std::string("the other one") : g.nameB},
      {"{place}", callouts::placeName()}};
  for (const auto& k : keys)
    for (size_t at = s.find(k.first); at != std::string::npos; at = s.find(k.first, at + k.second.size()))
      s.replace(at, strlen(k.first), k.second);
  if (!s.empty())
    s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

// How your notebook calls them: by name once you know it.
std::string label(char r)
{
  if (r == 'W')
    return g.witness.valid() && persona::identified(g.witness) ? persona::name(g.witness) : "Witness";
  const Ped p = r == 'A' ? g.a : g.b.empty() ? Ped{} : g.b.front();
  if (p.valid() && persona::identified(p))
    return persona::name(p);
  if (r == 'B' && g.bVictim)
    return "Victim";
  return g.b.empty() || g.bVictim ? "Suspect" : r == 'A' ? "First suspect" : "Second suspect";
}

bool there(const Ped& p)
{
  return game::exists(p) && !game::dead(p) && std::find(g.gone.begin(), g.gone.end(), p) == g.gone.end();
}

// Anyone of that role you can still talk to.
bool present(char r)
{
  if (r == 'A')
    return there(g.a);
  if (r == 'W')
    return there(g.witness);
  return std::any_of(g.b.begin(), g.b.end(), [](const Ped& p) { return there(p); });
}

// Part of this call at all (B may not be there, a call on the move has no scene and no witness).
bool applies(char where)
{
  switch (where)
  {
  case 'A': case 'a': case 'D': return true;
  case 'B': case 'b': return !g.b.empty() && !callouts::officerCall();
  case 'W': return g.witness.valid();
  default: return !g.moving;
  }
}

bool heardAny(char r)
{
  for (size_t i = 0; i < g.heard.size(); ++i)
    if (g.heard[i] && g.story->said[i].who == r)
      return true;
  return false;
}

// What you have that points at them, and all there is to have.
int proof(char r, bool all = false)
{
  int n = 0;
  for (size_t i = 0; i < g.heard.size(); ++i)
    n += g.story->said[i].against == r && (all ? applies(g.story->said[i].who) : g.heard[i] != 0) ? 1 : 0;
  for (size_t i = 0; i < g.found.size(); ++i)
    n += g.story->clues[i].against == r && (all ? applies(g.story->clues[i].where) : g.found[i] != 0) ? 1 : 0;
  return n;
}

bool admitted(char r)
{
  return r == 'A' ? g.admittedA : g.admittedB;
}

const Press& pressOf(char r)
{
  return r == 'A' ? g.story->a : g.story->b;
}

// You have something (new) to put to them, and they've given you their side.
bool canPress(char r)
{
  return (r == 'A' || r == 'B') && has(pressOf(r).say) && !admitted(r) && heardAny(r) &&
         proof(r) > (r == 'A' ? g.refusedA : g.refusedB);
}

// They fold when there's enough against them (someone of little nerve sooner).
bool folds(const Ped& p, char r)
{
  const int have = proof(r);
  return guiltyRole(r) && has(pressOf(r).admit) &&
         (have >= 3 || have >= proof(r, true) || (have >= 2 && persona::of(p).nerve < 75) || persona::of(p).nerve < 25);
}

bool established(char r)
{
  return guiltyRole(r) && (admitted(r) || proof(r) >= 3 || (proof(r) > 0 && proof(r) >= proof(r, true)));
}

// The next clue of that kind you haven't found: -1 none.
int nextClue(char where)
{
  for (size_t i = 0; i < g.found.size(); ++i)
    if (!g.found[i] && g.story->clues[i].where == where)
      return int(i);
  return -1;
}

// After something new: it may be time to put it to somebody.
void pointOut(std::vector<std::string>* notes)
{
  for (char r : {'A', 'B'})
  {
    bool& told = r == 'A' ? g.toldA : g.toldB;
    if (told || !canPress(r) || !present(r))
      continue;
    told = true;
    notes->push_back("(You have something to put to " + label(r) + " now: ask them again.)");
  }
}

void addClue(int i, const std::string& from)
{
  g.found[size_t(i)] = 1;
  const std::string text = fillIn(g.story->clues[size_t(i)].text);
  g.evidence.push_back(from + ": " + text);
  core::log("case %s: %s: %s", g.call.c_str(), from.c_str(), text.c_str());
  std::vector<std::string> lines{text};
  pointOut(&lines);
  ui::toast(from, lines, 9.0);
}

std::vector<std::string> leads()
{
  std::vector<std::string> out;
  if (!g.story || !g.cast)
    return out;
  for (char r : {'A', 'B', 'W'})
  {
    if (!applies(r) || !present(r))
      continue;
    if (!heardAny(r))
      out.push_back("Get " + label(r) + "'s side of it");
    else if (canPress(r))
      out.push_back("Put what you found to " + label(r));
  }
  if (applies('S') && nextClue('S') >= 0)
    out.push_back("Look over the scene");
  if (nextClue('a') >= 0 && present('A'))
    out.push_back("Look over " + label('A') + (g.moving ? " and their car" : ""));
  if (applies('b') && nextClue('b') >= 0 && present('B'))
    out.push_back("Look over " + label('B') + (g.moving ? " and their car" : ""));
  if (!g.rang)
    out.push_back("Have dispatch call the caller back");
  return out;
}

void counts(int* have, int* all)
{
  *have = *all = 0;
  for (size_t i = 0; i < g.heard.size(); ++i)
    if (applies(g.story->said[i].who))
      ++*all, *have += g.heard[i] ? 1 : 0;
  for (size_t i = 0; i < g.found.size(); ++i)
    if (applies(g.story->clues[i].where))
      ++*all, *have += g.found[i] ? 1 : 0;
}

std::string verdict(char r)
{
  const std::string who = r == 'A' ? g.nameA : g.nameB;
  const Deal d = r == 'A' ? g.dealA : g.dealB;
  const Fit fit = g.story->fit;
  if (guiltyRole(r))
    switch (d)
    {
    case Deal::Arrested:
      return fit == Fit::Arrest ? "You arrested " + who + ": it holds up." : "You arrested " + who + ": a ticket would have done.";
    case Deal::Cited:
      return fit == Fit::Arrest ? "You only ticketed " + who + ": this was worth an arrest." : "You ticketed " + who + ": about right.";
    case Deal::LetGo: return "You let " + who + " go, and they did it.";
    case Deal::Gone: return who + " got away.";
    case Deal::Dead: return who + " didn't survive.";
    default: return who + " was never dealt with.";
    }
  switch (d)
  {
  case Deal::Arrested:
    return (r == 'A' ? g.groundsA : g.groundsB) ? who + " didn't do this, but you had other grounds to arrest them."
                                                : "You arrested " + who + ", who hadn't done it.";
  case Deal::Cited: return "You ticketed " + who + ", who hadn't done it.";
  case Deal::LetGo:
    return fit == Fit::Help ? "You saw that " + who + " needed help, not handcuffs."
                            : "You let " + who + " go: they'd done nothing wrong.";
  default: return std::string();
  }
}
} // namespace

void open(const std::string& call, const std::string& kind, const std::string& title)
{
  g = Case{};
  g.serial = ++g_serial;
  core::Ini ini;
  ini.load(core::iniPath());
  if (!ini.geti("investigations", 1) || call == "none")
    return;
  std::vector<const Story*> fit;
  for (const std::string& id : {call, kind})
    if (fit.empty())
      for (const Story& s : kStories)
        if (id == s.call)
          fit.push_back(&s);
  if (fit.empty())
    return;
  // Not the same one twice running.
  static std::vector<const Story*> s_recent;
  std::vector<const Story*> fresh;
  for (const Story* s : fit)
    if (std::find(s_recent.begin(), s_recent.end(), s) == s_recent.end())
      fresh.push_back(s);
  if (fresh.empty())
  {
    s_recent.erase(std::remove_if(s_recent.begin(), s_recent.end(),
                                  [&](const Story* s) {
                                    return s != s_recent.back() && std::find(fit.begin(), fit.end(), s) != fit.end();
                                  }),
                   s_recent.end());
    for (const Story* s : fit)
      if (fit.size() == 1 || s != s_recent.back())
        fresh.push_back(s);
  }
  g.story = fresh[size_t(core::randInt(0, int(fresh.size()) - 1))];
  s_recent.push_back(g.story);
  g.call = call;
  g.title = title;
  g.heard.assign(g.story->said.size(), 0);
  g.found.assign(g.story->clues.size(), 0);
  core::log("case %s: story %d of %d for it", call.c_str(),
            int(std::find(fit.begin(), fit.end(), g.story) - fit.begin()) + 1, int(fit.size()));
}

bool wantsWitness()
{
  return g.story && std::any_of(g.story->said.begin(), g.story->said.end(), [](const Said& s) { return s.who == 'W'; });
}

void setCast(const std::vector<Ped>& suspects, const Ped& victim, const Ped& witness, bool moving, Vector3 scene)
{
  if (!g.story || suspects.empty())
    return;
  g.cast = true;
  g.moving = moving;
  g.scene = scene;
  g.a = suspects[0];
  g.b.assign(suspects.begin() + 1, suspects.end());
  if (g.b.empty() && game::exists(victim))
    g.b.push_back(victim), g.bVictim = true;
  g.witness = witness;
  g.nameA = persona::realName(g.a);
  if (!g.b.empty())
    g.nameB = callouts::officerCall() ? "the officer" : persona::realName(g.b.front());
  if (g.story->bac >= 0.f)
  {
    persona::Override o;
    o.bac = g.story->bac;
    persona::setOverride(g.a, o);
  }
  if (witness.valid())
  {
    persona::Override o;
    o.attitude = 0, o.bac = 0.f, o.noWarrant = true;
    persona::setOverride(witness, o);
  }
}

void enRoute(double sinceAccepted)
{
  if (!g.story || g.updated || sinceAccepted < 14.0)
    return;
  g.updated = true;
  std::string text = g.story->update ? g.story->update : "";
  if (callouts::parkedScene())
    text += std::string(text.empty() ? "" : " ") + "Both cars have pulled over now, and the drivers are out arguing.";
  if (text.empty())
    return;
  g.statements.push_back("Dispatch: " + text);
  radio::say(core::fmt("%s, update on your call. %s", radio::callsignSpoken().c_str(), text.c_str()));
}

void arrived()
{
  if (!g.story || !g.cast)
    return;
  const int serial = g.serial;
  auto shout = [serial](double wait, const Ped& p, const char* line) {
    if (!has(line))
      return;
    const std::string text = line;
    radio::later(wait, [serial, p, text] {
      if (g.serial == serial && there(p) && !game::inVehicle(p) && !pursuit::involves(p) && !contacts::inCustody(p) &&
          game::distTo(p) < 40.f)
        radio::pedSay(p, text, true);
    });
  };
  shout(2.0, g.a, g.story->shoutA);
  if (!g.b.empty() && !callouts::officerCall())
    shout(5.0, g.b.front(), g.story->shoutB);
  static bool s_told = false;
  if (!s_told)
    core::notify("Work the call: ask everyone what happened, look them and the scene over, then put what you found to "
                 "them. Your case notes are on the radio page.");
  s_told = true;
}

bool active()
{
  return g.story && g.cast;
}

bool part(const Ped& p)
{
  return roleIn(p) != 0;
}

Ped witness()
{
  return g.witness;
}

bool spokenTo(const Ped& p)
{
  const char r = roleIn(p);
  return r && heardAny(r);
}

std::vector<questions::Question> questionsFor(const Ped& p)
{
  std::vector<questions::Question> out;
  const char r = roleIn(p);
  if (!r)
    return out;
  if (canPress(r))
  {
    const Press& pr = pressOf(r);
    const bool refused = (r == 'A' ? g.refusedA : g.refusedB) > 0;
    questions::Question q;
    q.text = (refused ? "Let's try that again. " : "") + fillIn(pr.say);
    q.answer = fillIn(folds(p, r) ? pr.admit : has(pr.deny) ? pr.deny : pr.admit);
    q.topic = 4;
    q.fact = kPressed;
    out.push_back(q);
  }
  bool first = true;
  for (size_t i = 0; i < g.story->said.size(); ++i)
  {
    const Said& s = g.story->said[i];
    if (s.who != r)
      continue;
    questions::Question q;
    q.text = fillIn(s.question);
    q.answer = fillIn(s.answer);
    q.topic = first && r != 'W' ? 0 : -1;
    q.fact = int(i);
    first = false;
    out.push_back(q);
  }
  return out;
}

std::vector<std::string> heard(const Ped& p, int fact)
{
  std::vector<std::string> notes;
  const char r = roleIn(p);
  if (!r)
    return notes;
  if (fact == kPressed)
  {
    if (!canPress(r))
      return notes;
    if (folds(p, r))
    {
      (r == 'A' ? g.admittedA : g.admittedB) = true;
      g.statements.push_back(label(r) + " admitted it.");
      notes.push_back(g.story->fit == Fit::Arrest ? "(They admit it: enough for an arrest.)" : "(They admit it.)");
      core::log("case %s: %c admits it (%d of %d against them)", g.call.c_str(), r, proof(r), proof(r, true));
    }
    else
    {
      (r == 'A' ? g.refusedA : g.refusedB) = proof(r);
      if (proof(r) < proof(r, true))
        notes.push_back("(They stick to it. Something more to go on would help.)");
      core::log("case %s: %c doesn't budge (%d of %d against them)", g.call.c_str(), r, proof(r), proof(r, true));
    }
    return notes;
  }
  if (fact < 0 || fact >= int(g.heard.size()) || g.heard[size_t(fact)])
    return notes;
  g.heard[size_t(fact)] = 1;
  g.statements.push_back(label(r) + " " + g.story->said[size_t(fact)].note + ".");
  pointOut(&notes);
  return notes;
}

bool canLook(const Ped& p)
{
  const char r = roleIn(p);
  return (r == 'A' || r == 'B') && applies(r) && nextClue(char(std::tolower(r))) >= 0 &&
         (!game::inVehicle(p) || contacts::isStopped(p));
}

void look(const Ped& p)
{
  if (!canLook(p))
    return;
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your car first.");
  if (game::distTo(p) > 5.f)
    return core::notify("Walk up to them first.");
  const char r = roleIn(p);
  addClue(nextClue(char(std::tolower(r))), "You look over " + label(r));
}

void searchScene()
{
  if (!active())
    return core::notify("There's no scene to look over.");
  if (g.moving)
    return core::notify("Nothing to look over here: talk to the drivers and check their cars.");
  if (g.searchUntil != 0)
    return;
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your car to look over the scene.");
  if (!callouts::hostiles().empty())
    return core::notify("Not now: the scene isn't safe yet.");
  const float d = game::dist2d(game::pos(game::me()), g.scene);
  if (d > 20.f)
    return core::notify("The scene is %s from you: go there first.", core::distance(d).c_str());
  if (nextClue('S') < 0)
    return core::notify("You've been over the scene already. Nothing more here.");
  game::scenario(game::me(), game::scene::kKneelInspectGround);
  g.searchUntil = core::now() + 5.0;
}

void callBack()
{
  if (!g.story)
    return core::notify("You're not on a call.");
  if (g.rang)
    return core::notify("Dispatch: the caller has told us all they know.");
  g.rang = true;
  radio::call("can you get the caller back on the line?");
  const int serial = g.serial;
  radio::later(double(core::randFloat(7.f, 11.f)), [serial] {
    if (g.serial != serial || !g.story)
      return;
    const int i = nextClue('D');
    if (i < 0)
      return radio::say(core::fmt("%s, no answer from the caller.", radio::callsignSpoken().c_str()));
    radio::say(core::fmt("%s, go ahead for your caller. %s", radio::callsignSpoken().c_str(),
                         fillIn(g.story->clues[size_t(i)].text).c_str()));
    addClue(i, "Dispatch");
  });
}

void openNotes()
{
  if (!g.story)
    return core::notify("You have no case open.");
  ui::push({"Case notes", [](ui::Items& items) {
              auto none = [] { return std::string(); };
              if (!g.story)
              {
                items.push_back(ui::info("The case is closed", none));
                return;
              }
              const std::vector<std::string> todo = leads();
              if (!todo.empty())
                items.push_back(ui::section("Still to do"));
              for (const std::string& s : todo)
                items.push_back(ui::colored(ui::info(s, none), ui::kAmber));
              items.push_back(ui::section("What you've been told"));
              if (g.statements.empty())
                items.push_back(ui::info("Nothing yet", none, "Ask the people there what happened."));
              for (const std::string& s : g.statements)
                items.push_back(ui::info(s, none));
              items.push_back(ui::section("What you've found"));
              if (g.evidence.empty())
                items.push_back(ui::info("Nothing yet", none, "Look over the scene, the people and their cars."));
              for (const std::string& s : g.evidence)
                items.push_back(ui::info(s, none));
            }});
}

void addRows(ui::Items& items)
{
  if (!g.story)
    return;
  items.push_back(ui::link("Case notes...", "What you've been told, what you've found and what's left to do.",
                           [] { openNotes(); }));
  if (g.cast && !g.moving && nextClue('S') >= 0)
    items.push_back(ui::action("Look over the scene", "Look for anything left behind (on foot, where it happened).", [] {
      ui::close();
      searchScene();
    }));
  if (!g.rang)
    items.push_back(ui::action("Call the caller back", "Dispatch rings the caller and asks what else they saw.",
                               [] { callBack(); }));
}

std::string charge(const Ped& p)
{
  const char r = roleIn(p);
  if (r != 'A' && r != 'B')
    return std::string();
  if (guiltyRole(r))
    return has(g.story->charge) ? g.story->charge : callouts::chargeFor(g.call);
  return callouts::chargeFor(callouts::reasonFor(p)); // a suspect of the call all the same
}

int grounds(const Ped& p, std::string* why)
{
  const char r = roleIn(p);
  if (!r || !established(r))
    return 0;
  *why = admitted(r) ? "They admitted it." : "Everything you found points at them.";
  return g.story->fit == Fit::Arrest ? 2 : 1;
}

void dealt(const Ped& p, Deal d)
{
  const char r = roleIn(p);
  if (r != 'A' && r != 'B')
    return;
  Deal& now = r == 'A' ? g.dealA : g.dealB;
  if ((d == Deal::Gone || d == Deal::Dead) && now != Deal::None)
    return; // you'd dealt with them before
  now = d;
  if (d == Deal::Arrested)
  {
    const persona::Conduct& c = persona::conduct(p);
    (r == 'A' ? g.groundsA : g.groundsB) = !persona::of(p).warrant.empty() || c.fled || c.fledVehicle || c.fought ||
                                           c.dui || c.weaponFound || c.contrabandFound || c.stolenVehicle;
  }
  if (d == Deal::LetGo || d == Deal::Cited)
    left(p);
}

void left(const Ped& p)
{
  if (roleIn(p))
    g.gone.push_back(p);
}

bool unfinished(double now)
{
  if (!active() || g.moving)
    return false;
  const bool talk = (applies('W') && present('W') && !heardAny('W')) ||
                    (g.bVictim && applies('B') && present('B') && !heardAny('B'));
  if (!talk && nextClue('S') < 0)
    return false;
  if (game::dist2d(game::pos(game::me()), g.scene) > 90.f)
    return false;
  if (g.lingerSince == 0)
  {
    g.lingerSince = now;
    core::notify("%s Go Code 4 on the radio page, or drive off, when you're done here.",
                 talk ? "The suspects are dealt with, but someone here still has something to tell you."
                      : "The suspects are dealt with. You haven't looked over the scene yet.");
  }
  return now - g.lingerSince < 240.0;
}

void tick(double now)
{
  if (g.searchUntil != 0 && now >= g.searchUntil)
  {
    g.searchUntil = 0;
    if (!game::inVehicle(game::me()))
      game::clearTasks(game::me(), false);
    const int i = active() ? nextClue('S') : -1;
    if (i >= 0)
      addClue(i, "At the scene");
  }
  if (!active() || now < g.nextTend)
    return;
  g.nextTend = now + 3.0;
  // The witness and the victim wait for you and look at you when you're close (not while somebody's still fighting).
  if (!callouts::hostiles().empty())
    return;
  std::vector<Ped> waiting;
  if (g.witness.valid())
    waiting.push_back(g.witness);
  if (g.bVictim && !callouts::officerCall())
    waiting.push_back(g.b.front());
  const Ped self = game::me();
  for (const Ped& p : waiting)
  {
    if (!there(p) || contacts::known(p) || game::inVehicle(p) || game::ragdoll(p))
      continue;
    const float d = game::distTo(p);
    if (d > 45.f)
      continue;
    const Vector3 me = game::pos(self), at = game::pos(p), fwd = game::offset(p, 0.f, 1.f, 0.f);
    const float len = std::max(0.1f, game::dist2d(me, at));
    const float facing = ((me.x - at.x) * (fwd.x - at.x) + (me.y - at.y) * (fwd.y - at.y)) / len;
    if (d < 12.f && !game::inVehicle(self) && facing < 0.6f)
      game::turnToFace(p, self);
    else
      game::standStill(p, 8000);
    if (p == g.witness && !g.waved && d < 14.f && !game::inVehicle(self))
    {
      g.waved = true;
      static const char* const kHey[] = {"Officer! Over here. I saw what happened.", "Officer? I'm the one who called.",
                                         "Excuse me, officer. I saw the whole thing."};
      if (!heardAny('W'))
        radio::pedSay(p, kHey[core::randInt(0, 2)], true);
    }
  }
}

bool worked()
{
  return active() && (std::any_of(g.heard.begin(), g.heard.end(), [](char c) { return c != 0; }));
}

void debrief()
{
  if (!active())
    return;
  int have = 0, all = 0;
  counts(&have, &all);
  std::vector<std::string> lines;
  lines.push_back(fillIn(g.story->truth));
  lines.push_back(core::fmt("You found out %d of %d things.", have, all));
  for (char r : {'A', 'B'})
    if (applies(r))
    {
      const std::string v = verdict(r);
      if (!v.empty())
        lines.push_back(v);
    }
  for (const std::string& s : lines)
    core::log("case %s closed: %s", g.call.c_str(), s.c_str());
  ui::toast("Case closed: " + g.title, lines, 14.0);
}

void clear()
{
  if (g.searchUntil != 0 && !game::inVehicle(game::me()))
    game::clearTasks(game::me(), false);
  g = Case{};
}
} // namespace cases
