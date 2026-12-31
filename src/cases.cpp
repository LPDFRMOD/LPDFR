// The investigation behind a call. Every call has a story (stories.inc): what really happened, who did it, what each
// person says about it (true or not), a witness, things to find at the scene, on people and on their cars, and a caller
// dispatch can ring back. You put it together: ask everyone, look things over, put what you found to whoever it points
// at, then arrest, ticket or let go. When the call is over you're told what really happened and how you did.
// lpdfr.ini: investigations = 0 turns it off (calls as they were before).
#include "anim.h"
#include "arrestscene.h"
#include "booking.h"
#include "caserules.h"
#include "codefour.h"
#include "escort.h"
#include "evidence.h"
#include "evidencescene.h"
#include "police.h"
#include "radio.h"
#include "scenerules.h"

namespace cases
{
struct Still // (as evidence.cpp has it)
{
  bool people = false, scene = false, caller = false, admission = false;
};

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
  const char* license = nullptr; // A's, when the story turns on it (nullptr: as rolled)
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
  bool struckA = false, struckB = false;   // they attacked somebody: enough for an arrest, whatever the story is worth
  std::vector<Ped> gone;                   // ran off: no longer there to talk to
  bool updated = false, waved = false, rang = false;
  double searchUntil = 0, nextTend = 0;
  double arrivedAt = 0, nextGlance = 0, faced = 0; // faced: when you last looked at somebody there
  caserules::Linger linger;
  // Where the witness and the victim wait for you: they go back there when something has driven them off.
  struct Post
  {
    Vector3 at{};
    bool back = false;
    double next = 0;
  } postW, postB;
};
Case g;
int g_serial = 0;

// ---- Down on a knee while you look the scene over ----
// With the clips the medics go down with (the game's scenario for it never played on any of them, and nothing showed it did
// on you). It's only how it looks: a step, or anything else you do, ends it at once and the scene is looked over all the
// same. What's in your hands is left alone: with a gun out you stay on your feet.
// ambient@scenarios@kneel@inspect@ground@male_a@average@...
constexpr uint32_t kKneelIn = 0xB925A009u, kKneelBase = 0x6B4DB6F4u;
constexpr anim::Clip kKneelDown{kKneelIn, 0x5055E0ADu};   // enter_front_rf, 5.0 s: they stand about for the first half
constexpr anim::Clip kKneelStay{kKneelBase, 0x44E21C90u}; // base, goes round

struct Kneel
{
  int step = 0; // 0 not, 1 waiting for the clips, 2 going down, 3 there
  double until = 0, at = 0;
  int health = 0;
  Vector3 from{};
} g_kneel;

bool kneelReady()
{
  const bool in = anim::ready(kKneelIn), base = anim::ready(kKneelBase);
  return in && base;
}

void kneelEnd()
{
  if (g_kneel.step == 0)
    return;
  if (g_kneel.step > 1)
    for (anim::Clip c : {kKneelDown, kKneelStay})
      anim::stop(game::me(), c);
  for (uint32_t d : {kKneelIn, kKneelBase})
    anim::drop(d);
  g_kneel = Kneel{};
}

// You push the stick, or a button for something else: you want to get on.
bool busyHands()
{
  constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull; // GET_CONTROL_NORMAL
  if (!game::has(kControlNormal))
    return true; // (no way to tell: you stay on your feet)
  static const uint32_t kThese[] = {core::joaat("INPUT_MOVE_LR"), core::joaat("INPUT_MOVE_UD"), core::joaat("INPUT_AIM"),
                                    core::joaat("INPUT_ATTACK"), core::joaat("INPUT_ENTER"), core::joaat("INPUT_JUMP"),
                                    core::joaat("INPUT_MELEE_ATTACK")};
  for (uint32_t c : kThese)
  {
    const float x = vh::invoke<float>(kControlNormal, int32_t(0), c);
    if (std::isfinite(x) && std::fabs(x) > 0.3f)
      return true;
  }
  return false;
}

const char* logOnly(const char* text) // (no text for the screen: tools/gen_lang.py leaves these out)
{
  return text;
}

// What keeps you on your feet, or gets you up again (nullptr: nothing).
const char* upAgain()
{
  const Ped self = game::me();
  if (!game::exists(self) || game::dead(self) || game::ragdoll(self) || game::health(self) < g_kneel.health)
    return logOnly("you're hurt");
  if (game::inVehicle(self) || game::dist(game::pos(self), g_kneel.from) > 3.f)
    return logOnly("you've left");
  if (busyHands())
    return logOnly("you move on");
  if (game::armed(self) || holster::busy())
    return logOnly("a gun in your hand");
  if (arrestscene::busy(self) || escort::busy(self) || codefour::busy(self) || !callouts::hostiles().empty())
    return logOnly("something else to do");
  return nullptr;
}

void kneelBegin(double until)
{
  if (!anim::available())
    return;
  g_kneel = Kneel{};
  g_kneel.step = 1;
  g_kneel.until = until;
  g_kneel.health = game::health(game::me());
  g_kneel.from = game::pos(game::me());
  kneelReady();
}

void kneelTick(double now)
{
  if (g_kneel.step == 0)
    return;
  const double left = g_kneel.until - now;
  if (g_kneel.step == 1 && left < 3.0) // (the clips came too late, or you didn't stand still: no time to go down)
    return kneelEnd();
  const char* why = upAgain();
  if (why && g_kneel.step > 1)
  {
    core::log("case %s: up off your knee: %s", g.call.c_str(), why);
    return kneelEnd();
  }
  if (why || now < g_kneel.at || g_kneel.step > 2 || !kneelReady())
    return;
  const Ped self = game::me();
  anim::How how;
  how.ms = int(left * 1000.0) + 300; // (over by itself, should the game skip the stop)
  if (g_kneel.step == 1)
  {
    how.from = 0.52f, how.in = 0.4f, how.flags = anim::kHoldEnd;
    anim::play(self, kKneelDown, how);
    g_kneel.at = now + 2.3;
  }
  else
  {
    core::log("case %s: you look the scene over: %s", g.call.c_str(),
              anim::playing(self, kKneelDown) ? "down on a knee" : "NOT kneeling (you stand)");
    how.in = 0.3f, how.flags = anim::kLoop;
    anim::play(self, kKneelStay, how);
  }
  ++g_kneel.step;
}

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

// One of the stories any call can have, not one of the call's own.
bool anyCall()
{
  return g.story && g.story->call[0] == '*';
}

bool guiltyRole(char r)
{
  if (r == 'B' && anyCall() && g.story->guilt == kA && !g.bVictim)
    return true; // (it's told of one suspect: a second one was in it just the same)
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

// The same in the middle of a sentence: "the witness", or their name.
std::string inText(char r)
{
  const Ped p = r == 'A' ? g.a : r == 'W' ? g.witness : g.b.empty() ? Ped{} : g.b.front();
  std::string s = label(r);
  if (p.valid() && persona::identified(p))
    return s;
  s[0] = char(std::tolower(static_cast<unsigned char>(s[0])));
  return "the " + s;
}

// Booked: the transport or an officer of the station has them, and they're told nothing more from here.
bool booked(const Ped& p)
{
  return !contacts::known(p) && (transport::carrying(p) || booking::has(p));
}

bool there(const Ped& p)
{
  return game::exists(p) && !game::dead(p) && !booked(p) && std::find(g.gone.begin(), g.gone.end(), p) == g.gone.end();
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

// What the call itself is about, as a charge ("" when that isn't a crime).
std::string ownCharge(const Ped& p)
{
  const std::string c = callouts::chargeFor(g.call);
  return c.empty() ? callouts::chargeFor(callouts::reasonFor(p)) : c;
}

// What it's worth. A story any call can have says a ticket: with a serious charge (a robbery, shots from a car) it's more.
Fit worth()
{
  const Fit fit = g.story->fit;
  if (fit != Fit::Cite || !anyCall())
    return fit;
  const std::string own = ownCharge(g.a);
  return !own.empty() && court::severity({own}) >= 3 ? Fit::Arrest : fit;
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

// What somebody said (TEXT), or what you found, for the case against the one it points at. SPEAKER 0: a clue.
void keepEvidence(char against, char speaker, char where, const std::string& from, const std::string& text)
{
  std::vector<Ped> who;
  if (against == 'A')
    who.push_back(g.a);
  else if (against == 'B' && !callouts::officerCall())
    who = g.b;
  // (The other one in it has every reason to blame them. What they say about themselves counts in full.)
  const float part = (speaker == 'A' || speaker == 'B') && speaker != against && !(speaker == 'B' && g.bVictim) ? evidencerules::kOtherSide : 1.f;
  for (const Ped& p : who)
  {
    if ((!game::exists(p) || booked(p)) && evidence::folderOf(p, false) == 0)
      continue; // (gone, and not waiting for a judge. What you find after they were taken away still counts.)
    if (g.bVictim && speaker == 'A' && against == 'B' && evidence::folderOf(p, false) == 0)
      continue; // (the one who hit them says they started it: no reason to open a case on them)
    if (speaker || where == 'D')
      evidence::statement(p, from, text, part);
    else if (const scenerules::Look* look = where == 'S' ? scenerules::clue(text) : nullptr)
      evidence::clue(p, look->kind, look->name, callouts::placeName(), text);
    else
      evidence::clue(p, evidencerules::Kind::Trace, where == 'S' ? "Found at the scene" : "Seen on them", callouts::placeName(), text);
  }
}

void addClue(int i, const std::string& from)
{
  g.found[size_t(i)] = 1;
  g.linger.news = core::now();
  const std::string text = fillIn(g.story->clues[size_t(i)].text);
  g.evidence.push_back(from + ": " + text);
  core::log("case %s: %s: %s", g.call.c_str(), from.c_str(), text.c_str());
  const Clue& found = g.story->clues[size_t(i)];
  keepEvidence(found.against, 0, found.where, "The caller", text);
  std::vector<std::string> lines{text};
  pointOut(&lines);
  ui::toast(from, lines, 9.0);
}

// They haven't been asked everything yet.
bool moreToTell(char r)
{
  for (size_t i = 0; i < g.heard.size(); ++i)
    if (!g.heard[i] && g.story->said[i].who == r)
      return true;
  return false;
}

// A suspect you hold (stopped or in cuffs) you aren't through with.
bool openWith(char r, float* off)
{
  if (!applies(r) || !(moreToTell(r) || canPress(r) || nextClue(char(std::tolower(r))) >= 0))
    return false;
  bool any = false;
  auto look = [&](const Ped& p) {
    if (there(p) && (contacts::inCustody(p) || contacts::isStopped(p)))
      any = true, *off = std::min(*off, game::distTo(p));
  };
  if (r == 'A')
    look(g.a);
  else
    for (const Ped& p : g.b)
      look(p);
  return any;
}

caserules::Left whatsLeft(float* off)
{
  caserules::Left l;
  float held = 1e9f;
  const Ped victim = g.bVictim && !g.b.empty() ? g.b.front() : Ped{};
  l.people = (applies('W') && there(g.witness) && !game::inVehicle(g.witness) && moreToTell('W')) ||
             (applies('B') && there(victim) && !game::inVehicle(victim) && moreToTell('B'));
  l.scene = applies('S') && nextClue('S') >= 0;
  l.suspect = openWith('A', &held);
  l.suspect = (!g.bVictim && openWith('B', &held)) || l.suspect;
  *off = l.people || l.scene ? game::dist2d(game::pos(game::me()), g.scene) : held;
  return l;
}

// What there is still to do. WRAPPING: the suspects are dealt with, only what can still be done counts. FIRST: the first
// of it in a few words, for the status bar.
std::vector<std::string> leads(bool wrapping = false, std::string* first = nullptr)
{
  std::vector<std::string> out;
  if (!g.story || !g.cast)
    return out;
  auto add = [&](std::string text, std::string brief) {
    if (first && out.empty())
      *first = std::move(brief);
    out.push_back(std::move(text));
  };
  auto reachable = [&](char r) {
    float off = 1e9f;
    return present(r) && (!wrapping || r == 'W' || (r == 'B' && g.bVictim) || openWith(r, &off));
  };
  for (char r : {'A', 'B', 'W'})
  {
    if (!applies(r) || !reachable(r))
      continue;
    if (!heardAny(r))
    {
      if (moreToTell(r)) // (the story may have nothing from them)
        add("Get " + label(r) + "'s side of it", core::fmt("talk to %s", inText(r).c_str()));
    }
    else if (canPress(r))
      add("Put what you found to " + label(r), core::fmt("put what you found to %s", inText(r).c_str()));
    else if (moreToTell(r))
      add("Ask " + label(r) + " what else they know", core::fmt("ask %s what else they know", inText(r).c_str()));
  }
  if (applies('S') && nextClue('S') >= 0)
    add("Look over the scene", "look over the scene");
  if (nextClue('a') >= 0 && reachable('A'))
    add("Look over " + label('A') + (g.moving ? " and their car" : ""), core::fmt("look over %s", inText('A').c_str()));
  if (applies('b') && nextClue('b') >= 0 && reachable('B'))
    add("Look over " + label('B') + (g.moving ? " and their car" : ""), core::fmt("look over %s", inText('B').c_str()));
  if (!g.rang && !wrapping)
    add("Have dispatch call the caller back", "have dispatch call the caller back");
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
  const Fit fit = worth();
  if (guiltyRole(r))
    switch (d)
    {
    case Deal::Arrested:
      // (They ran from you, fought you or hurt somebody: no ticket would have done.)
      return fit == Fit::Arrest || (r == 'A' ? g.groundsA || g.struckA : g.groundsB || g.struckB)
                 ? "You arrested " + who + ": it holds up."
                 : "You arrested " + who + ": a ticket would have done.";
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

// Reason enough to arrest them, whatever the call was about.
bool otherGrounds(const Ped& p)
{
  const persona::Conduct& c = persona::conduct(p);
  return !persona::of(p).warrant.empty() || c.fled || c.fledVehicle || c.fought || c.drunkDriving() || c.weaponFound || c.contrabandFound ||
         c.stolenVehicle;
}

// You're looking at an officer or someone on the ground (contacts::interactionTarget has the people to talk to).
bool facingSomebody()
{
  for (const Ped& p : game::nearbyPeds(10.f, 32))
  {
    float x = 0, y = 0;
    if (p != game::me() && game::exists(p) && game::isHuman(p) && (game::dead(p) || game::isCop(p)) &&
        game::screenPos(game::pos(p), &x, &y) && std::fabs(x - 0.5f) + std::fabs(y - 0.5f) * 0.6f < 0.25f)
      return true;
  }
  return false;
}

// "Look over the scene" on the Context button, where it happened. A 10-99 and the people there come first: it's there
// once you haven't been looking at anybody for a moment. With evidence on, your flashlight does it better, and has the button.
void offerSearch(double now)
{
  constexpr float kNear = 8.f;
  const Ped self = game::me();
  if (g.moving || g.searchUntil != 0 || nextClue('S') < 0 || game::inVehicle(self) || game::dead(self) ||
      game::dist2d(game::pos(self), g.scene) > kNear || !evidencescene::offersLook())
    return;
  // (What else is on this button at once: it's asked for later in the frame, and the first asked would have it.)
  const Ped t = contacts::interactionTarget();
  if (scene::offering() || scene::fistfight() || pursuit::active() || arrestscene::busy(self) || escort::busy(self) ||
      (t.valid() && game::distTo(t) < 20.f))
    g.faced = now;
  else if (now >= g.nextGlance)
  {
    g.nextGlance = now + 0.15;
    if (!callouts::hostiles().empty() || facingSomebody())
      g.faced = now;
  }
  if (now - g.faced > 0.6)
    prompt::offer("Look over the scene", [] {
      core::log("case %s: the scene looked over with the Context button", g.call.c_str());
      searchScene();
    });
}

// How a call is worked: said once ever, on foot and with nothing more pressing going on.
void howTo(double now)
{
  static bool s_told = false;
  if (s_told || g.arrivedAt == 0 || now - g.arrivedAt < 4.0 || g.moving || game::inVehicle(game::me()) || pursuit::active() ||
      scene::fistfight() || scene::gunfight() || scene::offering())
    return;
  s_told = true;
  core::Ini ini;
  ini.load(core::iniPath());
  if (ini.geti("told_investigations", 0) != 0)
    return;
  ini.seti("told_investigations", 1);
  ini.save(core::iniPath());
  core::notify("Ask everyone, look around, then put it to them. Case notes are in the police menu.");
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
  if (game::exists(witness))
    g.postW.at = game::pos(witness);
  if (g.bVictim)
    g.postB.at = game::pos(victim);
  g.nameA = persona::realName(g.a);
  if (!g.b.empty())
    g.nameB = callouts::officerCall() ? "the officer" : persona::realName(g.b.front());
  if (g.story->bac >= 0.f || has(g.story->license))
  {
    persona::Override o;
    o.bac = g.story->bac; // (-1: as rolled)
    if (has(g.story->license))
      o.license = g.story->license;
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
  g.arrivedAt = core::now();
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
  return r && (heardAny(r) || !moreToTell(r)); // (the story may have nothing from them: nothing to go on asking for)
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
    q.asked = g.heard[i] != 0;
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
  g.linger.news = core::now();
  if (fact == kPressed)
  {
    if (!canPress(r))
      return notes;
    if (folds(p, r))
    {
      (r == 'A' ? g.admittedA : g.admittedB) = true;
      g.statements.push_back(label(r) + " admitted it.");
      evidence::confessed(p, fillIn(pressOf(r).admit));
      notes.push_back(worth() == Fit::Arrest ? "(They admit it: enough for an arrest.)" : "(They admit it.)");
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
  keepEvidence(g.story->said[size_t(fact)].against, r, 0, label(r), g.statements.back());
  pointOut(&notes);
  return notes;
}

// What the call still has to give about somebody, for the case against them.
Still still(const Ped& p)
{
  Still s;
  const char r = roleIn(p);
  if (r != 'A' && r != 'B')
    return s;
  const Ped victim = g.bVictim && !g.b.empty() ? g.b.front() : Ped{};
  s.people = (applies('W') && there(g.witness) && moreToTell('W')) || (applies('B') && there(victim) && !(victim == p) && moreToTell('B'));
  s.scene = applies('S') && nextClue('S') >= 0;
  s.caller = !g.rang && nextClue('D') >= 0;
  s.admission = canPress(r);
  return s;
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
  // (With evidence on, more may lie close by than the story has: casings, blood. It's found the same way.)
  const bool more = evidencescene::closeBy() > 0;
  if (more && (!active() || g.moving) && callouts::hostiles().empty() && !game::inVehicle(game::me()))
    return evidencescene::lookAround();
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
  if (d > 20.f && !more)
    return core::notify("The scene is %s from you: go there first.", core::distance(d).c_str());
  if (nextClue('S') < 0 && !more)
    return core::notify("You've been over the scene already. Nothing more here.");
  g.searchUntil = core::now() + 5.0;
  kneelBegin(g.searchUntil);
}

// ---- For evidencescene.cpp: what the story left at the scene ----
bool place(Place* out)
{
  *out = Place{};
  if (!active() || g.moving)
    return false;
  out->serial = g.serial;
  out->at = g.scene;
  out->suspect = there(g.a) ? g.a : Ped{};
  out->charge = ownCharge(g.a);
  for (size_t i = 0; i < g.found.size(); ++i)
  {
    const Clue& c = g.story->clues[i];
    if (c.where == 'S' && !g.found[i])
      out->clues.push_back({int(i), c.text, c.against == 'A' ? g.a : c.against == 'B' && !g.b.empty() ? g.b.front() : Ped{}});
  }
  return true;
}

void foundAtScene(int serial, int clue)
{
  if (active() && serial == g.serial && clue >= 0 && size_t(clue) < g.found.size() && !g.found[size_t(clue)])
    addClue(clue, "At the scene");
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
  items.back().now = ui::worth::kNotes;
  if (g.cast && !g.moving && nextClue('S') >= 0)
  {
    items.push_back(ui::action("Look over the scene", "Look for anything left behind (on foot, where it happened).", [] {
      ui::close();
      searchScene();
    }));
    items.back().now = ui::worth::kLook;
  }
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
  {
    // (A story any call can have has a charge for want of a better one: what the call is about comes first.)
    const std::string own = ownCharge(p);
    return !has(g.story->charge) || (anyCall() && !own.empty()) ? own : std::string(g.story->charge);
  }
  return callouts::chargeFor(callouts::reasonFor(p)); // a suspect of the call all the same
}

int grounds(const Ped& p, std::string* why)
{
  const char r = roleIn(p);
  if (!r || !established(r))
    return 0;
  *why = admitted(r) ? "They admitted it." : "Everything you found points at them.";
  return worth() == Fit::Arrest ? 2 : 1;
}

void dealt(const Ped& p, Deal d)
{
  const char r = roleIn(p);
  if (r)
    g.linger.news = core::now();
  if ((r == 'W' || (r == 'B' && g.bVictim)) && (d == Deal::LetGo || d == Deal::Cited))
    left(p); // (sent on their way)
  if (r != 'A' && r != 'B')
    return;
  Deal& now = r == 'A' ? g.dealA : g.dealB;
  if ((d == Deal::Gone || d == Deal::Dead) && now != Deal::None)
    return; // you'd dealt with them before
  if (d == Deal::None && now != Deal::Dead)
    return; // (a medic brought them back: only their death is taken back)
  now = d;
  if (d == Deal::Arrested)
  {
    (r == 'A' ? g.groundsA : g.groundsB) = otherGrounds(p);
    (r == 'A' ? g.struckA : g.struckB) = persona::conduct(p).attacked;
  }
  if (d == Deal::LetGo || d == Deal::Cited)
    left(p);
}

void left(const Ped& p)
{
  if (roleIn(p))
    g.gone.push_back(p);
}

// The suspects are dealt with: is there more to do, and are you still at it?
bool unfinished(double now)
{
  if (!active())
    return false;
  float off = 0.f;
  const caserules::Left l = whatsLeft(&off);
  const Vehicle mine = game::myVehicle();
  const bool driving = game::exists(mine) && game::speed(mine) > 3.f;
  switch (caserules::step(g.linger, l, off, driving, now))
  {
  case caserules::Turn::Begins:
  case caserules::Turn::Remind:
  {
    std::vector<std::string> lines = leads(true);
    if (lines.size() > 4)
      lines.resize(4);
    lines.push_back("Go Code 4 in the police menu, or drive off, when you're done.");
    ui::toast("The case is still open", lines, 12.0);
    core::log("case %s: the suspects are dealt with, still open: people %d, scene %d, suspect %d, %.0f m off", g.call.c_str(), l.people,
              l.scene, l.suspect, off);
    return true;
  }
  case caserules::Turn::Open: return true;
  case caserules::Turn::DroveOff:
    core::log("case %s: you drove off, %.0f m away", g.call.c_str(), off);
    return false;
  case caserules::Turn::Forgotten: core::log("case %s: nothing happened for a long time", g.call.c_str()); return false;
  default: return false;
  }
}

bool wayBack(Vector3* at)
{
  if (!active() || g.moving)
    return false;
  float off = 0.f;
  const caserules::Left l = whatsLeft(&off);
  *at = g.scene;
  return l.people || l.scene;
}

std::string nextStep()
{
  std::string first;
  leads(callouts::wrappingUp(), &first);
  return first;
}

void tick(double now)
{
  kneelTick(now);
  if (g.searchUntil != 0 && now >= g.searchUntil)
  {
    g.searchUntil = 0;
    kneelEnd();
    const int i = active() ? nextClue('S') : -1;
    const int found = evidence::on() ? evidencescene::lookedOver() : -1; // (only what lies close by)
    if (found == 0)
      core::notify(evidencescene::canLight() ? "Nothing right here. Look further around with your flashlight." : "Nothing right here. Look further around.");
    else if (found < 0 && i >= 0)
      addClue(i, "At the scene");
  }
  if (!active())
    return;
  offerSearch(now);
  if (now < g.nextTend)
    return;
  g.nextTend = now + 3.0;
  // The witness and the victim wait for you and look at you when you're close (not while somebody's still fighting).
  if (!callouts::hostiles().empty())
    return;
  howTo(now);
  std::vector<std::pair<Ped, Case::Post*>> waiting;
  if (g.witness.valid())
    waiting.push_back({g.witness, &g.postW});
  if (g.bVictim && !callouts::officerCall())
    waiting.push_back({g.b.front(), &g.postB});
  const Ped self = game::me();
  for (const auto& w : waiting)
  {
    const Ped p = w.first;
    Case::Post& post = *w.second;
    if (!there(p) || contacts::known(p) || game::inVehicle(p) || game::ragdoll(p) || backup::medicsWith(p))
      continue;
    const float d = game::distTo(p), off = game::dist2d(game::pos(p), post.at);
    if (d < 12.f)
      post.at = game::pos(p), post.back = false; // (you're with them: here will do)
    else if (off > (post.back ? 2.5f : 7.f))
    {
      // Driven off by the fight, or away with a medic: they come back, or you'd have nobody to ask.
      if (!post.back)
        core::log("case %s: the %s is %.0f m from where they were: they come back", g.call.c_str(), p == g.witness ? "witness" : "victim",
                  off);
      post.back = true;
      if (now >= post.next)
      {
        post.next = now + 6.0;
        game::keep(p);
        game::ignoreWorld(p, true);
        if (!game::moveTo(p, post.at, off > 25.f ? 2.f : 1.f))
          post.at = game::pos(p); // (no way to send them back: they wait where they are)
      }
      continue;
    }
    else if (post.back)
      post.back = false, post.next = 0;
    if (d > 45.f)
    {
      // You're after someone: they wait.
      if (now >= post.next)
      {
        post.next = now + 15.0;
        game::keep(p);
        game::standStill(p, 25000);
      }
      continue;
    }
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
  // What a search turned up on them once they were in cuffs counts as well.
  if (g.dealA == Deal::Arrested && game::exists(g.a))
    g.groundsA = g.groundsA || otherGrounds(g.a);
  if (g.dealB == Deal::Arrested)
    for (const Ped& p : g.b)
      g.groundsB = g.groundsB || (game::exists(p) && contacts::inCustody(p) && otherGrounds(p));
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
  kneelEnd();
  g = Case{};
}
} // namespace cases
