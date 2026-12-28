// The depth constant CRenderer::Project compiles in (it has no global to read): a point at view depth d gets
// z = (d - kNearDepth) * 1.0067114 / d and rhw = 1 / d. Header only: usable without depending on GraphicsCore.
#ifndef RAGEXE_PLUGIN_GRAPHICSCORE_PROJECTION_H
#define RAGEXE_PLUGIN_GRAPHICSCORE_PROJECTION_H

inline constexpr float kNearDepth = 10.0f;

#endif
