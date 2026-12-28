// Login-category previews run the client's own login mode. Every state that would contact a server is answered here
// with neutral local fixtures; the windows, their buttons and the plugins' hooks are the real ones. Each scenario opens
// the screen its setting changes at once, plays the few clicks that show it, and starts over until the user takes over.
//
// The user can click everything in every login scene (the Interface plugins' ones too), so the ways out are closed for
// the whole worker:
// - quitting: CModeMgr::Quit and MM_QUIT (CLoginMode::SendMsg) return to the login window; the live info says what the
//   game does;
// - web pages: ShellExecuteA opens nothing, and the live info says so;
// - replays: LMM_START_REPLAY and the two states that open one return to the replay list;
// - servers: CConnection::Connect refuses, as do ws2_32's connect, sendto and gethostbyname for everything else in the
//   process, and CheckConnectionTimeout never reports a server that did not answer;
// - the player's settings: the save functions, and the registry values the exe writes itself (chosen server and slot).
#include "LoginDemo.h"
#include "CameraDemo.h"
#include "Card.h"
#include "LiveInfo.h"
#include "OverlayApi.h"
#include "RoPlugin.h"

#include "Client/Application/ErrorDialog.h"
#include "Client/Mode/CGameMode.h"
#include "Client/Mode/CLoginMode.h"
#include "Client/Mode/ModeMessage.h"
#include "Client/Mode/ModeMgr.h"
#include "Client/Replay/Replay.h"
#include "Client/Session/Session.h"
#include "Contents/Configuration/ServiceConfiguration.h"
#include "Contents/Configuration/ServiceEnums.h"
#include "Contents/Jobs/JobId.h"
#include "Contents/Tables/MessageTable.h"
#include "Contents/UserData/AccountLinkedUserDataMgr.h"
#include "Contents/UserData/CharacterLinkedUserDataMgr.h"
#include "Network/Connection/Connection.h"
#include "Network/Packets/NoticeEnums.h"
#include "Network/Packets/PacketId.h"
#include "Resource/MSGSTRINGID.h"
#include "Resource/ResourceMgr.h"
#include "UI/Dialogs/UIMessageBox.h"
#include "UI/Edit/UIEditCtrl.h"
#include "UI/Login/UIEmailAddressWnd.h"
#include "UI/Login/UILoginWnd.h"
#include "UI/Login/UINewMakeCharWnd.h"
#include "UI/Login/UINewSelectCharWnd.h"
#include "UI/Login/UIPasswordWnd.h"
#include "UI/Window/UIEnums.h"
#include "UI/Window/UIWindowMgr.h"
#include "UI/Window/WindowId.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <intrin.h>
#include <string>
#include <vector>
#include <windows.h>

namespace preview {
namespace {
  constexpr const char* kOwner = "PreviewScene";
  constexpr std::intptr_t kOpeningButton = 285;  // LoginFlow's OpeningToServiceSelect button id.
  constexpr int kFreeSlot = 3;                   // the first one after the fixture's characters
  const RoHostApi* g_host;
  char g_setting[96];

  bool Is(const char* plugin, const char* name) { return std::strcmp(plugin, name) == 0; }
  bool Edited(const char* key) { return Is(g_setting, key); }

  // ---- What the scenes change in the session, put back before the next one. ----
  struct Saved {
    bool kept;
    int service, passwordMode, slotState, characters, normal, premium, billing, producible, valid;
    bool doram, loginFlag;
    CharacterInfo character;
  } g_saved;

  void Keep() {
    if (g_saved.kept) return;
    g_saved = {true, g_serviceType, g_session.m_passwordWndMode, g_session.characterSlotState, g_session.characterCount,
               g_session.m_normalSlotCount, g_session.m_premiumSlotCount, g_session.m_billingSlotCount,
               g_session.m_producibleSlotCount, g_session.m_validSlotCount, g_session.m_makeableDoram,
               g_session.m_loginModeFlag, g_charInfo};
  }
  void PutBack() {
    if (!g_saved.kept) return;
    g_serviceType = g_saved.service;
    g_session.m_passwordWndMode = g_saved.passwordMode;
    g_session.characterSlotState = g_saved.slotState;
    g_session.characterCount = g_saved.characters;
    g_session.m_normalSlotCount = g_saved.normal;
    g_session.m_premiumSlotCount = g_saved.premium;
    g_session.m_billingSlotCount = g_saved.billing;
    g_session.m_producibleSlotCount = g_saved.producible;
    g_session.m_validSlotCount = g_saved.valid;
    g_session.m_makeableDoram = g_saved.doram;
    g_session.m_loginModeFlag = g_saved.loginFlag;
    g_charInfo = g_saved.character;
    g_saved.kept = false;
  }

  // ---- Isolation. ----
  decltype(&UILoginWnd::SaveLogin) g_saveLogin;
  decltype(&UILoginWnd::LoadLogin) g_loadLogin;
  decltype(&UINewSelectCharWnd::SaveCurrentSlot) g_saveSlot;
  decltype(&CAccountLinkedUserDataMgr::Save) g_saveAccount;
  decltype(&CCharacterLinkedUserDataMgr::Save) g_saveCharacter;
  decltype(&CLoginMode::OnChangeState) g_changeState;
  decltype(&CLoginMode::SendMsg) g_loginEvent;
  decltype(&CLoginMode::CheckConnectionTimeout) g_timeout;
  decltype(&CModeMgr::Quit) g_quit;
  decltype(&UINewSelectCharWnd::SendMsg) g_selectEvent;
  decltype(&UINewMakeCharWnd::UpdatePreviewResources) g_updateLook;
  bool (ResourceMgr::*g_exists)(const char*);
  bool (CConnection::*g_connect)(const ConnectionEndpoint&);
  decltype(&CConnection::Send) g_send;
  decltype(&CGameMode::SendMsg) g_worldEvent;
  decltype(&::MessageBoxA) g_messageBox;
  decltype(&::ShellExecuteA) g_shellExecute;
  decltype(&::RegSetValueExA) g_setValue;
  decltype(&::connect) g_socketConnect;
  decltype(&::sendto) g_socketSend;
  decltype(&::gethostbyname) g_resolveHost;

  bool g_webPage;  // the game opened a web page, and closes after it

  // ClientInfo's settings about the login packet: the game builds it as for a server, and it is read instead of sent.
  bool g_packetScene;    // the scene of one of those settings
  bool g_readingPacket;  // the game is building it
  bool g_accepted;       // by a server of the kind the setting is for
  std::string g_connectHost;  // where the game would have connected
  int g_connectPort;

  // The request, drawn over the login screen: the names are the protocol's. The part the setting decides is coloured.
  struct Field {
    const char* name;
    std::string value;
    bool edited;
  };
  Card g_request;
  bool g_requestShown;
  void DrawRequest(const std::vector<Field>& fields) {
    constexpr int kPadding = 14, kLine = 34, kLetters = 20, kNames = 110;
    constexpr std::uint32_t kPaper = 0x1D2229, kText = 0xDDE3EA, kName = 0x97A3B0, kChanged = 0x3F74E0;
    const int width = 440, height = 2 * kPadding + kLine * static_cast<int>(fields.size());
    g_request.Begin(width, height, kPaper);
    int y = kPadding;
    for (const Field& field : fields) {
      if (field.edited) g_request.Fill(kPadding - 6, y, width - 2 * kPadding + 12, kLine - 2, kChanged);
      g_request.Text(kPadding, y + 5, kLetters, field.edited ? 0xFFFFFF : kName, field.name);
      g_request.Text(kPadding + kNames, y + 5, kLetters, field.edited ? 0xFFFFFF : kText, field.value.c_str());
      y += kLine;
    }
    g_request.Finish();
    g_requestShown = true;
  }

  // The address the game asked Windows for, if it is the one the setting names. Any other is the player's server's: it
  // stays off the screen.
  std::string Destination() {
    const char* fixed = g_host->PluginVersion("ClientInfo") ? g_host->SettingString("ClientInfo", "FixedServer") : "";
    const std::string target = g_connectHost + ":" + std::to_string(g_connectPort);
    return fixed && target == fixed ? target : "clientinfo.xml";
  }

  void ReadLoginPacket(int bytes, const void* data) {
    constexpr int kToken = 0x5C;  // SsoLoginPacket::token
    std::int16_t id;
    std::uint32_t version;
    std::memcpy(&id, data, sizeof(id));
    const bool sso = id == ID_CA_SSO_LOGIN_REQ;
    if (!sso && id != ID_CA_LOGIN) return;
    std::memcpy(&version, static_cast<const char*>(data) + (sso ? 4 : 2), sizeof(version));
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", static_cast<unsigned>(version));
    if (Edited("SsoTokenPassword")) {
      // The other settings may choose the normal request, which has no token: what a single sign-on one would carry.
      g_accepted = g_host->PluginVersion("ClientInfo") && g_host->SettingBool("ClientInfo", "SsoTokenPassword");
      DrawRequest({{"id", "preview", false}, {"token", g_accepted ? "preview1" : "token", true}});
    } else {
      const bool kind = Edited("AlwaysSendLogin") || Edited("SsoLogin");
      g_accepted = !kind || sso == Edited("SsoLogin");
      std::vector<Field> fields{{"packet", sso ? "0x0825  CA_SSO_LOGIN_REQ" : "0x0064  CA_LOGIN", kind},
                                {"version", text, Edited("LoginVersionFlag") || Edited("VersionCashShopBits")},
                                {"id", "preview", false}};
      if (!sso) fields.push_back({"password", "preview1", false});
      else fields.push_back({"token", bytes > kToken ? "preview1" : "-", false});
      if (Edited("FixedServer")) fields.insert(fields.begin(), {"server", Destination(), true});
      DrawRequest(fields);
    }
    LiveInfo("login.packet", sso ? "@login.sso" : "@login.account");
    LiveInfo("login.version", text);
    if (!sso && Edited("SsoTokenPassword")) {
      LiveInfo("login.ssotoken", g_accepted ? "@login.typed" : "@login.given");
      return;
    }
    LiveInfo("login.token", !sso ? "@login.unused" : bytes > kToken ? "@login.typed" : "@login.blank");
  }

  // Where the game would close. The host ends a preview through g_modalImmediate, never through here.
  void StayOpen(const char* why) {
    g_host->Log("%s: login preview stays open: %s", kOwner, why);
    if (!g_webPage) LiveInfo("login.game", "@login.closes");
    if (auto* login = g_modeMgr.GetLoginMode()) login->pendingCursorType = LOGIN_STATE_LOGIN;
  }

  // ---- DisconnectToLogin: the map server's notice, received by a world that never opened. ----
  CGameMode* g_world;
  struct NoWorld : CGameMode {
    int SendMsgDetour(int event, int a, int b, int c, int d) {
      if (this != g_world) return (this->*g_worldEvent)(event, a, b, c, d);
      if (event == MM_QUIT) StayOpen("disconnected");
      else if (event == MM_QUIT_TO_IDENTRY) {
        if (auto* login = g_modeMgr.GetLoginMode()) login->pendingCursorType = LOGIN_STATE_LOGIN;
      }
      return 0;
    }
  };

  // ---- MissingLauncherMessage: the text WinMain's error dialog would get. ----
  bool g_readDialog;
  std::string g_dialogText;
  int WINAPI ReadDialog(HWND window, LPCSTR text, LPCSTR caption, UINT type) {
    if (!g_readDialog) return g_messageBox(window, text, caption, type);
    g_dialogText = text ? text : "";
    return IDOK;
  }

  struct Manager : CModeMgr {
    void QuitDetour() { StayOpen("quit"); }
  };

  HINSTANCE WINAPI OpenPage(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT) {
    // The address may be the player's own server's: it stays off the screen and out of the log.
    g_host->Log("%s: login preview opened no web page", kOwner);
    g_webPage = true;
    LiveInfo("login.game", "@login.page");
    return reinterpret_cast<HINSTANCE>(33);  // above 32: opened
  }

  LSTATUS WINAPI SetRegistryValue(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data, DWORD size) {
    HMODULE caller = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<const char*>(_ReturnAddress()), &caller);
    if (caller == GetModuleHandleA(nullptr)) return ERROR_SUCCESS;
    return g_setValue(key, name, reserved, type, data, size);
  }

  int WSAAPI RefuseConnect(SOCKET, const sockaddr* address, int) {
    if (g_readingPacket) {
      const auto& target = *reinterpret_cast<const sockaddr_in*>(address);
      if (g_connectHost.empty()) g_connectHost = inet_ntoa(target.sin_addr);
      g_connectPort = ntohs(target.sin_port);
    }
    SetLastError(WSAENETUNREACH);  // what WSAGetLastError reads
    return SOCKET_ERROR;
  }
  int WSAAPI RefuseSend(SOCKET, const char*, int, int, const sockaddr*, int) {
    SetLastError(WSAENETUNREACH);
    return SOCKET_ERROR;
  }
  hostent* WSAAPI RefuseLookup(const char* name) {
    // The single sign-on request looks up this computer's own name too, after the connection.
    if (g_readingPacket && !g_connectPort) g_connectHost = name;
    SetLastError(WSAHOST_NOT_FOUND);
    return nullptr;
  }

  struct LoginForm : UILoginWnd {
    void SaveDetour() {}
    // The empty-registry branch of LoadLogin: never show the player's saved account ID.
    void LoadDetour() {
      this->saveId = 0;
      this->idEdit->SetText("");
      this->passwordEdit->SetText("");
    }
  };
  struct AccountData : CAccountLinkedUserDataMgr {
    void SaveDetour() {}
  };
  struct CharacterData : CCharacterLinkedUserDataMgr {
    void SaveDetour() {}
  };
  struct Offline : CConnection {
    bool ConnectDetour(const ConnectionEndpoint& endpoint) {
      if (g_readingPacket) {
        // Nothing is opened (RefuseConnect), and SendDetour keeps what the game sends. Through the plugin, which may be
        // behind this detour: it chooses the address.
        g_connectHost.clear();
        g_connectPort = 0;
        if (Edited("FixedServer")) (this->*g_connect)(endpoint);
        return true;
      }
      g_host->Log("%s: login preview refused a connection", kOwner);
      return false;
    }
    bool SendDetour(int bytes, const void* data) {
      if (!g_readingPacket) return (this->*g_send)(bytes, data);
      ReadLoginPacket(bytes, data);
      return true;
    }
  };

  // ---- Local answers for the server states. ----
  void Character(CharacterInfo& c, std::uint32_t gid, int slot, short job, const char* name, short level) {
    c = {};
    c.gid = gid;
    c.job = job;
    c.level = level;
    c.jobLevel = level > 10 ? 10 : level;
    c.hp = c.maxHp = 40 + level * 12;
    c.sp = c.maxSp = 11 + level * 3;
    c.speed = 150;
    c.head = static_cast<short>(1 + slot * 3);
    c.headPalette = static_cast<short>(slot);
    c.slot = static_cast<unsigned char>(slot);
    c.sex = 1;
    for (auto& stat : c.stats) stat = 5;
    std::strncpy(c.name, name, sizeof(c.name) - 1);
    std::strncpy(c.mapName, "prontera.rsw", sizeof(c.mapName) - 1);
  }

  // The account's character list, as the character server would send it.
  void Roster(CLoginMode& mode) {
    Keep();
    g_session.m_normalSlotCount = 9;
    g_session.m_premiumSlotCount = 0;
    g_session.m_billingSlotCount = 0;
    g_session.m_producibleSlotCount = g_session.m_validSlotCount = 9;
    g_session.m_passwordWndMode = PASSWORDWND_MODE_OK;
    std::memset(mode.characters, 0, sizeof(mode.characters));
    Character(mode.characters[0], 150001, 0, JT_NOVICE, "Novice", 9);
    Character(mode.characters[1], 150002, 1, JT_SWORDMAN, "Swordman", 24);
    Character(mode.characters[2], 150003, 2, JT_ACOLYTE, "Acolyte", 31);
    // Already reserved for deletion: deletable a day and a bit from now.
    mode.characters[2].deleteDate = _time32(nullptr) + 26 * 3600 + 17 * 60;
    mode.characterCount = kFreeSlot;
    g_session.characterSlotState = g_session.characterCount = mode.characterCount;
  }

  void Publish(CLoginMode& mode) {
    g_session.characterSlotState = g_session.characterCount = mode.characterCount;
    mode.pendingCursorType = LOGIN_STATE_SELECT_CHARACTER;
  }

  // One neutral server, as the account server's list would supply.
  void Server(CLoginMode& mode) {
    std::memset(mode.serverList, 0, sizeof(mode.serverList[0]));
    std::strcpy(mode.serverList[0].address.name, "Preview");
    std::strcpy(mode.serverList[0].domain, "Preview");
    mode.serverList[0].address.userCount = SERVER_LOAD_NICE;
    mode.serverCount = 1;
    mode.selectedServer = 0;
    mode.pendingCursorType = LOGIN_STATE_SELECT_SERVER;
  }

  // A job the client can draw; the lists indexed by it have no entry below 0.
  bool Drawable(int job, int sex) {
    return job >= 0 && job < JT_2004_JOB_LAST && !g_session.IsListedId(job, sex) &&
           ResourceMgr::Instance().Exists(g_session.GetBodySprName(job, sex, job, 0).c_str());
  }

  struct LocalLogin : CLoginMode {
    void TimeoutDetour(int) {}

    int SendMsgDetour(int event, int a, int b, int c, int d) {
      if (event == MM_QUIT && !g_modalImmediate) {
        StayOpen("MM_QUIT");
        return 0;
      }
      if (event == LMM_START_REPLAY) {
        this->BackToReplays();
        return 0;
      }
      return (this->*g_loginEvent)(event, a, b, c, d);
    }

    void BackToReplays() {
      g_host->Log("%s: login preview plays no replay", kOwner);
      Replay::Instance().CloseFile();
      this->pendingCursorType = LOGIN_STATE_SELECT_REPLAY;
    }

    void OnChangeStateDetour(int value) {
      switch (value) {
      case LOGIN_STATE_CONNECT_AGENCY:
      case LOGIN_STATE_CONNECT_ACCOUNT_SERVER:
        if (g_packetScene) {
          this->cursorType = LOGIN_STATE_CONNECT_ACCOUNT_SERVER;
          g_readingPacket = true;
          (this->*g_changeState)(LOGIN_STATE_CONNECT_ACCOUNT_SERVER);
          g_readingPacket = false;
        } else Server(*this);
        return;
      case LOGIN_STATE_CONNECT_CHARACTER_SERVER:
        Roster(*this);
        Publish(*this);
        return;
      case LOGIN_STATE_REQUEST_CREATE_CHARACTER:
        Keep();
        if (this->characterCount < 68 && Drawable(g_charInfo.job, g_charInfo.sex)) {
          CharacterInfo& c = this->characters[this->characterCount];
          c = g_charInfo;
          c.gid = 150001 + this->characterCount;
          c.level = c.jobLevel = 1;
          c.hp = c.maxHp = 40;
          c.sp = c.maxSp = 11;
          c.speed = 150;
          c.deleteDate = 0;
          std::strncpy(c.mapName, "prontera.rsw", sizeof(c.mapName) - 1);
          ++this->characterCount;
        } else {
          // What a server answers to a job it does not know, and the client's message for it.
          g_windowMgr.Confirm(LookupMessage(MSI_CHARACTER_CREATION_DENIED), 1, true, false, 0, "Message", 280, 120, 0);
        }
        Publish(*this);
        return;
      case LOGIN_STATE_REQUEST_DELETE_CHARACTER:
        for (int i = 0; i < this->characterCount; ++i) {
          if (this->characters[i].slot != g_charInfo.slot) continue;
          std::memmove(&this->characters[i], &this->characters[i + 1], (this->characterCount - i - 1) * sizeof(CharacterInfo));
          std::memset(&this->characters[--this->characterCount], 0, sizeof(CharacterInfo));
          break;
        }
        Publish(*this);
        return;
      case LOGIN_STATE_REQUEST_SELECT_CHARACTER:
      case LOGIN_STATE_CONNECT_ZONE_SERVER:
      case LOGIN_STATE_REQUEST_SELECT_MAP:
        // Never leave the login screens: stay on the selection.
        Publish(*this);
        return;
      case LOGIN_STATE_OPEN_REPLAY:
      case LOGIN_STATE_PLAY_REPLAY:
        this->BackToReplays();
        return;
      }
      // The original deletes every open window but keeps this pointer, which the next click or Escape would use. The game
      // never leaves a login screen with the rename window open; InputLimits' scene does.
      g_windowMgr.changeNameWnd = nullptr;
      (this->*g_changeState)(value);
      if (value == LOGIN_STATE_LOGIN) g_webPage = false;
      else LiveInfo("login.game", nullptr);
    }
  };

  struct SelectWindowHook : UINewSelectCharWnd {
    void SaveSlotDetour() {}

    // Reserving a deletion and taking it back: the server's answer to the packet the original sends.
    int SendMsgDetour(UIWindow* sender, int message, std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
      auto* login = g_modeMgr.GetLoginMode();
      if (message != UM_COMMAND || (a != SELECTCHAR_BUTTON_DELETE && a != SELECTCHAR_BUTTON_CANCEL_DELETE) || !login)
        return (this->*g_selectEvent)(sender, message, a, b, c, d);
      for (int i = 0; i < login->characterCount; ++i) {
        if (login->characters[i].slot == g_charInfo.slot)
          login->characters[i].deleteDate = a == SELECTCHAR_BUTTON_DELETE ? _time32(nullptr) + 24 * 3600 : 0;
      }
      this->UpdateCharacterInfo();
      this->Invalidate();
      return 0;
    }
  };

  // ---- Missing hair palettes: the game reports the file and then crashes drawing the character. ----
  // HairColourGuard only acts when a palette is missing and the stock data has all of them, so its scene leaves out one
  // colour of every style.
  bool g_missingColour;
  constexpr int kMissingColour = 3;

  struct Files : ResourceMgr {
    bool ExistsDetour(const char* name) {
      if (g_missingColour && name) {
        char end[16];
        const int length = std::snprintf(end, sizeof(end), "_%d.pal", kMissingColour);
        const std::size_t size = std::strlen(name);
        if (size > static_cast<std::size_t>(length) && !std::strcmp(name + size - length, end)) return false;
      }
      return (this->*g_exists)(name);
    }
  };

  struct MakeWindowHook : UINewMakeCharWnd {
    void UpdateLookDetour() {
      (this->*g_updateLook)();
      if (this->m_view.headPalette <= 0 || ResourceMgr::Instance().Exists(this->m_view.headPaletteName.c_str())) return;
      this->m_view.headPalette = 0;
      LiveInfo("hair.colour", "@hair.crash");
    }
  };

  // ---- Driving the real windows. ----
  UILoginWnd* LoginWindow() { return static_cast<UILoginWnd*>(g_windowMgr.LookupWindow(WID_LOGINWND)); }
  UINewSelectCharWnd* SelectWindow() { return g_windowMgr.newSelectCharWnd; }
  UINewMakeCharWnd* MakeWindow() { return static_cast<UINewMakeCharWnd*>(g_windowMgr.LookupWindow(WID_NEWMAKECHARWND)); }
  UIWindow* Modal() { return g_windowMgr.modalWindows.empty() ? nullptr : g_windowMgr.modalWindows.back(); }

  // The screens a scenario opens with.
  void ToLogin(CLoginMode* mode) {
    g_requestShown = false;
    mode->pendingCursorType = LOGIN_STATE_LOGIN;
  }
  void ToServers(CLoginMode* mode) { Server(*mode); }
  void ToSelection(CLoginMode* mode) {
    Roster(*mode);
    Publish(*mode);
  }
  void ToSelectionFromLauncher(CLoginMode* mode) {
    ToSelection(mode);
    // The login window sets this flag, and Cancel then goes back to it anyway. A game started by a launcher that logged
    // in never showed that window: this is the case the setting is for.
    g_session.m_loginModeFlag = false;
  }
  void ToCreation(CLoginMode* mode) {
    Roster(*mode);
    g_session.m_makeableDoram = true;
    std::memset(&g_charInfo, 0, sizeof(g_charInfo));
    g_charInfo.slot = kFreeSlot;
    mode->pendingCursorType = LOGIN_STATE_CREATE_CHARACTER;
  }

  void Credentials(CLoginMode*) {
    if (auto* w = LoginWindow()) {
      w->idPlaceholder = w->passwordPlaceholder = false;
      w->idEdit->SetText("preview");
      w->passwordEdit->SetText("preview1");
    }
  }
  template <int Button>
  void Login(CLoginMode*) {
    if (auto* w = LoginWindow()) w->SendMsg(nullptr, UM_COMMAND, Button, 0, 0, 0);
  }
  // The account server's answer to the login request: its list of servers, or a refusal.
  void Answer(CLoginMode* mode) {
    LiveInfo("login.answer", g_accepted ? "@login.accepted" : "@login.refused");
    if (g_accepted) Server(*mode);
    else mode->pendingCursorType = LOGIN_STATE_LOGIN;
  }
  void Refusal(CLoginMode*) {
    if (!g_accepted) g_windowMgr.AddMessageBox(LookupMessage(MSI_INCORRECT_LOGIN_PASSWORD), 0, true, 0, 0, "Message", 280, 120, nullptr, false);
  }
  // ClientInfo's button, which the game's own window does not have.
  void PressCancel(CLoginMode*) {
    auto* w = LoginWindow();
    if (!w) return;
    for (UIWindow* child : w->m_children) {
      if (child->geometry.id != ID_CANCEL) continue;
      w->SendMsg(child, UM_COMMAND, ID_CANCEL, 0, 0, 0);
      return;
    }
  }
  template <int Answer>
  void Reply(CLoginMode*) {
    if (Modal()) g_windowMgr.modalResponse = Answer;
  }
  void SelectCancel(CLoginMode*) {
    if (auto* w = SelectWindow()) w->SendMsg(nullptr, UM_COMMAND, ID_CANCEL, 0, 0, 0);
  }
  // A slot with a character only: clicking a free one opens the creation window.
  template <int Slot>
  void Select(CLoginMode* mode) {
    auto* w = SelectWindow();
    if (w && Slot < mode->characterCount) w->SendMsg(w->m_slotButtons2[Slot], UM_COMMAND, ID_SLOT, 0, 0, 0);
  }
  void Delete(CLoginMode*) {
    if (auto* w = SelectWindow()) w->SendMsg(nullptr, UM_COMMAND, ID_DELETE, 0, 0, 0);
  }
  UIEmailAddressWnd* Prompt() { return dynamic_cast<UIEmailAddressWnd*>(Modal()); }
  void TypeAnswer(CLoginMode*) {
    if (auto* prompt = Prompt()) prompt->m_edit->SetText(g_host->SettingBool("CharacterDeletion", "UseEmail") ? "preview@example.com" : "900101");
  }
  void SendAnswer(CLoginMode*) {
    if (auto* prompt = Prompt()) prompt->SendMsg(nullptr, UM_COMMAND, ID_OK, 0, 0, 0);
  }
  template <int Style>
  void Hair(CLoginMode*) {
    if (auto* w = MakeWindow()) w->SendMsg(w->m_hairStyleButtons[Style], UM_COMMAND, MAKECHAR_BUTTON_HAIR_STYLE, 0, 0, 0);
  }
  template <int Colour>
  void Dye(CLoginMode*) {
    if (auto* w = MakeWindow()) w->SendMsg(w->m_hairColorButtons[Colour], UM_COMMAND, ID_RADIOBTN, 0x1EF, 0, 0);
  }
  // The colour without a file. MakeWindowHook says so when the game goes on to draw it.
  void DyeMissing(CLoginMode* mode) {
    LiveInfo("hair.colour", "@hair.refused");
    Dye<kMissingColour>(mode);
  }
  // Archives list some styles whose sprite cannot be opened at the login screen (43 to 45 in the stock data).
  template <int Style, int Cell>
  void UnreadableHair(CLoginMode* mode) {
    auto* w = MakeWindow();
    if (!w || g_host->SettingInt("CharCreation", "HairStyles") < Style) return;
    const short before = w->m_character.head;
    Hair<Cell>(mode);
    if (w->m_character.head != before) return;  // these archives have it
    char text[32];
    std::snprintf(text, sizeof(text), "@hair.unreadable:%d", Style);
    LiveInfo("hair.style", text);
  }
  // CharCreation's tenth swatch, which turns the page of colours.
  void MoreColours(CLoginMode*) {
    auto* w = MakeWindow();
    if (!w) return;
    for (UIWindow* child : w->m_children) {
      if (child->geometry.x != 727 || child->geometry.y != 330) continue;
      w->SendMsg(child, UM_COMMAND, ID_RADIOBTN, 0x1EF, 0, 0);
      return;
    }
    if (g_host->SettingInt("CharCreation", "HairColours") > 9)
      LiveInfo("hair.colours", "@hair.nine");
  }
  // WinMain runs this before it sets the service's own message: the game's text is still empty then.
  void MissingLauncher(CLoginMode*) {
    const char* const saved = g_runPatcherMessage;
    g_runPatcherMessage = "";
    g_readDialog = true;
    ShowErrorDialog(g_runPatcherMessage, 0);
    g_readDialog = false;
    g_runPatcherMessage = saved;
    LiveInfo("launcher.start", "@launcher.closes");
    LiveInfo("launcher.message", g_dialogText.empty() ? "@launcher.empty" : nullptr);
    g_windowMgr.AddMessageBox(g_dialogText.c_str(), 0, true, 0, 0, "Error", 400, 150, nullptr, false);
  }
  void HideLogin(CLoginMode*) {
    auto* w = LoginWindow();
    if (!w) return;
    w->Show(0);
    if (w->backgroundWindow) w->backgroundWindow->Show(0);  // a window of its own
  }
  void Disconnect(CLoginMode*) {
    // Never initialised or run, so it has nothing to end; kept for the worker's life.
    if (!g_world) g_world = new CGameMode();
    constexpr unsigned char packet[] = {0x81, 0x00, BAN_SERVER_SHUTDOWN};
    g_world->ReceiveNotifyBan(packet);
  }
  void SecondRace(CLoginMode*) {
    if (auto* w = MakeWindow()) w->SendMsg(w->m_raceViews[CREATION_RACE_DORAM], UM_COMMAND, ID_SLOT, 0, 0, 0);
  }
  void Gender(CLoginMode*) {
    if (auto* w = MakeWindow()) w->SendMsg(w->m_genderButtons[w->m_character.sex ? 0 : 1], UM_COMMAND, MAKECHAR_BUTTON_GENDER, 0, 0, 0);
  }
  void Name(CLoginMode*) {
    if (auto* w = MakeWindow()) w->m_nameEdit->SetText("Newcomer");
  }
  void Create(CLoginMode*) {
    if (auto* w = MakeWindow()) w->SendMsg(nullptr, UM_COMMAND, ID_OK, 0, 0, 0);
  }

  struct Step {
    unsigned at;
    void (*run)(CLoginMode*);
  };
  struct Scenario {
    const Step* steps;
    unsigned count;
    unsigned period;  // ms until it starts over; 0: the screen stays as the last step left it
  };
  template <unsigned N>
  constexpr Scenario Of(const Step (&steps)[N], unsigned period) { return {steps, N, period}; }

  constexpr Step kLoginForm[] = {{0, ToLogin}, {150, Credentials}};
  constexpr Step kServers[] = {{0, ToServers}};
  constexpr Step kLauncher[] = {{0, ToLogin}, {150, HideLogin}, {200, MissingLauncher}};
  constexpr Step kDisconnect[] = {{0, ToLogin}, {150, HideLogin}, {200, Disconnect}, {1800, Reply<ID_OK>}};
  constexpr Step kLoggingIn[] = {{0, ToLogin}, {150, Credentials}, {700, Login<ID_LOGIN>}};
  constexpr Step kLoginPacket[] = {{0, ToLogin}, {150, Credentials}, {900, Login<ID_LOGIN>}, {2600, Answer}, {2900, Refusal}};
  constexpr Step kCancel[] = {{0, ToLogin}, {150, Credentials}, {700, Login<ID_CANCEL>}};
  constexpr Step kCancelButton[] = {{0, ToLogin}, {150, Credentials}, {3500, PressCancel}};
  constexpr Step kOpening[] = {{0, ToLogin}, {150, Credentials}, {700, Login<kOpeningButton>}};
  constexpr Step kSignUp[] = {{0, ToLogin}, {150, Credentials}, {700, Login<ID_MAKEACCOUNT>}, {4500, Reply<ID_NO>}};
  constexpr Step kLeaveSelection[] = {{0, ToSelectionFromLauncher}, {200, Select<0>}, {500, SelectCancel}, {3600, Reply<ID_YES>}};

  constexpr Step kDeletion[] = {{0, ToSelection}, {200, Select<1>}, {400, Delete}, {800, Reply<ID_YES>}, {2000, TypeAnswer},
                                {4500, SendAnswer}};
  constexpr Step kReserved[] = {{0, ToSelection}, {200, Select<2>}};

  constexpr Step kCreation[] = {{0, ToCreation}, {150, Name}};
  constexpr Step kCreationTour[] = {{0, ToCreation}, {150, Name}, {1200, Hair<4>}, {2000, Hair<11>}, {2800, Hair<22>},
                                    {3600, Dye<3>}, {4400, Dye<6>}, {5200, Gender}, {6000, SecondRace}};
  constexpr Step kMoreStyles[] = {{0, ToCreation}, {150, Name}, {500, Hair<23>}, {800, Hair<1>}, {2000, Hair<7>},
                                  {2800, UnreadableHair<44, 20>}};
  constexpr Step kMoreColours[] = {{0, ToCreation}, {150, Name}, {600, Dye<2>}, {1600, MoreColours}, {2400, Dye<2>}};
  constexpr Step kGuard[] = {{0, ToCreation}, {150, Name}, {300, Dye<6>}, {900, DyeMissing}};
  constexpr Step kSecondRace[] = {{0, ToCreation}, {150, Name}, {400, SecondRace}};
  constexpr Step kSecondStyles[] = {{0, ToCreation}, {150, Name}, {300, SecondRace}, {500, Hair<0>}, {700, Hair<3>},
                                    {2000, Hair<7>}};
  constexpr Step kCreate[] = {{0, ToCreation}, {150, Name}, {500, Create}, {900, Select<kFreeSlot>}, {4500, Reply<ID_OK>}};

  Scenario Choose(const char* plugin) {
    if (Is(plugin, "CharCreation")) {
      if (Edited("CenterWindow") || Edited("HideBackdrop") || Edited("NameHeight")) return Of(kCreation, 0);
      if (Edited("HairStyles")) return Of(kMoreStyles, 6000);
      if (Edited("HairColours")) return Of(kMoreColours, 6000);
      if (Edited("HairColourGuard")) return Of(kGuard, 6000);
      if (Edited("JobId")) return Of(kCreate, 6500);
      if (Edited("SecondJob")) return Of(kSecondRace, 0);
      if (Edited("SecondHairLimit")) return Of(kSecondStyles, 5000);
      return Of(kCreationTour, 8000);
    }
    if (Is(plugin, "CharacterDeletion")) return Edited("Countdown") ? Of(kReserved, 0) : Of(kDeletion, 7000);
    if (Is(plugin, "ClientInfo")) {
      // The list opens by itself, once per start of the game: any jump to another screen would pass it by.
      if (Edited("ServerListFirst")) return {};
      if (g_packetScene) return Of(kLoginPacket, 7000);
      if (Edited("QuitPrompt")) return Of(kLoginForm, 0);
      return Edited("LoginCancelButton") ? Of(kCancelButton, 6500) : Of(kCancel, 5000);
    }
    if (Is(plugin, "LoginFlow")) {
      if (Edited("StartScreen")) return {};
      if (Edited("MissingLauncherMessage")) return Of(kLauncher, 0);
      return Edited("AutoSelectSingleServer") ? Of(kLoggingIn, 5000) : Of(kOpening, 5000);
    }
    if (Is(plugin, "LoginScreen")) {
      if (Edited("DirectRegister")) return Of(kSignUp, 6000);
      if (Edited("ReplayButton")) return Of(kServers, 0);
      if (Edited("DisconnectToLogin")) return Of(kDisconnect, 5500);
      return Of(kLeaveSelection, 6500);
    }
    return Of(kLoginForm, 0);
  }

  // What the user can try himself.
  void Hint(const char* plugin) {
    if (Is(plugin, "CharCreation") && !Edited("CenterWindow") && !Edited("HideBackdrop") && !Edited("NameHeight")) {
      if (Edited("JobId")) LiveInfo("hint.mouse.create", "");
      else LiveInfo("hint.mouse.hair", "");
    } else if (Is(plugin, "CharacterDeletion") && !Edited("Countdown")) LiveInfo("hint.mouse.delete", "");
    else if (Is(plugin, "LoginFlow") && (!g_setting[0] || Edited("OpeningToServiceSelect"))) LiveInfo("hint.mouse.opening", "");
    else if (Is(plugin, "LoginScreen") && Edited("DirectRegister")) LiveInfo("hint.mouse.signup", "");
    else if (Is(plugin, "LoginScreen") && Edited("ReplayButton")) LiveInfo("hint.mouse.replay", "");
    // The question belongs to login state 2, which this version leaves for the login window before drawing a frame.
    else if (Is(plugin, "ClientInfo") && Edited("QuitPrompt")) LiveInfo("quit.prompt", "@quit.never");
    else if ((Is(plugin, "LoginScreen") && !Edited("DisconnectToLogin")) || (Is(plugin, "ClientInfo") && !g_packetScene)) LiveInfo("hint.mouse.cancel", "");
  }

  // The service type the setting is about, when the player's own already behaves that way.
  void ChooseService(const char* plugin) {
    const int type = g_serviceType;
    int wanted = type;
    if (Is(plugin, "LoginBackground")) {
      // Draws the official services' overlay on the others.
      if (type != ServiceJapan && type != ServiceIndonesia && type != ServiceAustralia && type != ServiceChile && type != ServiceUae)
        wanted = ServiceFrance;
    } else if (Is(plugin, "CharacterDeletion")) {
      if (type == ServiceAmerica || type == ServiceGermany || type == ServiceBrazil) wanted = ServiceKorea;
    } else if ((Is(plugin, "LoginScreen") && Edited("DirectRegister")) || g_packetScene) {
      wanted = ServiceKorea;  // for the login packet: one of the services AlwaysSendLogin is about
    }
    if (wanted == type) return;
    Keep();
    g_serviceType = wanted;
  }

  Scenario g_scenario;
  unsigned g_next;
  unsigned g_previous;
  unsigned g_begin;
  unsigned g_ran;  // when the last step ran
  bool g_chosen;
}

// Installed in login workers only (RoPlugin_Init), for every plugin they show.
bool InstallLoginDemo(const RoHostApi* host) {
  g_host = host;
  // Chained, not replaced: the Interface demo also hooks SaveLogin and SendMsg. These detours end each chain.
  return ro::Hook(host, &UILoginWnd::SaveLogin, &LoginForm::SaveDetour, g_saveLogin, kOwner) &&
         ro::Hook(host, &UILoginWnd::LoadLogin, &LoginForm::LoadDetour, g_loadLogin, kOwner) &&
         ro::Hook(host, &UINewSelectCharWnd::SaveCurrentSlot, &SelectWindowHook::SaveSlotDetour, g_saveSlot, kOwner) &&
         ro::Hook(host, &CAccountLinkedUserDataMgr::Save, &AccountData::SaveDetour, g_saveAccount, kOwner) &&
         ro::Hook(host, &CCharacterLinkedUserDataMgr::Save, &CharacterData::SaveDetour, g_saveCharacter, kOwner) &&
         ro::HookVirtual<&CLoginMode::OnChangeState>(host, &LocalLogin::OnChangeStateDetour, g_changeState, kOwner) &&
         ro::HookVirtual<&CLoginMode::SendMsg>(host, &LocalLogin::SendMsgDetour, g_loginEvent, kOwner) &&
         ro::Hook(host, &CLoginMode::CheckConnectionTimeout, &LocalLogin::TimeoutDetour, g_timeout, kOwner) &&
         ro::Hook(host, &CModeMgr::Quit, &Manager::QuitDetour, g_quit, kOwner) &&
         ro::HookVirtual<&UINewSelectCharWnd::SendMsg>(host, &SelectWindowHook::SendMsgDetour, g_selectEvent, kOwner) &&
         ro::Hook(host, &UINewMakeCharWnd::UpdatePreviewResources, &MakeWindowHook::UpdateLookDetour, g_updateLook, kOwner) &&
         ro::Hook(host, static_cast<bool (ResourceMgr::*)(const char*)>(&ResourceMgr::Exists), &Files::ExistsDetour, g_exists, kOwner) &&
         ro::HookVirtual<&CConnection::Connect>(host, &Offline::ConnectDetour, g_connect, kOwner) &&
         ro::Hook(host, &CConnection::Send, &Offline::SendDetour, g_send, kOwner) &&
         ro::HookVirtual<&CGameMode::SendMsg>(host, &NoWorld::SendMsgDetour, g_worldEvent, kOwner) &&
         ro::HookSystem(host, "user32.dll", "MessageBoxA", &ReadDialog, g_messageBox, kOwner) &&
         ro::HookSystem(host, "shell32.dll", "ShellExecuteA", &OpenPage, g_shellExecute, kOwner) &&
         ro::HookSystem(host, "advapi32.dll", "RegSetValueExA", &SetRegistryValue, g_setValue, kOwner) &&
         ro::HookSystem(host, "ws2_32.dll", "connect", &RefuseConnect, g_socketConnect, kOwner) &&
         ro::HookSystem(host, "ws2_32.dll", "sendto", &RefuseSend, g_socketSend, kOwner) &&
         ro::HookSystem(host, "ws2_32.dll", "gethostbyname", &RefuseLookup, g_resolveHost, kOwner);
}

void StartLoginDemo() {
  PutBack();
  g_chosen = g_missingColour = g_webPage = g_packetScene = g_requestShown = false;
  g_next = g_previous = g_begin = g_ran = 0;
}

bool ShowsRequest(const char* plugin) { return Is(plugin, "ClientInfo"); }

bool RequestOverlay(int index, int viewportWidth, int viewportHeight, Overlay* out) {
  if (index || !g_requestShown) return false;
  // Above the login window, the list of servers and the refusal.
  g_request.Show((viewportWidth - g_request.Width()) / 2, viewportHeight / 40, out);
  return true;
}

void LoginDemo(CLoginMode* mode, const char* plugin, unsigned elapsedMs) {
  if (!g_chosen) {
    if (GetEnvironmentVariableA("RO_PREVIEW_SETTING", g_setting, sizeof(g_setting)) - 1 >= sizeof(g_setting) - 1) g_setting[0] = '\0';
    g_packetScene = Is(plugin, "ClientInfo") && (Edited("LoginVersionFlag") || Edited("AlwaysSendLogin") || Edited("SsoLogin") ||
                                                Edited("SsoTokenPassword") || Edited("VersionCashShopBits") || Edited("FixedServer"));
    ChooseService(plugin);
    g_missingColour = Is(plugin, "CharCreation") && Edited("HairColourGuard");
    g_scenario = Choose(plugin);
    Hint(plugin);
    g_chosen = true;
  }
  if (elapsedMs < g_previous) g_next = g_begin = g_ran = 0;  // the scene restarted
  g_previous = elapsedMs;
  if (UserInControl()) return;  // the screens are the user's from now on
  if (g_next < g_scenario.count) {
    // A step may open a modal box (Confirm, the e-mail prompt) whose loop pumps frames and calls back here, so the
    // index advances before the step runs and the nested calls answer the box.
    // A client that is late catches up, with time between two steps for the screen the first one opens.
    const Step& step = g_scenario.steps[g_next];
    const unsigned gap = g_next ? (std::min)(step.at - g_scenario.steps[g_next - 1].at, 100u) : 0;
    if (elapsedMs - g_begin >= step.at && elapsedMs - g_ran >= gap) {
      g_ran = elapsedMs;
      ++g_next;
      step.run(mode);
    }
  } else if (g_scenario.period && elapsedMs - g_begin >= g_scenario.period) {
    if (Modal()) {
      g_windowMgr.modalResponse = ID_CANCEL;
      return;
    }
    LiveInfo("login.game", nullptr);
    g_next = 0;
    g_begin += (elapsedMs - g_begin) / g_scenario.period * g_scenario.period;  // on the plan, without the missed rounds
  }
}

}  // namespace preview
