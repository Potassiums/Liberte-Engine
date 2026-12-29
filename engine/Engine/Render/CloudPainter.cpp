#include "Engine/Render/CloudPainter.h"

#include "Engine/Core/Hash.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>

#include "Shaders/CloudMapsCoarseMain.h"
#include "Shaders/CloudMapsCountMain.h"
#include "Shaders/CloudMapsLightMain.h"
#include "Shaders/CloudMapsMapMain.h"
#include "Shaders/CloudMapsShadowMain.h"
#include "Shaders/CloudMapsShapesMain.h"
#include "Shaders/CloudMapsSumMain.h"
#include "Shaders/CloudViewCubeMain.h"
#include "Shaders/CloudViewLayAmongPixel.h"
#include "Shaders/CloudViewLayPixel.h"
#include "Shaders/CloudViewSeeAmongMain.h"
#include "Shaders/CloudViewSeeApartMain.h"
#include "Shaders/CloudViewSeeMain.h"
#include "Shaders/CloudViewSeePlacedMain.h"
#include "Shaders/FinishScreenMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static constexpr uint32_t s_MapSize = 1024, s_ShapesSize = 128, s_ShapesMips = 6, s_ShadowSize = 1024;

static uint32_t GroupsOf4(uint32_t texels)
{
	return (texels + 3) / 4;
}

bool CloudPainter::Pictures::Make(nvrhi::IDevice* device, uvec2 size, uint32_t pixelsWide)
{
	const uvec2 rays = glm::max((size + pixelsWide - 1u) / pixelsWide, uvec2(1));
	if (Seen && PixelsWide == pixelsWide && Seen->getDesc().width == rays.x && Seen->getDesc().height == rays.y)
		return true;
	*this = {};
	PixelsWide = pixelsWide;
	const auto make = [&](const char* name, Format format)
	{
		return device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(rays.x)
				.setHeight(rays.y)
				.setFormat(format)
				.setIsUAV(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	Seen = make("CloudsSeen", Format::RGBA16_FLOAT);
	Reaches = make("CloudReaches", Format::RGBA32_FLOAT);
	if (Seen && Reaches)
		return true;
	*this = {}; // One without the other would count as both the next time.
	return false;
}

Result<void> CloudPainter::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_Count.Create(device, {"CountMain", s_CloudMapsCountMain}),
			 m_Sum.Create(device, {"SumMain", s_CloudMapsSumMain}),
			 m_MakeMap.Create(device, {"MapMain", s_CloudMapsMapMain}),
			 m_MakeShapes.Create(device, {"ShapesMain", s_CloudMapsShapesMain}),
			 m_MakeCoarse.Create(device, {"CoarseMain", s_CloudMapsCoarseMain}),
			 m_MakeLight.Create(device, {"LightMain", s_CloudMapsLightMain}),
			 m_MakeShadow.Create(device, {"ShadowMain", s_CloudMapsShadowMain}),
			 m_MakeCube.Create(device, {"CubeMain", s_CloudViewCubeMain}),
			 m_See.Create(device, {"SeeMain", s_CloudViewSeeMain}),
			 m_SeeApart.Create(device, {"SeeApartMain", s_CloudViewSeeApartMain}),
			 m_SeeAmong.Create(device, {"SeeAmongMain", s_CloudViewSeeAmongMain}),
			 m_SeePlaced.Create(device, {"SeePlacedMain", s_CloudViewSeePlacedMain}),
			 m_Lay.Create(
				 device, {"ScreenMain", s_FinishScreenMain}, {"LayPixel", s_CloudViewLayPixel}, ScreenMix::Layered),
			 m_LayAmong.Create(device, {"ScreenMain", s_FinishScreenMain}, {"LayAmongPixel", s_CloudViewLayAmongPixel},
				 ScreenMix::Layered),
			 m_Placed.Create(device),
		 })
		if (!created)
			return created;
	const auto wrap = nvrhi::SamplerAddressMode::Repeat, clamp = nvrhi::SamplerAddressMode::Clamp;
	m_Wrap = device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(wrap));
	m_WrapAcross = device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(wrap).setAddressV(clamp));
	const auto constants = [&](const char* name, size_t size)
	{
		return device->createBuffer(nvrhi::BufferDesc()
				.setDebugName(name)
				.setByteSize(size)
				.setIsConstantBuffer(true)
				.enableAutomaticStateTracking(ResourceStates::ConstantBuffer));
	};
	m_Sky = constants("CloudSky", sizeof(Shaders::CloudSky));
	m_CalmSky = constants("CalmCloudSky", sizeof(Shaders::CloudSky));
	m_ShadowBuffer = constants("CloudShadow", sizeof(Shaders::CloudShadow));
	m_NoPicture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoAir")
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	m_NoPictures = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoClouds")
			.setDimension(nvrhi::TextureDimension::Texture2DArray)
			.setArraySize(Shaders::CloudLayers)
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	m_NoVolume = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoCloudVolume")
			.setDimension(nvrhi::TextureDimension::Texture3D)
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	if (!m_Sky || !m_CalmSky || !m_ShadowBuffer || !m_NoPicture || !m_NoPictures || !m_NoVolume)
		return Error{"the graphics card has no memory for clouds"};
	return {};
}

// The tables of all layers lie one above the other.
static uvec3 TableSize()
{
	const uvec3 one = Shaders::CloudLightSize;
	return {one.x, one.y * Shaders::CloudLayers, one.z};
}

static nvrhi::TextureDesc OutputOf(const char* name, Format format)
{
	return nvrhi::TextureDesc().setDebugName(name).setFormat(format).setIsUAV(true).enableAutomaticStateTracking(
		ResourceStates::ShaderResource);
}

static nvrhi::TextureDesc VolumeOf(const char* name, uvec3 size, Format format)
{
	return OutputOf(name, format)
		.setDimension(nvrhi::TextureDimension::Texture3D)
		.setWidth(size.x)
		.setHeight(size.y)
		.setDepth(size.z);
}

bool CloudPainter::MakeShapes(nvrhi::ICommandList* commands)
{
	if (m_Shapes)
		return true;
	m_Shapes = m_Device->createTexture(
		VolumeOf("CloudShapes", uvec3(s_ShapesSize), Format::RGBA8_UNORM).setMipLevels(s_ShapesMips));
	if (!m_Shapes)
		return false;
	for (uint32_t mip = 0; mip < s_ShapesMips; mip++)
	{
		const uint32_t groups = GroupsOf4(s_ShapesSize >> mip);
		m_MakeShapes.Run(commands,
			m_MakeShapes.Bind(nvrhi::BindingSetDesc().addItem(
				BindingSetItem::Texture_UAV(1, m_Shapes, Format::UNKNOWN, nvrhi::TextureSubresourceSet(mip, 1, 0, 1)))),
			groups, groups, groups);
	}
	return true;
}

bool CloudPainter::MakeMaps(nvrhi::ICommandList* commands)
{
	if (m_Light)
		return true;
	if (!MakeShapes(commands))
		return false;
	const auto pictures = [&](const char* name, uint32_t size, Format format)
	{
		return m_Device->createTexture(OutputOf(name, format)
				.setDimension(nvrhi::TextureDimension::Texture2DArray)
				.setArraySize(Shaders::CloudLayers)
				.setWidth(size)
				.setHeight(size));
	};
	const uvec3 light = TableSize();
	m_Maps = pictures("CloudMaps", s_MapSize, Format::RGBA16_FLOAT);
	m_Coarse = m_Device->createTexture(VolumeOf("CloudsCoarse", light, Format::R8_UNORM));
	m_Light = m_Device->createTexture(VolumeOf("CloudLight", light, Format::RGBA16_FLOAT));
	m_Shadows = pictures("CloudShadows", s_ShadowSize, Format::R8_UNORM);
	m_Bins = m_Device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("CloudBins")
			.setByteSize(sizeof(uint32_t) * Shaders::CloudBins * 2)
			.setStructStride(sizeof(uint32_t))
			.setCanHaveUAVs(true)
			.enableAutomaticStateTracking(ResourceStates::UnorderedAccess));
	if (!m_Maps || !m_Coarse || !m_Light || !m_Shadows || !m_Bins)
	{
		m_Light = m_Shadows = nullptr;
		return false;
	}
	return true;
}

void CloudPainter::SpreadOut(nvrhi::ICommandList* commands, uint32_t layer)
{
	const Shaders::CloudPush push{layer};
	const auto constants = BindingSetItem::ConstantBuffer(0, m_CalmSky),
			   pushed = BindingSetItem::PushConstants(1, sizeof(push)),
			   bins = BindingSetItem::StructuredBuffer_UAV(5, m_Bins), map = BindingSetItem::Texture_UAV(0, m_Maps);
	const uint32_t groups = GroupsOf8(s_MapSize);
	commands->clearBufferUInt(m_Bins, 0);
	m_Count.Run(commands,
		m_CountSet.Get(m_Count, nvrhi::BindingSetDesc().addItem(constants).addItem(pushed).addItem(map).addItem(bins)),
		push, groups, groups);
	m_Sum.Run(commands, m_SumSet.Get(m_Sum, nvrhi::BindingSetDesc().addItem(bins)), 1);
	m_MakeMap.Run(commands,
		m_MapSet.Get(m_MakeMap, nvrhi::BindingSetDesc().addItem(constants).addItem(pushed).addItem(map).addItem(bins)),
		push, groups, groups);
}

// Clouds move all the time, but hardly anything changes for the light from one picture to the next. So what is large to
// make is made for clouds that move, rise and are lit in small steps, which are the same for the same moment.
static Shaders::CloudSky Calm(Shaders::CloudSky clouds)
{
	const auto stepwise = [](float value, float step) { return std::round(value / step) * step; };
	for (Shaders::CloudLayer& layer : clouds.Layers)
	{
		layer.Drift = stepwise(layer.Drift, 16);
		layer.Risen = stepwise(layer.Risen, 16);
	}
	clouds.ToLight = glm::normalize(vec3(
		stepwise(clouds.ToLight.x, 0.002f), stepwise(clouds.ToLight.y, 0.002f), stepwise(clouds.ToLight.z, 0.002f)));
	return clouds;
}

// Several views can be drawn at once, and not each of them looks at what was written for it. So the buffer is made
// ready to be read right away: two writes in a row would not wait for each other.
template <class T>
static void Write(nvrhi::ICommandList* commands, nvrhi::IBuffer* buffer, const T& value)
{
	commands->writeBuffer(buffer, &value, sizeof(value));
	commands->setBufferState(buffer, ResourceStates::ConstantBuffer);
	commands->commitBarriers();
}

static bool AreSame(const Shaders::CloudSky& a, const Shaders::CloudSky& b)
{
	return std::memcmp(&a, &b, sizeof(a)) == 0;
}

void CloudPainter::Update(
	nvrhi::ICommandList* commands, const Shaders::CloudSky& sky, const RenderScene& scene, vec3 eye)
{
	Shaders::CloudSky now = sky;
	m_HasAny = std::ranges::any_of(now.Layers, [](const Shaders::CloudLayer& layer) { return layer.Cover > 0; }) &&
			   MakeMaps(commands);
	if (!m_HasAny)
		std::ranges::fill(now.Layers, Shaders::CloudLayer{});
	if (!m_IsWritten || !AreSame(now, m_Now))
		Write(commands, m_Sky, now);
	m_IsWritten = true;
	m_Now = now;
	UpdateSky(commands);
	m_Placed.Gather(scene, eye);
	if (m_Placed.HasAny())
		m_Placed.Update(
			commands, now, {MakeShapes(commands) ? m_Shapes : nullptr, m_Shadows ? m_Shadows : m_NoPictures, m_Wrap});
}

void CloudPainter::UpdateSky(nvrhi::ICommandList* commands)
{
	const Shaders::CloudSky calm = m_HasAny ? Calm(m_Now) : Shaders::CloudSky{};
	if (AreSame(calm, m_Calm))
		return;
	// The wind only moves the whole, and how bright the light is does not matter for how far it gets.
	Shaders::CloudSky shape = m_Calm;
	for (uint32_t i = 0; i < Shaders::CloudLayers; i++)
		shape.Layers[i].Drift = calm.Layers[i].Drift;
	shape.Light = calm.Light;
	shape.FromSky = calm.FromSky;
	shape.FromGround = calm.FromGround;
	m_Calm = calm;
	m_Version++;
	if (!m_HasAny)
		return;
	Write(commands, m_CalmSky, calm);
	if (AreSame(shape, calm))
		return;
	for (uint32_t i = 0; i < Shaders::CloudLayers; i++)
	{
		const uvec2 as(calm.Layers[i].Pattern, calm.Layers[i].Cells);
		if (calm.Layers[i].Cover <= 0 || m_SpreadAs[i] == as)
			continue;
		SpreadOut(commands, i);
		m_SpreadAs[i] = as;
	}
	const uvec3 groups = (TableSize() + 3u) / 4u;
	const auto constants = BindingSetItem::ConstantBuffer(0, m_CalmSky);
	m_MakeCoarse.Run(commands,
		m_CoarseSet.Get(m_MakeCoarse, nvrhi::BindingSetDesc()
										  .addItem(constants)
										  .addItem(BindingSetItem::Texture_SRV(0, m_Maps))
										  .addItem(BindingSetItem::Texture_SRV(1, m_Shapes))
										  .addItem(BindingSetItem::Sampler(0, m_Wrap))
										  .addItem(BindingSetItem::Texture_UAV(2, m_Coarse))),
		groups.x, groups.y, groups.z);
	m_MakeLight.Run(commands,
		m_LightSet.Get(m_MakeLight, nvrhi::BindingSetDesc()
										.addItem(constants)
										.addItem(BindingSetItem::Texture_SRV(2, m_Coarse))
										.addItem(BindingSetItem::Sampler(1, m_WrapAcross))
										.addItem(BindingSetItem::Texture_UAV(3, m_Light))),
		groups.x, groups.y, groups.z);
	m_MakeShadow.Run(commands,
		m_ShadowSet.Get(m_MakeShadow, nvrhi::BindingSetDesc()
										  .addItem(constants)
										  .addItem(BindingSetItem::Texture_SRV(0, m_Maps))
										  .addItem(BindingSetItem::Texture_SRV(1, m_Shapes))
										  .addItem(BindingSetItem::Sampler(0, m_Wrap))
										  .addItem(BindingSetItem::Texture_UAV(4, m_Shadows))),
		GroupsOf8(s_ShadowSize), GroupsOf8(s_ShadowSize), Shaders::CloudLayers);
}

uint64_t CloudPainter::Hash() const
{
	Shaders::CloudSky far = m_Calm;
	for (Shaders::CloudLayer& layer : far.Layers)
		layer.Drift = std::round(layer.Drift / 64) * 64;
	return HashBytes(std::as_bytes(std::span(&far, 1)));
}

void CloudPainter::ShareShadow(nvrhi::ICommandList* commands, int sun, bool castsShadows)
{
	Shaders::CloudShadow shadow{};
	shadow.Sun = m_HasAny || m_Placed.HasAny() ? sun : -1;
	if (castsShadows)
		m_Placed.AddToShadow(shadow);
	if (m_HasAny && shadow.Sun >= 0)
	{
		shadow.Along = m_Now.Along;
		for (uint32_t i = 0; i < Shaders::CloudLayers; i++)
			if (const Shaders::CloudLayer& layer = m_Now.Layers[i]; layer.Cover > 0)
				shadow.Layers[i] = {layer.Drift, layer.Period, layer.Bottom, layer.Bottom + layer.Thickness};
	}
	if (m_Shared && std::memcmp(&*m_Shared, &shadow, sizeof(shadow)) == 0)
		return;
	m_Shared = shadow;
	Write(commands, m_ShadowBuffer, shadow);
}

void CloudPainter::AddShadow(nvrhi::BindingSetDesc& desc, uint32_t constants, uint32_t picture, uint32_t placed) const
{
	desc.addItem(BindingSetItem::ConstantBuffer(constants, m_ShadowBuffer))
		.addItem(BindingSetItem::Texture_SRV(picture, m_Shadows ? m_Shadows : m_NoPictures));
	m_Placed.AddShadow(desc, placed);
}

void CloudPainter::AddLayer(nvrhi::BindingSetDesc& desc) const
{
	desc.addItem(BindingSetItem::ConstantBuffer(4, m_Sky))
		.addItem(BindingSetItem::Texture_SRV(26, m_Light ? m_Maps : m_NoPictures))
		.addItem(BindingSetItem::Texture_SRV(27, m_Shapes ? m_Shapes : m_NoVolume))
		.addItem(BindingSetItem::Texture_SRV(28, m_Light ? m_Light : m_NoVolume))
		.addItem(BindingSetItem::Sampler(22, m_WrapAcross));
	m_Placed.AddShapes(desc, 32, 33);
}

void CloudPainter::AddSeen(nvrhi::BindingSetDesc& desc, const Pictures* pictures) const
{
	desc.addItem(BindingSetItem::Texture_SRV(46, pictures ? pictures->Seen : m_NoPicture))
		.addItem(BindingSetItem::Texture_SRV(47, pictures ? pictures->Reaches : m_NoPicture));
}

nvrhi::BindingSetDesc CloudPainter::Look(nvrhi::IBuffer* sky) const
{
	return nvrhi::BindingSetDesc()
		.addItem(BindingSetItem::ConstantBuffer(2, sky))
		.addItem(BindingSetItem::Texture_SRV(0, m_Light ? m_Maps : m_NoPictures))
		.addItem(BindingSetItem::Texture_SRV(1, m_Shapes ? m_Shapes : m_NoVolume))
		.addItem(BindingSetItem::Texture_SRV(2, m_Light ? m_Light : m_NoVolume))
		.addItem(BindingSetItem::Texture_SRV(9, m_Shadows ? m_Shadows : m_NoPictures))
		.addItem(BindingSetItem::Sampler(0, m_Wrap))
		.addItem(BindingSetItem::Sampler(1, m_WrapAcross));
}

void CloudPainter::LayOverCube(nvrhi::ICommandList* commands, const AtmosphereMaps& air, nvrhi::ITexture* cube)
{
	if (!m_HasAny)
		return;
	nvrhi::BindingSetDesc seeing = Look(m_CalmSky);
	seeing.addItem(BindingSetItem::Texture_UAV(
		2, cube, Format::UNKNOWN, nvrhi::TextureSubresourceSet(0, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray));
	air.AddForClouds(seeing, m_NoPicture);
	const uint32_t groups = GroupsOf8(cube->getDesc().width);
	m_MakeCube.Run(commands, m_CubeSet.Get(m_MakeCube, seeing), groups, groups);
}

std::optional<uint32_t> CloudPainter::NearestFrom(float height) const
{
	static_assert(Shaders::CloudLayers == 2);
	const auto& layers = m_Now.Layers;
	for (uint32_t i = 0; i < 2; i++)
		if (layers[1 - i].Cover <= 0)
			return i;
	const uint32_t lower = layers[0].Bottom <= layers[1].Bottom ? 0 : 1, upper = 1 - lower;
	if (layers[lower].Bottom + layers[lower].Thickness > layers[upper].Bottom)
		return std::nullopt;
	return height < layers[upper].Bottom ? lower : upper;
}

bool CloudPainter::LookForPlaced(const Shaders::FrameConstants& frame)
{
	m_Tiles = m_Placed.TilesOf(frame);
	return !m_Tiles.empty();
}

void CloudPainter::Draw(nvrhi::ICommandList* commands, Pictures& pictures, const View& view, const AtmosphereMaps& air,
	nvrhi::IFramebuffer* light)
{
	const bool hasPlaced = !m_Tiles.empty(), hasSky = m_HasAny && view.HasSky;
	if ((!hasPlaced && !hasSky) || !pictures.Seen || !pictures.Reaches)
		return;
	const std::optional<uint32_t> nearest = hasPlaced ? std::nullopt : NearestFrom(view.EyeHeight);
	const Shaders::CloudViewPush push{pictures.PixelsWide, nearest.value_or(0), view.HasAir ? 1u : 0u, 0};
	nvrhi::BindingSetDesc seeing = Look(m_Sky);
	seeing.addItem(BindingSetItem::ConstantBuffer(0, view.Frame))
		.addItem(BindingSetItem::PushConstants(3, sizeof(push)))
		.addItem(BindingSetItem::Texture_SRV(5, view.Distances))
		.addItem(BindingSetItem::Texture_UAV(0, pictures.Seen))
		.addItem(BindingSetItem::Texture_UAV(1, pictures.Reaches));
	air.AddForClouds(seeing, m_NoPicture);
	ComputePass* see = nearest ? &m_SeeApart : &m_See;
	CachedBindings* seeSet = nearest ? &pictures.SeeApartSet : &pictures.SeeSet;
	if (hasPlaced)
	{
		see = hasSky ? &m_SeeAmong : &m_SeePlaced;
		seeSet = hasSky ? &pictures.SeeAmongSet : &pictures.SeePlacedSet;
		m_TileBuffer.Write(m_Device, commands, m_Tiles.data(), m_Tiles.size());
		m_Placed.AddForView(seeing);
		seeing.addItem(BindingSetItem::StructuredBuffer_SRV(14, m_TileBuffer.Get()))
			.addItem(BindingSetItem::Texture_SRV(15, view.SkyDiffuse));
	}
	const nvrhi::TextureDesc& rays = pictures.Seen->getDesc();
	see->Run(commands, seeSet->Get(*see, seeing), push, GroupsOf8(rays.width), GroupsOf8(rays.height));
	ScreenPass& lay = hasPlaced ? m_LayAmong : m_Lay;
	CachedBindings& laySet = hasPlaced ? pictures.LayAmongSet : pictures.LaySet;
	lay.Run(commands,
		laySet.Get(lay, nvrhi::BindingSetDesc()
							.addItem(BindingSetItem::ConstantBuffer(0, view.Frame))
							.addItem(BindingSetItem::ConstantBuffer(2, m_Sky))
							.addItem(BindingSetItem::PushConstants(3, sizeof(push)))
							.addItem(BindingSetItem::Texture_SRV(5, view.Distances))
							.addItem(BindingSetItem::StructuredBuffer_SRV(6, view.Exposure))
							.addItem(BindingSetItem::Texture_SRV(7, pictures.Seen))
							.addItem(BindingSetItem::Texture_SRV(8, pictures.Reaches))),
		light, push);
}

} // namespace Engine
