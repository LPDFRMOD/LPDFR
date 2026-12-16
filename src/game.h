#pragma once

#include "core.h"
#include "natives.h"

namespace game
{
Ped me();
int playerId();
Vehicle myVehicle();

bool exists(const Entity& e);
bool isPed(const Entity& e);
bool isVehicle(const Entity& e);
bool dead(const Entity& e);
Vector3 pos(const Entity& e);
float heading(const Entity& e);
float speed(const Entity& e);
Vector3 offset(const Entity& e, float right, float forward, float up);
uint64_t model(const Entity& e);
int health(const Entity& e);
Vector3 vec(float x, float y, float z);
float dist(Vector3 a, Vector3 b);
float dist2d(Vector3 a, Vector3 b);
float distTo(const Entity& e);
std::string ref(const Entity& e);

uint64_t modelKey(const char* name);
bool loadModel(uint64_t key, int timeoutMs);
void releaseModel(uint64_t key);
bool createPed(uint64_t key, Vector3 at, float heading, Ped* out);
bool createVehicle(uint64_t key, Vector3 at, float heading, Vehicle* out);
bool removeVehicle(Vehicle& v);
// A vehicle's variant: which extras are on (bits 0-20). GET_VEHICLE_COLOURS writes past its outputs
// in this build and crashed the script, so colours are left out.
uint64_t vehicleLook(const Vehicle& v);
void setInvincible(const Entity& e, bool on);
void setHeading(const Entity& e, float h);
void teleport(const Entity& e, Vector3 at);
void show(const Entity& e);
bool visible(const Entity& e);
void hide(const Ped& p, bool hidden);
bool takeControl(const Ped& p);

void keep(const Entity& e);
void release(const Entity& e);

bool isHuman(const Ped& p);
bool isPlayer(const Ped& p);
bool isCop(const Ped& p);
bool inVehicle(const Ped& p);
Vehicle vehicleOf(const Ped& p);
Ped driverOf(const Vehicle& v);
bool seatFree(const Vehicle& v, int seat);
bool seatIn(const Ped& p, const Vehicle& v, int seat);
bool fleeing(const Ped& p);
bool damagedBy(const Entity& victim, const Entity& attacker);

void ignoreWorld(const Ped& p, bool on);
void clearTasks(const Ped& p, bool immediately);
void standStill(const Ped& p, int ms);
// Ambient scenarios (the game's animations); hashes as listed by the game's scenario table.
namespace scene
{
constexpr uint32_t kClipboard = 0xD5BA327Du;   // Stand Clipboard Inventory (male)
constexpr uint32_t kPoliceGuard = 0x797321EBu; // Police Guard
constexpr uint32_t kNotebook = 0x34609DACu;    // Write Notebook
}
void scenario(const Ped& p, uint32_t hash);
void turnToFace(const Ped& p, const Entity& target);
bool inScenario(const Ped& p);
void fight(const Ped& p, const Ped& target);
void follow(const Ped& p, const Ped& leader, Vector3 off, float pace);
void leaveVehicle(const Ped& p);
void flee(const Ped& p, const Ped& from);
void handsUp(const Ped& p, const Ped& facing, int ms);
void cuff(const Ped& p);
// You walk up and cuff the suspect with the game's own arrest animation.
void arrestAnim(const Ped& officer, const Ped& suspect);
bool beingArrested(const Ped& p);
void showCuffs(const Ped& p, bool on);
bool cuffed(const Ped& p);
void uncuff(const Ped& p);
void armBasic(const Ped& p);
void setAccuracy(const Ped& p, int accuracy);
bool removePed(Entity& p);
void haltVehicle(const Vehicle& v, const Ped& driver);

Entity aimedAt();
std::vector<Ped> nearbyPeds(float radius, int max);
std::vector<Vehicle> nearbyVehicles(float radius, int max);

void neverWanted(bool on);
void storyPaused(bool on);

void blipRegistry(volatile LONG* slots, int count);
void removeLeftoverBlips();
int blipAdd(Vector3 at, const char* style, const char* icon);
void blipMove(int blip, Vector3 at);
bool blipExists(int blip);
void blipRemove(int& blip);

bool keyDown(int vk);
bool gameFocused();

// Officers and drivers one module has taken over (backup, pursuit unit, transport, callout victim):
// the other modules leave them alone.
void claim(const Entity& e);
void unclaim(const Entity& e);
bool claimed(const Entity& e);

// TRUE when this game build has the native (looked up once).
bool has(uint64_t id);

// ---- Driving and pursuit tasks. Names come from code layout, not checks in game: each call
// checks that the native is there and the pursuit code watches whether the ped really moves.
namespace drive
{
constexpr int kNormal = 786603;      // obeys lights, avoids cars
constexpr int kRushed = 1074528293;  // fast, passes cars, ignores lights
constexpr int kReckless = 786468;    // avoids cars, ignores lights
}
bool driveTo(const Ped& driver, const Vehicle& v, Vector3 at, float speed, int style, float stopRange);
bool driveWander(const Ped& driver, const Vehicle& v, float speed, int style);
// Flee from a ped by car (vehicle mission "flee").
bool driveFlee(const Ped& driver, const Vehicle& v, const Ped& from, float speed);
// Chase a ped by car (police chase task, or vehicle mission "follow" when that is missing).
bool driveChase(const Ped& driver, const Vehicle& v, const Ped& target);
void indicators(const Vehicle& v, bool left, bool right);
void engine(const Vehicle& v, bool on);
float engineHealth(const Vehicle& v);
bool stopped(const Vehicle& v);
bool goTo(const Ped& p, const Entity& target, float stopDistance, float pace);
bool enterVehicle(const Ped& p, const Vehicle& v, int seat, float pace);
bool armed(const Ped& p);
}
