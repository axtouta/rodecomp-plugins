#pragma once

struct RoHostApi;

namespace preview {
  // Reuses the compiled form of large Lua tables and of the renderer's shaders between workers.
  bool InstallCompiledCache(const RoHostApi* host);
  // Loads the DirectX 12 driver on another thread while the game reads its tables.
  void WarmDevice(const char* provider);
  // The first text a process draws with GDI+ (VideoRecorder's toolbar) loads the PC's fonts, up to seconds: done early,
  // on a thread.
  void WarmFonts();
  // The state of an account that has nothing saved, which the login server would have sent.
  void CompleteAccount();
}
