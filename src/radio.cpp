#include "radio.h"
#include "eleven.h"
#include "hud.h"
#include "police.h"

#include <mmsystem.h>
#include <objbase.h>
#include <sapi.h>

#include <deque>
#include <memory>
#include <mutex>

namespace radio
{
bool voice = true, sounds = true, chatter = true;
int pedVoices = 0;
int volume = 80;

namespace
{
constexpr int kRate = 22050;

// GUIDs written out here so no SAPI import library is needed.
const GUID kClsidSpVoice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
const GUID kIidSpVoice = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
const GUID kClsidSpStream = {0x715D9C59, 0x4442, 0x11D2, {0x96, 0x05, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0x28}};
const GUID kIidSpStream = {0x12E3CCA9, 0x7518, 0x44C5, {0xA5, 0xE7, 0xBA, 0x5A, 0x79, 0xCB, 0x92, 0x9E}};
const GUID kWaveFormatEx = {0xC31ADBAE, 0x527F, 0x4FF5, {0xA2, 0x30, 0xF6, 0x2B, 0xB6, 0x1F, 0xF7, 0x0C}};

// ElevenLabs speech for a queued line, fetched ahead on its own thread as soon as the line is queued (a request
// can take seconds: fetching it while holding the one audio channel kept every other voice waiting). The line
// plays it when its turn comes; still not there 2 s later, the Windows voice says it instead.
struct Fetch
{
  std::string text;
  uint64_t seed = 0;
  bool male = false, dispatcher = false;
  volatile LONG done = 0;    // words are filled in (empty: ElevenLabs couldn't); read with isDone
  volatile LONG dropped = 0; // the line went stale or was played without it: no need to fetch
  std::vector<float> words;
};
using FetchPtr = std::shared_ptr<Fetch>;

std::deque<std::string> g_queue;
std::deque<double> g_queueAt; // when each radio line was queued (one audio channel: the oldest line goes first)
std::deque<FetchPtr> g_queueFetch; // its ElevenLabs speech being fetched (null: none)
struct PedLine
{
  std::string xml, text; // SAPI markup (pitch, pace), and the plain words for ElevenLabs
  float gain;
  uint64_t seed;
  bool male;
  double at = 0;  // when it was queued
  std::string who; // their subtitle (shown when the voice starts): name, mood (-1 an officer); "" none (too far)
  int mood = 0;
  FetchPtr fetch;
};
// Lately said, to drop repeats: radio lines (30 s) and a person's lines (20 s, by who and what).
std::deque<std::pair<std::string, double>> g_recentSaid;
double g_gapUntil = 0;   // a breath between two lines (no line starts on top of the end of another)
bool g_wasTalking = false;
std::deque<PedLine> g_pedQueue;
volatile LONG g_pedBusy = 0;
volatile LONG g_voiceBusy = 0;
volatile LONG g_sfxThreads = 0;
volatile LONG g_ttsFails = 0;  // in a row; after 3 the voice stays off until you switch it on again
volatile LONG g_stop = 0;      // set when the plugin unloads: workers stop playing and finish
volatile LONG g_workers = 0;   // worker threads still running code in this module
double g_nextChatter = 0;
double g_quietUntil = 0; // the dispatcher waits for your chirp or an alert tone to finish
std::string g_callsign;

struct Later
{
  double at;
  std::function<void()> fn;
};
std::vector<Later> g_later;

// ---- Sound synthesis (22 kHz mono, floats -1..1) ----
struct Rng
{
  uint32_t s = 0x1234567u;
  float next()
  {
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return float(s & 0xFFFF) / 32767.5f - 1.f;
  }
};

void tone(std::vector<float>& out, float hz, float seconds, float amp)
{
  const int n = int(seconds * kRate);
  const int fade = std::min(n / 4, kRate / 400);
  for (int i = 0; i < n; ++i)
  {
    float env = 1.f;
    if (i < fade)
      env = float(i) / float(fade);
    else if (i > n - fade)
      env = float(n - i) / float(fade);
    out.push_back(amp * env * std::sin(6.2831853f * hz * float(i) / kRate));
  }
}

void noise(std::vector<float>& out, float seconds, float amp, bool decay, Rng& rng)
{
  const int n = int(seconds * kRate);
  float lp = 0;
  for (int i = 0; i < n; ++i)
  {
    lp += 0.35f * (rng.next() - lp);
    const float env = decay ? std::pow(1.f - float(i) / float(n), 2.f) : 1.f;
    out.push_back(amp * env * lp * 1.8f);
  }
}

void silence(std::vector<float>& out, float seconds)
{
  out.insert(out.end(), size_t(seconds * kRate), 0.f);
}

// A handheld radio: narrow band (about 350-2800 Hz), driven a little hard, with a hiss under it.
void radioFilter(std::vector<float>& s, Rng& rng)
{
  const float dt = 1.f / kRate;
  const float rcHp = 1.f / (6.2831853f * 350.f), aHp = rcHp / (rcHp + dt);
  const float rcLp = 1.f / (6.2831853f * 2800.f), aLp = dt / (rcLp + dt);
  float hpY = 0, hpX = 0, lp1 = 0, lp2 = 0;
  for (float& x : s)
  {
    hpY = aHp * (hpY + x - hpX);
    hpX = x;
    lp1 += aLp * (hpY - lp1);
    lp2 += aLp * (lp1 - lp2);
    float y = std::tanh(lp2 * 2.6f) * 0.85f;
    y += rng.next() * 0.018f;
    y = std::round(y * 110.f) / 110.f; // a touch of grit
    x = y;
  }
}

std::vector<int16_t> toPcm(const std::vector<float>& s, float gain)
{
  std::vector<int16_t> pcm(s.size());
  for (size_t i = 0; i < s.size(); ++i)
    pcm[i] = int16_t(std::max(-1.f, std::min(1.f, s[i] * gain)) * 32000.f);
  return pcm;
}

void play(const std::vector<int16_t>& pcm)
{
  if (pcm.empty())
    return;
  WAVEFORMATEX wf{};
  wf.wFormatTag = WAVE_FORMAT_PCM;
  wf.nChannels = 1;
  wf.nSamplesPerSec = kRate;
  wf.wBitsPerSample = 16;
  wf.nBlockAlign = 2;
  wf.nAvgBytesPerSec = kRate * 2;
  HWAVEOUT h = nullptr;
  if (waveOutOpen(&h, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
    return;
  WAVEHDR hdr{};
  hdr.lpData = reinterpret_cast<LPSTR>(const_cast<int16_t*>(pcm.data()));
  hdr.dwBufferLength = DWORD(pcm.size() * 2);
  if (waveOutPrepareHeader(h, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR)
  {
    if (waveOutWrite(h, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR)
      for (int waited = 0; !(hdr.dwFlags & WHDR_DONE) && waited < 30000 && !g_stop; waited += 10)
        Sleep(10);
    waveOutReset(h);
    waveOutUnprepareHeader(h, &hdr, sizeof(hdr));
  }
  waveOutClose(h);
}

std::wstring widen(const std::string& s)
{
  if (s.empty())
    return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &w[0], n);
  return w;
}

// Text to 22 kHz mono samples through SAPI. Empty when Windows has no voice.
std::vector<float> speak(const std::string& text, bool xml = false)
{
  std::vector<float> out;
  ISpVoice* v = nullptr;
  ISpStream* sp = nullptr;
  IStream* mem = nullptr;
  if (FAILED(CoCreateInstance(kClsidSpVoice, nullptr, CLSCTX_ALL, kIidSpVoice, reinterpret_cast<void**>(&v))))
    return out;
  WAVEFORMATEX wf{};
  wf.wFormatTag = WAVE_FORMAT_PCM;
  wf.nChannels = 1;
  wf.nSamplesPerSec = kRate;
  wf.wBitsPerSample = 16;
  wf.nBlockAlign = 2;
  wf.nAvgBytesPerSec = kRate * 2;
  if (SUCCEEDED(CoCreateInstance(kClsidSpStream, nullptr, CLSCTX_ALL, kIidSpStream, reinterpret_cast<void**>(&sp))) &&
      SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &mem)) && SUCCEEDED(sp->SetBaseStream(mem, kWaveFormatEx, &wf)) &&
      SUCCEEDED(v->SetOutput(sp, TRUE)))
  {
    v->SetRate(2);
    v->SetVolume(100);
    const std::wstring w = widen(text);
    if (SUCCEEDED(v->Speak(w.c_str(), xml ? DWORD(SPF_IS_XML) : DWORD(SPF_DEFAULT), nullptr)))
    {
      LARGE_INTEGER zero{};
      ULARGE_INTEGER end{};
      mem->Seek(zero, STREAM_SEEK_CUR, &end);
      HGLOBAL g = nullptr;
      if (SUCCEEDED(GetHGlobalFromStream(mem, &g)) && g)
      {
        const int16_t* p = static_cast<const int16_t*>(GlobalLock(g));
        const size_t n = size_t(end.QuadPart / 2);
        if (p)
        {
          out.reserve(n);
          for (size_t i = 0; i < n; ++i)
            out.push_back(float(p[i]) / 32768.f);
          GlobalUnlock(g);
        }
      }
    }
  }
  if (sp)
    sp->Release();
  if (mem)
    mem->Release();
  v->Release();
  return out;
}

std::vector<float> keyUp(Rng& rng)
{
  std::vector<float> s;
  tone(s, 1450.f, 0.075f, 0.28f);
  silence(s, 0.02f);
  noise(s, 0.06f, 0.22f, false, rng);
  return s;
}

std::vector<float> squelchTail(Rng& rng)
{
  std::vector<float> s;
  silence(s, 0.05f);
  noise(s, 0.20f, 0.32f, true, rng);
  return s;
}

// Background threads. Each one holds a reference to this module and lets go of it as its very last step
// (FreeLibraryAndExitThread), so a plugin reload can never unmap code a sound thread is about to run (a
// thread created just before the unload can't even start until the unload finishes: waiting for it there
// would never work). g_stop ends playback early when the plugin is going away.
template <typename Fn> bool runDetached(Fn fn)
{
  if (g_stop)
    return false;
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&radio::tick), &self))
    return false;
  struct Job
  {
    Fn fn;
    HMODULE self;
  };
  Job* job = new Job{fn, self};
  InterlockedIncrement(&g_workers);
  HANDLE t = CreateThread(
      nullptr, 0,
      [](LPVOID p) -> DWORD {
        Job* j = static_cast<Job*>(p);
        HMODULE m = j->self;
        if (!g_stop)
          j->fn();
        delete j;
        InterlockedDecrement(&g_workers);
        FreeLibraryAndExitThread(m, 0);
        return 0;
      },
      job, 0, nullptr);
  if (!t)
  {
    delete job;
    InterlockedDecrement(&g_workers);
    FreeLibrary(self);
    return false;
  }
  CloseHandle(t);
  return true;
}

// ---- ElevenLabs prefetch ----
std::mutex g_fetchMx;
std::deque<FetchPtr> g_fetchJobs; // under g_fetchMx
int g_fetchWorkers = 0;           // under g_fetchMx
constexpr int kMaxFetchWorkers = 2; // two at once: one slow request doesn't hold up the next line's

bool isDone(const FetchPtr& f)
{
  // A full barrier: the words written before done was set are seen once it reads 1.
  return InterlockedCompareExchange(&f->done, 0, 0) != 0;
}

void dropFetch(const FetchPtr& f)
{
  if (f)
    InterlockedExchange(&f->dropped, 1);
}

void fetchWorker()
{
  for (;;)
  {
    FetchPtr f;
    {
      std::lock_guard<std::mutex> lock(g_fetchMx);
      if (g_fetchJobs.empty() || g_stop)
      {
        --g_fetchWorkers;
        return;
      }
      f = g_fetchJobs.front();
      g_fetchJobs.pop_front();
    }
    if (!f->dropped && !g_stop && eleven::enabled())
    {
      const std::string id = f->dispatcher ? eleven::dispatcherVoice() : eleven::voiceFor(f->seed, f->male);
      f->words = eleven::speak(f->text, id);
    }
    InterlockedExchange(&f->done, 1);
  }
}

// Starts fetching a line's ElevenLabs speech; null when ElevenLabs is off (the Windows voice says it).
FetchPtr prefetch(const std::string& text, bool dispatcher, uint64_t seed = 0, bool male = false)
{
  if (g_stop || !eleven::enabled())
    return nullptr;
  FetchPtr f = std::make_shared<Fetch>();
  f->text = text;
  f->dispatcher = dispatcher;
  f->seed = seed;
  f->male = male;
  bool start = false;
  {
    std::lock_guard<std::mutex> lock(g_fetchMx);
    // A backlog (the network is down): the oldest jobs are given up, their lines get the Windows voice.
    while (g_fetchJobs.size() >= 8)
    {
      InterlockedExchange(&g_fetchJobs.front()->done, 1);
      g_fetchJobs.pop_front();
    }
    g_fetchJobs.push_back(f);
    if (g_fetchWorkers < kMaxFetchWorkers && g_fetchWorkers < int(g_fetchJobs.size()))
      ++g_fetchWorkers, start = true;
  }
  if (start && !runDetached([] { fetchWorker(); }))
  {
    std::lock_guard<std::mutex> lock(g_fetchMx);
    --g_fetchWorkers;
  }
  return f;
}

// On a play thread when the line's turn has come: its ElevenLabs words, waiting up to 2 s for them; empty when
// there were none (or not in time: the Windows voice then).
std::vector<float> awaitFetch(const FetchPtr& f)
{
  if (!f)
    return {};
  for (int waited = 0; !isDone(f) && !g_stop && waited < 2000; waited += 10)
    Sleep(10);
  if (!isDone(f))
  {
    dropFetch(f);
    return {};
  }
  return f->words;
}

std::string xmlEscape(const std::string& s)
{
  std::string out;
  for (char c : s)
  {
    if (c == '&')
      out += "&amp;";
    else if (c == '<')
      out += "&lt;";
    else if (c == '>')
      out += "&gt;";
    else
      out += c;
  }
  return out;
}

// A person talking in front of you: plain voice (no radio), their own pitch, quieter farther away.
void startPed(const PedLine& line)
{
  const float gain = line.gain * float(volume) / 100.f;
  const PedLine l = line;
  if (!runDetached([l, gain] {
        // ElevenLabs first (their own voice from your account, fetched when the line was queued), the Windows
        // voice when it can't.
        std::vector<float> words = awaitFetch(l.fetch);
        if (words.empty() && g_ttsFails < 3 && !g_stop)
        {
          const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
          words = SUCCEEDED(co) ? speak(l.xml, true) : std::vector<float>{};
          if (SUCCEEDED(co))
            CoUninitialize();
        }
        if (!words.empty() && !g_stop)
          play(toPcm(words, gain));
        InterlockedExchange(&g_pedBusy, 0);
      }))
    InterlockedExchange(&g_pedBusy, 0);
}

void startVoice(const std::string& text, const FetchPtr& fetch)
{
  const float gain = float(volume) / 100.f;
  const bool tts = voice;
  if (!runDetached([text, gain, tts, fetch] {
        Rng rng;
        rng.s ^= GetTickCount();
        std::vector<float> s = keyUp(rng);
        std::vector<float> words;
        if (tts)
          words = awaitFetch(fetch);
        if (tts && words.empty() && g_ttsFails < 3 && !g_stop)
        {
          const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
          words = SUCCEEDED(co) ? speak(text) : std::vector<float>{};
          if (SUCCEEDED(co))
            CoUninitialize();
          if (words.empty())
            InterlockedIncrement(&g_ttsFails);
          else
            InterlockedExchange(&g_ttsFails, 0);
        }
        if (!words.empty())
        {
          radioFilter(words, rng);
          s.insert(s.end(), words.begin(), words.end());
        }
        const std::vector<float> tail = squelchTail(rng);
        s.insert(s.end(), tail.begin(), tail.end());
        play(toPcm(s, gain));
        InterlockedExchange(&g_voiceBusy, 0);
      }))
    InterlockedExchange(&g_voiceBusy, 0);
}

struct District
{
  const char* name;
  float x, y;
};
// Centres of the named districts in the GTA VI landmarks data (map.gtadb.org, CC BY 4.0).
const District kDistricts[] = {
    {"the Airport", -2578, -564},      {"Ambrosia", -2753, 4076},        {"Balsero", -2269, 536},
    {"Bayside", -416, 970},            {"Belville", -1300, 2833},        {"Buckskin", -3842, 717},
    {"Capri", -6799, 148},             {"Crosstown", -582, 1298},        {"the Decor District", -252, 2195},
    {"Downtown", -607, -156},          {"Emerald Springs", -4084, 2311}, {"Grayson", -5679, 6766},
    {"Hamlet", -2614, -3248},          {"Kelly County", -5268, 3844},    {"Key Lento", -2453, -5787},
    {"La Perle", -1047, 1344},         {"Leonard County", -1011, 3950},  {"Little Cuba", -1192, 76},
    {"Lummox County", -3194, 7006},    {"Mariana County", -4356, -3791}, {"Millport", -1041, 6498},
    {"Ocean Beach", 1746, 782},        {"Peacock Bay", -1162, -1836},    {"Peregrine Bay", -1593, -3547},
    {"Port Gellhorn", -6598, 3742},    {"Rockridge", -1259, 907},        {"Salton", -1521, -348},
    {"Shoreline", -171, 79},           {"Southside", -1831, -2139},      {"Southwind", -6376, -6394},
    {"Stockyard", -356, 1793},         {"Tequesta Retreat", -183, -1069}, {"Tequesta", -873, -1061},
    {"Vice-Dale County", 90, 209},     {"Waning Sands", -158, 4197},     {"Washington Beach", 1787, 1870},
    {"Washington Island", 1536, 2086}, {"Watson Bay", -4980, -3283},
};

const char* const kPhonetic[] = {"Adam", "Boy",  "Charles", "David",  "Edward", "Frank", "George", "Henry",
                                 "John", "King", "Lincoln", "Mary",   "Nora",   "Ocean", "Paul",   "Robert",
                                 "Sam",  "Tom",  "Union",   "Victor", "William"};

// What dispatch says to other units now and then (radio_chatter): the everyday traffic of a South Florida
// county, some serious, some only in Leonida. %s is a district away from you.
const char* const kChatter[] = {
    "Any unit in %s, report of a loud party. Caller is a neighbor.",
    "All units, be on the lookout for a dark sedan, last seen in %s, wanted in connection with a robbery.",
    "Any unit available, alarm activation at a business in %s. Keyholder is en route.",
    "Units in %s, traffic hazard reported, debris in the roadway.",
    "Any unit in %s, report of a suspicious vehicle parked for several hours.",
    "All units, missing juvenile, last seen in %s, wearing a red shirt.",
    "Any unit near %s, caller reports a man shouting at traffic.",
    "Units in %s, minor traffic collision, no injuries reported.",
    "All units, be advised, power outage reported in %s. Traffic signals are out.",
    "Any unit in %s, report of shoplifting, suspect has left the area on foot.",
    "Any unit in %s, caller reports an alligator in a backyard pool. Wildlife has been notified. Do not attempt to remove it yourselves.",
    "Units in %s, report of an iguana fell from a tree onto a parked car. Owner is requesting a report for insurance.",
    "Any unit in %s, a caller says a man is walking a goat on a leash down the middle of the road.",
    "All units, shots fired reported in %s. Multiple callers. Use caution, no further description at this time.",
    "Any unit in %s, armed robbery just occurred at a gas station. Suspect fled on foot with a black backpack.",
    "Units in %s, report of a male on a jet ski in a canal, wake is damaging docks. Marine unit is tied up.",
    "Any unit in %s, caller reports a golf cart driving on the shoulder of the highway. Occupants are not wearing shirts.",
    "All units, silver alert. Elderly male with memory problems, last seen leaving a care home in %s in a white minivan.",
    "Any unit in %s, noise complaint, rooster crowing since four a.m. Caller says this is the third week.",
    "Units in %s, report of a vehicle in a canal. Fire rescue is en route. Unknown if occupied.",
    "Any unit in %s, a caller reports her neighbor is grilling on a balcony and the smoke alarm will not stop.",
    "All units, be on the lookout for a stolen center console boat, white hull, twin outboards, last seen leaving a marina in %s.",
    "Any unit in %s, possible overdose in a parked car. Fire rescue is staging.",
    "Units in %s, report of a fight in a nightclub parking lot. Security is holding one party.",
    "Any unit in %s, caller reports a man selling coconuts in traffic at a red light. He is reportedly very aggressive about it.",
    "All units, hit and run in %s, gray pickup with front end damage, headed toward the causeway.",
    "Any unit in %s, report of a python in a laundry room. Caller is standing on the dryer.",
    "Units in %s, street flooding at the underpass. Several vehicles stalled. Advise traffic to use an alternate route.",
    "Any unit in %s, domestic disturbance, caller hung up. Callback went to voicemail.",
    "Any unit in %s, a caller says a flamingo lawn ornament was stolen from her yard. She would like it dusted for prints.",
    "All units, be advised, a cruise ship is unloading at the port. Expect heavy traffic and tourists on foot downtown.",
    "Units in %s, report of juveniles setting off fireworks on a rooftop.",
    "Any unit in %s, residential burglary alarm, rear door. No response from the homeowner.",
    "Any unit in %s, caller reports a manatee in distress near a boat ramp. Wildlife has been notified.",
    "Units in %s, suspicious person checking car door handles in a parking garage.",
    "All units, attempt to locate a white sports car racing on the expressway near %s, speeds over one hundred.",
    "Any unit in %s, a caller states a man in a cape is directing traffic. He is reportedly doing a good job.",
    "Units in %s, a tourist reports his rental scooter was stolen while he was in the ocean.",
    "Any unit in %s, caller says her ex is sitting outside in a car and will not leave. Restraining order on file.",
    "All units, heat advisory in effect. Check on anyone sleeping outside in %s.",
    "Any unit in %s, report of a vehicle on fire in a parking lot. Fire rescue is en route.",
    "Units in %s, a bar is refusing to let a patron leave until he pays his tab. Patron says the drinks were watered down.",
    "Any unit in %s, possible drowning at the beach. Lifeguards are on scene. Fire rescue is en route.",
    "All units, be on the lookout for a red motorcycle, no plate, fled from a traffic stop in %s.",
    "Any unit in %s, caller reports a raccoon has taken over a food truck. Owner is outside and very upset.",
    "Units in %s, two drivers fighting over a parking spot at the beach. One is holding a boogie board.",
    "Any unit in %s, report of a man fishing off the bridge with a cast net. Caller states he is catching nothing.",
    "Any unit in %s, a caller says someone is flying a drone outside her window. Third call tonight.",
    "All units, a gas leak reported in %s. Fire rescue is on scene. Avoid the area.",
    "Units in %s, check the welfare of a man sleeping on a bus bench for several hours.",
    "Any unit in %s, a vendor reports someone paid for a hot dog with a fake bill and then ate it in front of him.",
    "Any unit in %s, burglary to a vehicle. Window smashed, a laptop taken. Happened within the last ten minutes.",
    "All units, be advised, hurricane watch issued for the coast. Expect evacuations to start in %s if it upgrades.",
    "Units in %s, report of a male on a bicycle snatching purses. Last seen headed toward the boardwalk.",
    "Any unit in %s, caller reports her neighbor has been mowing the lawn at three in the morning.",
    "Any unit in %s, a wedding party is blocking the road for photos. Bride says she has a permit. She does not.",
    "Units in %s, armed subject barricaded inside a residence. SWAT has been notified. Set up a perimeter only.",
    "Any unit in %s, a caller says a parrot has been yelling for help for an hour. Callback states the parrot does this.",
    "All units, the stolen vehicle from earlier has been recovered in %s. Abandoned, no suspects.",
    "Any unit in %s, report of a strong-arm robbery at an ATM. Victim is a tourist, minor injuries.",
    "Units in %s, traffic light out at a major intersection. Request a unit to direct traffic until public works arrives.",
    "Any unit in %s, caller states a man is riding a horse through a drive-thru. The restaurant will not serve him.",
    "Any unit in %s, report of kids jumping off the drawbridge while it is opening.",
    "All units, be on the lookout for a gray van involved in catalytic converter thefts in %s.",
    "Any unit in %s, caller reports a small boat taking on water close to shore. Coast Guard has been notified.",
    "Units in %s, a man is refusing to get off a city bus. He says it is his bus now.",
    "Any unit in %s, report of a car on the sidewalk outside a nightclub. Driver is asleep at the wheel. Engine is running.",
    "All units, be advised, the expressway is shut down in both directions near %s for a crash with injuries.",
    "Any unit in %s, a caller says someone stole his entire boat trailer. The boat was still on it.",
    "Units in %s, two men arguing over a lottery ticket outside a convenience store.",
    "Any unit in %s, juvenile with a pellet gun reported in a park. Caller states it looks real. Use caution.",
    "Any unit in %s, report of a cat stuck in a palm tree. Fire rescue states the cat will come down on its own.",
    "All units, ten-four, radio check complete. Disregard the previous traffic.",
    "All units, a reminder, roll call for the next shift has been moved to the main station.",
};
}

void load(const core::Ini& ini)
{
  voice = ini.geti("radio_voice", 1) != 0;
  sounds = ini.geti("sounds", 1) != 0;
  chatter = ini.geti("radio_chatter", 1) != 0;
  {
    const std::string v = ini.get("ped_voices", "game");
    pedVoices = v == "windows" ? 1 : v == "off" || v == "0" ? 2 : 0;
  }
  volume = std::max(0, std::min(100, ini.geti("radio_volume", 80)));
  eleven::load(ini);
  const std::string saved = ini.get("callsign");
  if (!saved.empty())
    g_callsign = saved;
  if (g_callsign.empty())
    g_callsign = core::fmt("%d-%s-%d", core::randInt(1, 9),
                           kPhonetic[core::randInt(0, int(sizeof(kPhonetic) / sizeof(kPhonetic[0])) - 1)],
                           core::randInt(10, 39));
}

void save(core::Ini& ini)
{
  ini.seti("radio_voice", voice ? 1 : 0);
  ini.seti("sounds", sounds ? 1 : 0);
  ini.seti("radio_chatter", chatter ? 1 : 0);
  ini.set("ped_voices", pedVoices == 1 ? "windows" : pedVoices == 2 ? "off" : "game");
  ini.seti("radio_volume", volume);
  ini.set("callsign", g_callsign);
}

void resetVoice()
{
  InterlockedExchange(&g_ttsFails, 0);
}

void shutdown(bool)
{
  // Under the loader lock: never wait here. Running sounds stop within 10 ms; the threads keep the module
  // loaded until they are done.
  InterlockedExchange(&g_stop, 1);
  core::flushLog(true);
}

void drain()
{
  // Before a reload (not under the loader lock): stop sounds and let the threads finish.
  InterlockedExchange(&g_stop, 1);
  for (int waited = 0; g_workers > 0 && waited < 1500; waited += 5)
    Sleep(5);
  core::flushLog(true);
}

void pedSay(const Ped& p, const std::string& line, bool fallback)
{
  if (line.empty() || !game::exists(p))
    return;
  core::log("%s says: %s", game::ref(p).c_str(), line.c_str());
  // Said near you: a subtitle with their name and mood (officers in blue): shown when the voice starts (with no
  // voice, at once).
  const bool caption = game::distTo(p) < 40.f;
  const std::string who = caption ? persona::name(p) : std::string();
  const int mood = game::isCop(p) ? -1 : persona::of(p).attitude;
  // Windows voices: always. Game voices: only when the game had no line for this (fallback).
  const float d = game::distTo(p);
  if (pedVoices == 2 || (pedVoices == 0 && !fallback) || d > 35.f)
  {
    if (caption)
      hud::dialogue(who, mood, line);
    return;
  }
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  const bool male = !game::has(kIsPedMale) || PED::IS_PED_MALE(p) != FALSE;
  // Each person keeps their own pitch and pace.
  const uint64_t seed = core::mix64(p.a ^ core::mix64(p.b));
  const int pitch = int(seed % 13) - 6;   // -6 .. +6
  const int rate = int((seed >> 8) % 5) - 1; // -1 .. +3
  PedLine l;
  l.xml = core::fmt("<voice required=\"Gender=%s\"><rate absspeed=\"%d\"><pitch absmiddle=\"%d\">%s</pitch></rate></voice>",
                    male ? "Male" : "Female", rate, pitch, xmlEscape(line).c_str());
  l.gain = std::max(0.25f, 1.f - d / 40.f);
  l.text = line;
  l.seed = seed;
  l.male = male;
  // The same person saying the same thing again within 20 s: once is enough.
  const double now = core::now();
  const std::string key = core::fmt("%016llX:", (unsigned long long)seed) + line;
  for (const auto& r : g_recentSaid)
    if (r.first == key && now - r.second < 20.0)
      return;
  g_recentSaid.push_back({key, now});
  l.at = now;
  l.who = who;
  l.mood = mood;
  l.fetch = prefetch(line, false, seed, male);
  if (g_pedQueue.size() >= 3)
    dropFetch(g_pedQueue.front().fetch), g_pedQueue.pop_front();
  g_pedQueue.push_back(l);
}

void say(const std::string& spoken, bool force)
{
  // Not twice: a line already waiting, or said in the last 30 s, isn't said (or shown) again (unless it's an answer
  // to something you just did: force).
  const double now = core::now();
  while (!g_recentSaid.empty() && now - g_recentSaid.front().second > 60.0)
    g_recentSaid.pop_front();
  if (std::find(g_queue.begin(), g_queue.end(), spoken) != g_queue.end())
    return;
  if (!force)
    for (const auto& r : g_recentSaid)
      if (r.first == spoken && now - r.second < 30.0)
        return;
  g_recentSaid.push_back({spoken, now});
  core::log("radio: %s", spoken.c_str());
  // On the radio card as the voice starts (typed as it comes in); with no voice, at once.
  if (!voice && !sounds)
  {
    hud::radio("DISPATCH", spoken);
    return;
  }
  if (g_queue.size() >= 4)
    dropFetch(g_queueFetch.front()), g_queue.pop_front(), g_queueAt.pop_front(), g_queueFetch.pop_front();
  g_queue.push_back(spoken);
  g_queueAt.push_back(now);
  g_queueFetch.push_back(voice ? prefetch(spoken, true) : nullptr);
}

void chirp()
{
  g_quietUntil = std::max(g_quietUntil, core::now() + 0.45);
  if (!sounds || g_sfxThreads >= 3)
    return;
  const float gain = float(volume) / 100.f;
  InterlockedIncrement(&g_sfxThreads);
  if (!runDetached([gain] {
        Rng rng;
        std::vector<float> s = keyUp(rng);
        play(toPcm(s, gain * 0.8f));
        InterlockedDecrement(&g_sfxThreads);
      }))
    InterlockedDecrement(&g_sfxThreads);
}

void sfx(Sfx kind)
{
  if (kind == Sfx::Alert)
    g_quietUntil = std::max(g_quietUntil, core::now() + 1.3);
  if (!sounds || g_sfxThreads >= 3)
    return;
  const float gain = float(volume) / 100.f;
  InterlockedIncrement(&g_sfxThreads);
  if (!runDetached([kind, gain] {
        std::vector<float> s;
        switch (kind)
        {
        case Sfx::Move:
          tone(s, 1900.f, 0.018f, 0.10f);
          break;
        case Sfx::Select:
          tone(s, 1000.f, 0.03f, 0.16f);
          tone(s, 1500.f, 0.04f, 0.16f);
          break;
        case Sfx::Back:
          tone(s, 1500.f, 0.03f, 0.14f);
          tone(s, 1000.f, 0.04f, 0.14f);
          break;
        case Sfx::Open:
          tone(s, 1200.f, 0.035f, 0.15f);
          tone(s, 1800.f, 0.05f, 0.15f);
          break;
        case Sfx::Close:
          tone(s, 1800.f, 0.035f, 0.13f);
          tone(s, 1200.f, 0.05f, 0.13f);
          break;
        case Sfx::Alert:
          for (int i = 0; i < 3; ++i)
          {
            tone(s, 880.f, 0.09f, 0.22f);
            tone(s, 1320.f, 0.09f, 0.22f);
          }
          break;
        }
        play(toPcm(s, gain));
        InterlockedDecrement(&g_sfxThreads);
      }))
    InterlockedDecrement(&g_sfxThreads);
}

void tick(double now)
{
  core::flushLog();
  for (size_t i = 0; i < g_later.size();)
  {
    if (now >= g_later[i].at)
    {
      std::function<void()> fn = std::move(g_later[i].fn);
      g_later.erase(g_later.begin() + long(i));
      fn(); // may add more
      continue;
    }
    ++i;
  }
  // One voice at a time: the radio and the people around you (your partner, suspects) take turns, the line queued
  // first going first, and none starts until the last has finished (and a breath after it).
  const bool talking = g_pedBusy != 0 || g_voiceBusy != 0;
  if (g_wasTalking && !talking)
    g_gapUntil = now + 0.4;
  g_wasTalking = talking;
  // You're on push to talk: the channel is yours (nothing plays over you, nor into your microphone).
  if (voice::transmitting())
    g_gapUntil = std::max(g_gapUntil, now + 0.8);
  // Lines that waited too long are stale: dispatch after 20 s, a person after 8 s.
  while (!g_queue.empty() && now - g_queueAt.front() > 20.0)
    dropFetch(g_queueFetch.front()), g_queue.pop_front(), g_queueAt.pop_front(), g_queueFetch.pop_front();
  while (!g_pedQueue.empty() && now - g_pedQueue.front().at > 8.0)
    dropFetch(g_pedQueue.front().fetch), g_pedQueue.pop_front();
  if (talking || now < g_gapUntil)
    return;
  const bool radioReady = !g_queue.empty() && now >= g_quietUntil;
  const bool pedReady = !g_pedQueue.empty();
  if (!radioReady && !pedReady)
    return;
  const bool radioFirst = radioReady && (!pedReady || g_queueAt.front() <= g_pedQueue.front().at);
  if (radioFirst)
  {
    if (InterlockedCompareExchange(&g_voiceBusy, 1, 0) != 0)
      return;
    const std::string text = g_queue.front();
    const FetchPtr fetch = g_queueFetch.front();
    g_queue.pop_front();
    g_queueAt.pop_front();
    g_queueFetch.pop_front();
    g_wasTalking = true;
    hud::radio("DISPATCH", text); // the card comes up as the voice starts
    if (voice || sounds)
      startVoice(text, fetch);
    else
      dropFetch(fetch), InterlockedExchange(&g_voiceBusy, 0);
  }
  else if (InterlockedCompareExchange(&g_pedBusy, 1, 0) == 0)
  {
    const PedLine line = g_pedQueue.front();
    g_pedQueue.pop_front();
    g_wasTalking = true;
    if (!line.who.empty())
      hud::dialogue(line.who, line.mood, line.text); // the subtitle as the voice starts
    startPed(line);
  }
}

void chatterTick(double now, bool onDuty, bool busy)
{
  if (g_nextChatter == 0)
    g_nextChatter = now + core::randFloat(60.f, 120.f);
  if (now < g_nextChatter)
    return;
  g_nextChatter = now + core::randFloat(60.f, 150.f);
  if (!onDuty || busy || !chatter || !voice || !g_queue.empty())
    return;
  const Vector3 here = game::pos(game::me());
  // Somewhere else in the county, not where you stand.
  const Vector3 elsewhere = game::vec(here.x + core::randFloat(-2500.f, 2500.f), here.y + core::randFloat(-2500.f, 2500.f), 0.f);
  // Not one of the last 30 lines.
  static std::vector<int> s_recent;
  const int count = int(sizeof(kChatter) / sizeof(kChatter[0]));
  int pick = core::randInt(0, count - 1);
  for (int tries = 0; tries < 20 && std::find(s_recent.begin(), s_recent.end(), pick) != s_recent.end(); ++tries)
    pick = core::randInt(0, count - 1);
  s_recent.push_back(pick);
  if (int(s_recent.size()) > std::min(30, count / 2))
    s_recent.erase(s_recent.begin());
  // A call for someone else is given to another unit by its callsign ("3 Mary 14, Ocean Beach, report of..."),
  // so "any unit" never sounds like it's meant for you. "All units" lines (lookouts, advisories) stay as they are.
  auto otherUnit = [] {
    std::string c;
    do
      c = core::fmt("%d %s %d", core::randInt(1, 9),
                    kPhonetic[core::randInt(0, int(sizeof(kPhonetic) / sizeof(kPhonetic[0])) - 1)],
                    core::randInt(10, 39));
    while (c == callsignSpoken());
    return c;
  };
  std::string line = kChatter[pick];
  const std::pair<const char*, int> prefixes[] = {
      {"Any unit available, ", 0}, {"Any unit in %s, ", 1}, {"Any unit near %s, ", 1}, {"Units in %s, ", 2}};
  for (const auto& p : prefixes)
    if (line.rfind(p.first, 0) == 0)
    {
      const std::string rest = line.substr(strlen(p.first));
      const std::string who = p.second == 2 ? otherUnit() + " and " + otherUnit() : otherUnit();
      line = who + ", " + (p.second ? std::string("%s, ") : std::string()) + rest;
      break;
    }
  say(core::fmt(line.c_str(), district(elsewhere).c_str()));
}

std::string district(Vector3 at)
{
  const District* best = nullptr;
  float bestD = 1700.f;
  for (const District& d : kDistricts)
  {
    const float dx = d.x - at.x, dy = d.y - at.y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < bestD)
      bestD = dist, best = &d;
  }
  return best ? best->name : "Leonida";
}

const char* headingWord(float h)
{
  // Game headings turn anticlockwise from north: 90 is west.
  static const char* const k[] = {"north", "north-west", "west", "south-west",
                                  "south", "south-east", "east", "north-east"};
  if (!std::isfinite(h))
    h = 0.f;
  h = std::fmod(h, 360.f);
  if (h < 0)
    h += 360.f;
  return k[int((h + 22.5f) / 45.f) % 8];
}

const char* directionWord(Vector3 from, Vector3 to)
{
  static const char* const k[] = {"north", "north-east", "east", "south-east",
                                  "south", "south-west", "west", "north-west"};
  float deg = std::atan2(to.x - from.x, to.y - from.y) * 57.29578f;
  if (deg < 0)
    deg += 360.f;
  return k[int((deg + 22.5f) / 45.f) % 8];
}

std::string callsign()
{
  return g_callsign;
}

std::string callsignSpoken()
{
  std::string s = g_callsign;
  for (char& c : s)
    if (c == '-')
      c = ' ';
  return s;
}

std::string describe(const Ped& p, int age)
{
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  const bool knowSex = game::has(kIsPedMale);
  const bool male = knowSex && PED::IS_PED_MALE(p) != FALSE;
  const int decade = std::max(2, std::min(6, age / 10));
  const char* teen = age < 20 ? "late teens" : nullptr;
  if (!knowSex)
    return teen ? core::fmt("a person in their %s", teen) : core::fmt("a person in their %d0s", decade);
  if (teen)
    return core::fmt("a %s in %s %s", male ? "male" : "female", male ? "his" : "her", teen);
  return core::fmt("a %s in %s %d0s", male ? "male" : "female", male ? "his" : "her", decade);
}

void later(double seconds, std::function<void()> fn)
{
  g_later.push_back({core::now() + seconds, std::move(fn)});
}

void clearLater()
{
  g_later.clear();
}
}
