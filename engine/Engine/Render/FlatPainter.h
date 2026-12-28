#pragma once
// Sprites and tiles for the renderer: finds those that are seen, brings them into the order in which they cover each
// other and everything else that can be seen through, and takes them to the card. All that lie next to each other in
// that order are one draw call, whatever textures they have. Many are shared among threads, and the picture is the same
// however they share them.
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"

#include <span>
#include <unordered_map>

namespace Engine
{

class FlatPainter
{
public:
	// Something else that can be seen through and has to be drawn in between.
	struct Other
	{
		vec3 Center{0.0f};
		uint32_t Order = 0; // As in RenderScene. They come sorted by it.
		int Layer = 0;
	};
	struct Run
	{
		int Other = -1;                // This one of the others, or if it is -1:
		uint32_t First = 0, Count = 0; // of what is flat.
	};

	Result<void> Create(nvrhi::IDevice* device);

	// Finds what is seen of it. `outlined` has what Shaders::Instance.Outline should be for some entities.
	void Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined, RenderAssets& assets,
		const RenderCamera& eye, float aspect);
	float Farthest() const { return m_Farthest; } // How far away the farthest corner is, also of what is not seen.
	void Arrange(const RenderCamera& eye, std::span<const Other> others);
	void Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands);

	// Of the last arrangement, from the back to the front.
	const std::vector<Run>& Runs() const { return m_Runs; }
	const std::vector<Run>& Outlined() const { return m_Outlined; }
	// For a view of lines, of which none covers another: as many corners for each as SquareVertex makes of it.
	std::vector<nvrhi::DrawArguments> Edges() const;
	uint32_t Sprites() const { return m_SpriteCount; }
	uint32_t TileSquares() const { return static_cast<uint32_t>(m_Records.size()) - m_SpriteCount; }

	nvrhi::IShader* VertexShader() const { return m_Vertex; }
	nvrhi::IShader* PixelShader() const { return m_Pixel; }
	nvrhi::IShader* MaskShader() const { return m_Mask; }
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }
	nvrhi::IBindingSet* Resources(nvrhi::IDevice* device, const RenderAssets& assets);

private:
	struct Place // By which things are sorted.
	{
		vec3 At{0.0f};
		int Layer = 0;
		bool SortsByHeight = false;
		uint32_t Flat = 0; // Its number in the scene.
	};
	struct Eye
	{
		vec3 Position{0.0f};
		vec3 Forward{0.0f};
		Frustum Sees; // To the sides and ahead: how far it has to see follows from what there is.
	};
	// What one thread finds out about some that lie next to each other in the scene.
	struct Batch
	{
		std::vector<Place> Seen;    // In the order of the scene. All squares of a map are one.
		std::vector<uint32_t> Left; // What has to be asked for first, which only one thread may do, and maps.
		uint32_t Sprites = 0;
		float Farthest = 0;
		bool IsFlat = true;
		size_t FirstKey = 0;
		size_t FirstOther = 0; // Of the others that come before the first of these in the outliner.
	};
	struct Map
	{
		uint32_t First = 0, Count = 0; // In m_Squares.
	};
	// What one thread finds in a part of the sorted keys.
	struct Part
	{
		struct Break // Here one of the others comes, before that record.
		{
			int Other = 0;
			uint32_t At = 0;
		};
		std::vector<Break> Breaks;
		uint32_t First = 0, Count = 0; // Records.
		std::vector<Run> Outlined;
	};

	// False also for one that cannot be anywhere: a number that is none, or endless, would reach every pixel. Keeps
	// track of the farthest one.
	static bool IsSeen(const FlatQuad& quad, const Eye& eye, Batch& batch);
	void AddSprite(const RenderFlat& flat, uint32_t number, uint32_t flags, const SheetOnCard& sheet,
		const RenderAssets::FrameOnCard& frame, const Eye& eye, Batch& batch);
	void AddMap(
		const RenderFlat& flat, uint32_t number, uint32_t flags, RenderAssets& assets, const Eye& eye, Batch& batch);
	void MakeKeys(const RenderCamera& eye, std::span<const Other> others);

	nvrhi::ShaderHandle m_Vertex, m_Pixel, m_Mask;
	nvrhi::BindingLayoutHandle m_Layout;
	GrowingBuffer m_Sprites{"Sprites", sizeof(Shaders::SpriteData)};
	GrowingBuffer m_Tiles{"Tiles", sizeof(uint32_t)};
	CachedBindings m_Set;

	// Kept from picture to picture for their memory.
	std::vector<Batch> m_Batches;
	std::vector<Shaders::SpriteData> m_Seen; // By the numbers in the scene, with holes. Of a map its number in m_Maps.
	std::vector<uint32_t> m_Orders;          // By the same.
	std::vector<Map> m_Maps;
	std::vector<Shaders::SpriteData> m_Squares; // Those of maps.
	std::vector<int> m_Ranked; // The number of a flat one, or -1 less the number of another one. Empty: only the first.
	std::vector<CoverKey> m_Keys, m_SpareKeys;
	std::vector<Part> m_Parts;
	std::vector<Shaders::SpriteData> m_Records; // From the back to the front.
	std::vector<uint32_t> m_TileNumbers;
	std::vector<Run> m_Runs, m_Outlined;
	uint32_t m_SpriteCount = 0;
	float m_Farthest = 0;
	bool m_IsFlatScene = true;
	bool m_HasOutlined = false;
};

} // namespace Engine
