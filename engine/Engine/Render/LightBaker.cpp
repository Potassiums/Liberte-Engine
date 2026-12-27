#include "Engine/Render/LightBaker.h"

#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"

#include <cmath>
#include <cstring>
#include <format>

namespace Engine
{

Result<std::unique_ptr<LightBaker>> LightBaker::Begin(
	GraphicsDevice& device, SceneRenderer& renderer, const World& world, EntityId volume)
{
	if (!renderer.CanTraceRays())
		return Error{
			std::format("light can only be baked with a graphics card that traces rays, and {} does not. Bake it "
						"on another computer: what is baked is shown on every card",
				device.Adapter().Name)};
	if (const Entity box = world.Find(volume); !std::isfinite(glm::determinant(WorldMatrix(world, box))))
		return Error{
			std::format("\"{}\" is too far away or too large to be computed: look at its Transform and at those "
						"above it",
				world.NameOf(box))};
	return std::unique_ptr<LightBaker>(new LightBaker(device, renderer, world, volume));
}

LightBaker::LightBaker(GraphicsDevice& device, SceneRenderer& renderer, const World& world, EntityId volume)
	: m_Device(device),
	  m_Renderer(renderer),
	  m_World(world.Copy()),
	  m_Buffers(renderer.MakeBuffers())
{
	// Of a terrain the world has only the name of its ground, which may be shaped while this goes on.
	m_World->Each<Terrain>([&](Entity, Terrain& terrain) { terrain.Dug = GroundOf(terrain, renderer.AssetSource()); });
	m_Scene = GatherScene(*m_World, renderer.Animations());
	m_Bake.Volume = volume;
	nvrhi::IDevice* card = device.Nvrhi();
	// Nothing is drawn, but a picture belongs to something that it could be drawn on.
	m_Picture = card->createTexture(nvrhi::TextureDesc()
			.setDebugName("LightBaker")
			.setWidth(16)
			.setHeight(16)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	m_Target = card->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_Picture));
	m_Done = card->createEventQuery();
}

Result<bool> LightBaker::Step()
{
	nvrhi::IDevice* card = m_Device.Nvrhi();
	if (m_IsWaiting && !card->pollEventQuery(m_Done))
		return false;
	if (m_IsWaiting)
	{
		card->resetEventQuery(m_Done);
		card->runGarbageCollection(); // Nobody else does so while no picture is drawn.
	}
	m_IsWaiting = false;
	if (m_Bake.Result)
	{
		const size_t bytes = m_Bake.Result->getDesc().byteSize;
		m_Light.Count = m_Bake.Count;
		m_Light.Spacing = m_Bake.Spacing;
		m_Light.Words.resize(bytes / sizeof(uint32_t));
		const void* words = card->mapBuffer(m_Bake.Result, nvrhi::CpuAccessMode::Read);
		if (!words)
			return Error{"the baked light could not be read back from the graphics card"};
		std::memcpy(m_Light.Words.data(), words, bytes);
		card->unmapBuffer(m_Bake.Result);
		return true;
	}
	const nvrhi::CommandListHandle commands = card->createCommandList();
	commands->open();
	m_Renderer.Render(commands, m_Target, m_Scene, {.Dither = false, .Bake = &m_Bake}, *m_Buffers);
	commands->close();
	card->executeCommandList(commands);
	if (m_Bake.HasNoRoom)
		return Error{
			std::format("the scene has too many boxes with light that bounces, or too large ones: there may be "
						"{} of them with {} probes together",
				uint32_t(Shaders::MostProbeVolumes), s_MostProbes)};
	card->setEventQuery(m_Done, nvrhi::CommandQueue::Graphics);
	m_IsWaiting = true;
	return false;
}

} // namespace Engine
