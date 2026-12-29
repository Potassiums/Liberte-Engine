#pragma once
// Light that bounces, as a file keeps it: all that the probes of one box know. GlobalIllumination names it.
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Math.h"
#include "Engine/Render/Shaders/ProbeTypes.hlsli"

#include <cstddef>
#include <span>
#include <vector>

namespace Engine
{

struct BakedLight
{
	static constexpr const char* s_AssetKind = "BakedLight";

	uvec3 Count{0};
	vec3 Spacing{1.0f};
	std::vector<uint32_t> Words; // ProbeWords for each probe, laid out as in ProbeFile.hlsl.

	uint32_t Probes() const { return Count.x * Count.y * Count.z; }
	vec3 Size() const { return vec3(Count) * Spacing; }
	bool operator==(const BakedLight&) const = default;
};

inline constexpr const char* s_BakedLightExtension = ".bakedlight";
std::vector<std::byte> WriteBakedLight(const BakedLight& light);
Result<BakedLight> ReadBakedLight(std::span<const std::byte> bytes);
AssetImporter MakeBakedLightImporter();

// --- to make one of light that is known already, without baking ---

inline constexpr uint32_t s_ProbeDirections = Shaders::ProbeTexels * Shaders::ProbeTexels;
// A probe keeps the light for a surface that faces each of these ways: of the box, not of the world.
vec3 ProbeDirection(uint32_t number);
// With `Count` and `Spacing` set and nothing in it yet: makes room, for probes that know no light.
void MakeRoom(BakedLight& light);
// `around`: for each direction what a white surface that faces there sends back, and in w how much of that is the
// sky's, from 0 to 1. The probe stands in the middle of its cell, and no wall is known of between it and the next ones.
void SetProbe(BakedLight& light, uvec3 cell, std::span<const vec4> around);
vec4 LightOfProbe(const BakedLight& light, uvec3 cell, uint32_t direction);

} // namespace Engine
