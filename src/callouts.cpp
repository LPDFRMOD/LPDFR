// Callouts: dispatch sends you calls near you. Every call is a definition in mods\lpdfr\callouts.ini: who is
// involved (one person, an attacker and a victim, a group, a driver, two racers, someone fighting an
// officer), how they behave when you arrive (comply / flee / fight weights), and what they carry (a gun, a
// warrant, drink, a stolen car). Edit the file, or add your own sections, while the game is closed.
#include "police.h"
#include "radio.h"

namespace callouts
{
namespace
{
enum class Kind
{
  Single,  // one person on foot
  Assault, // an attacker and a victim
  Group,   // two or three people fighting each other
  Driver,  // a driver
  Racers,  // two drivers
  Officer  // someone attacking a police officer
};

struct Def
{
  std::string id, title, details, onScene;
  Kind kind = Kind::Single;
  int comply = 50, flee = 30, fight = 20;
  int armed = 0; // percent
  bool warrant = false, drunk = false, stolen = false;
  int weight = 10, code = 2;
  bool enabled = true;
};

const char* const kDefaults = R"(# LPDFR callouts. Each [section] is one call dispatch can send you.
# Edit while the game is closed. Add your own sections to make new calls.
#
#   title     what dispatch calls it
#   details   what the caller reported (shown when you respond)
#   on_scene  shown when you arrive (optional)
#   kind      single   one person on foot
#             assault  an attacker and a victim (the attacker is the suspect)
#             group    two or three people fighting each other (all suspects)
#             driver   a driver in a car
#             racers   two drivers racing each other
#             officer  someone attacking a police officer
#   comply / flee / fight   how likely each reaction is when you arrive (relative weights)
#                           a driver who complies pulls over; one who fights gets out and attacks
#   armed     percent chance the suspect has a gun
#   warrant   1 = the suspect has an outstanding warrant
#   drunk     1 = the suspect is over the legal limit
#   stolen    1 = the car is reported stolen (driver kinds)
#   weight    how often this call comes up compared to the others
#   code      2 = respond normally, 3 = lights and siren
#   enabled   0 turns the call off

[suspicious]
title=Suspicious person
details=A caller reports a person acting suspiciously.
on_scene=Talk to the subject: check their ID and decide what to do.
kind=single
comply=55
flee=25
fight=20
armed=5
weight=12

[assault]
title=Assault in progress
details=Two people are fighting. One of them is attacking the other.
kind=assault
comply=10
flee=45
fight=45
weight=10
code=3

[armed]
title=Armed suspect
details=A caller reports a person with a gun. Approach with caution.
kind=single
comply=10
flee=15
fight=75
armed=100
weight=6
code=3

[stolen]
title=Stolen vehicle
details=A vehicle reported stolen was seen nearby. Stop the driver.
kind=driver
comply=25
flee=75
fight=0
stolen=1
weight=9
code=3

[warrant]
title=Wanted person
details=A person with an outstanding warrant was seen nearby.
on_scene=Confirm their identity and take them into custody.
kind=single
comply=40
flee=45
fight=15
warrant=1
weight=9

[shots]
title=Shots fired
details=Several callers report gunshots. A person with a gun was seen leaving.
kind=single
comply=5
flee=35
fight=60
armed=100
weight=5
code=3

[drunk]
title=Drunk and disorderly
details=An intoxicated person is shouting at passers-by.
on_scene=Check how drunk they are: a breathalyzer test is in the Talk menu.
kind=single
comply=60
flee=15
fight=25
drunk=1
weight=10

[shoplifter]
title=Shoplifter
details=Store security reports a shoplifter who just ran out of a shop.
kind=single
comply=15
flee=80
fight=5
weight=9

[reckless]
title=Reckless driver
details=Callers report a car weaving through traffic at high speed.
kind=driver
comply=55
flee=45
fight=0
weight=9

[dui]
title=Possible DUI
details=A caller is following a car that keeps drifting across lanes.
on_scene=Pull the car over and test the driver.
kind=driver
comply=75
flee=25
fight=0
drunk=1
weight=9

[hitrun]
title=Hit and run
details=A car struck another vehicle and drove off.
kind=driver
comply=30
flee=70
fight=0
weight=7
code=3

[fight]
title=Street fight
details=A group of people are fighting in the street.
kind=group
comply=30
flee=40
fight=30
weight=7
code=3

[domestic]
title=Domestic disturbance
details=Neighbours report a couple screaming at each other. It may be getting physical.
kind=assault
comply=50
flee=20
fight=30
weight=8

[trespass]
title=Trespasser
details=A property owner reports someone on their land who refuses to leave.
kind=single
comply=75
flee=20
fight=5
weight=8

[racing]
title=Street racing
details=Two cars are racing through the streets.
kind=racers
comply=20
flee=80
fight=0
weight=5
code=3

[officer]
title=Officer needs assistance
details=An officer is being attacked. All available units respond.
kind=officer
comply=5
flee=25
fight=70
armed=40
weight=4
code=3
)";

std::vector<Def> g_defs;

enum class Act
{
  Waiting,
  Comply,
  Flee,
  Fight
};

struct Suspect
{
  Ped ped;
  int blip = 0;
  Act act = Act::Waiting;
  bool resolved = false;
  const char* outcome = nullptr;
  double farSince = 0, nextAim = 0;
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
  int def = 0;
  std::vector<Suspect> suspects;
  Ped victim;    // assault victim or attacked officer
  double offeredAt = 0, acceptedAt = 0;
};
Call g;
double g_nextOffer = 0;
bool g_wasOnDuty = false;

const Def& def()
{
  return g_defs[size_t(g.def)];
}

bool drivers(Kind k)
{
  return k == Kind::Driver || k == Kind::Racers;
}

Kind kindOf(const std::string& s)
{
  if (s == "assault")
    return Kind::Assault;
  if (s == "group")
    return Kind::Group;
  if (s == "driver")
    return Kind::Driver;
  if (s == "racers")
    return Kind::Racers;
  if (s == "officer")
    return Kind::Officer;
  return Kind::Single;
}

std::vector<Def> parse(const std::string& text)
{
  std::vector<Def> out;
  Def* cur = nullptr;
  size_t at = 0;
  while (at <= text.size())
  {
    size_t end = text.find('\n', at);
    if (end == std::string::npos)
      end = text.size();
    std::string line = text.substr(at, end - at);
    at = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    const size_t first = line.find_first_not_of(" \t");
    if (first == std::string::npos)
      continue;
    line = line.substr(first);
    if (line[0] == '#' || line[0] == ';')
      continue;
    if (line[0] == '[')
    {
      const size_t close = line.find(']');
      out.push_back(Def{});
      cur = &out.back();
      cur->id = line.substr(1, close == std::string::npos ? std::string::npos : close - 1);
      cur->title = cur->id;
      continue;
    }
    const size_t eq = line.find('=');
    if (!cur || eq == std::string::npos)
      continue;
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    while (!k.empty() && (k.back() == ' ' || k.back() == '\t'))
      k.pop_back();
    const size_t vs = v.find_first_not_of(" \t");
    v = vs == std::string::npos ? std::string() : v.substr(vs);
    for (char& c : k)
      c = char(tolower(static_cast<unsigned char>(c)));
    const int n = atoi(v.c_str());
    if (k == "title")
      cur->title = v;
    else if (k == "details")
      cur->details = v;
    else if (k == "on_scene")
      cur->onScene = v;
    else if (k == "kind")
    {
      std::string lv = v;
      for (char& c : lv)
        c = char(tolower(static_cast<unsigned char>(c)));
      cur->kind = kindOf(lv);
    }
    else if (k == "comply")
      cur->comply = std::max(0, n);
    else if (k == "flee")
      cur->flee = std::max(0, n);
    else if (k == "fight")
      cur->fight = std::max(0, n);
    else if (k == "armed")
      cur->armed = std::max(0, std::min(100, n));
    else if (k == "warrant")
      cur->warrant = n != 0;
    else if (k == "drunk")
      cur->drunk = n != 0;
    else if (k == "stolen")
      cur->stolen = n != 0;
    else if (k == "weight")
      cur->weight = std::max(0, n);
    else if (k == "code")
      cur->code = n == 3 ? 3 : 2;
    else if (k == "enabled")
      cur->enabled = n != 0;
  }
  out.erase(std::remove_if(out.begin(), out.end(),
                           [](const Def& d) {
                             return !d.enabled || d.weight <= 0 || d.comply + d.flee + d.fight <= 0;
                           }),
            out.end());
  return out;
}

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
         !contacts::known(p) && !pursuit::involves(p) && !pursuit::lost(p) && !game::claimed(p);
}

Vector3 focus()
{
  for (const Suspect& s : g.suspects)
    if (!s.resolved && game::exists(s.ped))
      return game::pos(s.ped);
  return game::pos(game::me());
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
    if (game::exists(s.ped) && !contacts::inCustody(s.ped) && !contacts::isStopped(s.ped) &&
        !pursuit::involves(s.ped))
    {
      contacts::dropSuspect(s.ped);
      game::ignoreWorld(s.ped, false);
      game::release(s.ped);
    }
  }
  if (game::exists(g.victim))
  {
    game::unclaim(g.victim);
    game::ignoreWorld(g.victim, false);
    game::release(g.victim);
  }
  g = Call{};
}

std::vector<Ped> footPool(float minD, float maxD)
{
  std::vector<Ped> pool;
  for (const Ped& p : game::nearbyPeds(maxD, 64))
    if (candidate(p) && !game::inVehicle(p) && game::distTo(p) >= minD)
      pool.push_back(p);
  std::reverse(pool.begin(), pool.end()); // farthest first
  return pool;
}

std::vector<Ped> driverPool(float minD, float maxD)
{
  std::vector<Ped> pool;
  for (const Vehicle& v : game::nearbyVehicles(maxD, 48))
  {
    const Ped d = game::driverOf(v);
    if (candidate(d) && game::distTo(v) >= minD)
      pool.push_back(d);
  }
  return pool;
}

bool build(int index)
{
  const Def& d = g_defs[size_t(index)];
  Call c;
  c.def = index;
  switch (d.kind)
  {
  case Kind::Single:
  {
    std::vector<Ped> pool = footPool(40.f, 180.f);
    if (pool.empty())
      return false;
    if (d.warrant)
    {
      // Someone with a real warrant if there is one; otherwise someone gets one.
      for (const Ped& p : pool)
        if (!persona::of(p).warrant.empty())
        {
          c.suspects.push_back({p});
          break;
        }
    }
    if (c.suspects.empty())
      c.suspects.push_back({pool[size_t(core::randInt(0, int(std::min<size_t>(pool.size(), 6)) - 1))]});
    break;
  }
  case Kind::Assault:
  case Kind::Group:
  {
    const std::vector<Ped> pool = footPool(40.f, 180.f);
    for (size_t i = 0; i < pool.size() && c.suspects.empty(); ++i)
    {
      std::vector<Ped> nearby;
      for (size_t j = 0; j < pool.size(); ++j)
        if (i != j && game::dist(game::pos(pool[i]), game::pos(pool[j])) < 15.f)
          nearby.push_back(pool[j]);
      if (nearby.empty())
        continue;
      c.suspects.push_back({pool[i]});
      if (d.kind == Kind::Assault)
        c.victim = nearby[0];
      else
        for (size_t k = 0; k < nearby.size() && k < 2; ++k)
          c.suspects.push_back({nearby[k]});
    }
    break;
  }
  case Kind::Driver:
  {
    const std::vector<Ped> pool = driverPool(50.f, 220.f);
    if (!pool.empty())
      c.suspects.push_back({pool[size_t(core::randInt(0, int(std::min<size_t>(pool.size(), 4)) - 1))]});
    break;
  }
  case Kind::Racers:
  {
    const std::vector<Ped> pool = driverPool(50.f, 250.f);
    for (size_t i = 0; i < pool.size() && c.suspects.empty(); ++i)
      for (size_t j = i + 1; j < pool.size(); ++j)
        if (game::dist(game::pos(pool[i]), game::pos(pool[j])) < 60.f)
        {
          c.suspects.push_back({pool[i]});
          c.suspects.push_back({pool[j]});
          break;
        }
    break;
  }
  case Kind::Officer:
  {
    std::vector<Ped> cops;
    for (const Ped& p : game::nearbyPeds(220.f, 64))
      if (game::isCop(p) && !game::dead(p) && !game::isPlayer(p) && !game::inVehicle(p) && game::distTo(p) > 40.f &&
          !game::claimed(p))
        cops.push_back(p);
    const std::vector<Ped> pool = footPool(30.f, 240.f);
    for (const Ped& cop : cops)
    {
      for (const Ped& p : pool)
        if (game::dist(game::pos(p), game::pos(cop)) < 30.f)
        {
          c.suspects.push_back({p});
          c.victim = cop;
          break;
        }
      if (!c.suspects.empty())
        break;
    }
    break;
  }
  }
  if (c.suspects.empty())
    return false;

  for (const Suspect& s : c.suspects)
  {
    game::keep(s.ped);
    persona::Override o;
    if (d.warrant && persona::of(s.ped).warrant.empty())
      o.warrant = persona::randomWarrant();
    if (d.drunk)
      o.bac = core::randFloat(0.09f, 0.22f);
    if (d.kind == Kind::Group || d.kind == Kind::Assault || d.kind == Kind::Officer)
      o.attitude = 2;
    persona::setOverride(s.ped, o);
    if (d.stolen && game::inVehicle(s.ped))
      persona::setVehicleOverride(game::vehicleOf(s.ped), {true, false});
  }
  if (game::exists(c.victim))
  {
    game::keep(c.victim);
    if (d.kind == Kind::Officer)
      game::claim(c.victim);
  }
  c.state = State::Pending;
  c.offeredAt = core::now();
  g = c;
  return true;
}

bool offer()
{
  if (g_defs.empty())
    return false;
  // Weighted shuffle: heavier calls come up more often, but every call gets a try.
  std::vector<std::pair<float, int>> order;
  for (int i = 0; i < int(g_defs.size()); ++i)
    order.push_back({core::randFloat(0.f, 1.f) * float(g_defs[size_t(i)].weight), i});
  std::sort(order.begin(), order.end(), [](const std::pair<float, int>& a, const std::pair<float, int>& b) {
    return a.first > b.first;
  });
  for (const auto& o : order)
    if (build(o.second))
    {
      const Vector3 at = focus();
      const std::string where = radio::district(at);
      core::notify("Dispatch: %s in %s, %.0f m %s of you%s. %s to respond.", def().title.c_str(), where.c_str(),
                   focusDistance(), compass(game::pos(game::me()), at), def().code == 3 ? ", Code 3" : "",
                   input::prompt(input::Action::Radio).c_str());
      radio::sfx(radio::Sfx::Alert);
      const Ped s0 = g.suspects[0].ped;
      std::string spoken = core::fmt("%s, %s, report of a %s in %s.", radio::callsignSpoken().c_str(),
                                     def().code == 3 ? "code three" : "code two", def().title.c_str(), where.c_str());
      if (drivers(def().kind))
        spoken += " Driver is " + radio::describe(s0, persona::of(s0).age) + ".";
      else if (def().kind != Kind::Group)
        spoken += " Suspect described as " + radio::describe(s0, persona::of(s0).age) + ".";
      if (def().armed >= 50)
        spoken += " Suspect may be armed.";
      radio::say(spoken);
      core::log("callout offered: %s (%s), suspect %s", def().title.c_str(), def().id.c_str(),
                game::ref(g.suspects[0].ped).c_str());
      return true;
    }
  return false;
}

Act roll(const Def& d)
{
  const int total = d.comply + d.flee + d.fight;
  const int r = core::randInt(0, std::max(1, total) - 1);
  if (r < d.comply)
    return Act::Comply;
  if (r < d.comply + d.flee)
    return Act::Flee;
  return Act::Fight;
}

void act(Suspect& s, Act a)
{
  s.act = a;
  const Ped self = game::me();
  switch (a)
  {
  case Act::Comply:
    game::clearTasks(s.ped, false);
    contacts::stop(s.ped, false);
    break;
  case Act::Flee:
    pursuit::start(s.ped, def().title.c_str());
    break;
  case Act::Fight:
    game::ignoreWorld(s.ped, true);
    if (game::inVehicle(s.ped))
      game::leaveVehicle(s.ped);
    game::fight(s.ped, self);
    persona::conduct(s.ped).fought = true;
    core::notify("The suspect is attacking!");
    radio::react(s.ped, radio::Line::Fighting);
    break;
  case Act::Waiting:
    break;
  }
}

void surrender(Suspect& s)
{
  game::clearTasks(s.ped, !game::inVehicle(s.ped));
  contacts::stop(s.ped, false);
  game::handsUp(s.ped, game::me(), 20000);
  contacts::hold(s.ped, 20.0);
  s.act = Act::Comply;
  core::notify("The suspect gives up.");
  radio::react(s.ped, radio::Line::Surrender);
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

void load()
{
  // A reload can drop or reorder calls: end the current one first (its index would be stale).
  if (g.state != State::None)
  {
    core::notify("Dispatch: the current call was closed to reload the callouts.");
    releaseAll();
    scheduleNext(core::now());
  }
  const std::wstring path = core::dataDir() + L"callouts.ini";
  std::string text;
  if (FILE* fp = _wfopen(path.c_str(), L"rb"))
  {
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
      text.append(buf, n);
    fclose(fp);
  }
  else if (FILE* out = _wfopen(path.c_str(), L"wb"))
  {
    fwrite(kDefaults, 1, strlen(kDefaults), out);
    fclose(out);
  }
  g_defs = text.empty() ? std::vector<Def>{} : parse(text);
  if (g_defs.empty())
  {
    g_defs = parse(kDefaults);
    if (!text.empty())
      core::log("callouts.ini has no usable calls: using the built-in ones");
  }
  core::log("%d callouts loaded", int(g_defs.size()));
}

std::string reasonFor(const Ped& p)
{
  if (g.state == State::None)
    return std::string();
  for (const Suspect& s : g.suspects)
    if (s.ped == p)
      return def().id;
  return std::string();
}

int definitionCount()
{
  return int(g_defs.size());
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
    // No new calls while you are busy with a pursuit.
    if (duty::autoCallouts && now >= g_nextOffer && !pursuit::active())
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
    if (gone || now - g.offeredAt > 40.0)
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
    if (pursuit::lost(s.ped))
    {
      resolve(s, "Suspect escaped");
      continue;
    }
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
    if (pursuit::involves(s.ped))
    {
      game::blipRemove(s.blip); // the pursuit has its own blip
      continue;
    }
    const Vector3 at = game::pos(s.ped);
    const float d = game::dist(at, here);
    game::blipMove(s.blip, at);

    if (g.state == State::OnScene && d > 320.f && !contacts::isStopped(s.ped))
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

    if (s.act == Act::Fight && now >= s.nextAim)
    {
      s.nextAim = now + 1.5;
      const bool aimed = game::aimedAt() == s.ped && d < 18.f;
      if (aimed && core::chance(0.12f))
        surrender(s);
    }
  }

  const float sceneRange = drivers(def().kind) ? 60.f : 35.f;
  if (g.state == State::EnRoute && focusDistance() < sceneRange)
  {
    g.state = State::OnScene;
    core::log("callout on scene: %s", def().title.c_str());
    radio::chirp();
    radio::say(core::fmt("Copy %s, on scene at %s.", radio::callsignSpoken().c_str(), radio::district(focus()).c_str()));
    if (!def().onScene.empty())
      core::notify("%s", def().onScene.c_str());
    // The fight stops when you arrive: everyone reacts to you instead.
    for (Suspect& s : g.suspects)
      if (!s.resolved && !pursuit::involves(s.ped))
        act(s, roll(def()));
    if (game::exists(g.victim) && !game::isCop(g.victim))
    {
      game::ignoreWorld(g.victim, false);
      game::clearTasks(g.victim, false);
    }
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
    core::notify("Dispatch: nothing to report close you. Try a busier area.");
}

void accept()
{
  if (g.state != State::Pending)
    return;
  g.state = State::EnRoute;
  g.acceptedAt = core::now();
  const Def& d = def();
  for (size_t i = 0; i < g.suspects.size(); ++i)
  {
    Suspect& s = g.suspects[i];
    s.blip = game::blipAdd(game::pos(s.ped), "blip_style_heat_vehicle", drivers(d.kind) ? "blip_car" : "blip_npc_target");
    contacts::addSuspect(s.ped);
    if (d.armed > 0 && core::randInt(0, 99) < d.armed)
    {
      game::armBasic(s.ped);
      persona::Override o;
      o.armed = 1;
      persona::setOverride(s.ped, o);
    }
  }
  if (d.kind == Kind::Assault && game::exists(g.victim))
  {
    game::ignoreWorld(g.suspects[0].ped, true);
    game::fight(g.suspects[0].ped, g.victim);
    persona::conduct(g.suspects[0].ped).attacked = true;
  }
  else if (d.kind == Kind::Group && g.suspects.size() > 1)
    for (size_t i = 0; i < g.suspects.size(); ++i)
    {
      game::ignoreWorld(g.suspects[i].ped, true);
      game::fight(g.suspects[i].ped, g.suspects[(i + 1) % g.suspects.size()].ped);
      persona::conduct(g.suspects[i].ped).attacked = true;
    }
  else if (d.kind == Kind::Officer && game::exists(g.victim))
  {
    game::ignoreWorld(g.suspects[0].ped, true);
    game::fight(g.suspects[0].ped, g.victim);
    persona::conduct(g.suspects[0].ped).fought = true;
  }
  else if (d.kind == Kind::Racers || (d.kind == Kind::Driver && d.flee > d.comply))
    for (const Suspect& s : g.suspects)
      if (game::inVehicle(s.ped))
      {
        game::ignoreWorld(s.ped, true);
        game::driveWander(s.ped, game::vehicleOf(s.ped), 30.f, game::drive::kRushed);
      }
  core::notify("Responding%s: %s. %s", d.code == 3 ? " Code 3" : "", d.title.c_str(), d.details.c_str());
  radio::chirp();
  radio::say(core::fmt("Copy %s, show you en route%s.", radio::callsignSpoken().c_str(), d.code == 3 ? ", code three" : ""));
  ui::close();
}

void decline()
{
  if (g.state != State::Pending)
    return;
  core::notify("Dispatch: understood, call reassigned.");
  radio::say("Copy, call reassigned.");
  releaseAll();
  scheduleNext(core::now());
}

void finish(const char* how)
{
  if (g.state == State::None)
    return;
  const bool counted = g.state == State::EnRoute || g.state == State::OnScene;
  core::notify("Callout over (%s): %s.", def().title.c_str(), how);
  if (counted)
    radio::say(core::fmt("Copy %s, code four, back in service.", radio::callsignSpoken().c_str()));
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
    if (!s.resolved && s.act == Act::Fight && game::exists(s.ped) && !game::dead(s.ped) &&
        !contacts::inCustody(s.ped))
      out.push_back(s.ped);
  return out;
}

void addRows(ui::Items& items)
{
  if (g.state == State::Pending)
  {
    items.push_back(ui::section("Dispatch"));
    items.push_back(ui::colored(ui::action(core::fmt("Respond: %s", def().title.c_str()), def().details, [] {
                                  accept();
                                }),
                                ui::kAmber));
    items.push_back(ui::action("Decline the call", "Let another unit take it.", [] {
      decline();
    }));
    return;
  }
  if (active())
  {
    items.push_back(ui::section("Current call"));
    items.push_back(ui::info(
        def().title,
        [] {
          return core::fmt("%s  %.0f m", g.state == State::OnScene ? "on scene" : "en route", focusDistance());
        },
        def().details));
    items.push_back(ui::action("Code 4: end the call", "End this callout now.", [] {
      finish("Code 4");
    }));
    return;
  }
  items.push_back(ui::action("Request a callout", "Ask dispatch for a call close you.", [] {
    request();
  }));
}

std::string hudLine(uint32_t* color)
{
  if (g.state == State::Pending)
  {
    *color = ui::kAmber;
    return core::fmt("DISPATCH: %s  %.0f m  (%s to respond)", def().title.c_str(), focusDistance(),
                     input::prompt(input::Action::Radio).c_str());
  }
  if (active())
  {
    *color = g.state == State::OnScene ? ui::kRed : ui::kWhite;
    return core::fmt("%s%s  %s  %.0f m", def().code == 3 ? "CODE 3  " : "", def().title.c_str(),
                     g.state == State::OnScene ? "ON SCENE" : "EN ROUTE", focusDistance());
  }
  return std::string();
}
}
