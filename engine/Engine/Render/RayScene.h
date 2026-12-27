#pragma once
// A scene as rays meet it: the shapes in it and where they stand, in the form in which the graphics card finds quickly
// what a ray hits. It knows neither what the shapes belong to nor what the rays are for. Shaders/Rays.hlsli traces
// them.
#include "Engine/Assets/Mesh.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/RayTypes.hlsli"
#include "Engine/Render/Shaders/TerrainTypes.hlsli"

#include <map>
#include <tuple>

namespace Engine
{

// Triangles that are on the card already. The buffers of positions and indices were made with isAccelStructBuildInput.
struct RayShape
{
	nvrhi::IBuffer* Positions = nullptr; // Three floats for each vertex.
	// As those of MeshOnCard. Of ground (RaySurfaceIsGround) four bytes for each vertex: how much there is of each
	// layer.
	nvrhi::IBuffer* Attributes = nullptr;
	nvrhi::IBuffer* Indices = nullptr; // 32 bits each.
	uint32_t VertexCount = 0;
	uint32_t Version = 0; // Another one when something else was written into the same buffers.
	std::span<const MeshPart> Parts;
};

class RayScene
{
public:
	explicit RayScene(nvrhi::IDevice* device);
	// Whether the card can trace rays. If not, there is nothing to do here.
	bool IsPossible() const { return m_IsPossible; }

	// Between these two everything is added that is there now, in an order that stays the same as far as possible.
	void Begin();
	// `surfaces`: one for each of the shape's parts, without the addresses. `box`: where it is in the world.
	void Add(const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces,
		bool castsShadows, const Bounds& box);
	// What ground consists of: `Material` of a surface that is ground is what this returns.
	uint32_t AddLayers(std::span<const Shaders::TerrainLayerData, Shaders::TerrainLayers> layers);
	void End(nvrhi::ICommandList* commands);
	// In place of both when nothing asks for rays now: what is no longer needed can go.
	void Rest();

	// Another number whenever a ray may find something else than before, except for how materials look:
	// RenderAssets::LookVersion tells of that.
	uint64_t Version() const { return m_Version; }
	// Where shapes have come, gone or moved with the last End. Boxes in the world.
	std::span<const Bounds> Changes() const { return m_Changes; }

	nvrhi::rt::IAccelStruct* Structure() const { return m_Structure; }
	nvrhi::IBuffer* Surfaces() const { return m_Surfaces.Get(); }
	nvrhi::IBuffer* Layers() const { return m_Layers.Get(); }
	uint32_t Shapes() const { return static_cast<uint32_t>(m_Shapes.size()); }
	uint32_t Things() const { return static_cast<uint32_t>(m_Things.size()); }

private:
	struct KeptShape
	{
		// Rays read from the buffers by their addresses, so nothing else holds on to them.
		nvrhi::BufferHandle Positions, Indices;
		nvrhi::rt::AccelStructHandle Structure;
		std::vector<MeshPart> Parts; // Without the empty ones.
		uint64_t LastUse = 0;
	};
	struct KeptAttributes // By themselves, because other colours do not make another shape.
	{
		nvrhi::BufferHandle Buffer;
		uint64_t LastUse = 0;
	};
	using ShapeKey = std::tuple<nvrhi::IBuffer*, nvrhi::IBuffer*, uint32_t>;
	struct Thing
	{
		uint64_t Hash = 0; // Of its shape and its place.
		Bounds Box;
	};

	KeptShape& Keep(const RayShape& shape);
	void FindChanges();

	nvrhi::IDevice* m_Device;
	bool m_IsPossible = false;
	uint64_t m_Round = 0;
	uint64_t m_Version = 0;
	std::map<ShapeKey, KeptShape> m_Shapes;
	std::map<nvrhi::IBuffer*, KeptAttributes> m_Attributes;
	std::vector<KeptShape*> m_NewShapes;
	std::vector<Thing> m_Things, m_LastThings;
	std::vector<nvrhi::rt::InstanceDesc> m_Instances;
	std::vector<Shaders::RaySurface> m_SurfaceData;
	std::vector<Shaders::TerrainLayerData> m_LayerData;
	uint64_t m_SurfaceHash = 0; // With that of the layers.
	std::vector<Bounds> m_Changes;
	GrowingBuffer m_Surfaces{"RaySurfaces", sizeof(Shaders::RaySurface)};
	GrowingBuffer m_Layers{"RayLayers", sizeof(Shaders::TerrainLayerData)};
	nvrhi::rt::AccelStructHandle m_Structure;
	size_t m_MostThings = 0;
};

} // namespace Engine
