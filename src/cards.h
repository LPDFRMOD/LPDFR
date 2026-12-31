#pragma once

#include "hud.h"

#include <cstdint>

// The licence and the plates, drawn from the pictures in mods\lpdfr\cards with what's on them put on top.
namespace cards
{
// Has the pictures ready, so the card doesn't come up a moment before its art.
void ready(const hud::PlateCard& p);
void ready(const hud::IdCard& c);
// The picture for this card is there.
bool have(const hud::IdCard& c);
// The plate can be drawn from its picture: that's there, and so is every character on it.
bool can(const hud::PlateCard& p);
// FALSE: the pictures aren't there, nothing was drawn. x, y, w and h in parts of the window, aspect its height over its width.
bool plate(const hud::PlateCard& p, float x, float y, float w, float h, float aspect, float alpha);
bool license(const hud::IdCard& c, float x, float y, float w, float h, float aspect, float alpha);
// Which design a plate style part stands for (an entry of kDesigns); kUnknown for one we have no picture for yet.
constexpr const char* kUnknown = "Unknown";
std::string design(uint32_t style);
// The picture to use for a design: its own, else the state's usual plate; empty when there's neither.
std::string shown(const std::string& design);
// Is this part a plate style we know of, by name or by number? number: its number, 0 for one with a name.
bool isStyle(uint32_t part, int* number);
} // namespace cards
