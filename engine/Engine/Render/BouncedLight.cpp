#include "Engine/Render/BouncedLight.h"

#include "Engine/Render/SceneRays.h"
#include "Engine/Render/SceneRenderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::ResourceStates;

static constexpr size_t s_MostWorlds = 3;     // The one that is edited, the one that is played, and one more.
static constexpr uint64_t s_RoundsKept = 600; // Of pictures in which a world was not seen, or had no such light.
static constexpr size_t s_MostLamps = 256;

Result<void> BouncedLight::Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures)
{
	m_Device = device;
	m_HasRays = device->queryFeatureSupport(nvrhi::Feature::RayQuery);
	const auto buffer = [&](const char* name, uint32_t size)
	{
		return device->createBuffer(
			nvrhi::BufferDesc().setDebugName(name).setByteSize(size).setStructStride(size).enableAutomaticStateTracking(
				ResourceStates::ShaderResource));
	};
	m_NoVolumes = buffer("NoProbeVolumes", sizeof(Shaders::ProbeVolume));
	m_NoPlaces = buffer("NoProbePlaces", sizeof(vec4));
	nvrhi::TextureDesc desc;
	desc.setFormat(nvrhi::Format::RGBA16_FLOAT).enableAutomaticStateTracking(ResourceStates::ShaderResource);
	m_NoLight = device->createTexture(desc.setDebugName("NoProbeLight"));
	desc.setFormat(nvrhi::Format::R8_UNORM).setDimension(nvrhi::TextureDimension::Texture3D);
	m_NoSight = device->createTexture(desc.setDebugName("NoProbeSight"));
	if (const Result<void> created = m_Pictures.Create(device); !created)
		return created;
	return m_Passes.Create(device, textures, m_HasRays);
}

void BouncedLight::Gather(
	const RenderScene& scene, RenderAssets& assets, const void* view, float seconds, ProbeBake* bake)
{
	m_Bake = bake;
	m_Shown = nullptr;
	m_IsUpdating = false;
	if (std::exchange(m_Generation, assets.Generation()) != assets.Generation())
		m_Pictures.DropWhatChanged(assets);
	m_Round++;
	std::erase_if(m_Worlds, [&](const auto& one) { return one.second->LastUse + s_RoundsKept < m_Round; });
	m_Sources.clear();
	for (const RenderBounces& bounces : scene.Bounces)
	{
		const GlobalIllumination& box = *bounces.Component;
		if (!std::isfinite(glm::determinant(bounces.WorldFromLocal)))
			continue;
		ProbeVolumeSource source{.Id = bounces.Id, .Intensity = box.Intensity, .Fade = vec2(box.Fade)};
		// Until it was baked a box shows its light live, if the card can do that.
		if (box.Baked && (box.Mode == LightBounce::Baked || !m_HasRays) && !(bake && bake->Volume == bounces.Id))
			source.Baked = assets.GetBakedLight(box.Baked);
		if (source.Baked)
		{
			source.Grid = PlaceProbeGrid(bounces.WorldFromLocal, source.Baked->Count, source.Baked->Spacing);
			// The fade belongs to the box as it is set now. If that has grown since it was baked, what it had then lies
			// further inside, and is not to fade as if it ended there.
			const vec3 beyond =
				(glm::abs(box.Size * FromMatrix(bounces.WorldFromLocal).Scale) - source.Grid.Size()) / 2.0f;
			source.Fade = glm::max(source.Fade - glm::max(vec2(beyond.x, beyond.z), vec2(0)), vec2(0));
		}
		else if (m_HasRays)
			source.Grid = MakeProbeGrid(bounces.WorldFromLocal, box.Size, box.Spacing, s_MostProbesInBox);
		else
			continue;
		source.GroundWidth = source.Grid.GroundWidth();
		m_Sources.push_back(std::move(source));
	}
	m_Sources = ThoseThatFit(std::move(m_Sources));
	if (m_Sources.empty())
	{
		if (bake)
			bake->HasNoRoom = true;
		return;
	}

	std::unique_ptr<World>& world = m_Worlds[scene.World];
	if (!world)
		world = std::make_unique<World>(m_Device);
	world->LastUse = m_Round;
	while (m_Worlds.size() > s_MostWorlds)
		m_Worlds.erase(std::ranges::min_element(m_Worlds, {}, [](const auto& one) { return one.second->LastUse; }));
	m_Shown = world.get();
	m_Seconds = seconds;
	if (std::isfinite(seconds))
	{
		if (m_Shown->Leader != view && m_Shown->LeaderSeen + RenderView::BounceWaits >= m_Round && m_Shown->Leader)
			return;
		m_Shown->Leader = view;
		m_Shown->LeaderSeen = m_Round;
	}
	m_IsUpdating = true;
	m_NeedsRays =
		std::ranges::any_of(m_Sources, [](const ProbeVolumeSource& source) { return source.Baked == nullptr; });
	if (!m_NeedsRays)
	{
		m_Shown->Rays.Rest();
		m_Shown->Grounds.Forget();
		return;
	}
	m_Shown->Rays.Begin();
	AddThings(scene, assets, m_Pictures, m_Shown->Rays);
	std::vector<ProbeGrid> live;
	for (const ProbeVolumeSource& source : m_Sources)
		if (!source.Baked)
			live.push_back(source.Grid);
	m_Shown->Grounds.Add(scene, live, assets, m_Shown->Rays);
	// A little more, or it might be rounded down to the triangles that are half as wide.
	const float least = m_Shown->Grounds.LeastWidth() * 1.001f;
	for (ProbeVolumeSource& source : m_Sources)
		if (!source.Baked)
			source.GroundWidth = std::max(source.GroundWidth, least);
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

void BouncedLight::Update(nvrhi::ICommandList* commands, const RenderScene& scene,
	std::span<const RenderLight* const> suns, const Sky& sky, const RenderAssets& assets, PassTimer& timer)
{
	if (!m_IsUpdating)
		return;
	if (m_NeedsRays)
	{
		timer.Begin(commands, "RayScene");
		m_Shown->Grounds.Write(commands);
		m_Shown->Rays.End(commands);
		m_Pictures.Draw(commands, assets);
		timer.End(commands);
	}
	m_LightData.clear();
	bool hasShadow = false; // Of the suns only the strongest one throws any, in the picture as well.
	for (const RenderLight* sun : suns)
	{
		m_LightData.push_back(DataOf(*sun));
		if (hasShadow)
			m_LightData.back().FirstShadow = -1;
		hasShadow |= sun->CastsShadows;
	}
	for (const RenderLight& light : scene.Lights)
		if (light.Kind != RenderLight::LightKind::Sun)
			m_LightData.push_back(DataOf(light));
	const auto lamps = m_LightData.begin() + static_cast<std::ptrdiff_t>(suns.size());
	if (m_LightData.size() > suns.size() + s_MostLamps) // Those that reach nearest to where light is looked for.
	{
		const auto away = [&](const Shaders::LightData& lamp)
		{
			float least = std::numeric_limits<float>::infinity();
			for (const ProbeVolumeSource& source : m_Sources)
			{
				const Bounds box = source.Grid.Box();
				least = std::min(least, glm::distance(lamp.Position, glm::clamp(lamp.Position, box.Min, box.Max)));
			}
			return least - 1 / std::sqrt(lamp.InverseRangeSquared);
		};
		std::stable_sort(lamps, m_LightData.end(),
			[&](const Shaders::LightData& a, const Shaders::LightData& b) { return away(a) < away(b); });
		m_LightData.resize(suns.size() + s_MostLamps);
	}
	ProbeSurroundings around;
	around.Lights = m_LightData;
	around.SunCount = static_cast<uint32_t>(suns.size());
	around.SkyPicture = sky.Maps->Picture();
	around.SkyDiffuse = sky.Maps->Diffuse();
	around.SkyHash = sky.Hash;
	around.SkyLight = sky.Light;
	around.SkyTurnX = sky.TurnX;
	around.SkyTurnZ = sky.TurnZ;
	around.Materials = assets.Materials();
	around.Samplers = &assets.Samplers();
	around.Textures = assets.Textures();
	around.HaveAssetsChanged = m_Shown->LookVersion != assets.LookVersion();
	m_Shown->LookVersion = assets.LookVersion();
	m_Shown->Probes.Update(
		commands, m_Passes, m_NeedsRays ? &m_Shown->Rays : nullptr, m_Sources, around, m_Seconds, timer, m_Bake);
}

void BouncedLight::AddResources(nvrhi::BindingSetDesc& lighting) const
{
	const ProbeLight* probes = Volumes() > 0 ? &m_Shown->Probes : nullptr;
	lighting.addItem(BindingSetItem::StructuredBuffer_SRV(17, probes ? probes->VolumeData() : m_NoVolumes.Get()));
	lighting.addItem(BindingSetItem::StructuredBuffer_SRV(18, probes ? probes->Places() : m_NoPlaces.Get()));
	lighting.addItem(BindingSetItem::Texture_SRV(19, probes ? probes->Light() : m_NoLight.Get()));
	lighting.addItem(BindingSetItem::Texture_SRV(34, probes ? probes->Sight() : m_NoSight.Get()));
}

} // namespace Engine
