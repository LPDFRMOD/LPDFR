// LPDFR plugin API for C++ (on top of lpdfr.h): strings as std::string, ViceHook's Entity in and out, callouts as
// classes, menu rows as lambdas. Header only. docs/SDK.md has the whole reference.
//
//   #include "lpdfr.hpp"
//
//   class BankRobbery : public lpdfr::Callout {
//     ...  // override onApproach (make the scene), onScene, onTick, onEnded
//   };
//
//   // A DLL in mods\lpdfr\plugins: LPDFR calls this once it's ready.
//   LPDFR_PLUGIN_EXPORT int LpdfrPluginLoad(const LpdfrApi*, HMODULE self)
//   {
//     lpdfr::registerCallout<BankRobbery>(self, "mymod_bank", "Bank robbery", "Alarm at the bank in {district}.");
//     lpdfr::addMenuItem(self, "My plugin: hello", "Says hello.", [] { lpdfr::notify("Hello!"); });
//     lpdfr::subscribe(self, "lpdfr.ped.arrested", [](const std::string& json) { /* ... */ });
//     return 1;
//   }
//
// This file is part of LPDFR (GPL-3.0). As an interface definition it may also be used under the MIT licence.
#pragma once

#include "lpdfr.h"

#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lpdfr
{
// ViceHook's Entity (types.h) and LPDFR's have the same layout: 16 bytes, two halves.
template <class E>
inline LpdfrEntity toLpdfr(const E& e)
{
  static_assert(sizeof(E) == sizeof(LpdfrEntity), "an entity of this game build is 16 bytes");
  LpdfrEntity out;
  memcpy(&out, &e, sizeof(out));
  return out;
}
template <class E>
inline E fromLpdfr(const LpdfrEntity& e)
{
  static_assert(sizeof(E) == sizeof(LpdfrEntity), "an entity of this game build is 16 bytes");
  E out;
  memcpy(&out, &e, sizeof(out));
  return out;
}

// The table, or nullptr while LPDFR isn't loaded. Every helper below does nothing (or returns 0 / "") then.
inline const LpdfrApi* api()
{
  return lpdfrApi();
}

inline bool loaded()
{
  return api() != nullptr;
}

namespace detail
{
inline std::string text(int (*fn)(char*, int))
{
  char buf[256];
  const int n = fn(buf, int(sizeof(buf)));
  if (n < int(sizeof(buf)))
    return std::string(buf, buf + (n > 0 ? n : 0));
  std::string big(size_t(n) + 1, '\0');
  fn(&big[0], n + 1);
  big.resize(size_t(n));
  return big;
}
} // namespace detail

// ---- LPDFR and the player ----
inline std::string modVersion()
{
  const LpdfrApi* a = api();
  return a ? a->modVersion() : "";
}
inline bool onDuty()
{
  const LpdfrApi* a = api();
  return a && a->isOnDuty();
}
inline int status()
{
  const LpdfrApi* a = api();
  return a ? a->getStatus() : LPDFR_STATUS_OFF_DUTY;
}
inline bool available()
{
  const LpdfrApi* a = api();
  return a && a->isAvailable();
}
inline std::string callsign()
{
  const LpdfrApi* a = api();
  return a ? detail::text(a->getCallsign) : "";
}
inline std::string department()
{
  const LpdfrApi* a = api();
  return a ? detail::text(a->getDepartment) : "";
}
inline std::string departmentKey()
{
  const LpdfrApi* a = api();
  return a ? detail::text(a->getDepartmentKey) : "";
}
inline std::string district(float x, float y, float z)
{
  const LpdfrApi* a = api();
  if (!a)
    return "";
  char buf[128];
  a->getDistrict(LpdfrVec3{x, y, z}, buf, int(sizeof(buf)));
  return buf;
}
template <class E>
inline E patrolCar()
{
  const LpdfrApi* a = api();
  return fromLpdfr<E>(a ? a->getPatrolCar() : LpdfrEntity{0, 0});
}
template <class E>
inline E partner()
{
  const LpdfrApi* a = api();
  return fromLpdfr<E>(a ? a->getPartner() : LpdfrEntity{0, 0});
}

// ---- On screen and on the radio ----
inline void notify(const std::string& text)
{
  if (const LpdfrApi* a = api())
    a->notify(text.c_str());
}
inline void report(const std::string& tag, const std::string& title, const std::vector<std::string>& lines,
                   uint32_t accent = 0)
{
  std::string body;
  for (const std::string& l : lines)
    body += (body.empty() ? "" : "\n") + l;
  if (const LpdfrApi* a = api())
    a->showReport(tag.c_str(), title.c_str(), body.c_str(), accent);
}
inline void radio(const std::string& text)
{
  if (const LpdfrApi* a = api())
    a->radio(text.c_str());
}
inline void log(HMODULE plugin, const std::string& text)
{
  if (const LpdfrApi* a = api())
    a->log(plugin, text.c_str());
}

// ---- People and vehicles (any 16-byte entity type: ViceHook's Ped / Vehicle) ----
template <class E> inline bool isStopped(const E& p) { const LpdfrApi* a = api(); return a && a->isStopped(toLpdfr(p)); }
template <class E> inline bool isInCustody(const E& p) { const LpdfrApi* a = api(); return a && a->isInCustody(toLpdfr(p)); }
template <class E> inline bool isSuspect(const E& p) { const LpdfrApi* a = api(); return a && a->isSuspect(toLpdfr(p)); }
template <class E> inline void stop(const E& p) { if (const LpdfrApi* a = api()) a->stopPed(toLpdfr(p)); }
template <class E> inline void arrest(const E& p) { if (const LpdfrApi* a = api()) a->arrestPed(toLpdfr(p)); }
template <class E> inline void release(const E& p, bool cited = false) { if (const LpdfrApi* a = api()) a->releasePed(toLpdfr(p), cited); }
template <class E> inline void markSuspect(const E& p, bool suspect = true) { if (const LpdfrApi* a = api()) a->markSuspect(toLpdfr(p), suspect); }
template <class E> inline void addCharge(const E& p, const std::string& charge) { if (const LpdfrApi* a = api()) a->addCharge(toLpdfr(p), charge.c_str()); }
template <class E> inline void setVehicleRecord(const E& v, bool stolen, bool contraband) { if (const LpdfrApi* a = api()) a->setVehicleRecord(toLpdfr(v), stolen, contraband); }

template <class E>
inline std::string personName(const E& p)
{
  const LpdfrApi* a = api();
  if (!a)
    return "";
  char buf[128];
  a->getPersonName(toLpdfr(p), buf, int(sizeof(buf)));
  return buf;
}

// A person's record; leave a field as it is to keep what LPDFR made up.
struct PersonRecord
{
  std::string firstName, lastName;
  bool setWarrant = false;
  std::string warrant; // with setWarrant: "" clears it
  float bloodAlcohol = -1.f;
  int armed = -1, attitude = -1, licence = -1;
};
template <class E>
inline void setPersonRecord(const E& p, const PersonRecord& r)
{
  const LpdfrApi* a = api();
  if (!a)
    return;
  LpdfrPersonRecord c{};
  c.size = sizeof(c);
  c.firstName = r.firstName.empty() ? nullptr : r.firstName.c_str();
  c.lastName = r.lastName.empty() ? nullptr : r.lastName.c_str();
  c.warrant = r.setWarrant ? r.warrant.c_str() : nullptr;
  c.bloodAlcohol = r.bloodAlcohol;
  c.armed = r.armed;
  c.attitude = r.attitude;
  c.licence = r.licence;
  a->setPersonRecord(toLpdfr(p), &c);
}

// ---- Pursuits and backup ----
template <class E>
inline void startPursuit(const E& suspect, const std::string& reason = "Fleeing suspect")
{
  if (const LpdfrApi* a = api())
    a->startPursuit(toLpdfr(suspect), reason.c_str());
}
inline bool pursuitActive()
{
  const LpdfrApi* a = api();
  return a && a->isPursuitActive();
}
template <class E> inline bool inPursuit(const E& p) { const LpdfrApi* a = api(); return a && a->isInPursuit(toLpdfr(p)); }
inline void endPursuit(const std::string& outcome)
{
  if (const LpdfrApi* a = api())
    a->endPursuit(outcome.c_str());
}
inline void requestBackup(int type)
{
  if (const LpdfrApi* a = api())
    a->requestBackup(type);
}
inline int backupCount()
{
  const LpdfrApi* a = api();
  return a ? a->getBackupCount() : 0;
}

// ---- Callouts ----
inline int registerCalloutsIni(const std::string& ini, const std::string& source)
{
  const LpdfrApi* a = api();
  return a ? a->registerCalloutsIni(ini.c_str(), source.c_str()) : 0;
}
inline bool offerCallout(const std::string& id, std::string* why = nullptr)
{
  const LpdfrApi* a = api();
  if (!a)
    return false;
  char buf[128] = {};
  const bool ok = a->offerCallout(id.c_str(), buf, int(sizeof(buf))) != 0;
  if (why)
    *why = buf;
  return ok;
}
inline void endCallout(const std::string& outcome = "Code 4")
{
  if (const LpdfrApi* a = api())
    a->endCallout(outcome.c_str());
}
template <class E>
inline bool addCalloutSuspect(const E& p)
{
  const LpdfrApi* a = api();
  return a && a->addCalloutSuspect(toLpdfr(p));
}

// A callout run by your code: derive from it and override what you need. One object is made per call (when the
// call is offered) and deleted when the call is over: after onEnded, once none of its methods is running any more, so
// a method may call endCallout() and go on.
class Callout
{
public:
  virtual ~Callout() = default;
  // Where it happens: return true with a spot to choose it yourself, false to let LPDFR pick a street spot.
  virtual bool pickScene(LpdfrVec3& at, float& heading) { (void)at, (void)heading; return false; }
  virtual void onOffered(const LpdfrCalloutInfo&) {}
  virtual void onAccepted(const LpdfrCalloutInfo&) {}
  // ~170 m away, the area loaded: make the scene, add the suspects (addCalloutSuspect). false: "Nothing found".
  virtual bool onApproach(const LpdfrCalloutInfo&) { return true; }
  virtual void onScene(const LpdfrCalloutInfo&) {}
  virtual void onTick(const LpdfrCalloutInfo&) {}
  // Over: delete or let go of what you made.
  virtual void onEnded(const LpdfrCalloutInfo&, const std::string& outcome) { (void)outcome; }
};

namespace detail
{
struct CalloutSlot
{
  std::function<std::unique_ptr<Callout>()> make;
  std::function<bool()> canOffer;
  std::unique_ptr<Callout> live;
  std::vector<std::unique_ptr<Callout>> over; // done, but maybe still in one of their methods
  int running = 0;
};
// While one of the callbacks runs. The last one out deletes the calls that are over.
struct Running
{
  CalloutSlot* s;
  explicit Running(void* ctx) : s(static_cast<CalloutSlot*>(ctx)) { ++s->running; }
  ~Running()
  {
    if (--s->running)
      return;
    std::vector<std::unique_ptr<Callout>> done;
    done.swap(s->over);
  }
  Running(const Running&) = delete;
  Running& operator=(const Running&) = delete;
};
inline std::vector<std::unique_ptr<CalloutSlot>>& slots()
{
  static std::vector<std::unique_ptr<CalloutSlot>> s;
  return s;
}
inline Callout* get(void* ctx)
{
  CalloutSlot* s = static_cast<CalloutSlot*>(ctx);
  if (!s->live)
    s->live = s->make();
  return s->live.get();
}
} // namespace detail

struct CalloutOptions
{
  std::string onSceneText;
  int code = 2;
  int weight = 6;
  bool autoEnd = true;
  std::function<bool()> canOffer; // empty: always
};

// Registers the callout class T (made with T() for each call). Call it again after every "lpdfr.ready".
template <class T>
inline bool registerCallout(HMODULE plugin, const std::string& id, const std::string& title, const std::string& details,
                            const CalloutOptions& o = CalloutOptions())
{
  const LpdfrApi* a = api();
  if (!a)
    return false;
  auto slot = std::unique_ptr<detail::CalloutSlot>(new detail::CalloutSlot);
  slot->make = [] { return std::unique_ptr<Callout>(new T()); };
  slot->canOffer = o.canOffer;
  LpdfrCallout c{};
  c.size = sizeof(c);
  c.id = id.c_str();
  c.title = title.c_str();
  c.details = details.c_str();
  c.onSceneText = o.onSceneText.c_str();
  c.code = o.code;
  c.weight = o.weight;
  c.autoEnd = o.autoEnd ? 1 : 0;
  c.ctx = slot.get();
  c.canOffer = [](void* ctx) -> int {
    detail::CalloutSlot* s = static_cast<detail::CalloutSlot*>(ctx);
    return !s->canOffer || s->canOffer() ? 1 : 0;
  };
  c.pickScene = [](LpdfrVec3* at, float* heading, void* ctx) -> int {
    detail::Running now(ctx);
    detail::CalloutSlot* s = now.s;
    if (s->live)
      s->over.push_back(std::move(s->live));
    s->live = s->make(); // a new call: a new object
    return s->live->pickScene(*at, *heading) ? 1 : 0;
  };
  c.onOffered = [](const LpdfrCalloutInfo* i, void* ctx) { detail::Running now(ctx); detail::get(ctx)->onOffered(*i); };
  c.onAccepted = [](const LpdfrCalloutInfo* i, void* ctx) { detail::Running now(ctx); detail::get(ctx)->onAccepted(*i); };
  c.onApproach = [](const LpdfrCalloutInfo* i, void* ctx) -> int {
    detail::Running now(ctx);
    return detail::get(ctx)->onApproach(*i) ? 1 : 0;
  };
  c.onScene = [](const LpdfrCalloutInfo* i, void* ctx) { detail::Running now(ctx); detail::get(ctx)->onScene(*i); };
  c.onTick = [](const LpdfrCalloutInfo* i, void* ctx) { detail::Running now(ctx); detail::get(ctx)->onTick(*i); };
  c.onEnded = [](const LpdfrCalloutInfo* i, const char* outcome, void* ctx) {
    detail::Running now(ctx);
    if (!now.s->live)
      return;
    now.s->over.push_back(std::move(now.s->live)); // not deleted here: this may be inside its own onTick
    Callout* const call = now.s->over.back().get();
    call->onEnded(*i, outcome ? outcome : "");
  };
  const bool ok = a->registerCallout(plugin, &c) != 0;
  if (ok)
    detail::slots().push_back(std::move(slot)); // kept for as long as the plugin is loaded
  return ok;
}

// ---- The police menu ----
struct MenuOptions
{
  std::function<std::string()> value;  // shown on the right
  std::function<bool()> visible;       // false hides the row
};

inline int addMenuItem(HMODULE plugin, const std::string& label, const std::string& description,
                       std::function<void()> onSelect, const MenuOptions& o = MenuOptions())
{
  const LpdfrApi* a = api();
  if (!a)
    return 0;
  struct Row
  {
    std::function<void()> select;
    MenuOptions o;
  };
  static std::vector<std::unique_ptr<Row>> rows;
  rows.push_back(std::unique_ptr<Row>(new Row{std::move(onSelect), o}));
  Row* r = rows.back().get();
  LpdfrMenuItem it{};
  it.size = sizeof(it);
  it.label = label.c_str();
  it.description = description.c_str();
  it.ctx = r;
  it.onSelect = [](void* ctx) { static_cast<Row*>(ctx)->select(); };
  if (o.value)
    it.value = [](char* buf, int cap, void* ctx) -> int {
      const std::string v = static_cast<Row*>(ctx)->o.value();
      if (cap <= 0)
        return 0;
      const size_t n = v.size() < size_t(cap - 1) ? v.size() : size_t(cap - 1);
      memcpy(buf, v.data(), n);
      buf[n] = 0;
      return int(n);
    };
  if (o.visible)
    it.visible = [](void* ctx) -> int { return static_cast<Row*>(ctx)->o.visible() ? 1 : 0; };
  return a->addMenuItem(plugin, &it);
}

inline void removeMenuItem(int id)
{
  if (const LpdfrApi* a = api())
    a->removeMenuItem(id);
}

// ---- People and vehicles you make: LPDFR removes them when your plugin is reloaded or turned off ----
// They wait a few frames: call them from your script or one of LPDFR's callbacks (onApproach...), not an event handler.
template <class E>
inline E spawnPed(HMODULE plugin, uint64_t model, float x, float y, float z, float heading = 0.f)
{
  const LpdfrApi* a = api();
  return fromLpdfr<E>(a ? a->spawnPed(plugin, model, LpdfrVec3{x, y, z}, heading) : LpdfrEntity{0, 0});
}
template <class E>
inline E spawnVehicle(HMODULE plugin, uint64_t model, float x, float y, float z, float heading = 0.f)
{
  const LpdfrApi* a = api();
  return fromLpdfr<E>(a ? a->spawnVehicle(plugin, model, LpdfrVec3{x, y, z}, heading) : LpdfrEntity{0, 0});
}
// Something you made another way: cleaned up with the rest.
template <class E> inline void track(HMODULE plugin, const E& e) { if (const LpdfrApi* a = api()) a->track(plugin, toLpdfr(e)); }
template <class E> inline void untrack(const E& e) { if (const LpdfrApi* a = api()) a->untrack(toLpdfr(e)); }
template <class E> inline bool valid(const E& e) { return lpdfrEntityValid(toLpdfr(e)) != 0; }
// The plugins folder (mods\lpdfr\plugins\): keep your settings there.
inline std::string pluginDir()
{
  const LpdfrApi* a = api();
  return a ? detail::text(a->getPluginDir) : "";
}

inline uint64_t localVehicleModel()
{
  const LpdfrApi* a = api();
  return a ? a->localVehicleModel() : 0;
}

// ---- The light bar, prompts and the menu (added after 0.9.6: they do nothing, or say "none", in an older LPDFR) ----
// The stage of the light bar of the emergency vehicle the player drives (LpdfrLights), -1 for none.
template <class E>
inline int lightBar(E* car)
{
  const LpdfrApi* a = api();
  LpdfrEntity e{0, 0};
  const int stage = LPDFR_HAS(a, getLightBar) ? a->getLightBar(&e) : -1;
  if (car)
    *car = fromLpdfr<E>(e);
  return stage;
}
inline int lightBar() { return lightBar<LpdfrEntity>(nullptr); }
inline bool setLightBar(int stage) { const LpdfrApi* a = api(); return LPDFR_HAS(a, setLightBar) && a->setLightBar(stage); }
inline void takeSiren(HMODULE plugin, bool take = true) { const LpdfrApi* a = api(); if (LPDFR_HAS(a, takeSiren)) a->takeSiren(plugin, take); }
inline int promptKey() { const LpdfrApi* a = api(); return LPDFR_HAS(a, getPromptKey) ? a->getPromptKey() : 0; }
inline void shareKey(HMODULE plugin, int vk) { const LpdfrApi* a = api(); if (LPDFR_HAS(a, shareKey)) a->shareKey(plugin, vk); }
inline bool menuOpen() { const LpdfrApi* a = api(); return LPDFR_HAS(a, isMenuOpen) && a->isMenuOpen(); }
inline void closeMenu() { const LpdfrApi* a = api(); if (LPDFR_HAS(a, closeMenu)) a->closeMenu(); }
inline bool typing() { const LpdfrApi* a = api(); return LPDFR_HAS(a, isTyping) && a->isTyping(); }
// FALSE: this LPDFR can't (added after 0.9.11); its screen stays up.
inline bool takeScreen(HMODULE plugin, bool take = true)
{
  const LpdfrApi* a = api();
  if (!LPDFR_HAS(a, takeScreen))
    return false;
  a->takeScreen(plugin, take);
  return true;
}
// The police officers working with the player, their partner first (added after 0.9.11: before that, only the partner).
template <class E> std::vector<E> officers()
{
  static_assert(sizeof(E) == sizeof(LpdfrEntity), "a ViceHook Ped, or an LpdfrEntity");
  std::vector<E> out;
  const LpdfrApi* a = api();
  if (LPDFR_HAS(a, getOfficers))
  {
    LpdfrEntity all[64];
    const int n = a->getOfficers(all, 64);
    out.resize(size_t(n < 0 ? 0 : n > 64 ? 64 : n));
    if (!out.empty())
      memcpy(static_cast<void*>(out.data()), all, out.size() * sizeof(E));
  }
  else if (a)
  {
    const LpdfrEntity p = a->getPartner();
    if (p.a || p.b)
    {
      out.resize(1);
      memcpy(static_cast<void*>(out.data()), &p, sizeof(E));
    }
  }
  return out;
}
// Your plugin is the player's body camera, and this is how it is now: what it records is evidence in career mode. FALSE:
// this LPDFR doesn't know body cameras (added after 0.9.11).
inline bool bodyCamera(HMODULE plugin, bool on, bool recording, float buffered = 30.f, int officers = 0)
{
  const LpdfrApi* a = api();
  if (!LPDFR_HAS(a, bodyCamera))
    return false;
  LpdfrBodyCamera c;
  c.size = sizeof(c), c.on = on, c.recording = recording, c.buffered = buffered, c.officers = officers;
  a->bodyCamera(plugin, &c);
  return true;
}

// ---- Events ----
// LPDFR's events ("lpdfr.ped.arrested", or "lpdfr.*" for every one that begins that way): fn gets the event's JSON at the start of the next frame.
inline int subscribe(HMODULE plugin, const std::string& event, std::function<void(const std::string& json)> fn)
{
  const LpdfrApi* a = api();
  if (!a)
    return 0;
  using Fn = std::function<void(const std::string&)>;
  static std::vector<std::unique_ptr<Fn>> handlers; // kept for as long as the plugin is loaded
  handlers.push_back(std::unique_ptr<Fn>(new Fn(std::move(fn))));
  return a->subscribe(plugin, event.c_str(),
                      [](const char*, const char* json, void* ctx) { (*static_cast<Fn*>(ctx))(json ? json : ""); },
                      handlers.back().get());
}

inline void unsubscribe(int id)
{
  if (const LpdfrApi* a = api())
    a->unsubscribe(id);
}

namespace detail
{
// Where the value of KEY starts in a JSON text (npos: it isn't there). Only a key counts, not a text that reads the same.
inline size_t valueOf(const std::string& j, const std::string& key)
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
inline std::string stringAt(const std::string& j, size_t at)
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
} // namespace detail

// A field of an event's JSON, as text ("" when it isn't there): good enough for LPDFR's flat events.
inline std::string field(const std::string& json, const std::string& key)
{
  const size_t at = detail::valueOf(json, key);
  if (at == std::string::npos)
    return "";
  if (json[at] == '"')
    return detail::stringAt(json, at);
  const size_t end = json.find_first_of(",}]", at);
  return json.substr(at, end == std::string::npos ? end : end - at);
}

// ---- Helpers ----
inline uint64_t modelKey(const std::string& name)
{
  const LpdfrApi* a = api();
  return a ? a->modelKey(name.c_str()) : 0;
}
inline uint64_t localPedModel()
{
  const LpdfrApi* a = api();
  return a ? a->localPedModel() : 0;
}
} // namespace lpdfr
