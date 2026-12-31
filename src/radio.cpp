#include "radio.h"
#include "dryvoice.h"
#include "outside.h"
#include "radiofx.h"
#include "radioturns.h"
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
bool myVoice = true;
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
  bool you = false;
  bool met = false; // somebody on the street, not a voice on the radio
  int age = 40;
  eleven::Mood mood = eleven::Mood::Plain;
  std::vector<float> words;
};
using FetchPtr = std::shared_ptr<Fetch>;

// Something to do once a line has been said (or can't be).
struct Then
{
  std::function<void()> fn;
  double by = 0;     // done by then whatever happens to the line
  bool said = false; // the line is over
  bool question = false;
};
using ThenPtr = std::shared_ptr<Then>;
std::vector<ThenPtr> g_thens;
ThenPtr g_radioThen, g_pedThen; // of the lines being said now
int g_saidIt = 0;               // SaidIt: you said it yourself
int g_answered = 0;             // Answered: dispatch has answered already
bool g_noChirp = false;         // in a then(): you keyed up already

enum class Who
{
  Dispatch,
  You,
  Unit
};
struct RadioLine
{
  std::string text;
  double at = 0; // when it was queued (one audio channel: the oldest line goes first)
  FetchPtr fetch; // its ElevenLabs speech being fetched (null: none)
  Who who = Who::Dispatch;
  std::string name; // on the card
  bool male = false;
  bool hot = false; // you, in a hurry
  ThenPtr then;
};
std::deque<RadioLine> g_queue;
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
  Ped ped;     // who says it (not once they're dead); none: you
  bool you = false, horn = false; // horn: over your car's loudspeaker
  ThenPtr then;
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
bool g_radioWasYou = false; // the last thing said was you, on the radio
double g_quietUntil = 0; // the dispatcher waits for your chirp or an alert tone to finish
std::string g_callsign;

struct Later
{
  double at;
  std::function<void()> fn;
};
std::vector<Later> g_later;

// ---- Sound synthesis (22 kHz mono, floats -1..1) ----
using fx::Rng;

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
    if (!f->dropped && !g_stop && eleven::known())
    {
      // (A voice ElevenLabs refuses isn't given out again: the next one says it.)
      for (int tries = 0; tries < 3 && !g_stop; ++tries)
      {
        const std::string id = f->dispatcher ? eleven::dispatcherVoice() : f->you ? eleven::officerVoice(f->male) : eleven::voiceFor(f->seed, f->male, f->age, f->met);
        f->words = eleven::speak(f->text, id, f->mood);
        if (!f->words.empty() || !eleven::lost(id))
          break;
      }
    }
    InterlockedExchange(&f->done, 1);
  }
}

// It's said with a raised pulse: a chase, shots, somebody down.
bool heated(const std::string& text)
{
  for (const char* w : {"!", "shots fired", "officer down", "in pursuit", "pursuit is", "10-99", "needs assistance"})
    if (text.find(w) != std::string::npos)
      return true;
  return false;
}

// An exclamation mark makes these voices squeal: officers keep their heads on the air, they only talk faster.
std::string level(std::string text)
{
  std::replace(text.begin(), text.end(), '!', '.');
  return text;
}

// Starts fetching a line's ElevenLabs speech; null when ElevenLabs is off (the Windows voice says it).
FetchPtr prefetch(const std::string& text, bool dispatcher, uint64_t seed = 0, bool male = false, int age = 40,
                  eleven::Mood mood = eleven::Mood::Plain, bool you = false, bool met = false)
{
  if (g_stop || !eleven::known())
    return nullptr;
  FetchPtr f = std::make_shared<Fetch>();
  f->text = text;
  f->dispatcher = dispatcher;
  f->seed = seed;
  f->male = male;
  f->age = age;
  f->you = you;
  f->met = met;
  f->mood = !dispatcher ? mood : heated(text) ? eleven::Mood::Urgent : eleven::Mood::Radio;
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

// On a play thread when the line's turn has come: its ElevenLabs words, waiting up to 5 s for them; empty when
// there were none (or not in time: the Windows voice then).
std::vector<float> awaitFetch(const FetchPtr& f)
{
  if (!f)
    return {};
  for (int waited = 0; !isDone(f) && !g_stop && waited < 5000; waited += 10)
    Sleep(10);
  if (!isDone(f))
  {
    dropFetch(f);
    return {};
  }
  return f->words;
}

// A little higher or lower (up to 3%): two people with the same voice don't sound quite the same.
void shiftVoice(std::vector<float>& s, uint64_t seed)
{
  const float step = 0.97f + float((seed >> 16) % 61) / 1000.f;
  std::vector<float> out;
  out.reserve(size_t(float(s.size()) / step) + 1);
  for (float at = 0.f; size_t(at) + 1 < s.size();)
  {
    const size_t i = size_t(at);
    const float f = at - float(i);
    out.push_back(s[i] * (1.f - f) + s[i + 1] * f);
    at += step;
  }
  s.swap(out);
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

// A Windows voice: an American one of that gender, else another English one of it (a man never gets a woman's voice
// while there is a man's), else any American one, else (there's none on this PC) what there is.
std::vector<float> speakAmerican(const std::string& xml, const char* gender)
{
  for (const std::string& want : {std::string("Language=409;Gender=") + gender, std::string("Language=809;Gender=") + gender,
                                  std::string("Language=409"),
                                  std::string("Gender=") + gender})
  {
    const std::vector<float> out = speak("<voice required=\"" + want + "\">" + xml + "</voice>", true);
    if (!out.empty())
      return out;
  }
  return speak(xml, true);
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
        // Somebody standing in the street doesn't sound like the room they were recorded in.
        if (!words.empty())
        {
          const float was = dryvoice::rings(words);
          dryvoice::faceToFace(words);
          if (was < 0.f || was > 0.15f)
            core::log("voice: the recording's room rings %.2f s (below 0: no clean word end), %.2f now", was, dryvoice::rings(words));
        }
        if (!words.empty() && !l.you)
          shiftVoice(words, l.seed);
        if (words.empty() && g_ttsFails < 3 && !g_stop)
        {
          const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
          words = SUCCEEDED(co) ? speakAmerican(l.xml, l.male ? "Male" : "Female") : std::vector<float>{};
          if (SUCCEEDED(co))
            CoUninitialize();
        }
        if (!words.empty() && !g_stop)
        {
          Rng rng;
          rng.s ^= GetTickCount();
          // From where they stand; both ears the same when that's off, or there's no stereo here.
          bool said = false;
          if (outside::enabled && !l.horn)
          {
            outside::shape(words);
            said = outside::play(fx::spoken(words), 1.25f * float(volume) / 100.f * (l.text.back() == '!' ? 1.2f : 1.f), &g_stop);
          }
          if (!said)
            play(toPcm(l.horn ? fx::loudspeaker(words, rng) : fx::spoken(words), gain));
        }
        InterlockedExchange(&g_pedBusy, 0);
      }))
    InterlockedExchange(&g_pedBusy, 0);
}

void startVoice(const RadioLine& line)
{
  const float gain = float(volume) / 100.f;
  const bool tts = voice;
  const bool inCar = game::inVehicle(game::me());
  const RadioLine l = line;
  if (!runDetached([l, gain, tts, inCar] {
        Rng rng;
        rng.s ^= GetTickCount();
        const bool you = l.who == Who::You;
        std::vector<float> words;
        if (tts)
          words = awaitFetch(l.fetch);
        if (tts && words.empty() && g_ttsFails < 3 && !g_stop)
        {
          const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
          words = SUCCEEDED(co) ? speakAmerican(xmlEscape(l.text), l.male ? "Male" : "Female") : std::vector<float>{};
          if (SUCCEEDED(co))
            CoUninitialize();
          if (words.empty())
            InterlockedIncrement(&g_ttsFails);
          else
            InterlockedExchange(&g_ttsFails, 0);
        }
        // You hear yourself as you are, between the clicks of your microphone's button; the others through the radio.
        std::vector<float> s;
        if (you)
        {
          fx::tighten(words, 0.15f);
          fx::quicken(words, l.hot ? 1.16f : 1.08f);
          if (outside::enabled)
            outside::shape(words);
          s = fx::keyUp(rng);
          fx::add(s, fx::spoken(words));
          fx::silence(s, 0.08f);
          fx::add(s, fx::keyDown(rng));
        }
        else
          s = fx::received(words, l.who == Who::Dispatch ? fx::From::Dispatch : l.name == "Air one" ? fx::From::Air : fx::From::Unit,
                           inCar, rng);
        if (!g_stop && !(you && outside::enabled && outside::play(s, gain * 1.25f, &g_stop)))
          play(toPcm(s, gain));
        InterlockedExchange(&g_voiceBusy, 0);
      }))
    InterlockedExchange(&g_voiceBusy, 0);
}

void over(ThenPtr& t)
{
  if (t)
    t->said = true;
  t = nullptr;
}

// A line that won't be spoken after all (it waited too long, or too many did): shown, so what was said isn't lost.
void dropPed(size_t i = 0)
{
  PedLine l = g_pedQueue[i];
  g_pedQueue.erase(g_pedQueue.begin() + long(i));
  dropFetch(l.fetch);
  if (!l.who.empty())
    hud::dialogue(l.who, l.mood, l.text);
  over(l.then);
}

void showRadio(const RadioLine& l)
{
  hud::radio(l.who == Who::You ? callsign() : l.who == Who::Unit ? l.name : "DISPATCH", l.text);
}

void dropRadio(size_t i = 0)
{
  RadioLine l = g_queue[i];
  g_queue.erase(g_queue.begin() + long(i));
  dropFetch(l.fetch);
  showRadio(l);
  over(l.then);
}

// Left out without a word: it's out of date, or it was other people's business. Never one with something to do after it.
void forgetRadio(size_t i, const char* why)
{
  core::log("radio: not said, %s: %s", why, g_queue[i].text.c_str());
  dropFetch(g_queue[i].fetch);
  g_queue.erase(g_queue.begin() + long(i));
}

void queueRadio(RadioLine l)
{
  for (size_t i = 0; l.who != Who::You && i < g_queue.size();)
    if (g_queue[i].who != Who::You && !g_queue[i].then &&
        radioturns::replaces(l.text, l.name, g_queue[i].text, g_queue[i].name))
      forgetRadio(i, "there's a newer position");
    else
      ++i;
  if (g_queue.size() >= 6) // the oldest of the others' goes, before one of yours
  {
    size_t i = 0;
    while (i + 1 < g_queue.size() && g_queue[i].who == Who::You)
      ++i;
    dropRadio(i);
  }
  // You go before what the others still have to say (never before something you said earlier).
  size_t at = g_queue.size();
  if (l.who == Who::You)
    for (at = 0; at < g_queue.size() && g_queue[at].who == Who::You;)
      ++at;
  g_queue.insert(g_queue.begin() + long(at), std::move(l));
}

ThenPtr addThen(std::function<void()> fn, bool question = false)
{
  if (!fn)
    return nullptr;
  ThenPtr t = std::make_shared<Then>();
  t->fn = std::move(fn);
  t->by = core::now() + 9.0;
  t->question = question;
  g_thens.push_back(t);
  return t;
}

void runThens(double now)
{
  for (size_t i = 0; i < g_thens.size();)
    if (g_thens[i]->said || now > g_thens[i]->by)
    {
      const ThenPtr t = g_thens[i];
      g_thens.erase(g_thens.begin() + long(i));
      g_noChirp = true;
      t->fn(); // may add more
      g_noChirp = false;
    }
    else
      ++i;
}

bool meMale()
{
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  return !game::has(kIsPedMale) || PED::IS_PED_MALE(game::me()) != FALSE;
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

// The units and places of the chatter: a few, each line always with the same ones (three versions of a line), so an
// ElevenLabs line is paid for once and then played from disk. Every random callsign made every line a new one.
const char* const kChatterUnits[] = {"3 Mary 14", "5 David 22", "2 Lincoln 31", "7 Tom 18",
                                     "4 Edward 27", "6 Victor 12", "8 Henry 35", "9 Sam 20"};
const char* const kChatterPlaces[] = {"Ocean Beach", "Little Cuba", "Downtown", "Stockyard", "Rockridge",
                                      "Washington Beach", "Southside", "Tequesta", "Bayside"};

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
  myVoice = ini.geti("officer_voice", 1) != 0;
  sounds = ini.geti("sounds", 1) != 0;
  outside::enabled = ini.geti("voices_outside", 1) != 0;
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
  ini.seti("officer_voice", myVoice ? 1 : 0);
  ini.seti("sounds", sounds ? 1 : 0);
  ini.seti("voices_outside", outside::enabled ? 1 : 0);
  ini.seti("radio_chatter", chatter ? 1 : 0);
  ini.set("ped_voices", pedVoices == 1 ? "windows" : pedVoices == 2 ? "off" : "game");
  ini.seti("radio_volume", volume);
  ini.set("callsign", g_callsign);
}

void resetVoice()
{
  InterlockedExchange(&g_ttsFails, 0);
  eleven::retry();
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
  const int pitch = int(seed % 7) - 3;       // -3 .. +3: further and they sound like a machine
  const int rate = int((seed >> 8) % 4) - 1; // -1 .. +2
  PedLine l;
  l.xml = core::fmt("<rate absspeed=\"%d\"><pitch absmiddle=\"%d\">%s</pitch></rate>", rate, pitch, xmlEscape(line).c_str());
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
  const persona::Record r = persona::of(p);
  using Mood = eleven::Mood;
  const Mood how = mood < 0 ? Mood::Plain
                   : r.bac >= 0.08f ? Mood::Drunk
                   : mood == 2 ? (line.back() == '!' ? Mood::Shouting : Mood::Angry)
                   : mood == 1 ? Mood::Nervous
                               : Mood::Plain;
  l.fetch = prefetch(line, false, seed, male, r.age, how, false, true);
  l.ped = p;
  if (g_pedQueue.size() >= 4) // not your question, nor its answer
  {
    size_t i = 0;
    while (i + 1 < g_pedQueue.size() && (g_pedQueue[i].you || (i > 0 && g_pedQueue[i - 1].you)))
      ++i;
    dropPed(i);
  }
  g_pedQueue.push_back(l);
}

void say(const std::string& spoken, bool force)
{
  if (g_answered > 0)
  {
    core::log("radio: answered already, not said: %s", spoken.c_str());
    return;
  }
  // Not twice: a line already waiting, or said in the last 30 s, isn't said (or shown) again (unless it's an answer
  // to something you just did: force).
  const double now = core::now();
  while (!g_recentSaid.empty() && now - g_recentSaid.front().second > 60.0)
    g_recentSaid.pop_front();
  for (const RadioLine& q : g_queue)
    if (q.text == spoken)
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
  RadioLine l;
  l.text = spoken;
  l.at = now;
  l.fetch = voice ? prefetch(level(spoken), true) : nullptr;
  queueRadio(l);
}

void unit(const std::string& who, const std::string& spoken)
{
  // Two backup units that pull up together, or two runners seen at once: the same words by the same name are said once.
  const double now = core::now();
  for (const RadioLine& q : g_queue)
    if (q.who == Who::Unit && q.name == who && q.text == spoken)
      return;
  const std::string key = who + ": " + spoken;
  for (const auto& r : g_recentSaid)
    if (r.first == key && now - r.second < 5.0)
      return;
  g_recentSaid.push_back({key, now});
  core::log("radio (%s): %s", who.c_str(), spoken.c_str());
  if (!voice && !sounds)
  {
    hud::radio(who, spoken);
    return;
  }
  uint64_t seed = 1469598103934665603ull;
  for (char c : who)
    seed = core::mix64(seed ^ uint64_t(static_cast<unsigned char>(c)));
  RadioLine l;
  l.text = spoken;
  l.at = now;
  l.who = Who::Unit;
  l.name = who;
  // (A unit with a callsign of its own: one in four is a woman. The ones that came to you are who you see.)
  l.male = who.empty() || !isdigit(static_cast<unsigned char>(who[0])) || (seed >> 20) % 4 != 0;
  const eleven::Mood how = heated(spoken) ? eleven::Mood::Hurried : eleven::Mood::Officer;
  l.fetch = voice ? prefetch(level(spoken), false, seed, l.male, 40, how) : nullptr;
  queueRadio(l);
}

Answered::Answered(bool w) : when(w)
{
  g_answered += when ? 1 : 0;
}

Answered::~Answered()
{
  g_answered -= when ? 1 : 0;
}

SaidIt::SaidIt()
{
  ++g_saidIt;
}

SaidIt::~SaidIt()
{
  --g_saidIt;
}

void call(const std::string& words, std::function<void()> then, bool urgent, bool bare)
{
  if (g_saidIt > 0)
  {
    if (then)
      then();
    return;
  }
  const std::string text = bare ? words : callsignSpoken() + ", " + words;
  core::log("radio, you: %s", text.c_str());
  const bool speaks = voice && myVoice;
  if (!speaks) // your side on the card, and what comes of it at once, as with no voice of your own
  {
    hud::radio(callsign(), text);
    chirp();
    shouldermic::gesture(std::max(1.5, std::min(4.0, 1.0 + 0.045 * double(text.size()))));
    if (then)
      then();
    return;
  }
  RadioLine l;
  l.text = text;
  l.at = core::now();
  l.who = Who::You;
  l.male = meMale();
  l.hot = urgent || heated(text);
  l.fetch = prefetch(level(text), false, 0, l.male, 40, eleven::Mood::Mine, true);
  l.then = addThen(std::move(then));
  queueRadio(l);
}

bool youTalking()
{
  return g_voiceBusy != 0 && g_radioWasYou;
}

void youSay(const std::string& words, std::function<void()> then, bool loudspeaker)
{
  if (g_saidIt > 0 || !myVoice || pedVoices == 2)
  {
    if (then)
      then();
    return;
  }
  core::log("you say%s: %s", loudspeaker ? " over the loudspeaker" : "", words.c_str());
  PedLine l;
  l.xml = xmlEscape(words);
  l.text = words;
  l.gain = 1.f;
  l.seed = 0;
  l.male = meMale();
  l.at = core::now();
  l.who = "You";
  l.mood = -1;
  l.you = true;
  l.horn = loudspeaker;
  l.fetch = prefetch(words, false, 0, l.male, 40, eleven::Mood::Mine, true);
  l.then = addThen(std::move(then), true);
  g_pedQueue.push_back(l);
}

bool asking()
{
  for (const ThenPtr& t : g_thens)
    if (t->question)
      return true;
  return false;
}

std::string phonetic(const std::string& plate)
{
  static const char* const k[] = {"Adam",  "Boy",   "Charles", "David", "Edward", "Frank", "George", "Henry",  "Ida",
                                  "John",  "King",  "Lincoln", "Mary",  "Nora",   "Ocean", "Paul",   "Queen",  "Robert",
                                  "Sam",   "Tom",   "Union",   "Victor", "William", "X-ray", "Young", "Zebra"};
  std::string out;
  for (char c : plate)
  {
    const char u = char(toupper(static_cast<unsigned char>(c)));
    std::string w = u >= 'A' && u <= 'Z' ? k[u - 'A'] : u >= '0' && u <= '9' ? std::string(1, u) : std::string();
    if (!w.empty())
      out += (out.empty() ? "" : " ") + w;
  }
  return out;
}

void chirp()
{
  if (g_noChirp)
    return;
  g_quietUntil = std::max(g_quietUntil, core::now() + 0.45);
  if (!sounds || g_sfxThreads >= 3)
    return;
  const float gain = float(volume) / 100.f;
  InterlockedIncrement(&g_sfxThreads);
  if (!runDetached([gain] {
        Rng rng;
        const std::vector<float> s = fx::keyUp(rng);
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
        case Sfx::Plate:
          // Three quick rising tones, twice.
          for (int i = 0; i < 2; ++i)
          {
            tone(s, 1320.f, 0.07f, 0.20f);
            tone(s, 1760.f, 0.07f, 0.20f);
            tone(s, 2350.f, 0.13f, 0.20f);
            s.insert(s.end(), size_t(kRate / 12), 0.f);
          }
          break;
        case Sfx::Alert:
          // The dispatcher's alert tone, out of the radio like the rest.
          tone(s, 1000.f, 0.75f, 0.20f);
          fx::band(s, 400.f, 2800.f);
          {
            Rng rng;
            const std::vector<float> air = fx::hiss(s.size(), 0.02f, rng);
            for (size_t i = 0; i < s.size(); ++i)
              s[i] += air[i];
          }
          break;
        }
        play(toPcm(s, gain));
        InterlockedDecrement(&g_sfxThreads);
      }))
    InterlockedDecrement(&g_sfxThreads);
}

void clip(const std::vector<int16_t>& pcm)
{
  if (!sounds || pcm.empty() || g_sfxThreads >= 3)
    return;
  const float gain = float(volume) / 100.f * 0.75f;
  InterlockedIncrement(&g_sfxThreads);
  if (!runDetached([pcm, gain] {
        std::vector<int16_t> s = pcm;
        for (int16_t& v : s)
          v = int16_t(float(v) * gain);
        play(s);
        InterlockedDecrement(&g_sfxThreads);
      }))
    InterlockedDecrement(&g_sfxThreads);
}

void tick(double now)
{
  core::flushLog();
  static bool s_pruned = false;
  if (!s_pruned)
  {
    s_pruned = true;
    const bool people = voice && eleven::known();
    runDetached([people] {
      eleven::prune();
      if (people)
        eleven::wake(g_stop);
    });
  }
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
  if (g_pedBusy != 0 || (g_voiceBusy != 0 && g_radioWasYou))
    outside::tick(); // where they are now
  if (g_wasTalking && !talking)
  {
    // Someone you called takes a moment to answer; people in front of you hardly any.
    g_gapUntil = now + (g_radioWasYou ? double(core::randFloat(0.6f, 1.1f)) : g_pedThen ? 0.25 : 0.4);
    over(g_radioThen);
    over(g_pedThen);
  }
  g_wasTalking = talking;
  runThens(now);
  // You're on push to talk: the channel is yours (nothing plays over you, nor into your microphone).
  if (voice::transmitting())
    g_gapUntil = std::max(g_gapUntil, now + 0.8);
  // Lines that waited too long are stale: dispatch after 20 s, a person after 12 s. Shown without the voice then.
  // In a chase the other units' own calls don't wait as long: they'd keep the channel from yours.
  const bool chase = !g_queue.empty() && pursuit::active();
  for (size_t i = 0; i < g_queue.size();)
    if (now - g_queue[i].at > 20.0)
      dropRadio(i);
    else if (chase && now - g_queue[i].at > radioturns::kOthersInChase && g_queue[i].who != Who::You && !g_queue[i].then &&
             radioturns::others(g_queue[i].name, g_queue[i].text, callsignSpoken()))
      forgetRadio(i, "you're in a chase");
    else
      ++i;
  while (!g_pedQueue.empty() && now - g_pedQueue.front().at > 12.0)
    dropPed();
  // Nobody finishes a sentence dead.
  while (!g_pedQueue.empty() && !g_pedQueue.front().you && game::exists(g_pedQueue.front().ped) &&
         game::dead(g_pedQueue.front().ped))
  {
    dropFetch(g_pedQueue.front().fetch);
    g_pedQueue.pop_front();
  }
  if (talking || now < g_gapUntil)
    return;
  const bool radioReady = !g_queue.empty() && now >= g_quietUntil;
  const bool pedReady = !g_pedQueue.empty();
  if (!radioReady && !pedReady)
    return;
  // What you have to say in a hurry goes before other people's talk (not before something you said to them first).
  const bool hurry = radioReady && pedReady && !g_pedQueue.front().you &&
                     std::any_of(g_queue.begin(), g_queue.end(), [](const RadioLine& l) { return l.who == Who::You && l.hot; });
  const bool radioFirst = radioReady && (!pedReady || hurry || g_queue.front().at <= g_pedQueue.front().at);
  if (radioFirst)
  {
    if (g_queue.front().who == Who::You && !shouldermic::ready(now))
      return; // your hand goes to the microphone first
    if (InterlockedCompareExchange(&g_voiceBusy, 1, 0) != 0)
      return;
    const RadioLine l = g_queue.front();
    g_queue.pop_front();
    g_wasTalking = true;
    g_radioWasYou = l.who == Who::You;
    g_radioThen = l.then;
    showRadio(l); // the card comes up as the voice starts
    if (g_radioWasYou)
      outside::start(game::me(), true);
    if (voice || sounds)
      startVoice(l);
    else
      dropFetch(l.fetch), InterlockedExchange(&g_voiceBusy, 0);
  }
  else if (InterlockedCompareExchange(&g_pedBusy, 1, 0) == 0)
  {
    const PedLine line = g_pedQueue.front();
    g_pedQueue.pop_front();
    g_wasTalking = true;
    g_radioWasYou = false;
    g_pedThen = line.then;
    if (!line.who.empty())
      hud::dialogue(line.who, line.mood, line.text); // the subtitle as the voice starts
    outside::start(line.you ? game::me() : line.ped, line.you);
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
  // Not one of the last 30 lines.
  static std::vector<int> s_recent;
  const int count = int(sizeof(kChatter) / sizeof(kChatter[0]));
  int pick = core::randInt(0, count - 1);
  for (int tries = 0; tries < 20 && std::find(s_recent.begin(), s_recent.end(), pick) != s_recent.end(); ++tries)
    pick = core::randInt(0, count - 1);
  s_recent.push_back(pick);
  if (int(s_recent.size()) > std::min(30, count / 2))
    s_recent.erase(s_recent.begin());
  // One of the line's three versions: a place that isn't where you are, and units that aren't you.
  const int places = int(sizeof(kChatterPlaces) / sizeof(kChatterPlaces[0]));
  const int units = int(sizeof(kChatterUnits) / sizeof(kChatterUnits[0]));
  int version = core::randInt(0, 2);
  const std::string around = district(here);
  if (around == kChatterPlaces[(pick + version * 4) % places])
    version = (version + 1) % 3;
  const char* const place = kChatterPlaces[(pick + version * 4) % places];
  int unit = pick + version * 3;
  // A call for someone else is given to another unit by its callsign ("3 Mary 14, Ocean Beach, report of..."),
  // so "any unit" never sounds like it's meant for you. "All units" lines (lookouts, advisories) stay as they are.
  auto otherUnit = [&] {
    if (callsignSpoken() == kChatterUnits[unit % units])
      ++unit;
    return std::string(kChatterUnits[unit++ % units]);
  };
  std::string line = kChatter[pick];
  const std::pair<const char*, int> prefixes[] = {
      {"Any unit available, ", 0}, {"Any unit in %s, ", 1}, {"Any unit near %s, ", 1}, {"Units in %s, ", 2}};
  for (const auto& p : prefixes)
    if (line.rfind(p.first, 0) == 0)
    {
      const std::string rest = line.substr(strlen(p.first));
      std::string who = otherUnit();
      if (p.second == 2)
        who += " and " + otherUnit();
      line = who + ", " + (p.second ? std::string("%s, ") : std::string()) + rest;
      break;
    }
  say(core::fmt(line.c_str(), place));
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
  const int decade = std::max(2, std::min(9, age / 10));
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
  g_thens.clear();
}
}
