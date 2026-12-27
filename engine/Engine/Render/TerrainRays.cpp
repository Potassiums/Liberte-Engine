#include "Engine/Render/TerrainRays.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Render/TerrainPainter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

namespace Engine
{

namespace
{

constexpr uint64_t s_RoundsUntilNextTry = 60;

template <class T>
std::vector<std::byte> BytesOf(const std::vector<T>& values)
{
	std::vector<std::byte> bytes(values.size() * sizeof(T));
	std::memcpy(bytes.data(), values.data(), bytes.size());
	return bytes;
}

template <class Block>
std::vector<std::shared_ptr<const Block>> BlocksIn(
	const Ground& ground, const std::vector<std::shared_ptr<const Block>>& all, const GroundPiece& piece)
{
	std::vector<std::shared_ptr<const Block>> blocks;
	for (int z = piece.First.y; z < piece.Last.y; z += Ground::BlockCells)
		for (int x = piece.First.x; x < piece.Last.x; x += Ground::BlockCells)
			blocks.push_back(all[ground.PlaceOf(ivec2(x, z) / Ground::BlockCells)]);
	return blocks;
}

bool AreSame(std::span<const GroundPlace> one, std::span<const GroundPlace> other)
{
	return std::ranges::equal(one, other, [](const GroundPlace& a, const GroundPlace& b)
		{ return a.First == b.First && a.Last == b.Last && a.Width == b.Width; });
}

} // namespace

std::vector<GroundPlace> PlacesOf(const ProbeGrid& box, const mat4& cellsFromWorld)
{
	// Around a long box that lies across the cells there would be much that is far away from it, so it is taken part by
	// part.
	const mat4 cellsFromBox = cellsFromWorld * box.WorldFromBox;
	const vec3 size = box.Size();
	vec3 lengths;
	for (int axis = 0; axis < 3; axis++)
		lengths[axis] = glm::length(vec2(cellsFromBox[axis].x, cellsFromBox[axis].z)) * size[axis];
	int longest = lengths.x >= lengths.y ? 0 : 1;
	longest = lengths[longest] >= lengths.z ? longest : 2;
	const float other = std::max(lengths[(longest + 1) % 3], lengths[(longest + 2) % 3]);
	const int parts = static_cast<int>(std::max(1.0f, std::min(16.0f, std::ceil(lengths[longest] / other))));
	std::vector<GroundPlace> places;
	for (int part = 0; part < parts; part++)
	{
		Bounds one{box.Spacing * -0.5f, size - box.Spacing * 0.5f};
		const float low = one.Min[longest], length = size[longest] / static_cast<float>(parts);
		one.Min[longest] = low + length * static_cast<float>(part);
		one.Max[longest] = low + length * static_cast<float>(part + 1);
		const Bounds here = Transformed(one, cellsFromBox);
		places.push_back({{here.Min.x, here.Min.z}, {here.Max.x, here.Max.z}, box.GroundWidth()});
	}
	return places;
}

nvrhi::BufferHandle TerrainRays::Make(const char* name, std::vector<std::byte> content)
{
	nvrhi::BufferHandle buffer = m_Device->createBuffer(nvrhi::BufferDesc()
			.setDebugName(name)
			.setByteSize(content.size())
			.setIsAccelStructBuildInput(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (buffer)
		m_New.push_back({buffer, std::move(content)});
	return buffer;
}

nvrhi::IBuffer* TerrainRays::TrianglesFor(ivec2 across)
{
	nvrhi::BufferHandle& buffer = m_Triangles[{across.x, across.y}];
	if (!buffer)
		buffer = Make("GroundTriangles", BytesOf(TrianglesOf(across)));
	return buffer;
}

void TerrainRays::Update(
	Land& land, const std::shared_ptr<const Ground>& ground, vec2 cellSize, std::vector<GroundPlace> places)
{
	const bool isSame = land.Lies && land.Lies->HasSameBlocks(*ground) && land.Lies->Origin() == ground->Origin() &&
						land.CellSize == cellSize && AreSame(land.Places, places);
	if (isSame && (land.TryAgainAt == 0 || m_Round < land.TryAgainAt))
		return;
	const GroundCut cut(ground->Blocks(), cellSize, places);
	std::vector<Piece> before = std::move(land.Pieces);
	if (land.Lies && land.Lies->Origin() != ground->Origin())
		before.clear();
	struct Made
	{
		Piece* For = nullptr;
		bool HasOtherCorners = false, HasOtherShares = false;
		std::vector<vec3> Corners;
		std::vector<LayerShares> Shares;
	};
	std::vector<Made> made;
	land.Pieces.clear();
	land.Pieces.reserve(cut.Pieces().size()); // What is made below points into it.
	for (const GroundPiece& where : cut.Pieces())
	{
		Piece piece{.Where = where,
			.Heights = BlocksIn(*ground, ground->HeightBlocks(), where),
			.Layers = BlocksIn(*ground, ground->LayerBlocks(), where),
			.StepsAround = cut.StepsAround(where)};
		Made one{.HasOtherCorners = true, .HasOtherShares = true};
		if (const auto old = std::ranges::find(before, where, &Piece::Where); old != before.end())
		{
			if (old->Corners && old->Heights == piece.Heights && old->StepsAround == piece.StepsAround)
			{
				piece.Corners = old->Corners;
				piece.Span = old->Span;
				one.HasOtherCorners = false;
			}
			if (old->Shares && old->Layers == piece.Layers)
			{
				piece.Shares = old->Shares;
				one.HasOtherShares = false;
			}
		}
		one.For = &land.Pieces.emplace_back(std::move(piece));
		if (one.HasOtherCorners || one.HasOtherShares)
			made.push_back(std::move(one));
	}
	const auto make = [&](size_t i)
	{
		Made& one = made[i];
		if (one.HasOtherCorners)
			one.Corners = cut.Corners(*ground, one.For->Where, ground->Origin());
		if (one.HasOtherShares)
			one.Shares = SharesAtCorners(*ground, one.For->Where);
	};
	if (made.size() < 8) // As with every stroke of a brush: that is done sooner than threads are started.
		for (size_t i = 0; i < made.size(); i++)
			make(i);
	else
		ForEachInParallel(made.size(), make);
	for (Made& one : made)
	{
		if (one.HasOtherCorners)
		{
			one.For->Span = {};
			for (const vec3& corner : one.Corners)
				one.For->Span.Add(corner.y);
			one.For->Corners = Make("GroundCorners", BytesOf(one.Corners));
		}
		if (one.HasOtherShares)
			one.For->Shares = Make("GroundShares", BytesOf(one.Shares));
	}
	m_PiecesMade += static_cast<uint32_t>(made.size());
	const bool hasAll =
		std::ranges::all_of(land.Pieces, [](const Piece& piece) { return piece.Corners && piece.Shares; });
	land.TryAgainAt = hasAll ? 0 : m_Round + s_RoundsUntilNextTry;
	land.LeastStep = cut.LeastStep();
	land.Lies = ground;
	land.CellSize = cellSize;
	land.Places = std::move(places);
}

void TerrainRays::Add(const RenderScene& scene, std::span<const ProbeGrid> boxes, RenderAssets& assets, RayScene& rays)
{
	m_Round++;
	m_PiecesMade = 0;
	for (Land& land : m_Lands)
		land.IsThere = false;
	for (const RenderTerrain& one : scene.Terrains)
	{
		const Terrain& terrain = *one.Component;
		const std::optional<PlacedGround> placed = PlaceGround(terrain, assets.Source(), one.WorldFromLocal);
		// One that is not finite has no place either, as with things.
		if (!placed || !std::isfinite(glm::dot(placed->WorldFromCells[3], vec4(1))))
			continue;
		const mat4& world = placed->WorldFromCells;
		std::vector<GroundPlace> places;
		for (const ProbeGrid& box : boxes)
			std::ranges::copy(PlacesOf(box, placed->CellsFromWorld), std::back_inserter(places));
		auto land = std::ranges::find(m_Lands, one.Source, &Land::Source);
		if (land == m_Lands.end())
			land = m_Lands.insert(land, {.Source = one.Source});
		land->IsThere = true;
		Update(*land, placed->Cells, {glm::length(vec3(world[0])), glm::length(vec3(world[2]))}, std::move(places));

		Shaders::TerrainLayerData layers[Ground::Layers];
		for (int i = 0; i < Ground::Layers; i++)
			layers[i] = LayerOnCard(terrain, i, assets);
		const Shaders::RaySurface surface{.Material = rays.AddLayers(layers), .Flags = Shaders::RaySurfaceIsGround};
		const mat4 worldFromCorners =
			one.WorldFromLocal * glm::scale(mat4(1.0f), vec3(terrain.Spacing, 1, terrain.Spacing));
		for (const Piece& piece : land->Pieces)
		{
			const ivec2 across = piece.Where.Across();
			nvrhi::IBuffer* triangles = TrianglesFor(across);
			if (!piece.Corners || !piece.Shares || !triangles) // The card had no room for these.
				continue;
			const MeshPart part{.IndexCount = static_cast<uint32_t>(across.x) * static_cast<uint32_t>(across.y) * 6};
			const RayShape shape{.Positions = piece.Corners,
				.Attributes = piece.Shares,
				.Indices = triangles,
				.VertexCount = static_cast<uint32_t>(across.x + 1) * static_cast<uint32_t>(across.y + 1),
				.Parts = {&part, 1}};
			const Bounds box{{piece.Where.First.x, piece.Span.Lowest, piece.Where.First.y},
				{piece.Where.Last.x, piece.Span.Highest, piece.Where.Last.y}};
			rays.Add(shape, worldFromCorners, {&surface, 1}, true, Transformed(box, world));
		}
	}
	std::erase_if(m_Lands, [](const Land& land) { return !land.IsThere; });
}

float TerrainRays::LeastWidth() const
{
	float width = 0;
	for (const Land& land : m_Lands)
		if (land.LeastStep > 1)
			width = std::max(width, static_cast<float>(land.LeastStep) * std::max(land.CellSize.x, land.CellSize.y));
	return width;
}

void TerrainRays::Write(nvrhi::ICommandList* commands)
{
	for (const NewBuffer& one : m_New)
	{
		commands->writeBuffer(one.Buffer, one.Content.data(), one.Content.size());
		// Shaders find them by their addresses, and nobody would wait for the writing for those.
		commands->setPermanentBufferState(
			one.Buffer, nvrhi::ResourceStates::ShaderResource | nvrhi::ResourceStates::AccelStructBuildInput);
	}
	m_New.clear();
}

void TerrainRays::Forget()
{
	m_Lands.clear();
	m_New.clear();
	m_Triangles.clear();
	m_PiecesMade = 0;
}

} // namespace Engine
