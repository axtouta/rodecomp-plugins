#include "LiveInfo.h"

#include <cstdio>
#include <cstring>

namespace preview {
namespace {
  struct Row {
    char key[32];
    char value[64];
  };
  Row rows[8];
  std::size_t count;
}

void LiveInfo(const char* key, const char* value) {
  std::size_t i = 0;
  while (i < count && std::strcmp(rows[i].key, key)) ++i;
  if (!value) {
    if (i == count) return;
    std::memmove(rows + i, rows + i + 1, (count - i - 1) * sizeof(Row));
    --count;
    return;
  }
  if (i == count) {
    if (count == sizeof(rows) / sizeof(rows[0])) return;
    std::snprintf(rows[count++].key, sizeof(Row::key), "%s", key);
  }
  std::snprintf(rows[i].value, sizeof(Row::value), "%s", value);
}

void LiveInfo(const char* key, int value) {
  char text[16];
  std::snprintf(text, sizeof(text), "%d", value);
  LiveInfo(key, text);
}

void ClearLiveInfo() { count = 0; }

void WriteLiveInfo(char* out, std::size_t size) {
  std::memset(out, 0, size);
  std::size_t used = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t length = std::strlen(rows[i].key) + std::strlen(rows[i].value) + 2;
    if (used + length >= size) return;
    std::snprintf(out + used, size - used, "%s\t%s\n", rows[i].key, rows[i].value);
    used += length;
  }
}
}
