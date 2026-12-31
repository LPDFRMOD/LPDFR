#pragma once

#include "hud.h"
#include "police.h"

// The license plates on the game's own cars (plates.cpp).
namespace plates
{
// What's on this car's plate: "AH3 76Y". Empty: the plate has nothing on it.
std::string of(const Vehicle& v);
// The plate can't be read yet (the car was made a moment ago): ask again a little later.
bool waiting(const Vehicle& v);
// The artwork variant for the vehicle's fitted plate, resolved on explicit checks. often: the plate reader asks, for one car
// after the other (only the first of them go in the log).
std::string designOf(const Vehicle& v, bool often = false);
// The whole plate, for its card on the screen. valid: the car's registration is.
hud::PlateCard card(const Vehicle& v, bool valid);
} // namespace plates
