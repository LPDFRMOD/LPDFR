// The voices of people who talk to you, heard from where they stand. What they say comes from ElevenLabs or Windows as a
// recording; streetvoice.h makes it a voice in the street. This file tells it where they are while they talk (seen from
// the camera, like the game's own sounds), which way they face, whether car windows are between you, and what walls are
// round them (rays, once a line), and plays it in stereo in short pieces, so it follows them and your camera.
//
// lpdfr.ini: voices_outside = 1 (Settings > Sound and voice).
#include "outside.h"
#include "police.h"
#include "streetvoice.h"

#include <mmsystem.h>
#include <mutex>

namespace outside
{
bool enabled = true;

namespace
{
std::mutex g_mx;
streetvoice::Place g_place;                // under g_mx
std::vector<streetvoice::Wall> g_walls;    // under g_mx
float g_scatter = 0.f;                     // under g_mx
Ped g_who;                                 // script thread
bool g_you = false;
Ped g_spoke;                               // script thread: the last one who spoke (not you), and where from
streetvoice::Place g_spokeAt;

// A car or anything else with a cabin round you.
Vehicle cabinOf(const Ped& p)
{
  constexpr uint64_t kOnBike = 0x94C74948338D2A83ull; // IS_PED_ON_ANY_BIKE
  const Vehicle v = game::vehicleOf(p);
  if (!game::exists(v) || (game::has(kOnBike) && PED::IS_PED_ON_ANY_BIKE(p)))
    return {};
  return v;
}

struct Seen
{
  streetvoice::Place place;
  Vector3 mouth{}, ear{};
};

float across(Vector3 d, Vector3 forward) // -1 left .. 1 right of where you look
{
  const float flat = std::max(0.01f, std::hypot(forward.x, forward.y)), len = std::max(0.01f, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
  return (d.x * forward.y - d.y * forward.x) / flat / len;
}

bool look(Seen* s)
{
  const Ped me = game::me();
  if (!game::exists(g_who) || !game::exists(me))
    return false;
  s->mouth = game::pos(g_who);
  s->mouth.z += 0.6f;
  s->ear = game::pos(me);
  s->ear.z += 0.6f;
  const Vector3 cam = game::camPos(), f = game::camForward();
  const Vector3 d = game::vec(s->mouth.x - cam.x, s->mouth.y - cam.y, s->mouth.z - cam.z);
  const float fromCam = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
  if (!std::isfinite(fromCam))
    return false;
  streetvoice::Place& p = s->place;
  p.side = across(d, f);
  p.ahead = (d.x * f.x + d.y * f.y + d.z * f.z) / std::max(0.01f, fromCam);
  const Vehicle mine = cabinOf(me), theirs = g_you ? mine : cabinOf(g_who);
  p.cabin = mine.valid() && theirs == mine;
  if (g_you)
  {
    // The camera is behind you, but it's you: never far, never dull.
    p.metres = std::min(fromCam, 2.5f);
    p.away = 0.1f;
    return true;
  }
  p.metres = game::dist(s->mouth, s->ear); // how far they are from you, not from the camera
  if (p.cabin)
    return true;
  const float yaw = game::heading(g_who) * 0.01745329f;
  const float flat = std::max(0.01f, std::hypot(s->ear.x - s->mouth.x, s->ear.y - s->mouth.y));
  const float facing = (-std::sin(yaw) * (s->ear.x - s->mouth.x) + std::cos(yaw) * (s->ear.y - s->mouth.y)) / flat;
  p.away = std::pow(std::max(0.f, (1.f - facing) * 0.5f), 1.5f);
  const bool close = p.metres < 4.f;
  if (theirs.valid() && close)
    p.away = std::min(p.away, 0.15f); // (a driver turns their head to whoever stands at the window)
  // Somebody you're talking to has the window down.
  p.behind = theirs.valid() && mine.valid() ? 0.9f : theirs.valid() ? (close ? 0.25f : 0.8f) : mine.valid() ? (close ? 0.35f : 0.6f) : 0.f;
  return true;
}

// The walls round them, up to 30 m away: each is a second mouth, as far behind the wall as they stand in front of it.
void feelWalls(const Seen& s)
{
  constexpr int kRays = 8, kSolid = 1 | 16; // the map and what stands on it
  constexpr float kFar = 30.f;
  std::vector<streetvoice::Wall> walls;
  std::string where;
  const Vector3 cam = game::camPos(), f = game::camForward();
  const float direct = game::dist(s.mouth, s.ear);
  int hits = 0;
  for (int i = 0; i < kRays; ++i)
  {
    const float a = 6.2831853f * float(i) / float(kRays), x = std::cos(a), y = std::sin(a);
    Vector3 at{};
    if (!game::solidAt(s.mouth, game::vec(s.mouth.x + x * kFar, s.mouth.y + y * kFar, s.mouth.z), kSolid, g_who, &at))
      continue;
    const float w = game::dist(s.mouth, at);
    if (!std::isfinite(w) || w < 0.3f || w > kFar + 1.f)
      continue;
    ++hits;
    const Vector3 image = game::vec(s.mouth.x + x * w * 2.f, s.mouth.y + y * w * 2.f, s.mouth.z);
    walls.push_back({std::max(0.f, game::dist(image, s.ear) - direct), across(game::vec(image.x - cam.x, image.y - cam.y, image.z - cam.z), f)});
    where += core::fmt(" %.0f", w);
  }
  Vector3 at{};
  const bool roof = game::solidAt(s.mouth, game::vec(s.mouth.x, s.mouth.y, s.mouth.z + 12.f), kSolid, g_who, &at);
  std::sort(walls.begin(), walls.end(), [](const auto& a, const auto& b) { return a.way < b.way; });
  const float scatter = std::min(1.f, float(hits) / float(kRays) + (roof ? 0.3f : 0.f));
  core::log("voice: from %.1f m, side %.2f%s%s, walls at%s m%s", s.place.metres, s.place.side, s.place.cabin ? ", in the car with you" : "",
            s.place.behind > 0.f ? ", behind a window" : "", where.empty() ? " no" : where.c_str(), roof ? ", under a roof" : "");
  std::lock_guard<std::mutex> lock(g_mx);
  g_walls = std::move(walls);
  g_scatter = scatter;
}
} // namespace

void start(const Ped& who, bool you)
{
  g_who = who;
  g_you = you;
  Seen s;
  const bool there = look(&s);
  {
    std::lock_guard<std::mutex> lock(g_mx);
    // (Gone by the time their line starts: from where they were last heard, not from right in front of you.)
    g_place = there ? s.place : !you && who.valid() && who == g_spoke ? g_spokeAt : streetvoice::Place{};
    g_walls.clear();
    g_scatter = 0.f;
  }
  if (there && !you)
    g_spoke = who, g_spokeAt = s.place;
  if (there && enabled && !s.place.cabin)
    feelWalls(s);
}

void tick()
{
  Seen s;
  if (!enabled || !look(&s))
    return; // (gone: the voice stays where it was)
  std::lock_guard<std::mutex> lock(g_mx);
  const bool cabin = g_place.cabin;
  g_place = s.place;
  g_place.cabin = cabin; // (a line that began in the car is one of the car's)
  if (!g_you)
    g_spoke = g_who, g_spokeAt = g_place;
}

void shape(std::vector<float>& words)
{
  bool cabin = false;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    cabin = g_place.cabin;
  }
  streetvoice::project(words, !cabin);
}

bool play(std::vector<float> words, float gain, const volatile long* stop)
{
  constexpr int kBlock = 441, kBlocks = 6; // 20 ms each, 120 ms ahead
  WAVEFORMATEX wf{};
  wf.wFormatTag = WAVE_FORMAT_PCM;
  wf.nChannels = 2;
  wf.nSamplesPerSec = DWORD(streetvoice::kRate);
  wf.wBitsPerSample = 16;
  wf.nBlockAlign = 4;
  wf.nAvgBytesPerSec = wf.nSamplesPerSec * 4;
  HWAVEOUT h = nullptr;
  if (words.empty() || waveOutOpen(&h, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
    return false;
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  streetvoice::Street street;
  auto now = [] {
    std::lock_guard<std::mutex> lock(g_mx);
    return g_place;
  };
  {
    const streetvoice::Place p = now();
    std::lock_guard<std::mutex> lock(g_mx);
    street.begin(p, g_walls, g_scatter);
  }
  words.resize(words.size() + street.rest(), 0.f);
  std::vector<int16_t> pcm(size_t(kBlock * 2 * kBlocks));
  std::vector<float> out(size_t(kBlock) * 2);
  WAVEHDR hdr[kBlocks] = {};
  bool ok = true;
  for (int i = 0; i < kBlocks; ++i)
  {
    hdr[i].lpData = reinterpret_cast<LPSTR>(&pcm[size_t(i * kBlock * 2)]);
    hdr[i].dwBufferLength = DWORD(kBlock * 4);
    ok = ok && waveOutPrepareHeader(h, &hdr[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR;
    hdr[i].dwFlags |= WHDR_DONE;
  }
  int waited = 0;
  for (size_t at = 0, turn = 0; ok && at < words.size() && !*stop;)
  {
    WAVEHDR& b = hdr[turn % kBlocks];
    if (!(b.dwFlags & WHDR_DONE))
    {
      if (++waited > 600) // (3 s and nothing played: the device is gone)
        break;
      Sleep(5);
      continue;
    }
    waited = 0;
    const size_t n = std::min(size_t(kBlock), words.size() - at);
    street.next(&words[at], n, now(), out.data());
    int16_t* const to = reinterpret_cast<int16_t*>(b.lpData);
    for (size_t i = 0; i < size_t(kBlock) * 2; ++i)
    {
      const float x = i < n * 2 ? out[i] * gain : 0.f, a = std::fabs(x);
      to[i] = int16_t(std::copysign(a < 0.7f ? a : 0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), x) * 32000.f);
    }
    b.dwFlags &= ~DWORD(WHDR_DONE);
    ok = waveOutWrite(h, &b, sizeof(WAVEHDR)) == MMSYSERR_NOERROR;
    at += n;
    ++turn;
  }
  for (int i = 0; ok && i < 40 && !*stop; ++i) // the last pieces play out
  {
    bool all = true;
    for (const WAVEHDR& b : hdr)
      all = all && (b.dwFlags & WHDR_DONE);
    if (all)
      break;
    Sleep(5);
  }
  waveOutReset(h);
  for (WAVEHDR& b : hdr)
    waveOutUnprepareHeader(h, &b, sizeof(WAVEHDR));
  waveOutClose(h);
  return true;
}
} // namespace outside
