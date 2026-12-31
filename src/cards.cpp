#include "cards.h"

#include "core.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <vector>

namespace cards
{
namespace
{
struct Design
{
  const char* name;
  int colour; // of its characters: a row of glyphs.png, 6 for none (a dealer's plate has no number on it)
  bool gap;   // a picture in the middle, with the characters to both sides
};
struct Style
{
  uint32_t part;
  const char* name;
};
struct Numbered
{
  uint32_t part;
  int number;
};
#include "platestyles.inc"

// Newer than the ViceHook this is built against: looked up.
#ifdef VICEHOOK_BUILDING // (the tests bring their own)
extern "C" void drawImagePart(int, float, float, float, float, float, float, float, float, float);
extern "C" int createFont(const char*, int, BOOL);
extern "C" float getTextWidthFont(const char*, float, int);
#else
template <class F> F hook(const char* name)
{
  return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), name)));
}
using ImagePart = void (*)(int, float, float, float, float, float, float, float, float, float);
ImagePart imagePart()
{
  static const auto fn = hook<ImagePart>("drawImagePart");
  return fn;
}
int createFont(const char* name, int weight, BOOL italic)
{
  static const auto fn = hook<int (*)(const char*, int, BOOL)>("createFont");
  return fn ? fn(name, weight, italic) : -1;
}
float getTextWidthFont(const char* s, float size, int font)
{
  static const auto fn = hook<float (*)(const char*, float, int)>("getTextWidthFont");
  return fn ? fn(s, size, font) : getTextWidth(s, size);
}
#endif

std::string folder()
{
  std::wstring dir = core::iniPath();
  dir = dir.substr(0, dir.find_last_of(L"\\/") + 1) + L"cards\\";
  char out[MAX_PATH * 3] = {};
  WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, out, int(sizeof(out)), nullptr, nullptr);
  return out;
}

// A picture by its name without ".png": -1 when there's no such file.
int art(const std::string& name)
{
  static std::map<std::string, int> s_ids;
  const auto it = s_ids.find(name);
  if (it != s_ids.end())
    return it->second;
  const int id = createTexture((folder() + name + ".png").c_str());
  if (id < 0)
    core::log("cards: no picture %s.png in mods\\lpdfr\\cards", name.c_str());
  return s_ids[name] = id;
}

const Design* find(const std::string& name)
{
  for (const Design& d : kDesigns)
    if (name == d.name)
      return &d;
  return nullptr;
}

uint32_t fade(uint32_t c, float a)
{
  return (c & 0xFFFFFF00u) | uint32_t(float(c & 0xFFu) * std::max(0.f, std::min(1.f, a)));
}

// Styles found out later, one a line: the part's number and the design ("9E57E129 CityYellow"), in cards\plates.txt.
const std::map<uint32_t, std::string>& added()
{
  static std::map<uint32_t, std::string> s_map;
  static bool s_read = false;
  if (!s_read)
  {
    s_read = true;
    std::wstring list = core::iniPath();
    list = list.substr(0, list.find_last_of(L"\\/") + 1) + L"cards\\plates.txt";
    if (FILE* in = _wfopen(list.c_str(), L"r"))
    {
      char line[160];
      while (std::fgets(line, sizeof(line), in))
      {
        unsigned id = 0;
        char name[65] = {}, more = 0;
        if (std::sscanf(line, "%8x %64[A-Za-z0-9_-] %c", &id, name, &more) == 2 && id != 0)
          s_map[id] = name;
      }
      std::fclose(in);
    }
  }
  return s_map;
}
} // namespace

namespace
{
void preload(const std::vector<std::string>& names)
{
  std::vector<int> ids;
  for (const std::string& n : names)
    if (const int id = art(n); id >= 0)
      ids.push_back(id);
  if (!ids.empty())
    preloadTextures(ids.data(), int(ids.size()));
}
} // namespace

void ready(const hud::PlateCard& p)
{
  if (!p.design.empty())
    preload({"plates/" + p.design, "glyphs"});
}

void ready(const hud::IdCard& c)
{
  const std::string who = c.sex == "F" ? "woman" : "man";
  std::vector<std::string> names{c.cls == "ID" ? "idcard" : "license", who, who + "_cut"};
  if (c.donor)
    names.push_back("donor");
  preload(names);
}

bool have(const hud::IdCard& c)
{
  return art(c.cls == "ID" ? "idcard" : "license") >= 0;
}

std::string shown(const std::string& design)
{
  if (art("plates/" + design) >= 0)
    return design;
  return art("plates/LeonidaOranges") >= 0 ? "LeonidaOranges" : "";
}

std::string design(uint32_t style)
{
  if (const auto it = added().find(style); it != added().end())
    return it->second;
  const auto it = std::lower_bound(std::begin(kStyles), std::end(kStyles), style, [](const Style& s, uint32_t x) { return s.part < x; });
  return it != std::end(kStyles) && it->part == style ? it->name : kUnknown;
}

bool isStyle(uint32_t part, int* number)
{
  *number = 0;
  if (design(part) != kUnknown)
    return true;
  const auto it = std::lower_bound(std::begin(kNumbered), std::end(kNumbered), part, [](const Numbered& s, uint32_t x) { return s.part < x; });
  if (it == std::end(kNumbered) || it->part != part)
    return false;
  *number = it->number;
  return true;
}

namespace
{
const std::string kSet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"; // as they stand in glyphs.png
auto glyphPart()
{
#ifdef VICEHOOK_BUILDING
  return drawImagePart;
#else
  return imagePart();
#endif
}
} // namespace

bool can(const hud::PlateCard& p)
{
  if (p.design.empty() || art("plates/" + p.design) < 0)
    return false;
  const Design* d = find(p.design);
  if (d && d->colour >= 6)
    return p.text.empty();
  return art("glyphs") >= 0 && glyphPart() && std::all_of(p.text.begin(), p.text.end(), [](unsigned char c) {
           return c == ' ' || kSet.find(char(std::toupper(c))) != std::string::npos;
         });
}

bool plate(const hud::PlateCard& p, float x, float y, float w, float h, float aspect, float alpha)
{
  if (!can(p))
    return false;
  const Design* d = find(p.design);
  const int colour = d ? d->colour : 0, back = art("plates/" + p.design), glyphs = colour < 6 ? art("glyphs") : -1;
  const auto glyph = glyphPart();
  drawImage(back, x, y, w, h, alpha);
  if (colour >= 6)
    return true;
  // Stamped characters: a row of glyphs.png for each colour, 80 by 152 each.
  const float gh = h * 0.47f, gy = y + h * 0.285f, gw = gh * 80.f / 152.f * aspect, step = gw * 0.93f, space = gw * 0.45f;
  auto width = [&](const std::string& s) {
    float n = 0;
    for (char c : s)
      n += c == ' ' ? space : step;
    return n;
  };
  auto put = [&](const std::string& s, float at, float k) {
    for (char c : s)
    {
      const size_t i = kSet.find(char(std::toupper(static_cast<unsigned char>(c))));
      if (i != std::string::npos)
        glyph(glyphs, float(i) * 80.f, float(colour) * 152.f, 80.f, 152.f, at - gw * k * 0.035f, gy, gw * k, gh, alpha);
      at += (c == ' ' ? space : step) * k;
    }
  };
  const size_t cut = p.text.find(' ');
  if (d && d->gap && cut != std::string::npos)
  {
    const std::string left = p.text.substr(0, cut), right = p.text.substr(cut + 1);
    const float gap = w * 0.085f, room = w * 0.5f - gap - w * 0.03f;
    const float kl = std::min(1.f, room / std::max(width(left), 1e-4f)), kr = std::min(1.f, room / std::max(width(right), 1e-4f));
    const float k = std::min(kl, kr);
    put(left, x + w * 0.5f - gap - width(left) * k, k);
    put(right, x + w * 0.5f + gap, k);
  }
  else
  {
    const float k = std::min(1.f, w * 0.92f / std::max(width(p.text), 1e-4f));
    put(p.text, x + (w - width(p.text) * k) * 0.5f, k);
  }
  return true;
}

bool license(const hud::IdCard& c, float x, float y, float w, float h, float aspect, float alpha)
{
  const bool only = c.cls == "ID", woman = c.sex == "F";
  const int back = art(only ? "idcard" : "license"), photo = art(woman ? "woman" : "man"), small = art(woman ? "woman_cut" : "man_cut");
  if (back < 0)
    return false;
  static const int s_bold = createFont("Arial", 700, FALSE), s_hand = createFont("Segoe Script", 400, FALSE);
  // The card is laid out at 1012 by 638.
  (void)aspect;
  auto X = [&](float v) { return x + v / 1012.f * w; };
  auto Y = [&](float v) { return y + v / 638.f * h; };
  // Text on its base line; made smaller where it wouldn't fit in `room`.
  auto put = [&](const std::string& s, float px, float base, float size, uint32_t col, float room = 0.f, int font = -1) {
    font = font < 0 ? (s_bold < 0 ? 3 : s_bold) : font;
    float z = size / 638.f * h;
    const float wide = room > 0.f ? getTextWidthFont(s.c_str(), z, font) : 0.f;
    if (room > 0.f && wide > room / 1012.f * w)
      z *= room / 1012.f * w / wide;
    drawTextFont(s.c_str(), X(px), Y(base) - z * 0.905f, z, fade(col, alpha), 0, font);
  };
  constexpr uint32_t kInk = 0x14181AFF, kRed = 0xC22A2EFF;
  drawImage(back, x, y, w, h, alpha);
  if (photo >= 0)
    drawImage(photo, X(40), Y(126), 298.f / 1012.f * w, 394.f / 638.f * h, alpha);
  if (small >= 0)
    drawImage(small, X(826), Y(386), 92.f / 1012.f * w, 122.f / 638.f * h, alpha * 0.92f);
  put(c.number, 416, 173, 42, kInk, 424);
  put(c.last, 362, 211, 28, kInk, 330);
  put(c.first, 362, 239, 28, kInk, 330);
  put(c.street, 362, 267, 26, kInk, 330);
  put(c.city, 362, 294, 26, kInk, 380);
  put(c.dob, 410, 327, 27, kInk);
  put(c.sex, 682, 327, 27, kInk);
  put(c.expires, 412, 359, 27, kInk);
  put(c.height, 682, 359, 27, kInk);
  if (!only)
    put("NONE", 426, 391, 27, kInk), put(c.cls, 936, 151, 32, kInk);
  put(c.eyes, 692, 391, 27, kInk);
  if (!only && c.safe)
    put("SAFE DRIVER", 344, 445, 25, kRed);
  if (c.donor && art("donor") >= 0)
    drawImage(art("donor"), X(606), Y(420), 150.f / 1012.f * w, 30.f / 638.f * h, alpha);
  put(c.issued, 402, 481, 26, kInk);
  put(c.document, 392, 512, 20, kInk);
  if (!c.until21.empty())
  {
    drawRect(X(342), Y(522), 330.f / 1012.f * w, 28.f / 638.f * h, fade(kRed, alpha));
    put("UNDER 21 UNTIL " + c.until21, 350, 543, 20, 0xFFFFFFFF);
  }
  // Their signature, first letters big: "Caron Sample".
  std::string name = c.first + " " + c.last;
  bool start = true;
  for (char& ch : name)
  {
    if (!start)
      ch = char(std::tolower(static_cast<unsigned char>(ch)));
    start = ch == ' ' || ch == '-' || ch == '\'';
  }
  put(name, 52, 576, 38, 0x1E2A44FF, 278, s_hand < 0 ? 5 : s_hand);
  return true;
}
} // namespace cards
