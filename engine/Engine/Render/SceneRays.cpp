#include "Engine/Render/SceneRays.h"

#include "Engine/Modelling/ModellingComponents.h"

#include <cmath>

namespace Engine
{

static Shaders::RaySurface SurfaceOf(AssetId id, RenderAssets& assets, MaterialPictures& pictures)
{
	const MaterialOnCard material = assets.GetMaterial(id);
	Shaders::RaySurface surface{};
	surface.Material = pictures.Get(id, material, assets);
	surface.Flags = (surface.Material != material.Index ? Shaders::RaySurfaceIsUnpainted : 0u) |
					(material.IsTwoSided ? Shaders::RaySurfaceIsTwoSided : 0u) |
					(material.Mode == MaterialMode::Cutout ? Shaders::RaySurfaceIsCutout : 0u) |
					(material.Mode == MaterialMode::Transparent ? Shaders::RaySurfaceIsTransparent : 0u);
	return surface;
}

void AddThings(const RenderScene& scene, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays)
{
	std::vector<Shaders::RaySurface> surfaces;
	for (const RenderThing& thing : scene.Things)
	{
		const MeshOnCard& mesh =
			thing.Edited ? assets.GetMesh(thing.Edited->Content) : assets.GetMesh(thing.Renderer->Mesh);
		if (mesh.Weights && thing.Character >= 0)
			continue;
		// The card wants places that can be turned around. What has no thickness at all has none that can.
		if (const float size = glm::determinant(thing.WorldFromLocal);
			!mesh.Indices || !std::isfinite(size) || size == 0 ||
			!std::isfinite(glm::dot(thing.WorldFromLocal[3], vec4(1))))
			continue;
		surfaces.clear();
		for (size_t part = 0; part < mesh.Parts.size(); part++)
		{
			AssetId id = mesh.Parts[part].Material;
			if (part < thing.Renderer->Materials.size() && thing.Renderer->Materials[part])
				id = thing.Renderer->Materials[part];
			surfaces.push_back(SurfaceOf(id, assets, pictures));
		}
		const RayShape shape{.Positions = mesh.Positions,
			.Attributes = mesh.Attributes,
			.Indices = mesh.Indices,
			.VertexCount = mesh.VertexCount,
			.Parts = mesh.Parts};
		rays.Add(shape, thing.WorldFromLocal, surfaces, thing.Renderer->CastsShadows,
			Transformed(mesh.Box, thing.WorldFromLocal));
	}
}

} // namespace Engine
