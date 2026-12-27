#pragma once

class CGameMode;
struct RoHostApi;

namespace preview {
  struct Overlay;
  bool InstallScreenshotDemo(const RoHostApi* host);
  // Before each scene: forgets the picture taken of the last one.
  void StartScreenshotDemo();
  // ScreenshotQuality's scene is complete: photograph it. Called again whenever it starts over.
  void TakePicture();
  bool ShowsPicture(const char* plugin);
  // The picture as the only overlay (GetOverlay in OverlayApi.h).
  bool PictureOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out);
}
