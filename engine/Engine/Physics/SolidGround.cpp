#include "Engine/Physics/SolidGround.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Physics/JoltTypes.h"

#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>

#include <algorithm>
#include <cassert>

namespace Engine
{

namespace
{

// How many of those that nobody uses at the moment are kept: some 100 MB, twice as many as the largest terrain has.
constexpr size_t s_MostUnused = 2 * size_t(Ground::MostBlocks) * Ground::MostBlocks;

std::shared_ptr<const JPH::Shape> MakeField(const HeightBlock& block, float spacing)
{
	// Which edges stand out so much that something can catch on them is decided here, from how steep things really are.
	// So the spacing has to be in it, and not around it as the entity's scale.
	const float half = HeightBlock::Cells / 2 * spacing;
	JPH::HeightFieldShapeSettings settings;
	settings.mOffset = {-half, 0, -half};
	settings.mScale = {spacing, 1, spacing};
	settings.mSampleCount = HeightBlock::Corners;
	settings.mBlockSize = 4;
	settings.mBitsPerSample = 16; // With 8 a slope would be out by millimetres, and the borders of blocks as well.
	settings.mHeightSamples.reserve(HeightBlock::Count);
	const float lowest = block.Whole().Lowest;
	for (const float height : block.Heights())
		settings.mHeightSamples.push_back(height - lowest);
	const JPH::Shape::ShapeResult made = settings.Create();
	assert(made.IsValid());
	return Hold(*made.Get());
}

} // namespace

SolidGround::SolidGround(const AssetView&)
{
	PrepareJolt();
}

std::vector<std::shared_ptr<const JPH::Shape>> SolidGround::Make(const Ground& ground, float spacing)
{
	m_Uses++;
	std::vector<std::pair<const HeightBlock*, Kept*>> missing;
	for (const Ground::HeightsPointer& block : ground.HeightBlocks())
	{
		Kept& kept = m_Kept[{block.get(), spacing}];
		if (kept.LastUse == m_Uses)
			continue; // All flat ones are the same.
		kept.LastUse = m_Uses;
		if (kept.Shape && kept.Block.lock() == block)
			continue;
		kept.Block = block;
		missing.emplace_back(block.get(), &kept);
	}
	ForEachInParallel(
		missing.size(), [&](size_t i) { missing[i].second->Shape = MakeField(*missing[i].first, spacing); });
	m_MadeCount += missing.size();

	std::vector<std::shared_ptr<const JPH::Shape>> out;
	out.reserve(ground.HeightBlocks().size());
	for (const Ground::HeightsPointer& block : ground.HeightBlocks())
		out.push_back(m_Kept.at({block.get(), spacing}).Shape);
	if (!missing.empty())
		DropOld();
	return out;
}

void SolidGround::DropOld()
{
	std::erase_if(m_Kept, [](const auto& entry) { return entry.second.Block.expired(); });
	std::vector<std::pair<uint64_t, Key>> unused;
	for (const auto& [key, kept] : m_Kept)
		if (kept.Shape->GetRefCount() <= 1)
			unused.emplace_back(kept.LastUse, key);
	if (unused.size() <= s_MostUnused)
		return;
	std::ranges::sort(unused);
	unused.resize(unused.size() - s_MostUnused / 2);
	for (const auto& [use, key] : unused)
		m_Kept.erase(key);
}

} // namespace Engine
