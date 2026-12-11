#pragma once
#include "transition.h"
namespace ballpaper {
// The original Studio slats shader, with the same image on both faces and an alpha background.
// Returned premultiplied texture is valid until the next call on this backend.
TextureHandle slatExpansionTexture(RenderBackend&, TextureHandle, float progress, float width, float height, float scale);
}
