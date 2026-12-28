// Antialiasing, Upscaler: the frame itself, with a detail of it enlarged, as what they change is a pixel wide. A changed
// setting changes the frame, so a new one is taken once the change has faded in.
// ScreenshotQuality: the screenshot itself in place of the scene, with a detail of it enlarged.
// A frame is read back right after it was presented (CMode::TakeScreenshot, hooked: the call where the game takes its
// own), while the picture is not on it. It goes through ijl15!ijlWrite as RendererCore's WriteJpeg sends it, so the
// plugin sees the game's call, into a file in the preview's private folder, and is decoded by the game's own reader.
// Another quality encodes the same frame again. While the user turns the view the scene shows; a new frame is taken once
// it rests.
#include "ScreenshotDemo.h"
#include "LiveInfo.h"
#include "OverlayApi.h"
#include "RoPlugin.h"

#include "Client/Mode/CGameMode.h"
#include "Client/Mode/ModeMgr.h"
#include "Contents/Actors/Pc.h"
#include "Contents/Camera/Camera.h"
#include "Contents/World/World.h"
#include "Render/Renderer.h"
#include "Resource/Bitmap/BitmapResource.h"
#include "Resource/Bitmap/IJL15Runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace preview {
namespace {
  constexpr const char* kOwner = "PreviewScene";
  constexpr const char* kScreenshot = "ScreenshotQuality";
  constexpr const char* kFrames[] = {"Antialiasing", "Upscaler"};
  constexpr int kWriteWholeImageToFile = 8;
  constexpr int kBorder = 3;  // the enlarged square's frame
  constexpr ULONGLONG kRestMs = 150;                   // the view stands still
  constexpr ULONGLONG kFadeMs = 700;                   // a changed setting has its full effect

  enum class State { Off, Waiting, Reading, Shown } state;
  bool screenshot;  // the picture is a JPEG file, not the frame as it is
  char source[32];  // the plugin it shows
  float detailSide, detailDown;
  ULONGLONG changed;  // when a setting changed the frame, 0: it did not
  std::vector<std::uint32_t> frame, picture;
  int width, height, detailX, detailY;
  char setting[96];  // the plugin's settings the picture was made with
  float view[12];
  ULONGLONG moved;
  unsigned revision;
  void (CMode::*takeScreenshot)();

  // The plugin's settings text, which holds the current values. Empty without the plugin.
  void ReadSetting(char (&out)[sizeof(setting)]) {
    using Settings = const char* (*)(bool);
    const HMODULE module = GetModuleHandleA(source);
    const auto read = module ? reinterpret_cast<Settings>(GetProcAddress(module, "GameControl_PanelSettingsV1")) : nullptr;
    std::snprintf(out, sizeof(out), "%s", read ? read(false) : "");
  }

  bool Encode(const std::string& file, int& quality) {
    using Call = int(__stdcall*)(IJL15Properties*);
    using Write = int(__stdcall*)(IJL15Properties*, int);
    const HMODULE library = GetModuleHandleA("ijl15.dll");
    const auto init = library ? reinterpret_cast<Call>(GetProcAddress(library, "ijlInit")) : nullptr;
    const auto write = library ? reinterpret_cast<Write>(GetProcAddress(library, "ijlWrite")) : nullptr;
    const auto release = library ? reinterpret_cast<Call>(GetProcAddress(library, "ijlFree")) : nullptr;
    const auto properties = std::make_unique<IJL15Properties>();
    if (!init || !write || !release || init(properties.get()) != 0) return false;
    const int row = (width * 3 + 3) & ~3;
    std::vector<unsigned char> dib(static_cast<std::size_t>(row) * height);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) std::memcpy(&dib[y * row + x * 3], &frame[y * width + x], 3);
    properties->dibBytes = dib.data();
    properties->dibWidth = properties->jpegWidth = width;
    properties->dibHeight = properties->jpegHeight = height;
    properties->dibPadding = row - width * 3;
    properties->dibChannels = 3;
    properties->dibColor = 2;
    properties->jpegFile = file.c_str();
    const bool written = write(properties.get(), kWriteWholeImageToFile) == 0;
    quality = properties->quality;  // what the plugin made of the game's own
    release(properties.get());
    return written;
  }

  void Enlarge() {
    // Game pixels of the enlarged square, and their size: larger for the smoothing, a pixel wide.
    const int kDetail = screenshot ? 64 : 40, kZoom = screenshot ? 4 : 7;
    const int size = std::min({kDetail, width / (2 * kZoom), height / (2 * kZoom)});
    const int fromX = std::clamp(detailX - size / 2, 0, width - size), fromY = std::clamp(detailY - size / 2, 0, height - size);
    const int box = size * kZoom + 2 * kBorder, toY = height - box;
    std::vector<std::uint32_t> detail(static_cast<std::size_t>(size) * size);
    for (int y = 0; y < size; ++y) std::copy_n(&picture[(fromY + y) * width + fromX], size, &detail[y * size]);
    const auto at = [](int x, int y) -> std::uint32_t& { return picture[y * width + x]; };
    // Where it comes from, then the enlarged copy in both lower corners: the manager shows one half of each client.
    for (int i = 0; i < size; ++i) at(fromX + i, fromY) = at(fromX + i, fromY + size - 1) = at(fromX, fromY + i) = at(fromX + size - 1, fromY + i) = 0xFFFFFFFF;
    for (const int toX : {0, width - box}) {
      for (int y = toY; y < height; ++y) std::fill_n(&at(toX, y), box, 0xFFFFFFFF);
      for (int y = 0; y < size * kZoom; ++y)
        for (int x = 0; x < size * kZoom; ++x) at(toX + kBorder + x, toY + kBorder + y) = detail[y / kZoom * size + x / kZoom];
    }
  }

  bool Develop() {
    if (!screenshot) {
      ReadSetting(setting);
      picture = frame;
      for (auto& pixel : picture) pixel |= 0xFF000000u;
      Enlarge();
      ++revision;
      return true;
    }
    char folder[MAX_PATH];
    const DWORD length = GetEnvironmentVariableA("RO_PREVIEW_STATE", folder, sizeof(folder));
    if (!length || length >= sizeof(folder)) return false;
    const std::string file = std::string(folder) + "\\screenshot.jpg";
    int quality = 0;
    ReadSetting(setting);
    std::vector<char> bytes;
    if (Encode(file, quality)) {
      if (std::FILE* in = std::fopen(file.c_str(), "rb")) {
        std::fseek(in, 0, SEEK_END);
        bytes.resize(std::max(0L, std::ftell(in)));
        std::rewind(in);
        if (std::fread(bytes.data(), 1, bytes.size(), in) != bytes.size()) bytes.clear();
        std::fclose(in);
      }
    }
    DeleteFileA(file.c_str());
    CBitmapRes decoded;
    if (bytes.empty() || !decoded.DecodeJpeg(bytes.data(), static_cast<int>(bytes.size())) || decoded.image.width != width ||
        decoded.image.height != height) return false;
    picture.assign(decoded.image.pixels, decoded.image.pixels + static_cast<std::size_t>(width) * height);
    for (auto& pixel : picture) pixel |= 0xFF000000u;
    Enlarge();
    ++revision;
    char size[24];
    std::snprintf(size, sizeof(size), "%u KB", static_cast<unsigned>((bytes.size() + 1023) / 1024));
    LiveInfo("screenshot.quality", quality);
    LiveInfo("screenshot.size", size);
    return true;
  }

  struct Mode : CMode {
    void TakeScreenshotDetour() {
      (this->*takeScreenshot)();
      if (state != State::Reading) return;
      state = State::Waiting;
      moved = GetTickCount64();
      if (!g_renderer->LockBackBuffer()) return;
      const auto& buffer = g_renderer->backBuffer;
      const bool usable = buffer.bitsPerPixel == 32;
      if (usable) {
        width = g_renderer->viewport.width;
        height = g_renderer->viewport.height;
        frame.resize(static_cast<std::size_t>(width) * height);
        for (int y = 0; y < height; ++y)
          std::memcpy(&frame[y * width], static_cast<const char*>(static_cast<const void*>(buffer.pixels)) + y * buffer.pitch, width * 4);
      }
      g_renderer->UnlockBackBuffer();
      if (usable && Develop()) state = State::Shown;
    }
  };
}

bool ShowsPicture(const char* plugin) {
  screenshot = std::strcmp(plugin, kScreenshot) == 0;
  std::snprintf(source, sizeof(source), "%s", plugin);
  return screenshot || std::any_of(std::begin(kFrames), std::end(kFrames), [plugin](const char* name) { return !std::strcmp(plugin, name); });
}

void StartScreenshotDemo() { state = State::Off; }

void TakePicture(float side, float down) {
  detailSide = side;
  detailDown = down;
  changed = 0;
  // On the next frame, also when the scene starts over: both clients of a comparison photograph the same moment.
  state = State::Waiting;
  moved = 0;
}

bool PictureOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out) {
  auto* game = g_modeMgr.GetGameMode();
  if (index || state == State::Off || state == State::Reading || !game || !game->camera || !game->scene || !game->scene->player) return false;
  const float* now = game->camera->frame.view.values;
  static_assert(sizeof(view) <= sizeof(game->camera->frame.view.values));
  // The camera eases into its place for seconds by amounts nobody sees.
  const bool still = std::equal(std::begin(view), std::end(view), now, [](float a, float b) { return std::fabs(a - b) < 0.02f; });
  if (!still || width != viewportWidth || height != viewportHeight) {
    std::memcpy(view, now, sizeof(view));
    width = viewportWidth;
    height = viewportHeight;
    moved = GetTickCount64();
    state = State::Waiting;
  }
  if (state == State::Waiting) {
    if (GetTickCount64() - moved < kRestMs) return false;
    if (detailSide == 0.0f && detailDown == 0.0f) {
      const auto& body = game->scene->player->render;
      detailX = body.screenX;
      detailY = body.screenY - static_cast<int>(g_renderer->viewport.uiScaleY * 50);
    } else {
      detailX = width / 2 + static_cast<int>(height * detailSide);
      detailY = static_cast<int>(height * detailDown);
    }
    // The renderer keeps a copy of a frame only when asked before it is presented.
    using Request = bool (*)();
    const HMODULE core = GetModuleHandleA("RendererCore.dll");
    if (const auto request = core ? reinterpret_cast<Request>(GetProcAddress(core, "RendererCore_RequestReadback")) : nullptr) request();
    state = State::Reading;
    return false;
  }
  char current[sizeof(setting)];
  ReadSetting(current);
  if (std::strcmp(current, setting)) {
    if (!screenshot) {
      std::memcpy(setting, current, sizeof(setting));
      changed = GetTickCount64();
    } else if (!Develop()) {
      return false;
    }
  }
  if (changed && GetTickCount64() - changed >= kFadeMs) {
    TakePicture(detailSide, detailDown);
    return false;
  }
  *out = {0, 0, width, height, picture.data(), width, revision};
  return true;
}

bool InstallScreenshotDemo(const RoHostApi* host) {
  return ro::Hook(host, &CMode::TakeScreenshot, &Mode::TakeScreenshotDetour, takeScreenshot, kOwner);
}
}
