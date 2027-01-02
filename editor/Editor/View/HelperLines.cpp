#include "Editor/View/HelperLines.h"

#include "Editor/View/SunHandle.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/ProbeGrid.h"
#include "Engine/Render/Volume.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace Engine::Editor
{

namespace
{

constexpr vec4 LampColor(1.0f, 0.86f, 0.45f, 0.75f), CameraColor(0.8f, 0.83f, 0.88f, 0.8f),
	SoundColor(0.45f, 0.82f, 0.92f, 0.75f), ProbeColor(1.0f, 0.86f, 0.45f, 0.45f),
	DecalColor(0.62f, 0.9f, 0.55f, 0.75f);

struct Pen
{
	std::vector<RenderLine>& Lines;
	Placement Place; // Without its scale: neither a lamp nor a camera is stretched by it.
	vec4 Color;

	vec3 At(vec3 local) const { return Place.Position + Place.Rotation * local; }
	void Add(vec3 from, vec3 to) const { Lines.push_back({At(from), At(to), Color}); }
	// Around an axis of the entity.
	void AddCircle(vec3 center, vec3 x, vec3 y, float radius) const
	{
		constexpr int Parts = 48;
		const auto point = [&](int i)
		{
			const float angle = float(i) * 2 * std::numbers::pi_v<float> / Parts;
			return center + (x * std::cos(angle) + y * std::sin(angle)) * radius;
		};
		for (int i = 0; i < Parts; i++)
			Add(point(i), point(i + 1));
	}
};

void AddFrustum(const Pen& pen, const Camera& lens, float aspect)
{
	const bool isFlat = lens.Kind == Projection::Orthographic;
	// Not to the end of the world: far enough to see which way it looks and how wide.
	const float from = lens.Near,
				to = isFlat ? std::max(lens.Near * 2, lens.Height * 1.5f) : std::max(lens.Near * 4, 3.0f);
	const float slope = std::tan(glm::radians(lens.FieldOfView) * 0.5f);
	const auto corners = [&](float distance)
	{
		const float up = isFlat ? lens.Height * 0.5f : distance * slope;
		const float right = up * aspect;
		return std::array{vec3(-right, -up, -distance), vec3(right, -up, -distance), vec3(right, up, -distance),
			vec3(-right, up, -distance)};
	};
	const std::array<vec3, 4> first = corners(from), last = corners(to);
	for (size_t i = 0; i < 4; i++)
	{
		pen.Add(first[i], first[(i + 1) % 4]);
		pen.Add(last[i], last[(i + 1) % 4]);
		pen.Add(first[i], last[i]);
	}
	if (!isFlat && lens.DepthOfField > 0) // Where the picture is sharp.
	{
		const std::array<vec3, 4> sharp = corners(lens.FocusDistance);
		for (size_t i = 0; i < 4; i++)
			pen.Add(sharp[i], sharp[(i + 1) % 4]);
	}
	// Which side is up.
	const float width = last[2].x * 0.35f, top = last[2].y * 1.08f;
	const std::array tip{vec3(-width, top, -to), vec3(width, top, -to), vec3(0, top + width, -to)};
	for (size_t i = 0; i < 3; i++)
		pen.Add(tip[i], tip[(i + 1) % 3]);
}

void AddCone(const Pen& pen, const SpotLight& lamp)
{
	const float angle = glm::radians(lamp.OuterAngle);
	const float radius = lamp.Range * std::sin(angle), ahead = lamp.Range * std::cos(angle);
	const vec3 x(1, 0, 0), y(0, 1, 0);
	pen.AddCircle(vec3(0, 0, -ahead), x, y, radius);
	const float inner = glm::radians(std::min(lamp.InnerAngle, lamp.OuterAngle));
	pen.AddCircle(vec3(0, 0, -lamp.Range * std::cos(inner)), x, y, lamp.Range * std::sin(inner));
	for (const vec3 way : {x, -x, y, -y})
		pen.Add(vec3(0), way * radius + vec3(0, 0, -ahead));
}

void AddBox(vec3 low, const std::array<vec3, 3>& sides, vec4 color, std::vector<RenderLine>& lines)
{
	for (size_t axis = 0; axis < 3; axis++)
	{
		const vec3 next = sides[(axis + 1) % 3], last = sides[(axis + 2) % 3];
		for (int corner = 0; corner < 4; corner++)
		{
			const vec3 from = low + next * (corner & 1 ? 1.0f : 0.0f) + last * (corner & 2 ? 1.0f : 0.0f);
			lines.push_back({from, from + sides[axis], color});
		}
	}
}

// The box in which it lies on things, and an arrow along which it is thrown there.
void AddDecalBox(const Decal& decal, const mat4& place, std::vector<RenderLine>& lines)
{
	const mat4 box = place * glm::scale(mat4(1.0f), decal.Size);
	const vec3 x(box[0]), y(box[1]), z(box[2]), middle(box[3]);
	AddBox(middle - (x + y + z) * 0.5f, {x, y, z}, DecalColor, lines);
	const vec3 tip = middle - z * 0.5f;
	lines.push_back({middle + z * 0.5f, tip, DecalColor});
	for (const vec3 side : {x, -x, y, -y})
		lines.push_back({tip, tip + z * 0.12f + side * 0.06f, DecalColor});
}

// Of a cloud, or in which a Volume counts.
void AddBoxOfSize(vec3 size, const mat4& place, std::vector<RenderLine>& lines)
{
	const mat4 box = place * glm::scale(mat4(1.0f), size);
	const vec3 x(box[0]), y(box[1]), z(box[2]);
	AddBox(vec3(box[3]) - (x + y + z) * 0.5f, {x, y, z}, LampColor, lines);
}

// The box in which light bounces, and a small cross at each place where it is measured.
void AddProbes(const GlobalIllumination& light, const mat4& place, std::vector<RenderLine>& lines)
{
	const ProbeGrid grid = MakeProbeGrid(place, light.Size, light.Spacing, s_MostProbesInBox);
	const mat3 axes(grid.WorldFromBox);
	const vec3 size = grid.Size(), low = vec3(grid.WorldFromBox * vec4(grid.Spacing * -0.5f, 1));
	AddBox(low, {axes[0] * size[0], axes[1] * size[1], axes[2] * size[2]}, LampColor, lines);
	constexpr uint32_t MostShown = 4096; // More would hide everything else.
	if (grid.Probes() > MostShown)
		return;
	const float half = 0.05f * std::min({grid.Spacing.x, grid.Spacing.y, grid.Spacing.z});
	for (uint32_t z = 0; z < grid.Count.z; z++)
		for (uint32_t y = 0; y < grid.Count.y; y++)
			for (uint32_t x = 0; x < grid.Count.x; x++)
				for (int axis = 0; axis < 3; axis++)
				{
					const vec3 at = grid.PlaceOf({x, y, z});
					lines.push_back({at - axes[axis] * half, at + axes[axis] * half, ProbeColor});
				}
}

} // namespace

void AppendHelperLines(
	const World& world, Entity entity, AnimationPlayer& animations, float aspect, std::vector<RenderLine>& lines)
{
	const Camera* camera = world.TryGet<Camera>(entity);
	const DirectionalLight* sun = world.TryGet<DirectionalLight>(entity);
	const PointLight* point = world.TryGet<PointLight>(entity);
	const SpotLight* spot = world.TryGet<SpotLight>(entity);
	const SoundSource* sound = world.TryGet<SoundSource>(entity);
	if (const GlobalIllumination* light = world.TryGet<GlobalIllumination>(entity))
		AddProbes(*light, WorldMatrix(world, entity), lines);
	if (const Decal* decal = world.TryGet<Decal>(entity))
		AddDecalBox(*decal, WorldMatrix(world, entity, animations), lines);
	if (const Volume* volume = world.TryGet<Volume>(entity); volume && !volume->IsEverywhere)
		AddBoxOfSize(volume->Size, WorldMatrix(world, entity), lines);
	if (const Cloud* cloud = world.TryGet<Cloud>(entity))
		AddBoxOfSize(cloud->Size, WorldMatrix(world, entity, animations), lines);
	if (sound && !sound->IsInSpace)
		sound = nullptr;
	const bool isSun = sun || world.Has<Atmosphere>(entity);
	if (!camera && !isSun && !point && !spot && !sound)
		return;
	Pen pen{lines, PlaceInView(world, entity, animations), LampColor};
	const vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
	if (point)
	{
		pen.AddCircle(vec3(0), x, y, point->Range);
		pen.AddCircle(vec3(0), y, z, point->Range);
		pen.AddCircle(vec3(0), z, x, point->Range);
	}
	if (spot)
		AddCone(pen, *spot);
	if (sound)
	{
		pen.Color = SoundColor;
		for (const float reach : {sound->Near, sound->Far}) // As loud as it is up to the first, silent from the second.
		{
			pen.AddCircle(vec3(0), x, y, reach);
			pen.AddCircle(vec3(0), y, z, reach);
			pen.AddCircle(vec3(0), z, x, reach);
		}
		pen.Color = LampColor;
	}
	if (isSun)
	{
		pen.AddCircle(vec3(0), x, y, 0.35f);
		for (const vec3 from : {vec3(0), x * 0.35f, -x * 0.35f, y * 0.35f, -y * 0.35f})
			pen.Add(from, from - z * 2.0f);
	}
	if (camera)
	{
		pen.Color = CameraColor;
		AddFrustum(pen, *camera, aspect);
	}
}

} // namespace Engine::Editor
