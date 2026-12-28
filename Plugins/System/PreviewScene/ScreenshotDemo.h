#pragma once

class CGameMode;
struct RoHostApi;

namespace preview {
  struct Overlay;
  bool InstallScreenshotDemo(const RoHostApi* host);
  // Before each scene: forgets the picture taken of the last one.
  void StartScreenshotDemo();
  // ScreenshotQuality's scene is complete: photograph it. Called again whenever it starts over.
  // Enlarges what lies `side` view heights right of the middle and `down` below the top; 0, 0: the character's face.
  void TakePicture(float side = 0.0f, float down = 0.0f);
  bool ShowsPicture(const char* plugin);
  // The picture as the only overlay (GetOverlay in OverlayApi.h).
  bool PictureOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out);
}
