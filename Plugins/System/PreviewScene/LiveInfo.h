#pragma once

#include <cstddef>

// What a scene tells the user in words or numbers. The manager draws it beside the scene, in its own language: never
// write such text to the game's chat. Game thread only.
namespace preview {
  // Sets the row `key`, in place if the scene already shows it; a null value removes it. The label is the manager's
  // text "live.<key>". `value` is shown as it is ("73"), or, as "@word" or "@word:73", as the text "live.word" with {n}
  // replaced. A key "hint.<input>" is a suggestion to the user ("hint.wheel"): it has an icon and no value ("").
  void LiveInfo(const char* key, const char* value);
  void LiveInfo(const char* key, int value);
  void ClearLiveInfo();

  // The rows as "key\tvalue\n", zero-filled up to `size`. Rows that do not fit are left out.
  void WriteLiveInfo(char* out, std::size_t size);
}
