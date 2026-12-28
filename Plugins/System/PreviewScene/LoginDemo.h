#pragma once

class CLoginMode;
struct RoHostApi;

namespace preview {
  struct Overlay;
  // ClientInfo: the login request the game made, as read from its packet.
  bool ShowsRequest(const char* plugin);
  bool RequestOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out);
  // Keeps every login-screen preview offline and open, and away from the player's saved IDs, selected slot, account
  // files, browser and replays, whatever the user clicks.
  bool InstallLoginDemo(const RoHostApi* host);
  // Before each scene, also after an in-place switch.
  void StartLoginDemo();
  // Drives the real login, server, character selection, creation and deletion windows with local fixtures.
  void LoginDemo(CLoginMode* mode, const char* plugin, unsigned elapsedMs);
}
