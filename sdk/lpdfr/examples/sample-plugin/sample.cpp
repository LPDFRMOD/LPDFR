// LPDFR sample plugin: armed robberies. A DLL for mods\lpdfr\plugins. It shows every part of the SDK:
//   - a callout run by its own code: a getaway car with two armed robbers waits at the scene and takes off when
//     the player gets there (a pursuit LPDFR runs); the call ends by itself once both are dealt with;
//   - people and vehicles made with LPDFR's spawnPed / spawnVehicle, which LPDFR removes when the plugin is
//     reloaded or turned off in Settings > Plugins (nothing is left behind);
//   - two rows in the police menu: a switch for its calls, and "send me one now";
//   - a script of its own (ViceHook's scriptRegister) that draws how many robbers are left while the call is on;
//   - an event: a report card when a robber's court case is decided.
// Build: ./build.sh next to this file, then put build\SamplePlugin.dll in mods\lpdfr\plugins.
#include "natives.h" // ViceHook's SDK: main.h, types.h, the natives

#include "../../lpdfr.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

static HMODULE g_self;
static bool g_callsOn = true;        // the menu switch
static const char* const kId = "sample_armed_robbery";
static std::vector<std::string> g_robbers; // names of the robbers of calls this session (for the court event)

class ArmedRobbery : public lpdfr::Callout
{
  Vehicle car{};
  Ped driver{}, passenger{};

public:
  // ~170 m away: the getaway car at the scene, a robber at the wheel, one beside him.
  bool onApproach(const LpdfrCalloutInfo& call) override
  {
    uint64_t carModel = lpdfr::localVehicleModel();
    if (!carModel)
      carModel = lpdfr::modelKey("sentinel");
    car = lpdfr::spawnVehicle<Vehicle>(g_self, carModel, call.scene.x, call.scene.y, call.scene.z + 0.5f, call.heading);
    if (!lpdfr::valid(car))
      return false; // "Nothing found"
    Ped* seats[] = {&driver, &passenger};
    const char* first[] = {"Dante", "Ricky"};
    const char* last[] = {"Molina", "Shaw"};
    for (int i = 0; i < 2; ++i)
    {
      uint64_t m = lpdfr::localPedModel();
      if (!m)
        m = lpdfr::modelKey("a_m_y_downtown_01");
      Ped p = lpdfr::spawnPed<Ped>(g_self, m, call.scene.x + 2.f, call.scene.y + 2.f * i, call.scene.z, 0.f);
      if (!lpdfr::valid(p))
        return false; // LPDFR removes the car (and the first robber) itself when the call ends
      PED::SET_PED_INTO_VEHICLE(p, car, i == 0 ? -1 : 0);
      lpdfr::PersonRecord r;
      r.firstName = first[i];
      r.lastName = last[i];
      r.armed = 1;    // a pat-down finds the gun
      r.attitude = 2; // hostile
      lpdfr::setPersonRecord(p, r);
      lpdfr::addCalloutSuspect(p);
      const std::string name = std::string(first[i]) + " " + last[i];
      if (std::find(g_robbers.begin(), g_robbers.end(), name) == g_robbers.end())
        g_robbers.push_back(name);
      *seats[i] = p;
    }
    lpdfr::setVehicleRecord(car, true, true); // stolen, and the loot is in it
    return true;
  }

  void onScene(const LpdfrCalloutInfo&) override
  {
    lpdfr::radio("All units, the robbery suspects are fleeing in a stolen vehicle. Suspects are armed.");
    lpdfr::startPursuit(driver, "Armed robbery");
    lpdfr::startPursuit(passenger, "Armed robbery");
  }

  void onEnded(const LpdfrCalloutInfo&, const std::string& outcome) override
  {
    // Nothing to delete here: LPDFR lets go of the suspects when the call ends, and everything made with spawnPed /
    // spawnVehicle (the car, the robbers) is removed when the plugin is reloaded or turned off.
    lpdfr::log(g_self, "robbery over: " + outcome);
  }
};

// ---- A script of its own: while the call is on scene, how many robbers are left (top right) ----
static void scriptMain()
{
  for (;;)
  {
    if (const LpdfrApi* api = lpdfr::api())
    {
      LpdfrCalloutInfo call{};
      call.size = sizeof(call);
      if (api->getCallout(&call) && call.id && std::string(call.id) == kId && call.state == LPDFR_CALLOUT_ON_SCENE)
      {
        char line[64];
        snprintf(line, sizeof(line), "Robbery suspects left: %d", call.suspectsLeft);
        drawText(line, 0.985f, 0.09f, 0.022f, 0xFFC43DFF, 2); // right-aligned, amber
      }
    }
    WAIT(0);
  }
}

// ---- What LPDFR calls ----
LPDFR_PLUGIN_EXPORT void LpdfrPluginAbout(LpdfrPluginInfo* out)
{
  out->name = "Sample: Armed robberies";
  out->version = "1.0";
  out->author = "LPDFR";
  out->description = "Robbers in a getaway car who run when you arrive. The SDK's sample plugin.";
}

LPDFR_PLUGIN_EXPORT int LpdfrPluginLoad(const LpdfrApi* api, HMODULE self)
{
  g_self = self;
  if (api->version < 1)
    return 0;

  lpdfr::CalloutOptions o;
  o.onSceneText = "Stop the getaway car. The suspects are armed.";
  o.code = 3;
  o.weight = 5;
  o.autoEnd = true;
  o.canOffer = [] { return g_callsOn; };
  lpdfr::registerCallout<ArmedRobbery>(self, kId, "Armed robbery in progress|Robbery, suspects armed",
                                       "A caller reports two armed men robbing a store in {district}. They have a car "
                                       "waiting.",
                                       o);

  lpdfr::MenuOptions sw;
  sw.value = [] { return std::string(g_callsOn ? "ON" : "OFF"); };
  lpdfr::addMenuItem(self, "Sample: robbery calls", "Whether dispatch sends the sample plugin's robbery calls.",
                     [] { g_callsOn = !g_callsOn; }, sw);

  lpdfr::MenuOptions now;
  now.visible = [] { return lpdfr::onDuty() && g_callsOn; };
  lpdfr::addMenuItem(self, "Sample: send me a robbery call", "Dispatch sends you an armed robbery now.", [] {
    std::string why;
    if (!lpdfr::offerCallout(kId, &why) && !why.empty())
      lpdfr::notify("No robbery call: " + why + ".");
  }, now);

  // {"name","outcome","detail"}: a card when one of our robbers is sentenced.
  lpdfr::subscribe(self, "lpdfr.court.verdict", [](const std::string& json) {
    const std::string name = lpdfr::field(json, "name");
    for (const std::string& r : g_robbers)
      if (r == name)
        lpdfr::report("Sample", name, {"The robbery case is closed.", lpdfr::field(json, "outcome") + "."});
  });

  scriptRegister(self, scriptMain); // ViceHook runs it; LPDFR ends it when the plugin goes
  lpdfr::log(self, "loaded with LPDFR " + lpdfr::modVersion());
  return 1;
}

LPDFR_PLUGIN_EXPORT void LpdfrPluginUnload()
{
  // LPDFR ends the script and removes the callout, the menu rows, the event and the robbers and car itself.
}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
  return TRUE;
}
