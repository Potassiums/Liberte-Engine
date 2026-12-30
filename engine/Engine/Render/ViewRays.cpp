#include "Engine/Render/ViewRays.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Shaders/FinishScreenMain.h"
#include "Shaders/RayBodiesPlaceMain.h"
#include "Shaders/RayMirrorsAddPixel.h"
#include "Shaders/RayMirrorsCleanMain.h"
#include "Shaders/RayMirrorsTraceMain.h"
#include "Shaders/RayShadowsCleanMain.h"
#include "Shaders/RayShadowsFinishMain.h"
#include "Shaders/RayShadowsFirstMain.h"
#include "Shaders/RayShadowsMoreMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static constexpr float s_SeenInMirrors = 0.01f; // Of how high the picture is there: what is smaller is not missed.

std::vector<uint32_t> ShareRayShadows(std::span<const RenderLight> lamps, uint32_t first)
{
	std::vector<uint32_t> numbers(lamps.size(), 0);
	for (size_t i = 0; i < lamps.size(); i++)
	{
		if (!lamps[i].CastsShadows)
			continue;
		uint32_t taken = 0;
		for (size_t other = 0; other < i; other++)
			if (numbers[other] > 0 &&
				glm::distance(lamps[i].Position, lamps[other].Position) < lamps[i].Range + lamps[other].Range)
				taken |= 1u << numbers[other];
		for (uint32_t number = first; number <= Shaders::RayShadowsAtOnce && numbers[i] == 0; number++)
			if (!(taken >> number & 1))
				numbers[i] = number;
	}
	return numbers;
}

bool RayReach::Has(const Bounds& box) const
{
	if (HasMirrors)
	{
		const Camera& lens = Eye.Lens;
		const float high = lens.Kind == Projection::Orthographic ? lens.Height
																 : 2 * std::tan(glm::radians(lens.FieldOfView) / 2) *
																	   glm::distance(box.Center(), Eye.Position);
		if (glm::length(box.HalfSize()) > s_SeenInMirrors * high)
			return true;
	}
	if (AlongSun)
	{
		// Its shadow goes on without an end. So it is beside the picture only if it is on the far side of one of the
		// planes and the light does not lead back.
		const auto isOutside = [&](const vec4& plane)
		{
			const vec3 normal(plane);
			const float nearest = glm::dot(normal, box.Center()) + glm::dot(glm::abs(normal), box.HalfSize()) + plane.w;
			return nearest < 0 && glm::dot(normal, *AlongSun) <= 0;
		};
		if (std::none_of(Seen.Planes.begin(), Seen.Planes.begin() + Seen.Count, isOutside))
			return true;
	}
	return std::ranges::any_of(Lamps, [&](const RenderLight* lamp)
		{ return glm::distance(lamp->Position, glm::clamp(lamp->Position, box.Min, box.Max)) <= lamp->Range; });
}

Result<void> RayTracer::Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures)
{
	m_Device = device;
	m_IsPossible = device->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct) &&
				   device->queryFeatureSupport(nvrhi::Feature::RayQuery);
	nvrhi::TextureDesc desc;
	desc.enableAutomaticStateTracking(ResourceStates::ShaderResource).setIsUAV(true);
	m_NoShadow = device->createTexture(desc.setDebugName("NoRayShadow").setFormat(Format::RGBA8_UNORM));
	m_NoMirror = device->createTexture(desc.setDebugName("NoMirror").setFormat(Format::RGBA16_FLOAT));
	m_NoMirrorNormal = device->createTexture(desc.setDebugName("NoMirrorNormal").setFormat(Format::RGBA16_SNORM));
	m_NotWritten = device->createTexture(desc.setDebugName("NotWritten").setFormat(Format::RGBA8_UNORM));
	for (nvrhi::TextureHandle& texture : m_NotKnown)
		texture = device->createTexture(desc.setDebugName("NotKnown").setFormat(Format::RG32_UINT));
	m_Smooth = device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
	if (!m_IsPossible) // Its shaders would be refused.
		return {};
	for (const Result<void>& created : {
			 m_PlaceBodies.Create(device, {"PlaceMain", s_RayBodiesPlaceMain}),
			 m_FirstShadows.Create(device, {"FirstMain", s_RayShadowsFirstMain}, textures),
			 m_MoreShadows.Create(device, {"MoreMain", s_RayShadowsMoreMain}, textures),
			 m_CleanShadows.Create(device, {"CleanMain", s_RayShadowsCleanMain}),
			 m_FinishShadows.Create(device, {"FinishMain", s_RayShadowsFinishMain}),
			 m_TraceMirrors.Create(device, {"TraceMain", s_RayMirrorsTraceMain}, textures),
			 m_CleanMirrors.Create(device, {"CleanMain", s_RayMirrorsCleanMain}),
			 m_AddMirrors.Create(
				 device, {"ScreenMain", s_FinishScreenMain}, {"AddPixel", s_RayMirrorsAddPixel}, ScreenMix::Added),
		 })
		if (!created)
			return created;
	return {};
}

void RayTracer::Gather(ViewRays& rays, const RenderScene& scene, std::span<const ParticlePainter::Body> bodies,
	const RenderCamera& eye, float aspect, RenderAssets& assets, MaterialPictures& pictures)
{
	rays.Skins.clear();
	rays.Scene.Begin();
	AddThings(scene, assets, pictures, rays.Scene, &rays.Skins);
	AddBodies(bodies, assets, pictures, rays.Scene);
	rays.Grounds.AddAround(eye, aspect, scene, assets, rays.Scene);
	rays.HasGround = !scene.Terrains.empty();
}

void RayTracer::Finish(nvrhi::ICommandList* commands, ViewRays& rays, nvrhi::IBuffer* instances, uint32_t first)
{
	rays.Grounds.Write(commands);
	rays.Scene.End(commands, {&m_PlaceBodies, instances, first});
}

bool RayTracer::MakePictures(ViewRays& rays, uvec2 size, const GraphicsSettings& settings, bool hasMoreShadows)
{
	ViewRays::Shading& pictures = rays.m_Pictures;
	if (rays.m_Size != size)
		pictures = {};
	rays.m_Size = size;
	bool isMade = true;
	const auto want = [&](nvrhi::TextureHandle& texture, bool isWanted, const char* name, Format format)
	{
		if (!isWanted)
			texture = nullptr;
		else if (!texture)
		{
			texture = m_Device->createTexture(nvrhi::TextureDesc()
					.setDebugName(name)
					.setWidth(size.x)
					.setHeight(size.y)
					.setFormat(format)
					.setIsUAV(true)
					.enableAutomaticStateTracking(ResourceStates::ShaderResource));
			isMade &= texture != nullptr;
		}
	};
	const bool hasShadows = settings.RayTracedShadows, hasMore = hasShadows && hasMoreShadows;
	want(pictures.Shadows, hasShadows, "RayShadows", Format::RGBA8_UNORM);
	want(pictures.MoreShadows, hasMore, "MoreRayShadows", Format::RGBA8_UNORM);
	for (size_t i = 0; i < 2; i++)
	{
		want(pictures.Known[i], hasShadows, "KnownShadows", Format::RG32_UINT);
		want(pictures.MoreKnown[i], hasMore, "MoreKnownShadows", Format::RG32_UINT);
		want(pictures.Mirrors[i], settings.RayTracedReflections, "Mirrors", Format::RGBA16_FLOAT);
	}
	want(pictures.Mirrored, settings.RayTracedReflections, "Mirrored", Format::RGBA16_FLOAT);
	want(pictures.MirrorNormals, settings.RayTracedReflections, "MirrorNormals", Format::RGBA16_SNORM);
	// What passes were given holds on to the pictures.
	if (!hasShadows)
		rays.m_First = rays.m_More = rays.m_Clean = rays.m_Finish = {};
	if (!settings.RayTracedReflections)
		rays.m_Trace = rays.m_CleanMirrors[0] = rays.m_CleanMirrors[1] = rays.m_Add = {};
	return isMade;
}

void RayTracer::AddResources(nvrhi::ICommandList* commands, nvrhi::BindingSetDesc& lighting, const ViewRays* rays)
{
	if (!std::exchange(m_IsNoShadowWhite, true))
	{
		commands->clearTextureFloat(m_NoShadow, nvrhi::AllSubresources, nvrhi::Color(1));
		// Nothing is ever written there. So nothing has to wait for it while no rays are sent.
		commands->setPermanentTextureState(m_NoMirror, ResourceStates::UnorderedAccess);
		commands->setPermanentTextureState(m_NoMirrorNormal, ResourceStates::UnorderedAccess);
	}
	const auto either = [](const nvrhi::TextureHandle* one, nvrhi::ITexture* other)
	{ return one && *one ? one->Get() : other; };
	const ViewRays::Shading* pictures = rays ? &rays->m_Pictures : nullptr;
	nvrhi::ITexture* mirrored = either(pictures ? &pictures->Mirrored : nullptr, m_NoMirror);
	nvrhi::ITexture* normals = either(pictures ? &pictures->MirrorNormals : nullptr, m_NoMirrorNormal);
	// No pixel writes where another does, and each writes only once. Waiting between all that is drawn would take long.
	commands->setEnableUavBarriersForTexture(mirrored, false);
	commands->setEnableUavBarriersForTexture(normals, false);
	lighting.addItem(BindingSetItem::Texture_SRV(35, either(pictures ? &pictures->Shadows : nullptr, m_NoShadow)))
		.addItem(BindingSetItem::Texture_SRV(36, either(pictures ? &pictures->MoreShadows : nullptr, m_NoShadow)))
		.addItem(BindingSetItem::Texture_UAV(0, mirrored))
		.addItem(BindingSetItem::Texture_UAV(1, normals));
}

// What Rays.hlsli and RayStart.hlsli need.
nvrhi::BindingSetDesc RayTracer::SceneResources(const ViewRays& rays, const Seen& seen, uint32_t pushed) const
{
	nvrhi::BindingSetDesc desc;
	desc.addItem(BindingSetItem::ConstantBuffer(0, seen.Frame))
		.addItem(BindingSetItem::PushConstants(1, pushed))
		.addItem(BindingSetItem::StructuredBuffer_SRV(2, seen.Assets->Materials()))
		.addItem(BindingSetItem::RayTracingAccelStruct(3, rays.Scene.Structure()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(4, rays.Scene.Surfaces()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(13, rays.Scene.Layers()))
		.addItem(BindingSetItem::Texture_SRV(9, seen.Normals))
		.addItem(BindingSetItem::Texture_SRV(10, seen.Distances));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		desc.addItem(BindingSetItem::Sampler(0, seen.Assets->Samplers()[i]).setArrayElement(i));
	return desc;
}

void RayTracer::TraceShadows(nvrhi::ICommandList* commands, ViewRays& rays, const Seen& seen, const Lamps& lamps)
{
	const ViewRays::Shading& pictures = rays.m_Pictures;
	const bool hasMore = pictures.MoreShadows != nullptr;
	rays.m_Radii.Write(m_Device, commands, lamps.Radii.data(), lamps.Radii.size());
	Shaders::RayShadowPush push{rays.HasGround ? 1u : 0u, hasMore ? 1u : 0u, 0, 0};
	const uint32_t groupsX = GroupsOf8(seen.Size.x), groupsY = GroupsOf8(seen.Size.y);
	// In place of the pictures for more than four lights, if there are not so many. Nothing looks at them then.
	const auto more = [&](const nvrhi::TextureHandle& texture, const nvrhi::TextureHandle& none)
	{ return hasMore ? texture.Get() : none.Get(); };
	const auto into = [&](nvrhi::BindingSetDesc desc, size_t which)
	{
		desc.addItem(BindingSetItem::Texture_UAV(0, pictures.Known[which]));
		desc.addItem(BindingSetItem::Texture_UAV(1, more(pictures.MoreKnown[which], m_NotKnown[which])));
		return desc;
	};
	const auto from = [&](nvrhi::BindingSetDesc desc, size_t which)
	{
		desc.addItem(BindingSetItem::Texture_SRV(11, pictures.Known[which]));
		desc.addItem(BindingSetItem::Texture_SRV(12, more(pictures.MoreKnown[which], m_NotKnown[which])));
		return desc;
	};
	const nvrhi::BindingSetDesc tracing = SceneResources(rays, seen, sizeof(push))
											  .addItem(BindingSetItem::StructuredBuffer_SRV(5, lamps.Lights))
											  .addItem(BindingSetItem::StructuredBuffer_SRV(6, lamps.Clusters))
											  .addItem(BindingSetItem::StructuredBuffer_SRV(7, lamps.ClusterLights))
											  .addItem(BindingSetItem::StructuredBuffer_SRV(8, rays.m_Radii.Get()));
	const nvrhi::BindingSetDesc cleaning = nvrhi::BindingSetDesc()
											   .addItem(BindingSetItem::ConstantBuffer(0, seen.Frame))
											   .addItem(BindingSetItem::PushConstants(1, sizeof(push)))
											   .addItem(BindingSetItem::Texture_SRV(9, seen.Normals))
											   .addItem(BindingSetItem::Texture_SRV(10, seen.Distances));
	m_FirstShadows.UseTextures(seen.Assets->Textures());
	m_FirstShadows.Run(commands, rays.m_First.Get(m_FirstShadows, into(tracing, 0)), push, groupsX, groupsY);
	m_MoreShadows.UseTextures(seen.Assets->Textures());
	m_MoreShadows.Run(commands, rays.m_More.Get(m_MoreShadows, into(from(tracing, 0), 1)), push, groupsX, groupsY);
	m_CleanShadows.Run(commands, rays.m_Clean.Get(m_CleanShadows, into(from(cleaning, 1), 0)), push, groupsX, groupsY);
	push.Round = 1;
	m_FinishShadows.Run(commands,
		rays.m_Finish.Get(
			m_FinishShadows, from(cleaning, 0)
								 .addItem(BindingSetItem::Texture_UAV(2, pictures.Shadows))
								 .addItem(BindingSetItem::Texture_UAV(3, more(pictures.MoreShadows, m_NotWritten)))),
		push, groupsX, groupsY);
}

void RayTracer::BeginMirrors(nvrhi::ICommandList* commands, ViewRays& rays)
{
	commands->clearTextureFloat(rays.m_Pictures.Mirrored, nvrhi::AllSubresources, nvrhi::Color(0));
}

void RayTracer::TraceMirrors(
	nvrhi::ICommandList* commands, ViewRays& rays, const Seen& seen, const Around& around, nvrhi::IFramebuffer* light)
{
	const ViewRays::Shading& pictures = rays.m_Pictures;
	const Bounds eye{around.Eye, around.Eye};
	CollectLights(*around.Scene, around.Suns, {&eye, 1}, rays.m_LightData);
	rays.m_Lights.Write(m_Device, commands, rays.m_LightData.data(), rays.m_LightData.size());
	Shaders::RayMirrorPush push{};
	push.HasGround = rays.HasGround ? 1 : 0;
	push.SunCount = static_cast<uint32_t>(around.Suns.size());
	push.LightCount = static_cast<uint32_t>(rays.m_LightData.size());
	push.HasAtmosphere = around.HasAtmosphere ? 1 : 0;
	push.PlacedCount = static_cast<uint32_t>(around.Clouds->Placed().Count());
	const uint32_t groupsX = GroupsOf8(seen.Size.x), groupsY = GroupsOf8(seen.Size.y);
	const auto mirrored = [&](nvrhi::BindingSetDesc desc)
	{
		return desc.addItem(BindingSetItem::Texture_SRV(18, pictures.Mirrored))
			.addItem(BindingSetItem::Texture_SRV(19, pictures.MirrorNormals));
	};
	const BouncedLight::Bound probes = around.Bounces->Resources();
	nvrhi::BindingSetDesc tracing = mirrored(SceneResources(rays, seen, sizeof(push)));
	tracing.addItem(BindingSetItem::StructuredBuffer_SRV(5, rays.m_Lights.Get()))
		.addItem(BindingSetItem::Texture_SRV(6, around.Sky->Picture()))
		.addItem(BindingSetItem::Texture_SRV(7, around.Sky->Diffuse()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(8, probes.Volumes))
		.addItem(BindingSetItem::StructuredBuffer_SRV(12, probes.Places))
		.addItem(BindingSetItem::Texture_SRV(14, probes.Light))
		.addItem(BindingSetItem::Texture_SRV(15, probes.Sight))
		.addItem(BindingSetItem::Texture_SRV(16, around.Sky->Table()))
		.addItem(BindingSetItem::Texture_SRV(17, around.Sky->Reflection()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(20, around.Exposure))
		.addItem(BindingSetItem::Sampler(18, m_Smooth))
		.addItem(BindingSetItem::Texture_UAV(0, pictures.Mirrors[0]));
	around.Air->AddTables(tracing, m_NoShadow);
	around.Clouds->AddShadow(tracing, 3, 25, 29);
	around.Clouds->AddLayer(tracing);
	m_TraceMirrors.UseTextures(seen.Assets->Textures());
	m_TraceMirrors.Run(commands, rays.m_Trace.Get(m_TraceMirrors, tracing), push, groupsX, groupsY);
	for (size_t i = 0; i < 2; i++)
	{
		push.Round = static_cast<uint32_t>(i);
		m_CleanMirrors.Run(commands,
			rays.m_CleanMirrors[i].Get(
				m_CleanMirrors, mirrored(nvrhi::BindingSetDesc()
											 .addItem(BindingSetItem::ConstantBuffer(0, seen.Frame))
											 .addItem(BindingSetItem::PushConstants(1, sizeof(push)))
											 .addItem(BindingSetItem::Texture_SRV(9, seen.Normals))
											 .addItem(BindingSetItem::Texture_SRV(10, seen.Distances)))
									.addItem(BindingSetItem::Texture_SRV(11, pictures.Mirrors[i]))
									.addItem(BindingSetItem::Texture_UAV(0, pictures.Mirrors[1 - i]))),
			push, groupsX, groupsY);
	}
	m_AddMirrors.Run(commands,
		rays.m_Add.Get(m_AddMirrors, nvrhi::BindingSetDesc()
										 .addItem(BindingSetItem::PushConstants(1, sizeof(push)))
										 .addItem(BindingSetItem::Texture_SRV(18, pictures.Mirrored))
										 .addItem(BindingSetItem::Texture_SRV(11, pictures.Mirrors[0]))),
		light, push);
}

} // namespace Engine
