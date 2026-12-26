#include "Editor/Window/Tiles/SheetPictures.h"

#include "Editor/Window/InterfaceRenderer.h"

#include <algorithm>

namespace Engine::Editor::Ui
{

ImTextureID SheetPictures::Find(AssetId texture, bool isSmooth)
{
	const AssetEntry* asset = m_Session.Assets().Find(texture);
	if (!asset)
		return ImTextureID_Invalid;
	Entry& entry = m_Entries[texture];
	entry.LastUse = m_Pictures;
	if (entry.Version != asset->Version)
	{
		entry.Version = asset->Version;
		const Result<std::shared_ptr<const Texture>> loaded = m_Session.Assets().Load<Texture>(texture);
		entry.Source = loaded && !(*loaded)->IsHdr() ? *loaded : nullptr;
		entry.IsNew = true;
	}
	return entry.Picture && entry.Source ? IdOf(entry.Picture, isSmooth) : ImTextureID_Invalid;
}

bool SheetPictures::IsWaiting() const
{
	return std::ranges::any_of(m_Entries, [](const auto& entry) { return entry.second.IsNew; });
}

void SheetPictures::Draw(nvrhi::ICommandList* commands)
{
	constexpr uint64_t Kept = 60; // Pictures of the window. One may leave a panel and come back to it.
	std::erase_if(m_Entries, [&](const auto& entry) { return entry.second.LastUse + Kept < m_Pictures; });
	m_Pictures++;
	for (auto& [id, entry] : m_Entries)
	{
		entry.Before = nullptr;
		if (!std::exchange(entry.IsNew, false))
			continue;
		entry.Before = std::exchange(entry.Picture, nullptr);
		if (!entry.Source)
			continue;
		const Image& image = entry.Source->Picture;
		nvrhi::TextureDesc desc;
		desc.width = image.Width;
		desc.height = image.Height;
		desc.format = nvrhi::Format::RGBA8_UNORM; // In the screen's numbers, as the interface is mixed.
		desc.debugName = "Sheet";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		entry.Picture = commands->getDevice()->createTexture(desc);
		if (entry.Picture)
			commands->writeTexture(entry.Picture, 0, 0, image.Pixels.data(), size_t(image.Width) * 4);
	}
}

} // namespace Engine::Editor::Ui
