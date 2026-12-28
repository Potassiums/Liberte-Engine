#pragma once
// Light that bounces, for the renderer: which boxes a scene has for it, and what is remembered of each scene from
// picture to picture. docs/GLOBAL_ILLUMINATION.md tells how all of it works together.
#include "Engine/Render/MaterialPictures.h"
#include "Engine/Render/ProbeLight.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SkyMaps.h"
#include "Engine/Render/TerrainRays.h"

#include <map>
#include <memory>

namespace Engine
{

class BouncedLight
{
public:
	// Both are shared with whoever else sends rays.
	BouncedLight(std::shared_ptr<RayShapes> shapes, MaterialPictures& pictures)
		: m_Shapes(std::move(shapes)),
		  m_Pictures(pictures)
	{
	}
	// `textures`: the layout of the table in which materials find theirs.
	Result<void> Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures);

	// Between the two of RenderAssets. `view` is any address that stands for who looks at the scene, and `seconds`
	// since it did so before, or infinite: as RenderView::BounceSeconds.
	// `bake`: only this is computed, a step of it.
	void Gather(
		const RenderScene& scene, RenderAssets& assets, const void* view, float seconds, ProbeBake* bake = nullptr);
	struct Sky
	{
		const SkyMaps* Maps = nullptr;
		uint64_t Hash = 0; // Another one if the sky is another one.
		float Light = 1;
		vec3 TurnX{1, 0, 0}, TurnZ{0, 0, 1};
		const CloudPainter* Clouds = nullptr; // Their shadows.
	};
	// `suns`: those that shine, the strongest first.
	void Update(nvrhi::ICommandList* commands, const RenderScene& scene, std::span<const RenderLight* const> suns,
		const Sky& sky, const RenderAssets& assets, PassTimer& timer);

	uint32_t Volumes() const { return m_Shown ? m_Shown->Probes.Volumes() : 0; }
	uint32_t Probes() const { return m_Shown ? m_Shown->Probes.Probes() : 0; }
	uint64_t RaysSent() const { return m_Shown && m_IsUpdating ? m_Shown->Probes.RaysSent() : 0; }
	uint32_t GroundPiecesMade() const { return m_Shown && m_IsUpdating ? m_Shown->Grounds.PiecesMade() : 0; }
	bool CanTraceRays() const { return m_HasRays; }
	bool IsSettled() const { return !m_Shown || m_Shown->Probes.IsSettled(); }
	void AddResources(nvrhi::BindingSetDesc& lighting) const; // For Lighting.hlsli.
	struct Bound                                              // What Probes.hlsli reads.
	{
		nvrhi::IBuffer* Volumes = nullptr;
		nvrhi::IBuffer* Places = nullptr;
		nvrhi::ITexture* Light = nullptr;
		nvrhi::ITexture* Sight = nullptr;
	};
	Bound Resources() const;

private:
	struct World
	{
		World(nvrhi::IDevice* device, const std::shared_ptr<RayShapes>& shapes)
			: Rays(device, shapes),
			  Grounds(device),
			  Probes(device)
		{
		}
		RayScene Rays;
		TerrainRays Grounds;
		ProbeLight Probes;
		uint64_t LastUse = 0;
		uint64_t LookVersion = 0; // Of the assets, when its light was last computed.
		// Several views may show the same world. The light goes on with the pictures of only one of them.
		const void* Leader = nullptr;
		uint64_t LeaderSeen = 0;
	};

	nvrhi::IDevice* m_Device = nullptr;
	std::shared_ptr<RayShapes> m_Shapes;
	MaterialPictures& m_Pictures;
	bool m_HasRays = false;
	ProbePasses m_Passes;
	std::map<uint64_t, std::unique_ptr<World>> m_Worlds; // By their numbers.
	uint64_t m_Round = 0;
	World* m_Shown = nullptr; // That of the present picture, if it has any such light.
	bool m_IsUpdating = false, m_NeedsRays = false;
	ProbeBake* m_Bake = nullptr; // Of the present picture.
	float m_Seconds = 0;
	std::vector<ProbeVolumeSource> m_Sources;
	std::vector<Shaders::LightData> m_LightData;
	// In place of what there is not.
	nvrhi::BufferHandle m_NoVolumes, m_NoPlaces;
	nvrhi::TextureHandle m_NoLight, m_NoSight;
};

} // namespace Engine
