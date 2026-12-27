#include "Editor/Terrain/GroundSize.h"

#include <map>

namespace Engine::Editor
{

Ground Resized(const Ground& ground, const GroundMargins& margins)
{
	const ivec2 blocks = margins.Blocks(ground);
	std::vector<Ground::HeightsPointer> heights;
	std::vector<Ground::LayersPointer> layers;
	// Beyond a side they are the same all the way outwards.
	std::map<std::pair<int, int>, std::pair<Ground::HeightsPointer, Ground::LayersPointer>> beyond;
	for (int z = 0; z < blocks.y; z++)
		for (int x = 0; x < blocks.x; x++)
		{
			const ivec2 block = glm::clamp(ivec2(x - margins.West, z - margins.North), ivec2(-1), ground.Blocks());
			const bool isOld =
				glm::all(glm::greaterThanEqual(block, ivec2(0))) && glm::all(glm::lessThan(block, ground.Blocks()));
			if (isOld)
			{
				heights.push_back(ground.HeightBlocks()[ground.PlaceOf(block)]);
				layers.push_back(ground.LayerBlocks()[ground.PlaceOf(block)]);
				continue;
			}
			auto& [newHeights, newLayers] = beyond[{block.x, block.y}];
			if (!newHeights)
			{
				const ivec2 low = block * Ground::BlockCells;
				std::vector<float> corners;
				corners.reserve(HeightBlock::Count);
				for (int row = 0; row < HeightBlock::Corners; row++)
					for (int column = 0; column < HeightBlock::Corners; column++)
						corners.push_back(ground.CornerAt(low + ivec2(column, row)));
				LayerBlock cells;
				cells.Shares.reserve(LayerBlock::Count);
				for (int row = 0; row < LayerBlock::Cells; row++)
					for (int column = 0; column < LayerBlock::Cells; column++)
						cells.Shares.push_back(ground.SharesIn(low + ivec2(column, row)));
				newHeights = std::make_shared<const HeightBlock>(std::move(corners));
				newLayers = std::make_shared<const LayerBlock>(std::move(cells));
			}
			heights.push_back(newHeights);
			layers.push_back(newLayers);
		}
	return Ground(blocks, std::move(heights), std::move(layers)).WithOrigin(margins.Origin(ground));
}

} // namespace Engine::Editor
