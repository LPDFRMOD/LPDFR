// The MDT: the laptop in your patrol car. Parked at the wheel, press I (mdt_key) or pick it in the police menu: the
// camera goes from your eyes to the laptop's screen and LPDFR draws a working computer on it. Its tabs are the menu's own
// pages (ui.h's Host), so whatever they do, they do here too: calls, names, plates, BOLOs, units, prisoners, court.
//
// The arrows, Enter, Esc and Tab work it, and so do the mouse and a pad (the d-pad, A and B, the right stick for the
// pointer, letters on the screen to type with). Everything else is still yours: the gas, the siren, the radio, LPDFR's
// other keys. Only while the highlight is on a search box does the keyboard type. Reach for your gun and it gets out of
// the way: you have your own view back, and the MDT comes back when you let go, unless you fired.
//
// Where the screen is in each car is in mdtcam.h, read from the game's models. The picture is checked once the camera is
// there: the display's corners are looked up on screen and the MDT is drawn between them. In a car without a laptop, or
// should the camera not do as it's told, the MDT comes up as a panel over the normal view.
//
// lpdfr.ini: mdt_key = I (none: only from the menu), mdt_pad = B (with LT held; none), mdt_camera = 1 (0: always the panel).

#include "mdt.h"

#include "affairs.h"
#include "bare.h"
#include "barerules.h"
#include "fleet.h"
#include "hud.h"
#include "lang.h"
#include "mdtcam.h"
#include "menurows.h"
#include "police.h"
#include "radio.h"
#include "evidencewords.h"
#include "rowart.h"

#include <unordered_map>

namespace mdt
{
namespace
{
using mdtcam::Pose;
using mdtcam::Rect;
using mdtcam::V;

enum class State
{
  Closed,
  Opening, // the camera is on its way
  On,
  Closing,
  Aside // you have your gun out: the view and every control are the game's, and the pages wait
};
constexpr double kThere = 0.65, kBack = 0.45; // seconds the camera takes
constexpr double kFade = 0.16;
constexpr double kBoot = 0.9;       // the first time in a shift
constexpr float kStopped = 1.5f;    // m/s: you can open it
constexpr float kDriving = 3.f;     // m/s: it closes
constexpr float kTitleH = 0.044f, kTrailH = 0.034f, kFootH = 0.030f, kRowH = 0.0315f, kLineH = 0.0225f; // of a 0.70 high screen
constexpr float kUnder = 0.0150f, kUnderH = 0.0186f; // the smaller line under a label
constexpr float kText = 0.0190f, kSide = 0.150f, kList = 0.62f; // the tabs' share of the width; the rows' of the rest
constexpr size_t kLongest = 24;     // typed
constexpr double kAfterGun = 0.8;   // seconds after you let go of it that the MDT comes back
constexpr double kGunLongest = 20.0; // aiming for longer than this: it stays away

constexpr uint32_t kGold = 0xE8C25AFF, kWhite = 0xFFFFFFFF, kSoft = 0xA9B6C8FF, kDim = 0x7F8DA3FF, kBlueText = 0x6F9CFFFF;

constexpr uint64_t kBoneIndex = 0x3893EDB145357016ull;   // GET_ENTITY_BONE_INDEX_BY_NAME
constexpr uint64_t kBonePos = 0xCB97E35A7D305AF1ull;     // GET_WORLD_POSITION_OF_ENTITY_BONE
constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull; // GET_CONTROL_NORMAL
constexpr uint64_t kDisableControl = 0xF863094301664992ull; // DISABLE_CONTROL_ACTION
constexpr uint64_t kNearClip = 0x8D59EC9B56DBFD7Dull;    // SET_CAM_NEAR_CLIP
constexpr uint64_t kHoldControl = 0x045C4FA1175DA798ull; // SET_CONTROL_VALUE_NEXT_FRAME
constexpr uint64_t kFreeAiming = 0xB41E31626C906982ull;  // IS_PLAYER_FREE_AIMING
constexpr uint64_t kDriveBy = 0xE4070D404D3F7933ull;     // IS_PED_DOING_DRIVEBY
constexpr uint64_t kShooting = 0x32F80E5ECB9E97D7ull;    // IS_PED_SHOOTING
constexpr uint32_t kCarAim = 0x6777B840u, kGas = 0x5B9FD4E2u; // INPUT_VEH_CAR_AIM, INPUT_VEH_ACCELERATE
constexpr uint32_t kLookLeftRight = 0xA987235Fu, kLookUpDown = 0xD2047988u;
constexpr uint32_t kDefaultCamera = 0x019286A9u;         // DEFAULT_SCRIPTED_CAMERA
constexpr uint32_t kGlow = 0x6AE7842Cu;                  // screenglow_2

bool g_loaded = false, g_useCamera = true;
int g_key = 'I';
std::vector<Tab> g_tabs;
constexpr int kNoTab = -1000;
int g_tab = 0, g_wantTab = kNoTab; // the one you're going to: from the next frame on (a page can't be swapped while it's worked)
Header g_header;

State g_state = State::Closed;
double g_since = 0;             // when this state began
double g_drawnFrom = -1;        // when the picture came up (-1: not yet)
bool g_booted = false;          // this shift
double g_bootAt = 0;
Vehicle g_car;
mdtcam::Car g_spot;             // this car's laptop
bool g_flat = true;             // the panel, not the laptop
int g_cam = -1;
Pose g_from;                    // where the camera started, in the car's space
float g_correct = 1.f;          // the field of view's, once measured
int g_settled = 0;              // frames the camera has stood still
bool g_measured = false, g_corrected = false;
Rect g_rect;                    // where the screen is in the window

// The pointer.
float g_px = 0.5f, g_py = 0.4f, g_mouseX = 0.f, g_mouseY = 0.f;
bool g_seen = false, g_moved = false, g_free = false, g_wasDown = true, g_showPointer = false;
int g_away = 0, g_wheel = 0;
double g_lastInput = 0;

bool g_hosting = false;  // the menu's pages are drawn here
int g_menuOpened = 0;    // ui::opened() when that began
std::string g_page;      // the page of the last frame: a new one starts on its first row, not in its search box

// The letters on the screen, for a pad: ten to a row, and SPACE and DONE under them.
constexpr const char* kBoard[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL'", "ZXCVBNM-.\b"};
constexpr int kDoneFrom = 6; // the last row: SPACE left of this, DONE from it on
bool g_board = false;
int g_kx = 4, g_ky = 2, g_boardHold = 0;
double g_boardAt = 0;

enum class What
{
  Row,
  Less,
  More,
  Tab,
  Back,
  Close,
  Key // of the letters: its row * 10 + its place
};
struct Hit
{
  float x, y, w, h;
  What what;
  int index;
};
std::vector<Hit> g_hits, g_nextHits;
int g_over = -1; // of g_hits
int g_depth = 1; // pages open in this tab
bool g_drew = false; // this frame

// ---- Drawing: everything goes through these, so that it can be drawn again while the main script waits ----
struct Cmd
{
  enum Kind
  {
    kRect,
    kText,
    kPoly,
    kLine,
    kImage // align: its place in g_shots; only the middle of it, where you were looking
  } kind;
  float a = 0, b = 0, c = 0, d = 0, e = 0;
  uint32_t color = 0;
  int align = 0, font = 0;
  std::string text;
  std::vector<float> points;
};
std::vector<Cmd> g_cmds;
struct Shot // a picture of the game from a file
{
  std::string file;
  int texture = -1, w = 0, h = 0;
};
std::vector<Shot> g_shots;
float g_alpha = 1.f, g_k = 1.f; // the fade; the screen's height over 0.70

void run(const Cmd& c)
{
  switch (c.kind)
  {
  case Cmd::kRect: drawRect(c.a, c.b, c.c, c.d, c.color); break;
  case Cmd::kText:
    if (c.font)
      drawTextFont(c.text.c_str(), c.a, c.b, c.c, c.color, c.align, c.font);
    else
      drawText(c.text.c_str(), c.a, c.b, c.c, c.color, c.align);
    break;
  case Cmd::kPoly: drawPoly(c.points.data(), int(c.points.size() / 2), c.color); break;
  case Cmd::kLine: drawLine(c.a, c.b, c.c, c.d, c.e, c.color); break;
  case Cmd::kImage:
  {
    // (Newer than the ViceHook this is built against: looked up.)
    using Part = void (*)(int, float, float, float, float, float, float, float, float, float);
    static const auto s_part = reinterpret_cast<Part>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "drawImagePart")));
    if (c.align < 0 || c.align >= int(g_shots.size()) || g_shots[size_t(c.align)].texture < 0)
      break;
    const Shot& s = g_shots[size_t(c.align)];
    const float opacity = float(c.color & 0xFF) / 255.f, h = float(s.h) * 0.6f, w = std::min(float(s.w), h * 16.f / 9.f);
    if (s_part && s.h > 0)
      s_part(s.texture, std::min(float(s.w) - w, float(s.w) * 0.57f - w * 0.5f), float(s.h) * 0.2f, w, h, c.a, c.b, c.c, c.d, opacity);
    else
      drawImage(s.texture, c.a, c.b, c.c, c.d, opacity);
    break;
  }
  }
}

void put(Cmd c)
{
  const uint32_t alpha = uint32_t(float(c.color & 0xFF) * g_alpha);
  if (!alpha)
    return;
  c.color = (c.color & 0xFFFFFF00u) | alpha;
  run(c);
  g_cmds.push_back(std::move(c));
}

void rect(float x, float y, float w, float h, uint32_t color)
{
  Cmd c{Cmd::kRect};
  c.a = x, c.b = y, c.c = w, c.d = h, c.color = color;
  put(std::move(c));
}

void text(const std::string& s, float x, float y, float size, uint32_t color, int align = 0, int font = 0)
{
  if (s.empty())
    return;
  Cmd c{Cmd::kText};
  c.a = x, c.b = y, c.c = size, c.color = color, c.align = align, c.font = bare::on() ? 3 : font, c.text = s;
  put(std::move(c));
}

void poly(std::vector<float> points, uint32_t color)
{
  Cmd c{Cmd::kPoly};
  c.points = std::move(points), c.color = color;
  put(std::move(c));
}

void line(float x1, float y1, float x2, float y2, float width, uint32_t color)
{
  Cmd c{Cmd::kLine};
  c.a = x1, c.b = y1, c.c = x2, c.d = y2, c.e = width, c.color = color;
  put(std::move(c));
}

float windowAspect() // width over height
{
  static float s_aspect = 16.f / 9.f;
  static double s_next = 0;
  const double now = core::now();
  if (now >= s_next)
  {
    s_next = now + 1.0;
    DWORD pid = 0;
    const HWND fg = GetForegroundWindow();
    if (fg)
      GetWindowThreadProcessId(fg, &pid);
    RECT r{};
    if (fg && pid == GetCurrentProcessId() && GetClientRect(fg, &r) && r.right > 0 && r.bottom > 0)
      s_aspect = float(r.right) / float(r.bottom);
  }
  return s_aspect;
}

void rounded(float x, float y, float w, float h, float r, uint32_t color)
{
  const float rw = std::min(r / windowAspect(), w * 0.5f), rh = std::min(r, h * 0.5f);
  const float cx[4] = {x + w - rw, x + rw, x + rw, x + w - rw}, cy[4] = {y + rh, y + rh, y + h - rh, y + h - rh};
  std::vector<float> p;
  p.reserve(40);
  for (int i = 0; i < 20; ++i)
  {
    const float a = 1.5707963f * float(i / 5) + 1.5707963f * float(i % 5) / 4.f;
    p.push_back(cx[i / 5] + std::cos(a) * rw);
    p.push_back(cy[i / 5] - std::sin(a) * rh);
  }
  poly(std::move(p), color);
}

// What a row's picture and bar are drawn with.
const rowart::Pen& pen()
{
  static const rowart::Pen k{[](const std::vector<float>& xy, uint32_t c) { poly(xy, c); },
                             [](float x1, float y1, float x2, float y2, float w, uint32_t c) { line(x1, y1, x2, y2, w, c); }};
  return k;
}

// ---- Pictures from files (your body camera's) ----
// Its place in g_shots.
int picture(const std::string& file)
{
  for (size_t i = 0; i < g_shots.size(); ++i)
    if (g_shots[i].file == file)
      return int(i);
  Shot s;
  s.file = file;
  // Its size is in the first bytes of a PNG.
  wchar_t path[MAX_PATH] = {};
  MultiByteToWideChar(CP_UTF8, 0, file.c_str(), -1, path, MAX_PATH);
  if (FILE* in = _wfopen(path, L"rb"))
  {
    unsigned char b[24] = {};
    if (std::fread(b, 1, sizeof(b), in) == sizeof(b) && b[1] == 'P' && b[2] == 'N' && b[3] == 'G')
      s.w = b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19], s.h = b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23];
    std::fclose(in);
  }
  if (s.w > 0 && s.h > 0)
    s.texture = createTexture(file.c_str());
  if (s.texture < 0)
    core::log("mdt: no picture %s", file.c_str());
  else
    preloadTextures(&s.texture, 1); // (big ones: read beside the game, not in a frame of it)
  g_shots.push_back(s);
  return int(g_shots.size()) - 1;
}

void dropPictures()
{
  for (const Shot& s : g_shots)
    if (s.texture >= 0)
      releaseTexture(s.texture);
  g_shots.clear();
}

// ---- Text, measured once ----
struct Measured
{
  std::unordered_map<std::string, float> words;
  std::unordered_map<std::string, menurows::Row> rows;
  std::unordered_map<std::string, std::vector<std::string>> texts;
  float check = -1.f;
};
Measured g_text;

float measure(const std::string& s, float size)
{
  const std::string key = core::fmt("%.5f|", size) + s;
  const auto it = g_text.words.find(key);
  if (it != g_text.words.end())
    return it->second;
  const float w = bare::on() ? bare::width(s, size) : getTextWidth(s.c_str(), size);
  return g_text.words[key] = w > 0.f ? w : langrules::width(s) * size * 0.31f;
}

menurows::Measure measureAt(float size)
{
  return [size](const std::string& s) { return measure(s, size); };
}

void measuredTick()
{
  const float now = getTextWidth("Leonida 0123", kText) + (bare::on() ? 1.f : 0.f); // (the Bare look's letters are others)
  if (std::fabs(now - g_text.check) > 1e-6f || g_text.words.size() > 5000 || g_text.rows.size() > 600 || g_text.texts.size() > 300)
    g_text = Measured{};
  g_text.check = now;
}

const std::vector<std::string>& wrapped(const std::string& s, float size, float width)
{
  const std::string key = core::fmt("%.5f|%.4f|", size, width) + s;
  const auto it = g_text.texts.find(key);
  return it != g_text.texts.end() ? it->second : g_text.texts[key] = menurows::wrap(s, width, measureAt(size));
}

const menurows::Row& rowOf(const std::string& label, const std::string& value, float fixed, float room, float size)
{
  const std::string key = core::fmt("%.4f|%.4f|%.5f|", fixed, room, size) + label + '\x1f' + value;
  const auto it = g_text.rows.find(key);
  return it != g_text.rows.end() ? it->second
                                 : g_text.rows[key] = menurows::row(label, value, fixed, room, 0.010f, measureAt(size));
}

// On one line, shortened when it has to be, on whole characters.
std::string fit(std::string s, float size, float width)
{
  if (measure(s, size) <= width)
    return s;
  while (!s.empty() && measure(s + "...", size) > width)
  {
    size_t n = s.size() - 1;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
      --n;
    s.erase(n);
  }
  return s + "...";
}

// ---- The camera ----
V of(Vector3 v)
{
  return {v.x, v.y, v.z};
}

struct Axes
{
  V at, right, ahead, up;
};
Axes axesOf(const Vehicle& v)
{
  Axes a;
  a.at = of(game::offset(v, 0.f, 0.f, 0.f));
  a.right = of(game::offset(v, 1.f, 0.f, 0.f)) - a.at;
  a.ahead = of(game::offset(v, 0.f, 1.f, 0.f)) - a.at;
  a.up = of(game::offset(v, 0.f, 0.f, 1.f)) - a.at;
  return a;
}
V outOf(const Axes& a, V d) // a direction, from the car's space to the world's
{
  return a.right * d.x + a.ahead * d.y + a.up * d.z;
}
V into(const Axes& a, V d)
{
  return {mdtcam::dot(d, a.right), mdtcam::dot(d, a.ahead), mdtcam::dot(d, a.up)};
}

bool cameraThere()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {0x15B993B9A8320786ull, 0x9EC7FF3778D6A435ull, 0x611B6219061182BEull, 0xF52878E69C20597Eull,
                       0x77262BD6D89991A6ull, 0x1B6BD1B0CCD7EE98ull, 0x2802AEBAB1981F49ull, 0x3AC92C60BBEA0759ull,
                       0xE391F2AC5DB3E2CBull, 0xF467A691A6ACDFDFull, 0xA7D6A859FDAD2D4Aull, 0x311391AF095691A5ull})
      if (!game::has(h))
        ok = 0;
    if (!ok)
      core::log("mdt: a camera function is missing: the MDT is always the panel");
  }
  return ok == 1;
}

void aim(const Pose& p)
{
  if (g_cam < 0 || !game::exists(g_car))
    return;
  const Axes a = axesOf(g_car);
  const V at = a.at + outOf(a, p.at);
  Pose w;
  w.fwd = mdtcam::unit(outOf(a, p.fwd));
  w.up = mdtcam::unit(outOf(a, p.up));
  const V r = mdtcam::angles(w);
  static const bool s_radians = [] {
    const float f = CAM::GET_GAMEPLAY_CAM_FOV();
    core::log("mdt: the game's own field of view reads %.2f", f);
    return f > 0.f && f < 3.2f;
  }();
  CAM::SET_CAM_COORD(g_cam, game::vec(at.x, at.y, at.z), FALSE);
  CAM::SET_CAM_ROT(g_cam, game::vec(game::degreesToRot(r.x), game::degreesToRot(r.y), game::degreesToRot(r.z)), 2, FALSE);
  CAM::SET_CAM_FOV(g_cam, s_radians ? p.fov * 0.01745329f : p.fov);
}

// Your eyes as the game shows them in first person, else the driver's.
Pose startPose()
{
  Pose p = mdtcam::eyes(g_spot);
  const float before = p.fov;
  game::camForward(); // (the game's unit for angles is learned from it)
  if (!CAM::IS_FIRST_PERSON_CAMERA_ACTIVE(TRUE, TRUE, FALSE))
    return p;
  const Axes a = axesOf(g_car);
  const V at = into(a, of(CAM::GET_GAMEPLAY_CAM_COORD()) - a.at);
  if (mdtcam::length(at - p.at) > 0.6f)
    return p; // that isn't the driver's head
  const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
  const float rad = 0.01745329f, pitch = game::rotToDegrees(rot.x) * rad, yaw = game::rotToDegrees(rot.z) * rad;
  const V fwd{-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
  const V right = mdtcam::unit(mdtcam::cross(fwd, V{0.f, 0.f, 1.f}));
  p.at = at;
  p.fwd = mdtcam::unit(into(a, fwd));
  p.up = mdtcam::unit(into(a, mdtcam::cross(right, fwd)));
  float fov = CAM::GET_GAMEPLAY_CAM_FOV();
  fov = fov > 0.f && fov < 3.2f ? fov * 57.29578f : fov;
  p.fov = fov > 15.f && fov < 100.f ? fov : before;
  return p;
}

bool startCamera()
{
  const mdtcam::Car* spot = g_useCamera ? mdtcam::car(game::model(g_car)) : nullptr;
  if (!spot || !cameraThere())
  {
    core::log("mdt: %s: shown as a panel", !g_useCamera ? "the camera is off in lpdfr.ini" : !spot ? "no laptop known in this car" : "no camera");
    return false;
  }
  g_spot = *spot;
  // Where the laptop really is, should the game tell.
  if (game::has(kBoneIndex) && game::has(kBonePos))
  {
    const int bone = vh::invoke<int>(kBoneIndex, g_car, kGlow);
    if (bone < 0)
    {
      core::log("mdt: this car has no laptop in it: shown as a panel");
      return false;
    }
    {
      const Axes a = axesOf(g_car);
      const V off = into(a, of(vh::invoke<Vector3>(kBonePos, g_car, int32_t(bone))) - a.at) - g_spot.bone;
      core::log("mdt: the laptop's own bone is %.0f cm from where it should be", mdtcam::length(off) * 100.f);
      if (mdtcam::length(off) > 0.01f && mdtcam::length(off) < 0.3f)
        g_spot.middle = g_spot.middle + off;
    }
  }
  g_from = startPose();
  g_cam = CAM::CREATE_CAMERA(kDefaultCamera, FALSE);
  if (g_cam < 0)
  {
    core::log("mdt: the game made no camera: shown as a panel");
    return false;
  }
  aim(g_from);
  if (game::has(kNearClip))
    CAM::SET_CAM_NEAR_CLIP(g_cam, 0.05f);
  CAM::SET_CAM_ACTIVE(g_cam, TRUE);
  CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
  core::log("mdt: at the laptop of a %s: camera %d, from %.2f %.2f %.2f to %.2f %.2f %.2f of the car", g_spot.name, g_cam,
            g_from.at.x, g_from.at.y, g_from.at.z, mdtcam::facing(g_spot).at.x, mdtcam::facing(g_spot).at.y,
            mdtcam::facing(g_spot).at.z);
  return true;
}

void endCamera()
{
  if (g_cam < 0)
    return;
  // (A plugin that has the screen may show it through a camera of its own by now: that one stays on.)
  if (!input::screenTaken() || CAM::IS_CAM_RENDERING(g_cam))
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
  CAM::SET_CAM_ACTIVE(g_cam, FALSE);
  CAM::DESTROY_CAM(g_cam, FALSE);
  g_cam = -1;
}

// The panel: as big as the laptop's screen will be.
Rect panelRect()
{
  Rect r;
  r.h = mdtcam::kFill;
  r.w = std::min(0.96f, r.h * mdtcam::kWide / mdtcam::kTall / windowAspect());
  r.x = 0.5f - r.w * 0.5f;
  r.y = mdtcam::kMiddle - r.h * 0.5f;
  return r;
}

// The camera is there: where is the display on screen? TRUE once that's settled one way or the other.
bool measureScreen()
{
  const Rect want = panelRect();
  const Axes a = axesOf(g_car);
  V corner[4];
  mdtcam::corners(g_spot, corner);
  float x[4], y[4];
  bool seen = true;
  for (int i = 0; i < 4; ++i)
  {
    const V w = a.at + outOf(a, corner[i]);
    seen = game::screenPos(game::vec(w.x, w.y, w.z), &x[i], &y[i]) && seen;
  }
  const bool rendering = CAM::IS_CAM_RENDERING(g_cam) != FALSE;
  float off = 1.f;
  const Rect r = seen ? mdtcam::upright(x, y, &off) : Rect{};
  core::log("mdt: the screen is at x %.3f..%.3f y %.3f..%.3f (should be %.3f..%.3f, %.3f..%.3f), %.3f out of square, camera %s",
            r.x, r.x + r.w, r.y, r.y + r.h, want.x, want.x + want.w, want.y, want.y + want.h, off,
            rendering ? "showing" : "not showing");
  const bool sane = seen && off < 0.03f && r.w > 0.2f && r.h > 0.25f && r.x > -0.02f && r.y > -0.02f && r.x + r.w < 1.02f &&
                    r.y + r.h < 1.02f;
  const float size = r.h / mdtcam::kFill;
  if (seen && off < 0.06f && !g_corrected && size > 0.2f && size < 4.f && std::fabs(size - 1.f) > 0.04f)
  {
    g_corrected = true;
    g_correct = size;
    core::log("mdt: it's %.2f times the size it should be: the field of view is corrected", size);
    g_settled = 0;
    return false;
  }
  if (sane)
    g_rect = r;
  else
  {
    core::log("mdt: that can't be right: shown as a panel");
    endCamera();
    g_flat = true;
    g_rect = want;
  }
  return true;
}

// ---- Opening and closing ----
// Why it can't be used now ("" when it can). OPEN: it's up already.
std::string blocked(bool open)
{
  const Ped me = game::me();
  if (!duty::on())
    return "Go on duty first to use the MDT.";
  if (!game::exists(me) || game::dead(me))
    return "You're down.";
  const Vehicle car = game::inVehicle(me) ? game::vehicleOf(me) : Vehicle{};
  if (!game::exists(car) || !(lightbar::policeCar(car) || fleet::madeHere(car) || car == duty::patrolCar()) ||
      game::driverOf(car) != me)
    return "The MDT is the laptop in your patrol car: sit at the wheel to use it.";
  if (open && car != g_car)
    return "You changed cars.";
  if (game::speed(car) > (open ? kDriving : kStopped))
    return "Stop the car to use the MDT.";
  return "";
}

void showTab(int i)
{
  if (g_tabs.empty())
    return;
  g_tab = (i % int(g_tabs.size()) + int(g_tabs.size())) % int(g_tabs.size());
  g_page.clear();
  ui::dropPages();
  g_tabs[size_t(g_tab)].open();
}

void start(State s, double now)
{
  g_state = s;
  g_since = now;
}

void hostOn(bool on);

// At once: no camera on its way back.
void drop()
{
  if (g_state == State::Closed)
    return;
  endCamera();
  if (g_hosting && ui::isOpen())
    ui::close();
  hostOn(false);
  ui::dropParked();
  g_cmds.clear();
  g_hits.clear();
  g_state = State::Closed;
}

// MENU: the police menu was just opened, and stays.
void shut(const std::string& why, double now, bool menu = false)
{
  if (g_state == State::Aside)
  {
    core::log("mdt: closed: %s", why.c_str());
    return drop();
  }
  if (g_state != State::Opening && g_state != State::On)
    return;
  core::log("mdt: closed: %s", why.c_str());
  hostOn(false);
  if (!menu && ui::isOpen())
    ui::close();
  g_hits.clear();
  if (g_cam < 0)
  {
    g_cmds.clear();
    g_state = State::Closed;
    return;
  }
  start(State::Closing, now);
}

// ---- Your gun ----
struct Gun
{
  bool right = false;    // the right mouse button
  bool aiming = false;   // the game says so
  bool shooting = false;
  bool fire = false;     // RB, which fires in a car
  bool wheel = false;    // LB, the weapon wheel
  bool chord = false;    // the d-pad, A or B: with LT or LB held that's a command, of LPDFR's or another plugin's
  bool trigger = false;  // you pulled it, as far as that can be told
};
Gun gun()
{
  Gun g;
  auto yes = [](uint64_t v) { return (v & 0xFF) != 0; };
  const Ped me = game::me();
  g.aiming = (game::has(kFreeAiming) && yes(vh::invoke<uint64_t>(kFreeAiming, game::playerId()))) ||
             (game::has(kDriveBy) && yes(vh::invoke<uint64_t>(kDriveBy, me)));
  g.shooting = game::has(kShooting) && yes(vh::invoke<uint64_t>(kShooting, me));
  VhMouse m{};
  m.size = sizeof(m);
  const bool mouse = getMouseState(&m) && m.inside;
  g.right = mouse && (m.buttons & 2);
  VhPad p{};
  if (!input::keyboardEcho() && getPadState(&p)) // (VODKA turns keys into pad buttons too)
  {
    g.fire = (p.buttons & 0x0200) != 0;
    g.wheel = (p.buttons & 0x0100) != 0;
    g.chord = (p.buttons & 0x300F) != 0;
  }
  g.trigger = g.shooting || g.fire || (g.right && (m.buttons & 1));
  return g;
}

// Something that has to be on for a while, from when it's switched on: what was on already doesn't count.
struct Held
{
  double at = -2; // -1: off, -2: on, not counted
  bool tick(bool on, double now, double seconds)
  {
    if (!on)
      at = -1;
    else if (at == -1)
      at = now;
    return at >= 0 && now - at >= seconds;
  }
};
struct Reach
{
  Held right, aiming, shooting, fire, wheel;
} g_reach;

// You reach for it: with what (nullptr: no).
const char* reaching(double now)
{
  const Gun g = gun();
  if (g.chord)
    g_reach.aiming.at = g_reach.wheel.at = -2; // LT or LB is held for that
  const bool right = g_reach.right.tick(g.right, now, 0), shooting = g_reach.shooting.tick(g.shooting, now, 0);
  const bool fire = g_reach.fire.tick(g.fire, now, 0), aiming = g_reach.aiming.tick(g.aiming, now, 0.25);
  const bool wheel = g_reach.wheel.tick(g.wheel, now, 0.35);
  return right ? "the right mouse button" : fire ? "you fire" : shooting ? "you're shooting" : aiming ? "you aim"
         : wheel ? "the weapon wheel" : nullptr;
}

double g_gunAt = 0;       // the last time it was in use
bool g_fired = false, g_holdAim = false, g_saidAim = false;

// The game's own view at once. The MDT's camera goes a moment later: the game glides away from it.
void stepAside(const char* why, double now)
{
  core::log("mdt: out of your way: %s", why);
  ui::park();
  hostOn(false);
  g_hits.clear();
  g_cmds.clear();
  g_gunAt = now;
  g_fired = g_saidAim = false;
  g_holdAim = gun().right;
  if (g_cam >= 0)
    CAM::RENDER_SCRIPT_CAMS(FALSE, TRUE, 150, TRUE, FALSE, 0);
  start(State::Aside, now);
}

void begin(double now);

void aside(double now)
{
  if (g_cam >= 0 && now - g_since > 0.3)
  {
    CAM::SET_CAM_ACTIVE(g_cam, FALSE);
    CAM::DESTROY_CAM(g_cam, FALSE);
    g_cam = -1;
  }
  const Gun g = gun();
  // The press that got you here was kept from the game like every click on the MDT, so it doesn't know the button is down:
  // aiming is held for it until you let go.
  g_holdAim = g_holdAim && g.right;
  if (g_holdAim && game::has(kHoldControl))
    vh::invoke<void>(kHoldControl, int32_t(0), kCarAim, 1.f);
  if (g.right || g.aiming || g.fire || g.wheel || g.shooting)
    g_gunAt = now;
  g_fired = g_fired || g.trigger;
  if (!g_saidAim && now - g_since > 0.5)
  {
    g_saidAim = true;
    core::log("mdt: half a second later the game says you're %s", g.aiming ? "aiming" : "not aiming");
  }
  const std::string why = blocked(false);
  if (!why.empty())
    shut(why, now);
  else if (ui::isOpen())
    shut("the police menu was opened", now, true);
  else if (now - g_since > kGunLongest)
    shut("you still have your gun out", now);
  else if (now - g_gunAt > kAfterGun)
  {
    if (g_fired)
      shut("you fired", now);
    else if (ui::unpark())
    {
      core::log("mdt: back");
      begin(now);
    }
    else
      shut("its pages are gone", now);
  }
}

bool drivingOff()
{
  if (!game::has(kControlNormal) || game::speed(g_car) < 0.8f)
    return false;
  const float gas = vh::invoke<float>(kControlNormal, int32_t(0), kGas);
  return std::isfinite(gas) && gas > 0.3f;
}

// ---- What you do ----
void lookAxes(float* x, float* y)
{
  float to[2] = {0.f, 0.f};
  if (game::has(kControlNormal))
    for (int i = 0; i < 2; ++i)
    {
      const float v = vh::invoke<float>(kControlNormal, int32_t(0), i ? kLookUpDown : kLookLeftRight);
      to[i] = std::isfinite(v) ? v : 0.f;
    }
  // A pad's stick: slow near its middle to hit a row, quick when it's pushed over.
  VhPad p{};
  if (getPadState(&p))
  {
    const float x = float(p.thumbRX) / 32767.f, y = float(-p.thumbRY) / 32767.f, l = std::sqrt(x * x + y * y);
    if (l > 0.2f)
    {
      const float t = std::min(1.f, (l - 0.2f) / 0.75f), speed = 0.12f + 1.25f * t * t;
      to[0] = x / l * speed, to[1] = y / l * speed;
    }
  }
  if (game::has(kDisableControl))
    for (uint32_t c : {kLookLeftRight, kLookUpDown})
      vh::invoke<void>(kDisableControl, int32_t(0), c, TRUE);
  *x = to[0], *y = to[1];
}

// The pointer goes by the mouse's own cursor, or (while the game holds that in the middle) by the camera's controls.
// Returns the wheel's notches; *moved: it did; *click: the button went down.
int pointer(double now, bool* moved, bool* click)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_lastInput)));
  g_lastInput = now;
  float lx, ly;
  lookAxes(&lx, &ly);
  VhMouse m{};
  m.size = sizeof(m);
  int notches = 0;
  bool cursor = false;
  *moved = *click = false;
  if (getMouseState(&m))
  {
    cursor = g_seen && m.inside && std::fabs(m.x - g_mouseX) + std::fabs(m.y - g_mouseY) > 0.0005f;
    g_moved = g_moved || cursor;
    const float off = std::fabs(m.x - 0.5f) + std::fabs(m.y - 0.5f);
    if (off < 0.01f)
      g_away = 0, g_free = g_free && !cursor; // put back in the middle: it's held (or you're only passing)
    else if (g_moved && m.inside && off > 0.1f && ++g_away >= 3 && !g_free)
      g_free = cursor = true;
    if (g_seen)
      notches = m.wheel / 120 - g_wheel;
    g_seen = true;
    g_mouseX = m.x, g_mouseY = m.y, g_wheel = m.wheel / 120;
    const bool down = (m.buttons & 1) != 0;
    *click = down && !g_wasDown;
    g_wasDown = down;
  }
  if (g_free && cursor)
    g_px = m.x, g_py = m.y, *moved = true;
  else if (!g_free && std::fabs(lx) + std::fabs(ly) > 0.01f)
  {
    g_px += std::max(-1.4f, std::min(1.4f, lx)) * dt / windowAspect();
    g_py += std::max(-1.4f, std::min(1.4f, ly)) * dt;
    *moved = true;
  }
  g_px = std::max(g_rect.x, std::min(g_rect.x + g_rect.w - 0.0005f, g_px));
  g_py = std::max(g_rect.y, std::min(g_rect.y + g_rect.h - 0.0005f, g_py));
  g_showPointer = g_showPointer || *moved || *click;
  return notches;
}

void removeLast(std::string* s)
{
  while (!s->empty())
  {
    const bool more = (static_cast<unsigned char>(s->back()) & 0xC0) == 0x80;
    s->pop_back();
    if (!more)
      break;
  }
}

bool ready(double now) // up and running
{
  return g_state == State::On && g_drawnFrom >= 0 && now - g_bootAt >= (g_booted ? 0.0 : kBoot);
}

// One letter, digit or '\b' into a box.
void type(std::string* s, char c)
{
  if (c == '\b')
    return removeLast(s);
  const bool plain = std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '\'' || c == '.';
  if (plain && s->size() < kLongest && !(c == ' ' && s->empty()))
    *s += char(std::toupper(static_cast<unsigned char>(c)));
}

// The first row after I that isn't a heading (I: there's none).
int rowAfter(const ui::Items& items, int i)
{
  for (int k = i + 1; k < int(items.size()); ++k)
    if (!items[size_t(k)].header)
      return k;
  return i;
}

void pressKey(int key, const ui::Items& items, int* sel)
{
  g_ky = key / 10, g_kx = key % 10;
  if (g_ky < 4)
    type(items[size_t(*sel)].text, kBoard[g_ky][g_kx]);
  else if (g_kx < kDoneFrom)
    type(items[size_t(*sel)].text, ' ');
  else
  {
    g_board = false;
    *sel = rowAfter(items, *sel); // what it found
  }
  radio::sfx(radio::Sfx::Move);
}

// The d-pad on the letters. Sideways goes on while it's held, as up and down do by themselves.
void boardKeys(const VhPad& pad, double now, input::Nav* in)
{
  int dx = int(in->right) - int(in->left);
  const int hold = (pad.buttons & 0x0008) || pad.thumbLX > 20000 ? 1 : (pad.buttons & 0x0004) || pad.thumbLX < -20000 ? -1 : 0;
  if (!hold || hold != g_boardHold)
    g_boardHold = hold, g_boardAt = now + 0.35;
  else if (now >= g_boardAt)
    dx = hold, g_boardAt = now + 0.09;
  const int dy = in->downN - in->upN;
  if (dx || dy)
    radio::sfx(radio::Sfx::Move);
  g_ky = ((g_ky + dy) % 5 + 5) % 5;
  if (g_ky == 4 && dx)
    g_kx = g_kx < kDoneFrom ? 8 : 2; // SPACE and DONE, the two there are
  else
    g_kx = ((g_kx + dx) % 10 + 10) % 10;
  in->up = in->down = in->left = in->right = false;
  in->upN = in->downN = 0;
}

void onInput(const ui::Items& items, int* sel, input::Nav* in)
{
  const double now = core::now();
  const std::string typed = input::typed();
  const bool key = input::keyPressed(g_key);
  int turn = int(input::keyPressed(VK_TAB)) + int(input::keyPressed(VK_NEXT)) - int(input::keyPressed(VK_PRIOR));
  VhPad pad{};
  getPadState(&pad);
  if (!ready(now))
  {
    const bool back = in->back;
    *in = input::Nav{};
    input::setTyping(false);
    if (back || (key && g_state == State::On))
      shut("you closed it", now);
    return;
  }
  auto isBox = [&](int i) { return i >= 0 && i < int(items.size()) && items[size_t(i)].text; };
  if (in->pad && (pad.buttons & 0x0100))
    *in = input::Nav{}; // LB and the d-pad, A or B: a siren plugin's
  const std::string page = std::to_string(g_tab) + "|" + ui::pageTitle();
  if (page != g_page)
  {
    g_page = page;
    if (isBox(*sel))
      *sel = rowAfter(items, *sel); // your keys stay yours until you go to the box
  }
  g_board = g_board && isBox(*sel);
  if (!isBox(*sel) && key)
    return shut("you closed it", now);
  // The letters for a pad.
  if (g_board)
  {
    if (in->up || in->down || in->left || in->right)
      g_showPointer = false;
    boardKeys(pad, now, in);
    if (in->back)
      g_board = in->back = false, radio::sfx(radio::Sfx::Back);
  }
  if (in->up || in->down || in->left || in->right)
    g_showPointer = false;
  if (isBox(*sel))
    for (char c : typed)
      type(items[size_t(*sel)].text, c);

  // The mouse.
  bool moved = false, click = false;
  const int wheel = pointer(now, &moved, &click);
  g_over = -1;
  for (int i = int(g_hits.size()) - 1; i >= 0 && g_over < 0; --i)
  {
    const Hit& h = g_hits[size_t(i)];
    if (g_showPointer && g_px >= h.x && g_px < h.x + h.w && g_py >= h.y && g_py < h.y + h.h)
      g_over = i;
  }
  const Hit* over = g_over >= 0 ? &g_hits[size_t(g_over)] : nullptr;
  // A on a pad clicks what its pointer is on; without the pointer it's for the highlighted row, or letter.
  const bool thumb = in->ok && in->pad;
  if (thumb && over)
    click = true, in->ok = false;
  else if (in->ok && g_board)
  {
    in->ok = false;
    pressKey(g_ky * 10 + g_kx, items, sel);
  }
  else if (in->ok && isBox(*sel))
  {
    in->ok = false;
    if (thumb)
      g_board = true, radio::sfx(radio::Sfx::Select);
    else
      *sel = rowAfter(items, *sel), radio::sfx(radio::Sfx::Move);
  }
  const bool row = over && (over->what == What::Row || over->what == What::Less || over->what == What::More) &&
                   over->index < int(items.size()) && !items[size_t(over->index)].header;
  if (row && ((moved && !g_board) || click))
    *sel = over->index;
  if (over && over->what == What::Key && moved)
    g_ky = over->index / 10, g_kx = over->index % 10;
  if (click && over)
    switch (over->what)
    {
    case What::Row:
      if (row && !items[size_t(over->index)].text)
      {
        if (items[size_t(over->index)].select)
          in->ok = true;
        else if (items[size_t(over->index)].adjust)
          in->right = true;
      }
      else if (row && thumb)
        g_board = true, radio::sfx(radio::Sfx::Select);
      break;
    case What::Key:
      if (g_board && isBox(*sel))
        pressKey(over->index, items, sel);
      break;
    case What::Less: in->left = row; break;
    case What::More: in->right = row; break;
    case What::Tab: g_wantTab = over->index; break;
    case What::Back: in->back = g_depth > 1; break;
    case What::Close: return shut("you closed it", now);
    }
  if (wheel > 0 && !g_board)
    in->up = true, in->upN += wheel;
  else if (wheel < 0 && !g_board)
    in->down = true, in->downN -= wheel;

  // Left and right change the tab, or the row's own value; left goes back from a page further in.
  const bool own = *sel >= 0 && *sel < int(items.size()) && items[size_t(*sel)].adjust;
  if (!own && (in->left || in->right))
  {
    if (g_depth <= 1)
      turn += in->right ? 1 : -1;
    else if (in->left)
      in->back = true;
    in->left = in->right = false;
  }
  if (turn)
    g_wantTab = g_tab + (turn > 0 ? 1 : -1);
  input::setTyping(isBox(*sel) && !in->up && !in->down && !turn);
}

// A click on the screen mustn't fire your gun, and these keys and buttons work the pages. Everything else is yours.
void block()
{
  blockGameInput(VH_BLOCK_MOUSE | (input::typing() ? VH_BLOCK_KEYBOARD : 0));
  input::keepPad();
  if (!input::typing())
    for (int vk : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK, VK_ESCAPE, VK_TAB, VK_PRIOR, VK_NEXT, VK_NUMPAD0,
                   VK_NUMPAD2, VK_NUMPAD4, VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD8, g_key})
      if (vk)
        blockGameKey(vk);
}

// ---- The picture ----
void shield(float x, float y, float h)
{
  const float w = h * 0.8f / windowAspect(), m = h * 0.2f;
  poly({x, y, x + w, y, x + w, y + h * 0.62f, x + w * 0.5f, y + h, x, y + h * 0.62f}, kGold);
  rect(x + m / windowAspect(), y + m, w - 2.f * m / windowAspect(), h * 0.36f, 0x0B1A38FF);
}

void hit(float x, float y, float w, float h, What what, int index = 0)
{
  g_nextHits.push_back({x, y, w, h, what, index});
}

bool overIt(What what, int index)
{
  return g_over >= 0 && g_over < int(g_hits.size()) && g_hits[size_t(g_over)].what == what && g_hits[size_t(g_over)].index == index;
}

void background(const Rect& r)
{
  const float edge = 0.006f, ew = edge / windowAspect();
  if (bare::on())
  {
    rect(r.x - ew * 0.5f, r.y - edge * 0.5f, r.w + ew, r.h + edge, g_flat ? 0x070B16F0 : 0x070B16FF);
    return;
  }
  if (g_flat)
  {
    rounded(r.x - ew * 2.f + 0.004f, r.y - edge * 2.f + 0.008f, r.w + ew * 4.f, r.h + edge * 5.f, 0.014f, 0x00000080);
    rounded(r.x - ew * 2.f, r.y - edge * 2.f, r.w + ew * 4.f, r.h + edge * 5.f, 0.014f, 0x15181DFF);
  }
  else
    rect(r.x - ew * 0.5f, r.y - edge * 0.5f, r.w + ew, r.h + edge, 0x050608FF);
  constexpr int kBands = 14;
  for (int i = 0; i < kBands; ++i)
  {
    const float t = float(i) / float(kBands - 1);
    auto mix = [&](int a, int b) { return uint32_t(float(a) + float(b - a) * t); };
    rect(r.x, r.y + r.h * float(i) / float(kBands), r.w, r.h / float(kBands) + 0.0006f,
         mix(0x10, 0x07) << 24 | mix(0x1E, 0x0D) << 16 | mix(0x3C, 0x1C) << 8 | 0xFF);
  }
}

// Light on the glass, over everything.
void glass(const Rect& r)
{
  if (bare::on())
    return;
  poly({r.x + r.w * 0.56f, r.y, r.x + r.w * 0.80f, r.y, r.x + r.w * 0.52f, r.y + r.h, r.x + r.w * 0.28f, r.y + r.h}, 0xFFFFFF05);
  poly({r.x + r.w * 0.84f, r.y, r.x + r.w * 0.90f, r.y, r.x + r.w * 0.62f, r.y + r.h, r.x + r.w * 0.56f, r.y + r.h}, 0xFFFFFF04);
}

void bootScreen(const Rect& r, double now)
{
  const float k = g_k, t = std::min(1.f, float((now - g_bootAt) / kBoot));
  const float cx = r.x + r.w * 0.5f, y = r.y + r.h * 0.34f;
  shield(cx - 0.036f * k * 0.8f / windowAspect(), y - 0.095f * k, 0.072f * k);
  text("LPDFR MDT", cx, y, 0.040f * k, kWhite, 1, 2);
  text(lang::tr("LEONIDA MOBILE DATA TERMINAL"), cx, y + 0.048f * k, 0.0150f * k, kSoft, 1, 3);
  const float w = r.w * 0.30f;
  rounded(cx - w * 0.5f, y + 0.092f * k, w, 0.006f * k, 0.003f * k, 0x1C2A44FF);
  rounded(cx - w * 0.5f, y + 0.092f * k, std::max(0.004f, w * t), 0.006f * k, 0.003f * k, 0x3D7BFFFF);
  text(lang::tr(t < 0.5f ? "Connecting to " + g_header.unit + " dispatch" : "Signed in as " + g_header.callsign), cx, y + 0.110f * k, 0.0140f * k,
       kDim, 1, 3);
}

void titleBar(const Rect& r)
{
  const float k = g_k, h = kTitleH * k, y = r.y;
  const bool words = bare::on();
  float x = r.x + 0.011f;
  if (!words)
  {
    rect(r.x, y, r.w, h, 0x16305EFF);
    rect(r.x, y + h - 0.0016f, r.w, 0.0016f, 0xE8C25AB0);
    shield(r.x + 0.007f, y + 0.007f * k, 0.030f * k);
    x = r.x + 0.007f + 0.030f * k * 0.8f / windowAspect() + 0.007f;
    text("LPDFR MDT", x, y + 0.0095f * k, 0.0230f * k, kWhite, 0, 2);
    x += measure("LPDFR MDT", 0.0230f * k) + 0.008f;
  }
  // From the right: close, the shift's clock, your status, your callsign.
  const float bw = 0.030f * k / windowAspect() * 1.2f, bx = r.x + r.w - bw - 0.004f;
  const bool on = overIt(What::Close, 0);
  if (on || !words)
    rounded(bx, y + 0.007f * k, bw, 0.029f * k, 0.006f * k, on ? 0xD8262BFF : 0xFFFFFF14);
  {
    const float cx = bx + bw * 0.5f, cy = y + 0.0215f * k, d = 0.0062f * k, dx = d / windowAspect();
    line(cx - dx, cy - d, cx + dx, cy + d, 0.0022f * k, kWhite);
    line(cx + dx, cy - d, cx - dx, cy + d, 0.0022f * k, kWhite);
  }
  hit(bx, y, bw, h, What::Close);
  float right = bx - 0.010f;
  const float size = 0.0165f * k, ty = y + (h - size) * 0.5f - 0.001f;
  text(g_header.shift, right, ty, size, 0xE8EEF8FF, 2);
  right -= measure(g_header.shift, size) + 0.010f;
  if (words)
  {
    const std::string state = barerules::quiet(lang::tr(g_header.state));
    text(state, right, ty, size, bare::lifted(g_header.color), 2);
    right -= measure(state, size) + 0.012f;
    text(g_header.callsign, right, ty, size, 0xE8EEF8FF, 2);
    right -= measure(g_header.callsign, size) + 0.012f;
    text(fit(lang::tr(g_header.department), 0.0190f * k, std::max(0.f, right - x)), x, y + (h - 0.0190f * k) * 0.5f - 0.001f, 0.0190f * k, kWhite);
    return;
  }
  const std::string state = lang::tr(g_header.state);
  const float cs = 0.0140f * k, cw = measure(state, cs) + 0.014f, ch = 0.024f * k;
  rounded(right - cw, y + (h - ch) * 0.5f, cw, ch, 0.006f * k, g_header.color);
  text(state, right - cw * 0.5f, y + (h - cs) * 0.5f - 0.001f, cs, 0x08101FFF, 1);
  right -= cw + 0.010f;
  text(g_header.callsign, right, ty, size, kGold, 2);
  right -= measure(g_header.callsign, size) + 0.012f;
  text(fit(lang::tr(g_header.department), 0.0145f * k, std::max(0.f, right - x)), x, y + (h - 0.0145f * k) * 0.5f, 0.0145f * k, 0xC9D6EAFF);
}

void tabs(const Rect& r)
{
  const float k = g_k, w = r.w * kSide, top = r.y + kTitleH * k, h = 0.0445f * k;
  const bool words = bare::on();
  if (!words)
  {
    rect(r.x, top, w, r.h - kTitleH * k, 0x070C18FF);
    rect(r.x + w - 0.0008f, top, 0.0008f, r.h - kTitleH * k, 0xFFFFFF14);
  }
  float y = top + 0.006f * k;
  for (int i = 0; i < int(g_tabs.size()); ++i)
  {
    const bool on = i == g_tab;
    if ((on && !words) || overIt(What::Tab, i))
      rounded(r.x + 0.004f, y + 0.002f * k, w - 0.008f, h - 0.004f * k, 0.007f * k, on && !words ? 0x2D63D8FF : 0xFFFFFF12);
    if (on)
      rect(r.x, y + 0.007f * k, 0.0022f, h - 0.014f * k, words ? bare::kLight : kGold);
    const float size = 0.0182f * k;
    text(lang::tr(g_tabs[size_t(i)].name), r.x + 0.011f, y + (h - size) * 0.5f - 0.001f, size, on ? kWhite : 0xC4CEDDFF);
    const int n = g_tabs[size_t(i)].count ? g_tabs[size_t(i)].count() : 0;
    if (n > 0)
    {
      const std::string c = std::to_string(n);
      const float cs = 0.0135f * k, cw = std::max(0.022f * k / windowAspect(), measure(c, cs) + 0.008f), ch = 0.021f * k;
      if (words)
        text(c, r.x + w - 0.012f, y + (h - size) * 0.5f - 0.001f, size, 0xFFC04DFF, 2);
      else
      {
        rounded(r.x + w - 0.010f - cw, y + (h - ch) * 0.5f, cw, ch, ch * 0.5f, 0xFFB020FF);
        text(c, r.x + w - 0.010f - cw * 0.5f, y + (h - cs) * 0.5f - 0.001f, cs, 0x08101FFF, 1);
      }
    }
    hit(r.x, y, w, h, What::Tab, i);
    y += h;
  }
}

// The page's name after the ones it was opened from.
void trail(const Rect& r, const ui::View& v, float x, float w, float y)
{
  const float k = g_k, h = kTrailH * k, size = 0.0180f * k, ty = y + (h - size) * 0.5f - 0.001f;
  const bool words = bare::on();
  if (!words)
    rect(x, y, w, h, 0x0B1530FF);
  float at = x + 0.010f;
  if (v.path.size() > 1)
  {
    const float bw = 0.034f * k / windowAspect() * 1.2f;
    if (!words || overIt(What::Back, 0))
      rounded(x + 0.005f, y + 0.0045f * k, bw, h - 0.009f * k, 0.006f * k, overIt(What::Back, 0) ? 0x2D63D8FF : 0xFFFFFF14);
    const float cx = x + 0.005f + bw * 0.46f, cy = y + h * 0.5f, d = 0.0055f * k, dx = d / windowAspect();
    line(cx + dx * 0.6f, cy - d, cx - dx * 0.6f, cy, 0.0024f * k, kWhite);
    line(cx - dx * 0.6f, cy, cx + dx * 0.6f, cy + d, 0.0024f * k, kWhite);
    hit(x, y, bw + 0.010f, h, What::Back);
    at = x + bw + 0.013f;
  }
  const std::string title = fit(v.path.empty() ? std::string() : lang::tr(v.path.back()), size, x + w - 0.010f - at);
  std::string before;
  for (size_t i = 0; i + 1 < v.path.size(); ++i)
    before += lang::tr(v.path[i]) + "  \xE2\x80\xBA  ";
  if (!before.empty() && measure(before, size) + measure(title, size) <= x + w - 0.010f - at)
  {
    text(before, at, ty, size, kDim);
    at += measure(before, size);
  }
  text(title, at, ty, size, kWhite);
}

void rows(const ui::View& v, float x, float w, float top, float room, double now)
{
  const ui::Items& items = *v.items;
  const int n = int(items.size());
  const float k = g_k, rowH = kRowH * k, lineH = kLineH * k, size = kText * k;
  const bool words = bare::on();
  struct Shown
  {
    std::string value;
    bool toggle = false, link = false, both = false; // both: ‹ value ›
    const menurows::Row* row = nullptr;
    const std::vector<std::string>* under = nullptr;
    float art = 0.f; // its picture's room
  };
  std::vector<Shown> shown(items.size());
  std::vector<float> heights(items.size(), rowH);
  std::vector<bool> headings(items.size(), false);
  float all = 0.f;
  for (int i = 0; i < n; ++i)
  {
    const ui::Item& it = items[size_t(i)];
    Shown& s = shown[size_t(i)];
    headings[size_t(i)] = it.header;
    if (it.text)
      heights[size_t(i)] = rowH * 1.35f;
    else if (!it.header)
    {
      s.value = it.value ? it.value() : std::string();
      s.toggle = s.value == "ON" || s.value == "OFF";
      s.link = s.value == ">";
      if (s.value.size() > 4 && s.value.front() == '<' && s.value.back() == '>')
        s.value = s.value.substr(2, s.value.size() - 4), s.both = true;
      if (!s.toggle && !s.link)
        s.value = lang::tr(s.value);
      std::string label = lang::tr(it.label);
      for (const char* dots : {"...", "\xE2\x80\xA6"}) // ("…": a translation's)
        while (it.select && label.size() > 3 && label.compare(label.size() - 3, 3, dots) == 0)
          label.resize(label.size() - 3);
      s.art = words ? 0.f : rowart::before(it.icon, 1.f / windowAspect(), k);
      s.row = &rowOf(label, s.toggle || s.link ? std::string() : s.value, s.toggle ? 0.040f : s.link ? 0.012f : 0.f,
                     w - 0.030f - (s.both ? 0.024f : 0.f) - s.art - rowart::after(it.meter) - (it.opens && !s.link ? 0.012f : 0.f), size);
      heights[size_t(i)] = rowH + lineH * float(s.row->lines - 1);
      if (!it.under.empty())
      {
        s.under = &wrapped(lang::tr(it.under), kUnder * k, w - 0.030f - s.art - (s.link || it.opens ? 0.012f : 0.f));
        heights[size_t(i)] += kUnderH * k * float(s.under->size()) + 0.002f * k;
      }
      heights[size_t(i)] = std::min(room, heights[size_t(i)]);
    }
    all += heights[size_t(i)];
  }
  const int count = menurows::window(heights, headings, v.sel, room, v.scroll);
  float y = top;
  for (int i = *v.scroll; i < *v.scroll + count; ++i)
  {
    const ui::Item& it = items[size_t(i)];
    const Shown& s = shown[size_t(i)];
    const float h = heights[size_t(i)], ty = y + (rowH - size) * 0.5f - 0.001f;
    const bool sel = i == v.sel;
    if (it.header && words)
    {
      const float hs = 0.0160f * k;
      text(lang::tr(it.label), x + 0.010f, y + rowH - hs * 1.45f, hs, 0x8FB4FFFF);
      y += h;
      continue;
    }
    if (it.header)
    {
      const std::string caps = lang::upper(lang::tr(it.label));
      const float hs = 0.0138f * k;
      text(caps, x + 0.010f, y + rowH - hs * 1.55f, hs, kBlueText);
      const float from = x + 0.010f + (caps.empty() ? 0.f : measure(caps, hs) + 0.006f);
      rect(from, y + rowH - hs * 0.85f, x + w - 0.010f - from, 0.0010f, 0x6F9CFF30);
      y += h;
      continue;
    }
    if (it.text)
    {
      // A box to type in: its name, what's in it, and a blinking line.
      const std::string name = lang::tr(it.label);
      const float lw = measure(name, size) + 0.010f, bx = x + 0.010f + lw, bw = w - 0.020f - lw, bh = h - 0.008f * k;
      text(name, x + 0.010f, y + (h - size) * 0.5f - 0.001f, size, sel ? kWhite : 0xD6DEEAFF);
      rounded(bx, y + 0.004f * k, bw, bh, 0.006f * k, sel ? 0x3D7BFFFF : 0xFFFFFF30);
      rounded(bx + 0.0010f, y + 0.0058f * k, bw - 0.0020f, bh - 0.0036f * k, 0.005f * k, 0x050A16FF);
      const float ts = size * 1.08f, by = y + (h - ts) * 0.5f - 0.001f;
      if (it.text->empty())
      {
        // How to get to typing, while you aren't.
        const bool pad = input::device() == input::Device::Pad;
        const std::string how = sel ? (pad && !g_board ? "Press " + input::promptOk() + " to type" : it.hint)
                                    : pad ? "Go up here to search" : "Go up here, or click, to type";
        text(fit(lang::tr(how), ts * 0.92f, bw - 0.016f), bx + 0.010f, by, ts * 0.92f, 0x66748CFF);
      }
      else
        text(*it.text, bx + 0.007f, by, ts, kWhite);
      if (sel && std::fmod(now, 1.0) < 0.55)
        rect(bx + 0.007f + (it.text->empty() ? 0.f : measure(*it.text, ts) + 0.0012f), y + h * 0.24f, 0.0011f, h * 0.52f, 0x9CC0FFFF);
      hit(x, y, w, h, What::Row, i);
      y += h;
      continue;
    }
    if (sel && words)
      rect(x, y, w - 0.008f, h, bare::kBlue);
    else if (sel)
      rounded(x + 0.004f, y + 0.0018f * k, w - 0.008f - 0.004f, h - 0.0036f * k, 0.007f * k, 0x2D63D8F4);
    else if (it.color && !words)
      rect(x + 0.004f, y + 0.006f * k, 0.0018f, h - 0.012f * k, it.color);
    const uint32_t ink = sel ? kWhite : it.color ? it.color : 0xD6DEEAFF;
    for (size_t l = 0; l < s.row->label.size(); ++l)
      text(s.row->label[l], x + 0.010f + s.art, ty + lineH * float(l), size, ink);
    for (size_t l = 0; s.under && l < s.under->size(); ++l)
      text((*s.under)[l], x + 0.010f + s.art, y + rowH - 0.0052f * k + lineH * float(s.row->lines - 1) + kUnderH * k * float(l), kUnder * k,
           sel ? 0xDCE6F7FF : 0x8C9AB0FF);
    if (s.art > 0.f)
      rowart::icon(pen(), it.icon, x + 0.010f, y + (rowH - rowart::kIconH * k) * 0.5f, rowart::kIconH * k, 1.f / windowAspect(),
                   sel ? kWhite : 0x8FB0E8FF, sel ? 0x2D63D8FF : 0x0B1730FF);
    float right = x + w - 0.014f;
    if (s.link || (it.opens && !s.toggle)) // a page of its own
    {
      const float cx = right - 0.002f, cy = y + h * 0.5f, d = 0.0055f * k, dx = d / windowAspect();
      line(cx - dx, cy - d, cx, cy, 0.0022f * k, sel ? kWhite : kDim);
      line(cx, cy, cx - dx, cy + d, 0.0022f * k, sel ? kWhite : kDim);
      right -= 0.012f;
    }
    if (it.meter >= 0)
    {
      const float mh = (words ? 0.0045f : rowart::kMeterH) * k;
      rowart::meter(pen(), right - rowart::kMeterW, y + (rowH - mh) * 0.5f, rowart::kMeterW, mh, evidencewords::filled(it.meter),
                    evidencewords::color(it.meter), sel ? 0xFFFFFF48 : 0xFFFFFF22);
      right -= rowart::after(it.meter);
    }
    hit(x, y, w, h, What::Row, i);
    if (s.toggle && words)
      text(lang::tr(s.value == "ON" ? "On" : "Off"), right, ty, size, sel ? kWhite : s.value == "ON" ? 0x7FE3AAFF : 0x9FB0C8FF, 2);
    else if (s.toggle)
    {
      const bool on = s.value == "ON";
      const float pw = 0.034f, ph = 0.020f * k, py = y + (h - ph) * 0.5f, ps = 0.0125f * k;
      rounded(right - pw, py, pw, ph, ph * 0.5f, on ? 0x2FBF71FF : 0x3A4456FF);
      text(lang::tr(s.value), right - pw * 0.5f, py + (ph - ps) * 0.5f - 0.0005f, ps, on ? 0x06140CFF : 0xB8C4D6FF, 1);
    }
    else if (!s.link)
    {
      float vw = 0.f;
      for (const std::string& l : s.row->value)
        vw = std::max(vw, measure(l, size));
      if (s.both)
      {
        // Arrows either side, to click.
        const float cy = y + h * 0.5f, d = 0.0055f * k, dx = d / windowAspect(), aw = 0.012f;
        const float lx = right - vw - aw * 1.6f, rx = right - 0.002f;
        line(lx + dx, cy - d, lx, cy, 0.0022f * k, sel ? kWhite : kDim);
        line(lx, cy, lx + dx, cy + d, 0.0022f * k, sel ? kWhite : kDim);
        line(rx - dx, cy - d, rx, cy, 0.0022f * k, sel ? kWhite : kDim);
        line(rx, cy, rx - dx, cy + d, 0.0022f * k, sel ? kWhite : kDim);
        hit(lx - 0.004f, y, aw, h, What::Less, i);
        hit(rx - aw + 0.004f, y, aw, h, What::More, i);
        right -= aw * 0.8f;
      }
      for (size_t l = 0; l < s.row->value.size(); ++l)
        text(s.row->value[l], right, ty + lineH * float(s.row->valueFrom + int(l)), size,
             sel ? 0xE6ECF5FF : it.meter >= 0 ? evidencewords::color(it.meter) : 0x9FB0C8FF, 2);
    }
    if (!words && !sel && i + 1 != v.sel && i + 1 < *v.scroll + count && !items[size_t(i + 1)].header)
      rect(x + 0.010f, y + h, w - 0.024f, 0.0008f, 0xFFFFFF0E);
    y += h;
  }
  if (count < n)
  {
    float above = 0.f, seen = 0.f;
    for (int i = 0; i < *v.scroll; ++i)
      above += heights[size_t(i)];
    for (int i = *v.scroll; i < *v.scroll + count; ++i)
      seen += heights[size_t(i)];
    const float th = std::max(0.02f, room * seen / all);
    rect(x + w - 0.0045f, top, 0.0022f, room, 0xFFFFFF14);
    rounded(x + w - 0.0050f, top + (room - th) * above / std::max(0.001f, all - seen), 0.0032f, th, 0.002f, 0x6F9CFFC0);
  }
  if (n == 0)
    text(lang::tr("Nothing here"), x + 0.010f, top + 0.010f * k, size, kDim);
}

// The highlighted row in full.
void detail(const ui::View& v, float x, float w, float top, float room)
{
  const float k = g_k;
  const bool words = bare::on();
  if (!words)
  {
    rect(x, top, w, room, 0x0A1328FF);
    rect(x, top, 0.0008f, room, 0xFFFFFF14);
  }
  if (v.sel < 0 || v.sel >= int(v.items->size()))
    return;
  const ui::Item& it = (*v.items)[size_t(v.sel)];
  if (it.header)
    return;
  const float in = 0.010f, ts = 0.0205f * k, ds = 0.0168f * k;
  float y = top + 0.012f * k;
  const float end = top + room - 0.006f * k;
  for (const ui::Item& other : *v.items) // (all of the page's, before you get to them)
    if (!other.picture.empty())
      picture(other.picture);
  if (const int at = it.picture.empty() ? -1 : picture(it.picture); at >= 0 && g_shots[size_t(at)].texture >= 0)
  {
    const float pw = w - in * 2.f, ph = pw * windowAspect() * 9.f / 16.f;
    Cmd c{Cmd::kImage};
    c.a = x + in, c.b = y, c.c = pw, c.d = ph, c.align = at, c.color = 0xFFFFFFFF;
    rect(x + in, y, pw, ph, 0x000000FF);
    put(std::move(c));
    y += ph + 0.010f * k;
  }
  for (const std::string& l : wrapped(lang::tr(it.label), ts, w - in * 2.f))
  {
    if (y + ts > end)
      return;
    text(l, x + in, y, ts, it.color ? it.color : kWhite);
    y += ts * 1.25f;
  }
  const std::string value = it.value ? it.value() : std::string();
  if (it.meter >= 0)
  {
    const float mw = w - in * 2.f, mh = (words ? 0.0060f : 0.0110f) * k;
    if (y + mh > end)
      return;
    rowart::meter(pen(), x + in, y + 0.004f * k, mw, mh, evidencewords::filled(it.meter), evidencewords::color(it.meter), 0xFFFFFF22);
    y += mh + 0.012f * k;
  }
  if (value.size() > 1 && value != "ON" && value != "OFF" && value.front() != '<')
    for (const std::string& l : wrapped(lang::tr(value), ds, w - in * 2.f))
    {
      if (y + ds > end)
        return;
      text(l, x + in, y, ds, it.meter >= 0 ? evidencewords::color(it.meter) : kSoft);
      y += ds * 1.25f;
    }
  if (!it.under.empty())
    for (const std::string& l : wrapped(lang::tr(it.under), ds, w - in * 2.f))
    {
      if (y + ds > end)
        return;
      text(l, x + in, y, ds, kSoft);
      y += ds * 1.25f;
    }
  y += 0.005f * k;
  if (!words)
    rect(x + in, y, w - in * 2.f, 0.0010f, 0xE8C25A60);
  y += 0.009f * k;
  // A sentence to a line: records read as a list that way.
  std::string part;
  const std::string d = lang::tr(it.desc);
  for (size_t i = 0; i <= d.size(); ++i)
  {
    const bool stop = i == d.size() || (d[i] == ' ' && i > 0 && d[i - 1] == '.' && part.size() > 12);
    // (Chinese has no space after its full stop.)
    const bool full = !stop && part.size() > 12 && part.compare(part.size() - 3, 3, "\xE3\x80\x82") == 0;
    if (full)
      --i; // this character starts the next one
    if (!stop && !full)
    {
      part += d[i];
      continue;
    }
    for (const std::string& l : wrapped(part, ds, w - in * 2.f))
    {
      if (y + ds > end)
        return;
      if (!l.empty())
        text(l, x + in, y, ds, 0xD6DEEAFF);
      y += ds * 1.28f;
    }
    y += ds * 0.35f;
    part.clear();
  }
}

// The letters, under the rows.
constexpr float kBoardH = 0.216f, kKeyH = 0.041f;
void board(float x, float w, float y)
{
  const float k = g_k, left = x + 0.010f, keyW = (w - 0.024f) / 10.f, h = kKeyH * k;
  rect(x, y, w, kBoardH * k, 0x070C18FF);
  rect(x, y, w, 0.0008f, 0xFFFFFF14);
  auto key = [&](int row, int from, int to, const std::string& label, float size) {
    const bool on = g_ky == row && g_kx >= from && g_kx < to;
    const float kx = left + keyW * float(from), kw = keyW * float(to - from), ky = y + 0.006f * k + h * float(row);
    rounded(kx + 0.0012f, ky + 0.002f * k, kw - 0.0024f, h - 0.004f * k, 0.006f * k, on ? 0x2D63D8FF : 0xFFFFFF16);
    text(label, kx + kw * 0.5f, ky + (h - size) * 0.5f - 0.001f, size, on ? kWhite : 0xD6DEEAFF, 1);
    hit(kx, ky, kw, h, What::Key, row * 10 + from);
  };
  for (int row = 0; row < 4; ++row)
    for (int i = 0; i < 10; ++i)
      if (kBoard[row][i] == '\b')
        key(row, i, i + 1, lang::tr("DEL"), 0.0140f * k);
      else
        key(row, i, i + 1, std::string(1, kBoard[row][i]), 0.0195f * k);
  key(4, 0, kDoneFrom, lang::tr("SPACE"), 0.0150f * k);
  key(4, kDoneFrom, 10, lang::tr("DONE"), 0.0150f * k);
}

void foot(const Rect& r, const ui::View& v, float x, float w)
{
  const float k = g_k, h = kFootH * k, y = r.y + r.h - h, size = 0.0142f * k;
  if (!bare::on())
  {
    rect(x, y, w, h, 0x070C18FF);
    rect(x, y, w, 0.0008f, 0xFFFFFF14);
  }
  const bool pad = input::device() == input::Device::Pad;
  bool box = false; // there's one to type in
  for (const ui::Item& it : *v.items)
    box = box || it.text;
  const bool in = v.sel >= 0 && v.sel < int(v.items->size()) && (*v.items)[size_t(v.sel)].text;
  const char* const out = v.path.size() > 1 ? "back" : "close";
  std::vector<std::pair<std::string, std::string>> help;
  if (g_board)
    help = {{pad ? input::promptOk() : "Enter", "type"}, {pad ? input::promptBack() : "Esc", "done"}, {"Right stick", "pointer"}};
  else if (pad)
    help = {{input::promptOk(), in ? "type" : "select"}, {input::promptBack(), out},
            {"D-pad \xE2\x80\xB9 \xE2\x80\xBA", v.path.size() > 1 ? "back" : "tabs"}, {"Right stick", "pointer"}};
  else if (in)
    help = {{"A-Z", "type"}, {"Enter", "to the list"}, {"Esc", out}, {"Tab", "next tab"}};
  else
  {
    help = {{"Enter", "select"}, {"Esc", out}, {"Tab", "next tab"}};
    if (g_key)
      help.push_back({input::keyName(g_key), "close"});
    if (box)
      help.push_back({"Up", "search"});
  }
  float at = x + 0.010f;
  for (auto& e : help)
  {
    e.first = lang::tr(e.first), e.second = lang::tr(e.second);
    const float kw = measure(e.first, size) + 0.009f, ew = measure(e.second, size);
    if (at + kw + 0.004f + ew > x + w - 0.006f)
      break;
    rounded(at, y + 0.005f * k, kw, h - 0.010f * k, 0.004f * k, 0xE9EEF5FF);
    text(e.first, at + kw * 0.5f, y + (h - size) * 0.5f - 0.001f, size, 0x0E1626FF, 1);
    text(e.second, at + kw + 0.004f, y + (h - size) * 0.5f - 0.001f, size, 0x9FB0C8FF);
    at += kw + 0.004f + ew + 0.014f;
  }
}

void arrow()
{
  if (!g_showPointer)
    return;
  const float h = 0.030f, w = h / windowAspect(), x = g_px, y = g_py;
  const std::vector<float> body = {x, y, x + w * 0.70f, y + h * 0.66f, x + w * 0.32f, y + h * 0.70f, x, y + h * 0.95f};
  std::vector<float> edge = {x - w * 0.07f, y - h * 0.10f, x + w * 0.88f, y + h * 0.74f, x + w * 0.36f, y + h * 0.80f, x - w * 0.07f, y + h * 1.12f};
  poly(edge, 0x000000D0);
  poly(body, kWhite);
}

void onDraw(const ui::View& v)
{
  const double now = core::now();
  g_drew = true;
  g_cmds.clear();
  g_nextHits.clear();
  g_depth = int(v.path.size());
  if (g_state != State::On || g_drawnFrom < 0)
    return; // the camera is on its way: the laptop's screen is dark, as the game shows it
  measuredTick();
  const Rect r = g_rect;
  g_k = r.h / 0.70f;
  g_alpha = std::max(0.f, std::min(1.f, float((now - g_drawnFrom) / kFade)));
  background(r);
  if (!ready(now))
    bootScreen(r, now);
  else
  {
    g_booted = true;
    const float side = r.w * kSide, x = r.x + side, w = r.w - side, top = r.y + (kTitleH + kTrailH) * g_k;
    const float room = r.h - (kTitleH + kTrailH + kFootH) * g_k, list = w * kList;
    titleBar(r);
    tabs(r);
    trail(r, v, x, w, r.y + kTitleH * g_k);
    const float letters = g_board ? kBoardH * g_k : 0.f;
    rows(v, x, list, top + 0.004f * g_k, room - 0.008f * g_k - letters, now);
    if (g_board)
      board(x, list, top + room - letters);
    detail(v, x + list, w - list, top, room);
    foot(r, v, x, w);
    arrow();
  }
  glass(r);
  g_alpha = 1.f;
  g_hits.swap(g_nextHits);
}

void hostOn(bool on)
{
  static const ui::Host s_host{onInput, onDraw, block};
  ui::setHost(on ? &s_host : nullptr);
  g_hosting = on;
  g_board = false;
  input::setTyping(false); // until you go to a box
  hud::underLaptop(on);
  if (!on)
  {
    g_cmds.clear();
    dropPictures();
  }
}

// The camera goes to the laptop, for the pages that are open.
void begin(double now)
{
  g_settled = 0;
  g_drawnFrom = -1;
  g_seen = g_moved = g_free = g_showPointer = false;
  g_wasDown = true; // a button that is down already isn't a click
  g_away = 0;
  g_over = -1;
  g_wantTab = kNoTab;
  g_lastInput = now;
  g_reach = Reach{};
  g_hits.clear();
  g_flat = !startCamera();
  if (g_flat || !g_measured)
    g_rect = panelRect();
  g_px = g_rect.x + g_rect.w * 0.5f, g_py = g_rect.y + g_rect.h * 0.5f;
  hostOn(true);
  g_menuOpened = ui::opened();
  for (int vk : {VK_TAB, VK_NEXT, VK_PRIOR, g_key}) // pressed before it was open
    input::keyPressed(vk);
  start(State::Opening, now);
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  const std::string key = ini.get("mdt_key", "I");
  g_key = std::max(0, input::parseKey(key));
  input::setExtraPad(ini.get("mdt_pad", "B"));
  g_useCamera = ini.geti("mdt_camera", 1) != 0;
  g_loaded = true;
}
} // namespace

void setTabs(std::vector<Tab> tabs)
{
  g_tabs = std::move(tabs);
}

void setHeader(const Header& h)
{
  g_header = h;
}

bool up()
{
  return g_state != State::Closed && g_state != State::Aside;
}

std::string padName()
{
  if (!g_loaded)
    loadSettings();
  return input::extraName();
}

int key()
{
  if (!g_loaded)
    loadSettings();
  return g_key;
}

bool usable()
{
  return !up() && blocked(false).empty();
}

std::string whyNot()
{
  return blocked(false);
}

void open()
{
  if (!g_loaded)
    loadSettings();
  if (g_state == State::Aside)
    shut("opened again", core::now());
  if (g_state != State::Closed || g_tabs.empty())
    return;
  const std::string why = blocked(false);
  if (!why.empty())
  {
    core::log("mdt: not opened: %s", why.c_str());
    return core::notify("%s", why.c_str());
  }
  const double now = core::now();
  g_car = game::vehicleOf(game::me());
  g_correct = 1.f;
  g_corrected = g_measured = false;
  begin(now);
  if (callouts::pending())
    g_tab = 0;
  else
    for (int i = 0; i < int(g_tabs.size()); ++i) // (your hearing is on)
      if (affairs::badge() && g_tabs[size_t(i)].name == "Discipline")
        g_tab = i;
  showTab(g_tab);
  radio::sfx(radio::Sfx::Open);
}

void openAt(const std::string& tab)
{
  open();
  for (int i = 0; i < int(g_tabs.size()); ++i)
    if (up() && g_tabs[size_t(i)].name == tab && g_tab != i)
      g_wantTab = i;
}

void close()
{
  shut("asked to", core::now());
}

void tick(double now)
{
  g_drew = false;
  if (!g_loaded)
    loadSettings();
  if (!duty::on())
    g_booted = false;
  if (g_state != State::Closed && input::screenTaken())
  {
    core::log("mdt: closed: a plugin has the screen");
    drop();
  }
  // Its button on a pad is only taken from the game where the MDT can be used.
  static double s_nextLook = 0;
  static bool s_usable = false;
  if (now >= s_nextLook)
    s_nextLook = now + 0.25, s_usable = usable();
  input::enableExtra(up() || s_usable);
  const bool pad = input::extraPressed();
  if (!up())
  {
    if ((input::keyPressed(g_key) || pad) && !ui::isOpen() && duty::on() && game::gameFocused())
      open();
    if (g_state == State::Closed)
      return;
  }
  if (g_state == State::Opening || g_state == State::On)
  {
    const std::string why = blocked(true);
    if (!why.empty())
    {
      const bool here = game::exists(g_car) && game::inVehicle(game::me()) && !game::dead(game::me());
      shut(why, now);
      if (!here)
        drop(); // you're out of the car (or down): straight back to your own view
    }
    else if (!ui::isOpen())
      shut("the menu closed", now);
    else if (ui::opened() != g_menuOpened)
      shut("the police menu was opened", now, true);
    else if (pad && now - g_since > 0.1)
      shut("you closed it", now);
    else if (input::pressed(input::Action::Menu))
    {
      shut("the police menu instead", now);
      ui::toggle();
    }
    else if (drivingOff())
      shut("you drive off", now);
    else if (const char* with = reaching(now))
      stepAside(with, now);
  }
  switch (g_state)
  {
  case State::Closed: break;
  case State::Opening:
    if (g_cam >= 0)
      aim(mdtcam::blend(g_from, mdtcam::facing(g_spot, g_correct), mdtcam::smooth(float((now - g_since) / kThere))));
    if (g_flat || now - g_since >= kThere)
      start(State::On, now);
    break;
  case State::On:
    if (g_cam >= 0)
      aim(mdtcam::facing(g_spot, g_correct));
    if (!g_flat && !g_measured && ++g_settled >= 5)
      g_measured = measureScreen();
    if (g_drawnFrom < 0 && (g_flat || g_measured))
    {
      g_drawnFrom = g_bootAt = now;
      g_px = g_rect.x + g_rect.w * 0.5f, g_py = g_rect.y + g_rect.h * 0.5f;
    }
    if (g_flat)
      g_rect = panelRect();
    if (g_wantTab != kNoTab)
    {
      showTab(g_wantTab);
      radio::sfx(radio::Sfx::Move);
    }
    g_wantTab = kNoTab;
    break;
  case State::Aside: aside(now); break;
  case State::Closing:
  {
    // The click or the key that closed it isn't the game's while it's still down; everything else is.
    VhMouse m{};
    m.size = sizeof(m);
    if (getMouseState(&m) && (m.buttons & 1))
      blockGameInput(VH_BLOCK_MOUSE);
    if (g_key)
      blockGameKey(g_key);
    if (g_cam < 0 || !game::exists(g_car) || now - g_since >= kBack || game::speed(g_car) > kDriving * 2.f || reaching(now))
    {
      drop();
      break;
    }
  }
    aim(mdtcam::blend(mdtcam::facing(g_spot, g_correct), g_from, mdtcam::smooth(float((now - g_since) / kBack))));
    break;
  }
}

// A page that was just opened or left draws from the next frame on: the picture stays until then.
void after()
{
  if (g_state == State::On && !g_drew)
    redraw();
}

void redraw()
{
  for (const Cmd& c : g_cmds)
    run(c);
}

void clear()
{
  drop();
  g_booted = false;
}

void reload()
{
  g_loaded = false;
}
} // namespace mdt
