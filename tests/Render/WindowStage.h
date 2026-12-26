#pragma once
// The whole of the editor's window, drawn into a texture.
#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/WindowFixture.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/GraphicsDevice.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>
#include <thread>
#include <utility>

namespace Engine::Editor
{

// As the program does it.
struct WindowStage : WindowFixture
{
	explicit WindowStage(ImVec2 size = {1600, 900}, float scale = 1, std::vector<System> systems = {MakeMover()},
		PluginFolders plugins = {})
		: WindowFixture(true, size, scale, std::move(systems), std::move(plugins))
	{
		Card = Editor->Card().Take();
		nvrhi::IDevice* device = Card->Nvrhi();
		Texture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(uint32_t(size.x))
				.setHeight(uint32_t(size.y))
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
		Target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Texture));
		Renderer = Ui::InterfaceRenderer::Create(device).Take();
		Commands = device->createCommandList();
		AfterPicture = [this]
		{
			Commands->open();
			Commands->clearTextureFloat(Texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
			Window->DrawPictures(Commands);
			Renderer->Draw(Commands, Target, Interface.Picture());
			Commands->close();
			Card->Nvrhi()->executeCommandList(Commands);
			// There is no screen that makes it wait, and a picture has only so many buffers to write to.
			Card->Nvrhi()->waitForIdle();
			Card->Nvrhi()->runGarbageCollection();
		};
	}
	void FinishShaders() // Also of the small pictures of nodes: as long as they are being made, the window stays awake.
	{
		Editor->Shaders().Finish();
		for (int i = 0; i < 1000 && (i < 8 || Shared().IsAwake); i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			Step();
		}
	}
	void FinishPictures() // Of assets, in no time: what moves stays where it is.
	{
		if (!Shared().Pictures().IsBusy())
			return;
		const float usual = std::exchange(Seconds, 1e-5f);
		for (int i = 0; i < 2000 && Shared().Pictures().IsBusy(); i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			Step();
		}
		CHECK_FALSE(Shared().Pictures().IsBusy());
		Step(); // The last one is only shown now.
		Seconds = usual;
	}
	Image Picture()
	{
		Rest();
		FinishPictures();
		Result<Image> image = Card->ReadBack(Texture);
		REQUIRE(image);
		return image.Take();
	}

	// What the graphics card's checks have said since this began.
	std::string Complaints() const
	{
		if (Card->ErrorCount() == 0)
			return {};
		std::string all = std::format("{} errors", Card->ErrorCount());
		for (const LogEntry& entry : Log::ReadAfter(LogBefore))
			if (entry.Level == LogLevel::Error && (entry.Source == "Vulkan" || entry.Source == "NVRHI"))
				all += "\n" + entry.Message;
		return all;
	}

	uint64_t LogBefore = Log::LastNumber();
	GraphicsDevice* Card = nullptr;
	nvrhi::TextureHandle Texture;
	nvrhi::FramebufferHandle Target;
	std::unique_ptr<Ui::InterfaceRenderer> Renderer;
	nvrhi::CommandListHandle Commands;
};

} // namespace Engine::Editor
