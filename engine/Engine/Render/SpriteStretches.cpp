#include "Engine/Render/SpriteStretches.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>

namespace Engine
{

void SpriteStretches::Follow(const World& world, const std::function<bool(uint32_t entry)>& isPlain)
{
	if (m_World == world.Number() && m_Revision == world.Revision())
		return;
	m_World = world.Number();
	m_Revision = world.Revision();
	m_Stretches.clear();
	m_Batches.clear();
	const std::vector<World::OutlineEntry>& outline = world.Outline();
	const World::Lookup<SpriteRenderer> sprites(world);
	const World::Lookup<Transform> transforms(world);
	if (outline.size() < BatchSize)
		return;
	m_IsPlain.resize(outline.size());
	m_Entries.resize(outline.size());
	ForEachBatchInParallel(outline.size(), BatchSize,
		[&](size_t first, size_t end)
		{
			for (size_t i = first; i < end; i++)
			{
				m_IsPlain[i] = isPlain(static_cast<uint32_t>(i));
				m_Entries[i] = {transforms.TryGet(outline[i].At), sprites.TryGet(outline[i].At)};
			}
		});
	const auto count = static_cast<uint32_t>(outline.size());
	for (uint32_t first = 0, end = 0; first < count; first = end + 1)
	{
		end = first;
		while (end < count && m_IsPlain[end])
			end++;
		if (end - first < BatchSize)
			continue;
		Stretch stretch{first, end, outline[first].Depth, 0, static_cast<uint32_t>(m_Batches.size()), 0};
		for (uint32_t i = first; i < end; i++)
		{
			stretch.Lowest = std::min(stretch.Lowest, outline[i].Depth);
			if ((i - first) % BatchSize == 0)
				m_Batches.push_back({i, std::min(i + BatchSize, end), stretch.Lowest, stretch.Sprites});
			stretch.Sprites += m_Entries[i].Sprite != nullptr;
		}
		stretch.EndBatch = static_cast<uint32_t>(m_Batches.size());
		m_Stretches.push_back(stretch);
	}
}

} // namespace Engine
