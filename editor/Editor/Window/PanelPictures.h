#pragma once
// The pictures that a plugin's panel shows. It gives their pixels in every picture of the window, and they are put onto
// the card only when they are other ones.
#include "Engine/Core/Image.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

#include <map>
#include <string>

namespace Engine::Editor::Ui
{

class PanelPictures
{
public:
	// Before the panel is drawn anew. What it did not ask for the last time is let go.
	void Begin();
	ImTextureID Find(const std::string& name, const Image& image); // 0: it is not on the card yet.
	bool AreWaiting() const;                                       // For Upload.
	// Before the interface is drawn that has them in it.
	void Upload(nvrhi::ICommandList* commands);

private:
	struct Entry
	{
		Image Shown;
		bool IsWaiting = true;
		bool IsUsed = true;
		nvrhi::TextureHandle Texture;
		nvrhi::TextureHandle Before; // Of another size. The interface that is drawn now still has it in it.
	};
	std::map<std::string, Entry> m_Entries;
};

} // namespace Engine::Editor::Ui
