#pragma once

// The evidence on the screen (evidencepages.cpp): its pages in the police menu and on the MDT, and a word when something
// comes in.

#include "evidence.h"
#include "game.h"
#include "ui.h"

#include <string>

namespace evidencepages
{
void open();             // every folder, and what's nobody's yet
void openFolder(int id); // one
int badge();             // for the MDT's tab: what waits for you to look at it
std::string summary();   // for the row that leads here: "2 open cases, 1 at the lab" ("" none)
void draw(double now);   // every frame, over the game: what has just come in
void redraw();           // its last picture again, while the main script waits
void clear();

// ---- For other pages (court.cpp) ----
ui::Item strengthRow(const std::string& label, int strength, const std::string& under, const std::string& desc = ""); // the word and the bar
ui::Item chargeRow(const evidence::Weighed& w, bool open = true); // what backs it up, and what would help while it's OPEN
// What could still have been had for a charge when they were booked: "a DNA sample and the casings" ("" nothing).
std::string lacked(int folder, const std::string& charge);
std::string joined(const std::vector<std::string>& all); // "9mm pistol, body camera and blood"
} // namespace evidencepages
