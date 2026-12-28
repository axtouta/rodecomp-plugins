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
// PreviewScene sends this key on the game thread. Zero restores renderer sampling.
struct PreviewRate {
  int fps = 0;
  bool apply(const char* key, int value, bool reset) {
    if (!reset && (!key || std::strcmp(key, "SimulatedFPS") || value < 0 || value > 240))
      return false;
    fps = reset ? 0 : value;
    return true;
  }
};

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
#define EFFECT(symbol, number, field, label) static_assert(symbol == number); case symbol: return types.field;
#define SPECIAL(symbol, number, field, label) static_assert(symbol == number);
#include "Catalog.inc"
#undef SPECIAL
#undef EFFECT
  default: return -1;
  }
}

// Zero means inherit. Store percent + 1 so an explicit 0% remains distinct.
// Parsing and hook selection happen once per load, never during a draw.
struct Overrides {
  unsigned char values[EF_FOOTPRINT_STR + 1]{};

  static bool number(const char*& s, int max, int& value) {
    if (*s < '0' || *s > '9') return false;
    value = 0;
    do {
      value = value * 10 + (*s++ - '0');
      if (value > max) return false;
    } while (*s >= '0' && *s <= '9');
    return true;
  }
  bool set(const char* s) {
    int id, p;
    if (!s || !number(s, EF_FOOTPRINT_STR, id) || *s != '=') return false;
    ++s;
    if (!number(s, 100, p) || *s) return false;
    switch (id) {
#define EFFECT(symbol, number, field, label) static_assert(symbol <= EF_FOOTPRINT_STR); case symbol:
#define SPECIAL EFFECT
#include "Catalog.inc"
#undef SPECIAL
#undef EFFECT
      values[id] = static_cast<unsigned char>((groundEffect(id) ? groundOpacity(p) : p) + 1);
      return true;
    default: return false;
    }
  }
  int get(int id, int fallback) const {
    return fallback >= 0 && unsigned(id) < sizeof(values) && values[id] ? values[id] - 1 : fallback;
  }
  bool active(const Categories& types, int ground, bool groundOnly) const {
    for (int id = 0; id <= EF_FOOTPRINT_STR; ++id) {
      if (!values[id] || values[id] == 101 || groundOnly != groundEffect(id)) continue;
      if (groundOnly) return ground >= 0;
      if (id == EF_BLUELIGHTBODY || id == EF_REDLIGHTBODY) {
        if (types.tints >= 0) return true;
      } else if (id == EF_MAKEBLUR || id == EF_BUNSINJYUTSU || id == EF_BUNSINJYUTSU2) {
        if (types.afterimages >= 0) return true;
      } else if (intensity(id, types) >= 0) return true;
    }
    return false;
  }
};
} // namespace smart
