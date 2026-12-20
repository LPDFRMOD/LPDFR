// An example LPDFR plugin (ViceHook plugin, C++). It adds:
//   - a callout of its own, "Wanted fugitive spotted": it makes the fugitive at the scene, gives them a name and a
//     warrant, and sometimes they run when you get there;
//   - a row in the police menu (under Plugins) that asks dispatch for that call, showing your status on the right;
//   - a report card whenever someone you arrested is booked.
// Build: ./build.sh (MinGW) next to this file. Put ExamplePlugin.asi in the mods folder with LPDFR.asi.
#include "natives.h" // ViceHook's SDK: main.h, types.h, the natives

#include "../../lpdfr.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

static HMODULE g_module;

// ---- The callout: one object per call ----
class WantedFugitive : public lpdfr::Callout
{
  Ped fugitive{};

public:
  // ~170 m away, the area loaded: make the fugitive at the scene.
  bool onApproach(const LpdfrCalloutInfo& call) override
  {
    uint64_t model = lpdfr::localPedModel(); // someone who looks like they're from around here
    if (!model)
      model = lpdfr::modelKey("a_m_y_downtown_01");
    Vector3 at{};
    at.x = call.scene.x + 2.f, at.y = call.scene.y, at.z = call.scene.z;
    if (!spawnPed(model, at, 0.f, &fugitive)) // waits a few frames: fine in LPDFR's callbacks
      return false;                           // "Nothing found"
    lpdfr::PersonRecord r;
    r.firstName = "Marcus";
    r.lastName = "Bell";
    r.setWarrant = true;
    r.warrant = "Parole violation";
    r.attitude = 1; // nervous
    lpdfr::setPersonRecord(fugitive, r);
    lpdfr::addCalloutSuspect(fugitive); // blipped; the call ends when he's arrested, escapes or dies
    TASK::TASK_WANDER_STANDARD(fugitive, 10.f, 0);
    return true;
  }

  void onScene(const LpdfrCalloutInfo&) override
  {
    lpdfr::radio("Be advised, the subject has a felony warrant for a parole violation.");
    if (rand() % 100 < 35)
      lpdfr::startPursuit(fugitive, "Wanted fugitive fled");
  }

  void onEnded(const LpdfrCalloutInfo&, const std::string& outcome) override
  {
    // LPDFR lets go of the suspects it was given; anything else you made, delete or release here.
    lpdfr::log(g_module, "fugitive call over: " + outcome);
  }
};

static void registerAll()
{
  lpdfr::CalloutOptions o;
  o.onSceneText = "Find the man from the description and check his ID.";
  o.code = 2;
  o.weight = 6;
  lpdfr::registerCallout<WantedFugitive>(g_module, "example_fugitive", "Wanted fugitive spotted|Possible wanted person",
                                         "A caller recognised a man with a warrant in {district}.", o);

  lpdfr::MenuOptions m;
  m.visible = [] { return lpdfr::onDuty(); };
  m.value = [] {
    static const char* const k[] = {"off duty", "10-8", "10-6", "dispatched", "en route", "on scene", "10-11",
                                    "felony stop", "detained", "10-15", "pursuit", "10-99"};
    const int s = lpdfr::status();
    return std::string(s >= 0 && s < 12 ? k[s] : "?");
  };
  lpdfr::addMenuItem(g_module, "Example: ask for the fugitive call", "Dispatch sends you the example plugin's call.",
                     [] {
                       std::string why;
                       if (!lpdfr::offerCallout("example_fugitive", &why) && !why.empty())
                         lpdfr::notify("Example plugin: no call (" + why + ").");
                     },
                     m);
  lpdfr::log(g_module, "registered with LPDFR " + lpdfr::modVersion());
}

// ---- LPDFR's events (ViceHook's event bus) ----
static void onEvent(const char* name, const char* json, void*)
{
  const std::string n = name ? name : "";
  if (n == "lpdfr.ready")
    registerAll(); // LPDFR (re)loaded: what was registered went with the old one
  else if (n == "lpdfr.ped.booked")
  {
    // {"name":"Marcus Bell","charges":["..."],"how":"station"}
    const std::string j = json ? json : "";
    const size_t a = j.find("\"name\":\"");
    const std::string who = a == std::string::npos ? "Someone" : j.substr(a + 8, j.find('"', a + 8) - (a + 8));
    lpdfr::report("Example", who + " booked", {"The example plugin heard about it."});
  }
}

static void scriptMain()
{
  using Sub = int (*)(HMODULE, const char*, VhEventHandler, void*);
  if (Sub sub = reinterpret_cast<Sub>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "eventSubscribe")))
  {
    sub(g_module, "lpdfr.ready", onEvent, nullptr);
    sub(g_module, "lpdfr.ped.booked", onEvent, nullptr);
  }
  if (lpdfr::loaded())
    registerAll(); // LPDFR loaded first: its "ready" is already gone
  for (;;)
    WAIT(0);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
  if (reason == DLL_PROCESS_ATTACH)
  {
    g_module = module;
    scriptRegister(module, scriptMain);
  }
  else if (reason == DLL_PROCESS_DETACH)
    scriptUnregister(module);
  return TRUE;
}
