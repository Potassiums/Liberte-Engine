#include "Engine/Render/PlacedClouds.h"

#include "Engine/Core/Hash.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "Shaders/PlacedCloudMapsCoarseMain.h"
#include "Shaders/PlacedCloudMapsLightMain.h"
#include "Shaders/PlacedCloudMapsOthersMain.h"
#include "Shaders/PlacedCloudMapsShapeMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static_assert(sizeof(Shaders::PlacedCloud) == 128 && sizeof(Shaders::PlacedCloudPush) == 32);
static_assert(static_cast<uint32_t>(CloudType::Cumulus) == Shaders::CloudIsCumulus &&
			  static_cast<uint32_t>(CloudType::Round) == Shaders::CloudIsRound &&
			  static_cast<uint32_t>(CloudType::Flat) == Shaders::CloudIsFlat &&
			  static_cast<uint32_t>(CloudType::Storm) == Shaders::CloudIsStorm &&
			  static_cast<uint32_t>(CloudType::Lens) == Shaders::CloudIsLens);

static constexpr float s_Extinction = 24; // In each unit of a cloud, at a Density of 1.
// From the middle to a side. In a cloud that is longer everything is drawn out, or its table would be too coarse for
// it.
static constexpr float s_MostUnits = 7;
static constexpr uint32_t s_SlotsInLayer = Shaders::PlacedSlotsAcross * Shaders::PlacedSlotsAcross;

template <class T>
static uint64_t HashOf(const T& value, uint64_t seed = 0)
{
	return HashBytes(std::as_bytes(std::span(&value, 1)), seed);
}

// The corners of a box from -1 to 1.
static vec3 CornerOf(uint32_t corner)
{
	return {corner & 1 ? 1 : -1, corner & 2 ? 1 : -1, corner & 4 ? 1 : -1};
}

Result<void> PlacedClouds::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_MakeShape.Create(device, {"ShapeMain", s_PlacedCloudMapsShapeMain}),
			 m_MakeCoarse.Create(device, {"CoarseMain", s_PlacedCloudMapsCoarseMain}),
			 m_MakeLight.Create(device, {"LightMain", s_PlacedCloudMapsLightMain}),
			 m_MakeOthers.Create(device, {"OthersMain", s_PlacedCloudMapsOthersMain}),
		 })
		if (!created)
			return created;
	m_Clamp = device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
	m_CalmSky = device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("CalmPlacedCloudSky")
			.setByteSize(sizeof(Shaders::CloudSky))
			.setIsConstantBuffer(true)
			.enableAutomaticStateTracking(ResourceStates::ConstantBuffer));
	m_None = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoPlacedClouds")
			.setDimension(nvrhi::TextureDimension::Texture3D)
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	m_CloudBuffer.Reserve(device, 1); // An empty one cannot be bound.
	m_CellBuffer.Reserve(device, 1);
	if (!m_Clamp || !m_CalmSky || !m_None || !m_CloudBuffer.Get() || !m_CellBuffer.Get())
		return Error{"the graphics card has no memory for clouds"};
	return {};
}

void PlacedClouds::Gather(const RenderScene& scene, vec3 eye)
{
	m_Clouds.clear();
	m_Shadow = {};
	m_TablesMade = 0;
	size_t number = 0;
	for (const RenderCloud& one : scene.Clouds)
	{
		number++;
		const Cloud& cloud = *one.Component;
		const mat4 worldFromBox = WorldFromCloudBox(cloud, one.WorldFromLocal);
		const float space = std::abs(glm::determinant(mat3(worldFromBox)));
		if (!(space > 0) || !std::isfinite(space) || !(cloud.Density > 0))
			continue;
		const mat4 rows = glm::transpose(glm::inverse(worldFromBox));
		const vec3 half(
			glm::length(vec3(worldFromBox[0])), glm::length(vec3(worldFromBox[1])), glm::length(vec3(worldFromBox[2])));
		// What it is made of is as large as the cloud is thick, and smaller in one that is as high as it is wide.
		const float unit = std::min({half.x, half.y, half.z, 0.55f * std::cbrt(half.x * half.y * half.z)}) *
						   (cloud.Type == CloudType::Storm ? 0.6f : 1.0f);
		Placed& placed = m_Clouds.emplace_back();
		placed.Number = number;
		placed.WorldFromBox = worldFromBox;
		placed.Middle = vec3(worldFromBox[3]);
		for (uint32_t corner = 0; corner < 4; corner++) // Those across from them are as far away.
			placed.Reach = std::max(placed.Reach, glm::length(mat3(worldFromBox) * CornerOf(corner)));
		const auto seed = static_cast<uint32_t>(cloud.Seed);
		placed.Data = {.BoxRow0 = rows[0],
			.BoxRow1 = rows[1],
			.BoxRow2 = rows[2],
			// On its way between two steps of a game it changes in its last digits, and must not count as another
			// cloud.
			.Half = glm::round(glm::min(half / unit, vec3(s_MostUnits)) * 1024.0f) / 1024.0f,
			.Unit = unit,
			.Color = cloud.Color,
			.Density = s_Extinction * cloud.Density,
			// Far apart for numbers that follow each other, so that their clouds have nothing in common.
			.Noise = glm::fract(vec3(static_cast<float>(seed % 4096)) * vec3(0.754878f, 0.569840f, 0.430160f)),
			.Detail = cloud.Detail * (cloud.Type == CloudType::Lens ? 0.25f : 1.0f),
			.Type = static_cast<uint32_t>(cloud.Type),
			.Seed = seed};
	}
	if (m_Clouds.size() <= Shaders::MostPlacedClouds)
		return;
	std::ranges::stable_sort(m_Clouds, std::ranges::greater(),
		[&](const Placed& placed) { return placed.Reach / std::max(glm::distance(placed.Middle, eye), placed.Reach); });
	m_Clouds.resize(Shaders::MostPlacedClouds);
	// Which of them looks larger changes with every step of the eye, and none of them is another cloud for that.
	std::ranges::sort(m_Clouds, {}, &Placed::Number);
}

bool PlacedClouds::MakeTables(uint32_t slots)
{
	if (m_Slots.size() >= slots)
		return true;
	uint32_t layers = std::max(static_cast<uint32_t>(m_Slots.size()) / s_SlotsInLayer, 1u);
	while (layers * s_SlotsInLayer < slots)
		layers *= 2;
	const auto make = [&](const char* name, uint32_t texels, Format format)
	{
		return m_Device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setDimension(nvrhi::TextureDimension::Texture3D)
				.setWidth(texels * Shaders::PlacedSlotsAcross)
				.setHeight(texels * Shaders::PlacedSlotsAcross)
				.setDepth(texels * layers)
				.setFormat(format)
				.setIsUAV(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	m_Shapes = make("PlacedCloudShapes", Shaders::PlacedShapeTexels, Format::R16_FLOAT);
	m_Coarse = make("PlacedCloudsCoarse", Shaders::PlacedLightTexels, Format::R8_UNORM);
	m_Light = make("PlacedCloudLight", Shaders::PlacedLightTexels, Format::RGBA16_FLOAT);
	m_Others = make("PlacedCloudOthers", Shaders::PlacedLightTexels, Format::R16_FLOAT);
	m_Slots.clear();
	if (!m_Shapes || !m_Coarse || !m_Light || !m_Others)
	{
		m_Shapes = m_Coarse = m_Light = m_Others = nullptr;
		return false;
	}
	m_Slots.resize(size_t(layers) * s_SlotsInLayer);
	return true;
}

// Those that have not changed keep theirs, whatever was added before them or taken away.
void PlacedClouds::ChooseSlots(const std::vector<uint64_t>& shapes, const std::vector<uint64_t>& lights)
{
	constexpr uint32_t None = 0xffffffff;
	m_SlotOf.assign(m_Clouds.size(), None);
	for (Slot& slot : m_Slots)
		slot.IsTaken = false;
	for (int round = 0; round < 3; round++)
		for (size_t i = 0; i < m_Clouds.size(); i++)
		{
			if (m_SlotOf[i] != None)
				continue;
			const auto found = std::ranges::find_if(m_Slots,
				[&](const Slot& slot)
				{
					return !slot.IsTaken &&
						   (round == 2 || (slot.Shape == shapes[i] && (round == 1 || slot.Light == lights[i])));
				});
			if (found == m_Slots.end())
				continue;
			found->IsTaken = true;
			m_SlotOf[i] = static_cast<uint32_t>(found - m_Slots.begin());
		}
}

// The sun and the wind move all the time, but hardly anything changes for the light from one picture to the next.
static Shaders::CloudSky Calm(Shaders::CloudSky sky)
{
	const auto stepwise = [](float value, float step) { return std::round(value / step) * step; };
	for (Shaders::CloudLayer& layer : sky.Layers)
	{
		layer.Drift = stepwise(layer.Drift, 16);
		layer.Risen = 0;
	}
	sky.ToLight = glm::normalize(
		vec3(stepwise(sky.ToLight.x, 0.002f), stepwise(sky.ToLight.y, 0.002f), stepwise(sky.ToLight.z, 0.002f)));
	sky.Light = sky.FromSky = sky.FromGround = vec3(0); // How bright it is does not matter for how far it gets.
	return sky;
}

static vec3 FromWind(const Shaders::CloudSky& sky, vec3 way)
{
	return {sky.Along.x * way.x - sky.Along.y * way.z, way.y, sky.Along.y * way.x + sky.Along.x * way.z};
}

void PlacedClouds::Update(nvrhi::ICommandList* commands, const Shaders::CloudSky& sky, const Sources& sources)
{
	if (m_Clouds.empty())
		return;
	if (!sources.Noise || !MakeTables(static_cast<uint32_t>(m_Clouds.size())))
	{
		m_Clouds.clear();
		return;
	}
	const Shaders::CloudSky calm = Calm(sky);
	commands->writeBuffer(m_CalmSky, &calm, sizeof(calm));
	commands->setBufferState(m_CalmSky, ResourceStates::ConstantBuffer); // As CloudPainter does.
	commands->commitBarriers();

	// --- which tables are still right ---

	const vec3 toLight = FromWind(calm, calm.ToLight);
	const size_t count = m_Clouds.size();
	std::vector<uint64_t> shapes(count), lights(count), others(count);
	std::vector<uvec4> shading(count, uvec4(0));
	for (size_t i = 0; i < count; i++)
	{
		const Shaders::PlacedCloud& cloud = m_Clouds[i].Data;
		// The world as the cloud sees it, whatever its size.
		const mat3 turned(
			vec3(cloud.BoxRow0) * cloud.Unit, vec3(cloud.BoxRow1) * cloud.Unit, vec3(cloud.BoxRow2) * cloud.Unit);
		shapes[i] = HashOf(vec4(cloud.Half, cloud.Detail), HashOf(uvec2(cloud.Type, cloud.Seed)));
		lights[i] = HashOf(cloud.Density, shapes[i]);
		for (const vec3 way : {toLight * turned, vec3(0, 1, 0) * turned})
			lights[i] = HashOf(glm::ivec3(glm::round(way * 4096.0f)), lights[i]);
	}
	ChooseSlots(shapes, lights);
	for (size_t i = 0; i < count; i++)
	{
		const Placed& own = m_Clouds[i];
		others[i] = HashOf(calm, HashOf(own.WorldFromBox));
		for (size_t j = 0; j < count; j++)
		{
			const Placed& other = m_Clouds[j];
			const vec3 between = other.Middle - own.Middle;
			const float ahead = glm::dot(between, toLight), reach = own.Reach + other.Reach;
			if (j == i || ahead < -reach || glm::length(between - toLight * ahead) > reach)
				continue;
			shading[i][static_cast<int>(j / 32)] |= 1u << (j % 32);
			others[i] = HashOf(other.WorldFromBox, HashOf(lights[j], others[i]));
		}
	}

	// --- and those that are not ---

	const float deep = 1.0f / static_cast<float>(m_Slots.size() / s_SlotsInLayer);
	std::vector<Shaders::PlacedCloud> data;
	for (size_t i = 0; i < count; i++)
	{
		Shaders::PlacedCloud& cloud = m_Clouds[i].Data;
		const uint32_t slot = m_SlotOf[i], across = Shaders::PlacedSlotsAcross;
		cloud.Slot = vec3(slot % across, slot / across % across, slot / s_SlotsInLayer) *
					 vec3(1.0f / across, 1.0f / across, deep);
		cloud.SlotDeep = deep;
		data.push_back(cloud);
	}
	m_CloudBuffer.Write(m_Device, commands, data.data(), data.size());
	const auto resources = [&]
	{
		return nvrhi::BindingSetDesc()
			.addItem(BindingSetItem::PushConstants(1, sizeof(Shaders::PlacedCloudPush)))
			.addItem(BindingSetItem::StructuredBuffer_SRV(0, m_CloudBuffer.Get()));
	};
	constexpr uint32_t ShapeGroups = Shaders::PlacedShapeTexels / 4, LightGroups = Shaders::PlacedLightTexels / 4;
	const auto make = [&](ComputePass& pass, nvrhi::IBindingSet* set, size_t cloud, uint32_t groups)
	{
		const Shaders::PlacedCloudPush push{shading[cloud], static_cast<uint32_t>(cloud), {}};
		pass.Run(commands, set, push, groups, groups, groups);
		m_TablesMade++;
	};
	const auto constants = BindingSetItem::ConstantBuffer(0, m_CalmSky);
	const auto noise = BindingSetItem::Texture_SRV(1, sources.Noise), shape = BindingSetItem::Texture_SRV(2, m_Shapes);
	const auto wrap = BindingSetItem::Sampler(0, sources.Wrap), clamp = BindingSetItem::Sampler(1, m_Clamp);
	std::vector<bool> isNewLight(count);
	for (size_t i = 0; i < count; i++)
	{
		Slot& slot = m_Slots[m_SlotOf[i]];
		isNewLight[i] = slot.Light != lights[i];
		if (slot.Shape != shapes[i])
			make(m_MakeShape,
				m_ShapeSet.Get(m_MakeShape, resources().addItem(BindingSetItem::Texture_UAV(0, m_Shapes))), i,
				ShapeGroups);
		slot.Shape = shapes[i];
		slot.Light = lights[i];
	}
	for (size_t i = 0; i < count; i++)
		if (isNewLight[i])
			make(m_MakeCoarse,
				m_CoarseSet.Get(
					m_MakeCoarse, resources().addItem(noise).addItem(shape).addItem(wrap).addItem(clamp).addItem(
									  BindingSetItem::Texture_UAV(1, m_Coarse))),
				i, LightGroups);
	for (size_t i = 0; i < count; i++)
		if (isNewLight[i])
			make(m_MakeLight,
				m_LightSet.Get(m_MakeLight, resources()
												.addItem(constants)
												.addItem(BindingSetItem::Texture_SRV(3, m_Coarse))
												.addItem(clamp)
												.addItem(BindingSetItem::Texture_UAV(2, m_Light))),
				i, LightGroups);
	for (size_t i = 0; i < count; i++)
	{
		Slot& slot = m_Slots[m_SlotOf[i]];
		if (slot.Others == others[i])
			continue;
		slot.Others = others[i];
		make(m_MakeOthers,
			m_OthersSet.Get(m_MakeOthers, resources()
											  .addItem(constants)
											  .addItem(BindingSetItem::Texture_SRV(4, m_Light))
											  .addItem(BindingSetItem::Texture_SRV(5, sources.SkyShadows))
											  .addItem(wrap)
											  .addItem(clamp)
											  .addItem(BindingSetItem::Texture_UAV(3, m_Others))),
			i, LightGroups);
	}
	FillCells(FromWind(sky, sky.ToLight));
	m_CellBuffer.Write(m_Device, commands, m_Cells.data(), m_Cells.size());
}

// Looks at all of them from the light, and says for each square of what it sees which of them are there.
void PlacedClouds::FillCells(vec3 toLight)
{
	const vec3 side = glm::normalize(glm::cross(toLight, std::abs(toLight.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
	const vec3 top = glm::cross(toLight, side);
	struct Range
	{
		vec2 Low{1e30f}, High{-1e30f};
	};
	std::vector<Range> ranges;
	Range all;
	float highest = -1e30f;
	for (const Placed& cloud : m_Clouds)
	{
		Range& range = ranges.emplace_back();
		for (uint32_t corner = 0; corner < 8; corner++)
		{
			const vec3 at(cloud.WorldFromBox * vec4(CornerOf(corner), 1));
			const vec2 seen(glm::dot(at, side), glm::dot(at, top));
			range = {glm::min(range.Low, seen), glm::max(range.High, seen)};
			highest = std::max(highest, at.y);
		}
		all = {glm::min(all.Low, range.Low), glm::max(all.High, range.High)};
	}
	constexpr int Across = Shaders::PlacedCellsAcross;
	const vec2 scale = static_cast<float>(Across) / glm::max(all.High - all.Low, vec2(1e-6f));
	m_Cells.assign(size_t(Across) * Across, uvec4(0));
	for (size_t i = 0; i < ranges.size(); i++)
	{
		// A little more, because the card computes with other last digits.
		const ivec2 low = glm::clamp(ivec2(glm::floor((ranges[i].Low - all.Low) * scale - 0.01f)), 0, Across - 1);
		const ivec2 high = glm::clamp(ivec2(glm::floor((ranges[i].High - all.Low) * scale + 0.01f)), 0, Across - 1);
		for (int y = low.y; y <= high.y; y++)
			for (int x = low.x; x <= high.x; x++)
				m_Cells[size_t(y) * Across + size_t(x)][static_cast<int>(i / 32)] |= 1u << (i % 32);
	}
	m_Shadow.PlacedCount = static_cast<uint32_t>(m_Clouds.size());
	m_Shadow.CellsX = side * scale.x;
	m_Shadow.CellsFromX = -all.Low.x * scale.x;
	m_Shadow.CellsY = top * scale.y;
	m_Shadow.CellsFromY = -all.Low.y * scale.y;
	m_Shadow.PlacedTop = highest;
}

uint64_t PlacedClouds::Hash(uint64_t seed) const
{
	uint64_t hash = seed;
	for (const Placed& cloud : m_Clouds)
		hash = HashOf(vec2(cloud.Data.Density, cloud.Data.Detail),
			HashOf(uvec2(cloud.Data.Type, cloud.Data.Seed), HashOf(cloud.WorldFromBox, hash)));
	return hash;
}

std::vector<uvec4> PlacedClouds::TilesOf(const Shaders::FrameConstants& frame) const
{
	constexpr ivec2 Count(Shaders::PlacedTilesAcross, Shaders::PlacedTilesDown);
	std::vector<uvec4> tiles;
	for (size_t i = 0; i < m_Clouds.size(); i++)
	{
		std::array<vec4, 8> corners;
		for (uint32_t corner = 0; corner < 8; corner++)
			corners[corner] = frame.ClipFromWorld * (m_Clouds[i].WorldFromBox * vec4(CornerOf(corner), 1));
		// Its corners before the eye, and where its edges get there.
		constexpr float Nearest = 1e-4f;
		vec2 low(1e30f), high(-1e30f);
		const auto add = [&](const vec4& clip)
		{
			const vec2 at = vec2(clip) / clip.w * vec2(0.5f, -0.5f) + 0.5f;
			low = glm::min(low, at);
			high = glm::max(high, at);
		};
		for (uint32_t corner = 0; corner < 8; corner++)
		{
			const vec4& here = corners[corner];
			if (here.w >= Nearest)
				add(here);
			for (uint32_t axis = 1; axis < 8; axis *= 2)
				if (const vec4& there = corners[corner | axis];
					!(corner & axis) && (here.w < Nearest) != (there.w < Nearest))
					add(glm::mix(here, there, (Nearest - here.w) / (there.w - here.w)));
		}
		// Of a ray for 4 x 4 pixels, and what is blurred into its neighbours.
		const vec2 beside = frame.PixelSize * 8.0f;
		low -= beside;
		high += beside;
		if (!(low.x < 1 && low.y < 1 && high.x > 0 && high.y > 0))
			continue;
		if (tiles.empty())
			tiles.resize(size_t(Count.x) * Count.y, uvec4(0));
		const ivec2 first(glm::clamp(low, 0.0f, 0.999f) * vec2(Count)),
			last(glm::clamp(high, 0.0f, 0.999f) * vec2(Count));
		for (int y = first.y; y <= last.y; y++)
			for (int x = first.x; x <= last.x; x++)
				tiles[size_t(y) * Count.x + size_t(x)][static_cast<int>(i / 32)] |= 1u << (i % 32);
	}
	return tiles;
}

void PlacedClouds::AddToShadow(Shaders::CloudShadow& shadow) const
{
	shadow.PlacedCount = m_Shadow.PlacedCount;
	shadow.CellsX = m_Shadow.CellsX;
	shadow.CellsFromX = m_Shadow.CellsFromX;
	shadow.CellsY = m_Shadow.CellsY;
	shadow.CellsFromY = m_Shadow.CellsFromY;
	shadow.PlacedTop = m_Shadow.PlacedTop;
}

void PlacedClouds::AddShadow(nvrhi::BindingSetDesc& desc, uint32_t first) const
{
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(first, m_CloudBuffer.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(first + 1, m_CellBuffer.Get()))
		.addItem(BindingSetItem::Texture_SRV(first + 2, m_Light ? m_Light : m_None));
}

void PlacedClouds::AddShapes(nvrhi::BindingSetDesc& desc, uint32_t shapes, uint32_t others) const
{
	desc.addItem(BindingSetItem::Texture_SRV(shapes, m_Shapes ? m_Shapes : m_None))
		.addItem(BindingSetItem::Texture_SRV(others, m_Others ? m_Others : m_None));
}

void PlacedClouds::AddForView(nvrhi::BindingSetDesc& desc) const
{
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(10, m_CloudBuffer.Get()))
		.addItem(BindingSetItem::Texture_SRV(11, m_Shapes))
		.addItem(BindingSetItem::Texture_SRV(12, m_Light))
		.addItem(BindingSetItem::Texture_SRV(13, m_Others));
}

} // namespace Engine
