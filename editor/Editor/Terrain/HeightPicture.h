#pragma once
// Pictures that say how high the land is, as other programs make them: black is the lowest place, white the highest.
#include "Engine/Core/Image.h"
#include "Engine/Terrain/HeightGrid.h"

namespace Engine::Editor
{

struct HeightPictureOptions
{
	uint32_t RawWidth = 0; // How many numbers of a .raw file make a row. 0: it is square.
	bool IsBigEndian = false;
};
// A PNG, or a .raw or .r16 file, which is nothing but numbers of sixteen bits.
Result<GreyImage> ReadHeightPicture(const std::filesystem::path& path, const HeightPictureOptions& options);

// How many cells a terrain gets to show as much as there is in it. A picture that is larger than a terrain can be keeps
// its form.
ivec2 CellsFor(uvec2 pixels);
inline ivec2 CellsFor(const GreyImage& picture)
{
	return CellsFor(uvec2(picture.Width, picture.Height));
}

// Its heights between those of black and white for so many cells, from edge to edge. If it has more pixels than that,
// each height is a mean of those around it.
HeightGrid HeightsOf(const GreyImage& picture, float lowest, float highest, ivec2 cells, bool flipsZ);

} // namespace Engine::Editor
