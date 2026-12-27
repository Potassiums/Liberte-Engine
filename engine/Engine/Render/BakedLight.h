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

} // namespace Engine
