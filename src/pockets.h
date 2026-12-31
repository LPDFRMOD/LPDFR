#pragma once

// What somebody no longer has on them (persona.cpp): thrown away on the run, or dropped before your eyes (evidencescene.cpp).
// It's gone from their pockets for good, so a pat down doesn't find it a second time.

#include "game.h"

#include <string>

namespace persona
{
void lost(const Ped& p, const std::string& item); // ITEM: as persona::of(p).pockets has it
} // namespace persona
