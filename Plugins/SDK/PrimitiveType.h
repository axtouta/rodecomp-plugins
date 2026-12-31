// Names for RenderCommand::primitiveType, so a plugin that queues or reads the game's draw commands needs no graphics
// API header. The game stores plain numbers there and every renderer reads them the same way.
#ifndef RAGEXE_PLUGIN_SDK_PRIMITIVETYPE_H
#define RAGEXE_PLUGIN_SDK_PRIMITIVETYPE_H

#include <cstdint>

namespace ro {
  enum PrimitiveType : std::uint32_t {
    kTriangleList = 4,   // three vertices (or indices) per triangle; what RenderCommand's constructor sets
    kTriangleStrip = 5,  // each vertex after the second adds a triangle; what RenderPrimitive's quads are
  };
}

#endif
