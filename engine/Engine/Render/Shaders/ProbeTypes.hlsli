#pragma once
// What the program hands to the shaders of light that bounces. Included by both sides, as SharedTypes.
#include "SharedTypes.hlsli"

#ifdef __cplusplus
namespace Engine::Shaders
{
#endif

static const uint MostProbeVolumes = 8;
// What a probe sees around it is a square of so many pixels. An odd number, and the outer ones lie on the edge: so the six
// directions along the box, in which most walls face, have a pixel each, and nothing is mixed into them from beside.
static const uint ProbeTexels = 7;
static const uint ProbeTilesAcross = 256;
static const uint SightSize = 12; // Places along each side of a cube around a probe, which reaches to the next probes.
static const uint SightsAcross = 128;
static const uint SightsDown = 32;
static const uint ProbeSlots = 8; // As many of its last rounds of rays count.
static const uint ProbeRays = 64; // In a round.
// In a file, for each probe: where it stands, its light, and what it sees.
static const uint ProbeWords = 4 + ProbeTexels * ProbeTexels * 2 + SightSize * SightSize * SightSize / 4;

struct ProbeVolume
{
	float4 GridRow0; // From the world to numbers of probes along each side of the box.
	float4 GridRow1;
	float4 GridRow2;
	float3 AxisX; // Of the box, in the world.
	float Intensity;
	float3 AxisY;
	uint First; // Its first probe.
	float3 AxisZ;
	float FadeX;	// So many cells inside of these two sides it begins to pass into what is outside.
	float3 Spacing; // Metres between two probes along each side.
	float FadeZ;
	uint3 Count;
	float GroundWidth; // So wide the triangles are that rays know of a ground in it, in metres.
};

struct ProbePush
{
	uint FirstListed; // In the list of probes: which ones this is about.
	uint Slot;		  // Which round of rays,
	uint Slots;		  // and how many of them count already.
	uint RayOffset;	  // Others than usual, for a light that is computed only once.
	uint SunCount;
	uint LightCount; // With the suns.
	uint VolumeCount;
	float SkyLight;
	float3 SkyTurnX;
	float SkyMip; // Of the picture of the sky, for a ray that hits nothing.
	float3 SkyTurnZ;
	uint Unused0;
};

struct ProbeFilePush
{
	uint First; // Of the probes of one box, among all.
	uint Sums;	// How often light was added.
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#else

// Light, and a share from 0 to 1, in 64 bits: 14 for each number and 8 for how large the largest colour is. Numbers of 16
// bits have no room for a night and for a sun of 100,000 lux.
uint2 PackLight(float4 light)
{
	const uint size = (asuint(max(light.r, max(light.g, light.b))) >> 23) + 1;
	const uint3 color = uint3(round(light.rgb / asfloat(size << 23) * 16383));
	const uint share = uint(round(saturate(light.a) * 16383));
	return uint2(color.r | color.g << 14 | color.b << 28, color.b >> 4 | share << 10 | size << 24);
}

float4 UnpackLight(uint2 packed)
{
	const uint3 color = uint3(packed.x, packed.x >> 14, packed.x >> 28 | packed.y << 4) & 16383;
	return float4(color * (asfloat(packed.y >> 24 << 23) / 16383), (packed.y >> 10 & 16383) / 16383.0);
}
#endif
