// An example LPDFR plugin: a DLL for mods\lpdfr\plugins. It adds:
//   - a callout of its own, "Wanted fugitive spotted": it makes the fugitive at the scene, gives them a name and a
//     warrant, and sometimes they run when you get there;
//   - a row in the police menu (under Plugins) that asks dispatch for that call, showing your status on the right;
//   - a report card whenever someone you arrested is booked.
// Build: ./build.sh (MinGW) next to this file, then put build\ExamplePlugin.dll in mods\lpdfr\plugins.
#include "natives.h" // ViceHook's SDK: main.h, types.h, the natives

#include "../../lpdfr.hpp"

#include <cstdlib>
#include <string>

static HMODULE g_self;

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
    lpdfr::log(g_self, "fugitive call over: " + outcome);
  }
};

// ---- What LPDFR calls ----
LPDFR_PLUGIN_EXPORT void LpdfrPluginAbout(LpdfrPluginInfo* out)
{
  out->name = "Example plugin";
  out->version = "1.0";
  out->author = "LPDFR";
  out->description = "A wanted fugitive call, a menu row and a card for every booking.";
}

LPDFR_PLUGIN_EXPORT int LpdfrPluginLoad(const LpdfrApi* api, HMODULE self)
{
  g_self = self;
  if (api->version < 1)
    return 0; // too old for what this plugin uses

  lpdfr::CalloutOptions o;
  o.onSceneText = "Find the man from the description and check his ID.";
  o.code = 2;
  o.weight = 6;
  lpdfr::registerCallout<WantedFugitive>(self, "example_fugitive", "Wanted fugitive spotted|Possible wanted person",
                                         "A caller recognised a man with a warrant in {district}.", o);

  lpdfr::MenuOptions m;
  m.visible = [] { return lpdfr::onDuty(); };
  m.value = [] {
    static const char* const k[] = {"off duty", "10-8", "10-6", "dispatched", "en route", "on scene", "10-11",
                                    "felony stop", "detained", "10-15", "pursuit", "10-99"};
    const int s = lpdfr::status();
    return std::string(s >= 0 && s < 12 ? k[s] : "?");
  };
  lpdfr::addMenuItem(self, "Example: ask for the fugitive call", "Dispatch sends you the example plugin's call.",
                     [] {
                       std::string why;
                       if (!lpdfr::offerCallout("example_fugitive", &why) && !why.empty())
                         lpdfr::notify("Example plugin: no call (" + why + ").");
                     },
                     m);

  // {"name":"Marcus Bell","charges":["..."],"how":"station"}
  lpdfr::subscribe(self, "lpdfr.ped.booked", [](const std::string& json) {
    lpdfr::report("Example", lpdfr::field(json, "name") + " booked", {"The example plugin heard about it."});
  });

  lpdfr::log(self, "loaded with LPDFR " + lpdfr::modVersion());
  return 1;
}

// Nothing to undo: LPDFR drops the callout, the menu row and the subscription itself. A plugin with its own
// keyboard handler or threads would stop them here.
LPDFR_PLUGIN_EXPORT void LpdfrPluginUnload() {}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
  return TRUE; // nothing here: LpdfrPluginLoad is where it starts
}
