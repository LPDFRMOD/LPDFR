#pragma once

#include "core.h"
#include "input.h"

namespace ui
{
struct Item
{
  std::string label;
  std::string desc;
  std::function<void()> select;
  std::function<void(int)> adjust;
  std::function<std::string()> value;
  bool header = false;
  uint32_t color = 0; // label colour, 0 = default
  std::string* text = nullptr; // a row you type in (only on a screen that takes typing: the MDT)
  std::string hint;            // what it says while it's empty
  std::string picture;         // beside it while it's highlighted: a file, shown on the MDT only
  std::string under;           // a smaller line under the label
  int icon = 0;                // rowart.h's, in front of the label
  int meter = -1;              // 0 to 100: a bar at the row's end (how strong a case is, evidencewords.h)
  bool opens = false; // a page of its own: an arrow stands behind the value
  int now = 0;        // what it's worth on the menu's first page at this moment (0: it isn't for that page; mainmenu.cpp)
};

using Items = std::vector<Item>;

// Item::now, the first page's order: what's most urgent is on top, and with more of them than fit the last ones stay on
// their own page only.
namespace worth
{
constexpr int kSafeAgain = 100, kHelp = 98;            // back in service after a 10-99; a 10-99 while you're shot at
constexpr int kAnswer = 96, kDecline = 95;             // the call waiting for you
constexpr int kSendDog = 92, kSendK9 = 91;             // after somebody who runs
constexpr int kAir = 90, kSpikes = 89, kRoadblock = 88, kPursuitUnits = 87, kPit = 86;
constexpr int kNotes = 84, kEndCall = 83;              // the call you're on
constexpr int kBook = 80, kSearch = 78, kDogSniff = 76, kK9Sniff = 75, kInteract = 74, kDriver = 73, kTransport = 70;
constexpr int kAssist = 68, kFreeAgain = 66, kOpenRoad = 64, kLight = 62, kLook = 60;
constexpr int kRequest = 40, kMdt = 30;                // nothing is going on
}

Item action(std::string label, std::string desc, std::function<void()> fn);
Item info(std::string label, std::function<std::string()> value, std::string desc = "");
Item toggle(std::string label, bool* v, std::string desc, std::function<void()> changed = {});
Item number(std::string label, int* v, int lo, int hi, int step, const char* unit, std::string desc,
            std::function<void()> changed = {});
// Left / right cycles through the options; select runs `chosen` with the current one.
Item choice(std::string label, std::vector<std::string> options, int* index, std::string desc,
            std::function<void(int)> chosen = {});
Item link(std::string label, std::string desc, std::function<void()> open);
// The same with something said on the right: how things stand on that page.
Item link(std::string label, std::string desc, std::function<std::string()> value, std::function<void()> open);
Item section(std::string label);
// A box to type in; Enter (or a click) runs `submit`.
Item field(std::string label, std::string* text, std::string hint, std::string desc, std::function<void()> submit);
Item colored(Item it, uint32_t color);

// The row you were on when you come back to a page: forgotten, kept while the menu is up, or kept for the shift.
enum class Keep { No, Open, Shift };

struct Page
{
  std::string title;
  std::function<void(Items&)> build;
  Keep keep = Keep::No;
  std::function<std::vector<Page>()> beside; // the pages LB and RB (Page Up, Page Down, Tab) flip through, this one among them
};

void open(const Page& root);
void show(const Page& page);
void push(const Page& page);
void pop();
void close();
void forgetRows(); // Keep::Shift: another shift
// How many of MORE, from the first on, fit on one screen above these rows (each drawn as the look in use has it).
int fits(const Items& rows, const Items& more);
bool isOpen();
// The page showing ("" with the menu closed) and its highlighted row (-1 closed).
std::string pageTitle();
int selectedRow();
void toggle();

void tick(double now);

// The menu shown on another screen (the MDT, mdt.cpp). While there is one, tick works the pages as ever and hands them
// over to be drawn there, in place of the panel on the left.
struct View
{
  std::vector<std::string> path; // the pages you came through, the one showing last
  const Items* items = nullptr;
  int sel = 0;
  int* scroll = nullptr;
  bool flips = false; // there are pages beside this one
};
struct Host
{
  // The keys of this frame, before the page takes them: a mouse may move the highlight and press a row.
  std::function<void(const Items& items, int* sel, input::Nav* in)> input;
  std::function<void(const View& view)> draw;
  // Every frame it's open: keeps from the game what the pages use. None: the keyboard and the pad's d-pad, A and B.
  std::function<void()> block;
};
void setHost(const Host* host); // nullptr: the panel on the left again
// The police menu itself is up, not a host's pages: LPDFR's other keys wait. (On the MDT they work.)
bool menuUp();
void keepFromGame(); // the block above, for a frame ui::tick doesn't draw
int opened();        // goes up each time the police menu is opened, over a host's pages too
// Puts the open pages away as they are, and brings them back (FALSE: there are none, or a menu is open).
void park();
bool unpark();
void dropParked();
bool hintsUp(); // button prompts are on screen
// All pages away; the next push is the first page (the one the menu key opens is kept).
void dropPages();

// A centred panel of coloured lines (x < 0 centres it).
void panel(float x, float y, float w, const std::vector<std::pair<std::string, uint32_t>>& lines, float size);

// Button prompts along the bottom of the screen ("[Y] Talk to Omar Ibarra"). Add them every frame you
// want them; drawHints shows and clears them.
void hint(input::Action a, const std::string& text);
void hintRaw(const std::string& button, const std::string& text);
// Draws a button label ("A", "LT + D-pad right", "Hold LT", "Enter", "Up/Down", "Hold right mouse"...) as icons:
// the pad's own buttons, key caps for keys, a mouse for the mouse. y is the top, h the height. Returns the width;
// with draw false it only measures.
float buttonIcons(const std::string& label, float x, float y, float h, bool draw = true);
void drawHints();

// A marker over a person in the world: a diamond and a name chip (screen position from the game).
void worldMarker(float x, float y, const std::string& label);

// A name plate over a person: a dark card with a coloured edge, the name, a tag (SUSPECT, CALLER...) and a
// line under it (status, distance), with a pointer down at them. Smaller and fainter the further they are.
struct Plate
{
  std::string name, sub, tag;
  uint32_t accent = 0x3D7BFFFF;
  float distance = 0.f;
  bool focus = false; // the person you'd talk to (LT): brighter, a white pointer
  std::string key;    // a button drawn as its icon at the start of the line under the name ("" none)
};
void nameplate(float x, float y, const Plate& p);
// The same person off screen: a small chip at the edge of the screen in their direction (angle in radians from
// straight ahead, clockwise), with an arrow, the tag and the distance.
void edgeMarker(float angle, const Plate& p);

// The commands you can give the person you hold LT on, on the right of the screen like the game's own
// prompts: a title, a status line, and rows of [button] command.
void commandPanel(const std::string& title, const std::string& status,
                  const std::vector<std::pair<std::string, std::string>>& rows, int selected = -1);

// A short message under the HUD for a few seconds (for things you need to read, like a person's answer).
void toast(const std::string& title, const std::vector<std::string>& lines, double seconds = 7.0);

constexpr uint32_t kWhite = 0xFFFFFFFF;
constexpr uint32_t kGrey = 0xB8C2D0FF;
constexpr uint32_t kBlue = 0x3D7BFFFF;
constexpr uint32_t kRed = 0xFF4B4BFF;
constexpr uint32_t kGreen = 0x4BE38AFF;
constexpr uint32_t kAmber = 0xFFC43DFF;
}
