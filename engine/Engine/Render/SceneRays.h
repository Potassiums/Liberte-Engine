#pragma once
// Which things of a scene rays meet: all meshes that stand firmly. Characters, sprites and particles are left out, and
// so is what one looks through. Terrain is added by TerrainRays.
#include "Engine/Render/MaterialPictures.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"

namespace Engine
{

// Between the two of RenderAssets, because it asks for meshes and materials. End() of the rays is left to the caller.
// `pictures` shows what materials made of nodes look like. The caller has them drawn.
void AddThings(const RenderScene& scene, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays);

} // namespace Engine
