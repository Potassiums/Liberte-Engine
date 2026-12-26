#pragma once
// The project's textures as they are, on the graphics card, for what shows whole ones: the sheets of sprites and tiles.
#include "Editor/Session.h"
#include "Engine/Assets/Texture.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

namespace Engine::Editor::Ui
{

class SheetPictures
{
public:
	explicit SheetPictures(Session& session)
		: m_Session(session)
	{
	}

	// ImTextureID_Invalid: it is not there yet, or cannot be shown.
	ImTextureID Find(AssetId texture, bool isSmooth);
	bool IsWaiting() const;                   // For the next picture of the window, which brings it onto the card.
	void Draw(nvrhi::ICommandList* commands); // Before the interface that shows them.

private:
	struct Entry
	{
		std::shared_ptr<const Texture> Source;
		uint32_t Version = 0; // Of the asset. 0: it was not looked at yet.
		bool IsNew = false;   // The card does not have it as it is now.
		nvrhi::TextureHandle Picture;
		nvrhi::TextureHandle Before; // The interface that is drawn now may still have this one in it.
		uint64_t LastUse = 0;
	};

	Session& m_Session;
	std::unordered_map<AssetId, Entry> m_Entries;
	uint64_t m_Pictures = 0;
};

} // namespace Engine::Editor::Ui
