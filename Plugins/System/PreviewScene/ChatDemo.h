#pragma once

class CGameMode;
struct RoHostApi;

namespace preview {
  // The hooks of every chat demo, once per worker. Each passes through unless its own demo is running.
  bool InstallChatDemo(const RoHostApi* host);
  // Before each scene, also after an in-place switch.
  void StartChatDemo(const char* plugin);
  void ResetChatDemo();
  void ChatDemo(CGameMode* mode, const char* plugin, unsigned elapsedMs);
  // The chat window for a scene of another category, empty at the bottom of the screen. The user can write in it.
  void OpenChatWindow();
  // Writes a public line as the player does, through the game's checks. False when the game did not send it.
  bool SendPublicLine(CGameMode* mode, const char* text);
  // Going away with the last scene that reports in the chat: use LiveInfo.
  void ShowChat();
  // A whisper from a name that looks like a friend's or a guild member's.
  void LookalikeWhisper(bool guild);
  // Around the game's handling of Enter (LocalPlay). False when Enter is not for the chat of a chat scene.
  bool BeginTyping();
  void EndTyping();
  // Answers what the game sends while a typed line is handled: shows a public line, or gives the number of players.
  void AnswerChat(int bytes, const void* packet);
}
