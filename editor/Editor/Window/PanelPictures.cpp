#include "Editor/Window/PanelPictures.h"

#include "Editor/Window/InterfaceRenderer.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

Result<void> CheckPicture(std::string_view id, const Image& image, uint32_t most)
{
	if (image.Width == 0 || image.Height == 0 || image.Width > most || image.Height > most)
		return Error{std::format("the picture {} has {} by {} pixels, and it can have from 1 to {} each way", id,
			image.Width, image.Height, most)};
	if (const size_t bytes = size_t(image.Width) * image.Height * 4; image.Pixels.size() != bytes)
		return Error{std::format("the picture {} has {} by {} pixels, which are {} bytes, but {} were given", id,
			image.Width, image.Height, bytes, image.Pixels.size())};
	return {};
}

void PanelPictures::Begin()
{
	std::erase_if(m_Entries, [](const auto& entry) { return !entry.second.IsUsed; });
	for (auto& [name, entry] : m_Entries)
	{
		entry.IsUsed = false;
		entry.Before = nullptr;
	}
}

ImTextureID PanelPictures::Find(const std::string& name, const Image& image)
{
	Entry& entry = m_Entries[name];
	entry.IsUsed = true;
	Image& shown = entry.Shown;
	if (shown.Width != image.Width || shown.Height != image.Height || shown.Pixels != image.Pixels)
	{
		shown = image;
		entry.IsWaiting = true;
	}
	return entry.Texture ? IdOf(entry.Texture) : ImTextureID(0);
}

bool PanelPictures::AreWaiting() const
{
	return std::ranges::any_of(m_Entries, [](const auto& entry) { return entry.second.IsWaiting; });
}

void PanelPictures::Upload(nvrhi::ICommandList* commands)
{
	for (auto& [name, entry] : m_Entries)
	{
		if (!std::exchange(entry.IsWaiting, false))
			continue;
		const Image& image = entry.Shown;
		if (!entry.Texture || entry.Texture->getDesc().width != image.Width ||
			entry.Texture->getDesc().height != image.Height)
		{
			nvrhi::TextureDesc desc;
			desc.width = image.Width;
			desc.height = image.Height;
			desc.format = nvrhi::Format::RGBA8_UNORM; // In the screen's numbers, as the interface is mixed.
			desc.debugName = "Picture of a panel";
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			entry.Before = std::exchange(entry.Texture, commands->getDevice()->createTexture(desc));
		}
		if (entry.Texture)
			commands->writeTexture(entry.Texture, 0, 0, image.Pixels.data(), size_t(image.Width) * 4);
	}
}

} // namespace Engine::Editor::Ui
