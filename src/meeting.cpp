// Someone who remembers you comes over (meeting.h). They come on foot from out of your sight, are marked as soon as you can
// see them, and say what it is about. Then:
//  - someone you helped thanks you, and often knows about something going on close by (a crime on patrol that starts now, or
//    a place to look at, marked on the map);
//  - someone you ticketed, held, cuffed or hurt, or whose brother you locked up, has it out with you: hear them out, explain,
//    tell them to back off, or walk away. Left to it they get hotter, and swing at you in the end;
//  - some follow you around and film you; some want a fight; and now and then, after blood, one has a gun: they stop a way
//    off, shout, and keep a hand in their jacket for a few seconds before it comes out.
// They can be stopped, cuffed and charged like anybody, and your units see the fight (scene::attackers, scene::brawlers).
#include "meeting.h"

#include "affairs.h"
#include "fleet.h"
#include "footage.h"
#include "phone.h"
#include "radio.h"
#include "witness.h"

#include <algorithm>
#include <cmath>

namespace meeting
{
namespace
{
using meetrules::Act;
using meetrules::Say;
using meetrules::Turn;
using townrules::Memory;

enum class Stage
{
  None,
  Coming,
  Greeted, // friendly: said, and off in a moment
  Talking,
  Filming,
  Warning, // a hand in the jacket
  Fighting,
  Going // had their say
};

struct Meeting
{
  Stage stage = Stage::None;
  Ped ped;
  townrules::Resident who;
  Act act = Act::Thanks;
  End end = End::None;
  meetrules::Talk talk;
  int temper = 50, blip = 0;
  long long wall = 0;
  bool seen = false, shoved = false, gun = false, drawn = false, warned = false, aimed = false, hurtByYou = false;
  double filmFrom = 0; // since when they've had you on video
  double since = 0, stageAt = 0, next = 0, sayAt = 0, faceAt = 0, checkAt = 0, until = 0, downAt = 0;
  int blows = 0, health = 0, extended = 0;
  std::vector<const char*> said;
} g;

struct Lead // somewhere they told you to have a look
{
  int blip = 0;
  Vector3 at{};
  double until = 0;
} g_lead;
double g_nextTick = 0;

constexpr uint64_t kInCombatWith = 0x9959D871B7A60E03ull; // IS_PED_IN_COMBAT(ped, target), as scene.cpp
constexpr uint32_t kUnarmed = 0xA2719263u;

using Lines = std::vector<const char*>;

// The first thing they say, by what you did. ({who}: my brother, my cousin...; {name}: who it happened to.)
const Lines& opening(Memory m)
{
  static const Lines kHelped = {"Officer! I hoped I'd run into you. You really helped me that day.",
                                "Hey, it's you! You came when I called. I never got to say thank you.",
                                "Officer, remember me? You took my report. It meant a lot that somebody listened."};
  static const Lines kWarned = {"Hey, officer! You let me off with a warning. I've been careful ever since.",
                                "You're the one who gave me a break. I didn't forget that.",
                                "Officer! You could have written me up and you didn't. Thank you."};
  static const Lines kCited = {"You! You wrote me that ticket. You know what that cost me?",
                               "Well look who it is. The one with the ticket book.",
                               "I'm still paying off that ticket of yours. Real nice."};
  static const Lines kKept = {"You kept me standing there forever, and for what? Nothing!",
                              "Remember me? You held me up half the day and found nothing. Not one thing.",
                              "I missed work because of you. You had nothing on me and you knew it."};
  static const Lines kGunpoint = {"You pointed a gun at me! A gun! I hadn't done anything!",
                                  "You remember me? I'm the one you had at gunpoint for no reason.",
                                  "I still see that gun of yours when I close my eyes. You know that?"};
  static const Lines kCuffed = {"You put me in handcuffs in front of everybody, and then you just let me go!",
                                "Remember me? Cuffs on, cuffs off, have a nice day. Who does that?",
                                "My neighbors watched you put me in cuffs. For nothing!"};
  static const Lines kHurt = {"You hurt me! I can still barely sleep on that side. You remember that?",
                              "There you are. You put me on the ground. You think I forgot that?",
                              "Look at me when I'm talking to you! You did this to me!"};
  static const Lines kJailed = {"You locked up {who}! {name} is sitting in a cell because of you!",
                                "You're the one who took {name} in. That's {who} you put away!",
                                "Do you know what it's like at home without {name}? You did that!"};
  static const Lines kKilled = {"You killed {name}! That was {who}! You killed {who}!",
                                "You! You remember {name}? You shot {who} down in the street!",
                                "{name} is dead because of you. That was {who}!"};
  switch (m)
  {
  case Memory::Helped: return kHelped;
  case Memory::Warned: return kWarned;
  case Memory::Cited: return kCited;
  case Memory::Kept: return kKept;
  case Memory::Gunpoint: return kGunpoint;
  case Memory::Cuffed: return kCuffed;
  case Memory::Hurt: return kHurt;
  case Memory::KinJailed: return kJailed;
  case Memory::KinKilled: return kKilled;
  }
  return kHelped;
}

// While they're at it: calmer, and close to swinging.
const Lines& going(Memory m, bool hot)
{
  static const Lines kSore = {"I pay your salary, you know that?", "You people never have to answer for anything.",
                              "Say something! Don't just stand there!", "I want your name and your badge number.",
                              "You ever think about the people you do this to?", "I told everybody about you."};
  static const Lines kGrief = {"You don't get to just walk around like nothing happened.", "You ever think about {name}? Even once?",
                               "What am I supposed to tell the family?", "{name} had a life. {name} had plans.",
                               "You go home at night. {name} doesn't."};
  static const Lines kHot = {"You think that badge is going to help you?", "Come on then! Do something!",
                             "I swear, one more word out of you!", "Get your hand off that belt and look at me!",
                             "I ought to knock you flat right here."};
  return hot ? kHot : townrules::kin(m) ? kGrief : kSore;
}

const Lines kSettled = {"All right. All right. I just needed somebody to hear it.", "Okay. I said what I had to say. Thanks for listening.",
                        "Fine. At least you talked to me. That's more than last time."};
const Lines kLeaves = {"You know what? You're not worth it.", "Whatever. This isn't over.", "Forget it. I'm done talking to you.",
                       "Yeah, walk away. That's what you people do."};
const Lines kSwings = {"That's it!", "You had this coming!", "I've had enough of you!"};
const Lines kFilming = {"I'm recording this. Say hi to the camera, officer.", "Smile. This is going online tonight.",
                        "Everybody's going to see what you're really like.", "Don't mind me. Public street, right?",
                        "Go on, do your job. I'll just be right here filming."};
const Lines kGunTalk = {"Don't come any closer! You stay right there!", "You're going to listen to me now! You hear me?",
                        "I've been waiting for this. Every single day!"};

const char* relation(const townrules::Resident& w)
{
  const int t = townrules::temper(w);
  return t % 4 == 0 ? "my cousin" : w.aboutMale ? "my brother" : "my sister";
}

std::string filled(const char* line)
{
  std::string s = line;
  for (const auto& f : {std::pair<std::string, std::string>{"{who}", relation(g.who)}, {"{name}", g.who.about}})
    for (size_t at = 0; (at = s.find(f.first, at)) != std::string::npos; at += f.second.size())
      s.replace(at, f.first.size(), f.second);
  return s;
}

// One of these they haven't said yet (none left: nothing).
void says(const Lines& lines, double now)
{
  Lines left;
  for (const char* l : lines)
    if (std::find(g.said.begin(), g.said.end(), l) == g.said.end())
      left.push_back(l);
  g.sayAt = now + core::randFloat(6.5f, 9.5f);
  if (left.empty() || !game::exists(g.ped))
    return;
  const char* l = left[size_t(core::randInt(0, int(left.size()) - 1))];
  g.said.push_back(l);
  radio::pedSay(g.ped, filled(l), true);
}

const char* pickHail()
{
  static const char* const kHail[] = {"Hey! You! Yeah, you, officer!", "Hey! I know you!", "Don't you walk away! I know that face!"};
  return kHail[core::randInt(0, 2)];
}

bool hostile()
{
  return !townrules::good(g.who.kind);
}

const char* kLogStage[] = {"none", "coming", "greeted", "talking", "filming", "warning", "fighting", "going"};
const char* kLogAct[] = {"thanks", "a tip", "a remark", "an argument", "filming you", "a fight", "a gun"};
const char* kLogKind[] = {"helped", "warned", "ticketed", "kept long", "at gunpoint", "cuffed, let go", "hurt", "family locked up", "family killed"};
const char* kLogEnd[] = {"none", "missed", "friendly", "settled", "angry", "fought"};

void stage(Stage s, double now)
{
  g.stage = s;
  g.stageAt = now;
  g.next = now;
  core::log("meeting %s: %s (heat %.0f, %.0f m from you)", game::ref(g.ped).c_str(), kLogStage[int(s)], g.talk.heat, game::distTo(g.ped));
}

void blip(const char* style)
{
  game::blipRemove(g.blip);
  g.blip = game::blipAdd(game::pos(g.ped), style, "blip_npc_target");
}

int officersNear()
{
  int n = partner::present() && game::dist(game::pos(partner::ped()), game::pos(g.ped)) < 14.f ? 1 : 0;
  for (const Ped& o : backup::officers())
    n += !game::inVehicle(o) && game::dist(game::pos(o), game::pos(g.ped)) < 14.f ? 1 : 0;
  return n;
}

// They're on the books already: the stop, the arrest or the chase has them from here.
bool yours()
{
  return contacts::isStopped(g.ped) || contacts::inCustody(g.ped) || pursuit::involves(g.ped);
}

// A minute with nothing else going on: nobody walks into a stop, a call or a chase.
bool quiet()
{
  return !pursuit::active() && contacts::stoppedCount() == 0 && contacts::custodyCount() == 0 && !dispatch::engaged() &&
         !callouts::active() && !callouts::in1099() && !scene::gunfight() && !scene::fistfight();
}

void done(End how, double now)
{
  g.end = how;
  core::log("meeting %s: over after %.0f s: %s", game::ref(g.ped).c_str(), now - g.since, kLogEnd[int(how)]);
}

// Their own way again.
void letGo()
{
  game::blipRemove(g.blip);
  const Ped p = g.ped;
  // You aimed at someone with a phone in their hand: they send it in, and you can see them do it (witness.cpp).
  const bool sends = g.act == Act::Film && g.aimed && g.end == End::Angry && affairs::on() && game::exists(p) && !game::dead(p) && !yours();
  if (!sends)
    phone::use(p, phone::Use::None);
  if (game::exists(p))
  {
    game::unclaim(p);
    contacts::dropSuspect(p);
    if (sends)
    {
      const int seconds = std::max(5, int(g.stageAt - g.filmFrom));
      g = Meeting{};
      const iarules::Allegation a = affairs::make(iarules::Kind::Gunpoint, game::pos(p), "");
      footage::mark(a.id, p, false);
      return witness::hasVideo(p, a, seconds);
    }
    if (!yours() && !contacts::known(p))
    {
      if (!game::dead(p))
      {
        game::ignoreWorld(p, false);
        game::wander(p);
      }
      game::release(p);
    }
  }
  g = Meeting{};
}

void walkOff(End how, const Lines& lines, double now)
{
  says(lines, now);
  done(how, now);
  game::blipRemove(g.blip);
  if (game::exists(g.ped) && !game::dead(g.ped) && !yours())
  {
    game::clearTasks(g.ped, false);
    game::wander(g.ped);
  }
  stage(Stage::Going, now);
}

void giveUp(bool hadGun, double now)
{
  const Ped p = g.ped;
  phone::drop(p);
  core::log("meeting %s: gives up%s", game::ref(p).c_str(), hadGun ? ", there was a gun" : "");
  const bool dropped = contacts::disarm(p); // (a gun, or whatever else they came with)
  if (hadGun && !dropped)
    persona::conduct(p).weaponFound = true; // (in their jacket)
  game::clearTasks(p, !game::ragdoll(p));
  contacts::stop(p, false, true);
  game::handsUp(p, game::me(), -1); // (contacts sees to it that they stay up)
  contacts::hold(p, 1.0);
  core::notify(!hadGun   ? "They've had enough and put their hands up."
               : g.drawn ? "They've dropped the gun and put their hands up. Cuff them."
                         : "They give up. There's a gun in their jacket: cuff them.");
  radio::react(p, radio::Line::Surrender);
  done(End::Fought, now);
  game::blipRemove(g.blip);
  g.stage = Stage::Going;
  g.stageAt = now;
}

void fight(double now)
{
  const Ped p = g.ped;
  phone::drop(p);
  game::ignoreWorld(p, true);
  if (!g.gun && game::armed(p)) // (bare hands: whatever they carry stays where it is)
    WEAPON::SET_CURRENT_PED_WEAPON(p, kUnarmed, TRUE, 0, FALSE, FALSE, 0);
  contacts::addSuspect(p);
  persona::conduct(p).fought = true;
  if (g.gun)
  {
    persona::conduct(p).extra.push_back("Attempted murder");
    game::setAccuracy(p, 14);
  }
  game::fight(p, game::me());
  blip("blip_style_enemy");
  town::incident(game::pos(p), g.gun ? 4.f : 2.f);
  g.blows = 0;
  g.health = game::health(p);
  g.checkAt = now + 3.0;
  g.downAt = 0;
  stage(Stage::Fighting, now);
}

void swing(double now)
{
  says(kSwings, now);
  core::notify("They're coming at you!");
  fight(now);
}

void turned(Turn t, double now)
{
  switch (t)
  {
  case Turn::On: return;
  case Turn::Settled:
    core::notify("You talked them down.");
    return walkOff(End::Settled, kSettled, now);
  case Turn::Leaves: return walkOff(End::Angry, kLeaves, now);
  case Turn::Swings: return swing(now);
  }
}

// What happened, on a card like the one for a familiar face.
void remind()
{
  const townrules::Resident& w = g.who;
  const std::string when = townrules::ago(g.wall - w.when);
  const std::string where = radio::district(game::vec(w.x, w.y, w.z));
  std::string what;
  switch (w.kind)
  {
  case Memory::Helped: what = "You took their call"; break;
  case Memory::Warned: what = "You let them off with a warning"; break;
  case Memory::Cited: what = "You wrote them a ticket"; break;
  case Memory::Kept: what = "You held them a long while and found nothing"; break;
  case Memory::Gunpoint: what = "You held them at gunpoint and let them go"; break;
  case Memory::Cuffed: what = "You cuffed them and let them go"; break;
  case Memory::Hurt: what = "You hurt them"; break;
  case Memory::KinJailed: what = core::fmt("You locked up %s", w.about.c_str()); break;
  case Memory::KinKilled: what = core::fmt("You killed %s", w.about.c_str()); break;
  }
  std::vector<std::string> lines = {core::fmt("%s in %s, %s.", what.c_str(), where.c_str(), when.c_str())};
  if (g.act == Act::Argue || g.act == Act::Shove)
    lines.push_back("Hear them out, explain, tell them to back off, or walk away.");
  else if (g.act == Act::Film)
    lines.push_back("Let them film, or tell them to back off.");
  ui::toast(townrules::kin(w.kind) ? core::fmt("%s's family", w.about.c_str()) : "They remember you: " + persona::realName(g.ped), lines, 9.0);
}

// ---- Something you can use ----
void dropLead()
{
  game::blipRemove(g_lead.blip);
  g_lead = Lead{};
}

void tip(double now)
{
  if (!ambient::enabled) // (no crimes on patrol: nothing to tell)
    return;
  std::string line;
  const Ped p = g.ped;
  if (ambient::report(&line)) // (a crime on patrol that starts now, close by)
  {
    core::log("meeting %s: tells you about something going on now", game::ref(p).c_str());
    radio::later(4.5, [p, line] {
      if (game::exists(p) && !game::dead(p))
        radio::pedSay(p, line, true);
    });
    return;
  }
  const Vector3 here = game::pos(game::me());
  for (int i = 0; i < 8 && g_lead.until == 0; ++i)
  {
    const float a = core::randFloat(0.f, 6.2831853f), d = core::randFloat(170.f, 320.f);
    Vector3 road;
    float heading = 0.f;
    if (!fleet::roadAt(game::vec(here.x + std::cos(a) * d, here.y + std::sin(a) * d, here.z), &road, &heading) ||
        game::dist2d(road, here) < 130.f || game::dist2d(road, here) > 420.f || fleet::onHighway(road))
      continue;
    const float dx = road.x - here.x, dy = road.y - here.y;
    const char* way = std::fabs(dy) > std::fabs(dx) ? (dy > 0 ? "north" : "south") : (dx > 0 ? "east" : "west");
    g_lead.at = road;
    g_lead.until = now + 900.0;
    g_lead.blip = game::blipAdd(road, "blip_style_objective_minor", nullptr);
    line = core::fmt("Listen, there's been trouble a couple of blocks %s of here. Same people every day. Maybe have a look.", way);
    town::incident(road, 2.f);
    core::log("meeting %s: a place to look at, %.0f m off", game::ref(p).c_str(), game::dist2d(road, here));
    radio::later(4.5, [p, line] {
      if (game::exists(p) && !game::dead(p))
        radio::pedSay(p, line, true);
      core::notify("The place they mean is on your map.");
    });
  }
}

void leadTick(double now)
{
  if (g_lead.until == 0)
    return;
  const float d = game::dist2d(game::pos(game::me()), g_lead.at);
  if (d < 60.f)
  {
    core::log("meeting: you're at the place you were told about");
    core::notify("This is the place they meant. Keep your eyes open.");
    ambient::hurry(4.0);
    dropLead();
  }
  else if (now > g_lead.until)
    dropLead();
}

// ---- Stage by stage ----
void announce(double now)
{
  g.seen = true;
  if (!hostile())
  {
    blip("blip_style_friendly");
    core::notify(g.who.kind == Memory::Helped ? "Someone you helped is coming over." : "Someone you let off with a warning is coming over.");
    return;
  }
  if (g.act == Act::Grumble)
    return;
  blip("blip_style_enemy");
  core::notify(g.act == Act::Ambush ? "Someone is coming straight at you. Watch their hands."
               : g.act == Act::Film ? "Someone is coming over, and they say they're filming."
                                    : "Someone is coming over, and they look angry.");
  if (g.act != Act::Film)
    radio::pedSay(g.ped, pickHail(), true);
  else
    phone::use(g.ped, phone::Use::Film), g.filmFrom = now;
  g.sayAt = now + 3.0;
}

void greet(double now)
{
  const Ped p = g.ped;
  game::unclaim(p); // yours to talk to
  game::clearTasks(p, false);
  game::turnToFace(p, game::me());
  if (!townrules::kin(g.who.kind))
    persona::identify(p); // they tell you who they are
  remind();
  says(opening(g.who.kind), now);
  if (!hostile())
  {
    game::speak(p, game::speech::kGreetFriendly, game::me());
    if (g.act == Act::Tip)
      tip(now);
    return stage(Stage::Greeted, now);
  }
  contacts::addSuspect(p); // (nobody else's: no passer-by a call or another scene may use)
  game::ignoreWorld(p, true);
  g.talk = meetrules::begin({g.who.kind, g.temper, g.who.deserved, g.who.times}, g.act, g.talk.violent);
  g.health = game::health(p);
  if (g.act == Act::Film)
  {
    phone::use(p, phone::Use::Film);
    g.filmFrom = g.filmFrom > 0 ? g.filmFrom : now;
  }
  stage(g.act == Act::Film ? Stage::Filming : Stage::Talking, now);
}

void coming(double now, float d)
{
  const Ped p = g.ped, me = game::me();
  const bool driving = game::inVehicle(me);
  if (!quiet() || d > 160.f || now - g.since > 200.0 || (driving && game::speed(game::myVehicle()) > 12.f && d > 60.f))
    return done(End::Missed, now);
  const bool still = !driving || game::speed(game::myVehicle()) < 6.f;
  if (!g.seen && d < 32.f && game::clearLos(me, p))
    announce(now);
  if (g.act == Act::Grumble)
  {
    // In passing: they don't stop for you.
    if (d < 9.f && still && game::clearLos(me, p))
    {
      persona::identify(p);
      says(opening(g.who.kind), now);
      game::speak(p, game::speech::kInsult, me);
      done(End::Angry, now);
      game::wander(p);
      return stage(Stage::Going, now);
    }
  }
  if (g.act == Act::Ambush && d < 17.f && g.seen && game::clearLos(p, me))
  {
    game::unclaim(p);
    contacts::addSuspect(p);
    game::ignoreWorld(p, true);
    game::clearTasks(p, false);
    game::standStill(p, -1);
    game::turnToFace(p, me);
    persona::conduct(p).extra.push_back("Making violent threats");
    remind();
    says(opening(g.who.kind), now);
    g.talk = meetrules::begin({g.who.kind, g.temper, g.who.deserved, g.who.times}, g.act, true);
    g.gun = true;
    g.until = now + meetrules::warning(g.temper);
    g.sayAt = now + 2.8;
    g.checkAt = now + 0.8;
    core::notify("They have a hand in their jacket! Gun up, talk to them, or get to cover.");
    return stage(Stage::Warning, now);
  }
  const float reach = g.act == Act::Film ? 6.5f : g.act == Act::Ambush ? 14.f : hostile() ? 2.6f : 3.2f;
  if (g.act != Act::Ambush && d < reach && still)
    return greet(now);
  if (now >= g.next)
  {
    g.next = now + 1.5;
    if (g.blip)
      game::blipMove(g.blip, game::pos(p));
    if (still || d > 25.f)
      game::moveTo(p, driving ? game::offset(game::myVehicle(), -1.7f, 0.3f, 0.f) : game::offset(me, 0.6f, 1.3f, 0.f),
                   g.act == Act::Grumble ? 1.f : 2.f);
  }
}

// Beside you, and an eye on you.
void stayBy(float from, float to, double now, float d)
{
  if (now < g.next)
    return;
  g.next = now + 1.2;
  const Ped me = game::me();
  if (g.blip)
    game::blipMove(g.blip, game::pos(g.ped));
  if (d > to)
  {
    const Vector3 a = game::pos(me), b = game::pos(g.ped);
    const float len = std::max(0.1f, game::dist2d(a, b));
    game::moveTo(g.ped, game::vec(a.x + (b.x - a.x) / len * from, a.y + (b.y - a.y) / len * from, a.z), d > to + 5.f ? 2.f : 1.f);
    g.faceAt = 0;
  }
  else if (now >= g.faceAt)
  {
    g.faceAt = now + 3.0;
    game::turnToFace(g.ped, me);
  }
}

bool aimedAtThem()
{
  return game::aimedAt() == g.ped && game::armed(game::me()) && game::distTo(g.ped) < 40.f;
}

// You hit them, or put them on the ground: no more talk.
bool struck()
{
  return game::health(g.ped) < g.health - 1 || game::ragdoll(g.ped);
}

void talking(double now, float dt, float d)
{
  if (aimedAtThem())
  {
    if (!g.talk.aimed)
      core::log("meeting %s: you aim at them", game::ref(g.ped).c_str());
    g.aimed = true;
    if (const Turn t = meetrules::aimedAt(g.talk); t != Turn::On)
      return turned(t, now);
  }
  if (struck())
    return g.talk.violent ? swing(now) : walkOff(End::Angry, kLeaves, now);
  if (radio::asking()) // (you're saying something to them)
    return;
  if (const Turn t = meetrules::wait(g.talk, dt, d, officersNear()); t != Turn::On)
    return turned(t, now);
  if (!g.shoved && g.talk.violent && g.talk.heat > 78.f)
  {
    // The last warning: right up to you, and it's clear what comes next.
    g.shoved = true;
    persona::conduct(g.ped).extra.push_back("Disorderly conduct");
    says(going(g.who.kind, true), now);
    core::notify("They're about to swing at you. Talk them down, step away, or get ready.");
    core::log("meeting %s: close to swinging", game::ref(g.ped).c_str());
  }
  else if (now >= g.sayAt && d < 14.f)
    says(going(g.who.kind, g.talk.heat > 72.f), now);
  if (d < 14.f)
    stayBy(g.shoved ? 1.0f : 1.7f, g.shoved ? 1.6f : 2.6f, now, d);
}

void filming(double now, float d)
{
  if (aimedAtThem() && !g.aimed)
  {
    g.aimed = true;
    g.who.kind = Memory::Gunpoint; // (that's what they'll remember)
    radio::pedSay(g.ped, "You're pointing a gun at me? It's all on camera! All of it!", true);
    core::notify("They have you pointing a weapon at them on video.");
    g.sayAt = now + 6.0;
    if (g.temper < 55)
      return walkOff(End::Angry, kLeaves, now);
  }
  if (struck())
    return g.talk.violent ? swing(now) : walkOff(End::Angry, kLeaves, now);
  if (d > 35.f || now - g.stageAt > 55.0 || (!quiet() && d > 12.f))
    return walkOff(End::Angry, kLeaves, now);
  if (radio::asking())
    return;
  if (now >= g.sayAt)
    says(kFilming, now), g.sayAt += 4.0;
  stayBy(4.5f, 6.5f, now, d);
}

void warning(double now, float d)
{
  const Ped p = g.ped, me = game::me();
  if (game::ragdoll(p) && now - g.stageAt > 0.5) // (tased, or brought down)
    return giveUp(true, now);
  if (!g.drawn && now >= g.sayAt)
    says(kGunTalk, now), g.sayAt = now + 60.0;
  if (now >= g.checkAt && aimedAtThem())
  {
    g.checkAt = now + 1.5;
    if (core::randFloat(0.f, 1.f) < meetrules::gaveUpFor(g.temper, g.drawn))
      return giveUp(true, now);
  }
  if (!g.drawn && d > 48.f)
    return walkOff(End::Angry, kLeaves, now); // you got away from them
  if (radio::asking() && !g.drawn)
  {
    g.until = std::max(g.until, now + 1.5); // (they hear you out)
    return;
  }
  if (now < g.until)
  {
    if (now >= g.faceAt)
      g.faceAt = now + 1.5, game::turnToFace(p, me);
    return;
  }
  if (!g.drawn)
  {
    g.drawn = true;
    g.until = now + 0.9;
    game::armBasic(p);
    says({townrules::kin(g.who.kind) ? "This is for {name}!" : "This is for what you did to me!"}, now);
    core::notify("Gun!");
    core::log("meeting %s: the gun is out, %.0f m from you", game::ref(p).c_str(), d);
    return;
  }
  fight(now);
}

void fighting(double now, float d)
{
  const Ped p = g.ped, me = game::me();
  if (g.blip)
    game::blipMove(g.blip, game::pos(p));
  if (const int h = game::health(p); h != g.health)
  {
    g.blows += h < g.health ? 1 : 0;
    g.health = h;
  }
  // On the ground for more than a stumble: that's it. The nearest officer cuffs them, else you do.
  const bool down = game::knockedOut(p) || game::ragdoll(p);
  if (!down)
    g.downAt = 0;
  else if (g.downAt == 0)
    g.downAt = now;
  else if (now - g.downAt > (g.gun ? 0.5 : 1.6))
  {
    Ped nearest;
    float nd = 25.f;
    for (const Ped& o : backup::officers())
      if (!game::inVehicle(o) && game::dist(game::pos(o), game::pos(p)) < nd)
        nd = game::dist(game::pos(o), game::pos(p)), nearest = o;
    giveUp(g.gun, now);
    if (nearest.valid())
      backup::takeIntoCustody(nearest, p);
    return;
  }
  if (now >= g.checkAt)
  {
    g.checkAt = now + 3.0;
    const float r = core::randFloat(0.f, 1.f);
    if (g.gun && aimedAtThem() && d < 25.f && r < meetrules::gaveUpFor(g.temper, true))
      return giveUp(true, now);
    if (!g.gun && meetrules::hadEnough(g.temper, g.blows, r))
    {
      if (core::chance(0.6f))
        return giveUp(false, now);
      core::log("meeting %s: runs for it", game::ref(p).c_str());
      done(End::Fought, now);
      game::blipRemove(g.blip);
      pursuit::start(p, "Assault on a police officer");
      g.stage = Stage::Going;
      g.stageAt = now;
      return;
    }
    const bool at = game::has(kInCombatWith) && (vh::invoke<uint64_t>(kInCombatWith, p, me) & 0xFF) != 0;
    if (!at && !down)
      game::fight(p, me);
  }
  if (d > 120.f || now - g.stageAt > 180.0)
  {
    done(End::Fought, now);
    game::clearTasks(p, false);
    g.stage = Stage::Going;
    g.stageAt = now - 60.0;
  }
}

// What you say, and what it does. (Your line first: they answer once you've said it.)
void answer(Say what)
{
  if (radio::asking() || !game::exists(g.ped))
    return;
  static const char* const kListen[] = {"Okay. Tell me. I'm listening.", "Go on. I want to hear it.", "I hear you. What else?"};
  static const char* const kBack[] = {"That's close enough. Back up.", "Step back. Now.", "I'm telling you to back off."};
  const char* explain = "";
  switch (g.who.kind)
  {
  case Memory::Cited: explain = "I wrote that ticket so nobody gets hurt out there. It wasn't personal."; break;
  case Memory::Kept: explain = "I had to be sure before I let you go. I should have told you why it took so long."; break;
  case Memory::Gunpoint: explain = "I didn't know what I was walking into. I'm sorry it had to be like that."; break;
  case Memory::Cuffed: explain = "The cuffs were on until I knew what was going on. When I knew, they came off."; break;
  case Memory::Hurt: explain = "It got out of hand that day. I never wanted you to get hurt."; break;
  case Memory::KinJailed: explain = "There was a reason for that arrest. A judge gets to hear both sides."; break;
  case Memory::KinKilled: explain = "I'm sorry for your loss. I mean that. I think about that day too."; break;
  default: explain = "I was doing my job. I'm sorry it landed on you."; break;
  }
  const char* words = what == Say::Listen ? kListen[std::min(2, g.talk.listened)] : what == Say::Back ? kBack[std::min(2, g.talk.ordered)] : explain;
  const Ped p = g.ped;
  radio::youSay(words, [p, what] {
    const double now = core::now();
    if (!(g.ped == p) || g.end != End::None || yours() || !game::exists(p) || game::dead(p))
      return;
    if (g.stage == Stage::Filming && what == Say::Listen)
    {
      core::notify("You let them film. There's nothing to see, and they know it.");
      return walkOff(End::Settled, kSettled, now);
    }
    if (g.stage != Stage::Talking && g.stage != Stage::Filming && g.stage != Stage::Warning)
      return;
    const float before = g.talk.heat;
    const Turn t = meetrules::say(g.talk, what, officersNear(), core::randFloat(0.f, 1.f));
    core::log("meeting %s: you %s: heat %.0f, was %.0f", game::ref(p).c_str(),
              what == Say::Listen ? "hear them out" : what == Say::Back ? "tell them to back off" : "explain", g.talk.heat, before);
    if (g.stage == Stage::Warning)
    {
      // With the gun still in their jacket: two good answers and it stays there. An order only makes it worse.
      if (g.drawn)
        return;
      if (g.talk.heat < 50.f)
      {
        says({"I can't. I can't do this. I'm sorry.", "I just wanted you to know what you did to us."}, now);
        return giveUp(true, now);
      }
      if (what == Say::Back)
        g.until = std::min(g.until, now + 1.2);
      else if (++g.extended <= 3)
        g.until = std::max(g.until, now + 4.0);
      return;
    }
    if (g.stage == Stage::Filming && t == Turn::On && what == Say::Back)
    {
      stage(Stage::Talking, now); // now it's an argument
      phone::use(p, phone::Use::None);
      g.sayAt = now + 0.5;
      return;
    }
    if (t != Turn::On)
      return turned(t, now);
    g.sayAt = std::min(g.sayAt, now + 1.2); // they answer you
  });
}
} // namespace

void begin(const Ped& p, const townrules::Resident& who, meetrules::Act act, bool violent, long long wallNow)
{
  if (g.stage != Stage::None)
    letGo();
  g = Meeting{};
  g.ped = p;
  g.who = who;
  g.act = act;
  g.wall = wallNow;
  g.temper = townrules::temper(who);
  g.talk.violent = violent;
  g.since = core::now();
  g.health = game::health(p);
  core::log("meeting %s: %s %s of %s comes over, %.0f m off: %s; sore %d, temper %d%s, %d time(s) before", game::ref(p).c_str(),
            townrules::kin(who.kind) ? "somebody" : who.first.c_str(), kLogKind[int(who.kind)], townrules::kin(who.kind) ? who.about.c_str() : "their own",
            game::distTo(p), kLogAct[int(act)], meetrules::grudge({who.kind, g.temper, who.deserved, who.times}), g.temper,
            who.deserved ? ", you had your reasons" : "", who.times);
  stage(Stage::Coming, g.since);
}

bool on()
{
  return g.stage != Stage::None;
}

Ped with()
{
  return g.ped;
}

End tick(double now)
{
  static double s_last = 0;
  if (now < g_nextTick)
    return End::None;
  g_nextTick = now + 0.15;
  const float dt = float(std::min(0.5, now - s_last));
  s_last = now;
  leadTick(now);
  if (g.stage == Stage::None)
    return End::None;
  const Ped p = g.ped;
  if (g.end == End::None && (!game::exists(p) || game::dead(p)))
    done(game::exists(p) && g.stage == Stage::Fighting ? End::Fought : End::Missed, now), g.stage = Stage::Going, g.stageAt = now - 60.0;
  if (g.end == End::None && yours())
  {
    core::log("meeting %s: yours to deal with now", game::ref(p).c_str());
    // (Someone who came to thank you didn't fight you.)
    done(hostile() ? End::Fought : g.stage == Stage::Greeted ? End::Friendly : End::Missed, now);
    g.stage = Stage::Going, g.stageAt = now - 60.0;
  }
  if (g.end == End::None)
  {
    const float d = game::distTo(p);
    switch (g.stage)
    {
    case Stage::Coming: coming(now, d); break;
    case Stage::Greeted:
      if (now >= g.faceAt)
        g.faceAt = now + 3.0, game::turnToFace(p, game::me());
      if (now - g.stageAt > (g.act == meetrules::Act::Tip ? 14.0 : 9.0) || d > 12.f)
      {
        done(End::Friendly, now);
        game::speak(p, game::speech::kBye, game::me());
      }
      break;
    case Stage::Talking: talking(now, dt, d); break;
    case Stage::Filming: filming(now, d); break;
    case Stage::Warning: warning(now, d); break;
    case Stage::Fighting: fighting(now, d); break;
    case Stage::Going:
    case Stage::None: break;
    }
  }
  if (g.end == End::None || g.stage == Stage::None)
    return End::None;
  // It's over: a moment to say their last words, then they're anybody again.
  if (g.stage == Stage::Going && now - g.stageAt < 4.0 && game::exists(p) && !game::dead(p) && !yours())
    return End::None;
  const End how = g.end;
  letGo();
  return how;
}

std::vector<contacts::ContextAction> actions(const Ped& p)
{
  std::vector<contacts::ContextAction> out;
  if (!(p == g.ped) || g.end != End::None || yours() || g.drawn)
    return out;
  if (g.stage == Stage::Talking || g.stage == Stage::Warning)
  {
    // (What you've said, you've said.)
    if (g.talk.listened < 3)
      out.push_back({"Hear them out", [] { answer(Say::Listen); }});
    if (g.talk.explained == 0)
      out.push_back({"Explain yourself", [] { answer(Say::Explain); }});
    out.push_back({"Tell them to back off", [] { answer(Say::Back); }});
  }
  else if (g.stage == Stage::Filming)
  {
    out.push_back({"Let them film", [] { answer(Say::Listen); }});
    out.push_back({"Tell them to back off", [] { answer(Say::Back); }});
  }
  return out;
}

bool threat(const Ped& p)
{
  return p == g.ped && g.end == End::None && g.stage == Stage::Warning;
}

bool demandSurrender(const Ped& p, bool* gaveUp)
{
  *gaveUp = false;
  if (!(p == g.ped) || !g.gun || g.end != End::None || yours() || (g.stage != Stage::Warning && g.stage != Stage::Fighting))
    return false;
  const double now = core::now();
  static double s_last = -100;
  if (now - s_last < 1.5) // (shouting it over and over doesn't help)
    return true;
  s_last = now;
  *gaveUp = core::randFloat(0.f, 1.f) < meetrules::gaveUpFor(g.temper, g.drawn);
  core::log("meeting %s: ordered to give up: %s", game::ref(p).c_str(), *gaveUp ? "does" : "doesn't");
  if (*gaveUp)
    giveUp(true, now);
  return true;
}

std::vector<callouts::Person> people()
{
  std::vector<callouts::Person> out;
  if (!g.seen || g.end != End::None || !game::exists(g.ped) || game::dead(g.ped) || yours() || g.act == meetrules::Act::Grumble)
    return out;
  switch (g.stage)
  {
  case Stage::Coming:
    if (hostile())
      out.push_back({g.ped, g.act == meetrules::Act::Film ? "FILMING" : "ANGRY", "Coming over", ui::kAmber});
    else
      out.push_back({g.ped, "KNOWS YOU", "Coming over", ui::kGreen});
    break;
  case Stage::Greeted: out.push_back({g.ped, "KNOWS YOU", "Has something to say", ui::kGreen}); break;
  case Stage::Talking:
    if (g.shoved)
      out.push_back({g.ped, "HOSTILE", "About to swing", ui::kRed});
    else
      out.push_back({g.ped, "ANGRY", g.talk.heat > 55.f ? "Getting worse" : "Hear them out", ui::kAmber});
    break;
  case Stage::Filming:
  {
    const int s = int(core::now() - g.filmFrom);
    out.push_back({g.ped, "FILMING", core::fmt("On video: %d:%02d", s / 60, s % 60), g.aimed ? ui::kRed : ui::kAmber});
    break;
  }
  case Stage::Warning: out.push_back({g.ped, "THREAT", g.drawn ? "Gun!" : "Hand in their jacket", ui::kRed}); break;
  case Stage::Fighting: out.push_back({g.ped, "HOSTILE", g.gun ? "Shooting" : "Fighting", ui::kRed}); break;
  default: break;
  }
  return out;
}

void clear()
{
  dropLead();
  if (g.stage != Stage::None)
    letGo();
  g = Meeting{};
}
} // namespace meeting
