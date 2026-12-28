#pragma once
#include <initializer_list>
#include <cstring>
#include <cstdint>
#include "Contents/Effects/Core/EffectTypes.h"
namespace smart {
struct Settings {
  int self = 100, party = 100, guild = 100, other = 100;
  int forActor(bool mine, bool group, bool clan) const { return mine ? self : group ? party : clan ? guild : other; }
};
// Presets replace only the group levels. Custom values stay in the manifest.
inline Settings preset(const char* name, Settings custom) {
  if (!name) return custom;
  if (!std::strcmp(name, "Normal")) return {100, 90, 80, 70};
  if (!std::strcmp(name, "WoE")) return {100, 65, 40, 15};
  if (!std::strcmp(name, "MVP")) return {100, 85, 60, 30};
  if (!std::strcmp(name, "Minimal")) return {100, 30, 20, 10};
  return custom;
}

inline int crowdTarget(int players) {
  return players <= 5 ? 100 : players <= 15 ? 75 : players <= 30 ? 50 : players <= 50 ? 25 : 10;
}

struct Crowd {
  std::uint64_t player = 0;
  unsigned self = 0, lastScan = 0, lastFrame = 0;
  float value = 100;
  int target = 100;

  template<class Scan>
  int update(std::uint64_t identity, unsigned aid, unsigned now, Scan scan) {
    const unsigned elapsed = now - lastFrame;
    const bool reset = player != identity || self != aid || elapsed > 2000;
    if (reset || now - lastScan >= 250) {
      target = crowdTarget(scan());
      lastScan = now;
    }
    player = identity;
    self = aid;
    lastFrame = now;
    if (reset)
      value = float(target);
    else
      value += (target - value) * (float(elapsed) / (400.f + elapsed));
    return int(value + 0.5f);
  }
};

inline bool groundEffect(int id) {
  return id == EF_STORMGUST || id == EF_LORD || id == EF_METEORSTORM;
}
inline int groundOpacity(int p) { return p < 35 ? 35 : p; }

// A launcher identity belongs to one object lifetime. Collisions evict an
// entry and leave the old visual unchanged. No pointers survive a cast.
struct GroundOwners {
  struct Entry {
    std::uint64_t launcher, caster;
    int effect;
    unsigned aid;
  };
  Entry entries[1024]{};
  void record(std::uint64_t launcher, int effect, unsigned aid, std::uint64_t caster) {
    if (launcher && aid && caster && groundEffect(effect))
      entries[launcher % 1024] = {launcher, caster, effect, aid};
  }
  Entry find(std::uint64_t launcher, int effect) const {
    const auto& e = entries[launcher % 1024];
    return launcher && e.launcher == launcher && e.effect == effect ? e : Entry{};
  }
};

inline int limit(int x) { return x < 10 ? 10 : x > 100 ? 100 : x; }
inline unsigned scale(unsigned color, int percent) {
  unsigned a = color >> 24;
  unsigned next = (a * percent + 50) / 100;
  return (color & 0xffffffu) | ((a && !next ? 1u : next) << 24);
}
inline int adapt(int base, int fps, int target) {
  if (fps <= 0 || fps >= target || target <= 0)
    return base;
  int ratio = fps * 100 / target;
  return limit((base * (ratio < 50 ? 50 : ratio) + 50) / 100);
}
// -1 bypasses the plugin entirely. Zero hides just the selected visual.
struct Categories {
  int hits = 100, healing = 100, buffs = 100, levelUp = 100;
  int auras = -1, crafting = -1, debuffs = -1, tints = -1, afterimages = -1, equipment = -1;
  int levelAuras = -1, footprints = -1;
  bool active(bool full) const {
    for (int p : {hits, healing, buffs, levelUp, auras, crafting, debuffs, tints, afterimages, equipment, levelAuras, footprints})
      if (p >= 0 && (!full || p < 100))
        return true;
    return false;
  }
};
inline int combine(int group, int type) {
  if (type < 0) return 100;
  if (!type) return 0;
  const int value = (group * type + 50) / 100;
  return value ? value : 1;
}
inline int fade(int group, float distance, int cellSize, int start) {
  if (cellSize <= 0 || !(distance > float(start) * cellSize))
    return group;
  const float cells = distance / cellSize - start;
  const float factor = cells >= 10.f ? 0.25f : 1.f - cells * 0.075f;
  return int(group * factor + 0.5f);
}
inline int intensity(int id, const Categories& types) {
  switch (id) {
  case EF_HIT1:
  case EF_HIT2:
  case EF_HIT3:
  case EF_HIT4:
  case EF_HIT5:
  case EF_HIT6:
  case EF_COLDHIT:
  case EF_WINDHIT:
  case EF_EARTHHIT:
  case EF_HOLYHIT:
  case EF_MAGICALATTHIT:
  case EF_SHOCKWAVEHIT:
  case EF_SONICBLOW2:
  case EF_ARROWSHOT:
  case EF_HOLYCROSS:
  case EF_FIREHIT:
  case EF_FIREHIT2:
  case EF_ICECRASH:
  case EF_BASH:
  case EF_LIGHTBOLT:
    return types.hits;
  case EF_HEAL:
  case EF_HEAL2:
  case EF_HEAL3:
  case EF_HEAL4:
  case EF_HEAL_PURPLE:
  case EF_HEAL_CYAN:
  case EF_HEAL_YELLOW:
  case EF_HEALSP:
  case EF_HPTIME:
  case EF_SPTIME:
    return types.healing;
  case EF_ANGELUS:
  case EF_CURE:
  case EF_RECOVERY:
  case EF_BLESSING:
  case EF_INCAGILITY:
  case EF_GLORIA:
  case EF_MAGNIFICAT:
  case EF_IMPOSITIO:
  case EF_SUFFRAGIUM:
  case EF_CONCENTRATION:
  case EF_CONCENTRATION2:
  case EF_KYRIE:
  case EF_AGIUP:
  case EF_ASSUMPTIO2:
  case EF_AURABLADE:
  case EF_ENDURE:
  case EF_ENCHANTPOISON:
    return types.buffs;
  case EF_LEVEL99:
  case EF_LEVEL99_ORB1:
  case EF_LEVEL99_ORB2:
  case EF_LEVEL150:
  case EF_LEVEL150_SUB:
  case EF_LEVEL160:
  case EF_LEVEL160_SUB:
  case EF_LEVEL185:
  case EF_LEVEL185_SUB:
  case EF_LEVEL4TH:
  case EF_LEVEL4TH_SUB:
    return types.levelAuras;
  case EF_FOOTPRINT:
  case EF_FOOTPRINT_STR:
    return types.footprints;
  case EF_LVUP:
  case EF_JOBLVUP:
  case EF_JOBLVUP50:
  case EF_ANGEL:
  case EF_ANGEL2:
  case EF_ANGEL3:
    return types.levelUp;
  case EF_LKCONCENTRATION:
  case EF_WL_TELEKINESIS_INTENSE:
  case EF_AB_OFFERTORIUM_RING:
  case EF_GUMGANG:
  case EF_STEELBODY:
  case EF_DOUBLEGUMGANG:
  case EF_HEARTASURA:
  case EF_CHOOKGI_N:
  case EF_SPHEREWIND2:
  case EF_SOULLIGHT:
  case EF_SOULLIGHT2:
  case EF_SOULLIGHT3:
  case EF_CIRCLEPOWER3:
  case EF_CIRCLEPOWER4:
  case EF_CIRCLEPOWER5:
    return types.auras;
  case EF_REFINEOK:
  case EF_REFINEFAIL:
  case EF_PHARMACY_OK:
  case EF_PHARMACY_FAIL:
  case EF_RUN_MAKE_OK:
  case EF_RUN_MAKE_FAILURE:
  case EF_MIRESULT_MAKE_OK:
  case EF_MIRESULT_MAKE_FAIL:
    return types.crafting;
  case EF_LEXDIVINA:
  case EF_GC_DARKCROW:
  case EF_NPC_CHILL:
  case EF_ORATIO:
  case EF_VENOMIMPRESS:
  case EF_FROSTMISTY:
  case EF_COLDSTATUS:
    return types.debuffs;
  default:
    return -1;
  }
}
} // namespace smart
