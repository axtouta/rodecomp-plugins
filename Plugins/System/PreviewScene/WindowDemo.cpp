// Window and System plugins, in the lab room: the game window's own frame photographed around the scene, a window edge
// dragged through the game's WindowProc, the resolutions a start would use, DebugTools' chat commands, and MapDebug's
// overlays and inspector.
#include "WindowDemo.h"
#include "CameraDemo.h"
#include "Card.h"
#include "ChatDemo.h"
#include "LiveInfo.h"
#include "OverlayApi.h"
#include "RoPlugin.h"
#include "../GameControl/ExtensionApi.h"

#include "Client/Application/ApplicationWindow.h"
#include "Client/Application/Launcher.h"
#include "Client/Input/Mouse.h"
#include "Client/Mode/CGameMode.h"
#include "Client/Session/Session.h"
#include "Contents/Configuration/ServiceConfiguration.h"
#include "Contents/Tables/MessageTable.h"
#include "Network/Packets/PacketLengths.h"
#include "Render/DX7/RenderSystemDX7.h"
#include "Render/Renderer.h"
#include "Resource/MSGSTRINGID.h"
#include "UI/Chat/UINewChatWnd.h"
#include "UI/Edit/UIEditCtrl.h"
#include "UI/GameSettings/GameSettingsUI.h"
#include "UI/Window/UIEnums.h"
#include "UI/Window/UIWindowMgr.h"
#include "UI/Window/WindowId.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dwmapi.h>
#include <string>
#include <vector>

namespace preview {
namespace {
  const RoHostApi* g_host;
  bool Is(const char* plugin, const char* name) { return std::strcmp(plugin, name) == 0; }
  bool Edited(const char* key) {
    char setting[96];
    const DWORD length = GetEnvironmentVariableA("RO_PREVIEW_SETTING", setting, sizeof(setting));
    return length && length < sizeof(setting) && Is(setting, key);
  }
  bool DragsEdges(const char* plugin) { return Is(plugin, "LiveResolution") && (Edited("DragResize") || Edited("DragShape")); }

  // A real graphics-page change (another resolution), then the confirmation the client asks before applying it.
  // LiveResolution's LookupMessage hook replaces the restart warning only for a change it can apply live.
  void Resolution() {
    // With no settings window open the plugin leaves the game's own text alone.
    const std::string restart = LookupMessage(MSI_GRAPHIC_SETTING_WARNING_RESTART);
    auto* settings = static_cast<CUIGameSettingsUI*>(g_windowMgr.EnsureWindow(WID_GAMESETTINGSUI));
    if (!settings || !settings->m_graphicsPage || !settings->m_graphicsPage->m_graphics) {
      g_host->Log("PreviewScene: the client did not open its settings window");
      return;
    }
    settings->m_tab->SelectIndex(3);  // Graphics
    auto& graphics = *settings->m_graphicsPage->m_graphics;
    graphics.m_pendingMode.width = graphics.m_mode.width == 1280 ? 1024 : 1280;
    graphics.m_pendingMode.height = graphics.m_mode.width == 1280 ? 768 : 720;
    char change[64];
    std::snprintf(change, sizeof(change), "%d x %d > %d x %d", graphics.m_mode.width, graphics.m_mode.height,
                  graphics.m_pendingMode.width, graphics.m_pendingMode.height);
    const char* question = LookupMessage(MSI_GRAPHIC_SETTING_WARNING_RESTART);
    LiveInfo("resolution.change", change);
    LiveInfo("resolution.apply", restart == question ? "@resolution.restart" : "@resolution.now");
    // Beside each other, or one under the other in a narrow scene, so that neither covers the other.
    constexpr int boxWidth = 380, boxHeight = 130, gap = 16;
    const int width = g_renderer->viewport.width, height = g_renderer->viewport.height;
    const bool beside = width >= settings->geometry.width + gap + boxWidth;
    g_windowMgr.AddMessageBox(question, 0, true, 0, 0, "Graphics", boxWidth, boxHeight, nullptr, false);
    auto* box = g_windowMgr.rendered.back();
    if (beside) {
      settings->Move((width - settings->geometry.width - gap - boxWidth) / 2, settings->geometry.y);
      box->Move(settings->geometry.x + settings->geometry.width + gap, settings->geometry.y);
    } else {
      settings->Move((std::max)(0, (width - settings->geometry.width) / 2), (std::max)(0, (height - settings->geometry.height - gap - boxHeight) / 2));
      box->Move((std::max)(0, (width - boxWidth) / 2), settings->geometry.y + settings->geometry.height + gap);
    }
  }

  // The game's own rule for a saved resolution (CSession::LoadOptionInfo).
  void GameLimit(int* width, int* height) {
    if (*height >= 664) return;
    *width = 1024;
    *height = 768;
  }

  // A saved resolution and the one the game starts at.
  struct Start {
    SIZE saved, used;
  };
  Start starts[2];
  bool startsKnown;
  Card sizes;

  // What becomes of resolutions a player may have saved: the function the plugin applies at each start.
  void Limits() {
    const HMODULE module = GetModuleHandleA("MinResolution.dll");
    const auto plugin = module ? reinterpret_cast<void (*)(int*, int*)>(GetProcAddress(module, "MinResolution_Limit")) : nullptr;
    std::string text;
    const auto result = [&text, limit = plugin ? plugin : &GameLimit](int width, int height) {
      int startWidth = width, startHeight = height;
      limit(&startWidth, &startHeight);
      text = startWidth == width && startHeight == height ? "@limit.same" :
        "@limit.start:" + std::to_string(startWidth) + " x " + std::to_string(startHeight);
      return text.c_str();
    };
    LiveInfo("limit.small", result(800, 600));
    LiveInfo("limit.narrow", result(800, 720));
    LiveInfo("limit.hd", result(1920, 1080));
    LiveInfo("limit.uhd", result(3840, 2160));
    LiveInfo("limit.huge", result(16000, 12000));
    // Drawn: two of them, the ones the edited setting is about.
    if (Edited("CheckWidth")) starts[0].saved = {800, 720}, starts[1].saved = {1280, 720};
    else if (Edited("MaxWidth") || Edited("MaxHeight")) starts[0].saved = {1920, 1080}, starts[1].saved = {3840, 2160};
    else starts[0].saved = {800, 600}, starts[1].saved = {1920, 1080};
    for (Start& start : starts) {
      int width = start.saved.cx, height = start.saved.cy;
      (plugin ? plugin : &GameLimit)(&width, &height);
      start.used = {width, height};
    }
    startsKnown = true;
    sizes.Begin(1, 1, 0);  // drawn again by SizesOverlay
  }

  // One line per saved resolution: its screen, an arrow, and the screen the game starts with, all to the same scale. A
  // screen the limits changed is coloured.
  void DrawSizes(int width, int height) {
    constexpr int kRows = static_cast<int>(std::size(starts)), kPadding = 16, kArrow = 60, kLabel = 24, kLetters = 18;
    constexpr std::uint32_t kPaper = 0x1D2229, kEdge = 0xDDE3EA, kKept = 0x56616E, kChanged = 0x3F74E0;
    sizes.Begin(width, height, kPaper);
    const int cellWidth = (width - 2 * kPadding - kArrow) / 2, rowHeight = (height - 2 * kPadding) / kRows;
    const int screenHeight = rowHeight - kLabel - 10;
    double scale = 1.0;
    for (const Start& start : starts)
      for (const SIZE& size : {start.saved, start.used})
        scale = (std::min)({scale, double(cellWidth) / size.cx, double(screenHeight) / size.cy});
    for (int row = 0; row < kRows; ++row) {
      const Start& start = starts[row];
      const bool changed = start.saved.cx != start.used.cx || start.saved.cy != start.used.cy;
      const int top = kPadding + row * rowHeight;
      for (int side = 0; side < 2; ++side) {
        const SIZE& size = side ? start.used : start.saved;
        const int w = (std::max)(6, static_cast<int>(size.cx * scale)), h = (std::max)(6, static_cast<int>(size.cy * scale));
        const int middle = kPadding + cellWidth / 2 + side * (cellWidth + kArrow);
        const int x = middle - w / 2, y = top + screenHeight - h;
        sizes.Fill(x, y, w, h, kEdge);
        sizes.Fill(x + 2, y + 2, w - 4, h - 4, side && changed ? kChanged : kKept);
        char text[32];
        std::snprintf(text, sizeof(text), "%ld x %ld", size.cx, size.cy);
        sizes.Text(middle - sizes.TextWidth(kLetters, text) / 2, top + screenHeight + 4, kLetters, kEdge, text);
      }
      const int x = kPadding + cellWidth + 12, y = top + screenHeight / 2;
      sizes.Fill(x, y - 1, kArrow - 28, 3, kEdge);
      for (int i = 0; i < 8; ++i) sizes.Fill(x + kArrow - 28 + i, y - 7 + i, 1, 15 - 2 * i, kEdge);
    }
    sizes.Finish();
  }

  // ---- MapDebug, through the actions it offers to tools: a terrain overlay with the model boxes, then the inspector. ----
  void Inspect(CGameMode& mode, unsigned elapsedMs) {
    static int shown = -1;
    static unsigned previous;
    if (elapsedMs < previous) shown = -1;
    previous = elapsedMs;
    if (UserInControl()) return;
    struct Action { const char* id; const char* arguments; };
    static constexpr Action phases[][3] = {
      {{"overlay", R"({"layer":"water","radius":12})"}, {"select_model", R"({"index":0})"}, {"gizmos", R"({"show":false,"boxes":"nearby"})"}},
      {{"overlay", R"({"layer":"water","radius":12})"}, {"select_model", R"({"index":0})"}, {"gizmos", R"({"show":true,"boxes":"nearby"})"}},
      {{"overlay", R"({"layer":"height","radius":12})"}, {"select_model", R"({"index":0})"}, {"gizmos", R"({"show":false,"boxes":"all"})"}},
    };
    const int phase = static_cast<int>(elapsedMs / 3000 % std::size(phases));
    if (phase == shown) return;
    shown = phase;
    const HMODULE module = GetModuleHandleA("MapDebug.dll");
    const auto get = module ? reinterpret_cast<gamecontrol::GetExtensionV2>(GetProcAddress(module, "GameControl_GetExtensionV2")) : nullptr;
    if (!get) return;
    LiveInfo("map.layer", phase == 2 ? "@map.height" : "@map.water");
    const gamecontrol::ExtensionV2& extension = *get();
    for (const Action& action : phases[phase]) {
      for (unsigned i = 0; i < extension.actionCount; ++i) {
        if (std::strcmp(extension.actions[i].id, action.id)) continue;
        bool success = false;
        const char* reply = extension.actions[i].invoke(mode, action.id, action.arguments, &success);
        if (!success) g_host->Log("PreviewScene: MapDebug %s: %s", action.id, reply);
      }
    }
  }

  // ---- DebugTools: a chat line sent as Enter does, and a packet number looked up as the connection does. ----
  void Type(const char* text) {
    if (g_windowMgr.chatWnd) g_windowMgr.chatWnd->m_chatEdit->SetText(text);
  }
  constexpr int kHotkeyGuide = WID_HOTKEYGUIDEWND;

  // What the plugin has written to resources.log, which it keeps in the preview's private folder.
  int ListedFiles() {
    char path[MAX_PATH];
    const DWORD length = GetEnvironmentVariableA("RO_PREVIEW_STATE", path, sizeof(path));
    constexpr char name[] = "\\resources.log";
    if (!length || length + sizeof(name) > sizeof(path)) return 0;
    std::strcpy(path + length, name);
    std::FILE* file = std::fopen(path, "rb");
    if (!file) return 0;
    int lines = 0;
    for (int c; (c = std::fgetc(file)) != EOF;) lines += c == '\n';
    std::fclose(file);
    return lines;
  }

  void Tools(CGameMode& mode, unsigned elapsedMs) {
    static unsigned previous, begin, step;
    if (elapsedMs < previous) begin = step = 0;
    previous = elapsedMs;
    if (Edited("PingLog")) {
      const bool on = g_host->PluginVersion("DebugTools") && g_host->SettingBool("DebugTools", "PingLog");
      LiveInfo("tool.effect", on ? "@tool.ping" : "@tool.nothing");
      return;
    }
    if (Edited("ResourceLog")) {
      if (elapsedMs >= begin) {
        LiveInfo("tool.listed", ListedFiles());
        begin = elapsedMs + 500;
      }
      return;
    }
    const bool window = Edited("MakeWindowCommand"), packet = Edited("PacketErrors"), crash = Edited("CrashCommand");
    if ((!window && !packet && !crash) || UserInControl()) return;
    const unsigned now = elapsedMs - begin;
    char command[32];
    std::snprintf(command, sizeof(command), "/makewindow %d", kHotkeyGuide);
    if (step == 0 && now >= 200) {
      ++step;
      if (!begin) OpenChatWindow();
      if (window) {
        LiveInfo("hint.keys.window", "");
        Type(command);
      } else if (crash) {
        LiveInfo("command.typed", "/crash");
        Type("/crash");
      }
    } else if (step == 1 && now >= 900) {
      ++step;
      if (window) {
        std::string parts[3];
        int type = 0;
        g_session.GetTalkType(command, &type, parts);
        mode.ExecuteTalkType(type, parts);
        Type("");
      } else if (crash) {
        // The plugin takes the command, or the game does not know it.
        constexpr int kCrash = -2;  // DebugTools' own
        std::string parts[3];
        int type = 0;
        g_session.GetTalkType("/crash", &type, parts);
        LiveInfo("tool.effect", type == kCrash ? "@tool.crashes" : "@tool.unknown");
        Type("");
      } else {
        static int id = 0x7F00;  // the plugin reports each number once
        ++id;
        char number[16];
        std::snprintf(number, sizeof(number), "0x%04X", id);
        LiveInfo("tool.packet", number);
        g_packetLengths.Lookup(id);
      }
    } else if (step == 2 && now >= 4500) {
      if (window) g_windowMgr.CloseWindow(kHotkeyGuide);
      step = 0;
      begin = elapsedMs;
    }
  }

  // ---- The real window frame. ----
  // The preview's own window is a borderless child, so the frame is photographed from a second window: created by
  // the call InitApp makes (WindowFrame and WindowIcon hook it by g_windowName), never visible to the player.
  struct Shot {
    HDC dc;
    HBITMAP image;
    HGDIOBJ previous;
    std::uint32_t* pixels;
    int width, height;   // the bitmap: the whole window with its invisible resize borders
    RECT frame, client;  // the visible window and its client area, inside the bitmap
    int viewportWidth, viewportHeight;
    unsigned revision;
  } shot;

  // Runs before the new window can appear or take the focus (Borderless creates it WS_VISIBLE).
  LRESULT CALLBACK KeepHidden(int code, WPARAM window, LPARAM data) {
    if (code == HCBT_ACTIVATE) return 1;
    if (code == HCBT_CREATEWND) {
      const BOOL cloak = TRUE;
      DwmSetWindowAttribute(reinterpret_cast<HWND>(window), DWMWA_CLOAK, &cloak, sizeof(cloak));
      auto* create = reinterpret_cast<CBT_CREATEWNDA*>(data)->lpcs;
      create->x = create->y = -32000;
    }
    return CallNextHookEx(nullptr, code, window, data);
  }

  void Release() {
    if (shot.dc) {
      SelectObject(shot.dc, shot.previous);
      DeleteDC(shot.dc);
    }
    if (shot.image) DeleteObject(shot.image);
    const unsigned revision = shot.revision;
    shot = {};
    shot.revision = revision;
  }

  void Measure(HWND window, RECT& outer) {
    GetWindowRect(window, &outer);
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &shot.frame, sizeof(shot.frame)))) shot.frame = outer;
  }

  // The visible window ends up `width` x `height`.
  void Photograph(HWND window, int width, int height) {
    if (!(GetWindowLongA(window, GWL_STYLE) & WS_CAPTION)) return;  // borderless: the game fills everything
    ShowWindow(window, SW_SHOWNOACTIVATE);
    // As it looks in play, with the focus.
    SendMessageA(window, WM_NCACTIVATE, TRUE, 0);
    RECT outer;
    Measure(window, outer);
    // The resize borders outside the visible window are extra.
    SetWindowPos(window, nullptr, 0, 0, width + (outer.right - outer.left) - (shot.frame.right - shot.frame.left),
                 height + (outer.bottom - outer.top) - (shot.frame.bottom - shot.frame.top),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Measure(window, outer);
    POINT origin{};
    GetClientRect(window, &shot.client);
    ClientToScreen(window, &origin);
    OffsetRect(&shot.client, origin.x - outer.left, origin.y - outer.top);
    OffsetRect(&shot.frame, -outer.left, -outer.top);
    shot.width = outer.right - outer.left;
    shot.height = outer.bottom - outer.top;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = shot.width;
    info.bmiHeader.biHeight = -shot.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    shot.dc = CreateCompatibleDC(nullptr);
    shot.image = CreateDIBSection(shot.dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&shot.pixels), nullptr, 0);
    if (!shot.image) return;
    shot.previous = SelectObject(shot.dc, shot.image);
    if (!PrintWindow(window, shot.dc, PW_RENDERFULLCONTENT)) {
      shot.pixels = nullptr;
      return;
    }
    GdiFlush();
    for (int i = 0; i < shot.width * shot.height; ++i) shot.pixels[i] |= 0xFF000000;
  }

  // `prepare` chooses the visible window's size once the window exists.
  template <class Prepare>
  void Capture(int viewportWidth, int viewportHeight, Prepare prepare) {
    Release();
    shot.viewportWidth = viewportWidth;
    shot.viewportHeight = viewportHeight;
    ++shot.revision;
    // InitApp's windowed style, as large as the screen: WindowFrame's Borderless acts on no smaller window. Photograph
    // gives it the size that is shown.
    constexpr DWORD style = WS_CLIPCHILDREN | WS_CAPTION | WS_MINIMIZEBOX;
    RECT rect{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    AdjustWindowRect(&rect, style, FALSE);
    // An owned window gets no taskbar button.
    const HWND owner = CreateWindowExA(0, "STATIC", nullptr, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_instance, nullptr);
    const HHOOK hook = SetWindowsHookExA(WH_CBT, &KeepHidden, nullptr, GetCurrentThreadId());
    const HWND window = hook ? CreateWindowExA(0, g_windowName, g_windowName, style, 0, 0, rect.right - rect.left,
                                               rect.bottom - rect.top, owner, nullptr, g_instance, nullptr) : nullptr;
    if (window) {
      // The class procedure ends the preview when its window is destroyed; this one is only a photograph.
      SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&DefWindowProcA));
      const SIZE size = prepare(window);
      Photograph(window, size.cx, size.cy);
      const LONG created = GetWindowLongA(window, GWL_STYLE);
      DestroyWindow(window);
      static LONG reported;
      if (!shot.pixels || created != reported)
        g_host->Log("PreviewScene: window frame %s, style %08lX", shot.pixels ? "captured" : created & WS_CAPTION ? "capture failed" : "none (borderless)", created);
      reported = created;
    } else {
      g_host->Log("PreviewScene: cannot create the framed window (%lu)", GetLastError());
    }
    if (hook) UnhookWindowsHookEx(hook);
    if (owner) DestroyWindow(owner);
  }

  // ---- LiveResolution's DragResize: the pointer pulls a corner, then the right edge, then the bottom one. ----
  // The game's WindowProc (with WindowFrame's hook) says whether the frame can be dragged there and what size a drag
  // gives, at full size; the window is then shown at the scale that fits the preview.
  struct Drag {
    std::vector<std::uint32_t> image;
    int width, height;
    int step;  // the last one drawn
    unsigned elapsed;
    unsigned revision;
  } drag;

  constexpr int kPull = 1300, kStep = 100;  // ms per pull, ms between two drawings
  constexpr int kGameHeight = 800;
  constexpr double kRoom = 1.4;  // the largest a pull makes the window
  constexpr std::uint32_t kDesktop = 0xFF24303C;

  void DrawDrag(int viewportWidth, int viewportHeight) {
    const int step = static_cast<int>(drag.elapsed / kStep % (3 * kPull / kStep));
    if (drag.step == step && drag.width == viewportWidth && drag.height == viewportHeight) return;
    drag.step = step;
    const int at = step * kStep, pull = at / kPull;
    const double progress = (std::min)(1.0, (at % kPull) / 700.0);
    constexpr int edges[] = {WMSZ_BOTTOMRIGHT, WMSZ_RIGHT, WMSZ_BOTTOM};
    const int edge = edges[pull];
    const int gameWidth = kGameHeight * viewportWidth / viewportHeight;
    const int margin = viewportHeight * 3 / 100;
    const double scale = (viewportHeight - 2 * margin - GetSystemMetrics(SM_CYCAPTION)) / (kRoom * kGameHeight);
    // Mostly sideways: a corner that keeps the proportions does not follow it.
    const int moveX = edge == WMSZ_BOTTOM ? 0 : static_cast<int>(gameWidth * 0.38 * progress);
    const int moveY = edge == WMSZ_RIGHT ? 0 : static_cast<int>(kGameHeight * (edge == WMSZ_BOTTOM ? 0.38 : 0.05) * progress);
    SIZE shown{};
    bool follows = false;
    Capture(viewportWidth, viewportHeight, [&](HWND window) {
      RECT outer, extra{};
      GetWindowRect(window, &outer);
      AdjustWindowRectEx(&extra, GetWindowLongA(window, GWL_STYLE), FALSE, GetWindowLongA(window, GWL_EXSTYLE));
      const POINT grip{edge == WMSZ_BOTTOM ? (outer.left + outer.right) / 2 : outer.right - 2,
                       edge == WMSZ_RIGHT ? (outer.top + outer.bottom) / 2 : outer.bottom - 2};
      RECT rect{0, 0, gameWidth + extra.right - extra.left, kGameHeight + extra.bottom - extra.top};
      // Both answers are about the game's main window: this one, for the two calls.
      const HWND game = hWnd;
      hWnd = window;
      const LRESULT hit = WindowProc(window, WM_NCHITTEST, 0, MAKELPARAM(grip.x, grip.y));
      follows = hit >= HTLEFT && hit <= HTBOTTOMRIGHT;
      if (follows) {
        rect.right += moveX;
        rect.bottom += moveY;
        WindowProc(window, WM_SIZING, edge, reinterpret_cast<LPARAM>(&rect));
      }
      hWnd = game;
      shown = {static_cast<LONG>((rect.right - (extra.right - extra.left)) * scale),
               static_cast<LONG>((rect.bottom - (extra.bottom - extra.top)) * scale) + GetSystemMetrics(SM_CYCAPTION)};
      return shown;
    });
    LiveInfo("frame.edge", follows ? "@frame.follows" : "@frame.fixed");
    // The desktop around the window, its frame, and a hole where the game shows.
    drag.width = viewportWidth;
    drag.height = viewportHeight;
    drag.image.assign(static_cast<std::size_t>(viewportWidth) * viewportHeight, kDesktop);
    ++drag.revision;
    if (!shot.pixels) return;
    const RECT& f = shot.frame;
    const RECT& c = shot.client;
    for (int y = f.top; y < f.bottom; ++y) {
      const int row = y - f.top + margin;
      if (row >= viewportHeight) break;
      for (int x = f.left; x < f.right; ++x) {
        const int column = x - f.left + margin;
        if (column >= viewportWidth) break;
        const bool inside = x >= c.left && x < c.right && y >= c.top && y < c.bottom;
        drag.image[static_cast<std::size_t>(row) * viewportWidth + column] = inside ? 0 : shot.pixels[y * shot.width + x];
      }
    }
    if (UserInControl()) return;
    // The pointer is where the hand moved it, whether or not the window followed.
    const int width = static_cast<int>((gameWidth + moveX) * scale), height = static_cast<int>((kGameHeight + moveY) * scale);
    g_mouse.active = 1;
    // Also the current position: the cursor is drawn right after this, in the same frame as the window it pulls.
    g_mouse.x = g_mouse.pendingX = margin + (edge == WMSZ_BOTTOM ? width / 2 : width);
    g_mouse.y = g_mouse.pendingY = margin + GetSystemMetrics(SM_CYCAPTION) + (edge == WMSZ_RIGHT ? height / 2 : height);
  }
}

void InitWindowDemo(const RoHostApi* host) { g_host = host; }

bool FramesWindow(const char* plugin) { return Is(plugin, "WindowFrame") || Is(plugin, "WindowIcon") || DragsEdges(plugin); }

bool WindowOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out) {
  if (DragsEdges("LiveResolution")) {
    if (index) return false;
    DrawDrag(viewportWidth, viewportHeight);
    *out = {0, 0, viewportWidth, viewportHeight, drag.image.data(), viewportWidth, drag.revision};
    return true;
  }
  static unsigned edit;
  const HMODULE frame = GetModuleHandleA("WindowFrame.dll");
  const auto edits = frame ? reinterpret_cast<unsigned (*)()>(GetProcAddress(frame, "WindowFrame_PreviewEdit")) : nullptr;
  const unsigned now = edits ? edits() : 0;
  if (shot.viewportWidth != viewportWidth || shot.viewportHeight != viewportHeight || edit != now) {
    edit = now;
    Capture(viewportWidth, viewportHeight, [&](HWND) { return SIZE{viewportWidth, viewportHeight}; });
  }
  if (!shot.pixels || index > 3) return false;
  const RECT& f = shot.frame;
  const RECT& c = shot.client;
  const RECT parts[] = {{f.left, f.top, f.right, c.top}, {f.left, c.top, c.left, c.bottom},
                        {c.right, c.top, f.right, c.bottom}, {f.left, c.bottom, f.right, f.bottom}};
  const RECT& part = parts[index];
  *out = {part.left - f.left, part.top - f.top, part.right - part.left, part.bottom - part.top,
          shot.pixels + part.top * shot.width + part.left, shot.width, shot.revision};
  return true;
}

bool ShowsSizes(const char* plugin) { return Is(plugin, "MinResolution"); }

bool SizesOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out) {
  if (index || !startsKnown) return false;
  const int width = (std::min)(viewportWidth - 32, 760), height = (std::min)(viewportHeight - 32, 460);
  if (width < 200 || height < 160) return false;
  if (sizes.Width() != width || sizes.Height() != height) DrawSizes(width, height);
  sizes.Show((viewportWidth - width) / 2, (viewportHeight - height) / 2, out);
  return true;
}

void WindowDemo(CGameMode* mode, const char* plugin, unsigned elapsedMs) {
  static bool done;
  static unsigned previous;
  g_windowMgr.CloseWindow(WID_MINIMAPZOOMWND);
  if (elapsedMs < previous) {  // the scene restarted, maybe with another icon
    done = startsKnown = false;
    Release();
    drag.step = -1;
  }
  previous = elapsedMs;
  if (!UserInControl()) drag.elapsed = elapsedMs;
  if (Is(plugin, "DebugTools")) {
    if (mode->scene) Tools(*mode, elapsedMs);
    return;
  }
  if (Is(plugin, "MapDebug")) {
    if (mode->scene) Inspect(*mode, elapsedMs);
    return;
  }
  if (DragsEdges(plugin)) return;
  if (done || elapsedMs < 600 || !mode->scene) return;
  done = true;
  if (Is(plugin, "LiveResolution")) Resolution();
  else if (Is(plugin, "MinResolution")) Limits();
}
}
