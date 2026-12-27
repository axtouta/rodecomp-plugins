#pragma once
#include "RoPlugin.h"

namespace lighting {
  inline constexpr const char* kName = "DynamicLights";
  bool InstallActors(const RoHostApi* host);
  bool InstallSpells(const RoHostApi* host);
  // `lean`: how far the game tilts the sprite's top towards the camera, in view depth.
  void AddActor(float x, float y, float z, float halfWidth, float height, float lean);
  void AddLight(float x, float y, float z, float radius, float red, float green, float blue);
}
