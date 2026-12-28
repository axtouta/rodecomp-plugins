// Self, Party, Guild and Others scale selected player effects in CRagEffect::Render
// (animation layers), CEffectPrim::Render (every primitive an effect launches) and
// CHealEffect::Render (the heals CEffectMgr spawns, which are not CRagEffects).
// ReduceFlash softens additive animation layers. Adaptive uses the renderer's FPS and
// TargetFPS to lower non-self intensity without changing game state. Only explicit zero intensity skips a draw.
#include "RoPlugin.h"
#include "DrawState.h"
#include "Client/Session/Session.h"
#include "Client/Mode/CGameMode.h"
#include "Client/Mode/ModeMgr.h"
#include "Contents/Actors/Pc.h"
#include "Contents/Actors/ActorStateFlags.h"
#include "Contents/Skills/SkillId.h"
#include "Contents/Sprites/SpriteLayerDrawing.h"
#include "Contents/Sprites/SpriteLayerOrder.h"
#include "Contents/Effects/Particles/EZ2STREffect.h"
#include "Resource/World/TerrainResource.h"
#include "Contents/Effects/Core/RagEffect.h"
#include "Contents/Effects/Primitives/EffectPrim.h"
#include "Contents/Effects/Particles/Particle.h"
#include "Contents/Effects/Skills/HealEffect.h"
#include "Contents/Effects/Skills/Level99Effect.h"
#include "Contents/Effects/Skills/Level99Orb1Effect.h"
#include "Contents/Effects/Skills/Level99Orb2Effect.h"
#include "Contents/Effects/Skills/Level150Effect.h"
#include "Contents/Effects/Skills/MonsterSkillEffects.h"
#include "Contents/Guild/GuildInfo.h"
#include "Contents/World/World.h"
#include "Render/Renderer.h"
#include "Resource/Effects/EZeffectResource.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <type_traits>
#include <vector>

namespace {
constexpr char kName[] = "SmartEffects";
smart::Settings opacity;
smart::Categories categories;
smart::FrameOpacity cache;
smart::PreviewRate previewRate;
bool reduceFlash, adaptive, smooth, distanceFade;
int target, fadeStart;
bool crowdMode;
int crowdRadius, crowdPercent, groundPercent;
smart::Crowd crowd;
smart::GroundOwners groundOwners;
std::vector<int> keep;
smart::Overrides overrides;

int effectAmount(int id) {
  return overrides.get(id, smart::intensity(id, categories));
}

bool protectedId(int id) {
  return !keep.empty() && std::binary_search(keep.begin(), keep.end(), id);
}

int nearbyOpacity(unsigned now) {
  auto* mode = g_modeMgr.GetGameMode();
  auto* world = mode ? mode->scene : nullptr;
  if (!world || !world->player || !world->terrain || world->terrain->cellSize <= 0) {
    crowd = {};
    return 100;
  }
  return crowd.update(world->player->identity, g_session.m_aid, now, [world] {
    const auto& from = world->player->placement.position;
    const float radius = float(world->terrain->cellSize) * crowdRadius;
    int count = 0;
    for (auto* actor : world->actors) {
      if (!actor || actor->render.isCharacter != 1 || !actor->render.accountId ||
          actor->render.accountId == g_session.m_aid || !actor->render.visible || !actor->render.enabled ||
          IsHiding(actor->stateFlags) || IsInvisible(actor->stateFlags) || IsCloaking(actor->stateFlags))
        continue;
      const auto& to = actor->placement.position;
      const float dx = from.x - to.x, dz = from.z - to.z;
      if (dx * dx + dz * dz <= radius * radius && ++count > 50)
        break;
    }
    return count;
  });
}

decltype(&CRagEffect::Render) renderEffect;
decltype(&CEffectPrim::Render) renderPrim;
decltype(&CHealEffect::Render) renderHeal;

bool inGuild(unsigned aid) {
  for (const auto& member : g_guildInfo.m_members)
    if (static_cast<unsigned>(member.accountId) == aid)
      return true;
  return false;
}

int percent(const CRenderObject* actor, int type) {
  if (type < 0 || !g_session.m_aid || !actor || actor->render.isCharacter != 1 || !actor->render.accountId)
    return 100;
  const unsigned aid = actor->render.accountId;
  if (aid == g_session.m_aid)
    return smart::combine(opacity.self, type);
  auto resolve = [actor](unsigned id, const smart::Settings& levels) {
    const bool checkParty = levels.party != levels.other || levels.guild != levels.other;
    const bool party = checkParty && g_session.IsPartyMember(id, true) != 0;
    const bool guild = !party && levels.guild != levels.other && inGuild(id);
    const int base = levels.forActor(false, party, guild);
    if (!distanceFade)
      return base;
    auto* mode = g_modeMgr.GetGameMode();
    auto* world = mode ? mode->scene : nullptr;
    if (!world || !world->player || !world->terrain)
      return base;
    const auto& from = world->player->placement.position;
    const auto& to = actor->placement.position;
    const float dx = from.x - to.x, dz = from.z - to.z;
    return smart::fade(base, std::sqrt(dx * dx + dz * dz), world->terrain->cellSize, fadeStart);
  };
  if (!g_renderer)
    return smart::combine(resolve(aid, opacity), type);
  // Cache only the group and distance result. Each draw still has its own type.
  const bool first = cache.renderer != g_renderer || cache.frame != g_renderer->frame || cache.self != g_session.m_aid;
  const unsigned now = first && ((adaptive && smooth) || crowdMode) ? GetTickCount() : cache.filter.last;
  if (first && crowdMode)
    crowdPercent = nearbyOpacity(now);
  const int group = cache.get(g_renderer, g_renderer->frame, g_session.m_aid, aid, opacity, adaptive, target,
                              [] { return previewRate.fps ? previewRate.fps : static_cast<int>(g_renderer->FPS()); }, resolve, distanceFade, smooth, now);
  return smart::combine(crowdMode ? smart::combine(group, crowdPercent) : group, type);
}

int percent(const CRagEffect* fx) {
  if (!fx || fx->forceRender || protectedId(fx->type))
    return 100;
  // SetHatEffect marks its attached RagEffect with 1. Keep all other restrictions intact.
  if (fx->visibilityFlags)
    return fx->visibilityFlags == 1 ? percent(fx->parent, categories.equipment) : 100;
  return percent(fx->parent, effectAmount(fx->type));
}

CGameActor* ownerOf(unsigned aid);

// Ordinary ground casts create a temporary launcher with no actor ID. Associate
// only the matching visual created synchronously inside a player cast.
struct Cast {
  int effect;
  unsigned aid;
  std::uint64_t caster;
};
thread_local Cast currentCast{};
decltype(&CGameActor::PlayGroundSkillEffect) playGround;
decltype(&CGameMode::LaunchDummyEffect) launchDummy;
struct CastHook : CGameActor {
  void PlayDetour(int sender, const int* skill, int a, int b) {
    struct Restore {
      Cast previous;
      ~Restore() { currentCast = previous; }
    } restore{currentCast};
    currentCast = {};
    if (skill && render.isCharacter == 1 && render.accountId) {
      int effect = 0;
      switch (skill[0]) {
      case WZ_STORMGUST: effect = EF_STORMGUST; break;
      case WZ_METEOR: effect = EF_METEORSTORM; break;
      case WZ_VERMILION: effect = EF_LORD; break;
      }
      if (effect && !protectedId(effect))
        currentCast = {effect, render.accountId, identity};
    }
    (this->*playGround)(sender, skill, a, b);
  }
};
struct LauncherHook : CGameMode {
  std::uint64_t LaunchDetour(const vector3d* pos, int id, int life, int value) {
    const auto launcher = (this->*launchDummy)(pos, id, life, value);
    if (currentCast.aid && id == currentCast.effect)
      groundOwners.record(launcher, id, currentCast.aid, currentCast.caster);
    return launcher;
  }
};
int groundLevel(const CRagEffect& fx) {
  if (!fx.parent || fx.forceRender || fx.visibilityFlags || protectedId(fx.type))
    return 100;
  const auto entry = groundOwners.find(fx.parent->identity, fx.type);
  if (!entry.aid) return 100;
  auto* owner = ownerOf(entry.aid);
  if (!owner || owner->identity != entry.caster) return 100;
  return smart::groundOpacity(percent(owner, overrides.get(fx.type, groundPercent)));
}

// GraphicsCore owns RenderAniClip. Change only the active layers for the duration
// of the enclosing Render call, preserving the original visibility checks.
struct LayerColors {
  struct Saved {
    EZeffectTransform* layer;
    float r, g, b, a;
  };
  static constexpr auto capacity = std::max(std::extent_v<decltype(CRagEffect::transforms)>,
                                            std::extent_v<decltype(CEZ2STRParticle::m_transforms)>);
  Saved saved[capacity];
  // A trail can contain several animations, each with its own layer array.
  std::vector<Saved> extra;
  int count = 0;

  void dim(EZeffectTransform& t, int p, bool ground = false) {
    if (!(t.crA >= 1 && t.crA <= 255))
      return;
    const bool additive = t.srcalpha == 2 && t.destalpha == 2;
    // The scene has no destination alpha, so DESTALPHA (7) adds like ONE.
    const bool alpha = t.srcalpha == 5 && (t.destalpha == 2 || t.destalpha == 6 || t.destalpha == 7);
    // Ground casts retain their normal layers and all separate area indicators.
    if (ground && t.destalpha != 2)
      return;
    if (!additive && !alpha)
      return;
    const Saved original{&t, t.crR, t.crG, t.crB, t.crA};
    if (count < capacity)
      saved[count++] = original;
    else
      extra.push_back(original);
    // ONE/ONE ignores source alpha. SRCALPHA uses the layer's opacity.
    float factor = additive ? p / 100.f : 1.f;
    if (alpha)
      t.crA = std::max(1.f, std::floor(t.crA * p / 100.f + 0.5f));
    if (!ground && reduceFlash && t.destalpha != 6)
      factor *= 0.75f;
    t.crR *= factor;
    t.crG *= factor;
    t.crB *= factor;
  }
  void animation(CEZ2STRParticle* particle, int p) {
    if (!particle || !particle->m_data ||
        particle->m_data->clipCount > static_cast<int>(std::size(particle->m_transforms)))
      return;
    for (int i = 1; i < particle->m_data->clipCount; ++i)
      if (particle->m_active[i])
        dim(particle->m_transforms[i], p);
  }
  static void restore(const Saved& s) {
    s.layer->crR = s.r;
    s.layer->crG = s.g;
    s.layer->crB = s.b;
    s.layer->crA = s.a;
  }
  ~LayerColors() {
    for (auto it = extra.rbegin(); it != extra.rend(); ++it)
      restore(*it);
    while (count) restore(saved[--count]);
  }
};

struct EffectHook : CRagEffect {
  void RenderDetour(int arg) {
    LayerColors colors;
    const bool ground = groundPercent >= 0 && smart::groundEffect(type);
    const int p = ground ? groundLevel(*this) : percent(this);
    if (!p) return;
    if (p < 100 && resourceData && resourceData->clipCount <= static_cast<int>(std::size(transforms))) {
      for (int i = 1; i < resourceData->clipCount; ++i)
        if (layerDrawn[i])
          colors.dim(transforms[i], p, ground);
    }
    (this->*renderEffect)(arg);
  }
};
// The primitive renderers take their opacity from argb (textures, flashes, bands), records[].color
// (rings, sprites) or slots[].alphaB (casting rings, panels, slashes). Scaling these inputs rather than
// the submitted triangles also covers BatchedCastingCircles, which submits first and fills vertices later.
// alphaT is left alone: some renderers keep an angle in it.
struct PrimColors {
  EffectPrimitiveState& state;
  std::uint32_t argb;
  std::uint32_t records[std::extent_v<decltype(EffectPrimitiveState::records)>];
  std::int16_t slots[std::extent_v<decltype(EffectPrimitiveState::slots)>];
  int count;

  PrimColors(EffectPrimitiveState& s, int p)
      : state(s), argb(s.argb), count(std::clamp(s.numSegment, 0, static_cast<int>(std::size(records)))) {
    state.argb = smart::scale(argb, p);
    for (int i = 0; i < count; ++i) {
      records[i] = state.records[i].color;
      state.records[i].color = smart::scale(records[i], p);
    }
    for (std::size_t i = 0; i < std::size(slots); ++i) {
      slots[i] = state.slots[i].alphaB;
      if (slots[i] > 0)
        state.slots[i].alphaB = static_cast<std::int16_t>(std::max(1, (slots[i] * p + 50) / 100));
    }
  }
  ~PrimColors() {
    state.argb = argb;
    for (int i = 0; i < count; ++i)
      state.records[i].color = records[i];
    for (std::size_t i = 0; i < std::size(slots); ++i)
      state.slots[i].alphaB = slots[i];
  }
};

struct PrimHook : CEffectPrim {
  void RenderDetour(int argument) {
    const int p = percent(state.master);
    if (!p) return;
    if (p >= 100)
      return (this->*renderPrim)(argument);
    if (state.count == PP_GUMGANG || state.count == PP_DOUBLEGUMGANG ||
        state.count == PP_RISING_FAN || state.count == PP_SOULPARTICLE) {
      smart::AuraColors aura(state.slots, state.count, p);
      return (this->*renderPrim)(argument);
    }
    PrimColors colors(state, p);
    (this->*renderPrim)(argument);
  }
};

// Only consider active, ordinary effects on the live owner. The red overlay
// is also used by Earth Shaker, which must keep its original appearance.
CGameActor* ownerOf(unsigned aid) {
  auto* mode = g_modeMgr.GetGameMode();
  return aid && mode && mode->scene ? mode->scene->GetGameActorByAidIncludeMe(aid) : nullptr;
}

decltype(&CRenderObject::DrawTintedQuad) drawTint;
struct TintHook : CRenderObject {
  void DrawTintDetour(SpriteQuad& quad, short r, short g, short b, const std::uint32_t* palette) {
    const bool red = r == 255 && g == 5 && b == 5;
    const bool blue = r == 5 && g == 5 && b == 255;
    const int p = (red || blue) ? percent(this, overrides.get(red ? EF_REDLIGHTBODY : EF_BLUELIGHTBODY, categories.tints)) : 100;
    if (p < 100) {
      auto* owner = ownerOf(render.accountId);
      if (owner == static_cast<CRenderObject*>(this) && !(red && owner->HasId(EF_EARTHSHAKER_BODY))) {
        for (auto* fx : owner->effectList) {
          if (fx && !protectedId(fx->type) && fx->type == (red ? EF_REDLIGHTBODY : EF_BLUELIGHTBODY) &&
              fx->parent == owner && !fx->forceRender && !fx->visibilityFlags) {
            if (!p) return;
            r = short((r * p + 50) / 100);
            g = short((g * p + 50) / 100);
            b = short((b * p + 50) / 100);
            break;
          }
        }
      }
    }
    (this->*drawTint)(quad, r, g, b, palette);
  }
};

decltype(&CBlurPC::Render) renderBlur;
struct BlurHook : CBlurPC {
  void RenderDetour(int arg) {
    // The copy can outlive its owner. Never dereference the saved source pointer.
    auto* owner = ownerOf(render.accountId);
    if (owner && owner == blurSource) {
      // Copies have no originating effect ID. Preserve the whole trail if
      // any active source is protected.
      if ((protectedId(EF_MAKEBLUR) && owner->HasId(EF_MAKEBLUR)) ||
          (protectedId(EF_BUNSINJYUTSU) && owner->HasId(EF_BUNSINJYUTSU)) ||
          (protectedId(EF_BUNSINJYUTSU2) && owner->HasId(EF_BUNSINJYUTSU2)))
        return (this->*renderBlur)(arg);
      // Shared copies cannot be separated. Use the brightest eligible source.
      int amount = -1;
      for (auto* fx : owner->effectList) {
        if (!fx || fx->parent != owner || fx->forceRender || fx->visibilityFlags)
          continue;
        if (fx->type == EF_MAKEBLUR || fx->type == EF_BUNSINJYUTSU || fx->type == EF_BUNSINJYUTSU2)
          amount = std::max(amount, overrides.get(fx->type, categories.afterimages));
      }
      const int p = percent(owner, amount);
      if (p < 100) {
        if (!p) return;
        struct Restore {
          std::uint32_t& color;
          std::uint32_t saved;
          ~Restore() { color = saved; }
        } restore{render.color, render.color};
        render.color = smart::scale(render.color, p);
        return (this->*renderBlur)(arg);
      }
    }
    (this->*renderBlur)(arg);
  }
};

// Only the extra weapon-effect layer is copied. The queue takes the quad by value.
decltype(&SpriteLayerRenderer::QueueQuad) queueQuad;
struct WeaponHook : SpriteLayerRenderer {
  void QueueDetour(int layer, const SpriteQuad* quad, const std::uint32_t* palette, int blend) {
    if (layer == SPRITE_LAYER_WEAPON_EFFECT && quad) {
      const int p = percent(pc, categories.equipment);
      if (!p) return;
      if (p < 100) {
        SpriteQuad copy = *quad;
        copy.color = smart::scale(copy.color, p);
        return (this->*queueQuad)(layer, &copy, palette, blend);
      }
    }
    (this->*queueQuad)(layer, quad, palette, blend);
  }
};

decltype(&CEZ2STREffect::Render) renderHat;
struct HatHook : CEZ2STREffect {
  void RenderDetour() {
    // Other skills can also attach to the head. Require a cosmetic ID as well.
    if (!forceRender && !protectedId(id) && headAttached && id >= EF_HAT_EFFECT_BASE && actor && particle) {
      const int p = percent(FindRenderObject(actor), categories.equipment);
      if (!p) return;
      if (p < 100) {
        LayerColors colors;
        colors.animation(particle, p);
        return (this->*renderHat)();
      }
    }
    (this->*renderHat)();
  }
};

// These native effects own lists of particles. Resolve the live player at draw
// time and restore all emitter colors before the next simulation update.
int cosmeticPercent(const CEffect& fx) {
  if (!fx.actor || fx.forceRender || protectedId(fx.id)) return 100;
  const int type = effectAmount(fx.id);
  return type < 0 ? 100 : percent(ownerOf(fx.actor), type);
}

template<class Effect, auto... Lists>
struct ParticleHook : Effect {
  static inline decltype(&Effect::Render) original;
  void DrawDetour() {
    const int p = cosmeticPercent(*this);
    if (!p) return;
    if (p >= 100) return (this->*original)();
    smart::ParticleColors colors(p, (this->*Lists)...);
    (this->*original)();
  }
  static bool install(const RoHostApi* host) {
    return ro::HookVirtual<&Effect::Render>(host, &ParticleHook::DrawDetour, original, kName);
  }
};

using Aura99 = ParticleHook<CLevel99Effect, &CLevel99Effect::sparkles, &CLevel99Effect::sprites>;
using Orb1 = ParticleHook<CLevel99Orb1Effect, &CLevel99Orb1Effect::particles>;
using Orb2 = ParticleHook<CLevel99Orb2Effect, &CLevel99Orb2Effect::particles>;
using Aura150 = ParticleHook<CLevel150Effect, &CLevel150Effect::bubbles, &CLevel150Effect::shocks>;
using AuraSub = ParticleHook<CLevel150SubEffect, &CLevel150SubEffect::particles>;
using Footprints = ParticleHook<CFootprintEffect, &CFootprintEffect::emitters>;

decltype(&CFootprintStrEffect::Render) renderFootprints;
struct FootprintStrHook : CFootprintStrEffect {
  void DrawDetour() {
    const int p = cosmeticPercent(*this);
    if (!p) return;
    if (p >= 100) return (this->*renderFootprints)();
    LayerColors colors;
    for (auto* emitter : emitters) colors.animation(emitter, p);
    for (auto* emitter : topEmitters) colors.animation(emitter, p);
    (this->*renderFootprints)();
  }
};

struct HealHook : CHealEffect {
  void RenderDetour() {
    const int type = headAttached ? categories.equipment : effectAmount(id);
    const int p = forceRender || protectedId(id) || type < 0 ? 100 : percent(FindRenderObject(actor), type);
    if (!p) return;
    if (p >= 100)
      return (this->*renderHeal)();
    smart::ParticleColors colors(p, columnParticles, coneParticles, sparkParticles);
    (this->*renderHeal)();
  }
};
} // namespace
RO_PLUGIN_EXPORT bool PreviewSettingV1(CGameMode* game, const char* key, int value, bool reset) {
  if ((!game && !reset) || !previewRate.apply(key, value, reset)) return false;
  // Do not blend a synthetic sample into the next real one, or vice versa.
  cache = {};
  return true;
}

RO_PLUGIN_EXPORT bool RoPlugin_Init(const RoHostApi* host) {
  if (!host || host->version < 6)
    return false;
  cache = {};
  previewRate = {};
  crowd = {};
  crowdPercent = 100;
  groundOwners = {};
  overrides = {};
  const int entries = host->SettingCount(kName, "EffectOpacity");
  for (int i = 0; i < entries; ++i)
    if (!overrides.set(host->SettingItem(kName, "EffectOpacity", i)))
      host->Log("%s: ignoring invalid EffectOpacity entry %d", kName, i);
  keep.clear();
  const int count = host->SettingCount(kName, "KeepEffects");
  for (int i = 0; i < count; ++i) {
    const auto id = host->SettingItemInt(kName, "KeepEffects", i);
    if (id >= 0 && id <= INT_MAX)
      keep.push_back(static_cast<int>(id));
  }
  std::sort(keep.begin(), keep.end());
  auto setting = [&](const char* key) { return smart::limit(static_cast<int>(host->SettingInt(kName, key))); };
  opacity = {setting("Self"), setting("Party"), setting("Guild"), setting("Others")};
  opacity = smart::preset(host->SettingString(kName, "Preset"), opacity);
  auto enabled = [&](const char* key) { return host->SettingBool(kName, key) != 0; };
  auto amount = [&](const char* toggle, const char* key) {
    return enabled(toggle) ? std::clamp(static_cast<int>(host->SettingInt(kName, key)), 0, 100) : -1;
  };
  categories = {
      amount("DimHits", "HitsPercent"),
      amount("DimHealing", "HealingPercent"),
      amount("DimBuffs", "BuffsPercent"),
      amount("DimLevelUp", "LevelUpPercent"),
      amount("DimAuras", "AurasPercent"),
      amount("DimCrafting", "CraftingPercent"),
      amount("DimDebuffs", "DebuffsPercent"),
      amount("DimTints", "TintsPercent"),
      amount("DimAfterimages", "AfterimagesPercent"),
      amount("DimEquipment", "EquipmentPercent"),
      amount("DimLevelAuras", "LevelAurasPercent"),
      amount("DimFootprints", "FootprintsPercent"),
  };
  crowdMode = enabled("CrowdMode");
  crowdRadius = std::clamp(static_cast<int>(host->SettingInt(kName, "CrowdRadius")), 1, 30);
  groundPercent = enabled("DimGround") ? std::clamp(static_cast<int>(host->SettingInt(kName, "GroundPercent")), 35, 100) : -1;
  distanceFade = enabled("DistanceFade");
  fadeStart = std::clamp(static_cast<int>(host->SettingInt(kName, "FadeStart")), 1, 30);
  smooth = enabled("SmoothAdaptive");
  reduceFlash = host->SettingBool(kName, "ReduceFlash");
  adaptive = host->SettingBool(kName, "Adaptive");
  target = static_cast<int>(host->SettingInt(kName, "TargetFPS"));
  const bool full = opacity.self == 100 && opacity.party == 100 && opacity.guild == 100 && opacity.other == 100;
  const bool unchanged = full && !adaptive && !distanceFade && !crowdMode;
  const bool groundActive = groundPercent >= 0 && (!unchanged || groundPercent < 100 ||
      overrides.active(categories, groundPercent, true));
  if (!categories.active(unchanged) && !groundActive && !overrides.active(categories, groundPercent, false)) {
    host->Log("%s: no effects to dim, no hooks needed", kName);
    return true;
  }
  host->Log("%s: self %d party %d guild %d others %d adaptive %d target %d soften %d", kName, opacity.self,
            opacity.party, opacity.guild, opacity.other, adaptive, target, reduceFlash);
  if (categories.levelAuras >= 0 &&
      (!Aura99::install(host) || !Orb1::install(host) || !Orb2::install(host) ||
       !Aura150::install(host) || !AuraSub::install(host)))
    return false;
  if (categories.footprints >= 0 &&
      (!Footprints::install(host) ||
       !ro::HookVirtual<&CFootprintStrEffect::Render>(host, &FootprintStrHook::DrawDetour, renderFootprints, kName)))
    return false;
  if (groundActive &&
      (!ro::Hook(host, &CGameActor::PlayGroundSkillEffect, &CastHook::PlayDetour, playGround, kName) ||
       !ro::Hook(host, &CGameMode::LaunchDummyEffect, &LauncherHook::LaunchDetour, launchDummy, kName)))
    return false;
  if (categories.tints >= 0 && !ro::Hook(host, &CRenderObject::DrawTintedQuad, &TintHook::DrawTintDetour, drawTint, kName))
    return false;
  if (categories.afterimages >= 0 && !ro::HookVirtual<&CBlurPC::Render>(host, &BlurHook::RenderDetour, renderBlur, kName))
    return false;
  if (categories.equipment >= 0 &&
      (!ro::Hook(host, &SpriteLayerRenderer::QueueQuad, &WeaponHook::QueueDetour, queueQuad, kName) ||
       !ro::HookVirtual<&CEZ2STREffect::Render>(host, &HatHook::RenderDetour, renderHat, kName)))
    return false;
  return ro::HookVirtual<&CRagEffect::Render>(host, &EffectHook::RenderDetour, renderEffect, kName) &&
         ro::HookVirtual<&CEffectPrim::Render>(host, &PrimHook::RenderDetour, renderPrim, kName) &&
         ro::HookVirtual<&CHealEffect::Render>(host, &HealHook::RenderDetour, renderHeal, kName);
}

// Draw state is restored on return. The host removes the hooks.
RO_PLUGIN_EXPORT void RoPlugin_Shutdown(const RoHostApi*) {}
