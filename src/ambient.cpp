// Crimes on patrol: between calls, now and then something happens near you that nobody called in. A car flies
// past or weaves through a red light, a fight breaks out on the sidewalk, someone snatches a bag and runs, a
// driver is pulled out of their car. You see it (a notice and a blip) and decide what to do: the stop, the
// chase and the arrest are the mod's own. Made from people and cars already around you, nothing appears.
//
// lpdfr.ini: patrol_events=0 turns them off; patrol_event_minutes=N roughly how often (default 10). None starts until
// you've been back 10-8 with nothing going on for three minutes (patrol_event_quiet_minutes), so one never lands on top
// of a call, a stop or a chase, or straight after one.
#include "api.h"
#include "booking.h"
#include "hud.h"
#include "police.h"
#include "radio.h"
#include "waitrules.h"

#include <algorithm>
#include <random>

namespace ambient
{
bool enabled = true;
int minutes = 10;

namespace
{
enum class Kind
{
  None,
  Speeder,
  Drunk,
  Fight,
  Snatch,
  Carjack
};

struct Event
{
  Kind kind = Kind::None;
  Ped suspect, victim;
  Vehicle car;
  bool theirs = false; // the suspect is at the wheel of it, or was
  std::vector<Entity> kept; // of these, whom only this keeps in the world
  int blip = 0;
  double startedAt = 0, nextTask = 0, phaseUntil = 0;
  int phase = 0;
};
Event g_ev;
double g_next = 0;
double g_busyAt = 0;    // the last moment anything was going on (a call, a stop, a chase, a prisoner, a 10-6)
double g_quiet = 180.0; // how long it has to be quiet before one starts
std::vector<Ped> g_patients; // a medic had them when it ended: kept until the medics are through with them

bool candidate(const Ped& p)
{
  return game::isPed(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p) &&
         !game::storyPed(p) && !contacts::known(p) && !pursuit::involves(p) && !pursuit::lost(p) && !game::claimed(p);
}

// Somewhere you can see it: in front of the camera if possible.
bool inView(const Entity& e)
{
  float x = 0, y = 0;
  return game::screenPos(game::pos(e), &x, &y) && x > 0.05f && x < 0.95f && y > 0.05f && y < 0.95f;
}

std::vector<Ped> footPeople(float lo, float hi)
{
  std::vector<Ped> out;
  for (const Ped& p : game::nearbyPeds(hi, 64))
    if (candidate(p) && !game::inVehicle(p) && game::distTo(p) >= lo)
      out.push_back(p);
  std::stable_sort(out.begin(), out.end(), [](const Ped& a, const Ped& b) { return inView(a) && !inView(b); });
  return out;
}

std::vector<Ped> drivers(float lo, float hi)
{
  std::vector<Ped> out;
  const Vehicle mine = game::myVehicle();
  for (const Vehicle& v : game::nearbyVehicles(hi, 48))
  {
    const Ped d = game::driverOf(v);
    if (v != mine && candidate(d) && game::distTo(v) >= lo && elights::lightBar(v) != 1)
      out.push_back(d);
  }
  std::stable_sort(out.begin(), out.end(), [](const Ped& a, const Ped& b) { return inView(a) && !inView(b); });
  return out;
}

void say(const char* title, const std::string& line)
{
  radio::chirp();
  ui::toast(title, {line}, 9.0);
  core::log("patrol event: %s", line.c_str());
}

// Booked: in the transport car, or with an officer of the station.
bool booked(const Ped& p)
{
  return !contacts::known(p) && (transport::carrying(p) || booking::has(p));
}

// A stop, an arrest, a chase or the coroner has them now, and lets them go in its own time.
bool taken(const Ped& p)
{
  return contacts::isStopped(p) || contacts::inCustody(p) || pursuit::involves(p) || booked(p) ||
         (coroner::enabled() && backup::pronounced(p));
}

// A medic is with them, or on the way to them.
bool withMedic(const Ped& p)
{
  return backup::medicWaiting(p) || backup::medicsWith(p) || backup::medicHas(p);
}

// The medics let go of whom they've treated, but not of somebody whose medic never came, nor of a body nobody collects.
void patientsTick(double now)
{
  static double s_next = 0;
  if (g_patients.empty() || now < s_next)
    return;
  s_next = now + 1.0;
  for (size_t i = 0; i < g_patients.size();)
  {
    const Ped p = g_patients[i];
    if (game::exists(p) && withMedic(p))
    {
      ++i;
      continue;
    }
    if (game::exists(p) && game::kept(p) && !game::claimed(p) && !contacts::known(p) && !taken(p) && callouts::reasonFor(p).empty())
    {
      if (!game::dead(p) && !game::inVehicle(p) && !game::ragdoll(p))
      {
        game::clearTasks(p, false);
        game::wander(p);
      }
      game::release(p);
    }
    g_patients.erase(g_patients.begin() + long(i));
  }
}

void end(const char* why)
{
  if (g_ev.kind == Kind::None)
    return;
  core::log("patrol event over: %s", why);
  game::blipRemove(g_ev.blip);
  // The car goes with the stop that has it, or with the chase (also once they've left it).
  const bool carHeld = contacts::ownerOf(g_ev.car).valid() ||
                       (g_ev.theirs && taken(g_ev.suspect) &&
                        (pursuit::involves(g_ev.suspect) || game::inVehicle(g_ev.suspect) || persona::conduct(g_ev.suspect).fledVehicle));
  for (const Ped& p : {g_ev.suspect, g_ev.victim})
    if (p.valid() && !booked(p))
      game::unclaim(p); // even if the game deleted them: no stale claim left behind
  // A fighter you never dealt with goes back to being anyone (not a suspect, not deaf to the world).
  const Ped s = g_ev.suspect;
  if (game::exists(s) && !taken(s))
  {
    if (contacts::isSuspect(s))
      contacts::dropSuspect(s);
    game::ignoreWorld(s, false);
    // Calmed down: out of the fight, or the speeder back to normal driving. (Not up and away from a medic.)
    if (!withMedic(s))
    {
      game::clearTasks(s, false);
      if (game::inVehicle(s))
        game::driveWander(s, game::vehicleOf(s), 14.f, game::drive::kNormal);
      else
        game::wander(s);
    }
  }
  // The other one of a fight stops swinging too.
  const Ped v = g_ev.victim;
  if (g_ev.kind == Kind::Fight && game::exists(v) && !game::dead(v) && !contacts::known(v) && !taken(v) && !withMedic(v))
  {
    game::clearTasks(v, false);
    game::wander(v);
  }
  // What was kept while it went on goes back to the game.
  for (const Entity& e : g_ev.kept)
  {
    if (!game::exists(e) || (e == g_ev.car ? carHeld || e == game::myVehicle() || e == tow::target() : taken(e)))
      continue;
    if (e != g_ev.car && withMedic(e))
      g_patients.push_back(e);
    else
      game::release(e);
  }
  g_ev = Event{};
  g_next = core::now() + double(minutes) * 60.0 * core::randFloat(0.7f, 1.4f);
}

// Only claimed, they were still the game's to take away: a car you were told to pull over was gone two seconds later.
// (Whom something else keeps already, a plugin's or somebody with a BOLO, stays that one's to let go.)
void keep(const Entity& e)
{
  if (!game::exists(e) || game::kept(e))
    return;
  game::keep(e);
  g_ev.kept.push_back(e);
}

void hold(const Ped& p)
{
  game::claim(p);
  keep(p);
}

void markSuspect(const Ped& p, const char* charge)
{
  if (charge && *charge)
    persona::conduct(p).extra.push_back(charge);
  hold(p);
  g_ev.blip = game::blipAdd(game::pos(p), "blip_style_heat_vehicle", game::inVehicle(p) ? "blip_car" : "blip_npc_target");
}

bool startSpeeder(bool drunk)
{
  for (const Ped& d : drivers(35.f, 140.f))
  {
    const Vehicle v = game::vehicleOf(d);
    if (!game::exists(v))
      continue;
    g_ev.kind = drunk ? Kind::Drunk : Kind::Speeder;
    g_ev.suspect = d;
    g_ev.car = v;
    g_ev.theirs = true;
    keep(v);
    persona::Override o;
    if (drunk || core::chance(0.25f))
      o.bac = core::randFloat(0.09f, 0.19f);
    // Someone you saw drive badly: most pull over. No warrant from the dice on top (a warrant is the likeliest reason
    // to run, and these turned into a chase too often).
    o.noWarrant = true;
    persona::setOverride(d, o);
    markSuspect(d, nullptr);
    if (drunk)
    {
      game::driveWander(d, v, 14.f, game::drive::kReckless); // slow, through red lights
      say("On patrol: Possible drunk driver", "A car nearby is weaving across the lanes. Possible drunk driver: pull it over.");
    }
    else
    {
      game::driveWander(d, v, 36.f, game::drive::kRushed);
      say("On patrol: Speeding car", "A car nearby is going well over the limit. Pull it over.");
    }
    return true;
  }
  return false;
}

bool startFight()
{
  const std::vector<Ped> pool = footPeople(20.f, 110.f);
  for (size_t i = 0; i < pool.size(); ++i)
    for (size_t j = 0; j < pool.size(); ++j)
      if (i != j && game::dist(game::pos(pool[i]), game::pos(pool[j])) < 9.f)
      {
        g_ev.kind = Kind::Fight;
        g_ev.suspect = pool[i];
        g_ev.victim = pool[j];
        hold(pool[j]);
        persona::conduct(pool[i]).attacked = true;
        markSuspect(pool[i], nullptr);
        contacts::addSuspect(pool[i]);
        game::ignoreWorld(pool[i], true);
        game::fight(pool[i], pool[j]);
        game::fight(pool[j], pool[i]);
        say("On patrol: Fight", "A fight just broke out on the sidewalk nearby. One of them threw the first punch: break it "
                         "up.");
        return true;
      }
  return false;
}

bool startSnatch()
{
  const std::vector<Ped> pool = footPeople(25.f, 100.f);
  for (size_t i = 0; i < pool.size(); ++i)
    for (size_t j = 0; j < pool.size(); ++j)
      if (i != j && game::dist(game::pos(pool[i]), game::pos(pool[j])) < 12.f)
      {
        g_ev.kind = Kind::Snatch;
        g_ev.suspect = pool[i];
        g_ev.victim = pool[j];
        hold(pool[j]);
        markSuspect(pool[i], "Theft (snatched a bag)");
        game::handsUp(pool[j], pool[i], 3000);
        pursuit::start(pool[i], "Bag snatcher");
        say("On patrol: Bag snatch", "Someone just snatched a bag and ran! Chase them down.");
        return true;
      }
  return false;
}

bool startCarjack()
{
  const std::vector<Ped> walkers = footPeople(20.f, 120.f);
  for (const Ped& d : drivers(30.f, 120.f))
  {
    const Vehicle v = game::vehicleOf(d);
    if (!game::exists(v) || game::speed(v) > 6.f)
      continue; // stopped or crawling: at a light, parking
    for (const Ped& t : walkers)
      if (game::dist(game::pos(t), game::pos(v)) < 25.f)
      {
        g_ev.kind = Kind::Carjack;
        g_ev.suspect = t;
        g_ev.victim = d;
        g_ev.car = v;
        keep(v);
        hold(d);
        // Not a stolen car, nor a carjacking, until they have it (see the tick).
        markSuspect(t, nullptr);
        game::leaveVehicle(d);
        game::enterVehicle(t, v, -1, 2.f);
        g_ev.phase = 0;
        g_ev.phaseUntil = core::now() + 15.0;
        say("On patrol: Carjacking", "Someone is trying to take a driver's car from them! Stop them.");
        return true;
      }
  }
  return false;
}

bool canStart(double now)
{
  // Only when you're back 10-8 and it has been quiet a while: nothing on your hands (a call, a stop, a chase, a
  // prisoner, a 10-6 or a 10-99) for g_quiet seconds.
  if (!callouts::available())
    g_busyAt = now;
  return now - g_busyAt >= g_quiet;
}

// The marker over the suspect, while you haven't got to them yet (not once they're stopped, in a chase or close).
void showMarker()
{
  static const char* const labels[] = {"", "SPEEDING", "POSSIBLE DUI", "FIGHT", "BAG SNATCH", "CARJACKING"};
  const Ped s = g_ev.suspect;
  if (!game::exists(s) || contacts::isStopped(s) || contacts::inCustody(s) || pursuit::involves(s))
    return;
  const float d = game::distTo(s);
  if (d < 6.f || d > 300.f)
    return;
  Vector3 at = game::pos(s);
  at.z += game::inVehicle(s) ? 2.2f : 1.4f;
  float x = 0, y = 0;
  if (game::screenPos(at, &x, &y))
    hud::marker(x, y, labels[int(g_ev.kind)], core::distance(d));
}
} // namespace

void tick(double now)
{
  static bool loaded = false;
  if (!loaded)
  {
    loaded = true;
    core::Ini ini;
    ini.load(core::iniPath());
    enabled = ini.geti("patrol_events", 1) != 0;
    minutes = std::max(1, std::min(60, ini.geti("patrol_event_minutes", 10)));
    g_quiet = 60.0 * std::max(1, std::min(30, ini.geti("patrol_event_quiet_minutes", 3)));
    g_next = now + 60.0 * minutes;
    g_busyAt = now;
  }
  // The time between them was changed in Settings: the wait that's running is made to fit.
  static int s_minutes = minutes;
  if (minutes != s_minutes)
  {
    g_next = now + waitrules::refit(g_next - now, s_minutes, minutes);
    s_minutes = minutes;
  }
  patientsTick(now);
  if (g_ev.kind != Kind::None && !duty::on())
    return end("off duty");
  if (g_ev.kind != Kind::None)
  {
    const Ped s = g_ev.suspect;
    if (!game::exists(s))
      return end("suspect gone");
    if (game::dead(s))
      return end("suspect dead");
    if (g_ev.kind == Kind::Carjack && g_ev.phase == 0 && (contacts::inCustody(s) || contacts::isStopped(s)))
    {
      g_ev.phase = 1;
      persona::conduct(s).extra.push_back("Attempted carjacking"); // you got to them first
    }
    if (contacts::inCustody(s))
      return end("suspect arrested");
    if (game::distTo(s) > 350.f && !pursuit::involves(s))
      return end("suspect got away");
    if (now - g_ev.startedAt > 300.0 && !pursuit::involves(s) && !contacts::isStopped(s) && !contacts::inCustody(s))
      return end("timed out");
    if (contacts::isStopped(s) && g_ev.kind != Kind::Fight)
    {
      // Pulled over or stopped: the stop takes it from here.
      game::blipRemove(g_ev.blip);
      return end("stopped by you");
    }
    game::blipMove(g_ev.blip, game::pos(s));
    showMarker();
    if (now < g_ev.nextTask)
      return;
    g_ev.nextTask = now + 2.0;
    switch (g_ev.kind)
    {
    case Kind::Fight:
      // Keeps swinging until you're close or they're stopped; the other one then backs off.
      if (game::distTo(s) > 8.f && !contacts::isStopped(s) && game::exists(g_ev.victim) && !game::dead(g_ev.victim))
        game::fight(s, g_ev.victim);
      else if (game::exists(g_ev.victim) && !game::dead(g_ev.victim))
        game::fleeFrom(g_ev.victim, game::pos(s));
      if (contacts::isStopped(s) || contacts::inCustody(s))
        return end("fight broken up");
      break;
    case Kind::Carjack:
      if (g_ev.phase == 0)
      {
        if (game::inVehicle(s) && game::vehicleOf(s) == g_ev.car)
        {
          g_ev.phase = 1;
          g_ev.theirs = true;
          game::blipRemove(g_ev.blip);
          persona::VehicleOverride vo;
          vo.stolen = true;
          persona::setVehicleOverride(g_ev.car, vo);
          persona::conduct(s).extra.push_back("Carjacking");
          if (game::exists(g_ev.victim))
            game::fleeFrom(g_ev.victim, game::pos(s));
          pursuit::start(s, "Carjacking");
        }
        else if (now > g_ev.phaseUntil)
        {
          // Couldn't get in: runs for it.
          g_ev.phase = 1;
          game::blipRemove(g_ev.blip);
          persona::conduct(s).extra.push_back("Attempted carjacking");
          pursuit::start(s, "Attempted carjacking");
        }
        else
          game::enterVehicle(s, g_ev.car, -1, 2.f);
      }
      break;
    case Kind::Snatch:
      if (pursuit::involves(s))
        game::blipRemove(g_ev.blip); // the pursuit has its own blip
      break;
    default:
      break;
    }
    return;
  }
  const bool quiet = canStart(now); // (kept up to date every frame: it notes when you were last busy)
  if (!enabled || now < g_next)
    return;
  if (!quiet)
  {
    g_next = now + 20.0;
    return;
  }
  // Traffic offences are likelier from a car, street crime on foot.
  const bool driving = game::inVehicle(game::me());
  // Ones that start as a chase (a bag snatch, a carjacking) are the rarer ones.
  std::vector<Kind> kinds = driving ? std::vector<Kind>{Kind::Speeder, Kind::Speeder, Kind::Speeder, Kind::Drunk,
                                                        Kind::Drunk, Kind::Fight, Kind::Snatch}
                                    : std::vector<Kind>{Kind::Fight, Kind::Fight, Kind::Fight, Kind::Snatch,
                                                        Kind::Carjack, Kind::Speeder, Kind::Drunk};
  std::shuffle(kinds.begin(), kinds.end(), std::mt19937(unsigned(now * 1000.0)));
  g_ev = Event{};
  g_ev.startedAt = now;
  for (Kind k : kinds)
  {
    bool ok = false;
    switch (k)
    {
    case Kind::Speeder: ok = startSpeeder(false); break;
    case Kind::Drunk: ok = startSpeeder(true); break;
    case Kind::Fight: ok = startFight(); break;
    case Kind::Snatch: ok = startSnatch(); break;
    case Kind::Carjack: ok = startCarjack(); break;
    default: break;
    }
    if (ok)
    {
      static const char* names[] = {"", "speeder", "drunk driver", "fight", "bag snatch", "carjacking"};
      town::incident(game::pos(game::me()), 1.f);
      core::log("patrol event: %s (%s)", names[int(k)], game::ref(g_ev.suspect).c_str());
      api::emit("lpdfr.patrol_crime", core::fmt("{\"kind\":%s,\"suspect\":%s}", api::json(names[int(k)]).c_str(),
                                                api::entity(g_ev.suspect).c_str()));
      return;
    }
  }
  g_ev = Event{};
  g_next = now + 30.0; // nobody suitable around: look again soon
}

bool report(std::string* line)
{
  if (g_ev.kind != Kind::None || !duty::on())
    return false;
  std::vector<Kind> kinds = {Kind::Speeder, Kind::Drunk, Kind::Fight, Kind::Snatch};
  std::shuffle(kinds.begin(), kinds.end(), std::mt19937(unsigned(core::now() * 1000.0)));
  g_ev = Event{};
  g_ev.startedAt = core::now();
  for (Kind k : kinds)
  {
    const bool ok = k == Kind::Fight ? startFight() : k == Kind::Snatch ? startSnatch() : startSpeeder(k == Kind::Drunk);
    if (!ok)
      continue;
    *line = k == Kind::Speeder ? "That car just tore past here way over the limit! You can still catch them."
            : k == Kind::Drunk ? "The driver of that car can barely keep it in the lane. I think they're drunk."
            : k == Kind::Fight ? "There's two people fighting right over there. Please do something."
                               : "Someone just grabbed a bag and ran! That way!";
    return true;
  }
  g_ev = Event{};
  return false;
}

void hurry(double seconds)
{
  g_next = std::min(g_next, core::now() + seconds);
}

bool status(std::string* what)
{
  static const char* const names[] = {"", "A speeding car nearby: pull it over", "A possible drunk driver nearby",
                                      "A fight nearby: break it up", "A bag snatcher running", "A carjacking nearby"};
  if (g_ev.kind == Kind::None)
    return false;
  *what = names[int(g_ev.kind)];
  return true;
}

void clear()
{
  end("cleared");
  for (const Ped& p : g_patients)
    if (game::exists(p) && !taken(p))
      game::release(p);
  g_patients.clear();
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("patrol_events", enabled ? 1 : 0);
  ini.seti("patrol_event_minutes", minutes);
  ini.save(core::iniPath());
}
} // namespace ambient
