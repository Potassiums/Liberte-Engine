#pragma once
// How a texture, a font or the ground of a terrain looks as a small picture, in the screen's numbers. Any thread may
// make one.
#include "Engine/Assets/Texture.h"
#include "Engine/Interface/Font.h"
#include "Engine/Terrain/Ground.h"

#include <memory>

namespace Engine::Editor::Ui
{

// The same texture with no side longer than `most` pixels, light as a screen would show it. A sprite of it is as large
// as before. One that is cut into frames is only halved, for as long as each frame has as many pixels and whole ones.
std::shared_ptr<const Texture> Shrunk(std::shared_ptr<const Texture> texture, uint32_t most);
// As it lies in the Content Browser: `side` pixels long, on a chequered ground where one sees through it. If it is
// pixelated, each of its pixels is a square of whole ones. Not of light: Shrunk comes first.
Image PictureOfTexture(const Texture& texture, uint32_t side);
// "Aa" in its letters. Nothing if it has none for that.
Image PictureOfFont(const Font& font, uint32_t side);
// Seen from above with -Z up, in the colours that a new terrain has and with light from the upper left.
Image PictureOfGround(const Ground& ground, uint32_t side);

} // namespace Engine::Editor::Ui
