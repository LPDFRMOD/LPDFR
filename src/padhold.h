#pragma once

// The game's own actions on the d-pad, A (cross) and B (circle), by the names the game's control file has them under, and
// how long a button LPDFR used stays kept from the game. Nothing of the game in here: input.cpp switches them off.
//
// ViceHook keeps those buttons from the game on pads the launcher reads through XInput or SDL 3. A PlayStation pad the
// launcher reads by itself (VODKA's and larp's "Native") gets past it: circle in the menu threw a punch, up took out the
// phone. The game's table of buttons isn't in its files in a form we can read, so the lists are the ones found in game.

#include <cstdint>

namespace padhold
{
constexpr uint32_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kDpad = 0x000F, kA = 0x1000, kB = 0x2000;
constexpr uint32_t kAll = kDpad | kA | kB;
constexpr uint32_t kShoulders = 0x0100 | 0x0200; // LB and RB (L1 and R1): they flip the menu's pages

enum class When
{
  Always, // with the modifier (LT) held too
  Menu,   // only with a menu of LPDFR's open: it may sit on another button as well, which you need while you aim
  Watch   // never switched off; the log says when one goes down together with a button that's LPDFR's at that moment
};

struct GameAction
{
  uint32_t buttons;
  const char* name;
  When when;
};

constexpr GameAction kActions[] = {
    // D-pad
    {kDpad, "INPUT_PHONE", When::Always},
    {kDpad, "INPUT_SELECT_RADAR_MODE", When::Always},
    {kDpad, "INPUT_REVEAL_HUD", When::Always},
    {kDpad, "INPUT_PLAYER_MENU", When::Always},
    {kDpad, "INPUT_SWITCH_CHARACTER", When::Always},
    {kDpad, "INPUT_SHOW_SWITCH_CHARACTER", When::Always},
    {kDpad, "INPUT_VEH_OPEN_VEHICLE_MENU", When::Always},
    {kDpad, "INPUT_INTERACT_OPTION1", When::Always},
    {kDpad, "INPUT_INTERACT_OPTION2", When::Always},
    {kDpad, "INPUT_FEED_INTERACT", When::Always},
    {kDpad, "INPUT_SCRIPT_PAD_UP", When::Always},
    {kDpad, "INPUT_SCRIPT_PAD_DOWN", When::Always},
    {kDpad, "INPUT_SCRIPT_PAD_LEFT", When::Always},
    {kDpad, "INPUT_SCRIPT_PAD_RIGHT", When::Always},
    {kDpad, "INPUT_DETONATE", When::Menu},
    {kDpad | kShoulders, "INPUT_OPEN_WHEEL_MENU", When::Menu},
    {kDpad | kShoulders, "INPUT_SELECT_NEXT_WHEEL", When::Menu},
    {kDpad, "INPUT_HUD_QUICK_SELECT_NEXT_ITEM", When::Menu},
    {kDpad, "INPUT_HUD_QUICK_SELECT_PREV_ITEM", When::Menu},
    {kDpad | kShoulders, "INPUT_HUD_QUICK_SELECT_NEXT_WHEEL", When::Menu},
    {kDpad, "INPUT_FRONTEND_UP", When::Menu},
    {kDpad, "INPUT_FRONTEND_DOWN", When::Menu},
    {kDpad, "INPUT_FRONTEND_LEFT", When::Menu},
    {kDpad, "INPUT_FRONTEND_RIGHT", When::Menu},
    {kDpad, "INPUT_GAME_MENU_UP", When::Menu},
    {kDpad, "INPUT_GAME_MENU_DOWN", When::Menu},
    {kDpad, "INPUT_GAME_MENU_LEFT", When::Menu},
    {kDpad, "INPUT_GAME_MENU_RIGHT", When::Menu},
    // A
    {kA, "INPUT_JUMP", When::Always},
    {kA, "INPUT_SPRINT", When::Always},
    {kA, "INPUT_CONTEXT_A", When::Always},
    {kA, "INPUT_INTERACT_LOCKON_A", When::Always},
    {kA, "INPUT_SCRIPT_RDOWN", When::Always},
    {kA, "INPUT_FRONTEND_ACCEPT", When::Menu},
    {kA, "INPUT_FRONTEND_RDOWN", When::Menu},
    {kA, "INPUT_GAME_MENU_ACCEPT", When::Menu},
    // B: on foot a punch or a reload, in a car the headlights and ducking
    {kB, "INPUT_MELEE_ATTACK", When::Always},
    {kB, "INPUT_MELEE_ATTACK_LIGHT", When::Always},
    {kB, "INPUT_MELEE_ATTACK_HEAVY", When::Always},
    {kB, "INPUT_RELOAD", When::Always},
    {kB, "INPUT_DUCK", When::Always},
    {kB, "INPUT_CONTEXT_B", When::Always},
    {kB, "INPUT_SCRIPT_RRIGHT", When::Always},
    {kB, "INPUT_VEH_HEADLIGHT", When::Always},
    {kB, "INPUT_VEH_DUCK", When::Always},
    {kB, "INPUT_MELEE_COUNTER", When::Menu},
    {kB, "INPUT_MELEE_GRAPPLE", When::Menu},
    {kB, "INPUT_MELEE_GRAPPLE_ATTACK", When::Menu},
    {kB, "INPUT_FRONTEND_CANCEL", When::Menu},
    {kB, "INPUT_FRONTEND_RRIGHT", When::Menu},
    {kB, "INPUT_GAME_MENU_CANCEL", When::Menu},
    // L1 and R1, while they flip the menu's pages: cover and the holster on foot, the handbrake in a car
    {kShoulders, "INPUT_COVER", When::Menu},
    {kShoulders, "INPUT_TOGGLE_HOLSTER", When::Menu},
    {kShoulders, "INPUT_VEH_HANDBRAKE", When::Menu},
    // Which button these are on isn't known for sure
    {0, "INPUT_ATTACK", When::Watch},
    {0, "INPUT_MELEE_BLOCK", When::Watch},
    {0, "INPUT_COVER", When::Watch},
    {0, "INPUT_DIVE", When::Watch},
    {0, "INPUT_ENTER", When::Watch},
    {0, "INPUT_TALK", When::Watch},
    {0, "INPUT_PICKUP", When::Watch},
    {0, "INPUT_LOOT", When::Watch},
    {0, "INPUT_CONTEXT", When::Watch},
    {0, "INPUT_CONTEXT_SECONDARY", When::Watch},
    {0, "INPUT_INTERACT_POS", When::Watch},
    {0, "INPUT_INTERACT_NEG", When::Watch},
    {0, "INPUT_EMOTE_ACTION", When::Watch},
    {0, "INPUT_EMOTE_GREET", When::Watch},
    {0, "INPUT_EMOTE_TAUNT", When::Watch},
    {0, "INPUT_TOGGLE_HOLSTER", When::Watch},
    {0, "INPUT_QUICK_USE_ITEM", When::Watch},
    {0, "INPUT_SPECIAL_ABILITY", When::Watch},
    {0, "INPUT_NEXT_CAMERA", When::Watch},
    {0, "INPUT_VEH_HANDBRAKE", When::Watch},
    {0, "INPUT_VEH_HORN", When::Watch},
    {0, "INPUT_VEH_EXIT", When::Watch},
    {0, "INPUT_VEH_ROOF", When::Watch},
    {0, "INPUT_VEH_SHUFFLE", When::Watch},
    {0, "INPUT_VEH_NEXT_RADIO", When::Watch},
    {0, "INPUT_VEH_PREV_RADIO", When::Watch},
};

// Whether an action is switched off when these buttons are LPDFR's.
constexpr bool off(const GameAction& a, uint32_t buttons, bool menu)
{
  return (a.buttons & buttons) && (a.when == When::Always || (a.when == When::Menu && menu));
}

// The buttons LPDFR used that the game mustn't see yet: down still, or let go a moment ago (the game acts on some presses
// as the button comes up).
struct Held
{
  static constexpr double kAfter = 0.15;
  uint32_t kept = 0;
  double until = 0;
  bool menu = false;

  // These buttons are LPDFR's in this frame, and "down" are the ones pressed.
  void take(uint32_t buttons, uint32_t down, bool byMenu, double now)
  {
    if (!(buttons & down))
      return;
    kept |= buttons & down;
    until = now + kAfter;
    menu = menu || byMenu;
  }
  // Once a frame: what's kept now.
  uint32_t tick(uint32_t down, double now)
  {
    if (kept & down)
      until = now + kAfter;
    else if (now >= until)
      kept = 0, menu = false;
    return kept;
  }
};
}
