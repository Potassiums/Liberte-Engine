#include "Engine/Render/Cloud.h"

#include <cmath>

namespace Engine
{

void Describe(EnumBuilder<CloudType>& type)
{
	type.Name("CloudType").Value("Cumulus", CloudType::Cumulus);
	type.Value("Round", CloudType::Round);
	type.Value("Flat", CloudType::Flat);
	type.Value("Storm", CloudType::Storm);
	type.Value("Lens", CloudType::Lens);
}

void Describe(StructBuilder<Cloud>& type)
{
	type.Name("Cloud").Note("A single cloud, placed, rotated and scaled like any other entity. It casts a shadow, and "
							"a camera can fly through it. The clouds of the whole sky are in Atmosphere");
	type.Field("Type", &Cloud::Type,
		{.Note =
				"Cumulus: a heap with a flat bottom; Round: round on all sides; Flat: a wide, low bank; Storm: a "
				"tower with a flat sheet on top, for a Size at least as high as wide; Lens: a smooth stack of plates"});
	type.Field("Size", &Cloud::Size,
		{.Note = "The size of the box that the cloud fills. A larger cloud looks the same from farther away, and a "
				 "longer one has more bumps",
			.Unit = "m",
			.Min = 0.01,
			.Max = 100000});
	type.Field("Density", &Cloud::Density,
		{.Note = "How much light the cloud blocks, whatever its Size. Less makes it thin and soft",
			.Min = 0,
			.Max = 10});
	type.Field("Detail", &Cloud::Detail,
		{.Note = "How far the bumps of the cloud stand out. 0: it is smooth", .Min = 0, .Max = 2});
	type.Field(
		"Color", &Cloud::Color, {.Note = "Linear. Darker colors look like smoke", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("Seed", &Cloud::Seed, {.Note = "Another number makes another cloud of the same type"});
}

mat4 WorldFromCloudBox(const Cloud& cloud, const mat4& worldFromLocal)
{
	return worldFromLocal * glm::scale(mat4(1.0f), cloud.Size * 0.5f);
}

std::optional<CloudHit> HitCloud(const Cloud& cloud, const mat4& worldFromLocal, vec3 from, vec3 direction)
{
	const mat4 worldFromBox = WorldFromCloudBox(cloud, worldFromLocal);
	const float space = std::abs(glm::determinant(mat3(worldFromBox)));
	if (!(space > 0) || !std::isfinite(space) || !(cloud.Density > 0))
		return {};
	// A ball in the box, or the upper half of one that stands on its bottom.
	const mat4 boxFromWorld = glm::inverse(worldFromBox);
	const bool stands = cloud.Type == CloudType::Cumulus;
	const vec3 middle(0, stands ? -0.9f : 0.0f, 0), radii = stands ? vec3(0.85f, 1.7f, 0.85f) : vec3(0.9f, 0.85f, 0.9f);
	const vec3 at = (vec3(boxFromWorld * vec4(from, 1)) - middle) / radii, way = mat3(boxFromWorld) * direction / radii;
	const float a = glm::dot(way, way), b = glm::dot(at, way), c = glm::dot(at, at) - 1;
	const float root = b * b - a * c;
	if (!(a > 0) || root <= 0 || (c <= 0 && (!stands || at.y >= 0)))
		return {};
	float distance = (-b - std::sqrt(root)) / a;
	vec3 normal = at + way * distance;
	if (stands && normal.y < 0) // From below one looks at its flat bottom.
	{
		distance = -at.y / way.y;
		normal = vec3(0, -1, 0);
		const vec3 below = at + way * distance;
		if (!(way.y > 0) || glm::dot(below, below) > 1)
			return {};
	}
	if (distance < 0)
		return {};
	// Normals go the other way around, or they would lean along with what is stretched.
	return CloudHit{distance, glm::normalize(glm::transpose(mat3(boxFromWorld)) * (normal / radii))};
}

} // namespace Engine
