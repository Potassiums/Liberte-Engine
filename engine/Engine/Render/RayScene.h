#pragma once
// A scene as rays meet it: the shapes in it and where they stand, in the form in which the graphics card finds quickly
// what a ray hits. It knows neither what the shapes belong to nor what the rays are for. Shaders/Rays.hlsli traces
// them.
#include "Engine/Assets/Mesh.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/RayTypes.hlsli"
#include "Engine/Render/Shaders/TerrainTypes.hlsli"

#include <deque>
#include <map>
#include <memory>
#include <tuple>
#include <utility>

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
	uint32_t FirstVertex = 0; // Where they begin in both buffers. Only what moves may begin elsewhere than at 0.
	uint32_t Version = 0;     // Another one when something else was written into the same buffers.
	std::span<const MeshPart> Parts;
};

// Shapes in the form in which rays find them. Each is made once, however many scenes have it, and is there as long as
// one of them has it.
class RayShapes
{
public:
	explicit RayShapes(nvrhi::IDevice* device)
		: m_Device(device)
	{
	}
	struct Kept
	{
		// Rays read from the buffers by their addresses, so nothing else holds on to them.
		nvrhi::BufferHandle Positions, Indices;
		nvrhi::rt::AccelStructHandle Structure; // Null: the card has no room for it, or there is nothing in it.
		std::vector<MeshPart> Parts;            // Without the empty ones.
		uint32_t VertexCount = 0;
		uint64_t Number = 0; // No other shape ever has the same.
		bool IsBuilt = false;
	};
	std::shared_ptr<Kept> Get(const RayShape& shape);
	void Build(nvrhi::ICommandList* commands, Kept& shape); // Once.
	size_t Count() const;                                   // Those that some scene has.

	// The card may still be tracing rays through what somebody lets go of, and nothing else holds on to that.
	void KeepForAWhile(nvrhi::IResource* resource);
	void BeginRound(); // With every picture, whoever looks at it.

private:
	using Key = std::tuple<nvrhi::IBuffer*, nvrhi::IBuffer*, uint32_t>;

	nvrhi::IDevice* m_Device;
	uint64_t m_LastNumber = 0;
	std::map<Key, std::weak_ptr<Kept>> m_Shapes;
	size_t m_LookAgainAt = 64; // With so many of them: those that nobody has any more are forgotten.
	uint64_t m_Round = 0;
	std::deque<std::pair<uint64_t, nvrhi::ResourceHandle>> m_LetGo; // With the rounds in which that was.
};

class RayScene
{
public:
	RayScene(nvrhi::IDevice* device, std::shared_ptr<RayShapes> shapes);
	~RayScene();
	RayScene(const RayScene&) = delete;
	RayScene& operator=(const RayScene&) = delete;
	// Whether the card can trace rays. If not, there is nothing to do here.
	bool IsPossible() const { return m_IsPossible; }

	// Between these two everything is added that is there now, in an order that stays the same as far as possible.
	void Begin();
	// `surfaces`: one for each of the shape's parts, without the addresses. `box`: where it is in the world.
	void Add(const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces,
		bool castsShadows, const Bounds& box);
	// The same for one whose vertices move, as a character's do. `who` stays the same as long as it is the same mesh of
	// the same thing, and `form` as long as no vertex moves. No other scene shares it.
	void AddMoving(uint64_t who, uint64_t form, const RayShape& shape, const mat4& worldFromLocal,
		std::span<const Shaders::RaySurface> surfaces, bool castsShadows, const Bounds& box);
	// The same shape in many places that only the card knows: Shaders::Instance number `first` of those that End() is
	// given, and `count` of them. `box`: around all.
	void AddMany(const RayShape& shape, uint32_t first, uint32_t count, std::span<const Shaders::RaySurface> surfaces,
		bool castsShadows, const Bounds& box);
	// What ground consists of: `Material` of a surface that is ground is what this returns.
	uint32_t AddLayers(std::span<const Shaders::TerrainLayerData, Shaders::TerrainLayers> layers);
	struct ManyPlaces // For AddMany().
	{
		ComputePass* Placing = nullptr;      // PlaceMain of Shaders/RayBodies.hlsl.
		nvrhi::IBuffer* Instances = nullptr; // Null: nobody knows where they are, and they are left out.
		uint32_t First = 0;                  // The one that is number 0.
	};
	void End(nvrhi::ICommandList* commands, const ManyPlaces& many);
	void End(nvrhi::ICommandList* commands) { End(commands, {}); }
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
	uint32_t ShapesMoved() const { return m_ShapesMoved; } // With the last End.

private:
	struct UsedShape
	{
		std::shared_ptr<RayShapes::Kept> Shape;
		uint64_t LastUse = 0;
	};
	struct MovingShape
	{
		nvrhi::rt::AccelStructHandle Structure;
		std::vector<MeshPart> Parts;
		RayShape Source; // For this round. Without its parts.
		uint64_t Form = 0;
		uint32_t TimesMoved = 0; // Since it was built.
		bool IsBuilt = false;
		bool HasToMove = false;
		uint64_t LastUse = 0;
	};
	struct KeptBuffer // By themselves, because other colours do not make another shape.
	{
		nvrhi::BufferHandle Buffer;
		uint64_t LastUse = 0;
	};
	using ShapeKey = std::tuple<nvrhi::IBuffer*, nvrhi::IBuffer*, uint32_t>;
	struct Many
	{
		nvrhi::rt::InstanceDesc What; // Without its place.
		uint32_t First = 0;
		uint32_t Count = 0;
	};
	struct Thing
	{
		uint64_t Hash = 0; // Of its shape and its place.
		Bounds Box;
	};

	const RayShapes::Kept* Use(const RayShape& shape);
	// `parts`: those of the shape that are not empty. `what`: a number for its triangles as they are now.
	void Place(nvrhi::rt::IAccelStruct* structure, uint64_t what, std::span<const MeshPart> parts,
		const RayShape& shape, const mat4& worldFromLocal, std::span<const Shaders::RaySurface> surfaces,
		bool castsShadows, const Bounds& box);
	void MoveShapes(nvrhi::ICommandList* commands);
	void FindChanges();
	// False: the card has no room for so many.
	bool BuildWithMany(nvrhi::ICommandList* commands, const ManyPlaces& many, nvrhi::rt::AccelStructBuildFlags flags);

	nvrhi::IDevice* m_Device;
	std::shared_ptr<RayShapes> m_Kept;
	bool m_IsPossible = false;
	uint64_t m_Round = 0;
	uint64_t m_Version = 0;
	std::map<ShapeKey, UsedShape> m_Shapes;
	std::map<uint64_t, MovingShape> m_MovingShapes;
	std::map<nvrhi::IBuffer*, KeptBuffer> m_Buffers;
	std::vector<RayShapes::Kept*> m_NewShapes;
	uint32_t m_ShapesMoved = 0;
	std::vector<Thing> m_Things, m_LastThings;
	std::vector<nvrhi::rt::InstanceDesc> m_Instances;
	std::vector<Many> m_Many;
	bool m_HadMany = false;        // In the last round.
	nvrhi::BufferHandle m_Records; // Of all instances, if the card writes some of them itself.
	size_t m_MostRecords = 0;
	CachedBindings m_PlacingSet;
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
