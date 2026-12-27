#include "Engine/Render/RayScene.h"

#include "Engine/Core/Hash.h"
#include "Engine/Render/RenderAssets.h"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <utility>

namespace Engine
{

// The card may still be tracing rays through what was drawn last, while a new picture is made. A few views may be drawn
// for each picture of the window, and three pictures may be on their way.
static constexpr uint64_t s_RoundsKept = 32;
// After so many pictures in which it moved a shape is built anew: what lay beside each other may be far apart by then,
// and rays would look in vain in more and more places.
static constexpr uint32_t s_MostMoves = 240;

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
	triangles.setVertexOffset(uint64_t(shape.FirstVertex) * sizeof(vec3));
	triangles.setVertexCount(shape.VertexCount).setVertexStride(sizeof(vec3));
	return nvrhi::rt::GeometryDesc().setTriangles(triangles);
}

static std::vector<MeshPart> PartsWithTriangles(std::span<const MeshPart> all)
{
	std::vector<MeshPart> parts;
	std::ranges::copy_if(all, std::back_inserter(parts), [](const MeshPart& part) { return part.IndexCount > 0; });
	return parts;
}

static nvrhi::rt::AccelStructDesc DescribeStructure(
	const RayShape& shape, std::span<const MeshPart> parts, nvrhi::rt::AccelStructBuildFlags flags)
{
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName("RayShape").setBuildFlags(flags);
	for (const MeshPart& part : parts)
		desc.addBottomLevelGeometry(Describe(shape, part));
	return desc;
}

std::shared_ptr<RayShapes::Kept> RayShapes::Get(const RayShape& shape)
{
	std::weak_ptr<Kept>& known = m_Shapes[{shape.Positions, shape.Indices, shape.Version}];
	if (std::shared_ptr<Kept> kept = known.lock())
		return kept;
	const auto kept = std::make_shared<Kept>();
	known = kept;
	kept->Positions = shape.Positions;
	kept->Indices = shape.Indices;
	kept->VertexCount = shape.VertexCount;
	kept->Number = ++m_LastNumber;
	kept->Parts = PartsWithTriangles(shape.Parts);
	if (!kept->Parts.empty())
		kept->Structure = m_Device->createAccelStruct(
			DescribeStructure(shape, kept->Parts, nvrhi::rt::AccelStructBuildFlags::PreferFastTrace));
	if (m_Shapes.size() >= m_LookAgainAt)
	{
		std::erase_if(m_Shapes, [](const auto& one) { return one.second.expired(); });
		m_LookAgainAt = std::max<size_t>(m_Shapes.size() * 2, 64);
	}
	return kept;
}

void RayShapes::Build(nvrhi::ICommandList* commands, Kept& shape)
{
	if (std::exchange(shape.IsBuilt, true))
		return;
	const RayShape source{.Positions = shape.Positions, .Indices = shape.Indices, .VertexCount = shape.VertexCount};
	std::vector<nvrhi::rt::GeometryDesc> parts;
	for (const MeshPart& part : shape.Parts)
		parts.push_back(Describe(source, part));
	commands->buildBottomLevelAccelStruct(
		shape.Structure, parts.data(), parts.size(), nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
}

size_t RayShapes::Count() const
{
	return static_cast<size_t>(std::ranges::count_if(m_Shapes, [](const auto& one) { return !one.second.expired(); }));
}

void RayShapes::KeepForAWhile(nvrhi::IResource* resource)
{
	if (resource)
		m_LetGo.emplace_back(m_Round, resource);
}

void RayShapes::BeginRound()
{
	m_Round++;
	while (!m_LetGo.empty() && m_LetGo.front().first + s_RoundsKept < m_Round)
		m_LetGo.pop_front();
}

RayScene::RayScene(nvrhi::IDevice* device, std::shared_ptr<RayShapes> shapes)
	: m_Device(device),
	  m_Kept(std::move(shapes)),
	  m_IsPossible(device->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct) &&
				   device->queryFeatureSupport(nvrhi::Feature::RayQuery))
{
}

RayScene::~RayScene()
{
	for (const auto& [_, used] : m_Shapes)
		for (nvrhi::IResource* resource :
			std::initializer_list<nvrhi::IResource*>{used.Shape->Structure, used.Shape->Positions, used.Shape->Indices})
			m_Kept->KeepForAWhile(resource);
	for (const auto& [_, moving] : m_MovingShapes)
		m_Kept->KeepForAWhile(moving.Structure);
	for (const auto& [_, kept] : m_Buffers)
		m_Kept->KeepForAWhile(kept.Buffer);
}

void RayScene::Begin()
{
	Rest();
	std::swap(m_Things, m_LastThings);
	m_Things.clear();
	m_Instances.clear();
	m_Many.clear();
	m_SurfaceData.clear();
	m_LayerData.clear();
	m_NewShapes.clear();
}

void RayScene::Rest()
{
	m_Round++;
	const auto isOld = [&](const auto& one) { return one.second.LastUse + s_RoundsKept < m_Round; };
	std::erase_if(m_Shapes, isOld);
	std::erase_if(m_MovingShapes, isOld);
	std::erase_if(m_Buffers, isOld);
}

uint32_t RayScene::AddLayers(std::span<const Shaders::TerrainLayerData, Shaders::TerrainLayers> layers)
{
	const auto first = static_cast<uint32_t>(m_LayerData.size());
	m_LayerData.insert(m_LayerData.end(), layers.begin(), layers.end());
	return first;
}

// Whether rays meet any part of it at all.
static bool IsSeen(const RayShape& shape, std::span<const Shaders::RaySurface> surfaces)
{
	assert(surfaces.size() == shape.Parts.size());
	for (size_t i = 0; i < surfaces.size(); i++)
		if (shape.Parts[i].IndexCount > 0 && !(surfaces[i].Flags & Shaders::RaySurfaceIsTransparent))
			return true;
	return false;
}

void RayScene::Add(const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces,
	bool castsShadows, const Bounds& box)
{
	if (!IsSeen(shape, surfaces))
		return;
	if (const RayShapes::Kept* kept = Use(shape))
		Place(kept->Structure, kept->Number, kept->Parts, shape, worldFromLocal, surfaces, castsShadows, box);
}

void RayScene::AddMany(const RayShape& shape, uint32_t first, uint32_t count,
	std::span<const Shaders::RaySurface> surfaces, bool castsShadows, const Bounds& box)
{
	const RayShapes::Kept* kept = IsSeen(shape, surfaces) ? Use(shape) : nullptr;
	if (!kept)
		return;
	Place(kept->Structure, kept->Number, kept->Parts, shape, mat4(1), surfaces, castsShadows, box);
	m_Many.push_back({m_Instances.back(), first, count});
	m_Instances.pop_back();
}

// Null: rays cannot meet it.
const RayShapes::Kept* RayScene::Use(const RayShape& shape)
{
	assert(shape.FirstVertex == 0);
	UsedShape& used = m_Shapes[{shape.Positions, shape.Indices, shape.Version}];
	used.LastUse = m_Round;
	if (!used.Shape)
		used.Shape = m_Kept->Get(shape);
	RayShapes::Kept& kept = *used.Shape;
	if (!kept.Structure)
		return nullptr;
	if (!kept.IsBuilt)
		m_NewShapes.push_back(&kept);
	return &kept;
}

void RayScene::AddMoving(uint64_t who, uint64_t form, const RayShape& shape, const mat4& worldFromLocal,
	std::span<const Shaders::RaySurface> surfaces, bool castsShadows, const Bounds& box)
{
	if (!IsSeen(shape, surfaces))
		return;
	MovingShape& moving = m_MovingShapes[who];
	const bool isNew = moving.LastUse == 0;
	moving.LastUse = m_Round;
	if (isNew)
	{
		using nvrhi::rt::AccelStructBuildFlags;
		moving.Parts = PartsWithTriangles(shape.Parts);
		moving.Structure = m_Device->createAccelStruct(DescribeStructure(
			shape, moving.Parts, AccelStructBuildFlags::PreferFastTrace | AccelStructBuildFlags::AllowUpdate));
	}
	if (!moving.Structure)
		return;
	moving.HasToMove |= isNew || moving.Form != form;
	moving.Form = form;
	moving.Source = shape;
	moving.Source.Parts = {};
	m_Buffers[shape.Positions] = {shape.Positions, m_Round}; // Of the others the shape has it.
	Place(moving.Structure, HashOf(form, who), moving.Parts, shape, worldFromLocal, surfaces, castsShadows, box);
}

void RayScene::Place(nvrhi::rt::IAccelStruct* structure, uint64_t what, std::span<const MeshPart> parts,
	const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces, bool castsShadows,
	const Bounds& box)
{
	bool isAllSolid = true, isAllGround = true, hasOneSided = false, hasTwoSided = false;
	for (size_t i = 0; i < surfaces.size(); i++)
		if (shape.Parts[i].IndexCount > 0)
		{
			isAllSolid &= !(surfaces[i].Flags & (Shaders::RaySurfaceIsCutout | Shaders::RaySurfaceIsTransparent));
			isAllGround &= (surfaces[i].Flags & Shaders::RaySurfaceIsGround) != 0;
			const bool stopsLight = surfaces[i].Flags & (Shaders::RaySurfaceIsTwoSided | Shaders::RaySurfaceIsGround);
			(stopsLight ? hasTwoSided : hasOneSided) = true;
		}
	m_Buffers[shape.Attributes] = {shape.Attributes, m_Round};
	nvrhi::rt::InstanceDesc instance;
	const mat4 rows = glm::transpose(worldFromLocal);
	static_assert(sizeof(instance.transform) == 3 * sizeof(vec4));
	std::copy_n(&rows[0][0], 12, &instance.transform[0]);
	instance.setInstanceID(static_cast<uint32_t>(m_SurfaceData.size())).setBLAS(structure);
	instance.setInstanceMask(Shaders::RaysSeeIt | (castsShadows ? Shaders::RaysOfLightHitIt : 0u) |
							 (isAllGround ? Shaders::RaysForGroundHitIt : 0u));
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

	uint64_t hash = HashOf(rows, HashOf(what, 0));
	size_t part = 0;
	for (size_t i = 0; i < surfaces.size(); i++)
	{
		if (shape.Parts[i].IndexCount == 0)
			continue;
		Shaders::RaySurface surface = surfaces[i];
		const bool isGround = surface.Flags & Shaders::RaySurfaceIsGround;
		surface.Indices = Halves(AddressOf(shape.Indices, uint64_t(parts[part].FirstIndex) * sizeof(uint32_t)));
		surface.Positions = Halves(AddressOf(shape.Positions, uint64_t(shape.FirstVertex) * sizeof(vec3)));
		surface.Attributes = Halves(AddressOf(
			shape.Attributes, uint64_t(shape.FirstVertex) * (isGround ? sizeof(uint32_t) : s_VertexAttributesSize)));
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

void RayScene::MoveShapes(nvrhi::ICommandList* commands)
{
	using nvrhi::ResourceStates;
	using nvrhi::rt::AccelStructBuildFlags;
	std::vector<MovingShape*> moved;
	for (auto& [_, shape] : m_MovingShapes)
		if (shape.LastUse == m_Round && shape.HasToMove)
			moved.push_back(&shape);
	m_ShapesMoved = static_cast<uint32_t>(moved.size());
	if (moved.empty())
		return;
	// All at once, so that the card need not finish one before it begins the next. The structure with all things waits
	// with them, although it is not built yet: rays of the last picture may still be on their way through it, and from
	// there through these.
	for (const MovingShape* shape : moved)
		commands->setAccelStructState(shape->Structure, ResourceStates::AccelStructWrite);
	if (m_Structure)
		commands->setAccelStructState(m_Structure, ResourceStates::AccelStructWrite);
	commands->commitBarriers();
	bool hasBuiltOneAnew = false; // More than one for a picture would be noticed.
	for (MovingShape* shape : moved)
	{
		std::vector<nvrhi::rt::GeometryDesc> parts;
		for (const MeshPart& part : shape->Parts)
			parts.push_back(Describe(shape->Source, part));
		const bool isFirst = !shape->IsBuilt;
		const bool isBuiltAnew = isFirst || (shape->TimesMoved >= s_MostMoves && !hasBuiltOneAnew);
		hasBuiltOneAnew |= isBuiltAnew && !isFirst;
		commands->buildBottomLevelAccelStruct(shape->Structure, parts.data(), parts.size(),
			AccelStructBuildFlags::PreferFastTrace | AccelStructBuildFlags::AllowUpdate |
				(isBuiltAnew ? AccelStructBuildFlags::None : AccelStructBuildFlags::PerformUpdate));
		shape->TimesMoved = isBuiltAnew ? 0 : shape->TimesMoved + 1;
		shape->IsBuilt = true;
		shape->HasToMove = false;
	}
}

// The card writes where some of them are, so it has to be given all of them in a buffer.
bool RayScene::BuildWithMany(
	nvrhi::ICommandList* commands, const ManyPlaces& many, nvrhi::rt::AccelStructBuildFlags flags)
{
	using nvrhi::ResourceStates;
	size_t count = m_Instances.size();
	for (const Many& one : m_Many)
		count += one.Count;
	if (!m_Records || count > m_MostRecords)
	{
		m_Kept->KeepForAWhile(m_Records);
		m_MostRecords = std::max(count, m_MostRecords * 2);
		m_Records = m_Device->createBuffer(nvrhi::BufferDesc()
				.setDebugName("RayInstances")
				.setByteSize(m_MostRecords * sizeof(nvrhi::rt::InstanceDesc))
				.setStructStride(sizeof(nvrhi::rt::InstanceDesc))
				.setCanHaveUAVs(true)
				.setIsAccelStructBuildInput(true)
				.enableAutomaticStateTracking(ResourceStates::AccelStructBuildInput));
		if (!m_Records)
		{
			m_MostRecords = 0;
			return false;
		}
	}
	const auto use = [&](const nvrhi::rt::InstanceDesc& instance) // As the card wants it: by its address.
	{
		nvrhi::rt::IAccelStruct* structure = instance.bottomLevelAS;
		commands->setAccelStructState(structure, ResourceStates::AccelStructBuildBlas);
		return structure->getDeviceAddress();
	};
	for (nvrhi::rt::InstanceDesc& instance : m_Instances)
		instance.blasDeviceAddress = use(instance);
	if (!m_Instances.empty())
		commands->writeBuffer(m_Records, m_Instances.data(), m_Instances.size() * sizeof(m_Instances[0]));
	nvrhi::IBindingSet* set = m_PlacingSet.Get(
		*many.Placing, nvrhi::BindingSetDesc()
						   .addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(Shaders::RayBodyPush)))
						   .addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, many.Instances))
						   .addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_Records)));
	commands->setEnableUavBarriersForBuffer(m_Records, false); // None writes where another does.
	auto next = static_cast<uint32_t>(m_Instances.size());
	for (const Many& one : m_Many)
	{
		Shaders::RayBodyPush push{};
		push.First = many.First + one.First;
		push.Count = one.Count;
		push.FirstOut = next;
		push.Surface = one.What.instanceID;
		push.Shape = Halves(use(one.What));
		push.MaskAndFlags = one.What.instanceMask | static_cast<uint32_t>(one.What.flags) << 8;
		many.Placing->Run(commands, set, push, (one.Count + 63) / 64);
		next += one.Count;
	}
	commands->setEnableUavBarriersForBuffer(m_Records, true);
	commands->buildTopLevelAccelStructFromBuffer(m_Structure, m_Records, 0, count, flags);
	return true;
}

void RayScene::End(nvrhi::ICommandList* commands, const ManyPlaces& many)
{
	if (!many.Instances)
		m_Many.clear();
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
	for (RayShapes::Kept* shape : m_NewShapes)
		m_Kept->Build(commands, *shape);
	MoveShapes(commands);
	if (haveSurfacesChanged || !m_Changes.empty() || !m_Structure)
		m_Version++;
	const bool hadMany = std::exchange(m_HadMany, !m_Many.empty());
	if (m_Changes.empty() && m_NewShapes.empty() && !haveSurfacesChanged && m_Structure && m_Many.empty() && !hadMany)
		return;
	size_t things = std::max<size_t>(m_Instances.size(), 1);
	for (const Many& one : m_Many)
		things += one.Count;
	const auto flags =
		nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowEmptyInstances;
	if (!m_Structure || things > m_MostThings)
	{
		m_MostThings = std::max(things, m_MostThings * 2);
		m_Structure = m_Device->createAccelStruct(nvrhi::rt::AccelStructDesc()
				.setDebugName("RayScene")
				.setBuildFlags(flags)
				.setTopLevelMaxInstances(m_MostThings));
	}
	if (!m_Many.empty() && BuildWithMany(commands, many, flags))
		return;
	if (m_Instances.empty())
		m_Instances.emplace_back(); // Of nothing: a structure must not be empty.
	commands->buildTopLevelAccelStruct(m_Structure, m_Instances.data(), m_Instances.size(), flags);
}

} // namespace Engine
