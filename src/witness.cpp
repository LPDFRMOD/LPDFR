// The people who saw it (witness.h). When you hurt or kill somebody who was no threat, whoever is close by and can see it
// stands there for a moment, and then some of them do something:
//  - some film you: the phone comes out, they keep you in the picture, walk after you, and stop when you're gone or they've
//    had enough. What's on the video is what you did in that time. Then they stand and send it to Internal Affairs;
//  - some call it in, the phone at their ear.
// You can see them at it, over their heads too, until it's sent. Up to then you can talk to them: tell them what happened (they
// may let it go), give them your name and badge number (it counts for you), ask them to step back, or take the phone off them:
// that video is gone, and what you just did is a complaint of its own.
//
// With good reason to (threats.cpp) nobody reports you, and if they came at you with a car, somebody who saw it says so.
//
// Nobody there: nobody reports it. A death is still looked into, and now and then traced to you.
#include "witness.h"

#include "affairs.h"
#include "footage.h"
#include "phone.h"
#include "radio.h"
#include "threats.h"
#include "witnessrules.h"

#include <algorithm>
#include <cmath>

namespace witness
{
namespace
{
using iarules::Allegation;
using iarules::Kind;
using iarules::Shot;
using witnessrules::Role;

enum class Stage
{
  Shocked, // it's just happened
  Filming,
  Sending,
  Calling,
  Held,  // you've stopped them
  Going  // done
};
struct Watcher
{
  Ped p;
  Role role = Role::Film;
  Stage stage = Stage::Shocked;
  std::vector<Allegation> about; // what they've seen
  Vector3 at{};                  // where it was
  int temper = 50;
  bool death = false, told = false, explained = false, badge = false, back = false, noted = false;
  unsigned facts = 0, shots = 0; // what's on the video already
  std::string film;
  double since = 0, stageAt = 0, began = 0, seenAt = 0, next = 0, faceAt = 0, sayAt = 0, busyAt = 0;
  double ready = 0;   // when they do something
  int seconds = 0;    // of video
};
std::vector<Watcher> g_list;
struct Hurt // somebody you hurt, who may report it once they're back on their feet
{
  Ped p;
  Allegation what;
  double at = 0;
};
std::vector<Hurt> g_hurt;
double g_next = 0;
double g_lastSaid = -100; // that somebody is filming
struct Ally // somebody who says you had no choice
{
  Ped p;
  double at = 0;
} g_ally;

const char* const kLogStage[] = {"shocked", "filming", "sending it", "calling", "held", "done"};

const char* const kStart[] = {"Oh my God. I'm getting this. I'm getting all of this.", "I got you on video! I saw that!",
                              "Did you see that? I'm filming! I'm filming!", "That was a cop! That cop just did that!"};
const char* const kFilming[] = {"This is all on video. All of it.", "What's your badge number? Say it for the camera.", "They didn't do anything to you!",
                                "Everybody's going to see this.", "I'm not going anywhere. Public street."};
const char* const kCalling[] = {"Yes, hello? I want to report an officer. I just saw it happen.", "I need to report a police officer. Yes, right now. I'm standing here.",
                                "Hi, I just watched a cop hurt somebody who wasn't doing anything."};
const char* const kNoChoice[] = {"That car came right at you! You had no choice, officer. I'll tell anybody who asks.",
                                 "They tried to run you over! I saw the whole thing!", "Oh my God. They were trying to kill you with that car. Are you okay?"};
const char* const kSending[] = {"There. Let's see what Internal Affairs says.", "Sent. Good luck explaining that one.", "It's sent. You can't take that back."};

double when() // the time (what's said back to you comes later)
{
  return core::now();
}

Watcher* find(const Ped& p)
{
  for (Watcher& w : g_list)
    if (w.p == p)
      return &w;
  return nullptr;
}

template <size_t N> void say(Watcher& w, const char* const (&lines)[N], double now, double pause)
{
  w.sayAt = now + pause;
  if (game::exists(w.p) && !game::dead(w.p) && game::distTo(w.p) < 30.f)
    radio::pedSay(w.p, lines[size_t(core::randInt(0, int(N) - 1))], true);
}

void to(Watcher& w, Stage s, double now)
{
  core::log("witness %s: %s, %.0f m from you, %.0f s in", game::ref(w.p).c_str(), kLogStage[int(s)], game::distTo(w.p), now - w.since);
  w.stage = s;
  w.stageAt = now;
  w.next = now;
  w.faceAt = now;
}

bool yours(const Ped& p)
{
  return contacts::isStopped(p) || contacts::inCustody(p) || pursuit::involves(p);
}

void note(Watcher& w, Shot s, double now)
{
  const unsigned bit = 1u << (unsigned(s) & 31u);
  if (w.stage != Stage::Filming || (w.shots & bit))
    return;
  w.shots |= bit;
  Allegation a;
  a.footage = w.film;
  iarules::film(&a, int(now - w.began), s);
  w.film = a.footage;
}

int recorded(const Watcher& w, double now)
{
  return w.stage == Stage::Filming ? w.seconds + int(now - w.began) : w.seconds;
}

// What they have goes to Internal Affairs.
void report(Watcher& w, bool video)
{
  const std::string who = persona::realName(w.p);
  for (Allegation a : w.about)
  {
    a.by = who;
    a.facts |= w.facts;
    if (video && a.evidence != iarules::Evidence::Judge)
    {
      a.evidence = iarules::Evidence::Video;
      a.seconds = std::max(1, w.seconds);
      a.footage = w.film;
    }
    affairs::file(a, core::randFloat(20.f, 50.f));
  }
  w.about.clear();
}

// Their own way again.
void letGo(Watcher& w, bool wander)
{
  phone::use(w.p, phone::Use::None);
  if (!game::exists(w.p))
    return;
  game::unclaim(w.p);
  if (yours(w.p) || contacts::known(w.p))
    return;
  if (!game::dead(w.p))
  {
    game::ignoreWorld(w.p, false);
    if (wander)
      game::wander(w.p);
  }
  game::release(w.p);
}

void done(Watcher& w, double now)
{
  phone::use(w.p, phone::Use::None);
  to(w, Stage::Going, now);
}

bool aimedAt(const Ped& p)
{
  return game::aimedAt() == p && game::armed(game::me()) && game::distTo(p) < 40.f;
}

void stopFilming(Watcher& w, double now, Stage next)
{
  if (w.stage == Stage::Filming)
    w.seconds += int(now - w.began);
  to(w, next, now);
}

// ---- What they do, a few times a second ----
void shocked(Watcher& w, double now)
{
  if (now >= w.faceAt)
    w.faceAt = now + 2.0, game::turnToFace(w.p, game::me());
  if (now < w.ready)
    return;
  phone::use(w.p, w.role == Role::Film ? phone::Use::Film : phone::Use::Call);
  if (!phone::out(w.p) && now - w.ready < 7.0)
    return;
  w.began = w.seenAt = now;
  to(w, w.role == Role::Film ? Stage::Filming : Stage::Calling, now);
  if (w.role == Role::Film)
    note(w, Shot::Start, now), say(w, kStart, now, 9.0);
  else
    say(w, kCalling, now, 30.0);
  if (now - g_lastSaid > 20.0 && game::distTo(w.p) < 45.f)
  {
    g_lastSaid = now;
    core::notify(w.role == Role::Film ? "Somebody is filming you. Talk to them, or do the right thing in front of them."
                                      : "Somebody is calling Internal Affairs about what they saw.");
  }
}

// What happens in the picture.
void watch(Watcher& w, double now)
{
  const Ped me = game::me();
  if (aimedAt(w.p) && !(w.facts & iarules::kAimed))
  {
    w.facts |= iarules::kAimed;
    note(w, Shot::Aimed, now);
    if (w.stage != Stage::Calling)
      radio::pedSay(w.p, "You're pointing a gun at me? It's all on camera! All of it!", true), w.sayAt = now + 8.0;
    Allegation a = affairs::make(Kind::Gunpoint, game::pos(w.p), "");
    footage::saw(footagerules::Seen::Aimed, w.p);
    footage::mark(a.id, w.p, false);
    a.what = w.stage == Stage::Calling ? "you pointed your gun at someone who was reporting you" : a.what;
    w.about.push_back(a);
    core::log("witness %s: you aim at them", game::ref(w.p).c_str());
  }
  if (backup::emsCount() > 0 && !(w.facts & iarules::kMedics))
    w.facts |= iarules::kMedics, note(w, Shot::Medics, now);
  if (game::armed(me) && now - w.began > 2.0)
    note(w, Shot::Weapon, now);
  if (game::inVehicle(me) && now - w.began > 2.0)
    note(w, Shot::Drove, now);
}

void left(Watcher& w, double now)
{
  if (!(w.facts & iarules::kMedics) && w.death + int(w.about.size()) > 0 && game::dist2d(game::pos(game::me()), w.at) > 40.f)
    w.facts |= iarules::kLeft, note(w, Shot::Left, now);
}

void filming(Watcher& w, double now)
{
  const Ped me = game::me();
  const float d = game::distTo(w.p);
  watch(w, now);
  const bool sees = d < witnessrules::kLosesYou && game::clearLos(w.p, me);
  if (sees)
    w.seenAt = now;
  const int length = recorded(w, now);
  if (now - w.seenAt > witnessrules::kHidden || d > witnessrules::kLosesYou + 15.f || double(length) > witnessrules::filmsFor(w.temper))
  {
    left(w, now);
    if (length < witnessrules::kLeast)
      return done(w, now);
    stopFilming(w, now, Stage::Sending);
    phone::use(w.p, phone::Use::Read);
    game::clearTasks(w.p, false);
    game::standStill(w.p, -1);
    if (d < 60.f)
      core::notify("They've stopped filming. They're sending the video to Internal Affairs.");
    return;
  }
  if (now >= w.sayAt && d < 20.f && !radio::asking())
    say(w, kFilming, now, core::randFloat(9.f, 14.f));
  if (now < w.next)
    return;
  w.next = now + 1.0;
  const float step = w.back && d > 9.f && d < 22.f ? 0.f : witnessrules::step(w.back ? d - 6.f : d);
  if (step != 0.f && !game::inVehicle(me))
  {
    const Vector3 a = game::pos(w.p), b = game::pos(me);
    const float len = std::max(0.1f, game::dist2d(a, b)), k = step / len;
    game::moveTo(w.p, game::vec(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z), step > 12.f ? 2.f : 1.f);
    w.faceAt = now + 1.0;
  }
  else if (now >= w.faceAt)
    w.faceAt = now + 1.6, game::turnToFace(w.p, me);
}

void sending(Watcher& w, double now)
{
  const bool call = w.stage == Stage::Calling;
  if (call)
    watch(w, now);
  else if (aimedAt(w.p))
    watch(w, now);
  if (now - w.stageAt < (call ? witnessrules::kCalling : witnessrules::kSending))
    return;
  if (call)
    left(w, now);
  report(w, !call && w.seconds > 0);
  if (game::distTo(w.p) < 60.f)
    core::notify(call ? "They've reported you to Internal Affairs." : "The video is with Internal Affairs.");
  if (!call)
    say(w, kSending, now, 60.0);
  done(w, now);
}

// FALSE: over with.
bool step(Watcher& w, double now)
{
  if (!game::exists(w.p) || game::dead(w.p))
  {
    // Whoever is dead or gone before it was sent tells nobody.
    if (!game::exists(w.p) && w.stage != Stage::Going && (w.seconds >= witnessrules::kLeast || w.role == Role::Call))
      core::log("witness: gone before it was sent");
    phone::drop(w.p);
    letGo(w, false);
    return false;
  }
  if (yours(w.p))
  {
    // You've stopped them. The phone goes in the pocket, and what's on it stays there.
    if (w.stage != Stage::Held && w.stage != Stage::Going)
    {
      stopFilming(w, now, Stage::Held);
      phone::use(w.p, phone::Use::None);
    }
    return now - w.since < 1800.0;
  }
  if (w.stage == Stage::Held)
  {
    // Let go again: now they send it.
    game::claim(w.p);
    game::keep(w.p);
    game::ignoreWorld(w.p, true);
    const bool video = w.role == Role::Film && w.seconds >= witnessrules::kLeast;
    if (w.role == Role::Film && !video)
      return letGo(w, true), false;
    phone::use(w.p, video ? phone::Use::Read : phone::Use::Call);
    to(w, video ? Stage::Sending : Stage::Calling, now);
    return true;
  }
  if (game::ragdoll(w.p) && w.stage != Stage::Going) // (knocked over: the phone is out of their hand)
  {
    if (w.stage == Stage::Filming)
      stopFilming(w, now, Stage::Sending);
    w.stageAt = now;
    w.busyAt = now;
    return true;
  }
  if (w.busyAt != 0 && now - w.busyAt > 1.5)
  {
    w.busyAt = 0;
    phone::use(w.p, w.role == Role::Film ? phone::Use::Read : phone::Use::Call);
  }
  switch (w.stage)
  {
  case Stage::Shocked: shocked(w, now); break;
  case Stage::Filming: filming(w, now); break;
  case Stage::Sending:
  case Stage::Calling: sending(w, now); break;
  case Stage::Going:
    if (now - w.stageAt < 2.5)
      break;
    letGo(w, true);
    return false;
  case Stage::Held: break;
  }
  return true;
}

// ---- What you say to them ----
void explain(const Ped& p)
{
  Watcher* w = find(p);
  if (!w || radio::asking())
    return;
  w->explained = true;
  radio::youSay(footage::recording()      ? "Listen to me. I know how that looked. It's all on my body camera, and they're going to see every second of it."
                : backup::emsCount() > 0 ? "Listen to me. I know how that looked. The ambulance is on its way, and I'm going to answer for it."
                                         : "Listen to me. I know how that looked, and I'm not going to hide from it.",
                [p] {
                  Watcher* w = find(p);
                  if (!w || w->stage == Stage::Going || w->stage == Stage::Held || !game::exists(p) || game::dead(p))
                    return;
                  const double now = when();
                  w->facts |= iarules::kExplained;
                  footage::saw(footagerules::Seen::Explained, p);
                  note(*w, Shot::Explained, now);
                  const bool medics = (w->facts & iarules::kMedics) || backup::emsCount() > 0;
                  const bool lets = !(w->facts & iarules::kAimed) &&
                                    witnessrules::persuaded(w->death, medics, game::armed(game::me()), w->temper, core::randFloat(0.f, 1.f), footage::recording());
                  core::log("witness %s: you tell them what happened: %s", game::ref(p).c_str(), lets ? "they let it go" : "they go on");
                  if (!lets)
                  {
                    radio::pedSay(p, "Save it for them. I know what I saw.", true);
                    w->sayAt = now + 8.0;
                    return;
                  }
                  radio::pedSay(p, "Okay. Okay. I won't send it. Just look after them.", true);
                  core::notify("They've put the phone away: they won't report you.");
                  w->about.clear();
                  done(*w, now);
                });
}

void giveBadge(const Ped& p)
{
  Watcher* w = find(p);
  if (!w || radio::asking())
    return;
  w->badge = true;
  radio::youSay(core::fmt("My unit is %s. You have every right to report this.", radio::callsignSpoken().c_str()), [p] {
    Watcher* w = find(p);
    if (!w)
      return;
    w->facts |= iarules::kBadge;
    footage::saw(footagerules::Seen::Badge, p);
    note(*w, Shot::Badge, when());
    radio::pedSay(p, "Good. I will.", true);
  });
}

void stepBack(const Ped& p)
{
  Watcher* w = find(p);
  if (!w || radio::asking())
    return;
  w->back = true;
  radio::youSay("You can film. I need you to step back.", [p] {
    Watcher* w = find(p);
    if (!w || w->stage != Stage::Filming)
      return;
    radio::pedSay(p, "Fine. I can see you just as well from over here.", true);
    w->sayAt = when() + 8.0;
    w->next = 0;
  });
}

void takePhone(const Ped& p)
{
  Watcher* w = find(p);
  if (!w || radio::asking())
    return;
  if (game::distTo(p) > 2.6f)
    return core::notify("Walk up to them to take the phone.");
  radio::youSay("Give me the phone. That's evidence.", [p] {
    Watcher* w = find(p);
    if (!w || (w->stage != Stage::Filming && w->stage != Stage::Sending) || !game::exists(p) || game::dead(p))
      return;
    const double now = when();
    core::log("witness %s: you take the phone, %d s of video on it", game::ref(p).c_str(), recorded(*w, now));
    phone::drop(p);
    w->film.clear();
    w->seconds = 0;
    w->shots = 0;
    // The video is gone. What they saw isn't, and neither is this.
    for (Allegation& a : w->about)
      a.evidence = iarules::Evidence::Statement;
    w->about.push_back(affairs::make(Kind::Phone, game::pos(p), ""));
    footage::mark(w->about.back().id, p, false);
    report(*w, false);
    radio::pedSay(p, "That's my phone! You can't do that! I'm going to report you for this!", true);
    core::notify("The video is gone. They're going to report that you took their phone.");
    // Whoever else is filming has it on theirs.
    for (Watcher& o : g_list)
      if (!(o.p == p) && o.stage == Stage::Filming && game::clearLos(o.p, p))
        o.about.push_back(affairs::make(Kind::Phone, game::pos(p), ""));
    to(*w, Stage::Going, now);
    game::flee(p, game::me());
  });
}

bool fits(const Ped& p, const Ped& victim)
{
  return !(p == victim) && game::exists(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p) && !game::storyPed(p) &&
         !game::inVehicle(p) && !game::ragdoll(p);
}

Watcher& add(const Ped& p, Role role, const Allegation& a, double now)
{
  Watcher w;
  w.p = p;
  w.role = role;
  w.about.push_back(a);
  w.since = w.stageAt = now;
  w.temper = int(core::mix64(p.a ^ core::mix64(p.b ^ 0x71u)) % 100);
  w.at = game::pos(p);
  game::claim(p);
  game::keep(p);
  game::ignoreWorld(p, true);
  game::clearTasks(p, false);
  g_list.push_back(w);
  return g_list.back();
}
} // namespace

void happened(const Ped& victim, Kind kind)
{
  if (!affairs::on() || !game::exists(victim))
    return;
  const double now = core::now();
  const Vector3 at = game::pos(victim);
  const bool death = iarules::death(kind);
  // Somebody you hurt who was filming you, or calling: it's what they report, too.
  Allegation a = affairs::make(kind, at, "");
  footage::mark(a.id, victim, true);
  if (threats::hurtLately(now))
    a.facts |= iarules::kHurtYou;
  if (Watcher* v = find(victim); v && !death)
    v->about.push_back(a);
  // Those at it already have this as well.
  int filming = 0, calling = 0, seen = 0;
  for (Watcher& w : g_list)
  {
    if (w.stage == Stage::Going || w.p == victim || !game::exists(w.p) || game::dead(w.p) || game::dist(game::pos(w.p), at) > witnessrules::kSees + 10.f ||
        !game::clearLos(w.p, victim))
      continue;
    ++seen;
    (w.role == Role::Film ? filming : calling) += 1;
    w.about.push_back(a);
    w.death = w.death || death;
    note(w, Shot::Again, now);
  }
  std::vector<Ped> who;
  int others = 0; // (in a car, or somebody else's: they saw it, and drive on)
  for (const Ped& p : game::nearbyPeds(70.f, 48))
  {
    if (p == victim || find(p) || !game::exists(p) || game::dist(game::pos(p), at) > witnessrules::kSees || game::dead(p) || game::isPlayer(p) ||
        !game::isHuman(p) || game::isCop(p) || !game::clearLos(p, victim))
      continue;
    if (fits(p, victim) && !game::claimed(p) && !contacts::known(p) && !pursuit::involves(p) && !game::armed(p))
      who.push_back(p);
    else
      ++others;
  }
  seen += int(who.size()) + others;
  std::sort(who.begin(), who.end(), [&](const Ped& x, const Ped& y) { return game::dist(game::pos(x), at) < game::dist(game::pos(y), at); });
  for (size_t i = 0; i < who.size() && g_list.size() < 6; ++i)
  {
    const Role role = witnessrules::role(death, filming, calling, i + 1 == who.size(), core::randFloat(0.f, 1.f));
    if (role == Role::Watch)
      continue;
    (role == Role::Film ? filming : calling) += 1;
    Watcher& w = add(who[i], role, a, now);
    w.death = death;
    w.at = at;
    w.ready = now + core::randFloat(1.0f, 3.2f);
    core::log("witness %s: %.0f m off, temper %d: %s", game::ref(w.p).c_str(), game::distTo(w.p), w.temper, role == Role::Film ? "films" : "calls it in");
  }
  core::log("witness: %s: %d saw it, %d film, %d call", a.what.c_str(), seen, filming, calling);
  if (!death && core::chance(0.45f))
    g_hurt.push_back({victim, a, now + core::randFloat(7.f, 12.f)});
  if (filming + calling == 0 && witnessrules::traced(death, seen, core::randFloat(0.f, 1.f)))
  {
    Allegation t = a;
    t.evidence = iarules::Evidence::Traced;
    t.facts |= backup::emsCount() > 0 ? iarules::kMedics : 0u;
    affairs::file(t, core::randFloat(120.f, 240.f));
  }
}

void standsUp(const Ped& victim, const std::string& why)
{
  if (!affairs::on() || !game::exists(victim))
    return;
  core::notify("You had good reason: %s. Nobody reports you.", why.c_str());
  float best = witnessrules::kSees;
  Ally ally;
  for (const Ped& p : game::nearbyPeds(50.f, 48))
    if (const float d = game::dist(game::pos(p), game::pos(victim));
        d < best && fits(p, victim) && !game::claimed(p) && !contacts::known(p) && !pursuit::involves(p) && !game::armed(p) && !find(p) && game::clearLos(p, victim))
      best = d, ally = {p, core::now() + core::randFloat(1.5f, 3.f)};
  if (ally.p.valid())
    g_ally = ally;
}

void hasVideo(const Ped& p, const Allegation& a, int seconds)
{
  if (!affairs::on() || !game::exists(p) || game::dead(p) || find(p))
    return;
  const double now = core::now();
  Watcher& w = add(p, Role::Film, a, now);
  w.seconds = std::max(1, seconds);
  w.film = "0" + std::string(1, char(Shot::Aimed));
  w.facts = iarules::kAimed;
  phone::use(p, phone::Use::Read);
  game::standStill(p, -1);
  to(w, Stage::Sending, now);
}

bool saw(const Ped& p)
{
  const Watcher* w = find(p);
  return w && w->stage != Stage::Going;
}

std::vector<contacts::ContextAction> actions(const Ped& p)
{
  std::vector<contacts::ContextAction> out;
  const Watcher* w = find(p);
  if (!w || yours(p) || w->stage == Stage::Going || w->stage == Stage::Held)
    return out;
  if (!w->explained)
    out.push_back({"Tell them what happened", [p] { explain(p); }});
  if (!w->badge)
    out.push_back({"Give your badge number", [p] { giveBadge(p); }});
  if (w->stage == Stage::Filming && !w->back)
    out.push_back({"Ask them to step back", [p] { stepBack(p); }});
  if ((w->stage == Stage::Filming || w->stage == Stage::Sending) && phone::out(p))
    out.push_back({"Take the phone", [p] { takePhone(p); }});
  return out;
}

std::vector<callouts::Person> people()
{
  std::vector<callouts::Person> out;
  const double now = core::now();
  for (const Watcher& w : g_list)
  {
    if (!game::exists(w.p) || game::dead(w.p) || yours(w.p) || game::distTo(w.p) > 70.f)
      continue;
    const int s = recorded(w, now);
    switch (w.stage)
    {
    case Stage::Shocked: out.push_back({w.p, "WITNESS", "Saw what you did", ui::kAmber}); break;
    case Stage::Filming: out.push_back({w.p, "FILMING", core::fmt("On video: %d:%02d", s / 60, s % 60), ui::kRed}); break;
    case Stage::Sending: out.push_back({w.p, "SENDING VIDEO", "To Internal Affairs", ui::kRed}); break;
    case Stage::Calling: out.push_back({w.p, "REPORTING YOU", "On the phone to Internal Affairs", ui::kRed}); break;
    default: break;
    }
  }
  return out;
}

void tick(double now)
{
  phone::tick(now);
  if (g_ally.at != 0 && now >= g_ally.at && !radio::asking())
  {
    if (now - g_ally.at < 6.0 && game::exists(g_ally.p) && !game::dead(g_ally.p) && !find(g_ally.p) && game::distTo(g_ally.p) < 30.f)
      radio::pedSay(g_ally.p, kNoChoice[size_t(core::randInt(0, 2))], true);
    g_ally = Ally{};
  }
  for (size_t i = 0; i < g_hurt.size();)
  {
    const Hurt h = g_hurt[i];
    if (now < h.at)
    {
      ++i;
      continue;
    }
    g_hurt.erase(g_hurt.begin() + long(i));
    if (!game::exists(h.p) || game::dead(h.p) || game::ragdoll(h.p) || game::knockedOut(h.p) || game::inVehicle(h.p) || game::claimed(h.p) || contacts::known(h.p) ||
        pursuit::involves(h.p) || game::armed(h.p) || find(h.p) || game::distTo(h.p) > 90.f || g_list.size() >= 6)
      continue;
    Watcher& w = add(h.p, Role::Call, h.what, now);
    w.ready = now + 0.5;
    core::log("witness %s: hurt by you, and calls it in", game::ref(h.p).c_str());
  }
  if (g_list.empty() || now < g_next)
    return;
  g_next = now + 0.15;
  for (size_t i = 0; i < g_list.size();)
    if (step(g_list[i], now))
      ++i;
    else
      g_list.erase(g_list.begin() + long(i));
}

void clear()
{
  for (Watcher& w : g_list)
    letGo(w, true);
  g_list.clear();
  g_hurt.clear();
  g_ally = Ally{};
  phone::clear();
}
} // namespace witness
