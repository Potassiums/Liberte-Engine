#pragma once
#include "Engine/Render/CompressedTexture.h"

namespace Engine::Editor
{

uvec2 LimitedSize(uvec2 original, uint32_t limit);
// The description says which format and size are wanted. Always start from the original pixels.
CompressedTexture EncodeTexture(const Image& source, const TextureDescription& description);

} // namespace Engine::Editor
