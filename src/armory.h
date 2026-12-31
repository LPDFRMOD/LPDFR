#pragma once

// The duty weapons at the start of a shift (armory.cpp; the rest of it is in police.h).

#include "game.h"

namespace armory
{
// equip(), with what you were issued said only when TELL. What you couldn't be given is always said.
int issue(const Ped& p, bool tell);
} // namespace armory
