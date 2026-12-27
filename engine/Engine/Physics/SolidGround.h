#pragma once
// What is solid of the ground of a terrain: for each of its blocks the triangles between its heights.
//
// A large terrain has a thousand blocks, and each takes a millisecond or so. So they are kept beside the assets, each
// for as long as the block is there that it was made from: a game that is begun again finds everything, and whoever
// digs waits only for the blocks that this has made new.
#include "Engine/Assets/Asset.h"
#include "Engine/Terrain/Ground.h"

#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace JPH
{
class Shape;
}

namespace Engine
{

class SolidGround
{
public:
	static constexpr const char* s_KeptName = "SolidGround"; // AssetView::Kept

	explicit SolidGround(const AssetView& assets);

	// One for each block, in their order. `spacing`: how wide a cell is, in metres. Each is seen from the middle of its
	// block, at the lowest of its heights: counted from far away the borders of two would not lie on each other.
	std::vector<std::shared_ptr<const JPH::Shape>> Make(const Ground& ground, float spacing);

	size_t CountMade() const { return m_MadeCount; } // How many had to be worked out. For tests.
	size_t CountKept() const { return m_Kept.size(); }

private:
	using Key = std::pair<const HeightBlock*, float>;
	struct Kept
	{
		std::weak_ptr<const HeightBlock> Block; // Once it is gone, another one may come to lie where it was.
		std::shared_ptr<const JPH::Shape> Shape;
		uint64_t LastUse = 0;
	};
	void DropOld();

	std::map<Key, Kept> m_Kept;
	uint64_t m_Uses = 0;
	size_t m_MadeCount = 0;
};

} // namespace Engine
