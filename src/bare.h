#pragma once

// The Bare look (bare.cpp): what LPDFR shows, as words on the picture instead of bars, cards and panels. Chosen in Settings
// > Screen look (lpdfr.ini screen_look); the standard look is hud.cpp's and ui.cpp's own. The driver license, the license
// plate, the radar and the plate reader look the same in both.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ui
{
struct View;
struct Plate;
struct Item;
}

namespace bare
{
bool on();
void load();
void change(); // the other look, from now on
std::string name();

// ---- Words ----
constexpr uint32_t kWhite = 0xFFFFFFFF, kDim = 0xE1E7F0FF, kBlue = 0x2D63D8F4, kLight = 0x6FA0FFFF;
constexpr float kText = 0.0185f, kLine = 0.0240f, kHead = 0.0250f, kSmall = 0.0165f;
// Where the words on the left begin, and the menu: the corner above them is the game's own (health, stamina, focus).
constexpr float kColumnTop = 0.300f, kMenuTop = 0.165f;
float width(const std::string& s, float size);
const std::vector<std::string>& wrapped(const std::string& s, float size, float room);
// White or coloured letters with a dark edge, to be read on a bright sky as well. align: 0 left, 1 centre, 2 right.
void words(const std::string& s, float x, float y, float size, uint32_t color, int align = 0);
uint32_t faded(uint32_t color, float a);
uint32_t lifted(uint32_t color); // lighter: as letters on the picture

// ---- Lines that belong together ----
struct Line
{
  std::string text;
  float size = kText;
  uint32_t color = kWhite;
  float gap = 0.f;    // above it
  std::string button; // drawn as its picture in front
};
struct Block
{
  std::vector<Line> lines;
  size_t shown = size_t(-1); // how many letters are out, from the second line on (what's said is typed)
  float alpha = 1.f;
  float level = -1.f; // the microphone, 0 to 1, as bars after the first line (-1: none)
};
void add(Block* b, const std::string& text, float size, uint32_t color, float room, float gap = 0.f);
float height(const Block& b);
void draw(const Block& b, float x, float y);
// From where to where the left of the screen is taken (END 0: it's free), for the frame that's being drawn.
void column(float top, float end);
float columnEnd(); // (of the frame that was just drawn)
// A thin bar with a dark edge (rowart.h).
void meter(float x, float y, float w, float h, float filled, uint32_t color, float a, float was = 2.f, uint32_t fresh = 0);

// ---- The pieces of ui.cpp ----
// CORNER: small, on the title's line.
void menu(const ui::View& v, const std::string& corner);
float rowHeight(const ui::Item& it); // in the menu, and the room there is for all of them
float listRoom();
void prompts(const std::vector<std::pair<std::string, std::string>>& list, float alpha);
void commands(const std::string& title, const std::string& status, const std::vector<std::pair<std::string, std::string>>& rows, int selected,
              bool card);
void nameplate(float x, float y, const ui::Plate& p);
void edgeMarker(float angle, const ui::Plate& p);
// Something in the world to look at: a point, what it is and a line under that.
void marker(float x, float y, const std::string& label, const std::string& sub, uint32_t color);
} // namespace bare
