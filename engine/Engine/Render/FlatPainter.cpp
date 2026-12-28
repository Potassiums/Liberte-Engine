#include "Engine/Render/FlatPainter.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Math/Color.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <limits>

#include "Shaders/SpriteSpriteMaskPixel.h"
#include "Shaders/SpriteSpritePixel.h"
#include "Shaders/SpriteSpriteVertex.h"

namespace Engine
{

// How many a thread takes at a time: worth waking it for, and small enough that all are done at about the same time.
constexpr size_t s_BatchSize = 2048;

static_assert(sizeof(Shaders::SpriteData) == 64 && sizeof(Shaders::FrameData) == 32);
static_assert(Shaders::TilesAcross == TileChunk::Size && Shaders::TileFrame == Tile::MostFrames - 1);
static_assert(static_cast<uint32_t>(Tile::Nothing) == Shaders::NoTile);

Result<void> FlatPainter::Create(nvrhi::IDevice* device)
{
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"SpriteVertex", s_SpriteSpriteVertex});
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, {"SpritePixel", s_SpriteSpritePixel});
	m_Mask = MakeShader(device, nvrhi::ShaderType::Pixel, {"SpriteMaskPixel", s_SpriteSpriteMaskPixel});
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(21))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(22))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(23)));
	if (!m_Vertex || !m_Pixel || !m_Mask || !m_Layout)
		return Error{"the graphics card did not accept the shaders for sprites"};
	return {};
}

nvrhi::IBindingSet* FlatPainter::Resources(nvrhi::IDevice* device, const RenderAssets& assets)
{
	return m_Set.Get(device, m_Layout,
		nvrhi::BindingSetDesc()
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(21, m_Sprites.Get()))
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(22, assets.Frames()))
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(23, m_Tiles.Get())));
}

// Without giving back memory: what is in there is written over anyway.
template <class T>
static void MakeRoom(std::vector<T>& list, size_t count)
{
	if (list.size() < count)
		list.resize(count);
}

void FlatPainter::Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined,
	RenderAssets& assets, const RenderCamera& camera, float aspect)
{
	Eye eye{camera.Position, camera.Rotation * vec3(0, 0, -1),
		SidesOf(ProjectionMatrix(camera.Lens, aspect, camera.Lens.Near + 1) * ViewMatrix(camera))};
	eye.Sees.Add(vec4(eye.Forward, -glm::dot(eye.Forward, eye.Position)));
	const auto flagsOf = [&](const RenderFlat& flat)
	{
		const auto found = outlined.empty() ? outlined.end() : outlined.find(flat.Source);
		return found == outlined.end() ? 0u : uint32_t(found->second) << Shaders::SpriteOutlineShift;
	};
	const size_t count = scene.Flats.size();
	MakeRoom(m_Seen, count);
	MakeRoom(m_Orders, count);
	m_Maps.clear();
	m_Squares.clear();
	m_TileNumbers.clear();
	m_HasOutlined = !outlined.empty();
	m_Batches.resize((count + s_BatchSize - 1) / s_BatchSize);
	ForEachBatchInParallel(count, s_BatchSize,
		[&](size_t first, size_t end)
		{
			Batch& batch = m_Batches[first / s_BatchSize];
			batch.Seen.clear();
			batch.Left.clear();
			batch.Sprites = 0;
			batch.Farthest = 0;
			batch.IsFlat = true;
			std::array<std::pair<AssetId, const SheetOnCard*>, 64> sheets{}; // By the lowest bits of their ids.
			for (size_t i = first; i < end; i++)
			{
				const RenderFlat& flat = scene.Flats[i];
				const auto number = static_cast<uint32_t>(i);
				m_Orders[i] = flat.Order;
				if (!flat.Sprite)
				{
					batch.Left.push_back(number);
					continue;
				}
				const AssetId texture = flat.Sprite->Texture;
				auto& [id, sheet] = sheets[texture.Value % sheets.size()];
				if (!sheet || id != texture)
				{
					sheet = assets.FindSheet(texture);
					id = texture;
				}
				const auto frame = static_cast<size_t>(flat.Sprite->Frame);
				if (!sheet || frame >= sheet->Frames.size() || sheet->Frames[frame].Pixels.x <= 0)
					batch.Left.push_back(number);
				else
					AddSprite(flat, number, flagsOf(flat), *sheet,
						{sheet->FirstFrame + static_cast<uint32_t>(frame), sheet->Frames[frame]}, eye, batch);
			}
		});

	m_SpriteCount = 0;
	m_Farthest = 0;
	m_IsFlatScene = true;
	for (Batch& batch : m_Batches)
	{
		const size_t seen = batch.Seen.size();
		for (const uint32_t number : batch.Left)
		{
			const RenderFlat& flat = scene.Flats[number];
			if (!flat.Sprite)
			{
				AddMap(flat, number, flagsOf(flat), assets, eye, batch);
				continue;
			}
			const SheetOnCard& sheet = assets.GetSheet(flat.Sprite->Texture);
			AddSprite(flat, number, flagsOf(flat), sheet,
				assets.GetFrame(flat.Sprite->Texture, sheet, flat.Sprite->Frame), eye, batch);
		}
		if (batch.Seen.size() > seen)
			std::ranges::inplace_merge(batch.Seen, batch.Seen.begin() + static_cast<ptrdiff_t>(seen), {}, &Place::Flat);
		m_SpriteCount += batch.Sprites;
		m_Farthest = std::max(m_Farthest, batch.Farthest);
		m_IsFlatScene &= batch.IsFlat;
	}
}

bool FlatPainter::IsSeen(const FlatQuad& quad, const Eye& eye, Batch& batch)
{
	const vec3 middle = quad.Corner + (quad.Right + quad.Up) * 0.5f;
	// Of a ball around it, also if its corners are not square.
	const float radius = std::sqrt((glm::dot(quad.Right, quad.Right) + glm::dot(quad.Up, quad.Up)) * 0.5f);
	if (!(glm::dot(middle, middle) + radius <= std::numeric_limits<float>::max()))
		return false;
	batch.IsFlat &= IsFlat(quad);
	batch.Farthest = std::max(batch.Farthest, glm::dot(middle - eye.Position, eye.Forward) + radius);
	for (int i = 0; i < eye.Sees.Count; i++)
	{
		const vec4& plane = eye.Sees.Planes[static_cast<size_t>(i)];
		if (plane.x * middle.x + plane.y * middle.y + plane.z * middle.z + plane.w < -radius)
			return false;
	}
	return true;
}

void FlatPainter::AddSprite(const RenderFlat& flat, uint32_t number, uint32_t flags, const SheetOnCard& sheet,
	const RenderAssets::FrameOnCard& frame, const Eye& eye, Batch& batch)
{
	const SpriteRenderer& sprite = *flat.Sprite;
	const FlatQuad quad = QuadOf(sprite, frame.Shape, flat.WorldFromLocal);
	if (!IsSeen(quad, eye, batch))
		return;
	vec2 extent(0);
	if (sprite.Fill != SpriteFill::Stretched && !sheet.IsPlain)
	{
		flags |= sprite.Fill == SpriteFill::Tiled ? Shaders::SpriteIsTiled : Shaders::SpriteIsSliced;
		extent = vec2(sprite.Size.x > 0 ? sprite.Size.x * sheet.PixelsPerMeter : frame.Shape.Pixels.x,
			sprite.Size.y > 0 ? sprite.Size.y * sheet.PixelsPerMeter : frame.Shape.Pixels.y);
	}
	flags |= (sprite.IsLit ? Shaders::SpriteIsLit : 0u) | (sprite.Additive ? Shaders::SpriteAddsLight : 0u);
	m_Seen[number] = {quad.Corner, frame.Index, quad.Right, flags, quad.Up, 0, PackHalves(sprite.Color),
		std::bit_cast<uvec2>(extent)};
	batch.Seen.push_back({vec3(flat.WorldFromLocal[3]), sprite.Layer, sprite.SortsByHeight, number});
	batch.Sprites++;
}

void FlatPainter::AddMap(
	const RenderFlat& flat, uint32_t number, uint32_t flags, RenderAssets& assets, const Eye& eye, Batch& batch)
{
	const TileMap& map = *flat.Map;
	const SheetOnCard& sheet = assets.GetSheet(map.Texture);
	const vec2 size = CellSizeOf(map, sheet.Frames.empty() ? FrameShape() : sheet.Frames[0]);
	const FlatQuad cell{
		vec3(flat.WorldFromLocal[3]), vec3(flat.WorldFromLocal[0]) * size.x, vec3(flat.WorldFromLocal[1]) * size.y};
	flags |= Shaders::SpriteIsTiles | (map.IsLit ? Shaders::SpriteIsLit : 0u);
	std::vector<std::pair<uint32_t, uint32_t>> moving; // Which frame is shown now in place of which.
	for (const SpriteClip& clip : sheet.MovingTiles)
		moving.push_back({static_cast<uint32_t>(clip.Frames[0]), static_cast<uint32_t>(clip.FrameAt(map.Seconds))});
	const auto count = static_cast<uint32_t>(sheet.Frames.size());
	const size_t firstSquare = m_Squares.size();

	for (const TileChunk& chunk : map.Chunks)
	{
		constexpr float Size = TileChunk::Size;
		const FlatQuad square{cell.Corner + cell.Right * (static_cast<float>(chunk.X) * Size) +
								  cell.Up * (static_cast<float>(chunk.Y) * Size),
			cell.Right * Size, cell.Up * Size};
		if (!IsSeen(square, eye, batch))
			continue;
		const size_t first = m_TileNumbers.size();
		m_TileNumbers.resize(first + chunk.Tiles.size());
		const std::span<uint32_t> tiles = std::span(m_TileNumbers).subspan(first);
		bool isMissing = false;
		for (size_t i = 0; i < tiles.size(); i++)
		{
			const auto tile = static_cast<uint32_t>(chunk.Tiles[i]);
			const uint32_t frame = tile & Shaders::TileFrame;
			tiles[i] = tile == Shaders::NoTile ? tile
					   : sheet.IsPlain         ? tile & ~Shaders::TileFrame
					   : frame < count         ? tile
											   : Shaders::MissingTile;
			isMissing |= tiles[i] == Shaders::MissingTile;
		}
		if (isMissing) // Says so, once.
			(void)assets.GetFrame(map.Texture, sheet, static_cast<int>(count));
		if (!moving.empty())
			for (uint32_t& tile : tiles)
				for (const auto& [from, now] : moving)
					if (tile < Shaders::MissingTile && (tile & Shaders::TileFrame) == from)
					{
						tile = (tile & ~Shaders::TileFrame) | now;
						break;
					}
		m_Squares.push_back({cell.Corner, sheet.FirstFrame, cell.Right, flags, cell.Up, static_cast<uint32_t>(first),
			PackHalves(map.Color), std::bit_cast<uvec2>(ivec2(chunk.X, chunk.Y) * TileChunk::Size)});
	}
	if (m_Squares.size() == firstSquare)
		return;
	// They are all equally far away, so nothing that is sorted comes between them.
	m_Seen[number].Flags = flags;
	m_Seen[number].FirstTile = static_cast<uint32_t>(m_Maps.size());
	m_Maps.push_back({static_cast<uint32_t>(firstSquare), static_cast<uint32_t>(m_Squares.size() - firstSquare)});
	batch.Seen.push_back({vec3(flat.WorldFromLocal[3]), map.Layer, false, number});
}

// Mostly there is nothing else that can be seen through: then a flat thing's rank is its number.
void FlatPainter::MakeKeys(const RenderCamera& eye, std::span<const Other> others)
{
	const vec3 up = eye.Rotation * vec3(0, 1, 0);
	const vec3 axis = DepthAxis(eye.Rotation * vec3(0, 0, -1), m_IsFlatScene && others.empty());
	const auto keyOf = [&](const Place& place, size_t rank)
	{
		return KeyOf({.Layer = place.Layer,
			.Depth = glm::dot(place.At - eye.Position, axis),
			.Height = glm::dot(place.At - eye.Position, up),
			.SortsByHeight = place.SortsByHeight,
			.Rank = static_cast<uint32_t>(rank)});
	};
	size_t keys = 0, before = 0;
	for (size_t b = 0; b < m_Batches.size(); b++)
	{
		Batch& batch = m_Batches[b];
		batch.FirstKey = keys;
		batch.FirstOther = before;
		// Those that come in between belong to the batch of what comes after them.
		if (!others.empty() && !batch.Seen.empty())
			while (before < others.size() && others[before].Order < m_Orders[batch.Seen.back().Flat])
				before++;
		keys += batch.Seen.size() + before - batch.FirstOther;
	}
	const size_t behind = before; // From this one on they come after everything that is flat.
	m_Keys.resize(keys + others.size() - behind);
	m_Ranked.resize(others.empty() ? 0 : m_Keys.size());
	const auto addOther = [&](size_t which, size_t key)
	{
		m_Ranked[key] = -1 - static_cast<int>(which);
		m_Keys[key] = keyOf({others[which].Center, others[which].Layer}, key);
	};
	ForEachInParallel(m_Batches.size(),
		[&](size_t b)
		{
			const Batch& batch = m_Batches[b];
			size_t key = batch.FirstKey, other = batch.FirstOther;
			for (const Place& place : batch.Seen)
			{
				if (others.empty())
				{
					m_Keys[key++] = keyOf(place, place.Flat);
					continue;
				}
				for (; other < others.size() && others[other].Order < m_Orders[place.Flat]; other++)
					addOther(other, key++);
				m_Ranked[key] = static_cast<int>(place.Flat);
				m_Keys[key] = keyOf(place, key);
				key++;
			}
			// Else the flats are not in the order of the outliner.
			assert(key == (b + 1 < m_Batches.size() ? m_Batches[b + 1].FirstKey : keys));
		});
	for (size_t other = behind; other < others.size(); other++)
		addOther(other, keys + other - behind);
}

void FlatPainter::Arrange(const RenderCamera& eye, std::span<const Other> others)
{
	MakeKeys(eye, others);
	SortKeys(m_Keys, m_SpareKeys);

	// How many records each part of the keys has, and with that where they belong.
	const auto whichOf = [&](const CoverKey& key)
	{ return others.empty() ? static_cast<int>(key.Rank()) : m_Ranked[key.Rank()]; };
	const bool isPlain = others.empty() && m_Maps.empty();
	m_Parts.resize((m_Keys.size() + s_BatchSize - 1) / s_BatchSize);
	ForEachBatchInParallel(isPlain ? 0 : m_Keys.size(), s_BatchSize,
		[&](size_t first, size_t end)
		{
			Part& part = m_Parts[first / s_BatchSize];
			part.Breaks.clear();
			part.Count = 0;
			for (size_t i = first; i < end; i++)
			{
				const int which = whichOf(m_Keys[i]);
				if (which < 0)
				{
					part.Breaks.push_back({-1 - which, part.Count});
					continue;
				}
				const Shaders::SpriteData& seen = m_Seen[static_cast<size_t>(which)];
				part.Count += seen.Flags & Shaders::SpriteIsTiles ? m_Maps[seen.FirstTile].Count : 1;
			}
		});
	uint32_t count = 0;
	for (size_t i = 0; i < m_Parts.size(); i++)
	{
		Part& part = m_Parts[i];
		if (isPlain)
		{
			part.Breaks.clear();
			part.Count = static_cast<uint32_t>(std::min(s_BatchSize, m_Keys.size() - i * s_BatchSize));
		}
		part.First = count;
		count += part.Count;
	}
	m_Records.resize(count);
	ForEachBatchInParallel(m_Keys.size(), s_BatchSize,
		[&](size_t first, size_t end)
		{
			Part& part = m_Parts[first / s_BatchSize];
			uint32_t at = part.First;
			for (size_t i = first; i < end; i++)
			{
				const int which = whichOf(m_Keys[i]);
				if (which < 0)
					continue;
				const Shaders::SpriteData& seen = m_Seen[static_cast<size_t>(which)];
				if (seen.Flags & Shaders::SpriteIsTiles)
				{
					const Map& map = m_Maps[seen.FirstTile];
					std::copy_n(m_Squares.begin() + map.First, map.Count, m_Records.begin() + at);
					at += map.Count;
				}
				else
					m_Records[at++] = seen;
			}
			part.Outlined.clear();
			for (at = part.First; m_HasOutlined && at < part.First + part.Count; at++)
				if (m_Records[at].Flags >> Shaders::SpriteOutlineShift)
				{
					if (part.Outlined.empty() || part.Outlined.back().First + part.Outlined.back().Count != at)
						part.Outlined.push_back({-1, at, 0});
					part.Outlined.back().Count++;
				}
		});

	m_Runs.clear();
	m_Outlined.clear();
	uint32_t from = 0;
	const auto runTo = [&](uint32_t end)
	{
		if (end > from)
			m_Runs.push_back({-1, from, end - from});
		from = end;
	};
	for (const Part& part : m_Parts)
	{
		for (const Part::Break& other : part.Breaks)
		{
			runTo(part.First + other.At);
			m_Runs.push_back({.Other = other.Other});
		}
		for (const Run& run : part.Outlined)
			if (!m_Outlined.empty() && m_Outlined.back().First + m_Outlined.back().Count == run.First)
				m_Outlined.back().Count += run.Count;
			else
				m_Outlined.push_back(run);
	}
	runTo(count);
}

std::vector<nvrhi::DrawArguments> FlatPainter::Edges() const
{
	constexpr uint32_t OfOne = 8, OfTiles = OfOne * Shaders::TilesAcross * Shaders::TilesAcross;
	std::vector<nvrhi::DrawArguments> edges;
	for (uint32_t i = 0; i < m_Records.size(); i++)
	{
		const uint32_t corners = m_Records[i].Flags & Shaders::SpriteIsTiles ? OfTiles : OfOne;
		if (edges.empty() || edges.back().vertexCount != corners)
			edges.push_back(
				nvrhi::DrawArguments().setVertexCount(corners).setInstanceCount(0).setStartInstanceLocation(i));
		edges.back().instanceCount++;
	}
	return edges;
}

void FlatPainter::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands)
{
	m_Sprites.Write(device, commands, m_Records.data(), m_Records.size());
	m_Tiles.Write(device, commands, m_TileNumbers.data(), m_TileNumbers.size());
}

} // namespace Engine
