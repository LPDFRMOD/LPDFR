#include "police.h"

namespace contacts
{
namespace
{
struct Contact
{
  Ped ped;
  Role role = Role::Stopped;
  bool idChecked = false, searched = false, cuffed = false;
  double since = 0, nextTask = 0;
  double arrestUntil = 0; // the arrest animation runs until this time
};
std::vector<Contact> g_list;
Vehicle g_lastVehicle;
Ped g_cachedTarget;
double g_targetAt = -1;

Contact* find(const Ped& p)
{
  for (Contact& c : g_list)
    if (c.ped == p)
      return &c;
  return nullptr;
}

Contact& ensure(const Ped& p, Role role)
{
  if (Contact* c = find(p))
    return *c;
  Contact c;
  c.ped = p;
  c.role = role;
  c.since = core::now();
  g_list.push_back(c);
  return g_list.back();
}

void forget(const Ped& p)
{
  g_list.erase(std::remove_if(g_list.begin(), g_list.end(),
                              [&](const Contact& c) {
                                return c.ped == p;
                              }),
               g_list.end());
}

bool usable(const Ped& p)
{
  return game::isPed(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p);
}

int freeRearSeat(const Vehicle& v)
{
  for (int s : {1, 2, 0, 3, 4})
    if (game::seatFree(v, s))
      return s;
  return -2;
}

bool seatedIn(const Ped& p, const Vehicle& v)
{
  return game::exists(v) && game::inVehicle(p) && game::vehicleOf(p) == v;
}

Ped computeTarget()
{
  const Ped self = game::me();
  const Entity aimed = game::aimedAt();
  if (game::isPed(aimed) && usable(aimed) && game::distTo(aimed) < 30.f)
    return aimed;

  const Vector3 here = game::pos(self);
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine))
  {
    const Vector3 fwd = game::offset(mine, 0.f, 1.f, 0.f);
    const float fx = fwd.x - here.x, fy = fwd.y - here.y;
    Ped best;
    float bestScore = 1e9f;
    for (const Vehicle& v : game::nearbyVehicles(30.f, 24))
    {
      const Ped d = game::driverOf(v);
      if (!usable(d))
        continue;
      const Vector3 at = game::pos(v);
      const float dx = at.x - here.x, dy = at.y - here.y;
      const float len = std::sqrt(dx * dx + dy * dy);
      if (len < 1.f)
        continue;
      const float ahead = (dx * fx + dy * fy) / len;
      if (ahead < 0.6f)
        continue;
      const float score = len * (2.f - ahead);
      if (score < bestScore)
        bestScore = score, best = d;
    }
    return best;
  }

  for (const Contact& c : g_list)
    if (game::exists(c.ped) && game::distTo(c.ped) < 8.f)
      return c.ped;

  const Vector3 fwd = game::offset(self, 0.f, 1.f, 0.f);
  const float fx = fwd.x - here.x, fy = fwd.y - here.y;
  Ped best;
  float bestScore = 1e9f;
  for (const Ped& p : game::nearbyPeds(7.f, 16))
  {
    if (!usable(p))
      continue;
    const Vector3 at = game::pos(p);
    const float dx = at.x - here.x, dy = at.y - here.y;
    const float len = std::max(0.1f, std::sqrt(dx * dx + dy * dy));
    const float ahead = (dx * fx + dy * fy) / len;
    const float score = len * (1.6f - ahead);
    if (score < bestScore)
      bestScore = score, best = p;
  }
  return best;
}

std::string statusOf(const Ped& p)
{
  const Contact* c = find(p);
  if (!c)
    return game::inVehicle(p) ? "Driving" : "Not stopped";
  if (c->role == Role::Custody)
    return seatedIn(p, g_lastVehicle) ? "In custody (in your vehicle)" : "In custody";
  if (c->role == Role::Suspect)
    return "Suspect";
  return "Stopped";
}

void showId(const Ped& p)
{
  const persona::Record r = persona::of(p);
  core::notify("ID: %s %s, born %02d/%02d/%d (%d). License: %s.", r.first.c_str(), r.last.c_str(), r.month,
               r.day, r.year, r.age, r.license.c_str());
  if (r.warrant.empty())
    core::notify("Dispatch: %s %s has no outstanding warrants.", r.first.c_str(), r.last.c_str());
  else
    core::notify("Dispatch: %s %s is WANTED for %s.", r.first.c_str(), r.last.c_str(), r.warrant.c_str());
}

void patDown(const Ped& p)
{
  const persona::Record r = persona::of(p);
  std::string list;
  for (const std::string& s : r.pockets)
    list += (list.empty() ? "" : ", ") + s;
  core::notify("Pat down of %s: %s.", r.first.c_str(), list.c_str());
  if (r.contraband)
    core::notify("You found contraband: grounds for an arrest.");
}

double g_notebookUntil = 0;

// You write in your notebook for a few seconds (on foot only).
void writeNotes(double seconds)
{
  const Ped self = game::me();
  if (game::inVehicle(self))
    return;
  game::scenario(self, game::scene::kNotebook);
  g_notebookUntil = core::now() + seconds;
}

void book(const Ped& p)
{
  Ped copy = p;
  const std::string who = persona::name(p);
  forget(p);
  game::removePed(copy);
  duty::countArrest();
  core::notify("%s was booked and taken to the station.", who.c_str());
}
}

void bookAll()
{
  for (const Ped& p : custody())
    book(p);
}

bool known(const Ped& p)
{
  return find(p) != nullptr;
}

bool inCustody(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Custody;
}

bool isSuspect(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Suspect;
}

void addSuspect(const Ped& p)
{
  Contact& c = ensure(p, Role::Suspect);
  if (c.role == Role::Stopped)
    c.role = Role::Suspect;
}

void dropSuspect(const Ped& p)
{
  if (Contact* c = find(p))
    if (c->role == Role::Suspect)
      forget(p);
}

void stop(const Ped& p)
{
  if (!usable(p))
    return;
  Contact& c = ensure(p, Role::Stopped);
  if (c.role == Role::Suspect)
    c.role = Role::Stopped;
  game::keep(p);
  game::ignoreWorld(p, true);
  if (game::inVehicle(p))
  {
    const Vehicle v = game::vehicleOf(p);
    game::haltVehicle(v, p);
    core::notify("You signalled %s to pull over.", persona::name(p).c_str());
  }
  else
  {
    game::clearTasks(p, false);
    game::standStill(p, -1);
    core::notify("You stopped %s.", persona::name(p).c_str());
  }
  c.nextTask = core::now() + 4.0;
  duty::countStop();
}

void release(const Ped& p, bool cited)
{
  Contact* c = find(p);
  if (c && c->cuffed)
  {
    game::uncuff(p);
    game::showCuffs(p, false);
  }
  if (game::exists(p))
  {
    if (seatedIn(p, g_lastVehicle))
      game::leaveVehicle(p);
    else
      game::clearTasks(p, false);
    game::ignoreWorld(p, false);
    game::release(p);
  }
  if (cited)
    duty::countCitation();
  core::notify(cited ? "%s was cited and released." : "%s was released.", persona::name(p).c_str());
  forget(p);
  callouts::released(p);
}

void arrest(const Ped& p)
{
  if (!game::exists(p) || game::dead(p))
    return;
  Contact& c = ensure(p, Role::Custody);
  c.role = Role::Custody;
  game::keep(p);
  game::ignoreWorld(p, true);
  if (game::inVehicle(p) && !seatedIn(p, g_lastVehicle))
    game::leaveVehicle(p);
  else
    game::clearTasks(p, true);
  const Ped self = game::me();
  if (!game::inVehicle(p) && !game::inVehicle(self) && game::distTo(p) < 6.f)
  {
    // The game's arrest: you step behind the suspect and put the cuffs on.
    game::arrestAnim(self, p);
    c.arrestUntil = core::now() + 8.0;
    c.nextTask = c.arrestUntil;
    core::log("arrest %s: arrest animation started", game::ref(p).c_str());
  }
  else
  {
    game::cuff(p);
    game::showCuffs(p, true);
    c.cuffed = game::cuffed(p);
    core::log("arrest %s: cuffed %d", game::ref(p).c_str(), c.cuffed ? 1 : 0);
    c.nextTask = core::now() + 1.0;
  }
  core::notify("%s is under arrest.", persona::name(p).c_str());
}

int custodyCount()
{
  int n = 0;
  for (const Contact& c : g_list)
    n += c.role == Role::Custody ? 1 : 0;
  return n;
}

std::vector<Ped> custody()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody)
      out.push_back(c.ped);
  return out;
}

Ped interactionTarget()
{
  const double now = core::now();
  if (now - g_targetAt > 0.5)
  {
    g_cachedTarget = computeTarget();
    g_targetAt = now;
  }
  if (!game::exists(g_cachedTarget) || game::dead(g_cachedTarget))
    return Ped{};
  return g_cachedTarget;
}

void openFor(const Ped& target)
{
  const Ped p = target;
  ui::push({persona::name(p), [p](ui::Items& items) {
              if (!game::exists(p) || game::dead(p))
              {
                items.push_back(ui::info("This person is gone", [] {
                  return std::string();
                }));
                return;
              }
              const Contact* c = find(p);
              const bool custody = c && c->role == Role::Custody;
              const bool stopped = c != nullptr;
              const bool inCar = game::inVehicle(p);
              const persona::Record r = persona::of(p);

              items.push_back(ui::info("Status", [p] {
                return statusOf(p);
              }));
              items.push_back(ui::info(
                  "Distance",
                  [p] {
                    return core::fmt("%.0f m", game::distTo(p));
                  },
                  "How far away this person is."));
              if (c && c->idChecked)
                items.push_back(ui::info(
                    "Identity",
                    [r] {
                      return core::fmt("%s, %d", (r.first + " " + r.last).c_str(), r.age);
                    },
                    r.warrant.empty() ? "No outstanding warrants." : ("Wanted for " + r.warrant + ".")));

              items.push_back(ui::section("Actions"));
              if (!stopped)
                items.push_back(ui::action(inCar ? "Pull over" : "Stop", "Order this person to stop and wait.",
                                           [p] {
                                             stop(p);
                                           }));
              if (inCar && !custody)
                items.push_back(ui::action("Order out of vehicle", "The person gets out and waits beside it.",
                                           [p] {
                                             ensure(p, Role::Stopped);
                                             game::keep(p);
                                             game::ignoreWorld(p, true);
                                             game::leaveVehicle(p);
                                             if (Contact* cc = find(p))
                                               cc->nextTask = core::now() + 3.0;
                                           }));
              if (!custody)
                items.push_back(ui::action("Hands up", "Order the person to raise their hands.", [p] {
                  ensure(p, Role::Stopped);
                  game::keep(p);
                  game::ignoreWorld(p, true);
                  game::handsUp(p, game::me(), 15000);
                  if (Contact* cc = find(p))
                    cc->nextTask = core::now() + 15.0;
                }));
              items.push_back(ui::action("Ask for identification",
                                         "Check their ID and run their name for warrants.", [p] {
                                           Contact& cc = ensure(p, Role::Stopped);
                                           cc.idChecked = true;
                                           writeNotes(4.0);
                                           showId(p);
                                         }));
              if (!inCar)
                items.push_back(ui::action("Pat down", "Search the person for weapons and contraband.", [p] {
                  Contact& cc = ensure(p, Role::Stopped);
                  cc.searched = true;
                  patDown(p);
                }));

              if (!custody)
              {
                items.push_back(ui::action("Arrest", "Take the person into custody. They follow you.", [p] {
                  arrest(p);
                }));
                if (stopped)
                {
                  items.push_back(ui::action("Issue citation", "Write a ticket and let them go.", [p] {
                    writeNotes(5.0);
                    release(p, true);
                    ui::pop();
                  }));
                  items.push_back(ui::action("Release", "Let the person go without a ticket.", [p] {
                    release(p, false);
                    ui::pop();
                  }));
                }
              }
              else
              {
                const bool seated = seatedIn(p, g_lastVehicle);
                if (!seated && game::exists(g_lastVehicle) && game::dist(game::pos(g_lastVehicle), game::pos(p)) < 20.f)
                  items.push_back(ui::action("Place in vehicle", "Seat the suspect in the back of your vehicle.",
                                             [p] {
                                               const int s = freeRearSeat(g_lastVehicle);
                                               if (s < -1 || !game::seatIn(p, g_lastVehicle, s))
                                                 core::notify("No free seat in your vehicle.");
                                             }));
                if (seated)
                  items.push_back(ui::action("Take out of vehicle", "The suspect gets out and follows you.", [p] {
                    game::leaveVehicle(p);
                    if (Contact* cc = find(p))
                      cc->nextTask = core::now() + 3.0;
                  }));
                if (duty::canBook())
                  items.push_back(ui::action("Book suspect", "Hand the suspect over at the station.", [p] {
                    book(p);
                    ui::pop();
                  }));
                else
                  items.push_back(ui::info("Book suspect", [] {
                    return "drive to " + duty::stationName() + " (" + duty::stationDistance() + ")";
                  }));
                items.push_back(ui::action("Release", "Remove the handcuffs and let the person go.", [p] {
                  release(p, false);
                  ui::pop();
                }));
              }
            }});
}

void tick(double now)
{
  if (g_notebookUntil != 0 && now >= g_notebookUntil)
  {
    g_notebookUntil = 0;
    game::clearTasks(game::me(), false);
  }
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine))
    g_lastVehicle = mine;

  const Ped self = game::me();
  for (size_t i = 0; i < g_list.size();)
  {
    Contact& c = g_list[i];
    if (!game::exists(c.ped) || game::dead(c.ped))
    {
      if (game::exists(c.ped))
        game::release(c.ped);
      const Ped gone = c.ped;
      g_list.erase(g_list.begin() + long(i));
      callouts::released(gone);
      continue;
    }
    if (c.arrestUntil != 0)
    {
      const bool done = game::cuffed(c.ped) && !game::beingArrested(c.ped);
      if (!done && now < c.arrestUntil)
      {
        ++i;
        continue;
      }
      if (!game::cuffed(c.ped))
        game::cuff(c.ped);
      game::showCuffs(c.ped, true);
      c.cuffed = game::cuffed(c.ped);
      core::log("arrest %s: animation %s, cuffed %d", game::ref(c.ped).c_str(), done ? "finished" : "timed out",
                c.cuffed ? 1 : 0);
      c.arrestUntil = 0;
      c.nextTask = now + 0.5;
    }
    const float d = game::distTo(c.ped);
    if (c.role == Role::Stopped && d > 90.f)
    {
      game::ignoreWorld(c.ped, false);
      game::release(c.ped);
      g_list.erase(g_list.begin() + long(i));
      continue;
    }
    if (now >= c.nextTask)
    {
      if (c.role == Role::Stopped && !game::inVehicle(c.ped))
      {
        game::standStill(c.ped, -1);
        c.nextTask = now + 6.0;
      }
      else if (c.role == Role::Custody)
      {
        if (game::exists(mine) && !seatedIn(c.ped, mine) && d < 15.f)
        {
          const int s = freeRearSeat(mine);
          if (s >= -1)
            game::seatIn(c.ped, mine, s);
          c.nextTask = now + 2.0;
        }
        else if (!game::inVehicle(c.ped))
        {
          if (d > 2.5f)
            game::follow(c.ped, self, game::vec(0.6f, -1.4f, 0.f), d > 12.f ? 3.f : 2.f);
          c.nextTask = now + 5.0;
        }
        else
          c.nextTask = now + 2.0;
      }
      else
        c.nextTask = now + 2.0;
    }
    ++i;
  }
}

void clearAll()
{
  for (Contact& c : g_list)
    if (game::exists(c.ped))
    {
      if (c.cuffed)
        game::uncuff(c.ped);
      game::ignoreWorld(c.ped, false);
      game::clearTasks(c.ped, false);
      game::release(c.ped);
    }
  g_list.clear();
}
}
