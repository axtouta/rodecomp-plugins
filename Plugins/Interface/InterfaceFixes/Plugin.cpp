// Fixes for bugs of the original client's windows. Per setting:
// - HotkeyData: Capture, HasUserAssignments (CUserHotkeyMgr) and UIHotKeyWnd::ResetHotkeys build std::strings from
//   the Lua results of Get*HotKeyInfo, which are null when the script returns nil. While one of them runs,
//   lua_tolstring answers "" for a null result read the way LuaScript::Call reads it (negative index, no length; the
//   Lua library's own argument checks use positive indexes and still see null). LoadUserHotkeyTab applies saved entries
//   with index -1 when their description is empty: while it runs, ChangeUserHotkey drops entries without a valid index
//   or without both key and description. ExportUserHotkey saves a tab without hotkeys as null: it becomes [].
// - CloseHotkeysOnCancel: UIHotKeyWnd::SendMsg(ID_CANCEL) only clears the edits; the window is closed after it.
// - RememberGuildWindow: LoadUIRectInfo/SaveUIRectInfo handle every window's placement but guildWndInfo. Its values are
//   read and written next to GUILDHELPERWNDINFO.X, through the registry handle the game uses for that value: opening the
//   key here would miss SystemTweaks' HKLMtoHKCU, which only redirects calls made by the exe.
// - RestoreQuestWindow: SaveVisibleWindowIds knows the older quest windows, not WID_RENEWQUESTUI; it is added after.
// - OpenUntitledChatRooms: ReceiveChatRoomMemberList returns without a window unless the owner's actor has the room's
//   title. In that case only, the detour opens the room from the packet.
// - ShowChatRoomLimit: UIChatRoomChangeWnd::SendMsg(UM_SETINFO) always writes the last label; the right one is set after.
// - ReplaceNpcButtons: UISayDialogWnd::SendMsg adds a button on each UM_ENABLENEXTBUTTON/UM_ENABLECLOSEBUTTON; the
//   previous one (both use ID_NEXT) is deleted first.
// - KeepMergeOpen: ReceiveMergeItemResult closes the merge window whatever the result; refusals only show their message.
//   CMergeItemWnd::SendMsg(UM_REFRESH) is skipped for an item no longer in the inventory.
// - RefreshViewedEquipment: the six ReceiveEquipWindowMicroscope* toggle the window (CloseWindow, else EnsureWindow).
//   While one runs CloseWindow leaves that window alone, so EnsureWindow shows it, and it is redrawn. The four older
//   packets carry no body style and leave the previous player's in m_equipViewLook[9]; it is cleared.
// - KeepEnchantInfo: SetEnchantInfo ignores the packet in the result state (3 seconds). It is kept and applied when
//   OnProcess ends that state; any other way out of it (item removed, window closed) drops it.
//
// Restart-only: the game reads window placements once at startup, so RememberGuildWindow would silently not apply on a
// live load.
#include "RoPlugin.h"

#include "Client/Mode/CGameMode.h"
#include "Client/Session/Session.h"
#include "Contents/Actors/GameActor.h"
#include "Contents/Hotkeys/UserHotkeyMgr.h"
#include "Contents/Tables/MessageTable.h"
#include "Contents/UserData/AccountLinkedUserDataMgr.h"
#include "Contents/World/World.h"
#include "Network/Packets/NoticeEnums.h"
#include "Resource/MSGSTRINGID.h"
#include "UI/Chat/UIChatRoomMakeWnd.h"
#include "UI/Chat/UIChatRoomTitle.h"
#include "UI/Dialogs/UISayDialogWnd.h"
#include "UI/GameSettings/UIHotKeyWnd.h"
#include "UI/Items/MergeItemWnd.h"
#include "UI/Items/UIGradeEnchantWnd.h"
#include "UI/Text/UIStaticText.h"
#include "UI/Window/UIEnums.h"
#include "UI/Window/UIWindowMgr.h"
// Plugins get /I rodecomp/Source only.
#include "../ThirdParty/jsoncpp/include/json/value.h"
extern "C" {
#include "../ThirdParty/lua/src/lua.h"
}

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace {
  constexpr const char* kName = "InterfaceFixes";

  // Marks the time an outer detour runs, for the inner one that only acts then.
  struct Scope {
    explicit Scope(bool& flag) : flag(flag), previous(flag) { flag = true; }
    ~Scope() { flag = previous; }
    bool& flag;
    bool previous;
  };

  // HotkeyData

  bool g_readingHotkeys, g_loadingHotkeys;
  decltype(&lua_tolstring) g_toLString;
  decltype(&CUserHotkeyMgr::Capture) g_capture;
  decltype(&CUserHotkeyMgr::HasUserAssignments) g_hasAssignments;
  decltype(&CUserHotkeyMgr::ChangeUserHotkey) g_changeHotkey;
  decltype(&UIHotKeyWnd::ResetHotkeys) g_reloadHotkeys;
  decltype(&CAccountLinkedUserDataMgr::ExportUserHotkey) g_exportHotkeys;
  decltype(&CAccountLinkedUserDataMgr::LoadUserHotkeyTab) g_loadHotkeyTab;

  const char* ToLStringDetour(lua_State* state, int index, size_t* length) {
    const char* text = g_toLString(state, index, length);
    return !text && g_readingHotkeys && index < 0 && !length ? "" : text;
  }

  struct HotkeyMgrHook : CUserHotkeyMgr {
    void CaptureDetour() {
      Scope scope(g_readingHotkeys);
      (this->*g_capture)();
    }

    bool HasUserAssignmentsDetour() const {
      Scope scope(g_readingHotkeys);
      return (this->*g_hasAssignments)();
    }

    void ChangeUserHotkeyDetour(int tab, int index, int key1, int key2, const std::string& description) {
      if (g_loadingHotkeys && (index < 0 || (key1 == 0 && description.empty()))) {
        return;
      }
      (this->*g_changeHotkey)(tab, index, key1, key2, description);
    }
  };

  struct UserDataHook : CAccountLinkedUserDataMgr {
    void ExportDetour(Json::Value& data) {
      (this->*g_exportHotkeys)(data);
      Json::Value& tabs = data["UserHotkey_V2"];
      for (const char* name : {"SkillBar_1Tab", "SkillBar_2Tab", "InterfaceTab", "EmotionTab"}) {
        Json::Value& tab = tabs[name];
        if (tab.isNull()) {
          tab = Json::Value(Json::arrayValue);
        }
      }
    }

    void LoadTabDetour(Json::Value& values, int tab) {
      Scope scope(g_loadingHotkeys);
      (this->*g_loadHotkeyTab)(values, tab);
    }
  };

  decltype(&UIHotKeyWnd::SendMsg) g_hotkeySendMsg;

  struct HotkeyWndHook : UIHotKeyWnd {
    void ReloadDetour() {
      Scope scope(g_readingHotkeys);
      (this->*g_reloadHotkeys)();
    }

    // CloseHotkeysOnCancel
    int SendMsgDetour(UIWindow* sender, int message, std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
      const int result = (this->*g_hotkeySendMsg)(sender, message, a, b, c, d);
      if (message == UM_COMMAND && a == ID_CANCEL) {
        g_windowMgr.CloseWindow(WID_HOTKEYWND);
      }
      return result;
    }
  };

  // RememberGuildWindow

  bool g_loadingRects, g_savingRects;
  decltype(&::RegQueryValueExA) g_queryValue;
  decltype(&::RegSetValueExA) g_setValue;
  decltype(&UIWindowMgr::LoadUIRectInfo) g_loadRects;
  decltype(&UIWindowMgr::SaveUIRectInfo) g_saveRects;
  constexpr char kGuildAnchor[] = "GUILDHELPERWNDINFO.X";

  template <class Visit>
  void ForEachGuildValue(Visit visit) {
    GuildWndInfo& info = g_windowMgr.guildWndInfo;
    visit("GUILDWNDINFO.X", info.x);
    visit("GUILDWNDINFO.Y", info.y);
    visit("GUILDWNDINFO.W", info.width);
    visit("GUILDWNDINFO.H", info.height);
    visit("GUILDWNDINFO.TAB", info.tab);
  }

  LSTATUS WINAPI QueryValueDetour(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size) {
    if (g_loadingRects && name && std::strcmp(name, kGuildAnchor) == 0) {
      // An out-of-range placement is reset by the game when the window opens (GuildWndInfo::IsValid).
      ForEachGuildValue([key](const char* value, int& field) {
        DWORD stored = 0, storedType = 0, storedSize = sizeof(stored);
        if (g_queryValue(key, value, nullptr, &storedType, reinterpret_cast<BYTE*>(&stored), &storedSize) == ERROR_SUCCESS &&
            storedType == REG_DWORD) {
          field = static_cast<int>(stored);
        }
      });
    }
    return g_queryValue(key, name, reserved, type, data, size);
  }

  LSTATUS WINAPI SetValueDetour(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data, DWORD size) {
    if (g_savingRects && name && std::strcmp(name, kGuildAnchor) == 0) {
      ForEachGuildValue([key](const char* value, int& field) {
        g_setValue(key, value, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&field), sizeof(field));
      });
    }
    return g_setValue(key, name, reserved, type, data, size);
  }

  // RestoreQuestWindow, RefreshViewedEquipment

  bool g_viewingEquipment;
  decltype(&UIWindowMgr::SaveVisibleWindowIds) g_saveVisible;
  decltype(&UIWindowMgr::CloseWindow) g_closeWindow;

  struct WindowMgrHook : UIWindowMgr {
    void LoadRectsDetour() {
      Scope scope(g_loadingRects);
      (this->*g_loadRects)();
    }

    void SaveRectsDetour() {
      Scope scope(g_savingRects);
      (this->*g_saveRects)();
    }

    void SaveVisibleDetour() {
      (this->*g_saveVisible)();
      // The game keeps the previous list when so few windows exist (the map is not up).
      if (this->rendered.size() < 3) {
        return;
      }
      for (UIWindow* window : this->rendered) {
        if (window->geometry.id == WID_RENEWQUESTUI && window->geometry.visible) {
          this->savedWindowIds.push_back(WID_RENEWQUESTUI);
          return;
        }
      }
    }

    bool CloseWindowDetour(int id) {
      return !(g_viewingEquipment && id == WID_EQUIPWND_VIEWOTHER_1) && (this->*g_closeWindow)(id);
    }
  };

  // OpenUntitledChatRooms

#pragma pack(push, 1)
  struct ChatRoomMemberRecord {
    std::int32_t role;
    char name[24];
  };
  struct ChatRoomMemberListPacket {
    std::uint16_t packetType;
    std::int16_t length;
    std::uint32_t roomId;
  };
  struct MergeResultPacket {
    std::int16_t id;
    std::uint16_t index;
    std::uint16_t quantity;
    std::uint8_t result;
  };
#pragma pack(pop)
  static_assert(sizeof(ChatRoomMemberRecord) == 0x1C && sizeof(ChatRoomMemberListPacket) == 8 && sizeof(MergeResultPacket) == 7);

  constexpr int kDefaultRoomLimit = 20;

  using Receive = void (CGameMode::*)(const unsigned char*);
  Receive g_receiveMembers, g_receiveMerge, g_receiveEquipment[6];

  struct GameModeHook : CGameMode {
    bool HasRoomTitle(std::uint32_t roomId) const {
      const auto owner = this->chatRoomActorIds.find(roomId);
      if (owner == this->chatRoomActorIds.end()) {
        return false;
      }
      const CGameActor* actor = this->scene->GetGameActorByAID(owner->second);
      const auto* title = actor ? static_cast<const UIChatRoomTitle*>(actor->actorWindows[1]) : nullptr;
      return title && static_cast<std::uint32_t>(title->info.id) == roomId;
    }

    void ReceiveMembersDetour(const unsigned char* data) {
      const auto* packet = reinterpret_cast<const ChatRoomMemberListPacket*>(data);
      if (this->HasRoomTitle(packet->roomId)) {
        (this->*g_receiveMembers)(data);
        return;
      }
      this->isWaitingEnterRoom = 0;
      const int count = (packet->length - static_cast<int>(sizeof(*packet))) / static_cast<int>(sizeof(ChatRoomMemberRecord));
      const auto* members = reinterpret_cast<const ChatRoomMemberRecord*>(packet + 1);

      ChatRoomTitleInfo info;
      info.type = CHAT_ROOM_TYPE_PUBLIC;
      info.memberCount = count;
      info.memberLimit = kDefaultRoomLimit;
      info.id = static_cast<int>(packet->roomId);

      UIWindow* window = g_windowMgr.EnsureWindow(WID_CHATROOMWND);
      window->SendMsg(nullptr, UM_CLEARMEMBER, 0, 0, 0, 0);
      window->SendMsg(nullptr, UM_SETINFO, reinterpret_cast<std::intptr_t>(&info), 0, 0, 0);
      for (int i = 0; i < count; ++i) {
        char name[sizeof(members[i].name) + 1] = {};
        std::memcpy(name, members[i].name, sizeof(members[i].name));
        window->SendMsg(nullptr, UM_ADDMEMBER, reinterpret_cast<std::intptr_t>(name), members[i].role, 0, 0);
      }
      this->chatRoom = info;
    }

    // KeepMergeOpen
    void ReceiveMergeDetour(const unsigned char* data) {
      int text;
      switch (reinterpret_cast<const MergeResultPacket*>(data)->result) {
      case MERGE_ITEM_FAILED_NOT_MERGE:
        text = MSI_MERGE_ITEM_FAILED_NOT_MERGE;
        break;
      case MERGE_ITEM_FAILED_MAX_COUNT:
        text = MSI_MERGE_ITEM_FAILED_MAX_COUNT;
        break;
      default:
        (this->*g_receiveMerge)(data);
        return;
      }
      g_windowMgr.SendNotice(UIM_PUSHINTOCHATHISTORY, reinterpret_cast<std::intptr_t>(LookupMessage(text)), 0xFF, 0, 0, 0);
    }

    // RefreshViewedEquipment
    template <int Index, bool HasBodyStyle>
    void ReceiveEquipmentDetour(const unsigned char* data) {
      if (!HasBodyStyle) {
        g_session.m_equipViewLook[9] = 0;
      }
      {
        Scope scope(g_viewingEquipment);
        (this->*g_receiveEquipment[Index])(data);
      }
      if (UIWindow* window = g_windowMgr.LookupWindow(WID_EQUIPWND_VIEWOTHER_1)) {
        window->Invalidate();
      }
    }
  };

  decltype(&CMergeItemWnd::SendMsg) g_mergeSendMsg;

  struct MergeWndHook : CMergeItemWnd {
    int SendMsgDetour(UIWindow* sender, int message, std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
      if (message == UM_REFRESH && g_session.LookupClientItemByIdentity(a).itemIndex == 0) {
        return 0;
      }
      return (this->*g_mergeSendMsg)(sender, message, a, b, c, d);
    }
  };

  // ShowChatRoomLimit

  decltype(&UIChatRoomChangeWnd::SendMsg) g_roomSendMsg;

  struct RoomChangeHook : UIChatRoomChangeWnd {
    int SendMsgDetour(UIWindow* sender, int message, std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
      const int result = (this->*g_roomSendMsg)(sender, message, a, b, c, d);
      if (message == UM_SETINFO) {
        std::string label = std::to_string(this->m_limit) + " " + LookupMessage(MSI_COUNT_UNIT_OF_PEOPLE);
        for (std::size_t i = 0; i < this->m_limits.size(); ++i) {
          if (this->m_limits[i] == this->m_limit) {
            label = this->m_limitLabels[i];
          }
        }
        this->m_limitText->SetText(label.c_str(), 0);
        this->m_limitText->Invalidate();
      }
      return result;
    }
  };

  // ReplaceNpcButtons

  decltype(&UISayDialogWnd::SendMsg) g_saySendMsg;

  struct SayDialogHook : UISayDialogWnd {
    int SendMsgDetour(UIWindow* sender, int message, std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
      // While a mail is being written the game answers every message with a chat notice: don't cause a second one.
      if ((message == UM_ENABLENEXTBUTTON || message == UM_ENABLECLOSEBUTTON) && !g_windowMgr.rodexComposeWnd) {
        (this->*g_saySendMsg)(nullptr, UM_DELETE_BUTTON, ID_NEXT, 0, 0, 0);
      }
      return (this->*g_saySendMsg)(sender, message, a, b, c, d);
    }
  };

  // KeepEnchantInfo

  struct PendingEnchant {
    short index;
    int successRate;
    GradeEnchantInfo info;
    int option;
    int optionCount;
    std::vector<GradeEnchantMaterial> materials;
  };
  // The grade enchant window is a singleton.
  std::optional<PendingEnchant> g_pendingEnchant;
  decltype(&UIGradeEnchantWnd::SetEnchantInfo) g_setEnchantInfo;
  decltype(&UIGradeEnchantWnd::OnProcess) g_enchantProcess;

  struct EnchantHook : UIGradeEnchantWnd {
    void SetEnchantInfoDetour(short index, int successRate, int materialCount, GradeEnchantInfo info, int option, int optionCount,
                              const GradeEnchantMaterial* materials) {
      if (this->state == GRADEENCHANT_STATE_RESULT) {
        g_pendingEnchant = PendingEnchant{index, successRate, info, option, optionCount, {materials, materials + materialCount}};
        return;
      }
      (this->*g_setEnchantInfo)(index, successRate, materialCount, info, option, optionCount, materials);
    }

    void OnProcessDetour() {
      if (this->state != GRADEENCHANT_STATE_RESULT) {
        g_pendingEnchant.reset();
      }
      (this->*g_enchantProcess)();
      if (g_pendingEnchant && this->state == GRADEENCHANT_STATE_EMPTY) {
        const PendingEnchant pending = std::move(*g_pendingEnchant);
        g_pendingEnchant.reset();
        (this->*g_setEnchantInfo)(pending.index, pending.successRate, static_cast<int>(pending.materials.size()), pending.info,
                                  pending.option, pending.optionCount, pending.materials.data());
      }
    }
  };

  template <int Index, bool HasBodyStyle>
  bool HookEquipment(const RoHostApi* host, Receive target) {
    return ro::Hook(host, target, &GameModeHook::ReceiveEquipmentDetour<Index, HasBodyStyle>, g_receiveEquipment[Index], kName);
  }
}

RO_PLUGIN_EXPORT bool RoPlugin_Init(const RoHostApi* host) {
  if (host->version < 6) {
    host->Log("%s: needs RoPluginHost API 6 for settings, found %u", kName, host->version);
    return false;
  }
  bool any = false;
  const auto enabled = [&](const char* key) {
    const bool on = host->SettingBool(kName, key);
    any |= on;
    return on;
  };
  bool ok = true;

  if (enabled("HotkeyData")) {
    ok = ok && ro::Hook(host, &lua_tolstring, &ToLStringDetour, g_toLString, kName) &&
         ro::Hook(host, &CUserHotkeyMgr::Capture, &HotkeyMgrHook::CaptureDetour, g_capture, kName) &&
         ro::Hook(host, &CUserHotkeyMgr::HasUserAssignments, &HotkeyMgrHook::HasUserAssignmentsDetour, g_hasAssignments, kName) &&
         ro::Hook(host, &CUserHotkeyMgr::ChangeUserHotkey, &HotkeyMgrHook::ChangeUserHotkeyDetour, g_changeHotkey, kName) &&
         ro::Hook(host, &UIHotKeyWnd::ResetHotkeys, &HotkeyWndHook::ReloadDetour, g_reloadHotkeys, kName) &&
         ro::Hook(host, &CAccountLinkedUserDataMgr::ExportUserHotkey, &UserDataHook::ExportDetour, g_exportHotkeys, kName) &&
         ro::Hook(host, &CAccountLinkedUserDataMgr::LoadUserHotkeyTab, &UserDataHook::LoadTabDetour, g_loadHotkeyTab, kName);
  }
  if (enabled("CloseHotkeysOnCancel")) {
    ok = ok && ro::HookVirtual<&UIHotKeyWnd::SendMsg>(host, &HotkeyWndHook::SendMsgDetour, g_hotkeySendMsg, kName);
  }
  // PreviewScene replaces SaveUIRectInfo, which then cannot be hooked, so that a preview saves nothing.
  if (enabled("RememberGuildWindow") && !GetEnvironmentVariableA("RO_PREVIEW_PARENT", nullptr, 0)) {
    ok = ok && ro::Hook(host, &UIWindowMgr::LoadUIRectInfo, &WindowMgrHook::LoadRectsDetour, g_loadRects, kName) &&
         ro::Hook(host, &UIWindowMgr::SaveUIRectInfo, &WindowMgrHook::SaveRectsDetour, g_saveRects, kName) &&
         ro::HookSystem(host, "advapi32.dll", "RegQueryValueExA", &QueryValueDetour, g_queryValue, kName) &&
         ro::HookSystem(host, "advapi32.dll", "RegSetValueExA", &SetValueDetour, g_setValue, kName);
  }
  if (enabled("RestoreQuestWindow")) {
    ok = ok && ro::Hook(host, &UIWindowMgr::SaveVisibleWindowIds, &WindowMgrHook::SaveVisibleDetour, g_saveVisible, kName);
  }
  if (enabled("OpenUntitledChatRooms")) {
    ok = ok && ro::Hook(host, &CGameMode::ReceiveChatRoomMemberList, &GameModeHook::ReceiveMembersDetour, g_receiveMembers, kName);
  }
  if (enabled("ShowChatRoomLimit")) {
    ok = ok && ro::HookVirtual<&UIChatRoomChangeWnd::SendMsg>(host, &RoomChangeHook::SendMsgDetour, g_roomSendMsg, kName);
  }
  if (enabled("ReplaceNpcButtons")) {
    ok = ok && ro::HookVirtual<&UISayDialogWnd::SendMsg>(host, &SayDialogHook::SendMsgDetour, g_saySendMsg, kName);
  }
  if (enabled("KeepMergeOpen")) {
    ok = ok && ro::Hook(host, &CGameMode::ReceiveMergeItemResult, &GameModeHook::ReceiveMergeDetour, g_receiveMerge, kName) &&
         ro::HookVirtual<&CMergeItemWnd::SendMsg>(host, &MergeWndHook::SendMsgDetour, g_mergeSendMsg, kName);
  }
  if (enabled("RefreshViewedEquipment")) {
    ok = ok && ro::Hook(host, &UIWindowMgr::CloseWindow, &WindowMgrHook::CloseWindowDetour, g_closeWindow, kName) &&
         HookEquipment<0, false>(host, &CGameMode::ReceiveEquipWindowMicroscope) &&
         HookEquipment<1, false>(host, &CGameMode::ReceiveEquipWindowMicroscope2) &&
         HookEquipment<2, false>(host, &CGameMode::ReceiveEquipWindowMicroscopeV5) &&
         HookEquipment<3, false>(host, &CGameMode::ReceiveEquipWindowMicroscopeV6) &&
         HookEquipment<4, true>(host, &CGameMode::ReceiveEquipWindowMicroscopeV7) &&
         HookEquipment<5, true>(host, &CGameMode::ReceiveEquipWindowMicroscopeV8);
  }
  if (enabled("KeepEnchantInfo")) {
    ok = ok && ro::Hook(host, &UIGradeEnchantWnd::SetEnchantInfo, &EnchantHook::SetEnchantInfoDetour, g_setEnchantInfo, kName) &&
         ro::HookVirtual<&UIGradeEnchantWnd::OnProcess>(host, &EnchantHook::OnProcessDetour, g_enchantProcess, kName);
  }
  if (!any) {
    host->Log("%s: every setting is off, nothing to do", kName);
  }
  return ok;
}
