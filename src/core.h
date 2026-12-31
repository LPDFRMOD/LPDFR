#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "main.h"

#define MOD_NAME "LPDFR"
#define MOD_VERSION "0.9.12"
#define MOD_DIR L"lpdfr"

extern HMODULE g_module;

namespace core
{
std::string fmt(const char* f, ...);
// TRUE when all N bytes at P can be read. Reads one byte of each page through Windows (a bad address doesn't fault).
bool readable(uint64_t p, size_t n);
void log(const char* f, ...);
// Writes buffered log lines out: at most every 250 ms (called each frame), or now with force (shutdown).
void flushLog(bool force = false);
void notify(const char* f, ...);
// Where notifications go (LPDFR's own cards): set once; none, the game's notification feed.
void setNotifySink(void (*sink)(const std::string&));

double now();
int randInt(int lo, int hi);
float randFloat(float lo, float hi);
bool chance(float p);

// Units for everything shown or said (lpdfr.ini units = imperial / metric; imperial by default: mph, feet, miles).
bool metric();
void setMetric(bool on);
void reloadUnits(); // read from lpdfr.ini again the next time they're asked for
std::string distance(float metres);       // "320 ft", "0.4 mi" / "250 m", "1.2 km"
std::string spokenDistance(float metres); // "about 300 feet", "about 2.5 miles" / "about 300 meters"
float speedValue(float ms);               // m/s in mph or km/h
const char* speedUnit();                  // "mph" / "km/h"
std::string speed(float ms);              // "45 mph" / "72 km/h"

uint32_t joaat(const char* s);
uint64_t mix64(uint64_t x);

std::wstring dataDir();
// Everything LPDFR keeps between sessions: settings, key bindings and career stats.
std::wstring iniPath();
std::string toUtf8(const std::wstring& w);

struct Ini
{
  std::vector<std::pair<std::string, std::string>> kv;
  bool unread = false; // load() found the file but couldn't read it: save() leaves it alone
  bool load(const std::wstring& path);
  bool save(const std::wstring& path) const;
  std::string get(const std::string& k, const std::string& def = "") const;
  int geti(const std::string& k, int def) const;
  float getf(const std::string& k, float def) const;
  void set(const std::string& k, const std::string& v);
  void seti(const std::string& k, int v);
  void setf(const std::string& k, float v);
};
}
