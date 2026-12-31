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
bool dead(const Entity& e); // (someone laid out, below, still counts as dead)
Vector3 pos(const Entity& e);
float heading(const Entity& e); // degrees, 0 north, 90 west
// A heading from the game (radians in this build) to degrees, and back.
float headingFromGame(float raw);
float headingToGame(float deg);
float speed(const Entity& e);
Vector3 offset(const Entity& e, float right, float forward, float up);
uint64_t model(const Entity& e);
int health(const Entity& e);
Vector3 vec(float x, float y, float z);
float dist(Vector3 a, Vector3 b);
float dist2d(Vector3 a, Vector3 b);
float distTo(const Entity& e);
std::string ref(const Entity& e);

// Waits MS milliseconds (0: one frame). On the main script the HUD goes on being drawn and an open menu keeps the
// keys, frame by frame; on another fiber it is a plain wait.
void waitFrame(int ms = 0);
// Milliseconds the main script has spent in waitFrame so far: the game runs on meanwhile, so it isn't LPDFR's work.
double waited();
// What waitFrame runs each frame; called once from the main script's own fiber.
void setFrameHook(void (*hook)());

uint64_t modelKey(const char* name);
bool loadModel(uint64_t key, int timeoutMs);
void releaseModel(uint64_t key);
// Asks the game to load a model (no wait): it streams in over the next frames.
void requestModel(uint64_t key);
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
// Somebody keeps it already: LPDFR, the story or another mod. (TRUE too where the game can't say.)
bool kept(const Entity& e);

bool isHuman(const Ped& p);
// The story's own people: Lucia and Jason (the protagonist models, player_story000_00 / _01, wherever they are) and
// anyone another script owns (a mission's people, the companion). The story protects them: never a call's suspect,
// a crime on patrol or a model for someone made.
bool storyModel(uint64_t model);
bool storyPed(const Ped& p);
bool isPlayer(const Ped& p);
bool isCop(const Ped& p);
bool inVehicle(const Ped& p);
Vehicle vehicleOf(const Ped& p);
Ped driverOf(const Vehicle& v);
// Who or what the game says killed them: a person, or a car (nothing where it can't say).
Entity killerOf(const Ped& p);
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
// Away from a point (the other flee task, for when the first one doesn't take).
void fleeFrom(const Ped& p, Vector3 from);
// Run flat out (re-applied while running: tasks reset it).
void sprint(const Ped& p, float pace = 3.f); // 3 flat out, 2 a jog
// Run (flat out) to a point, by the game's route (TASK_GO_TO_COORD_ANY_MEANS). FALSE when the task is missing.
bool runTo(const Ped& p, Vector3 at);
// The same task at a pace of your choosing (1 walk, 2 jog, 3 run), and never by car (onfoot.h): on foot to a point.
bool moveTo(const Ped& p, Vector3 at, float pace);
// TRUE while the ped is a ragdoll (knocked down, lying hurt). FALSE when the game can't say.
bool ragdoll(const Ped& p);
// Knocked out (a fistfight, a fall): alive, but nothing plays on them and they stay down until it's ended. wake() ends it, as
// the game's missions do, with enough health to stand: they lie there then, or get up by themselves. FALSE: they weren't.
bool knockedOut(const Ped& p);
bool wake(const Ped& p);
// A prop (ViceHook's spawnObject: waits a few frames, so from the builder fiber), shown. FALSE: the game refused.
bool createObject(uint64_t key, Vector3 at, Entity* out);
bool removeObject(Entity& o);
// How many passenger seats the vehicle has (the driver's not counted); -1 when the game can't say.
int passengerSeats(const Vehicle& v);
void handsUp(const Ped& p, const Ped& facing, int ms);
void cuff(const Ped& p);
void showCuffs(const Ped& p, bool on);
bool cuffed(const Ped& p);
void uncuff(const Ped& p);
void armBasic(const Ped& p);
void setAccuracy(const Ped& p, int accuracy);
bool removePed(Entity& p);
void haltVehicle(const Vehicle& v, const Ped& driver);
// The driver brakes for MS milliseconds.
void brake(const Ped& driver, const Vehicle& v, int ms);
// TRUE while a car was told to stop (haltVehicle, brake) and not to drive since. noteDrive: it was told to drive.
bool halting(const Vehicle& v);
void noteDrive(const Vehicle& v);

Entity aimedAt();
// The gameplay camera: where it is and the unit vector it looks along.
Vector3 camPos();
Vector3 camForward();
// TRUE when nothing solid is between the two (the game's line-of-sight test).
bool clearLos(const Entity& from, const Entity& to);
// Something solid on a straight line (WHAT: 1 the map, 2 vehicles, 16 objects), other than EXCEPT.
bool solidBetween(Vector3 a, Vector3 b, int what, const Entity& except);
// The same, and where: the first of it on the way from a to b.
bool solidAt(Vector3 a, Vector3 b, int what, const Entity& except, Vector3* at);
// Rotation angles from the game in degrees, whichever unit this build's rotation natives use.
float rotToDegrees(float a);
float degreesToRot(float d);
// Half the length of an entity's model (front to back), metres; FALLBACK when the game won't say.
float halfLength(const Entity& e, float fallback);
// The model's box around its origin (min and max corners, metres). FALSE when the game won't say.
bool modelBox(const Entity& e, Vector3* mn, Vector3* mx);
bool modelBox(uint64_t model, Vector3* mn, Vector3* mx); // (a loaded one)
// Hitches TRAILER to TRUCK; TRUE once the game reports it hitched.
bool hitchTrailer(const Vehicle& truck, const Vehicle& trailer);
// Fixes CHILD to PARENT at OFFSET (parent's right, forward, up) turned by PITCH degrees (nose up > 0).
void attach(const Entity& child, const Entity& parent, Vector3 offset, float pitch);
void detach(const Entity& e);
bool attached(const Entity& e);
// (Empty for a few seconds after a teleport, while the place fills up. ATONCE: whoever is there already.)
std::vector<Ped> nearbyPeds(float radius, int max, bool atOnce = false);
std::vector<Vehicle> nearbyVehicles(float radius, int max, bool atOnce = false);
// The vehicles about 60 m round somebody else (a driver further down the road), as the game keeps them for that person.
std::vector<Vehicle> vehiclesRound(const Ped& whose);

void neverWanted(bool on);
void storyPaused(bool on);

void blipRegistry(volatile LONG* slots, int count);
void removeLeftoverBlips();
int blipAdd(Vector3 at, const char* style, const char* icon);
int blipArea(Vector3 at, float radius); // a circle on the map to search in, as the story's own missions show it. 0: it can't
void blipMove(int blip, Vector3 at);
bool blipExists(int blip);
void blipRemove(int& blip);
// A blip's colour (a HUD colour name: "color_blue", "color_green"...; the first one the game takes) and size.
void blipColour(int blip, std::initializer_list<const char*> colours);
void blipScale(int blip, float scale);

bool keyDown(int vk);
bool gameFocused();

// Officers and drivers one module has taken over (backup, pursuit unit, transport, callout victim):
// the other modules leave them alone.
void claim(const Entity& e);
void unclaim(const Entity& e);
bool claimed(const Entity& e);

// The ped says one of the game's own ambient lines (a speech context: the game picks the variation in
// that ped's own voice, with subtitles). Facing `to` when it is a valid entity. FALSE when the game
// refused (logged): not every voice has every context.
bool speak(const Ped& p, uint32_t context, const Entity& to);
namespace speech
{
// Contexts heard on street peds in build 1.0.2.1 (VISE ambient-speech notes).
constexpr uint32_t kGreet = 0x9C023ECAu;
constexpr uint32_t kGreetFriendly = 0x9123729Au;
constexpr uint32_t kTaunt = 0x7544FF0Bu;
constexpr uint32_t kThanks = 0x697B520Fu;
constexpr uint32_t kBye = 0x9AE2B3FCu;
constexpr uint32_t kInsult = 0xA2BF3AD2u;
constexpr uint32_t kCheer = 0x8A9AE125u;
}

// People who died around you this shift (suspects, officers): EMS looks for them even when the game's
// nearby-ped list leaves bodies out.
void noteCasualty(const Ped& p);
std::vector<Ped> casualties(Vector3 around, float radius);
void forgetCasualty(const Ped& p);
// Seconds since a casualty was noted (0 if unknown).
double deadFor(const Ped& p);
// Brings a dead or downed ped back on their feet, full health. False if the game wouldn't.
bool reviveOnFeet(const Ped& p);
// A dead person made to lie as an animation has them (the coroner's gurney): a body only follows the ragdoll, so to the
// game they're alive meanwhile, asleep to everything and unhurtable. To all of LPDFR they are dead all along. FALSE: the
// game wouldn't do it (yet). layDown: a body again.
bool layOut(const Ped& p);
bool laidOut(const Ped& p);
void layDown(const Ped& p);
void unseen(const Entity& e, bool on); // not drawn, and nothing else about it changed
// Walk about on their own.
void wander(const Ped& p);

// TRUE when this game build has the native (looked up once).
bool has(uint64_t id);

// ---- Driving and pursuit tasks. Names come from code layout, not checks in game: each call
// checks that the native is there and the pursuit code watches whether the ped really moves.
namespace drive
{
// GTA VI's driving flags (VISE's research on 1.0.2.1; not GTA V's numbering): bit 0 stop for cars, 1 stop for peds,
// 7 stop at lights, 8 go off-road to get round, 9 drive into oncoming traffic, 19 use shortcuts, 20 change lanes,
// 30 force join in the road's direction.
// Bits 2-5 are unnamed in this build's tables; in GTA V (whose bits 0, 1, 7 and 8 match these) they are swerve round
// cars, steer round empty vehicles, peds and objects: without them units drove into the traffic in their way.
constexpr int kNormal = 0x00104083;   // the game's own default: stops for cars, peds and lights
constexpr int kRushed = 0x4018033C;   // Code 3: never stops, steers round traffic, changes lanes, oncoming, off-road
constexpr int kReckless = 0x0018033C; // fleeing: the same, any direction
}
bool driveTo(const Ped& driver, const Vehicle& v, Vector3 at, float speed, int style, float stopRange);
bool driveWander(const Ped& driver, const Vehicle& v, float speed, int style);
// Flee from a ped by car (vehicle mission "flee").
bool driveFlee(const Ped& driver, const Vehicle& v, const Ped& from, float speed);
// Chase a ped by car (police chase task, or vehicle mission "follow" when that is missing).
bool driveChase(const Ped& driver, const Vehicle& v, const Ped& target);
// Follow a ped by car: the vehicle mission a fleeing suspect drives with (driveFlee), as "follow".
bool driveFollow(const Ped& driver, const Vehicle& v, const Ped& target, float speed, int style, float behind);
// How fast the driver's present task drives, without giving the task again (Kerosene's Auto Drive does this).
void cruiseSpeed(const Ped& driver, float speed);
void indicators(const Vehicle& v, bool left, bool right);
// Emergency lights and siren (cars with a light bar; VISE's SET_VEHICLE_SIREN).
void siren(const Vehicle& v, bool on);
bool sirenOn(const Vehicle& v);
// The map waypoint (the game draws its GPS route to it).
void setWaypoint(Vector3 at);
void clearWaypoint();
// Where a world position is on screen (0..1). FALSE when it is behind you or off screen.
bool screenPos(Vector3 at, float* x, float* y);
// On screen and within 120 m: you'd see it vanish (units are only taken away out of sight).
bool inSight(const Entity& e);
// Applies one of the model's own presets (a police preset fits the light bar, sirens and livery).
bool applyPreset(const Vehicle& v, uint32_t preset);
// A preset of LPDFR's own: the game makes one from a police spec (the model's kit) and a whole part list, and gives
// back its number, which applyPreset takes like a preset's hash. 0: the game wouldn't. freePreset gives the game its
// place back once it has been applied (the game keeps only a few).
uint32_t makePreset(uint32_t spec, const std::vector<uint32_t>& parts);
void freePreset(uint32_t preset);
// A driver you held at the roadside drives on: the halt is lifted, the engine restarted, and the drive task
// kept after the ped is let go.
void resumeDriving(const Ped& driver, const Vehicle& v);
// Lifts the roadside halt only (engine on, the driver's brake action cleared), for a new task after it.
void unhalt(const Ped& driver, const Vehicle& v);
// A place to pull over: the right-hand side of the road 25-65 m ahead of the car (the game's own
// roadside position). FALSE when the game has none (then just stop).
bool roadsideSpot(const Vehicle& v, Vector3* out);
void engine(const Vehicle& v, bool on);
float engineHealth(const Vehicle& v); // 0 (dead) to 1 (new) in this game, not GTA V's 0 to 1000
bool stopped(const Vehicle& v);
bool goTo(const Ped& p, const Entity& target, float stopDistance, float pace);
bool enterVehicle(const Ped& p, const Vehicle& v, int seat, float pace);
bool armed(const Ped& p);
}
