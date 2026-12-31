// Performance previews.
//
// Live scenes: each makes the game do, many times over, the work its plugin saves, through the game's own paths (actor
// entries, CAbleToMakeEffect::LaunchEffect, CGameMode::SpawnCorpse, its windows), so that the frame rate in the picture's corner
// (FpsCounter) shows the gain. Nothing depends on chance: both sides of the comparison draw the same.
//
// Benchmark authoring (scripts/performance_previews.py) sets RO_PREVIEW_BENCH_OUT to an absolute JSON path. Then
// PerformanceTiming removes the preview frame cap and PerformanceDemo alternates "/optimize off" and "/optimize on"
// through the chat command path (CSession::GetTalkType, MM_PROCESS_TALK_TYPE) in paired windows of the same scene,
// recording main-thread CPU cycles and wall time per frame. Cycles exclude sleeps, so the frame sleep that
// "/optimize off" gives back does not count. The file is written once every window completed; nothing otherwise.
#include "PerformanceDemo.h"
#include "CameraDemo.h"
#include "Combat.h"
#include "RoPlugin.h"

#include "Client/Input/Mouse.h"
#include "Client/Mode/CGameMode.h"
#include "Client/Mode/GameModeEnums.h"
#include "Client/Mode/ModeMessage.h"
#include "Client/Session/Session.h"
#include "Contents/Actors/ActorEnums.h"
#include "Contents/Actors/EffectActors.h"
#include "Contents/Actors/GameActor.h"
#include "Contents/Actors/Pc.h"
#include "Contents/Camera/Camera.h"
#include "Contents/Configuration/ServiceOptions.h"
#include "Contents/Effects/Core/EffectActor.h"
#include "Contents/Effects/Core/EffectTypes.h"
#include "Contents/Effects/Core/RagEffect.h"
#include "Contents/Jobs/JobId.h"
#include "Contents/Skills/SkillId.h"
#include "Contents/Skills/SkillInfo.h"
#include "Contents/World/World.h"
#include "Network/Packets/NoticeEnums.h"
#include "Render/Renderer.h"
#include "Contents/World/WorldModelView.h"
#include "Resource/Sprites/ActionResource.h"
#include "Resource/Sprites/SpriteResource.h"
#include "Resource/World/TerrainResource.h"
#include "UI/GameSettings/TalkType.h"
#include "UI/Shortcuts/UIShortCutWnd.h"
#include "UI/Window/UIEnums.h"
#include "UI/Window/UIWindowMgr.h"
#include "UI/Window/WindowId.h"
#include "Utility/Math/Vector3d.h"

#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <windows.h>
#include <timeapi.h>

namespace {
  constexpr unsigned kMonsterGid = 0x7f000001;  // Combat.cpp's room monster
  constexpr unsigned kWarmupMs = 4000, kWindowMs = 2000, kSettleMs = 300, kPairs = 6;
  constexpr unsigned kWindows = kPairs * 2;

  bool Is(const char* plugin, const char* name) { return std::strcmp(plugin, name) == 0; }

  // ---- Benchmark authoring ----
  wchar_t g_output[MAX_PATH];
  bool g_bench;
  LARGE_INTEGER g_frequency;

  struct Window {
    bool optimized;
    unsigned frames;
    unsigned long long cycles, ticks;
  } g_windows[kWindows];
  unsigned g_window;
  bool g_done, g_sampling;
  unsigned long long g_lastCycles;
  LONGLONG g_lastTick;

  // Pairs alternate their order (off/on, on/off, ...) so a slow drift weighs on both arms alike.
  bool Optimized(unsigned window) { return ((window / 2) & 1) ? !(window & 1) : (window & 1) != 0; }

  void Optimize(CGameMode* mode, bool on) {
    char off[] = "/optimize off", onText[] = "/optimize on";
    char* text = on ? onText : off;
    std::string parts[3];
    int talkType = 0;
    g_session.GetTalkType(text, &talkType, parts);
    mode->SendMsg(MM_PROCESS_TALK_TYPE, talkType, reinterpret_cast<int>(parts), 0, 0);
  }

  void Write(const char* plugin, const RoHostApi* host) {
    std::string json = "{\"plugin\":\"";
    json += plugin;
    char line[192];
    std::snprintf(line, sizeof(line), "\",\"frequency\":%lld,\"window_ms\":%u,\"settle_ms\":%u,\"windows\":[",
                  g_frequency.QuadPart, kWindowMs, kSettleMs);
    json += line;
    for (unsigned i = 0; i < kWindows; ++i) {
      const Window& w = g_windows[i];
      std::snprintf(line, sizeof(line), "%s{\"optimized\":%s,\"frames\":%u,\"cycles\":%llu,\"ticks\":%llu}",
                    i ? "," : "", w.optimized ? "true" : "false", w.frames, w.cycles, w.ticks);
      json += line;
    }
    json += "]}\n";
    // Write beside the target, then rename: the authoring script only ever sees a complete file.
    std::wstring temporary = std::wstring(g_output) + L".part";
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    const bool ok = file != INVALID_HANDLE_VALUE &&
                    WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) &&
                    written == json.size();
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (ok && MoveFileExW(temporary.c_str(), g_output, 0)) {
      host->Log("PreviewScene: %s benchmark, %u paired windows written", plugin, kWindows);
    } else {
      DeleteFileW(temporary.c_str());
      host->Log("PreviewScene: %s benchmark could not be written (error %lu)", plugin, GetLastError());
    }
  }

  void Bench(CGameMode* mode, const char* plugin, unsigned elapsed, const RoHostApi* host) {
    if (g_done || !mode->scene || !mode->scene->player) return;
    static unsigned nextEffect;
    // The same workload in every window: the BenchmarkScene crowd copies this monster, and an effect every second.
    if (!mode->scene->GetGameActorByAID(kMonsterGid)) preview::Spawn(*mode, 1002, 22, 20);
    if (elapsed >= nextEffect) {
      static_cast<CAbleToMakeEffect*>(mode->scene->player)->LaunchEffect(EF_MAGNUMBREAK, vector3d{0.0f, 0.0f, 0.0f}, 0.0f);
      nextEffect = elapsed + 1000;
    }
    ULONG64 cycles = 0;
    QueryThreadCycleTime(GetCurrentThread(), &cycles);
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    if (elapsed < kWarmupMs) {
      if (!g_window && !g_sampling) {
        Optimize(mode, Optimized(0));
        g_windows[0].optimized = Optimized(0);
        g_sampling = true;
      }
      g_lastCycles = cycles;
      g_lastTick = tick.QuadPart;
      return;
    }
    const unsigned at = elapsed - kWarmupMs;
    const unsigned window = at / kWindowMs;
    if (window != g_window) {
      if (window >= kWindows) {
        g_done = true;
        Optimize(mode, true);
        Write(plugin, host);
        return;
      }
      g_window = window;
      g_windows[window].optimized = Optimized(window);
      Optimize(mode, g_windows[window].optimized);
    } else if (at % kWindowMs >= kSettleMs) {
      Window& w = g_windows[window];
      ++w.frames;
      w.cycles += cycles - g_lastCycles;
      w.ticks += static_cast<unsigned long long>(tick.QuadPart - g_lastTick);
    }
    g_lastCycles = cycles;
    g_lastTick = tick.QuadPart;
  }

  // ---- Live scenes ----
  constexpr unsigned kCrowdGid = 0x7f001000;  // up to 1156 actors
  constexpr int kFirstCell = 3, kSide = 34;   // the room's cells, walls excluded

  unsigned g_next, g_step, g_elapsed;
  bool g_fixedEffects;

  // These effects throw their sparks and rays at random while they run, and the clients of a comparison draw different
  // numbers of frames: each effect gets numbers of its own, from who has it and how far it is.
  bool (CRagEffect::*g_effectProcess)();
  struct FixedEffect : CRagEffect {
    bool ProcessDetour() {
      if (g_fixedEffects && this->parent)
        std::srand(this->parent->render.accountId * 2654435761u + static_cast<unsigned>(this->stateCnt) * 40503u + g_step);
      return (this->*g_effectProcess)();
    }
  };
  bool g_effectSound, g_silenced, g_skills;

  // Called on every frame: the manager sends the scene's own view around the time the demo starts.
  void Frame(unsigned rotation, unsigned distance, unsigned tilt, bool hud = false) {
    if (preview::UserHasView()) return;
    using SetView = bool (*)(unsigned, unsigned, unsigned, bool);
    const HMODULE scene = GetModuleHandleA("BenchmarkScene.dll");
    const auto view = scene ? reinterpret_cast<SetView>(GetProcAddress(scene, "BenchmarkScene_ViewV1")) : nullptr;
    if (view) view(rotation, distance, tilt, hud);
  }

  // Hundreds of effects at once are one loud noise, and mixing them is not what a scene compares.
  void Silence() {
    if (g_silenced) return;
    g_silenced = true;
    g_effectSound = ServiceOptions::Get(TT_EFFECT_SOUND_ON_OFF);
    ServiceOptions::Set(TT_EFFECT_SOUND_ON_OFF, false);
  }

  void Stand(CGameMode& game, unsigned index, int x, int y, bool player) {
    const unsigned aid = kCrowdGid + index;
    const unsigned char posDir[] = {static_cast<unsigned char>(x >> 2), static_cast<unsigned char>(((x & 3) << 6) | (y >> 4)),
                                    static_cast<unsigned char>(((y & 15) << 4) | (index % 8))};
    if (player) {
      static constexpr short kJobs[] = {JT_KNIGHT, JT_PRIEST, JT_WIZARD, JT_HUNTER};
      static constexpr short kGarments[] = {1, 2, 3, 12};  // wings and bags with a sprite for each of these jobs
      const short job = kJobs[index % std::size(kJobs)];
      game.SpawnStandingActor(PC_TYPE, aid, aid, 150, 0, 0, 0, job, static_cast<short>(1 + index % 12), 0, 0, 0, 0, 0, 0, 0,
                           kGarments[index / std::size(kJobs) % std::size(kGarments)], 0, 0, 0, 0, 0, 1, posDir, 5, 5, PCSTATE_STAND, 1, 0,
                           -1, -1, 0, "", job);
    } else {
      static constexpr short kJobs[] = {1002, 1031, 1113, 1063, 1049};  // Poring, Poporing, Drops, Lunatic, Picky
      game.SpawnStandingActor(NPC_MOB_TYPE, aid, 0, 200, 0, 0, 0, kJobs[index % std::size(kJobs)], 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                           0, posDir, 1, 1, PCSTATE_STAND, 1, 0, -1, -1, 0, "", 0);
    }
  }

  // `count` actors in a square around the player's cell, `gap` cells apart.
  void Crowd(CGameMode& game, int count, int gap, bool players) {
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count))));
    for (int i = 0; i < count; ++i) {
      const int x = 20 + (i % side - side / 2) * gap, y = 20 + (i / side - side / 2) * gap;
      if (x < kFirstCell || y < kFirstCell || x >= kFirstCell + kSide || y >= kFirstCell + kSide || (x == 20 && y == 20)) continue;
      Stand(game, static_cast<unsigned>(i), x, y, players);
    }
    // Their idle motion runs from the scene's start, whenever this client got here.
    for (CGameActor* actor : game.scene->actors)
      if (actor && actor->render.accountId - kCrowdGid < 0x1000) actor->render.motionStartTime = timeGetTime() - g_elapsed;
  }

  template <class Launch>
  void ForCrowd(CWorld& world, Launch launch) {
    unsigned i = 0;
    for (CGameActor* actor : world.actors)
      if (actor && actor->render.accountId - kCrowdGid < 0x1000) launch(*actor, i++);
  }

  void LaunchOn(CGameActor& actor, int effect) { actor.LaunchEffect(effect, vector3d{0.0f, 0.0f, 0.0f}, 0.0f); }

  // The mouse rests on a point of the picture, where the game then finds the ground or an actor.
  void Point(int x, int y) {
    if (preview::UserInControl()) return;
    g_mouse.active = 1;
    g_mouse.pendingX = x;
    g_mouse.pendingY = y;
  }

  // ---- windows ----
  void Place(UIWindow* window, int x, int y) {
    if (!window) return;
    window->Show(1);
    window->Move(x, y);
  }

  // A full skill tree, for the skill window and the shortcut bars.
  void Learn() {
    if (g_skills) return;
    g_skills = true;
    g_session.m_skillBundle.ClearTree();
    for (int i = 0; i < 36; ++i) {
      CSkillInfo skill;
      skill.id = SM_SWORD + i;
      skill.type = SKILLTYPE_TOME;
      skill.level = skill.maxLevel = 10;
      skill.spCost = skill.upgradable = skill.range = skill.canPlanLevel = 0;
      skill.treePosition = i;
      skill.name = CSkillInfo::IdName(skill.id);
      g_session.m_skillBundle.AddTreeSkill(0, skill);
      g_session.m_skillBundle.Add(skill);
      const NormalItemSlot slot{1, static_cast<std::uint32_t>(skill.id), 10};
      g_session.m_shortcutSlots[i] = slot;
      if (i < static_cast<int>(std::size(g_session.m_normalItemSlots))) g_session.m_normalItemSlots[i] = slot;
    }
  }

  void SkillWindows() {
    Learn();
    Place(g_windowMgr.EnsureWindow(WID_SKILLLISTWND), 20, 60);
    Place(g_windowMgr.EnsureWindow(WID_EQUIPWND), g_renderer->viewport.width - 330, 60);
  }

  void ShortcutBars() {
    Learn();
    if (auto* bar = static_cast<UIShortCutWnd*>(g_windowMgr.EnsureWindow(WID_SHORTCUTWND))) {
      bar->m_grid.rows = 4;
      bar->SendMsg(nullptr, UM_RESIZE, 0, 0, 0, 0);
      bar->SendMsg(nullptr, UM_REFRESHITEM, 0, 0, 0, 0);
      Place(bar, (g_renderer->viewport.width - bar->geometry.width) / 2, 70);
    }
    Place(g_windowMgr.EnsureWindow(WID_QUIKSLOTWND), g_renderer->viewport.width / 2 - 32, 260);
  }

  // Someone with every line a name can have, under the mouse.
  constexpr unsigned kNamed = kCrowdGid + 0x800;
  void Named(CGameMode& game) {
    if (!g_step) {
      Stand(game, kNamed - kCrowdGid, 20, 16, true);
      game.nameCard.Set(kNamed, "Sir Reginald of Prontera", "The Expedition", "Prontera Scouts", "Quartermaster", "", "", 0);
    }
    if (const CGameActor* actor = game.scene->GetGameActorByAID(kNamed))
      Point(actor->render.screenX, actor->render.screenY - static_cast<int>(g_renderer->viewport.uiScaleY * 20));
  }

  void Corpses(CGameMode& game) {
    CWorld& world = *game.scene;
    const CGameActor* source = world.GetGameActorByAID(kMonsterGid);
    if (!source || !source->render.sprite || !source->render.action) return;
    const char* sprite = source->render.sprite->GetName();
    const char* action = source->render.action->GetName();
    const vector3d& centre = world.player->placement.position;
    const float cell = static_cast<float>(world.terrain->cellSize);
    constexpr int kRow = 24;
    for (int i = 0; i < kRow * kRow; ++i) {
      const float x = centre.x + (static_cast<float>(i % kRow) - kRow / 2.0f + 0.5f) * cell * 1.1f;
      const float z = centre.z + (static_cast<float>(i / kRow) - kRow / 2.0f + 0.5f) * cell * 1.1f;
      game.SpawnCorpse(x, world.terrain->Height(x, z), z, action, sprite, MONSTER_SPRITE_ACTION_DEAD, 0, static_cast<float>(i * 45 % 360));
    }
  }

  // The next event of a plugin's scene; returns the time until the one after it. 0: on the next frame.
  constexpr unsigned kDone = UINT_MAX;
  unsigned Event(CGameMode& game, const char* plugin) {
    CWorld& world = *game.scene;
    CPlayer& player = *world.player;

    if (Is(plugin, "FixCameraShakeFps")) {
      preview::Quake(game, 3000);
      return 3000;
    }
    if (Is(plugin, "ActorInstances")) {
      Crowd(game, 625, 1, true);
      return kDone;
    }
    if (Is(plugin, "ActorLookup") || Is(plugin, "ResourceNameCache") || Is(plugin, "SimulationClock")) {
      Crowd(game, 1156, 1, false);
      return kDone;
    }
    if (Is(plugin, "AdaptiveCorpses")) {
      if (!g_step) {
        preview::Spawn(game, 1002, 22, 20);
        return 300;
      }
      Corpses(game);
      return 1500;
    }
    if (Is(plugin, "BatchedCastingCircles")) {
      Silence();
      static constexpr int kCircles[] = {EF_BEGINSPELL2, EF_BEGINSPELL3, EF_BEGINSPELL4, EF_BEGINSPELL5, EF_BEGINSPELL6, EF_BEGINSPELL7};
      // One circle per caster, apart from each other: they are drawn as light, and piled up they turn white.
      if (!g_step) {
        Crowd(game, 49, 5, false);
        return 100;
      }
      ForCrowd(world, [](CGameActor& actor, unsigned i) { LaunchOn(actor, kCircles[i % std::size(kCircles)]); });
      return 1000;
    }
    if (Is(plugin, "EffectParticlePool")) {
      Silence();
      if (!g_step) {
        Crowd(game, 100, 2, false);
        return 100;
      }
      ForCrowd(world, [](CGameActor& actor, unsigned) { LaunchOn(actor, EF_SUMMONSLAVE); });
      return 500;
    }
    if (Is(plugin, "ParticleRenderer")) {
      // Close to the player, inside a crowd of casters: most of their circles are off screen, triangle by triangle, and
      // the player has the sparks it can thin out.
      Silence();
      if (!g_step) {
        Crowd(game, 49, 5, false);
        return 100;
      }
      ForCrowd(world, [](CGameActor& actor, unsigned) { LaunchOn(actor, EF_BEGINSPELL3); });
      LaunchOn(player, g_step & 1 ? EF_DETOXICATION : EF_BLESSING);
      return 1000;
    }
    if (Is(plugin, "FixNameBalloonFps")) {
      Named(game);
      return 0;
    }
    if (Is(plugin, "FixShortcutWindowFps") || Is(plugin, "UiDrawCache")) {
      // The game paints the bars again on every frame, the same picture each time.
      ShortcutBars();
      return kDone;
    }
    if (Is(plugin, "FixSkillWindowFps") || Is(plugin, "TextWidthCache")) {
      SkillWindows();
      return kDone;
    }
    return kDone;  // the room alone: what the plugin changes is a cost of every frame
  }

  struct View {
    const char* plugin;
    unsigned rotation, distance, tilt;
    bool hud;
  };
  constexpr View kViews[] = {
    {"FixCameraShakeFps", 45, 130, 25, false},   {"AdaptiveCorpses", 45, 300, 45, false},
    {"ActorInstances", 45, 360, 40, false},      {"ActorLookup", 45, 360, 40, false},
    {"ResourceNameCache", 45, 360, 40, false},
    {"SimulationClock", 45, 360, 40, false},     {"BatchedCastingCircles", 45, 360, 40, false},
    {"EffectParticlePool", 45, 360, 40, false},  {"ParticleRenderer", 45, 130, 24, false},
    {"FixNameBalloonFps", 45, 200, 30, true},    {"TextWidthCache", 45, 200, 30, true},
    {"FixShortcutWindowFps", 45, 200, 30, true},
    {"FixSkillWindowFps", 45, 200, 30, true},    {"UiDrawCache", 45, 200, 30, true},
  };
}

namespace preview {
  void StartPerformanceDemo() {
    g_next = g_step = 0;
    g_fixedEffects = false;
    if (std::exchange(g_silenced, false)) ServiceOptions::Set(TT_EFFECT_SOUND_ON_OFF, g_effectSound);
    if (std::exchange(g_skills, false)) {
      g_session.m_skillBundle.ClearTree();
      for (int i = 0; i < 36; ++i) g_session.m_skillBundle.Remove(SM_SWORD + i);
      for (NormalItemSlot& slot : g_session.m_shortcutSlots) slot = {};
      for (NormalItemSlot& slot : g_session.m_normalItemSlots) slot = {};
    }
  }

  bool InitPerformanceTiming(const RoHostApi* host) {
    QueryPerformanceFrequency(&g_frequency);
    const DWORD length = GetEnvironmentVariableW(L"RO_PREVIEW_BENCH_OUT", g_output, MAX_PATH);
    if (!ro::HookVirtual<&CRagEffect::OnProcess>(host, &FixedEffect::ProcessDetour, g_effectProcess, "PreviewScene")) return false;
    if (!length) return true;
    const bool absolute = length < MAX_PATH - 5 && g_output[1] == L':' && (g_output[2] == L'\\' || g_output[2] == L'/');
    g_bench = absolute && GetFileAttributesW(g_output) == INVALID_FILE_ATTRIBUTES;
    host->Log(g_bench ? "PreviewScene: benchmark authoring, uncapped frames" :
                        "PreviewScene: RO_PREVIEW_BENCH_OUT must be a new absolute path; benchmark off");
    return true;
  }

  void Quake(CGameMode& game, int duration) {
    game.SendMsg(MM_QUAKE, duration, 0, 0, 0);
    float horizontal = 4.0f, distance = 1.0f, pitch = 0.8f;
    game.SendMsg(MM_SETQUAKEINFO, reinterpret_cast<int>(&horizontal), reinterpret_cast<int>(&distance), reinterpret_cast<int>(&pitch), 0);
  }

  bool PerformanceTiming() { return g_bench && !g_done; }

  void PerformanceDemo(CGameMode* mode, const char* plugin, unsigned elapsedMs, const RoHostApi* host) {
    if (!*plugin) return;
    if (g_bench) {
      Bench(mode, plugin, elapsedMs, host);
      return;
    }
    g_elapsed = elapsedMs;
    g_fixedEffects = Is(plugin, "EffectParticlePool") || Is(plugin, "ParticleRenderer");
    static unsigned last;
    if (elapsedMs < last) g_next = g_step = 0;  // the scene restarted
    last = elapsedMs;
    if (!mode->scene || !mode->scene->player || !mode->scene->terrain) return;
    if (g_mouse.x < 0) g_groundOverlaySkip = 1;  // the game leaves its cell cursor where the mouse last was
    for (const View& view : kViews)
      if (Is(plugin, view.plugin)) Frame(view.rotation, view.distance, view.tilt, view.hud);
    if (g_next == kDone || elapsedMs < g_next) return;
    // By the scene's clock, not by when this client got here: the clients with and without the plugin play the same step
    // at the same moment. What a late one missed is over by now and is left out; step 0 places everything and always runs.
    const unsigned delay = Event(*mode, plugin);
    ++g_step;
    g_next = delay == kDone ? kDone : delay ? g_next + delay : elapsedMs;
    if (delay && delay != kDone && g_step > 1 && elapsedMs >= g_next) {
      const unsigned missed = (elapsedMs - g_next) / delay + 1;
      g_step += missed;
      g_next += missed * delay;
    }
  }
}
