#pragma once
// LPDFR's plugin API (api.cpp): the table sdk/lpdfr/lpdfr.h describes, the events on ViceHook's bus, plugins' rows
// in the police menu and their own callouts.

#include "game.h"
#include "ui.h"

#include <string>

namespace api
{
// LPDFR's script calls this first thing: what runs on it may act at once, anything else is queued for it.
void bindScript();
// Every frame on LPDFR's script: queued plugin requests, status and duty events, plugins that went away.
void tick(double now);

// An event on ViceHook's bus ("lpdfr.<name>", JSON), for plugins and Lua and JS mods.
void emit(const char* name, const std::string& json);
std::string json(const std::string& text);   // a JSON string, quoted
std::string entity(const Entity& e);         // "AAAA:BBBB", quoted
bool parseEntity(const std::string& text, Entity* out);

// Plugins' rows in the police menu (under "Plugins"; nothing when none is registered).
void addRows(ui::Items& items);

// The plugins in mods\lpdfr\plugins (loaded on the first tick): each with its status, for Plugins in the police menu.
void addPluginRows(ui::Items& items);
int pluginCount();
// Just before a reload unloads LPDFR: each plugin's unload, its scripts and events end.
void unloadPlugins();

// Plugin callouts (callouts.cpp calls these with the index addScripted was given).
enum class CalloutStep
{
  Offered,
  Accepted,
  OnScene
};
bool calloutCan(int script);
bool calloutPick(int script, Vector3* at, float* heading);
bool calloutApproach(int script);
void calloutEvent(int script, CalloutStep step);
void calloutTick(int script);
void calloutEnded(int script, const char* outcome);
bool calloutAutoEnd(int script);
} // namespace api
