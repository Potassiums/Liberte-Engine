#pragma once
// What the program hands to shaders that trace rays. Included by both sides, as SharedTypes.
#include "SharedTypes.hlsli"

#ifdef __cplusplus
namespace Engine::Shaders
{
#endif

static const uint RaysSeeIt = 1; // Which rays hit a thing: all that look for what is there,
static const uint RaysOfLightHitIt = 2; // and those on their way to a lamp.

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

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
