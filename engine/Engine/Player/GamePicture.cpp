#include "Engine/Player/GamePicture.h"

#include "Engine/Core/Log.h"
#include "Engine/Interface/InterfaceLayout.h"

#include <format>
#include <limits>
#include <utility>

namespace Engine
{

GamePicture::GamePicture(SceneRenderer& renderer)
	: m_Renderer(renderer),
	  m_Buffers(renderer.MakeBuffers())
{
}

void GamePicture::Draw(
	nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, Simulation& game, float seconds, double share)
{
	// The picture of a scene that has just begun is not to come slowly out of the brightness of the one before. How
	// bright a scene is only shows once it was drawn.
	constexpr int fresh = 3;
	if (std::exchange(m_SceneNumber, game.Scripts().ScenesBegun()) != game.Scripts().ScenesBegun())
		m_FreshPictures = 0;
	if (m_FreshPictures < fresh)
	{
		m_FreshPictures++;
		seconds = std::numeric_limits<float>::infinity();
	}
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	commands->clearTextureFloat(
		target->getDesc().colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
	const InterfaceLayout over = game.Interface().LayOutFor(vec2(info.width, info.height));
	const World& world = game.Content();
	const Entity camera = FindCamera(world);
	if (camera == Entity::None)
	{
		if (!std::exchange(m_HasWarned, true))
			Log::Warning("Game", "There is no Camera in {}, so only its interface is shown", game.Scripts().Scene());
		m_Renderer.DrawInterfaces(commands, target, {&over, 1});
		return;
	}
	GatherScene(world, m_Renderer.Animations(), m_Scene);
	RenderView view{.Eye = CameraOf(world, camera, m_Renderer.Animations()),
		.Seconds = seconds,
		.Clock = game.Seconds(),
		.WindWay = game.WindWay(),
		.Graphics = game.Graphics(),
		.Interface = &over};
	m_Steps.Place(m_Scene, view,
		{.World = world.Number(),
			.Step = game.StepCount(),
			.StepSeconds = game.StepSeconds(),
			.Share = share,
			.Eye = camera});
	m_Renderer.Render(commands, target, m_Scene, view, *m_Buffers);
}

Result<Image> GamePicture::Take(GraphicsDevice& card, Simulation& game, uvec2 size, double share)
{
	nvrhi::IDevice* const device = card.Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("GamePicture")
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	if (!texture)
		return Error{
			std::format("the graphics card does not have enough memory for an image of {} x {}", size.x, size.y)};
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	m_SceneNumber = ~0ull;
	constexpr int Most = 1000;
	for (int i = 0; i < 3 || (m_Renderer.Statistics().HasUnsettledLight && i < Most); i++)
	{
		m_FreshPictures = 0; // Each is to be the one that is right at once.
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		Draw(commands, target, game, 0, share);
		commands->close();
		device->executeCommandList(commands);
		if (i % SceneRenderer::s_PicturesAhead == SceneRenderer::s_PicturesAhead - 1)
		{
			device->waitForIdle();
			device->runGarbageCollection();
		}
	}
	return card.ReadBack(texture);
}

} // namespace Engine
