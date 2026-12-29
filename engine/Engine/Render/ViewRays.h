#pragma once
// Shadows and mirror images that are found by rays, for what one view sees. docs/RAYTRACING.md tells how all of it
// works together.
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/BouncedLight.h"
#include "Engine/Render/GraphicsSettings.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SceneRays.h"
#include "Engine/Render/SkyMaps.h"
#include "Engine/Render/TerrainRays.h"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Engine
{

// A picture has room for the shadows of so many lights at each place. Lamps whose ranges do not touch share a number,
// so that is enough for many more of them. `lamps`: the most important first. `first`: the first number that is free.
// Returns the number of each, from 1, and 0 for those that cast none or got none.
std::vector<uint32_t> ShareRayShadows(std::span<const RenderLight> lamps, uint32_t first);

// Where something has to be so that rays may meet it, although nobody sees it.
struct RayReach
{
	RenderCamera Eye;
	Frustum Seen;
	std::optional<vec3> AlongSun;          // The way in which the light of the sun goes, if that casts shadows.
	std::vector<const RenderLight*> Lamps; // Those that are seen to shine and cast shadows.
	bool HasMirrors = false;
	bool Has(const Bounds& box) const;
};

// What one view has to keep for its rays. There is none while it sends none.
class ViewRays
{
public:
	ViewRays(nvrhi::IDevice* device, const std::shared_ptr<RayShapes>& shapes)
		: Scene(device, shapes),
		  Grounds(device)
	{
	}
	RayScene Scene;
	TerrainRays Grounds;
	std::vector<RaySkin> Skins; // The characters of this picture. Whoever draws them adds them once they were moved.
	bool HasGround = false;

private:
	friend class RayTracer;
	struct Shading // Pictures and what the passes are given.
	{
		nvrhi::TextureHandle Shadows, MoreShadows;
		std::array<nvrhi::TextureHandle, 2> Known, MoreKnown;
		nvrhi::TextureHandle Mirrored, MirrorNormals;
		std::array<nvrhi::TextureHandle, 2> Mirrors;
	};
	uvec2 m_Size{0};
	Shading m_Pictures;
	GrowingBuffer m_Radii{"LightRadii", sizeof(float)};
	GrowingBuffer m_Lights{"RayLights", sizeof(Shaders::LightData)};
	std::vector<Shaders::LightData> m_LightData;
	CachedBindings m_First, m_More, m_Clean, m_Finish, m_Trace, m_Add;
	std::array<CachedBindings, 2> m_CleanMirrors;
};

// The passes, once for a renderer.
class RayTracer
{
public:
	Result<void> Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures);
	bool IsPossible() const { return m_IsPossible; }

	// Between the two of RenderAssets. After that the characters are added, and then all is finished.
	void Gather(ViewRays& rays, const RenderScene& scene, std::span<const ParticlePainter::Body> bodies,
		const RenderCamera& eye, float aspect, RenderAssets& assets, MaterialPictures& pictures);
	// `instances`: where the bodies are, from number `first` on.
	void Finish(nvrhi::ICommandList* commands, ViewRays& rays, nvrhi::IBuffer* instances, uint32_t first);
	// Makes the pictures that these settings need. False: the card has no room for them.
	bool MakePictures(ViewRays& rays, uvec2 size, const GraphicsSettings& settings, bool hasMoreShadows);
	// What Lighting.hlsli reads and writes. `rays`: null if there are none.
	void AddResources(nvrhi::ICommandList* commands, nvrhi::BindingSetDesc& lighting, const ViewRays* rays);

	struct Seen // What is known of the picture already.
	{
		uvec2 Size{0};
		nvrhi::IBuffer* Frame = nullptr;
		nvrhi::ITexture* Normals = nullptr;
		nvrhi::ITexture* Distances = nullptr;
		const RenderAssets* Assets = nullptr;
	};
	struct Lamps // As Lighting.hlsli has them.
	{
		nvrhi::IBuffer* Lights = nullptr;
		nvrhi::IBuffer* Clusters = nullptr;
		nvrhi::IBuffer* ClusterLights = nullptr;
		std::span<const float> Radii; // As RayShadows.hlsl wants them, for each of the lights.
	};
	void TraceShadows(nvrhi::ICommandList* commands, ViewRays& rays, const Seen& seen, const Lamps& lamps);

	struct Around // What mirror images need beyond that.
	{
		const RenderScene* Scene = nullptr;
		std::span<const RenderLight* const> Suns;
		vec3 Eye{0.0f};
		const SkyMaps* Sky = nullptr;
		const AtmosphereMaps* Air = nullptr;
		const CloudPainter* Clouds = nullptr;
		bool HasAtmosphere = false;
		const BouncedLight* Bounces = nullptr;
		nvrhi::IBuffer* Exposure = nullptr;
	};
	// Before the surfaces are drawn: they write into empty pictures.
	void BeginMirrors(nvrhi::ICommandList* commands, ViewRays& rays);
	// After that. `light`: the picture that it is added to.
	void TraceMirrors(nvrhi::ICommandList* commands, ViewRays& rays, const Seen& seen, const Around& around,
		nvrhi::IFramebuffer* light);

private:
	nvrhi::BindingSetDesc SceneResources(const ViewRays& rays, const Seen& seen, uint32_t pushed) const;

	nvrhi::IDevice* m_Device = nullptr;
	bool m_IsPossible = false;
	ComputePass m_PlaceBodies, m_FirstShadows, m_MoreShadows, m_CleanShadows, m_FinishShadows, m_TraceMirrors,
		m_CleanMirrors;
	ScreenPass m_AddMirrors;
	nvrhi::SamplerHandle m_Smooth;
	// In place of what there is not.
	nvrhi::TextureHandle m_NoShadow, m_NoMirror, m_NoMirrorNormal, m_NotWritten;
	std::array<nvrhi::TextureHandle, 2> m_NotKnown;
	bool m_IsNoShadowWhite = false;
};

} // namespace Engine
