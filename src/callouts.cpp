#include "police.h"

namespace callouts
{
namespace
{
enum Type
{
  Suspicious,
  Assault,
  Armed,
  Stolen,
  Warrant,
  TypeCount
};
const char* const kTitles[] = {"Suspicious person", "Assault in progress", "Armed suspect", "Stolen vehicle",
                               "Wanted person"};
const char* const kDetails[] = {
    "A caller reports a person acting suspiciously.",
    "Two people are fighting. One of them is attacking the other.",
    "A caller reports a person with a gun. Approach with caution.",
    "A vehicle reported stolen was seen nearby. Stop the driver.",
    "A person with an outstanding warrant was seen nearby.",
};

enum class Act
{
  Waiting,
  Comply,
  Flee,
  Fight,
  Halt
};

struct Suspect
{
  Ped ped;
  int blip = 0;
  Act act = Act::Waiting;
  bool resolved = false;
  const char* outcome = nullptr;
  double actAt = 0, farSince = 0, nextAim = 0;
  bool checkedFlee = false;
};

enum class State
{
  None,
  Pending,
  EnRoute,
  OnScene
};

struct Call
{
  State state = State::None;
  Type type = Suspicious;
  std::vector<Suspect> suspects;
  Ped victim;
  Vehicle vehicle;
  double offeredAt = 0, acceptedAt = 0;
};
Call g;
double g_nextOffer = 0;
bool g_wasOnDuty = false;

const char* compass(Vector3 from, Vector3 to)
{
  static const char* const k[] = {"north", "north-east", "east", "south-east",
                                  "south", "south-west", "west", "north-west"};
  float deg = std::atan2(to.x - from.x, to.y - from.y) * 57.29578f;
  if (deg < 0)
    deg += 360.f;
  return k[int((deg + 22.5f) / 45.f) % 8];
}

bool candidate(const Ped& p)
{
  return game::isPed(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p) &&
         !contacts::known(p);
}

Vector3 focus()
{
  for (const Suspect& s : g.suspects)
    if (!s.resolved && game::exists(s.ped))
      return game::pos(s.ped);
  return game::exists(g.vehicle) ? game::pos(g.vehicle) : game::pos(game::me());
}

float focusDistance()
{
  return game::dist(focus(), game::pos(game::me()));
}

void scheduleNext(double now)
{
  const double base = double(std::max(1, duty::calloutMinutes)) * 60.0;
  g_nextOffer = now + base * double(core::randFloat(0.7f, 1.3f));
}

void releaseAll()
{
  for (Suspect& s : g.suspects)
  {
    game::blipRemove(s.blip);
    if (game::exists(s.ped) && !contacts::inCustody(s.ped))
    {
      contacts::dropSuspect(s.ped);
      game::ignoreWorld(s.ped, false);
      game::release(s.ped);
    }
  }
  if (game::exists(g.victim))
  {
    game::ignoreWorld(g.victim, false);
    game::release(g.victim);
  }
  g = Call{};
}

bool build(Type t)
{
  Call c;
  c.type = t;
  if (t == Stolen)
  {
    for (const Vehicle& v : game::nearbyVehicles(220.f, 48))
    {
      const Ped d = game::driverOf(v);
      if (!candidate(d) || game::distTo(v) < 50.f)
        continue;
      c.vehicle = v;
      c.suspects.push_back({d});
      break;
    }
  }
  else
  {
    std::vector<Ped> pool;
    for (const Ped& p : game::nearbyPeds(180.f, 64))
      if (candidate(p) && !game::inVehicle(p) && game::distTo(p) >= 40.f)
        pool.push_back(p);
    if (pool.empty())
      return false;
    std::reverse(pool.begin(), pool.end());
    if (t == Warrant)
    {
      for (const Ped& p : pool)
        if (!persona::of(p).warrant.empty())
        {
          c.suspects.push_back({p});
          break;
        }
    }
    else if (t == Assault)
    {
      for (size_t i = 0; i < pool.size() && c.suspects.empty(); ++i)
        for (size_t j = 0; j < pool.size(); ++j)
          if (i != j && game::dist(game::pos(pool[i]), game::pos(pool[j])) < 15.f)
          {
            c.suspects.push_back({pool[i]});
            c.victim = pool[j];
            break;
          }
    }
    else
      c.suspects.push_back({pool[size_t(core::randInt(0, int(std::min<size_t>(pool.size(), 6)) - 1))]});
  }
  if (c.suspects.empty())
    return false;
  for (const Suspect& s : c.suspects)
    game::keep(s.ped);
  game::keep(c.victim);
  game::keep(c.vehicle);
  c.state = State::Pending;
  c.offeredAt = core::now();
  g = c;
  return true;
}

bool offer()
{
  int order[TypeCount];
  for (int i = 0; i < TypeCount; ++i)
    order[i] = i;
  for (int i = TypeCount - 1; i > 0; --i)
    std::swap(order[i], order[core::randInt(0, i)]);
  for (int i = 0; i < TypeCount; ++i)
    if (build(Type(order[i])))
    {
      const Vector3 at = focus();
      core::notify("Dispatch: %s, %.0f m %s of you. Open VCPDFR (%s) to respond.", kTitles[g.type],
                   focusDistance(), compass(game::pos(game::me()), at), ui::keyName(ui::menuKey()).c_str());
      core::log("callout offered: %s, suspect %s", kTitles[g.type], game::ref(g.suspects[0].ped).c_str());
      return true;
    }
  return false;
}

void act(Suspect& s, Act a, double now)
{
  s.act = a;
  s.actAt = now;
  s.checkedFlee = false;
  const Ped self = game::me();
  switch (a)
  {
  case Act::Comply:
    contacts::stop(s.ped);
    break;
  case Act::Flee:
    game::ignoreWorld(s.ped, true);
    game::flee(s.ped, self);
    core::notify("The suspect is fleeing!");
    break;
  case Act::Fight:
    game::ignoreWorld(s.ped, true);
    game::fight(s.ped, self);
    core::notify("The suspect is attacking!");
    break;
  case Act::Halt:
    contacts::stop(s.ped);
    break;
  case Act::Waiting:
    break;
  }
}

Act roll(Type t)
{
  const int r = core::randInt(0, 99);
  switch (t)
  {
  case Suspicious:
    return r < 55 ? Act::Comply : r < 80 ? Act::Flee : Act::Fight;
  case Assault:
    return r < 50 ? Act::Fight : Act::Flee;
  case Armed:
    return r < 85 ? Act::Fight : Act::Flee;
  case Stolen:
    return r < 60 ? Act::Flee : Act::Halt;
  case Warrant:
    return r < 45 ? Act::Flee : r < 60 ? Act::Fight : Act::Comply;
  default:
    return Act::Comply;
  }
}

void surrender(Suspect& s)
{
  game::clearTasks(s.ped, !game::inVehicle(s.ped));
  contacts::stop(s.ped);
  game::handsUp(s.ped, game::me(), 20000);
  s.act = Act::Comply;
  core::notify("The suspect gives up.");
}

void resolve(Suspect& s, const char* outcome)
{
  if (s.resolved)
    return;
  s.resolved = true;
  s.outcome = outcome;
  game::blipRemove(s.blip);
  core::log("callout suspect %s: %s", game::ref(s.ped).c_str(), outcome);
}

void complete()
{
  const char* how = "Code 4";
  for (const Suspect& s : g.suspects)
    if (s.outcome)
      how = s.outcome;
  finish(how);
}
}

void tick(double now)
{
  const bool onDuty = duty::on();
  if (onDuty && !g_wasOnDuty)
    g_nextOffer = now + 30.0;
  g_wasOnDuty = onDuty;
  if (!onDuty)
    return;

  if (g.state == State::None)
  {
    if (duty::autoCallouts && now >= g_nextOffer)
    {
      if (!offer())
        g_nextOffer = now + 20.0;
      else
        g_nextOffer = 1e18;
    }
    return;
  }

  if (g.state == State::Pending)
  {
    bool gone = false;
    for (const Suspect& s : g.suspects)
      gone = gone || !game::exists(s.ped) || game::dead(s.ped);
    if (gone || now - g.offeredAt > 35.0)
    {
      core::notify(gone ? "Dispatch: the call was cancelled." : "Dispatch: another unit took the call.");
      releaseAll();
      scheduleNext(now);
    }
    return;
  }

  const Ped self = game::me();
  const Vector3 here = game::pos(self);
  for (Suspect& s : g.suspects)
  {
    if (s.resolved)
      continue;
    if (!game::exists(s.ped))
    {
      resolve(s, "Suspect left the area");
      continue;
    }
    if (game::dead(s.ped))
    {
      resolve(s, "Suspect neutralized");
      continue;
    }
    if (contacts::inCustody(s.ped))
    {
      resolve(s, "Suspect arrested");
      continue;
    }
    const Vector3 at = game::pos(s.ped);
    const float d = game::dist(at, here);
    game::blipMove(s.blip, at);

    if (g.state == State::OnScene && d > 320.f)
    {
      if (s.farSince == 0)
        s.farSince = now;
      else if (now - s.farSince > 15.0)
      {
        resolve(s, "Suspect escaped");
        core::notify("Dispatch: we lost the suspect.");
        continue;
      }
    }
    else
      s.farSince = 0;

    if (s.act == Act::Flee && !s.checkedFlee && now - s.actAt > 2.5)
    {
      s.checkedFlee = true;
      if (!game::fleeing(s.ped) && game::speed(s.ped) < 1.0f)
      {
        core::log("callout: flee task not taken by %s, the suspect fights instead", game::ref(s.ped).c_str());
        act(s, Act::Fight, now);
      }
    }

    if ((s.act == Act::Flee || s.act == Act::Fight) && now >= s.nextAim)
    {
      s.nextAim = now + 1.5;
      const bool aimed = game::aimedAt() == s.ped;
      const bool close = !game::inVehicle(s.ped) && !game::inVehicle(self) && d < 2.2f;
      if ((aimed && d < 18.f && core::chance(s.act == Act::Flee ? 0.35f : 0.12f)) ||
          (close && s.act == Act::Flee && core::chance(0.5f)))
        surrender(s);
    }
  }

  if (g.state == State::EnRoute && focusDistance() < (g.type == Stolen ? 50.f : 35.f))
  {
    g.state = State::OnScene;
    core::log("callout on scene: %s", kTitles[g.type]);
    for (Suspect& s : g.suspects)
      if (!s.resolved)
        act(s, roll(g.type), now);
    if (g.type == Assault && game::exists(g.victim))
    {
      game::ignoreWorld(g.victim, false);
      game::clearTasks(g.victim, false);
    }
    if (g.type == Suspicious || g.type == Warrant)
      for (const Suspect& s : g.suspects)
        if (s.act == Act::Comply)
          core::notify("Talk to the subject: check their ID and decide what to do.");
  }

  bool all = true;
  for (const Suspect& s : g.suspects)
    all = all && s.resolved;
  if (all)
    complete();
}

bool pending()
{
  return g.state == State::Pending;
}

bool active()
{
  return g.state == State::EnRoute || g.state == State::OnScene;
}

void request()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (g.state != State::None)
    return core::notify("You already have a call.");
  if (!offer())
    core::notify("Dispatch: nothing to report near you. Try a busier area.");
}

void accept()
{
  if (g.state != State::Pending)
    return;
  g.state = State::EnRoute;
  g.acceptedAt = core::now();
  for (Suspect& s : g.suspects)
  {
    const bool car = g.type == Stolen;
    s.blip = game::blipAdd(game::pos(s.ped), "blip_style_heat_vehicle", car ? "blip_car" : "blip_npc_target");
    contacts::addSuspect(s.ped);
    if (g.type == Armed)
      game::armBasic(s.ped);
  }
  if (g.type == Assault && game::exists(g.victim))
  {
    Suspect& s = g.suspects[0];
    game::ignoreWorld(s.ped, true);
    game::fight(s.ped, g.victim);
  }
  core::notify("Responding to: %s. %s", kTitles[g.type], kDetails[g.type]);
}

void decline()
{
  if (g.state != State::Pending)
    return;
  core::notify("Dispatch: understood, call reassigned.");
  releaseAll();
  scheduleNext(core::now());
}

void finish(const char* how)
{
  if (g.state == State::None)
    return;
  const bool counted = g.state == State::EnRoute || g.state == State::OnScene;
  core::notify("Callout over (%s): %s.", kTitles[g.type], how);
  if (counted && strcmp(how, "Code 4") != 0)
    duty::countCallout();
  releaseAll();
  scheduleNext(core::now());
}

void released(const Ped& p)
{
  for (Suspect& s : g.suspects)
    if (s.ped == p && !s.resolved && (g.state == State::EnRoute || g.state == State::OnScene))
      resolve(s, "Subject released");
}

void clear()
{
  releaseAll();
}

std::vector<Ped> hostiles()
{
  std::vector<Ped> out;
  if (!active())
    return out;
  for (const Suspect& s : g.suspects)
    if (!s.resolved && (s.act == Act::Fight || s.act == Act::Flee) && game::exists(s.ped) && !game::dead(s.ped) &&
        !contacts::inCustody(s.ped))
      out.push_back(s.ped);
  return out;
}

void addRows(ui::Items& items)
{
  if (g.state == State::Pending)
  {
    items.push_back(ui::section("Dispatch"));
    items.push_back(ui::action(core::fmt("Respond: %s", kTitles[g.type]), kDetails[g.type], [] {
      accept();
    }));
    items.push_back(ui::action("Decline the call", "Let another unit take it.", [] {
      decline();
    }));
    return;
  }
  if (active())
  {
    items.push_back(ui::section("Current call"));
    items.push_back(ui::info(
        kTitles[g.type],
        [] {
          return core::fmt("%.0f m", focusDistance());
        },
        kDetails[g.type]));
    items.push_back(ui::action("Code 4: end the call", "End this callout now.", [] {
      finish("Code 4");
    }));
    return;
  }
  items.push_back(ui::action("Request a callout", "Ask dispatch for a call near you.", [] {
    request();
  }));
}

std::string hudLine(uint32_t* color)
{
  if (g.state == State::Pending)
  {
    *color = ui::kAmber;
    return core::fmt("DISPATCH: %s  %.0f m  (%s to respond)", kTitles[g.type], focusDistance(),
                     ui::keyName(ui::menuKey()).c_str());
  }
  if (active())
  {
    *color = g.state == State::OnScene ? ui::kRed : ui::kWhite;
    return core::fmt("%s  %s  %.0f m", kTitles[g.type], g.state == State::OnScene ? "ON SCENE" : "EN ROUTE",
                     focusDistance());
  }
  return std::string();
}
}
