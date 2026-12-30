#pragma once
// Clouds that somebody puts somewhere, and how much of what is behind them is seen.
#include "Engine/Render/Cloud.h"
#include "Render/Stage.h"

#include <vector>

namespace Tests
{

Entity PutCloud(
	Stage& stage, const char* name, const Cloud& cloud, vec3 at, vec3 degrees = vec3(0), vec3 scale = vec3(1));
// Asked for anew each time: they move when others are added.
Cloud& CloudOf(Stage& stage, const char* name);
Transform& PlaceOf(Stage& stage, const char* name);

// Clouds in the light of a sun, and nothing else. They can stand before a wall all around, which shows how much of it
// comes through them.
struct CloudStage : Stage
{
	CloudStage();
	// For each pixel. 0: a cloud hides the wall completely.
	std::vector<float> Through(uvec2 size);

	Entity Sun;

private:
	AssetId m_Gray, m_Black;
};

} // namespace Tests
