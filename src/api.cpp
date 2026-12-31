// LPDFR's plugin API: the function table of sdk/lpdfr/lpdfr.h (LpdfrGetApi), LPDFR's events on ViceHook's event
// bus, the same requests over the bus for Lua and JS mods, plugins' rows in the police menu and their own callouts.
// docs/SDK.md is the reference.
#include "api.h"

#include "codefive.h"
#include "core.h"
#include "footage.h"
#include "hud.h"
#include "input.h"
#include "police.h"
#include "radio.h"

#include "../sdk/lpdfr/lpdfr.h"

#include <psapi.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

#ifdef _MSC_VER
#include <intrin.h>
#define LPDFR_CALLER() _ReturnAddress()
#else
#define LPDFR_CALLER() __builtin_return_address(0)
#endif

extern HMODULE g_module;

namespace api
{
namespace
{
// ---- Who's calling ----
// Plugins run their own scripts as fibers on the same thread as LPDFR's: a call from LPDFR's own fiber (one of its
// callbacks) can act at once; one from another plugin's script is queued, so it never runs in the middle of
// something LPDFR's script was doing when it last waited.
void* g_fiber = nullptr;

bool onLpdfr()
{
  return g_fiber && GetCurrentFiber() == g_fiber;
}

std::vector<std::function<void()>> g_queue;

void run(std::function<void()> fn)
{
  if (onLpdfr())
    fn();
  else if (g_queue.size() < 256)
    g_queue.push_back(std::move(fn));
}

// A plugin's callback may only be called while the plugin that registered it is still loaded.
bool alive(HMODULE plugin, const void* fn)
{
  if (!fn)
    return false;
  HMODULE h = nullptr;
  return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(fn), &h) &&
         h == plugin;
}

// The plugin is still loaded (its base address is still a module's).
bool loaded(HMODULE plugin)
{
  HMODULE h = nullptr;
  return plugin &&
         GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(plugin), &h) &&
         h == plugin;
}

std::string moduleName(HMODULE m)
{
  wchar_t path[MAX_PATH] = {};
  if (!m || !GetModuleFileNameW(m, path, MAX_PATH))
    return "a plugin";
  const wchar_t* name = wcsrchr(path, L'\\');
  name = name ? name + 1 : path;
  // (One of mods\lpdfr\plugins runs from a copy called "<number>-MyPlugin.dll": it's known by its own name.)
  static const std::wstring kCopies = L"\\LPDFR\\plugins\\";
  if (size_t(name - path) >= kCopies.size() && _wcsnicmp(name - kCopies.size(), kCopies.c_str(), kCopies.size()) == 0)
  {
    const size_t digits = wcsspn(name, L"0123456789");
    if (digits && name[digits] == L'-')
      name += digits + 1;
  }
  return core::toUtf8(name);
}

int copyOut(const std::string& s, char* buf, int cap)
{
  if (buf && cap > 0)
  {
    const size_t n = std::min(s.size(), size_t(cap - 1));
    memcpy(buf, s.data(), n);
    buf[n] = 0;
  }
  return int(s.size());
}

std::string str(const char* s)
{
  return s ? std::string(s) : std::string();
}

Entity ent(LpdfrEntity e)
{
  Entity out;
  out.a = e.a, out.b = e.b;
  return out;
}

LpdfrEntity lent(const Entity& e)
{
  LpdfrEntity out;
  out.a = e.a, out.b = e.b;
  return out;
}

// Someone to arrest, chase or suspect: a plugin may hand over a car, the player or nobody at all.
bool person(const Entity& e)
{
  return game::isPed(e) && !game::isPlayer(e);
}

// ---- The player's status (what the status bar shows) ----
int status()
{
  if (!duty::on())
    return LPDFR_STATUS_OFF_DUTY;
  if (pursuit::active())
    return LPDFR_STATUS_PURSUIT;
  if (callouts::in1099())
    return LPDFR_STATUS_EMERGENCY;
  std::string title, where;
  float dist = 0.f;
  bool code3 = false;
  const int call = callouts::status(&title, &dist, &where, &code3);
  if (call == 1)
    return LPDFR_STATUS_DISPATCHED;
  if (call >= 2)
    return call == 3 ? LPDFR_STATUS_ON_SCENE : LPDFR_STATUS_EN_ROUTE;
  bool traffic = false;
  if (contacts::stoppedCount(&traffic) > 0)
  {
    const Ped driver = contacts::stoppedDriverNear(150.f);
    if (driver.valid() && (contacts::highRisk(driver) || codefive::on()))
      return LPDFR_STATUS_FELONY_STOP;
    return traffic ? LPDFR_STATUS_TRAFFIC_STOP : LPDFR_STATUS_DETAINED;
  }
  if (contacts::custodyCount() > 0 && !transport::allTaken())
    return LPDFR_STATUS_CUSTODY;
  if (callouts::busy())
    return LPDFR_STATUS_BUSY;
  return LPDFR_STATUS_PATROL;
}

const char* statusName(int s)
{
  static const char* const k[] = {"off_duty", "patrol",   "busy",    "dispatched", "en_route", "on_scene",
                                  "traffic_stop", "felony_stop", "detained", "custody", "pursuit", "emergency"};
  return s >= 0 && s < int(sizeof(k) / sizeof(k[0])) ? k[s] : "unknown";
}

std::string statusJson()
{
  const Vector3 here = game::pos(game::me());
  const int s = status();
  return core::fmt("{\"status\":%d,\"name\":\"%s\",\"on_duty\":%s,\"available\":%s,\"callsign\":%s,"
                   "\"department\":%s,\"department_key\":%s,\"district\":%s,\"backup\":%d,\"custody\":%d}",
                   s, statusName(s), duty::on() ? "true" : "false", callouts::available() ? "true" : "false",
                   json(radio::callsign()).c_str(), json(duty::department()).c_str(),
                   json(duty::departmentKey()).c_str(), json(radio::district(here)).c_str(), backup::count(),
                   contacts::custodyCount());
}

// ---- Menu rows ----
struct MenuRow
{
  int id = 0;
  HMODULE plugin = nullptr;
  std::string label, description;
  LpdfrMenuItem item{};
};
std::vector<MenuRow> g_rows;
int g_nextRow = 1;

// ---- Plugin callouts ----
struct Script
{
  HMODULE plugin = nullptr;
  std::string id;
  LpdfrCallout cb{}; // the strings in it aren't used after registration (copied into the definition)
  bool removed = false;
};
std::vector<Script> g_scripts;

// The info a callback gets: kept alive here while it runs.
callouts::Info g_info;
LpdfrCalloutInfo g_cinfo;

const LpdfrCalloutInfo* fillInfo()
{
  g_info = callouts::Info{};
  callouts::info(&g_info);
  g_cinfo = LpdfrCalloutInfo{};
  g_cinfo.size = sizeof(g_cinfo);
  g_cinfo.id = g_info.id.c_str();
  g_cinfo.title = g_info.title.c_str();
  g_cinfo.details = g_info.details.c_str();
  g_cinfo.state = g_info.state;
  g_cinfo.code = g_info.code;
  g_cinfo.scene = {g_info.scene.x, g_info.scene.y, g_info.scene.z};
  g_cinfo.heading = g_info.heading;
  g_cinfo.suspects = g_info.suspects;
  g_cinfo.suspectsLeft = g_info.left;
  return &g_cinfo;
}

Script* script(int i)
{
  if (i < 0 || i >= int(g_scripts.size()) || g_scripts[size_t(i)].removed)
    return nullptr;
  return &g_scripts[size_t(i)];
}

// ---- The table's functions ----
const char* fModVersion()
{
  return MOD_VERSION;
}
int fIsOnDuty()
{
  return duty::on() ? 1 : 0;
}
int fGetStatus()
{
  return status();
}
int fGetCallsign(char* buf, int cap)
{
  return copyOut(radio::callsign(), buf, cap);
}
int fGetDepartment(char* buf, int cap)
{
  return copyOut(duty::department(), buf, cap);
}
int fGetDepartmentKey(char* buf, int cap)
{
  return copyOut(duty::departmentKey(), buf, cap);
}
int fGetDistrict(LpdfrVec3 at, char* buf, int cap)
{
  return copyOut(radio::district(game::vec(at.x, at.y, at.z)), buf, cap);
}
LpdfrEntity fGetPatrolCar()
{
  const Vehicle v = duty::patrolCar();
  return game::exists(v) ? lent(v) : LpdfrEntity{0, 0};
}
LpdfrEntity fGetPartner()
{
  const Ped p = partner::present() ? partner::ped() : Ped{};
  return game::exists(p) ? lent(p) : LpdfrEntity{0, 0};
}
int fIsAvailable()
{
  return callouts::available() ? 1 : 0;
}

void fNotify(const char* text)
{
  const std::string t = str(text);
  if (!t.empty())
    run([t] { core::notify("%s", t.c_str()); });
}
void fShowReport(const char* tag, const char* title, const char* body, uint32_t accent)
{
  std::string head = str(title);
  if (tag && *tag)
    head = str(tag) + ": " + head;
  std::vector<std::string> lines;
  std::string b = str(body);
  size_t at = 0;
  while (at <= b.size() && lines.size() < 8)
  {
    const size_t nl = b.find('\n', at);
    lines.push_back(b.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
    if (nl == std::string::npos)
      break;
    at = nl + 1;
  }
  run([head, lines, accent] { hud::report(head, lines, 8.0, accent); });
}
void fRadio(const char* text)
{
  const std::string t = str(text);
  if (!t.empty())
    run([t] { radio::say(t); });
}
void fLog(HMODULE plugin, const char* text)
{
  core::log("plugin %s: %s", moduleName(plugin).c_str(), text ? text : "");
}

int fIsStopped(LpdfrEntity p)
{
  return contacts::isStopped(ent(p)) ? 1 : 0;
}
int fIsInCustody(LpdfrEntity p)
{
  return contacts::inCustody(ent(p)) ? 1 : 0;
}
int fIsSuspect(LpdfrEntity p)
{
  return contacts::isSuspect(ent(p)) ? 1 : 0;
}
void fStopPed(LpdfrEntity p)
{
  const Ped ped = ent(p);
  run([ped] {
    if (game::exists(ped) && !game::dead(ped) && !contacts::isStopped(ped) && !contacts::inCustody(ped))
      contacts::stop(ped);
  });
}
void fArrestPed(LpdfrEntity p)
{
  const Ped ped = ent(p);
  run([ped] {
    if (person(ped) && !game::dead(ped) && !contacts::inCustody(ped))
      contacts::arrest(ped);
  });
}
void fReleasePed(LpdfrEntity p, int cited)
{
  const Ped ped = ent(p);
  run([ped, cited] {
    if (game::exists(ped) && (contacts::isStopped(ped) || contacts::inCustody(ped)))
      contacts::release(ped, cited != 0);
  });
}
void fMarkSuspect(LpdfrEntity p, int suspect)
{
  const Ped ped = ent(p);
  run([ped, suspect] {
    if (!suspect)
      contacts::dropSuspect(ped);
    else if (person(ped))
      contacts::addSuspect(ped);
  });
}
void fSetPersonRecord(LpdfrEntity p, const LpdfrPersonRecord* r)
{
  if (!r || r->size < sizeof(uint32_t))
    return;
  persona::Override o;
  // Only the fields the plugin's struct has (an older, smaller one leaves the rest unset).
  auto has = [r](size_t end) { return r->size >= end; };
  if (has(offsetof(LpdfrPersonRecord, lastName) + sizeof(char*)))
    o.first = str(r->firstName), o.last = str(r->lastName);
  if (has(offsetof(LpdfrPersonRecord, warrant) + sizeof(char*)) && r->warrant)
  {
    o.warrant = r->warrant;
    o.noWarrant = !*r->warrant;
  }
  if (has(offsetof(LpdfrPersonRecord, bloodAlcohol) + sizeof(float)))
    o.bac = r->bloodAlcohol;
  if (has(offsetof(LpdfrPersonRecord, armed) + sizeof(int)))
    o.armed = r->armed;
  if (has(offsetof(LpdfrPersonRecord, attitude) + sizeof(int)))
    o.attitude = r->attitude;
  if (has(offsetof(LpdfrPersonRecord, licence) + sizeof(int)) && r->licence >= 0 && r->licence <= 3)
  {
    static const char* const kLicence[] = {"Valid", "Suspended", "Expired", "None"};
    o.license = kLicence[r->licence];
  }
  persona::setOverride(ent(p), o); // a record, no game state: safe at once
}
void fAddCharge(LpdfrEntity p, const char* charge)
{
  if (charge && *charge)
    persona::conduct(ent(p)).extra.push_back(charge);
}
int fGetPersonName(LpdfrEntity p, char* buf, int cap)
{
  const Ped ped = ent(p);
  return game::exists(ped) ? copyOut(persona::realName(ped), buf, cap) : copyOut("", buf, cap);
}
void fSetVehicleRecord(LpdfrEntity v, int stolen, int contraband)
{
  persona::setVehicleOverride(ent(v), {stolen != 0, contraband != 0});
}

void fStartPursuit(LpdfrEntity p, const char* reason)
{
  const Ped ped = ent(p);
  const std::string why = reason && *reason ? reason : "Fleeing suspect";
  run([ped, why] {
    if (person(ped))
      pursuit::start(ped, why.c_str());
  });
}
int fIsPursuitActive()
{
  return pursuit::active() ? 1 : 0;
}
int fIsInPursuit(LpdfrEntity p)
{
  return pursuit::involves(ent(p)) ? 1 : 0;
}
void fEndPursuit(const char* outcome)
{
  const std::string how = outcome && *outcome ? outcome : "Pursuit called off";
  run([how] {
    static std::string s_how; // pursuit::end may keep the text
    s_how = how;
    pursuit::end(s_how.c_str());
  });
}

void fRequestBackup(int type)
{
  run([type] {
    switch (type)
    {
    case LPDFR_BACKUP_PATROL_CODE2: backup::request(backup::Type::Patrol2); break;
    case LPDFR_BACKUP_PATROL_CODE3: backup::request(backup::Type::Patrol3); break;
    case LPDFR_BACKUP_SWAT: backup::request(backup::Type::Swat); break;
    case LPDFR_BACKUP_AIR: backup::request(backup::Type::Air); break;
    case LPDFR_BACKUP_EMS: backup::request(backup::Type::Ems); break;
    case LPDFR_BACKUP_TRANSPORT: transport::request(); break;
    case LPDFR_BACKUP_K9: k9::request(); break;
    case LPDFR_BACKUP_TOW: tow::requestLooking(); break;
    default: break;
    }
  });
}
int fGetBackupCount()
{
  return backup::count();
}

// The calls each plugin registered in the callouts.ini format: they go with it. The call has no plugin in it, so it's
// told by where the call came from, or by who is being loaded.
struct IniCall
{
  HMODULE plugin = nullptr;
  std::string id;
};
std::vector<IniCall> g_iniCalls;
HMODULE g_loading = nullptr;     // whose LpdfrPluginLoad is running
bool isPlugin(HMODULE m);        // one of mods\lpdfr\plugins

int fRegisterCalloutsIni(const char* ini, const char* source)
{
  HMODULE from = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(LPDFR_CALLER()), &from);
  if (!ini)
    return 0;
  const HMODULE plugin = isPlugin(from) ? from : g_loading;
  const std::string text = ini;
  // (A file saved with a byte order mark has it in front of its first [id].)
  for (size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; plugin && at < text.size();)
  {
    const size_t end = std::min(text.find('\n', at), text.size());
    const size_t open = text.find_first_not_of(" \t", at);
    if (open < end && text[open] == '[')
    {
      const size_t close = std::min(text.find(']', open), end);
      const std::string id = text.substr(open + 1, close - open - 1);
      // An id registered again belongs to whoever did it last.
      g_iniCalls.erase(std::remove_if(g_iniCalls.begin(), g_iniCalls.end(), [&id](const IniCall& c) { return c.id == id; }),
                       g_iniCalls.end());
      g_iniCalls.push_back({plugin, id});
    }
    at = end + 1;
  }
  return callouts::registerIni(text, source && *source ? source : plugin ? moduleName(plugin) : "a plugin");
}

int fRegisterCallout(HMODULE plugin, const LpdfrCallout* c)
{
  if (!c || c->size < offsetof(LpdfrCallout, onEnded) + sizeof(void*) || !c->id || !*c->id || !c->title || !*c->title)
    return 0;
  // Registering an id again replaces its callbacks (the old entry stays, marked removed: indices don't move).
  for (Script& s : g_scripts)
    if (s.id == c->id)
      s.removed = true;
  Script s;
  s.plugin = plugin;
  s.id = c->id;
  s.cb = *c;
  g_scripts.push_back(s);
  const int index = int(g_scripts.size()) - 1;
  const bool ok = callouts::addScripted(c->id, c->title, str(c->details), str(c->onSceneText), c->code, c->weight, index,
                                        moduleName(plugin));
  if (!ok)
    g_scripts.back().removed = true;
  return ok ? 1 : 0;
}
void fRemoveCallout(const char* id)
{
  if (!id)
    return;
  const std::string i = id;
  for (Script& s : g_scripts)
    if (s.id == i)
      s.removed = true;
  callouts::removeById(i);
}
int fOfferCallout(const char* id, char* why, int cap)
{
  if (!id)
    return copyOut("unknown id", why, cap), 0;
  if (!onLpdfr())
  {
    // Offering builds the scene (it can wait): done on LPDFR's script; the answer comes as an event.
    const std::string i = id;
    run([i] { callouts::offerById(i); });
    copyOut("", why, cap);
    return 1;
  }
  const char* no = callouts::offerById(id);
  copyOut(no ? no : "", why, cap);
  return no ? 0 : 1;
}
void fEndCallout(const char* outcome)
{
  const std::string how = outcome && *outcome ? outcome : "Code 4";
  run([how] {
    static std::string s_how;
    s_how = how;
    callouts::finish(s_how.c_str());
  });
}
int fGetCallout(LpdfrCalloutInfo* out)
{
  if (!out || out->size < sizeof(LpdfrCalloutInfo))
    return 0;
  static callouts::Info s_info; // the strings stay valid until the next call
  s_info = callouts::Info{};
  if (!callouts::info(&s_info))
  {
    *out = LpdfrCalloutInfo{};
    out->size = sizeof(LpdfrCalloutInfo);
    return 0;
  }
  out->id = s_info.id.c_str();
  out->title = s_info.title.c_str();
  out->details = s_info.details.c_str();
  out->state = s_info.state;
  out->code = s_info.code;
  out->scene = {s_info.scene.x, s_info.scene.y, s_info.scene.z};
  out->heading = s_info.heading;
  out->suspects = s_info.suspects;
  out->suspectsLeft = s_info.left;
  return 1;
}
int fAddCalloutSuspect(LpdfrEntity p)
{
  // Only bookkeeping (and a blip on the next frame): safe at once.
  return person(ent(p)) && callouts::addSuspect(ent(p)) ? 1 : 0;
}

int fAddMenuItem(HMODULE plugin, const LpdfrMenuItem* item)
{
  if (!item || item->size < offsetof(LpdfrMenuItem, visible) + sizeof(void*) || !item->label || !item->onSelect)
    return 0;
  MenuRow r;
  r.id = g_nextRow++;
  r.plugin = plugin;
  r.label = item->label;
  r.description = str(item->description);
  r.item = *item;
  g_rows.push_back(r);
  return r.id;
}
void fRemoveMenuItem(int id)
{
  g_rows.erase(std::remove_if(g_rows.begin(), g_rows.end(), [id](const MenuRow& r) { return r.id == id; }),
               g_rows.end());
}

uint64_t fModelKey(const char* name)
{
  return name && *name ? game::modelKey(name) : 0;
}
uint64_t fLocalPedModel()
{
  std::vector<uint64_t> seen;
  for (const Ped& p : game::nearbyPeds(120.f, 48))
    if (game::isHuman(p) && !game::isCop(p) && !game::isPlayer(p) && !game::dead(p) && !game::storyPed(p))
    {
      const uint64_t m = game::model(p);
      if (m && !game::storyModel(m) && std::find(seen.begin(), seen.end(), m) == seen.end())
        seen.push_back(m);
    }
  return seen.empty() ? 0 : seen[size_t(core::randInt(0, int(seen.size()) - 1))];
}

// ---- What plugins make: removed when the plugin is unloaded or turned off ----
struct Made
{
  HMODULE plugin = nullptr;
  Entity e{};
  bool vehicle = false;
};
std::vector<Made> g_made;

void trackIt(HMODULE plugin, const Entity& e, bool vehicle)
{
  if (!plugin || !(e.a || e.b))
    return;
  for (const Made& m : g_made)
    if (m.e == e)
      return;
  g_made.push_back({plugin, e, vehicle});
}

// Everything the plugin made goes: people first (out of LPDFR's hands: a stop, custody), then vehicles (not one the
// player is in: that one is only let go).
void cleanUp(HMODULE plugin)
{
  int people = 0, cars = 0;
  const Vehicle mine = game::vehicleOf(game::me());
  for (int pass = 0; pass < 2; ++pass)
    for (size_t i = 0; i < g_made.size();)
    {
      Made& m = g_made[i];
      if (m.plugin != plugin || m.vehicle != (pass == 1))
      {
        ++i;
        continue;
      }
      if (game::exists(m.e))
      {
        if (!m.vehicle)
        {
          if (contacts::isStopped(m.e))
            contacts::letGo(m.e);
          if (contacts::known(m.e))
            contacts::handOver(m.e);
          contacts::dropSuspect(m.e);
          Entity p = m.e;
          if (game::removePed(p))
            ++people;
        }
        else if (m.e == mine)
          game::release(m.e);
        else
        {
          Entity x = m.e; // (or a prop that was tracked)
          if (game::isVehicle(x) ? game::removeVehicle(x) : game::removeObject(x))
            ++cars;
        }
      }
      g_made.erase(g_made.begin() + long(i));
    }
  if (people || cars)
    core::log("plugin cleanup: %d person(s), %d vehicle(s) or prop(s) removed", people, cars);
}

LpdfrEntity fSpawnPed(HMODULE plugin, uint64_t model, LpdfrVec3 at, float heading)
{
  Ped p;
  if (!model || !game::loadModel(model, 4000))
    return LpdfrEntity{0, 0};
  game::createPed(model, game::vec(at.x, at.y, at.z), heading, &p);
  game::releaseModel(model);
  if (!game::exists(p))
    return LpdfrEntity{0, 0};
  game::keep(p);
  trackIt(plugin, p, false);
  return lent(p);
}
LpdfrEntity fSpawnVehicle(HMODULE plugin, uint64_t model, LpdfrVec3 at, float heading)
{
  Vehicle v;
  if (!model || !game::loadModel(model, 4000))
    return LpdfrEntity{0, 0};
  game::createVehicle(model, game::vec(at.x, at.y, at.z), heading, &v);
  game::releaseModel(model);
  if (!game::exists(v))
    return LpdfrEntity{0, 0};
  game::keep(v);
  trackIt(plugin, v, true);
  return lent(v);
}
void fTrack(HMODULE plugin, LpdfrEntity e)
{
  const Entity x = ent(e);
  if (game::exists(x))
    trackIt(plugin, x, !game::isPed(x));
}
void fUntrack(LpdfrEntity e)
{
  const Entity x = ent(e);
  g_made.erase(std::remove_if(g_made.begin(), g_made.end(), [&x](const Made& m) { return m.e == x; }), g_made.end());
}
uint64_t fLocalVehicleModel()
{
  std::vector<uint64_t> seen;
  for (const Vehicle& v : game::nearbyVehicles(160.f, 32))
  {
    const Ped dr = game::driverOf(v);
    if (game::exists(dr) && !game::isCop(dr) && !game::isPlayer(dr))
    {
      const uint64_t m = game::model(v);
      if (m && std::find(seen.begin(), seen.end(), m) == seen.end())
        seen.push_back(m);
    }
  }
  return seen.empty() ? 0 : seen[size_t(core::randInt(0, int(seen.size()) - 1))];
}

int fGetPluginDir(char* buf, int cap)
{
  return copyOut(core::toUtf8(core::dataDir() + L"plugins\\"), buf, cap);
}

// Event subscriptions made for plugins: kept, so they can be dropped when the plugin is unloaded.
struct Sub
{
  int id = 0;
  HMODULE plugin = nullptr;
};
std::vector<Sub> g_subs;

// ViceHook's bus takes an event's whole name, or "*" for every event. "lpdfr.*" is every event for the bus, and this
// passes on the ones that begin that way. Never freed before LPDFR goes: the bus may be calling it as it's dropped.
struct Filter
{
  int id = 0;
  HMODULE owner = nullptr; // the module the handler is in
  std::string prefix;
  void (*handler)(const char*, const char*, void*) = nullptr; // nullptr: dropped
  void* ctx = nullptr;
};
std::vector<std::unique_ptr<Filter>> g_filters;

void onFiltered(const char* name, const char* json, void* ctx)
{
  const Filter* f = static_cast<const Filter*>(ctx);
  if (name && f->handler && strncmp(name, f->prefix.c_str(), f->prefix.size()) == 0 &&
      alive(f->owner, reinterpret_cast<const void*>(f->handler)))
    f->handler(name, json, f->ctx);
}

int fSubscribe(HMODULE plugin, const char* event, void (*handler)(const char*, const char*, void*), void* ctx)
{
  using Fn = int (*)(HMODULE, const char*, void (*)(const char*, const char*, void*), void*);
  static Fn sub = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "eventSubscribe"));
  if (!sub || !event || !*event || !handler)
    return 0;
  const size_t len = strlen(event);
  if (len > 1 && event[len - 1] == '*')
  {
    std::unique_ptr<Filter> f(new Filter);
    f->prefix.assign(event, len - 1);
    f->handler = handler, f->ctx = ctx;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(handler), &f->owner))
      return 0;
    // Under LPDFR's name: the code the bus calls is LPDFR's, so it goes when LPDFR does.
    f->id = sub(g_module, "*", onFiltered, f.get());
    if (f->id <= 0)
      return 0;
    const int id = f->id;
    g_filters.push_back(std::move(f));
    g_subs.push_back({id, plugin});
    return id;
  }
  int id = sub(plugin ? plugin : g_module, event, handler, ctx);
  if (id <= 0 && plugin && plugin != g_module)
    id = sub(g_module, event, handler, ctx); // a module ViceHook didn't load itself: held under LPDFR's name
  if (id > 0)
    g_subs.push_back({id, plugin});
  return id;
}

void dropSub(int id)
{
  using Fn = BOOL (*)(int);
  static Fn unsub = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "eventUnsubscribe"));
  for (const std::unique_ptr<Filter>& f : g_filters)
    if (f->id == id)
      f->handler = nullptr;
  if (unsub && id > 0)
    unsub(id);
}

void fUnsubscribe(int id)
{
  dropSub(id);
  g_subs.erase(std::remove_if(g_subs.begin(), g_subs.end(), [id](const Sub& x) { return x.id == id; }), g_subs.end());
}

// ---- The light bar, prompts and the menu, for plugins that work the siren (6LS) ----
HMODULE g_sirenPlugin = nullptr, g_keyPlugin = nullptr; // who sounds the siren, whose key is shared

int fGetLightBar(LpdfrEntity* car)
{
  Vehicle v;
  const int stage = lightbar::driven(&v);
  if (car)
    *car = lent(v);
  return stage;
}
int fSetLightBar(int stage)
{
  return lightbar::set(stage) ? 1 : 0; // the car's switches and the stage only, nothing waits: safe at once
}
void fTakeSiren(HMODULE plugin, int take)
{
  if (!plugin || (!take && plugin != g_sirenPlugin))
    return;
  g_sirenPlugin = take ? plugin : nullptr;
  lightbar::takeSiren(take != 0);
}
int fGetPromptKey()
{
  return input::promptKey();
}
void fShareKey(HMODULE plugin, int vk)
{
  if (!plugin || vk < 0 || vk > 255 || (!vk && plugin != g_keyPlugin))
    return;
  g_keyPlugin = vk ? plugin : nullptr;
  input::shareKey(vk);
}
int fIsMenuOpen()
{
  return ui::isOpen() ? 1 : 0;
}
void fCloseMenu()
{
  ui::close();
}
int fIsTyping()
{
  return input::typing() ? 1 : 0;
}
HMODULE g_screenPlugin = nullptr; // whose the screen and the buttons are
void fTakeScreen(HMODULE plugin, int take)
{
  if (!plugin || (!take && plugin != g_screenPlugin))
    return;
  g_screenPlugin = take ? plugin : nullptr;
  input::g_screenTaken = take != 0;
}
// ---- Who's with you, and your body camera ----
int fGetOfficers(LpdfrEntity* out, int cap)
{
  int n = 0;
  const auto add = [&](const Ped& p) {
    if (out && n < cap)
      out[n] = lent(p);
    ++n;
  };
  const Ped mine = partner::present() ? partner::ped() : Ped{};
  if (game::exists(mine))
    add(mine);
  for (const Ped& p : backup::officers())
    if (!(p == mine))
      add(p);
  return n;
}
HMODULE g_cameraPlugin = nullptr; // whose camera you wear
void fBodyCamera(HMODULE plugin, const LpdfrBodyCamera* c)
{
  if (!plugin || (!c && plugin != g_cameraPlugin) || (c && c->size < sizeof(LpdfrBodyCamera)))
    return;
  g_cameraPlugin = c ? plugin : nullptr;
  footage::Camera now;
  if (c)
  {
    now.there = c->on != 0;
    now.recording = c->on && c->recording;
    now.buffered = c->buffered > 0.f ? double(std::min(c->buffered, 120.f)) : 0.0; // (not a number: none)
    now.officers = c->officers > 0;
    now.officersRecording = c->officers > 1;
  }
  footage::camera(now);
}

const LpdfrApi kApi = {
    sizeof(LpdfrApi), LPDFR_API_VERSION,
    fModVersion, fIsOnDuty, fGetStatus, fGetCallsign, fGetDepartment, fGetDepartmentKey, fGetDistrict, fGetPatrolCar,
    fGetPartner, fIsAvailable,
    fNotify, fShowReport, fRadio, fLog,
    fIsStopped, fIsInCustody, fIsSuspect, fStopPed, fArrestPed, fReleasePed, fMarkSuspect, fSetPersonRecord,
    fAddCharge, fGetPersonName, fSetVehicleRecord,
    fStartPursuit, fIsPursuitActive, fIsInPursuit, fEndPursuit,
    fRequestBackup, fGetBackupCount,
    fRegisterCalloutsIni, fRegisterCallout, fRemoveCallout, fOfferCallout, fEndCallout, fGetCallout,
    fAddCalloutSuspect,
    fAddMenuItem, fRemoveMenuItem,
    fModelKey, fLocalPedModel,
    fSubscribe, fUnsubscribe,
    fSpawnPed, fSpawnVehicle, fTrack, fUntrack, fLocalVehicleModel,
    fGetPluginDir,
    fGetLightBar, fSetLightBar, fTakeSiren, fGetPromptKey, fShareKey, fIsMenuOpen, fCloseMenu,
    fIsTyping, fTakeScreen,
    fGetOfficers, fBodyCamera,
};

// ---- Plugins: the DLLs in mods\lpdfr\plugins\ ----
struct Plugin
{
  std::wstring file;  // "MyPlugin.dll"
  HMODULE module = nullptr;
  LpdfrPluginUnloadFn unload = nullptr;
  std::string name, version, author, description;
  std::string status; // "loaded", "off", or why not
};
std::vector<Plugin> g_plugins;
std::wstring g_pluginDir, g_copyDir;

bool isPlugin(HMODULE m)
{
  return m && (m == g_loading ||
               std::any_of(g_plugins.begin(), g_plugins.end(), [m](const Plugin& p) { return p.module == m; }));
}

// Everything a plugin registered or made goes: its scripts, events, menu rows, callouts, people and vehicles. TRUE when
// it had callouts.
bool forget(HMODULE m)
{
  scriptUnregister(m);
  fTakeSiren(m, 0);
  fShareKey(m, 0);
  fTakeScreen(m, 0);
  fBodyCamera(m, nullptr);
  for (const Sub& x : g_subs)
    if (x.plugin == m)
      dropSub(x.id);
  g_subs.erase(std::remove_if(g_subs.begin(), g_subs.end(), [m](const Sub& x) { return x.plugin == m; }), g_subs.end());
  g_rows.erase(std::remove_if(g_rows.begin(), g_rows.end(), [m](const MenuRow& r) { return r.plugin == m; }), g_rows.end());
  bool calls = false;
  for (Script& sc : g_scripts)
    if (!sc.removed && sc.plugin == m)
    {
      sc.removed = calls = true;
      callouts::removeById(sc.id);
    }
  for (const IniCall& c : g_iniCalls)
    if (c.plugin == m)
    {
      calls = true;
      callouts::removeById(c.id);
    }
  g_iniCalls.erase(std::remove_if(g_iniCalls.begin(), g_iniCalls.end(), [m](const IniCall& c) { return c.plugin == m; }),
                   g_iniCalls.end());
  cleanUp(m);
  return calls;
}

std::string narrow(const std::wstring& w)
{
  return core::toUtf8(w);
}

std::string lowerName(const std::wstring& w)
{
  std::string s = narrow(w);
  for (char& c : s)
    c = char(tolower(static_cast<unsigned char>(c)));
  return s;
}

// The plugins turned off in the menu: lpdfr.ini plugins_off=a.dll,b.dll
std::vector<std::string> offList()
{
  core::Ini ini;
  ini.load(core::iniPath());
  std::vector<std::string> out;
  std::string all = ini.get("plugins_off", "") + ",";
  size_t at = 0, comma;
  while ((comma = all.find(',', at)) != std::string::npos)
  {
    std::string n = all.substr(at, comma - at);
    if (!n.empty())
      out.push_back(n);
    at = comma + 1;
  }
  return out;
}

void saveOff(const std::string& file, bool off)
{
  std::vector<std::string> list = offList();
  list.erase(std::remove(list.begin(), list.end(), file), list.end());
  if (off)
    list.push_back(file);
  std::string joined;
  for (const std::string& n : list)
    joined += (joined.empty() ? "" : ",") + n;
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("plugins_off", joined);
  ini.save(core::iniPath());
}

// Loads one plugin from a fresh copy (so its own file is never locked: it can be replaced while the game runs, and
// the next load takes the new one) and calls its LpdfrPluginLoad.
void loadOne(Plugin& pl)
{
  pl.status.clear();
  const std::string fileName = narrow(pl.file);
  const std::wstring copy = g_copyDir + std::to_wstring(GetTickCount64()) + L"-" + pl.file;
  if (!CopyFileW((g_pluginDir + pl.file).c_str(), copy.c_str(), FALSE))
  {
    pl.status = core::fmt("couldn't copy it (Windows error %lu)", GetLastError());
    core::log("plugin %s: %s", fileName.c_str(), pl.status.c_str());
    return;
  }
  HMODULE m = LoadLibraryW(copy.c_str());
  if (!m)
  {
    const DWORD err = GetLastError();
    pl.status = err == ERROR_MOD_NOT_FOUND || err == ERROR_PROC_NOT_FOUND
                    ? core::fmt("needs something that isn't here (Windows error %lu): a newer ViceHook?", err)
                    : core::fmt("didn't load (Windows error %lu)", err);
    core::log("plugin %s: %s", fileName.c_str(), pl.status.c_str());
    return;
  }
  const auto load = reinterpret_cast<LpdfrPluginLoadFn>(GetProcAddress(m, "LpdfrPluginLoad"));
  pl.unload = reinterpret_cast<LpdfrPluginUnloadFn>(GetProcAddress(m, "LpdfrPluginUnload"));
  if (const auto about = reinterpret_cast<LpdfrPluginAboutFn>(GetProcAddress(m, "LpdfrPluginAbout")))
  {
    LpdfrPluginInfo info{};
    info.size = sizeof(info);
    about(&info);
    if (info.name && *info.name)
      pl.name = info.name;
    pl.version = str(info.version), pl.author = str(info.author), pl.description = str(info.description);
  }
  pl.module = m;
  g_loading = m;
  const bool ran = load && load(&kApi, m);
  g_loading = nullptr;
  if (!load)
    pl.status = "not an LPDFR plugin (no LpdfrPluginLoad)";
  else if (!ran)
    pl.status = "turned itself off";
  else
    pl.status = "loaded";
  if (pl.status != "loaded")
  {
    // Nothing of it runs: what it may have set up goes, and the copy is let go (nothing of it is running).
    forget(m);
    FreeLibrary(m);
    pl.module = nullptr;
    pl.unload = nullptr;
  }
  core::log("plugin %s (%s%s%s): %s", fileName.c_str(), pl.name.c_str(), pl.version.empty() ? "" : " ",
            pl.version.c_str(), pl.status.c_str());
}

// Takes everything of a plugin away: its call (ended), its own unload, its scripts, events, menu rows and callouts,
// and the people and vehicles it made. Its copy stays mapped (never FreeLibrary'd: ViceHook may still hold the fiber
// of a script that just ended); turning it on again loads a fresh copy. TRUE when it had callouts.
bool unloadOne(Plugin& pl, const char* why)
{
  if (!pl.module)
    return false;
  const HMODULE m = pl.module;
  {
    callouts::Info call;
    if (callouts::info(&call))
      for (const Script& sc : g_scripts)
        if (!sc.removed && sc.plugin == m && sc.id == call.id)
        {
          callouts::finish("Cancelled"); // its onEnded runs now, while it's all still there
          break;
        }
  }
  if (pl.unload)
    pl.unload();
  const bool calls = forget(m);
  core::log("plugin %s unloaded (%s)", narrow(pl.file).c_str(), why);
  pl.module = nullptr;
  pl.unload = nullptr;
  return calls;
}

void loadPlugins()
{
  g_pluginDir = core::dataDir() + L"plugins\\";
  CreateDirectoryW(g_pluginDir.c_str(), nullptr);
  wchar_t tmp[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, tmp);
  g_copyDir = std::wstring(tmp) + L"LPDFR\\";
  CreateDirectoryW(g_copyDir.c_str(), nullptr);
  g_copyDir += L"plugins\\";
  CreateDirectoryW(g_copyDir.c_str(), nullptr);
  {
    // Copies left from earlier loads (the ones still mapped can't be deleted, and that's fine).
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_copyDir + L"*.dll").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
      do
        DeleteFileW((g_copyDir + fd.cFileName).c_str());
      while (FindNextFileW(h, &fd));
      FindClose(h);
    }
  }
  std::vector<std::wstring> files;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((g_pluginDir + L"*.dll").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE)
  {
    do
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        files.push_back(fd.cFileName);
    while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  std::sort(files.begin(), files.end());
  const std::vector<std::string> off = offList();
  for (const std::wstring& f : files)
  {
    Plugin pl;
    pl.file = f;
    pl.name = narrow(f.substr(0, f.size() > 4 ? f.size() - 4 : f.size()));
    if (std::find(off.begin(), off.end(), lowerName(f)) != off.end())
    {
      pl.status = "off";
      core::log("plugin %s: off (turned off in the menu)", narrow(f).c_str());
    }
    else
      loadOne(pl);
    g_plugins.push_back(pl);
  }
  if (!files.empty())
    core::log("plugins: %d in mods\\lpdfr\\plugins, %d loaded", int(files.size()),
              int(std::count_if(g_plugins.begin(), g_plugins.end(), [](const Plugin& p) { return p.module != nullptr; })));
}

void setPluginOn(size_t i, bool on)
{
  if (i >= g_plugins.size())
    return;
  Plugin& pl = g_plugins[i];
  saveOff(lowerName(pl.file), !on);
  if (on && !pl.module)
  {
    loadOne(pl);
    core::notify(pl.module ? "%s is on." : "%s couldn't be turned on: %s.", pl.name.c_str(), pl.status.c_str());
  }
  else if (!on && pl.module)
  {
    // A call of LPDFR's own that the plugin had replaced comes back (loading ends a call in progress, so not then).
    if (unloadOne(pl, "turned off in the menu") && !callouts::active() && !callouts::pending())
      callouts::load();
    pl.status = "off";
    core::notify("%s is off. Everything it added has been removed.", pl.name.c_str());
  }
  else if (!on)
    pl.status = "off";
}

// ---- Requests over the event bus (Lua and JS mods; plugins may use them too) ----
// Where the value of KEY starts in a JSON text (npos: it isn't there). Only a key counts, not a text that reads the same.
size_t valueOf(const std::string& j, const std::string& key)
{
  for (size_t i = 0; i < j.size(); ++i)
  {
    if (j[i] != '"')
      continue;
    const size_t from = ++i;
    while (i < j.size() && j[i] != '"')
      i += j[i] == '\\' ? 2 : 1;
    if (i >= j.size())
      break;
    const size_t colon = j.find_first_not_of(" \t\r\n", i + 1);
    if (colon != std::string::npos && j[colon] == ':' && j.compare(from, i - from, key) == 0)
      return j.find_first_not_of(" \t\r\n", colon + 1);
  }
  return std::string::npos;
}

// The JSON string whose opening quote is at AT, as UTF-8.
std::string stringAt(const std::string& j, size_t at)
{
  std::string out;
  for (size_t i = at + 1; i < j.size() && j[i] != '"'; ++i)
  {
    if (j[i] != '\\' || i + 1 >= j.size())
    {
      out += j[i];
      continue;
    }
    const char e = j[++i];
    if (e == 'n' || e == 't' || e == 'r' || e == 'b' || e == 'f')
      out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : ' ';
    else if (e == 'u' && i + 4 < j.size())
    {
      unsigned long c = strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16);
      i += 4;
      if (c >= 0xD800 && c < 0xDC00 && i + 6 < j.size() && j[i + 1] == '\\' && j[i + 2] == 'u')
      {
        const unsigned long low = strtoul(j.substr(i + 3, 4).c_str(), nullptr, 16);
        if (low >= 0xDC00 && low < 0xE000)
          c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00), i += 6;
      }
      if (!c || (c >= 0xD800 && c < 0xE000))
        c = '?'; // half a pair, or a zero that would end the text
      if (c < 0x80)
        out += char(c);
      else if (c < 0x800)
        out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
      else if (c < 0x10000)
        out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
      else
        out += char(0xF0 | (c >> 18)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F)),
            out += char(0x80 | (c & 0x3F));
    }
    else
      out += e;
  }
  return out;
}

// A field of a request, as text ("" when it isn't there).
std::string field(const std::string& j, const char* key)
{
  const size_t at = valueOf(j, key);
  if (at == std::string::npos)
    return std::string();
  if (j[at] == '"')
    return stringAt(j, at);
  std::string v = j.substr(at, std::min(j.find_first_of(",}", at), j.size()) - at);
  while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r' || v.back() == '\n'))
    v.pop_back();
  return v == "null" ? std::string() : v;
}

struct Request
{
  std::string name, json;
};
std::vector<Request> g_requests;

void onRequest(const char* name, const char* json, void*)
{
  if (g_requests.size() < 64)
    g_requests.push_back({name ? name : "", json ? json : ""});
}

int backupType(const std::string& t)
{
  static const char* const k[] = {"code2", "code3", "swat", "air", "ems", "transport", "k9", "tow"};
  for (int i = 0; i < 8; ++i)
    if (t == k[i])
      return i;
  if (t == "patrol" || t.empty())
    return LPDFR_BACKUP_PATROL_CODE3;
  return atoi(t.c_str());
}

void handle(const Request& r)
{
  const std::string& j = r.json;
  Entity e{};
  const bool hasPed = parseEntity(field(j, "ped"), &e);
  if (r.name == "lpdfr.notify")
    fNotify(field(j, "text").c_str());
  else if (r.name == "lpdfr.radio")
    fRadio(field(j, "text").c_str());
  else if (r.name == "lpdfr.report")
    fShowReport(field(j, "tag").c_str(), field(j, "title").c_str(), field(j, "body").c_str(),
                uint32_t(strtoul(field(j, "accent").c_str(), nullptr, 0)));
  else if (r.name == "lpdfr.status.get")
    emit("lpdfr.status", statusJson());
  else if (r.name == "lpdfr.backup.request")
    fRequestBackup(backupType(field(j, "type")));
  else if (r.name == "lpdfr.ped.stop" && hasPed)
    fStopPed(lent(e));
  else if (r.name == "lpdfr.ped.arrest" && hasPed)
    fArrestPed(lent(e));
  else if (r.name == "lpdfr.ped.release" && hasPed)
    fReleasePed(lent(e), field(j, "cited") == "true" || field(j, "cited") == "1");
  else if (r.name == "lpdfr.ped.suspect" && hasPed)
    fMarkSuspect(lent(e), field(j, "suspect") != "false" && field(j, "suspect") != "0");
  else if (r.name == "lpdfr.ped.charge" && hasPed)
    fAddCharge(lent(e), field(j, "charge").c_str());
  else if (r.name == "lpdfr.pursuit.start" && hasPed)
    fStartPursuit(lent(e), field(j, "reason").c_str());
  else if (r.name == "lpdfr.pursuit.end")
    fEndPursuit(field(j, "outcome").c_str());
  else if (r.name == "lpdfr.callout.add_suspect" && hasPed)
    fAddCalloutSuspect(lent(e));
}

void subscribe()
{
  using Fn = int (*)(HMODULE, const char*, void (*)(const char*, const char*, void*), void*);
  const Fn sub = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "eventSubscribe"));
  if (!sub)
    return;
  for (const char* n : {"lpdfr.notify", "lpdfr.radio", "lpdfr.report", "lpdfr.status.get", "lpdfr.backup.request",
                        "lpdfr.ped.stop", "lpdfr.ped.arrest", "lpdfr.ped.release", "lpdfr.ped.suspect",
                        "lpdfr.ped.charge", "lpdfr.pursuit.start", "lpdfr.pursuit.end", "lpdfr.callout.add_suspect"})
    sub(g_module, n, onRequest, nullptr);
}

bool g_ready = false;
int g_lastStatus = -1;
bool g_wasOnDuty = false;
double g_nextPrune = 0;
bool g_gone = false; // a reload has taken this LPDFR apart; it's only still mapped until its threads end

// The table of another LPDFR in the process, or nullptr.
const LpdfrApi* otherTable(uint32_t version)
{
  static HMODULE s_found = nullptr;
  static bool s_asking = false; // two that are both gone would ask each other for ever
  if (s_asking)
    return nullptr;
  s_asking = true;
  auto ask = [version](HMODULE m) -> const LpdfrApi* {
    HMODULE held = nullptr; // held while it's asked: it may be on its way out as well
    if (!m || m == g_module ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(m), &held))
      return nullptr;
    const auto get = reinterpret_cast<LpdfrGetApiFn>(GetProcAddress(held, "LpdfrGetApi"));
    const LpdfrApi* table = get ? get(version) : nullptr;
    FreeLibrary(held);
    return table;
  };
  const LpdfrApi* table = ask(s_found);
  if (!table)
  {
    std::vector<HMODULE> all(2048);
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), all.data(), DWORD(all.size() * sizeof(HMODULE)), &bytes))
      bytes = 0;
    all.resize(std::min(all.size(), size_t(bytes / sizeof(HMODULE))));
    for (HMODULE m : all)
      if ((table = ask(m)) != nullptr)
      {
        s_found = m;
        break;
      }
  }
  s_asking = false;
  return table;
}
} // namespace

const LpdfrApi* table(uint32_t version)
{
  if (g_gone)
    return otherTable(version);
  return version <= LPDFR_API_VERSION ? &kApi : nullptr;
}

void bindScript()
{
  g_fiber = GetCurrentFiber();
}

std::string json(const std::string& s)
{
  std::string out = "\"";
  for (unsigned char c : s)
  {
    if (c == '"' || c == '\\')
      out += '\\', out += char(c);
    else if (c == '\n')
      out += "\\n";
    else if (c < 0x20)
      out += ' ';
    else
      out += char(c);
  }
  return out + "\"";
}

std::string entity(const Entity& e)
{
  return "\"" + game::ref(e) + "\"";
}

bool parseEntity(const std::string& text, Entity* out)
{
  LpdfrEntity e{};
  if (text.empty() || !lpdfrEntityParse(text.c_str(), &e))
    return false;
  *out = ent(e);
  return true;
}

void emit(const char* name, const std::string& j)
{
  using Fn = BOOL (*)(const char*, const char*);
  static Fn fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "eventEmit"));
  if (fn)
    fn(name, j.empty() ? "{}" : j.c_str());
}

void tick(double now)
{
  if (!g_ready)
  {
    g_ready = true;
    subscribe();
    core::log("plugin API %d ready (LpdfrGetApi; events on the bus as lpdfr.*)", LPDFR_API_VERSION);
    loadPlugins(); // on LPDFR's script: what they register takes effect at once
    emit("lpdfr.ready", core::fmt("{\"version\":%s,\"api\":%d}", json(MOD_VERSION).c_str(), LPDFR_API_VERSION));
  }
  // Requests over the bus, then what plugins' scripts asked for since the last frame.
  std::vector<Request> reqs;
  reqs.swap(g_requests);
  for (const Request& r : reqs)
    handle(r);
  std::vector<std::function<void()>> q;
  q.swap(g_queue);
  for (auto& fn : q)
    fn();

  const bool onDuty = duty::on();
  if (onDuty != g_wasOnDuty)
  {
    g_wasOnDuty = onDuty;
    if (onDuty)
      emit("lpdfr.duty.on", core::fmt("{\"department\":%s,\"department_key\":%s,\"callsign\":%s}",
                                      json(duty::department()).c_str(), json(duty::departmentKey()).c_str(),
                                      json(radio::callsign()).c_str()));
    else
      emit("lpdfr.duty.off", "{}");
  }
  const int s = status();
  if (s != g_lastStatus)
  {
    g_lastStatus = s;
    emit("lpdfr.status", statusJson());
  }

  // Plugins that were unloaded: their rows and calls go (their code is gone), and what they made.
  if (now >= g_nextPrune)
  {
    g_nextPrune = now + 1.0;
    if (g_sirenPlugin && !loaded(g_sirenPlugin))
      fTakeSiren(g_sirenPlugin, 0);
    if (g_keyPlugin && !loaded(g_keyPlugin))
      fShareKey(g_keyPlugin, 0);
    if (g_screenPlugin && !loaded(g_screenPlugin))
      fTakeScreen(g_screenPlugin, 0);
    if (g_cameraPlugin && !loaded(g_cameraPlugin))
      fBodyCamera(g_cameraPlugin, nullptr);
    for (size_t i = 0; i < g_made.size();)
      if (loaded(g_made[i].plugin))
        ++i;
      else
        cleanUp(g_made[i].plugin), i = 0; // (takes all of that plugin's out of the list)
    g_rows.erase(std::remove_if(g_rows.begin(), g_rows.end(),
                                [](const MenuRow& r) { return !alive(r.plugin, reinterpret_cast<const void*>(r.item.onSelect)); }),
                 g_rows.end());
    for (Script& sc : g_scripts)
      if (!sc.removed && !loaded(sc.plugin))
      {
        core::log("plugin API: the plugin of the call %s is gone; the call is removed", sc.id.c_str());
        sc.removed = true;
        callouts::removeById(sc.id);
      }
  }
}

void unloadPlugins()
{
  // Just before a reload unloads LPDFR: every plugin is taken away with all it added and made.
  for (Plugin& pl : g_plugins)
    unloadOne(pl, "reload");
  // (What .asi plugins had LPDFR make: nobody would remember it after the reload.)
  while (!g_made.empty())
    cleanUp(g_made.front().plugin);
  // What .asi plugins subscribed to by a prefix runs through LPDFR's code: it ends with it. They subscribe again on
  // the next lpdfr.ready.
  for (const std::unique_ptr<Filter>& f : g_filters)
    if (f->handler)
      dropSub(f->id);
  g_subs.clear();
  g_rows.clear();
  g_gone = true;
}

void addPluginRows(ui::Items& items)
{
  if (g_plugins.empty())
  {
    items.push_back(ui::info("No plugins", [] { return std::string(); },
                             "Put LPDFR plugins (.dll) in mods\\lpdfr\\plugins and reload (Insert)."));
    return;
  }
  for (size_t i = 0; i < g_plugins.size(); ++i)
  {
    const Plugin& pl = g_plugins[i];
    std::string desc = pl.description;
    if (!pl.author.empty())
      desc += (desc.empty() ? "By " : " By ") + pl.author + ".";
    desc += (desc.empty() ? "" : " ") + narrow(pl.file) + ". Select to turn it ";
    desc += pl.module ? "off: everything it added and made is removed." : "on.";
    if (!pl.module && pl.status != "off")
      desc = "Didn't load: " + pl.status + ". " + desc;
    const std::string label = pl.name + (pl.version.empty() ? "" : " " + pl.version);
    items.push_back(ui::colored(ui::action(label, desc, [i] {
                                  setPluginOn(i, !g_plugins[i].module);
                                }),
                                pl.module ? ui::kGreen : pl.status == "off" ? 0u : ui::kAmber));
    items.back().value = [i] {
      const Plugin& p = g_plugins[i];
      return std::string(p.module ? "ON" : p.status == "off" ? "OFF" : "ERROR");
    };
  }
}

int pluginCount()
{
  int n = 0;
  for (const Plugin& pl : g_plugins)
    n += pl.module ? 1 : 0;
  return n;
}

void addRows(ui::Items& items)
{
  bool header = false;
  const std::vector<MenuRow> rows = g_rows; // a plugin's visible() may add or remove rows
  for (const MenuRow& r : rows)
  {
    const LpdfrMenuItem it = r.item;
    const HMODULE plugin = r.plugin;
    if (!alive(plugin, reinterpret_cast<const void*>(it.onSelect)))
      continue;
    if (it.visible && alive(plugin, reinterpret_cast<const void*>(it.visible)) && !it.visible(it.ctx))
      continue;
    if (!header)
    {
      items.push_back(ui::section("Plugins"));
      header = true;
    }
    items.push_back(ui::action(r.label, r.description, [plugin, it] {
      if (alive(plugin, reinterpret_cast<const void*>(it.onSelect)))
        it.onSelect(it.ctx);
    }));
    if (it.value)
      items.back().value = [plugin, it] {
        char buf[64] = {};
        if (!alive(plugin, reinterpret_cast<const void*>(it.value)) || it.value(buf, int(sizeof(buf)), it.ctx) <= 0)
          return std::string();
        buf[sizeof(buf) - 1] = 0;
        return std::string(buf);
      };
  }
}

// ---- Plugin callouts ----
bool calloutCan(int i)
{
  const Script* s = script(i);
  if (!s)
    return false;
  if (!s->cb.canOffer)
    return loaded(s->plugin);
  if (!alive(s->plugin, reinterpret_cast<const void*>(s->cb.canOffer)))
    return false;
  return s->cb.canOffer(s->cb.ctx) != 0;
}

bool calloutPick(int i, Vector3* at, float* heading)
{
  const Script* s = script(i);
  if (!s || !alive(s->plugin, reinterpret_cast<const void*>(s->cb.pickScene)))
    return false;
  LpdfrVec3 v{0, 0, 0};
  float h = 0.f;
  if (!s->cb.pickScene(&v, &h, s->cb.ctx))
    return false;
  *at = game::vec(v.x, v.y, v.z);
  *heading = h;
  return true;
}

bool calloutApproach(int i)
{
  const Script* s = script(i);
  if (!s)
    return false;
  if (!s->cb.onApproach)
    return true; // nothing to make: the call is the scene itself
  if (!alive(s->plugin, reinterpret_cast<const void*>(s->cb.onApproach)))
    return false;
  const LpdfrCallout cb = s->cb; // the callback may register calls (g_scripts may move)
  return cb.onApproach(fillInfo(), cb.ctx) != 0;
}

void calloutEvent(int i, CalloutStep step)
{
  const Script* s = script(i);
  if (!s)
    return;
  const LpdfrCallout cb = s->cb;
  void (*fn)(const LpdfrCalloutInfo*, void*) =
      step == CalloutStep::Offered ? cb.onOffered : step == CalloutStep::Accepted ? cb.onAccepted : cb.onScene;
  if (alive(s->plugin, reinterpret_cast<const void*>(fn)))
    fn(fillInfo(), cb.ctx);
}

void calloutTick(int i)
{
  const Script* s = script(i);
  if (!s || !alive(s->plugin, reinterpret_cast<const void*>(s->cb.onTick)))
    return;
  const LpdfrCallout cb = s->cb;
  cb.onTick(fillInfo(), cb.ctx);
}

void calloutEnded(int i, const char* outcome)
{
  if (i < 0 || i >= int(g_scripts.size()))
    return;
  const Script& s = g_scripts[size_t(i)]; // even if removed meanwhile: it still has to clean up
  if (!alive(s.plugin, reinterpret_cast<const void*>(s.cb.onEnded)))
    return;
  const LpdfrCallout cb = s.cb;
  cb.onEnded(fillInfo(), outcome ? outcome : "Cancelled", cb.ctx);
}

bool calloutAutoEnd(int i)
{
  const Script* s = script(i);
  return !s || s->cb.autoEnd != 0;
}
} // namespace api

// The one export plugins look up: GetProcAddress(GetModuleHandleW(L"LPDFR.asi"), "LpdfrGetApi"). Just after a reload
// that finds the old LPDFR while its threads are still ending: it then answers with the new one's table.
extern "C" __declspec(dllexport) const LpdfrApi* LpdfrGetApi(uint32_t version)
{
  return api::table(version);
}
