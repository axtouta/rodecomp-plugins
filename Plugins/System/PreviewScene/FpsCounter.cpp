// Frames per second in an upper corner of the renderer and performance previews. It is drawn here, not in a renderer,
// because this is the one plugin loaded with every backend (DirectX 9 included), so the number and its look are the same
// for all of them: the game's text into a game bitmap, submitted with the interface after CGameMode::DrawAimedSkillLevel,
// which runs on every drawn frame whether the HUD is hidden or not. Frames are counted here too: CRendererDX7 never
// updates its rate.
#include "FpsCounter.h"
#include "RoPlugin.h"

#include "Client/Mode/CGameMode.h"
#include "Render/DeviceContext/DCBitmap.h"
#include "Render/Renderer.h"
#include "Render/Text/TextContext.h"
#include "Render/Textures/TextureCache.h"

#include <cstdio>
#include <cstring>

namespace preview {
  namespace {
    constexpr const char* kName = "PreviewScene";
    constexpr int kWidth = 148, kHeight = 40, kMargin = 10;
      constexpr int kFont = 1;  // fixed: family 0 changes with the client's language
    constexpr ULONGLONG kWindowMs = 500;

    const char* g_provider;
    const char* g_category;
    bool g_left;
    void (CGameMode::*g_drawMiniMapNumber)();
    decltype(&TextureCache::Clear) g_clear;
    CDCBitmap* g_box;
    ULONGLONG g_windowStart, g_lastFrame;
    unsigned g_frames;

    void Paint(const char* text) {
      if (!g_box) g_box = CreateBitmapDC(kWidth, kHeight, false);
      g_box->Fill(nullptr, 0xFF202020);
      TextContext context(*g_box);
      context.SetFont(kFont, 28, 1, 0);
      context.SetColor(RGB(255, 255, 255));
      const int length = static_cast<int>(std::strlen(text));
      SIZE size{};
      context.Measure(text, length, &size);
      context.Draw((kWidth - size.cx) / 2, (kHeight - size.cy) / 2, text, length);
    }

    void CountFrame() {
      const ULONGLONG now = GetTickCount64();
      // The first frame, or the first after a scene change or a hidden preview: that pause is not a frame time.
      if (!g_box || now - g_lastFrame > 2 * kWindowMs) {
        Paint("- FPS");
        g_windowStart = now;
        g_frames = 0;
      } else {
        ++g_frames;
        if (const ULONGLONG elapsed = now - g_windowStart; elapsed >= kWindowMs) {
          char text[16];
          std::snprintf(text, sizeof(text), "%.0f FPS", g_frames * 1000.0 / static_cast<double>(elapsed));
          Paint(text);
          g_windowStart = now;
          g_frames = 0;
        }
      }
      g_lastFrame = now;
    }

    struct ModeHook : CGameMode {
      void DrawMiniMapNumberDetour() {
        (this->*g_drawMiniMapNumber)();
        if (!FpsCounterShown()) return;
        CountFrame();
        g_box->Draw(g_left ? kMargin : g_renderer->viewport.width - kWidth - kMargin, kMargin, kWidth, kHeight, 0xFFFFFFFF);
      }
    };

    // The game clears its textures before it destroys the renderer: the box's texture goes with them.
    struct CacheHook : TextureCache {
      void ClearDetour() {
        delete g_box;
        g_box = nullptr;
        (this->*g_clear)();
      }
    };
  }

  bool FpsCounterShown() {
    if (std::strncmp(g_provider, "Renderer", 8) == 0) return true;
    // These two change no frame rate: one keeps the shake's rhythm, the other holds automated scenes still.
    return std::strcmp(g_category, "Performance") == 0 && std::strcmp(g_provider, "FixCameraShakeFps") != 0 &&
           std::strcmp(g_provider, "BenchmarkScene") != 0;
  }

  // The manager shows the client without the plugin left of a divider and the one with it on the right.
  void StartFpsCounter() { g_left = GetEnvironmentVariableA("RO_PREVIEW_WITHOUT", nullptr, 0) != 0; }

  bool InstallFpsCounter(const RoHostApi* host, const char* provider, const char* category) {
    g_provider = provider;
    g_category = category;
    return ro::Hook(host, &CGameMode::DrawAimedSkillLevel, &ModeHook::DrawMiniMapNumberDetour, g_drawMiniMapNumber, kName) &&
           ro::Hook(host, &TextureCache::Clear, &CacheHook::ClearDetour, g_clear, kName);
  }
}
