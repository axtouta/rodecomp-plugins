#pragma once
#include "Contents/Effects/Core/EffectTypes.h"
namespace smart {
struct Settings {
  int self = 100, party = 100, guild = 100, other = 100;
  int forActor(bool mine, bool group, bool clan) const { return mine ? self : group ? party : clan ? guild : other; }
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
// Only known hit, buff and cosmetic effect IDs. Unknown or new effects pass
// through. EF_ASSUMPTIO and EF_AURABLADE2 only set flags on the actor, so they
// have nothing to dim here.
inline bool allowed(int id) {
  switch (id) {
  case EF_HIT1:
  case EF_HIT2:
  case EF_HIT3:
  case EF_HIT4:
  case EF_HIT5:
  case EF_HIT6:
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
  case EF_HEAL:
  case EF_HEAL2:
  case EF_HEAL3:
  case EF_HEAL4:
  case EF_HEAL_PURPLE:
  case EF_HEAL_CYAN:
  case EF_HEAL_YELLOW:
  case EF_HEALSP:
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
  case EF_LVUP:
  case EF_JOBLVUP:
  case EF_JOBLVUP50:
  case EF_ANGEL:
  case EF_ANGEL2:
  case EF_ANGEL3:
  case EF_ENDURE:
  case EF_ENCHANTPOISON:
    return true;
  default:
    return false;
  }
}
} // namespace smart
