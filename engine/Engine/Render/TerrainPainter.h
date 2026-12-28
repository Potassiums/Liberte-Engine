#pragma once
// Terrain for the renderer: chooses the squares that each view and each shadow sees (TerrainLevels.h), and keeps the
// grounds on the card. Of one that changes only the blocks that are new go there, so sculpting costs no more on a large
// terrain than on a small one.
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/TerrainLevels.h"

#include <memory>
#include <span>
#include <unordered_map>

namespace Engine
{

// How one of its layers looks, from 0. Between the two of RenderAssets.
Shaders::TerrainLayerData LayerOnCard(const Terrain& terrain, int layer, RenderAssets& assets);

class TerrainPainter
{
public:
	struct Run // Squares of one terrain that are drawn at once.
	{
		uint32_t Terrain = 0;
		uint32_t First = 0, Count = 0;
	};

	Result<void> Create(nvrhi::IDevice* device);

	// `outlined` has what Shaders::InstanceOutline should be for some entities. `height`: of the picture, in pixels.
	void Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined, RenderAssets& assets,
		const RenderCamera& eye, float height);
	float Farthest() const { return m_Farthest; } // How far away the farthest corner is, also of what is not seen.
	std::vector<Run> Choose(const Frustum& frustum, bool isOutlined = false);
	// After all have been chosen: takes to the card what those need.
	void Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands, bool isQuiet);
	uint32_t BlocksWritten() const { return m_BlocksWritten; } // With that, of 128 x 128 cells.
	uint32_t LeftOut() const { return m_LeftOut; }             // Terrains for which the card had no room.
	// Lets go of all grounds. What the card still draws with stays until it is done.
	void Forget();

	bool IsMoving(const Run& run) const { return m_Shown[run.Terrain].IsMoving; } // By itself: see RenderMotion.
	bool IsMirrored(const Run& run) const { return m_Shown[run.Terrain].IsMirrored; }
	// What its shaders need. Null: the card has no room for this terrain.
	nvrhi::IBindingSet* Resources(nvrhi::IDevice* device, const Run& run);
	nvrhi::IBuffer* Corners() const { return m_Corners; } // The indices of one square's triangles, 16 bits each.
	static constexpr uint32_t CornerCount = Shaders::TerrainPatchCells * Shaders::TerrainPatchCells * 6;
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }

	nvrhi::ShaderHandle ShadowVertex, PrepassVertex, PrepassPixel, WireVertex, SurfaceVertex, SurfacePixel, MaskPixel,
		MotionVertex, MotionPixel;

private:
	struct OnCard // A ground.
	{
		std::shared_ptr<const Ground> Lies; // What is on the card. Held, so that no other can come to lie where it was.
		std::pair<uint64_t, Entity> User;   // The last terrain that had it, by its world.
		nvrhi::TextureHandle Heights, Slopes, Shares;
		CachedBindings Set;
		uint64_t LastUse = 0; // In which picture.
	};
	struct Shown // A terrain of the scene.
	{
		TerrainLevels Levels;
		std::pair<uint64_t, Entity> User;
		bool IsMirrored = false;
		bool IsOutlined = false;
		bool IsMoving = false;
		bool IsChosen = false;
		OnCard* Card = nullptr;
	};

	bool UseSame(Shown& shown);       // If the ground that it has now lies on the card, it gets that.
	OnCard* Find(const Shown& shown); // One that can be made to have the ground. Null: there is none.
	OnCard* Take(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const Shown& shown);
	bool Upload(nvrhi::IDevice* device, nvrhi::ICommandList* commands, OnCard& card,
		const std::shared_ptr<const Ground>& ground);

	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::BufferHandle m_Corners;
	bool m_HasCorners = false;
	GrowingBuffer m_Terrains{"Terrains", sizeof(Shaders::TerrainData)};
	GrowingBuffer m_Patches{"TerrainPatches", sizeof(Shaders::TerrainPatch)};
	std::vector<std::unique_ptr<OnCard>> m_Cards;
	uint64_t m_Picture = 0;
	bool m_HasComplained = false;
	uint64_t m_TryAgainAt = 0; // The card had no room for another ground: not before this picture,
	size_t m_NoRoomFor = 0;    // for one of so many blocks or more.
	uint32_t m_BlocksWritten = 0, m_LeftOut = 0;

	std::vector<Shown> m_Shown;
	std::vector<Shaders::TerrainData> m_Data;
	std::vector<Shaders::TerrainPatch> m_Squares;
	float m_Farthest = 0;
};

} // namespace Engine
