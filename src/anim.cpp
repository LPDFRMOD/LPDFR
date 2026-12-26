// Playing the game's own animation clips (anim.h).
#include "anim.h"

#include <cmath>
#include <cstring>

namespace anim
{
namespace
{
constexpr uint64_t kPlay = 0xB818030E885E113Aull;       // PLAY_ENTITY_SCRIPTED_ANIM
constexpr uint64_t kIsPlaying = 0x593B6EB7211B62A3ull;  // IS_ENTITY_PLAYING_ANIM
constexpr uint64_t kStop = 0x2BF15FF56800C95Eull;       // STOP_ANIM_TASK
constexpr uint64_t kRequest = 0xCDE06B4B579D5D52ull;    // REQUEST_ANIM_DICT
constexpr uint64_t kLoaded = 0xFF64BF35D8009017ull;     // HAS_ANIM_DICT_LOADED
constexpr uint64_t kRemove = 0xAC5CC2B9B89CEBAFull;     // REMOVE_ANIM_DICT
constexpr uint64_t kBoneIndex = 0x3893EDB145357016ull;  // GET_ENTITY_BONE_INDEX_BY_NAME
constexpr uint64_t kBonePos = 0xCB97E35A7D305AF1ull;    // GET_WORLD_POSITION_OF_ENTITY_BONE

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}
} // namespace

bool available()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {kPlay, kIsPlaying, kStop, kRequest, kLoaded})
      if (!game::has(h))
        ok = 0;
  }
  return ok == 1;
}

bool ready(uint32_t dict)
{
  if (!available())
    return false;
  if (yes(vh::invoke<uint64_t>(kLoaded, dict)))
    return true;
  vh::invoke<void>(kRequest, dict);
  return yes(vh::invoke<uint64_t>(kLoaded, dict));
}

void drop(uint32_t dict)
{
  if (game::has(kRemove))
    vh::invoke<void>(kRemove, dict);
}

void play(const Entity& e, Clip c, const How& how)
{
  if (!available() || !game::exists(e))
    return;
  // One parameter block (0x90 bytes in build 1.0.2.1, see holster.cpp).
  alignas(16) uint8_t params[0x90] = {};
  auto put32 = [&](int at, uint32_t v) { std::memcpy(params + at, &v, 4); };
  auto putF = [&](int at, float v) { std::memcpy(params + at, &v, 4); };
  put32(0x08, c.dict);
  put32(0x0C, c.name);
  putF(0x10, how.from);
  putF(0x14, how.rate);
  putF(0x18, 1.f); // weight
  put32(0x1C, how.filter);
  putF(0x20, how.in);
  putF(0x24, how.out);
  put32(0x28, 0xFFFFFFFFu); // all of it
  put32(0x38, how.flags);
  put32(0x40, 1);
  putF(0x50, -1.f);
  vh::invoke<void>(kPlay, e, reinterpret_cast<Any>(params));
}

bool playing(const Entity& e, Clip c)
{
  return available() && game::exists(e) && yes(vh::invoke<uint64_t>(kIsPlaying, e, int32_t(c.dict), int32_t(c.name), int32_t(3)));
}

void stop(const Entity& e, Clip c)
{
  if (playing(e, c))
    vh::invoke<void>(kStop, e, int32_t(c.dict), int32_t(c.name), -4.0f);
}

bool bone(const Entity& e, const char* name, Vector3* at)
{
  if (!game::exists(e) || !game::has(kBoneIndex) || !game::has(kBonePos))
    return false;
  const int i = vh::invoke<int>(kBoneIndex, e, core::joaat(name));
  if (i < 0)
    return false;
  *at = vh::invoke<Vector3>(kBonePos, e, int32_t(i));
  const Vector3 o = game::pos(e);
  return std::isfinite(at->x) && std::isfinite(at->y) && std::isfinite(at->z) && game::dist(*at, o) < 6.f;
}
} // namespace anim
