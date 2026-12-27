#pragma once
// Which squares of a terrain are drawn, and how finely: near the eye every cell, and twice as wide ones each time the
// distance doubles (Strugar 2009, "Continuous Distance-Dependent Level of Detail"). All squares have the same number of
// cells. Their corners move onto those of the next level before that begins, so there is neither a hole between two
// levels nor a jump from one to the other. Needs no graphics card.
#include "Engine/Math/Bounds.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/Shaders/TerrainTypes.hlsli"
#include "Engine/Terrain/Terrain.h"

#include <vector>

namespace Engine
{

class TerrainLevels
{
public:
	// `detail` as Terrain::Detail. `pixel`: how wide one is in the world, for an eye that has no perspective.
	TerrainLevels(PlacedGround placed, float detail, const RenderCamera& eye, float pixel);

	// Adds those that the frustum touches. `number`: that of the terrain, for TerrainPatch.
	void Choose(const Frustum& frustum, uint32_t number, std::vector<Shaders::TerrainPatch>& squares) const;

	const PlacedGround& Placed() const { return m_Placed; }
	// As in Shaders::TerrainData.
	vec3 Eye() const { return m_Eye; }
	vec2 Stretch() const { return m_Stretch; }
	float Reach() const { return m_Reach; }
	int Last() const { return m_Last; }
	float CellSize() const { return m_CellSize; }

private:
	void Visit(int level, ivec2 square, const Frustum& frustum, uint32_t number,
		std::vector<Shaders::TerrainPatch>& squares) const;

	PlacedGround m_Placed;
	vec3 m_Eye{0.0f};
	vec2 m_Stretch{1.0f};
	float m_Reach = 0;
	float m_CellSize = 1;
	int m_Last = 0;   // Of its squares one has the whole terrain in it.
	int m_Finest = 0; // Without a perspective: the only one.
};

} // namespace Engine
