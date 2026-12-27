#include "Engine/Terrain/Ground.h"

#include "Engine/Core/Parallel.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace Engine
{

namespace
{

constexpr int s_BlockLevel = HeightBlock::Levels - 1; // Its squares are whole blocks.

// How many squares there are before those of a level, and to each side of it, in one block.
constexpr int SquaresAcross(int level)
{
	return HeightBlock::Cells / (HeightBlock::FinestSpan << level);
}
constexpr size_t FirstSpan(int level)
{
	size_t first = 0;
	for (int i = 0; i < level; i++)
		first += static_cast<size_t>(SquaresAcross(i)) * SquaresAcross(i);
	return first;
}

// The same for squares of whole blocks.
ivec2 BlocksAcross(ivec2 blocks, int level)
{
	const int each = 1 << (level - s_BlockLevel);
	return (blocks + each - 1) / each;
}

template <class T>
void ForEachMaybeInParallel(const std::vector<T>& list, const std::function<void(size_t)>& function)
{
	if (list.size() >= 6)
		ForEachInParallel(list.size(), function);
	else
		for (size_t i = 0; i < list.size(); i++)
			function(i);
}

// The height above the ground along a ray in one of a cell's two triangles.
struct CellHeights
{
	float H00, H10, H01, H11; // x first.

	float At(float x, float z, bool isFirst) const // From the cell's corner.
	{
		return isFirst ? H00 + z * (H01 - H00) + x * (H11 - H01) : H00 + x * (H10 - H00) + z * (H11 - H10);
	}
};

} // namespace

HeightBlock::HeightBlock(float height)
	: HeightBlock(std::vector<float>(Count, height))
{
}

HeightBlock::HeightBlock(std::vector<float>&& heights)
	: m_Heights(std::move(heights))
{
	assert(m_Heights.size() == Count);
	m_Spans.resize(FirstSpan(Levels));
	for (int z = 0; z < SquaresAcross(0); z++)
		for (int x = 0; x < SquaresAcross(0); x++)
		{
			HeightSpan& span = m_Spans[static_cast<size_t>(z) * SquaresAcross(0) + x];
			for (int row = 0; row <= FinestSpan; row++)
				for (int column = 0; column <= FinestSpan; column++)
					span.Add(At(x * FinestSpan + column, z * FinestSpan + row));
		}
	for (int level = 1; level < Levels; level++)
		for (int z = 0; z < SquaresAcross(level); z++)
			for (int x = 0; x < SquaresAcross(level); x++)
			{
				HeightSpan& span = m_Spans[FirstSpan(level) + static_cast<size_t>(z) * SquaresAcross(level) + x];
				for (int part = 0; part < 4; part++)
					span.Add(SpanOf(level - 1, x * 2 + (part & 1), z * 2 + (part >> 1)));
			}
}

HeightSpan HeightBlock::SpanOf(int level, int x, int z) const
{
	return m_Spans[FirstSpan(level) + static_cast<size_t>(z) * SquaresAcross(level) + static_cast<size_t>(x)];
}

Ground::Ground(ivec2 blocks, float height)
	: Ground(blocks,
		  std::vector<HeightsPointer>(
			  static_cast<size_t>(blocks.x) * blocks.y, std::make_shared<const HeightBlock>(height)),
		  std::vector<LayersPointer>(static_cast<size_t>(blocks.x) * blocks.y,
			  std::make_shared<const LayerBlock>(
				  LayerBlock{std::vector<LayerShares>(LayerBlock::Count, LayerShares{255, 0, 0, 0})})))
{
}

Ground::Ground(ivec2 blocks, std::vector<HeightsPointer> heights, std::vector<LayersPointer> layers)
	: m_Blocks(blocks),
	  m_Origin(blocks * (BlockCells / 2)),
	  m_Heights(std::move(heights)),
	  m_Layers(std::move(layers))
{
	assert(blocks.x >= 1 && blocks.y >= 1 && blocks.x <= MostBlocks && blocks.y <= MostBlocks);
	assert(m_Heights.size() == static_cast<size_t>(blocks.x) * blocks.y && m_Layers.size() == m_Heights.size());
	FindSpans();
}

void Ground::FindSpans()
{
	m_Spans.clear();
	for (int level = s_BlockLevel + 1; level < Levels; level++)
	{
		const ivec2 across = BlocksAcross(m_Blocks, level);
		for (int z = 0; z < across.y; z++)
			for (int x = 0; x < across.x; x++)
			{
				HeightSpan span;
				for (int part = 0; part < 4; part++)
					span.Add(SpanOf(level - 1, {x * 2 + (part & 1), z * 2 + (part >> 1)}));
				m_Spans.push_back(span);
			}
	}
}

HeightSpan Ground::SpanOf(int level, ivec2 square) const
{
	if (square.x < 0 || square.y < 0)
		return {};
	if (level <= s_BlockLevel)
	{
		const int across = SquaresAcross(level);
		const ivec2 block = square / across;
		if (block.x >= m_Blocks.x || block.y >= m_Blocks.y)
			return {};
		return m_Heights[PlaceOf(block)]->SpanOf(level, square.x % across, square.y % across);
	}
	size_t first = 0;
	for (int i = s_BlockLevel + 1; i < level; i++)
	{
		const ivec2 across = BlocksAcross(m_Blocks, i);
		first += static_cast<size_t>(across.x) * across.y;
	}
	const ivec2 across = BlocksAcross(m_Blocks, level);
	if (square.x >= across.x || square.y >= across.y)
		return {};
	return m_Spans[first + static_cast<size_t>(square.y) * across.x + square.x];
}

float Ground::CornerAt(ivec2 corner) const
{
	corner = glm::clamp(corner, ivec2(0), Cells());
	const ivec2 block = glm::min(corner / BlockCells, m_Blocks - 1);
	const ivec2 inside = corner - block * BlockCells;
	return m_Heights[PlaceOf(block)]->At(inside.x, inside.y);
}

LayerShares Ground::SharesIn(ivec2 cell) const
{
	cell = glm::clamp(cell, ivec2(0), Cells() - 1);
	const ivec2 block = cell / BlockCells, inside = cell - block * BlockCells;
	return m_Layers[PlaceOf(block)]->Shares[static_cast<size_t>(inside.y) * BlockCells + inside.x];
}

std::optional<float> Ground::HeightAt(vec2 place) const
{
	const vec2 size(Cells());
	if (IsEmpty() || !(place.x >= 0 && place.y >= 0 && place.x <= size.x && place.y <= size.y))
		return {};
	const ivec2 cell = glm::min(ivec2(place), Cells() - 1);
	const vec2 inside = place - vec2(cell);
	const CellHeights heights{
		CornerAt(cell), CornerAt(cell + ivec2(1, 0)), CornerAt(cell + ivec2(0, 1)), CornerAt(cell + ivec2(1, 1))};
	return heights.At(inside.x, inside.y, inside.x <= inside.y);
}

std::optional<vec2> Ground::SlopeAt(vec2 place) const
{
	if (!HeightAt(place))
		return {};
	const ivec2 cell = glm::min(ivec2(place), Cells() - 1);
	const vec2 inside = place - vec2(cell);
	const float h00 = CornerAt(cell), h11 = CornerAt(cell + ivec2(1, 1));
	if (inside.x <= inside.y)
	{
		const float h01 = CornerAt(cell + ivec2(0, 1));
		return vec2(h11 - h01, h01 - h00);
	}
	const float h10 = CornerAt(cell + ivec2(1, 0));
	return vec2(h10 - h00, h11 - h10);
}

std::optional<GroundHit> Ground::CastRay(const Ray& ray, float farthest) const
{
	const vec3 from = ray.From, along = ray.Direction;
	if (IsEmpty() || !std::isfinite(from.x + from.y + from.z + along.x + along.y + along.z) || along == vec3(0))
		return {};
	const auto hitAt = [&](float distance, float height)
	{ return GroundHit{distance, {from.x + along.x * distance, height, from.z + along.z * distance}}; };
	if (along.x == 0 && along.z == 0)
	{
		const std::optional<float> height = HeightAt({from.x, from.z});
		if (!height || along.y > 0 || from.y < *height)
			return {};
		const float distance = (*height - from.y) / along.y;
		return distance <= farthest ? std::optional(hitAt(distance, *height)) : std::nullopt;
	}

	// How far above the ground the ray is changes steadily, also from one triangle to the next. It meets the ground
	// where that goes from above 0 to below. So it cannot slip through where triangles meet, as it could if each was
	// tried by itself.
	const auto march = [&](ivec2 square, float enter, float leave) -> std::optional<GroundHit>
	{
		const ivec2 low = square * HeightBlock::FinestSpan, high = low + HeightBlock::FinestSpan - 1;
		const vec2 start(from.x + along.x * enter, from.z + along.z * enter);
		ivec2 cell = glm::clamp(ivec2(glm::floor(start)), low, high);
		const ivec2 step(along.x > 0 ? 1 : -1, along.z > 0 ? 1 : -1);
		float at = enter;
		while (at <= leave)
		{
			// Where it leaves this cell, and through which side.
			const auto until = [&](int axis, float origin, float direction)
			{
				if (direction == 0)
					return std::numeric_limits<float>::infinity();
				return (static_cast<float>(cell[axis] + (direction > 0 ? 1 : 0)) - origin) / direction;
			};
			const float alongX = until(0, from.x, along.x), alongZ = until(1, from.z, along.z);
			const float end = std::max(at, std::min({alongX, alongZ, leave}));
			const CellHeights heights{CornerAt(cell), CornerAt(cell + ivec2(1, 0)), CornerAt(cell + ivec2(0, 1)),
				CornerAt(cell + ivec2(1, 1))};
			const auto inside = [&](float distance)
			{
				return vec2(from.x + along.x * distance - static_cast<float>(cell.x),
					from.z + along.z * distance - static_cast<float>(cell.y));
			};
			// The line that cuts the cell in two.
			const float across = along.x - along.z;
			const vec2 origin = inside(0);
			const float cut = across == 0 ? at : std::clamp((origin.y - origin.x) / across, at, end);
			for (const auto& [first, last] : {std::pair(at, cut), std::pair(cut, end)})
			{
				if (!(first < last))
					continue;
				const vec2 middle = inside((first + last) * 0.5f);
				const bool isFirst = middle.x <= middle.y;
				const vec2 a = inside(first), b = inside(last);
				const float before = from.y + along.y * first - heights.At(a.x, a.y, isFirst);
				const float after = from.y + along.y * last - heights.At(b.x, b.y, isFirst);
				// What rounding may do to a height, so that nothing is lost between two of these.
				const float slack = 1e-5f * (1 + std::abs(from.y) + std::abs(along.y * last));
				if (after < before && before >= -slack && after <= 0)
				{
					const float share = std::clamp(before / (before - after), 0.0f, 1.0f);
					const float distance = first + (last - first) * share;
					const vec2 place = inside(distance);
					return hitAt(distance, heights.At(place.x, place.y, isFirst));
				}
			}
			if (alongX <= alongZ)
				cell.x += step.x;
			if (alongZ <= alongX)
				cell.y += step.y;
			if (glm::any(glm::lessThan(cell, low)) || glm::any(glm::greaterThan(cell, high)))
				break;
			at = end;
		}
		return {};
	};

	struct Square
	{
		int Level;
		ivec2 At;
		float Enter, Leave;
	};
	const auto enterSquare = [&](int level, ivec2 at) -> std::optional<Square>
	{
		const HeightSpan span = SpanOf(level, at);
		if (span.Lowest > span.Highest)
			return {};
		const int size = HeightBlock::FinestSpan << level;
		const vec2 low = vec2(at * size), high = glm::min(vec2((at + 1) * size), vec2(Cells()));
		// A little higher and lower, because HitBox rounds as well.
		const float slack = 1e-4f * (1 + std::abs(from.y) + std::abs(span.Lowest) + std::abs(span.Highest));
		float enter = 0, leave = 0;
		if (!HitBox(ray, {{low.x, span.Lowest - slack, low.y}, {high.x, span.Highest + slack, high.y}}, enter, leave) ||
			enter > farthest)
			return {};
		return Square{level, at, enter, std::max(enter, std::min(leave, farthest))};
	};

	// The nearest square is always looked into first, so the first hit is the one.
	std::vector<Square> open;
	open.reserve(64);
	if (const std::optional<Square> whole = enterSquare(Levels - 1, ivec2(0)))
		open.push_back(*whole);
	while (!open.empty())
	{
		const Square square = open.back();
		open.pop_back();
		if (square.Level == 0)
		{
			if (const std::optional<GroundHit> hit = march(square.At, square.Enter, square.Leave))
				return hit;
			continue;
		}
		const size_t first = open.size();
		for (int part = 0; part < 4; part++)
			if (const std::optional<Square> inside =
					enterSquare(square.Level - 1, square.At * 2 + ivec2(part & 1, part >> 1)))
				open.push_back(*inside);
		std::sort(open.begin() + static_cast<std::ptrdiff_t>(first), open.end(),
			[](const Square& a, const Square& b) { return a.Enter > b.Enter; });
	}
	return {};
}

bool Ground::HasSameBlocks(const Ground& other) const
{
	return m_Blocks == other.m_Blocks && m_Origin == other.m_Origin && m_Heights == other.m_Heights &&
		   m_Layers == other.m_Layers;
}

bool Ground::operator==(const Ground& other) const
{
	if (m_Blocks != other.m_Blocks || m_Origin != other.m_Origin)
		return false;
	for (size_t i = 0; i < m_Heights.size(); i++)
		if ((m_Heights[i] != other.m_Heights[i] && m_Heights[i]->Heights() != other.m_Heights[i]->Heights()) ||
			(m_Layers[i] != other.m_Layers[i] && m_Layers[i]->Shares != other.m_Layers[i]->Shares))
			return false;
	return true;
}

size_t Ground::BytesBeside(const Ground& other) const
{
	const bool isAsLarge = m_Blocks == other.m_Blocks;
	size_t bytes = 0;
	for (size_t i = 0; i < m_Heights.size(); i++)
	{
		// All flat ones of a new ground are one block.
		if ((!isAsLarge || m_Heights[i] != other.m_Heights[i]) && (i == 0 || m_Heights[i] != m_Heights[i - 1]))
			bytes += HeightBlock::Count * sizeof(float);
		if ((!isAsLarge || m_Layers[i] != other.m_Layers[i]) && (i == 0 || m_Layers[i] != m_Layers[i - 1]))
			bytes += LayerBlock::Count * sizeof(LayerShares);
	}
	return bytes;
}

std::optional<ivec2> Ground::FindSeam() const
{
	constexpr int Last = HeightBlock::Cells;
	for (int z = 0; z < m_Blocks.y; z++)
		for (int x = 0; x < m_Blocks.x; x++)
		{
			const HeightBlock& block = *m_Heights[PlaceOf({x, z})];
			for (int i = 0; i <= Last; i++)
			{
				if (x + 1 < m_Blocks.x && block.At(Last, i) != m_Heights[PlaceOf({x + 1, z})]->At(0, i))
					return ivec2(x, z) * Last + ivec2(Last, i);
				if (z + 1 < m_Blocks.y && block.At(i, Last) != m_Heights[PlaceOf({x, z + 1})]->At(i, 0))
					return ivec2(x, z) * Last + ivec2(i, Last);
			}
		}
	return {};
}

Ground Ground::WithOrigin(ivec2 origin) const
{
	assert(glm::all(glm::lessThanEqual(glm::abs(origin), ivec2(FarthestOrigin))));
	Ground moved = *this;
	moved.m_Origin = origin;
	return moved;
}

Ground Ground::WithHeights(ivec2 first, ivec2 last, const NewHeight& height) const
{
	return WithHeightsByPart(first, last, [&](ivec2, ivec2) { return height; });
}

Ground Ground::WithHeightsByPart(ivec2 first, ivec2 last, const NewHeightsOf& part) const
{
	first = glm::max(first, ivec2(0));
	last = glm::min(last, Cells());
	std::vector<ivec2> blocks;
	for (int z = 0; z < m_Blocks.y; z++)
		for (int x = 0; x < m_Blocks.x; x++)
		{
			const ivec2 low = ivec2(x, z) * BlockCells, high = low + BlockCells;
			if (low.x <= last.x && low.y <= last.y && high.x >= first.x && high.y >= first.y)
				blocks.emplace_back(x, z);
		}
	Ground changed = *this;
	ForEachMaybeInParallel(blocks,
		[&](size_t i)
		{
			const ivec2 low = blocks[i] * BlockCells;
			const ivec2 from = glm::max(first - low, ivec2(0)), to = glm::min(last - low, ivec2(BlockCells));
			HeightsPointer& block = changed.m_Heights[PlaceOf(blocks[i])];
			const NewHeight height = part(low + from, low + to);
			if (!height)
				return;
			std::vector<float> heights;
			for (int z = from.y; z <= to.y; z++)
				for (int x = from.x; x <= to.x; x++)
				{
					const float before = block->At(x, z);
					const float wanted = height(low + ivec2(x, z), before);
					const float after = std::clamp(wanted, -Farthest, Farthest);
					if (after == before || !std::isfinite(wanted))
						continue;
					if (heights.empty())
						heights = block->Heights();
					heights[static_cast<size_t>(z) * HeightBlock::Corners + static_cast<size_t>(x)] = after;
				}
			if (!heights.empty())
				block = std::make_shared<const HeightBlock>(std::move(heights));
		});
	changed.FindSpans();
	return changed;
}

Ground Ground::WithShares(ivec2 first, ivec2 last, const NewShares& shares) const
{
	return WithSharesByPart(first, last, [&](ivec2, ivec2) { return shares; });
}

Ground Ground::WithSharesByPart(ivec2 first, ivec2 last, const NewSharesOf& part) const
{
	first = glm::max(first, ivec2(0));
	last = glm::min(last, Cells() - 1);
	Ground changed = *this;
	if (first.x > last.x || first.y > last.y)
		return changed;
	std::vector<ivec2> blocks;
	for (int z = first.y / BlockCells; z <= last.y / BlockCells; z++)
		for (int x = first.x / BlockCells; x <= last.x / BlockCells; x++)
			blocks.emplace_back(x, z);
	ForEachMaybeInParallel(blocks,
		[&](size_t i)
		{
			const ivec2 low = blocks[i] * BlockCells;
			const ivec2 from = glm::max(first - low, ivec2(0)), to = glm::min(last - low, ivec2(BlockCells - 1));
			LayersPointer& block = changed.m_Layers[PlaceOf(blocks[i])];
			const NewShares shares = part(low + from, low + to);
			if (!shares)
				return;
			LayerBlock painted;
			for (int z = from.y; z <= to.y; z++)
				for (int x = from.x; x <= to.x; x++)
				{
					const size_t place = static_cast<size_t>(z) * BlockCells + static_cast<size_t>(x);
					const LayerShares before = block->Shares[place];
					const LayerShares after = shares(low + ivec2(x, z), before);
					assert(after[0] + after[1] + after[2] + after[3] == 255);
					if (after == before)
						continue;
					if (painted.Shares.empty())
						painted = *block;
					painted.Shares[place] = after;
				}
			if (!painted.Shares.empty())
				block = std::make_shared<const LayerBlock>(std::move(painted));
		});
	return changed;
}

LayerShares MixLayer(LayerShares shares, int layer, float amount, float chance)
{
	assert(layer >= 0 && layer < Ground::Layers && chance >= 0 && chance < 1);
	const auto chosen = static_cast<size_t>(layer);
	const int has = shares[chosen], others = 255 - has;
	const float strength = std::isnan(amount) ? 0 : std::min(std::abs(amount), 1.0f);
	const int step = static_cast<int>(strength * static_cast<float>(amount > 0 ? others : has) + chance);
	if (step == 0)
		return shares;
	const int wanted = amount > 0 ? has + step : has - step;
	// What is left over goes to the others as they had it; if there are none, to the first layer.
	LayerShares mixed{};
	mixed[chosen] = static_cast<uint8_t>(wanted);
	int left = 255 - wanted;
	if (others == 0)
	{
		if (layer == 0)
			return shares;
		mixed[0] = static_cast<uint8_t>(left);
		return mixed;
	}
	int unseen = others;
	for (size_t i = 0; i < mixed.size(); i++)
		if (i != chosen && unseen > 0)
		{
			const int part = (left * shares[i] + unseen / 2) / unseen;
			mixed[i] = static_cast<uint8_t>(part);
			left -= part;
			unseen -= shares[i];
		}
	return mixed;
}

} // namespace Engine
