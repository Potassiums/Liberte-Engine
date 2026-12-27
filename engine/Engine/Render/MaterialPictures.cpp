#include "Engine/Render/MaterialPictures.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <utility>

#include "Shaders/FinishScreenMain.h"
#include "Shaders/MaterialPictureShrinkMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::ResourceStates;

Result<void> MaterialPictures::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"ScreenMain", s_FinishScreenMain});
	using Item = nvrhi::BindingLayoutItem;
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(Item::PushConstants(0, sizeof(Shaders::NodePicturePush)))
			.addItem(Item::StructuredBuffer_SRV(2))
			.addItem(Item::StructuredBuffer_SRV(24))
			.addItem(Item::Sampler(0).setSize(Shaders::SamplerCount)));
	if (!m_Vertex || !m_Layout)
		return Error{"the pictures of materials could not be prepared"};
	return m_Shrink.Create(device, {"ShrinkMain", s_MaterialPictureShrinkMain});
}

void MaterialPictures::DropWhatChanged(RenderAssets& assets)
{
	// What nobody has asked for since the last change belongs to things that are gone.
	const auto isGone = [](const auto& one) { return !one.second.IsKnown; };
	if (std::ranges::any_of(m_Pictures, isGone))
	{
		m_Device->waitForIdle(); // No picture that is still being drawn may lose a texture.
		for (const auto& [id, picture] : m_Pictures)
			if (!picture.IsKnown && !picture.HasNoRoom)
				for (const uint32_t place : picture.Places)
					assets.FreePlace(place);
		std::erase_if(m_Pictures, isGone);
	}
	std::erase_if(m_Pipelines,
		[&](const auto& pipeline)
		{
			return std::ranges::none_of(
				m_Pictures, [&](const auto& one) { return one.second.ShaderNumber == pipeline.first; });
		});
	for (auto& [id, picture] : m_Pictures)
	{
		picture.IsKnown = false;
		picture.Material = {}; // Its shader may be gone.
	}
}

bool MaterialPictures::Make(Picture& picture, RenderAssets& assets)
{
	nvrhi::FramebufferDesc target;
	for (size_t i = 0; i < picture.Textures.size(); i++)
	{
		constexpr const char* names[] = {"MaterialColor", "MaterialMetalRough", "MaterialGlow"};
		picture.Textures[i] = m_Device->createTexture(nvrhi::TextureDesc()
				.setDebugName(names[i])
				.setWidth(s_Size)
				.setHeight(s_Size)
				.setMipLevels(s_Mips)
				.setFormat(nvrhi::Format::RGBA16_FLOAT)
				.setIsRenderTarget(true)
				.setIsUAV(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		const std::optional<uint32_t> place = assets.TakePlace(picture.Textures[i]);
		if (!place)
		{
			while (i-- > 0)
				assets.FreePlace(picture.Places[i]); // Nothing has looked there yet.
			return false;
		}
		picture.Places[i] = *place;
		target.addColorAttachment(picture.Textures[i]);
	}
	picture.Target = m_Device->createFramebuffer(target);
	return true;
}

void MaterialPictures::Begin(RenderAssets& assets)
{
	if (std::exchange(m_Generation, assets.Generation()) != assets.Generation())
		DropWhatChanged(assets);
}

uint32_t MaterialPictures::Get(AssetId id, const MaterialOnCard& material, RenderAssets& assets)
{
	if (!material.Shader)
		return material.Index;
	const auto [found, isNew] = m_Pictures.try_emplace(id);
	Picture& picture = found->second;
	if (isNew && !Make(picture, assets))
	{
		picture = {};
		picture.HasNoRoom = true;
		if (!assets.IsQuiet)
			Log::Error("Render", "There are too many textures for light to bounce off a material as its shader has it");
	}
	if (picture.HasNoRoom)
		return material.Index;
	if (!picture.IsKnown)
	{
		picture.IsKnown = m_HasNew = true;
		picture.Material = material;
		picture.ShaderNumber = material.Shader->Number;
		picture.Plain =
			assets.AddPlainMaterial(material.Index, picture.Places[0], picture.Places[1], picture.Places[2]);
	}
	return picture.Plain;
}

void MaterialPictures::Shrink(nvrhi::ICommandList* commands, nvrhi::ITexture* texture)
{
	for (uint32_t mip = 1; mip < s_Mips; mip++)
	{
		const nvrhi::TextureSubresourceSet from(mip - 1, 1, 0, 1), to(mip, 1, 0, 1);
		const uint32_t groups = ((s_Size >> mip) + 7) / 8;
		m_Shrink.Run(commands,
			m_Shrink.Bind(nvrhi::BindingSetDesc()
					.addItem(BindingSetItem::Texture_SRV(0, texture, nvrhi::Format::UNKNOWN, from))
					.addItem(BindingSetItem::Texture_UAV(0, texture, nvrhi::Format::UNKNOWN, to))),
			groups, groups);
	}
}

void MaterialPictures::Draw(nvrhi::ICommandList* commands, const RenderAssets& assets)
{
	if (!std::exchange(m_HasNew, false))
		return;
	nvrhi::BindingSetDesc resources;
	resources.addItem(BindingSetItem::PushConstants(0, sizeof(Shaders::NodePicturePush)))
		.addItem(BindingSetItem::StructuredBuffer_SRV(2, assets.Materials()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(24, assets.Shaders().Values()));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		resources.addItem(BindingSetItem::Sampler(0, assets.Samplers()[i]).setArrayElement(i));
	nvrhi::IBindingSet* set = m_Set.Get(m_Device, m_Layout, resources);
	for (auto& [id, picture] : m_Pictures)
	{
		const GraphOnCard* shader = std::exchange(picture.Material.Shader, nullptr);
		if (!shader)
			continue;
		nvrhi::GraphicsPipelineHandle& pipeline = m_Pipelines[shader->Number];
		if (!pipeline)
		{
			nvrhi::GraphicsPipelineDesc desc;
			desc.setVertexShader(m_Vertex).setPixelShader(shader->Stages[static_cast<size_t>(ShaderStage::Look)]);
			desc.addBindingLayout(m_Layout).addBindingLayout(assets.TextureLayout());
			desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
			desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None);
			pipeline = m_Device->createGraphicsPipeline(desc, picture.Target->getFramebufferInfo());
		}
		nvrhi::GraphicsState state;
		state.setPipeline(pipeline).setFramebuffer(picture.Target).addBindingSet(set).addBindingSet(assets.Textures());
		const auto size = static_cast<float>(s_Size);
		state.viewport.addViewportAndScissorRect(nvrhi::Viewport(size, size));
		commands->setGraphicsState(state);
		const Shaders::NodePicturePush push{vec2(0), size, 0, shader->FirstValue, picture.Material.Index, 0, 0};
		commands->setPushConstants(&push, sizeof(push));
		commands->draw(nvrhi::DrawArguments().setVertexCount(3));
		for (const nvrhi::TextureHandle& texture : picture.Textures)
			Shrink(commands, texture);
		// The table, through which rays find them, says nothing of what they have to be like.
		for (const nvrhi::TextureHandle& texture : picture.Textures)
			commands->setTextureState(texture, nvrhi::AllSubresources, ResourceStates::ShaderResource);
	}
	commands->commitBarriers();
}

} // namespace Engine
