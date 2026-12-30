#pragma once

#include "hud.h"

#include <cstdint>

// The licence and the plates, drawn from the pictures in mods\lpdfr\cards with what's on them put on top.
namespace cards
{
// Has the pictures ready, so the card doesn't come up a moment before its art.
void ready(const std::string& name);
// FALSE: the pictures aren't there, nothing was drawn. x, y, w and h in parts of the window, aspect its height over its width.
bool plate(const hud::PlateCard& p, float x, float y, float w, float h, float aspect, float alpha);
bool license(const hud::IdCard& c, float x, float y, float w, float h, float aspect, float alpha);
// Which design a plate style part stands for (an entry of kDesigns); "Unknown" for one we have no picture for yet.
std::string design(uint32_t style);
// Is this part a plate style we know of, by name or by number? number: its number, 0 for one with a name.
bool isStyle(uint32_t part, int* number);
// Ink for a known style when its optional background image is unavailable.
uint32_t plateInk(const std::string& name);
} // namespace cards
