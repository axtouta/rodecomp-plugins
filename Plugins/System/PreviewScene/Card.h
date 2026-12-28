#pragma once

#include <cstdint>

class CDCBitmap;

namespace preview {
  struct Overlay;

  // An opaque picture drawn once with the game's own text, then shown over a scene as an overlay (OverlayApi.h). For
  // what a setting changes outside the picture: sizes, or what is sent. Numbers and protocol names only: words go to
  // LiveInfo, which the manager translates. Colours are 0xRRGGBB.
  class Card {
  public:
    // Clears it to `color`, in a new size if needed.
    void Begin(int width, int height, std::uint32_t color);
    void Fill(int x, int y, int width, int height, std::uint32_t color);
    int TextWidth(int height, const char* text);
    void Text(int x, int y, int height, std::uint32_t color, const char* text);
    // Ends the drawing.
    void Finish();
    void Show(int x, int y, Overlay* out) const;
    int Width() const { return m_width; }
    int Height() const { return m_height; }

  private:
    CDCBitmap* m_surface;  // for the worker's life: a memory bitmap, without a texture of the renderer
    int m_width, m_height;
    unsigned m_revision;
  };
}
