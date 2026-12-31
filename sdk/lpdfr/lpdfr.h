/*
 * LPDFR plugin API (C). LPDFR.asi exports one function, LpdfrGetApi, that gives a table of everything a plugin can
 * ask of LPDFR or tell it to do. Include this header; nothing to link. C++ plugins can use lpdfr.hpp on top of it.
 *
 *   const LpdfrApi* api = lpdfrApi();            // NULL until LPDFR has loaded (see "Loading" below)
 *   if (api && api->isOnDuty())
 *     api->notify("Hello from my plugin.");
 *
 * Threads. Call it from your plugin's script (the fiber scriptRegister gave you), from a keyboard handler, or from a
 * callback LPDFR calls. ViceHook runs every plugin's script on the game's script thread, so no locking is needed.
 * Never from a thread of your own.
 *
 * Waiting. Nothing in the table waits, but spawnPed and spawnVehicle (a few frames). A call that changes the world (stop a ped, start a pursuit, send backup,
 * offer a callout...) is queued and done on LPDFR's own script within the frame (or at once, when you call it from
 * one of LPDFR's callbacks). Events tell you how it went.
 *
 * Events. LPDFR announces what happens (on duty, a stop, an arrest, a pursuit, every step of a callout...) on
 * ViceHook's event bus, which plugins, Lua and JS mods share: subscribe with ViceHook's eventSubscribe to
 * "lpdfr.<name>". docs/SDK.md lists every event and its JSON. Entities in JSON are "AAAAAAAAAAAAAAAA:BBBBBBBBBBBBB",
 * the two halves of the handle in hex (lpdfrEntityParse reads one).
 *
 * Plugins. An LPDFR plugin is a DLL in mods\lpdfr\plugins\. LPDFR loads every one once it's ready and calls its
 * LpdfrPluginLoad (below): register your callouts and menu rows there. For code of your own every frame, call
 * ViceHook's scriptRegister(self, main) in it: ViceHook runs that script and stops it (not the game) if it faults.
 * On a reload (Insert), or when the player turns your plugin off under Plugins in its menu, LPDFR cleans up after you:
 * your callout in progress ends, LpdfrPluginUnload is called, your scripts end, your events, menu rows and callouts
 * go, and the people and vehicles you made with spawnPed / spawnVehicle (or track()ed) are removed. A reload then
 * loads a fresh copy of your DLL (the file is never locked: you can replace it while the game runs).
 *
 * A ViceHook plugin (.asi in the mods folder) can use this API too: it loads in any order, so it gets the table when
 * LPDFR emits "lpdfr.ready" (and again after every one: a reload loads a new LPDFR). lpdfrApi() looks LPDFR up each
 * time it's called, so it's never stale: an old LPDFR still in memory after a reload answers with the new one's table,
 * or NULL until that is there.
 *
 * Versions. New functions are added at the end of the table and nothing is ever removed or changed, so
 * LPDFR_API_VERSION stays 1: whether the player's LPDFR has a newer function is told by the table's size, with
 * LPDFR_HAS(api, member) below. Ask for the version you were built with: NULL means this LPDFR can't give it. Structs
 * you pass in start with a size field: set it to sizeof the struct.
 *
 * This file is part of LPDFR (GPL-3.0). As an interface definition it may also be used under the MIT licence, so
 * plugins of any licence can include it.
 */
#ifndef LPDFR_H
#define LPDFR_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LPDFR_API_VERSION 1

/* An entity handle of this game build (16 bytes, the same layout as ViceHook's Entity / Ped / Vehicle). */
typedef struct LpdfrEntity
{
  uint64_t a, b;
} LpdfrEntity;

typedef struct LpdfrVec3
{
  float x, y, z;
} LpdfrVec3;

/* What the player is doing: what the status bar shows. */
enum LpdfrStatus
{
  LPDFR_STATUS_OFF_DUTY = 0,
  LPDFR_STATUS_PATROL = 1,       /* 10-8, available for calls */
  LPDFR_STATUS_BUSY = 2,         /* 10-6: told dispatch to hold their calls */
  LPDFR_STATUS_DISPATCHED = 3,   /* a call is being offered */
  LPDFR_STATUS_EN_ROUTE = 4,
  LPDFR_STATUS_ON_SCENE = 5,
  LPDFR_STATUS_TRAFFIC_STOP = 6, /* 10-11: a traffic stop */
  LPDFR_STATUS_FELONY_STOP = 7,  /* a high-risk stop */
  LPDFR_STATUS_DETAINED = 8,     /* someone detained on foot */
  LPDFR_STATUS_CUSTODY = 9,      /* 10-15: prisoners in custody */
  LPDFR_STATUS_PURSUIT = 10,
  LPDFR_STATUS_EMERGENCY = 11    /* 10-99: shots fired, until the player goes 10-8 */
};

enum LpdfrBackup
{
  LPDFR_BACKUP_PATROL_CODE2 = 0,
  LPDFR_BACKUP_PATROL_CODE3 = 1,
  LPDFR_BACKUP_SWAT = 2,
  LPDFR_BACKUP_AIR = 3,
  LPDFR_BACKUP_EMS = 4,
  LPDFR_BACKUP_TRANSPORT = 5,
  LPDFR_BACKUP_K9 = 6,
  LPDFR_BACKUP_TOW = 7 /* tows the vehicle the player is looking at */
};

/* The light bar's stages, as the game's siren button goes through them (getLightBar, setLightBar). */
enum LpdfrLights
{
  LPDFR_LIGHTS_OFF = 0,
  LPDFR_LIGHTS_ONLY = 1,
  LPDFR_LIGHTS_SIREN = 2
};

/* A callout's state, as LpdfrCalloutInfo gives it. */
enum LpdfrCalloutState
{
  LPDFR_CALLOUT_NONE = 0,
  LPDFR_CALLOUT_OFFERED = 1,
  LPDFR_CALLOUT_EN_ROUTE = 2,
  LPDFR_CALLOUT_ON_SCENE = 3
};

/* A person's record, as the player finds it when they run their ID. Fields left at their "unset" value keep what
 * LPDFR made up for that person. */
typedef struct LpdfrPersonRecord
{
  uint32_t size;          /* sizeof(LpdfrPersonRecord) */
  const char* firstName;  /* NULL: unset */
  const char* lastName;   /* NULL: unset */
  const char* warrant;    /* NULL: unset; "" no warrant; else what it's for ("Armed robbery") */
  float bloodAlcohol;     /* < 0: unset; 0.08 and over is over the limit */
  int armed;              /* -1: unset; 0 no; 1 carrying a gun */
  int attitude;           /* -1: unset; 0 calm, 1 nervous, 2 hostile */
  int licence;            /* -1: unset; 0 valid, 1 suspended, 2 expired, 3 none */
} LpdfrPersonRecord;

/* What the player is told about the call, filled by LPDFR for your callbacks and for getCallout. The strings are
 * valid until you return (or until the next getCallout). */
typedef struct LpdfrCalloutInfo
{
  uint32_t size;
  const char* id;
  const char* title;
  const char* details;
  int state;           /* LpdfrCalloutState */
  int code;            /* 2 or 3 */
  LpdfrVec3 scene;     /* where it is */
  float heading;       /* the road's heading there, degrees */
  int suspects;        /* how many suspects it has (yours, added with addCalloutSuspect) */
  int suspectsLeft;    /* not yet arrested, escaped, dead... */
} LpdfrCalloutInfo;

/* A callout of your own, run by your code. LPDFR deals with dispatch (it's offered with the others, by weight),
 * the radio, the status bar, the waypoint and blip, arriving on scene and closing the call; you make the scene and
 * say what happens. Every callback is optional and runs on LPDFR's script, where natives work and you may make
 * peds and vehicles (which waits a few frames). */
typedef struct LpdfrCallout
{
  uint32_t size;          /* sizeof(LpdfrCallout) */
  const char* id;         /* unique: "mymod_bank_robbery" */
  const char* title;      /* what dispatch calls it; variants with |: "Bank robbery|Robbery in progress" */
  const char* details;    /* what the caller reported; {district} {place} {direction} {distance} {callsign} filled */
  const char* onSceneText; /* shown on arrival (optional) */
  int code;               /* 2 (normal) or 3 (lights and siren) */
  int weight;             /* how often compared to the others (LPDFR's own are 2 to 12); 0: only when offered */
  int autoEnd;            /* 1: the call ends by itself once every suspect you added is dealt with */
  void* ctx;              /* handed back to every callback */

  /* May this call be offered now? 0: not now (dispatch tries another). */
  int (*canOffer)(void* ctx);
  /* Where it happens. Return 1 with a spot (and the heading of a road there, or 0) to choose it yourself; 0 lets
   * LPDFR pick a street spot the player's callout distance away. */
  int (*pickScene)(LpdfrVec3* at, float* heading, void* ctx);
  void (*onOffered)(const LpdfrCalloutInfo* call, void* ctx);
  void (*onAccepted)(const LpdfrCalloutInfo* call, void* ctx);
  /* The player is about 170 m away and the area is loaded: make your scene now (peds, cars, props) and add the
   * suspects. Return 0 if you couldn't: the call ends as "Nothing found". */
  int (*onApproach)(const LpdfrCalloutInfo* call, void* ctx);
  /* The player arrived (within 35 m of the scene or of the first suspect). */
  void (*onScene)(const LpdfrCalloutInfo* call, void* ctx);
  /* Every frame from onApproach until the call ends. */
  void (*onTick)(const LpdfrCalloutInfo* call, void* ctx);
  /* The call is over (also when it's declined, times out or LPDFR goes off duty): delete or release what you made.
   * outcome: "Suspect arrested", "Code 4", "Nothing found", "Cancelled", or the text given to endCallout. */
  void (*onEnded)(const LpdfrCalloutInfo* call, const char* outcome, void* ctx);
} LpdfrCallout;

/* A row of your own in the police menu, under "Plugins". */
typedef struct LpdfrMenuItem
{
  uint32_t size;            /* sizeof(LpdfrMenuItem) */
  const char* label;
  const char* description;  /* shown under the menu (optional) */
  void* ctx;
  void (*onSelect)(void* ctx);
  /* Optional: the value shown on the right ("ON", "3 units"); write up to cap bytes, return 0 for none. */
  int (*value)(char* buf, int cap, void* ctx);
  /* Optional: 0 hides the row now (e.g. only while on duty). */
  int (*visible)(void* ctx);
} LpdfrMenuItem;

/* A body camera, as it is now (bodyCamera). */
typedef struct LpdfrBodyCamera
{
  uint32_t size;    /* sizeof(LpdfrBodyCamera) */
  int on;           /* it's worn and switched on: 0, and nothing is expected of it */
  int recording;    /* right now */
  float buffered;   /* seconds it keeps from before it starts recording (30 on most real ones) */
  int officers;     /* the officers with the player wear one: 0 none, 1 they do, 2 and theirs are recording */
} LpdfrBodyCamera;

typedef struct LpdfrApi
{
  uint32_t size;    /* sizeof the table LPDFR has */
  uint32_t version; /* LPDFR_API_VERSION it implements */

  /* ---- LPDFR and the player ---- */
  const char* (*modVersion)(void); /* "0.9.12" */
  int (*isOnDuty)(void);
  int (*getStatus)(void);          /* LpdfrStatus */
  /* Strings: written to buf (cut to cap - 1 bytes, always ended); the return is the full length, 0 for none. */
  int (*getCallsign)(char* buf, int cap);   /* "1-Robert-27" */
  int (*getDepartment)(char* buf, int cap); /* "Lummox County Sheriff's Office" */
  int (*getDepartmentKey)(char* buf, int cap); /* "Lummox_Co__Sheriff" (stable, for code) */
  int (*getDistrict)(LpdfrVec3 at, char* buf, int cap); /* "Little Havana" */
  LpdfrEntity (*getPatrolCar)(void); /* {0,0}: none */
  LpdfrEntity (*getPartner)(void);   /* {0,0}: none */
  int (*isAvailable)(void); /* 10-8 with nothing on their hands: what dispatch waits for */

  /* ---- On screen and on the radio ---- */
  void (*notify)(const char* text);
  /* A report card (a K9 alert, a court result): tag ("K9"), title, body lines separated by \n, accent 0xRRGGBBAA. */
  void (*showReport)(const char* tag, const char* title, const char* body, uint32_t accent);
  /* Dispatch says it on the radio (spoken if voices are on, captioned). */
  void (*radio)(const char* text);
  /* A line in lpdfr.log, marked with your plugin's name. */
  void (*log)(HMODULE plugin, const char* text);

  /* ---- People and vehicles ---- */
  int (*isStopped)(LpdfrEntity ped);   /* stopped or detained by the player */
  int (*isInCustody)(LpdfrEntity ped); /* cuffed, the player's prisoner */
  int (*isSuspect)(LpdfrEntity ped);   /* someone LPDFR treats as a suspect */
  void (*stopPed)(LpdfrEntity ped);    /* detain someone on foot, or pull a driver over */
  /* Cuffed and in the player's custody. The player does it: on foot, at arm's length, and the person out of their
   * vehicle. Otherwise they're told what's missing and nobody is arrested. */
  void (*arrestPed)(LpdfrEntity ped);
  void (*releasePed)(LpdfrEntity ped, int cited);
  void (*markSuspect)(LpdfrEntity ped, int suspect); /* police backup and the partner treat them as a threat */
  void (*setPersonRecord)(LpdfrEntity ped, const LpdfrPersonRecord* record);
  void (*addCharge)(LpdfrEntity ped, const char* charge); /* added to what they're booked for */
  int (*getPersonName)(LpdfrEntity ped, char* buf, int cap);
  /* 1: it's so; 0: whatever LPDFR makes of the vehicle itself. */
  void (*setVehicleRecord)(LpdfrEntity vehicle, int stolen, int contraband);

  /* ---- Pursuits ---- */
  void (*startPursuit)(LpdfrEntity suspect, const char* reason); /* call again to add another suspect */
  int (*isPursuitActive)(void);
  int (*isInPursuit)(LpdfrEntity ped);
  void (*endPursuit)(const char* outcome);

  /* ---- Backup ---- */
  void (*requestBackup)(int type); /* LpdfrBackup */
  int (*getBackupCount)(void);     /* police units with the player (EMS not counted) */

  /* ---- Callouts ---- */
  /* Calls written in the callouts.ini format (docs/CALLOUTS.md): returns how many were added. They go when LPDFR
   * unloads your plugin or the player turns it off. */
  int (*registerCalloutsIni)(const char* ini, const char* source);
  /* A callout run by your code (LpdfrCallout): 1 when added. Registering the same id again replaces it. */
  int (*registerCallout)(HMODULE plugin, const LpdfrCallout* callout);
  void (*removeCallout)(const char* id);
  /* Dispatch offers that call now. From one of LPDFR's callbacks: 1 when offered, 0 with the reason in why (off duty,
   * busy, unknown id...). From your own script it's queued: 1, and lpdfr.callout.offered or .refused says how it went. */
  int (*offerCallout)(const char* id, char* why, int cap);
  void (*endCallout)(const char* outcome);
  /* The current call: 1 when there is one. Set out->size = sizeof(LpdfrCalloutInfo) first. Its strings stay valid
   * until the next getCallout. */
  int (*getCallout)(LpdfrCalloutInfo* out);
  /* Someone made for the call is one of its suspects: blipped, and the call knows when they're arrested, escape or
   * die. Works for any call in progress, LPDFR's own too. */
  int (*addCalloutSuspect)(LpdfrEntity ped);

  /* ---- The police menu ---- */
  int (*addMenuItem)(HMODULE plugin, const LpdfrMenuItem* item); /* an id over 0 */
  void (*removeMenuItem)(int id);

  /* ---- Helpers ---- */
  /* A model's 64-bit key from its name ("a_m_y_beach_01", "police4"), for ViceHook's spawnPed / spawnVehicle. */
  uint64_t (*modelKey)(const char* name);
  /* A ped model of the people around the player (0 when nobody is near): people you make look like the area's. */
  uint64_t (*localPedModel)(void);

  /* ---- Events ---- */
  /* LPDFR's events ("lpdfr.ped.arrested"; a * at the end takes every event that begins that way: "lpdfr.ped.*", or
   * "lpdfr.*" for all of them, requests from other mods included) for your handler, on ViceHook's event bus:
   * called at the start of the next frame on the script thread, with the JSON docs/SDK.md lists. A handler that
   * faults is dropped by ViceHook. LPDFR drops your subscriptions when it unloads your plugin. Returns an id over 0. */
  int (*subscribe)(HMODULE plugin, const char* event, void (*handler)(const char* name, const char* json, void* ctx),
                   void* ctx);
  void (*unsubscribe)(int id);

  /* ---- People and vehicles you make (LPDFR cleans them up) ---- */
  /* Made where you say, kept by the game, and removed by LPDFR when your plugin is reloaded or turned off. They wait
   * a few frames (the model loads): call them from your script or one of LPDFR's callbacks, not an event handler.
   * The heading is in degrees. {0,0} when the game couldn't make it. */
  LpdfrEntity (*spawnPed)(HMODULE plugin, uint64_t model, LpdfrVec3 at, float heading);
  LpdfrEntity (*spawnVehicle)(HMODULE plugin, uint64_t model, LpdfrVec3 at, float heading);
  /* Something you made another way (ViceHook's spawnPed, a native): removed with the rest. */
  void (*track)(HMODULE plugin, LpdfrEntity entity);
  /* No longer yours to clean up (you deleted it, or it's to stay in the world). */
  void (*untrack)(LpdfrEntity entity);
  /* A vehicle model of the traffic around the player (0 when there's none): cars you make look like the area's. */
  uint64_t (*localVehicleModel)(void);

  /* The plugins folder, mods\lpdfr\plugins\ (UTF-8, ending in a backslash): keep your settings there. Your DLL runs
   * from a copy elsewhere, so don't look next to it. */
  int (*getPluginDir)(char* buf, int cap);

  /* ---- Added after 0.9.6: check LPDFR_HAS(api, getLightBar) and so on before you call these ---- */

  /* The light bar of the emergency vehicle the player drives: its stage (LpdfrLights), -1 when they drive none or the
   * stages are off (lpdfr.ini lightbar=0). car (may be NULL) gets the vehicle. */
  int (*getLightBar)(LpdfrEntity* car);
  /* Puts it on a stage, at once: the lights go on or off, and the siren button goes on from there. 0 when they drive
   * none. Lights a plugin switched off stay off when the player gets out. */
  int (*setLightBar)(int stage);
  /* 1: your plugin sounds the siren. LPDFR keeps the game's own silent at every stage (the siren button still goes
   * through them: getLightBar tells you). 0 gives it back, as does unloading your plugin. One plugin at a time. */
  void (*takeSiren)(HMODULE plugin, int take);
  /* The key (a virtual-key code) that answers the Action prompt on screen now ("10-99? Call for help"), 0 with none. */
  int (*getPromptKey)(void);
  /* A key your plugin has the player hold (a horn), 0 for none: while it's shared, an LPDFR action on the same key is
   * done by a tap shorter than LPDFR_SHARED_TAP, as the key is let go. One plugin at a time; ends when it's unloaded. */
  void (*shareKey)(HMODULE plugin, int vk);
  /* The police menu: open now? And close it (from your row, to open a menu of your own). */
  int (*isMenuOpen)(void);
  void (*closeMenu)(void);
  /* A name or a plate is being typed on the MDT: keys of your own should do nothing until it's 0. The rest of the time
   * the MDT is open they work as always. */
  int (*isTyping)(void);
  /* 1: the screen and the buttons are your plugin's (a page or a close-up of its own). LPDFR draws nothing and does nothing
   * with a key or a pad button until you give it back with 0; its notices wait, an open police menu or MDT is closed and
   * doesn't come back by itself. Unloading your plugin gives it back too.
   * The game's own buttons are yours to block (blockGameInput). One plugin at a time. */
  void (*takeScreen)(HMODULE plugin, int take);
  /* The police officers working with the player: a partner first, then everybody a backup unit brought. Up to CAP of them
   * in OUT; returns how many there are. */
  int (*getOfficers)(LpdfrEntity* out, int cap);
  /* Your plugin is the player's body camera. Say so whenever something about it changes (every second is fine too), and
   * NULL when there is none any more; unloading your plugin does that. In career mode what it records is evidence: LPDFR
   * plays it back when somebody complains about the player, and shows it at the hearing. One plugin at a time. */
  void (*bodyCamera)(HMODULE plugin, const LpdfrBodyCamera* camera);
} LpdfrApi;

/* The LPDFR that is running has this function (MEMBER, of those added after 0.9.6). */
#define LPDFR_HAS(api, member) \
  ((api) && (api)->size >= offsetof(LpdfrApi, member) + sizeof((api)->member) && (api)->member)

#define LPDFR_SHARED_TAP 0.25 /* seconds */

typedef const LpdfrApi* (*LpdfrGetApiFn)(uint32_t version);

/* ---- An LPDFR plugin (a DLL in mods\lpdfr\plugins\) exports these ---- */
#ifdef __cplusplus
#define LPDFR_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define LPDFR_PLUGIN_EXPORT __declspec(dllexport)
#endif

/* What the Plugins page shows about it (optional: export LpdfrPluginAbout and fill it). */
typedef struct LpdfrPluginInfo
{
  uint32_t size; /* set by LPDFR */
  const char* name;
  const char* version;
  const char* author;
  const char* description;
} LpdfrPluginInfo;

/* Required. Called once, on LPDFR's script, when LPDFR is ready: register what you add. Return 1 to stay loaded, 0
 * if you can't run (LPDFR too old, say): you're unloaded and the Plugins page says so. */
typedef int (*LpdfrPluginLoadFn)(const LpdfrApi* api, HMODULE self);
/* Optional. Called before a reload unloads you: undo what LPDFR can't (keyboard handlers, threads of your own). */
typedef void (*LpdfrPluginUnloadFn)(void);
/* Optional. */
typedef void (*LpdfrPluginAboutFn)(LpdfrPluginInfo* out);

/* The table, or NULL while LPDFR isn't loaded (or is older than the version asked for). Cheap: call it whenever. */
static inline const LpdfrApi* lpdfrApi(void)
{
  HMODULE m = GetModuleHandleW(L"LPDFR.asi");
  if (!m)
    return NULL;
  LpdfrGetApiFn get = (LpdfrGetApiFn)(void*)GetProcAddress(m, "LpdfrGetApi");
  return get ? get(LPDFR_API_VERSION) : NULL;
}

static inline int lpdfrEntityValid(LpdfrEntity e)
{
  return e.a != 0 || e.b != 0;
}

/* Reads an entity as LPDFR writes it in events ("AAAAAAAAAAAAAAAA:BBBBBBBBBBBBB"): 0 if it isn't one. */
static inline int lpdfrEntityParse(const char* text, LpdfrEntity* out)
{
  uint64_t v[2] = {0, 0};
  int part = 0, digits = 0;
  if (!text)
    return 0;
  for (; *text && *text != '"'; ++text)
  {
    char c = *text;
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (c == ':' && part == 0 && digits)
    {
      part = 1, digits = 0;
      continue;
    }
    if (d < 0 || ++digits > 16)
      return 0;
    v[part] = v[part] << 4 | (uint64_t)d;
  }
  if (part != 1 || !digits)
    return 0;
  out->a = v[0], out->b = v[1];
  return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* LPDFR_H */
