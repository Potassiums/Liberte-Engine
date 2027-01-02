#include "Engine/Render/LightShafts.h"

#include "Shaders/FinishScreenMain.h"
#include "Shaders/LightShaftsBlurMain.h"
#include "Shaders/LightShaftsLayPixel.h"
#include "Shaders/LightShaftsSeeMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;

// How much light the air scatters in each metre at a strength of 1.
static constexpr float s_Dust = 0.008f;

bool LightShafts::Pictures::Make(nvrhi::IDevice* device, uvec2 viewSize)
{
	const uvec2 half = (viewSize + 1u) / 2u;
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
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	};
	Seen = make("ShaftsSeen", Format::RGBA16_FLOAT);
	Even = make("ShaftsEven", Format::RGBA16_FLOAT);
	Reaches = make("ShaftReaches", Format::R32_FLOAT);
	if (Seen && Even && Reaches)
		return true;
	*this = {};
	return false;
}

Result<void> LightShafts::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_See.Create(device, {"SeeMain", s_LightShaftsSeeMain}),
			 m_Blur.Create(device, {"BlurMain", s_LightShaftsBlurMain}),
			 m_Lay.Create(
				 device, {"ScreenMain", s_FinishScreenMain}, {"LayPixel", s_LightShaftsLayPixel}, ScreenMix::Added),
		 })
		if (!created)
			return created;
	m_NoPicture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoShafts")
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (!m_NoPicture)
		return Error{"the graphics card has no memory for light shafts"};
	return {};
}

void LightShafts::Add(uint32_t light, float strength, float reach)
{
	if (strength > 0 && m_Lights.size() < MostLights)
		m_Lights.push_back({light, strength * s_Dust, reach, 0});
}

void LightShafts::Draw(nvrhi::ICommandList* commands, Pictures& pictures, const View& view, const AtmosphereMaps& air,
	const CloudPainter& clouds, nvrhi::IFramebuffer* target)
{
	m_LightBuffer.Write(m_Device, commands, m_Lights.data(), m_Lights.size());
	const Shaders::ShaftPush push{static_cast<uint32_t>(m_Lights.size()), view.ShadowsInHaze, view.IsMoon ? 1u : 0u,
		view.Clouds ? view.Clouds->PixelsWide : 0};
	nvrhi::BindingSetDesc seeing;
	seeing.addItem(BindingSetItem::ConstantBuffer(0, view.Frame))
		.addItem(BindingSetItem::PushConstants(3, sizeof(push)))
		.addItem(BindingSetItem::StructuredBuffer_SRV(0, view.Lights))
		.addItem(BindingSetItem::StructuredBuffer_SRV(1, m_LightBuffer.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(2, view.ShadowViews))
		.addItem(BindingSetItem::Texture_SRV(3, view.SunShadows))
		.addItem(BindingSetItem::Texture_SRV(
			4, view.LampShadows, Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2DArray))
		.addItem(BindingSetItem::Texture_SRV(6, view.Distances))
		.addItem(BindingSetItem::Texture_SRV(9, view.Clouds ? view.Clouds->Seen : m_NoPicture))
		.addItem(BindingSetItem::Texture_SRV(10, view.Clouds ? view.Clouds->Reaches : m_NoPicture))
		.addItem(BindingSetItem::Sampler(0, view.Compare))
		.addItem(BindingSetItem::Sampler(2, clouds.Wrap()))
		.addItem(BindingSetItem::Texture_UAV(0, pictures.Seen))
		.addItem(BindingSetItem::Texture_UAV(1, pictures.Reaches));
	clouds.AddShadow(seeing, 2, 5, 14);
	air.AddForShafts(seeing, m_NoPicture);
	const nvrhi::TextureDesc& half = pictures.Seen->getDesc();
	const uint32_t groupsX = GroupsOf8(half.width), groupsY = GroupsOf8(half.height);
	m_See.Run(commands, pictures.SeeSet.Get(m_See, seeing), push, groupsX, groupsY);
	m_Blur.Run(commands,
		pictures.BlurSet.Get(m_Blur, nvrhi::BindingSetDesc()
										 .addItem(BindingSetItem::Texture_SRV(11, pictures.Seen))
										 .addItem(BindingSetItem::Texture_SRV(12, pictures.Reaches))
										 .addItem(BindingSetItem::Texture_UAV(0, pictures.Even))),
		groupsX, groupsY);
	m_Lay.Run(commands,
		pictures.LaySet.Get(m_Lay, nvrhi::BindingSetDesc()
									   .addItem(BindingSetItem::Texture_SRV(6, view.Distances))
									   .addItem(BindingSetItem::Texture_SRV(11, pictures.Even))
									   .addItem(BindingSetItem::Texture_SRV(12, pictures.Reaches))
									   .addItem(BindingSetItem::StructuredBuffer_SRV(13, view.Exposure))),
		target);
}

} // namespace Engine
