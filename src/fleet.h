#pragma once

// Units that come to you: police cars, a SWAT van, an ambulance and a helicopter, made out of sight on a
// road near you, with their crews. Shared by backup and transport.

#include "game.h"

namespace fleet
{
// A vehicle model with its police (or service) presets: light bar, sirens, livery. From Kerosene's
// vehicles.txt.
struct Model
{
  uint64_t key;
  std::vector<uint32_t> presets;
  const char* name;
};
std::vector<Model> cruisers(bool sheriffFirst);
Model riotVan();
Model ambulance();
Model helicopter();

// A road point roughly `distance` from `around`, preferring the side behind you.
bool roadNear(Vector3 around, float distance, Vector3* out, float* heading);
// The road node nearest `probe` (with its heading). FALSE when the game has none loaded there.
bool roadAt(Vector3 probe, Vector3* out, float* heading);
// A spot for a person on foot near `around` (pavement, the game gives the height).
bool footSpot(Vector3 around, Vector3* out);
// A place to put a unit that couldn't get through: a road ~60 m away, else the curb beside you, else a
// spot 30 m behind you at your height. Always gives somewhere.
void bringClose(const Vehicle& v, Vector3 around);
// The right-hand curb of the road beside `around`.
bool curbNear(Vector3 around, Vector3* out);

// The first model that can be made here, with one of its presets (the same one for the same key, so a
// department's cars match). Invalid when none could be made.
// uniform: the agency's officer code ("vb", "lc"...): its learned look is fitted.
Vehicle spawnVehicle(const std::vector<Model>& models, Vector3 at, float heading, const std::string& presetKey,
                     const std::string& uniform = "");
// The first ped model that can be made here.
Ped spawnPed(const std::vector<std::string>& models, Vector3 at, float heading);

// Lights on with the siren quiet (a unit on scene).
void lightsOnly(const Vehicle& v);

// ---- Department cars ----
// Each department (by its model code: "ha", "vb", "lc"...) drives its own car. LPDFR learns the model from
// the police cars it sees in that department's area; you can pick the model and livery in Settings.
void load(const core::Ini& ini);
void save(core::Ini& ini);
// Every few seconds on duty: notes what the local police drive.
void learnTick(double now, const std::string& code);
// The department's car first (your choice, then the model seen in its area), then the defaults.
std::vector<Model> forDepartment(const std::string& code, const std::string& uniform, bool sheriff);
// The choice for a department: index into choices() (0 = automatic) and the livery (preset) number.
std::vector<Model> choices();
int& chosenModel(const std::string& code);
int& chosenLivery(const std::string& code);
std::string learnedName(const std::string& uniform);
// Parks a preview of the department's car in front of you (the last preview is removed).
void preview(const std::string& code, const std::string& uniform, bool sheriff);
void clearPreview();
// The preset of the department's last car has no working lights (a slicktop): never pick it again.
bool markNoLights(const std::string& code);
// Forget the department's learned look (learned again from the next police car that drives by).
void forgetLook(const std::string& code);

// ---- Livery lab: every police model with each of its police presets, shown one at a time, and which
// department each one is (you say). Assignments win over everything else for that department.
struct Variant
{
  Model model; // one preset only
  int index, count; // which of the model's liveries
};
std::vector<Variant> variants();
void labShow(int i);
// The department key a preset is assigned to ("" none; "-" not police; "!" slicktop).
std::string assignment(uint32_t preset);
void assign(uint32_t preset, const std::string& deptKey);
}
