// LPDFR Bodycam: an Axon-style body camera stamp in the top right corner while you're on duty and on foot.
// Auto mode works like the real thing: the camera buffers on patrol and starts recording when something happens
// (en route to a call, on scene, a stop, someone detained or in custody, a pursuit, a 10-99), and keeps recording
// for 30 seconds after you're back 10-8. The police menu (under Plugins) switches it between Auto, Always and Off,
// and whether it shows in vehicles too; both are kept in mods\lpdfr\plugins\Bodycam.ini.
// Build: ./build.sh next to this file, then put build\Bodycam.dll in mods\lpdfr\plugins.
#include "natives.h" // ViceHook's SDK: main.h (drawText, drawRect, scriptRegister), the natives

#include "../../lpdfr.hpp"

#include <cstdio>
#include <ctime>
#include <string>

static HMODULE g_self;

enum Mode
{
  kAuto,
  kAlways,
  kOff
};
static int g_mode = kAuto;
static bool g_inVehicles = false;

// ---- Settings: a small file in the plugins folder ----
static std::wstring settingsPath()
{
  const std::string dir = lpdfr::pluginDir() + "Bodycam.ini";
  std::wstring w(dir.size(), L'\0');
  w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, dir.c_str(), int(dir.size()), &w[0], int(w.size()))));
  return w;
}

static void loadSettings()
{
  FILE* f = _wfopen(settingsPath().c_str(), L"r");
  if (!f)
    return;
  char line[128];
  while (fgets(line, sizeof(line), f))
  {
    int v = 0;
    if (sscanf(line, "mode=%d", &v) == 1 && v >= kAuto && v <= kOff)
      g_mode = v;
    else if (sscanf(line, "in_vehicles=%d", &v) == 1)
      g_inVehicles = v != 0;
  }
  fclose(f);
}

static void saveSettings()
{
  if (FILE* f = _wfopen(settingsPath().c_str(), L"w"))
  {
    fprintf(f, "# LPDFR Bodycam. mode: 0 auto, 1 always recording, 2 off\nmode=%d\nin_vehicles=%d\n", g_mode,
            g_inVehicles ? 1 : 0);
    fclose(f);
  }
}

// ---- When it records ----
static bool busyStatus(int s)
{
  switch (s)
  {
  case LPDFR_STATUS_EN_ROUTE:
  case LPDFR_STATUS_ON_SCENE:
  case LPDFR_STATUS_TRAFFIC_STOP:
  case LPDFR_STATUS_FELONY_STOP:
  case LPDFR_STATUS_DETAINED:
  case LPDFR_STATUS_CUSTODY:
  case LPDFR_STATUS_PURSUIT:
  case LPDFR_STATUS_EMERGENCY:
    return true;
  default:
    return false;
  }
}

// A serial number of its own for each unit (the camera's "X6" serial), from the callsign.
static std::string serialFor(const std::string& callsign)
{
  uint32_t h = 2166136261u;
  for (char c : callsign)
    h = (h ^ uint8_t(c)) * 16777619u;
  char buf[16];
  snprintf(buf, sizeof(buf), "X6%08X", h);
  return buf;
}

// White text with a dark edge, as body camera stamps are burnt in.
static void stamp(const std::string& text, float x, float y, float size, uint32_t rgba)
{
  const float d = 0.0012f;
  for (int i = 0; i < 4; ++i)
    drawTextFont(text.c_str(), x + (i % 2 ? d : -d), y + (i < 2 ? d : -d), size, 0x000000C0, 0, 2);
  drawTextFont(text.c_str(), x, y, size, rgba, 0, 2); // left-aligned, Bahnschrift
}

static void scriptMain()
{
  double recordUntil = 0;
  for (;;)
  {
    WAIT(0);
    const LpdfrApi* api = lpdfr::api();
    if (!api || g_mode == kOff || !api->isOnDuty())
      continue;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!g_inVehicles && PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE))
      continue;

    const double now = double(GetTickCount64()) / 1000.0;
    if (busyStatus(api->getStatus()))
      recordUntil = now + 30.0; // and 30 seconds after it's over
    const bool recording = g_mode == kAlways || now < recordUntil;

    // The real clock: a recording's time stamp is when it was filmed.
    SYSTEMTIME t;
    GetLocalTime(&t);
    TIME_ZONE_INFORMATION tz;
    const DWORD tzKind = GetTimeZoneInformation(&tz);
    const long bias = -(tz.Bias + (tzKind == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightBias : 0)); // minutes from UTC
    char when[64];
    snprintf(when, sizeof(when), "%04d-%02d-%02d  T%02d:%02d:%02d %c%02ld%02ld", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond, bias < 0 ? '-' : '+', labs(bias) / 60, labs(bias) % 60);

    const std::string callsign = lpdfr::callsign();
    // Top right, on a fixed left edge (wide enough for "Vice City Police Department"), clear of LPDFR's status bar
    // in the middle and its notices below.
    const float x = 0.765f, y = 0.012f, size = 0.0175f, line = 0.022f;
    // Line 1: a blinking red dot and REC, or BUFFERING; then the camera.
    const float dot = size * 0.5f, dotW = dot * 9.f / 16.f; // a square on a 16:9 screen
    if (recording && (GetTickCount64() / 500) % 2 == 0)
      drawRect(x, y + size * 0.32f, dotW, dot, 0xFF2020FF);
    stamp(std::string(recording ? "REC" : "BUFFERING") + "   AXON BODY 3", x + dotW + 0.005f, y, size, 0xFFFFFFFF);
    stamp(when, x, y + line, size, 0xFFFFFFFF);
    stamp(serialFor(callsign) + "   " + callsign + "   " + lpdfr::department(), x, y + 2 * line, size * 0.9f,
          0xFFFFFFD8);
  }
}

// ---- What LPDFR calls ----
LPDFR_PLUGIN_EXPORT void LpdfrPluginAbout(LpdfrPluginInfo* out)
{
  out->name = "Bodycam";
  out->version = "1.0";
  out->author = "LPDFR";
  out->description = "An Axon-style body camera stamp that starts recording when something happens.";
}

LPDFR_PLUGIN_EXPORT int LpdfrPluginLoad(const LpdfrApi* api, HMODULE self)
{
  g_self = self;
  if (api->version < 1 || api->size < offsetof(LpdfrApi, getPluginDir) + sizeof(void*))
    return 0; // an LPDFR without what this needs
  loadSettings();

  lpdfr::MenuOptions mode;
  mode.value = [] {
    static const char* const k[] = {"AUTO", "ALWAYS", "OFF"};
    return std::string(k[g_mode]);
  };
  lpdfr::addMenuItem(self, "Bodycam", "Auto: buffers on patrol, records calls, stops, pursuits and custody. Always: "
                                      "records the whole shift. Off: no camera.",
                     [] {
                       g_mode = (g_mode + 1) % 3;
                       saveSettings();
                     },
                     mode);

  lpdfr::MenuOptions veh;
  veh.value = [] { return std::string(g_inVehicles ? "ON" : "OFF"); };
  veh.visible = [] { return g_mode != kOff; };
  lpdfr::addMenuItem(self, "Bodycam in vehicles", "Show the camera stamp while you drive too (off: on foot only).",
                     [] {
                       g_inVehicles = !g_inVehicles;
                       saveSettings();
                     },
                     veh);

  scriptRegister(self, scriptMain); // ViceHook runs it; LPDFR ends it when the plugin goes
  return 1;
}

LPDFR_PLUGIN_EXPORT void LpdfrPluginUnload()
{
  saveSettings();
}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
  return TRUE;
}
