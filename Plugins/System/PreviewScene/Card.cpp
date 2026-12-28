#include "Card.h"
#include "OverlayApi.h"

#include "Render/DeviceContext/DCBitmap.h"
#include "Render/Text/TextContext.h"

#include <cstring>
#include <windows.h>

namespace preview {
namespace {
  constexpr int kFont = 1;  // fixed: family 0 changes with the client's language

  // CDCBitmap::Fill and GDI take red in the low byte.
  constexpr COLORREF Native(std::uint32_t color) { return RGB(color >> 16 & 255, color >> 8 & 255, color & 255); }
}

void Card::Begin(int width, int height, std::uint32_t color) {
  if (!m_surface || m_width != width || m_height != height) {
    delete m_surface;
    m_surface = CreateBitmapDC(width, height, false);
    m_width = width;
    m_height = height;
  }
  m_surface->Fill(nullptr, 0xFF000000u | Native(color));
}

void Card::Fill(int x, int y, int width, int height, std::uint32_t color) {
  const RECT area{x, y, x + width, y + height};
  if (width > 0 && height > 0) m_surface->Fill(&area, 0xFF000000u | Native(color));
}

int Card::TextWidth(int height, const char* text) {
  TextContext context(*m_surface);
  context.SetFont(kFont, height, 1, 0);
  SIZE size{};
  context.Measure(text, static_cast<int>(std::strlen(text)), &size);
  return size.cx;
}

void Card::Text(int x, int y, int height, std::uint32_t color, const char* text) {
  TextContext context(*m_surface);
  context.SetFont(kFont, height, 1, 0);
  context.SetColor(Native(color));
  context.Draw(x, y, text, static_cast<int>(std::strlen(text)));
}

void Card::Finish() {
  GdiFlush();
  // Windows draws text without alpha.
  const BitmapPixels& bitmap = m_surface->m_bitmap;
  for (std::uint32_t i = 0; i < bitmap.width * bitmap.height; ++i) bitmap.pixels[i] |= 0xFF000000u;
  ++m_revision;
}

void Card::Show(int x, int y, Overlay* out) const {
  const BitmapPixels& bitmap = m_surface->m_bitmap;
  *out = {x, y, m_width, m_height, bitmap.pixels, static_cast<int>(bitmap.width), m_revision};
}
}
