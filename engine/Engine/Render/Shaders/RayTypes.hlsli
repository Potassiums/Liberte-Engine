#pragma once
// What the program hands to shaders that trace rays. Included by both sides, as SharedTypes.
#include "SharedTypes.hlsli"

#ifdef __cplusplus
namespace Engine::Shaders
{
#endif

static const uint RaysSeeIt = 1; // Which rays hit a thing: all that look for what is there,
static const uint RaysOfLightHitIt = 2; // those on their way to a lamp,
static const uint RaysForGroundHitIt = 4; // and those that look for the ground of a terrain and nothing else.

static const uint RaySurfaceIsTwoSided = 1;
static const uint RaySurfaceIsCutout = 2;
static const uint RaySurfaceIsTransparent = 4; // Rays go through.
static const uint RaySurfaceIsUnpainted = 8;   // What is painted on the mesh does not count.
static const uint RaySurfaceIsGround = 16;     // Of terrain: it has four layers in place of a material.

struct RaySurface // One part of a thing.
{
	uint2 Indices; // Where they are in the card's memory: the lower half of the address, then the upper one.
	uint2 Positions;
	uint2 Attributes;
	uint Material; // In the buffer of materials, or the first layer in that of layers.
	uint Flags;
};

static const uint RayShadowsAtOnce = 8; // How many lights that shine on one place can have their shadows traced.

struct RayShadowPush
{
	uint HasGround; // There is terrain.
	uint HasMore;	// There are lights beyond the fourth.
	uint Round;		// Of cleaning: 0, then 1.
	uint Unused0;
};

struct RayMirrorPush
{
	uint HasGround;
	uint SunCount;
	uint LightCount; // With the suns.
	uint HasAtmosphere;
	uint Round; // As above.
	uint PlacedCount; // How many clouds somebody has put somewhere.
	uint Unused0;
	uint Unused1;
};

struct RayBodyPush // Of particles that are bodies: instances for the card out of those that are drawn.
{
	uint First; // In the buffer of instances.
	uint Count;
	uint FirstOut; // Among what stands in the scene.
	uint Surface;
	uint2 Shape;	// The address of its structure.
	uint MaskAndFlags; // The one in the lower eight bits, and the other above.
	uint Unused0;
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
