// What a pistol is put together from. The game's model of the whole gun is a plain gray block with some seventy corners: what
// you see in somebody's hand are its parts, each a model of its own, hung on that block. Here they are for the game's six
// pistols, as they come, with where each one goes: meters from the block's middle in the game's own axes, x along the barrel, y
// to its side, z to the gun's top (a converted model file has the last two swapped). None of them is turned. Used by
// holster.cpp, for the gun in the holster while the game leaves its own unseen.
#pragma once

namespace gunparts
{
struct Part
{
  const char* name = nullptr; // after the gun's: w_pi_klose_01_frame_01
  float x = 0, y = 0, z = 0;
};
constexpr int kMost = 7;
struct Gun
{
  const char* name;
  Part part[kMost]; // the frame first, then the slide: without those two it's no gun
};
constexpr int kNeeded = 2;
constexpr Gun kGuns[] = {
  {"w_pi_klose_01", {{"frame_01", 0.0000f, 0.0000f, 0.0000f}, {"slide_01", 0.0087f, 0.0000f, 0.0417f}, {"mag_01", -0.0372f, 0.0000f, 0.0390f}, {"trigger_01", -0.0078f, 0.0000f, 0.0262f}, {"sight_f_01", 0.0877f, 0.0000f, 0.0560f}, {"sight_r_01", -0.0642f, 0.0000f, 0.0560f}}},
  {"w_pi_duke_01", {{"frame_01", -0.0150f, 0.0000f, 0.0286f}, {"slide_01", -0.0752f, 0.0000f, 0.0557f}, {"mag_01", -0.0385f, 0.0000f, 0.0499f}, {"trigger_01", -0.0145f, 0.0000f, 0.0194f}, {"pgrip_01", -0.0572f, 0.0000f, -0.0040f}, {"sight_f_01", 0.1003f, 0.0000f, 0.0692f}, {"sight_r_01", -0.0628f, 0.0000f, 0.0676f}}},
  {"w_pi_fairview_01", {{"frame_01", 0.0000f, 0.0000f, 0.0000f}, {"slide_01", -0.1038f, 0.0000f, 0.0307f}, {"mag_01", -0.0651f, 0.0000f, 0.0216f}, {"trigger_01", -0.0226f, 0.0000f, 0.0063f}, {"pgrip_01", -0.0718f, 0.0000f, 0.0034f}, {"sight_r_01", -0.0900f, 0.0000f, 0.0391f}}},
  {"w_pi_girardi_01", {{"frame_01", 0.0000f, 0.0000f, 0.0000f}, {"slide_01", -0.0457f, 0.0000f, 0.0475f}, {"mag_01", -0.0055f, 0.0000f, 0.0420f}, {"trigger_01", 0.0314f, 0.0000f, 0.0237f}, {"pgrip_01", -0.0240f, 0.0002f, -0.0099f}, {"sight_f_01", 0.1389f, 0.0000f, 0.0656f}, {"sight_r_01", -0.0234f, 0.0000f, 0.0643f}}},
  {"w_pi_schlamm_01", {{"frame_01", 0.0000f, 0.0000f, 0.0000f}, {"slide_01", -0.0599f, 0.0000f, 0.0421f}, {"mag_01", -0.0131f, 0.0000f, 0.0348f}, {"trigger_01", 0.0247f, 0.0000f, 0.0279f}, {"sight_f_01", 0.1078f, 0.0000f, 0.0576f}, {"sight_r_01", -0.0551f, 0.0000f, 0.0576f}}},
  {"w_pi_scorpio_01", {{"frame_01", 0.0000f, 0.0000f, 0.0000f}, {"slide_01", 0.0011f, 0.0010f, 0.0146f}, {"mag_01", -0.0346f, 0.0000f, 0.0168f}, {"trigger_01", -0.0066f, 0.0000f, 0.0024f}, {"pgrip_01", -0.0537f, 0.0000f, 0.0125f}, {"sight_f_01", 0.0658f, 0.0000f, 0.0347f}, {"sight_r_01", -0.0578f, 0.0000f, 0.0323f}}},
};
} // namespace gunparts
