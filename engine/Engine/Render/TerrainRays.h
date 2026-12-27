#pragma once
// The terrains of a scene for rays. What is drawn of them follows the eye; for rays that would change the light
// whenever somebody looks around, so here it follows the boxes in which light bounces (Terrain/GroundMesh.h).
#include "Engine/Render/ProbeGrid.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Terrain/GroundMesh.h"

#include <map>
#include <span>
#include <vector>

namespace Engine
{

// Where a ground has to be exact for this box, and how exact, however either is turned.
std::vector<GroundPlace> PlacesOf(const ProbeGrid& box, const mat4& cellsFromWorld);

class TerrainRays
{
public:
	explicit TerrainRays(nvrhi::IDevice* device)
		: m_Device(device)
	{
	}

	// Between the two of RenderAssets and those of the scene for rays. `boxes`: where probes send rays from.
	void Add(const RenderScene& scene, std::span<const ProbeGrid> boxes, RenderAssets& assets, RayScene& rays);
	// Before the end of the scene for rays: takes to the card what is new.
	void Write(nvrhi::ICommandList* commands);
	void Forget(); // Nobody asks for rays any more.

	uint32_t PiecesMade() const { return m_PiecesMade; } // With the last Add, because the ground there was another one.
	// There was so much ground to be exact about that no triangle is less wide than this, in metres. 0: there was not.
	float LeastWidth() const;

private:
	struct Piece
	{
		GroundPiece Where;
		// What the triangles and the colours were made of. Held, so that no other blocks can come to lie there.
		std::vector<Ground::HeightsPointer> Heights;
		std::vector<Ground::LayersPointer> Layers;
		std::vector<int> StepsAround;
		nvrhi::BufferHandle Corners, Shares;
		HeightSpan Span;
	};
	struct Land
	{
		Entity Source = Entity::None;
		std::shared_ptr<const Ground> Lies;
		vec2 CellSize{0.0f};
		std::vector<GroundPlace> Places;
		std::vector<Piece> Pieces;
		int LeastStep = 1;       // As the GroundCut says that they were made of.
		bool IsThere = false;    // In this picture.
		uint64_t TryAgainAt = 0; // The round, if the card had no room for some of them. 0: it had.
	};
	struct NewBuffer
	{
		nvrhi::BufferHandle Buffer;
		std::vector<std::byte> Content;
	};

	void Update(
		Land& land, const std::shared_ptr<const Ground>& ground, vec2 cellSize, std::vector<GroundPlace> places);
	nvrhi::BufferHandle Make(const char* name, std::vector<std::byte> content);
	nvrhi::IBuffer* TrianglesFor(ivec2 across);

	nvrhi::IDevice* m_Device;
	std::vector<Land> m_Lands;
	std::map<std::pair<int, int>, nvrhi::BufferHandle> m_Triangles; // By how many squares there are to each side.
	std::vector<NewBuffer> m_New;
	uint32_t m_PiecesMade = 0;
	uint64_t m_Round = 0;
};

} // namespace Engine
