#pragma once

// Input: rebindable keyboard keys and controller chords for every LPDFR action, menu navigation from the
// keyboard, the d-pad and the left stick, and which device you used last (for on-screen prompts).
//
// Keys come from ViceHook's keyboard handler: GetAsyncKeyState goes quiet while the game's keyboard input
// is blocked, the handler keeps receiving every transition. Pads come from getPadState (XInput, SDL 3 under
// larp/VODKA, and PlayStation pads read from Windows), which is never blocked.

#include "core.h"

namespace input
{
enum class Action
{
  Menu,     // open / close the police menu
  Interact, // talk to the person you face, aim at, or the driver in front of you
  Traffic,  // pull over the car in front of you / start a pursuit / end a traffic stop
  Radio,    // quick dispatch: backup, pursuit units, transport
  Context,  // world prompts: locker room, motor pool
  Count
};

enum class Device
{
  Keyboard,
  Pad
};

struct Nav
{
  bool up = false, down = false, left = false, right = false, ok = false, back = false;
  // How many steps up / down this frame: every press counts, even several between two frames (the game can run
  // at 15-20 frames a second, and taps between frames used to be merged into one or lost).
  int upN = 0, downN = 0;
  bool held = false; // those steps are a direction that is still held down, no new press
  int turn = 0;      // LB / RB: the page before (-1) or after (1) this one
  bool pad = false; // some of it came from the pad
};

void load(const core::Ini& ini);
void save(core::Ini& ini);

void onKeyboard(DWORD key, WORD repeats, BYTE scan, BOOL ext, BOOL alt, BOOL wasDown, BOOL isUp);

// Once per frame, before anything asks for input.
void tick(double now, bool menuOpen);

// Forgets every press so far (made while LPDFR wasn't running, or during a long wait): none of them acts late.
void reset();
// After the menu closed: keeps the key or button that closed it from the game while it's still down. FALSE once it's up.
bool blockHeldMenuKeys();
// A menu of LPDFR's is up: the d-pad, A and B are its own in this frame, whatever way the launcher reads the pad. PAGES: LB
// and RB too, which flip its pages.
void keepPad(bool pages = false);

// TRUE once in the frame the action was triggered.
bool pressed(Action a);
// Menu navigation for this frame (only filled in while the menu is open).
Nav nav();

Device device();
// What to press for an action on the device you use: "Y" or "RB + D-pad up".
std::string prompt(Action a);
std::string promptOk();
std::string promptBack();
std::string promptAdjust();
std::string promptPages(); // the two that flip a page ("": this pad's can't be kept from the game)
const char* actionName(Action a);

// Rebinding in game: the next key (or pad button) pressed becomes the action's binding. Escape cancels.
void beginCapture(Action a, bool pad);
bool capturing();
bool capturing(Action a, bool pad); // waiting for this very binding
// A key the menus need was pressed and not taken: its name, once.
std::string captureRefused();
// What else uses the key or button just bound ("" nothing). ini: the keys of the modules with their own.
std::string capturedClash(const core::Ini& ini);
// TRUE once after a capture ended with a new binding (save the settings then).
bool captureFinished();
std::string promptModeName();
void cyclePromptMode();

// Commands on a person: while you hold LT (or the right mouse button) with someone in front of you, the
// buttons of Interact, Traffic and Action (d-pad up, left, A; keys 1, 2, 3) pick commands for that person
// and Menu (d-pad right; key 4) opens their full menu. main sets the mode from the frame before.
void setContextMode(bool on);
bool contextMode();          // the command panel is up: A and the d-pad are its own
// TRUE on duty: with the modifier held, the d-pad, A and B are kept from the game. FALSE (off duty): only while the
// menu's own button is pressed with it.
void setBlockWhileHeld(bool on);
bool contextHeld();          // LT / right mouse held
// A key is down, or was a moment ago: pad buttons now may be VODKA turning keys into pad buttons, not a pad.
bool keyboardEcho();
bool contextPressed(int slot); // 0..3, once
std::string contextPrompt(int slot);
// The same buttons for the prompt bar: the arrows and Enter on a keyboard, your own bindings on a pad.
std::string contextHint(int slot);
std::string contextMoveHint(); // up and down as one label
std::string modifierName();    // "LT" ("" none set)
// A button as lpdfr.ini has it ("RS") by its name on the pad in use: R3. DEF for one that isn't known.
std::string padButtonName(const std::string& name, const std::string& def);
std::string holdLabel();       // "Hold LT" / "Hold right mouse" ("" with no modifier set)

// For plugins (sdk/lpdfr: getPromptKey, shareKey). The Context prompts say they're up each frame they are; promptKey is
// the key that answers them, 0 with none up. A shared key is one a plugin has people hold: LPDFR's action on it is then
// done by a short tap, as the key is let go.
void contextPromptUp();
int promptKey();
void shareKey(int vk);
constexpr double kSharedTap = 0.25; // seconds, LPDFR_SHARED_TAP in lpdfr.h

// For plugins (sdk/lpdfr: takeScreen). One has the screen: LPDFR draws nothing on it and none of the buttons are LPDFR's.
inline bool g_screenTaken = false;
inline bool screenTaken() { return g_screenTaken; }

// A box on the MDT is typed in: the keyboard is its. LPDFR's own keys on it do nothing, and what's typed comes from
// typed(): UTF-8, a backspace as '\b', once.
void setTyping(bool on);
bool typing();
std::string typed();
// A key that isn't an Action or a menu key went down since this was last asked (ask every frame).
bool keyPressed(int vk);
// One more pad button held with the modifier, like an action's: the MDT's LT + B. Only read, and kept from the game,
// while it's on. "" for its name: none set, or no modifier.
void setExtraPad(const std::string& button);
void enableExtra(bool on);
bool extraPressed();
std::string extraName();

int key(Action a);
std::string keyName(int vk);
int parseKey(const std::string& s);
std::string padName(Action a);
// A pad button's Xbox name ("A", "LT") as the pad in use calls it: Cross, L2 ... on a PlayStation pad.
std::string padLabel(const std::string& xbox);
}
