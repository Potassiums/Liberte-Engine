#include "Engine/Render/Passes.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <format>

namespace Engine
{

nvrhi::ShaderHandle MakeShader(nvrhi::IDevice* device, nvrhi::ShaderType stage, const ShaderCode& code)
{
	return device->createShader(
		nvrhi::ShaderDesc().setShaderType(stage).setEntryName(code.Entry).setDebugName(code.Entry), code.Bytes.data(),
		code.Bytes.size());
}

Result<void> ComputePass::Create(nvrhi::IDevice* device, const ShaderCode& code, nvrhi::IBindingLayout* textures)
{
	m_Device = device;
	m_TextureLayout = textures;
	m_Shader = MakeShader(device, nvrhi::ShaderType::Compute, code);
	if (!m_Shader)
		return Error{std::format("the graphics card did not accept the shader {}", code.Entry)};
	return {};
}

nvrhi::BindingSetHandle ComputePass::Bind(const nvrhi::BindingSetDesc& resources)
{
	if (m_Layout)
		return m_Device->createBindingSet(resources, m_Layout);
	nvrhi::BindingLayoutDesc layout;
	layout.setVisibility(nvrhi::ShaderType::Compute);
	for (const nvrhi::BindingSetItem& item : resources.bindings)
	{
		if (item.arrayElement > 0) // One more of the same array, whose elements follow each other.
		{
			layout.bindings.back().size = item.arrayElement + 1;
			continue;
		}
		nvrhi::BindingLayoutItem kind{};
		kind.slot = item.slot;
		kind.type = item.type;
		kind.size = item.type == nvrhi::ResourceType::PushConstants ? static_cast<uint16_t>(item.range.byteSize) : 1;
		layout.addItem(kind);
	}
	m_Layout = m_Device->createBindingLayout(layout);
	const nvrhi::BindingSetHandle set = m_Device->createBindingSet(resources, m_Layout);
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader(m_Shader).addBindingLayout(m_Layout);
	if (m_TextureLayout)
		desc.addBindingLayout(m_TextureLayout);
	m_Pipeline = m_Device->createComputePipeline(desc);
	return set;
}

void ComputePass::Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, const void* push, size_t pushSize,
	uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) const
{
	nvrhi::ComputeState state;
	state.setPipeline(m_Pipeline).addBindingSet(resources);
	if (m_TextureLayout)
		state.addBindingSet(m_Table);
	commands->setComputeState(state);
	if (push)
		commands->setPushConstants(push, pushSize);
	commands->dispatch(groupsX, groupsY, groupsZ);
}

Result<void> ScreenPass::Create(
	nvrhi::IDevice* device, const ShaderCode& vertex, const ShaderCode& pixel, ScreenMix mix)
{
	m_Device = device;
	m_Mix = mix;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, vertex);
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, pixel);
	if (!m_Vertex || !m_Pixel)
		return Error{
			std::format("the graphics card did not accept the shader {}", m_Vertex ? pixel.Entry : vertex.Entry)};
	return {};
}

nvrhi::BindingSetHandle ScreenPass::Bind(const nvrhi::BindingSetDesc& resources)
{
	if (m_Layout)
		return m_Device->createBindingSet(resources, m_Layout);
	nvrhi::BindingSetHandle set;
	nvrhi::utils::CreateBindingSetAndLayout(m_Device, nvrhi::ShaderType::AllGraphics, 0, resources, m_Layout, set);
	return set;
}

void ScreenPass::Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, nvrhi::IFramebuffer* target,
	const void* push, size_t pushSize, uint32_t corners)
{
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	const auto make = [&]
	{
		nvrhi::GraphicsPipelineDesc desc;
		desc.setVertexShader(m_Vertex).setPixelShader(m_Pixel).addBindingLayout(m_Layout);
		desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
		desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None);
		if (m_Mix != ScreenMix::Replaced)
			desc.renderState.blendState.targets[0]
				.enableBlend()
				.setSrcBlend(m_Mix == ScreenMix::Covered ? nvrhi::BlendFactor::SrcAlpha : nvrhi::BlendFactor::One)
				.setDestBlend(m_Mix == ScreenMix::Added     ? nvrhi::BlendFactor::One
							  : m_Mix == ScreenMix::Layered ? nvrhi::BlendFactor::SrcAlpha
															: nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
				.setDestBlendAlpha(nvrhi::BlendFactor::One);
		return m_Device->createGraphicsPipeline(desc, info);
	};
	nvrhi::GraphicsState state;
	state.setPipeline(m_Pipelines.Get(info, make)).setFramebuffer(target).addBindingSet(resources);
	state.viewport.addViewportAndScissorRect(info.getViewport());
	commands->setGraphicsState(state);
	if (push)
		commands->setPushConstants(push, pushSize);
	commands->draw(nvrhi::DrawArguments().setVertexCount(corners));
}

void PassTimer::BeginPicture(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Current = (m_Current + 1) % m_Pictures.size();
	Picture& picture = m_Pictures[m_Current];
	for (size_t i = 0; i < picture.Names.size(); i++)
		if (!device->pollTimerQuery(picture.Queries[i]))
		{
			m_IsCounting = false; // Still being drawn: this one is not measured.
			return;
		}
	if (!picture.Names.empty())
	{
		m_Passes.clear();
		for (size_t i = 0; i < picture.Names.size(); i++)
			m_Passes.push_back({picture.Names[i], device->getTimerQueryTime(picture.Queries[i]) * 1000});
	}
	for (size_t i = 0; i < picture.Names.size(); i++)
		device->resetTimerQuery(picture.Queries[i]);
	picture.Names.clear();
	m_IsCounting = true;
}

void PassTimer::Begin(nvrhi::ICommandList* commands, const char* name)
{
	commands->beginMarker(name);
	if (!m_IsCounting)
		return;
	Picture& picture = m_Pictures[m_Current];
	if (picture.Names.size() == picture.Queries.size())
	{
		nvrhi::TimerQueryHandle query = m_HasRoom ? m_Device->createTimerQuery() : nullptr;
		if (!query) // The card has no more of them. Whatever is drawn goes on without being measured.
		{
			m_HasRoom = m_IsCounting = false;
			return;
		}
		picture.Queries.push_back(std::move(query));
	}
	commands->beginTimerQuery(picture.Queries[picture.Names.size()]);
	picture.Names.push_back(name);
}

void PassTimer::End(nvrhi::ICommandList* commands)
{
	if (m_IsCounting)
	{
		const Picture& picture = m_Pictures[m_Current];
		commands->endTimerQuery(picture.Queries[picture.Names.size() - 1]);
	}
	commands->endMarker();
}

bool GrowingBuffer::Reserve(nvrhi::IDevice* device, size_t count)
{
	const bool isNew = !m_Buffer || count > m_Capacity;
	if (isNew)
	{
		m_Capacity = std::max<size_t>({count, m_Capacity * 2, 64});
		m_Buffer = device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(m_Capacity * m_ElementSize)
				.setStructStride(m_ElementSize)
				.setDebugName(m_Name)
				.setCanHaveUAVs(m_IsComputed)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	}
	return isNew;
}

bool GrowingBuffer::Write(
	nvrhi::IDevice* device, nvrhi::ICommandList* commands, const void* data, size_t count, size_t more)
{
	const bool isNew = Reserve(device, count + more);
	if (count > 0)
		commands->writeBuffer(m_Buffer, data, count * m_ElementSize);
	return isNew;
}

} // namespace Engine
