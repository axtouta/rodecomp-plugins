#pragma once
#include "Policy.h"
#include <algorithm>
#include <iterator>
#include <vector>

namespace smart {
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

  template<class FPS, class Resolve>
  int get(const void* device, unsigned tick, unsigned player, unsigned aid, const Settings& settings,
          bool adaptive, int target, FPS fps, Resolve resolve) {
    if (device != renderer || tick != frame || player != self) {
      renderer = device;
      frame = tick;
      self = player;
      std::fill_n(entries, std::size(entries), Entry{});
      effective = settings;
      if (adaptive) {
        const int rate = fps();
        effective.party = adapt(settings.party, rate, target);
        effective.guild = adapt(settings.guild, rate, target);
        effective.other = adapt(settings.other, rate, target);
      }
    }
    if (effective.party == effective.other && effective.guild == effective.other)
      return effective.other;
    auto& entry = entries[aid % std::size(entries)];
    if (entry.aid != aid)
      entry = {aid, resolve(aid, effective)};
    return entry.value;
  }
};

// Each draw owns its snapshot, including nested draws. Allocate overflow
// storage before touching particles so allocation failure cannot leave a tint.
struct HealColors {
  struct Saved { int* alpha; int value; };
  Saved local[128];
  std::vector<Saved> overflow;
  Saved* saved = local;
  std::size_t count = 0;

  template<class List>
  HealColors(const List& columns, const List& cones, const List& sparks, int p) {
    const auto size = columns.size() + cones.size() + sparks.size();
    if (size > std::size(local)) {
      overflow.resize(size);
      saved = overflow.data();
    }
    for (auto* list : {&columns, &cones, &sparks})
      for (auto* particle : *list) {
        int& alpha = particle->alpha;
        if (alpha > 0) {
          saved[count++] = {&alpha, alpha};
          alpha = std::max(1, (alpha * p + 50) / 100);
        }
      }
  }
  HealColors(const HealColors&) = delete;
  HealColors& operator=(const HealColors&) = delete;
  ~HealColors() {
    while (count) {
      const auto& item = saved[--count];
      *item.alpha = item.value;
    }
  }
};
} // namespace smart
