#include "Impact.h"
#include "SpellApi.h"
#include "Contents/Effects/Core/EffectTypes.h"

namespace impact {
  namespace {
    void Distort(int type, float x, float y, float z, float opacity) {
      float radius, lift = .55f;  // the centre's height above the ground, in radii
      switch (type) {
        case EF_FIREHIT: case EF_FIREHIT2: case EF_HOLYHIT: radius = 7.f; break;
        case EF_FIREWALL: case EF_FIREWALL2: radius = 16.f; lift = .9f; break;  // the hot air above the flames
        case EF_FIREPILLAR: case EF_LIGHTBOLT: radius = 10.f; break;
        case EF_FIREPILLARBOMB: case EF_METEORSTORM: case EF_THUNDERSTORM:
        case EF_STORMGUST: case EF_LORD: radius = 18.f; break;
        default: return;
      }
      AddSpell(x, y - radius * lift, z, radius, opacity);
    }
  }
  bool InstallSpells(const RoHostApi*) {
    return enhanced::GraphicsCore_RegisterSpell(Distort);
  }
}
