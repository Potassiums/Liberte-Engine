#pragma once
// Finds out which tile of an auto tile is an edge, a corner or the center, so that nobody has to say it for each of 47.
// It is read off the pixels at the borders of the tiles, so it does not matter in which order a sheet has them. Where
// the pixels do not tell, their arrangement does.
#include "Engine/Assets/SpriteSheet.h"

#include <span>
#include <vector>

namespace Engine::Editor
{

struct FoundAutoTile
{
	// In the order in which they were given. Tiles with nothing in them are left out.
	std::vector<AutoTileFrame> Frames;
	bool IsSure = false; // False: guessed, so somebody should look at it.
};

inline constexpr size_t s_MostAutoTileFrames = 256; // Of one auto tile. Each is compared with each.
// `frames`: numbers that the sheet has.
FoundAutoTile FindAutoTile(const Image& picture, const SpriteSheet& sheet, std::span<const int> frames);
// The other auto tile that this one shows beyond its edges. Empty: none, or it cannot be told.
std::string FindAgainst(const Image& picture, const SpriteSheet& sheet, const AutoTile& tile);

} // namespace Engine::Editor
