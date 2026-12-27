#pragma once

class CGameMode;
struct RoHostApi;

namespace preview {
  // The hooks of every character demo, once per worker. Each passes through unless a demo needs it.
  bool InstallCharacterDemo(const RoHostApi* host);
  // Before each scene of any category, also after an in-place switch: takes back what the last one changed.
  void StartCharacterDemo(const char* plugin);
  void CharacterDemo(CGameMode* mode, const char* plugin, unsigned elapsedMs);
}
