#pragma once

// Nothing of LPDFR's on the screen while the game is paused or isn't the window in front (curtain.cpp).

namespace curtain
{
void tick();   // each frame of the script
void reload(); // lpdfr.ini hide_when_paused
bool aside();  // what's drawn can't be seen at this moment
// Tells the thread to stop, and never waits for it: what it put aside it puts back as it goes.
void shutdown();
} // namespace curtain
