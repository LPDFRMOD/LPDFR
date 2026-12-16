#pragma once

// Commands in the game's own prompts (experimental).
//
// Mode "menu": the commands are registered with the game's interaction-group API on the person you face
// (_REGISTER_INTERACTION_GROUP, _ADD_INTERACTION_OPTION, _GRANT_INTERACTION_GROUP), to appear in the game's
// hold-LT menu. How that API is meant to be called isn't documented anywhere yet: LPDFR logs every result,
// and when the game gives nothing back it falls back to the world prompts below.
//
// Mode "prompts": the game's own button prompts on the person (the "Y  BUY GUMBALL" kind), one per command,
// while you hold LT: _REGISTER_STANDALONE_INTERACTION with the plain press definition, as VISE does.
//
// The words on the prompts come from the game's own set-text routine, found by byte patterns (VISE's
// interaction_text locator for build 1.0.2.1, MIT, ported). Without it the prompts show the button only.

#include "game.h"

namespace gameprompt
{
enum class Mode
{
  Off,
  Menu,
  Prompts
};
extern int mode; // Mode as int (setting)

// Every frame: the person you face (invalid: none), whether LT is held, and the commands for them.
// onPress(i) runs when the game reports command i was chosen.
// In world-prompt mode one prompt shows labels[selected] ("< Cuff >  2/4"); you scroll with the d-pad.
void tick(const Ped& target, bool ltHeld, const std::vector<std::string>& labels, int selected,
          const std::function<void(int)>& onPress);
void clear();
// Tries the LT-menu group API again after it fell back to world prompts.
void retry();
// TRUE while LPDFR's commands are showing in the game's own UI (the panel and the d-pad block step back).
bool showing();
// TRUE while the one scrolling world prompt is up (main takes d-pad up/down to scroll it).
bool scrolling();
const char* modeName();
std::string status();
}
