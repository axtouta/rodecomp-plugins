#pragma once

struct RoHostApi;

namespace preview {
  // `provider` and `category` are PreviewScene's current ones: the same buffers after an in-place switch.
  bool InstallFpsCounter(const RoHostApi* host, const char* provider, const char* category);
  // Before each scene: which side the counter is on.
  void StartFpsCounter();
  // The preview compares frame rates (a renderer, or a performance plugin that changes them): the counter is drawn and
  // the preview's frame cap is lifted, or both sides of the comparison would show the cap.
  bool FpsCounterShown();
}
