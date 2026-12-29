#pragma once
// Which things of a scene rays meet: all meshes that stand firmly. Sprites are left out, and so is what one looks
// through. Characters are only named, because somebody has to move them first. Terrain is added by TerrainRays.
// And which lights shine on what rays hit.
#include "Engine/Render/MaterialPictures.h"
#include "Engine/Render/ParticlePainter.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"

namespace Engine
{

bool HasPlaceForRays(const mat4& worldFromLocal); // Whether what is put there can be met at all.

struct RaySkin // A mesh that follows the joints of a character, or has a MeshShape.
{
	size_t Thing = 0; // In the scene.
	const MeshOnCard* Mesh = nullptr;
	std::vector<Shaders::RaySurface> Surfaces;
};

// Between the two of RenderAssets, because it asks for meshes and materials. End() of the rays is left to the caller.
// `pictures` shows what materials made of nodes look like. The caller has them drawn.
// `skins`: null if characters are to be left out.
void AddThings(const RenderScene& scene, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays,
	std::vector<RaySkin>* skins = nullptr);

// Particles that are bodies. Where they are is known to the card alone: RayScene::ManyPlaces.
void AddBodies(
	std::span<const ParticlePainter::Body> bodies, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays);

// What Shaders/LampsForRays.hlsli asks: first the suns, which are given with the strongest first, and then all lamps.
// Of too many those that reach nearest to one of these places.
void CollectLights(const RenderScene& scene, std::span<const RenderLight* const> suns, std::span<const Bounds> places,
	std::vector<Shaders::LightData>& lights);

} // namespace Engine
