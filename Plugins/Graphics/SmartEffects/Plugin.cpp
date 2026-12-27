// Self, Party, Guild and Others scale selected player effects in CRagEffect::Render,
// CEffectPrim::Render2DPrimitive and DrawEffectPrimitive15. ReduceFlash softens
// additive layers in Render. Adaptive uses the renderer's FPS and TargetFPS
// to lower non-self intensity in all three paths without dropping draws.
#include "RoPlugin.h"
#include "Policy.h"
#include "Client/Session/Session.h"
#include "Contents/Effects/Core/RagEffect.h"
#include "Contents/Effects/Primitives/EffectPrim.h"
#include "Contents/Guild/GuildInfo.h"
#include "Render/Renderer.h"
#include "Resource/Effects/EZeffectResource.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <type_traits>

namespace {
constexpr char kName[] = "SmartEffects";
smart::Settings opacity;
bool reduceFlash, adaptive;
int target;
decltype(&CRagEffect::Render) renderEffect;
decltype(&CEffectPrim::Render2DPrimitive) draw2D;
decltype(&CEffectPrim::DrawEffectPrimitive15) draw3D;

bool inGuild(unsigned aid) {
  for (const auto& member : g_guildInfo.m_members)
    if (static_cast<unsigned>(member.accountId) == aid)
      return true;
  return false;
}

int percent(const CRagEffect* fx) {
  if (!fx || !g_session.m_aid || fx->forceRender || fx->visibilityFlags || !smart::allowed(fx->type))
    return 100;
  const auto* actor = fx->parent;
  if (!actor || actor->render.isCharacter != 1 || !actor->render.accountId)
    return 100;
  const unsigned aid = actor->render.accountId;
  if (aid == g_session.m_aid)
    return opacity.self;
  const bool party = g_session.IsPartyMember(aid, true) != 0;
  const bool guild = !party && opacity.guild != opacity.other && inGuild(aid);
  const int base = opacity.forActor(false, party, guild);
  return adaptive && g_renderer ? smart::adapt(base, static_cast<int>(g_renderer->FPS()), target) : base;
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
    const bool alpha = t.srcalpha == 5 && (t.destalpha == 2 || t.destalpha == 6);
    if (!additive && !alpha)
      return;
    saved[count++] = {&t, t.crR, t.crG, t.crB, t.crA};
    // ONE/ONE ignores source alpha. SRCALPHA uses the layer's opacity.
    float factor = additive ? p / 100.f : 1.f;
    if (alpha)
      t.crA = std::max(1.f, std::floor(t.crA * p / 100.f + 0.5f));
    if (reduceFlash && t.destalpha == 2)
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
struct Tint {
  std::uint32_t& color;
  std::uint32_t old;
  Tint(std::uint32_t& c, int p) : color(c), old(c) {
    if (p != 100)
      color = smart::scale(c, p);
  }
  ~Tint() { color = old; }
};
struct PrimHook : CEffectPrim {
  void sprite() {
    Tint tint(state.argb, percent(state.master));
    (this->*draw2D)();
  }
  void texture(matrix& view) {
    Tint tint(state.argb, percent(state.master));
    (this->*draw3D)(view);
  }
};
} // namespace
RO_PLUGIN_EXPORT bool RoPlugin_Init(const RoHostApi* host) {
  if (!host || host->version < 6)
    return false;
  auto setting = [&](const char* key) { return smart::limit(static_cast<int>(host->SettingInt(kName, key))); };
  opacity = {setting("Self"), setting("Party"), setting("Guild"), setting("Others")};
  reduceFlash = host->SettingBool(kName, "ReduceFlash");
  adaptive = host->SettingBool(kName, "Adaptive");
  target = static_cast<int>(host->SettingInt(kName, "TargetFPS"));
  if (!adaptive && opacity.self == 100 && opacity.party == 100 && opacity.guild == 100 && opacity.other == 100) {
    host->Log("%s: all opacity levels at 100, no hooks needed", kName);
    return true;
  }
  host->Log("%s: self %d party %d guild %d others %d adaptive %d target %d soften %d", kName, opacity.self,
            opacity.party, opacity.guild, opacity.other, adaptive, target, reduceFlash);
  return ro::HookVirtual<&CRagEffect::Render>(host, &EffectHook::RenderDetour, renderEffect, kName) &&
         ro::Hook(host, &CEffectPrim::Render2DPrimitive, &PrimHook::sprite, draw2D, kName) &&
         ro::Hook(host, &CEffectPrim::DrawEffectPrimitive15, &PrimHook::texture, draw3D, kName);
}

// Draw state is restored on return. The host removes all three hooks.
RO_PLUGIN_EXPORT void RoPlugin_Shutdown(const RoHostApi*) {}
