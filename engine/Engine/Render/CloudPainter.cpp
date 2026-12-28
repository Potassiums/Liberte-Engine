#include "Engine/Render/CloudPainter.h"

#include "Engine/Core/Hash.h"

#include <cmath>
#include <cstring>
#include <span>

#include "Shaders/CloudMapsCoarseMain.h"
#include "Shaders/CloudMapsLightMain.h"
#include "Shaders/CloudMapsMapMain.h"
#include "Shaders/CloudMapsShadowMain.h"
#include "Shaders/CloudMapsShapesMain.h"
#include "Shaders/CloudViewCubeMain.h"
#include "Shaders/CloudViewLayPixel.h"
#include "Shaders/CloudViewSeeMain.h"
#include "Shaders/FinishScreenMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static constexpr uint32_t s_MapSize = 512, s_ShapesSize = 128, s_ShapesMips = 6, s_ShadowSize = 1024;

static uint32_t GroupsOf4(uint32_t texels)
{
	return (texels + 3) / 4;
}

bool CloudPainter::Pictures::Make(nvrhi::IDevice* device, uvec2 size)
{
	const uvec2 half = glm::max((size + 1u) / 2u, uvec2(1));
	if (Seen && Seen->getDesc().width == half.x && Seen->getDesc().height == half.y)
		return true;
	*this = {};
	const auto make = [&](const char* name, Format format)
	{
		return device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(half.x)
				.setHeight(half.y)
				.setFormat(format)
				.setIsUAV(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	Seen = make("CloudsSeen", Format::RGBA16_FLOAT);
	Reaches = make("CloudReaches", Format::R32_FLOAT);
	return Seen && Reaches;
}

Result<void> CloudPainter::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_MakeMap.Create(device, {"MapMain", s_CloudMapsMapMain}),
			 m_MakeShapes.Create(device, {"ShapesMain", s_CloudMapsShapesMain}),
			 m_MakeCoarse.Create(device, {"CoarseMain", s_CloudMapsCoarseMain}),
			 m_MakeLight.Create(device, {"LightMain", s_CloudMapsLightMain}),
			 m_MakeShadow.Create(device, {"ShadowMain", s_CloudMapsShadowMain}),
			 m_MakeCube.Create(device, {"CubeMain", s_CloudViewCubeMain}),
			 m_See.Create(device, {"SeeMain", s_CloudViewSeeMain}),
			 m_Lay.Create(
				 device, {"ScreenMain", s_FinishScreenMain}, {"LayPixel", s_CloudViewLayPixel}, ScreenMix::Layered),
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
	m_Layer = constants("CloudLayer", sizeof(Shaders::CloudLayer));
	m_CalmLayer = constants("CalmCloudLayer", sizeof(Shaders::CloudLayer));
	m_ShadowBuffer = constants("CloudShadow", sizeof(Shaders::CloudShadow));
	m_NoPicture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoClouds")
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	m_NoVolume = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoCloudVolume")
			.setDimension(nvrhi::TextureDimension::Texture3D)
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	if (!m_Layer || !m_CalmLayer || !m_ShadowBuffer || !m_NoPicture || !m_NoVolume)
		return Error{"the graphics card has no memory for clouds"};
	return {};
}

bool CloudPainter::MakeMaps(nvrhi::ICommandList* commands)
{
	if (m_Light)
		return true;
	const auto make = [&](const char* name, uvec3 size, Format format, uint32_t mips = 1)
	{
		return m_Device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(size.x)
				.setHeight(size.y)
				.setDepth(size.z)
				.setDimension(size.z > 1 ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D)
				.setFormat(format)
				.setMipLevels(mips)
				.setIsUAV(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	const uvec3 light = Shaders::CloudLightSize;
	m_Map = make("CloudMap", {s_MapSize, s_MapSize, 1}, Format::RGBA16_FLOAT);
	m_Shapes = make("CloudShapes", uvec3(s_ShapesSize), Format::RGBA8_UNORM, s_ShapesMips);
	m_Coarse = make("CloudsCoarse", light, Format::R8_UNORM);
	m_Light = make("CloudLight", light, Format::RGBA16_FLOAT);
	m_Shadow = make("CloudShadows", {s_ShadowSize, s_ShadowSize, 1}, Format::R8_UNORM);
	if (!m_Map || !m_Shapes || !m_Coarse || !m_Light || !m_Shadow)
	{
		m_Light = m_Shadow = nullptr;
		return false;
	}
	m_MakeMap.Run(commands, m_MakeMap.Bind(nvrhi::BindingSetDesc().addItem(BindingSetItem::Texture_UAV(0, m_Map))),
		GroupsOf8(s_MapSize), GroupsOf8(s_MapSize));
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

// Clouds move all the time, but hardly anything changes for the light from one picture to the next. So what is large to
// make is made for clouds that move, rise and are lit in small steps, which are the same for the same moment.
static Shaders::CloudLayer Calm(Shaders::CloudLayer layer)
{
	const auto stepwise = [](float value, float step) { return std::round(value / step) * step; };
	layer.Drift = {stepwise(layer.Drift.x, 16), stepwise(layer.Drift.y, 16)};
	layer.Risen = stepwise(layer.Risen, 16);
	layer.ToLight = glm::normalize(
		vec3(stepwise(layer.ToLight.x, 0.002f), stepwise(layer.ToLight.y, 0.002f), stepwise(layer.ToLight.z, 0.002f)));
	return layer;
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

static bool AreSame(const Shaders::CloudLayer& a, const Shaders::CloudLayer& b)
{
	return std::memcmp(&a, &b, sizeof(a)) == 0;
}

void CloudPainter::Update(nvrhi::ICommandList* commands, const Shaders::CloudLayer& layer)
{
	Shaders::CloudLayer now = layer;
	if (now.Cover <= 0 || !MakeMaps(commands))
		now = {};
	if (!m_IsWritten || !AreSame(now, m_Now))
		Write(commands, m_Layer, now);
	m_IsWritten = true;
	m_Now = now;
	const Shaders::CloudLayer calm = now.Cover > 0 ? Calm(now) : now;
	if (AreSame(calm, m_Calm))
		return;
	// The wind only moves the whole, and how bright the light is does not matter for how far it gets.
	Shaders::CloudLayer shape = m_Calm;
	shape.Drift = calm.Drift;
	shape.Light = calm.Light;
	shape.FromSky = calm.FromSky;
	shape.FromGround = calm.FromGround;
	m_Calm = calm;
	m_Version++;
	if (calm.Cover <= 0)
		return;
	Write(commands, m_CalmLayer, calm);
	if (AreSame(shape, calm))
		return;
	const uvec3 groups = (Shaders::CloudLightSize + 3u) / 4u;
	const auto constants = BindingSetItem::ConstantBuffer(0, m_CalmLayer);
	m_MakeCoarse.Run(commands,
		m_CoarseSet.Get(m_MakeCoarse, nvrhi::BindingSetDesc()
										  .addItem(constants)
										  .addItem(BindingSetItem::Texture_SRV(0, m_Map))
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
										  .addItem(BindingSetItem::Texture_SRV(0, m_Map))
										  .addItem(BindingSetItem::Texture_SRV(1, m_Shapes))
										  .addItem(BindingSetItem::Sampler(0, m_Wrap))
										  .addItem(BindingSetItem::Texture_UAV(4, m_Shadow))),
		GroupsOf8(s_ShadowSize), GroupsOf8(s_ShadowSize));
}

uint64_t CloudPainter::Hash() const
{
	Shaders::CloudLayer far = m_Calm;
	far.Drift = glm::round(far.Drift / 64.0f) * 64.0f;
	return HashBytes(std::as_bytes(std::span(&far, 1)));
}

void CloudPainter::ShareShadow(nvrhi::ICommandList* commands, int sun)
{
	Shaders::CloudShadow shadow{};
	shadow.Sun = m_Now.Cover > 0 ? sun : -1;
	if (shadow.Sun >= 0)
	{
		shadow.Drift = m_Now.Drift;
		shadow.Bottom = m_Now.Bottom;
		shadow.Top = m_Now.Bottom + m_Now.Thickness;
	}
	if (m_Shared && std::memcmp(&*m_Shared, &shadow, sizeof(shadow)) == 0)
		return;
	m_Shared = shadow;
	Write(commands, m_ShadowBuffer, shadow);
}

void CloudPainter::AddShadow(nvrhi::BindingSetDesc& desc, uint32_t constants, uint32_t picture) const
{
	desc.addItem(BindingSetItem::ConstantBuffer(constants, m_ShadowBuffer))
		.addItem(BindingSetItem::Texture_SRV(picture, m_Shadow ? m_Shadow : m_NoPicture));
}

void CloudPainter::AddLayer(nvrhi::BindingSetDesc& desc) const
{
	desc.addItem(BindingSetItem::ConstantBuffer(4, m_Layer))
		.addItem(BindingSetItem::Texture_SRV(26, m_Light ? m_Map : m_NoPicture))
		.addItem(BindingSetItem::Texture_SRV(27, m_Light ? m_Shapes : m_NoVolume))
		.addItem(BindingSetItem::Texture_SRV(28, m_Light ? m_Light : m_NoVolume))
		.addItem(BindingSetItem::Sampler(22, m_WrapAcross));
}

void CloudPainter::LayOverCube(nvrhi::ICommandList* commands, const AtmosphereMaps& air, nvrhi::ITexture* cube)
{
	if (m_Calm.Cover <= 0)
		return;
	nvrhi::BindingSetDesc seeing;
	seeing.addItem(BindingSetItem::ConstantBuffer(2, m_CalmLayer))
		.addItem(BindingSetItem::Texture_SRV(0, m_Map))
		.addItem(BindingSetItem::Texture_SRV(1, m_Shapes))
		.addItem(BindingSetItem::Texture_SRV(2, m_Light))
		.addItem(BindingSetItem::Sampler(0, m_Wrap))
		.addItem(BindingSetItem::Sampler(1, m_WrapAcross))
		.addItem(BindingSetItem::Texture_UAV(2, cube, Format::UNKNOWN, nvrhi::TextureSubresourceSet(0, 1, 0, 6),
			nvrhi::TextureDimension::Texture2DArray));
	air.AddForClouds(seeing);
	const uint32_t groups = GroupsOf8(cube->getDesc().width);
	m_MakeCube.Run(commands, m_CubeSet.Get(m_MakeCube, seeing), groups, groups);
}

void CloudPainter::Draw(nvrhi::ICommandList* commands, Pictures& pictures, const AtmosphereMaps& air,
	nvrhi::IBuffer* frame, nvrhi::ITexture* distances, nvrhi::IBuffer* exposure, nvrhi::IFramebuffer* light)
{
	if (m_Now.Cover <= 0 || !pictures.Seen || !pictures.Reaches)
		return;
	nvrhi::BindingSetDesc seeing;
	seeing.addItem(BindingSetItem::ConstantBuffer(0, frame))
		.addItem(BindingSetItem::ConstantBuffer(2, m_Layer))
		.addItem(BindingSetItem::Texture_SRV(0, m_Map))
		.addItem(BindingSetItem::Texture_SRV(1, m_Shapes))
		.addItem(BindingSetItem::Texture_SRV(2, m_Light))
		.addItem(BindingSetItem::Texture_SRV(5, distances))
		.addItem(BindingSetItem::Sampler(0, m_Wrap))
		.addItem(BindingSetItem::Sampler(1, m_WrapAcross))
		.addItem(BindingSetItem::Texture_UAV(0, pictures.Seen))
		.addItem(BindingSetItem::Texture_UAV(1, pictures.Reaches));
	air.AddForClouds(seeing);
	const nvrhi::TextureDesc& half = pictures.Seen->getDesc();
	m_See.Run(commands, pictures.SeeSet.Get(m_See, seeing), GroupsOf8(half.width), GroupsOf8(half.height));
	m_Lay.Run(commands,
		pictures.LaySet.Get(m_Lay, nvrhi::BindingSetDesc()
									   .addItem(BindingSetItem::ConstantBuffer(0, frame))
									   .addItem(BindingSetItem::ConstantBuffer(2, m_Layer))
									   .addItem(BindingSetItem::Texture_SRV(5, distances))
									   .addItem(BindingSetItem::StructuredBuffer_SRV(6, exposure))
									   .addItem(BindingSetItem::Texture_SRV(7, pictures.Seen))
									   .addItem(BindingSetItem::Texture_SRV(8, pictures.Reaches))),
		light);
}

} // namespace Engine
