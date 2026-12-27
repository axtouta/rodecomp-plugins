#include "CameraDemo.h"
#include "Combat.h"
#include "LiveInfo.h"

#include "Client/Input/Mouse.h"
#include "Client/Mode/CGameMode.h"
#include "Contents/Actors/ActorPickNode.h"
#include "Contents/Actors/Pc.h"
#include "Contents/Camera/Camera.h"
#include "Contents/Configuration/ServiceOptions.h"
#include "Contents/Effects/Particles/Particle.h"
#include "Contents/World/World.h"
#include "UI/GameSettings/TalkType.h"
#include "UI/Window/UIWindowMgr.h"
#include "UI/Window/WindowId.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <windows.h>

// The user moves the camera; the scenes only choose where it starts and report what the game made of his input.
namespace preview {
namespace {
  bool Is(const char* plugin, const char* name) { return std::strcmp(plugin, name) == 0; }

  char setting[40];
  bool Edited(const char* key) { return std::strcmp(setting, key) == 0; }

  constexpr float kNotch = 24.3f;          // CGameMode::ProcessMouseWheel's step
  constexpr float kLongestZoom = 480.0f;   // the game's zoom-out limit with /zoom on, 400 with it off
  constexpr unsigned kSpinPause = 600;     // ms without a notch that end a spin
  constexpr unsigned kMonster = 0x7f000001;  // preview::Spawn's

  bool userControl;
  bool userView;  // kept over a reload of the same scene
  unsigned lastElapsed = ~0u;

  // The wheel, as its messages arrive: the game may drop some of them.
  int turned;         // in the last spin, 120 to a notch
  int direction;      // of the notches since the last frame; 0: none
  ULONGLONG turnedAt;
  bool spinStarts;
  float spinFrom;     // the camera's distance when the spin began
  float lastDistance;

  float lastYaw, lastStep, turn, change;

  void WheelRows(const CameraState& camera) {
    if (std::exchange(spinStarts, false)) spinFrom = camera.desiredDistance;
    if (!turned) return;
    LiveInfo("wheel.turned", static_cast<int>(std::lround(std::abs(turned) / static_cast<float>(WHEEL_DELTA))));
    const int followed = static_cast<int>(std::lround(std::fabs(camera.desiredDistance - spinFrom) / kNotch));
    const bool end = camera.desiredDistance <= g_cameraMinDistance || camera.desiredDistance >= g_serviceOptionJitterScale;
    char text[24];
    std::snprintf(text, sizeof(text), end ? "@wheel.end:%d" : "%d", followed);
    LiveInfo("wheel.followed", text);
  }

  // The limit is what the camera shows, not a number read from the plugin: a notch that moved it less than a step.
  void ZoomRows(const CameraState& camera) {
    static int asked;  // the direction of the notches the game handled since the last call
    const float moved = std::fabs(camera.desiredDistance - lastDistance);
    LiveInfo("zoom.distance", static_cast<int>(std::lround(camera.desiredDistance)));
    if (asked && moved < kNotch - 0.1f) LiveInfo("zoom.limit", asked > 0 ? "@zoom.farthest" : "@zoom.nearest");
    else if (moved > 0.0f) LiveInfo("zoom.limit", nullptr);
    lastDistance = camera.desiredDistance;
    asked = std::exchange(direction, 0);
  }

  // How much the turn changes from one frame to the next, against how far it turned: 0 for an even turn, 100 when
  // every other frame stands still.
  void SmoothRow(const CameraState& camera) {
    const float step = std::remainder(camera.yaw - lastYaw, 360.0f);
    lastYaw = camera.yaw;
    turn += std::fabs(step);
    change += std::fabs(step - lastStep);
    lastStep = step;
    if (turn < 30.0f) return;
    char text[16];
    std::snprintf(text, sizeof(text), "%d %%", static_cast<int>(std::lround(50.0f * change / turn)));
    LiveInfo("look.uneven", text);
    turn = change = 0.0f;
  }

  // What a click would do now: the plugin holds the game's cursor at the point it aims at.
  void AimRow() {
    const ActorPickInfo* hit = g_actorPickNode.Pick(vector2d(static_cast<float>(g_mouse.x), static_cast<float>(g_mouse.y)));
    LiveInfo("aim.click", hit && hit->accountId == kMonster ? "@aim.hit" : "@aim.miss");
  }

  void Start(CGameMode& mode, const char* plugin) {
    CameraState& camera = mode.camera->camera;
    if (GetEnvironmentVariableA("RO_PREVIEW_SETTING", setting, sizeof(setting)) >= sizeof(setting)) setting[0] = 0;
    g_windowMgr.CloseWindow(WID_MINIMAPZOOMWND);
    // Right-click and wheel would otherwise cast the shortcut bar's automatic skills. Not saved: the preview
    // suppresses SaveOptionInfo.
    ServiceOptions::Set(TT_QUICKSPELL_ON_OFF, false);
    ServiceOptions::Set(TT_QUICKSPELL2_ON_OFF, false);
    turned = direction = 0;
    spinStarts = false;
    lastDistance = camera.desiredDistance;
    lastYaw = camera.yaw;
    lastStep = turn = change = 0.0f;

    static const float playersLimit = g_serviceOptionJitterScale;
    g_serviceOptionJitterScale = playersLimit;
    if (Is(plugin, "FixWheelZoom")) {
      // Room for a fast spin both ways. Saved as the outdoor distance too, which Reset view starts from.
      g_serviceOptionJitterScale = kLongestZoom;
      camera.distance = camera.desiredDistance = g_cameraDistance = g_outdoorCameraDistance = (g_cameraMinDistance + kLongestZoom) / 2;
      LiveInfo("hint.wheel.spin", "");
    } else if (Is(plugin, "Zoom")) {
      LiveInfo("hint.wheel.zoom", "");
    } else if (Is(plugin, "CamAngle")) {
      LiveInfo("hint.mouse.tilt", "");
    } else if (Is(plugin, "ThirdPerson")) {
      if (GetModuleHandleW(L"ThirdPerson.dll")) LiveInfo("hint.mouse.look", "");
      else LiveInfo("hint.mouse.turn", "");
      if (CGameActor* monster = mode.scene->GetGameActorByAID(kMonster)) monster->SendMsg(nullptr, AM_OUTOFSIGHT, 0, 0, 0, 0, 0, 0);
      if (Edited("AimPull")) {
        // Where the first view's crosshair meets the ground, but a little aside: out of the plugin's normal reach and
        // within the wider one.
        int column, row, subColumn, subRow;
        const vector3d& at = mode.scene->player->placement.position;
        mode.WorldSubcell(at.x, at.z, column, row, subColumn, subRow);
        Spawn(mode, 1002, column + 4, row + 16);
      }
    }
  }
}

void TakeCameraControl() { userControl = true; }
bool UserInControl() { return userControl; }

void ReleaseCameraControl(bool keepView) {
  userView = keepView;
  userControl = false;
}

bool UserHasView() { return userControl || userView; }

void WheelTurned(int delta) {
  const ULONGLONG now = GetTickCount64();
  if (now - turnedAt > kSpinPause || (delta > 0) != (turned > 0)) {
    turned = 0;
    spinStarts = true;
  }
  turnedAt = now;
  turned += delta;
  direction = delta > 0 ? 1 : -1;
}

void CameraDemo(CGameMode* mode, const char* plugin, unsigned elapsedMs) {
  if (!mode->camera || !mode->scene || !mode->scene->player) return;
  if (elapsedMs < lastElapsed) Start(*mode, plugin);
  lastElapsed = elapsedMs;
  const CameraState& camera = mode->camera->camera;
  if (Is(plugin, "FixWheelZoom")) WheelRows(camera);
  else if (Is(plugin, "Zoom")) ZoomRows(camera);
  else if (Is(plugin, "CamAngle")) LiveInfo("camera.tilt", static_cast<int>(std::lround(-camera.pitch)));
  else if (Edited("MouseSmooth") && GetModuleHandleW(L"ThirdPerson.dll")) SmoothRow(camera);
  else if (Edited("AimPull")) AimRow();
}
}
