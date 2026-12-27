#include "Engine/Render/RayScene.h"

#include "Engine/Core/Hash.h"

#include <algorithm>
#include <cassert>
#include <iterator>

namespace Engine
{

// The card may still be tracing rays through what was drawn last, while a new picture is made. A few views may be drawn
// for each picture of the window, and three pictures may be on their way.
static constexpr uint64_t s_RoundsKept = 32;

static uint64_t AddressOf(nvrhi::IBuffer* buffer, uint64_t offset)
{
	return buffer->getGpuVirtualAddress() + offset;
}

static uvec2 Halves(uint64_t address)
{
	return {static_cast<uint32_t>(address), static_cast<uint32_t>(address >> 32)};
}

template <class T>
static uint64_t HashOf(const T& value, uint64_t seed)
{
	return HashBytes(std::as_bytes(std::span(&value, 1)), seed);
}

static nvrhi::rt::GeometryDesc Describe(const RayShape& shape, const MeshPart& part)
{
	nvrhi::rt::GeometryTriangles triangles;
	triangles.setIndexBuffer(shape.Indices).setIndexFormat(nvrhi::Format::R32_UINT).setIndexCount(part.IndexCount);
	triangles.setIndexOffset(uint64_t(part.FirstIndex) * sizeof(uint32_t));
	triangles.setVertexBuffer(shape.Positions).setVertexFormat(nvrhi::Format::RGB32_FLOAT);
	triangles.setVertexCount(shape.VertexCount).setVertexStride(sizeof(vec3));
	return nvrhi::rt::GeometryDesc().setTriangles(triangles);
}

RayScene::RayScene(nvrhi::IDevice* device)
	: m_Device(device),
	  m_IsPossible(device->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct) &&
				   device->queryFeatureSupport(nvrhi::Feature::RayQuery))
{
}

void RayScene::Begin()
{
	Rest();
	std::swap(m_Things, m_LastThings);
	m_Things.clear();
	m_Instances.clear();
	m_SurfaceData.clear();
	m_LayerData.clear();
	m_NewShapes.clear();
}

void RayScene::Rest()
{
	m_Round++;
	const auto isOld = [&](const auto& one) { return one.second.LastUse + s_RoundsKept < m_Round; };
	std::erase_if(m_Shapes, isOld);
	std::erase_if(m_Attributes, isOld);
}

RayScene::KeptShape& RayScene::Keep(const RayShape& shape)
{
	KeptShape& kept = m_Shapes[{shape.Positions, shape.Indices, shape.Version}];
	kept.LastUse = m_Round;
	if (kept.Positions)
		return kept;
	kept.Positions = shape.Positions;
	kept.Indices = shape.Indices;
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName("RayShape").setBuildFlags(nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
	for (const MeshPart& part : shape.Parts)
		if (part.IndexCount > 0)
		{
			kept.Parts.push_back(part);
			desc.addBottomLevelGeometry(Describe(shape, part));
		}
	if (kept.Parts.empty())
		return kept;
	kept.Structure = m_Device->createAccelStruct(desc);
	if (kept.Structure)
		m_NewShapes.push_back(&kept);
	return kept;
}

uint32_t RayScene::AddLayers(std::span<const Shaders::TerrainLayerData, Shaders::TerrainLayers> layers)
{
	const auto first = static_cast<uint32_t>(m_LayerData.size());
	m_LayerData.insert(m_LayerData.end(), layers.begin(), layers.end());
	return first;
}

void RayScene::Add(const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces,
	bool castsShadows, const Bounds& box)
{
	assert(surfaces.size() == shape.Parts.size());
	bool isAllSolid = true, isSeen = false, hasOneSided = false, hasTwoSided = false;
	for (size_t i = 0; i < surfaces.size(); i++)
		if (shape.Parts[i].IndexCount > 0)
		{
			isAllSolid &= !(surfaces[i].Flags & (Shaders::RaySurfaceIsCutout | Shaders::RaySurfaceIsTransparent));
			isSeen |= !(surfaces[i].Flags & Shaders::RaySurfaceIsTransparent);
			const bool stopsLight = surfaces[i].Flags & (Shaders::RaySurfaceIsTwoSided | Shaders::RaySurfaceIsGround);
			(stopsLight ? hasTwoSided : hasOneSided) = true;
		}
	if (!isSeen)
		return;
	KeptShape& kept = Keep(shape);
	if (!kept.Structure)
		return;
	m_Attributes[shape.Attributes] = {shape.Attributes, m_Round};
	nvrhi::rt::InstanceDesc instance;
	const mat4 rows = glm::transpose(worldFromLocal);
	static_assert(sizeof(instance.transform) == 3 * sizeof(vec4));
	std::copy_n(&rows[0][0], 12, &instance.transform[0]);
	instance.setInstanceID(static_cast<uint32_t>(m_SurfaceData.size())).setBLAS(kept.Structure);
	instance.setInstanceMask(Shaders::RaysSeeIt | (castsShadows ? Shaders::RaysOfLightHitIt : 0u));
	// The front of a triangle is where its corners go around counterclockwise, as everywhere here. That needs no flag:
	// the card looks at the numbers as if the space were left-handed. It does so before `worldFromLocal`, which may
	// mirror.
	// Rays of light pass through fronts, but not through those of ground and of what has two sides. Where there is both
	// the shader has a look at each triangle.
	using nvrhi::rt::InstanceFlags;
	instance.setFlags(
		(isAllSolid && !(hasOneSided && hasTwoSided) ? InstanceFlags::ForceOpaque : InstanceFlags::ForceNonOpaque) |
		(hasTwoSided ? InstanceFlags::TriangleCullDisable : InstanceFlags::None));
	m_Instances.push_back(instance);

	uint64_t hash = HashOf(rows, HashOf(kept.Structure.Get(), 0));
	size_t part = 0;
	for (size_t i = 0; i < surfaces.size(); i++)
	{
		if (shape.Parts[i].IndexCount == 0)
			continue;
		Shaders::RaySurface surface = surfaces[i];
		surface.Indices = Halves(AddressOf(kept.Indices, uint64_t(kept.Parts[part].FirstIndex) * sizeof(uint32_t)));
		surface.Positions = Halves(AddressOf(kept.Positions, 0));
		surface.Attributes = Halves(AddressOf(shape.Attributes, 0));
		hash = HashOf(surface.Flags, hash);
		m_SurfaceData.push_back(surface);
		part++;
	}
	hash = HashOf(castsShadows, hash);
	m_Things.push_back({hash, box});
}

void RayScene::FindChanges()
{
	m_Changes.clear();
	const auto isSame = [](const Thing& a, const Thing& b) { return a.Hash == b.Hash; };
	if (m_Things.size() == m_LastThings.size()) // Then nearly all stand where they stood before.
	{
		for (size_t i = 0; i < m_Things.size(); i++)
			if (!isSame(m_Things[i], m_LastThings[i]))
			{
				m_Changes.push_back(m_LastThings[i].Box);
				m_Changes.push_back(m_Things[i].Box);
			}
		return;
	}
	const auto byHash = [](const Thing& a, const Thing& b) { return a.Hash < b.Hash; };
	std::vector<Thing> now = m_Things;
	std::ranges::sort(now, byHash);
	std::ranges::sort(m_LastThings, byHash);
	std::vector<Thing> different;
	std::ranges::set_symmetric_difference(now, m_LastThings, std::back_inserter(different), byHash);
	for (const Thing& thing : different)
		m_Changes.push_back(thing.Box);
}

void RayScene::End(nvrhi::ICommandList* commands)
{
	FindChanges();
	const uint64_t surfaces =
		HashBytes(std::as_bytes(std::span(m_LayerData)), HashBytes(std::as_bytes(std::span(m_SurfaceData))));
	const bool haveSurfacesChanged = surfaces != m_SurfaceHash || !m_Surfaces.Get();
	if (haveSurfacesChanged)
	{
		m_SurfaceHash = surfaces;
		m_Surfaces.Write(m_Device, commands, m_SurfaceData.data(), m_SurfaceData.size());
		m_Layers.Write(m_Device, commands, m_LayerData.data(), m_LayerData.size());
	}
	for (const KeptShape* shape : m_NewShapes)
	{
		const RayShape source{.Positions = shape->Positions,
			.Indices = shape->Indices,
			.VertexCount = static_cast<uint32_t>(shape->Positions->getDesc().byteSize / sizeof(vec3))};
		std::vector<nvrhi::rt::GeometryDesc> parts;
		for (const MeshPart& part : shape->Parts)
			parts.push_back(Describe(source, part));
		commands->buildBottomLevelAccelStruct(
			shape->Structure, parts.data(), parts.size(), nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
	}
	if (haveSurfacesChanged || !m_Changes.empty() || !m_Structure)
		m_Version++;
	if (m_Changes.empty() && m_NewShapes.empty() && !haveSurfacesChanged && m_Structure)
		return;
	if (m_Instances.empty())
		m_Instances.emplace_back(); // Of nothing: a structure must not be empty.
	const auto flags =
		nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowEmptyInstances;
	if (!m_Structure || m_Instances.size() > m_MostThings)
	{
		m_MostThings = std::max(m_Instances.size(), m_MostThings * 2);
		m_Structure = m_Device->createAccelStruct(nvrhi::rt::AccelStructDesc()
				.setDebugName("RayScene")
				.setBuildFlags(flags)
				.setTopLevelMaxInstances(m_MostThings));
	}
	commands->buildTopLevelAccelStruct(m_Structure, m_Instances.data(), m_Instances.size(), flags);
}

} // namespace Engine
