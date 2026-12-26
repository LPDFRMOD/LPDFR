// Player count: "how many people are playing LPDFR right now", for the website, the README and the menu. While you
// play, a thread of its own sends the counter (server/count.py) a random number every couple of minutes and gets the
// count back. The number is made up when the game starts and never saved; nothing else is sent. A game not heard from
// for five minutes stops counting, so closing the game needs no goodbye.
//
// lpdfr.ini: player_count=0 turns it off, player_count_server= is for running a counter of your own.
#include "police.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <random>

namespace playing
{
namespace
{
const char* kServer = "https://lpdfr.warn.wtf";
const char* kNumber = "LPDFR_PLAYING"; // this game's number, in the process's environment: it outlives a reload
const ULONGLONG kAway = 120 * 1000;    // LPDFR not running for this long (`lpdfr off`, minimised): not playing

std::string g_server;
std::atomic<int> g_count{0};
std::atomic<ULONGLONG> g_seen{0}; // when the game last ran LPDFR
std::atomic<bool> g_quit{false};
HANDLE g_thread = nullptr;

// The same number after a reload, so that you aren't counted twice.
std::string number()
{
  char have[64] = "";
  if (GetEnvironmentVariableA(kNumber, have, sizeof(have)) == 32)
    return have;
  std::random_device dice;
  std::string made;
  for (int i = 0; i < 4; ++i)
    made += core::fmt("%08x", unsigned(dice()));
  SetEnvironmentVariableA(kNumber, made.c_str());
  return made;
}

// "next" out of {"now": 12, "next": 120}; -1 when it isn't there.
int field(const std::string& json, const char* name)
{
  const std::string key = std::string("\"") + name + "\"";
  const size_t k = json.find(key), colon = k == std::string::npos ? k : json.find(':', k + key.size());
  return colon == std::string::npos ? -1 : std::atoi(json.c_str() + colon + 1);
}

// Tells the counter this game is running. True with its answer.
bool ping(const std::string& game, std::string* out)
{
  const std::wstring url(g_server.begin(), g_server.end());
  URL_COMPONENTS u{};
  u.dwStructSize = sizeof(u);
  u.dwHostNameLength = u.dwUrlPathLength = DWORD(-1);
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || !u.dwHostNameLength)
    return false;
  const std::wstring host(u.lpszHostName, u.dwHostNameLength);
  std::wstring path(u.lpszUrlPath, u.dwUrlPathLength);
  while (!path.empty() && path.back() == L'/')
    path.pop_back();
  path += L"/ping";
  HINTERNET s = WinHttpOpen(L"LPDFR", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s)
    return false;
  WinHttpSetTimeouts(s, 5000, 5000, 8000, 10000);
  HINTERNET c = WinHttpConnect(s, host.c_str(), u.nPort, 0);
  HINTERNET r = c ? WinHttpOpenRequest(c, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                  : nullptr;
  DWORD code = 0, len = sizeof(code);
  if (r &&
      WinHttpSendRequest(r, L"Content-Type: text/plain\r\n", DWORD(-1), const_cast<char*>(game.data()),
                         DWORD(game.size()), DWORD(game.size()), 0) &&
      WinHttpReceiveResponse(r, nullptr))
  {
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                        &len, WINHTTP_NO_HEADER_INDEX);
    char part[512];
    DWORD got = 0;
    while (out->size() < 4096 && WinHttpReadData(r, part, sizeof(part), &got) && got)
      out->append(part, got);
  }
  if (r)
    WinHttpCloseHandle(r);
  if (c)
    WinHttpCloseHandle(c);
  WinHttpCloseHandle(s);
  return code == 200 && field(*out, "now") > 0;
}

void worker()
{
  const std::string game = number();
  std::minstd_rand dice{std::random_device{}()};
  ULONGLONG at = GetTickCount64() + 5000;
  int missed = 0;
  bool told = false;
  for (; !g_quit; Sleep(200))
  {
    const ULONGLONG now = GetTickCount64();
    if (now < at || now > g_seen + kAway)
      continue;
    std::string answer;
    int wait = 0; // seconds
    if (ping(game, &answer))
    {
      g_count = field(answer, "now");
      wait = std::clamp(field(answer, "next"), 30, 3600);
      missed = 0;
      if (!told)
        core::log("players: %d playing right now (player_count=0 in lpdfr.ini leaves you out)", g_count.load());
      told = true;
    }
    else
    {
      g_count = 0;
      wait = std::min(120 << std::min(missed, 5), 3600); // a counter that is down is asked less and less often
      if (++missed == 1)
        core::log("players: the counter doesn't answer, trying again later");
    }
    // Up to a tenth sooner, so that games started together don't all ask at once.
    at = GetTickCount64() + wait * 1000ull - dice() % (wait * 100u);
  }
}
} // namespace

void tick()
{
  static bool started = false;
  g_seen = GetTickCount64();
  if (started)
    return;
  started = true;
  core::Ini ini;
  ini.load(core::iniPath());
  if (ini.geti("player_count", 1) == 0)
    return;
  g_server = ini.get("player_count_server", kServer);
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&playing::tick), &self))
    return;
  // Holds a reference to this module and lets go as its very last step, so a reload never unmaps running code.
  g_thread = CreateThread(
      nullptr, 0,
      [](LPVOID m) -> DWORD {
        worker();
        FreeLibraryAndExitThread(static_cast<HMODULE>(m), 0);
        return 0;
      },
      self, 0, nullptr);
  if (!g_thread)
    FreeLibrary(self);
}

int count()
{
  return g_count;
}

void shutdown()
{
  g_quit = true;
  if (g_thread)
    CloseHandle(g_thread);
  g_thread = nullptr;
}
} // namespace playing
