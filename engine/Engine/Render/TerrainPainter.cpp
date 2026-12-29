#include "Engine/Render/TerrainPainter.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Parallel.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

#include "Shaders/TerrainDepthPrepassPixel.h"
#include "Shaders/TerrainDepthPrepassVertex.h"
#include "Shaders/TerrainDepthShadowVertex.h"
#include "Shaders/TerrainDepthWireVertex.h"
#include "Shaders/TerrainGroundMaskPixel.h"
#include "Shaders/TerrainGroundPixel.h"
#include "Shaders/TerrainGroundVertex.h"
#include "Shaders/TerrainMotionMotionPixel.h"
#include "Shaders/TerrainMotionMotionVertex.h"

namespace Engine
{

using nvrhi::BindingLayoutItem;
using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static_assert(sizeof(Shaders::TerrainPatch) == 16 && sizeof(Shaders::TerrainLayerData) == 32 &&
			  sizeof(Shaders::TerrainData) == 288);
static_assert(Shaders::TerrainLayers == Ground::Layers);

namespace
{

constexpr int s_Cells = Ground::BlockCells;
constexpr uint32_t s_Mips = 8; // Down to one pixel for a block.
static_assert(s_Cells >> (s_Mips - 1) == 1);
constexpr size_t s_BlocksAtOnce = 64;
constexpr uint64_t s_KeptFor = 300;  // Pictures.
constexpr uint64_t s_UntilFree = 10; // Until the card is done with those that still showed what was let go of.

// All mips of a block one behind the other, each pixel in four bytes.
using Pixels = std::vector<uint32_t>;

template <class Value, class Pack>
Pixels WithMips(std::vector<Value> values, Pack&& pack)
{
	Pixels pixels;
	pixels.reserve(values.size() * 4 / 3 + 1);
	for (int side = s_Cells;; side /= 2)
	{
		for (int i = 0; i < side * side; i++)
			pixels.push_back(pack(values[static_cast<size_t>(i)]));
		if (side == 1)
			return pixels;
		const int half = side / 2;
		for (int y = 0; y < half; y++)
			for (int x = 0; x < half; x++) // Each is written where nobody reads any more.
			{
				const auto at = [&](int dx, int dy)
				{ return values[static_cast<size_t>((y * 2 + dy) * side + x * 2 + dx)]; };
				values[static_cast<size_t>(y * half + x)] = (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1)) * 0.25f;
			}
	}
}

// In the middle of each cell. They are kept in place of normals because the mean of slopes is that of the ground, and
// because they are the same however wide the cells are.
Pixels SlopesOf(const HeightBlock& block)
{
	std::vector<vec2> slopes;
	slopes.reserve(LayerBlock::Count);
	for (int z = 0; z < s_Cells; z++)
		for (int x = 0; x < s_Cells; x++)
		{
			const float a = block.At(x, z), b = block.At(x + 1, z), c = block.At(x, z + 1), d = block.At(x + 1, z + 1);
			slopes.push_back(vec2(b + d - a - c, c + d - a - b) * 0.5f);
		}
	return WithMips(std::move(slopes), [](vec2 slope) { return glm::packHalf2x16(slope); });
}

Pixels SharesOf(const LayerBlock& block)
{
	std::vector<vec4> shares;
	shares.reserve(LayerBlock::Count);
	for (const LayerShares& one : block.Shares)
		shares.emplace_back(one[0], one[1], one[2], one[3]);
	return WithMips(std::move(shares), [](vec4 share) { return glm::packUnorm4x8(share / 255.0f); });
}

Pixels HeightsOf(const HeightBlock& block)
{
	Pixels pixels(HeightBlock::Count);
	std::memcpy(pixels.data(), block.Heights().data(), pixels.size() * sizeof(uint32_t));
	return pixels;
}

// Takes the blocks that are not in `before` to their places in a texture. False: there is no memory to do it.
template <class Block, class Make>
bool TakeBlocks(nvrhi::IDevice* device, nvrhi::ICommandList* commands, nvrhi::ITexture* texture, ivec2 size,
	const std::vector<std::shared_ptr<const Block>>& blocks, const std::vector<std::shared_ptr<const Block>>* before,
	const Make& make)
{
	struct Place
	{
		const Block* Content;
		ivec2 At;
	};
	std::vector<Place> places;
	for (size_t i = 0; i < blocks.size(); i++)
		if (!before || (*before)[i] != blocks[i])
			places.push_back({blocks[i].get(), {static_cast<int>(i) % size.x, static_cast<int>(i) / size.x}});
	// A flat ground is the same block everywhere: that is taken over once.
	std::ranges::stable_sort(places, std::less(), &Place::Content);
	const nvrhi::TextureDesc& desc = texture->getDesc();
	const bool hasEdges = desc.mipLevels == 1; // Of heights there is one more than there are cells.
	const int across = s_Cells + (hasEdges ? 1 : 0);
	for (size_t next = 0; next < places.size();)
	{
		std::vector<const Block*> contents;
		size_t end = next;
		for (; end < places.size(); end++)
			if (contents.empty() || contents.back() != places[end].Content)
			{
				if (contents.size() == s_BlocksAtOnce)
					break;
				contents.push_back(places[end].Content);
			}
		std::vector<Pixels> made(contents.size());
		ForEachInParallel(contents.size(), [&](size_t i) { made[i] = make(*contents[i]); });

		// They lie one below the other, because NVRHI only counts whole rows of what it copies from.
		nvrhi::TextureDesc sheet;
		sheet.setDebugName("TerrainBlocks").setWidth(static_cast<uint32_t>(across));
		sheet.setHeight(static_cast<uint32_t>(across * static_cast<int>(contents.size())));
		sheet.setMipLevels(desc.mipLevels).setFormat(desc.format);
		const nvrhi::StagingTextureHandle from = device->createStagingTexture(sheet, nvrhi::CpuAccessMode::Write);
		if (!from)
			return false;
		size_t begin = 0;
		for (uint32_t mip = 0; mip < desc.mipLevels; mip++)
		{
			const auto side = static_cast<size_t>(across >> mip);
			size_t pitch = 0;
			auto* const to = static_cast<std::byte*>(device->mapStagingTexture(
				from, nvrhi::TextureSlice().setMipLevel(mip), nvrhi::CpuAccessMode::Write, &pitch));
			if (!to)
				return false;
			for (size_t i = 0; i < made.size(); i++)
				for (size_t row = 0; row < side; row++)
					std::memcpy(
						to + (i * side + row) * pitch, made[i].data() + begin + row * side, side * sizeof(uint32_t));
			device->unmapStagingTexture(from);
			begin += side * side;
		}
		int content = -1;
		const Block* last = nullptr;
		for (; next < end; next++)
		{
			const Place& place = places[next];
			content += place.Content != last ? 1 : 0;
			last = place.Content;
			// What two blocks share is written by one of them: writes over each other would have to wait.
			const ivec2 extent = ivec2(s_Cells) + ivec2(hasEdges ? glm::equal(place.At + 1, size) : glm::bvec2(false));
			for (uint32_t mip = 0; mip < desc.mipLevels; mip++)
			{
				const auto width = static_cast<uint32_t>(extent.x >> mip),
						   height = static_cast<uint32_t>(extent.y >> mip);
				const ivec2 corner = place.At * (s_Cells >> mip);
				commands->copyTexture(texture,
					nvrhi::TextureSlice()
						.setMipLevel(mip)
						.setOrigin(static_cast<uint32_t>(corner.x), static_cast<uint32_t>(corner.y))
						.setSize(width, height),
					from,
					nvrhi::TextureSlice()
						.setMipLevel(mip)
						.setOrigin(0, static_cast<uint32_t>(content * (across >> mip)))
						.setSize(width, height));
			}
		}
	}
	return true;
}

} // namespace

Shaders::TerrainLayerData LayerOnCard(const Terrain& terrain, int layer, RenderAssets& assets)
{
	const TerrainLayer& its = terrain.Layer(layer);
	return {its.Color, its.Roughness, its.Material ? assets.GetPlainMaterial(its.Material) : Shaders::NoMaterial,
		terrain.Spacing / std::max(its.Size, 0.001f), 0, 0};
}

Result<void> TerrainPainter::Create(nvrhi::IDevice* device)
{
	const auto vertex = nvrhi::ShaderType::Vertex, pixel = nvrhi::ShaderType::Pixel;
	ShadowVertex = MakeShader(device, vertex, {"ShadowVertex", s_TerrainDepthShadowVertex});
	PrepassVertex = MakeShader(device, vertex, {"PrepassVertex", s_TerrainDepthPrepassVertex});
	PrepassPixel = MakeShader(device, pixel, {"PrepassPixel", s_TerrainDepthPrepassPixel});
	WireVertex = MakeShader(device, vertex, {"WireVertex", s_TerrainDepthWireVertex});
	SurfaceVertex = MakeShader(device, vertex, {"GroundVertex", s_TerrainGroundVertex});
	SurfacePixel = MakeShader(device, pixel, {"GroundPixel", s_TerrainGroundPixel});
	MaskPixel = MakeShader(device, pixel, {"GroundMaskPixel", s_TerrainGroundMaskPixel});
	MotionVertex = MakeShader(device, vertex, {"MotionVertex", s_TerrainMotionMotionVertex});
	MotionPixel = MakeShader(device, pixel, {"MotionPixel", s_TerrainMotionMotionPixel});
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(BindingLayoutItem::StructuredBuffer_SRV(29))
			.addItem(BindingLayoutItem::StructuredBuffer_SRV(30))
			.addItem(BindingLayoutItem::Texture_SRV(31))
			.addItem(BindingLayoutItem::Texture_SRV(32))
			.addItem(BindingLayoutItem::Texture_SRV(33)));
	m_Corners = device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("TerrainCorners")
			.setByteSize(CornerCount * sizeof(uint16_t))
			.setIsIndexBuffer(true)
			.enableAutomaticStateTracking(ResourceStates::IndexBuffer));
	if (!ShadowVertex || !PrepassVertex || !PrepassPixel || !WireVertex || !SurfaceVertex || !SurfacePixel ||
		!MaskPixel || !MotionVertex || !MotionPixel || !m_Layout || !m_Corners)
		return Error{"the graphics card did not accept the shaders for terrain"};
	return {};
}

void TerrainPainter::Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined,
	RenderAssets& assets, const RenderCamera& eye, float height)
{
	m_Shown.clear();
	m_Data.clear();
	m_Squares.clear();
	m_Farthest = 0;
	const vec3 forward = eye.Rotation * vec3(0, 0, -1);
	const RenderMotion* const motion = MotionOf(scene);
	for (const RenderTerrain& one : scene.Terrains)
	{
		const Terrain& terrain = *one.Component;
		std::optional<PlacedGround> placed = PlaceGround(terrain, assets.Source(), one.WorldFromLocal);
		if (!placed)
			continue;
		const Bounds box = placed->Box();
		m_Farthest = std::max(
			m_Farthest, glm::dot(box.Center() - eye.Position, forward) + glm::dot(box.HalfSize(), glm::abs(forward)));
		const auto outline = outlined.find(one.Source);
		const mat4 rows = glm::transpose(placed->WorldFromCells);
		const ivec2 cells = placed->Cells->Cells(), origin = placed->Cells->Origin();
		Shown shown{
			TerrainLevels(std::move(*placed), terrain.Detail, eye, eye.Lens.Height / height), {one.World, one.Source}};
		shown.IsMirrored = glm::determinant(mat3(rows)) < 0;
		shown.IsOutlined = outline != outlined.end();

		mat4 before = rows;
		if (motion)
			if (const mat4& place = motion->Terrains[static_cast<size_t>(&one - scene.Terrains.data())];
				place != one.WorldFromLocal)
				if (const std::optional<PlacedGround> was = PlaceGround(terrain, assets.Source(), place))
				{
					before = glm::transpose(was->WorldFromCells);
					shown.IsMoving = true;
				}

		Shaders::TerrainData data{rows[0], rows[1], rows[2], before[0], before[1], before[2]};
		data.Eye = shown.Levels.Eye();
		data.Reach = shown.Levels.Reach();
		data.Stretch = shown.Levels.Stretch();
		data.Cells = cells;
		data.Origin = origin;
		data.LastLevel = static_cast<uint32_t>(shown.Levels.Last());
		data.Outline = shown.IsOutlined ? outline->second : 0u;
		data.CellSize = shown.Levels.CellSize();
		data.HeightSize = glm::length(vec3(rows[0].y, rows[1].y, rows[2].y));
		for (int i = 0; i < Ground::Layers; i++)
			data.Layers[i] = LayerOnCard(terrain, i, assets);
		m_Shown.push_back(std::move(shown));
		m_Data.push_back(data);
	}
}

std::vector<TerrainPainter::Run> TerrainPainter::Choose(const Frustum& frustum, bool isOutlined)
{
	std::vector<Run> runs;
	for (uint32_t i = 0; i < m_Shown.size(); i++)
	{
		if (isOutlined && !m_Shown[i].IsOutlined)
			continue;
		const auto first = static_cast<uint32_t>(m_Squares.size());
		m_Shown[i].Levels.Choose(frustum, i, m_Squares);
		const uint32_t count = static_cast<uint32_t>(m_Squares.size()) - first;
		if (count == 0)
			continue;
		m_Shown[i].IsChosen = true;
		runs.push_back({i, first, count});
	}
	return runs;
}

// --- on the card ---

void TerrainPainter::Forget()
{
	m_Shown.clear();
	m_Cards.clear();
	m_TryAgainAt = 0;
	m_NoRoomFor = 0;
}

bool TerrainPainter::UseSame(Shown& shown)
{
	for (const std::unique_ptr<OnCard>& card : m_Cards)
		if (card->Lies->HasSameBlocks(*shown.Levels.Placed().Cells))
		{
			card->LastUse = m_Picture;
			card->User = shown.User;
			shown.Card = card.get();
			return true;
		}
	return false;
}

TerrainPainter::OnCard* TerrainPainter::Find(const Shown& shown)
{
	const Ground& ground = *shown.Levels.Placed().Cells;
	// What another terrain needs in this very picture is left as it is.
	const auto isFree = [&](const std::unique_ptr<OnCard>& card)
	{ return card->LastUse != m_Picture && card->Lies->Blocks() == ground.Blocks(); };
	for (const std::unique_ptr<OnCard>& card : m_Cards)
		if (isFree(card) && card->User == shown.User)
			return card.get();
	// The same level while it is played is another world, but what it stands on is hardly different.
	const auto isAlike = [&](const Ground& other)
	{
		size_t same = 0;
		for (size_t i = 0; i < ground.HeightBlocks().size(); i++)
			same += (ground.HeightBlocks()[i] == other.HeightBlocks()[i] ? 1u : 0u) +
					(ground.LayerBlocks()[i] == other.LayerBlocks()[i] ? 1u : 0u);
		return same >= ground.HeightBlocks().size();
	};
	for (const std::unique_ptr<OnCard>& card : m_Cards)
		if (isFree(card) && isAlike(*card->Lies))
			return card.get();
	return nullptr;
}

TerrainPainter::OnCard* TerrainPainter::Take(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const Shown& shown)
{
	const std::shared_ptr<const Ground>& ground = shown.Levels.Placed().Cells;
	OnCard* card = Find(shown);
	if (!card)
	{
		if (m_Picture < m_TryAgainAt && ground->HeightBlocks().size() >= m_NoRoomFor)
			return nullptr;
		// Of another size, so nothing of it can be used again.
		std::erase_if(
			m_Cards, [&](const auto& other) { return other->LastUse != m_Picture && other->User == shown.User; });
		card = m_Cards.emplace_back(std::make_unique<OnCard>()).get();
	}
	if (Upload(device, commands, *card, ground))
	{
		card->Lies = ground;
		return card;
	}
	std::erase_if(m_Cards, [&](const auto& other) { return other.get() == card; });
	// What no terrain of the scene has any more gives way. One that is only out of sight keeps its room, or two views
	// would take it from each other.
	const auto isLeftOver = [&](const std::unique_ptr<OnCard>& other)
	{
		return other->LastUse != m_Picture &&
			   std::ranges::none_of(m_Shown, [&](const Shown& one) { return one.User == other->User; });
	};
	m_TryAgainAt = m_Picture + (std::erase_if(m_Cards, isLeftOver) > 0 ? s_UntilFree : s_KeptFor);
	m_NoRoomFor = ground->HeightBlocks().size();
	return nullptr;
}

bool TerrainPainter::Upload(
	nvrhi::IDevice* device, nvrhi::ICommandList* commands, OnCard& card, const std::shared_ptr<const Ground>& ground)
{
	const uvec2 cells(ground->Cells());
	const auto make = [&](nvrhi::TextureHandle& texture, const char* name, uvec2 size, uint32_t mips, Format format)
	{
		if (!texture)
			texture = device->createTexture(nvrhi::TextureDesc()
					.setDebugName(name)
					.setWidth(size.x)
					.setHeight(size.y)
					.setMipLevels(mips)
					.setFormat(format)
					.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		return texture != nullptr;
	};
	if (!make(card.Heights, "TerrainHeights", cells + 1u, 1, Format::R32_FLOAT) ||
		!make(card.Slopes, "TerrainSlopes", cells, s_Mips, Format::RG16_FLOAT) ||
		!make(card.Shares, "TerrainShares", cells, s_Mips, Format::RGBA8_UNORM))
		return false;
	const Ground* before = card.Lies.get();
	const std::vector<Ground::HeightsPointer>* heights = before ? &before->HeightBlocks() : nullptr;
	const ivec2 blocks = ground->Blocks();
	for (size_t i = 0; i < ground->HeightBlocks().size(); i++)
		m_BlocksWritten += !before || before->HeightBlocks()[i] != ground->HeightBlocks()[i] ||
						   before->LayerBlocks()[i] != ground->LayerBlocks()[i];
	return TakeBlocks(device, commands, card.Heights, blocks, ground->HeightBlocks(), heights, HeightsOf) &&
		   TakeBlocks(device, commands, card.Slopes, blocks, ground->HeightBlocks(), heights, SlopesOf) &&
		   TakeBlocks(device, commands, card.Shares, blocks, ground->LayerBlocks(),
			   before ? &before->LayerBlocks() : nullptr, SharesOf);
}

void TerrainPainter::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands, bool isQuiet)
{
	m_Picture++;
	m_BlocksWritten = 0;
	m_LeftOut = 0;
	// First all that are there already, also of those that nobody sees just now, so that none is taken for another
	// terrain: two views that see one each would take it from each other in every picture.
	for (Shown& shown : m_Shown)
		UseSame(shown);
	// Of a terrain that is still there but out of sight, and was dug meanwhile, most of what lies there is good as
	// well. What nobody needs goes first, so that there is room.
	std::erase_if(m_Cards,
		[&](const auto& card)
		{
			return card->LastUse + s_KeptFor < m_Picture &&
				   std::ranges::none_of(
					   m_Shown, [&](const Shown& shown) { return !shown.Card && shown.User == card->User; });
		});
	for (Shown& shown : m_Shown)
	{
		// One before it may have brought the same ground in this very picture.
		if (!shown.IsChosen || shown.Card || UseSame(shown))
			continue;
		shown.Card = Take(device, commands, shown);
		if (shown.Card)
		{
			shown.Card->LastUse = m_Picture;
			shown.Card->User = shown.User;
			continue;
		}
		m_LeftOut++;
		if (!m_HasComplained && !isQuiet)
		{
			m_HasComplained = true;
			const ivec2 cells = shown.Levels.Placed().Cells->Cells();
			Log::Error("Render", "The graphics card does not have enough memory for a terrain of {} x {} cells",
				cells.x, cells.y);
		}
	}
	if (m_Shown.empty())
		return;
	if (!std::exchange(m_HasCorners, true))
	{
		std::vector<uint16_t> corners;
		corners.reserve(CornerCount);
		constexpr uint32_t across = Shaders::TerrainPatchCorners;
		for (uint32_t z = 0; z < Shaders::TerrainPatchCells; z++)
			for (uint32_t x = 0; x < Shaders::TerrainPatchCells; x++)
				for (const uint32_t corner : {0u, across, across + 1, 0u, across + 1, 1u}) // Cut as in Ground.
					corners.push_back(static_cast<uint16_t>(z * across + x + corner));
		commands->writeBuffer(m_Corners, corners.data(), corners.size() * sizeof(uint16_t));
	}
	m_Terrains.Write(device, commands, m_Data.data(), m_Data.size());
	m_Patches.Write(device, commands, m_Squares.data(), m_Squares.size());
}

nvrhi::IBindingSet* TerrainPainter::Resources(nvrhi::IDevice* device, const Run& run)
{
	OnCard* card = m_Shown[run.Terrain].Card;
	return card ? card->Set.Get(device, m_Layout,
					  nvrhi::BindingSetDesc()
						  .addItem(BindingSetItem::StructuredBuffer_SRV(29, m_Terrains.Get()))
						  .addItem(BindingSetItem::StructuredBuffer_SRV(30, m_Patches.Get()))
						  .addItem(BindingSetItem::Texture_SRV(31, card->Heights))
						  .addItem(BindingSetItem::Texture_SRV(32, card->Slopes))
						  .addItem(BindingSetItem::Texture_SRV(33, card->Shares)))
				: nullptr;
}

} // namespace Engine
