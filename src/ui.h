#pragma once

#include "core.h"

namespace ui
{
struct Item
{
  std::string label;
  std::string desc;
  std::function<void()> select;
  std::function<void(int)> adjust;
  std::function<std::string()> value;
  bool header = false;
};

using Items = std::vector<Item>;

Item action(std::string label, std::string desc, std::function<void()> fn);
Item info(std::string label, std::function<std::string()> value, std::string desc = "");
Item toggle(std::string label, bool* v, std::string desc, std::function<void()> changed = {});
Item number(std::string label, int* v, int lo, int hi, int step, const char* unit, std::string desc,
            std::function<void()> changed = {});
Item link(std::string label, std::string desc, std::function<void()> open);
Item section(std::string label);

struct Page
{
  std::string title;
  std::function<void(Items&)> build;
};

void open(const Page& root);
void show(const Page& page);
void push(const Page& page);
void pop();
void close();
bool isOpen();

void onKeyboard(DWORD key, WORD repeats, BYTE scan, BOOL ext, BOOL alt, BOOL wasDown, BOOL isUp);
bool keyPressed(int vk);
int menuKey();
void setMenuKey(int vk);
std::string keyName(int vk);

void tick(double now);

void panel(float x, float y, float w, const std::vector<std::pair<std::string, uint32_t>>& lines, float size);

constexpr uint32_t kWhite = 0xFFFFFFFF;
constexpr uint32_t kGrey = 0xB8C2D0FF;
constexpr uint32_t kBlue = 0x3D7BFFFF;
constexpr uint32_t kRed = 0xFF4B4BFF;
constexpr uint32_t kGreen = 0x4BE38AFF;
constexpr uint32_t kAmber = 0xFFC43DFF;
}
