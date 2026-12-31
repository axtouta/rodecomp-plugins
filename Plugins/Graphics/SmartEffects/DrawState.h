#pragma once
#include "Policy.h"
#include "Contents/Effects/Core/EffectPrimId.h"
#include <algorithm>
#include <iterator>
#include <vector>

namespace smart {
// These four renderers read opacity from specific height entries. Other entries
// carry angles, offsets and texture selectors and must survive the draw unchanged.
struct AuraColors {
  struct Saved { float* field; float value; };
  Saved saved[4 * 10];
  int count = 0;

  template<class Slot>
  AuraColors(Slot (&slots)[4], int primitive, int percent) {
    int first, last, step = 1;
    switch (primitive) {
    case PP_GUMGANG:
    case PP_DOUBLEGUMGANG:
      first = 1;
      last = 13;
      step = 4;
      break;
    case PP_HALO_LAYERS:
      first = 1;
      last = 10;
      break;
    case PP_SOULPARTICLE:
      first = 12;
      last = 14;
      break;
    default:
      return;
    }
    for (auto& slot : slots) {
      if (slot.life != 1)
        continue;
      for (int i = first; i <= last; i += step) {
        float& field = slot.height[i];
        // RenderDoubleGumGang caps alpha before submitting the rectangle.
        float alpha = primitive == PP_DOUBLEGUMGANG ? std::min(field, float(slot.process)) : field;
        if (!(alpha >= 1.f && alpha <= 255.f))
          continue;
        saved[count++] = {&field, field};
        field = float(std::max(1, (int(alpha) * percent + 50) / 100));
      }
    }
  }
  AuraColors(const AuraColors&) = delete;
  AuraColors& operator=(const AuraColors&) = delete;
  ~AuraColors() {
    while (count) {
      const auto& item = saved[--count];
      *item.field = item.value;
    }
  }
};

// One time-based sample per rendered frame, independent of the number of actors.
struct SmoothRate {
  float rate = 0;
  unsigned last = 0;
  int sample(int fps, unsigned now, bool smooth) {
    const unsigned elapsed = now - last;
    last = now;
    if (!smooth || fps <= 0 || rate <= 0 || elapsed > 1000)
      rate = float(fps);
    else
      rate += (fps - rate) * (float(elapsed) / (400.f + elapsed));
    return int(rate + 0.5f);
  }
};

// Direct mapping bounds the cost in crowded scenes. A collision only repeats
// the roster lookup. No actor, roster or particle pointers survive a frame.
struct FrameOpacity {
  struct Entry {
    unsigned aid;
    int value;
  };
  Entry entries[256]{};
  const void* renderer = nullptr;
  unsigned frame = 0, self = 0;
  Settings effective;
  SmoothRate filter;

  template<class FPS, class Resolve>
  int get(const void* device, unsigned tick, unsigned player, unsigned aid, const Settings& settings,
          bool adaptive, int target, FPS fps, Resolve resolve, bool distance, bool smooth, unsigned now = 0) {
    if (device != renderer || tick != frame || player != self) {
      if (device != renderer || player != self) filter = {};
      renderer = device;
      frame = tick;
      self = player;
      std::fill_n(entries, std::size(entries), Entry{});
      effective = settings;
      if (adaptive) {
        const int rate = filter.sample(fps(), now, smooth);
        effective.party = adapt(settings.party, rate, target);
        effective.guild = adapt(settings.guild, rate, target);
        effective.other = adapt(settings.other, rate, target);
      }
    }
    if (!distance && effective.party == effective.other && effective.guild == effective.other)
      return effective.other;
    auto& entry = entries[aid % std::size(entries)];
    if (entry.aid != aid)
      entry = {aid, resolve(aid, effective)};
    return entry.value;
  }
};

// Each draw owns its snapshot, including nested draws. Allocate overflow
// storage before touching particles so allocation failure cannot leave a tint.
struct ParticleColors {
  struct Saved { int* alpha; int value; };
  Saved local[128];
  std::vector<Saved> overflow;
  Saved* saved = local;
  std::size_t count = 0;

  template<class List, class... More>
  ParticleColors(int p, const List& first, const More&... rest) {
    const auto size = (first.size() + ... + rest.size());
    if (size > std::size(local)) {
      overflow.resize(size);
      saved = overflow.data();
    }
    for (auto* list : {&first, &rest...})
      for (auto* particle : *list) {
        if (!particle) continue;
        int& alpha = particle->alpha;
        if (alpha > 0) {
          saved[count++] = {&alpha, alpha};
          alpha = std::max(1, (alpha * p + 50) / 100);
        }
      }
  }
  ParticleColors(const ParticleColors&) = delete;
  ParticleColors& operator=(const ParticleColors&) = delete;
  ~ParticleColors() {
    while (count) {
      const auto& item = saved[--count];
      *item.alpha = item.value;
    }
  }
};
} // namespace smart
