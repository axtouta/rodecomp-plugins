// Self, Party, Guild and Others scale selected player effects in CRagEffect::Render
// (animation layers), CEffectPrim::Render (every primitive an effect launches) and
// CHealEffect::Render (the heals CEffectMgr spawns, which are not CRagEffects).
// ReduceFlash softens additive animation layers. Adaptive uses the renderer's FPS and
// TargetFPS to lower non-self intensity in every path without dropping draws.
#include "RoPlugin.h"
#include "DrawState.h"
#include "Client/Session/Session.h"
#include "Client/Mode/CGameMode.h"
#include "Client/Mode/ModeMgr.h"
#include "Contents/Actors/Pc.h"
#include "Contents/Effects/Core/RagEffect.h"
#include "Contents/Effects/Primitives/EffectPrim.h"
#include "Contents/Effects/Particles/Particle.h"
#include "Contents/Effects/Skills/HealEffect.h"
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
bool reduceFlash, adaptive;
int target;
decltype(&CRagEffect::Render) renderEffect;
decltype(&CEffectPrim::Render) renderPrim;
decltype(&CHealEffect::Render) renderHeal;

bool inGuild(unsigned aid) {
  for (const auto& member : g_guildInfo.m_members)
    if (static_cast<unsigned>(member.accountId) == aid)
      return true;
  return false;
}

int percent(const CRenderObject* actor) {
  if (!g_session.m_aid || !actor || actor->render.isCharacter != 1 || !actor->render.accountId)
    return 100;
  const unsigned aid = actor->render.accountId;
  if (aid == g_session.m_aid)
    return opacity.self;
  auto resolve = [](unsigned id, const smart::Settings& levels) {
    const bool party = g_session.IsPartyMember(id, true) != 0;
    const bool guild = !party && levels.guild != levels.other && inGuild(id);
    return levels.forActor(false, party, guild);
  };
  if (!g_renderer)
    return resolve(aid, opacity);
  return cache.get(g_renderer, g_renderer->frame, g_session.m_aid, aid, opacity, adaptive, target,
                   [] { return static_cast<int>(g_renderer->FPS()); }, resolve);
}

int percent(const CRagEffect* fx) {
  if (!fx || fx->forceRender || fx->visibilityFlags || !smart::allowed(fx->type, categories))
    return 100;
  return percent(fx->parent);
}

// GraphicsCore owns RenderAniClip. Change only the active layers for the duration
// of the enclosing Render call, preserving the original visibility checks.
struct LayerColors {
  struct Saved {
    EZeffectTransform* layer;
    float r, g, b, a;
  };
  Saved saved[std::extent_v<decltype(CRagEffect::transforms)>];
  int count = 0;

  void dim(EZeffectTransform& t, int p) {
    if (!(t.crA >= 1 && t.crA <= 255))
      return;
    const bool additive = t.srcalpha == 2 && t.destalpha == 2;
    // The scene has no destination alpha, so DESTALPHA (7) adds like ONE.
    const bool alpha = t.srcalpha == 5 && (t.destalpha == 2 || t.destalpha == 6 || t.destalpha == 7);
    if (!additive && !alpha)
      return;
    saved[count++] = {&t, t.crR, t.crG, t.crB, t.crA};
    // ONE/ONE ignores source alpha. SRCALPHA uses the layer's opacity.
    float factor = additive ? p / 100.f : 1.f;
    if (alpha)
      t.crA = std::max(1.f, std::floor(t.crA * p / 100.f + 0.5f));
    if (reduceFlash && t.destalpha != 6)
      factor *= 0.75f;
    t.crR *= factor;
    t.crG *= factor;
    t.crB *= factor;
  }
  ~LayerColors() {
    for (int i = 0; i < count; ++i) {
      auto& s = saved[i];
      s.layer->crR = s.r;
      s.layer->crG = s.g;
      s.layer->crB = s.b;
      s.layer->crA = s.a;
    }
  }
};

struct EffectHook : CRagEffect {
  void RenderDetour(int arg) {
    LayerColors colors;
    const int p = percent(this);
    if (p < 100 && resourceData && resourceData->clipCount <= static_cast<int>(std::size(transforms))) {
      for (int i = 1; i < resourceData->clipCount; ++i)
        if (layerDrawn[i])
          colors.dim(transforms[i], p);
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
    const int p = percent(this);
    if (p < 100) {
      auto* owner = ownerOf(render.accountId);
      const bool red = r == 255 && g == 5 && b == 5;
      const bool blue = r == 5 && g == 5 && b == 255;
      if (owner == static_cast<CRenderObject*>(this) && (red || blue) && !(red && owner->HasId(EF_EARTHSHAKER_BODY))) {
        for (auto* fx : owner->effectList) {
          if (fx && fx->type == (red ? EF_REDLIGHTBODY : EF_BLUELIGHTBODY) &&
              fx->parent == owner && !fx->forceRender && !fx->visibilityFlags) {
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
      const int p = percent(owner);
      if (p < 100) {
        for (auto* fx : owner->effectList) {
          if (!fx || fx->parent != owner || fx->forceRender || fx->visibilityFlags)
            continue;
          if (fx->type == EF_MAKEBLUR || fx->type == EF_BUNSINJYUTSU || fx->type == EF_BUNSINJYUTSU2) {
            struct Restore {
              std::uint32_t& color;
              std::uint32_t saved;
              ~Restore() { color = saved; }
            } restore{render.color, render.color};
            render.color = smart::scale(render.color, p);
            return (this->*renderBlur)(arg);
          }
        }
      }
    }
    (this->*renderBlur)(arg);
  }
};

struct HealHook : CHealEffect {
  void RenderDetour() {
    const int p = forceRender || !smart::allowed(id, categories) ? 100 : percent(FindRenderObject(actor));
    if (p >= 100)
      return (this->*renderHeal)();
    smart::HealColors colors(columnParticles, coneParticles, sparkParticles, p);
    (this->*renderHeal)();
  }
};
} // namespace
RO_PLUGIN_EXPORT bool RoPlugin_Init(const RoHostApi* host) {
  if (!host || host->version < 6)
    return false;
  cache = {};
  auto setting = [&](const char* key) { return smart::limit(static_cast<int>(host->SettingInt(kName, key))); };
  opacity = {setting("Self"), setting("Party"), setting("Guild"), setting("Others")};
  auto enabled = [&](const char* key) { return host->SettingBool(kName, key) != 0; };
  categories = {enabled("DimHits"), enabled("DimHealing"), enabled("DimBuffs"), enabled("DimLevelUp"),
                enabled("DimAuras"), enabled("DimCrafting"), enabled("DimDebuffs"),
                enabled("DimTints"), enabled("DimAfterimages")};
  reduceFlash = host->SettingBool(kName, "ReduceFlash");
  adaptive = host->SettingBool(kName, "Adaptive");
  target = static_cast<int>(host->SettingInt(kName, "TargetFPS"));
  const bool full = opacity.self == 100 && opacity.party == 100 && opacity.guild == 100 && opacity.other == 100;
  if (!categories.any() || (!adaptive && full)) {
    host->Log("%s: no effects to dim, no hooks needed", kName);
    return true;
  }
  host->Log("%s: self %d party %d guild %d others %d adaptive %d target %d soften %d", kName, opacity.self,
            opacity.party, opacity.guild, opacity.other, adaptive, target, reduceFlash);
  if (categories.tints && !ro::Hook(host, &CRenderObject::DrawTintedQuad, &TintHook::DrawTintDetour, drawTint, kName))
    return false;
  if (categories.afterimages && !ro::HookVirtual<&CBlurPC::Render>(host, &BlurHook::RenderDetour, renderBlur, kName))
    return false;
  return ro::HookVirtual<&CRagEffect::Render>(host, &EffectHook::RenderDetour, renderEffect, kName) &&
         ro::HookVirtual<&CEffectPrim::Render>(host, &PrimHook::RenderDetour, renderPrim, kName) &&
         ro::HookVirtual<&CHealEffect::Render>(host, &HealHook::RenderDetour, renderHeal, kName);
}

// Draw state is restored on return. The host removes the hooks.
RO_PLUGIN_EXPORT void RoPlugin_Shutdown(const RoHostApi*) {}
