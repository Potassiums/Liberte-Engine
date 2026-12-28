#include "Engine/Render/SceneRays.h"

#include "Engine/Modelling/ModellingComponents.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Engine
{

static constexpr size_t s_MostLamps = 256;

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

static std::vector<Shaders::RaySurface> SurfacesOf(
	const RenderThing& thing, const MeshOnCard& mesh, RenderAssets& assets, MaterialPictures& pictures)
{
	std::vector<Shaders::RaySurface> surfaces;
	for (size_t part = 0; part < mesh.Parts.size(); part++)
	{
		AssetId id = mesh.Parts[part].Material;
		if (part < thing.Renderer->Materials.size() && thing.Renderer->Materials[part])
			id = thing.Renderer->Materials[part];
		surfaces.push_back(SurfaceOf(id, assets, pictures));
	}
	return surfaces;
}

// The card wants places that can be turned around. What has no thickness at all has none that can.
bool HasPlaceForRays(const mat4& worldFromLocal)
{
	const float size = glm::determinant(worldFromLocal);
	return std::isfinite(size) && size != 0 && std::isfinite(glm::dot(worldFromLocal[3], vec4(1)));
}

void AddThings(const RenderScene& scene, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays,
	std::vector<RaySkin>* skins)
{
	for (size_t i = 0; i < scene.Things.size(); i++)
	{
		const RenderThing& thing = scene.Things[i];
		const MeshOnCard& mesh =
			thing.Edited ? assets.GetMesh(thing.Edited->Content) : assets.GetMesh(thing.Renderer->Mesh);
		if (!mesh.Indices)
			continue;
		if ((mesh.Weights && thing.Character >= 0) || HasShape(thing, mesh.VertexCount))
		{
			if (skins)
				skins->push_back({i, &mesh, SurfacesOf(thing, mesh, assets, pictures)});
			continue;
		}
		if (!HasPlaceForRays(thing.WorldFromLocal))
			continue;
		const RayShape shape{.Positions = mesh.Positions,
			.Attributes = mesh.Attributes,
			.Indices = mesh.Indices,
			.VertexCount = mesh.VertexCount,
			.Parts = mesh.Parts};
		rays.Add(shape, thing.WorldFromLocal, SurfacesOf(thing, mesh, assets, pictures), thing.Renderer->CastsShadows,
			Transformed(mesh.Box, thing.WorldFromLocal));
	}
}

void AddBodies(
	std::span<const ParticlePainter::Body> bodies, RenderAssets& assets, MaterialPictures& pictures, RayScene& rays)
{
	// Each stands for a part of a mesh. Rays meet all parts of one at once, and those of the first one tell where.
	for (size_t i = 0; i < bodies.size();)
	{
		const ParticlePainter::Body& first = bodies[i];
		std::vector<Shaders::RaySurface> surfaces(first.Mesh->Parts.size());
		bool castsShadows = false;
		for (; i < bodies.size() && bodies[i].Emitter == first.Emitter; i++)
		{
			surfaces[bodies[i].Part] = SurfaceOf(bodies[i].MaterialId, assets, pictures);
			castsShadows |= bodies[i].CastsShadows;
		}
		const RayShape shape{.Positions = first.Mesh->Positions,
			.Attributes = first.Mesh->Attributes,
			.Indices = first.Mesh->Indices,
			.VertexCount = first.Mesh->VertexCount,
			.Parts = first.Mesh->Parts};
		rays.AddMany(shape, first.First, first.Count, surfaces, castsShadows, first.Box);
	}
}

static Shaders::LightData DataOf(const RenderLight& light)
{
	Shaders::LightData data{};
	data.Position = light.Position;
	data.Color = light.Color;
	data.Direction = light.Direction;
	data.FirstShadow = light.CastsShadows ? 0 : -1;
	if (light.Kind == RenderLight::LightKind::Sun)
		return data;
	data.InverseRangeSquared = 1 / (light.Range * light.Range);
	data.Kind = Shaders::LightIsPoint;
	if (light.Kind == RenderLight::LightKind::Spot)
	{
		data.Kind = Shaders::LightIsSpot;
		const float outer = std::cos(light.OuterAngle);
		data.ConeScale = 1 / std::max(std::cos(light.InnerAngle) - outer, 0.001f);
		data.ConeOffset = -outer * data.ConeScale;
	}
	return data;
}

void CollectLights(const RenderScene& scene, std::span<const RenderLight* const> suns, std::span<const Bounds> places,
	std::vector<Shaders::LightData>& lights)
{
	lights.clear();
	bool hasShadow = false; // Of the suns only the strongest one throws any, in the picture as well.
	for (const RenderLight* sun : suns)
	{
		lights.push_back(DataOf(*sun));
		if (hasShadow)
			lights.back().FirstShadow = -1;
		hasShadow |= sun->CastsShadows;
	}
	for (const RenderLight& light : scene.Lights)
		if (light.Kind != RenderLight::LightKind::Sun)
			lights.push_back(DataOf(light));
	if (lights.size() <= suns.size() + s_MostLamps)
		return;
	const auto away = [&](const Shaders::LightData& lamp)
	{
		float least = std::numeric_limits<float>::infinity();
		for (const Bounds& place : places)
			least = std::min(least, glm::distance(lamp.Position, glm::clamp(lamp.Position, place.Min, place.Max)));
		return least - 1 / std::sqrt(lamp.InverseRangeSquared);
	};
	std::stable_sort(lights.begin() + static_cast<std::ptrdiff_t>(suns.size()), lights.end(),
		[&](const Shaders::LightData& a, const Shaders::LightData& b) { return away(a) < away(b); });
	lights.resize(suns.size() + s_MostLamps);
}

} // namespace Engine
